#include "test_common.hpp"

#include "sed/level/build.hpp"
#include "sed/level/geometry.hpp"
#include "sed/level/render_budget.hpp"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace sed::tests
{
namespace
{

std::int32_t faceToward(const Sector& sector, const TVector& inwardNormal)
{
    for ( std::size_t i = 0; i < sector.surfaces.size(); ++i )
    {
        if ( sector.surfaces[i].normal.dot(inwardNormal) > 0.999 )
        {
            return static_cast<std::int32_t>(i);
        }
    }
    return -1;
}

// `count` unit rooms in a row along +Y, each open to the next.
Level corridor(const std::size_t count)
{
    Level level{};
    level.kind = ProjectType::JKDF2;
    for ( std::size_t i = 0; i < count; ++i )
    {
        const double y = static_cast<double>(i);
        (void)level::levelCreateSectorPrimitiveBox(level, level::SectorPrimitive::Cube, TVector::Create(0, y, 0),
            TVector::Create(1, y + 1, 1));
    }
    for ( std::size_t i = 0; i + 1 < count; ++i )
    {
        const auto near = static_cast<std::int32_t>(i);
        const std::int32_t out = faceToward(level.sectors[i], TVector::Create(0, -1, 0));
        const std::int32_t in = faceToward(level.sectors[i + 1], TVector::Create(0, 1, 0));
        check(out >= 0 && in >= 0 && level::levelSysAdjoinSurfaces(level, SurfaceRef{ near, out }, SurfaceRef{ near + 1, in }, true),
            "test setup joins the corridor's rooms");
        for ( const SurfaceRef ref : { SurfaceRef{ near, out }, SurfaceRef{ near + 1, in } } )
        {
            Surface& surface = level.sectors[static_cast<std::size_t>(ref.sector)].surfaces[static_cast<std::size_t>(ref.surface)];
            surface.geo = 0;
            surface.adjoinFlags = 7;
            surface.faceFlags = 0;
        }
    }
    return level;
}

// The same corridor for tens of thousands of rooms. `corridor` asks the editor for every room, and each request
// copies the level; here one room is built that way and the rest are copies of it moved along +Y.
Level longCorridor(const std::size_t count)
{
    Level level = corridor(1);
    level.sectors.reserve(count);
    const std::int32_t out = faceToward(level.sectors[0], TVector::Create(0, -1, 0));
    const std::int32_t in = faceToward(level.sectors[0], TVector::Create(0, 1, 0));
    check(out >= 0 && in >= 0, "test setup finds the two end faces of the first room");
    for ( std::size_t i = 1; i < count; ++i )
    {
        Sector& room = level.newSector();
        room.vertices = level.sectors[0].vertices;
        room.surfaces = level.sectors[0].surfaces;
        for ( Vertex& vertex : room.vertices )
        {
            vertex.y += static_cast<double>(i);
        }
    }
    for ( std::size_t i = 0; i + 1 < count; ++i )
    {
        const auto near = static_cast<std::int32_t>(i);
        Surface& forward = level.sectors[i].surfaces[static_cast<std::size_t>(out)];
        Surface& back = level.sectors[i + 1].surfaces[static_cast<std::size_t>(in)];
        forward.adjoin = SurfaceRef{ near + 1, in };
        back.adjoin = SurfaceRef{ near, out };
        for ( Surface* surface : { &forward, &back } )
        {
            surface->geo = 0;
            surface->adjoinFlags = 7;
            surface->faceFlags = 0;
        }
    }
    return level;
}

Surface& portal(Level& level, const std::size_t room, const double towardY)
{
    Sector& sector = level.sectors[room];
    return sector.surfaces[static_cast<std::size_t>(faceToward(sector, TVector::Create(0, -towardY, 0)))];
}

void testFrameFollowsOpenPortals()
{
    Level level = corridor(6);
    const TVector eye = TVector::Create(0.5, 0.5, 0.5);
    const auto ahead = level::traceRenderFrame(level, 0, eye, 0.0, 0.0);
    check(ahead.complete && ahead.sectors == std::vector<std::int32_t>({ 0, 1, 2, 3, 4, 5 }) && ahead.alphaSurfaces == 0,
        "a frame along the corridor lists every room in the order the portals reach them");
    const auto behind = level::traceRenderFrame(level, 0, eye, 180.0, 0.0);
    check(behind.sectors == std::vector<std::int32_t>{ 0 }, "a frame facing the end wall lists only the camera's room");
    const auto up = level::traceRenderFrame(level, 0, eye, 0.0, 89.0);
    check(up.sectors == std::vector<std::int32_t>{ 0 }, "pitched at the ceiling, the portal is outside the view");
    const auto middle = level::traceRenderFrame(level, 3, TVector::Create(0.5, 3.5, 0.5), 180.0, 0.0);
    check(middle.sectors == std::vector<std::int32_t>({ 3, 2, 1, 0 }),
        "a frame looking back lists the rooms behind it and none ahead of it");

    // A drawn, opaque portal face is a wall to the renderer.
    portal(level, 2, 1.0).geo = 4;
    portal(level, 2, 1.0).material = "wall.mat";
    const auto blocked = level::traceRenderFrame(level, 0, eye, 0.0, 0.0);
    check(blocked.sectors == std::vector<std::int32_t>({ 0, 1, 2 }), "a drawn opaque portal face ends the walk");
    // The same face marked translucent is seen through, and queued as a translucent face.
    portal(level, 2, 1.0).faceFlags = 2;
    const auto glass = level::traceRenderFrame(level, 0, eye, 0.0, 0.0);
    check(glass.sectors.size() == 6 && glass.alphaSurfaces == 1,
        "a translucent portal face is seen through and counted once, from the side that faces the camera");
    // Without the adjoin's visible flag nothing is seen through it.
    portal(level, 2, 1.0).adjoinFlags = 6;
    check(level::traceRenderFrame(level, 0, eye, 0.0, 0.0).sectors.size() == 3,
        "a portal without the visible adjoin flag ends the walk");
    // Standing in the portal, the renderer passes the view on whatever the face is.
    const auto atPortal = level::traceRenderFrame(level, 2, TVector::Create(0.5, 2.995, 0.5), 0.0, 0.0);
    check(atPortal.sectors.size() == 4 && atPortal.sectors[1] == 3,
        "a portal that crosses the near plane is entered even when it is not see-through");
}

void testFrameRefusesBadInput()
{
    const Level level = corridor(2);
    const TVector eye = TVector::Create(0.5, 0.5, 0.5);
    check(!level::traceRenderFrame(level, 5, eye, 0.0, 0.0).complete
            && !level::traceRenderFrame(level, -1, eye, 0.0, 0.0).complete
            && level::traceRenderFrame(level, 5, eye, 0.0, 0.0).sectors.empty(),
        "a frame from a sector that does not exist lists nothing and is not complete");
    level::RenderCamera wide{};
    wide.horizontalFovDegrees = 0.0;
    check(!level::traceRenderFrame(level, 0, eye, 0.0, 0.0, wide).complete, "a frame needs a usable field of view");
    const auto starved = level::traceRenderFrame(corridor(8), 0, eye, 0.0, 0.0, {}, 3);
    check(!starved.complete && starved.sectors.size() == 4, "the work limit ends a walk early and says so");
}

void testAuditFindsFramesOverTheRetailLimit()
{
    const Level level = corridor(140);
    const auto viewpoints = level::sectorCentreViewpoints(level);
    check(viewpoints.size() == 140 && viewpoints[7].sector == 7 && viewpoints[7].position.y == 7.5,
        "there is a viewpoint in the middle of every room");
    check(level::sectorContainingPoint(level, TVector::Create(0.5, 61.5, 0.5)) == 61
            && !level::sectorContainingPoint(level, TVector::Create(5.0, 61.5, 0.5)),
        "a point is placed in the room whose faces all look at it");
    level::RenderBudgetOptions options{};
    options.yawSteps = 4;
    options.pitchDegrees = { 0.0 };
    const auto report = level::auditRenderBudget(level, viewpoints, options);
    check(report.complete && report.viewpoints == 140 && report.frames == 560 && report.views.size() == 140,
        "the audit traces every heading from every viewpoint");
    check(report.views.front().visibleSectors == 140 && report.views.front().sector == 0
            && report.views.front().yawDegrees == 0.0 && report.views[1].visibleSectors == 140
            && report.views[1].sector == 139 && report.views[1].yawDegrees == 180.0,
        "the heaviest frames come first: the corridor seen from either end");
    // A room sees itself and the longer run to one end: more than 128 for the twelve rooms nearest each end.
    check(report.overSectorLimit == 24 && report.overAlphaLimit == 0 && level::kRetailVisibleSectors == 128
            && level::kRetailAlphaSurfaces == 32,
        "the audit counts the viewpoints with a frame over the retail renderer's 128 sectors");
    options.workLimit = 500;
    const auto stopped = level::auditRenderBudget(level, viewpoints, options);
    check(!stopped.complete && stopped.viewpoints < 140 && stopped.viewpoints > 0,
        "an audit that runs out of work stops and says it is incomplete");
    options.workLimit = 1;
    const auto partial = level::auditRenderBudget(level, std::span{ viewpoints }.first(1), options);
    check(!partial.complete && partial.frames == 1 && partial.views.size() == 1
            && !partial.views.front().complete && partial.views.front().visibleSectors == 2,
        "the total budget bounds even the first heading of the last viewpoint");
    options.yawSteps = 0;
    check(!level::auditRenderBudget(level, viewpoints, options).complete, "an audit needs at least one heading");
}

void testAuditSharesWorkAcrossPosesAndReportsBothHeadings()
{
    Level rooms = corridor(6);
    auto& glass = portal(rooms, 1, -1.0);
    glass.geo = 4;
    glass.material = "glass.mat";
    glass.faceFlags = 2;
    const TVector eye = TVector::Create(0.5, 2.5, 0.5);
    const std::array sweep{ level::RenderViewpoint{ 2, eye } };
    level::RenderBudgetOptions options{};
    options.yawSteps = 2;
    options.pitchDegrees = { 0.0 };
    const auto report = level::auditRenderBudget(rooms, sweep, options);
    const auto& view = report.views.at(0);
    check(report.complete && view.visibleSectors == 4 && view.yawDegrees == 0.0
            && view.alphaSurfaces == 1 && view.alphaHeading.yawDegrees == 180.0,
        "sector and translucent peaks name the two different headings that produced them");

    const std::array fixedThenSweep{ level::RenderViewpoint{ 2, eye, level::RenderHeading{ 180.0, 0.0 } }, sweep[0] };
    options.workLimit = level::traceRenderFrame(rooms, 2, eye, 180.0, 0.0).work;
    const auto exact = level::auditRenderBudget(rooms, std::span{ fixedThenSweep }.first(1), options);
    check(exact.complete && exact.frames == 1 && exact.views.at(0).visibleSectors == 3,
        "a fixed pose completes when the final portal uses the exact remaining budget");
    const auto exhausted = level::auditRenderBudget(rooms, fixedThenSweep, options);
    check(!exhausted.complete && exhausted.frames == 1 && exhausted.viewpoints == 1 && exhausted.views.at(0).complete,
        "the next viewpoint is omitted when an earlier fixed pose exhausted the shared budget");
    ++options.workLimit;
    const auto partial = level::auditRenderBudget(rooms, fixedThenSweep, options);
    const auto& bounded = partial.views.back();
    const auto replay = level::traceRenderFrame(rooms, bounded.sector, bounded.position, bounded.yawDegrees,
        bounded.pitchDegrees, options.camera, bounded.sectorFrameWork);
    check(!partial.complete && partial.frames == 2 && bounded.sectorFrameWork == 1 && !bounded.complete
            && !replay.complete && bounded.visibleSectors == replay.sectors.size(),
        "a partial sector list replays with the same remaining work as the original frame");
}

void testLongPortalChainsAreWalkedWithoutDeepCalls()
{
    // One frame that looks through every room. A walk that calls itself once per room runs out of stack long
    // before this: past 200 rooms on a 1 MiB stack, the default size on Windows, in a GCC 13 Release build.
    constexpr std::size_t kRooms = 20'000;
    const Level level = longCorridor(kRooms);
    const TVector eye = TVector::Create(0.5, 0.5, 0.5);
    const auto frame = level::traceRenderFrame(level, 0, eye, 0.0, 0.0);
    check(frame.complete && frame.sectors.size() == kRooms && frame.sectors.front() == 0
            && frame.sectors.back() == static_cast<std::int32_t>(kRooms - 1) && frame.work == kRooms - 1
            && frame.portalCrossings == kRooms - 1,
        "a frame through twenty thousand rooms in a row lists them all, nearest first");
    const auto short6 = level::traceRenderFrame(longCorridor(6), 0, eye, 0.0, 0.0);
    const auto editor6 = level::traceRenderFrame(corridor(6), 0, eye, 0.0, 0.0);
    check(short6.sectors == editor6.sectors && short6.work == editor6.work
            && short6.portalCrossings == editor6.portalCrossings,
        "the copied corridor is the editor-built corridor to the walk");

    // The work limit still ends the walk at the same portal, however deep it is.
    const auto starved = level::traceRenderFrame(level, 0, eye, 0.0, 0.0, {}, 12'345);
    check(!starved.complete && starved.sectors.size() == 12'346 && starved.work == 12'345,
        "the work limit ends a long walk at the portal it runs out on");

    const std::array ends{ level::RenderViewpoint{ 0, eye, level::RenderHeading{ 0.0, 0.0 } },
        level::RenderViewpoint{ static_cast<std::int32_t>(kRooms - 1),
            TVector::Create(0.5, static_cast<double>(kRooms) - 0.5, 0.5), level::RenderHeading{ 180.0, 0.0 } } };
    const auto report = level::auditRenderBudget(level, ends);
    check(report.complete && report.views.size() == 2 && report.views[0].visibleSectors == kRooms
            && report.views[1].visibleSectors == kRooms && report.overSectorLimit == 2,
        "the audit reports a twenty-thousand-room frame from either end");
}

void testRevisitedRoomsKeepTheirOrderAndWork()
{
    // Four rooms around a pillar: 0 - 1 - 3 and 0 - 2 - 3. Room 3 is reached by two chains of portals, and a
    // room on the chain in progress is never entered again.
    Level level{};
    level.kind = ProjectType::JKDF2;
    const auto box = [&level](const double x, const double y)
    {
        (void)level::levelCreateSectorPrimitiveBox(level, level::SectorPrimitive::Cube, TVector::Create(x, y, 0),
            TVector::Create(x + 1, y + 1, 1));
    };
    box(0, 0);
    box(0, 1);
    box(1, 0);
    box(1, 1);
    const auto join = [&level](const std::int32_t a, const std::int32_t b, const TVector& fromAToB)
    {
        const std::int32_t out = faceToward(level.sectors[static_cast<std::size_t>(a)],
            TVector::Create(-fromAToB.x, -fromAToB.y, -fromAToB.z));
        const std::int32_t in = faceToward(level.sectors[static_cast<std::size_t>(b)], fromAToB);
        check(out >= 0 && in >= 0 && level::levelSysAdjoinSurfaces(level, SurfaceRef{ a, out }, SurfaceRef{ b, in }, true),
            "test setup joins two rooms of the ring");
        for ( const SurfaceRef ref : { SurfaceRef{ a, out }, SurfaceRef{ b, in } } )
        {
            Surface& surface = level.sectors[static_cast<std::size_t>(ref.sector)].surfaces[static_cast<std::size_t>(ref.surface)];
            surface.geo = 0;
            surface.adjoinFlags = 7;
            surface.faceFlags = 0;
        }
    };
    join(0, 1, TVector::Create(0, 1, 0));
    join(0, 2, TVector::Create(1, 0, 0));
    join(1, 3, TVector::Create(1, 0, 0));
    join(2, 3, TVector::Create(0, 1, 0));
    // From the outer corner of room 0, looking at the shared corner of all four.
    const auto frame = level::traceRenderFrame(level, 0, TVector::Create(0.1, 0.1, 0.5), -45.0, 0.0);
    check(frame.complete && frame.sectors.size() == 4 && frame.sectors[0] == 0,
        "a ring of rooms is listed once each");
    // Room 3 is entered from room 1 and again from room 2. Its two portals face away from the eye, so each visit
    // tests the one that is not on the chain and goes no further.
    check(frame.portalCrossings == 4 && frame.work == 6,
        "a room reached by two chains of portals is walked once for each chain");
    const auto again = level::traceRenderFrame(level, 0, TVector::Create(0.1, 0.1, 0.5), -45.0, 0.0);
    check(again.sectors == frame.sectors && again.work == frame.work && again.portalCrossings == frame.portalCrossings,
        "the same frame gives the same list, work and crossings");
}

} // namespace

void runRenderBudgetTests()
{
    testFrameFollowsOpenPortals();
    testFrameRefusesBadInput();
    testAuditFindsFramesOverTheRetailLimit();
    testAuditSharesWorkAcrossPosesAndReportsBothHeadings();
    testRevisitedRoomsKeepTheirOrderAndWork();
    testLongPortalChainsAreWalkedWithoutDeepCalls();
}

} // namespace sed::tests
