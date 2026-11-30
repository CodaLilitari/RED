#pragma once

#include "sed/level.hpp"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace sed::level
{

/**
 * Structural level-design health metrics informed by the Massassi corpus study:
 * lighting contrast, shadow coverage, verticality, sector graph loops, asset
 * variety, and multiplayer spawn/pickup density. Read-only and non-prescriptive.
 */
struct LevelHealthMetrics
{
    std::size_t sectors{};
    std::size_t surfaces{};
    double floorAreaJku2{};
    double visibleSurfacesPer100Jku2{};

    std::size_t distinctMaterials{};
    double topMaterialShare{};
    std::size_t distinctPropModels{};
    std::size_t distinctFloorHeights{};

    double shadowSurfaceShare{};
    double medianCornerLight{};
    double lightContrastP90MinusP10{};
    double meanWithinSurfaceLightFalloff{};

    std::size_t sectorLoopCount{};
    double sectorLoopsPer100Sectors{};
    std::size_t deadEndSectors{};

    std::size_t cogInstances{};
    double ambientSoundSectorShare{};

    std::size_t playerStarts{};
    double floorAreaPerStart{};
    double medianStartSpacing{};
    std::size_t weaponPickups{};
    std::size_t distinctWeaponKinds{};
    double weaponsPer100Jku2{};
    double medianStartToWeaponDistance{};
};

[[nodiscard]] LevelHealthMetrics levelComputeHealthMetrics(const Level& level);

} // namespace sed::level
