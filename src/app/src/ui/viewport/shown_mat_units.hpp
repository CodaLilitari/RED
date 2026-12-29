#pragma once

#include "sed/level/engine_profile.hpp"

#include <atomic>

namespace sed::ui::viewport
{

namespace detail
{
// The GUI thread writes it; preview workers read it.
inline std::atomic<assets::MatUnitRule> shownMatUnits{ assets::MatUnitRule::atMost256 };
} // namespace detail

/**
 * Engine size at which the editor shows MATs over 256 pixels: 3D views, the UV editor and model pictures.
 * Display only. Stored coordinates, conversions and level exports never read it; the glTF scene export does, so that
 * its file looks like the view.
 */
[[nodiscard]] inline assets::MatUnitRule shownMatUnitRule() noexcept
{
    return detail::shownMatUnits.load(std::memory_order_relaxed);
}

/** The same for one project: IJIM and DroidWorks have one size in every engine. */
[[nodiscard]] inline assets::MatUnitRule shownMatUnitRule(const ProjectType project) noexcept
{
    return level::matUnitRuleFor(project, shownMatUnitRule());
}

/** Changes the rule only. `MainWindow::showLargeTextures` also refreshes what is already on screen. */
inline void setShownMatUnitRule(const assets::MatUnitRule rule) noexcept
{
    detail::shownMatUnits.store(rule, std::memory_order_relaxed);
}

} // namespace sed::ui::viewport
