#pragma once

#include "sed/level.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace sed::assets
{
class Templates;
} // namespace sed::assets

namespace sed::level
{

/**
 * The room a hover bike needs. The defaults are those of RED's swoop
 * (`swp_ride.cog` and `swp_aux.cog` in the COG template library).
 */
struct RideVehicle
{
    double halfWidth{ 0.128 };
    double nose{ 0.486 };
    double tail{ 0.101 };
    /** Free height above the ground for the seated rider. */
    double headroom{ 0.35 };
    /** The highest ledge the bike climbs. */
    double stepUp{ 0.20 };
    /** A rider gets on only when his middle is no more than this above or below the bike's. */
    double mountTolerance{ 0.04 };
};

struct RideAuditOptions
{
    RideVehicle vehicle{};
    /** Points a lap passes, in order. Without any, only the level as a whole is checked. */
    std::vector<TVector> route{};
    /** The lap returns from the last point to the first. */
    bool closed{ true };
    /** The parked vehicles. Without any, they are read from placed `swp_ride.cog` scripts. */
    std::vector<std::int32_t> vehicles{};
    /** The game's own thing templates, for things that the level's templates do not describe. */
    const assets::Templates* templates{ nullptr };
    /** The most places listed for each finding. */
    std::size_t maxExamples{ 5 };
};

enum class RideSeverity : std::uint8_t
{
    Error,    ///< Riding fails or the game can crash.
    Warning,  ///< Probably not meant.
    Advisory, ///< Worth a look.
};

struct RideExample
{
    std::int32_t sector{ -1 };
    std::int32_t surface{ -1 };
    std::int32_t thing{ -1 };
    TVector position{};
};

struct RideFinding
{
    std::string code{};
    RideSeverity severity{ RideSeverity::Warning };
    std::string message{};
    std::size_t count{};
    std::vector<RideExample> examples{};
};

struct RideAuditReport
{
    std::vector<RideFinding> findings{};
    std::size_t errorCount{};
    std::size_t warningCount{};
    std::size_t advisoryCount{};
    /** Rooms a player can walk or ride to from the starts. */
    std::size_t reachableSectors{};
    std::size_t playerStarts{};
    std::size_t vehicles{};

    /** Whether a route was given, and whether every part of it can be ridden. */
    bool routeChecked{ false };
    bool routeComplete{ false };
    double routeLength{};
    std::size_t routeSamples{};
    /** The narrowest free width and the lowest free height met on the route. */
    double routeMinWidth{};
    double routeMinHeadroom{};

    /** Plain statements of what this audit did not look at. */
    std::vector<std::string> notChecked{};
};

/**
 * Checks whether a JK or MotS level can be ridden with RED's swoop.
 *
 * Works on the level alone and moves nothing. The route is followed from
 * opening to opening at riding height, one short step at a time, against the
 * rules the swoop scripts and the engine use for ground, walls and openings.
 * It says nothing about lap scripts, models' own collision faces or speed.
 */
RideAuditReport levelAuditRide(const Level& level, const RideAuditOptions& options = {});

} // namespace sed::level
