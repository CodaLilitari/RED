#include "sed/level/cog_wiring_overlay.hpp"

#include <cmath>
#include <iostream>
#include <string>
#include <vector>

#include "sed/level.hpp"
#include "sed/level/build.hpp"
#include "sed/level/geometry.hpp"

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

sed::CogValue makeRawCogParam(const std::string& text)
{
    sed::CogValue v{};
    v.type = sed::ValueType::str;
    v.stringValue = text;
    return v;
}

void testCogWiringGraphAndReverseLookup()
{
    sed::Level level{};
    level.kind = sed::ProjectType::JKDF2;
    const sed::Sector cube = sed::level::makeSectorPrimitiveShape(level.kind, sed::level::SectorPrimitive::Cube);
    // Sector 0: [0,0,0]..[4,4,2], center = (2, 2, 1)
    (void)sed::level::levelCreateSectorFromShapeBox(level, cube, { 0.0, 0.0, 0.0 }, { 4.0, 4.0, 2.0 });
    // Sector 1: [6,0,0]..[10,4,2], center = (8, 2, 1)
    (void)sed::level::levelCreateSectorFromShapeBox(level, cube, { 6.0, 0.0, 0.0 }, { 10.0, 4.0, 2.0 });

    // Thing 0: door placed at (4.0, 2.0, 1.0)
    sed::Thing& doorThing = level.newThing();
    doorThing.name = "door3do";
    doorThing.templateName = "door3do";
    doorThing.sector = 0;
    doorThing.x = 4.0;
    doorThing.y = 2.0;
    doorThing.z = 1.0;

    // Pick surface (0, 0) as switch0
    sed::TVector expectedSurfCenter{};
    check(sed::level::surfaceCalcCenter(level.sectors[0], level.sectors[0].surfaces[0], expectedSurfCenter),
        "computed surface (0,0) polygon centroid");
    const std::int32_t globalSwitchSurf = level.getGlobalSurfaceNumber(0, 0);

    // COG 0: 00_door_switch.cog referencing door0=0 (thing), switch0=globalSwitchSurf (surface),
    // room=1 (sector), unused=-1 (null), broken_thing=42 (invalid!)
    sed::Cog& cog0 = level.newCog();
    cog0.name = "00_door_switch.cog";
    cog0.values = {
        makeRawCogParam("0"),
        makeRawCogParam(std::to_string(globalSwitchSurf)),
        makeRawCogParam("1"),
        makeRawCogParam("-1"),
        makeRawCogParam("42"),
        makeRawCogParam("4.5")
    };

    // COG 1: ambient_controller.cog with no spatial targets (only float/int parameters)
    sed::Cog& cog1 = level.newCog();
    cog1.name = "ambient_controller.cog";
    cog1.values = {
        makeRawCogParam("0.75")
    };

    // COG 2: secondary_trigger.cog also wired to door0=0 and switch0=globalSwitchSurf!
    sed::Cog& cog2 = level.newCog();
    cog2.name = "secondary_trigger.cog";
    cog2.values = {
        makeRawCogParam("0"),
        makeRawCogParam(std::to_string(globalSwitchSurf))
    };

    const sed::assets::CogScriptArchive archive{
        {
            "00_door_switch.cog",
            "symbols\n"
            "message startup\n"
            "message activated\n"
            "thing door0 linkid=1 mask=0x405\n"
            "surface switch0 linkid=2 mask=0x448\n"
            "sector room nolink\n"
            "thing unused=-1\n"
            "thing broken_thing\n"
            "flex move_speed=4.0\n"
            "end\n"
            "code\n"
            "startup:\n"
            "return;\n"
            "activated:\n"
            "return;\n"
            "end\n"
        },
        {
            "ambient_controller.cog",
            "symbols\n"
            "message pulse\n"
            "flex volume=1.0\n"
            "end\n"
            "code\n"
            "pulse:\n"
            "return;\n"
            "end\n"
        },
        {
            "secondary_trigger.cog",
            "symbols\n"
            "message crossed\n"
            "thing target_door\n"
            "surface panel_face\n"
            "end\n"
            "code\n"
            "crossed:\n"
            "return;\n"
            "end\n"
        }
    };

    const sed::level::CogWiringGraph graph = sed::level::buildCogWiringGraph(level, { archive });
    check(graph.nodes.size() == 3, "graph contains 3 placed COG nodes");

    // Verify Node 0 (00_door_switch.cog)
    const auto& n0 = graph.nodes[0];
    check(n0.cogIndex == 0 && n0.scriptName == "00_door_switch.cog", "node 0 script identity");
    check(n0.hasSpatialTargets, "node 0 hasSpatialTargets == true");
    check(n0.invalidReferenceCount == 1, "node 0 recorded 1 invalid reference (broken_thing=42)");
    check(n0.messageNames.size() == 2 && n0.messageNames[0] == "startup" && n0.messageNames[1] == "activated",
        "node 0 captured messageNames");

    // Expected hubPosition for node 0 = centroid of door0 (4,2,1), switch0 (expectedSurfCenter), and sector 1 (8,2,1).
    const sed::TVector expectedHub0{
        (4.0 + expectedSurfCenter.x + 8.0) / 3.0,
        (2.0 + expectedSurfCenter.y + 2.0) / 3.0,
        (1.0 + expectedSurfCenter.z + 1.0) / 3.0
    };
    check(n0.hubPosition.Distance(expectedHub0) < 1e-6,
        "node 0 hubPosition equals exact centroid of its 3 resolved spatial targets");

    // Verify Node 1 (ambient_controller.cog — no spatial targets -> (0,0,0))
    const auto& n1 = graph.nodes[1];
    check(!n1.hasSpatialTargets && n1.hubPosition.Length() < 1e-9,
        "node 1 with no spatial targets defaults hubPosition to (0,0,0)");
    check(n1.invalidReferenceCount == 0 && n1.messageNames.size() == 1 && n1.messageNames[0] == "pulse",
        "node 1 metadata clean");

    // Verify Tethers: COG 0 emits 4 tethers (door0, switch0, room, broken_thing; unused=-1 omitted by default),
    // COG 2 emits 2 tethers -> 6 total!
    check(graph.tethers.size() == 6, "6 spatial tethers emitted (unassigned -1 excluded by default)");

    const auto& tDoor = graph.tethers[0];
    check(tDoor.cogIndex == 0 && tDoor.symbolName == "door0"
        && tDoor.targetKind == sed::level::CogReferenceKind::thing && tDoor.targetIndex == 0
        && tDoor.valid && tDoor.eventCandidate && tDoor.linkId == 1 && tDoor.mask == 0x405u,
        "door0 tether carries linkId, mask, eventCandidate, and valid status");
    check(tDoor.startPos.Distance(expectedHub0) < 1e-6
        && tDoor.endPos.Distance(4.0, 2.0, 1.0) < 1e-6,
        "door0 tether spans hubPosition -> Thing position");

    const auto& tSwitch = graph.tethers[1];
    check(tSwitch.symbolName == "switch0"
        && tSwitch.targetKind == sed::level::CogReferenceKind::surface
        && tSwitch.surfaceRef == sed::SurfaceRef{ 0, 0 }
        && tSwitch.valid && tSwitch.linkId == 2 && tSwitch.mask == 0x448u
        && tSwitch.endPos.Distance(expectedSurfCenter) < 1e-6,
        "switch0 tether resolves SurfaceRef(0,0) and polygon centroid");

    const auto& tRoom = graph.tethers[2];
    check(tRoom.symbolName == "room"
        && tRoom.targetKind == sed::level::CogReferenceKind::sector && tRoom.targetIndex == 1
        && tRoom.valid && !tRoom.eventCandidate
        && tRoom.endPos.Distance(8.0, 2.0, 1.0) < 1e-6,
        "room tether resolves Sector 1 bbox center and nolink status");

    const auto& tBroken = graph.tethers[3];
    check(tBroken.symbolName == "broken_thing"
        && tBroken.targetKind == sed::level::CogReferenceKind::thing
        && tBroken.targetIndex == 42 && !tBroken.valid,
        "broken_thing=42 produces invalid tether with targetIndex=42");

    // Reverse lookups: Thing 0 is wired to BOTH COG 0 (door0) and COG 2 (target_door)!
    const auto thingTethers = sed::level::findCogTethersForEntity(level, graph, level.things[0]);
    check(thingTethers.size() == 2
        && thingTethers[0].cogIndex == 0 && thingTethers[0].symbolName == "door0"
        && thingTethers[1].cogIndex == 2 && thingTethers[1].symbolName == "target_door",
        "findCogTethersForEntity(Thing) returns both placed COGs wired to Thing 0");

    // Reverse lookup: Sector 1 is wired to COG 0 (room)
    const auto sectorTethers = sed::level::findCogTethersForEntity(level, graph, level.sectors[1]);
    check(sectorTethers.size() == 1
        && sectorTethers[0].cogIndex == 0 && sectorTethers[0].symbolName == "room",
        "findCogTethersForEntity(Sector) returns COG 0 room binding");

    // Reverse lookup: SurfaceRef{0, 0} is wired to BOTH COG 0 (switch0) and COG 2 (panel_face)!
    const auto surfTethers = sed::level::findCogTethersForEntity(graph, sed::SurfaceRef{ 0, 0 });
    check(surfTethers.size() == 2
        && surfTethers[0].cogIndex == 0 && surfTethers[0].symbolName == "switch0"
        && surfTethers[1].cogIndex == 2 && surfTethers[1].symbolName == "panel_face",
        "findCogTethersForEntity(SurfaceRef) returns both placed COGs wired to Surface (0,0)");
}

void testMultiPageAuditPagination()
{
    // Verify >256 PlacedCogLinkRows paginate cleanly without hitting inspectPlacedCogLinks's 256-row page limit!
    sed::Level level{};
    const sed::Sector cube = sed::level::makeSectorPrimitiveShape(level.kind, sed::level::SectorPrimitive::Cube);
    (void)sed::level::levelCreateSectorFromShapeBox(level, cube, { 0.0, 0.0, 0.0 }, { 2.0, 2.0, 2.0 });

    sed::Thing& target = level.newThing();
    target.x = 1.0; target.y = 1.0; target.z = 1.0;

    // 100 placed instances * 4 rows each (1 instance + 2 messages + 1 parameter) = 400 rows (> 256!)
    for (int i = 0; i < 100; ++i)
    {
        sed::Cog& cog = level.newCog();
        cog.name = "pager_test.cog";
        cog.values = { makeRawCogParam("0") };
    }

    const sed::assets::CogScriptArchive archive{
        {
            "pager_test.cog",
            "symbols\n"
            "message startup\n"
            "message touched\n"
            "thing beacon\n"
            "end\n"
            "code\n"
            "startup: return;\n"
            "touched: return;\n"
            "end\n"
        }
    };

    const auto graph = sed::level::buildCogWiringGraph(level, { archive });
    check(graph.nodes.size() == 100 && graph.tethers.size() == 100,
        "multi-page inspectPlacedCogLinks (>256 rows) builds complete 100-COG wiring graph");
    const auto rev = sed::level::findCogTethersForEntity(
        graph, sed::level::CogReferenceKind::thing, 0);
    check(rev.size() == 100, "all 100 COG tethers reverse-indexed to Thing 0");
}

} // namespace

int main()
{
    testCogWiringGraphAndReverseLookup();
    testMultiPageAuditPagination();
    std::cout << "cog_wiring_overlay tests failures=" << g_failures << '\n';
    return g_failures == 0 ? 0 : 1;
}
