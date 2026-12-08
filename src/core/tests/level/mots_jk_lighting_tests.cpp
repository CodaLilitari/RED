#include "test_common.hpp"

#include "sed/assets/3do.hpp"
#include "sed/level/mots_jk_lighting.hpp"

#include <cmath>
#include <cstdint>
#include <limits>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>

namespace
{

using namespace sed;
using namespace sed::level;
using sed::tests::check;

// Original synthetic fixtures only. No game installation or proprietary
// asset is used. Spacing, comments and CRLF exercise text preservation.
std::span<const std::byte> bytes(const std::string& text)
{
    return std::as_bytes(std::span(text.data(), text.size()));
}

bool throws(const auto& function)
{
    try
    {
        function();
    }
    catch ( const std::exception& )
    {
        return true;
    }
    return false;
}

std::string worldText(const std::string_view newline = "\n")
{
    std::string text;
    const auto line = [&](const std::string_view value)
    {
        text += value;
        text += newline;
    };
    line("SECTION: GEORESOURCE");
    line("World surfaces 2");
    line("#num: mat surfflags faceflags geo light tex adjoin extralight nverts {verts} {intensities}");
    line("0:\t0 0x4 0x0 4 3 1 -1 0 3 0,0 1,1 2,2  0.32 4.82 2.92 4.82\t1.74 0.5 0.5 1.74 .2 .2 .2 .2 # keep");
    line("1: 1 0x4 0x0 4 3 1 -1 0 4 0,0 1,1 2,2 3,3 0 0 0 0 0.37 0.49 8.07 10.27 1 0.1 0 0.18 .5 .5 .5 .5");
    line("#--- Surface normals ---");
    line("0: 0 0 1");
    line("1: 0 0 1");
    line("Section: SECTORS");
    return text;
}

void scalarContracts()
{
    const MotsArchLightVertex coloured{ 0.32f, 4.82f, 2.92f, 4.82f };
    check(motsJkScalar(coloured, MotsJkScalarProfile::Mono) == 0.32f, "mono keeps MotS white exactly");
    check(motsJkScalar(coloured, MotsJkScalarProfile::Peak) == 1.0f, "peak uses the clamped brightest channel");
    check(std::abs(motsJkScalar({ 1.74f, 0.5f, 0.5f, 1.74f }, MotsJkScalarProfile::Luma)
                   - (0.299f * 0.5f + 0.587f * 0.5f + 0.114f * 1.0f)) < 1e-6f,
        "luma weights the clamped RGB channels");
    check(motsJkScalar({ 1.74f, 0.0f, 0.0f, 0.0f }, MotsJkScalarProfile::Mono) == 1.74f,
        "mono does not clamp, matching the engines' raw white channel");
    check(motsJkScalarProfile("mono") == MotsJkScalarProfile::Mono
            && motsJkScalarProfile("luma") == MotsJkScalarProfile::Luma
            && motsJkScalarProfile("peak") == MotsJkScalarProfile::Peak
            && !motsJkScalarProfile("Mono") && !motsJkScalarProfile("white"),
        "profile names are exact");
    check(motsJkScalarProfileName(MotsJkScalarProfile::Luma) == "luma", "profile names round-trip");
}

void surfaceContracts()
{
    for ( const std::string_view newline : { std::string_view("\n"), std::string_view("\r\n") } )
    {
        const std::string source = worldText(newline);
        const auto mono = reduceMotsSurfaceLightingForJk(source, MotsJkScalarProfile::Mono);
        check(mono.surfaces == 2 && mono.corners == 7, "every surface and corner is counted");
        check(mono.cornersDifferingFromMono == 0, "mono changes no corner value");
        check(mono.text.find("0:\t0 0x4 0x0 4 3 1 -1 0 3 0,0 1,1 2,2  0.32\t1.74 .2 # keep" + std::string(newline))
                != std::string::npos,
            "mono keeps the white token text, prefix spacing and the row comment");
        check(mono.text.find("1: 1 0x4 0x0 4 3 1 -1 0 4 0,0 1,1 2,2 3,3 0 0.37 1 .5" + std::string(newline))
                != std::string::npos,
            "four-channel corners become one scalar each");
        check(mono.text.find("#--- Surface normals ---" + std::string(newline) + "0: 0 0 1") != std::string::npos,
            "surface normals after the declared rows are not rewritten");
        check(mono.text.rfind("Section: SECTORS", std::string::npos) != std::string::npos
                && mono.text.size() < source.size(),
            "only intensity tokens are removed");

        const auto peak = reduceMotsSurfaceLightingForJk(source, MotsJkScalarProfile::Peak);
        check(peak.cornersDifferingFromMono == 4, "peak reports the corners whose value differs from white");
        check(peak.text.find("2,2  1\t1 0.2 # keep") != std::string::npos,
            "peak writes the shortest round-trip value in place of the light tokens");

        const auto again = reduceMotsSurfaceLightingForJk(source, MotsJkScalarProfile::Peak);
        check(again.text == peak.text, "reduction is deterministic");
    }

    check(throws([] { (void)reduceMotsSurfaceLightingForJk(
              reduceMotsSurfaceLightingForJk(worldText(), MotsJkScalarProfile::Mono).text,
              MotsJkScalarProfile::Mono); }),
        "scalar JK rows are refused instead of being reduced twice");
    std::string truncated = worldText();
    truncated.erase(truncated.find("1: 1 0x4"), truncated.find("#--- Surface") - truncated.find("1: 1 0x4"));
    check(throws([&] { (void)reduceMotsSurfaceLightingForJk(truncated, MotsJkScalarProfile::Mono); }),
        "a truncated surface table is refused");
    std::string pair = worldText();
    pair.replace(pair.find("1,1 2,2  0.32"), 3, "1;1");
    check(throws([&] { (void)reduceMotsSurfaceLightingForJk(pair, MotsJkScalarProfile::Mono); }),
        "a malformed vertex/UV pair is refused");
    std::string badNumber = worldText();
    badNumber.replace(badNumber.find("4.82 2.92"), 4, "4.x2");
    check(throws([&] { (void)reduceMotsSurfaceLightingForJk(badNumber, MotsJkScalarProfile::Mono); }),
        "a non-numeric light sample is refused");
    check(throws([] { (void)reduceMotsSurfaceLightingForJk("SECTION: HEADER\n", MotsJkScalarProfile::Mono); }),
        "a world without surfaces is refused");
}

std::string meshText(const int index, const int vertices)
{
    std::string text = "MESH " + std::to_string(index) + "\nNAME m" + std::to_string(index)
        + "\nRADIUS 2\nGEOMETRYMODE 4\nLIGHTINGMODE 3\nTEXTUREMODE 3\nVERTICES "
        + std::to_string(vertices) + "\n";
    for ( int v = 0; v < vertices; ++v )
    {
        text += std::to_string(v) + ":\t" + std::to_string(v % 2) + " " + std::to_string(v / 2)
            + " 0  0.125" + (v == 0 ? " # keep first" : "") + "\n";
    }
    text += "TEXTURE VERTICES 1\n0: 0 0\nVERTEX NORMALS\n";
    for ( int v = 0; v < vertices; ++v )
    {
        text += std::to_string(v) + ": 0 0 1\n";
    }
    text += "FACES 1\n0: 0 0x0 4 3 3 0.25 3 0,0 1,0 2,0\nFACE NORMALS\n0: 0 0 1\n";
    return text;
}

std::string modelText(const std::string_view version, const int lods, const int meshes, const int vertices)
{
    std::string text = "# original fixture\nSECTION: HEADER\n3DO ";
    text += version;
    text += "\nSECTION: MODELRESOURCE\nMATERIALS 1\n0: synthetic.mat\n"
        "SECTION: GEOMETRYDEF\nRADIUS 2\nINSERT OFFSET 0 0 0\nGEOSETS " + std::to_string(lods) + "\n";
    for ( int lod = 0; lod < lods; ++lod )
    {
        text += "GEOSET " + std::to_string(lod) + "\nMESHES " + std::to_string(meshes) + "\n";
        for ( int m = 0; m < meshes; ++m )
        {
            // A lower level of detail may use a prefix of the record's vertices.
            text += meshText(m, vertices - lod);
        }
    }
    // A chain: node m draws mesh m, its parent is m - 1 and its child m + 1.
    text += "SECTION: HIERARCHYDEF\nHIERARCHY NODES " + std::to_string(meshes) + "\n";
    for ( int m = 0; m < meshes; ++m )
    {
        const bool last = m + 1 == meshes;
        text += std::to_string(m) + ": 0x0 0x20 " + std::to_string(m) + " " + std::to_string(m - 1) + " "
            + (last ? std::string("-1") : std::to_string(m + 1)) + " -1 " + (last ? "0" : "1")
            + " 0 0 0 0 0 0 0 0 0 n" + std::to_string(m) + "\n";
    }
    text += "SECTION: CUSTOM\n0:\t0 0 0  0.125 # do not edit\nEND\n";
    return text;
}

MotsArchLightObject record(const int meshes, const int vertices)
{
    MotsArchLightObject object;
    for ( int m = 0; m < meshes; ++m )
    {
        MotsArchLightMesh mesh;
        mesh.wireIndex = m;
        for ( int v = 0; v < vertices; ++v )
        {
            const float white = 0.1f * static_cast<float>(m + 1) + 0.01f * static_cast<float>(v);
            mesh.vertices.push_back({ white, 1.0f, 0.0f, 0.5f });
        }
        object.meshes.push_back(std::move(mesh));
    }
    return object;
}

void modelContracts()
{
    const std::string source = modelText("2.1", 2, 2, 4);
    const auto baked = bakeMotsArchRecordIntoModel(bytes(source), record(2, 4), MotsJkScalarProfile::Mono);
    check(baked.changedVertices == 14, "every vertex of every LOD and mesh slot receives the record");
    for ( std::size_t lod = 0; lod < 2; ++lod )
    {
        const auto model = sed::assets::loadFrom3DO(bytes(baked.text), { .lod = static_cast<std::int32_t>(lod) });
        for ( std::size_t m = 0; m < model.meshes.size(); ++m )
        {
            for ( std::size_t v = 0; v < model.meshes[m].vertices.size(); ++v )
            {
                const float expected = 0.1f * static_cast<float>(m + 1) + 0.01f * static_cast<float>(v);
                check(model.meshes[m].vertices[v].color.r == expected,
                    "ARCH mono is stored as the model's scalar vertex light");
            }
        }
    }
    check(baked.text.find("# keep first") != std::string::npos
            && baked.text.find("SECTION: CUSTOM\n0:\t0 0 0  0.125 # do not edit") != std::string::npos,
        "comments and unknown sections keep their exact bytes");
    check(baked.before.vertices == baked.after.vertices && baked.after.geosets == 2,
        "structure is unchanged");

    const auto luma = bakeMotsArchRecordIntoModel(bytes(source), record(2, 4), MotsJkScalarProfile::Luma);
    const auto lumaModel = sed::assets::loadFrom3DO(bytes(luma.text));
    check(std::abs(lumaModel.meshes[0].vertices[0].color.r - (0.299f + 0.114f * 0.5f)) < 1e-6f,
        "luma uses the record's RGB channels");

    const auto spare = bakeMotsArchRecordIntoModel(bytes(modelText("2.1", 1, 1, 3)), record(3, 6),
        MotsJkScalarProfile::Mono);
    check(spare.changedVertices == 3, "extra ARCH meshes and vertices are admitted, as the engines admit them");

    check(throws([&] { (void)bakeMotsArchRecordIntoModel(bytes(modelText("2.1", 1, 2, 4)), record(1, 4),
              MotsJkScalarProfile::Mono); }),
        "a record with fewer meshes than a LOD is refused");
    check(throws([&] { (void)bakeMotsArchRecordIntoModel(bytes(modelText("2.1", 1, 1, 4)), record(1, 3),
              MotsJkScalarProfile::Mono); }),
        "a record mesh with fewer vertices than the model mesh is refused");
    check(throws([&] { (void)bakeMotsArchRecordIntoModel(bytes(modelText("2.1", 5, 1, 6)), record(1, 6),
              MotsJkScalarProfile::Mono); }),
        "models with more than four LODs are refused");
    check(throws([&] { (void)bakeMotsArchRecordIntoModel(bytes(modelText("2.3", 1, 1, 3)), record(1, 3),
              MotsJkScalarProfile::Mono); }),
        "only classic 2.1 models are baked");
    MotsArchLightObject infinite = record(1, 3);
    infinite.meshes[0].vertices[1].mono = std::numeric_limits<float>::infinity();
    check(throws([&] { (void)bakeMotsArchRecordIntoModel(bytes(modelText("2.1", 1, 1, 3)), infinite,
              MotsJkScalarProfile::Mono); }),
        "non-finite ARCH samples are refused");
}

} // namespace

int main()
{
    try
    {
        scalarContracts();
        surfaceContracts();
        modelContracts();
    }
    catch ( const std::exception& error )
    {
        check(false, error.what());
    }
    std::cout << "mots jk lighting failures=" << sed::tests::failures << '\n';
    return sed::tests::failures == 0 ? 0 : 1;
}
