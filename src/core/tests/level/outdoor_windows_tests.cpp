#include "sed/assets/jkl.hpp"
#include "sed/geometry.hpp"
#include "sed/level.hpp"
#include "sed/level/build.hpp"
#include "sed/level/geometry.hpp"
#include "sed/level/outdoor_windows.hpp"
#include "sed/level/render_budget.hpp"
#include "sed/level/sector_carve_tools.hpp"
#include "sed/level/shared_openings.hpp"
#include "sed/level/spatial_selection.hpp"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

namespace
{

using sed::Level;
using sed::Surface;
using sed::SurfaceRef;

int g_failures = 0;

void check(const bool condition, const std::string& message)
{
    if ( !condition )
    {
        ++g_failures;
        std::cerr << "FAIL: " << message << '\n';
    }
}

const Surface& at(const Level& level, const SurfaceRef ref)
{
    return level.sectors.at(static_cast<std::size_t>(ref.sector)).surfaces.at(static_cast<std::size_t>(ref.surface));
}

/** A straight road of `rooms` joined boxes, two units long each. */
Level makeRoad(const int rooms)
{
    Level level{};
    level.kind = sed::ProjectType::JKDF2;
    level.header.version = 1;
    level.uvCoordinateSpace = sed::UvCoordinateSpace::TexturePixels;
    level.materials = { "road.mat" };
    level.colormaps = { "dflt.cmp" };
    const auto cube = sed::level::makeSectorPrimitiveShape(level.kind, sed::level::SectorPrimitive::Cube);
    for ( int i = 0; i < rooms; ++i )
    {
        const double x = 2.0 * i;
        (void)sed::level::levelCreateSectorFromShapeBox(level, cube, { x, 0.0, 0.0 }, { x + 2.0, 2.0, 2.0 });
    }
    for ( auto& sector : level.sectors )
    {
        for ( auto& surface : sector.surfaces )
        {
            surface.material = "road.mat";
            surface.nMat = 0;
        }
    }
    for ( int i = 0; i + 1 < rooms; ++i )
    {
        check(sed::level::levelAdjoinSectors(level, i, i + 1), "fixture road rooms joined");
    }
    return level;
}

std::vector<std::int32_t> allRooms(const int rooms)
{
    std::vector<std::int32_t> out;
    for ( int i = 0; i < rooms; ++i )
    {
        out.push_back(i);
    }
    return out;
}

sed::level::OutdoorSectorOptions shellOptions()
{
    sed::level::OutdoorSectorOptions options{};
    options.minCorner = { -40.0, -40.0, -20.0 };
    options.maxCorner = { 60.0, 40.0, 40.0 };
    options.sideMaterial = "horizon.mat";
    options.topMaterial = "clouds.mat";
    options.groundMaterial = "sand.mat";
    return options;
}

void testAddsShell()
{
    Level level = makeRoad(3);
    const auto built = sed::level::levelAddOutdoorSector(level, shellOptions());
    check(built.ok && built.sector == 3 && level.sectors.size() == 4, "the outdoor room is appended last");
    check(built.inside == allRooms(3) && built.crossing.empty(), "it reports the rooms it holds");
    int horizon = 0;
    int ceiling = 0;
    int ground = 0;
    for ( const Surface& face : level.sectors[3].surfaces )
    {
        if ( face.normal.z > 0.9 )
        {
            ground += face.material == "sand.mat" && (face.surfaceFlags & sed::SF_Floor) != 0
                && (face.surfaceFlags & (sed::SF_SkyHorizon | sed::SF_SkyCeiling)) == 0;
        }
        else if ( face.normal.z < -0.9 )
        {
            ceiling += face.material == "clouds.mat" && (face.surfaceFlags & sed::SF_SkyCeiling) != 0;
        }
        else
        {
            horizon += face.material == "horizon.mat" && (face.surfaceFlags & sed::SF_SkyHorizon) != 0;
        }
        check(face.nMat >= 0 && level.materials.at(static_cast<std::size_t>(face.nMat)) == face.material,
            "each texture is registered");
    }
    check(horizon == 4 && ceiling == 1 && ground == 1, "four horizon sides, a sky ceiling and a floor");

    sed::level::OutdoorSectorOptions narrow = shellOptions();
    narrow.maxCorner.x = 3.0;
    narrow.sky = false;
    narrow.ambient = sed::ColorF{ 0.25f, 0.25f, 0.25f, 1.0f };
    Level second = makeRoad(3);
    const auto partly = sed::level::levelAddOutdoorSector(second, narrow);
    check(partly.ok && partly.inside == std::vector<std::int32_t>{ 0 } && partly.crossing == std::vector<std::int32_t>{ 1 },
        "a room that crosses the boundary is reported apart");
    check(second.sectors[3].ambient.r == 0.25f, "the ambient is applied");
    for ( const Surface& face : second.sectors[3].surfaces )
    {
        check((face.surfaceFlags & (sed::SF_SkyHorizon | sed::SF_SkyCeiling)) == 0, "sky can be left out");
    }
}

void testRefusesBadShell()
{
    Level level = makeRoad(1);
    sed::level::OutdoorSectorOptions flat = shellOptions();
    flat.maxCorner.z = flat.minCorner.z;
    const auto refused = sed::level::levelAddOutdoorSector(level, flat);
    check(!refused.ok && !refused.error.empty() && level.sectors.size() == 1, "a flat room is refused and nothing changes");
    level.kind = sed::ProjectType::IJIM;
    check(!sed::level::levelAddOutdoorSector(level, shellOptions()).ok, "other games are refused");
}

void testOpensWindows()
{
    Level level = makeRoad(3);
    const auto shell = sed::level::levelAddOutdoorSector(level, shellOptions());
    const auto sides = sed::level::levelOutdoorWindowCandidates(level, shell.sector, allRooms(3), { .sides = true, .top = false });
    check(sides.size() == 8, "two long sides per room and the two road ends face sideways");
    const auto tops = sed::level::levelOutdoorWindowCandidates(level, shell.sector, allRooms(3), { .sides = false, .top = true });
    check(tops.size() == 3, "one top per room");
    const std::size_t facesBefore = level.sectors[3].surfaces.size();
    for ( Surface& face : level.sectors[3].surfaces )
    {
        // The shared face must end up marked as the wall it is, even in a room drawn without collision.
        face.surfaceFlags &= ~sed::SF_Collision;
    }
    const auto opened = sed::level::levelOpenOutdoorWindows(level, shell.sector, sides);
    check(opened.ok && opened.opened == 8, "every side opens");
    check(level.sectors[3].surfaces.size() == facesBefore, "the outdoor room gains no faces");
    const Surface& back = at(level, opened.back);
    check(opened.back.sector == shell.sector && back.normal.z > 0.9, "the windows share the ground");
    check(back.material == "sand.mat" && back.geo == 4 && sed::level::surfaceIsClosedBack(back), "the ground still looks like ground");
    check((back.surfaceFlags & sed::SF_Collision) != 0, "the ground is marked solid");
    for ( const SurfaceRef ref : sides )
    {
        const Surface& window = at(level, ref);
        check(window.geo == 0 && window.material.empty() && window.nMat == -1, "a window without glass draws nothing");
        check((window.surfaceFlags & sed::SF_Collision) != 0 && (window.adjoinFlags & sed::SAF_NoPlayerMove) != 0,
            "players stay in");
        check((window.adjoinFlags & sed::SAF_Visible) != 0 && (window.adjoinFlags & sed::SAF_Move) != 0, "shots and sight pass");
        check(sed::level::surfaceIsOneWayOpening(level, ref), "a window looks one way");
    }
    check(sed::level::sectorIsConvex(level.sectors[3]), "the outdoor room stays an ordinary convex room");

    sed::level::OutdoorWindowOptions glazed{};
    glazed.glassMaterial = "glass.mat";
    glazed.passShots = false;
    const auto roof = sed::level::levelOpenOutdoorWindows(level, shell.sector, tops, glazed);
    check(roof.ok && roof.back == opened.back, "later windows use the same shared face");
    const Surface& pane = at(level, tops.front());
    check(pane.geo == 4 && pane.material == "glass.mat" && (pane.faceFlags & sed::FF_Transluent) != 0
            && level.materials.at(static_cast<std::size_t>(pane.nMat)) == "glass.mat",
        "a glazed window draws its pane");
    check((pane.adjoinFlags & sed::SAF_Move) == 0, "glass can stop shots");

    std::ostringstream out;
    sed::assets::saveToJKL(level, out);
    std::istringstream in(out.str());
    const Level again = sed::assets::loadFromJKL(in);
    const auto shared = sed::level::levelSharedOpenings(again);
    check(shared.size() == 1 && shared.front().back == opened.back && shared.front().borrowers.size() == 10,
        "the saved level still shares one face between eleven windows");
}

void testWindowsCanBeClosedAgain()
{
    Level level = makeRoad(2);
    const auto shell = sed::level::levelAddOutdoorSector(level, shellOptions());
    const auto sides = sed::level::levelOutdoorWindowCandidates(level, shell.sector, allRooms(2), { .sides = true, .top = false });
    const Level before = level;
    check(sed::level::levelOpenOutdoorWindows(level, shell.sector, sides).ok, "windows open");
    for ( const SurfaceRef ref : sides )
    {
        check(sed::level::levelUnadjoinSurfaceRestoringMemory(level, ref), "a window closes");
        const Surface& wall = at(level, ref);
        const Surface& old = at(before, ref);
        check(wall.material == old.material && wall.geo == old.geo && wall.surfaceFlags == old.surfaceFlags && !wall.adjoin,
            "the old wall comes back");
    }
    check(at(level, SurfaceRef{ shell.sector, 0 }).adjoin == std::nullopt
            && sed::level::levelSharedOpenings(level).empty(), "nothing is shared any more");
}

void testRefusesBadWindows()
{
    Level level = makeRoad(2);
    const auto shell = sed::level::levelAddOutdoorSector(level, shellOptions());
    const auto sides = sed::level::levelOutdoorWindowCandidates(level, shell.sector, allRooms(2), { .sides = true, .top = false });
    const std::size_t sectors = level.sectors.size();
    const auto refuse = [&](const std::vector<SurfaceRef>& faces, const std::int32_t room, const std::string& why)
    {
        Level copy = level;
        const auto result = sed::level::levelOpenOutdoorWindows(copy, room, faces);
        check(!result.ok && !result.error.empty(), why);
        check(copy.sectors.size() == sectors && sed::level::levelSharedOpenings(copy).empty()
                && !at(copy, sides.front()).adjoin, why + ": nothing changes");
    };
    refuse({}, shell.sector, "no faces");
    refuse({ sides[0], sides[0] }, shell.sector, "a face listed twice");
    refuse({ sides[0], SurfaceRef{ 0, 99 } }, shell.sector, "a face that does not exist");
    refuse({ sides[0], SurfaceRef{ shell.sector, 0 } }, shell.sector, "a face of the outdoor room itself");
    refuse({ sides[0] }, 77, "an outdoor room that does not exist");
    refuse({ sides[0] }, 1, "a face outside the chosen room");
    std::int32_t doorway = -1;
    for ( std::size_t i = 0; i < level.sectors[0].surfaces.size(); ++i )
    {
        doorway = level.sectors[0].surfaces[i].adjoin ? static_cast<std::int32_t>(i) : doorway;
    }
    refuse({ sides[0], SurfaceRef{ 0, doorway } }, shell.sector, "a face that is already an opening");
}

/** The openings the engine's visibility walk tries while a player in `room` looks all the way round. */
std::size_t portalTestsAround(const Level& level, const std::int32_t room, const sed::TVector& eye)
{
    std::size_t tests = 0;
    for ( int step = 0; step < 16; ++step )
    {
        const auto frame = sed::level::traceRenderFrame(level, room, eye, 22.5 * step, 0.0);
        check(frame.complete, "the walk finishes");
        tests += frame.work;
    }
    return tests;
}

/** Rooms overlap the outdoor room by design: where a room is, it is the answer to "which room is this". */
void testPointsBelongToTheRoom()
{
    using sed::level::SpatialMatch;
    Level level = makeRoad(3);
    const auto shell = sed::level::levelAddOutdoorSector(level, shellOptions());
    const auto roomAt = [&level](const sed::TVector& point) { return sed::level::selectSectorAtPoint(level, {}, point); };
    check(roomAt({ 3.0, 1.0, 1.0 }).match == SpatialMatch::ambiguous, "a second room around the first is ambiguous while nothing looks into it");
    std::vector<SurfaceRef> sides;
    for ( std::size_t i = 0; i < level.sectors[0].surfaces.size(); ++i )
    {
        if ( std::abs(level.sectors[0].surfaces[i].normal.y) > 0.9 )
        {
            sides.push_back({ 0, static_cast<std::int32_t>(i) });
        }
    }
    check(sed::level::levelOpenOutdoorWindows(level, shell.sector, sides).opened == 2, "selection fixture");
    const auto inside = roomAt({ 3.0, 1.0, 1.0 });
    check(inside.match == SpatialMatch::unique && inside.target.sector == 1 && inside.candidateCount == 1 && inside.token,
        "a point on the road belongs to the road's room, with or without windows of its own");
    const auto beside = roomAt({ 3.0, 5.0, 1.0 });
    check(beside.match == SpatialMatch::unique && beside.target.sector == shell.sector, "a point beside the road belongs to the outdoor room");
    const auto doorway = roomAt({ 2.0, 1.0, 1.0 });
    check(doorway.match == SpatialMatch::ambiguous && doorway.candidateCount == 2, "a point between two rooms stays ambiguous");
    check(roomAt({ 90.0, 1.0, 1.0 }).match == SpatialMatch::none, "a point outside everything belongs to no room");
}

void testSharingKeepsTheWalkShort()
{
    // Three stretches of road beside each other, each open on both sides, as a winding track has.
    constexpr int kRooms = 8;
    constexpr int kStretches = 3;
    Level shared = makeRoad(kRooms);
    const auto cube = sed::level::makeSectorPrimitiveShape(shared.kind, sed::level::SectorPrimitive::Cube);
    for ( int stretch = 1; stretch < kStretches; ++stretch )
    {
        for ( int i = 0; i < kRooms; ++i )
        {
            const double x = 2.0 * i;
            const double y = 10.0 * stretch;
            const std::int32_t room = sed::level::levelCreateSectorFromShapeBox(
                shared, cube, { x, y, 0.0 }, { x + 2.0, y + 2.0, 2.0 });
            check(i == 0 || sed::level::levelAdjoinSectors(shared, room - 1, room), "fixture stretch joined");
        }
    }
    const int rooms = kRooms * kStretches;
    const auto shell = sed::level::levelAddOutdoorSector(shared, shellOptions());
    const auto sides = sed::level::levelOutdoorWindowCandidates(
        shared, shell.sector, allRooms(rooms), { .sides = true, .top = true });
    check(sed::level::levelOpenOutdoorWindows(shared, shell.sector, sides).ok, "the winding road opens");

    // The same road, but every window has a way back of its own, as an ordinary adjoin has.
    Level paired = shared;
    auto& outdoors = paired.sectors[static_cast<std::size_t>(shell.sector)];
    for ( const SurfaceRef ref : sides )
    {
        auto& owner = paired.sectors[static_cast<std::size_t>(ref.sector)];
        Surface& window = owner.surfaces[static_cast<std::size_t>(ref.surface)];
        Surface back{};
        for ( auto vertex = window.vertices.rbegin(); vertex != window.vertices.rend(); ++vertex )
        {
            const auto& v = owner.vertices[static_cast<std::size_t>(*vertex)];
            back.vertices.push_back(outdoors.newVertex(v.x, v.y, v.z));
        }
        back.texVertices.resize(back.vertices.size());
        back.normal = window.normal * -1.0;
        back.adjoinFlags = sed::SAF_Visible | sed::SAF_AllowSoundPass;
        back.nMat = -1;
        back.adjoin = ref;
        window.adjoin = SurfaceRef{ shell.sector, outdoors.addSurface(back) };
    }
    const std::size_t few = portalTestsAround(shared, kRooms / 2, { kRooms + 1.0, 1.0, 1.0 });
    const std::size_t many = portalTestsAround(paired, kRooms / 2, { kRooms + 1.0, 1.0, 1.0 });
    check(few > 0 && many > few * 10, "one shared way back saves most of the walk (" + std::to_string(few) + " against "
        + std::to_string(many) + ")");
}

} // namespace

int main()
{
    testAddsShell();
    testRefusesBadShell();
    testOpensWindows();
    testWindowsCanBeClosedAgain();
    testRefusesBadWindows();
    testPointsBelongToTheRoom();
    testSharingKeepsTheWalkShort();
    std::cout << "outdoor windows tests failures=" << g_failures << '\n';
    return g_failures == 0 ? 0 : 1;
}
