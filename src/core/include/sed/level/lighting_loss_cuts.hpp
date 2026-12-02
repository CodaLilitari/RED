#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "sed/color.hpp"
#include "sed/geometry.hpp"
#include "sed/level.hpp"

namespace sed::level
{

/** Retail Sith Engine per-surface polygon vertex limit. */
inline constexpr std::size_t kMaxSurfaceVertices = 24;

/** Ranked Gouraud interpolation lighting-loss measurement for one world surface. */
struct SurfaceLightingLoss
{
    SurfaceRef surface{};
    double maxError{};
    double rmsError{};
    TVector peakWorldPoint{};
    std::size_t sampleCount{};
};

/** Parameters controlling interior Gouraud lighting-loss evaluation. */
struct LightingLossOptions
{
    /** Interior grid spacing in JKU on each surface tangent plane. */
    double sampleSpacing{ 0.25 };
    std::size_t minSamplesPerAxis{ 3 };
    std::size_t maxSamplesPerAxis{ 32 };
    /** Scale direct point-light irradiance by surface-normal cosine (N dot L). */
    bool angleShading{ true };
    /** Trace shadow occlusion across convex sector portals and solid walls. */
    bool raycastShadows{ true };
    std::int32_t maxPortalDepth{ 16 };
    /** Exclude horizon and ceiling sky surfaces (0x200 | 0x400). */
    bool skipSky{ true };
    /** Optional subset of surfaces to inspect; empty inspects all eligible world faces. */
    std::vector<SurfaceRef> targetSurfaces{};
};

/**
 * Evaluates interior lighting loss on Gouraud-lit world surfaces (`geo != 0`,
 * `!adjoin`, `light != 0`). Samples interior grid points on each polygon,
 * evaluates direct point-light illumination (quadratic range falloff, surface
 * normal cosine, and optional portal-aware raycast shadow occlusion), and
 * compares against triangle-fan barycentric Gouraud interpolation from the
 * surface's corner light values.
 *
 * Returned entries are sorted by descending `maxError` (then descending `rmsError`).
 */
[[nodiscard]] std::vector<SurfaceLightingLoss> analyzeSurfaceLightingLoss(
    const Level& level,
    const LightingLossOptions& options = {});

/** Parameters for adaptive lighting-detail surface subdivision (`LIGHT-02`). */
struct LightingDetailCutOptions
{
    /** Minimum `maxError` required for a surface/piece to be subdivided. */
    double errorThreshold{ 0.08 };
    /** Maximum pieces one original surface may be split into. */
    std::int32_t maxPiecesPerSurface{ 12 };
    /** Minimum piece thickness along a cut axis (JKU). */
    double minPieceSpan{ 0.02 };
    /** Grid step for snapping cut planes along surface tangent axes (0 disables snapping). */
    double gridSnapStep{ 0.125 };
    /** Upper bound on total newly created surfaces across the operation. */
    std::int32_t maxNewSurfaces{ 2000 };
    /** Optional explicit candidate surfaces; empty checks all eligible world faces. */
    std::vector<SurfaceRef> targetSurfaces{};
    /** Options forwarded to the interior lighting-loss evaluator. */
    LightingLossOptions analysis{};
    /** Re-evaluate direct point-light corner colors on subdivided pieces. */
    bool recomputeCornerLights{ true };
    /** Skip surfaces protected by COG bindings. */
    bool skipCogProtectedSurfaces{ true };
};

/** Summary of an adaptive lighting-detail subdivision pass. */
struct LightingDetailCutResult
{
    bool ok{ true };
    std::string refusal{};
    std::int32_t surfacesAnalyzed{};
    std::int32_t surfacesSubdivided{};
    std::int32_t newSurfacesCreated{};
    std::int32_t cornerLimitSkips{};
    std::int32_t cogProtectedSkips{};
    double maxErrorBefore{};
    double maxErrorAfter{};
    std::vector<SurfaceRef> resultingPieces{};
};

/**
 * Subdivides high-error Gouraud surfaces (`maxError >= errorThreshold`) along
 * grid-snapped surface-plane axes passing near `peakWorldPoint`, respecting
 * `kMaxSurfaceVertices` (24) on both the cut face and all edge-sharing neighbor
 * faces (including across adjoins), propagating new edge vertices so zero
 * T-junction cracks open, preserving exact UV continuity, and recomputing
 * corner lights on the resulting pieces.
 */
LightingDetailCutResult levelCutSurfacesForLightingDetail(
    Level& level,
    const LightingDetailCutOptions& options = {});

/** Resolves a material name to its average linear/sRGB surface color in [0, 1]. */
using MaterialColorCallback = std::function<std::optional<ColorF>(std::string_view)>;

/** Options for `FULLYLIT` surface texture-color area emission and 1-bounce irradiance. */
struct FullyLitEmitterOptions
{
    double fullyLitBounceScale{ 0.5 };
    double range{ 4.0 };
    double sampleSpacing{ 0.5 };
    std::size_t maxSamplesPerSurface{ 16 };
    bool raycastOcclusion{ true };
    std::int32_t maxPortalDepth{ 16 };
};

/** One virtual area-light sample emitted from a non-sky `FULLYLIT` textured face. */
struct VirtualAreaLightSample
{
    SurfaceRef sourceSurface{};
    TVector position{};
    TVector normal{};
    ColorF color{ ColorBlack };
    double intensity{};
    double range{};
    double area{};
};

/**
 * Identifies non-sky `FULLYLIT` (`light == 0`, `geo != 0`, `!adjoin`,
 * `!(surfaceFlags & (SF_SkyHorizon | SF_SkyCeiling))`) textured faces, resolves
 * each face's average RGB color through `resolveMaterialColor`, and emits
 * virtual area-sample lights scaled by `fullyLitBounceScale`.
 */
[[nodiscard]] std::vector<VirtualAreaLightSample> collectFullyLitSurfaceEmitters(
    const Level& level,
    const MaterialColorCallback& resolveMaterialColor,
    const FullyLitEmitterOptions& options = {});

/**
 * Applies 1-bounce diffuse irradiance from `emitters` onto nearby Gouraud
 * receiver vertices within each sample's `range`. Returns the number of
 * receiver corner light entries modified.
 */
std::size_t applyFullyLitSurfaceBounce(
    Level& level,
    std::span<const VirtualAreaLightSample> emitters,
    bool raycastOcclusion = true,
    std::int32_t maxPortalDepth = 16);

/** Convenience overload that collects `FULLYLIT` area emitters and applies 1-bounce irradiance. */
std::size_t applyFullyLitSurfaceBounce(
    Level& level,
    const MaterialColorCallback& resolveMaterialColor,
    const FullyLitEmitterOptions& options = {});

} // namespace sed::level
