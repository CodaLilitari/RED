#pragma once

#include "sed/assets/3do.hpp"
#include "sed/level.hpp"
#include "sed/level/model_sector_clip.hpp"
#include "sed/level/prefab.hpp"
#include "sed/level/uv.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace sed::level
{

/**
 * One 3D control knot of a cubic Hermite/Bezier spline.
 *
 * `handleIn` and `handleOut` are relative cubic Bezier control offsets from
 * `position` (so segment `[i, i+1]` uses control points `P0 = k_i.position`,
 * `P1 = k_i.position + k_i.handleOut`, `P2 = k_{i+1}.position + k_{i+1}.handleIn`,
 * `P3 = k_{i+1}.position`). When omitted (`std::nullopt`), Catmull-Rom / cardinal
 * handles are synthesized automatically from neighbor knots.
 */
struct SplineKnot3D
{
    TVector position{};
    std::optional<TVector> handleIn{};
    std::optional<TVector> handleOut{};
    /** Optional roll/bank twist (in degrees) around the forward tangent at this knot. */
    double bankDegrees{ 0.0 };
};

/** Piecewise cubic 3D curve definition (open path or closed loop). */
struct SplineCurve3D
{
    SplineCurve3D() = default;
    std::vector<SplineKnot3D> knots{};
    bool closedLoop{ false };
};

/** Sampled station along a 3D spline with its Rotation-Minimizing (Bishop) frame. */
struct SplineStationFrame
{
    double arcLength{};
    double normalizedArc{};
    TVector position{};
    /** Unit forward tangent along the curve. */
    TVector tangent{};
    /** Unit lateral/right axis (T x B). */
    TVector normal{};
    /** Unit up axis seeded from +Z via parallel transport (zero Frenet gimbal flip). */
    TVector binormal{};
    /** Local differential curvature kappa = ||p' x p''|| / ||p'||^3. */
    double curvature{};
};

/** Parameters for building a sector-based or walkstruct spline corridor. */
struct SplineCorridorOptions
{
    SplineCorridorOptions() = default;
    SplineCurve3D curve{};
    /** Number of swept segments along the spline (>= 2 for open, >= 3 for closed loop). */
    std::int32_t segments{ 16 };
    /** Cross-section polygon sides M (3 <= M <= 24 so endcap portals satisfy retail <= 24 corners). */
    std::int32_t crossSectionSides{ 8 };
    /** Cross-section full width (along Bishop normal N) in JKU. */
    double width{ 1.0 };
    /** Cross-section full height (along Bishop binormal B) in JKU. */
    double height{ 1.0 };
    /** Optional cross-section rotation offset in degrees (0 keeps bottom edge horizontal). */
    double crossSectionPhaseDegrees{ 0.0 };
    /** Wall material name (defaults to dflt.mat when empty). */
    std::string wallMaterial{ "dflt.mat" };
    /** Floor material name for walkable upward surfaces (uses wallMaterial when empty). */
    std::string floorMaterial{};
    /** Reference texture dimensions in pixels used for integer-repeat perimeter UV snapping. */
    UvTextureDimensions textureDimensions{ 64.0, 64.0 };
    /** Optional signed tangent wind speed (JKU/s); non-zero sets SectorThrust + compiles wind COG. */
    double windThrustSpeed{ 0.0 };
    /** Walkstruct 3DO options used by `levelBuildSplineWalkstructTube`. */
    double walkstructWallThickness{ 0.0 };
    std::string walkstructNamePrefix{ "spline_tube" };
    std::vector<std::int32_t> clipSectors{};
    bool placeWalkstructThings{ true };
};

/** Options for bending a Prefab or sector chain along a 3D spline. */
struct SplinePrefabBendOptions
{
    /** Local axis of the prefab mapped along the spline tangent: 0 = +X, 1 = +Y, 2 = +Z. */
    int forwardAxis{ 1 };
    /** Number of repeated copies tiled end-to-end along the spline arc length (>= 1). */
    std::int32_t tileCount{ 1 };
    /** Stretch/fit the tiled prefab span to cover the full spline arc length. */
    bool stretchToSplineLength{ true };
};

struct SplineCorridorResult
{
    bool ok{ false };
    std::vector<std::int32_t> createdSectors{};
    std::vector<SplineStationFrame> stations{};
    double totalArcLength{};
    double minRadiusOfCurvature{};
    std::int32_t perimeterUvRepeats{};
    std::size_t triangulatedSideQuads{};
    std::size_t adjoinCount{};
    std::int32_t windCogIndex{ -1 };
    std::string windScriptName{};
    std::string windScriptText{};
    std::string error{};
};

/**
 * Samples a piecewise cubic Hermite/Bezier 3D spline at `segments + 1` equal
 * arc-length stations using parallel-transport Rotation-Minimizing (Bishop)
 * frames seeded from +Z (with automatic holonomy closure on closed loops).
 */
[[nodiscard]] std::optional<std::vector<SplineStationFrame>> sampleSplineBishopFrames(
    const SplineCurve3D& curve,
    std::int32_t segments,
    double* outTotalArcLength = nullptr,
    double* outMinRadiusOfCurvature = nullptr,
    std::string* outError = nullptr);

/**
 * Sweeps an M-gon cross-section (3 <= M <= 24) along a 3D cubic spline into
 * adjoined convex sectors. Enforces the inner curvature self-intersection
 * guard (R_curve <= width / 2 refuses cleanly), splits non-planar side quads
 * on banking/pitching bends along the convexity-preserving diagonal so every
 * sector is strictly planar and convex (<= 24 corners), snaps perimeter U to
 * integer texture repeats, maps V continuously along arc length, and adjoins
 * consecutive segments (including loop closure when `curve.closedLoop` is true).
 */
[[nodiscard]] SplineCorridorResult levelBuildSplineCorridor(
    Level& level,
    const SplineCorridorOptions& options);

/**
 * Deforms a Prefab along `curve` using parallel-transport Bishop frames while
 * re-planing / triangulating warped faces and re-adjoining adjacent segments.
 */
[[nodiscard]] SplineCorridorResult levelBendPrefabAlongSpline(
    Level& level,
    const Prefab& prefab,
    const SplineCurve3D& curve,
    const SplinePrefabBendOptions& options = {});

/** Convenience overload bending an existing selection of sectors along `curve`. */
[[nodiscard]] SplineCorridorResult levelBendPrefabAlongSpline(
    Level& level,
    std::span<const std::int32_t> sourceSectors,
    const SplineCurve3D& curve,
    const SplinePrefabBendOptions& options = {});

/**
 * Builds an outward-wound 3DO pipe mesh along the spline and clips it per
 * overlapping host sector via `clipModelToSectorPlanes` (< 500 faces/mesh,
 * walkable collide=3 faces sorted first).
 */
[[nodiscard]] ModelSectorClipResult levelBuildSplineWalkstructTube(
    Level& level,
    const SplineCorridorOptions& options);

} // namespace sed::level
