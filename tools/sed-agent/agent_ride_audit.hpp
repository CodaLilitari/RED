#pragma once

#include "agent_json.hpp"

#include "sed/assets/tpl.hpp"
#include "sed/level.hpp"

#include <cstddef>
#include <string_view>

namespace sed_agent
{

inline constexpr std::size_t kMaxRideRoutePoints = 4096;
inline constexpr std::size_t kMaxRideExamples = 64;
/** The sizes a `vehicle` may have, in game units. */
inline constexpr double kMinRideVehicleSize = 0.001;
inline constexpr double kMaxRideVehicleSize = 10.0;

/** The templates in a level file's own TEMPLATES section, such as the game's `static.jkl`. */
sed::assets::Templates templatesInJkl(std::string_view text);

/**
 * Runs the ride audit for one checked request. `templates` holds what the
 * game knows besides the level's own templates, or is null when that is not
 * known. Unknown fields and addresses outside the level are refused.
 */
Json rideAuditReport(const sed::Level& level, const Json& request, const sed::assets::Templates* templates);

} // namespace sed_agent
