#pragma once

#include "agent_json.hpp"

namespace sed
{
struct Level;
}

namespace sed_agent
{

/** The `thingLights` query: which placed Things get one of the engine's 32 light places in a frame.
 *
 * Takes the viewpoints of `renderBudget` (`viewpoints` or `sectors`, `yawSteps`, `pitchDegrees`,
 * `fieldOfViewDegrees`), `reserve`, `offset` and `limit`. Reads the level only. The caller adds the hashes of
 * the saved input. See docs/thing_light_budget.md.
 */
Json queryThingLights(const sed::Level& level, const Json& request);

} // namespace sed_agent
