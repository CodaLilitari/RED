#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>

#include "sed/assets/mat_palette_check.hpp"
#include "sed/level.hpp"

namespace sed::level
{

/** Options for constructing a closed convex cone or frustum sector (`addCone`). */
struct ConeSectorOptions
{
    TVector baseCenter{ 0.0, 0.0, 0.0 };
    TVector axisDir{ 0.0, 0.0, 1.0 };
    double baseRadius{ 2.0 };
    /** `0.0` builds a sharp apex cone (`N` side triangles + 1 base `N`-gon); `> 0.0` builds a frustum (`N` planar side quads + 2 `N`-gon caps). */
    double topRadius{ 0.0 };
    double height{ 3.0 };
    /** Circumferential polygon side count (`3 <= sides <= 24` for retail Sith face-vertex limits). */
    std::int32_t sides{ 8 };
    std::string material{ "dflt.mat" };
    std::int32_t layer{ 0 };
};

/** Options for constructing a closed convex planar-ring UV-sphere sector (`addSphere`). */
struct SphereSectorOptions
{
    TVector center{ 0.0, 0.0, 0.0 };
    TVector axisDir{ 0.0, 0.0, 1.0 };
    double radius{ 2.0 };
    /** Longitude subdivisions around the equator (`3 <= slices <= 24`). */
    std::int32_t slices{ 12 };
    /** Latitude bands from south pole to north pole (`2 <= stacks <= 24`). */
    std::int32_t stacks{ 6 };
    std::string material{ "dflt.mat" };
    std::int32_t layer{ 0 };
};

/** Options for convexity-preserving vertex dissolve / corner truncation (`deleteVertex`). */
struct VertexDeleteOptions
{
    bool force{ false };
    double coplanarMergeTol{ 1e-4 };
};

/** Summary receipt returned by convexity-preserving sector vertex deletion. */
struct VertexDeleteReceipt
{
    std::int32_t sectorIndex{ -1 };
    std::int32_t deletedVertex{ -1 };
    std::size_t verticesRemaining{};
    std::size_t surfacesRemaining{};
    std::size_t updatedSurfaces{};
    std::size_t rebuiltCapSurfaces{};
    bool wasRedundantCollinear{ false };
};

/** Summary receipt returned by convexity-preserving surface deletion/dissolve (`deleteSurface`). */
struct SurfaceDeleteReceipt
{
    std::int32_t survivingSector{ -1 };
    bool mergedAdjoinedSector{ false };
    bool mergedCoplanarNeighbor{ false };
    bool dissolvedBoundingPlane{ false };
    bool deletedRawSurface{ false };
    std::size_t surfacesRemaining{};
};

/**
 * Builds a closed convex cone (`topRadius == 0`) or truncated cone frustum (`topRadius > 0`)
 * sector with inward Sith normals, valid UVs, and `<= 24` vertices on every face.
 */
[[nodiscard]] sed::assets::Result<std::int32_t> levelBuildConeSector(
    Level& level,
    const ConeSectorOptions& options);

/**
 * Builds a closed convex UV-sphere sector composed of polar triangle fans and strictly
 * planar mid-latitude trapezoid rings (`<= 24` vertices per face) with inward Sith normals.
 */
[[nodiscard]] sed::assets::Result<std::int32_t> levelBuildSphereSector(
    Level& level,
    const SphereSectorOptions& options);

/**
 * Builds a closed convex 3D sector from an unstructured 3D point cloud via 3D Quickhull
 * (ignoring interior/duplicate points) followed by coplanar facet merging (`<= 24` corners/face)
 * and inward Sith normal orientation.
 */
[[nodiscard]] sed::assets::Result<std::int32_t> levelBuildSectorFromPointCloud(
    Level& level,
    std::span<const TVector> points,
    double coplanarMergeTol = 1e-4);

/**
 * Removes a vertex from a convex sector while preserving sector closure and convexity:
 * - Removes redundant collinear edge vertices directly, or
 * - Truncates an extreme 3D corner to the convex hull of the remaining `V - 1` vertices,
 *   preserving unaffected faces and closing the corner opening with planar convex cap face(s).
 * Refuses when `< 4` non-coplanar vertices would remain or when adjoins/COG bindings block deletion
 * (unless `force == true`).
 */
[[nodiscard]] sed::assets::Result<VertexDeleteReceipt> levelDeleteSectorVertex(
    Level& level,
    VertexRef target,
    bool force = false);

[[nodiscard]] sed::assets::Result<VertexDeleteReceipt> levelDeleteSectorVertex(
    Level& level,
    std::int32_t sector,
    std::int32_t vertex,
    const VertexDeleteOptions& options);

[[nodiscard]] sed::assets::Result<VertexDeleteReceipt> levelDissolveSectorVertex(
    Level& level,
    std::int32_t sector,
    std::int32_t vertex,
    bool force = false);

/**
 * Dissolves a surface while preserving convex room validity whenever possible:
 * - Adjoined portal surface: merges the two adjoined sectors via `levelMergeSectors` if convex;
 * - Coplanar subdivided wall/floor: merges `target` into its coplanar same-sector neighbor;
 * - Chamfer/bevel plane: re-intersects the remaining sector half-spaces if they still bound a finite convex solid;
 * - Otherwise refuses when `!force` (or removes the raw surface via `levelDeleteSurface` when `force == true`).
 */
[[nodiscard]] sed::assets::Result<SurfaceDeleteReceipt> levelDeleteSurfaceAndMerge(
    Level& level,
    SurfaceRef target,
    bool force = false);

} // namespace sed::level
