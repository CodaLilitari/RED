#include "../agent_workspace.hpp"

#include "sed/assets/jkl.hpp"
#include "sed/assets/mat.hpp"
#include "sed/assets/mat_write.hpp"
#include "sed/assets/sed.hpp"
#include "sed/assets/sed_extensions.hpp"
#include "sed/level/geometry.hpp"
#include "sed/level/lightmap_mat_bake.hpp"
#include "sed/level/surface_texture_bake.hpp"

#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace
{
namespace fs = std::filesystem;
using sed_agent::Json;

int g_failures = 0;

void check(const bool condition, const std::string& message)
{
    if ( !condition )
    {
        ++g_failures;
        std::cerr << "FAIL: " << message << '\n';
    }
}

class TempDir
{
public:
    TempDir()
    {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path = fs::temp_directory_path() / ("red-agent-lightmap-bake-" + std::to_string(stamp));
        fs::create_directories(path);
    }

    ~TempDir()
    {
        std::error_code ec;
        fs::remove_all(path, ec);
    }

    fs::path path;
};

void writeTextFile(const fs::path& p, const std::string& content)
{
    fs::create_directories(p.parent_path());
    std::ofstream out(p, std::ios::binary);
    out.write(content.data(), static_cast<std::streamsize>(content.size()));
    out.close();
    if ( !out )
    {
        throw std::runtime_error("failed to write " + p.string());
    }
}

void writeBytesFile(const fs::path& p, const std::vector<std::byte>& bytes)
{
    fs::create_directories(p.parent_path());
    std::ofstream out(p, std::ios::binary);
    out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    out.close();
    if ( !out )
    {
        throw std::runtime_error("failed to write " + p.string());
    }
}

std::string makeColumn3doText()
{
    // Solid 0.6 x 0.6 x 2.0 vertical column centered at (0,0) from z=0..2.
    return
        "SECTION: HEADER\n"
        "3DO 2.1\n"
        "SECTION: MODELRESOURCE\n"
        "MATERIALS 1\n"
        "0: dflt.mat\n"
        "SECTION: GEOMETRYDEF\n"
        "RADIUS 1.5\n"
        "INSERT OFFSET 0.0 0.0 0.0\n"
        "GEOSETS 1\n"
        "GEOSET 0\n"
        "MESHES 1\n"
        "MESH 0\n"
        "NAME column\n"
        "RADIUS 1.5\n"
        "GEOMETRYMODE 4\n"
        "LIGHTINGMODE 3\n"
        "TEXTUREMODE 0\n"
        "VERTICES 8\n"
        "0: -0.3 -0.3 0.0 0.0\n"
        "1:  0.3 -0.3 0.0 0.0\n"
        "2:  0.3  0.3 0.0 0.0\n"
        "3: -0.3  0.3 0.0 0.0\n"
        "4: -0.3 -0.3 2.0 0.0\n"
        "5:  0.3 -0.3 2.0 0.0\n"
        "6:  0.3  0.3 2.0 0.0\n"
        "7: -0.3  0.3 2.0 0.0\n"
        "TEXTURE VERTICES 4\n"
        "0: 0.0 0.0\n"
        "1: 1.0 0.0\n"
        "2: 1.0 1.0\n"
        "3: 0.0 1.0\n"
        "VERTEX NORMALS\n"
        "0: -0.577 -0.577 -0.577\n"
        "1:  0.577 -0.577 -0.577\n"
        "2:  0.577  0.577 -0.577\n"
        "3: -0.577  0.577 -0.577\n"
        "4: -0.577 -0.577  0.577\n"
        "5:  0.577 -0.577  0.577\n"
        "6:  0.577  0.577  0.577\n"
        "7: -0.577  0.577  0.577\n"
        "FACES 6\n"
        "0: 0 0x0 4 3 0 0.0 4 0,0 1,1 5,2 4,3\n"
        "1: 0 0x0 4 3 0 0.0 4 1,0 2,1 6,2 5,3\n"
        "2: 0 0x0 4 3 0 0.0 4 2,0 3,1 7,2 6,3\n"
        "3: 0 0x0 4 3 0 0.0 4 3,0 0,1 4,2 7,3\n"
        "4: 0 0x0 4 3 0 0.0 4 4,0 5,1 6,2 7,3\n"
        "5: 0 0x0 4 3 0 0.0 4 3,0 2,1 1,2 0,3\n"
        "FACE NORMALS\n"
        "0: 0 -1 0\n"
        "1: 1 0 0\n"
        "2: 0 1 0\n"
        "3: -1 0 0\n"
        "4: 0 0 1\n"
        "5: 0 0 -1\n"
        "SECTION: HIERARCHYDEF\n"
        "HIERARCHY NODES 1\n"
        "0: 0x0 0x1 0 -1 -1 -1 0 0.0 0.0 0.0 0.0 0.0 0.0 0.0 0.0 0.0 column\n";
}

sed::Level makeTestRoomLevel(const sed::ProjectType kind, const bool extendedRgb, const bool addColumn)
{
    sed::Level level{};
    level.kind = kind;
    level.header.version = 1;
    level.extendedRgbLightingForJk = extendedRgb;
    level.uvCoordinateSpace = sed::UvCoordinateSpace::TexturePixels;
    level.materials = { "floor.mat" };
    level.colormaps = { "dflt.cmp" };

    sed::Sector& sec = level.newSector();
    sec.colormap = "dflt.cmp";
    sec.ambient = sed::ColorBlack;
    sec.extraLight = sed::ColorBlack;
    sec.vertices = {
        { -2.0, -2.0, 0.0 },
        {  2.0, -2.0, 0.0 },
        {  2.0,  2.0, 0.0 },
        { -2.0,  2.0, 0.0 },
        { -2.0, -2.0, 3.0 },
        {  2.0, -2.0, 3.0 },
        {  2.0,  2.0, 3.0 },
        { -2.0,  2.0, 3.0 },
    };

    auto addFace = [&](const std::vector<std::int32_t>& verts, const sed::TVector normal)
    {
        sed::Surface sf{};
        sf.material = "floor.mat";
        sf.geo = 4;
        sf.light = 3;
        sf.tex = 1;
        sf.normal = normal;
        sf.vertices = verts;
        sf.texVertices = {
            sed::TexVertex{ 0.0f, 0.0f, sed::ColorWhite },
            sed::TexVertex{ 64.0f, 0.0f, sed::ColorWhite },
            sed::TexVertex{ 64.0f, 64.0f, sed::ColorWhite },
            sed::TexVertex{ 0.0f, 64.0f, sed::ColorWhite },
        };
        sec.surfaces.push_back(std::move(sf));
    };

    // Floor (surface 0, inward normal +Z)
    addFace({ 0, 1, 2, 3 }, { 0.0, 0.0, 1.0 });
    // Ceiling (surface 1, inward normal -Z)
    addFace({ 7, 6, 5, 4 }, { 0.0, 0.0, -1.0 });
    // Walls
    addFace({ 0, 4, 5, 1 }, { 0.0, 1.0, 0.0 });
    addFace({ 1, 5, 6, 2 }, { -1.0, 0.0, 0.0 });
    addFace({ 2, 6, 7, 3 }, { 0.0, -1.0, 0.0 });
    addFace({ 3, 7, 4, 0 }, { 1.0, 0.0, 0.0 });

    // Strong crimson light on (-X, -Y) side so the column at (0,0) casts a direct shadow
    // across the floor interior AND directly onto corner 2 = (2, 2, 0).
    sed::SedLight& light = level.newLight();
    light.position = { -1.2, -1.2, 1.4 };
    light.intensity = 2.0;
    light.range = 8.0;
    light.color = { 1.0f, 0.25f, 0.2f, 1.0f };

    if ( addColumn )
    {
        sed::ThingTemplate tpl{};
        tpl.name = "test_col";
        tpl.parent = "none";
        tpl.values.push_back(sed::deserializeTplValue("thingflags", "0x8"));
        tpl.values.push_back(sed::deserializeTplValue("model3d", "column.3do"));
        level.templates.push_back(std::move(tpl));

        sed::Thing& col = level.newThing();
        col.name = "test_col";
        col.sector = 0;
        col.x = 0.0;
        col.y = 0.0;
        col.z = 0.0;
    }

    return level;
}

void writeSedLevel(const fs::path& dst, const sed::Level& level)
{
    std::vector<sed::assets::SedOptionalSection> sections{};
    if ( auto lrgb = sed::assets::makeSedLightRgbSection(level) )
    {
        sections.push_back(std::move(*lrgb));
    }
    if ( auto arca = sed::assets::makeSedArchAuthoringSection(level) )
    {
        sections.push_back(std::move(*arca));
    }
    sed::assets::appendSedExtendedSections(level, sections);
    const auto raw = sed::assets::saveToSedBytes(level, sections);
    writeBytesFile(dst, raw);
}

void writeFixtureAssets(const fs::path& resRoot)
{
    writeTextFile(resRoot / "3do" / "column.3do", makeColumn3doText());

    // Build a 64x64 16-bit RGB565 MAT for floor.mat.
    sed::assets::RgbaImage floorImg{};
    floorImg.width = 64;
    floorImg.height = 64;
    floorImg.rgba.assign(64u * 64u * 4u, 255u);
    for ( std::size_t i = 0; i < 64u * 64u; ++i )
    {
        floorImg.rgba[i * 4u]      = 210u;
        floorImg.rgba[i * 4u + 1u] = 200u;
        floorImg.rgba[i * 4u + 2u] = 190u;
    }
    sed::assets::Rgb565MatOptions matOpts{};
    matOpts.mipmaps = 4;
    const auto matRes = sed::assets::buildRgb565Mat({ floorImg }, matOpts);
    writeTextFile(resRoot / "mat" / "floor.mat", matRes.bytes);
    writeTextFile(resRoot / "mat" / "dflt.mat", matRes.bytes);
}

void testBakeLightmapMatCliRoundTrip(const fs::path& root)
{
    const fs::path resRoot = root / "res";
    writeFixtureAssets(resRoot);

    const sed::Level srcLevel = makeTestRoomLevel(sed::ProjectType::JKDF2, true, true);
    const fs::path srcSed = root / "room.sed";
    writeSedLevel(srcSed, srcLevel);

    // 1. Plan mode writes nothing and reports 3DO shadow + slot budget.
    const fs::path planReqPath = root / "plan.json";
    {
        Json req = Json::makeObject();
        req.set("schemaVersion", Json::makeNumber(1));
        req.set("mode", Json::makeString("plan"));
        Json targets = Json::makeArray();
        Json t0 = Json::makeObject();
        t0.set("sector", Json::makeNumber(0));
        t0.set("surface", Json::makeNumber(0));
        targets.array.push_back(std::move(t0));
        req.set("targets", std::move(targets));
        req.set("overrideWidth", Json::makeNumber(64));
        req.set("overrideHeight", Json::makeNumber(64));
        req.set("raySamples", Json::makeNumber(8));
        req.set("rayBounces", Json::makeNumber(1));
        req.set("cast3doDirectShadows", Json::makeBool(true));
        Json roots = Json::makeArray();
        roots.array.push_back(Json::makeString(resRoot.string()));
        req.set("resourceRoots", std::move(roots));
        writeTextFile(planReqPath, sed_agent::toJsonString(req));
    }

    const Json planRes = sed_agent::runCommand("bake-lightmap-mat", { srcSed.string(), planReqPath.string() });
    check(planRes.find("ok") && planRes.find("ok")->boolean, "bake-lightmap-mat plan succeeds");
    check(planRes.find("mode") && planRes.find("mode")->str == "plan", "plan reports mode=plan");
    check(planRes.find("blockerTriangles") && planRes.find("blockerTriangles")->number >= 12.0,
        "plan resolved 3DO column blocker triangles");
    check(planRes.find("slotBudget") && planRes.find("slotBudget")->isObject(), "plan reports slotBudget");
    check(planRes.find("surfaces") && planRes.find("surfaces")->array.size() == 1u, "plan reports 1 baked surface");
    if ( planRes.find("surfaces") && !planRes.find("surfaces")->array.empty() )
    {
        const Json& sf = planRes.find("surfaces")->array[0];
        check(sf.find("shadowedTexelFraction") && sf.find("shadowedTexelFraction")->number > 0.05,
            "plan detects 3DO column shadow on single 4-vertex floor");
    }

    // 2. Apply mode writes MAT, PNG sidecar, sbak-backed .sed, and enforces 512px 1-mip / 256-UV rule.
    const fs::path matOutDir = root / "baked_mats";
    const fs::path pngOutDir = root / "baked_pngs";
    const fs::path bakedSed = root / "room_baked.sed";
    const fs::path applyReqPath = root / "apply.json";
    {
        Json req = Json::makeObject();
        req.set("schemaVersion", Json::makeNumber(1));
        req.set("mode", Json::makeString("apply"));
        Json targets = Json::makeArray();
        Json t0 = Json::makeObject();
        t0.set("sector", Json::makeNumber(0));
        t0.set("surface", Json::makeNumber(0));
        targets.array.push_back(std::move(t0));
        req.set("targets", std::move(targets));
        req.set("overrideWidth", Json::makeNumber(512));
        req.set("overrideHeight", Json::makeNumber(512));
        req.set("mipmaps", Json::makeNumber(4));
        req.set("raySamples", Json::makeNumber(4));
        req.set("rayBounces", Json::makeNumber(0));
        req.set("cast3doDirectShadows", Json::makeBool(true));
        req.set("emitPngSidecar", Json::makeBool(true));
        req.set("matOutputDir", Json::makeString(matOutDir.string()));
        req.set("pngOutputDir", Json::makeString(pngOutDir.string()));
        Json roots = Json::makeArray();
        roots.array.push_back(Json::makeString(resRoot.string()));
        req.set("resourceRoots", std::move(roots));
        writeTextFile(applyReqPath, sed_agent::toJsonString(req));
    }

    const Json applyRes = sed_agent::runCommand(
        "bake-lightmap-mat", { srcSed.string(), applyReqPath.string(), bakedSed.string() });
    check(applyRes.find("ok") && applyRes.find("ok")->boolean, "bake-lightmap-mat apply succeeds");
    check(fs::exists(bakedSed), "bake-lightmap-mat writes baked .sed");
    check(applyRes.find("materials") && applyRes.find("materials")->array.size() == 1u,
        "apply emits 1 unique baked MAT");
    if ( applyRes.find("materials") && !applyRes.find("materials")->array.empty() )
    {
        const Json& mat = applyRes.find("materials")->array[0];
        check(mat.find("mipmaps") && mat.find("mipmaps")->number == 1.0,
            "512x512 MAT enforces 1 stored mip for retail/OpenJKDF2 std3D_GetValidDimension");
        check(mat.find("uvDomainWidth") && mat.find("uvDomainWidth")->number == 256.0,
            "512x512 MAT uses 256-UV domain width");
        check(mat.find("oversizedSingleMipEnforced") && mat.find("oversizedSingleMipEnforced")->boolean,
            "512x512 MAT flags oversizedSingleMipEnforced");
        const std::string matName = mat.find("materialName")->str;
        check(fs::exists(matOutDir / matName), "baked MAT written to matOutputDir");
        fs::path pngPath = pngOutDir / matName;
        pngPath.replace_extension(".png");
        check(fs::exists(pngPath), "PNG sidecar written to pngOutputDir");

        // Parse written MAT back to confirm valid 16-bit RGB565 with 1 mip.
        const std::string rawMat = sed_agent::readFileBytes(matOutDir / matName);
        std::vector<std::byte> matBytes(rawMat.size());
        for ( std::size_t i = 0; i < rawMat.size(); ++i )
        {
            matBytes[i] = static_cast<std::byte>(rawMat[i]);
        }
        const auto parsedMat = sed::assets::MatFile::parse(matBytes);
        check(parsedMat.bitsPerPixel() == 16u && parsedMat.storedMipLevels() == 1,
            "written baked MAT parses as 16-bit RGB565 with 1 mip");
    }

    // 3. Restore via --restore restores original material & UVs losslessly!
    const fs::path restoredSed = root / "room_restored.sed";
    const fs::path restoreReqPath = root / "restore.json";
    writeTextFile(restoreReqPath, R"({"schemaVersion":1})");

    const Json restoreRes = sed_agent::runCommand(
        "bake-lightmap-mat", { bakedSed.string(), restoreReqPath.string(), restoredSed.string(), "--restore" });
    check(restoreRes.find("ok") && restoreRes.find("ok")->boolean, "bake-lightmap-mat --restore succeeds");
    check(restoreRes.find("mode") && restoreRes.find("mode")->str == "restore", "restore reports mode=restore");
    check(restoreRes.find("restoredCount") && restoreRes.find("restoredCount")->number == 1.0,
        "restore restores 1 surface");
    check(fs::exists(restoredSed), "restore writes restored .sed");

    const std::string restoredBytes = sed_agent::readFileBytes(restoredSed);
    const auto restoredDoc = sed::assets::loadSedFileBytes(
        std::as_bytes(std::span<const char>(restoredBytes.data(), restoredBytes.size())));
    const auto& restoredFloor = restoredDoc.level.sectors[0].surfaces[0];
    check(restoredFloor.material == "floor.mat", "restored surface material equals floor.mat");
    check(restoredFloor.texVertices.size() == 4u
        && std::fabs(restoredFloor.texVertices[1].u - 64.0f) < 1e-3f
        && std::fabs(restoredFloor.texVertices[2].v - 64.0f) < 1e-3f,
        "restored surface UVs match original pre-bake UVs");
}

void testArchBakeCommand(const fs::path& root)
{
    const fs::path resRoot = root / "arch_res";
    writeFixtureAssets(resRoot);

    // 1. JKDF2 extended-RGB level: arch-bake with ray-gi-v1 succeeds and exports ARCHLIGHTING + RGB JKL.
    const sed::Level jkExt = makeTestRoomLevel(sed::ProjectType::JKDF2, true, true);
    const fs::path jkExtSed = root / "jk_ext.sed";
    writeSedLevel(jkExtSed, jkExt);

    const fs::path archReq = root / "arch_req.json";
    {
        Json req = Json::makeObject();
        req.set("schemaVersion", Json::makeNumber(1));
        req.set("profile", Json::makeString("ray-gi-v1"));
        req.set("raySamples", Json::makeNumber(8));
        req.set("rayBounces", Json::makeNumber(1));
        Json roots = Json::makeArray();
        roots.array.push_back(Json::makeString(resRoot.string()));
        req.set("resourceRoots", std::move(roots));
        writeTextFile(archReq, sed_agent::toJsonString(req));
    }

    const fs::path archOutJkl = root / "jk_ext_arch_baked.jkl";
    const Json archRes = sed_agent::runCommand("arch-bake", { jkExtSed.string(), archReq.string(), archOutJkl.string() });
    check(archRes.find("ok") && archRes.find("ok")->boolean, "arch-bake ray-gi-v1 succeeds on JKDF2 extended-RGB");
    check(archRes.find("bakedCount") && archRes.find("bakedCount")->number == 1.0, "arch-bake baked 1 Thing");
    check(archRes.find("totalRays") && archRes.find("totalRays")->number > 0.0, "arch-bake traced GI rays");
    check(fs::exists(archOutJkl), "arch-bake writes output JKL");

    const std::string jklText = sed_agent::readFileBytes(archOutJkl);
    check(jklText.find("Section: ARCHLIGHTING") != std::string::npos,
        "JKDF2 extended-RGB JKL contains Section: ARCHLIGHTING");
    check(jklText.find("# SED_JK_EXTENDED_RGB 1") != std::string::npos,
        "JKDF2 extended-RGB JKL carries marker for lossless re-import");

    std::istringstream jklStream(jklText);
    const sed::Level reloaded = sed::assets::loadFromJKL(jklStream);
    check(reloaded.kind == sed::ProjectType::JKDF2 && reloaded.extendedRgbLightingForJk,
        "reloaded JKDF2 extended-RGB JKL preserves JKDF2 kind and extendedRgbLightingForJk");
    check(!reloaded.motsArchLighting.empty() && reloaded.things[0].archLightingIndex == 0,
        "reloaded JKDF2 extended-RGB JKL preserves ARCHLIGHTING binding");

    // 2. Plain JKDF2 (extendedRgbLightingForJk = false) must refuse arch-bake.
    const sed::Level jkPlain = makeTestRoomLevel(sed::ProjectType::JKDF2, false, true);
    const fs::path jkPlainSed = root / "jk_plain.sed";
    writeSedLevel(jkPlainSed, jkPlain);
    bool refused = false;
    try
    {
        (void)sed_agent::runCommand("arch-bake", { jkPlainSed.string(), archReq.string() });
    }
    catch ( const sed_agent::AgentError& err )
    {
        refused = (err.code == sed_agent::kExitRefusal && err.errorCode == "archRequiresMots");
    }
    check(refused, "arch-bake refuses plain JKDF2 without extendedRgbLightingForJk");

    // 3. MotS level also works with source-points-world-occluded-v1.
    const sed::Level mots = makeTestRoomLevel(sed::ProjectType::MOTS, false, true);
    const fs::path motsSed = root / "mots.sed";
    writeSedLevel(motsSed, mots);
    const fs::path motsReq = root / "mots_arch_req.json";
    {
        Json req = Json::makeObject();
        req.set("schemaVersion", Json::makeNumber(1));
        req.set("profile", Json::makeString("source-points-world-occluded-v1"));
        Json roots = Json::makeArray();
        roots.array.push_back(Json::makeString(resRoot.string()));
        req.set("resourceRoots", std::move(roots));
        writeTextFile(motsReq, sed_agent::toJsonString(req));
    }
    const Json motsRes = sed_agent::runCommand("arch-bake", { motsSed.string(), motsReq.string() });
    check(motsRes.find("ok") && motsRes.find("ok")->boolean && motsRes.find("mode")->str == "plan",
        "arch-bake plan succeeds on MotS with source-points-world-occluded-v1");
}

void testRayBakeCast3doDirectShadowsOption(const fs::path& root)
{
    const fs::path resRoot = root / "ray_res";
    writeFixtureAssets(resRoot);

    // Room with a single light at (-1.4,0,1.4) and 3DO column at (0,0,0) blocking corner (2,0) side.
    const sed::Level src = makeTestRoomLevel(sed::ProjectType::JKDF2, true, true);
    const fs::path srcSed = root / "ray_room.sed";
    writeSedLevel(srcSed, src);

    auto runRay = [&](const bool cast3do, const fs::path& outSed) -> Json
    {
        Json req = Json::makeObject();
        Json ops = Json::makeArray();
        Json op = Json::makeObject();
        op.set("op", Json::makeString("bakeLighting"));
        op.set("transport", Json::makeString("ray"));
        op.set("raySamples", Json::makeNumber(4));
        op.set("rayBounces", Json::makeNumber(0));
        op.set("cast3doDirectShadows", Json::makeBool(cast3do));
        Json roots = Json::makeArray();
        roots.array.push_back(Json::makeString(resRoot.string()));
        op.set("resourceRoots", std::move(roots));
        ops.array.push_back(std::move(op));
        req.set("operations", std::move(ops));
        const fs::path reqPath = root / (cast3do ? "ray_3do_on.json" : "ray_3do_off.json");
        writeTextFile(reqPath, sed_agent::toJsonString(req));
        return sed_agent::runCommand("apply", { srcSed.string(), reqPath.string(), outSed.string() });
    };

    const fs::path outOff = root / "ray_off.sed";
    const fs::path outOn = root / "ray_on.sed";
    const Json resOff = runRay(false, outOff);
    const Json resOn = runRay(true, outOn);
    check(resOff.find("ok") && resOff.find("ok")->boolean, "ray bakeLighting cast3doDirectShadows=false succeeds");
    check(resOn.find("ok") && resOn.find("ok")->boolean, "ray bakeLighting cast3doDirectShadows=true succeeds");
    check(resOn.find("bakeLightingReports")
        && resOn.find("bakeLightingReports")->array[0].find("cast3doDirectShadows")->boolean,
        "bakeLighting report records cast3doDirectShadows=true");

    // Verify 3DO column actually shadowed corner 2=(2,2,0) while leaving corner 0=(-2,-2,0) lit.
    const auto loadSed = [](const fs::path& p) -> sed::Level
    {
        const std::string raw = sed_agent::readFileBytes(p);
        auto doc = sed::assets::loadSedFileBytes(
            std::as_bytes(std::span<const char>(raw.data(), raw.size())));
        return doc.level;
    };
    const sed::Level lvlOff = loadSed(outOff);
    const sed::Level lvlOn = loadSed(outOn);
    const auto& tvOff = lvlOff.sectors[0].surfaces[0].texVertices;
    const auto& tvOn = lvlOn.sectors[0].surfaces[0].texVertices;
    check(tvOn[2].color.r < tvOff[2].color.r - 0.05f,
        "cast3doDirectShadows=true darkens floor corner behind 3DO column");
    check(std::fabs(tvOn[0].color.r - tvOff[0].color.r) < 0.02f && tvOn[0].color.r > 0.2f,
        "cast3doDirectShadows=true leaves unoccluded floor corner lit");

    // Legacy transport must refuse cast3doDirectShadows with usage exit code.
    const fs::path legacyBad = root / "legacy_bad.json";
    writeTextFile(legacyBad, R"({"operations":[{"op":"bakeLighting","transport":"legacy","cast3doDirectShadows":true}]})");
    bool legacyRefused = false;
    try
    {
        (void)sed_agent::runCommand("plan", { srcSed.string(), legacyBad.string() });
    }
    catch ( const sed_agent::AgentError& err )
    {
        legacyRefused = (err.code == sed_agent::kExitUsage);
    }
    check(legacyRefused, "bakeLighting legacy transport refuses cast3doDirectShadows");

    // Focused schemas resolve cleanly.
    const Json lmSchema = sed_agent::runCommand("schema", { "bake-lightmap-mat" });
    const Json archSchema = sed_agent::runCommand("schema", { "arch-bake" });
    check(lmSchema.find("properties") && lmSchema.find("properties")->find("cast3doDirectShadows") != nullptr
            && lmSchema.find("properties")->find("priorBackupPath") != nullptr,
        "schema bake-lightmap-mat advertises cast3doDirectShadows and priorBackupPath");
    check(archSchema.find("properties") && archSchema.find("properties")->find("profile") != nullptr,
        "schema arch-bake advertises profile");
}

void testQaRegressions(const fs::path& root)
{
    const fs::path qaDir = root / "qa_reg";
    const fs::path resRoot = qaDir / "res";
    writeFixtureAssets(resRoot);

    const sed::Level srcLevel = makeTestRoomLevel(sed::ProjectType::JKDF2, true, false);
    const fs::path srcJkl = qaDir / "room.jkl";
    {
        std::ostringstream jklOut;
        sed::assets::saveToJKL(srcLevel, jklOut);
        writeTextFile(srcJkl, jklOut.str());
    }

    auto makeBakeReq = [&](const std::string& mode, const std::vector<std::string>& roots,
                           const std::string& backupPath, const std::string& priorBackupPath,
                           const fs::path& matOutDir) -> Json
    {
        Json req = Json::makeObject();
        req.set("schemaVersion", Json::makeNumber(1));
        if ( !mode.empty() )
        {
            req.set("mode", Json::makeString(mode));
        }
        Json targets = Json::makeArray();
        Json t0 = Json::makeObject();
        t0.set("sector", Json::makeNumber(0));
        t0.set("surface", Json::makeNumber(0));
        targets.array.push_back(std::move(t0));
        req.set("targets", std::move(targets));
        req.set("overrideWidth", Json::makeNumber(32));
        req.set("overrideHeight", Json::makeNumber(32));
        req.set("raySamples", Json::makeNumber(4));
        req.set("rayBounces", Json::makeNumber(0));
        if ( !matOutDir.empty() )
        {
            req.set("matOutputDir", Json::makeString(matOutDir.string()));
        }
        if ( !backupPath.empty() )
        {
            req.set("backupPath", Json::makeString(backupPath));
        }
        if ( !priorBackupPath.empty() )
        {
            req.set("priorBackupPath", Json::makeString(priorBackupPath));
        }
        Json rArr = Json::makeArray();
        for ( const std::string& r : roots )
        {
            rArr.array.push_back(Json::makeString(r));
        }
        if ( !rArr.array.empty() )
        {
            req.set("resourceRoots", std::move(rArr));
        }
        return req;
    };

    // 1. Create-only backupPath + priorBackupPath .jkl re-bake chain + lossless restore.
    const fs::path bak1 = qaDir / "bake1.sbak";
    const fs::path jklBaked1 = qaDir / "room_baked1.jkl";
    const fs::path req1Path = qaDir / "req1.json";
    writeTextFile(req1Path, sed_agent::toJsonString(
        makeBakeReq("apply", { resRoot.string() }, bak1.string(), "", qaDir / "mats1")));
    const Json res1 = sed_agent::runCommand(
        "bake-lightmap-mat", { srcJkl.string(), req1Path.string(), jklBaked1.string() });
    check(res1.find("ok") && res1.find("ok")->boolean && fs::exists(bak1),
        "JKL lightmap bake creates fresh backupPath .sbak");
    const std::string bak1OriginalBytes = sed_agent::readFileBytes(bak1);

    // Reusing existing backupPath MUST refuse with kExitConflict and NEVER delete or overwrite bak1!
    const fs::path jklConflict = qaDir / "room_conflict.jkl";
    const fs::path reqConflictPath = qaDir / "req_conflict.json";
    writeTextFile(reqConflictPath, sed_agent::toJsonString(
        makeBakeReq("apply", { resRoot.string() }, bak1.string(), "", qaDir / "mats_conflict")));
    bool bakConflictRefused = false;
    try
    {
        (void)sed_agent::runCommand(
            "bake-lightmap-mat", { jklBaked1.string(), reqConflictPath.string(), jklConflict.string() });
    }
    catch ( const sed_agent::AgentError& err )
    {
        bakConflictRefused = (err.code == sed_agent::kExitConflict && err.errorCode == "outputExists");
    }
    check(bakConflictRefused && !fs::exists(jklConflict)
            && fs::exists(bak1) && sed_agent::readFileBytes(bak1) == bak1OriginalBytes,
        "existing backupPath refuses with kExitConflict and preserves prior .sbak bytes untouched");

    // Unrelated existing file at backupPath MUST refuse and NEVER be unlinked or modified!
    const fs::path importantTxt = qaDir / "important.txt";
    writeTextFile(importantTxt, "do not delete this user file");
    const fs::path jklConflict2 = qaDir / "room_conflict2.jkl";
    const fs::path reqConflict2Path = qaDir / "req_conflict2.json";
    writeTextFile(reqConflict2Path, sed_agent::toJsonString(
        makeBakeReq("apply", { resRoot.string() }, importantTxt.string(), "", qaDir / "mats_conflict2")));
    bool unrelatedRefused = false;
    try
    {
        (void)sed_agent::runCommand(
            "bake-lightmap-mat", { srcJkl.string(), reqConflict2Path.string(), jklConflict2.string() });
    }
    catch ( const sed_agent::AgentError& err )
    {
        unrelatedRefused = (err.code == sed_agent::kExitConflict && err.errorCode == "outputExists");
    }
    check(unrelatedRefused && !fs::exists(jklConflict2)
            && fs::exists(importantTxt) && sed_agent::readFileBytes(importantTxt) == "do not delete this user file",
        "unrelated existing file at backupPath refuses with kExitConflict and stays intact");

    // backupPath matching outputPath MUST refuse before writing anything.
    const fs::path samePath = qaDir / "same_out_bak.jkl";
    const fs::path reqSamePath = qaDir / "req_same.json";
    writeTextFile(reqSamePath, sed_agent::toJsonString(
        makeBakeReq("apply", { resRoot.string() }, samePath.string(), "", qaDir / "mats_same")));
    bool sameRefused = false;
    try
    {
        (void)sed_agent::runCommand(
            "bake-lightmap-mat", { srcJkl.string(), reqSamePath.string(), samePath.string() });
    }
    catch ( const sed_agent::AgentError& err )
    {
        sameRefused = (err.code == sed_agent::kExitConflict && err.errorCode == "outputExists");
    }
    check(sameRefused && !fs::exists(samePath),
        "backupPath equal to output path refuses before writing");

    // Chained JKL re-bake using read-only priorBackupPath + fresh backupPath -> lossless restore!
    const fs::path bak2 = qaDir / "bake2.sbak";
    const fs::path jklBaked2 = qaDir / "room_baked2.jkl";
    const fs::path req2Path = qaDir / "req2.json";
    writeTextFile(req2Path, sed_agent::toJsonString(
        makeBakeReq("apply", { resRoot.string() }, bak2.string(), bak1.string(), qaDir / "mats2")));
    const Json res2 = sed_agent::runCommand(
        "bake-lightmap-mat", { jklBaked1.string(), req2Path.string(), jklBaked2.string() });
    check(res2.find("ok") && res2.find("ok")->boolean && fs::exists(bak2)
            && res2.find("surfaces") && res2.find("surfaces")->array[0].find("originalMaterial")->str == "floor.mat",
        "JKL re-bake with priorBackupPath preserves original base material provenance");

    const fs::path jklRestored = qaDir / "room_restored.jkl";
    const fs::path reqRestorePath = qaDir / "req_restore.json";
    {
        Json rReq = Json::makeObject();
        rReq.set("schemaVersion", Json::makeNumber(1));
        rReq.set("backupPath", Json::makeString(bak2.string()));
        writeTextFile(reqRestorePath, sed_agent::toJsonString(rReq));
    }
    const Json resRestore = sed_agent::runCommand(
        "bake-lightmap-mat", { jklBaked2.string(), reqRestorePath.string(), jklRestored.string(), "--restore" });
    check(resRestore.find("ok") && resRestore.find("ok")->boolean
            && resRestore.find("restoredCount")->number == 1.0 && fs::exists(jklRestored),
        "JKL --restore using backupPath from re-bake chain succeeds");
    {
        const std::string text = sed_agent::readFileBytes(jklRestored);
        std::istringstream in(text);
        const sed::Level restoredLvl = sed::assets::loadFromJKL(in);
        check(restoredLvl.sectors[0].surfaces[0].material == "floor.mat"
                && std::fabs(restoredLvl.sectors[0].surfaces[0].texVertices[1].u - 64.0f) < 1e-3f,
            "restored JKL recovers original floor.mat and pre-bake UVs");
    }

    // 2. Missing base MAT warns explicitly; corrupt/unparseable base MAT refuses atomically.
    const fs::path reqMissingMat = qaDir / "req_missing_mat.json";
    writeTextFile(reqMissingMat, sed_agent::toJsonString(
        makeBakeReq("plan", {}, "", "", {})));
    const Json missingMatRes = sed_agent::runCommand(
        "bake-lightmap-mat", { srcJkl.string(), reqMissingMat.string() });
    bool sawMissingWarning = false;
    if ( const Json* warns = missingMatRes.find("warnings"); warns && warns->type == Json::Type::Array )
    {
        for ( const Json& w : warns->array )
        {
            if ( w.type == Json::Type::String && w.str.find("floor.mat") != std::string::npos )
            {
                sawMissingWarning = true;
            }
        }
    }
    check(missingMatRes.find("ok") && missingMatRes.find("ok")->boolean && sawMissingWarning,
        "missing base MAT in resourceRoots records an explicit warning naming floor.mat");

    const fs::path badRes = qaDir / "bad_res";
    writeTextFile(badRes / "mat" / "floor.mat", "NOT_A_VALID_MAT_BINARY");
    const fs::path reqBadMat = qaDir / "req_bad_mat.json";
    writeTextFile(reqBadMat, sed_agent::toJsonString(
        makeBakeReq("plan", { badRes.string() }, "", "", {})));
    bool badMatRefused = false;
    try
    {
        (void)sed_agent::runCommand("bake-lightmap-mat", { srcJkl.string(), reqBadMat.string() });
    }
    catch ( const sed_agent::AgentError& err )
    {
        badMatRefused = (err.code == sed_agent::kExitRefusal && err.errorCode == "lightmapBaseMaterialDecodeFailed");
    }
    check(badMatRefused, "corrupt base MAT refuses with lightmapBaseMaterialDecodeFailed instead of silent grey");

    // 3. CLI mode vs [new-output] contradiction checks.
    const fs::path reqApplyOnly = qaDir / "req_apply_no_out.json";
    writeTextFile(reqApplyOnly, sed_agent::toJsonString(
        makeBakeReq("apply", { resRoot.string() }, "", "", {})));
    bool applyNoOutRefused = false;
    try
    {
        (void)sed_agent::runCommand("bake-lightmap-mat", { srcJkl.string(), reqApplyOnly.string() });
    }
    catch ( const sed_agent::AgentError& err )
    {
        applyNoOutRefused = (err.code == sed_agent::kExitUsage);
    }
    check(applyNoOutRefused, "mode='apply' without output path refuses with kExitUsage");

    const fs::path reqPlanWithOut = qaDir / "req_plan_with_out.json";
    const fs::path mustNotExist = qaDir / "plan_must_not_exist.jkl";
    writeTextFile(reqPlanWithOut, sed_agent::toJsonString(
        makeBakeReq("plan", { resRoot.string() }, "", "", {})));
    bool planWithOutRefused = false;
    try
    {
        (void)sed_agent::runCommand(
            "bake-lightmap-mat", { srcJkl.string(), reqPlanWithOut.string(), mustNotExist.string() });
    }
    catch ( const sed_agent::AgentError& err )
    {
        planWithOutRefused = (err.code == sed_agent::kExitUsage);
    }
    check(planWithOutRefused && !fs::exists(mustNotExist),
        "mode='plan' with output path refuses with kExitUsage and creates no file");

    bool restoreConflictRefused = false;
    try
    {
        (void)sed_agent::runCommand(
            "bake-lightmap-mat", { srcJkl.string(), reqApplyOnly.string(), mustNotExist.string(), "--restore" });
    }
    catch ( const sed_agent::AgentError& err )
    {
        restoreConflictRefused = (err.code == sed_agent::kExitUsage);
    }
    check(restoreConflictRefused && !fs::exists(mustNotExist),
        "--restore with explicit mode='apply' refuses with kExitUsage");
}

} // namespace

int main()
{
    try
    {
        const TempDir dir;
        testBakeLightmapMatCliRoundTrip(dir.path);
        testArchBakeCommand(dir.path);
        testRayBakeCast3doDirectShadowsOption(dir.path);
        testQaRegressions(dir.path);
    }
    catch ( const sed_agent::AgentError& err )
    {
        check(false, "unexpected AgentError: " + err.errorCode + ": " + err.message);
    }
    catch ( const std::exception& ex )
    {
        check(false, std::string("unexpected exception: ") + ex.what());
    }
    std::cout << "lightmap_bake_command_tests failures=" << g_failures << '\n';
    return g_failures == 0 ? 0 : 1;
}
