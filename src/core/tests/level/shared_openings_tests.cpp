#include "sed/assets/jkl.hpp"
#include "sed/assets/sed.hpp"
#include "sed/level.hpp"
#include "sed/level/build.hpp"
#include "sed/level/cleave.hpp"
#include "sed/level/edit.hpp"
#include "sed/level/geometry.hpp"
#include "sed/level/merge.hpp"
#include "sed/level/retail_and_portal_hygiene.hpp"
#include "sed/level/sector_carve_tools.hpp"
#include "sed/level/shared_openings.hpp"
#include "sed/level/surface_validation.hpp"
#include "sed/level/transform.hpp"
#include "sed/level/vertex_position.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <iostream>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace
{

using sed::Level;
using sed::Surface;
using sed::SurfaceRef;
using sed::TVector;
using sed::level::OpeningLink;

int g_failures = 0;

void check(const bool condition, const std::string& message)
{
    if ( !condition )
    {
        ++g_failures;
        std::cerr << "FAIL: " << message << '\n';
    }
}

Surface& at(Level& level, const SurfaceRef ref)
{
    return level.sectors.at(static_cast<std::size_t>(ref.sector)).surfaces.at(static_cast<std::size_t>(ref.surface));
}

const Surface& at(const Level& level, const SurfaceRef ref)
{
    return level.sectors.at(static_cast<std::size_t>(ref.sector)).surfaces.at(static_cast<std::size_t>(ref.surface));
}

/** The face of a box room whose normal points along `direction`. */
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

constexpr std::int32_t kGroundFlags = sed::SF_Floor | sed::SF_Collision | 0x20000;
constexpr std::uint32_t kGroundFaceFlags = 1u;

struct RoadFixture
{
    Level level{};
    /** The side wall of each of the three road rooms, in road order. */
    std::vector<SurfaceRef> sides{};
    /** The outdoor room's floor: the back face all three sides share. */
    SurfaceRef back{};
};

/** Makes one wall a clear window onto `back`, remembering the wall as RED's own adjoin commands do. */
void openOnto(Level& level, const SurfaceRef side, const SurfaceRef back)
{
    Surface& window = at(level, side);
    window.preAdjoinMemory = sed::PreAdjoinSurfaceMemory{ window.material, window.nMat, window.surfaceFlags,
        window.faceFlags, window.geo, window.light, window.tex, window.extraLight, window.uScale, window.vScale,
        window.texVertices };
    window.adjoin = back;
    window.adjoinFlags = sed::SAF_Visible | sed::SAF_AllowSoundPass;
    window.geo = 0;
    window.material.clear();
    window.nMat = -1;
}

bool looksLikeGround(const Surface& face)
{
    return face.surfaceFlags == kGroundFlags && face.faceFlags == kGroundFaceFlags && face.geo == 4
        && face.material == "road.mat";
}

/** Three joined road rooms inside one large outdoor room, each with one open side onto it. */
RoadFixture makeRoad(const bool openWindows = true)
{
    RoadFixture out{};
    Level& level = out.level;
    level.kind = sed::ProjectType::JKDF2;
    level.header.version = 1;
    level.uvCoordinateSpace = sed::UvCoordinateSpace::TexturePixels;
    level.materials = { "road.mat", "sky.mat" };
    level.colormaps = { "dflt.cmp" };
    const auto cube = sed::level::makeSectorPrimitiveShape(level.kind, sed::level::SectorPrimitive::Cube);
    for ( int i = 0; i < 3; ++i )
    {
        const double x = 2.0 * i;
        check(sed::level::levelCreateSectorFromShapeBox(level, cube, { x, 0.0, 0.0 }, { x + 2.0, 2.0, 2.0 }) == i,
            "fixture road room created");
    }
    check(sed::level::levelCreateSectorFromShapeBox(level, cube, { -20.0, -20.0, -10.0 }, { 26.0, 22.0, 30.0 }) == 3,
        "fixture outdoor room created");
    for ( auto& sector : level.sectors )
    {
        for ( auto& surface : sector.surfaces )
        {
            surface.material = "road.mat";
            surface.nMat = 0;
        }
    }
    check(sed::level::levelAdjoinSectors(level, 0, 1) && sed::level::levelAdjoinSectors(level, 1, 2),
        "fixture road rooms joined");
    out.back = faceToward(level, 3, { 0.0, 0.0, 1.0 });
    // The back is drawn as ground, with flags of its own that must survive every edit to its windows.
    at(level, out.back).surfaceFlags = kGroundFlags;
    at(level, out.back).faceFlags = kGroundFaceFlags;
    for ( int i = 0; i < 3; ++i )
    {
        out.sides.push_back(faceToward(level, i, { 0.0, 1.0, 0.0 }));
    }
    if ( !openWindows )
    {
        return out;
    }
    for ( const SurfaceRef side : out.sides )
    {
        openOnto(level, side, out.back);
    }
    at(level, out.back).adjoin = out.sides.front();
    at(level, out.back).adjoinFlags = 0;
    return out;
}

std::string saved(const Level& level)
{
    std::ostringstream out;
    sed::assets::saveToJKL(level, out);
    return out.str();
}

Level loaded(const std::string& text)
{
    std::istringstream in(text);
    return sed::assets::loadFromJKL(in);
}

std::size_t adjoinRecords(const std::string& text)
{
    const std::string key = "WORLD ADJOINS ";
    const std::size_t at = text.find(key);
    return at == std::string::npos ? 0u : static_cast<std::size_t>(std::stoul(text.substr(at + key.size())));
}

void testClassifiesOpenings()
{
    RoadFixture road = makeRoad();
    const Level& level = road.level;
    using sed::level::levelOpeningLink;
    check(levelOpeningLink(level, road.sides[0]) == OpeningLink::Paired, "the first window and the back name each other");
    check(levelOpeningLink(level, road.back) == OpeningLink::Paired, "the back is paired with its first window");
    check(levelOpeningLink(level, road.sides[1]) == OpeningLink::Shared
            && levelOpeningLink(level, road.sides[2]) == OpeningLink::Shared,
        "later windows borrow the back");
    check(levelOpeningLink(level, faceToward(level, 0, { 0.0, -1.0, 0.0 })) == OpeningLink::None, "a wall has no link");
    check(sed::level::surfaceIsClosedBack(at(level, road.back)), "nothing sees or passes back through the shared back");
    check(!sed::level::surfaceIsClosedBack(at(level, road.sides[0])), "a window is not a closed back");
    for ( const SurfaceRef side : road.sides )
    {
        check(sed::level::surfaceIsOneWayOpening(level, side), "every window onto a closed back is a one-way opening");
    }
    const SurfaceRef doorway = faceToward(level, 0, { -1.0, 0.0, 0.0 });
    check(at(level, doorway).adjoin.has_value() && !sed::level::surfaceIsOneWayOpening(level, doorway),
        "an ordinary doorway is not a one-way opening");

    at(road.level, road.back).adjoin.reset();
    check(levelOpeningLink(level, road.sides[1]) == OpeningLink::Unanswered, "a back without an opening is unanswered");
    at(road.level, road.sides[1]).adjoin = SurfaceRef{ 9, 0 };
    check(levelOpeningLink(level, road.sides[1]) == OpeningLink::Broken, "a reference outside the level is broken");
    at(road.level, road.sides[1]).adjoin = road.sides[1];
    check(levelOpeningLink(level, road.sides[1]) == OpeningLink::Broken, "a face cannot open onto itself");
    check(levelOpeningLink(level, SurfaceRef{ 0, 99 }) == OpeningLink::Broken, "a face outside the level is broken");
}

void testDamagedDoorways()
{
    // A window and a doorway whose far side names someone else look alike in the references. Only the place tells them
    // apart: the damaged doorway borrows the very face behind it, and edits must go on refusing it.
    RoadFixture road = makeRoad();
    const auto agrees = [](const Level& level)
    {
        const sed::level::StandaloneOpenings all(level);
        for ( std::size_t sector = 0; sector < level.sectors.size(); ++sector )
        {
            for ( std::size_t surface = 0; surface < level.sectors[sector].surfaces.size(); ++surface )
            {
                const SurfaceRef ref{ static_cast<std::int32_t>(sector), static_cast<std::int32_t>(surface) };
                if ( all.contains(ref) != sed::level::openingStandsAlone(level, ref) )
                {
                    return false;
                }
            }
        }
        return true;
    };
    for ( const SurfaceRef ref : { road.sides[0], road.sides[1], road.sides[2], road.back } )
    {
        check(sed::level::openingStandsAlone(road.level, ref), "windows and their back stand alone");
    }
    check(agrees(road.level), "the whole-level answer agrees with the single one on a sound level");

    const SurfaceRef doorway = faceToward(road.level, 0, { -1.0, 0.0, 0.0 });
    const SurfaceRef behind = *at(road.level, doorway).adjoin;
    at(road.level, behind).adjoin = faceToward(road.level, 1, { -1.0, 0.0, 0.0 });
    check(sed::level::levelOpeningLink(road.level, doorway) == OpeningLink::Shared, "the doorway's far side names another face");
    check(!sed::level::openingStandsAlone(road.level, doorway), "a damaged doorway is no window");
    check(agrees(road.level), "the whole-level answer agrees with the single one on a damaged level");
}

void testFindsFaultyWindows()
{
    RoadFixture road = makeRoad();
    Level& level = road.level;
    for ( const SurfaceRef side : road.sides )
    {
        check(sed::level::openingIsInsideFarRoom(level, side), "a window inside the outdoor room is sound");
        check(!sed::level::openingIsOneWayForPlayers(level, side), "players cannot leave through it");
    }
    at(level, road.sides[2]).adjoinFlags |= sed::SAF_Move;
    check(sed::level::openingIsOneWayForPlayers(level, road.sides[2]), "an open window is a way out without a way back");
    at(level, road.sides[2]).adjoinFlags |= sed::SAF_NoPlayerMove;
    check(!sed::level::openingIsOneWayForPlayers(level, road.sides[2]), "one that only shots pass is not");
    check(!sed::level::openingIsOneWayForPlayers(level, road.back), "the back is no way out");
    check(!sed::level::openingIsOneWayForPlayers(level, faceToward(level, 0, { -1.0, 0.0, 0.0 })), "nor is a doorway");
    const std::int32_t room[] = { 2 };
    check(sed::level::levelTranslateSectorsChecked(level, room, 100.0, 0.0, 0.0), "a road room moves out of the outdoor room");
    check(!sed::level::openingIsInsideFarRoom(level, road.sides[2]), "its window is then outside");
    check(!sed::level::openingIsInsideFarRoom(level, faceToward(level, 0, { 0.0, -1.0, 0.0 })), "a wall opens onto nothing");
}

void testListsSharedBacks()
{
    const RoadFixture road = makeRoad();
    const auto shared = sed::level::levelSharedOpenings(road.level);
    check(shared.size() == 1, "one shared back is listed");
    if ( shared.size() == 1 )
    {
        check(shared[0].back == road.back && shared[0].partner == road.sides[0], "the list names the back and its partner");
        check(shared[0].borrowers == std::vector<SurfaceRef>({ road.sides[1], road.sides[2] }),
            "the list names the windows that borrow it, in level order");
    }
    check(sed::level::levelSharedOpenings(makeRoad(false).level).empty(), "a level without shared openings lists none");
}

void testJklRoundTrip()
{
    const RoadFixture road = makeRoad();
    const std::string text = saved(road.level);
    // Two road doorways (two records each), three windows and their one back.
    check(adjoinRecords(text) == 8, "each window writes one record and the back is written once");
    const Level again = loaded(text);
    check(again.sectors.size() == 4, "the saved level loads");
    for ( std::size_t i = 0; i < road.sides.size(); ++i )
    {
        const Surface& window = at(again, road.sides[i]);
        check(window.adjoin == std::optional<SurfaceRef>(road.back), "window " + std::to_string(i) + " still opens onto the back");
        check(window.adjoinFlags == (sed::SAF_Visible | sed::SAF_AllowSoundPass), "window flags survive");
        check(window.geo == 0 && window.surfaceFlags == at(road.level, road.sides[i]).surfaceFlags, "window look survives");
    }
    check(at(again, road.back).adjoin == std::optional<SurfaceRef>(road.sides[0]), "the back keeps its own partner");
    check(at(again, road.back).adjoinFlags == 0, "the back stays closed");
    check(saved(again) == saved(loaded(saved(again))), "saving again is stable");
}

void testJklAfterRenumbering()
{
    // Removing an unrelated room drops the file's original numbering, so the records are built afresh.
    RoadFixture road = makeRoad();
    const auto cube = sed::level::makeSectorPrimitiveShape(road.level.kind, sed::level::SectorPrimitive::Cube);
    check(sed::level::levelCreateSectorFromShapeBox(road.level, cube, { 100.0, 0.0, 0.0 }, { 102.0, 2.0, 2.0 }) == 4,
        "spare room created");
    Level level = loaded(saved(road.level));
    check(sed::level::levelDeleteSector(level, 4), "spare room removed");
    const Level again = loaded(saved(level));
    for ( const SurfaceRef side : road.sides )
    {
        check(at(again, side).adjoin == std::optional<SurfaceRef>(road.back), "windows survive a renumbered save");
    }
}

void testJklWithoutAnyPartner()
{
    // An older edit may have left the back without a partner. The first window becomes it.
    RoadFixture road = makeRoad();
    at(road.level, road.back).adjoin.reset();
    const Level again = loaded(saved(road.level));
    check(at(again, road.back).adjoin == std::optional<SurfaceRef>(road.sides[0]), "the first window answers for the back");
    check(at(again, road.sides[2]).adjoin == std::optional<SurfaceRef>(road.back), "the others share it");
}

void testChainedReferences()
{
    // A window whose far face itself borrows a back: still one record each.
    RoadFixture road = makeRoad();
    const SurfaceRef extra = faceToward(road.level, 0, { 0.0, -1.0, 0.0 });
    at(road.level, extra).adjoin = road.sides[1];
    at(road.level, extra).adjoinFlags = sed::SAF_Visible;
    const Level again = loaded(saved(road.level));
    check(at(again, extra).adjoin == std::optional<SurfaceRef>(road.sides[1]), "a chained reference survives");
    check(at(again, road.sides[1]).adjoin == std::optional<SurfaceRef>(road.back), "the link it points at survives");
}

void testNativeRoundTrip()
{
    const RoadFixture road = makeRoad();
    std::stringstream file(std::ios::in | std::ios::out | std::ios::binary);
    sed::assets::saveToSED(road.level, file);
    file.seekg(0);
    const Level again = sed::assets::loadFromSED(file);
    for ( const SurfaceRef side : road.sides )
    {
        check(at(again, side).adjoin == std::optional<SurfaceRef>(road.back), "the native project keeps shared openings");
    }
}

void testUnadjoinHandsTheBackOver()
{
    RoadFixture road = makeRoad();
    Level& level = road.level;
    check(sed::level::levelUnadjoinSurface(level, road.sides[0]), "the back's own partner closes");
    check(!at(level, road.sides[0]).adjoin && at(level, road.sides[0]).geo == 4
            && (at(level, road.sides[0]).surfaceFlags & sed::SF_Collision) != 0,
        "the closed window is a wall again");
    check(at(level, road.back).adjoin == std::optional<SurfaceRef>(road.sides[1]), "the next window takes the back over");
    check(at(level, road.back).adjoinFlags == 0 && looksLikeGround(at(level, road.back)), "the back keeps its look");
    check(sed::level::levelUnadjoinSurface(level, road.sides[2]), "a borrowing window closes");
    check(at(level, road.back).adjoin == std::optional<SurfaceRef>(road.sides[1]), "closing a borrower leaves the pair alone");
    check(sed::level::levelUnadjoinSurface(level, road.sides[1]), "the last window closes");
    check(!at(level, road.back).adjoin && looksLikeGround(at(level, road.back)),
        "a back that was always a closed wall is left exactly as it was");
}

void testUnadjoinFromTheBack()
{
    RoadFixture road = makeRoad();
    check(sed::level::levelUnadjoinSurface(road.level, road.back), "the back itself can be closed");
    for ( const SurfaceRef side : road.sides )
    {
        check(!at(road.level, side).adjoin && at(road.level, side).geo == 4, "closing the back closes every window onto it");
    }
    check(!at(road.level, road.back).adjoin && looksLikeGround(at(road.level, road.back)), "the back is plain ground again");

    RoadFixture remembered = makeRoad();
    const Level closed = makeRoad(false).level;
    check(sed::level::levelUnadjoinSurfaceRestoringMemory(remembered.level, remembered.back),
        "the back can be closed with every wall restored");
    for ( const SurfaceRef side : remembered.sides )
    {
        const Surface& wall = at(remembered.level, side);
        const Surface& old = at(closed, side);
        check(!wall.adjoin && wall.material == old.material && wall.nMat == old.nMat && wall.surfaceFlags == old.surfaceFlags,
            "each window gets its own wall back");
    }

    RoadFixture partner = makeRoad();
    at(partner.level, partner.back).preAdjoinMemory = sed::PreAdjoinSurfaceMemory{ "sky.mat", 1 };
    check(sed::level::levelUnadjoinSurfaceRestoringMemory(partner.level, partner.sides[0]), "the partner closes");
    check(looksLikeGround(at(partner.level, partner.back)) && at(partner.level, partner.back).preAdjoinMemory.has_value(),
        "a back still in use is not restored");
}

void testUnadjoinOrdinaryPairs()
{
    // A doorway between two rooms still closes on both sides, also when one side was closed to sight and movement.
    for ( const bool closedSide : { false, true } )
    {
        RoadFixture road = makeRoad(false);
        const SurfaceRef door = faceToward(road.level, 0, { -1.0, 0.0, 0.0 });
        const SurfaceRef far = *at(road.level, door).adjoin;
        if ( closedSide )
        {
            at(road.level, far).adjoinFlags = 0;
        }
        check(!sed::level::openingStandsAlone(road.level, door) && !sed::level::openingStandsAlone(road.level, far),
            "the two sides of a doorway are mirror images");
        check(sed::level::levelUnadjoinSurface(road.level, door), "a doorway closes");
        for ( const SurfaceRef side : { door, far } )
        {
            check(!at(road.level, side).adjoin && at(road.level, side).geo == 4
                    && at(road.level, side).surfaceFlags == sed::SF_Collision,
                "both sides of a doorway become walls");
        }
    }
}

void testDeletingRooms()
{
    RoadFixture road = makeRoad();
    check(sed::level::levelDeleteSector(road.level, 0), "the room with the back's partner is deleted");
    const SurfaceRef back{ 2, road.back.surface };
    check(at(road.level, back).adjoin == std::optional<SurfaceRef>(SurfaceRef{ 0, road.sides[1].surface }),
        "the next room's window takes the back over");
    check(at(road.level, SurfaceRef{ 1, road.sides[2].surface }).adjoin == std::optional<SurfaceRef>(back),
        "the remaining window still opens onto the back");
    check(looksLikeGround(at(road.level, back)), "the back keeps its look");
    check(sed::level::levelDeleteSector(road.level, 0) && sed::level::levelDeleteSector(road.level, 0),
        "the other road rooms are deleted");
    check(!at(road.level, SurfaceRef{ 0, road.back.surface }).adjoin && looksLikeGround(at(road.level, SurfaceRef{ 0, road.back.surface })),
        "without windows the back is plain ground");

    RoadFixture outdoors = makeRoad();
    check(sed::level::levelDeleteSector(outdoors.level, 3), "the outdoor room is deleted");
    for ( const SurfaceRef side : outdoors.sides )
    {
        check(!at(outdoors.level, side).adjoin && at(outdoors.level, side).geo == 4, "its windows become walls");
    }
}

void testDeletingFaces()
{
    RoadFixture road = makeRoad();
    check(sed::level::levelDeleteSurface(road.level, road.sides[0]), "the partner window's face is deleted");
    check(at(road.level, road.back).adjoin == std::optional<SurfaceRef>(road.sides[1]), "the next window takes the back over");
    check(looksLikeGround(at(road.level, road.back)), "the back keeps its look when a window's face is deleted");
}

void testCuttingAWindow()
{
    RoadFixture road = makeRoad();
    Level& level = road.level;
    // Cut the middle road room across the road: its open side becomes two windows.
    check(sed::level::levelCleaveSector(level, 1, { 1.0, 0.0, 0.0 }, 3.0, 0.0, 0.0), "a road room with an open side can be cut");
    check(level.sectors.size() == 5, "the cut makes one more room");
    std::size_t windows = 0;
    double width = 0.0;
    for ( const std::int32_t sector : { 1, 4 } )
    {
        const SurfaceRef side = faceToward(level, sector, { 0.0, 1.0, 0.0 });
        const Surface& window = at(level, side);
        if ( window.adjoin == std::optional<SurfaceRef>(road.back) && window.geo == 0
            && window.adjoinFlags == (sed::SAF_Visible | sed::SAF_AllowSoundPass) )
        {
            ++windows;
        }
        double low = 1.0e9;
        double high = -1.0e9;
        for ( const std::int32_t vertex : window.vertices )
        {
            const auto& v = level.sectors[static_cast<std::size_t>(sector)].vertices[static_cast<std::size_t>(vertex)];
            low = std::min(low, v.x);
            high = std::max(high, v.x);
        }
        width += high - low;
    }
    check(windows == 2, "both halves still look onto the same back");
    check(std::abs(width - 2.0) < 1.0e-9, "the two windows cover the old one");
    check(at(level, road.back).adjoin == std::optional<SurfaceRef>(road.sides[0]), "the back is untouched");
    check(level.sectors[3].surfaces.size() == 6, "the outdoor room gains no faces");
    check(!saved(level).empty(), "the cut level saves");

    RoadFixture partner = makeRoad();
    check(sed::level::levelCleaveSector(partner.level, 0, { 1.0, 0.0, 0.0 }, 1.0, 0.0, 0.0),
        "the room of the back's own partner can be cut");
    const auto shared = sed::level::levelSharedOpenings(partner.level);
    check(shared.size() == 1 && shared[0].back == partner.back && shared[0].borrowers.size() == 3,
        "the back keeps one partner and gains the new half");
    check(!saved(partner.level).empty(), "that level saves too");

    // One window alone: its far face is no mirror image either, only a wall elsewhere in the outdoor room.
    RoadFixture single = makeRoad(false);
    openOnto(single.level, single.sides[1], single.back);
    at(single.level, single.back).adjoin = single.sides[1];
    at(single.level, single.back).adjoinFlags = 0;
    check(sed::level::levelCleaveSector(single.level, 1, { 1.0, 0.0, 0.0 }, 3.0, 0.0, 0.0), "a room with the only window can be cut");
    check(sed::level::levelSharedOpenings(single.level).size() == 1 && looksLikeGround(at(single.level, single.back)),
        "its two halves share the back");
}

void testCuttingOneFace()
{
    RoadFixture road = makeRoad();
    const SurfaceRef window = road.sides[1];
    const std::size_t faces = road.level.sectors[1].surfaces.size();
    check(sed::level::levelCleaveSurface(road.level, window, { 1.0, 0.0, 0.0 }, 3.0, 0.0, 0.0), "one window's face can be cut");
    check(road.level.sectors[1].surfaces.size() == faces + 1, "the cut makes one more face");
    const SurfaceRef added{ 1, static_cast<std::int32_t>(faces) };
    check(at(road.level, window).adjoin == std::optional<SurfaceRef>(road.back)
            && at(road.level, added).adjoin == std::optional<SurfaceRef>(road.back),
        "both parts look onto the same back");
    check(road.level.sectors[3].surfaces.size() == 6, "nothing in the outdoor room is cut");
    // The road's own floor and doorways keep their corners in step with their neighbours.
    const Level again = loaded(saved(road.level));
    check(again.sectors[1].surfaces.size() == faces + 1, "the cut level saves and loads");
}

void testCuttingTheOutdoorRoom()
{
    RoadFixture road = makeRoad();
    Level& level = road.level;
    check(sed::level::levelCleaveSector(level, 3, { 1.0, 0.0, 0.0 }, 10.0, 0.0, 0.0), "the outdoor room can be cut");
    check(level.sectors.size() == 5, "the cut makes one more outdoor room");
    const auto shared = sed::level::levelSharedOpenings(level);
    check(shared.size() == 1 && shared[0].borrowers.size() == 2, "the windows still share one back");
    for ( const SurfaceRef side : road.sides )
    {
        check(at(level, side).adjoin == std::optional<SurfaceRef>(shared.empty() ? SurfaceRef{} : shared[0].back),
            "each window opens onto the part that kept the back");
    }
    std::size_t ground = 0;
    for ( const std::int32_t sector : { 3, 4 } )
    {
        const Surface& face = at(level, faceToward(level, sector, { 0.0, 0.0, 1.0 }));
        ground += looksLikeGround(face);
    }
    check(ground == 2, "both halves of the ground look as before");
    check(!saved(level).empty(), "the cut outdoor room saves");
}

void testExtrudingBesideAWindow()
{
    RoadFixture road = makeRoad();
    const SurfaceRef end = faceToward(road.level, 0, { 1.0, 0.0, 0.0 });
    check(!at(road.level, end).adjoin, "the road starts with a wall");
    check(sed::level::levelExtrudeSurface(road.level, end, 2.0), "a room with a window can grow a new room");
    check(road.level.sectors.size() == 5 && at(road.level, end).adjoin.has_value(), "the new room is joined");
    for ( const SurfaceRef side : road.sides )
    {
        check(at(road.level, side).adjoin == std::optional<SurfaceRef>(road.back), "the windows are untouched");
    }
    check(!saved(road.level).empty(), "the longer road saves");
}

void testSplittingFacesByCorners()
{
    RoadFixture road = makeRoad();
    const auto split = sed::level::levelSplitOversizedFaces(road.level, 3);
    check(split.facesSplit > 0, "every four-cornered face is split");
    std::size_t windows = 0;
    for ( const auto& sector : road.level.sectors )
    {
        for ( const auto& surface : sector.surfaces )
        {
            check(surface.vertices.size() == 3, "only triangles are left");
            check(surface.adjoin.has_value() || surface.geo != 0, "no undrawn hole is left behind");
            windows += surface.adjoin == std::optional<SurfaceRef>(road.back) && surface.geo == 0;
        }
    }
    check(windows == 6, "both halves of each window open onto the back");
    check(looksLikeGround(at(road.level, road.back))
            && at(road.level, road.back).adjoin == std::optional<SurfaceRef>(road.sides[0]),
        "the first half of the back stays paired with its window");
    std::size_t backs = 0;
    for ( const auto& surface : road.level.sectors[3].surfaces )
    {
        backs += surface.adjoin.has_value();
    }
    check(backs == 1, "the other half of the back is plain ground");
    check(!saved(road.level).empty(), "the split level saves");
}

void testPortalHygiene()
{
    RoadFixture road = makeRoad();
    at(road.level, road.back).surfaceFlags = sed::SF_Collision | sed::SF_SkyHorizon;
    at(road.level, road.back).light = 0;
    const auto report = sed::level::auditPortalAndSkyHygiene(road.level);
    check(report.findings.empty(), "windows onto a drawn sky are no fault");
}

void testMergingRooms()
{
    for ( const std::int32_t first : { 0, 1 } )
    {
        RoadFixture road = makeRoad();
        const auto merged = sed::level::levelMergeSectors(road.level, first, first + 1);
        check(merged == std::optional<std::int32_t>(first), "two road rooms with windows merge");
        check(road.level.sectors.size() == 3, "one room fewer");
        const SurfaceRef back{ 2, road.back.surface };
        std::size_t windows = 0;
        for ( const auto& surface : road.level.sectors[static_cast<std::size_t>(first)].surfaces )
        {
            windows += surface.adjoin == std::optional<SurfaceRef>(back) && surface.geo == 0;
        }
        check(windows == 2, "the merged room keeps both windows");
        check(looksLikeGround(at(road.level, back)) && at(road.level, back).adjoin
                && at(road.level, *at(road.level, back).adjoin).adjoin == std::optional<SurfaceRef>(back),
            "the back is still paired with one of them");
        check(!saved(road.level).empty(), "the merged road saves");
    }
}

bool sameCorners(const sed::Sector& a, const sed::Sector& b)
{
    return std::equal(a.vertices.begin(), a.vertices.end(), b.vertices.begin(), b.vertices.end(),
        [](const sed::Vertex& p, const sed::Vertex& q) { return p.x == q.x && p.y == q.y && p.z == q.z; });
}

void testMovingRoomsAndFaces()
{
    // Moving a road room or its open side must not drag the ground outside along with it.
    const RoadFixture before = makeRoad();
    const TVector up{ 0.0, 0.0, 1.0 };
    const std::int32_t room[] = { 1 };
    const std::int32_t firstRoom[] = { 0 };
    const auto unmoved = [&before](const RoadFixture& road, const std::string& how)
    {
        check(sameCorners(road.level.sectors[3], before.level.sectors[3]), how + ": the outdoor room keeps its corners");
        check(!sameCorners(road.level.sectors[1], before.level.sectors[1]) || !sameCorners(road.level.sectors[0], before.level.sectors[0]),
            how + ": the road itself moves");
        for ( const SurfaceRef side : road.sides )
        {
            check(at(road.level, side).adjoin == std::optional<SurfaceRef>(road.back), how + ": the windows stay open");
        }
    };
    const sed::ScaleData larger{ .cx = 3.0, .cy = 1.0, .cz = 1.0, .sfactor = 1.5 };
    for ( const auto selection : { std::span<const std::int32_t>(room), std::span<const std::int32_t>(firstRoom) } )
    {
        RoadFixture moved = makeRoad();
        check(sed::level::levelTranslateSectorsChecked(moved.level, selection, 0.0, 0.5, 0.0), "room moved");
        unmoved(moved, "moving a room");
        RoadFixture turned = makeRoad();
        check(sed::level::levelRotateSectorsChecked(turned.level, selection, up, 3.0, 1.0, 1.0, 10.0), "room turned");
        unmoved(turned, "turning a room");
        RoadFixture scaled = makeRoad();
        check(sed::level::levelScaleSectorsChecked(scaled.level, selection, larger, true), "room scaled");
        unmoved(scaled, "scaling a room");
        check(at(scaled.level, scaled.back).uScale == at(before.level, before.back).uScale, "scaling a room leaves the ground's texture");
    }
    for ( const SurfaceRef side : { before.sides[0], before.sides[1] } )
    {
        const SurfaceRef faces[] = { side };
        RoadFixture moved = makeRoad();
        check(sed::level::levelTranslateSurfacesChecked(moved.level, faces, 0.0, 0.5, 0.0), "open side moved");
        unmoved(moved, "moving an open side");
        RoadFixture turned = makeRoad();
        check(sed::level::levelRotateSurfacesChecked(turned.level, faces, up, 3.0, 1.0, 1.0, 10.0), "open side turned");
        unmoved(turned, "turning an open side");
        RoadFixture scaled = makeRoad();
        check(sed::level::levelScaleSurfacesChecked(scaled.level, faces, larger, true), "open side scaled");
        unmoved(scaled, "scaling an open side");
        // A corner of a box can only stay where it is, but asking for that admits the room's portals first.
        const std::int32_t corner = at(before.level, side).vertices.front();
        const auto& from = before.level.sectors[static_cast<std::size_t>(side.sector)].vertices[static_cast<std::size_t>(corner)];
        RoadFixture dragged = makeRoad();
        const auto result = sed::level::levelSetVertexPositionChecked(
            dragged.level, sed::VertexRef{ side.sector, corner }, TVector{ from.x, from.y, from.z });
        check(result.status == sed::level::VertexPositionStatus::Unchanged,
            "a corner of an open side can be positioned: " + std::string(result.message));
    }

    // Moving the outdoor ground leaves the road where it is.
    RoadFixture sunk = makeRoad();
    const SurfaceRef ground[] = { sunk.back };
    check(sed::level::levelTranslateSurfacesChecked(sunk.level, ground, 0.0, 0.0, -2.0), "the ground moves");
    check(sameCorners(sunk.level.sectors[0], before.level.sectors[0]) && sameCorners(sunk.level.sectors[1], before.level.sectors[1]),
        "the road does not follow the ground");

    // An ordinary doorway still moves as one, also when it is closed to sight and movement from one side.
    for ( const bool closedSide : { false, true } )
    {
        RoadFixture road = makeRoad(false);
        const SurfaceRef door = faceToward(road.level, 0, { -1.0, 0.0, 0.0 });
        const SurfaceRef far = *at(road.level, door).adjoin;
        if ( closedSide )
        {
            at(road.level, far).adjoinFlags = 0;
        }
        const SurfaceRef faces[] = { door };
        check(sed::level::levelTranslateSurfacesChecked(road.level, faces, 0.5, 0.0, 0.0), "doorway moved");
        const auto& far0 = road.level.sectors[static_cast<std::size_t>(far.sector)];
        check(std::all_of(at(road.level, far).vertices.begin(), at(road.level, far).vertices.end(),
                  [&far0](const std::int32_t v) { return far0.vertices[static_cast<std::size_t>(v)].x == 2.5; }),
            "both sides of a doorway move together");
    }
}

void testRoomLookup()
{
    // The outdoor room holds the road rooms' space too. Whatever stands on the road belongs to the road.
    RoadFixture road = makeRoad();
    std::swap(road.level.sectors[0], road.level.sectors[3]);
    for ( auto& sector : road.level.sectors )
    {
        for ( auto& surface : sector.surfaces )
        {
            if ( surface.adjoin && (surface.adjoin->sector == 0 || surface.adjoin->sector == 3) )
            {
                surface.adjoin->sector = 3 - surface.adjoin->sector;
            }
        }
    }
    check(sed::level::levelFindSectorForXYZ(road.level, 1.0, 1.0, 1.0) == 3, "a point on the road is in the road room");
    check(sed::level::levelFindSectorForXYZ(road.level, 3.0, 1.0, 1.0) == 1, "also in the middle of the road");
    check(sed::level::levelFindSectorForXYZ(road.level, 3.0, 10.0, 1.0) == 0, "a point beside the road is outdoors");
    check(sed::level::levelFindSectorForXYZ(road.level, 300.0, 10.0, 1.0) == -1, "a point outside is nowhere");
}

void testOtherGamesStillRefuse()
{
    RoadFixture road = makeRoad();
    road.level.kind = sed::ProjectType::IJIM;
    road.level.header.version = 3;
    road.level.uvCoordinateSpace = sed::UvCoordinateSpace::Normalized;
    bool refused = false;
    try
    {
        (void)saved(road.level);
    }
    catch ( const std::runtime_error& error )
    {
        refused = std::string(error.what()).find("multiple adjoins") != std::string::npos;
    }
    check(refused, "Infernal Machine levels with a shared back are still refused");
}

/** Runs one scenario; a refused save or load is that scenario's failure. */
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
    run("classifies openings", testClassifiesOpenings);
    run("damaged doorways", testDamagedDoorways);
    run("finds faulty windows", testFindsFaultyWindows);
    run("lists shared backs", testListsSharedBacks);
    run("JKL round trip", testJklRoundTrip);
    run("JKL after renumbering", testJklAfterRenumbering);
    run("JKL without any partner", testJklWithoutAnyPartner);
    run("chained references", testChainedReferences);
    run("native round trip", testNativeRoundTrip);
    run("unadjoin hands the back over", testUnadjoinHandsTheBackOver);
    run("unadjoin from the back", testUnadjoinFromTheBack);
    run("deleting rooms", testDeletingRooms);
    run("deleting faces", testDeletingFaces);
    run("unadjoin ordinary pairs", testUnadjoinOrdinaryPairs);
    run("cutting a window", testCuttingAWindow);
    run("cutting one face", testCuttingOneFace);
    run("cutting the outdoor room", testCuttingTheOutdoorRoom);
    run("extruding beside a window", testExtrudingBesideAWindow);
    run("splitting faces by corners", testSplittingFacesByCorners);
    run("portal hygiene", testPortalHygiene);
    run("merging rooms", testMergingRooms);
    run("moving rooms and faces", testMovingRoomsAndFaces);
    run("room lookup", testRoomLookup);
    run("other games", testOtherGamesStillRefuse);
    std::cout << "shared openings tests failures=" << g_failures << '\n';
    return g_failures == 0 ? 0 : 1;
}
