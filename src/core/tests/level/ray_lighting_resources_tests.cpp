#include "../assets/resource_locator_test_fixtures.hpp"
#include "sed/assets/3do.hpp"
#include "sed/assets/mat_write.hpp"
#include "sed/assets/tpl.hpp"
#include "sed/level/ray_lighting_resources.hpp"

#include <sstream>

#include <cmath>
#include <cstring>
#include <iostream>
#include <stdexcept>

namespace
{
void check(bool ok, const char* message)
{
    if ( !ok )
    {
        throw std::runtime_error(message);
    }
}
template <class Function> void refused(Function&& work, const char* expected)
{
    try
    {
        work();
    }
    catch ( const std::runtime_error& error )
    {
        if ( std::string_view(error.what()).find(expected) != std::string_view::npos )
        {
            return;
        }
        throw;
    }
    throw std::runtime_error(std::string("expected refusal: ") + expected);
}

void staticModel()
{
    using namespace sed;
    using namespace sed::level;
    Level level;
    level.sectors.resize(3);
    for ( auto& sector : level.sectors )
    {
        sector.vertices.resize(2);
        sector.vertices[0].x = -5;
        sector.vertices[0].y = -5;
        sector.vertices[0].z = -5;
        sector.vertices[1].x = 5;
        sector.vertices[1].y = 5;
        sector.vertices[1].z = 5;
    }
    // Sector 2 overlaps geometrically but is disconnected.
    level.sectors[0].surfaces.emplace_back().adjoin = SurfaceRef{1, 0};
    level.sectors[1].surfaces.emplace_back().adjoin = SurfaceRef{0, 0};
    ThingTemplate tpl;
    tpl.name = "architecture";
    TplValue flags;
    flags.name = "thingflags";
    flags.type = ValueType::flag;
    flags.intValue = 8;
    TplValue modelValue;
    modelValue.name = "model3d";
    modelValue.type = ValueType::str;
    modelValue.stringValue = "blocker.3do";
    tpl.values = {flags, modelValue};
    assets::Templates templates;
    templates.addOrUpdate(tpl);
    auto& thing = level.things.emplace_back();
    thing.templateName = tpl.name;
    thing.sector = 0;
    thing.x = 2;
    thing.yaw = 90;
    assets::Model3do model;
    model.version = 2.1;
    model.hierarchyTransformsApplied = false;
    model.materials.push_back("wall.mat");
    auto& mesh = model.meshes.emplace_back();
    mesh.name = "box";
    mesh.geo = 4;
    mesh.vertices = {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}};
    mesh.texVertices.resize(3);
    auto& poly = mesh.faces.emplace_back();
    poly.geo = 4;
    poly.vertices = {0, 1, 2};
    poly.texVertices = {0, 1, 2};
    auto& node = model.nodes.emplace_back();
    node.name = "root";
    node.mesh = 0;
    node.position.x = 1;
    assets::RgbaImage image{8, 8, std::vector<std::uint8_t>(256, 255)};
    std::string mat = assets::buildRgb565Mat({image}).bytes;
    std::string wire;
    auto update = [&]
    {
        std::ostringstream out;
        assets::saveTo3DO(model, out);
        wire = out.str();
    };
    update();
    const EmissiveResourceReader reader = [&](std::string_view name,
                                              std::string_view) -> std::optional<std::vector<std::byte>>
    {
        const auto& source = name == "wall.mat" ? mat : wire;
        const auto bytes = std::as_bytes(std::span(source));
        return std::vector<std::byte>(bytes.begin(), bytes.end());
    };
    auto resolve = [&]
    {
        return resolveRayLightingResources(level, reader, {}, &templates);
    };
    auto resources = resolve();
    check(resources.modelInstances == 1 && resources.blockers.size() == 2 && resources.blockers[0].sector == 0 &&
              resources.blockers[1].sector == 1,
          "hierarchy model reaches only connected overlapping sectors");
    const auto expected = TMatrix43::Create({2, 0, 0}, {0, 90, 0}).TransformPoint({1, 0, 0});
    const auto& a = resources.blockers[0].triangle.a;
    check(std::abs(a.x - expected.x) < 1.e-5 && std::abs(a.y - expected.y) < 1.e-5,
          "hierarchy bind transform followed by Thing placement");
    const auto hash = rayLightingResourceInputsFingerprint(level, &templates);
    thing.yaw = 45;
    check(hash != rayLightingResourceInputsFingerprint(level, &templates), "pose binds publication");
    thing.yaw = 90;
    poly.faceFlags = FF_Transluent;
    update();
    refused(resolve, "translucent");
    poly.faceFlags = 0;
    update();
    // Single-cel texture-data header alphaFlags is independent of ColorInfo.
    mat.at(76 + 40 + 8) = 1;
    refused(resolve, "alpha-keyed");
    mat = assets::buildRgb565Mat({image, image}).bytes;
    const auto animated = resolve();
    check(animated.modelInstances == 1 && animated.blockers.size() == resources.blockers.size(),
          "opaque changing cels on rigid architecture keep its shadow");
    constexpr std::size_t firstTexture = 76 + 2 * 40;
    mat.at(firstTexture + (mat.size() - firstTexture) / 2 + 8) = 1;
    refused(resolve, "alpha-keyed");
    tpl.values[0].intValue = 0;
    templates.addOrUpdate(tpl);
    check(hash != rayLightingResourceInputsFingerprint(level, &templates) && resolve().blockers.empty(),
          "effective external template edits invalidate the receipt and dynamic models are excluded");

    // A JO/JA import can draw static architecture in the ordinary Thing pass: it clears LEVELGEO and sets
    // IGNOREGOURAUDDISTANCE. Changing how a building is drawn must not change the shadows it casts.
    mat = assets::buildRgb565Mat({image}).bytes;
    tpl.values[0].intValue = 8;
    templates.addOrUpdate(tpl);
    const auto drawnAsLevelGeometry = resolve();
    tpl.values[0].intValue = 0x04000000;
    templates.addOrUpdate(tpl);
    const auto drawnAsThing = resolve();
    const auto same = [](const RayLightingResources& a, const RayLightingResources& b)
    {
        if ( a.blockers.size() != b.blockers.size() || a.modelInstances != b.modelInstances )
        {
            return false;
        }
        for ( std::size_t i = 0; i < a.blockers.size(); ++i )
        {
            const auto& x = a.blockers[i];
            const auto& y = b.blockers[i];
            for ( const auto& [p, q] : {std::pair{x.triangle.a, y.triangle.a}, std::pair{x.triangle.b, y.triangle.b},
                                        std::pair{x.triangle.c, y.triangle.c}} )
            {
                if ( x.sector != y.sector || p.x != q.x || p.y != q.y || p.z != q.z )
                {
                    return false;
                }
            }
        }
        return true;
    };
    check(drawnAsThing.modelInstances == 1 && same(drawnAsLevelGeometry, drawnAsThing),
          "ordinary-pass architecture blocks the same rays as level geometry");
    // JO/JA world templates use move=path with no frames, which never moves the model.
    TplValue move;
    move.name = "move";
    move.type = ValueType::str;
    move.stringValue = "path";
    tpl.values.push_back(move);
    templates.addOrUpdate(tpl);
    check(same(resolve(), drawnAsLevelGeometry), "a path mover without frames is static architecture");
    tpl.values[0].intValue = 8;
    templates.addOrUpdate(tpl);
    check(same(resolve(), drawnAsLevelGeometry), "level geometry with move=path and no frames is accepted");
    // Stock healthpacks, batteries and keys are LEVELGEO items that move under physics.
    tpl.values.back().stringValue = "physics";
    templates.addOrUpdate(tpl);
    const auto item = resolve();
    check(item.blockers.empty() && item.modelInstances == 0,
          "a level-geometry model that moves under physics stays out of the static blockers");
    tpl.values.back().stringValue = "path";
    templates.addOrUpdate(tpl);
    TplValue frames;
    frames.name = "numframes";
    frames.type = ValueType::integer;
    frames.intValue = 2;
    tpl.values.push_back(frames);
    templates.addOrUpdate(tpl);
    refused(resolve, "moving/animated LEVELGEO");
    tpl.values[0].intValue = 0x04000000;
    templates.addOrUpdate(tpl);
    check(resolve().blockers.empty(), "a moving model drawn as an ordinary Thing stays out of the static blockers");
}
void sourceReceipts()
{
    using namespace sed;
    using namespace sed::level;
    tests::ResourceLocatorFixture fixture;
    auto archive = [&](const char* name)
    {
        std::ofstream file(fixture.firstGob, std::ios::binary | std::ios::trunc);
        const auto data = assets::buildGobBytes({{name, "same bytes at the same position"}});
        file.write(data.data(), static_cast<std::streamsize>(data.size()));
    };
    archive("mat/a.mat");
    assets::ResourceLocator locator;
    locator.mountGob(fixture.firstGob);
    auto first = makeRayLightingResourceReader(locator)("a", ".mat");
    check(first.has_value(), "path-backed archive lookup and extension fallback");
    RayLightingResources snapshot;
    snapshot.dependencies.push_back({"a", ".mat", std::make_shared<const std::vector<std::byte>>(*first)});
    archive("mat/b.mat");
    check(!rayLightingResourcesCurrent(snapshot, makeRayLightingResourceReader(locator)),
          "replaced archive directory detected even when old entry payload remains at same offset");
    Level level;
    level.kind = ProjectType::MOTS;
    auto& corner = level.sectors.emplace_back().surfaces.emplace_back().texVertices.emplace_back();
    auto original = rayLightingResourceInputsFingerprint(level);
    corner.color.a = 0.25f;
    check(original != rayLightingResourceInputsFingerprint(level), "preserved MotS white slot binds publication");
    original = rayLightingResourceInputsFingerprint(level);
    level.colormaps.emplace_back("new.cmp");
    check(original != rayLightingResourceInputsFingerprint(level), "global CMP table binds publication");
    level.things.emplace_back().templateName = "unresolved";
    refused(
        [&]
        {
            resolveRayLightingResources(level, {});
        },
        "missing Thing template");
}

void indexedPalette()
{
    using namespace sed;
    using namespace sed::level;
    Level level;
    auto& sector = level.sectors.emplace_back();
    sector.colormap = "warm.cmp";
    sector.surfaces.emplace_back().material = "wall.mat";
    auto palette = assets::makeGrayscalePalette();
    assets::RgbaImage image{8, 8, std::vector<std::uint8_t>(256, 255)};
    auto encoded = assets::buildIndexedMat({image}, palette).bytes;
    std::vector<std::byte> cmp(64 + 256 * 3);
    std::memcpy(cmp.data(), "CMP ", 4);
    cmp[64 + 255 * 3] = std::byte{255};
    EmissiveResourceReader reader = [&](std::string_view name,
                                        std::string_view) -> std::optional<std::vector<std::byte>>
    {
        if ( name == "warm.cmp" )
        {
            return cmp;
        }
        const auto bytes = std::as_bytes(std::span(encoded));
        return std::vector<std::byte>(bytes.begin(), bytes.end());
    };
    auto result = resolveRayLightingResources(level, reader);
    check(result.dependencies.size() == 2 && result.materials[0].albedo.r == 1 && result.materials[0].albedo.g == 0,
          "indexed albedo uses selected sector CMP");
    auto dark = image;
    for ( std::size_t i = 0; i < dark.rgba.size(); i += 4 )
    {
        dark.rgba[i] = dark.rgba[i + 1] = dark.rgba[i + 2] = 0;
    }
    encoded = assets::buildIndexedMat({dark, image}, palette).bytes;
    result = resolveRayLightingResources(level, reader);
    check(result.dependencies.size() == 2 && result.materials[0].albedo.r == 0.5f && result.materials[0].albedo.g == 0,
          "each cel is decoded with the selected sector CMP");
    cmp.clear();
    refused(
        [&]
        {
            resolveRayLightingResources(level, reader);
        },
        "invalid CMP");
}

void animatedLamps()
{
    using namespace sed;
    using namespace sed::level;
    Level level;
    auto& sector = level.sectors.emplace_back();
    auto& lamp = sector.surfaces.emplace_back();
    lamp.material = "alarm.mat";
    lamp.geo = 4;
    auto sky = lamp;
    sky.surfaceFlags = SF_SkyCeiling;
    sector.surfaces.push_back(sky);
    assets::RgbaImage white{16, 16, std::vector<std::uint8_t>(1024, 255)};
    auto dark = white;
    for ( std::size_t i = 0; i < dark.rgba.size(); i += 4 )
    {
        dark.rgba[i] = dark.rgba[i + 1] = dark.rgba[i + 2] = 0;
    }
    const auto valid = assets::buildRgb565Mat({dark, white}).bytes;
    auto wire = valid;
    unsigned reads = 0;
    EmissiveResourceReader reader = [&](auto, auto) -> std::optional<std::vector<std::byte>>
    {
        ++reads;
        const auto bytes = std::as_bytes(std::span(wire));
        return std::vector<std::byte>(bytes.begin(), bytes.end());
    };
    auto resolve = [&]
    {
        return resolveRayLightingResources(level, reader);
    };
    const auto result = resolve();
    check(reads == 1 && result.dependencies.size() == 1, "one captured MAT for a shared lamp");
    check(result.materials[0].albedo.r == 0.5f && result.materials[0].emission.g == 0.5f &&
              result.materials[1].albedo.b == 0.5f && result.materials[1].emission.b == 0,
          "opaque cels contribute equally in linear light without sky emission");
    wire = assets::buildRgb565Mat({dark, dark}).bytes;
    check(!rayLightingResourcesCurrent(result, reader), "a later cel invalidates the lighting receipt");
    wire = assets::buildRgb565Mat(std::vector<assets::RgbaImage>(16, white)).bytes;
    check(resolve().materials[0].emission.r == 1, "sixteen opaque cels");
    unsigned polls = 0;
    refused(
        [&]
        {
            resolveRayLightingResources(level, reader, [&] { return ++polls > 9; });
        },
        "cancelled");
    for ( const auto count : {0, 17} )
    {
        wire = valid;
        wire.at(12) = static_cast<char>(count);
        refused(resolve, "cel count");
    }
    wire = valid;
    wire.at(8) = 0;
    refused(resolve, "layout");
    wire = valid;
    wire.at(16) = 1;
    refused(resolve, "layout");
    wire = valid;
    wire.at(76 + 40) = 0;
    refused(resolve, "layout");
    wire = valid;
    wire.at(76 + 40 + 36) = 2;
    refused(resolve, "layout");
    wire = valid;
    wire.pop_back();
    refused(resolve, "truncated");
    wire = valid.substr(0, 80);
    refused(resolve, "truncated");
}

void run()
{
    using namespace sed;
    using namespace sed::level;
    Level level;
    auto& sector = level.sectors.emplace_back();
    Surface face;
    face.geo = 4;
    face.material = "sky_named_but_ordinary.mat";
    sector.surfaces.push_back(face);
    face.surfaceFlags = SF_SkyCeiling;
    sector.surfaces.push_back(face);
    assets::RgbaImage image{8, 8, std::vector<std::uint8_t>(256, 255)};
    for ( std::size_t i = 0; i < image.rgba.size(); i += 4 )
    {
        image.rgba[i] = 128;
    }
    auto wire = assets::buildRgb565Mat({image}).bytes;
    unsigned reads = 0;
    EmissiveResourceReader reader = [&](std::string_view name,
                                        std::string_view) -> std::optional<std::vector<std::byte>>
    {
        check(name == face.material, "true color must not require CMP");
        ++reads;
        std::vector<std::byte> bytes(wire.size());
        std::memcpy(bytes.data(), wire.data(), wire.size());
        return bytes;
    };
    auto resolved = resolveRayLightingResources(level, reader);
    check(reads == 1 && resolved.dependencies.size() == 1, "unique captured MAT");
    check(resolved.materials.size() == 2 && !resolved.materials[0].sky && resolved.materials[1].sky,
          "only flagged sky");
    auto red = resolved.materials[0].albedo.r;
    check(red > 0.21 && red < 0.25 && resolved.materials[0].emission.r == red, "linear FULLYLIT radiance");
    check(resolved.materials[1].emission.r == 0, "sky never duplicates emission");
    check(rayLightingResourcesCurrent(resolved, reader), "immutable lookup matches");
    refused(
        [&]
        {
            resolveRayLightingResources(level, reader,
                                        []
                                        {
                                            return true;
                                        });
        },
        "cancelled");
    refused(
        [&]
        {
            resolveRayLightingResources(level,
                                        [](auto, auto)
                                        {
                                            return std::nullopt;
                                        });
        },
        "missing");
    wire.back() ^= 1;
    check(!rayLightingResourcesCurrent(resolved, reader), "changed bytes invalidate receipt");
}
} // namespace
int main()
{
    try
    {
        run();
        animatedLamps();
        staticModel();
        sourceReceipts();
        indexedPalette();
        return 0;
    }
    catch ( const std::exception& error )
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
