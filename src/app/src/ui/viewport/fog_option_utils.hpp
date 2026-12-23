#pragma once

#include "sed/level.hpp"

namespace sed::ui::viewport
{

/**
 * Returns whether the viewport fog-rendering option is meaningful for a project.
 *
 * IJIM always carries legacy DirectX table-fog parameters in its level header.
 * JKDF2 and MotS enable the fog preview toggle when an OpenJKDF2-MotS-Fixes
 * per-level `misc/fog.json` configuration is attached to the active level.
 */
inline bool viewportFogRenderOptionAvailable(
    const ProjectType project,
    const bool hasLevelFogConfig = false) noexcept
{
    return project == ProjectType::IJIM
        || (hasLevelFogConfig && (project == ProjectType::JKDF2 || project == ProjectType::MOTS));
}

} // namespace sed::ui::viewport
