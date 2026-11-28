#pragma once

#include "sed/level.hpp"

#include <cstddef>
#include <string>
#include <string_view>

namespace sed::assets
{

struct HolocronImportReport
{
    std::size_t lightsParsed{};
    std::size_t lightsPromotedToEditor{};
    std::size_t cogsPreserved{};
    bool ambientPreserved{ false };
};

/**
 * Parses `HOLOCRON_LIGHTS`, `HOLOCRON_AMBIENT`, and `HOLOCRON_COGS` blocks from
 * `level.retainedJklUnknownSections` (or explicit raw section text) into typed
 * fields on `level`. When `promoteLightsToEditor` is true, parsed Holocron
 * lights are also appended to `level.lights` if `level.lights` is empty.
 */
HolocronImportReport parseHolocronSectionsFromLevel(
    Level& level, bool promoteLightsToEditor = true);

/**
 * Serializes typed Holocron sections (`HOLOCRON_LIGHTS`, `HOLOCRON_AMBIENT`,
 * `HOLOCRON_COGS`) into JKL section text for lossless Holocron round-trip.
 * Returns empty string when no Holocron metadata is present.
 */
[[nodiscard]] std::string formatHolocronSectionsForJkl(const Level& level);

} // namespace sed::assets
