#pragma once

#include "agent_json.hpp"

#include "sed/level.hpp"

#include <filesystem>
#include <string_view>

namespace sed_agent
{

/** `swoopAssistant` and `raceAssistant`. */
bool isRaceOperation(std::string_view name) noexcept;

/**
 * Places the scripts of a swoop or a race, wires them, and returns the numbers
 * of their COGs with anything that may not be what was meant. `library` is the
 * folder of RED's COG template library, whose scripts say which values they
 * take. A malformed request is refused as `raceInvalid`, anything else with the
 * assistant's own code.
 */
Json applyRaceOperation(sed::Level& level, const Json& operation, const std::filesystem::path& library);

} // namespace sed_agent
