#include "sed/level/mission_script_recipes.hpp"

#include "sed/assets/cog_runtime.hpp"
#include "sed/assets/string_table.hpp"
#include "sed/assets/tpl.hpp"
#include "sed/level.hpp"
#include "sed/level/build.hpp"
#include "sed/level/thing.hpp"

#include <cmath>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace
{

int g_failures = 0;

void check(const bool condition, const std::string& message)
{
    if ( !condition )
    {
        ++g_failures;
        std::cerr << "FAIL: " << message << '\n';
    }
}

std::int32_t symInt(const sed::assets::CogRuntime& rt, const std::int32_t cogId, const std::string& name)
{
    const auto v = rt.symbolValue(cogId, name);
    if ( !v.has_value() )
    {
        return -999999;
    }
    return v->type == sed::assets::CogRuntimeValue::Type::Flex
        ? static_cast<std::int32_t>(std::lround(v->f))
        : v->i;
}

sed::Level makeTwoSectorMissionLevel()
{
    sed::Level level{};
    level.kind = sed::ProjectType::JKDF2;
    level.uvCoordinateSpace = sed::UvCoordinateSpace::TexturePixels;
    level.materials = { "dflt.mat", "floor.mat", "door.mat" };
    const sed::Sector cube = sed::level::makeSectorPrimitiveShape(level.kind, sed::level::SectorPrimitive::Cube);
    (void)sed::level::levelCreateSectorFromShapeBox(level, cube, sed::TVector{ -4.0, -4.0, 0.0 }, sed::TVector{ 4.0, 4.0, 3.0 });
    (void)sed::level::levelCreateSectorFromShapeBox(level, cube, sed::TVector{ 4.0, -4.0, 0.0 }, sed::TVector{ 12.0, 4.0, 3.0 });

    // Thing 0: walkplayer
    {
        sed::Thing player{};
        player.sector = 0;
        player.templateName = "walkplayer";
        player.name = "walkplayer";
        player.x = 0.0;
        player.y = 0.0;
        player.z = 0.5;
        level.things.push_back(std::move(player));
    }
    return level;
}

void testMissionGoalsPrerequisitesSecretAndUniRoundTrip()
{
    sed::Level level = makeTwoSectorMissionLevel();

    // Thing 1: console switch, Thing 2 & 3: stormtrooper guards, Thing 4: secret holocron pickup
    auto addThing = [&](const char* tpl, const int sec, const double x, const double y) -> std::int32_t {
        sed::Thing th{};
        th.sector = sec;
        th.templateName = tpl;
        th.name = tpl;
        th.x = x;
        th.y = y;
        th.z = 0.5;
        const auto idx = static_cast<std::int32_t>(level.things.size());
        level.things.push_back(std::move(th));
        return idx;
    };
    const std::int32_t consoleThing = addThing("console", 0, 2.0, 0.0);
    const std::int32_t guardA = addThing("stormtrooper", 1, 6.0, -1.0);
    const std::int32_t guardB = addThing("stormtrooper", 1, 6.0, 1.0);
    const std::int32_t holocron = addThing("holocron", 1, 10.0, 0.0);

    // Pre-populate cogstrings.uni with an existing entry from another level to verify order preservation
    sed::assets::StringTableFile uni{};
    uni.capacity = 2u;
    uni.entries = {
        { "GOAL_02000", 0, "Level 2 Objective" },
        { "GOAL_01000", 0, "Old Placeholder" },
    };

    // Cyclic prerequisite rejection check
    {
        sed::level::MissionGoalsRequest cyclic{};
        cyclic.goalBase = 1000;
        cyclic.goals = {
            { .text = "A", .triggerKind = sed::level::MissionGoalTriggerKind::ReachSector, .targetIndex = 0, .prerequisiteGoalMask = 0x2u },
            { .text = "B", .triggerKind = sed::level::MissionGoalTriggerKind::ReachSector, .targetIndex = 1, .prerequisiteGoalMask = 0x1u },
        };
        const auto bad = sed::level::authorMissionGoalsWithStrings(level, uni, cyclic);
        check(!bad.ok && bad.errorCode == "prerequisiteCycle",
            "goals: rejects cyclic prerequisiteGoalMask without mutating level or UNI");
    }

    sed::level::MissionGoalsRequest req{};
    req.goalBase = 1000;
    req.exitSurface = sed::SurfaceRef{ 1, 0 }; // global surface index 6
    req.goals = {
        // Goal 0: Activate security console
        {
            .text = "Slice the main security console",
            .triggerKind = sed::level::MissionGoalTriggerKind::ActivateThing,
            .targetIndex = consoleThing,
            .prerequisiteGoalMask = 0u,
            .initialFlags = sed::level::kGoalFlagVisible,
            .secret = false,
        },
        // Goal 1: Eliminate BOTH hangar guards, gated on Goal 0 (`0x1`)!
        {
            .text = "Defeat the hangar garrison",
            .triggerKind = sed::level::MissionGoalTriggerKind::KillActors,
            .actorTargets = { guardA, guardB },
            .prerequisiteGoalMask = 0x1u,
            .initialFlags = sed::level::kGoalFlagVisible,
            .secret = false,
        },
        // Goal 2: Secret holocron bonus (`0x4`), excluded from mandatory exit mask!
        {
            .text = "Recover the hidden Jedi Holocron",
            .triggerKind = sed::level::MissionGoalTriggerKind::PickupItem,
            .targetIndex = holocron,
            .prerequisiteGoalMask = 0u,
            .initialFlags = sed::level::kGoalFlagSecret,
            .secret = true,
        },
    };

    const auto receipt = sed::level::authorMissionGoalsWithStrings(level, uni, req);
    check(receipt.ok && receipt.cogIndex == 0, "goals: authorMissionGoalsWithStrings succeeds");
    check(receipt.mandatoryGoalMask == 0x3u, "goals: secret goal (bit 2) excluded from mandatoryGoalMask (0x3)");
    check(receipt.compileResult.loads && receipt.compileResult.diagnostics.empty(),
        "goals: generated red_mission_goals.cog compiles with 0 errors and 0 warnings");

    // Verify cogstrings.uni atomic upsert & classic profile round-trip
    check(uni.entries.size() == 4u
        && uni.entries[0].key == "GOAL_02000"
        && uni.entries[1].key == "GOAL_01000"
        && uni.entries[1].value == "Slice the main security console"
        && uni.entries[2].key == "GOAL_01001"
        && uni.entries[3].key == "GOAL_01002",
        "goals: preserves existing UNI row order while updating GOAL_01000 and appending GOAL_01001..01002");

    const std::string serializedUni = sed::assets::saveToStringTableUniText(uni, sed::assets::UniProfile::classic);
    std::istringstream uniIn(serializedUni);
    const auto reloadedUni = sed::assets::loadFromStringTableUni(uniIn, sed::assets::UniProfile::classic, "cogstrings.uni");
    check(reloadedUni.entries.size() == 4u && reloadedUni.entries[3].value == "Recover the hidden Jedi Holocron",
        "goals: cogstrings.uni classic serialization round-trips cleanly");

    // Execute inside CogRuntime!
    sed::assets::CogWorld cw = sed::assets::cogWorldFromLevel(level);
    cw.things[static_cast<std::size_t>(guardA)].health = 50.0;
    cw.things[static_cast<std::size_t>(guardB)].health = 50.0;
    sed::assets::CogRuntime runtime(std::move(cw), sed::assets::CogPreflightTarget::jk);
    std::string err{};
    const auto cogId = runtime.addCog(receipt.compileResult, receipt.scriptFileName, receipt.runtimeBindings, err);
    check(cogId == 0 && err.empty(), "goals-runtime: registered red_mission_goals.cog cleanly");

    runtime.startup();
    check(runtime.world().inventory.at(99) == 1000.0, "goals-runtime: sets inventory bin 99 to goalBase 1000");
    check(runtime.world().goals.at(0) == 1 && runtime.world().goals.at(1) == 1 && runtime.world().goals.at(2) == 4,
        "goals-runtime: initializes goals 0 & 1 Visible (1) and goal 2 Secret (4)");

    // 1. Out-of-order trigger: kill BOTH guards BEFORE Goal 0 is complete -> Goal 1 MUST NOT complete!
    runtime.sendLinked("killed", 3, guardA, 3, 0);
    runtime.sendLinked("killed", 3, guardB, 3, 0);
    check((runtime.world().goals.at(1) & 2) == 0 && !runtime.world().levelEnded,
        "goals-runtime: refuses out-of-order Goal 1 completion while prerequisite Goal 0 is incomplete");

    // 2. Crossing exit surface early -> refuses level exit!
    runtime.sendLinked("crossed", 6, 6, 3, 0);
    check(!runtime.world().levelEnded, "goals-runtime: blocks early level exit before mandatory goals complete");

    // 3. Complete Goal 0 (activate console), then trigger Goal 1 -> both mandatory goals complete!
    runtime.sendLinked("activated", 3, consoleThing, 3, 0);
    check((runtime.world().goals.at(0) & 2) != 0, "goals-runtime: Goal 0 completes on console activation");
    runtime.sendLinked("killed", 3, guardB, 3, 0);
    check((runtime.world().goals.at(1) & 2) != 0, "goals-runtime: Goal 1 completes once prerequisite Goal 0 is done");

    // 4. Cross exit WITHOUT completing Secret Goal 2 -> level ends cleanly!
    runtime.sendLinked("crossed", 6, 6, 3, 0);
    check(runtime.world().levelEnded && runtime.world().levelEndValue == 1,
        "goals-runtime: crossing exit succeeds once mandatory goals complete without requiring secret goal");

    // 5. Touching secret holocron reveals + completes Secret Goal 2 (`1 | 2 | 4 = 7`)!
    runtime.sendLinked("taken", 3, holocron, 3, 0);
    check((runtime.world().goals.at(2) & 3) == 3, "goals-runtime: secret goal reveals and completes on pickup");
}

void testActorPatrolPingPongAndCombatResume()
{
    sed::Level level = makeTwoSectorMissionLevel();
    sed::assets::Templates catalog{};
    {
        sed::ThingTemplate actorTpl{};
        actorTpl.name = "stormtrooper";
        actorTpl.values = { sed::deserializeTplValue("type", "actor") };
        catalog.addOrUpdate(actorTpl, true);

        sed::ThingTemplate decorTpl{};
        decorTpl.name = "crate";
        decorTpl.values = { sed::deserializeTplValue("type", "cog") };
        catalog.addOrUpdate(decorTpl, true);
    }

    auto addPt = [&](const char* tpl, const double x, const double y) -> std::int32_t {
        sed::Thing th{};
        th.sector = 0;
        th.templateName = tpl;
        th.name = tpl;
        th.x = x;
        th.y = y;
        th.z = 0.5;
        const auto idx = static_cast<std::int32_t>(level.things.size());
        level.things.push_back(std::move(th));
        return idx;
    };
    const std::int32_t crateIdx = addPt("crate", -3.0, -3.0);
    const std::int32_t guardIdx = addPt("stormtrooper", 0.0, 0.0);
    const std::int32_t wp0 = addPt("ghost", 0.0, 0.0);
    const std::int32_t wp1 = addPt("ghost", 2.0, 0.0);
    const std::int32_t wp2 = addPt("ghost", 3.5, 2.0);

    // Non-actor refusal check
    {
        sed::level::ActorPatrolRequest badReq{};
        badReq.actorThing = crateIdx;
        badReq.waypoints = { { wp0, 0.0 }, { wp1, 0.0 } };
        const auto badRes = sed::level::levelActorPatrolAssistant(level, &catalog, badReq);
        check(!badRes.ok() && badRes.failure->code == "assistantNotActor",
            "patrol: refuses non-actor decor Thing");
    }

    sed::level::ActorPatrolRequest req{};
    req.actorThing = guardIdx;
    req.mode = sed::level::PatrolRouteMode::PingPong;
    req.moveSpeed = 1.6;
    req.arrivalRadius = 0.3;
    req.resumeAfterCombatSeconds = 1.0;
    req.waypoints = {
        { wp0, 0.0 },
        { wp1, 0.2 }, // 0.2s dwell at middle waypoint!
        { wp2, 0.0 },
    };

    sed::level::PatrolScriptOutput scriptOut{};
    const auto res = sed::level::levelActorPatrolAssistant(level, &catalog, req, &scriptOut);
    check(res.ok() && res.cog == 0, "patrol: levelActorPatrolAssistant succeeds");
    check(scriptOut.compileResult.loads && scriptOut.compileResult.diagnostics.empty(),
        "patrol: generated red_patrol.cog compiles with 0 errors and 0 warnings");

    sed::assets::CogWorld cw = sed::assets::cogWorldFromLevel(level);
    cw.things[static_cast<std::size_t>(guardIdx)].health = 100.0;
    sed::assets::CogRuntime runtime(std::move(cw), sed::assets::CogPreflightTarget::jk);
    std::string err{};
    const auto cogId = runtime.addCog(scriptOut.compileResult, scriptOut.scriptFileName, scriptOut.runtimeBindings, err);
    check(cogId == 0 && err.empty(), "patrol-runtime: registered red_patrol.cog cleanly");

    runtime.startup();
    // Guard starts at wp0 (0, 0): first pulse detects arrival at wp0 -> advances to wp1!
    runtime.advance(0.15, 0.05);
    check(symInt(runtime, cogId, "cur_wp") == 1, "patrol-runtime: advances from wp0 to wp1");

    // Simulate AI walking guard to wp1 (2.0, 0.0): enters 0.2s dwell, then advances to wp2!
    const auto teleHelper = sed::assets::compileCog(
        "tele_helper.cog",
        "symbols\nmessage user0\nint dummy=0 local\nend\ncode\nuser0:\n"
        "   dummy = SetThingPos(GetParam(0), VectorSet(GetParam(1), GetParam(2), 0.5));\n"
        "   return;\nend\n",
        sed::assets::CogPreflightTarget::jk);
    const auto helperId = runtime.addCog(teleHelper, "tele_helper.cog", {}, err);
    check(helperId == 1 && err.empty(), "patrol-runtime: helper mover loaded");

    // Move guard to wp1 (2.0, 0.0) -> enters 0.2s dwell (`dwelling == 1`), then advances to wp2 (`cur_wp == 2`)!
    (void)runtime.sendMessage(helperId, "user0", 0, -1, 0, -1, { static_cast<float>(guardIdx), 2.0f, 0.0f, 0.0f });
    runtime.advance(0.12, 0.02);
    check(symInt(runtime, cogId, "dwelling") == 1 && symInt(runtime, cogId, "cur_wp") == 1,
        "patrol-runtime: dwells at wp1 before advancing");
    runtime.advance(0.25, 0.02);
    check(symInt(runtime, cogId, "cur_wp") == 2, "patrol-runtime: advances to wp2 after dwell");

    // Move guard to wp2 (3.5, 2.0) -> PingPong bounces back to wp1 (`dir_step == -1`, `cur_wp == 1`)!
    (void)runtime.sendMessage(helperId, "user0", 0, -1, 0, -1, { static_cast<float>(guardIdx), 3.5f, 2.0f, 0.0f });
    runtime.advance(0.15, 0.05);
    check(symInt(runtime, cogId, "cur_wp") == 1 && symInt(runtime, cogId, "dir_step") == -1,
        "patrol-runtime: PingPong reverses direction at wp2 back toward wp1");

    // Combat alert test: damage guard while standing near wp2 at (3.0, 1.5) (dist 0.71 > arrive_rad 0.3, closer to wp2 than wp1!)
    (void)runtime.sendMessage(helperId, "user0", 0, -1, 0, -1, { static_cast<float>(guardIdx), 3.0f, 1.5f, 0.0f });
    runtime.damageThing(guardIdx, 10.0f, 1, 0);
    check(symInt(runtime, cogId, "alerted") == 1, "patrol-runtime: relinquishes patrol on combat damage");
    runtime.advance(1.1, 0.05);
    check(symInt(runtime, cogId, "alerted") == 0 && symInt(runtime, cogId, "cur_wp") == 2,
        "patrol-runtime: resumes patrol at nearest waypoint (wp2) after combat cooldown");
}

void testTimelineCutsceneMultiShotAndSkipRestore()
{
    sed::Level level = makeTwoSectorMissionLevel();

    auto addCam = [&](const double x, const double y, const bool withPath) -> std::int32_t {
        sed::Thing cam{};
        cam.sector = 0;
        cam.templateName = "ghost";
        cam.name = "camera";
        cam.x = x;
        cam.y = y;
        cam.z = 1.5;
        if ( withPath )
        {
            cam.values.push_back(sed::deserializeTplValue("frame", "(0.0/0.0/1.5:0.0/0.0/0.0)"));
            cam.values.push_back(sed::deserializeTplValue("frame", "(3.0/0.0/1.5:0.0/90.0/0.0)"));
        }
        const auto idx = static_cast<std::int32_t>(level.things.size());
        level.things.push_back(std::move(cam));
        return idx;
    };
    const std::int32_t cam0 = addCam(-2.0, 0.0, false);
    const std::int32_t cam1 = addCam(0.0, 0.0, true);
    const std::int32_t cam2 = addCam(2.0, 2.0, false);
    const std::int32_t villain = addCam(1.0, 1.0, false);

    sed::assets::StringTableFile uni{};
    sed::level::TimelineCutsceneRequest req{};
    req.triggerSector = 0;
    req.skipSwitchSurface = sed::SurfaceRef{ 0, 1 }; // global surface 1
    req.shots = {
        { .cameraThing = cam0, .focusThing = villain, .startFrame = 0, .endFrame = 0, .duration = 1.0 },
        { .cameraThing = cam1, .focusThing = std::nullopt, .startFrame = 0, .endFrame = 1, .duration = 2.0, .fov = 75.0 },
        { .cameraThing = cam2, .focusThing = villain, .startFrame = 0, .endFrame = 0, .duration = 2.0 },
    };
    req.keyCues = {
        { .time = 0.2, .actorThing = villain, .keyName = "ky_taunt.key", .priority = 1, .flags = 0 },
    };
    req.audioCues = {
        { .time = 0.3, .wavName = "saberon.wav", .worldPos = sed::TVector{ 1.0, 1.0, 1.0 }, .volume = 1.0 },
    };
    req.surfaceCelCues = {
        { .time = 0.5, .surface = { 0, 2 }, .cel = 1, .applyOnSkip = true },
        { .time = 4.5, .surface = { 0, 2 }, .cel = 2, .applyOnSkip = true },
    };
    req.subtitleCues = {
        { .time = 0.4, .uniId = 1500, .text = "You cannot escape Destiny." },
    };

    const auto receipt = sed::level::levelTimelineCutsceneAssistant(level, &uni, req);
    check(receipt.ok && receipt.cogIndex == 0, "cutscene: levelTimelineCutsceneAssistant succeeds");
    check(receipt.compileResult.loads && receipt.compileResult.diagnostics.empty(),
        "cutscene: generated red_timeline_cutscene.cog compiles with 0 errors and 0 warnings");
    check(uni.entries.size() == 1u && uni.entries[0].key == "COG_01500",
        "cutscene: upserted subtitle COG_01500 into cogstrings.uni");

    sed::assets::CogRuntime runtime(sed::assets::cogWorldFromLevel(level), sed::assets::CogPreflightTarget::jk);
    std::string err{};
    const auto cogId = runtime.addCog(receipt.compileResult, receipt.scriptFileName, receipt.runtimeBindings, err);
    check(cogId == 0 && err.empty(), "cutscene-runtime: registered red_timeline_cutscene.cog cleanly");

    runtime.startup();
    // Player (Thing 0) enters trigger sector 0 -> Shot 0 begins, player frozen (`0xa00000` == 10485760)!
    runtime.sendLinked("entered", 5, 0, 3, 0);
    check(runtime.world().things[0].actorFlags == 0xa00000u && runtime.world().cameraFocus == villain,
        "cutscene-runtime: freezes player (0xa00000) and focuses villain in Shot 0");

    // Advance 1.5s -> now mid-Shot 1 (cam1 moving toward frame 1), early cue set surface 2 cel to 1!
    runtime.advance(1.5, 0.05);
    check(symInt(runtime, cogId, "cur_shot") == 1
        && runtime.world().cameraFocus == cam1
        && runtime.world().surfaces[2].cel == 1,
        "cutscene-runtime: transitions to Shot 1 dolly camera and applies t=0.5s surface cel=1");

    // Skip mid-Shot 1 via skipSwitchSurface (global surface 1) -> applies t=4.5s final cel=2 and restores player!
    runtime.sendLinked("activated", 6, 1, 3, 0);
    check(symInt(runtime, cogId, "playing") == 0, "cutscene-runtime: skip stops playback");
    check(runtime.world().surfaces[2].cel == 2,
        "cutscene-runtime: skip applies final world-state SurfaceCelCue (cel=2)");
    check(runtime.world().things[0].actorFlags == 0u && runtime.world().cameraFocus == 0,
        "cutscene-runtime: skip restores player actorFlags and camera focus");
}

} // namespace

int main()
{
    testMissionGoalsPrerequisitesSecretAndUniRoundTrip();
    testActorPatrolPingPongAndCombatResume();
    testTimelineCutsceneMultiShotAndSkipRestore();
    if ( g_failures == 0 )
    {
        std::cout << "All mission_script_recipes tests passed.\n";
        return 0;
    }
    return 1;
}
