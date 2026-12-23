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

/**
 * Unadjoins `surface` (and its reciprocal mirror) while optionally restoring
 * remembered pre-adjoin wall metadata (`Surface::preAdjoinMemory`: material,
 * UVs, extraLight, flags, geo) captured when the opening was originally adjoined.
 * Unadjoining the closed back of several openings closes and restores them all.
 */
bool levelUnadjoinSurfaceRestoringMemory(
    Level& level,
    SurfaceRef surface,
    bool restoreWallMemory = true) noexcept;

struct SeparateAdjoinedSectorsResult
{
    bool valid{ false };
    std::size_t adjoinsSevered{};
    std::size_t wallsRestoredFromMemory{};
    std::size_t boundaryVerticesIsolated{};
    std::string error{};
};

/**
 * Detaches `sectors` from adjoined neighbors cleanly: severs every qualifying
 * portal adjoin, restores remembered pre-adjoin wall metadata when available,
 * and ensures boundary vertices of detached sectors are fully decoupled from
 * former neighbors so subsequent sector transforms never stretch neighbors.
 */
SeparateAdjoinedSectorsResult levelSeparateAdjoinedSectors(
    Level& level,
    std::span<const std::int32_t> sectors,
    bool restoreWallMemory = true,
    bool severInternalAdjoins = true);

/**
 * Generates a counter-clockwise regular `sides`-gon footprint (`3 <= sides <= 24`)
 * centered at `center` with circumradius `radius`. Returns empty on invalid args.
 */
[[nodiscard]] std::vector<TPoint2> makeRegularPolygonFootprint(
    TPoint2 center,
    double radius,
    int sides,
    double rotationDeg = 0.0);

struct CarvePolygonBlockOptions
{
    /** 3..24-corner strictly convex 2D footprint (CW or CCW accepted). */
    std::vector<TPoint2> footprint{};
    double zMin{};
    double zMax{};
    /** Optional material applied to newly exposed vertical prism walls. */
    std::string wallMaterial{};
    /** Optional material applied to newly exposed top/bottom caps (defaults to `wallMaterial`). */
    std::string capMaterial{};
    /** When true, nudges any Thing inside the carved solid into the nearest surviving sector. */
    bool nudgeInteriorThings{ true };
};

struct CarvePolygonBlockResult
{
    bool valid{ false };
    std::size_t sectorsCleaved{};
    std::size_t interiorPiecesDeleted{};
    std::size_t exposedSurfacesTextured{};
    std::size_t thingsNudged{};
    std::string error{};
};

/**
 * Atomically carves a 3..24-sided convex prism/block out of all overlapping
 * convex sectors in one step, textures newly exposed walls/caps, and optionally
 * nudges interior Things outside the carved solid into surviving rooms.
 */
CarvePolygonBlockResult levelCarvePolygonBlock(
    Level& level,
    const CarvePolygonBlockOptions& options);

struct HollowEnclosedBlockOptions
{
    /** Selected inward-facing surrounding walls enclosing a closed convex void (e.g., around a carved pillar). */
    std::vector<SurfaceRef> boundaryWalls{};
    /** Optional floor cap material (auto-created when no selected wall forms the bottom cap). */
    std::string floorMaterial{};
    /** Optional ceiling cap material (auto-created when no selected wall forms the top cap). */
    std::string ceilingMaterial{};
    /** Optional colormap override (defaults to first boundary sector's colormap). */
    std::string colormap{};
    /** Optional explicit Z bounds for auto-generated floor/ceiling caps. */
    std::optional<double> floorZ{};
    std::optional<double> ceilingZ{};
};

struct HollowEnclosedBlockResult
{
    bool valid{ false };
    std::int32_t newSectorIndex{ -1 };
    std::size_t adjoinsCreated{};
    std::size_t capsCreated{};
    std::string error{};
};

/**
 * Hollows a closed convex void bounded by selected surrounding walls: computes
 * the interior sector via exact 3D half-space intersection, closes any unselected
 * floor/ceiling caps, and adjoins all selected boundary walls in one atomic step.
 * Refuses cleanly if the selected walls do not enclose a bounded convex void.
 */
HollowEnclosedBlockResult levelHollowEnclosedBlock(
    Level& level,
    const HollowEnclosedBlockOptions& options);

} // namespace sed::level
