#pragma once

#include "sed/level.hpp"

#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace sed::level
{

/** Adds or replaces a named overlapping selection set (case-insensitive name match). */
bool levelUpsertSelectionSet(Level& level, const SelectionSet& set);

/** Removes a named selection set (case-insensitive). */
bool levelRemoveSelectionSet(Level& level, std::string_view name);

/** Finds a named selection set (case-insensitive). */
[[nodiscard]] const SelectionSet* levelFindSelectionSet(
    const Level& level, std::string_view name) noexcept;

/** Computes the union of two selection sets. */
[[nodiscard]] SelectionSet levelUnionSelectionSets(
    const SelectionSet& a, const SelectionSet& b, std::string_view name = {});

/** Computes the intersection of two selection sets. */
[[nodiscard]] SelectionSet levelIntersectSelectionSets(
    const SelectionSet& a, const SelectionSet& b, std::string_view name = {});

/** Sets/clears editor protection flags (`EF_Pinned`, `EF_Ghost`, `EF_DoNotExport`) on sectors/Things. */
bool levelSetSectorEditorFlags(
    Level& level, std::span<const std::int32_t> sectors, std::uint32_t setMask, std::uint32_t clearMask);
bool levelSetThingEditorFlags(
    Level& level, std::span<const std::int32_t> things, std::uint32_t setMask, std::uint32_t clearMask);

[[nodiscard]] bool levelIsSectorPinned(const Level& level, std::int32_t sectorIndex) noexcept;
[[nodiscard]] bool levelIsThingPinned(const Level& level, std::int32_t thingIndex) noexcept;

[[nodiscard]] bool levelHasDoNotExportEntities(const Level& level) noexcept;

/**
 * Returns a copy of `level` with every `EF_DoNotExport` Thing and Sector
 * removed (updating adjoins and COG indices cleanly), ready for runtime JKL export.
 * Throws std::runtime_error if a retained Thing would lose its sector, COG
 * bindings need resolution, or a guide cannot be removed.
 */
[[nodiscard]] Level levelStripDoNotExportEntities(const Level& level);

/**
 * Returns every sector reachable within `0..maxHops` reciprocal adjoins from
 * `seedSectors` (sorted and deduplicated). Used for adjoin-hop viewport isolation.
 */
[[nodiscard]] std::vector<std::int32_t> levelCollectAdjoinHopSectors(
    const Level& level,
    std::span<const std::int32_t> seedSectors,
    std::int32_t maxHops);

} // namespace sed::level
