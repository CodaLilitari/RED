#pragma once

#include "sed/assets/3do.hpp"
#include "sed/level.hpp"
#include "sed/level/recipes.hpp"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace sed::level
{

struct OptimizedTerrainResult
{
    bool ok{ false };
    std::vector<std::int32_t> createdSectors{};
    std::size_t rawCellCount{};
    std::size_t mergedSectorCount{};
    std::size_t adjoinPairs{};
    std::string error{};
};

/**
 * Builds heightmap terrain while merging contiguous coplanar/near-coplanar
 * rectangular cell regions (within `heightTolerance`) into larger convex box
 * sectors so wide terrain stays well within retail JK/MotS's 128-sector/frame budget.
 */
[[nodiscard]] OptimizedTerrainResult levelBuildOptimizedHeightmapTerrain(
    Level& level,
    const TerrainParameters& parameters,
    double heightTolerance = 1e-4);

struct SectorTerrainTile
{
    std::int32_t row{};
    std::int32_t column{};
    TVector origin{};
    assets::Model3do model{};
};

/**
 * Splits heightmap terrain into per-sector 3DO tiles (one model per cell or
 * `tileCells x tileCells` patch) sharing continuous boundary vertex heights so
 * retail per-sector frustum culling works without seam cracks.
 */
[[nodiscard]] std::optional<std::vector<SectorTerrainTile>> levelBuildPerSectorTerrainModels(
    const TerrainParameters& parameters,
    std::string_view materialName = "dflt.mat",
    std::int32_t tileCells = 1);

enum class TerrainSculptOp : std::uint8_t
{
    Raise = 0,
    Lower = 1,
    Smooth = 2,
    Flatten = 3,
};

/** Applies one deterministic radial sculpt stroke to `parameters.heights`. Returns modified cell count. */
std::size_t terrainSculptHeights(
    TerrainParameters& parameters,
    double centerX,
    double centerY,
    double radius,
    double strength,
    TerrainSculptOp op,
    double flattenHeight = 0.0);

struct FlowingWaterChainResult
{
    bool ok{ false };
    std::vector<std::int32_t> sectorChain{};
    std::string error{};
};

/**
 * Orders an unordered selection of 1 to 64 sectors along reciprocal adjoins.
 * Starts at the lower-index endpoint. A disconnected, branched or cyclic
 * selection returns an error and no partial chain.
 */
[[nodiscard]] FlowingWaterChainResult levelOrderFlowingWaterChain(
    const Level& level,
    std::span<const std::int32_t> selectedSectors);

struct FlowingWaterOptions
{
    std::vector<std::int32_t> sectorChain{};
    double thrustSpeed{ 1.5 };
    double surfaceScrollSpeed{ 0.5 };
    ColorF tint{ 0.1f, 0.25f, 0.35f, 1.0f };
    std::string waterMaterial{};
    /** Optional door/floodgate Thing index: when set, generates Milestone-2 startup + door-gated flow COG. */
    std::optional<std::int32_t> floodgateDoorThing{};
};

struct FlowingWaterResult
{
    bool ok{ false };
    std::size_t sectorsConfigured{};
    std::size_t waterSurfacesConfigured{};
    std::vector<TVector> sectorFlowDirections{};
    std::int32_t placedCogIndex{ -1 };
    std::string generatedScriptName{};
    std::string generatedScriptText{};
    std::string error{};
};

/**
 * Configures an ordered chain of sectors as flowing water: marks underwater
 * flags/tint, computes tangent flow vectors along the chain, and places a
 * retail-valid COG applying `SectorThrust` and `SlideWall` (with optional
 * door-gated startup thrust control).
 */
[[nodiscard]] FlowingWaterResult levelBuildFlowingWaterChannel(
    Level& level,
    const FlowingWaterOptions& options);

} // namespace sed::level
