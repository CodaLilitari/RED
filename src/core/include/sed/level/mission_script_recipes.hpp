#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "sed/assets/cog_compiler.hpp"
#include "sed/assets/cog_preflight.hpp"
#include "sed/assets/cog_runtime.hpp"
#include "sed/assets/string_table.hpp"
#include "sed/assets/tpl.hpp"
#include "sed/level.hpp"
#include "sed/level/gameplay_assistants.hpp"

namespace sed::level
{

inline constexpr std::uint32_t kGoalFlagVisible = 0x1u;
inline constexpr std::uint32_t kGoalFlagComplete = 0x2u;
inline constexpr std::uint32_t kGoalFlagSecret = 0x4u;

enum class MissionGoalTriggerKind : std::uint8_t
{
    ReachSector = 0,
    ActivateThing = 1,
    ActivateSurface = 2,
    KillActors = 3,
    PickupItem = 4,
};

struct MissionGoalSpec
{
    std::string text{};
    MissionGoalTriggerKind triggerKind{ MissionGoalTriggerKind::ReachSector };
    /** Sector index for ReachSector; Thing index for ActivateThing / PickupItem. */
    std::int32_t targetIndex{ -1 };
    /** SurfaceRef for ActivateSurface. */
    SurfaceRef targetSurface{};
    /** One or more actor Thing indices for KillActors. */
    std::vector<std::int32_t> actorTargets{};
    /** Bitmask of prior goal indices (0..15) that must be complete before this goal can complete. */
    std::uint32_t prerequisiteGoalMask{ 0u };
    /** Initial `SetGoalFlags` mask (`0x1` Visible, `0x4` Secret). */
    std::uint32_t initialFlags{ kGoalFlagVisible };
    /** Secret goals (`0x4`) are optional bonuses excluded from mandatory level-exit gating. */
    bool secret{ false };
};

struct MissionGoalsRequest
{
    /** `GOAL_<5-digit padded goalBase + i>` in `cogstrings.uni` (retail: 1000 * levelNumber). */
    std::int32_t goalBase{ 1000 };
    std::vector<MissionGoalSpec> goals{};
    std::optional<SurfaceRef> exitSurface{};
    bool endWhenMandatoryDone{ true };
    std::string scriptFileName{ "red_mission_goals.cog" };
    std::string accomplishSound{ "accomplish1.wav" };
};

struct MissionGoalsReceipt
{
    bool ok{ false };
    std::string errorCode{};
    std::string error{};

    std::int32_t cogIndex{ -1 };
    std::uint32_t mandatoryGoalMask{ 0u };
    std::vector<std::string> upsertedUniKeys{};
    std::string scriptFileName{};
    std::string scriptSource{};
    std::vector<assets::CogRuntimeBinding> runtimeBindings{};
    assets::CogCompileResult compileResult{};

    [[nodiscard]] explicit operator bool() const noexcept { return ok; }
};

/**
 * Authors up to 16 mission goals with prerequisite bitmasks (preventing out-of-order
 * early exit), secret goals (`0x4`), multi-kind triggers, and atomic `GOAL_xxxxx`
 * upsert into `cogStrings` (`cogstrings.uni`).
 */
[[nodiscard]] MissionGoalsReceipt authorMissionGoalsWithStrings(
    Level& level,
    assets::StringTableFile& cogStrings,
    const MissionGoalsRequest& request);

enum class PatrolRouteMode : std::uint8_t
{
    Loop = 0,
    PingPong = 1,
    OneShot = 2,
};

struct PatrolWaypointNode
{
    std::int32_t ghostThing{ -1 };
    double dwellSeconds{ 0.0 };
};

struct ActorPatrolRequest
{
    std::int32_t actorThing{ -1 };
    std::vector<PatrolWaypointNode> waypoints{};
    PatrolRouteMode mode{ PatrolRouteMode::Loop };
    double moveSpeed{ 1.5 };
    double arrivalRadius{ 0.25 };
    double resumeAfterCombatSeconds{ 4.0 };
    std::string scriptFileName{ "red_patrol.cog" };
};

struct PatrolScriptOutput
{
    std::string scriptFileName{};
    std::string scriptSource{};
    std::vector<assets::CogRuntimeBinding> runtimeBindings{};
    assets::CogCompileResult compileResult{};
};

/**
 * `PathFinder` AI actor patrol assistant: validates `_actor` Thing + `2..16` waypoint
 * Things, emits `red_patrol.cog` driving `AISetMoveSpeed`, `AISetMoveThing`, and
 * `AISetLookPos` in `Loop`, `PingPong`, or `OneShot` order with per-node dwell,
 * relinquishing on combat alert (`damaged`/`sighted`) and resuming at the nearest waypoint.
 */
[[nodiscard]] AssistantResult levelActorPatrolAssistant(
    Level& level,
    const assets::Templates* templates,
    const ActorPatrolRequest& request,
    PatrolScriptOutput* outScript = nullptr);

struct CutsceneShot
{
    std::int32_t cameraThing{ -1 };
    std::optional<std::int32_t> focusThing{};
    std::int32_t startFrame{ 0 };
    std::int32_t endFrame{ 0 };
    double duration{ 3.0 };
    std::optional<double> fov{};
};

struct ActorKeyCue
{
    double time{ 0.0 };
    std::int32_t actorThing{ -1 };
    std::string keyName{};
    std::int32_t priority{ 1 };
    std::int32_t flags{ 0 };
};

struct AudioCue
{
    double time{ 0.0 };
    std::string wavName{};
    std::optional<TVector> worldPos{};
    double volume{ 1.0 };
};

struct SurfaceCelCue
{
    double time{ 0.0 };
    SurfaceRef surface{};
    std::int32_t cel{ 1 };
    bool applyOnSkip{ true };
};

struct SubtitleCue
{
    double time{ 0.0 };
    std::int32_t uniId{ 1000 };
    std::string text{};
};

struct TimelineCutsceneRequest
{
    std::vector<CutsceneShot> shots{};
    std::vector<ActorKeyCue> keyCues{};
    std::vector<AudioCue> audioCues{};
    std::vector<SurfaceCelCue> surfaceCelCues{};
    std::vector<SubtitleCue> subtitleCues{};
    std::optional<std::int32_t> triggerSector{};
    std::optional<SurfaceRef> skipSwitchSurface{};
    bool playOnStartup{ false };
    bool playOnce{ true };
    std::string scriptFileName{ "red_timeline_cutscene.cog" };
};

struct TimelineCutsceneReceipt
{
    bool ok{ false };
    std::string errorCode{};
    std::string error{};

    std::int32_t cogIndex{ -1 };
    std::vector<std::string> upsertedUniKeys{};
    std::string scriptFileName{};
    std::string scriptSource{};
    std::vector<assets::CogRuntimeBinding> runtimeBindings{};
    assets::CogCompileResult compileResult{};

    [[nodiscard]] explicit operator bool() const noexcept { return ok; }
};

/**
 * `CutMaster2` multi-camera declarative cutscene compiler: sequences ordered `CutsceneShot`s
 * with timed `PlayKey`, `PlaySoundLocal`/`PlaySoundPos`, `SetWallCel`, and `jkPrintUNIString`
 * subtitle cues (atomically upserted into `cogStrings` when provided), plus an idempotent
 * skip handler that applies final world-state cel cues and restores player flags & camera.
 */
[[nodiscard]] TimelineCutsceneReceipt levelTimelineCutsceneAssistant(
    Level& level,
    assets::StringTableFile* cogStrings,
    const TimelineCutsceneRequest& request);

/** Formats a retail 5-digit zero-padded UNI key (`GOAL_01000` or `COG_01000`). */
[[nodiscard]] std::string formatPaddedUniKey(std::string_view prefix, std::int32_t id);

} // namespace sed::level
