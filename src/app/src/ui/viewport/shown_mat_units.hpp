#pragma once

#include "sed/level/engine_profile.hpp"

#include <atomic>

namespace sed::ui::viewport
{

namespace detail
{
// The GUI thread writes them; preview workers read them.
inline std::atomic<assets::MatUnitRule> shownMatUnits{ assets::MatUnitRule::atMost256 };
inline std::atomic<bool> shownDroidWorksEnhanced{ false };
} // namespace detail

/**
 * Engine size at which the editor shows MATs over 256 pixels in JK and MotS projects: 3D views, the UV editor and model
 * pictures. Display only. Stored coordinates, conversions and level exports never read it; the glTF scene export does,
 * so that its file looks like the view.
 */
[[nodiscard]] inline assets::MatUnitRule shownMatUnitRule() noexcept
{
    return detail::shownMatUnits.load(std::memory_order_relaxed);
}

/**
 * Whether DroidWorks projects are shown as in OpenJedaii's enhanced mode, which draws the missions with OpenGL, instead
 * of the original game. Display only, as above.
 */
[[nodiscard]] inline bool droidWorksEnhancedShown() noexcept
{
    return detail::shownDroidWorksEnhanced.load(std::memory_order_relaxed);
}

/** The size in one project: JK and MotS follow the engine size, DroidWorks its own mode, IJIM stores whole pictures. */
[[nodiscard]] inline assets::MatUnitRule shownMatUnitRule(const ProjectType project) noexcept
{
    return level::matUnitRuleFor(project, shownMatUnitRule(), droidWorksEnhancedShown());
}

/** Changes the rule only. `MainWindow::showLargeTextures` also refreshes what is already on screen. */
inline void setShownMatUnitRule(const assets::MatUnitRule rule) noexcept
{
    detail::shownMatUnits.store(rule, std::memory_order_relaxed);
}

/** Changes the mode only. `MainWindow::showDroidWorksEnhanced` also refreshes what is already on screen. */
inline void setDroidWorksEnhancedShown(const bool enhanced) noexcept
{
    detail::shownDroidWorksEnhanced.store(enhanced, std::memory_order_relaxed);
}

} // namespace sed::ui::viewport
