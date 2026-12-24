#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "sed/assets/episode.hpp"
#include "sed/assets/resource_locator.hpp"
#include "sed/assets/tpl.hpp"
#include "sed/geometry.hpp"
#include "sed/level.hpp"

namespace sed::level
{

// Exact Sith / OpenJKDF2-MotS-Fixes jkCoop engine constants (types_enums.h, jkCoop.h/.c, sithThing.c).
inline constexpr std::int32_t kSithSectorFallDeath = 0x40;
inline constexpr std::int32_t kSithActorBoss = 0x200;
inline constexpr std::int32_t kSithActorNoTarget = 0x100000;
inline constexpr std::int32_t kCoopGoalCompleteFlag = 0x2;

inline constexpr std::size_t kCoopMaxSharedStarts = 32;
inline constexpr double kCoopDefaultMoveSize = 0.05;
inline constexpr double kCoopRespawnFloorRayDepth = 0.20;
inline constexpr double kCoopMinWalkableLedgeClearance = 0.30;
inline constexpr double kCoopDefaultLethalFallDamage = 100.0;

inline constexpr std::int32_t kCoopQuestBinMin = 43; // SITHBIN_KEYIMPERIAL
inline constexpr std::int32_t kCoopQuestBinMax = 56; // SITHBIN_PRYBAR
inline constexpr std::int32_t kCoopGoalBinMin = 100; // SITHBIN_GOAL00
inline constexpr std::int32_t kCoopGoalBinMax = 149;
inline constexpr std::int32_t kCoopMotsWeaponBinMin = 120; // SITHBIN_MOTS_NONE
inline constexpr std::int32_t kCoopMotsWeaponBinMax = 140; // SITHBIN_MOTS_CARBO_GUN

// Exact 8-point 0.22u respawn probe ring from jkCoop_FindOffsetAroundSpot (jkCoop.c).
inline constexpr std::array<std::array<double, 2>, 8> kCoopRespawnRingOffsets{ {
    {  0.22,  0.00 },
    { -0.22,  0.00 },
    {  0.00,  0.22 },
    {  0.00, -0.22 },
    {  0.16,  0.16 },
    { -0.16,  0.16 },
    {  0.16, -0.16 },
    { -0.16, -0.16 },
} };

// Exact 3-ring radii and 8 headings from sithThing_FindCoopStartRingSpot (sithThing.c).
inline constexpr std::array<double, 3> kCoopStartRingRadii{ 0.14, 0.26, 0.38 };

enum class CoopIssueSeverity : std::uint8_t
{
    Info = 0,
    Warning = 1,
    Error = 2,
};

struct CoopIssue
{
    CoopIssueSeverity severity{ CoopIssueSeverity::Warning };
    std::string code{};
    std::string message{};
    std::int32_t sector{ -1 };
    std::int32_t thing{ -1 };
    std::int32_t cog{ -1 };
};

struct CoopAuditOptions
{
    const assets::Templates* templates{ nullptr };
    const assets::ResourceLocator* resources{ nullptr };
    std::optional<assets::EpisodeFile> episode{};
    /** Optional inline COG script text keyed by script filename (case-insensitive match). */
    std::map<std::string, std::string> cogSources{};
    /** Optional inline AI class alignment overrides keyed by AI filename or template name. */
    std::map<std::string, double> aiAlignments{};
    double minWalkableLedgeClearance{ kCoopMinWalkableLedgeClearance };
    double lethalFallDamageThreshold{ kCoopDefaultLethalFallDamage };
};

struct CoopThingFlagHygiene
{
    std::size_t totalThings{};
    std::size_t noEasyCount{};
    std::size_t noMediumCount{};
    std::size_t noHardCount{};
    std::size_t noMultiCount{};
    std::size_t disabledCount{};
    std::vector<std::int32_t> alwaysFilteredThings{};
    std::vector<std::int32_t> difficultyFilteredCriticalThings{};
    std::vector<std::int32_t> disabledPlayerStarts{};
};

struct CoopSharedStartSlot
{
    std::size_t slotIndex{};
    std::int32_t sourceThing{ -1 };
    std::int32_t sector{ -1 };
    TVector position{};
    bool placedOnRing{ false };
    bool relocatedDisabledStart{ false };
    bool collapsedToStart0{ false };
};

struct CoopSharedStartsReport
{
    std::int32_t start0Thing{ -1 };
    std::int32_t start0Sector{ -1 };
    TVector start0Position{};
    double start0MoveSize{ kCoopDefaultMoveSize };
    std::size_t authoredPlayerStarts{};
    std::size_t disabledDevStartsRelocated{};
    std::size_t placedRingSlots{};
    std::size_t collapsedSlots{};
    double start0MinWallClearance{};
    double start0WalkableLedgeClearance{};
    std::vector<CoopSharedStartSlot> slots{};
};

struct CoopRespawnProbeSite
{
    std::string kind{}; // "spawn", "boss", "checkpoint", "door", "elevator"
    std::int32_t thing{ -1 };
    std::int32_t sector{ -1 };
    std::int32_t frameIndex{ -1 };
    TVector position{};
    bool anchorInFallDeath{ false };
    bool underwater{ false };
    std::size_t safeRingOffsets{};
    std::size_t wallBlockedOffsets{};
    std::size_t occupancyBlockedOffsets{};
    std::size_t fallDeathBlockedOffsets{};
    std::size_t missingFloorOffsets{};
    double minWalkableLedgeClearance{};
    bool ledgeClearanceLow{ false };
    bool safe{ false };
};

struct CoopScaledHealthEntry
{
    std::int32_t thing{ -1 };
    std::string templateName{};
    bool isBoss{ false };
    double baseHealth{};
    double hp2Players{};
    double hp4Players{};
    double hp8Players{};
    double hp16Players{};
};

struct CoopGoalBinWrite
{
    std::int32_t cog{ -1 };
    std::string scriptName{};
    std::int32_t binIndex{ -1 };
    bool isGoalComplete{ false };
    bool isQuestBin{ false };
    bool motsWeaponCollision{ false };
};

struct CoopCheckpointReport
{
    std::vector<CoopScaledHealthEntry> bossActors{};
    std::vector<CoopScaledHealthEntry> hostileActors{};
    std::vector<std::int32_t> questPickupThings{};
    std::vector<CoopGoalBinWrite> binWrites{};
    std::size_t motsWeaponBinCollisions{};
};

struct CoopLethalPit
{
    std::int32_t sector{ -1 };
    double dropHeight{};
    double impactSpeed{};
    double fallDamage{};
    bool hasFallDeathFlag{ false };
    bool hasWalkOutExit{ false };
};

struct CoopFriendlyCombatHazard
{
    std::int32_t actorThing{ -1 };
    std::string templateName{};
    std::int32_t sector{ -1 };
    double alignment{};
    bool hasNoTargetFlag{ false };
    std::int32_t nearbyHostileThing{ -1 };
    double distanceToHostile{};
};

struct CoopSoftlockReport
{
    std::vector<std::int32_t> oneWayDoorCogs{};
    std::vector<std::int32_t> elevatorsMissingCallSwitch{};
    std::vector<CoopLethalPit> untaggedLethalPits{};
    std::vector<CoopFriendlyCombatHazard> friendlyCombatHazards{};
};

struct CoopAuditReport
{
    bool episodeChecked{ false };
    std::optional<std::int32_t> episodeType{};
    bool episodeTypeValid{ true };
    CoopThingFlagHygiene thingFlags{};
    CoopSharedStartsReport sharedStarts{};
    std::vector<CoopRespawnProbeSite> respawnProbes{};
    CoopCheckpointReport checkpoints{};
    CoopSoftlockReport softlocks{};
    std::vector<CoopIssue> issues{};
    std::size_t errorCount{};
    std::size_t warningCount{};
    std::size_t infoCount{};
    bool ready{ true };
};

struct CoopRepairOptions
{
    const assets::Templates* templates{ nullptr };
    const assets::ResourceLocator* resources{ nullptr };
    bool tagLethalPits{ true };
    bool widenStart0Clearance{ true };
    double minWalkableLedgeClearance{ kCoopMinWalkableLedgeClearance };
    double lethalFallDamageThreshold{ kCoopDefaultLethalFallDamage };
};

struct CoopRepairReport
{
    std::vector<std::int32_t> taggedFallDeathSectors{};
    bool start0Repositioned{ false };
    std::int32_t start0Thing{ -1 };
    std::int32_t start0Sector{ -1 };
    TVector oldStart0Position{};
    TVector newStart0Position{};
    double oldStart0Clearance{};
    double newStart0Clearance{};
    std::size_t totalChanges{};
    CoopAuditReport afterAudit{};
};

/** Exact `jkCoop_ComputeEnemyHealthScale` multiplier: +50%/extra player for bosses, +20% for normal hostiles. */
[[nodiscard]] double computeCoopEnemyHealthScale(int numPlayers, bool isBoss) noexcept;

/** Exact `jkCoop_IsSharedQuestBin` rule (bins 43..56, 70..71, 99, 100..149 excluding MotS 120..140). */
[[nodiscard]] bool isCoopSharedQuestBin(std::int32_t binIndex, bool isMots) noexcept;

/** Whether `binIndex` lies in MotS weapon-bin range 120..140 where goal-bin writes collide. */
[[nodiscard]] bool isCoopMotsGoalWeaponCollision(std::int32_t binIndex, bool isMots) noexcept;

/**
 * Audits a JKDF2 or MotS level against OpenJKDF2-MotS-Fixes Online SP Co-op rules
 * (`sithThing_AddSharedStarts`, `jkCoop_FindSafeRespawnSpot`, auto-checkpoints,
 * HP scaling, MotS goal-bin 120..140 collision, stranding softlocks, and `-1` friendly kills).
 * Read-only and deterministic.
 */
[[nodiscard]] CoopAuditReport auditCoopReadiness(const Level& level, const CoopAuditOptions& options = {});

/**
 * Applies safe, non-destructive co-op readiness repairs:
 * - tags verified deep lethal pits without walk-out exits with `SITH_SECTOR_FALLDEATH (0x40)`
 * - nudges a cramped Start 0 (`walkplayer`) inside its existing sector to maximize wall/ledge clearance.
 * Deterministic and reversible via normal Level snapshots/Undo.
 */
[[nodiscard]] CoopRepairReport repairCoopReadiness(Level& level, const CoopRepairOptions& options = {});

} // namespace sed::level
