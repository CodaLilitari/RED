#pragma once

#include "sed/level.hpp"

namespace sed::ui::viewport
{

/**
 * Returns whether the viewport fog-rendering option is meaningful for a project.
 *
 * IJIM always carries legacy DirectX table-fog parameters in its level header.
 * A JKDF2 or MotS level has fog only in an OpenJKDF2-MotS-Fixes `misc/fog.json`
 * beside it, which `hasLevelFogConfig` stands for. The viewports do not draw
 * that fog yet, so no caller passes it.
 */
inline bool viewportFogRenderOptionAvailable(
    const ProjectType project,
    const bool hasLevelFogConfig = false) noexcept
{
    return project == ProjectType::IJIM
        || (hasLevelFogConfig && (project == ProjectType::JKDF2 || project == ProjectType::MOTS));
}

} // namespace sed::ui::viewport
