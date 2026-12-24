#include "sed/level/coop_audit.hpp"

#include "sed/level/geometry.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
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

bool near(const double a, const double b, const double eps = 1e-4)
{
    return std::abs(a - b) <= eps;
}

std::int32_t addBoxSector(
    sed::Level& level,
    const double x0,
    const double y0,
    const double z0,
    const double x1,
    const double y1,
    const double z1,
    const std::int32_t sectorFlags = 0)
{
    const std::int32_t secIdx = static_cast<std::int32_t>(level.sectors.size());
    sed::Sector& sec = level.newSector();
    sec.num = secIdx;
    sec.flags = sectorFlags;
    sec.ambient = sed::ColorF{ 0.5f, 0.5f, 0.5f, 1.0f };
    sec.vertices = {
        { x0, y0, z0, 0 },
        { x1, y0, z0, 0 },
        { x1, y1, z0, 0 },
        { x0, y1, z0, 0 },
        { x0, y0, z1, 0 },
        { x1, y0, z1, 0 },
        { x1, y1, z1, 0 },
        { x0, y1, z1, 0 },
    };

    struct FaceDef
    {
        std::array<std::int32_t, 4> verts;
        sed::TVector inwardNormal;
        std::int32_t flags;
    };

    const std::array<FaceDef, 6> faces{ {
        { { 0, 1, 2, 3 }, {  0.0,  0.0,  1.0 }, sed::SF_Floor | sed::SF_Collision }, // 0: bottom (-Z)
        { { 4, 7, 6, 5 }, {  0.0,  0.0, -1.0 }, sed::SF_Collision },                 // 1: top (+Z)
        { { 0, 4, 5, 1 }, {  0.0,  1.0,  0.0 }, sed::SF_Collision },                 // 2: south (-Y)
        { { 2, 6, 7, 3 }, {  0.0, -1.0,  0.0 }, sed::SF_Collision },                 // 3: north (+Y)
        { { 0, 3, 7, 4 }, {  1.0,  0.0,  0.0 }, sed::SF_Collision },                 // 4: west (-X)
        { { 1, 5, 6, 2 }, { -1.0,  0.0,  0.0 }, sed::SF_Collision },                 // 5: east (+X)
    } };

    for ( std::size_t i = 0; i < faces.size(); ++i )
    {
        sed::Surface surf{};
        surf.num = static_cast<std::int32_t>(i);
        surf.geo = 4;
        surf.light = 3;
        surf.tex = 1;
        surf.surfaceFlags = faces[i].flags;
        surf.material = "dflt.mat";
        surf.normal = faces[i].inwardNormal;
        surf.vertices.assign(faces[i].verts.begin(), faces[i].verts.end());
        surf.texVertices = { { 0.0f, 0.0f }, { 1.0f, 0.0f }, { 1.0f, 1.0f }, { 0.0f, 1.0f } };
        sec.addSurface(std::move(surf));
    }
    return secIdx;
}

void adjoinSurfaces(
    sed::Level& level,
    const std::int32_t secA,
    const std::int32_t surfA,
    const std::int32_t secB,
    const std::int32_t surfB,
    const std::int32_t adjoinFlagsAB = sed::SAF_Visible | sed::SAF_Move | sed::SAF_AllowSoundPass,
    const std::int32_t adjoinFlagsBA = sed::SAF_Visible | sed::SAF_Move | sed::SAF_AllowSoundPass)
{
    auto& a = level.sectors[static_cast<std::size_t>(secA)].surfaces[static_cast<std::size_t>(surfA)];
    auto& b = level.sectors[static_cast<std::size_t>(secB)].surfaces[static_cast<std::size_t>(surfB)];
    a.adjoin = sed::SurfaceRef{ secB, surfB };
    b.adjoin = sed::SurfaceRef{ secA, surfA };
    a.adjoinFlags = adjoinFlagsAB;
    b.adjoinFlags = adjoinFlagsBA;
    a.geo = 0;
    b.geo = 0;
    a.surfaceFlags &= ~sed::SF_Collision;
    b.surfaceFlags &= ~sed::SF_Collision;
}

sed::Thing& addThing(
    sed::Level& level,
    const std::string& tpl,
    const std::int32_t sector,
    const double x,
    const double y,
    const double z,
    const std::vector<std::pair<std::string, std::string>>& params = {})
{
    sed::Thing& t = level.newThing();
    t.num = static_cast<std::int32_t>(level.things.size() - 1);
    t.templateName = tpl;
    t.name = tpl;
    t.sector = sector;
    t.x = x;
    t.y = y;
    t.z = z;
    for ( const auto& [k, v] : params )
    {
        t.values.push_back(sed::deserializeTplValue(k, v));
    }
    return t;
}

bool hasIssueCode(const sed::level::CoopAuditReport& report, const std::string& code)
{
    return std::any_of(report.issues.begin(), report.issues.end(),
        [&](const sed::level::CoopIssue& issue) { return issue.code == code; });
}

void testExactEngineFormulas()
{
    using namespace sed::level;
    check(near(computeCoopEnemyHealthScale(1, false), 1.0), "1p hostile scale = 1.0");
    check(near(computeCoopEnemyHealthScale(2, false), 1.2), "2p hostile scale = 1.2");
    check(near(computeCoopEnemyHealthScale(4, false), 1.6), "4p hostile scale = 1.6");
    check(near(computeCoopEnemyHealthScale(8, false), 2.4), "8p hostile scale = 2.4");
    check(near(computeCoopEnemyHealthScale(16, false), 4.0), "16p hostile scale = 4.0");
    check(near(computeCoopEnemyHealthScale(1, true), 1.0), "1p boss scale = 1.0");
    check(near(computeCoopEnemyHealthScale(2, true), 1.5), "2p boss scale = 1.5");
    check(near(computeCoopEnemyHealthScale(4, true), 2.5), "4p boss scale = 2.5");
    check(near(computeCoopEnemyHealthScale(8, true), 4.5), "8p boss scale = 4.5");
    check(near(computeCoopEnemyHealthScale(16, true), 8.5), "16p boss scale = 8.5");
    check(near(computeCoopEnemyHealthScale(64, true), computeCoopEnemyHealthScale(32, true)), "scale clamps at 32p");

    check(isCoopSharedQuestBin(43, false) && isCoopSharedQuestBin(56, true), "quest bins 43..56 shared");
    check(!isCoopSharedQuestBin(42, false) && !isCoopSharedQuestBin(57, false), "quest bin bounds");
    check(isCoopSharedQuestBin(70, false) && isCoopSharedQuestBin(71, true) && isCoopSharedQuestBin(99, true),
        "secrets & stringoffs shared");
    check(isCoopSharedQuestBin(100, false) && isCoopSharedQuestBin(125, false) && isCoopSharedQuestBin(149, false),
        "JK goal bins 100..149 shared");
    check(isCoopSharedQuestBin(119, true) && !isCoopSharedQuestBin(120, true) && !isCoopSharedQuestBin(140, true)
            && isCoopSharedQuestBin(141, true),
        "MotS excludes weapon bins 120..140 from shared goal bins");
    check(!isCoopMotsGoalWeaponCollision(120, false) && isCoopMotsGoalWeaponCollision(120, true)
            && isCoopMotsGoalWeaponCollision(140, true) && !isCoopMotsGoalWeaponCollision(141, true),
        "MotS goal-weapon collision range 120..140 exact");
}

void testEpisodeAndThingFlagHygiene()
{
    sed::Level level{};
    level.kind = sed::ProjectType::JKDF2;
    level.header.gravity = 4.0;
    const auto s0 = addBoxSector(level, 0.0, 0.0, 0.0, 2.0, 2.0, 2.0);
    addThing(level, "walkplayer", s0, 1.0, 1.0, 0.12);
    // Disabled mid-level dev start
    addThing(level, "walkplayer", s0, 1.4, 1.4, 0.12, { { "thingflags", "0x80000" } });
    // Thing filtered in all three difficulties (NOEASY|NOMED|NOHARD = 0x7000)
    addThing(level, "stormtroop", s0, 0.5, 0.5, 0.12, { { "thingflags", "0x7000" }, { "type", "actor" } });

    sed::assets::EpisodeFile mpEp{};
    mpEp.name = "Wrong Type";
    mpEp.type = 2; // MP instead of TYPE 1 SP
    sed::level::CoopAuditOptions opts{};
    opts.episode = mpEp;

    const auto report = sed::level::auditCoopReadiness(level, opts);
    check(report.episodeChecked && !report.episodeTypeValid && report.episodeType == 2,
        "non-TYPE-1 episode flagged invalid for co-op");
    check(hasIssueCode(report, "coopEpisodeNotSinglePlayer"), "coopEpisodeNotSinglePlayer emitted");
    check(report.thingFlags.noEasyCount == 1 && report.thingFlags.noMediumCount == 1
            && report.thingFlags.noHardCount == 1 && report.thingFlags.alwaysFilteredThings.size() == 1,
        "always-filtered NOEASY|NOMED|NOHARD thing detected");
    check(report.thingFlags.disabledPlayerStarts.size() == 1 && report.sharedStarts.disabledDevStartsRelocated == 1,
        "disabled dev player start detected for Start 0 ring relocation");
    check(!report.ready, "non-TYPE-1 episode marks co-op report not ready");
}

void testSharedStartsAndRespawnRing()
{
    // Wide room: Start 0 at center should have all 32 ring slots valid and all 8 respawn offsets safe.
    sed::Level wide{};
    wide.kind = sed::ProjectType::JKDF2;
    wide.header.gravity = 4.0;
    const auto sWide = addBoxSector(wide, 0.0, 0.0, 0.0, 4.0, 4.0, 2.0);
    addThing(wide, "walkplayer", sWide, 2.0, 2.0, 0.12);

    const auto wideReport = sed::level::auditCoopReadiness(wide);
    check(wideReport.sharedStarts.start0Thing == 0 && wideReport.sharedStarts.slots.size() == 32,
        "32 shared starts simulated around Start 0");
    check(wideReport.sharedStarts.placedRingSlots == 31 && wideReport.sharedStarts.collapsedSlots == 0,
        "wide room places all 31 companion slots cleanly on ring");
    check(wideReport.sharedStarts.start0WalkableLedgeClearance >= 1.5,
        "wide room has ample walkable ledge clearance");
    check(!wideReport.respawnProbes.empty() && wideReport.respawnProbes[0].safe
            && wideReport.respawnProbes[0].safeRingOffsets == 8,
        "wide spawn passes all 8 jkCoop_FindSafeRespawnSpot ring points");

    // Cramped alcove next to wall (< 0.30u clearance) AND elevated floating spawn missing 0.20u floor ray!
    sed::Level cramped{};
    cramped.kind = sed::ProjectType::JKDF2;
    cramped.header.gravity = 4.0;
    const auto sCramp = addBoxSector(cramped, 0.0, 0.0, 0.0, 0.36, 0.36, 2.0);
    addThing(cramped, "walkplayer", sCramp, 0.08, 0.08, 0.12);

    const auto crampReport = sed::level::auditCoopReadiness(cramped);
    check(crampReport.sharedStarts.start0WalkableLedgeClearance < 0.30,
        "cramped room detects <0.30u ledge clearance");
    check(hasIssueCode(crampReport, "coopLowLedgeClearance"), "coopLowLedgeClearance emitted");
    check(!crampReport.respawnProbes.empty() && crampReport.respawnProbes[0].wallBlockedOffsets > 0,
        "cramped spawn blocks respawn ring offsets against walls");

    // Floating spawn > 0.20u above floor: fails floor ray dry, passes when SECF_Underwater is set!
    sed::Level airDry{};
    airDry.kind = sed::ProjectType::JKDF2;
    const auto sAir = addBoxSector(airDry, 0.0, 0.0, 0.0, 4.0, 4.0, 4.0, 0);
    addThing(airDry, "walkplayer", sAir, 2.0, 2.0, 2.0); // 2.0u above floor (> 0.20u)
    const auto dryReport = sed::level::auditCoopReadiness(airDry);
    check(!dryReport.respawnProbes.empty() && dryReport.respawnProbes[0].missingFloorOffsets == 8
            && !dryReport.respawnProbes[0].safe,
        "dry spawn >0.20u above floor fails 0.20u downward floor ray on all 8 points");

    sed::Level airWet = airDry;
    airWet.sectors[0].flags |= sed::SECF_Underwater;
    const auto wetReport = sed::level::auditCoopReadiness(airWet);
    check(!wetReport.respawnProbes.empty() && wetReport.respawnProbes[0].underwater
            && wetReport.respawnProbes[0].missingFloorOffsets == 0 && wetReport.respawnProbes[0].safe,
        "underwater sector skips 0.20u downward floor ray matching jkCoop_FindSafeRespawnSpot");
}

void testBossScalingQuestAndMotsWeaponBinCollision()
{
    sed::Level level{};
    level.kind = sed::ProjectType::MOTS;
    level.header.gravity = 4.0;
    const auto s0 = addBoxSector(level, 0.0, 0.0, 0.0, 4.0, 4.0, 2.0);
    addThing(level, "walkplayer", s0, 2.0, 2.0, 0.12);
    addThing(level, "darkjedi_boss", s0, 3.0, 2.0, 0.12,
        { { "type", "actor" }, { "actorflags", "0x200" }, { "health", "300" } });
    addThing(level, "stormtroop", s0, 1.0, 2.0, 0.12,
        { { "type", "actor" }, { "health", "100" } });
    addThing(level, "keyimp", s0, 2.0, 3.0, 0.12, { { "type", "item" }, { "bin", "43" } });

    sed::Cog& goalCog = level.newCog();
    goalCog.name = "mots_goals.cog";

    sed::level::CoopAuditOptions opts{};
    opts.cogSources["mots_goals.cog"] =
        "symbols\nend\ncode\n"
        "entered:\n"
        "  SetGoalFlags(player, 25, 2);\n" // bin 125 -> MotS weapon collision!
        "  SetGoalFlags(player, 1, 2);\n"  // bin 101 -> valid goal complete!
        "  SetInv(player, 43, 1.0);\n"     // bin 43 -> quest key!
        "  Return;\nend\n";

    const auto report = sed::level::auditCoopReadiness(level, opts);
    check(report.checkpoints.bossActors.size() == 1, "SITH_AF_BOSS actor detected");
    if ( !report.checkpoints.bossActors.empty() )
    {
        const auto& b = report.checkpoints.bossActors[0];
        check(near(b.baseHealth, 300.0) && near(b.hp2Players, 450.0) && near(b.hp4Players, 750.0)
                && near(b.hp8Players, 1350.0) && near(b.hp16Players, 2550.0),
            "boss HP scaling exact for 2/4/8/16 players (+50%/extra player)");
    }
    check(report.checkpoints.hostileActors.size() == 1
            && near(report.checkpoints.hostileActors[0].hp4Players, 160.0),
        "normal hostile HP scaling exact (+20%/extra player)");
    check(report.checkpoints.questPickupThings.size() == 1, "quest pickup bin 43 detected");
    check(report.checkpoints.motsWeaponBinCollisions == 1,
        "MotS goal bin 125 (120..140) collision flagged");
    check(hasIssueCode(report, "coopMotsGoalWeaponBinCollision"),
        "coopMotsGoalWeaponBinCollision error emitted");
}

void testSoftlocksFriendlyHazardsAndAutoRepair()
{
    sed::Level level{};
    level.kind = sed::ProjectType::JKDF2;
    level.header.gravity = 4.0;

    // Room 0 (spawn room, wide enough for Start 0 nudge, but Start 0 placed cramped at (0.08, 0.08))
    const auto s0 = addBoxSector(level, 0.0, 0.0, 0.0, 3.0, 3.0, 2.0);
    // Room 1 (deep lethal pit: floor at z = -6.0, connected from s0 east wall? Make upper ledge at z=0..2 dropping into pit z=-6..2)
    const auto sPit = addBoxSector(level, 3.0, 0.0, -6.0, 6.0, 3.0, 2.0);
    adjoinSurfaces(level, s0, 5, sPit, 4); // east of s0 -> west of sPit

    // Cramped Start 0 at corner of s0
    addThing(level, "walkplayer", s0, 0.08, 0.08, 0.12);

    // Friendly civilian (NOTARGET) standing near hostile stormtrooper in s0
    addThing(level, "civilian_npc", s0, 1.5, 1.5, 0.12,
        { { "type", "actor" }, { "actorflags", "0x100000" } });
    addThing(level, "stormtroop", s0, 2.0, 1.5, 0.12,
        { { "type", "actor" }, { "health", "60" } });

    // Elevator with vertical travel and NO call switch COG
    addThing(level, "elev_platform", s0, 1.5, 2.2, 0.12,
        { { "move", "path" }, { "numframes", "2" },
          { "frame", "(1.5/2.2/0.12:0/0/0)" }, { "frame", "(1.5/2.2/1.60:0/0/0)" } });

    // One-way door COG with only 1 surface/switch reference
    sed::Cog& doorCog = level.newCog();
    doorCog.name = "00_door_oneway.cog";
    sed::CogValue doorThingVal{};
    doorThingVal.name = "door0";
    doorThingVal.cogType = sed::CogType::thing;
    doorThingVal.intValue = 3;
    sed::CogValue swVal{};
    swVal.name = "switch0";
    swVal.cogType = sed::CogType::surface;
    swVal.intValue = 0; // only one side trigger!
    doorCog.values = { doorThingVal, swVal };

    const auto before = sed::level::auditCoopReadiness(level);
    check(before.softlocks.untaggedLethalPits.size() == 1
            && before.softlocks.untaggedLethalPits[0].sector == sPit
            && before.softlocks.untaggedLethalPits[0].fallDamage >= 100.0,
        "deep lethal pit missing SITH_SECTOR_FALLDEATH detected");
    check(before.softlocks.friendlyCombatHazards.size() == 1,
        "friendly NOTARGET actor near hostile combat area flagged for -1 kill penalty");
    check(before.softlocks.elevatorsMissingCallSwitch.size() == 1,
        "elevator missing call switch detected");
    check(before.softlocks.oneWayDoorCogs.size() == 1,
        "one-way door without return trigger detected");
    check(before.sharedStarts.start0WalkableLedgeClearance < 0.30,
        "cramped Start 0 detected before repair");

    // Opt-in auto-repair: tags lethal pit with SITH_SECTOR_FALLDEATH (0x40) and nudges Start 0 inside s0!
    sed::level::CoopRepairOptions repairOpts{};
    const auto repaired = sed::level::repairCoopReadiness(level, repairOpts);
    check(repaired.taggedFallDeathSectors.size() == 1 && repaired.taggedFallDeathSectors[0] == sPit,
        "repairCoopReadiness tags verified lethal pit");
    check((level.sectors[static_cast<std::size_t>(sPit)].flags & sed::level::kSithSectorFallDeath) != 0,
        "SITH_SECTOR_FALLDEATH (0x40) applied to lethal pit sector");
    check(repaired.start0Repositioned && repaired.newStart0Clearance >= 0.30
            && repaired.newStart0Clearance > repaired.oldStart0Clearance,
        "repairCoopReadiness widens Start 0 clearance within its sector");
    check(level.things[0].sector == s0
            && sed::level::sectorContainsPoint(level.sectors[static_cast<std::size_t>(s0)],
                level.things[0].x, level.things[0].y, level.things[0].z),
        "repositioned Start 0 stays strictly inside its original sector");
    check(repaired.afterAudit.softlocks.untaggedLethalPits.empty(),
        "no untagged lethal pits remain after repair");

    // Idempotence: running repair again makes zero changes.
    const auto second = sed::level::repairCoopReadiness(level, repairOpts);
    check(second.totalChanges == 0 && !second.start0Repositioned && second.taggedFallDeathSectors.empty(),
        "repairCoopReadiness is idempotent");
}

void testLedgeDropOffUnderwaterPitAndMotsBoundaries()
{
    // Platform [0..2, 0..2, 0..2] next to deep pit [2..4, 0..2, -5..2]; Start 0 near open cliff edge x=1.90
    sed::Level cliff{};
    cliff.kind = sed::ProjectType::JKDF2;
    cliff.header.gravity = 4.0;
    const auto sPlat = addBoxSector(cliff, 0.0, 0.0, 0.0, 2.0, 2.0, 2.0);
    const auto sPit = addBoxSector(cliff, 2.0, 0.0, -5.0, 4.0, 2.0, 2.0);
    adjoinSurfaces(cliff, sPlat, 5, sPit, 4);
    addThing(cliff, "walkplayer", sPlat, 1.90, 1.0, 0.12);

    const auto cliffBefore = sed::level::auditCoopReadiness(cliff);
    check(cliffBefore.sharedStarts.start0WalkableLedgeClearance < 0.30,
        "cliff-edge spawn detects <0.30u walkable ledge clearance even without a wall");
    check(!cliffBefore.respawnProbes.empty() && cliffBefore.respawnProbes[0].missingFloorOffsets > 0,
        "cliff-edge east respawn ring point detects missing 0.20u floor over pit");

    const auto cliffRepaired = sed::level::repairCoopReadiness(cliff);
    check(cliffRepaired.start0Repositioned && cliffRepaired.newStart0Clearance >= 0.30
            && cliff.things[0].x < 1.70,
        "repairCoopReadiness moves Start 0 back from cliff edge into safe interior");

    // Underwater pit is NOT flagged as untagged fall death pit
    sed::Level pool{};
    pool.kind = sed::ProjectType::JKDF2;
    pool.header.gravity = 4.0;
    const auto sTop = addBoxSector(pool, 0.0, 0.0, 0.0, 2.0, 2.0, 2.0);
    const auto sWater = addBoxSector(pool, 2.0, 0.0, -6.0, 4.0, 2.0, 2.0, sed::SECF_Underwater);
    adjoinSurfaces(pool, sTop, 5, sWater, 4);
    addThing(pool, "walkplayer", sTop, 1.0, 1.0, 0.12);
    const auto poolReport = sed::level::auditCoopReadiness(pool);
    check(poolReport.softlocks.untaggedLethalPits.empty(),
        "underwater deep pit is not flagged as untagged fall-death pit");

    // Exact MotS goal-bin boundaries: 119 ok, 120 collision, 140 collision, 141 ok; in JKDF2 all ok!
    sed::Level motsMap{};
    motsMap.kind = sed::ProjectType::MOTS;
    const auto sm = addBoxSector(motsMap, 0.0, 0.0, 0.0, 3.0, 3.0, 2.0);
    addThing(motsMap, "walkplayer", sm, 1.5, 1.5, 0.12);
    addThing(motsMap, "allied_scout", sm, 1.0, 1.5, 0.12, { { "type", "actor" } });
    addThing(motsMap, "stormtroop", sm, 2.0, 1.5, 0.12, { { "type", "actor" } });
    sed::Cog& c = motsMap.newCog();
    c.name = "goals_edge.cog";

    sed::level::CoopAuditOptions opts{};
    sed::assets::EpisodeFile spEp{};
    spEp.type = 1;
    opts.episode = spEp;
    opts.aiAlignments["allied_scout"] = 0.8;
    opts.cogSources["goals_edge.cog"] =
        "symbols\nint gLow=19\nint gHit0 =                   20;\nint gHit1=40\nint gHigh=41\nend\ncode\n"
        "startup:\n"
        "  SetGoalFlags(player, gLow, 2);\n"
        "  SetGoalFlags(player, gHit0, 2);\n"
        "  SetGoalFlags(player, gHit1, 2);\n"
        "  SetGoalFlags(player, gHigh, 2);\n"
        "Return;\nend\n";
    const auto motsRes = sed::level::auditCoopReadiness(motsMap, opts);
    check(motsRes.episodeTypeValid, "TYPE 1 episode validates cleanly");
    check(motsRes.checkpoints.motsWeaponBinCollisions == 2,
        "symbolic MotS goal bins 120 and 140 flagged while 119 and 141 pass");
    check(motsRes.softlocks.friendlyCombatHazards.size() == 1,
        "positive aiAlignment override flags friendly actor in combat area");

    motsMap.kind = sed::ProjectType::JKDF2;
    const auto jkRes = sed::level::auditCoopReadiness(motsMap, opts);
    check(jkRes.checkpoints.motsWeaponBinCollisions == 0,
        "JKDF2 has zero MotS weapon-bin collisions for bins 120 and 140");
}

void testAnchorCloserThanMoveSizeCannotPhaseThroughWall()
{
    // Repro: [-1..1]^3 room with walkplayer 0.02u (< moveSize = 0.05u) from west wall.
    // Both dry and underwater (SECF_Underwater = 0x2) must block all 3 west-pointing
    // ring offsets as solid wall hits and report < 0.30u walkable ledge clearance!
    for ( const bool underwater : { false, true } )
    {
        sed::Level room{};
        room.kind = sed::ProjectType::JKDF2;
        const std::int32_t secFlags = underwater ? sed::SECF_Underwater : 0;
        const auto s0 = addBoxSector(room, -1.0, -1.0, -1.0, 1.0, 1.0, 1.0, secFlags);
        addThing(room, "walkplayer", s0, -0.98, 0.0, -0.88);

        const auto report = sed::level::auditCoopReadiness(room);
        const std::string tag = underwater ? "underwater" : "dry";
        check(!report.respawnProbes.empty(), tag + " <moveSize wall probe present");
        if ( !report.respawnProbes.empty() )
        {
            const auto& probe = report.respawnProbes[0];
            check(probe.wallBlockedOffsets == 3,
                tag + " anchor 0.02u from west wall blocks all 3 west ring offsets (not wall-phased)");
            check(probe.safeRingOffsets == 5,
                tag + " anchor 0.02u from west wall has exactly 5 safe ring offsets");
            check(probe.missingFloorOffsets == 0,
                tag + " anchor 0.02u from west wall hits solid wall instead of blaming missing floor");
            check(probe.minWalkableLedgeClearance < 0.05 && probe.ledgeClearanceLow,
                tag + " anchor 0.02u from west wall reports <0.05u ledge clearance and ledgeClearanceLow=true");
        }
        check(report.sharedStarts.start0WalkableLedgeClearance < 0.05,
            tag + " Start 0 walkable ledge clearance < 0.05u");
        check(hasIssueCode(report, "coopLowLedgeClearance"),
            tag + " emits coopLowLedgeClearance");
    }
}

} // namespace

int main()
{
    testExactEngineFormulas();
    testEpisodeAndThingFlagHygiene();
    testSharedStartsAndRespawnRing();
    testBossScalingQuestAndMotsWeaponBinCollision();
    testSoftlocksFriendlyHazardsAndAutoRepair();
    testLedgeDropOffUnderwaterPitAndMotsBoundaries();
    testAnchorCloserThanMoveSizeCannotPhaseThroughWall();

    if ( g_failures != 0 )
    {
        std::cerr << g_failures << " coop_audit test(s) failed\n";
        return 1;
    }
    std::cout << "coop_audit tests passed\n";
    return 0;
}
