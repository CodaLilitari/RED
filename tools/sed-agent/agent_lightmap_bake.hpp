#pragma once

#include "agent_json.hpp"

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace sed_agent
{

/** Executes `red-agent bake-lightmap-mat <level> <request.json|-> [new-output] [--restore]`. */
Json runBakeLightmapMatCommand(
    const std::vector<std::string>& args,
    const std::function<void(const std::filesystem::path&)>& resourceReadPolicy = {});

/** Executes `red-agent arch-bake <level> <request.json|-> [new-output]`. */
Json runArchBakeCommand(
    const std::vector<std::string>& args,
    const std::function<void(const std::filesystem::path&)>& resourceReadPolicy = {});

/** JSON Schema for `red-agent schema bake-lightmap-mat`. */
Json bakeLightmapMatRequestSchema();

/** JSON Schema for `red-agent schema arch-bake`. */
Json archBakeRequestSchema();

} // namespace sed_agent
