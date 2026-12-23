#pragma once

#include "agent_json.hpp"

#include "sed/level.hpp"
#include "sed/level/cog_bindings.hpp"

#include <cstddef>
#include <optional>

namespace sed_agent
{

inline constexpr std::size_t kMaxRoadKnots = 1024;
inline constexpr std::size_t kMaxRoadStyles = 256;
inline constexpr std::size_t kMaxRoadThings = 1024;

/**
 * Builds a road from one `buildRoad` operation and returns its report. A
 * malformed request is refused as `roadInvalid`, a road that cannot be built as
 * `roadRefused`; the caller then discards the level. `scripts` is needed only to
 * place Things in a level that already has COGs.
 */
Json applyBuildRoad(
    sed::Level& level, const Json& operation, const std::optional<sed::level::CogSchemaResolver>& scripts);

} // namespace sed_agent
