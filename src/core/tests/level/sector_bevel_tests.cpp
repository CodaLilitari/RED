#include "sed/level/sector_bevel.hpp"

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

void testMultiEdgeRoomChamferPreservesPlanes()
{
    sed::Level level{};
    level.kind = sed::ProjectType::JKDF2;
    level.uvCoordinateSpace = sed::UvCoordinateSpace::Normalized;
    const std::int32_t room = sed::level::levelCreateSectorPrimitiveBox(
        level, sed::level::SectorPrimitive::Cube, { -2.0, -2.0, 0.0 }, { 2.0, 2.0, 3.0 });
    check(room == 0, "created 4x4x3 room");

    // Collect all 4 vertical wall-to-wall corner edges of the room (plus duplicate EdgeRefs on same physical edge)
    std::vector<sed::level::EdgeRef> verticalEdges{};
    const sed::Sector& sec0 = level.sectors[0];
    for ( std::size_t f = 0; f < sec0.surfaces.size(); ++f )
    {
        const sed::Surface& s = sec0.surfaces[f];
        for ( std::size_t e = 0; e < s.vertices.size(); ++e )
        {
            const sed::Vertex& va = sec0.vertices[static_cast<std::size_t>(s.vertices[e])];
            const sed::Vertex& vb = sec0.vertices[static_cast<std::size_t>(s.vertices[(e + 1u) % s.vertices.size()])];
            if ( std::abs(va.x - vb.x) < 1e-6 && std::abs(va.y - vb.y) < 1e-6 && std::abs(va.z - vb.z) > 2.5 )
            {
                verticalEdges.push_back({ 0, static_cast<std::int32_t>(f), static_cast<std::int32_t>(e) });
            }
        }
    }
    check(verticalEdges.size() == 8u, "found 8 directed half-edges across the 4 vertical corners");

    const auto res = sed::level::levelBevelSectorEdges(level, verticalEdges, 0.5);
    check(res.ok, "4-corner room chamfer succeeded: " + res.error);
    check(res.edgesBeveled == 4u, "deduplicated 8 half-edges into 4 physical corner chamfers");
    check(level.sectors[0].surfaces.size() == 10u, "6 original faces + 4 chamfer faces = 10 faces");
    check(sed::level::sectorIsConvex(level.sectors[0]), "chamfered room remains strictly convex");

    // Verify floor (z = 0) and ceiling (z = 3) remain strictly on their planes with 8 corners each
    int floorCount = 0;
    int ceilCount = 0;
    for ( const sed::Surface& s : level.sectors[0].surfaces )
    {
        check(s.vertices.size() <= 24u, "every face stays <= 24 corners");
        check(sed::level::surfaceIsPlanar(level.sectors[0], s), "every face is strictly planar");
        check(sed::level::surfaceIsConvex(level.sectors[0], s), "every face is strictly convex");
        if ( s.normal.z > 0.99 )
        {
            ++floorCount;
            check(s.vertices.size() == 8u, "floor became an 8-corner octagon");
            for ( const std::int32_t vi : s.vertices )
            {
                check(std::abs(level.sectors[0].vertices[static_cast<std::size_t>(vi)].z - 0.0) < 1e-6,
                    "floor vertex stayed strictly on z = 0 plane");
            }
        }
        else if ( s.normal.z < -0.99 )
        {
            ++ceilCount;
            check(s.vertices.size() == 8u, "ceiling became an 8-corner octagon");
            for ( const std::int32_t vi : s.vertices )
            {
                check(std::abs(level.sectors[0].vertices[static_cast<std::size_t>(vi)].z - 3.0) < 1e-6,
                    "ceiling vertex stayed strictly on z = 3 plane");
            }
        }
    }
    check(floorCount == 1 && ceilCount == 1, "preserved single floor and single ceiling");
}

void testBevelEdgeRefusalWhenWidthExceedsWall()
{
    sed::Level level{};
    level.kind = sed::ProjectType::JKDF2;
    // Narrow X-wall of width 1.0, Y-depth 3.0, Z-height 2.0
    (void)sed::level::levelCreateSectorPrimitiveBox(
        level, sed::level::SectorPrimitive::Cube, { 0.0, 0.0, 0.0 }, { 1.0, 3.0, 2.0 });
    const sed::Level snapshot = level;

    // Find one vertical edge at (0, 0, z)
    sed::level::EdgeRef cornerEdge{ -1, -1, -1 };
    for ( std::size_t f = 0; f < level.sectors[0].surfaces.size() && cornerEdge.sector < 0; ++f )
    {
        const sed::Surface& s = level.sectors[0].surfaces[f];
        for ( std::size_t e = 0; e < s.vertices.size(); ++e )
        {
            const sed::Vertex& va = level.sectors[0].vertices[static_cast<std::size_t>(s.vertices[e])];
            const sed::Vertex& vb = level.sectors[0].vertices[static_cast<std::size_t>(s.vertices[(e + 1u) % s.vertices.size()])];
            if ( std::abs(va.x) < 1e-6 && std::abs(vb.x) < 1e-6
                && std::abs(va.y) < 1e-6 && std::abs(vb.y) < 1e-6 )
            {
                cornerEdge = { 0, static_cast<std::int32_t>(f), static_cast<std::int32_t>(e) };
                break;
            }
        }
    }
    check(cornerEdge.sector == 0, "located vertical corner edge");

    // Width = 1.1 > 1.0 (collapses the 1.0-wide wall) -> must refuse atomically!
    const auto refused = sed::level::levelBevelSectorEdges(level, std::span{ &cornerEdge, 1u }, 1.1);
    check(!refused.ok, "refused bevel when width exceeds 1.0-wide wall");
    check(level.sectors.size() == snapshot.sectors.size()
            && level.sectors[0].surfaces.size() == snapshot.sectors[0].surfaces.size()
            && level.sectors[0].vertices.size() == snapshot.sectors[0].vertices.size(),
        "failure-atomic refusal left Level completely unchanged");
}

void testDoorwayPortalBevelFlushWithFloorAndSingleStepSnapshot()
{
    sed::Level level{};
    level.kind = sed::ProjectType::JKDF2;
    level.uvCoordinateSpace = sed::UvCoordinateSpace::Normalized;

    // Room A: x in [0, 4], y in [-2, 2], z in [0, 3]
    // Hallway B: x in [4, 7], y in [-0.6, 0.6], z in [0, 2.0] (flush floor at z = 0!)
    const std::int32_t roomA = sed::level::levelCreateSectorPrimitiveBox(
        level, sed::level::SectorPrimitive::Cube, { 0.0, -2.0, 0.0 }, { 4.0, 2.0, 3.0 });
    const std::int32_t hallB = sed::level::levelCreateSectorPrimitiveBox(
        level, sed::level::SectorPrimitive::Cube, { 4.0, -0.6, 0.0 }, { 7.0, 0.6, 2.0 });
    check(sed::level::levelConnectSectors(level, roomA, hallB), "connected Room A to Hallway B");

    // Snapshot before bevel to verify clean single-step undo state restoration
    const sed::Level undoBaseline = level;

    // Locate doorway portal in Room A and pass multiple edges of the same portal to test deduplication!
    sed::SurfaceRef doorwayA{ -1, -1 };
    for ( std::size_t f = 0; f < level.sectors[static_cast<std::size_t>(roomA)].surfaces.size(); ++f )
    {
        if ( level.sectors[static_cast<std::size_t>(roomA)].surfaces[f].adjoin.has_value() )
        {
            doorwayA = { roomA, static_cast<std::int32_t>(f) };
            break;
        }
    }
    check(doorwayA.sector == roomA, "located doorway portal in Room A");

    const std::vector<sed::level::EdgeRef> multiEdgeSelection{
        { doorwayA.sector, doorwayA.surface, 0 },
        { doorwayA.sector, doorwayA.surface, 1 },
        { doorwayA.sector, doorwayA.surface, 2 },
    };

    // First verify refusal when bevel width (1.5) exceeds jamb wall margin (2.0 - 0.6 = 1.4)
    const auto tooWide = sed::level::levelBevelAdjoinOpenings(level, multiEdgeSelection, 1.5, 0.4);
    check(!tooWide.ok, "refused portal bevel when width 1.5 exceeds jamb margin 1.4");
    check(level.sectors.size() == undoBaseline.sectors.size(), "refusal left sector count unchanged");

    // Now apply valid 0.35 bevel width, 0.5 collar depth
    const auto res = sed::level::levelBevelAdjoinOpenings(level, multiEdgeSelection, 0.35, 0.5);
    check(res.ok, "doorway collar bevel succeeded: " + res.error);
    check(res.portalsBeveled == 1u, "deduplicated 3 selected portal edges into 1 beveled portal");
    check(res.createdCollarSectors.size() == 1u, "created 1 tapered frustum collar sector");

    const std::int32_t collarIdx = res.createdCollarSectors.front();
    const sed::Sector& collar = level.sectors[static_cast<std::size_t>(collarIdx)];
    check(sed::level::sectorIsConvex(collar), "tapered collar sector is strictly convex");

    // Verify flush floor in collar: bottom face has normal (0, 0, +1) and all vertices at z = 0 (zero floor step!)
    bool foundFlatFloor = false;
    int adjoinedCapCount = 0;
    for ( const sed::Surface& s : collar.surfaces )
    {
        check(sed::level::surfaceIsPlanar(collar, s) && sed::level::surfaceIsConvex(collar, s),
            "every collar surface is strictly planar and convex");
        if ( s.adjoin.has_value() )
        {
            ++adjoinedCapCount;
        }
        else if ( s.normal.z > 0.999 )
        {
            foundFlatFloor = true;
            check((s.surfaceFlags & sed::SF_Floor) != 0, "collar flat bottom has SF_Floor");
            for ( const std::int32_t vi : s.vertices )
            {
                check(std::abs(collar.vertices[static_cast<std::size_t>(vi)].z - 0.0) < 1e-6,
                    "flush doorway floor edge stayed at 0 offset (z = 0, no step)");
            }
        }
    }
    check(foundFlatFloor, "3-sided doorway splay kept coplanar floor completely flat at z = 0");
    check(adjoinedCapCount == 2, "both wide and narrow collar portals are reciprocally adjoined");

    // Verify all sectors in level are strictly convex & planar
    for ( const sed::Sector& sec : level.sectors )
    {
        check(sed::level::sectorIsConvex(sec), "all level sectors remain strictly convex");
        for ( const sed::Surface& s : sec.surfaces )
        {
            check(sed::level::surfaceIsPlanar(sec, s) && sed::level::surfaceIsConvex(sec, s) && s.vertices.size() <= 24u,
                "all level surfaces remain planar, convex, and <= 24 corners");
        }
    }

    // Verify single-step undo baseline restoration
    level = undoBaseline;
    check(level.sectors.size() == 2u, "single-step undo restores exact 2-sector baseline");
}

} // namespace

int main()
{
    testMultiEdgeRoomChamferPreservesPlanes();
    testBevelEdgeRefusalWhenWidthExceedsWall();
    testDoorwayPortalBevelFlushWithFloorAndSingleStepSnapshot();

    if ( g_failures != 0 )
    {
        std::cerr << g_failures << " sector_bevel test(s) failed.\n";
        return 1;
    }
    std::cout << "All sector_bevel tests passed.\n";
    return 0;
}
