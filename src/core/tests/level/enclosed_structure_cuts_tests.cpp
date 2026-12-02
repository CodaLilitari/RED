#include "sed/level/enclosed_structure_cuts.hpp"

#include "sed/level/build.hpp"
#include "sed/level/cleave.hpp"
#include "sed/level/geometry.hpp"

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

sed::SurfaceRef findFaceContainingPoint(
    const sed::Level& level,
    const std::int32_t sectorIdx,
    const sed::TVector& targetPoint,
    const sed::TVector& expectedInwardNormal)
{
    const sed::Sector& sec = level.sectors[static_cast<std::size_t>(sectorIdx)];
    for ( std::size_t f = 0; f < sec.surfaces.size(); ++f )
    {
        if ( sec.surfaces[f].normal.Dot(expectedInwardNormal) > 0.99
            && sed::level::surfaceIsPointOn(sec, sec.surfaces[f], targetPoint.x, targetPoint.y, targetPoint.z) )
        {
            return { sectorIdx, static_cast<std::int32_t>(f) };
        }
    }
    return { -1, -1 };
}

void testWallToFloorRotatedDiamondBeam()
{
    sed::Level level{};
    level.kind = sed::ProjectType::JKDF2;
    level.uvCoordinateSpace = sed::UvCoordinateSpace::Normalized;

    // Large 8 x 8 x 5 room: x in [0, 8], y in [-4, 4], z in [0, 5]
    const std::int32_t room = sed::level::levelCreateSectorPrimitiveBox(
        level, sed::level::SectorPrimitive::Cube, { 0.0, -4.0, 0.0 }, { 8.0, 4.0, 5.0 });
    check(room == 0, "created 8x8x5 host room");

    // Cut a 45-degree rotated diamond patch on the x = 0 wall centered at (0, 0, 2.5)
    auto cutSurfaceDiamond = [&](const sed::TVector& target,
                                 const sed::TVector& wallInwardNormal,
                                 const std::vector<std::pair<sed::TVector, sed::TVector>>& cuts)
    {
        for ( const auto& [nrm, pt] : cuts )
        {
            const sed::SurfaceRef cur = findFaceContainingPoint(level, 0, target, wallInwardNormal);
            check(cur.surface >= 0, "located surface patch during diamond carve");
            check(sed::level::levelCleaveSurface(level, cur, nrm, pt.x, pt.y, pt.z), "cleaved diamond boundary line");
        }
    };

    const double d = 0.6;
    const double invSqrt2 = 0.7071067811865475;
    cutSurfaceDiamond({ 0.0, 0.0, 2.5 }, { 1.0, 0.0, 0.0 }, {
        { { 0.0, invSqrt2, invSqrt2 }, { 0.0, 0.0, 2.5 - d } },
        { { 0.0, -invSqrt2, invSqrt2 }, { 0.0, 0.0, 2.5 - d } },
        { { 0.0, invSqrt2, -invSqrt2 }, { 0.0, 0.0, 2.5 + d } },
        { { 0.0, -invSqrt2, -invSqrt2 }, { 0.0, 0.0, 2.5 + d } },
    });

    // Cut a 45-degree rotated diamond patch on the z = 0 floor centered at (2.5, 0, 0)
    cutSurfaceDiamond({ 2.5, 0.0, 0.0 }, { 0.0, 0.0, 1.0 }, {
        { { invSqrt2, invSqrt2, 0.0 }, { 2.5 - d, 0.0, 0.0 } },
        { { invSqrt2, -invSqrt2, 0.0 }, { 2.5 - d, 0.0, 0.0 } },
        { { -invSqrt2, invSqrt2, 0.0 }, { 2.5 + d, 0.0, 0.0 } },
        { { -invSqrt2, -invSqrt2, 0.0 }, { 2.5 + d, 0.0, 0.0 } },
    });

    const sed::SurfaceRef wallDiamond = findFaceContainingPoint(level, 0, { 0.0, 0.0, 2.5 }, { 1.0, 0.0, 0.0 });
    const sed::SurfaceRef floorDiamond = findFaceContainingPoint(level, 0, { 2.5, 0.0, 0.0 }, { 0.0, 0.0, 1.0 });
    check(wallDiamond.surface >= 0 && floorDiamond.surface >= 0, "found both rotated diamond patches");

    // Test both hollow duct (removeSolidInterior = false) and solid pillar (removeSolidInterior = true)
    sed::Level hollowLevel = level;
    const auto hollowRes = sed::level::levelCleaveEnclosedBeam(hollowLevel, wallDiamond, floorDiamond, false);
    check(hollowRes.ok, "hollow diamond duct beam succeeded: " + hollowRes.error);
    check(hollowRes.beamSector >= 0, "hollow duct retained interior beam sector");
    check(hollowRes.outerRoomSectors.size() <= 5u, "outer room shielded from shard explosion (<= 5 outer sectors)");

    const auto solidRes = sed::level::levelCleaveEnclosedBeam(level, wallDiamond, floorDiamond, true);
    check(solidRes.ok, "solid wall-to-floor diamond beam succeeded: " + solidRes.error);
    check(solidRes.beamSector == -1, "solid beam removed interior hull sector");
    check(solidRes.outerRoomSectors.size() <= 5u,
        "solid wall-to-floor rotated diamond beam confined cuts to enclosing prism (<= 5 outer sectors)");

    for ( const sed::Sector& sec : level.sectors )
    {
        check(sed::level::sectorIsConvex(sec), "every post-beam sector is strictly convex");
        for ( const sed::Surface& s : sec.surfaces )
        {
            check(sed::level::surfaceIsPlanar(sec, s) && sed::level::surfaceIsConvex(sec, s) && s.vertices.size() <= 24u,
                "every post-beam surface is planar, convex, and <= 24 corners");
        }
    }
}

void testSixteenStepSmoothRampStairCut()
{
    sed::Level level{};
    level.kind = sed::ProjectType::JKDF2;
    level.uvCoordinateSpace = sed::UvCoordinateSpace::Normalized;

    // Stair bay: x in [0, 4.0], y in [0, 2.0], z in [0, 3.2]
    const std::int32_t bay = sed::level::levelCreateSectorPrimitiveBox(
        level, sed::level::SectorPrimitive::Cube, { 0.0, 0.0, 0.0 }, { 4.0, 2.0, 3.2 });
    check(bay == 0, "created stair bay sector");

    sed::SurfaceRef lowWall{ -1, -1 };
    sed::SurfaceRef highWall{ -1, -1 };
    for ( std::size_t f = 0; f < level.sectors[0].surfaces.size(); ++f )
    {
        const sed::Surface& s = level.sectors[0].surfaces[f];
        if ( s.normal.x > 0.99 ) lowWall = { 0, static_cast<std::int32_t>(f) };  // x = 0 wall (inward normal +X)
        if ( s.normal.x < -0.99 ) highWall = { 0, static_cast<std::int32_t>(f) }; // x = 4 wall (inward normal -X)
    }
    check(lowWall.surface >= 0 && highWall.surface >= 0, "located lowWall and highWall");

    sed::level::SmoothStairCutOptions opts{};
    opts.bottomZ = 0.0;
    opts.topZ = 1.6; // rise/run = 1.6 / 4.0 = 0.4 -> rampNormal.z = 0.928 > 0.80!
    opts.treadMaterial = "stone.mat";
    opts.riserMaterial = "trim.mat";

    const auto res = sed::level::levelCutSmoothRampStairsInSector(level, 0, highWall, lowWall, 16, opts);
    check(res.ok, "16-step smooth-ramp stair cut succeeded: " + res.error);
    check(res.rampNormal.z > 0.80, "walkable ramp normal n_z > 0.80 (" + std::to_string(res.rampNormal.z) + ")");
    check(res.upperWalkableSectors.size() == 1u, "16-step stair keeps 1 single upper walkable sector");
    check(res.stepWedgeSectors.size() == 16u, "created 16 visual step triangular air wedges");
    check(res.removedUnderStepSectors == 15u, "removed 15 solid under-step wedges beneath steps 1..15");
    check(res.rampSurfaces.size() == 16u, "configured 16 coplanar ramp portal strips");

    // Verify exact flags on every ramp surface: SF_Floor | SF_Collision, SAF_Visible | SAF_AllowSoundPass WITHOUT SAF_Move!
    for ( const sed::SurfaceRef& ref : res.rampSurfaces )
    {
        const sed::Surface& rs = level.sectors[static_cast<std::size_t>(ref.sector)]
                                     .surfaces[static_cast<std::size_t>(ref.surface)];
        check((rs.surfaceFlags & sed::SF_Floor) != 0 && (rs.surfaceFlags & sed::SF_Collision) != 0,
            "ramp surface carries SF_Floor | SF_Collision");
        check((rs.adjoinFlags & sed::SAF_Visible) != 0 && (rs.adjoinFlags & sed::SAF_AllowSoundPass) != 0,
            "ramp surface carries SAF_Visible | SAF_AllowSoundPass");
        check((rs.adjoinFlags & sed::SAF_Move) == 0,
            "ramp surface omits SAF_Move so players/bots glide on ramp without riser snagging");
        check(rs.normal.z > 0.80, "ramp surface normal.z > 0.80");
        check(rs.adjoin.has_value(), "ramp surface is adjoined to visual step wedge");
    }

    // Verify every sector in the level is strictly convex, planar, and <= 24 corners
    for ( const sed::Sector& sec : level.sectors )
    {
        check(sed::level::sectorIsConvex(sec), "all post-stair sectors are strictly convex");
        for ( const sed::Surface& s : sec.surfaces )
        {
            check(sed::level::surfaceIsPlanar(sec, s) && sed::level::surfaceIsConvex(sec, s) && s.vertices.size() <= 24u,
                "all post-stair surfaces are planar, convex, and <= 24 corners");
        }
    }
}

void testSpiralStairsWithFloatingGapAndCenterPost()
{
    sed::Level level{};
    level.kind = sed::ProjectType::JKDF2;

    sed::level::EnclosedSpiralStairOptions opts{};
    opts.center = { 0.0, 0.0, 0.0 };
    opts.innerRadius = 0.6;
    opts.outerRadius = 2.0;
    opts.stepAngleDegrees = 30.0;
    opts.rise = 0.2;
    opts.headroom = 1.6;
    opts.steps = 8;
    opts.riserGap = 0.05;
    opts.solidCenterPost = true;
    opts.smoothRampAdjoins = true;

    const auto res = sed::level::levelBuildEnclosedSpiralStairs(level, opts);
    check(res.ok, "spiral stairs with floating gap + center post succeeded: " + res.error);
    check(res.stepSectors.size() == 8u, "built 8 spiral step sectors");
    check(res.centerPostCapSectors.empty(), "solidCenterPost leaves central cylinder void as solid post");
    for ( const std::int32_t sIdx : res.stepSectors )
    {
        check(sed::level::sectorIsConvex(level.sectors[static_cast<std::size_t>(sIdx)]),
            "spiral step sector with smoothRampAdjoins is strictly convex");
    }
}

} // namespace

int main()
{
    testWallToFloorRotatedDiamondBeam();
    testSixteenStepSmoothRampStairCut();
    testSpiralStairsWithFloatingGapAndCenterPost();

    if ( g_failures != 0 )
    {
        std::cerr << g_failures << " enclosed_structure_cuts test(s) failed.\n";
        return 1;
    }
    std::cout << "All enclosed_structure_cuts tests passed.\n";
    return 0;
}
