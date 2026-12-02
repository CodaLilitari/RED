#include "sed/level/scatter_and_arrays.hpp"

#include <array>
#include <cmath>
#include <iostream>
#include <numbers>
#include <sstream>
#include <string>
#include <vector>

#include "sed/level.hpp"
#include "sed/level/build.hpp"
#include "sed/level/geometry.hpp"
#include "sed/level/surface_shell_tools.hpp"

namespace
{

int g_failures = 0;

void check(const bool condition, const std::string& message)
{
    if (!condition)
    {
        ++g_failures;
        std::cerr << "FAIL: " << message << '\n';
    }
}

void testSeededScatterRepeatabilitySlopeAndClearance()
{
    sed::Level levelA{};
    const sed::Sector cube = sed::level::makeSectorPrimitiveShape(levelA.kind, sed::level::SectorPrimitive::Cube);
    (void)sed::level::levelCreateSectorFromShapeBox(levelA, cube, { 0.0, 0.0, 0.0 }, { 8.0, 8.0, 4.0 });

    std::istringstream tplStream(
        "rock_prop  none  type=decor collide=1 movesize=0.25 size=0.25\n"
        "fern_prop  none  type=decor collide=0 movesize=0.18 size=0.18\n");
    const sed::assets::Templates templates = sed::assets::loadTemplates(tplStream);

    std::int32_t floorIdx = -1;
    std::int32_t wallIdx = -1;
    for (std::size_t f = 0; f < levelA.sectors[0].surfaces.size(); ++f)
    {
        if (levelA.sectors[0].surfaces[f].normal.z > 0.9)
        {
            floorIdx = static_cast<std::int32_t>(f);
        }
        else if (std::abs(levelA.sectors[0].surfaces[f].normal.x) > 0.9)
        {
            wallIdx = static_cast<std::int32_t>(f);
        }
    }
    check(floorIdx >= 0 && wallIdx >= 0, "found floor and steep vertical wall");

    sed::level::SurfaceScatterOptions opts{};
    opts.seed = 0xCAFEBABE12345678ULL;
    opts.surfaces = { { 0, floorIdx }, { 0, wallIdx } };
    opts.templateNames = { "rock_prop", "fern_prop" };
    opts.targetCount = 20;
    opts.maxSlopeDegrees = 35.0; // must reject vertical wall!
    opts.wallMargin = 0.20;
    opts.minSpacing = 0.30;

    const auto plan1 = sed::level::planSurfaceScatterBrush(levelA, &templates, opts);
    const auto plan2 = sed::level::planSurfaceScatterBrush(levelA, &templates, opts);
    check(plan1.ok() && plan2.ok() && plan1.placements.size() == 20
        && plan1.placements.size() == plan2.placements.size(),
        "seeded scatter planned all 20 props cleanly");
    check(plan1.rejectedSlope == 1, "vertical wall rejected by maxSlopeDegrees = 35");

    // Verify bit-identical repeatability (GUI stroke == red-agent plan) + wall clearance + sphere non-overlap!
    bool identical = true;
    bool clearanceOk = true;
    bool nonOverlapping = true;
    for (std::size_t i = 0; i < plan1.placements.size(); ++i)
    {
        const auto& a = plan1.placements[i];
        const auto& b = plan2.placements[i];
        if (a.position != b.position || a.pyr != b.pyr || a.templateName != b.templateName)
        {
            identical = false;
        }
        const double minWall = a.moveRadius + opts.wallMargin;
        if (a.position.x < minWall - 1e-6 || a.position.x > 8.0 - minWall + 1e-6
            || a.position.y < minWall - 1e-6 || a.position.y > 8.0 - minWall + 1e-6)
        {
            clearanceOk = false;
        }
        for (std::size_t j = i + 1; j < plan1.placements.size(); ++j)
        {
            const auto& c = plan1.placements[j];
            const double minSep = a.moveRadius + c.moveRadius + opts.minSpacing;
            if (a.position.Distance(c.position) < minSep - 1e-6)
            {
                nonOverlapping = false;
            }
        }
    }
    check(identical, "SplitMix64 scatter plan is 100% deterministic across calls");
    check(clearanceOk, "every scattered Thing respects movesize + wallMargin clearance from walls");
    check(nonOverlapping, "every pair of scattered Things satisfies movesize + minSpacing non-overlap");

    sed::Level levelB = levelA;
    check(sed::level::applySurfaceScatterBrush(levelB, plan1) && levelB.things.size() == 20,
        "applySurfaceScatterBrush commits all 20 Things atomically");
}

void testRotate2SfQuadrantSafeAlignment()
{
    sed::Level level{};
    // Octagonal room gives walls facing all 4 yaw quadrants + floor + ceiling!
    const sed::Sector oct = sed::level::makeSectorPrimitiveShape(level.kind, sed::level::SectorPrimitive::Cylinder, 8);
    (void)sed::level::levelCreateSectorFromShapeBox(level, oct, { -4.0, -4.0, 0.0 }, { 4.0, 4.0, 4.0 });

    // Place one turret Thing per surface of the octagonal room and run Rotate2SF on each!
    bool allNormalsMatched = true;
    for (std::size_t f = 0; f < level.sectors[0].surfaces.size(); ++f)
    {
        sed::Thing& th = level.newThing();
        th.name = "wall_turret";
        th.templateName = "wall_turret";
        th.sector = 0;
        th.x = 0.0; th.y = 0.0; th.z = 2.0;
        th.yaw = 37.0 * static_cast<double>(f);
        const auto ti = static_cast<std::int32_t>(level.things.size() - 1);

        sed::level::ThingSurfaceAlignTarget target{};
        target.mode = sed::level::ThingAlignMode::RotateAndMoveToSurface;
        target.surface = { 0, static_cast<std::int32_t>(f) };
        target.supportClearance = 0.15;
        target.snapToSurfaceCentroid = true;

        const auto res = sed::level::levelAlignThingsToSurfaceOrSector(
            level, nullptr, std::array<std::int32_t, 1>{ ti }, target);
        if (!res.ok)
        {
            allNormalsMatched = false;
            break;
        }

        // Reconstruct rotation matrix from the Thing's extracted PYR and verify uvec == surface inward normal!
        const sed::TMatrix43 rot = sed::TMatrix43::CreateRotate({ th.pch, th.yaw, th.rol });
        const sed::TVector expectedN = level.sectors[0].surfaces[f].normal.Normalized();
        if (rot.uvec.Distance(expectedN) > 1e-6
            || std::abs(rot.rvec.Cross(rot.lvec).Dot(rot.uvec) - 1.0) > 1e-6)
        {
            allNormalsMatched = false;
            break;
        }
    }
    check(allNormalsMatched,
        "Rotate2SF aligns Thing +Z up-axis to floor, ceiling, and all 8 yaw-quadrant walls with < 1e-6 error");
}

void testOrientedRadialThingsAndColonnadeSectorArray()
{
    // 1. Oriented radial Thing array facing center!
    sed::Level arena{};
    const sed::Sector cube = sed::level::makeSectorPrimitiveShape(arena.kind, sed::level::SectorPrimitive::Cube);
    (void)sed::level::levelCreateSectorFromShapeBox(arena, cube, { -10.0, -10.0, 0.0 }, { 10.0, 10.0, 4.0 });

    sed::level::OrientedRadialArrayOptions radOpts{};
    radOpts.center = { 0.0, 0.0, 0.5 };
    radOpts.axis = { 0.0, 0.0, 1.0 };
    radOpts.radius = 5.0;
    radOpts.count = 8;
    radOpts.sweepDegrees = 360.0;
    radOpts.orientationMode = sed::level::RadialOrientationMode::FaceCenter;
    radOpts.templateName = "statue3do";

    const auto prepared = sed::level::prepareOrientedRadialThingArray(arena, radOpts);
    check(prepared.ok() && prepared.apply(arena) && arena.things.size() == 8,
        "prepared and applied 8-statue oriented radial array");

    bool allFaceCenter = true;
    for (const sed::Thing& th : arena.things)
    {
        const sed::TMatrix43 rot = sed::TMatrix43::CreateRotate({ th.pch, th.yaw, th.rol });
        const sed::TVector toCenter = sed::TVector{ -th.x, -th.y, 0.0 }.Normalized();
        if (rot.lvec.Distance(toCenter) > 1e-6)
        {
            allFaceCenter = false;
        }
    }
    check(allFaceCenter, "every statue's Sith forward vector points radially at the ring center");

    // 2. 8-way radial colonnade sector array auto-adjoining all 8 ring portals!
    // Build a single 45-degree wedge bay via levelRevolveProfile, place a lamp & prop inside it,
    // then clone it 8x over 360 degrees via levelBuildSectorPatternArray!
    sed::Level colonnade{};
    sed::level::ProfileRevolveOptions bayOpts{};
    bayOpts.profile = {
        { 4.0, 0.0 },
        { 6.0, 0.0 },
        { 6.0, 3.0 },
        { 4.0, 3.0 }
    };
    bayOpts.axisOrigin = { 0.0, 0.0, 0.0 };
    bayOpts.axisDir = { 0.0, 0.0, 1.0 };
    bayOpts.sweepDegrees = 45.0;
    bayOpts.segments = 1;
    const auto singleBay = sed::level::levelRevolveProfile(colonnade, bayOpts);
    check(singleBay.ok && colonnade.sectors.size() == 1, "created single 45-degree colonnade bay");

    const sed::TVector bayCenter = sed::level::sectorCalcCenter(colonnade.sectors[0]);
    sed::Thing& torch = colonnade.newThing();
    torch.sector = 0;
    torch.name = "torch";
    torch.templateName = "torch";
    torch.x = bayCenter.x; torch.y = bayCenter.y; torch.z = bayCenter.z;

    sed::SedLight& sconce = colonnade.newLight();
    sconce.position = bayCenter;
    sconce.intensity = 0.8;
    sconce.range = 3.0;

    sed::level::SectorArrayOptions secArrOpts{};
    secArrOpts.kind = sed::level::SectorArrayKind::Radial;
    secArrOpts.count = 8;
    secArrOpts.radialOrigin = { 0.0, 0.0, 0.0 };
    secArrOpts.radialAxis = { 0.0, 0.0, 1.0 };
    secArrOpts.sweepDegrees = 360.0;
    secArrOpts.autoAdjoinCoincidentPortals = true;

    const auto arrRes = sed::level::levelBuildSectorPatternArray(
        colonnade, std::array<std::int32_t, 1>{ 0 }, secArrOpts);
    check(arrRes.ok && colonnade.sectors.size() == 8
        && colonnade.things.size() == 8 && colonnade.lights.size() == 8,
        "8-way radial colonnade cloned 7 bays + interior Things and Lights (8 total)");
    check(arrRes.interCopyAdjoinsCreated == 8,
        "all 8 inter-bay ring portals (including 360-degree closure) auto-adjoined cleanly");
}

} // namespace

int main()
{
    testSeededScatterRepeatabilitySlopeAndClearance();
    testRotate2SfQuadrantSafeAlignment();
    testOrientedRadialThingsAndColonnadeSectorArray();
    std::cout << "scatter_and_arrays tests failures=" << g_failures << '\n';
    return g_failures == 0 ? 0 : 1;
}
