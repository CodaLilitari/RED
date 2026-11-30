#pragma once

#include "sed/level.hpp"
#include "sed/level/lighting.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace sed::level
{

/**
 * Evaluates directional spotlight cone attenuation in [0, 1].
 * Returns 1.0 when `light.spotDirection` is absent (ordinary omnidirectional light).
 * `toCorner` is the vector from `light.position` toward the receiving corner.
 */
[[nodiscard]] double evaluateSpotlightAttenuation(
    const SedLight& light, const TVector& toCorner) noexcept;

/**
 * Records or updates one non-destructive lighting adjustment entry for a corner.
 * Additive entries add `delta` to baked output; override entries replace baked
 * output with `delta` so hand-painted vertex lighting survives rebakes without
 * double-applying. Returns false if the target surface/corner is out of range
 * or `delta` contains non-finite values.
 */
bool levelSetLightingAdjustment(
    Level& level,
    SurfaceRef surface,
    std::int32_t corner,
    const ColorF& delta,
    bool overrideMode = false);

/**
 * Captures per-corner additive deltas between `authored` and `bakedBaseline`
 * for all surfaces in `sectorFilter` (empty = all sectors) whose corner color
 * differs by more than `epsilon`. Stores results in `authored.lightingAdjustments`.
 */
std::size_t levelCaptureLightingAdjustmentsFromBaseline(
    Level& authored,
    const Level& bakedBaseline,
    std::span<const std::int32_t> sectorFilter = {},
    float epsilon = 1e-4f);

/**
 * Reapplies `level.lightingAdjustments` onto the current baked corner colors
 * for surfaces in `sectorFilter` (empty = all sectors). Clamps resulting corner
 * intensities cleanly to [0, 1] and preserves JK scalar alpha conventions.
 */
std::size_t levelApplyLightingAdjustments(
    Level& level,
    std::span<const std::int32_t> sectorFilter = {}) noexcept;

/**
 * Clears lighting adjustment entries in `sectorFilter` (empty = all sectors).
 * Returns the number of removed entries.
 */
std::size_t levelClearLightingAdjustments(
    Level& level,
    std::span<const std::int32_t> sectorFilter = {});

/**
 * Bakes lighting only for the explicitly selected `surfaces`, preserving corner
 * colors on every unselected surface in the level. Reapplies any lighting
 * adjustment layer entries belonging to the baked surfaces.
 */
std::size_t levelBakeLightingSelectedSurfaces(
    Level& level,
    std::span<const SurfaceRef> surfaces,
    std::span<const LightingEmissiveSurface> emissives = {},
    const LightingBakeOptions& options = {});

/**
 * Like levelBakeLightingSelectedSurfaces, but honors full bake parameters
 * (bounce, sky emission, ray transport, and light limits) from `bakeParams`.
 */
std::size_t levelBakeLightingSelectedSurfacesWithProfile(
    Level& level,
    std::span<const SurfaceRef> surfaces,
    const LastLightingBakeParameters& bakeParams,
    std::span<const LightingEmissiveSurface> emissives = {});

/**
 * Bakes lighting only for sectors belonging to `layers`, preserving corner
 * colors on sectors in all other layers.
 */
std::size_t levelBakeLightingLayers(
    Level& level,
    std::span<const std::int32_t> layers,
    std::span<const LightingEmissiveSurface> emissives = {},
    const LightingBakeOptions& options = {});

/**
 * Like levelBakeLightingLayers, but honors full bake parameters (bounce,
 * sky emission, ray transport, and light limits) from `bakeParams`.
 */
std::size_t levelBakeLightingLayersWithProfile(
    Level& level,
    std::span<const std::int32_t> layers,
    const LastLightingBakeParameters& bakeParams,
    std::span<const LightingEmissiveSurface> emissives = {});

/**
 * Adds or replaces an explicit emissive override for `material` (case-insensitive).
 * Setting `enabled = false` suppresses auto-emission even when a surface uses
 * light mode 0 (`FULLYLIT`), e.g. non-glowing dark FULLYLIT stock MATs.
 * Setting `enabled = true` emits with the explicit RGB/intensity/range even on
 * non-FULLYLIT surfaces.
 */
bool levelSetEmissiveMaterialOverride(
    Level& level,
    const EmissiveMaterialOverride& entry);

/** Removes an emissive override by material name (case-insensitive). */
bool levelRemoveEmissiveMaterialOverride(
    Level& level,
    std::string_view material);

/** Looks up an emissive material override (case-insensitive). */
[[nodiscard]] const EmissiveMaterialOverride* levelFindEmissiveMaterialOverride(
    const Level& level,
    std::string_view material) noexcept;

} // namespace sed::level
