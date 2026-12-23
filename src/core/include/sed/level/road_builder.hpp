#pragma once

#include "sed/level.hpp"
#include "sed/level/uv.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace sed::level
{

/**
 * Cross-section of a road. Every shape has a flat road surface of the full width
 * and reaches the full height above it.
 */
enum class RoadProfile : std::uint8_t
{
    /** Upright walls and a flat top. */
    Box,
    /** Walls that lean outward, so that the top is wider than the road by `RoadStyle::flare`. */
    Canyon,
    /** Upright walls under a pitched vault. */
    Arch,
    /** Walls that bulge out beside the road by `RoadStyle::flare`. */
    Tube,
};

/** One texture of a road and how it lies on it. */
struct RoadTexture
{
    /** Empty uses `dflt.mat`. */
    std::string material{};
    /** Texture pixels on one unit of road. 0 uses the level's own density. */
    double pixelsPerUnit{ 0.0 };
    /** Size of the texture, used to stretch it across the road and to close a loop without a seam. */
    UvTextureDimensions size{ 64.0, 64.0 };
};

/** How a stretch of road looks, and which of its sides look outdoors. */
struct RoadStyle
{
    RoadProfile profile{ RoadProfile::Box };
    double flare{ 1.25 };
    RoadTexture floor{};
    RoadTexture walls{};
    RoadTexture ceiling{};
    /** Solid strip of this height along both edges of the road. Open sides begin above it. 0 makes none. */
    double curbHeight{ 0.0 };
    RoadTexture curb{};
    /** Lay the floor texture once from edge to edge, whatever the width. */
    bool fitFloor{ false };
    /** Sides that are windows onto `RoadOptions::outdoorSector` instead of walls. */
    bool openLeft{ false };
    bool openRight{ false };
    bool openTop{ false };
    /** Translucent pane in every open side. Empty leaves them clear. */
    std::string glassMaterial{};
};

/** A point the road passes through. */
struct RoadKnot
{
    /** Middle of the road surface. */
    TVector position{};
    /** Unset uses the road's own width and height. */
    std::optional<double> width{};
    std::optional<double> height{};
    /** Sideways tilt of the road surface. Positive lifts the right edge, which suits a left bend. */
    double bankDegrees{ 0.0 };
    /** Index into `RoadOptions::styles` from this knot on. -1 keeps the style before it. */
    std::int32_t style{ -1 };
    /** The road runs straight to the next knot. Without it, every stretch is part of a bend. */
    bool straight{ false };
};

/** A Thing that stands on the road, or beside, above or under it. With a `count`, a row of them. */
struct RoadThing
{
    std::string templateName{};
    /** Empty takes the template's name. A name that the level already has gets a number. */
    std::string name{};
    /** Distance along the middle of the road, from its beginning or from a knot. A closed road goes round. */
    double distance{};
    std::optional<std::size_t> knot{};
    /** To the right of the middle; negative is left. */
    double side{};
    /** Above the road surface, which may be banked; negative is under it. */
    double above{};
    /** Degrees counterclockwise from the direction of the road. */
    double turn{};
    std::size_t count{ 1 };
    /** Distance from one Thing of a row to the next. */
    double every{};
};

struct RoadOptions
{
    std::vector<RoadKnot> knots{};
    bool closedLoop{ false };
    double width{ 2.4 };
    double height{ 2.0 };
    /** Empty uses one default style. */
    std::vector<RoadStyle> styles{};
    /** A new room begins once the road has turned this far or its slope has changed this much. */
    double maxTurnDegrees{ 7.5 };
    double maxSlopeChange{ 0.10 };
    /** Shortest and longest room. */
    double minLength{ 0.55 };
    double maxLength{ 4.0 };
    /** Room that open sides look into. It must hold the whole road; see `levelAddOutdoorSector`. */
    std::optional<std::int32_t> outdoorSector{};
    /** Solid upright faces of existing rooms that an open road begins and ends at. */
    std::optional<SurfaceRef> startAt{};
    std::optional<SurfaceRef> endAt{};
    /** Each stands in the room that holds it. Off the road that is the outdoor room. */
    std::vector<RoadThing> things{};
};

/** The road where one of its rooms begins; an open road has one more where it ends. */
struct RoadStation
{
    /** Distance along the middle of the road. */
    double distance{};
    TVector position{};
    /** Yaw for a Thing that looks along the road: 0 is +Y, counterclockwise is positive. */
    double headingDegrees{};
    double width{};
    double height{};
    double bankDegrees{};
    /** Rise over horizontal run. */
    double slope{};
    std::int32_t style{};
    /** The room that begins here. At the end of an open road, the last room. */
    std::int32_t sector{ -1 };
};

struct RoadResult
{
    bool ok{ false };
    std::vector<std::int32_t> sectors{};
    std::vector<RoadStation> stations{};
    /** The road at each knot, in the order given; `sector` is the room that holds it. */
    std::vector<RoadStation> knots{};
    double length{};
    /** Smallest horizontal bend radius of the middle line. Infinite for a straight road. */
    double tightestRadius{};
    std::size_t windows{};
    /** The solid faces that close an open road, unless it begins or ends at an existing face. */
    std::optional<SurfaceRef> startFace{};
    std::optional<SurfaceRef> endFace{};
    /** The numbers of the Things that each entry of `RoadOptions::things` placed. */
    std::vector<std::vector<std::int32_t>> things{};
    /** Rooms of this road that share space although they do not follow each other. */
    std::vector<std::pair<std::int32_t, std::int32_t>> overlaps{};
    std::string error{};
};

/**
 * Builds a road through the knots: a smooth line, a cross-section that follows
 * it, and one convex room per stretch, joined end to end.
 *
 * Height, width and bank never overshoot their knots, so a road between two
 * level knots stays level. Bends and changes of slope get more rooms than
 * straights. Cross-sections stay upright; the bank shears them. Textures run
 * along the road without a break, and a closed loop closes without a seam. The
 * level is unchanged on failure.
 */
[[nodiscard]] RoadResult levelBuildRoad(Level& level, const RoadOptions& options);

} // namespace sed::level
