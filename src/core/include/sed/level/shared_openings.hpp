#pragma once

#include "sed/level.hpp"

#include <cstdint>
#include <optional>
#include <vector>

namespace sed::level
{

/** How an adjoined face relates to the face it opens onto. */
enum class OpeningLink : std::uint8_t
{
    None,       ///< The face is not adjoined.
    Broken,     ///< The reference names no face of this level, or names the face itself.
    Paired,     ///< Both faces name each other: an ordinary adjoin.
    Shared,     ///< The far face is paired with another opening, and this one borrows it.
    Unanswered, ///< The far face is not adjoined at all.
};

/**
 * Classifies one face's adjoin.
 *
 * A level may let many openings use one far face. The engine needs only that
 * face's room, so a road of a hundred rooms can look into one outdoor room
 * that has a single way back. With a way back for every opening, the engine's
 * visibility walk returns through each of them and the work multiplies.
 */
OpeningLink levelOpeningLink(const Level& level, SurfaceRef surface) noexcept;

/**
 * True for an adjoined face that nothing sees or passes through from its own
 * side: its adjoin flags clear both SAF_Visible and SAF_Move. Its outline need
 * not match the opening that uses it.
 */
bool surfaceIsClosedBack(const Surface& surface) noexcept;

/**
 * True when an adjoined face looks one way only: it borrows its far face, or
 * its far face is a closed back. Such an opening is complete in itself, so
 * edits to it leave the far face alone.
 */
bool surfaceIsOneWayOpening(const Level& level, SurfaceRef surface) noexcept;

/**
 * True when edits to the face must leave its far face alone, and the other way round.
 *
 * The two sides of an ordinary adjoin are mirror images, so a cut through one
 * is repeated on the other. That does not hold for a face that borrows a far
 * face somewhere else, nor for a pair whose closed back lies somewhere else or
 * is shared by other openings. A face that borrows the very face behind it is
 * no such window but a damaged adjoin, which edits go on refusing.
 *
 * Corners that an edit adds to either face do not change the answer.
 */
bool openingStandsAlone(const Level& level, SurfaceRef surface) noexcept;

/**
 * openingStandsAlone() for every face of a level, as the level is when this is
 * built. An edit that moves faces needs the answers from before it starts:
 * with one side of an ordinary adjoin moved, the two planes differ too.
 */
class StandaloneOpenings
{
public:
    StandaloneOpenings() = default;
    explicit StandaloneOpenings(const Level& level);

    bool contains(SurfaceRef surface) const noexcept;

private:
    std::vector<SurfaceRef> openings_{};
};

/**
 * The first face in level order whose adjoin names `back`, other than
 * `except`. A negative `except.surface` leaves out the whole room.
 */
std::optional<SurfaceRef> levelFindOpeningOnto(const Level& level, SurfaceRef back, SurfaceRef except) noexcept;

/** Every face whose adjoin names `back`, in level order. */
std::vector<SurfaceRef> levelOpeningsOnto(const Level& level, SurfaceRef back);

/**
 * Prepares a closed back for losing the opening it is paired with: the next
 * opening onto it (never one that `except` leaves out) becomes its partner.
 * Without one the back is no longer adjoined; a back that is drawn keeps its
 * look, since it was a wall all along. Returns false and changes nothing when
 * `back` is not a closed back.
 */
bool levelReleaseClosedBack(Level& level, SurfaceRef back, SurfaceRef except) noexcept;

/**
 * True for a room that has a closed back standing alone: other rooms look into
 * it without being reachable from it, and may lie inside it.
 */
bool sectorIsLookedInto(const Level& level, std::int32_t sector) noexcept;

/** True when an opening lets players through to a room that has no way back for them. */
bool openingIsOneWayForPlayers(const Level& level, SurfaceRef surface) noexcept;

/**
 * True when every corner of an opening lies in the room it opens onto. The
 * engine draws that room around the viewer, so an opening outside it shows the
 * room from the wrong side of its walls. Undrawn closed backs are not walls.
 */
bool openingIsInsideFarRoom(const Level& level, SurfaceRef surface) noexcept;

/** One far face and the openings that use it. */
struct SharedOpening
{
    SurfaceRef back{};
    /** The opening the back is paired with. */
    SurfaceRef partner{};
    /** The other openings that use the back, in level order. */
    std::vector<SurfaceRef> borrowers{};
};

/** Every far face used by more than one opening, in level order. */
std::vector<SharedOpening> levelSharedOpenings(const Level& level);

} // namespace sed::level
