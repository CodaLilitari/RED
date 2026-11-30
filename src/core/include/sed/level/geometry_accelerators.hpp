#pragma once

#include "sed/level.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace sed::level
{

struct ThreePointPlaneResult
{
    bool ok{ false };
    TVector normal{};
    TVector point{};
    std::string error{};
};

/** Constructs a unit cleave plane from three noncollinear 3D points. */
[[nodiscard]] ThreePointPlaneResult computePlaneFromThreePoints(
    const TVector& a, const TVector& b, const TVector& c) noexcept;

/**
 * Cleaves `sector` using the exact plane passing through three noncollinear
 * vertices (SecCleave workflow). Failure-atomic on collinear points or invalid geometry.
 */
bool levelCleaveSectorByThreeVertices(
    Level& level,
    std::int32_t sector,
    const VertexRef& a,
    const VertexRef& b,
    const VertexRef& c) noexcept;

/**
 * Extrudes `surface` along an arbitrary finite 3D `offset` vector (allowing
 * slanted/angled corridors and beveled extrusions, not only normal-aligned
 * extrusion) with optional uniform scale factor `capScale` (> 0) around the
 * cap centroid. Failure-atomic on non-convex or degenerate results.
 */
[[nodiscard]] std::optional<std::int32_t> levelExtrudeSurfaceDirectional(
    Level& level,
    SurfaceRef surface,
    const TVector& offset,
    double capScale = 1.0);

struct ThingScatterOptions
{
    std::vector<SurfaceRef> targetSurfaces{};
    std::vector<std::string> templates{};
    std::uint64_t seed{ 1 };
    std::size_t count{ 10 };
    double minSpacing{ 0.5 };
    double maxSlopeDegrees{ 35.0 };
    double wallClearance{ 0.1 };
    double heightOffset{ 0.0 };
    bool randomYaw{ true };
    std::int32_t layer{ 0 };
};

struct ThingScatterResult
{
    bool ok{ false };
    std::vector<std::int32_t> placedThings{};
    std::size_t attempts{};
    std::size_t rejectedSlope{};
    std::size_t rejectedSpacing{};
    std::size_t rejectedClearance{};
    std::string error{};
};

/**
 * Deterministic seeded Thing scatter brush across selected world surfaces.
 * Enforces slope limits, minimum spacing, sector containment, and wall
 * clearance, and publishes atomically.
 */
[[nodiscard]] ThingScatterResult levelScatterThings(
    Level& level,
    const ThingScatterOptions& options);

} // namespace sed::level
