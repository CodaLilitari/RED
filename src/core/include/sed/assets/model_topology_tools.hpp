#pragma once

#include "sed/assets/3do.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace sed::assets
{

struct CoplanarDissolveOptions
{
    double maxNormalAngleDeg{ 0.5 };
    double planeTolerance{ 1e-5 };
    double uvTolerance{ 1e-4 };
    double lightTolerance{ 1e-3 };
};

struct CoplanarDissolveResult
{
    bool ok{ false };
    std::size_t pairsDissolved{};
    std::size_t facesBefore{};
    std::size_t facesAfter{};
    std::string error{};
};

/**
 * Dissolves edge-connected coplanar triangle pairs within each mesh of `model`
 * into convex quads whenever material, face flags, geometry/light modes,
 * vertex lighting, and affine UVs agree (first MESH-07 topology slice).
 * Preserves seams, other geosets, and hierarchy. Failure-atomic.
 */
[[nodiscard]] CoplanarDissolveResult dissolveCoplanarTriangles3do(
    Model3do& model,
    const CoplanarDissolveOptions& options = {});

struct HierarchyNodeMapping
{
    std::string donorNodeName{};
    /** Target mesh index in `target.meshes` (-1 for empty joint/pivot node). */
    std::int32_t targetMeshIndex{ -1 };
    /** Optional additive offset applied to the transplanted node's pivot. */
    TVector pivotOffset{};
};

struct HierarchyTransplantResult
{
    bool ok{ false };
    std::size_t nodesTransplanted{};
    std::string error{};
};

/**
 * Transplants the node hierarchy and pivots from `donor` onto `target` using an
 * explicit mapping from donor node names to target meshes. Refuses duplicate
 * mappings, missing donor nodes, out-of-range meshes, or invalid donor
 * hierarchies without modifying `target`.
 */
[[nodiscard]] HierarchyTransplantResult transplantModelHierarchy(
    Model3do& target,
    const Model3do& donor,
    std::span<const HierarchyNodeMapping> mappings);

} // namespace sed::assets
