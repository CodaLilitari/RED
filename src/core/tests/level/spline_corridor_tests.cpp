#include "sed/level/spline_corridor.hpp"

#include "sed/assets/cog_compiler.hpp"
#include "sed/level/build.hpp"
#include "sed/level/cleave.hpp"
#include "sed/level/geometry.hpp"
#include "sed/level/prefab.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <numbers>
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

void verifyStrictConvexPlanarSectors(
    const sed::Level& level,
    const std::vector<std::int32_t>& sectors,
    const std::string& label)
{
    for ( const std::int32_t secIdx : sectors )
    {
        if ( secIdx < 0 || static_cast<std::size_t>(secIdx) >= level.sectors.size() )
        {
            check(false, label + ": invalid sector index");
            continue;
        }
        const sed::Sector& sec = level.sectors[static_cast<std::size_t>(secIdx)];
        check(sed::level::sectorIsConvex(sec), label + ": sector " + std::to_string(secIdx) + " must be strictly convex");
        for ( std::size_t f = 0; f < sec.surfaces.size(); ++f )
        {
            const sed::Surface& surf = sec.surfaces[f];
            check(surf.vertices.size() >= 3 && surf.vertices.size() <= 24,
                label + ": surface corner count in [3, 24]");
            check(sed::level::surfaceIsPlanar(sec, surf),
                label + ": surface " + std::to_string(f) + " of sector " + std::to_string(secIdx) + " must be planar");
            check(sed::level::surfaceIsConvex(sec, surf),
                label + ": surface " + std::to_string(f) + " of sector " + std::to_string(secIdx) + " must be convex");
        }
    }
}

void testClosedTorusLoopClosure()
{
    sed::Level level{};
    level.kind = sed::ProjectType::JKDF2;
    level.uvCoordinateSpace = sed::UvCoordinateSpace::Normalized;

    // 4-knot circular Bezier torus of major radius R = 4.0 JKU, width = 1.2, height = 1.0
    const double R = 4.0;
    const double k = 0.5522847498307936 * R;

    sed::level::SplineCorridorOptions opts{};
    opts.curve.closedLoop = true;
    opts.curve.knots = {
        { { R, 0.0, 0.0 }, sed::TVector{ 0.0, -k, 0.0 }, sed::TVector{ 0.0, k, 0.0 }, 0.0 },
        { { 0.0, R, 0.25 }, sed::TVector{ k, 0.0, 0.0 }, sed::TVector{ -k, 0.0, 0.0 }, 0.0 },
        { { -R, 0.0, 0.0 }, sed::TVector{ 0.0, k, 0.0 }, sed::TVector{ 0.0, -k, 0.0 }, 0.0 },
        { { 0.0, -R, -0.25 }, sed::TVector{ -k, 0.0, 0.0 }, sed::TVector{ k, 0.0, 0.0 }, 0.0 },
    };
    opts.segments = 24;
    opts.crossSectionSides = 8;
    opts.width = 1.2;
    opts.height = 1.0;
    opts.wallMaterial = "stone.mat";
    opts.floorMaterial = "floor.mat";

    const auto res = sed::level::levelBuildSplineCorridor(level, opts);
    check(res.ok, "closed torus corridor succeeded: " + res.error);
    check(res.createdSectors.size() == 24u, "closed torus created 24 sectors");
    check(res.adjoinCount == 24u, "closed torus has 24 adjoins including loop closure");
    check(res.perimeterUvRepeats >= 1, "perimeter UV repeats is positive integer");

    verifyStrictConvexPlanarSectors(level, res.createdSectors, "closedTorus");

    // Verify loop start and end sectors are reciprocally adjoined with zero open endcaps
    const sed::Sector& firstSec = level.sectors[static_cast<std::size_t>(res.createdSectors.front())];
    const sed::Sector& lastSec = level.sectors[static_cast<std::size_t>(res.createdSectors.back())];
    check(firstSec.surfaces[0].adjoin.has_value()
            && firstSec.surfaces[0].adjoin->sector == res.createdSectors.back(),
        "first sector near cap adjoined to last sector");
    check(lastSec.surfaces[1].adjoin.has_value()
            && lastSec.surfaces[1].adjoin->sector == res.createdSectors.front(),
        "last sector far cap adjoined to first sector");
}

void testVerticalPitchAndBankingQuadTriangulation()
{
    sed::Level level{};
    level.kind = sed::ProjectType::JKDF2;
    level.uvCoordinateSpace = sed::UvCoordinateSpace::Normalized;

    // 3D banking S-curve that pitches through vertical +Z (testing zero Frenet gimbal flip!)
    sed::level::SplineCorridorOptions opts{};
    opts.curve.closedLoop = false;
    opts.curve.knots = {
        { { 0.0, 0.0, 0.0 }, std::nullopt, sed::TVector{ 0.0, 2.0, 0.0 }, 0.0 },
        { { 1.5, 4.0, 3.0 }, sed::TVector{ 0.0, -1.0, -1.5 }, sed::TVector{ 0.0, 0.0, 2.0 }, 25.0 },
        { { 3.0, 5.5, 7.0 }, sed::TVector{ -1.0, -1.0, -1.5 }, std::nullopt, -20.0 },
    };
    opts.segments = 18;
    opts.crossSectionSides = 6;
    opts.width = 1.0;
    opts.height = 1.0;
    opts.windThrustSpeed = 2.5;

    const auto res = sed::level::levelBuildSplineCorridor(level, opts);
    check(res.ok, "banking vertical 3D S-curve succeeded: " + res.error);
    check(res.triangulatedSideQuads > 0u, "warped side quads on banking 3D curve were auto-triangulated");
    check(res.adjoinCount == 17u, "18 open segments have 17 consecutive adjoins");
    check(res.windCogIndex >= 0, "wind COG generated and placed");

    verifyStrictConvexPlanarSectors(level, res.createdSectors, "bankingSCurve");

    // Verify Bishop RMF smoothness: consecutive binormals never flip by > 45 degrees
    for ( std::size_t i = 1; i < res.stations.size(); ++i )
    {
        const double dotB = res.stations[i - 1].binormal.Dot(res.stations[i].binormal);
        check(dotB > 0.70, "Bishop binormal changes smoothly without Frenet gimbal flip");
    }

    // Verify wind COG passes retail compiler cleanly with 0 warnings
    const auto compiled = sed::assets::compileCog(
        res.windScriptName, res.windScriptText, sed::assets::CogPreflightTarget::jk);
    check(compiled.loads && compiled.count(sed::assets::CogDiagnosticSeverity::error) == 0
            && compiled.count(sed::assets::CogDiagnosticSeverity::warning) == 0,
        "wind COG compiles with 0 errors and 0 warnings");
}

void testTightRadiusSelfIntersectionRefusal()
{
    sed::Level level{};
    level.kind = sed::ProjectType::JKDF2;

    // Hairpin U-turn of radius ~0.4 while corridor width is 2.0 (R_curve <= width / 2 = 1.0)
    const double R = 0.4;
    const double k = 0.55228475 * R;
    sed::level::SplineCorridorOptions opts{};
    opts.curve.knots = {
        { { R, 0.0, 0.0 }, std::nullopt, sed::TVector{ 0.0, k, 0.0 }, 0.0 },
        { { 0.0, R, 0.0 }, sed::TVector{ k, 0.0, 0.0 }, sed::TVector{ -k, 0.0, 0.0 }, 0.0 },
        { { -R, 0.0, 0.0 }, sed::TVector{ 0.0, k, 0.0 }, std::nullopt, 0.0 },
    };
    opts.segments = 12;
    opts.crossSectionSides = 4;
    opts.width = 2.0;
    opts.height = 1.0;

    const auto res = sed::level::levelBuildSplineCorridor(level, opts);
    check(!res.ok, "tight inner radius R <= width/2 refused cleanly");
    check(level.sectors.empty(), "refused spline leaves Level unchanged");
}

void testSeamlessIntegerRepeatUvAndArcLengthV()
{
    sed::Level level{};
    level.kind = sed::ProjectType::JKDF2;
    level.uvCoordinateSpace = sed::UvCoordinateSpace::Normalized;
    level.ppunit = 64.0;

    // Straight 4-sided 1.2 x 0.8 corridor -> perimeter = 4.0 JKU -> P*ppu/64 = 4 exact repeats
    sed::level::SplineCorridorOptions opts{};
    opts.curve.knots = {
        { { 0.0, 0.0, 0.0 } },
        { { 0.0, 4.0, 0.0 } },
    };
    opts.segments = 4;
    opts.crossSectionSides = 4;
    opts.width = 1.2;
    opts.height = 0.8;
    opts.textureDimensions = { 64.0, 64.0 };

    const auto res = sed::level::levelBuildSplineCorridor(level, opts);
    check(res.ok, "straight 4-gon corridor succeeded");
    check(res.perimeterUvRepeats == 4, "perimeter 4.0 * 64 / 64 = 4 integer UV repeats");

    // Check side surfaces of sector 0 cover [0 .. 4] in U seamlessly and V advances 0 -> 1 per 1.0 JKU segment
    const sed::Sector& s0 = level.sectors[static_cast<std::size_t>(res.createdSectors[0])];
    const sed::Sector& s1 = level.sectors[static_cast<std::size_t>(res.createdSectors[1])];
    check(s0.surfaces.size() == 6u, "straight segment keeps 4 planar side quads + 2 caps");

    float minU = 1e9f;
    float maxU = -1e9f;
    float maxV0 = -1e9f;
    for ( std::size_t f = 2; f < s0.surfaces.size(); ++f )
    {
        for ( const auto& tv : s0.surfaces[f].texVertices )
        {
            minU = std::min(minU, tv.u);
            maxU = std::max(maxU, tv.u);
            maxV0 = std::max(maxV0, tv.v);
        }
    }
    check(std::abs(minU - 0.0f) < 1e-4f && std::abs(maxU - 4.0f) < 1e-4f,
        "perimeter U wraps seamlessly across integer repeat span [0, 4]");

    float minV1 = 1e9f;
    for ( std::size_t f = 2; f < s1.surfaces.size(); ++f )
    {
        for ( const auto& tv : s1.surfaces[f].texVertices )
        {
            minV1 = std::min(minV1, tv.v);
        }
    }
    check(std::abs(maxV0 - 1.0f) < 1e-3f && std::abs(minV1 - maxV0) < 1e-4f,
        "arc-length V is continuous across station seam");
}

void testBendPrefabAndWalkstructTube()
{
    sed::Level level{};
    level.kind = sed::ProjectType::JKDF2;
    level.uvCoordinateSpace = sed::UvCoordinateSpace::Normalized;

    // Create a 2-sector corridor module to bend along a curve
    const std::int32_t a = sed::level::levelCreateSectorPrimitiveBox(
        level, sed::level::SectorPrimitive::Cube, { -0.5, 0.0, 0.0 }, { 0.5, 1.0, 1.0 });
    const std::int32_t b = sed::level::levelCreateSectorPrimitiveBox(
        level, sed::level::SectorPrimitive::Cube, { -0.5, 1.0, 0.0 }, { 0.5, 2.0, 1.0 });
    check(sed::level::levelConnectSectors(level, a, b), "connected prefab source sectors");

    const std::vector<std::int32_t> src{ a, b };
    sed::level::SplineCurve3D bendCurve{};
    bendCurve.knots = {
        { { 10.0, 0.0, 0.0 } },
        { { 12.0, 4.0, 0.5 }, std::nullopt, std::nullopt, 10.0 },
        { { 16.0, 6.0, 1.0 } },
    };
    sed::level::SplinePrefabBendOptions bendOpts{};
    bendOpts.forwardAxis = 1;
    bendOpts.tileCount = 3;
    bendOpts.stretchToSplineLength = true;

    const auto bendRes = sed::level::levelBendPrefabAlongSpline(level, src, bendCurve, bendOpts);
    check(bendRes.ok, "bend prefab along spline succeeded: " + bendRes.error);
    check(bendRes.createdSectors.size() == 6u, "3 tiles x 2 sectors = 6 bent sectors");
    check(bendRes.adjoinCount >= 5u, "bent sectors adjoined along curved path");
    verifyStrictConvexPlanarSectors(level, bendRes.createdSectors, "bentPrefab");

    // Walkstruct tube clipped across 2 host rooms
    sed::Level tubeLevel{};
    tubeLevel.kind = sed::ProjectType::JKDF2;
    const std::int32_t host0 = sed::level::levelCreateSectorPrimitiveBox(
        tubeLevel, sed::level::SectorPrimitive::Cube, { -2.0, 0.0, -2.0 }, { 2.0, 3.0, 2.0 });
    const std::int32_t host1 = sed::level::levelCreateSectorPrimitiveBox(
        tubeLevel, sed::level::SectorPrimitive::Cube, { -2.0, 3.0, -2.0 }, { 2.0, 6.0, 2.0 });
    check(sed::level::levelConnectSectors(tubeLevel, host0, host1), "connected walkstruct host sectors");

    sed::level::SplineCorridorOptions tubeOpts{};
    tubeOpts.curve.knots = {
        { { -0.5, 0.5, -0.5 } },
        { { 0.5, 3.0, 0.0 } },
        { { 0.0, 5.5, 0.25 } },
    };
    tubeOpts.segments = 12;
    tubeOpts.crossSectionSides = 8;
    tubeOpts.width = 0.8;
    tubeOpts.height = 0.6;
    tubeOpts.walkstructNamePrefix = "pipe_walk";
    tubeOpts.clipSectors = { host0, host1 };
    tubeOpts.placeWalkstructThings = true;

    const auto clipRes = sed::level::levelBuildSplineWalkstructTube(tubeLevel, tubeOpts);
    check(clipRes.ok, "walkstruct spline tube succeeded: " + clipRes.error);
    check(clipRes.parts.size() == 2u, "pipe clipped cleanly across both host sectors");
    for ( const auto& part : clipRes.parts )
    {
        check(part.thingIndex >= 0, "placed walkstruct Thing in host sector");
        for ( const auto& mesh : part.model.meshes )
        {
            check(mesh.faces.size() <= 500u, "clipped mesh stays <= 500 faces");
        }
    }
}

} // namespace

int main()
{
    testClosedTorusLoopClosure();
    testVerticalPitchAndBankingQuadTriangulation();
    testTightRadiusSelfIntersectionRefusal();
    testSeamlessIntegerRepeatUvAndArcLengthV();
    testBendPrefabAndWalkstructTube();

    if ( g_failures != 0 )
    {
        std::cerr << g_failures << " spline_corridor test(s) failed.\n";
        return 1;
    }
    std::cout << "All spline_corridor tests passed.\n";
    return 0;
}
