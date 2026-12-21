#include "sed/level/geosith_gameplay_assistants.hpp"

#include "sed/assets/3do.hpp"
#include "sed/assets/cog_compiler.hpp"
#include "sed/assets/cog_runtime.hpp"
#include "sed/assets/cog_schema.hpp"
#include "sed/assets/jkl.hpp"
#include "sed/assets/resource_locator.hpp"
#include "sed/assets/sed.hpp"
#include "sed/level/build.hpp"
#include "sed/level/cleave.hpp"
#include "sed/level/geometry.hpp"
#include "sed/level/recipes.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <span>
#include <sstream>
#include <string>
#include <vector>

namespace
{

int g_failures = 0;

void check(const bool cond, const std::string& msg)
{
    if ( !cond )
    {
        ++g_failures;
        std::cerr << "FAIL: " << msg << '\n';
    }
}

bool nearEq(const double a, const double b, const double eps = 1e-4)
{
    return std::abs(a - b) <= eps;
}

sed::Level makeCorridorLevel()
{
    sed::Level level{};
    level.kind = sed::ProjectType::JKDF2;
    level.uvCoordinateSpace = sed::UvCoordinateSpace::TexturePixels;
    level.materials = { "dflt.mat", "stone.mat" };
    const sed::Sector cube = sed::level::makeSectorPrimitiveShape(level.kind, sed::level::SectorPrimitive::Cube);
    (void)sed::level::levelCreateSectorFromShapeBox(level, cube, { 0.0, 0.0, 0.0 }, { 6.0, 2.0, 2.0 });
    // Cleave at x=2.5 and x=3.0 so we have roomA [0..2.5], wall/doorway [2.5..3.0], roomB [3.0..6.0]
    (void)sed::level::levelCleaveSector(level, 0, { 1.0, 0.0, 0.0 }, 2.5, 0.0, 0.0);
    // Find sector spanning x > 2.5 and cleave at x = 3.0
    for ( std::size_t s = 0; s < level.sectors.size(); ++s )
    {
        const sed::TVector c = sed::level::sectorCalcCenter(level.sectors[s]);
        if ( c.x > 2.5 )
        {
            (void)sed::level::levelCleaveSector(level, static_cast<std::int32_t>(s), { 1.0, 0.0, 0.0 }, 3.0, 0.0, 0.0);
            break;
        }
    }

    // Add a player Thing in sector 0
    sed::Thing& player = level.newThing();
    player.templateName = "walkplayer";
    player.name = "walkplayer";
    player.sector = 0;
    player.x = 1.0;
    player.y = 1.0;
    player.z = 0.5;
    return level;
}

double computeMeshSignedVolume(const sed::assets::Model3doMesh& mesh)
{
    double vol = 0.0;
    for ( const auto& f : mesh.faces )
    {
        if ( f.vertices.size() < 3 )
        {
            continue;
        }
        const auto& v0 = mesh.vertices[static_cast<std::size_t>(f.vertices[0])];
        const sed::TVector a{ v0.x, v0.y, v0.z };
        for ( std::size_t k = 1; k + 1 < f.vertices.size(); ++k )
        {
            const auto& v1 = mesh.vertices[static_cast<std::size_t>(f.vertices[k])];
            const auto& v2 = mesh.vertices[static_cast<std::size_t>(f.vertices[k + 1u])];
            const sed::TVector b{ v1.x, v1.y, v1.z };
            const sed::TVector c{ v2.x, v2.y, v2.z };
            vol += a.Dot(b.Cross(c)) / 6.0;
        }
    }
    return vol;
}

void testDestructibleWallVoronoiAndRuntime()
{
    sed::Level level = makeCorridorLevel();
    std::int32_t midSector = -1;
    for ( std::size_t s = 0; s < level.sectors.size(); ++s )
    {
        const sed::TVector c = sed::level::sectorCalcCenter(level.sectors[s]);
        if ( c.x > 2.55 && c.x < 2.95 )
        {
            midSector = static_cast<std::int32_t>(s);
            break;
        }
    }
    check(midSector >= 0, "found middle wall sector [2.5..3.0] x [0..2] x [0..2]");

    sed::level::DestructibleWallOptions opts{};
    opts.shardCount = 12;
    opts.hitPoints = 15.0;
    opts.shardLifetimeSec = 4.0;

    const std::vector<std::int32_t> wallSectors{ midSector };
    const auto res = sed::level::levelMakeDestructibleWall(level, wallSectors, opts);
    check(res.ok, "levelMakeDestructibleWall succeeds: " + res.error);
    check(res.shards.size() == 12u, "emitted all 12 seeded 3D Voronoi convex debris shards");
    check(res.intactTemplateName == "dwall_wall" && res.intactModelFileName == "dwall_intact.3do"
            && res.generatedScriptName == "red_destructible.cog" && !res.shards.empty()
            && res.shards.front().templateName == "+dwall_sh0" && res.shards.front().modelFileName == "dwall_sh0.3do",
        "collision-free wall keeps the original template and resource names");
    check(res.openedPortals.size() >= 2u, "linked corridor boundary portals");

    // Verify intact 3DO and every shard 3DO parses cleanly and sums to the exact 0.5 * 2.0 * 2.0 = 2.0 JKU^3 sector volume!
    {
        std::istringstream inIntact(res.intactModel3doText);
        const auto parsedIntact = sed::assets::loadFrom3DO(inIntact, { .lod = 0, .applyHierarchyTransforms = false });
        check(parsedIntact.meshes.size() == 1 && parsedIntact.meshes[0].faces.size() == 6,
            "intact _walkstruct 3DO round-trips with 6 faces");
        check(nearEq(computeMeshSignedVolume(parsedIntact.meshes[0]), 2.0, 1e-3),
            "intact 3DO outward-wound volume == 2.0 JKU^3");
    }

    double shardVolSum = 0.0;
    for ( const auto& sh : res.shards )
    {
        std::istringstream inShard(sh.model3doText);
        const auto parsedShard = sed::assets::loadFrom3DO(inShard, { .lod = 0, .applyHierarchyTransforms = false });
        check(!parsedShard.meshes.empty() && parsedShard.meshes[0].faces.size() >= 4u,
            "Voronoi shard " + std::to_string(sh.shardIndex) + " has >= 4 faces");
        const double v = computeMeshSignedVolume(parsedShard.meshes[0]);
        check(v > 1e-4, "Voronoi shard " + std::to_string(sh.shardIndex) + " has positive outward-wound volume");
        shardVolSum += v;
    }
    check(nearEq(shardVolSum, 2.0, 1e-2), "sum of 12 Voronoi shard volumes partitions the exact 2.0 JKU^3 wall volume");

    // Verify compileCog (0 warnings) + CogRuntime (blaster ignored, saber shatters & spawns shards)
    const auto rtCheck = sed::level::verifyGeosithAssistantCog(
        level,
        sed::level::GeosithAssistantKind::DestructibleWall,
        res.placedCogIndex,
        res.generatedScriptText);
    check(rtCheck.passed, "destructible wall COG passed compileCog (0 warnings) and CogRuntime saber/blaster gating");
}

void testDestructibleWallNames()
{
    sed::Level level = makeCorridorLevel();
    level.header.version = 1;
    sed::ThingTemplate authored{};
    authored.name = "DwALL_WALL";
    authored.parent = "_original";
    authored.values.push_back(sed::deserializeTplValue("model3d", "custom.3do"));
    level.templates.push_back(authored);
    level.things.front().templateName = authored.name;

    const auto first = sed::level::levelMakeDestructibleWall(level, std::vector<std::int32_t>{ 0 });
    check(first.ok, "first wall with an authored template: " + first.error);
    check(!level.templates.empty() && level.templates.front().name == authored.name
            && level.templates.front().parent == authored.parent && level.templates.front().values.size() == 1
            && level.templates.front().values.front().stringValue == "custom.3do",
        "wall leaves a case-insensitive existing template and its model unchanged");

    // Saving and reopening before the next wall must retain all name reservations.
    std::stringstream project;
    sed::assets::saveToSED(level, project);
    level = sed::assets::loadFromSED(project);
    const auto second = sed::level::levelMakeDestructibleWall(level, std::vector<std::int32_t>{ 1 });
    check(second.ok, "second wall after reopening SED: " + second.error);
    if ( !first.ok || !second.ok )
    {
        return;
    }
    check(first.intactTemplateName != second.intactTemplateName && first.intactModelFileName != second.intactModelFileName,
        "walls use independent intact templates and models");
    check(first.generatedScriptName != second.generatedScriptName, "walls use independent COGs");
    check(level.templates.size() == 1u + first.registeredTemplates.size() + second.registeredTemplates.size(),
        "both sets of wall and shard templates append without replacing earlier rows");
    for ( const auto& shard : second.shards )
    {
        check(std::ranges::none_of(first.shards, [&](const auto& earlier)
        {
            return earlier.templateName == shard.templateName || earlier.modelFileName == shard.modelFileName;
        }), "second wall owns its shard template and model " + shard.templateName);
    }
    if ( first.generatedScriptName == second.generatedScriptName )
    {
        return;
    }

    // JKL discovers debris dependencies through each script's local template defaults.
    const auto gob = sed::assets::buildGobBytes({
        { "cog/" + first.generatedScriptName, first.generatedScriptText },
        { "cog/" + second.generatedScriptName, second.generatedScriptText },
    });
    const auto raw = std::as_bytes(std::span(gob));
    sed::assets::ResourceLocator resources;
    resources.mountGob(sed::assets::GobArchive::fromBytes({ raw.begin(), raw.end() }));
    std::stringstream saved;
    sed::assets::saveToSED(level, saved);
    const auto reopened = sed::assets::loadFromSED(saved);
    std::stringstream jkl;
    sed::assets::saveToJKL(reopened, jkl, { .resources = &resources });
    const auto exported = sed::assets::loadFromJKL(jkl);
    const auto usesModel = [&](const std::string& name, const std::string& model)
    {
        const auto tpl = std::ranges::find(exported.templates, name, &sed::ThingTemplate::name);
        return tpl != exported.templates.end() && std::ranges::any_of(tpl->values, [&](const sed::TplValue& value)
        {
            return value.name == "model3d" && value.stringValue == model;
        });
    };
    check(usesModel(authored.name, "custom.3do"), "JKL keeps the existing Thing's authored model");
    for ( const auto* wall : { &first, &second } )
    {
        check(exported.things.at(wall->wallThingIndex).templateName == wall->intactTemplateName
                && usesModel(wall->intactTemplateName, wall->intactModelFileName),
            "each JKL wall references its own template and intact 3DO");
        check(exported.cogs.at(wall->placedCogIndex).name == wall->generatedScriptName,
            "each JKL wall uses its own generated script");
        for ( const auto& shard : wall->shards )
        {
            check(usesModel(shard.templateName, shard.modelFileName)
                    && wall->generatedScriptText.contains("=" + shard.templateName + " local"),
                "COG and JKL resolve shard " + shard.templateName + " to its model");
        }
    }
}

void testDestructibleWallAuthoredReferences()
{
    auto level = makeCorridorLevel();
    level.things.front().templateName = "DWALL_Wall";
    level.things.front().values.push_back(sed::deserializeTplValue("model3d", "3do/DWALL_INTact.3DO"));
    sed::ThingTemplate other{};
    other.name = "other";
    other.parent = "+DWALL_SH0";
    other.values.push_back(sed::deserializeTplValue("cog", "cog\\RED_DESTRUCTIBLE.COG"));
    level.templates.push_back(other);
    sed::CogValue model{};
    model.cogType = sed::CogType::model3do;
    model.type = sed::ValueType::str;
    model.stringValue = "DWALL_SH1.3DO";
    auto& cog = level.newCog();
    cog.name = "external.cog";
    cog.values.push_back(model);

    const auto result = sed::level::levelMakeDestructibleWall(level, std::vector<std::int32_t>{ 0 });
    check(result.ok && result.shards.size() >= 2, "wall with referenced resources: " + result.error);
    if ( !result.ok || result.shards.size() < 2 )
    {
        return;
    }
    check(result.intactTemplateName != "dwall_wall" && result.intactModelFileName != "dwall_intact.3do",
        "wall respects Thing template and model references");
    check(result.shards[0].templateName != "+dwall_sh0" && result.shards[1].modelFileName != "dwall_sh1.3do",
        "wall respects template parent and COG model references");
    check(result.generatedScriptName != "red_destructible.cog", "wall respects an existing template's COG reference");
}

void testDestructibleWallLongPrefix()
{
    auto level = makeCorridorLevel();
    sed::level::DestructibleWallOptions options{};
    options.namePrefix = "Corridor.WALLX/left";
    const auto first = sed::level::levelMakeDestructibleWall(level, std::vector<std::int32_t>{ 0 }, options);
    options.namePrefix = "corridor_WallX/right";
    const auto second = sed::level::levelMakeDestructibleWall(level, std::vector<std::int32_t>{ 1 }, options);
    check(first.ok && second.ok && first.intactTemplateName == "corridor_wallx_wall"
            && first.intactTemplateName != second.intactTemplateName
            && first.intactModelFileName != second.intactModelFileName,
        "prefixes that coincide after sanitization and truncation still yield distinct walls");
    const auto safe = [](const std::string& name)
    {
        return !name.empty() && name.size() <= 31
            && name.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_+.") == std::string::npos;
    };
    check(safe(second.intactTemplateName) && safe(second.intactModelFileName) && safe(second.generatedScriptName)
            && std::ranges::all_of(second.shards, [&](const auto& shard)
            {
                return safe(shard.templateName) && safe(shard.modelFileName);
            }),
        "suffixed names fit the retail name slots");
}

void testSlashGrateAssistant()
{
    sed::Level level = makeCorridorLevel();
    sed::SurfaceRef portal{};
    for ( std::size_t s = 0; s < level.sectors.size(); ++s )
    {
        for ( std::size_t f = 0; f < level.sectors[s].surfaces.size(); ++f )
        {
            if ( level.sectors[s].surfaces[f].adjoin.has_value() )
            {
                portal = { static_cast<std::int32_t>(s), static_cast<std::int32_t>(f) };
                break;
            }
        }
        if ( portal.sector >= 0 ) break;
    }
    check(portal.sector >= 0, "found adjoined portal for slash grate");

    const auto res = sed::level::levelSlashGrateAssistant(level, portal);
    check(res.ok, "levelSlashGrateAssistant succeeds: " + res.error);

    const sed::Surface& front = level.sectors[static_cast<std::size_t>(portal.sector)].surfaces[static_cast<std::size_t>(portal.surface)];
    const sed::SurfaceRef backRef = *front.adjoin;
    const sed::Surface& back = level.sectors[static_cast<std::size_t>(backRef.sector)].surfaces[static_cast<std::size_t>(backRef.surface)];
    check(front.material == "08tgrate.mat" && back.material == "08tgrate.mat", "08tgrate.mat applied to both sides");
    check((front.adjoinFlags & sed::SAF_Move) == 0 && (back.adjoinFlags & sed::SAF_Move) == 0, "impassable before saber cut");

    const auto rtCheck = sed::level::verifyGeosithAssistantCog(
        level,
        sed::level::GeosithAssistantKind::SlashGrate,
        res.placedCogIndex,
        res.generatedScriptText);
    check(rtCheck.passed, "slash grate COG passed compileCog (0 warnings) and CogRuntime saber/blaster test");
}

void testConveyorProjectionAndIdempotence()
{
    sed::Level level{};
    level.kind = sed::ProjectType::JKDF2;
    sed::level::RampParameters ramp{};
    ramp.origin = { 0.0, 0.0, 0.0 };
    ramp.direction = sed::level::StairDirection::PositiveX;
    ramp.width = 2.0;
    ramp.run = 2.0;
    ramp.rise = 0.5;
    ramp.headroom = 2.0;
    const auto rampSec = sed::level::levelBuildRamp(level, ramp);
    check(rampSec.has_value(), "built sloped ramp sector for conveyor test");

    // Find the sloped floor surface (normal.z > 0.7 and normal.x != 0)
    sed::SurfaceRef rampFloor{};
    sed::TVector floorNormal{};
    for ( std::size_t f = 0; f < level.sectors[0].surfaces.size(); ++f )
    {
        const sed::TVector n = sed::level::surfaceCalcNormalNewell(level.sectors[0], level.sectors[0].surfaces[f]).Normalized();
        if ( n.z > 0.7 )
        {
            rampFloor = { 0, static_cast<std::int32_t>(f) };
            floorNormal = n;
            break;
        }
    }
    check(rampFloor.sector == 0, "found sloped ramp floor");

    sed::level::ConveyorAssistantOptions opts{};
    opts.worldDirection = { 1.0, 0.0, 0.0 };
    opts.speed = 2.5;
    const std::vector<sed::SurfaceRef> targets{ rampFloor };

    const auto res1 = sed::level::levelConveyorAssistant(level, targets, opts);
    check(res1.ok && res1.projectedDirections.size() == 1u, "first conveyor assistant call succeeds");
    check(nearEq(res1.projectedDirections[0].Length(), 1.0, 1e-6)
        && std::abs(res1.projectedDirections[0].Dot(floorNormal)) < 1e-8
        && res1.projectedDirections[0].z > 0.1,
        "world +X projected cleanly onto sloped ramp plane");
    check(level.cogs.size() == 1u, "one conveyor COG placed");

    // Re-running on the same surface must replace the prior conveyor binding idempotently!
    opts.speed = 3.2;
    const auto res2 = sed::level::levelConveyorAssistant(level, targets, opts);
    check(res2.ok && level.cogs.size() == 1u && res2.replacedCogIndices.size() == 1u,
        "conveyor assistant replaces prior belt binding idempotently");

    const auto rtCheck = sed::level::verifyGeosithAssistantCog(
        level,
        sed::level::GeosithAssistantKind::Conveyor,
        res2.placedCogIndex,
        res2.generatedScriptText);
    check(rtCheck.passed, "conveyor COG passed compileCog (0 warnings) and CogRuntime startup SlideWall");
}

void testWindTunnelAndHazards()
{
    sed::Level level = makeCorridorLevel();

    // Out-of-bounds wind speed refused
    check(!sed::level::levelWindTunnelAssistant(level, std::vector<std::int32_t>{ 0 }, { .direction = { 0, 0, 1 }, .speed = 0.1 }).ok,
        "wind speed < 0.25 refused");
    check(!sed::level::levelWindTunnelAssistant(level, std::vector<std::int32_t>{ 0 }, { .direction = { 0, 0, 1 }, .speed = 150.0 }).ok,
        "wind speed > 100 refused");

    const auto windRes = sed::level::levelWindTunnelAssistant(
        level,
        std::vector<std::int32_t>{ 0 },
        { .direction = { 0.0, 0.0, 2.0 }, .speed = 12.0 });
    check(windRes.ok && nearEq(level.sectors[0].thrust.z, 12.0), "wind tunnel sets 3D sector thrust");
    check(sed::level::verifyGeosithAssistantCog(
        level,
        sed::level::GeosithAssistantKind::WindTunnel,
        windRes.placedCogIndex,
        windRes.generatedScriptText).passed,
        "red_wind.cog passed compileCog (0 warnings) and CogRuntime startup SectorThrust");

    // Test Lava, Acid, and Electricity hazard presets
    {
        sed::Level lavaLvl = makeCorridorLevel();
        const auto lavaRes = sed::level::levelHazardSectorAssistant(
            lavaLvl,
            std::vector<std::int32_t>{ 0 },
            { .kind = sed::level::HazardKind::Lava, .damagePerTick = 15.0, .tickIntervalSec = 0.4 });
        check(lavaRes.ok && (lavaLvl.sectors[0].flags & sed::SECF_Underwater) == 0 && lavaLvl.sectors[0].tint.r > 0.8f,
            "Lava preset is dry with red tint");
        check(sed::level::verifyGeosithAssistantCog(
            lavaLvl, sed::level::GeosithAssistantKind::HazardSector, lavaRes.placedCogIndex, lavaRes.generatedScriptText).passed,
            "Lava red_hazard.cog passed compileCog and CogRuntime periodic tick damage");
    }
    {
        sed::Level acidLvl = makeCorridorLevel();
        const auto acidRes = sed::level::levelHazardSectorAssistant(
            acidLvl,
            std::vector<std::int32_t>{ 0 },
            { .kind = sed::level::HazardKind::Acid, .damagePerTick = 10.0, .tickIntervalSec = 0.4 });
        check(acidRes.ok && (acidLvl.sectors[0].flags & sed::SECF_Underwater) != 0 && acidLvl.sectors[0].tint.g > 0.7f,
            "Acid preset sets SECF_Underwater and yellow-green tint");
        check(sed::level::verifyGeosithAssistantCog(
            acidLvl, sed::level::GeosithAssistantKind::HazardSector, acidRes.placedCogIndex, acidRes.generatedScriptText).passed,
            "Acid red_hazard.cog passed compileCog and CogRuntime periodic tick damage");
    }
    {
        sed::Level elecLvl = makeCorridorLevel();
        const auto elecRes = sed::level::levelHazardSectorAssistant(
            elecLvl,
            std::vector<std::int32_t>{ 0 },
            { .kind = sed::level::HazardKind::Electricity, .damagePerTick = 12.0, .tickIntervalSec = 0.4 });
        check(elecRes.ok, "Electricity preset succeeds");
        const auto elecCheck = sed::level::verifyGeosithAssistantCog(
            elecLvl, sed::level::GeosithAssistantKind::HazardSector, elecRes.placedCogIndex, elecRes.generatedScriptText);
        bool sawZapSound = false;
        for ( const auto& line : elecCheck.timeline )
        {
            if ( line.find("forcefieldhit01.wav") != std::string::npos )
            {
                sawZapSound = true;
                break;
            }
        }
        check(elecCheck.passed && sawZapSound,
            "Electricity red_hazard.cog passed compileCog, damaged player, and triggered lightning FX + sound");
    }
}

void testTeleporterHysteresisNoPingPong()
{
    sed::Level level = makeCorridorLevel();

    // Refuse pads < 0.5 JKU apart
    sed::level::TeleporterAssistantOptions tooClose{};
    tooClose.sectorA = 0;
    tooClose.sectorB = 0;
    tooClose.positionA = { 1.0, 1.0, 0.5 };
    tooClose.positionB = { 1.3, 1.0, 0.5 }; // 0.3 JKU < 0.5 JKU!
    check(!sed::level::levelTeleporterAssistant(level, tooClose).ok,
        "teleporter pads < 0.5 JKU apart refused cleanly");

    // Two-way teleporter pair 4.0 JKU apart
    sed::level::TeleporterAssistantOptions tpOpts{};
    tpOpts.sectorA = 0;
    tpOpts.sectorB = static_cast<std::int32_t>(level.sectors.size() - 1u);
    tpOpts.positionA = { 0.8, 1.0, 0.5 };
    tpOpts.positionB = { 4.8, 1.0, 0.5 };
    tpOpts.twoWay = true;
    tpOpts.triggerRadius = 0.25;
    tpOpts.exitHysteresisRadius = 0.45;

    const auto tpRes = sed::level::levelTeleporterAssistant(level, tpOpts);
    check(tpRes.ok && tpRes.padAThing >= 0 && tpRes.padBThing >= 0, "two-way teleporter assistant succeeds");

    // Standard verifyGeosithAssistantCog check (0 warnings + single transport without ping-pong)
    const auto rtCheck = sed::level::verifyGeosithAssistantCog(
        level,
        sed::level::GeosithAssistantKind::Teleporter,
        tpRes.placedCogIndex,
        tpRes.generatedScriptText);
    check(rtCheck.passed, "red_teleport.cog passed compileCog (0 warnings) and no-ping-pong verification");

    // Full round-trip hysteresis test in CogRuntime:
    // 1) Start at padA -> teleports to padB once and stays locked at padB
    // 2) Step outside exitHysteresisRadius of padB -> unlocks padB
    // 3) Step back onto padB -> teleports back to padA once and stays locked at padA!
    const auto compiled = sed::assets::compileCog(tpRes.generatedScriptName, tpRes.generatedScriptText, sed::assets::CogPreflightTarget::jk);
    const auto schema = sed::assets::parseCogSchema(tpRes.generatedScriptName, tpRes.generatedScriptText);
    const auto bindings = sed::level::placedCogRuntimeBindings(level, tpRes.placedCogIndex, schema);
    sed::assets::CogWorld world = sed::assets::cogWorldFromLevel(level);
    world.things[static_cast<std::size_t>(world.player)].position = { 0.8, 1.0, 0.5 };

    sed::assets::CogRuntime runtime(std::move(world), sed::assets::CogPreflightTarget::jk);
    std::string err{};
    const std::int32_t cIdx = runtime.addCog(compiled, tpRes.generatedScriptName, bindings, err);
    check(cIdx >= 0, "mounted red_teleport.cog in CogRuntime");
    runtime.startup();
    runtime.advance(0.5, 0.05);
    check(nearEq(runtime.world().things[0].position[0], 4.8), "transported from padA to padB without bounce");

    // Simulate player walking outside exitHysteresisRadius (4.8 -> 4.0, dist = 0.8 > 0.45)
    // Use an auxiliary helper script to move the player in-simulation!
    const std::string walkerScript =
        "symbols\nmessage user0\nmessage user1\nint p=-1 local\nint d=0 local\nend\n"
        "code\n"
        "user0:\n p = GetLocalPlayerThing(); d = SetThingPos(p, '4.0 1.0 0.5'); return;\n"
        "user1:\n p = GetLocalPlayerThing(); d = SetThingPos(p, '4.8 1.0 0.5'); return;\n"
        "end\n";
    const auto walkerCompiled = sed::assets::compileCog("walker.cog", walkerScript, sed::assets::CogPreflightTarget::jk);
    const std::int32_t wIdx = runtime.addCog(walkerCompiled, "walker.cog", {}, err);
    (void)runtime.sendMessage(wIdx, "user0");
    runtime.advance(0.15, 0.05); // Unlocks lock_b because dist_b = 0.8 > 0.45!
    check(nearEq(runtime.world().things[0].position[0], 4.0), "player walked clear of padB hysteresis zone");

    (void)runtime.sendMessage(wIdx, "user1"); // Step back onto padB (4.8)
    runtime.advance(0.5, 0.05);
    check(nearEq(runtime.world().things[0].position[0], 0.8),
        "re-entering padB after clearing hysteresis teleports back to padA once without ping-pong");
}

} // namespace

int main()
{
    testDestructibleWallVoronoiAndRuntime();
    testDestructibleWallNames();
    testDestructibleWallAuthoredReferences();
    testDestructibleWallLongPrefix();
    testSlashGrateAssistant();
    testConveyorProjectionAndIdempotence();
    testWindTunnelAndHazards();
    testTeleporterHysteresisNoPingPong();
    return g_failures == 0 ? 0 : 1;
}
