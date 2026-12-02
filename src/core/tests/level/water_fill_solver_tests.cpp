#include "sed/level/water_fill_solver.hpp"

#include "sed/assets/cog_compiler.hpp"
#include "sed/assets/cog_runtime.hpp"
#include "sed/level/build.hpp"
#include "sed/level/cleave.hpp"
#include "sed/level/geometry.hpp"
#include "sed/level/recipes.hpp"

#include <cmath>
#include <iostream>
#include <string>
#include <vector>

namespace
{

int g_failures = 0;

void check(const bool condition, const std::string& message)
{
    if ( !condition )
    {
        ++g_failures;
        std::cerr << "FAIL: " << message << '\n';
    }
}

void testSlopedChuteFeedingFlatBasinAndCogRuntime()
{
    sed::Level level{};
    level.kind = sed::ProjectType::JKDF2;
    level.uvCoordinateSpace = sed::UvCoordinateSpace::Normalized;

    // Sector 0: Sloped chute descending along +X from z = 2.0 (at x = 0) down to z = 1.0 (at x = 4)
    sed::level::RampParameters ramp{};
    ramp.origin = { 0.0, 0.0, 2.0 };
    ramp.direction = sed::level::StairDirection::PositiveX;
    ramp.width = 2.0;
    ramp.run = 4.0;
    ramp.rise = -1.0;
    ramp.headroom = 2.5;
    const auto chuteOpt = sed::level::levelBuildRamp(level, ramp);
    check(chuteOpt.has_value() && *chuteOpt == 0, "built descending sloped chute sector 0");

    // Sector 1: Flat basin x in [4, 8], y in [0, 2], z in [1.0, 3.5]
    const std::int32_t basin = sed::level::levelCreateSectorPrimitiveBox(
        level, sed::level::SectorPrimitive::Cube, { 4.0, 0.0, 1.0 }, { 8.0, 2.0, 3.5 });
    check(basin == 1, "built flat basin sector 1");
    check(sed::level::levelConnectSectors(level, 0, 1), "connected chute to flat basin at x = 4");

    sed::level::WaterFillSolveOptions opts{};
    opts.sourceSector = 0;
    opts.targetSurfaceZ = 1.45; // Basin fills to 1.45; chute carries 0.30 sheet from x=0 down to z=1.45 at x=4!
    opts.spillwaySheetDepth = 0.30;
    opts.standingDepthThreshold = 0.60;
    opts.thrustSpeed = 2.0;
    opts.surfaceScrollSpeed = 0.6;

    const auto res = sed::level::levelSolveAndBakeWaterFill(level, opts);
    check(res.ok, "sloped chute + flat basin water fill succeeded: " + res.error);
    check(res.solvedPlanes.size() == 2u, "solved 2 sector water planes");
    check(res.sectorsCleaved == 2u && res.maxCleavesOnSingleSector == 1u,
        "cleaved each partially submerged sector at most once");
    check(res.submergedSectors.size() == 2u, "produced 2 submerged sectors");

    const auto& chutePlane = (res.solvedPlanes[0].originalSector == 0) ? res.solvedPlanes[0] : res.solvedPlanes[1];
    const auto& basinPlane = (res.solvedPlanes[0].originalSector == 1) ? res.solvedPlanes[0] : res.solvedPlanes[1];

    check(chutePlane.isSlopedSpillway && chutePlane.slopeX < -0.15,
        "inclined chute retained sloped water plane without flattening");
    check(!basinPlane.isSlopedSpillway
            && std::abs(basinPlane.slopeX) < 1e-6
            && std::abs(basinPlane.slopeY) < 1e-6,
        "flat basin solved to horizontal hydrostatic plane");

    // Verify exact shared portal waterline matching along x = 4, y in [0, 2]
    for ( double y : { 0.0, 0.5, 1.0, 1.5, 2.0 } )
    {
        const double zChute = chutePlane.evalZ(4.0, y);
        const double zBasin = basinPlane.evalZ(4.0, y);
        check(std::abs(zChute - zBasin) < 1e-6,
            "inclined chute plane meets horizontal basin plane identically along shared portal waterline");
    }

    // Verify submerged sector flags, sound, tint, and adjoin between the two submerged halves
    bool submergedPairAdjoined = false;
    for ( const std::int32_t subIdx : res.submergedSectors )
    {
        const sed::Sector& sec = level.sectors[static_cast<std::size_t>(subIdx)];
        check((sec.flags & sed::SECF_Underwater) != 0, "submerged sector has SECF_Underwater (0x2)");
        check(sec.sound == "00underwater.wav", "submerged sector has 00underwater.wav");
        for ( const sed::Surface& s : sec.surfaces )
        {
            if ( s.adjoin.has_value()
                && (s.adjoin->sector == res.submergedSectors[0] || s.adjoin->sector == res.submergedSectors[1])
                && s.adjoin->sector != subIdx )
            {
                submergedPairAdjoined = true;
            }
        }
    }
    check(submergedPairAdjoined, "submerged chute and submerged basin adjoin cleanly below matched waterline");
    check(res.waterSurfaces.size() >= 4u, "configured two-sided translucent water surface adjoins");

    // Verify compileCog (0 errors, 0 warnings) AND CogRuntime startup execution!
    const auto compiled = sed::assets::compileCog(
        res.generatedScriptName, res.generatedScriptText, sed::assets::CogPreflightTarget::jk);
    check(compiled.loads
            && compiled.count(sed::assets::CogDiagnosticSeverity::error) == 0
            && compiled.count(sed::assets::CogDiagnosticSeverity::warning) == 0,
        "water-fill startup COG compiles with 0 errors and 0 warnings");

    sed::assets::CogWorld world = sed::assets::cogWorldFromLevel(level);
    sed::assets::CogRuntime runtime(std::move(world), sed::assets::CogPreflightTarget::jk);
    std::vector<sed::assets::CogRuntimeBinding> bindings{};
    const sed::Cog& placed = level.cogs[static_cast<std::size_t>(res.placedCogIndex)];
    for ( const sed::CogValue& cv : placed.values )
    {
        if ( cv.type == sed::ValueType::ptr )
        {
            bindings.push_back({ cv.name, sed::assets::CogRuntimeValue::ofInt(cv.intValue) });
        }
        else if ( cv.type == sed::ValueType::floating )
        {
            bindings.push_back({ cv.name, sed::assets::CogRuntimeValue::ofFlex(static_cast<float>(cv.floatValue)) });
        }
    }
    std::string rtErr{};
    const std::int32_t rtCog = runtime.addCog(compiled, res.generatedScriptName, bindings, rtErr);
    check(rtCog >= 0 && rtErr.empty(), "CogRuntime loaded water-fill startup COG: " + rtErr);
    runtime.startup();

    bool sawStartup = false;
    bool hasRuntimeError = false;
    for ( const auto& ev : runtime.events() )
    {
        if ( ev.kind == "message" && ev.text.find("startup") != std::string::npos )
        {
            sawStartup = true;
        }
        if ( ev.kind == "error" )
        {
            hasRuntimeError = true;
        }
    }
    check(sawStartup && !hasRuntimeError, "CogRuntime executed startup current handler with zero runtime errors");
}

void testWaterfallDropDecouplingAndAirShaftIgnore()
{
    sed::Level level{};
    level.kind = sed::ProjectType::JKDF2;

    // Upper channel shelf: x in [0, 3], y in [0, 2], z in [2.0, 4.0]
    const std::int32_t upperShelf = sed::level::levelCreateSectorPrimitiveBox(
        level, sed::level::SectorPrimitive::Cube, { 0.0, 0.0, 2.0 }, { 3.0, 2.0, 4.0 });
    // Free-falling upper waterfall shaft above plunge pool: x in [3, 6], y in [0, 2], z in [2.0, 4.0]
    const std::int32_t airShaft = sed::level::levelCreateSectorPrimitiveBox(
        level, sed::level::SectorPrimitive::Cube, { 3.0, 0.0, 2.0 }, { 6.0, 2.0, 4.0 });
    // Lower plunge pool below shaft: x in [3, 6], y in [0, 2], z in [0.0, 2.0]
    const std::int32_t plungePool = sed::level::levelCreateSectorPrimitiveBox(
        level, sed::level::SectorPrimitive::Cube, { 3.0, 0.0, 0.0 }, { 6.0, 2.0, 2.0 });

    check(sed::level::levelConnectSectors(level, upperShelf, airShaft), "connected upper shelf to waterfall shaft");
    check(sed::level::levelConnectSectors(level, airShaft, plungePool), "connected waterfall shaft bottom to plunge pool");

    sed::level::WaterFillSolveOptions opts{};
    opts.sourceSector = upperShelf;
    opts.targetSurfaceZ = 0.75; // Lower plunge pool fills to 0.75 (< 2.0 lip); upper shelf carries 0.25 sheet at 2.25!
    opts.spillwaySheetDepth = 0.25;

    const auto res = sed::level::levelSolveAndBakeWaterFill(level, opts);
    check(res.ok, "waterfall drop solve succeeded: " + res.error);
    check(res.solvedPlanes.size() == 2u, "ignored free-falling waterfall air shaft and solved 2 supported sectors");

    double zUpper = 0.0;
    double zLower = 0.0;
    for ( const auto& pl : res.solvedPlanes )
    {
        if ( pl.originalSector == upperShelf ) zUpper = pl.evalZ(1.5, 1.0);
        if ( pl.originalSector == plungePool ) zLower = pl.evalZ(4.5, 1.0);
    }
    check(std::abs(zUpper - 2.25) < 1e-4 && std::abs(zLower - 0.75) < 1e-4,
        "waterfall drop stayed decoupled (upper weir at 2.25, plunge pool at 0.75)");
}

void testThreeBandShallowFloorFootstepFlags()
{
    sed::Level level{};
    level.kind = sed::ProjectType::JKDF2;

    // Water level will be z = 1.0, standingDepthThreshold = 0.60:
    // Band 1 (0, 0.20]: floor at z = 0.85 -> depth 0.15 -> SF_Puddle (0x40000)
    // Band 2 (0.20, 0.40]: floor at z = 0.70 -> depth 0.30 -> SF_Water (0x20000)
    // Band 3 (0.40, 0.60): floor at z = 0.50 -> depth 0.50 -> SF_VeryDeepWater (0x100000)
    const std::int32_t s0 = sed::level::levelCreateSectorPrimitiveBox(
        level, sed::level::SectorPrimitive::Cube, { 0.0, 0.0, 0.85 }, { 2.0, 2.0, 2.5 });
    const std::int32_t s1 = sed::level::levelCreateSectorPrimitiveBox(
        level, sed::level::SectorPrimitive::Cube, { 2.0, 0.0, 0.70 }, { 4.0, 2.0, 2.5 });
    const std::int32_t s2 = sed::level::levelCreateSectorPrimitiveBox(
        level, sed::level::SectorPrimitive::Cube, { 4.0, 0.0, 0.50 }, { 6.0, 2.0, 2.5 });

    // Pre-seed dry SF_Metal | SF_Earth on all floors to verify they are cleared!
    for ( std::int32_t idx : { s0, s1, s2 } )
    {
        for ( sed::Surface& surf : level.sectors[static_cast<std::size_t>(idx)].surfaces )
        {
            if ( surf.normal.z > 0.9 )
            {
                surf.surfaceFlags |= (sed::SF_Floor | sed::level::SF_Metal | sed::level::SF_Earth);
            }
        }
    }

    check(sed::level::levelConnectSectors(level, s0, s1), "connected terrace 0 and 1");
    check(sed::level::levelConnectSectors(level, s1, s2), "connected terrace 1 and 2");

    sed::level::WaterFillSolveOptions opts{};
    opts.sourceSector = s2;
    opts.targetSurfaceZ = 1.0;
    opts.standingDepthThreshold = 0.60;

    const auto res = sed::level::levelSolveAndBakeWaterFill(level, opts);
    check(res.ok, "3-band terrace water fill succeeded: " + res.error);
    check(res.puddleFloors == 1u && res.shallowWaterFloors == 1u && res.deepWadeFloors == 1u,
        "assigned exactly 1 SF_Puddle, 1 SF_Water, and 1 SF_VeryDeepWater floor");

    for ( const std::int32_t subIdx : res.submergedSectors )
    {
        const sed::Sector& sec = level.sectors[static_cast<std::size_t>(subIdx)];
        for ( const sed::Surface& surf : sec.surfaces )
        {
            if ( !surf.adjoin.has_value() && surf.normal.z > 0.9 )
            {
                check((surf.surfaceFlags & (sed::level::SF_Metal | sed::level::SF_Earth)) == 0,
                    "cleared SF_Metal | SF_Earth on submerged walkable floor");
            }
        }
    }
}

} // namespace

int main()
{
    testSlopedChuteFeedingFlatBasinAndCogRuntime();
    testWaterfallDropDecouplingAndAirShaftIgnore();
    testThreeBandShallowFloorFootstepFlags();

    if ( g_failures != 0 )
    {
        std::cerr << g_failures << " water_fill_solver test(s) failed.\n";
        return 1;
    }
    std::cout << "All water_fill_solver tests passed.\n";
    return 0;
}
