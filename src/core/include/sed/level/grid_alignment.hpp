#pragma once

#include "sed/level.hpp"

#include <optional>
#include <span>

namespace sed::level
{

/**
 * Orthonormal 3D grid frame plus Euler orientation matching RED's viewport
 * grid convention: `R = Rz(yaw) * Ry(pitch) * Rx(roll)` where column 0 is
 * `axisA`, column 1 is `axisB`, and column 2 is `normal = axisA x axisB`.
 */
struct GridFrameResult
{
    bool valid{ false };
    TVector origin{};
    TVector axisA{ 1.0, 0.0, 0.0 };
    TVector axisB{ 0.0, 1.0, 0.0 };
    TVector normal{ 0.0, 0.0, 1.0 };
    double yawDeg{ 0.0 };
    double pitchDeg{ 0.0 };
    double rollDeg{ 0.0 };
};

/** Reconstructs orthonormal grid axes from `R = Rz(yaw) * Ry(pitch) * Rx(roll)`. */
[[nodiscard]] bool gridAxesFromEulerDeg(
    double yawDeg,
    double pitchDeg,
    double rollDeg,
    TVector& axisA,
    TVector& axisB,
    TVector& normal) noexcept;

/** Builds an orthonormal `GridFrameResult` and deterministic Euler angles from `(origin, axisA, axisB)`. */
[[nodiscard]] GridFrameResult computeGridFrameFromAxes(
    const TVector& origin,
    const TVector& axisAInput,
    const TVector& axisBInput) noexcept;

/**
 * Computes a horizontal plan-view grid (`normal = +Z`) whose X axis runs
 * parallel to the selected wall's horizontal edge, with origin anchored on
 * the wall's lowest edge start.
 */
[[nodiscard]] GridFrameResult computeGridFrameFromWallEdge(
    const Sector& sector,
    const Surface& surface) noexcept;

/**
 * Computes a grid frame lying directly on the selected surface's 3D plane
 * (`normal = surface unit normal`), with `axisA` aligned to the surface's
 * lowest world-Z edge (or longest edge on ties) and origin at its start corner.
 */
[[nodiscard]] GridFrameResult computeGridFrameFromSurfacePlane(
    const Sector& sector,
    const Surface& surface) noexcept;

/**
 * Computes a grid frame whose X axis runs from `a` to `b` (`origin = a`),
 * keeping the grid normal aligned with world +Z projected perpendicular to `b - a`
 * (or +X for vertical edges).
 */
[[nodiscard]] GridFrameResult computeGridFrameFromVertexPair(
    const TVector& a,
    const TVector& b) noexcept;

/** Computes the arithmetic centroid of finite selection points for grid origin snapping. */
[[nodiscard]] std::optional<TVector> computeGridOriginFromSelection(
    std::span<const TVector> points) noexcept;

/** Returns the default world-axes XY grid frame at origin `(0, 0, 0)`. */
[[nodiscard]] GridFrameResult worldAxesGridFrame() noexcept;

} // namespace sed::level
