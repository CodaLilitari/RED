#pragma once

#include "sed/level.hpp"

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace sed::level
{

/**
 * Ensures every placed COG parameter referencing a valid surface or sector
 * carries a persistent logical identity and a corresponding
 * `CogLogicalBinding` entry on `level`.
 *
 * Existing logical IDs and split policies are preserved. Callers invoke this
 * before geometry splits (cleave, shadow cuts, CSG decomposition) so every
 * child fragment inherits its parent's `logicalId`.
 */
std::size_t levelEnsureCogLogicalBindings(Level& level);

/**
 * Resolves every physical surface in `level` belonging to `logicalId`,
 * in canonical (sector, surface) order.
 */
[[nodiscard]] std::vector<SurfaceRef> levelSurfacesForLogicalId(
    const Level& level, std::uint64_t logicalId);

/**
 * Resolves every physical sector index in `level` belonging to `logicalId`,
 * in ascending sector order.
 */
[[nodiscard]] std::vector<std::int32_t> levelSectorsForLogicalId(
    const Level& level, std::uint64_t logicalId);

/**
 * Returns every surface currently referenced by any placed COG (either via
 * its direct surface parameter or via an inherited `logicalId` group),
 * sorted and deduplicated in (sector, surface) order.
 */
[[nodiscard]] std::vector<SurfaceRef> levelCollectCogBoundSurfaces(const Level& level);

/**
 * Returns every sector currently referenced by any placed COG (either via
 * its direct sector parameter or via an inherited `logicalId` group),
 * sorted and deduplicated.
 */
[[nodiscard]] std::vector<std::int32_t> levelCollectCogBoundSectors(const Level& level);

/**
 * Returns every Thing currently referenced by any placed COG,
 * sorted and deduplicated.
 */
[[nodiscard]] std::vector<std::int32_t> levelCollectCogBoundThings(const Level& level);

/**
 * Returns true if `surface` is bound to any placed COG whose policy is
 * `CogSplitPolicy::Protect` (or any placed COG when `anyCogBinding` is true).
 */
[[nodiscard]] bool levelIsSurfaceCogProtected(
    const Level& level, SurfaceRef surface, bool anyCogBinding = false);

/**
 * Returns true if `sector` is bound to any placed COG whose policy is
 * `CogSplitPolicy::Protect` (or any placed COG when `anyCogBinding` is true).
 */
[[nodiscard]] bool levelIsSectorCogProtected(
    const Level& level, std::int32_t sector, bool anyCogBinding = false);

/**
 * Assigns or updates the split policy for one placed COG parameter.
 * Automatically assigns a persistent `logicalId` to the referenced entity if
 * none is present. Returns false if the COG/parameter is out of range or not a
 * valid surface/sector binding.
 */
bool levelSetCogSplitPolicy(
    Level& level,
    std::int32_t cogIndex,
    std::size_t parameterIndex,
    CogSplitPolicy policy);

/**
 * Removes stale `cogLogicalBindings` whose owning `cogId` no longer exists in
 * `level.cogs` or whose `logicalId` no longer matches any surface/sector.
 */
std::size_t levelPruneStaleCogLogicalBindings(Level& level);

} // namespace sed::level
