#pragma once

#include "sed/assets/resource_locator.hpp"
#include "sed/level.hpp"
#include "sed/level/engine_profile.hpp"
#include "sed/level/level_health_metrics.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace sed::level
{

enum class CraftAuditMode : std::uint8_t
{
    Auto,
    SinglePlayer,
    Multiplayer,
};

enum class CraftFindingSeverity : std::uint8_t
{
    Error,
    Warning,
    Advisory,
};

struct CraftAuditFinding
{
    std::string code{};
    CraftFindingSeverity severity{ CraftFindingSeverity::Warning };
    std::string category{};
    std::string metric{};
    double value{};
    std::string target{};
    std::string message{};
    std::vector<SurfaceRef> surfaces{};
    std::vector<std::int32_t> sectors{};
    std::vector<std::int32_t> things{};
};

struct LightInterpolationTarget
{
    SurfaceRef surface{};
    double cornerMeanLight{};
    double centroidExpectedLight{};
    double interpolationLoss{};
    double surfaceArea{};
};

struct CraftAuditOptions
{
    CraftAuditMode mode{ CraftAuditMode::Auto };
    /** Optional mounted resources (GOBs / folders) for sky MAT mips, CMP×MAT double-tint, and episode.jk TYPE 2 checks. */
    const assets::ResourceLocator* resources{ nullptr };
    /** Optional explicit episode.jk type override if already parsed by caller (e.g. from sibling disk path). */
    std::optional<int> episodeType{};
    /** Maximum ranked light-interpolation-loss subdivision targets to return. */
    std::size_t maxLightTargets{ 10 };
    /** Optional target engine profile; unset defaults to the retail profile matching `level.kind`. */
    std::optional<EngineProfileId> engineProfile{};
};

struct CraftAuditReport
{
    int craftScore{ 100 };
    std::string grade{ "lumen" }; // "lumen" | "solid" | "amateur-1997"
    EngineProfileId effectiveEngineProfile{ EngineProfileId::RetailJk };
    bool multiplayer{ false };
    std::size_t errorCount{};
    std::size_t warningCount{};
    std::size_t advisoryCount{};

    LevelHealthMetrics health{};

    // Extended Lumen Cistern / Anti-1997 metrics:
    double maxLightInterpolationLoss{};
    double meanLightInterpolationLoss{};
    double minPlayableSectorAmbient{ 1.0 };
    std::size_t playableSectorsChecked{};
    std::size_t sectorsBelowAmbient025{};
    std::size_t sectorsBelowAmbient030{};
    std::size_t crossSector3doAmbientSeams{};
    std::size_t doubleTintSurfaces{};
    std::size_t visibleDefaultMatSurfaces{};
    double medianTexelsPerUnit{};
    std::size_t texelDensityOutliers{};
    double texelDensityOutlierShare{};
    std::size_t tJunctionCount{};
    bool tJunctionScanComplete{ false };
    std::size_t maxSurfaceCorners{};
    std::size_t surfacesNearCornerLimit{}; // 18..24
    std::size_t surfacesOverCornerLimit{}; // > 24
    std::size_t skyMatsChecked{};
    std::size_t skyMatsWithExtraMips{};
    std::size_t matsOverRetailMipLimit{};
    std::size_t steepRampSurfaces{};
    double steepestWalkableNormalZ{ 1.0 };
    std::size_t narrowStairTreads{};
    double minStairTreadDepth{};
    bool episodeTypeChecked{ false };
    int episodeType{ 0 };
    std::uint32_t spareMaterialSlots{};

    std::vector<CraftAuditFinding> findings{};
    std::vector<LightInterpolationTarget> lightSubdivisionTargets{};
};

/**
 * Quantitative "Anti-1997 Craft Critic" combining Red's 3,680-level Massassi
 * dataset benchmarks with all Lumen Cistern engine/craft traps.
 * Strictly read-only.
 */
[[nodiscard]] CraftAuditReport levelRunCraftAudit(
    const Level& level,
    const CraftAuditOptions& options = {});

} // namespace sed::level
