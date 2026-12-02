#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "sed/assets/tpl.hpp"
#include "sed/geometry.hpp"
#include "sed/level.hpp"
#include "sed/level/cog_bindings.hpp"
#include "sed/level/workbench.hpp"

namespace sed::level
{

/** Deterministic surface-projected scatter brush parameters (`CMP-05`). */
struct SurfaceScatterOptions
{
    std::uint64_t seed{ 1u };
    std::vector<SurfaceRef> surfaces{};
    std::vector<std::string> templateNames{};
    std::string namePrefix{ "scatter" };
    std::size_t targetCount{ 16 };
    std::size_t maxAttemptsPerSample{ 32 };

    /** Optional 3D spherical brush clip `(brushCenter, brushRadius)`; `<= 0` scatters across full surfaces. */
    TVector brushCenter{};
    double brushRadius{ 0.0 };

    /** Maximum allowed surface tilt from horizontal (`normal.z >= cos(maxSlopeDegrees)`). */
    double maxSlopeDegrees{ 45.0 };
    /** Extra clearance from polygon/portal edges beyond Thing `movesize` (JKU). */
    double wallMargin{ 0.05 };
    /** Extra 3D sphere separation beyond `r_i + r_j` (JKU). */
    double minSpacing{ 0.15 };
    /** Fallback collision radius when a template declares neither `movesize` nor `size` (JKU). */
    double defaultMoveRadius{ 0.08 };
    /** Additional inward normal support clearance above `movesize` (JKU). */
    double supportOffset{ 0.0 };

    /** Align Thing local `+Z` up-axis to the host surface's inward normal. */
    bool alignToSurfaceNormal{ true };
    double minYawDegrees{ 0.0 };
    double maxYawDegrees{ 360.0 };
    std::int32_t layer{};

    /** Required when `level.cogs` is non-empty so the `validateThingAppend` guard passes. */
    std::optional<CogSchemaResolver> schemaResolver{};
};

/** One validated Thing placement produced by `planSurfaceScatterBrush`. */
struct ScatteredThingPlacement
{
    SurfaceRef hostSurface{};
    std::int32_t sectorIndex{ -1 };
    std::string templateName{};
    std::string instanceName{};
    TVector position{};
    TVector pyr{};
    double moveRadius{};
};

/** Deterministic, undo-atomic scatter plan shared by interactive GUI strokes and `red-agent`. */
struct SurfaceScatterPlan
{
    std::optional<WorkbenchFailure> failure{};
    std::size_t expectedInitialThingCount{};
    std::int32_t layer{};
    std::optional<CogSchemaResolver> schemaResolver{};
    std::vector<ScatteredThingPlacement> placements{};
    std::size_t rejectedSlope{};
    std::size_t rejectedEdgeMargin{};
    std::size_t rejectedOverlap{};
    std::size_t rejectedContainment{};

    [[nodiscard]] bool ok() const noexcept { return !failure.has_value(); }
};

/** Plans deterministic `SplitMix64(seed)` + Poisson-disk surface scatter without mutating `level`. */
[[nodiscard]] SurfaceScatterPlan planSurfaceScatterBrush(
    const Level& level,
    const assets::Templates* templates,
    const SurfaceScatterOptions& options);

/** Atomically appends all placements in `plan` to `level` (false without mutation if stale or refused). */
bool applySurfaceScatterBrush(Level& level, const SurfaceScatterPlan& plan);

/** `Thing Pack` alignment modes (`Move2SC`, `Move2SF`, `Rotate2SF`). */
enum class ThingAlignMode : std::uint8_t
{
    /** `Move2SC`: move Thing to target sector center and update `thing.sector`. */
    MoveToSectorCenter = 0,
    /** `Move2SF`: snap Thing onto target surface (`+ supportClearance * n_in`) without changing `PYR`. */
    MoveToSurface = 1,
    /** `Rotate2SF`: align Thing up-axis `+Z` to target surface inward normal via quadrant-safe `atan2` and snap position. */
    RotateAndMoveToSurface = 2,
    /** Rotate Thing `+Z` to target surface inward normal in place without moving position. */
    RotateOnlyToSurface = 3,
};

/** Target specification for `levelAlignThingsToSurfaceOrSector`. */
struct ThingSurfaceAlignTarget
{
    ThingAlignMode mode{ ThingAlignMode::RotateAndMoveToSurface };
    SurfaceRef surface{ -1, -1 };
    std::int32_t sectorIndex{ -1 };
    /** Explicit support clearance along `n_in`; `< 0` auto-derives from template `height`/`movesize`/`size`. */
    double supportClearance{ -1.0 };
    /** When `true` on surface modes, places at the surface centroid; when `false`, projects each Thing orthogonally onto the surface. */
    bool snapToSurfaceCentroid{ false };
};

/** Outcome of `levelAlignThingsToSurfaceOrSector`. */
struct ThingAlignResult
{
    bool ok{ false };
    std::string error{};
    std::size_t alignedCount{};
    std::vector<std::int32_t> alignedThings{};
};

/**
 * Quadrant-safe Sith Engine `(pitch, yaw, roll)` extraction from a right-handed
 * orthonormal basis `(rvec, lvec, uvec)` matching `TMatrix43::CreateRotate`.
 */
[[nodiscard]] TVector extractQuadrantSafeSithPyr(
    const TVector& rvec,
    const TVector& lvec,
    const TVector& uvec) noexcept;

/** Aligns `things` to a target surface or sector (`Move2SC` / `Move2SF` / `Rotate2SF`). */
ThingAlignResult levelAlignThingsToSurfaceOrSector(
    Level& level,
    const assets::Templates* templates,
    std::span<const std::int32_t> things,
    const ThingSurfaceAlignTarget& target);

/** How `prepareOrientedRadialThingArray` orients each radial Thing instance around `axis`. */
enum class RadialOrientationMode : std::uint8_t
{
    FaceCenter = 0,
    FaceOutward = 1,
    Tangent = 2,
};

/** Parameters for `prepareOrientedRadialThingArray` (`Awesome Arrays` radial Thing yaw rotation). */
struct OrientedRadialArrayOptions
{
    TVector center{};
    TVector axis{ 0.0, 0.0, 1.0 };
    double radius{ 1.0 };
    std::int32_t count{ 8 };
    double startDegrees{ 0.0 };
    double sweepDegrees{ 360.0 };
    RadialOrientationMode orientationMode{ RadialOrientationMode::FaceCenter };
    /** Optional additional local Euler `(pitch, yaw, roll)` applied in each instance's radial frame. */
    TVector localPyrOffset{};
    std::string templateName{};
    std::string namePrefix{ "radial" };
    std::int32_t layer{};
    std::optional<std::int32_t> explicitSector{};
    std::optional<CogSchemaResolver> schemaResolver{};
};

/** Validated radial Thing array carrying distinct per-instance `orientations` (`PYR`). */
struct OrientedPreparedThingArray
{
    std::optional<WorkbenchFailure> failure{};
    std::vector<TVector> positions{};
    std::vector<TVector> orientations{};
    std::vector<std::string> names{};
    std::vector<std::int32_t> sectorIndices{};
    std::string templateName{};
    std::int32_t layer{};
    std::size_t expectedInitialThingCount{};
    std::optional<CogSchemaResolver> schemaResolver{};
    mutable std::optional<std::size_t> firstCreatedIndex{};

    [[nodiscard]] bool ok() const noexcept { return !failure.has_value(); }

    /** Atomically appends all oriented radial Things to `level`. */
    bool apply(Level& level) const;
};

/** Prepares an oriented radial Thing array without mutating `level`. */
[[nodiscard]] OrientedPreparedThingArray prepareOrientedRadialThingArray(
    const Level& level,
    const OrientedRadialArrayOptions& options);

/** Layout modes for multi-sector pattern duplication (`levelBuildSectorPatternArray`). */
enum class SectorArrayKind : std::uint8_t
{
    Linear = 0,
    Grid = 1,
    Radial = 2,
};

/** Parameters for `levelBuildSectorPatternArray`. */
struct SectorArrayOptions
{
    SectorArrayKind kind{ SectorArrayKind::Linear };
    /** Total pattern count (including the source group at index 0) for `Linear` and `Radial` modes. */
    std::int32_t count{ 2 };
    TVector step{ 4.0, 0.0, 0.0 };

    /** 2D grid counts & step vectors when `kind == Grid` (`(0, 0)` is the existing source group). */
    std::int32_t countU{ 2 };
    std::int32_t countV{ 2 };
    TVector stepU{ 4.0, 0.0, 0.0 };
    TVector stepV{ 0.0, 4.0, 0.0 };

    /** Revolution center, axis, and total sweep angle when `kind == Radial`. */
    TVector radialOrigin{};
    TVector radialAxis{ 0.0, 0.0, 1.0 };
    double sweepDegrees{ 360.0 };

    bool cloneInteriorThings{ true };
    bool cloneInteriorLights{ true };
    bool autoAdjoinCoincidentPortals{ true };
    bool refuseIfCogBound{ true };
};

/** Outcome of `levelBuildSectorPatternArray`. */
struct SectorArrayResult
{
    bool ok{ false };
    std::string error{};
    std::vector<std::int32_t> createdSectors{};
    std::vector<std::int32_t> createdThings{};
    std::vector<std::int32_t> createdLights{};
    std::size_t interCopyAdjoinsCreated{};
};

/**
 * Clones a multi-sector group (`sectors`) + internal adjoins + interior Things/Lights
 * along linear, 2D grid, or radial steps and automatically adjoins coincident
 * inter-copy portals (including 360-degree radial ring closure).
 */
SectorArrayResult levelBuildSectorPatternArray(
    Level& level,
    std::span<const std::int32_t> sectors,
    const SectorArrayOptions& options);

} // namespace sed::level
