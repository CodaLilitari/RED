#pragma once

#include "sed/assets/cog_preflight.hpp"
#include "sed/level.hpp"

namespace sed::assets
{

/** Use the same retail identity for placed scripts, CLI, and editor features. */
constexpr CogPreflightTarget cogTargetForProject(const ProjectType project) noexcept
{
    switch (project)
    {
        case ProjectType::JKDF2: return CogPreflightTarget::jk;
        case ProjectType::MOTS: return CogPreflightTarget::mots;
        case ProjectType::IJIM: return CogPreflightTarget::ijim;
        case ProjectType::DroidWorks: return CogPreflightTarget::droidworks;
    }
    return CogPreflightTarget::unknown;
}

} // namespace sed::assets
