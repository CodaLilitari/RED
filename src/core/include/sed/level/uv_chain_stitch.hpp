#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "sed/level.hpp"

namespace sed::level
{

/** Options for multi-hop BFS spanning-tree UV chain stitching (`JED-01`). */
struct UvStitchChainOptions
{
    /** Shared-edge endpoint position matching tolerance in JKU (`2e-4` handles JED 4-decimal quantization). */
    double edgeMatchTolerance{ 2e-4 };
    /** Copy `anchor`'s `uScale` / `vScale` onto stitched faces. */
    bool propagateUvScale{ true };
    /** Copy `anchor`'s material name & slot onto stitched faces. */
    bool copyMaterial{ false };
};

/** Outcome of `levelStitchUvChain`. */
struct UvStitchChainResult
{
    bool ok{ false };
    std::string error{};
    /** Faces updated in BFS spanning-tree visit order (excludes `anchor`). */
    std::vector<SurfaceRef> stitchedSurfaces{};
    /** Target faces unreachable from `anchor` via shared edges in `targets`. */
    std::vector<SurfaceRef> unreachableSurfaces{};
    /** Number of non-tree cycle edges encountered across stitched faces. */
    std::size_t closedLoopEdgeCount{};
    /** Maximum UV discrepancy across non-tree closed-loop edges (0 when tree-acyclic or seamless). */
    double closedLoopSeamDelta{};
};

/**
 * Builds a shortest-path BFS spanning tree rooted at `anchor` over `targets`
 * across shared world edges (`||a0 - b1|| <= edgeMatchTolerance`), rigidly
 * unfolding each child face around its shared hinge edge into its parent's
 * plane at 1:1 texel scale while preserving per-corner W/RGB lights and
 * reporting `closedLoopSeamDelta` on cyclic rings.
 */
UvStitchChainResult levelStitchUvChain(
    Level& level,
    SurfaceRef anchor,
    std::span<const SurfaceRef> targets,
    const UvStitchChainOptions& options = {});

/** Optional surface attribute bitmask flags for `levelTransferCongruentSurfaceUv` (`Copy_SF`). */
namespace CongruentCopyField
{
inline constexpr std::uint32_t None          = 0u;
inline constexpr std::uint32_t Material      = 1u << 0u;
inline constexpr std::uint32_t SurfaceFlags  = 1u << 1u;
inline constexpr std::uint32_t FaceFlags     = 1u << 2u;
inline constexpr std::uint32_t ExtraLight    = 1u << 3u;
inline constexpr std::uint32_t GeoLightTex   = 1u << 4u;
inline constexpr std::uint32_t UvScale       = 1u << 5u;
} // namespace CongruentCopyField

/** Outcome of `levelTransferCongruentSurfaceUv`. */
struct CongruentUvTransferResult
{
    bool ok{ false };
    std::string error{};
    std::vector<SurfaceRef> transferredSurfaces{};
    std::vector<SurfaceRef> rejectedSurfaces{};
    double maxResidual{};
};

/**
 * Transfers per-corner `(u, v)` sequences from `source` to congruent N-gons in
 * `targets` (`Copy_SF`) by finding the optimal cyclic shift (and optional mirror
 * reflection) matching edge lengths and interior turning angles within
 * `congruenceTolerance`, while preserving each target's baked corner lights.
 */
CongruentUvTransferResult levelTransferCongruentSurfaceUv(
    Level& level,
    SurfaceRef source,
    std::span<const SurfaceRef> targets,
    std::uint32_t copyFieldsMask = CongruentCopyField::UvScale,
    double congruenceTolerance = 1e-3);

} // namespace sed::level
