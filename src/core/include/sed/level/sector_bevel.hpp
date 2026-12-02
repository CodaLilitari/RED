#pragma once

#include "sed/level.hpp"
#include "sed/level/transform.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace sed::level
{

struct SectorBevelResult
{
    bool ok{ false };
    std::size_t edgesBeveled{};
    std::size_t portalsBeveled{};
    std::vector<std::int32_t> modifiedSectors{};
    std::vector<std::int32_t> createdCollarSectors{};
    std::vector<SurfaceRef> createdBevelSurfaces{};
    std::string error{};
};

/**
 * Symmetric inward dihedral chamfer on solid convex sector edges.
 *
 * Deduplicates shared physical edges across `edges`. For each edge between solid
 * faces F1, F2 with inward unit normals n1, n2 and interior dihedral
 * theta = pi - acos(n1 . n2), clips the sector along inward normal
 * m = normalize(n1 + n2) at setback d = width / (2 * cos((pi - theta) / 2))
 * from the edge line, discarding the outer corner wedge while keeping all
 * coplanar neighbor floors, ceilings, and walls strictly on their original
 * planes and preserving <= 24 corners per surface. Failure-atomic on face
 * collapse (e.g. when `width` exceeds an adjacent wall width) or portal touch.
 */
[[nodiscard]] SectorBevelResult levelBevelSectorEdges(
    Level& level,
    std::span<const EdgeRef> edges,
    double width);

/**
 * Portal-opening tapered frustum collar bevel.
 *
 * Deduplicates duplicate or reciprocal portal selections. For each portal in its
 * source sector, offsets non-coplanar portal ring edges outward in the wall
 * plane by `width` while keeping flush floor/ceiling/wall edges at 0 offset
 * whenever coplanar with the room's boundary planes (e.g. a doorway flush with
 * a coplanar floor produces a 3-sided jamb/lintel splay with zero floor step!).
 * Carves `collarDepth` into the neighbor room, inserts a convex tapered frustum
 * collar sector, reciprocally adjoins both portals, and aligns UVs along each
 * bevel edge. Failure-atomic on face collapse, invalid depth, or > 24 corners.
 */
[[nodiscard]] SectorBevelResult levelBevelAdjoinOpenings(
    Level& level,
    std::span<const SurfaceRef> portals,
    double width,
    double collarDepth);

/**
 * Multi-edge selection overload: deduplicates multiple selected edges belonging
 * to the same portal opening and delegates to `levelBevelAdjoinOpenings`.
 */
[[nodiscard]] SectorBevelResult levelBevelAdjoinOpenings(
    Level& level,
    std::span<const EdgeRef> portalEdges,
    double width,
    double collarDepth);

} // namespace sed::level
