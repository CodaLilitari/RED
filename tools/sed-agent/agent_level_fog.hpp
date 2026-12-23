#pragma once

#include "agent_json.hpp"
#include "sed/level.hpp"
#include "sed/level/level_fog.hpp"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace sed_agent
{

// Level fog of the OpenJKDF2-MotS-Fixes engine (misc/fog.json). See docs/level_fog.md.

/** The name the engine looks the level up under: its file name with a `.jkl` extension, in lower case. */
std::string levelFogNameForPath(std::string_view levelFileName);

/** The fog fields of a request object, which messages call `where`.
 *
 * Throws AgentError for an unknown field, a wrong type and a value the engine would not keep as written.
 */
sed::level::LevelFogPatch levelFogPatchFromJson(const Json& object, const std::string& where);

/** A float as the shortest decimal that gives the same float back, so 0.35f is written 0.35. */
Json levelFogNumber(float value);

/** A finding and what it is about: "file" for the text itself, "level" for its fit to the level. */
using LevelFogFinding = std::pair<sed::level::LevelFogDiagnostic, const char*>;

/** Findings as every fog command reports them, errors first. Sets `truncated` when it leaves some out. */
Json levelFogFindingsJson(const std::vector<LevelFogFinding>& findings, bool& truncated);

/** `fog-check`: what the engine keeps of a fog.json and how it fits the level. Reads both, changes neither. */
Json levelFogCheckJson(const sed::Level& level, std::string_view levelFileName, std::string_view fogText,
    const Json& request);

/** A planned fog.json. `report` lacks the fields the caller adds: ok, command and the hashes of its inputs. */
struct LevelFogProfilePlan
{
    Json report{};
    std::string text{};
};

/** `fog-profile`: builds a level's fog from a request and writes it into a new or an existing fog.json text.
 *
 * `existingText` is the file named by the request's `mergeFrom`, when it names one. Throws AgentError for an
 * unknown field, a wrong type, a value the engine would not keep as written and anything the core refuses.
 */
LevelFogProfilePlan levelFogProfilePlan(const sed::Level& level, std::string_view levelFileName, const Json& request,
    const std::optional<std::string>& existingText);

/** The path a `fog-profile` request merges from, when it gives one. */
std::optional<std::string> levelFogMergeSource(const Json& request);

/** Most probes one `fog-check` request may carry, and most sector groups or height zones in a `fog-profile` request. */
inline constexpr std::size_t kMaxLevelFogProbes = 64;
inline constexpr std::size_t kMaxLevelFogGroups = 1024;

} // namespace sed_agent
