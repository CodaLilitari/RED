#pragma once

#include "sed/level.hpp"
#include "sed/level/recipes.hpp"
#include "sed/level/terrain_water_tools.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace sed::level
{

// Sith Engine surface footstep material/depth flags (JKDF2 / MotS sithSurface)
inline constexpr std::int32_t SF_Metal = 0x10000;
inline constexpr std::int32_t SF_Puddle = 0x40000;
inline constexpr std::int32_t SF_Earth = 0x80000;
inline constexpr std::int32_t SF_VeryDeepWater = 0x100000;

struct WaterFillPlane
{
    std::int32_t originalSector{ -1 };
    /** Solved water surface plane z(x, y) = slopeX * x + slopeY * y + interceptZ. */
    double slopeX{};
    double slopeY{};
    double interceptZ{};
    /** Unit upward plane normal (-slopeX, -slopeY, 1) / norm. */
    TVector upwardNormal{ 0.0, 0.0, 1.0 };
    TVector anchorPoint{};
    bool isSlopedSpillway{ false };

    [[nodiscard]] double evalZ(const double x, const double y) const noexcept
    {
        return slopeX * x + slopeY * y + interceptZ;
    }
};

struct WaterFillSolveOptions
{
    /** Seed sector from which water floods across passable (`SAF_Move`) portals. */
    std::int32_t sourceSector{ -1 };
    /** Target water surface Z for hydrostatic pools (or upper spillway sheet reference). */
    double targetSurfaceZ{ 0.0 };
    /** Optional total water volume budget (JKU^3); when set, caps basin fill by volume. */
    std::optional<double> maxVolumeBudget{};
    /** Base XY column sampling grid resolution (JKU). */
    double columnGridStep{ 0.0625 };
    /** Flowing sheet thickness (JKU) carried along inclined spillways above lower pools. */
    double spillwaySheetDepth{ 0.25 };
    /** Floor gradient threshold (|dz/dx, dz/dy|) distinguishing sloped chutes from flat basins. */
    double slopedFloorGradientThreshold{ 0.05 };
    /** Maximum walkable wade depth (JKU) partitioned into 3 equal footstep depth bands. */
    double standingDepthThreshold{ 0.60 };
    /** Underwater sector visual/audio configuration. */
    ColorF tint{ 0.12f, 0.30f, 0.42f, 1.0f };
    std::string underwaterSound{ "00underwater.wav" };
    double underwaterSoundVolume{ 0.8 };
    std::string waterSurfaceMaterial{ "00water1.mat" };
    /** Current and UV scroll speeds for generated startup COG. */
    double thrustSpeed{ 1.5 };
    double surfaceScrollSpeed{ 0.5 };
};

struct WaterFillSolveResult
{
    bool ok{ false };
    std::vector<WaterFillPlane> solvedPlanes{};
    std::vector<std::int32_t> submergedSectors{};
    std::vector<SurfaceRef> waterSurfaces{};
    std::size_t sectorsCleaved{};
    std::size_t maxCleavesOnSingleSector{};
    std::size_t puddleFloors{};
    std::size_t shallowWaterFloors{};
    std::size_t deepWadeFloors{};
    double solvedTotalVolume{};
    std::int32_t placedCogIndex{ -1 };
    std::string generatedScriptName{};
    std::string generatedScriptText{};
    std::string error{};
};

/**
 * Traverses passable adjoins (`SAF_Move`) from `options.sourceSector` up to
 * `targetSurfaceZ` (or `maxVolumeBudget`), solves horizontal hydrostatic planes
 * for flat basins and least-squares sloped planes for inclined spillways while
 * constraining shared non-waterfall portals to meet along the exact portal
 * waterline segment (without flattening inclined chutes and keeping free-overfall
 * waterfall drops decoupled).
 *
 * Cleaves partially submerged sectors at most once, configures `SECF_Underwater`,
 * tint, `00underwater.wav`, two-sided translucent water adjoins, volume-weighted
 * `SectorThrust` + `SlideWall` startup COG (verified via `compileCog`), and
 * classifies walkable shallow floors into 3 equal depth bands (`SF_Puddle`,
 * `SF_Water`, `SF_VeryDeepWater`, clearing `SF_Metal | SF_Earth`).
 */
[[nodiscard]] WaterFillSolveResult levelSolveAndBakeWaterFill(
    Level& level,
    const WaterFillSolveOptions& options);

} // namespace sed::level
