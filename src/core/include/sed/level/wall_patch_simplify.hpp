#pragma once

#include "sed/level.hpp"
#include "sed/level/merge.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace sed::level
{

struct WallPatchSimplifyOptions
{
    double normalAngleToleranceDeg{ 0.25 };
    double planeDistanceTolerance{ 1e-4 };
    double uvAffineTolerance{ 1e-3 };
    /** When true, solid surfaces directly bound by a PlacedCog are kept isolated;
     *  when false (default), they merge cleanly and PlacedCog bindings remap onto
     *  the surviving convex polygon containing them. */
    bool isolateCogBoundSolidSurfaces{ false };
};

struct WallPatchSimplifyResult
{
    bool ok{ false };
    std::size_t sectorsProcessed{};
    std::size_t surfacesBefore{};
    std::size_t surfacesAfter{};
    std::size_t wallPlanesSimplified{};
    std::size_t remappedCogBindings{};
    std::string error{};
};

/**
 * Simplifies fragmented coplanar solid wall triangles and shards across `sectors`
 * (or all sectors in `level` when `sectors` is empty) around preserved portals
 * and material/UV boundaries into minimal strictly convex polygons (`<= 24` corners,
 * e.g. 4 clean convex miter quads around a rectangular doorway!), while preserving
 * and remapping all `PlacedCog` sector/surface references and `cogLogicalBindings`.
 * Failure-atomic.
 */
[[nodiscard]] WallPatchSimplifyResult levelSimplifyCoplanarWallPatches(
    Level& level,
    std::span<const std::int32_t> sectors = {},
    const WallPatchSimplifyOptions& options = {});

} // namespace sed::level
