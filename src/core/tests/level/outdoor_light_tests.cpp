#include "sed/level.hpp"
#include "sed/level/build.hpp"
#include "sed/level/geometry.hpp"
#include "sed/level/lighting.hpp"
#include "sed/level/outdoor_windows.hpp"
#include "sed/level/ray_lighting.hpp"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <iostream>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

// Baked light and windows that share one far face: a room looking into a large
// outdoor room gets its sun, sky and lamps, and the outdoor ground stays solid.
namespace
{

using namespace sed;
using namespace sed::level;

int g_failures = 0;

void check(const bool condition, const std::string& message)
{
    if ( !condition )
    {
        ++g_failures;
        std::cerr << "FAIL: " << message << '\n';
    }
}

const TVector kUp{ 0.0, 0.0, 1.0 };
const TVector kDown{ 0.0, 0.0, -1.0 };
const TVector kSide{ 0.0, 1.0, 0.0 };
constexpr std::int32_t kRoad = 0;
constexpr std::int32_t kSecondRoad = 1;
constexpr std::int32_t kOutdoors = 2;

SurfaceRef faceToward(const Level& level, const std::int32_t sector, const TVector& direction)
{
    const auto& surfaces = level.sectors.at(static_cast<std::size_t>(sector)).surfaces;
    for ( std::size_t i = 0; i < surfaces.size(); ++i )
    {
        if ( surfaces[i].normal.dot(direction) > 0.999 )
        {
            return { sector, static_cast<std::int32_t>(i) };
        }
    }
    throw std::runtime_error("no face in that direction");
}

Surface& at(Level& level, const SurfaceRef ref)
{
    return level.sectors.at(static_cast<std::size_t>(ref.sector)).surfaces.at(static_cast<std::size_t>(ref.surface));
}

/** The baked color of one corner of the face of `sector` whose normal is `direction`. */
ColorF cornerLight(const Level& level, const std::int32_t sector, const TVector& direction, const TVector& corner)
{
    const SurfaceRef ref = faceToward(level, sector, direction);
    const Sector& owner = level.sectors[static_cast<std::size_t>(sector)];
    const Surface& surface = owner.surfaces[static_cast<std::size_t>(ref.surface)];
    for ( std::size_t i = 0; i < surface.vertices.size(); ++i )
    {
        const Vertex& v = owner.vertices[static_cast<std::size_t>(surface.vertices[i])];
        if ( std::abs(v.x - corner.x) < 1.0e-9 && std::abs(v.y - corner.y) < 1.0e-9 && std::abs(v.z - corner.z) < 1.0e-9 )
        {
            return surface.texVertices[i].color;
        }
    }
    throw std::runtime_error("no such corner");
}

/** Two road rooms that do not touch, each a box two units wide, in one outdoor room under a sky ceiling. */
Level makeRoads()
{
    Level level{};
    level.kind = ProjectType::MOTS;
    level.header.version = 1;
    const auto cube = makeSectorPrimitiveShape(level.kind, SectorPrimitive::Cube);
    check(levelCreateSectorFromShapeBox(level, cube, { 0.0, 0.0, 0.0 }, { 2.0, 2.0, 2.0 }) == kRoad
            && levelCreateSectorFromShapeBox(level, cube, { 4.0, 0.0, 0.0 }, { 6.0, 2.0, 2.0 }) == kSecondRoad,
        "fixture roads created");
    OutdoorSectorOptions options{};
    options.minCorner = { -5.0, -5.0, -5.0 };
    options.maxCorner = { 7.0, 9.0, 9.0 };
    check(levelAddOutdoorSector(level, options).sector == kOutdoors, "fixture outdoor room created");
    return level;
}

/** Opens the faces of both roads that look along `direction`. The first road's becomes the back's partner. */
void openBoth(Level& level, const TVector& direction)
{
    const std::array windows{ faceToward(level, kRoad, direction), faceToward(level, kSecondRoad, direction) };
    const auto opened = levelOpenOutdoorWindows(level, kOutdoors, windows);
    check(opened.ok, "fixture windows open: " + opened.error);
}

SedLight& addLight(Level& level, const TVector& position, const double intensity, const double range,
    const std::int32_t flags = 0)
{
    SedLight& light = level.newLight();
    light.position = position;
    light.intensity = intensity;
    light.range = range;
    light.flags = flags;
    light.color = ColorWhite;
    return light;
}

const std::array<std::int32_t, 3> kAll{ kRoad, kSecondRoad, kOutdoors };

void testSun()
{
    for ( const bool open : { false, true } )
    {
        Level level = makeRoads();
        if ( open )
        {
            openBoth(level, kDown);
        }
        addLight(level, { 0.0, 0.0, 1000.0 }, 0.4, 1.0, LF_Sun);
        levelCalcLightingNew(level, kAll);
        const float road = cornerLight(level, kRoad, kUp, { 0.0, 0.0, 0.0 }).r;
        const float second = cornerLight(level, kSecondRoad, kUp, { 6.0, 2.0, 0.0 }).r;
        check(open ? road > 0.39f && second > 0.39f : road == 0.0f && second == 0.0f,
            open ? "the sun shines through both open tops" : "a closed road stays dark");
        check(cornerLight(level, kOutdoors, kUp, { 7.0, 9.0, -5.0 }).r > 0.39f, "the outdoor ground is in the sun");
    }

    // The ground is the back that every window shares. It must stop light as the wall it is,
    // even when the road behind its adjoin would let the light out again.
    Level level = makeRoads();
    openBoth(level, kDown);
    at(level, faceToward(level, kRoad, kUp)).surfaceFlags |= SF_SkyHorizon;
    // From this corner of the outdoor ceiling the way to the sun leads through the first road's floor.
    const TVector corner{ 7.0, 9.0, 9.0 };
    addLight(level, (TVector{ 1.0, 1.0, 0.0 } - corner).scaled(1000.0), 0.4, 1.0, LF_Sun);
    levelCalcLightingNew(level, kAll);
    check(cornerLight(level, kOutdoors, kDown, corner).r == 0.0f, "light does not come up through the ground");
}

void testLamps()
{
    // On the road: it lights the outdoor ground that can be seen through the window, and no other.
    {
        Level level = makeRoads();
        openBoth(level, kSide.scaled(-1.0));
        addLight(level, { 1.0, 1.0, 1.0 }, 1.0, 100.0);
        levelCalcLightingNew(level, kAll);
        check(cornerLight(level, kOutdoors, kUp, { 7.0, 9.0, -5.0 }).r > 0.0f, "a lamp on the road shines out through its window");
        check(cornerLight(level, kOutdoors, kUp, { 7.0, -5.0, -5.0 }).r == 0.0f, "the road's other wall still blocks it");
    }
    // Outdoors: it lights what is behind each window, whichever window the shared back is paired with.
    for ( const bool blocked : { false, true } )
    {
        Level level = makeRoads();
        openBoth(level, kSide.scaled(-1.0));
        for ( const std::int32_t road : { kRoad, kSecondRoad } )
        {
            at(level, faceToward(level, road, kSide.scaled(-1.0))).adjoinFlags |= blocked ? SAF_BlockLight : 0;
        }
        addLight(level, { 3.0, 6.0, 1.0 }, 1.0, 100.0);
        levelCalcLightingNew(level, kAll);
        const float road = cornerLight(level, kRoad, kUp, { 0.0, 0.0, 0.0 }).r;
        const float second = cornerLight(level, kSecondRoad, kUp, { 6.0, 0.0, 0.0 }).r;
        check(blocked ? road == 0.0f && second == 0.0f : road > 0.0f && second > 0.0f,
            blocked ? "windows that block light keep an outdoor lamp out" : "an outdoor lamp shines in through every window");
    }
    // The way in is found from the corner back to the lamp, and the water on it still takes its share.
    float dry = 0.0f;
    for ( const bool wet : { false, true } )
    {
        Level level = makeRoads();
        openBoth(level, kSide.scaled(-1.0));
        Sector& road = level.sectors[kSecondRoad];
        road.flags |= wet ? SECF_Underwater : 0;
        road.tint = ColorF{ 0.25f, 0.25f, 0.25f, 1.0f };
        addLight(level, { 5.0, 5.0, 1.0 }, 1.0, 100.0);
        LightingBakeOptions options{};
        options.waterAbsorption = true;
        levelCalcLightingNew(level, kAll, {}, options);
        const float light = cornerLight(level, kSecondRoad, kUp, { 6.0, 0.0, 0.0 }).r;
        if ( !wet )
        {
            dry = light;
            continue;
        }
        // More than a metre of the way lies under water, so the light settles at the tint.
        check(dry > 0.0f && std::abs(light / dry - 0.25f) < 1.0e-3f, "water behind a window tints an outdoor lamp");
    }
}

void testRayBake()
{
    RayLightingOptions options;
    options.samples = 64;
    options.bounces = 1;
    options.skyColor = { 1.0f, 0.0f, 0.0f, 1.0f };
    for ( const bool open : { false, true } )
    {
        Level level = makeRoads();
        if ( open )
        {
            openBoth(level, kSide.scaled(-1.0));
        }
        const auto result = bakeRayLighting(level, kAll, options);
        check(result.succeeded, "a level with windows can be ray baked: " + result.message);
        const float road = cornerLight(level, kSecondRoad, kUp, { 4.0, 2.0, 0.0 }).r;
        check(open ? road > 0.0f : road == 0.0f, open ? "the sky lights a road through its window" : "a closed road stays dark");
        check(cornerLight(level, kOutdoors, kUp, { 7.0, 9.0, -5.0 }).r > 0.0f, "the sky lights the ground");
    }

    // A glowing road must not shine up through the ground.
    Level level = makeRoads();
    openBoth(level, kSide.scaled(-1.0));
    std::vector<RayLightingMaterial> materials;
    for ( std::size_t surface = 0; surface < level.sectors[kRoad].surfaces.size(); ++surface )
    {
        RayLightingMaterial glow{};
        glow.sector = kRoad;
        glow.surface = static_cast<std::int32_t>(surface);
        glow.emission = { 0.0f, 1.0f, 0.0f, 1.0f };
        materials.push_back(glow);
    }
    options.bounces = 0;
    const auto result = bakeRayLighting(level, kAll, options, materials);
    check(result.succeeded, "the glowing road bakes: " + result.message);
    check(cornerLight(level, kRoad, kUp, { 0.0, 0.0, 0.0 }).g > 0.0f, "the road is lit by its own glow");
    for ( const TVector corner : { TVector{ -5.0, -5.0, 9.0 }, TVector{ 7.0, 9.0, 9.0 } } )
    {
        check(cornerLight(level, kOutdoors, kDown, corner).g == 0.0f, "nothing shines up through the ground");
    }

    // The ground that the windows share is no hole: a ray that meets it brings back its light.
    Level lava = makeRoads();
    openBoth(lava, kSide.scaled(-1.0));
    const SurfaceRef ground = faceToward(lava, kOutdoors, kUp);
    RayLightingMaterial glow{};
    glow.sector = ground.sector;
    glow.surface = ground.surface;
    glow.emission = { 0.0f, 1.0f, 0.0f, 1.0f };
    const auto lit = bakeRayLighting(lava, kAll, options, std::vector{ glow });
    check(lit.succeeded, "the glowing ground bakes: " + lit.message);
    check(cornerLight(lava, kSecondRoad, kDown, { 4.0, 2.0, 2.0 }).g > 0.0f, "a glowing ground lights a road's ceiling through its window");
}

/** The light one model corner receives, for a model standing in `sector` at `position`. */
double modelLight(Level level, const std::int32_t sector, const TVector& position)
{
    Thing& thing = level.newThing();
    thing.name = "crate";
    thing.sector = sector;
    TplValue flags{};
    flags.name = "thingflags";
    flags.type = ValueType::integer;
    flags.intValue = 0x8;
    thing.values.push_back(flags);
    TplValue model{};
    model.name = "model3d";
    model.type = ValueType::str;
    model.stringValue = "crate.3do";
    thing.values.push_back(model);

    MotsArchLightingBakeTarget target{};
    target.thingIndex = 0;
    target.thingId = level.things[0].id;
    target.sectorIndex = sector;
    target.thingName = "crate";
    target.modelName = "crate.3do";
    target.topology = MotsArchLightingTopology{ { { 1u } } };
    target.lods = { MotsArchLightingBakeGeoset{ { MotsArchLightingBakeMesh{ 0u, { position } } } } };
    const auto result = levelCalcMotsArchLighting(level, std::span(&target, 1));
    check(result.status == MotsArchLightingBakeStatus::Applied, "model light bakes: " + result.message);
    return level.motsArchLighting.empty() ? -1.0 : level.motsArchLighting.back().meshes.at(0).vertices.at(0).mono;
}

void testModelLight()
{
    for ( const bool open : { false, true } )
    {
        Level level = makeRoads();
        if ( open )
        {
            openBoth(level, kSide.scaled(-1.0));
        }
        Level outside = level;
        addLight(outside, { 5.0, 5.0, 1.0 }, 1.0, 100.0, LF_AffectArchThings);
        const double onRoad = modelLight(outside, kSecondRoad, { 5.0, 1.0, 1.0 });
        check(open ? onRoad > 0.0 : onRoad == 0.0,
            open ? "an outdoor lamp lights a model on the road" : "a wall keeps it off the model");
        Level inside = level;
        addLight(inside, { 5.0, 1.0, 1.0 }, 1.0, 100.0, LF_AffectArchThings);
        const double outdoors = modelLight(inside, kOutdoors, { 5.0, 5.0, 1.0 });
        check(open ? outdoors > 0.0 : outdoors == 0.0,
            open ? "a lamp on the road lights a model outdoors" : "a wall keeps it off that model too");
    }
}

void run(const char* const name, void (*scenario)())
{
    try
    {
        scenario();
    }
    catch ( const std::exception& error )
    {
        check(false, std::string(name) + ": " + error.what());
    }
}

} // namespace

int main()
{
    run("sun", testSun);
    run("lamps", testLamps);
    run("ray bake", testRayBake);
    run("model light", testModelLight);
    std::cout << "outdoor light tests failures=" << g_failures << '\n';
    return g_failures == 0 ? 0 : 1;
}
