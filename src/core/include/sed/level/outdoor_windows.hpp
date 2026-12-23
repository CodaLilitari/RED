#pragma once

#include "sed/level.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace sed::level
{

/**
 * Settings for one large outdoor room that other rooms look into.
 *
 * The room overlaps the rooms inside it. Players stay in the small rooms, so
 * nothing ever stands in two places at once; the outdoor room holds the sky,
 * the ground and the scenery models that the small rooms' windows show.
 */
struct OutdoorSectorOptions
{
    TVector minCorner{};
    TVector maxCorner{};
    /** Textures for the four sides, the top and the ground. Empty uses `dflt.mat`. */
    std::string sideMaterial{};
    std::string topMaterial{};
    std::string groundMaterial{};
    /** Draw the sides as horizon sky and the top as ceiling sky. */
    bool sky{ true };
    /** Room ambient. Models without their own light use it; unset keeps the editor default. */
    std::optional<ColorF> ambient{};
};

struct OutdoorSectorResult
{
    bool ok{ false };
    std::int32_t sector{ -1 };
    /** Rooms wholly inside the new one, and rooms that cross its boundary. */
    std::vector<std::int32_t> inside{};
    std::vector<std::int32_t> crossing{};
    std::string error{};
};

/** Appends the outdoor room after every existing room. The level is unchanged on failure. */
OutdoorSectorResult levelAddOutdoorSector(Level& level, const OutdoorSectorOptions& options);

struct OutdoorWindowOptions
{
    /** Texture of a translucent pane in every window. Empty draws nothing in the opening. */
    std::string glassMaterial{};
    /** Shots and thrown things pass through; players never do. */
    bool passShots{ true };
    /** The outdoor face every window shares. Unset picks one: a face already shared, or else the ground. */
    std::optional<std::int32_t> backSurface{};
};

struct OutdoorWindowResult
{
    bool ok{ false };
    SurfaceRef back{};
    std::size_t opened{};
    std::string error{};
    /** The face the error is about, when it is about one face. */
    std::optional<SurfaceRef> refused{};
};

/**
 * Turns solid faces of other rooms into windows onto an outdoor room.
 *
 * Every window shares one face of that room as its way back, which keeps the
 * engine's visibility walk short however many windows there are. The shared
 * face keeps its place, look and collision. Each window stays solid to
 * players. Every face must be solid, unadjoined and wholly inside the outdoor
 * room. The level is unchanged on failure.
 */
OutdoorWindowResult levelOpenOutdoorWindows(
    Level& level,
    std::int32_t outdoors,
    std::span<const SurfaceRef> faces,
    const OutdoorWindowOptions& options = {});

/** Which faces of a room may become windows. */
struct OutdoorWindowFacing
{
    bool sides{ true };
    bool top{ false };
};

/**
 * The solid, unadjoined faces of `sectors` that lie wholly inside the outdoor
 * room and face the asked way, in level order. A side is within 45 degrees of
 * upright; a top looks down more steeply than that. Floors are never offered.
 */
std::vector<SurfaceRef> levelOutdoorWindowCandidates(
    const Level& level,
    std::int32_t outdoors,
    std::span<const std::int32_t> sectors,
    OutdoorWindowFacing facing);

} // namespace sed::level
