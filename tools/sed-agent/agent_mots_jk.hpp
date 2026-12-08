#pragma once

#include "agent_json.hpp"

#include <string>
#include <vector>

namespace sed_agent
{

// MotS -> Jedi Knight lighting tools. Both plan without an output and publish
// create-only with the reviewed output hash. See docs/mots_jk_lighting.md.
Json motsJkLight(const std::vector<std::string>& args);
Json modelArchBake(const std::vector<std::string>& args);

} // namespace sed_agent
