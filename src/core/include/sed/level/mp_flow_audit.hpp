#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "sed/assets/episode.hpp"
#include "sed/assets/tpl.hpp"
#include "sed/geometry.hpp"
#include "sed/level.hpp"

namespace sed::level
{

inline constexpr std::size_t kJkWebMaxPlayers = 32;
inline constexpr std::size_t kJkWebRecommendedMinSpawns = 8;
inline constexpr std::int32_t kJkWebHostTypesJkMask = 2 | 4 | 8;
inline constexpr std::int32_t kJkWebHostTypesMotsMask = 2 | 4 | 8 | 0x10;

enum class MpPickupCategory : std::uint8_t
{
    Weapon = 0,
    Health = 1,
    Shield = 2,
    Ammo = 3,
    Powerup = 4,
};

enum class MpIssueSeverity : std::uint8_t
{
    Info = 0,
    Warning = 1,
    Error = 2,
};

struct MpFlowIssue
{
    MpIssueSeverity severity{ MpIssueSeverity::Warning };
    std::string code{};
    std::string message{};
    std::int32_t sector{ -1 };
    std::int32_t thing{ -1 };
    std::int32_t otherThing{ -1 };
};

struct MpFlowAuditOptions
{
    const assets::Templates* templates{ nullptr };
    std::optional<assets::EpisodeFile> episode{};
    std::optional<assets::CogStringsFile> cogStrings{};
    double eyeHeight{ 0.157 };
    double minSpawnSeparation{ 0.50 };
    std::size_t minRecommendedSpawns{ kJkWebRecommendedMinSpawns };
    double maxPickupParityRatio{ 2.5 };
    std::size_t maxPickupHopSpread{ 4 };
    std::size_t maxCtfHopAsymmetry{ 2 };
};

struct MpSpawnInfo
{
    std::size_t spawnIndex{};
    std::int32_t thingIndex{ -1 };
    std::int32_t sector{ -1 };
    std::string templateName{};
    TVector position{};
    double yaw{};
    int team{ 0 }; // 0 = neutral/DM, 1 = red/gold, 2 = blue
    std::size_t passableSectorDegree{};
    bool deadEndSector{ false };
    bool isolated{ false };
    std::size_t directLosCount{};
};

struct MpSpawnLosCell
{
    std::size_t fromSpawn{};
    std::size_t toSpawn{};
    bool clearLos{ false };
    double distance{};
    std::optional<SurfaceRef> blockingSurface{};
};

struct MpSpawnSightline
{
    std::size_t firstSpawn{};
    std::size_t secondSpawn{};
    std::int32_t firstThing{ -1 };
    std::int32_t secondThing{ -1 };
    double distance{};
};

struct MpPickupInfo
{
    std::int32_t thingIndex{ -1 };
    std::int32_t sector{ -1 };
    std::string templateName{};
    MpPickupCategory category{ MpPickupCategory::Powerup };
    TVector position{};
    bool reachableFromAnySpawn{ false };
    std::size_t nearestSpawnHops{};
    double nearestSpawnDistance{};
};

struct MpSpawnCategoryAccess
{
    std::size_t spawnIndex{};
    std::optional<std::size_t> minHops{};
    std::optional<double> minDistance{};
};

struct MpPickupParitySummary
{
    MpPickupCategory category{ MpPickupCategory::Weapon };
    std::size_t totalCount{};
    std::size_t reachableCount{};
    std::optional<std::size_t> minSpawnHops{};
    std::optional<std::size_t> maxSpawnHops{};
    std::optional<double> minSpawnDistance{};
    std::optional<double> maxSpawnDistance{};
    double distanceParityRatio{ 1.0 };
    bool imbalanced{ false };
    std::vector<MpSpawnCategoryAccess> perSpawn{};
};

struct MpCtfSymmetryReport
{
    bool detected{ false };
    std::vector<std::int32_t> redFlagThings{};
    std::vector<std::int32_t> blueFlagThings{};
    std::size_t redSpawnCount{};
    std::size_t blueSpawnCount{};
    std::optional<std::size_t> redToBlueFlagMinHops{};
    std::optional<std::size_t> blueToRedFlagMinHops{};
    std::optional<double> redToBlueFlagMinDistance{};
    std::optional<double> blueToRedFlagMinDistance{};
    std::optional<std::size_t> redHomeDefenseHops{};
    std::optional<std::size_t> blueHomeDefenseHops{};
    std::size_t hopAsymmetry{};
    double distanceRatio{ 1.0 };
    bool asymmetric{ false };
};

struct MpEpisodeHostCheck
{
    bool episodeChecked{ false };
    std::optional<std::int32_t> episodeType{};
    bool hostTypeValid{ true };
    bool cogStringsChecked{ false };
    std::size_t missingLevelNameEntries{};
    std::vector<std::string> missingLevelNames{};
};

struct MpFlowAuditReport
{
    std::size_t distinctSpawnCount{};
    bool ringClusteringRisk{ false };
    double minPairwiseSeparation{};
    std::vector<MpSpawnInfo> spawns{};
    /** Row-major N x N spawn-to-spawn LOS matrix (`losMatrix[i * N + j]`). */
    std::vector<MpSpawnLosCell> losMatrix{};
    /** Row-major N x N shortest passable portal-hop counts (`-1` when unreachable). */
    std::vector<std::int32_t> portalHopMatrix{};
    /** Direct spawn-kill sightlines sorted by ascending distance, then `(firstSpawn, secondSpawn)`. */
    std::vector<MpSpawnSightline> spawnKillSightlines{};
    std::size_t connectedComponentCount{};
    std::vector<std::size_t> isolatedSpawns{};
    std::vector<std::size_t> deadEndSpawns{};
    std::vector<MpPickupInfo> pickups{};
    std::vector<std::int32_t> unreachablePickups{};
    std::vector<MpPickupParitySummary> pickupParity{};
    MpCtfSymmetryReport ctf{};
    MpEpisodeHostCheck episodeCheck{};
    std::vector<MpFlowIssue> issues{};
    std::size_t errorCount{};
    std::size_t warningCount{};
    std::size_t infoCount{};
    bool ready{ true };
};

/**
 * Audits a JKDF2 or MotS multiplayer map for 16–32 player JKWeb/OpenJKDF2 lobbies:
 * distinct `walkplayer` count & separation, exact N x N spawn-to-spawn raycast LOS
 * matrix, portal-hop connectivity, pickup reachability & spatial parity, optional
 * CTF flag-route symmetry, and `episode.jk HOST_TYPES` + `misc/cogstrings.uni`.
 * Read-only and deterministic.
 */
[[nodiscard]] MpFlowAuditReport auditMpFlow(const Level& level, const MpFlowAuditOptions& options = {});

} // namespace sed::level
