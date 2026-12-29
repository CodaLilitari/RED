// MATs over 256 pixels: the original games count every pixel of a side as one texture unit, while
// OpenJKDF2, OpenJedaii and JKWeb cover it with at most 256. These tests hold RED's software views and
// checks to the rule of the engine that was asked for.

#include "sed/assets/3do.hpp"
#include "sed/assets/gltf_level_export.hpp"
#include "sed/assets/mat_units.hpp"
#include "sed/assets/mat_write.hpp"
#include "sed/assets/png.hpp"
#include "sed/assets/resource_locator.hpp"
#include "sed/assets/tpl.hpp"
#include "sed/level/engine_profile.hpp"
#include "sed/level/sky_panorama_tools.hpp"
#include "sed/render/snapshot_things.hpp"
#include "sed/render/software_snapshot.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace
{

using namespace sed;
using assets::MatUnitRule;

int gFailures = 0;

void check(const bool condition, const std::string& message)
{
    if ( !condition )
    {
        ++gFailures;
        std::cerr << "FAIL: " << message << '\n';
    }
}

/** Four plain quarters: R G over B W. One copy reads R G / B W, four copies repeat that twice each way. */
render::SnapshotMaterial quarters(const int width, const int height)
{
    render::SnapshotMaterial material{};
    material.trueColor = true;
    material.image.width = width;
    material.image.height = height;
    material.image.rgba.resize(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4u, 255u);
    for ( int y = 0; y < height; ++y )
    {
        for ( int x = 0; x < width; ++x )
        {
            const bool right = x >= width / 2;
            const bool low = y >= height / 2;
            auto* texel = &material.image.rgba[(static_cast<std::size_t>(y) * static_cast<std::size_t>(width)
                + static_cast<std::size_t>(x)) * 4u];
            texel[0] = right == low ? 255u : 0u;
            texel[1] = right ? 255u : 0u;
            texel[2] = low ? 255u : 0u;
        }
    }
    return material;
}

char colourName(const std::uint8_t* rgb)
{
    if ( rgb[0] > 200 && rgb[1] > 200 && rgb[2] > 200 ) return 'W';
    if ( rgb[0] > 200 && rgb[1] < 50 && rgb[2] < 50 ) return 'R';
    if ( rgb[0] < 50 && rgb[1] > 200 && rgb[2] < 50 ) return 'G';
    if ( rgb[0] < 50 && rgb[1] < 50 && rgb[2] > 200 ) return 'B';
    return '.';
}

/** The image as rows of colour letters separated by '/'. */
std::string letters(const std::vector<std::uint8_t>& png)
{
    const auto image = assets::decodePng(std::as_bytes(std::span(png.data(), png.size())));
    std::string out;
    for ( int y = 0; y < image.height; ++y )
    {
        if ( y != 0 ) out += '/';
        for ( int x = 0; x < image.width; ++x )
        {
            out += colourName(&image.rgba[(static_cast<std::size_t>(y) * static_cast<std::size_t>(image.width)
                + static_cast<std::size_t>(x)) * 4u]);
        }
    }
    return out;
}

/** A 2x2 wall at y = 2 whose corners run from 0 to (u, v), U to the viewer's right and V down. */
Sector wallSector(const float u, const float v)
{
    Sector sector{};
    sector.ambient = ColorF{ 1.0f, 1.0f, 1.0f };
    sector.vertices = { Vertex{ -1, 2, -1 }, Vertex{ -1, 2, 1 }, Vertex{ 1, 2, 1 }, Vertex{ 1, 2, -1 } };
    Surface wall{};
    wall.geo = 4;
    wall.material = "quarters.mat";
    wall.normal = TVector{ 0, -1, 0 };
    wall.vertices = { 0, 1, 2, 3 };
    wall.texVertices = { TexVertex{ 0, v }, TexVertex{ 0, 0 }, TexVertex{ u, 0 }, TexVertex{ u, v } };
    sector.surfaces = { wall };
    return sector;
}

render::SoftwareSnapshotOptions wallView(const MatUnitRule rule, const bool droidWorksEnhanced = false)
{
    render::SoftwareSnapshotOptions options{};
    options.width = 4;
    options.height = 4;
    options.fullbright = true;
    options.camera.position = TVector{ 0, -3, 0 };
    options.camera.target = TVector{ 0, 2, 0 };
    options.camera.orthographic = true;
    options.camera.orthographicHeight = 2.0;
    options.matUnitRule = rule;
    options.droidWorksEnhanced = droidWorksEnhanced;
    return options;
}

std::string wallLetters(const Level& level, const render::SnapshotMaterial& material, const MatUnitRule rule,
    const std::span<const render::SnapshotGeometry> things = {}, const bool droidWorksEnhanced = false)
{
    const render::SnapshotMaterialResolver resolver =
        [&](const std::string_view name) -> const render::SnapshotMaterial*
    {
        return name == "quarters.mat" ? &material : nullptr;
    };
    return letters(render::renderSoftwareSnapshot(level, resolver, wallView(rule, droidWorksEnhanced), things).png);
}

constexpr std::string_view kOneCopy = "RRGG/RRGG/BBWW/BBWW";
constexpr std::string_view kFourCopies = "RGRG/BWBW/RGRG/BWBW";
constexpr std::string_view kTwoAcross = "RGRG/RGRG/BWBW/BWBW";
constexpr std::string_view kTwoDown = "RRGG/BBWW/RRGG/BBWW";

void testUnits()
{
    for ( const std::int32_t side : { 1, 8, 64, 255, 256 } )
    {
        for ( const MatUnitRule rule : { MatUnitRule::perPixel, MatUnitRule::atMost256 } )
        {
            check(assets::matUnits(side, rule) == side && assets::matPixelsPerUnit(side, rule) == 1.0,
                "a side of " + std::to_string(side) + " pixels measures alike in every engine");
        }
    }
    for ( const std::int32_t side : { 512, 1024, 2048 } )
    {
        check(assets::matUnits(side, MatUnitRule::perPixel) == side
                && assets::matPixelsPerUnit(side, MatUnitRule::perPixel) == 1.0,
            "the original game counts every pixel of " + std::to_string(side));
        check(assets::matUnits(side, MatUnitRule::atMost256) == 256
                && assets::matPixelsPerUnit(side, MatUnitRule::atMost256) == side / 256.0,
            "OpenJKDF2 covers " + std::to_string(side) + " pixels with 256 units");
    }
    check(assets::matPixelsPerUnit(0, MatUnitRule::atMost256) == 1.0, "a picture without a size keeps its coordinates");
}

void testEngineProfiles()
{
    using level::EngineProfileId;
    const auto rule = [](const EngineProfileId id) { return level::engineProfileSpec(id).matUnitRule; };
    check(rule(EngineProfileId::RetailJk) == MatUnitRule::perPixel
            && rule(EngineProfileId::RetailMots) == MatUnitRule::perPixel,
        "the original games count every pixel");
    check(rule(EngineProfileId::OpenJkdf2MotsFixes) == MatUnitRule::atMost256
            && rule(EngineProfileId::JkWeb) == MatUnitRule::atMost256,
        "OpenJedaii and JKWeb cover a side with at most 256 units");
}

void testWorldWalls()
{
    Level level{};
    level.uvCoordinateSpace = UvCoordinateSpace::TexturePixels;
    level.sectors = { wallSector(512, 512) };
    const auto big = quarters(512, 512);
    check(wallLetters(level, big, MatUnitRule::perPixel) == kOneCopy,
        "the original game shows a 512 MAT once over 512 units");
    check(wallLetters(level, big, MatUnitRule::atMost256) == kFourCopies,
        "OpenJKDF2 repeats a 512 MAT after 256 units each way");

    level.uvCoordinateSpace = UvCoordinateSpace::Normalized;
    level.sectors = { wallSector(1, 1) };
    check(wallLetters(level, big, MatUnitRule::perPixel) == kOneCopy,
        "one whole UV unit is one 512 MAT in the original game");
    check(wallLetters(level, big, MatUnitRule::atMost256) == kFourCopies,
        "one whole UV unit of a 512 MAT is two copies each way in OpenJKDF2");
    check(wallLetters(level, quarters(256, 256), MatUnitRule::atMost256) == kOneCopy
            && wallLetters(level, quarters(64, 32), MatUnitRule::atMost256) == kOneCopy,
        "MATs up to 256 pixels keep their size under both rules");
    check(wallLetters(level, quarters(512, 256), MatUnitRule::atMost256) == kTwoAcross,
        "a wide MAT repeats across only");
    check(wallLetters(level, quarters(128, 512), MatUnitRule::atMost256) == kTwoDown,
        "a tall MAT repeats downwards only");

    for ( const ProjectType ruled : { ProjectType::JKDF2, ProjectType::MOTS } )
    {
        level.kind = ruled;
        check(level::matUnitsDependOnEngine(ruled)
                && level::matUnitRuleFor(ruled, MatUnitRule::atMost256) == MatUnitRule::atMost256
                && level::matUnitRuleFor(ruled, MatUnitRule::perPixel) == MatUnitRule::perPixel
                && wallLetters(level, big, MatUnitRule::atMost256) == kFourCopies,
            "JK and MotS levels follow the rule");
        check(level::matUnitRuleFor(ruled, MatUnitRule::perPixel, true) == MatUnitRule::perPixel
                && wallLetters(level, big, MatUnitRule::perPixel, {}, true) == kOneCopy,
            "DroidWorks' enhanced mode changes nothing in JK and MotS");
    }
    // IJIM stores whole pictures. DroidWorks is drawn in software, which counts every pixel, unless its enhanced mode
    // is asked for by name.
    for ( const ProjectType fixed : { ProjectType::IJIM, ProjectType::DroidWorks } )
    {
        level.kind = fixed;
        check(!level::matUnitsDependOnEngine(fixed)
                && level::matUnitRuleFor(fixed, MatUnitRule::atMost256) == MatUnitRule::perPixel
                && wallLetters(level, big, MatUnitRule::atMost256) == kOneCopy,
            "Infernal Machine and DroidWorks levels have one size in every engine");
    }
    for ( const MatUnitRule rule : { MatUnitRule::perPixel, MatUnitRule::atMost256 } )
    {
        check(level::matUnitRuleFor(ProjectType::DroidWorks, rule, true) == MatUnitRule::atMost256
                && wallLetters(level, big, rule, {}, true) == kFourCopies,
            "OpenJedaii's enhanced mode repeats a 512 MAT after 256 units in DroidWorks");
        check(level::matUnitRuleFor(ProjectType::IJIM, rule, true) == MatUnitRule::perPixel,
            "Infernal Machine has no such mode");
    }
    check(wallLetters(level, quarters(256, 256), MatUnitRule::perPixel, {}, true) == kOneCopy,
        "MATs up to 256 pixels look the same in the enhanced mode");
    level.uvCoordinateSpace = UvCoordinateSpace::TexturePixels;
    level.sectors = { wallSector(512, 512) };
    check(wallLetters(level, big, MatUnitRule::atMost256) == kOneCopy
            && wallLetters(level, big, MatUnitRule::perPixel, {}, true) == kFourCopies,
        "a DroidWorks wall in texture units shows a 512 MAT once over 512 units, or after 256 in the enhanced mode");
}

/** An empty bright room with one Thing two JKU in front of the camera. */
Level oneThing(const std::string& parameter, const std::string& resource)
{
    Level level{};
    level.kind = ProjectType::JKDF2;
    Sector room{};
    room.ambient = ColorF{ 1.0f, 1.0f, 1.0f };
    level.sectors = { room };
    Thing thing{};
    thing.sector = 0;
    thing.y = 2.0;
    TplValue value{};
    value.name = parameter;
    value.type = ValueType::str;
    value.stringValue = resource;
    thing.values = { value };
    level.things = { thing };
    return level;
}

/** The wall as a model file: 3DO 2.1 stores texture units, 3DO 2.3 whole pictures. */
std::string wallModelFile(const double version, const float corner)
{
    const Sector wall = wallSector(corner, corner);
    assets::Model3do source{};
    source.version = version;
    source.radius = 2.0;
    source.hierarchyTransformsApplied = false;
    source.materials = { "quarters.mat" };
    assets::Model3doMesh mesh{};
    mesh.name = "wall";
    mesh.geo = 4;
    assets::Model3doFace face{};
    face.material = 0;
    face.geo = 4;
    for ( std::size_t i = 0; i < 4; ++i )
    {
        const Vertex& vertex = wall.vertices[i];
        const TexVertex& uv = wall.surfaces[0].texVertices[i];
        mesh.vertices.push_back({ vertex.x, 0.0, vertex.z });
        mesh.texVertices.push_back({ uv.u, uv.v });
        face.vertices.push_back(static_cast<std::int32_t>(i));
        face.texVertices.push_back(static_cast<std::int32_t>(i));
    }
    mesh.faces = { face };
    source.meshes = { mesh };
    assets::Model3doNode node{};
    node.name = "wall";
    node.mesh = 0;
    source.nodes = { node };
    return assets::saveTo3DO(source);
}

void testThings()
{
    Level empty{};
    empty.kind = ProjectType::JKDF2;
    const auto big = quarters(512, 512);

    render::SnapshotGeometry model{};
    model.sector = wallSector(512, 512);
    model.uvCoordinateSpace = UvCoordinateSpace::TexturePixels;
    check(wallLetters(empty, big, MatUnitRule::perPixel, std::span(&model, 1)) == kOneCopy
            && wallLetters(empty, big, MatUnitRule::atMost256, std::span(&model, 1)) == kFourCopies,
        "a classic 3DO's skin follows the rule");
    empty.kind = ProjectType::DroidWorks;
    check(wallLetters(empty, big, MatUnitRule::atMost256, std::span(&model, 1)) == kOneCopy,
        "a classic 3DO's skin keeps its size in DroidWorks");
    check(wallLetters(empty, big, MatUnitRule::perPixel, std::span(&model, 1), true) == kFourCopies,
        "and follows its enhanced mode");
    empty.kind = ProjectType::JKDF2;

    const auto wallModel = [&](const double version, const float corner)
    {
        const Level level = oneThing("model3d", "wall.3do");
        const std::string text = wallModelFile(version, corner);
        const auto scene = render::prepareSnapshotThings(level, wallView(MatUnitRule::atMost256).camera,
            [&](const std::string_view) -> std::optional<std::string_view> { return text; });
        check(scene.models == 1 && scene.geometry.size() == 1, "the wall model is drawn");
        return wallLetters(level, big, MatUnitRule::perPixel, scene.geometry) + ' '
            + wallLetters(level, big, MatUnitRule::atMost256, scene.geometry);
    };
    const std::string twoSizes = std::string(kOneCopy) + ' ' + std::string(kFourCopies);
    const std::string oneSize = std::string(kOneCopy) + ' ' + std::string(kOneCopy);
    check(wallModel(2.1, 512) == twoSizes, "a 3DO 2.1 file follows the rule");
    check(wallModel(2.3, 1) == oneSize, "a 3DO 2.3 file stores whole pictures and ignores the rule");

    const Level spriteLevel = oneThing("sprite", "card.spr");
    const auto scene = render::prepareSnapshotThings(spriteLevel, wallView(MatUnitRule::atMost256).camera,
        [](const std::string_view) -> std::optional<std::string_view>
        {
            return std::string_view("quarters.mat 0 2.0 2.0 4 0 0 0.0 0.0 0.0 0.0\n");
        });
    check(scene.sprites == 1 && scene.geometry.size() == 1 && scene.geometry[0].wholePicture,
        "a sprite card is marked as one whole picture");
    const std::string small = wallLetters(spriteLevel, quarters(256, 256), MatUnitRule::atMost256, scene.geometry);
    check(small.find('.') == std::string::npos
            && wallLetters(spriteLevel, big, MatUnitRule::perPixel, scene.geometry) == small
            && wallLetters(spriteLevel, big, MatUnitRule::atMost256, scene.geometry) == small,
        "a sprite shows a 512 MAT once under both rules");
}

void testIndexedProfileKeepsItsOwnRule()
{
    Level level{};
    level.kind = ProjectType::JKDF2;
    level.sectors = { wallSector(1, 1) };
    auto options = wallView(MatUnitRule::atMost256);
    options.indexed8bit = true;
    options.indexedColormaps.resize(1);
    bool refused = false;
    try
    {
        (void)render::renderSoftwareSnapshot(level, {}, options);
    }
    catch ( const std::exception& error )
    {
        refused = std::string_view(error.what()).find("indexed8bit counts every pixel") != std::string_view::npos;
    }
    check(refused, "the 8-bit profile is the original renderer and refuses the other rule");
}

/** Copies of the picture across and down one exported mesh, read from the scene's own texture coordinates. */
std::string exportedCopies(const std::vector<std::uint8_t>& glb, const std::string_view mesh)
{
    const auto word = [&](const std::size_t at)
    {
        return std::uint32_t{ glb.at(at) } | std::uint32_t{ glb.at(at + 1) } << 8u
            | std::uint32_t{ glb.at(at + 2) } << 16u | std::uint32_t{ glb.at(at + 3) } << 24u;
    };
    const std::size_t jsonSize = word(12);
    const std::string json(glb.begin() + 20, glb.begin() + 20 + static_cast<std::ptrdiff_t>(jsonSize));
    const std::size_t binary = 20 + jsonSize + 8;
    const auto numberAfter = [&](const std::string_view key, const std::size_t from) -> std::size_t
    {
        const std::size_t at = json.find(key, from);
        if ( at == std::string::npos ) throw std::runtime_error("missing " + std::string(key));
        return static_cast<std::size_t>(std::strtoull(json.c_str() + at + key.size(), nullptr, 10));
    };
    // Accessors and buffer views are flat lists of objects, so the n-th one starts at the n-th brace.
    const auto row = [&](const std::string_view list, const std::size_t index)
    {
        std::size_t at = json.find(list);
        for ( std::size_t i = 0; at != std::string::npos && i <= index; ++i ) at = json.find('{', at + 1);
        return at;
    };
    const std::size_t meshAt = json.find("\"name\":\"" + std::string(mesh), json.find("\"meshes\":["));
    if ( meshAt == std::string::npos ) return "no mesh";
    const std::size_t accessor = row("\"accessors\":[", numberAfter("\"TEXCOORD_0\":", meshAt));
    const std::size_t view = row("\"bufferViews\":[", numberAfter("\"bufferView\":", accessor));
    const std::size_t data = binary + numberAfter("\"byteOffset\":", view);
    float most[2]{};
    for ( std::size_t i = 0; i < numberAfter("\"count\":", accessor) * 2; ++i )
    {
        const std::uint32_t bits = word(data + (i * 4));
        float value = 0;
        std::memcpy(&value, &bits, sizeof(value));
        most[i % 2] = std::max(most[i % 2], value);
    }
    return std::to_string(static_cast<int>(most[0] * 100)) + '%' + std::to_string(static_cast<int>(most[1] * 100));
}

void testSceneExport()
{
    const auto root = std::filesystem::temp_directory_path() / "red-mat-unit-rule-scene";
    std::filesystem::remove_all(root);
    const auto put = [&](const std::filesystem::path& name, const std::string& contents)
    {
        std::filesystem::create_directories((root / name).parent_path());
        std::ofstream(root / name, std::ios::binary).write(contents.data(), static_cast<std::streamsize>(contents.size()));
    };
    const auto picture = [](const int width, const int height)
    {
        const auto source = quarters(width, height);
        return assets::buildRgb565Mat({ { width, height, source.image.rgba } }).bytes;
    };
    put("mat/quarters.mat", picture(512, 1024));
    put("mat/small.mat", picture(256, 64));
    put("3do/classic.3do", wallModelFile(2.1, 512));
    put("3do/whole.3do", wallModelFile(2.3, 1));
    {
        assets::ResourceLocator resources;
        resources.addRoot(root);
        const auto exported = [&](const Level& level, const MatUnitRule rule, const std::string_view mesh,
            const bool droidWorksEnhanced = false)
        {
            assets::GlbLevelExportOptions options{};
            options.matUnitRule = rule;
            options.droidWorksEnhanced = droidWorksEnhanced;
            const auto glb = assets::exportLevelSceneToGlb(level, nullptr, &resources, options);
            return glb ? exportedCopies(glb.value(), mesh) : glb.error();
        };
        const auto both = [&](const Level& level, const std::string_view mesh)
        {
            return exported(level, MatUnitRule::perPixel, mesh) + ' ' + exported(level, MatUnitRule::atMost256, mesh);
        };
        Level level{};
        level.uvCoordinateSpace = UvCoordinateSpace::Normalized;
        level.sectors = { wallSector(1, 1) };
        std::string found = both(level, "world");
        check(found == "100%100 200%400", "an exported normalized wall shows the copies the engine shows: " + found);
        level.uvCoordinateSpace = UvCoordinateSpace::TexturePixels;
        level.sectors = { wallSector(512, 512) };
        found = both(level, "world");
        check(found == "100%50 200%200", "an exported wall in texture units follows the rule: " + found);
        level.uvCoordinateSpace = UvCoordinateSpace::Normalized;
        level.sectors = { wallSector(1, 1) };
        level.sectors[0].surfaces[0].material = "small.mat";
        found = both(level, "world");
        check(found == "100%100 100%100", "a MAT up to 256 pixels exports alike under both rules: " + found);
        level.sectors[0].surfaces[0].material = "quarters.mat";
        level.kind = ProjectType::IJIM;
        found = both(level, "world");
        check(found == "100%100 100%100", "an exported Infernal Machine wall keeps whole pictures: " + found);
        level.kind = ProjectType::DroidWorks;
        found = both(level, "world");
        check(found == "100%100 100%100", "an exported DroidWorks wall has one size: " + found);
        found = exported(level, MatUnitRule::perPixel, "world", true);
        check(found == "200%400", "an exported DroidWorks wall shows the copies of the enhanced mode: " + found);

        found = both(oneThing("model3d", "classic.3do"), "thing_0");
        check(found == "100%50 200%200", "an exported classic 3DO follows the rule: " + found);
        found = both(oneThing("model3d", "whole.3do"), "thing_0");
        check(found == "100%100 100%100", "an exported 3DO 2.3 keeps whole pictures: " + found);
        check(assets::GlbLevelExportOptions{}.matUnitRule == MatUnitRule::perPixel
                && !assets::GlbLevelExportOptions{}.droidWorksEnhanced
                && !render::SoftwareSnapshotOptions{}.droidWorksEnhanced,
            "an export that names no engine keeps the original game's size");
    }
    std::filesystem::remove_all(root);
}

/** A closed room whose far wall shows the horizon and whose roof shows the ceiling sky. */
Level skyRoom()
{
    Level level{};
    level.kind = ProjectType::JKDF2;
    level.header.horizonSky.distance = 512.0;
    level.header.horizonSky.pixelsPerRev = 256.0;
    level.header.ceilingSky.height = 2.0;
    Sector room = wallSector(1, 1);
    room.surfaces[0].surfaceFlags = SF_SkyHorizon;
    level.sectors = { room };
    return level;
}

void testSky()
{
    const auto far = quarters(512, 512);
    const auto near = quarters(256, 256);
    const auto shown = [](const Level& level, const render::SnapshotMaterial& material, const MatUnitRule rule,
        const bool droidWorksEnhanced = false)
    {
        render::SoftwareSnapshotOptions options{};
        options.width = 16;
        options.height = 16;
        options.fullbright = true;
        options.camera.position = TVector{ 0, 0, 0 };
        options.camera.target = TVector{ 0, 2, 0 };
        options.camera.fieldOfViewDegrees = 50.0;
        options.matUnitRule = rule;
        options.droidWorksEnhanced = droidWorksEnhanced;
        const auto resolver = [&](const std::string_view) { return &material; };
        return letters(sed::level::renderSkyPreviewImage(level, resolver, options).png);
    };
    const Level horizon = skyRoom();
    const std::string usual = shown(horizon, near, MatUnitRule::atMost256);
    check(usual.find('.') == std::string::npos && shown(horizon, far, MatUnitRule::atMost256) == usual,
        "a 512 horizon covers the same angle as a 256 one in OpenJKDF2");
    check(shown(horizon, far, MatUnitRule::perPixel) != usual, "the original game spreads a 512 horizon over 512 units");

    Level wall = horizon;
    wall.uvCoordinateSpace = UvCoordinateSpace::Normalized;
    wall.sectors[0].surfaces[0].surfaceFlags = 0;
    Level twice = wall;
    for ( auto& corner : twice.sectors[0].surfaces[0].texVertices )
    {
        corner.u *= 2.0f;
        corner.v *= 2.0f;
    }
    check(shown(wall, far, MatUnitRule::atMost256) == shown(twice, near, MatUnitRule::atMost256)
            && shown(wall, far, MatUnitRule::perPixel) == shown(wall, near, MatUnitRule::perPixel),
        "ordinary walls in the sky preview follow the rule");
    wall.kind = twice.kind = ProjectType::DroidWorks;
    check(shown(wall, far, MatUnitRule::atMost256) == shown(wall, near, MatUnitRule::perPixel)
            && shown(wall, far, MatUnitRule::perPixel, true) == shown(twice, near, MatUnitRule::perPixel),
        "and the enhanced mode of DroidWorks");
}

void testHorizonTurn()
{
    assets::RgbaImage image{ 512, 256, std::vector<std::uint8_t>(512u * 256u * 4u, 90u) };
    const std::string mat = assets::buildRgb565Mat({ image }).bytes;
    assets::ResourceLocator resources;
    resources.setPrimaryResourceOverride("sky.mat", [&]
    {
        const auto bytes = std::as_bytes(std::span(mat));
        return std::vector<std::byte>(bytes.begin(), bytes.end());
    });
    Level level = skyRoom();
    level.sectors[0].surfaces[0].material = "sky.mat";
    const auto mismatch = [&](const double pixelsPerRev, const level::EngineProfileId profile) -> std::string
    {
        level.header.horizonSky.pixelsPerRev = pixelsPerRev;
        for ( const auto& issue : level::levelValidateSkyConfiguration(level, &resources, profile) )
        {
            if ( issue.code == "horizon_sky_pixels_per_rev_mismatch" ) return issue.message;
        }
        return {};
    };
    using level::EngineProfileId;
    check(mismatch(256.0, EngineProfileId::OpenJkdf2MotsFixes).empty()
            && mismatch(256.0, EngineProfileId::JkWeb).empty(),
        "256 units carry a 512 horizon round once in OpenJedaii and JKWeb");
    const std::string twice = mismatch(512.0, EngineProfileId::OpenJkdf2MotsFixes);
    check(twice.find("sky.mat") != std::string::npos && twice.find("256 units") != std::string::npos,
        "512 units per turn show a 512 horizon twice there, and the message names its 256 units: " + twice);
    level.kind = ProjectType::DroidWorks;
    const std::string droidWorks = mismatch(256.0, EngineProfileId::OpenJkdf2MotsFixes);
    check(mismatch(512.0, EngineProfileId::OpenJkdf2MotsFixes).empty() && !droidWorks.empty()
            && droidWorks.find("units") == std::string::npos,
        "a 512 horizon takes 512 units per turn in DroidWorks: " + droidWorks);
}

} // namespace

int main()
{
    testUnits();
    testEngineProfiles();
    testWorldWalls();
    testThings();
    testSceneExport();
    testIndexedProfileKeepsItsOwnRule();
    testSky();
    testHorizonTurn();
    if ( gFailures != 0 )
    {
        std::cerr << gFailures << " failure(s)\n";
        return 1;
    }
    std::cout << "mat unit rule: ok\n";
    return 0;
}
