#include "test_common.hpp"

#include "sed/assets/cog_compiler.hpp"
#include "sed/assets/cog_runtime.hpp"
#include "sed/assets/holocron_interop.hpp"
#include "sed/assets/jkl.hpp"
#include "sed/assets/runtime_cog_trace.hpp"
#include "sed/level/fall_damage.hpp"
#include "sed/level/build.hpp"
#include "sed/level/cleave.hpp"
#include "sed/level/game_launch.hpp"
#include "sed/level/gameplay_assistants.hpp"
#include "sed/level/level_health_metrics.hpp"

#include <cmath>
#include <sstream>
#include <string>
#include <vector>

namespace sed::tests
{

void runInteropMetricsCutsceneTests()
{
    // 1. Holocron JKL interop: HOLOCRON_LIGHTS, HOLOCRON_AMBIENT, HOLOCRON_COGS parse + promote + round-trip
    {
        Level level{};
        level.kind = ProjectType::JKDF2;
        level.header.version = 1;
        level.uvCoordinateSpace = UvCoordinateSpace::TexturePixels;
        (void)level::levelCreateSectorPrimitiveBox(level, level::SectorPrimitive::Cube, { 0, 0, 0 }, { 4, 4, 4 });
        for ( Surface& s : level.sectors[0].surfaces )
        {
            s.material.clear();
        }
        level.retainedJklUnknownSections.push_back(
            "SECTION: HOLOCRON_LIGHTS\n"
            "WORLD LIGHTS 2\n"
            "0: 1.0 2.0 3.0 0.85 12.0 1.0 0.5 0.25\n"
            "1: 3.0 2.0 1.0 0.50 8.0\n");
        level.retainedJklUnknownSections.push_back(
            "SECTION: HOLOCRON_AMBIENT\n"
            "AMBIENT 0.15\n");
        level.retainedJklUnknownSections.push_back(
            "SECTION: HOLOCRON_COGS\n"
            "0: custom_holo.cog\n");

        const assets::HolocronImportReport rep = assets::parseHolocronSectionsFromLevel(level, true);
        check(rep.lightsParsed == 2 && rep.lightsPromotedToEditor == 2 && rep.ambientPreserved && rep.cogsPreserved == 1,
            "interop-metrics-cutscene: parsed Holocron lights/ambient/cogs and promoted lights to editor");
        check(level.holocronLights.size() == 2 && level.lights.size() == 2
                && std::abs(level.lights[0].position.z - 3.0) < 1e-6
                && std::abs(level.lights[0].color.g - 0.5f) < 1e-5f,
            "interop-metrics-cutscene: promoted Holocron light coordinates and RGB preserved");

        // Clear retained raw unknown sections so JKL save uses typed formatHolocronSectionsForJkl
        level.retainedJklUnknownSections.clear();
        std::ostringstream jklOut{};
        assets::saveToJKL(level, jklOut);
        const std::string jklText = jklOut.str();
        check(jklText.find("SECTION: HOLOCRON_LIGHTS") != std::string::npos
                && jklText.find("SECTION: HOLOCRON_AMBIENT") != std::string::npos
                && jklText.find("SECTION: HOLOCRON_COGS") != std::string::npos,
            "interop-metrics-cutscene: typed Holocron sections serialized cleanly into JKL");
    }

    // 2. Runtime COG trace parser (OpenJKDF2/OpenMotS cogtrace/cogstatus, revision check, bounded truncation)
    {
        const std::string traceText =
            "engine OpenJKDF2-0.9.9\n"
            "revision abc123def\n"
            "cogstatus cog=0 script=00_door.cog state=sleeping pulse=0.5\n"
            "cogtrace t=1.25 cog=0 msg=activated sender=3:12 source=3:0 watch:status=1 watch:door_open=1\n"
            "cogtrace t=3.50 cog=0 msg=arrived sender=3:12 source=3:12 watch:status=2\n";

        const assets::RuntimeCogTraceDocument badRev =
            assets::parseRuntimeCogTrace(traceText, "wrong_sha");
        check(!badRev.ok, "interop-metrics-cutscene: mismatched runtime trace revision refused");

        const assets::RuntimeCogTraceDocument doc =
            assets::parseRuntimeCogTrace(traceText, "abc123def");
        check(doc.ok && doc.engineId == "OpenJKDF2-0.9.9" && doc.appliedRevision == "abc123def",
            "interop-metrics-cutscene: parsed engine header and verified revision");
        check(doc.breakpoints.size() == 2 && doc.breakpoints[0].message == "activated"
                && doc.breakpoints[0].senderType == 3 && doc.breakpoints[0].senderRef == 12
                && doc.breakpoints[0].watches.at("status") == "1",
            "interop-metrics-cutscene: parsed cogtrace breakpoints and watch expressions");
        check(doc.cogStatuses.size() == 1 && doc.cogStatuses[0].scriptName == "00_door.cog",
            "interop-metrics-cutscene: parsed cogstatus entry");

        const assets::RuntimeCogTraceDocument bounded =
            assets::parseRuntimeCogTrace(traceText, {}, 3);
        check(bounded.ok && bounded.truncated && bounded.breakpoints.empty(),
            "interop-metrics-cutscene: enforced bounded maxLines truncation");
    }

    // 3. Level Health Metrics: 4-room ring verifies loop detection, shadow share, light contrast, and MP spawn/weapon spacing
    {
        Level level{};
        // 4 rooms in a 2x2 loop: (0,0)-(4,4), (4,0)-(8,4), (4,4)-(8,8), (0,4)-(4,8)
        (void)level::levelCreateSectorPrimitiveBox(level, level::SectorPrimitive::Cube, { 0, 0, 0 }, { 4, 4, 4 });
        (void)level::levelCreateSectorPrimitiveBox(level, level::SectorPrimitive::Cube, { 4, 0, 0 }, { 8, 4, 4 });
        (void)level::levelCreateSectorPrimitiveBox(level, level::SectorPrimitive::Cube, { 4, 4, 0 }, { 8, 8, 4 });
        (void)level::levelCreateSectorPrimitiveBox(level, level::SectorPrimitive::Cube, { 0, 4, 1 }, { 4, 8, 5 });
        check(level::levelConnectSectors(level, 0, 1) && level::levelConnectSectors(level, 1, 2)
                && level::levelConnectSectors(level, 2, 3) && level::levelConnectSectors(level, 3, 0),
            "interop-metrics-cutscene: built 4-room loop");

        // Make sector 0 dark (shadow) and sector 2 bright (contrast)
        for ( Surface& surf : level.sectors[0].surfaces )
        {
            for ( TexVertex& tv : surf.texVertices ) tv.color = ColorF{ 0.1f, 0.1f, 0.1f, 1.0f };
        }
        for ( Surface& surf : level.sectors[2].surfaces )
        {
            for ( TexVertex& tv : surf.texVertices ) tv.color = ColorF{ 0.9f, 0.9f, 0.9f, 1.0f };
        }
        level.sectors[0].sound = "wind.wav";

        Thing& s0 = level.newThing();
        s0.templateName = "walkplayer"; s0.name = "walkplayer"; s0.sector = 0; s0.x = 2; s0.y = 2; s0.z = 1;
        Thing& s1 = level.newThing();
        s1.templateName = "walkplayer"; s1.name = "walkplayer"; s1.sector = 2; s1.x = 6; s1.y = 6; s1.z = 1;
        Thing& w0 = level.newThing();
        w0.templateName = "strifle"; w0.name = "strifle"; w0.sector = 1; w0.x = 6; w0.y = 2; w0.z = 1;

        const level::LevelHealthMetrics m = level::levelComputeHealthMetrics(level);
        check(m.sectors == 4 && m.sectorLoopCount == 1 && m.deadEndSectors == 0,
            "interop-metrics-cutscene: computed exact cycle rank (1 loop, 0 dead ends)");
        check(m.distinctFloorHeights == 2,
            "interop-metrics-cutscene: detected 2 distinct floor elevations (z=0 and z=1)");
        check(m.shadowSurfaceShare > 0.1 && m.lightContrastP90MinusP10 > 0.5,
            "interop-metrics-cutscene: computed lighting contrast and shadow surface share");
        check(m.playerStarts == 2 && m.weaponPickups == 1 && m.distinctWeaponKinds == 1
                && m.medianStartSpacing > 5.0 && m.medianStartToWeaponDistance > 3.5,
            "interop-metrics-cutscene: computed MP spawn spacing and start-to-weapon distance");
        check(std::abs(m.ambientSoundSectorShare - 0.25) < 1e-6,
            "interop-metrics-cutscene: computed ambient sound sector share");
    }

    // 4. Cutscene dialogue cues compile cleanly and restore camera & player control on BOTH full completion and skip!
    {
        level::CutsceneAssistantRequest req{};
        req.camera = 1;
        req.speed = 2.5;
        req.hold = 0.5;
        req.once = false;
        req.dialogueCues = {
            level::CutsceneDialogueCue{ 101, 1.0, false },
            level::CutsceneDialogueCue{ 102, 1.5, true },
        };
        const std::string script = level::buildCutsceneDialogueScriptText(req);
        check(script.find("flex speed=2.5\n") != std::string::npos && script.find("flex hold=0.5\n") != std::string::npos
                && script.find("int once=0\n") != std::string::npos,
            "interop-metrics-cutscene: the dialogue script carries the request's speed, hold and once");
        const assets::CogCompileResult compiled =
            assets::compileCog("red_cutscene_dialogue.cog", script, assets::CogPreflightTarget::jk);
        check(compiled.loads && compiled.count(assets::CogDiagnosticSeverity::error) == 0,
            "interop-metrics-cutscene: dialogue cutscene COG compiles cleanly for retail JK");

        // Run through CogRuntime: verify normal completion restores actorFlags & cameraFocus
        auto makeWorld = []()
        {
            assets::CogWorld w{};
            assets::CogWorldThing player{};
            player.name = "walkplayer";
            w.things.push_back(player);
            assets::CogWorldThing cam{};
            cam.name = "cam0";
            cam.frames = { { 0, 0, 0 }, { 5, 0, 0 } };
            w.things.push_back(cam);
            w.player = 0;
            return w;
        };

        // Path A: full timed playback
        {
            assets::CogRuntime vm(makeWorld(), assets::CogPreflightTarget::jk);
            std::string err{};
            const std::int32_t cid = vm.addCog(compiled, "red_cutscene_dialogue.cog", {
                { "trigger", assets::CogRuntimeValue::ofInt(-1) },
                { "camera", assets::CogRuntimeValue::ofInt(1) },
                { "lastframe", assets::CogRuntimeValue::ofInt(1) },
                { "onstartup", assets::CogRuntimeValue::ofInt(1) },
                { "once", assets::CogRuntimeValue::ofInt(1) },
            }, err);
            check(cid >= 0 && err.empty(), "interop-metrics-cutscene: added dialogue cutscene COG to CogRuntime");
            vm.startup();
            check(vm.world().cameraFocus == 1 && (vm.world().things[0].actorFlags & 0xa00000u) != 0u,
                "interop-metrics-cutscene: dialogue cutscene focused camera and held player on startup");
            // The cues take 2.5 s. The camera covers its 5 units at 2.5 a second in 2 s and holds 0.5 s.
            vm.advance(2.3);
            check(vm.world().cameraFocus == 1 && (vm.world().things[0].actorFlags & 0xa00000u) != 0u,
                "interop-metrics-cutscene: dialogue cutscene still holds the view while the last cue is up");
            vm.advance(0.5);
            check(vm.world().cameraFocus == 0 && (vm.world().things[0].actorFlags & 0xa00000u) == 0u,
                "interop-metrics-cutscene: dialogue cutscene restored player camera and control after final cue");
        }

        // Path B: early skip via user0 immediately restores camera & player control
        {
            assets::CogRuntime vm(makeWorld(), assets::CogPreflightTarget::jk);
            std::string err{};
            const std::int32_t cid = vm.addCog(compiled, "red_cutscene_dialogue.cog", {
                { "trigger", assets::CogRuntimeValue::ofInt(-1) },
                { "camera", assets::CogRuntimeValue::ofInt(1) },
                { "lastframe", assets::CogRuntimeValue::ofInt(1) },
                { "onstartup", assets::CogRuntimeValue::ofInt(1) },
                { "once", assets::CogRuntimeValue::ofInt(1) },
            }, err);
            check(cid >= 0 && err.empty(), "interop-metrics-cutscene: added dialogue cutscene COG for skip test");
            vm.startup();
            vm.advance(0.2);
            vm.sendMessage(cid, "user0", 0, 0, 0, 0);
            check(vm.world().cameraFocus == 1 && (vm.world().things[0].actorFlags & 0xa00000u) != 0u,
                "interop-metrics-cutscene: a cue marked not skippable holds through user0");
            vm.advance(1.0);
            vm.sendMessage(cid, "user0", 0, 0, 0, 0);
            check(vm.world().cameraFocus == 0 && (vm.world().things[0].actorFlags & 0xa00000u) == 0u,
                "interop-metrics-cutscene: skipping dialogue cutscene via user0 immediately restored camera and control");
            vm.advance(5.0);
            check(vm.world().cameraFocus == 0 && (vm.world().things[0].actorFlags & 0xa00000u) == 0u,
                "interop-metrics-cutscene: nothing of a skipped cutscene fires afterwards");
        }
    }

    // 4b. Fall damage by the engine's landing rule and free-fall step.
    {
        const level::FallParameters stock{};
        check(level::fallDamageAtSpeed(2.5) == 0.0 && level::fallDamageAtSpeed(2.6) == 0.0
                && std::abs(level::fallDamageAtSpeed(3.5) - 45.0) < 1e-9,
            "fall-damage: nothing up to 2.5, nothing for a point or less, (speed - 2.5)^2 * 45 above");
        // Air drag matters: without it a 1.6 drop lands at about 3.58 and costs over 50.
        const double withDrag = level::fallImpactSpeed(1.6, stock);
        level::FallParameters noDrag{};
        noDrag.airDrag = 0.0;
        check(withDrag > 3.0 && withDrag < 3.12 && level::fallImpactSpeed(1.6, noDrag) > 3.55,
            "fall-damage: the stock player's air drag slows a 1.6 drop to about 3.06");
        check(level::fallDamageAtSpeed(level::fallImpactSpeed(0.8, stock)) == 0.0
                && level::fallDamageAtSpeed(level::fallImpactSpeed(3.2, stock)) > 100.0,
            "fall-damage: a 0.8 drop is free and a 3.2 drop kills a player with 100 health");
        const auto first = level::fallHeightForDamage(1.0000001, stock);
        const auto lethal = level::fallHeightForDamage(100.0, stock);
        check(first && lethal && *first > 1.0 && *first < 1.3 && *lethal > 2.9 && *lethal < 3.2,
            "fall-damage: the first costly drop is a little over 1.1 and the lethal one a little over 3");
        check(first && level::fallDamageAtSpeed(level::fallImpactSpeed(*first, stock)) > 1.0
                && level::fallDamageAtSpeed(level::fallImpactSpeed(*first - 0.001, stock)) == 0.0,
            "fall-damage: the threshold is the lowest drop that costs anything");
        level::FallParameters moon{};
        moon.gravity = 1.0;
        check(!level::fallHeightForDamage(1.0000001, moon) && level::fallImpactSpeed(1000.0, moon) < 2.01,
            "fall-damage: at gravity 1 a falling player never passes 2 units a second and no drop hurts");
        check(level::fallImpactSpeed(-1.0, stock) == 0.0 && level::fallImpactSpeed(0.0, stock) == 0.0,
            "fall-damage: no fall, no speed");
    }

    // 5. Play-From-Here builds stripped copy with walkplayer moved to camera pose without mutating authored Level
    {
        Level authored{};
        (void)level::levelCreateSectorPrimitiveBox(authored, level::SectorPrimitive::Cube, { 0, 0, 0 }, { 4, 4, 4 });
        (void)level::levelCreateSectorPrimitiveBox(authored, level::SectorPrimitive::Cube, { 4, 0, 0 }, { 8, 4, 4 });
        Thing& start = authored.newThing();
        start.templateName = "walkplayer"; start.name = "walkplayer"; start.sector = 0; start.x = 1; start.y = 1; start.z = 1;
        Thing& guide = authored.newThing();
        guide.templateName = "ghost"; guide.name = "guide"; guide.sector = 0; guide.editorFlags = EF_DoNotExport;

        const level::PlayFromHereResult pfh =
            level::levelCreatePlayFromHereCopy(authored, TVector{ 6.0, 2.0, 1.5 }, 135.0, true);
        check(pfh.ok && pfh.spawnSector == 1 && pfh.spawnThingIndex == 0,
            "interop-metrics-cutscene: Play-From-Here located camera sector 1 and repositioned walkplayer");
        check(pfh.level.things.size() == 1
                && std::abs(pfh.level.things[0].x - 6.0) < 1e-6
                && std::abs(pfh.level.things[0].yaw - 135.0) < 1e-6,
            "interop-metrics-cutscene: Play-From-Here stripped EF_DoNotExport guide and set yaw");
        check(authored.things.size() == 2 && authored.things[0].sector == 0 && std::abs(authored.things[0].x - 1.0) < 1e-6,
            "interop-metrics-cutscene: authored Level untouched by Play-From-Here");

        Level blockedSpawn = authored;
        blockedSpawn.sectors[0].editorFlags = EF_DoNotExport;
        const auto blocked = level::levelCreatePlayFromHereCopy(blockedSpawn, { 6, 2, 1.5 }, 135.0, true);
        check(!blocked.ok && blocked.error.find("guide sector") != std::string::npos,
            "interop-metrics-cutscene: Play-From-Here reports a retained spawn in a guide sector");

        // A start with a template of the level's own (type=player) is the one moved, not joined by a second.
        Level custom = authored;
        custom.things[0].templateName = "mpstart";
        custom.things[0].name = "start1";
        ThingTemplate startTemplate{};
        startTemplate.name = "mpstart";
        TplValue typeValue{};
        typeValue.name = "type";
        typeValue.type = ValueType::str;
        typeValue.stringValue = "player";
        startTemplate.values.push_back(typeValue);
        custom.templates.push_back(startTemplate);
        const level::PlayFromHereResult customStart =
            level::levelCreatePlayFromHereCopy(custom, TVector{ 6.0, 2.0, 1.5 }, 0.0, true);
        check(customStart.ok && customStart.level.things.size() == 1 && customStart.level.things[0].templateName == "mpstart"
                && std::abs(customStart.level.things[0].x - 6.0) < 1e-6,
            "interop-metrics-cutscene: Play-From-Here moves a start whose template is the level's own");
    }
}

} // namespace sed::tests
