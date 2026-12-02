#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "sed/geometry.hpp"
#include "sed/level.hpp"

namespace sed::level
{

/** How `levelInsetSurfaceInPlane` computes the inner N-gon contour. */
enum class InPlaneInsetMode : std::uint8_t
{
    /** Uniform perpendicular inward edge setback `setback > 0` (JKU). */
    EdgeSetback = 0,
    /** Uniform radial scale `scaleFactor` in `(0, 1)` toward the face centroid. */
    CentroidScale = 1,
};

/** Parameters for NJED `Surface Tools`-style coplanar ring-quad face inset (`JED-01`). */
struct InPlaneInsetOptions
{
    InPlaneInsetMode mode{ InPlaneInsetMode::EdgeSetback };
    /** Perpendicular edge setback in JKU when `mode == EdgeSetback`. */
    double setback{ 0.1 };
    /** Centroid scale factor in `(0, 1)` when `mode == CentroidScale`. */
    double scaleFactor{ 0.75 };
    /** When `target` is adjoined, simultaneously frame both sides of the portal into an inner portal + 2N wall quads. */
    bool insetAdjoinPair{ false };
    /** Optional material override applied to newly created border frame quads (especially on adjoin doorway frames). */
    std::string frameMaterial{};
};

/** Outcome of `levelInsetSurfaceInPlane`. */
struct InPlaneInsetResult
{
    bool ok{ false };
    std::string error{};
    /** Inner N-gon surface (replaces `target` in place). */
    SurfaceRef innerSurface{ -1, -1 };
    /** Partner inner N-gon when `insetAdjoinPair` framed an adjoined portal. */
    std::optional<SurfaceRef> pairedInnerSurface{};
    /** Newly appended surrounding convex border quads on the target (and optional paired) sector. */
    std::vector<SurfaceRef> borderQuads{};
};

/**
 * Replaces planar convex `target` (`3 <= N <= 24`) in-plane with 1 inner N-gon
 * plus N surrounding convex border quads without tilting neighboring walls,
 * affinely interpolating UVs and independent W/RGB corner lights.
 */
InPlaneInsetResult levelInsetSurfaceInPlane(
    Level& level,
    SurfaceRef target,
    const InPlaneInsetOptions& options = {});

/** Parameters for `Point Extruder` convex pyramid/spire extrusion (`JED-01`). */
struct PointExtrudeOptions
{
    /** Distance along the source surface's outward normal (`> 0` JKU unless `explicitApex` is supplied). */
    double length{ 1.0 };
    /** Optional world/tangent offset added to `centroid + length * n_out`. */
    TVector tangentOffset{};
    /** Optional explicit world-space apex overriding `length` + `tangentOffset`. */
    std::optional<TVector> explicitApex{};
    /** Optional material override for the N triangular side faces. */
    std::string sideMaterial{};
};

/** Outcome of `levelExtrudeSurfaceToPoint`. */
struct PointExtrudeResult
{
    bool ok{ false };
    std::string error{};
    std::int32_t createdSector{ -1 };
    SurfaceRef basePortal{ -1, -1 };
    std::vector<SurfaceRef> sideSurfaces{};
};

/**
 * Extrudes unadjoined planar convex `source` (`3 <= N <= 24`) to a single apex
 * point strictly on its outward side, creating a closed convex `(N + 1)`-face
 * pyramid sector adjoined across the base portal.
 */
PointExtrudeResult levelExtrudeSurfaceToPoint(
    Level& level,
    SurfaceRef source,
    const PointExtrudeOptions& options = {});

/** Parameters for `Transsectoral` thick shell sector generation (`JED-01`). */
struct TranssectoralShellOptions
{
    /** Outward shell thickness in JKU (`> 0`). */
    double thickness{ 0.15 };
    /** Maximum miter length multiple (`||d_v|| <= maxMiterMultiple * thickness`). */
    double maxMiterMultiple{ 4.0 };
    /** Optional explicit subset of unadjoined exterior surfaces; empty uses all unadjoined faces of `sectors`. */
    std::vector<SurfaceRef> explicitSurfaces{};
    /** Configure inner and outer shell faces as double-walled translucent glass canopies (`geo=4`, `FF_Transluent`). */
    bool translucentCanopy{ false };
    /** Optional material applied to shell faces. */
    std::string shellMaterial{};
};

/** Outcome of `levelBuildTranssectoralShell`. */
struct TranssectoralShellResult
{
    bool ok{ false };
    std::string error{};
    std::vector<std::int32_t> shellSectors{};
    std::size_t inwardAdjoinsCreated{};
    std::size_t lateralAdjoinsCreated{};
    std::size_t warpedQuadsSplit{};
};

/**
 * Builds one thick mitered shell sector per unadjoined exterior face of `sectors`
 * using SVD/eigenvalue least-squares vertex offsets (`d . n_f = thickness`),
 * adjoining each shell sector inward to its source sector and laterally across
 * shared exterior edges while splitting any warped lateral/outer quads along
 * consistent convex diagonals.
 */
TranssectoralShellResult levelBuildTranssectoralShell(
    Level& level,
    std::span<const std::int32_t> sectors,
    const TranssectoralShellOptions& options = {});

/** One 2D `(radius, axialZ)` knot in a revolved convex cross-section profile. */
struct ProfileVertex2D
{
    /** Radial distance from the revolution axis (`>= 0`; `<= 1e-6` welds onto the axis pole). */
    double radius{};
    /** Axial coordinate along `axisDir` from `axisOrigin`. */
    double z{};
};

/** Parameters for `Go Rotate` 2D convex profile lathe (`JED-01`). */
struct ProfileRevolveOptions
{
    std::vector<ProfileVertex2D> profile{};
    TVector axisOrigin{};
    TVector axisDir{ 0.0, 0.0, 1.0 };
    /** Total revolution sweep in degrees (`(0, 360]`; `360` closes and adjoins the full ring). */
    double sweepDegrees{ 360.0 };
    /** Angular wedge count (`>= 1` for `< 180` deg, `>= 3` for full `360` deg). */
    std::int32_t segments{ 8 };
    std::string material{ "dflt.mat" };
    std::int32_t layer{};
};

/** Outcome of `levelRevolveProfile`. */
struct ProfileRevolveResult
{
    bool ok{ false };
    std::string error{};
    std::vector<std::int32_t> createdSectors{};
    std::size_t adjoinsCreated{};
    std::size_t weldedPoleVertices{};
};

/**
 * Revolves a convex 2D `(r, z)` profile (`3 <= M <= 24`, `r >= 0`) around
 * `(axisOrigin, axisDir)` over `sweepDegrees` in `segments` convex wedges,
 * welding axis-contact vertices (`r <= 1e-6`) into single pole vertices and
 * adjoining consecutive wedges (including 360-degree closure).
 */
ProfileRevolveResult levelRevolveProfile(
    Level& level,
    const ProfileRevolveOptions& options);

} // namespace sed::level
