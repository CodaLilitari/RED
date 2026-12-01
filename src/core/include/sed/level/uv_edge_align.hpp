#pragma once

#include "sed/level.hpp"
#include "sed/level/uv.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>

namespace sed::level
{

struct UvEdgeAlignResult
{
    bool valid{ false };
    std::size_t surfacesAligned{};
    std::size_t surfacesSkipped{};
    std::string error{};
};

/**
 * Aligns each requested surface's UVs directly in its own 3D plane pinned to
 * its lowest world-Z edge:
 * - `V = 0` along the lowest edge,
 * - `U = 0` at that edge's start corner,
 * - remaining vertices projected orthonormally in the face's true 3D plane at
 *   exact 1:1 texel scale (eliminating world-axis slope squashing on ramps and
 *   bevels).
 * Preserves per-corner baked light colors (`TexVertex::color`) and respects
 * `level.uvCoordinateSpace` (`TexturePixels` vs `Normalized`).
 */
UvEdgeAlignResult levelAlignUvToBottomEdge(
    Level& level,
    std::span<const SurfaceRef> surfaces,
    double texelsPerUnit = 64.0,
    const UvTextureDimensionsResolver& resolveTextureDimensions = {});

/**
 * Aligns every surface sharing the physical edge `(vertexA -> vertexB)` of
 * `sectorIndex` (and optionally across connected/neighboring sectors sharing
 * those edge endpoint positions) so `U = 0` at `vertexA`, `U = |B - A|` scale
 * at `vertexB`, and `V = 0` along `(vertexA -> vertexB)` with continuous
 * right-handed 1:1 3D wrap around pipes, beams, and arches.
 * Preserves per-corner baked light colors (`TexVertex::color`).
 */
UvEdgeAlignResult levelAlignUvToEdge(
    Level& level,
    std::int32_t sectorIndex,
    std::int32_t vertexA,
    std::int32_t vertexB,
    double texelsPerUnit = 64.0,
    bool acrossConnectedSectors = true,
    const UvTextureDimensionsResolver& resolveTextureDimensions = {});

} // namespace sed::level
