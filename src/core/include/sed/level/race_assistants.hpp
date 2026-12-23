#pragma once

#include "sed/level.hpp"
#include "sed/level/workbench.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace sed::level
{

/**
 * Assistants for swoops and races. They place the scripts of the COG template
 * library's `swoop-player` and `swoop-race` sets and wire them to the Things
 * and to one another. Each checks everything first and leaves the level
 * unchanged when it refuses.
 */

inline constexpr std::string_view kSwoopFleetScript = "swp_fleet.cog";
inline constexpr std::string_view kSwoopRideScript = "swp_ride.cog";
inline constexpr std::string_view kSwoopAuxScript = "swp_aux.cog";
inline constexpr std::string_view kSwoopRamScript = "swp_ram.cog";
inline constexpr std::string_view kRaceLapScript = "swr_lap.cog";
inline constexpr std::string_view kRaceControlScript = "swr_race.cog";
/** The template of a marker: a place and a heading that the race scripts read. */
inline constexpr std::string_view kRaceMarkerTemplate = "+swrmark";
inline constexpr std::string_view kSwoopTemplate = "swp_classic";

/** Each swoop listens to its own block of trigger numbers below those of the race. */
inline constexpr std::size_t kMaxLevelSwoops = 24;
inline constexpr std::size_t kMaxRaceSwoops = 12;
inline constexpr std::size_t kMaxRaceGates = 12;
inline constexpr std::size_t kMaxRaceSprintGates = 8;
inline constexpr std::size_t kMaxRacePlates = 12;
inline constexpr std::size_t kMaxRaceGrid = 8;
inline constexpr std::size_t kMaxRaceWaters = 4;
inline constexpr std::size_t kMaxRaceBarriers = 4;

/** The symbols that a placed COG of each script lists, as `loadCogSymbolsFromTextResult(text, false)` returns them. */
struct SwoopScriptSymbols
{
    std::vector<CogValue> fleet{};
    std::vector<CogValue> ride{};
    std::vector<CogValue> aux{};
    std::vector<CogValue> ram{};
};

struct RaceScriptSymbols
{
    std::vector<CogValue> lap{};
    std::vector<CogValue> control{};
    /** The script of the swoops that are in the level. A level file has its values without their names. */
    std::vector<CogValue> ride{};
};

struct RaceAssistantResult
{
    std::optional<WorkbenchFailure> failure{};
    /** The COGs that were placed, in order. */
    std::vector<std::int32_t> cogs{};
    /** Things that will work but may not be what was meant. */
    std::vector<std::string> warnings{};

    [[nodiscard]] bool ok() const noexcept { return !failure.has_value(); }
};

/**
 * Makes parked bikes rideable: swp_ride, swp_aux and swp_ram for each of them,
 * and the level's one swp_fleet if it is not there yet.
 */
RaceAssistantResult levelSwoopAssistant(Level& level, std::span<const std::int32_t> bikes, const SwoopScriptSymbols& scripts);

/** The places of a race. All numbers are Things; lists are in lap order. */
struct RaceAssistantRequest
{
    /** Start and finish. */
    std::int32_t line{ -1 };
    std::vector<std::int32_t> gates{};
    /** Gates of a second, shorter course. */
    std::vector<std::int32_t> sprintGates{};
    std::vector<std::int32_t> plates{};
    std::vector<std::int32_t> grid{};
    /** Places near which a rider who wrecked is not set down again, such as deep water. */
    std::vector<std::int32_t> waters{};
    double waterSize{ 4.0 };
    /** The Things that riders use to start a race and to switch the course. */
    std::optional<std::int32_t> goPost{};
    std::optional<std::int32_t> coursePost{};
    /** Up to four Things that move between two frames. */
    std::vector<std::int32_t> barriers{};
    /** Which barriers stand on the main course, on the sprint and in free roam: bit 0 is the first barrier. */
    std::array<std::uint32_t, 3> raised{};
    std::int32_t laps{ 3 };
    std::int32_t sprintLaps{ 5 };
    /** How far a gate reaches to each side of its marker. */
    double reach{ 1.5 };
    /** Number of the first gate's name in cogStrings.uni; 0 prints numbers. */
    std::int32_t names{};
    /** A texture with seven cels: dark, five of the countdown, go. Empty has none. */
    std::string lights{};
};

/** Adds the race to a level whose swoops are in place: swr_lap and swr_race. */
RaceAssistantResult levelRaceAssistant(Level& level, const RaceAssistantRequest& request, const RaceScriptSymbols& scripts);

} // namespace sed::level
