#include "sed/assets/gltf_level_export.hpp"
#include "sed/assets/par_authoring.hpp"
#include "sed/level/spatial_audio_tools.hpp"
#include "sed/level/structural_diff.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <numbers>
#include <sstream>
#include <string>
#include <vector>

#include "sed/assets/3do.hpp"
#include "sed/assets/cog_compiler.hpp"
#include "sed/assets/cog_runtime.hpp"
#include "sed/assets/mat_write.hpp"
#include "sed/assets/par.hpp"
#include "sed/assets/png.hpp"

namespace
{

int g_failures = 0;

void check(const bool condition, const std::string& message)
{
    if (!condition)
    {
        ++g_failures;
        std::cerr << "FAIL: " << message << '\n';
    }
}

sed::Surface makeQuad(
    const std::vector<std::int32_t>& verts,
    const std::string& mat,
    const std::int32_t geo = 4,
    const std::uint32_t faceFlags = 0u)
{
    sed::Surface s{};
    s.geo = geo;
    s.light = 3;
    s.tex = 1;
    s.faceFlags = faceFlags;
    s.surfaceFlags = sed::SF_Collision;
    s.material = mat;
    s.vertices = verts;
    s.texVertices = {
        { 0.0f, 0.0f, { 0.6f, 0.5f, 0.4f, 0.6f } },
        { 1.0f, 0.0f, { 0.6f, 0.5f, 0.4f, 0.6f } },
        { 1.0f, 1.0f, { 0.6f, 0.5f, 0.4f, 0.6f } },
        { 0.0f, 1.0f, { 0.6f, 0.5f, 0.4f, 0.6f } },
    };
    return s;
}

void initBoxRoom(
    sed::Sector& sec,
    const double x1,
    const double x2,
    const double y1,
    const double y2,
    const double z1,
    const double z2,
    const std::string& mat = "wall.mat")
{
    sec.vertices = {
        { x1, y1, z1 },
        { x2, y1, z1 },
        { x2, y2, z1 },
        { x1, y2, z1 },
        { x1, y1, z2 },
        { x2, y1, z2 },
        { x2, y2, z2 },
        { x1, y2, z2 },
    };
    sec.surfaces.push_back(makeQuad({ 0, 1, 2, 3 }, mat)); // 0 floor
    sec.surfaces.push_back(makeQuad({ 4, 7, 6, 5 }, mat)); // 1 ceil
    sec.surfaces.push_back(makeQuad({ 3, 2, 6, 7 }, mat)); // 2 north (+Y)
    sec.surfaces.push_back(makeQuad({ 1, 0, 4, 5 }, mat)); // 3 south (-Y)
    sec.surfaces.push_back(makeQuad({ 2, 1, 5, 6 }, mat)); // 4 east (+X)
    sec.surfaces.push_back(makeQuad({ 0, 3, 7, 4 }, mat)); // 5 west (-X)
}

void testParCodecAndDomeStarfieldBuilder()
{
    // Generate 64 dome vertices on hemisphere of radius 2.0 centered at (10, -5, 3).
    const sed::TVector domeCenter{ 10.0, -5.0, 3.0 };
    std::vector<sed::TVector> domePts;
    domePts.reserve(64);
    for (int ring = 0; ring < 8; ++ring)
    {
        const double elev = (0.5 * std::numbers::pi * static_cast<double>(ring + 1)) / 9.0;
        for (int seg = 0; seg < 8; ++seg)
        {
            const double az = (2.0 * std::numbers::pi * static_cast<double>(seg)) / 8.0;
            domePts.push_back(domeCenter + sed::TVector{
                2.0 * std::cos(elev) * std::cos(az),
                2.0 * std::cos(elev) * std::sin(az),
                2.0 * std::sin(elev),
            });
        }
    }

    sed::assets::ParCloudBuildOptions opts{};
    opts.assetStem = "dome_stars";
    opts.material = "starflare.mat";
    opts.particleSize = 0.04;
    opts.customPivot = domeCenter;
    opts.paletteCycle = { 240, 248, 255 };
    opts.celCount = 2;

    const auto built = sed::assets::buildParticleCloudFromPoints(domePts, opts);
    check(built.ok(), "par-build: 64-vertex dome starfield cloud builds cleanly");
    if (!built.ok())
    {
        return;
    }

    // Exact bounding RADIUS = 2.0 + 0.5 * 0.04 = 2.02!
    check(std::abs(built->par.radius - 2.02) < 1e-6, "par-build: exact bounding RADIUS == maxDist + 0.5 * size (2.02)");
    check(built->particleTemplate.name == "+dome_stars" && built->particleTemplate.parent == "+particle",
        "par-build: +particle template metadata generated");

    // Verify compatibility with legacy matFromPAR and full parseParFile round-trip!
    {
        std::istringstream matIn(built->parText);
        check(sed::assets::matFromPAR(matIn) == "starflare.mat", "par-codec: matFromPAR extracts MATERIAL");
    }
    const auto reparsed = sed::assets::parseParFile(built->parText);
    check(reparsed.ok(), "par-codec: parseParFile round-trips emitted .par text");
    if (reparsed.ok())
    {
        check(reparsed->vertices.size() == 64 && reparsed->material == "starflare.mat"
                && std::abs(reparsed->size - 0.04) < 1e-9
                && reparsed->vertices[1].paletteIndex == 248
                && reparsed->vertices[1].cel == 1,
            "par-codec: vertices, palette indices, and cels preserved across round-trip");
    }

    // Also verify seeded Sphere generator.
    sed::assets::ParCloudBuildOptions sphereOpts{};
    sphereOpts.shape = sed::assets::ParCloudShape::Sphere;
    sphereOpts.generatedCount = 128;
    sphereOpts.shapeRadius = 0.75;
    const auto sphereCloud = sed::assets::buildParticleCloudFromPoints({}, sphereOpts);
    check(sphereCloud.ok() && sphereCloud->par.vertices.size() == 128, "par-build: seeded Sphere cloud generated");
}

void testSpatialAudioCoverageAndDopplerRuntime()
{
    // Sector 0: dry room with ambient sound (covered)
    // Sector 1: silent interior hall (flagged as silent!)
    // Sector 2: SECF_Underwater pool adjoined to Sector 0 with NO underwater ambient (flagged!)
    sed::Level lvl{};
    {
        sed::Sector& s0 = lvl.newSector();
        initBoxRoom(s0, 0.0, 2.0, 0.0, 2.0, 0.0, 2.0);
        s0.sound = "hum01.wav";
        s0.soundVolume = 0.8;
    }

    {
        sed::Sector& s1 = lvl.newSector();
        initBoxRoom(s1, 10.0, 12.0, 0.0, 2.0, 0.0, 2.0); // far away, no sound!
    }

    {
        sed::Sector& s2 = lvl.newSector();
        initBoxRoom(s2, 0.0, 2.0, 0.0, 2.0, -2.0, 0.0);
        s2.flags = sed::SECF_Underwater; // missing underwater ambient!
    }

    // Link sector 0 floor (0) <-> sector 2 ceiling (1) after all sectors are allocated.
    lvl.sectors[0].surfaces[0].adjoin = sed::SurfaceRef{ 2, 1 };
    lvl.sectors[0].surfaces[0].geo = 0;
    lvl.sectors[2].surfaces[1].adjoin = sed::SurfaceRef{ 0, 0 };
    lvl.sectors[2].surfaces[1].geo = 0;

    // Leave jklSoundPreloads empty so hum01.wav is flagged as unpreloaded!
    const auto cov = sed::level::auditLevelSoundCoverage(lvl, nullptr);
    check(cov.coveredSectorCount == 1
            && std::ranges::find(cov.silentSectors, 1) != cov.silentSectors.end()
            && std::ranges::find(cov.silentSectors, 0) == cov.silentSectors.end(),
        "sound-coverage: silent interior sector 1 detected while ambient sector 0 is covered");
    check(cov.dryToUnderwaterMissingAmbientPortals.size() == 1,
        "sound-coverage: dry-to-SECF_Underwater portal without underwater ambient detected");
    check(cov.unpreloadedWavs.size() == 1 && cov.unpreloadedWavs[0] == "hum01.wav",
        "sound-coverage: unpreloaded WAV detected");

    // Place player at (5, 0, 1) in sector 0 and place spatial sound emitter at (0, 0, 1) via assistant!
    sed::Thing& player = lvl.newThing();
    player.sector = 0;
    player.name = "walkplayer";
    player.templateName = "walkplayer";
    player.x = 5.0;
    player.y = 0.0;
    player.z = 1.0;

    sed::level::SpatialSoundEmitterRequest emReq{};
    emReq.sector = 0;
    emReq.position = { 0.0, 0.0, 1.0 };
    emReq.wavName = "turbine.wav";
    emReq.baseVolume = 0.8;
    emReq.basePitch = 1.0;
    emReq.speedOfSoundJku = 10.0;
    emReq.underwaterVolumeScale = 0.4;
    emReq.underwaterPitchScale = 0.75;
    emReq.pulseInterval = 0.1;

    const auto astRes = sed::level::levelSpatialSoundEmitterAssistant(lvl, emReq);
    check(astRes.ok() && astRes.cog == 0, "spatial-sound: levelSpatialSoundEmitterAssistant places ghost + COG");

    const auto compiled = sed::assets::compileCog(
        sed::level::kSpatialSoundAssistantScript,
        sed::level::spatialSoundAssistantScriptText(),
        sed::assets::CogPreflightTarget::jk);
    check(compiled.loads && compiled.count(sed::assets::CogDiagnosticSeverity::error) == 0
            && compiled.count(sed::assets::CogDiagnosticSeverity::warning) == 0,
        "spatial-sound: red_spatial_sound.cog compiles with 0 errors and 0 warnings");

    sed::assets::CogWorld world = sed::assets::cogWorldFromLevel(lvl);
    world.player = 0; // player Thing 0, emitter Thing 1!
    sed::assets::CogRuntime runtime(std::move(world), sed::assets::CogPreflightTarget::jk);
    std::string err;
    const std::int32_t cogId = runtime.addCog(
        compiled,
        std::string(sed::level::kSpatialSoundAssistantScript),
        {
            { "emitter", sed::assets::CogRuntimeValue::ofInt(1) },
            { "clip", sed::assets::CogRuntimeValue{ .type = sed::assets::CogRuntimeValue::Type::String, .text = "turbine.wav" } },
            { "base_vol", sed::assets::CogRuntimeValue::ofFlex(0.8f) },
            { "base_pitch", sed::assets::CogRuntimeValue::ofFlex(1.0f) },
            { "sound_speed", sed::assets::CogRuntimeValue::ofFlex(10.0f) },
            { "wet_vol_scale", sed::assets::CogRuntimeValue::ofFlex(0.4f) },
            { "wet_pitch_scale", sed::assets::CogRuntimeValue::ofFlex(0.75f) },
            { "pulse_dt", sed::assets::CogRuntimeValue::ofFlex(0.1f) },
        },
        err);
    check(cogId >= 0 && err.empty(), "spatial-sound: red_spatial_sound.cog binds cleanly in CogRuntime");

    runtime.startup();
    // 1. Stationary dry pulse -> pitch == 1.0, vol == 0.8.
    runtime.advance(0.105, 0.05);
    const auto dryPitch = runtime.symbolValue(cogId, "cur_pitch");
    const auto dryVol = runtime.symbolValue(cogId, "cur_vol");
    check(dryPitch.has_value() && std::abs(dryPitch->f - 1.0f) < 1e-3f
            && dryVol.has_value() && std::abs(dryVol->f - 0.8f) < 1e-3f,
        "spatial-sound: stationary dry listener maintains nominal pitch=1.0 and vol=0.8");

    // 2. Move listener rapidly TOWARD emitter along -X using a helper mover or SetSectorFlags!
    // Give player Thing 0 a 2-frame path from (5,0,1) -> (1,0,1) at speed 2.0 JKU/s (approaching emitter at (0,0,1)!):
    // Better yet, compile a tiny 4-line test driver COG in the same CogRuntime to move the player and submerge!
    const auto driverCompiled = sed::assets::compileCog(
        "test_driver.cog",
        "symbols\nmessage user0\nmessage user1\nend\ncode\n"
        "user0:\n  SetThingPos(GetLocalPlayerThing(), '4.8 0.0 1.0');\n  return;\n"
        "user1:\n  SetSectorFlags(0, 0x2);\n  return;\nend\n",
        sed::assets::CogPreflightTarget::jk);
    const std::int32_t drvId = runtime.addCog(driverCompiled, "test_driver.cog", {}, err);
    check(drvId >= 0, "spatial-sound: helper driver loaded");

    // Move player from x=5.0 -> x=4.8 over 0.1s (v_radial = -2.0 JKU/s toward emitter -> pitch = 10 / (10 - 2) = 1.25!).
    (void)runtime.sendMessage(drvId, "user0");
    runtime.advance(0.1, 0.05);
    const auto approachPitch = runtime.symbolValue(cogId, "cur_pitch");
    check(approachPitch.has_value() && std::abs(approachPitch->f - 1.25f) < 0.03f,
        "spatial-sound: approaching listener shifts Doppler pitch up to c/(c + v_rel.r) = 1.25");

    // Now set SECF_Underwater (0x2) on player's sector and advance 1 stationary pulse -> muffled vol (0.8*0.4=0.32) & pitch (0.75)!
    (void)runtime.sendMessage(drvId, "user1");
    runtime.advance(0.1, 0.05);
    const auto wetVol = runtime.symbolValue(cogId, "cur_vol");
    const auto wetPitch = runtime.symbolValue(cogId, "cur_pitch");
    check(wetVol.has_value() && std::abs(wetVol->f - 0.32f) < 0.02f
            && wetPitch.has_value() && std::abs(wetPitch->f - 0.75f) < 0.02f,
        "spatial-sound: SECF_Underwater muffles volume (x0.4) and pitch (x0.75) in CogRuntime");
}

void testStructuralDiffCompactionImmunityAndSemanticEdits()
{
    // Build a 10-room linear corridor along +X: rooms 0..9, linked 0<->1<->2...<->9,
    // plus Things in rooms 2, 5, 8 and a PlacedCog referencing sector 5 and Thing 1!
    sed::Level before{};
    for (int i = 0; i < 10; ++i)
    {
        sed::Sector& sec = before.newSector();
        initBoxRoom(sec, i * 4.0, i * 4.0 + 4.0, -2.0, 2.0, 0.0, 2.5);
    }
    for (int i = 0; i < 9; ++i)
    {
        // East wall (4) of room i <-> West wall (5) of room i+1
        before.sectors[static_cast<std::size_t>(i)].surfaces[4].adjoin = sed::SurfaceRef{ i + 1, 5 };
        before.sectors[static_cast<std::size_t>(i)].surfaces[4].geo = 0;
        before.sectors[static_cast<std::size_t>(i + 1)].surfaces[5].adjoin = sed::SurfaceRef{ i, 4 };
        before.sectors[static_cast<std::size_t>(i + 1)].surfaces[5].geo = 0;
    }
    for (const int room : { 2, 5, 8 })
    {
        sed::Thing& th = before.newThing();
        th.sector = room;
        th.templateName = "crate";
        th.name = "crate";
        th.x = room * 4.0 + 2.0;
        th.y = 0.0;
        th.z = 0.5;
    }
    {
        sed::Cog& cog = before.newCog();
        cog.name = "00_door.cog";
        sed::CogValue secArg{};
        secArg.name = "room";
        secArg.type = sed::ValueType::integer;
        secArg.cogType = sed::CogType::sec;
        secArg.intValue = 5;
        cog.values.push_back(secArg);
        sed::CogValue thArg{};
        thArg.name = "prop";
        thArg.type = sed::ValueType::integer;
        thArg.cogType = sed::CogType::thing;
        thArg.intValue = 1;
        cog.values.push_back(thArg);
    }

    // Delete sector 0, compacting sectors 1..9 -> 0..8, updating all adjoins, Thing sectors, COG sector refs,
    // AND even resetting editor IDs 1..9 as if exported to JKL and re-imported!
    sed::Level after = before;
    after.sectors.erase(after.sectors.begin());
    for (std::size_t s = 0; s < after.sectors.size(); ++s)
    {
        after.sectors[s].id = static_cast<std::int32_t>(s + 1);
        after.sectors[s].num = static_cast<std::int32_t>(s);
        for (sed::Surface& surf : after.sectors[s].surfaces)
        {
            if (surf.adjoin.has_value())
            {
                if (surf.adjoin->sector == 0)
                {
                    surf.adjoin.reset();
                    surf.geo = 4;
                }
                else
                {
                    --surf.adjoin->sector;
                }
            }
        }
    }
    for (sed::Thing& th : after.things)
    {
        --th.sector;
    }
    after.cogs[0].values[0].intValue = 4; // sector 5 became sector 4!

    const auto compactDiff = sed::level::computeStructuralLevelDiff(before, after);
    check(compactDiff.matchedSectorCount == 9
            && compactDiff.records.size() == 1
            && compactDiff.count(sed::level::StructuralDiffKind::sectorRemoved) == 1
            && compactDiff.records[0].beforeIndex == 0,
        "structural-diff: deleting sector 0 from 10-room map reports strictly 1 sectorRemoved (0 renumber noise)");

    // Now apply real semantic edits on `after` and verify each semantic record kind!
    sed::Level edited = after;
    edited.sectors[2].surfaces[0].material = "marble_trim.mat";
    edited.sectors[3].ambient = { 0.15f, 0.25f, 0.35f, 1.0f };
    edited.things[0].x += 0.75;
    edited.things[1].templateName = "bactatank";
    edited.cogs[0].values[1].intValue = 2; // rewire from Thing 1 to Thing 2!

    const auto semDiff = sed::level::computeStructuralLevelDiff(after, edited);
    check(semDiff.count(sed::level::StructuralDiffKind::surfaceMaterialChanged) == 1,
        "structural-diff: detects surfaceMaterialChanged");
    check(semDiff.count(sed::level::StructuralDiffKind::lightingDelta) == 1,
        "structural-diff: detects lightingDelta");
    check(semDiff.count(sed::level::StructuralDiffKind::thingMoved) == 1,
        "structural-diff: detects thingMoved");
    check(semDiff.count(sed::level::StructuralDiffKind::thingRetemplated) == 1,
        "structural-diff: detects thingRetemplated");
    check(semDiff.count(sed::level::StructuralDiffKind::cogRewired) == 1,
        "structural-diff: detects cogRewired");
}

std::uint32_t readU32LE(const std::vector<std::uint8_t>& buf, const std::size_t off)
{
    return static_cast<std::uint32_t>(buf[off])
        | (static_cast<std::uint32_t>(buf[off + 1]) << 8u)
        | (static_cast<std::uint32_t>(buf[off + 2]) << 16u)
        | (static_cast<std::uint32_t>(buf[off + 3]) << 24u);
}

void testGlbLevelSceneExporter()
{
    sed::Level lvl{};
    lvl.kind = sed::ProjectType::MOTS;
    lvl.colormaps = { "00dflt.cmp", "01warm.cmp" };
    sed::Sector& room = lvl.newSector();
    room.colormapIndex = 1; // uses tinted colormap slot 1!
    room.ambient = { 0.2f, 0.2f, 0.2f, 1.0f };
    room.extraLight = { 0.1f, 0.1f, 0.1f, 1.0f };
    initBoxRoom(room, -2.0, 2.0, -3.0, 3.0, 0.0, 2.0, "stone.mat");
    // Surface 2: color-keyed grate (MASK), Surface 3: translucent glass (BLEND 90/255)!
    room.surfaces[2].material = "grate_keyed.mat";
    room.surfaces[3].material = "glass.mat";
    room.surfaces[3].faceFlags = sed::FF_Transluent;

    // Build real MAT bytes (16-bit stone.mat & glass.mat, 8-bit color-keyed grate_keyed.mat) + 2-node 3DO!
    sed::assets::RgbaImage img16{ 8, 8, std::vector<std::uint8_t>(8 * 8 * 4, 200u) };
    const auto stoneMat = sed::assets::buildRgb565Mat({ img16 }, { .mipmaps = 1 });

    sed::assets::CmpPalette pal = sed::assets::makeGrayscalePalette();
    sed::assets::RgbaImage grateImg{ 8, 8, std::vector<std::uint8_t>(8 * 8 * 4, 180u) };
    grateImg.rgba[3] = 0u; // transparent texel -> index 0 under colorKey!
    sed::assets::IndexedMatOptions keyedOpts{};
    keyedOpts.mipmaps = 1;
    keyedOpts.colorKey = true;
    const auto grateMat = sed::assets::buildIndexedMat({ grateImg }, pal, keyedOpts);

    // 2-node articulated 3DO with nonzero insertOffset (which MUST NOT be double-applied!) and child HNode!
    sed::assets::Model3do crate3do{};
    crate3do.version = 2.1;
    crate3do.geosetCount = 1;
    crate3do.hierarchyTransformsApplied = false;
    crate3do.insertOffset = { 0.0, 0.0, 0.50 }; // non-zero insertOffset!
    crate3do.materials = { "stone.mat" }; // shares stone.mat -> tests PNG deduplication!

    sed::assets::Model3doMesh m0{};
    m0.name = "base";
    m0.geo = 4;
    m0.light = 3;
    m0.tex = 1;
    m0.vertices = {
        { 0.0, 0.0, 0.0, { 0.5f, 0.5f, 0.5f, 1.0f } },
        { 0.4, 0.0, 0.0, { 0.5f, 0.5f, 0.5f, 1.0f } },
        { 0.0, 0.4, 0.0, { 0.5f, 0.5f, 0.5f, 1.0f } },
    };
    m0.texVertices = { { 0.0f, 0.0f }, { 4.0f, 0.0f }, { 0.0f, 4.0f } };
    sed::assets::Model3doFace f0{};
    f0.material = 0;
    f0.geo = 4;
    f0.light = 3;
    f0.tex = 1;
    f0.vertices = { 0, 1, 2 };
    f0.texVertices = { 0, 1, 2 };
    m0.faces.push_back(f0);
    crate3do.meshes.push_back(m0);
    crate3do.meshes.push_back(m0);
    crate3do.meshes[1].name = "turret";

    sed::assets::Model3doNode n0{};
    n0.id = 0;
    n0.type = 1;
    n0.mesh = 0;
    n0.parent = -1;
    n0.position = { 0.0, 0.0, 0.1 };
    n0.name = "k_base";
    crate3do.nodes.push_back(n0);

    sed::assets::Model3doNode n1{};
    n1.id = 1;
    n1.type = 1;
    n1.mesh = 1;
    n1.parent = 0;
    n1.position = { 0.0, 0.0, 0.3 };
    n1.pivot = { 0.0, 0.0, 0.05 };
    n1.name = "k_turret";
    crate3do.nodes.push_back(n1);
    const std::string crate3doText = sed::assets::saveTo3DO(crate3do);

    sed::assets::Templates tpls;
    {
        sed::ThingTemplate tpl{};
        tpl.name = "turret_prop";
        tpl.parent = "_decor";
        sed::TplValue mv{};
        mv.name = "model3d";
        mv.type = sed::ValueType::str;
        mv.stringValue = "turret.3do";
        tpl.values.push_back(mv);
        tpls.addOrUpdate(tpl);
    }

    // Visible Thing 0 at (1.0, 2.0, 0.5) yaw 90 deg:
    sed::Thing& visThing = lvl.newThing();
    visThing.sector = 0;
    visThing.templateName = "turret_prop";
    visThing.name = "turret_prop";
    visThing.x = 1.0;
    visThing.y = 2.0;
    visThing.z = 0.5;
    visThing.yaw = 90.0;

    // Hidden disabled Thing 1 (thingflags = 0x80000) -> skipped by default!
    sed::Thing& hidThing = lvl.newThing();
    hidThing.sector = 0;
    hidThing.templateName = "turret_prop";
    hidThing.name = "hidden_turret";
    hidThing.x = -1.0;
    hidThing.y = -1.0;
    hidThing.z = 0.5;
    {
        sed::TplValue tf{};
        tf.name = "thingflags";
        tf.type = sed::ValueType::flag;
        tf.intValue = 0x80000;
        tf.stringValue = "0x80000";
        hidThing.values.push_back(tf);
    }

    sed::assets::ResourceLocator locator;
    auto toBytes = [](const std::string& s) {
        std::vector<std::byte> b(s.size());
        for (std::size_t i = 0; i < s.size(); ++i)
        {
            b[i] = static_cast<std::byte>(static_cast<unsigned char>(s[i]));
        }
        return b;
    };
    locator.setPrimaryResourceOverride("stone.mat", [&]() { return toBytes(stoneMat.bytes); });
    // Mount an in-memory or second locator? ResourceLocator supports 1 primaryOverride; let's build a minimal GOB archive in memory!
    // Check GobArchive::fromBytes or write temp files? Even simpler: let's check how GobArchive works or use temp directory under TMPDIR!
    // Actually let's check: std::filesystem::temp_directory_path() points right to SED_CORE_TEST_TEMP_ROOT inside our build dir!
    const auto tempRoot = std::filesystem::temp_directory_path() / "glb_export_test_assets";
    std::filesystem::create_directories(tempRoot / "mat");
    std::filesystem::create_directories(tempRoot / "3do");
    {
        auto writeBin = [](const std::filesystem::path& p, const std::string& data) {
            FILE* fp = std::fopen(p.string().c_str(), "wb");
            if (fp != nullptr)
            {
                (void)std::fwrite(data.data(), 1, data.size(), fp);
                std::fclose(fp);
            }
        };
        writeBin(tempRoot / "mat" / "stone.mat", stoneMat.bytes);
        writeBin(tempRoot / "mat" / "glass.mat", stoneMat.bytes);
        writeBin(tempRoot / "mat" / "grate_keyed.mat", grateMat.bytes);
        writeBin(tempRoot / "3do" / "turret.3do", crate3doText);
    }
    sed::assets::ResourceLocator diskLocator;
    diskLocator.addRoot(tempRoot);

    sed::assets::GlbLevelExportOptions glbOpts{};
    glbOpts.colormapTints = {
        sed::ColorWhite,
        sed::ColorF{ 0.8f, 0.9f, 1.0f, 1.0f }, // slot 1 hardware tint!
    };

    const auto glbRes = sed::assets::exportLevelSceneToGlb(lvl, &tpls, &diskLocator, glbOpts);
    std::filesystem::remove_all(tempRoot);

    check(glbRes.ok(), "glb-export: exportLevelSceneToGlb succeeds");
    if (!glbRes.ok())
    {
        return;
    }
    const std::vector<std::uint8_t>& glb = glbRes.value();
    check(glb.size() > 64, "glb-export: non-trivial GLB payload");

    // 1. Validate GLB v2 header & balanced JSON + BIN chunks!
    const std::uint32_t magic = readU32LE(glb, 0);
    const std::uint32_t version = readU32LE(glb, 4);
    const std::uint32_t totalLen = readU32LE(glb, 8);
    const std::uint32_t jsonLen = readU32LE(glb, 12);
    const std::uint32_t jsonType = readU32LE(glb, 16);
    check(magic == sed::assets::kGlbContainerMagic && version == 2u && totalLen == glb.size(),
        "glb-export: valid glTF 0x46546C67 v2 header and exact byte length");
    check(jsonType == sed::assets::kGlbJsonChunkType && (jsonLen % 4u) == 0u,
        "glb-export: valid 4-byte-aligned JSON chunk");

    const std::size_t binHeaderOff = 20u + jsonLen;
    const std::uint32_t binLen = readU32LE(glb, binHeaderOff);
    const std::uint32_t binType = readU32LE(glb, binHeaderOff + 4u);
    check(binType == sed::assets::kGlbBinChunkType && (binLen % 4u) == 0u
            && binHeaderOff + 8u + binLen == glb.size(),
        "glb-export: balanced BIN chunk matching container total length");

    const std::string jsonText(
        reinterpret_cast<const char*>(glb.data() + 20u),
        static_cast<std::size_t>(jsonLen));

    // 2. Verify deduplicated PNG images (stone.mat used on 4 world walls + 2 3DO meshes, glass.mat, grate_keyed.mat = 3 unique PNGs!),
    // MASK & BLEND 90/255 materials, overhead + threequarter cameras, and skipped hidden Thing!
    check(jsonText.find("\"alphaMode\":\"MASK\"") != std::string::npos,
        "glb-export: color-keyed MAT exported with alphaMode MASK");
    check(jsonText.find("\"alphaMode\":\"BLEND\"") != std::string::npos
            && jsonText.find("0.352941") != std::string::npos,
        "glb-export: 0x2 translucent face exported with alphaMode BLEND at 90/255 alpha");
    check(jsonText.find("\"name\":\"overhead\",\"type\":\"orthographic\"") != std::string::npos
            && jsonText.find("\"name\":\"threequarter\",\"type\":\"perspective\"") != std::string::npos,
        "glb-export: embeds overhead (ortho) and threequarter (35mm perspective) glTF cameras");
    check(jsonText.find("thing_0_turret_prop") != std::string::npos
            && jsonText.find("k_base") != std::string::npos
            && jsonText.find("k_turret") != std::string::npos
            && jsonText.find("k_turret_pivot") != std::string::npos,
        "glb-export: instantiates placed 3DO HNode hierarchy with pivot carrier");
    check(jsonText.find("thing_1_") == std::string::npos,
        "glb-export: skips disabled/hidden Thing (thingflags & 0x80012)");

    // Count `"mimeType":"image/png"` occurrences -> must be exactly 3 (deduplicated!).
    std::size_t pngCount = 0;
    for (std::size_t pos = 0; (pos = jsonText.find("\"mimeType\":\"image/png\"", pos)) != std::string::npos; pos += 20)
    {
        ++pngCount;
    }
    check(pngCount == 3, "glb-export: deduplicates shared MATs into 3 embedded PNG images");

    // 3. Verify PNG magic inside BIN chunk decodes cleanly AND verify COLOR_0 baked light matches software_snapshot within 1/255!
    const std::uint8_t* binPtr = glb.data() + binHeaderOff + 8u;
    // First bufferView (offset 0) is the first decoded PNG!
    const std::array<std::uint8_t, 8> pngSig{ 0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A };
    check(std::memcmp(binPtr, pngSig.data(), 8) == 0, "glb-export: embedded PNG starts at bufferView 0 in BIN chunk");

    // Expected hardware-matched baked corner color on room floor:
    // corner = (0.6, 0.5, 0.4), surf.extraLight = 0, sector.extraLight = 0.1, tint = (0.8, 0.9, 1.0)
    // -> expected RGB = (0.6 * 0.8, 0.5 * 0.9, 0.4 * 1.0) = (0.48, 0.45, 0.40), alpha = 1.0!
    bool foundMatchingColor0 = false;
    for (std::size_t off = 0; off + 16 <= binLen; off += 4)
    {
        std::uint32_t u0 = 0, u1 = 0, u2 = 0, u3 = 0;
        std::memcpy(&u0, binPtr + off, 4);
        std::memcpy(&u1, binPtr + off + 4, 4);
        std::memcpy(&u2, binPtr + off + 8, 4);
        std::memcpy(&u3, binPtr + off + 12, 4);
        const float r = std::bit_cast<float>(u0);
        const float g = std::bit_cast<float>(u1);
        const float b = std::bit_cast<float>(u2);
        const float a = std::bit_cast<float>(u3);
        if (std::isfinite(r) && std::isfinite(g) && std::isfinite(b) && std::isfinite(a)
            && std::abs(r - 0.48f) < (1.0f / 255.0f)
            && std::abs(g - 0.45f) < (1.0f / 255.0f)
            && std::abs(b - 0.40f) < (1.0f / 255.0f)
            && std::abs(a - 1.0f) < 1e-5f)
        {
            foundMatchingColor0 = true;
            break;
        }
    }
    check(foundMatchingColor0, "glb-export: COLOR_0 vertex lights match software_snapshot baked formula within < 1/255");

    // 4. Verify Thing root node glTF translation = (x, z, -y) = (1, 0.5, -2) WITHOUT double-applying insertOffset (0.5)!
    check(jsonText.find(",1,0.5,-2,1]") != std::string::npos,
        "glb-export: placed 3DO root matrix uses exact Sith->glTF (x, z, -y) without double insertOffset");
}

} // namespace

int main()
{
    testParCodecAndDomeStarfieldBuilder();
    testSpatialAudioCoverageAndDopplerRuntime();
    testStructuralDiffCompactionImmunityAndSemanticEdits();
    testGlbLevelSceneExporter();

    if (g_failures != 0)
    {
        std::cerr << g_failures << " test failure(s) in sed_ai_pack_par_audio_diff_glb_tests\n";
        return 1;
    }
    return 0;
}
