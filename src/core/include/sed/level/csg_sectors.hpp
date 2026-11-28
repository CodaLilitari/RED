#pragma once

#include "sed/assets/3do.hpp"
#include "sed/level.hpp"

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace sed::level
{

enum class CsgBrushOp : std::uint8_t
{
    Add = 0,      // Hollow room volume
    Subtract = 1, // Solid obstacle / cutout volume carved out of overlapping Add rooms (or doorway/window opening)
};

struct CsgBrushBox
{
    CsgBrushOp op{ CsgBrushOp::Add };
    TVector minCorner{};
    TVector maxCorner{};
    std::string material{ "dflt.mat" };
    /** Optional persistent logical ID assigned to generated sectors/faces so COGs survive CSG recompilation. */
    std::uint64_t logicalSectorId{};
    std::uint64_t logicalFaceId{};
};

struct CsgCompileResult
{
    bool ok{ false };
    std::vector<std::int32_t> createdSectors{};
    std::size_t adjoinsCreated{};
    std::string error{};
};

/**
 * Compiles ordered additive/subtractive box brushes into watertight, convex,
 * auto-adjoined JKL sectors. Additive brushes become convex room sectors;
 * overlapping pairs automatically connect via shared portals; subtractive
 * brushes carve openings/pillars out of overlapping additive sectors while
 * keeping every output sector convex and propagating logical IDs.
 */
[[nodiscard]] CsgCompileResult levelCompileCsgBrushes(
    Level& level,
    std::span<const CsgBrushBox> brushes,
    bool autoAdjoin = true);

struct ConvexMeshSectorResult
{
    bool ok{ false };
    std::int32_t sectorIndex{ -1 };
    std::size_t adjoinsCreated{};
    std::string error{};
};

/**
 * Converts a closed, convex 3DO/OBJ mesh into a native negative-space Sector
 * (verifying planarity, inward-facing normals, and convexity) and optionally
 * auto-adjoins it with touching existing sectors.
 */
[[nodiscard]] ConvexMeshSectorResult levelBuildSectorFromConvexMesh(
    Level& level,
    const assets::Model3doMesh& mesh,
    std::string_view defaultMaterial = "dflt.mat",
    bool autoAdjoinWithExisting = true);

} // namespace sed::level
