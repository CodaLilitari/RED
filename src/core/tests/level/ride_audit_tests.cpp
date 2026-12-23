#include "sed/assets/tpl.hpp"
#include "sed/level.hpp"
#include "sed/level/build.hpp"
#include "sed/level/cleave.hpp"
#include "sed/level/geometry.hpp"
#include "sed/level/outdoor_windows.hpp"
#include "sed/level/ride_audit.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace
{

using namespace sed;
using namespace sed::level;

int g_failures = 0;

void check(const bool condition, const std::string& message)
{
    if ( !condition )
    {
        ++g_failures;
        std::cerr << "FAIL: " << message << '\n';
    }
}

SurfaceRef faceToward(const Level& level, const std::int32_t sector, const TVector& direction)
{
    const auto& surfaces = level.sectors.at(static_cast<std::size_t>(sector)).surfaces;
    for ( std::size_t i = 0; i < surfaces.size(); ++i )
    {
        if ( surfaces[i].normal.dot(direction) > 0.999 )
        {
            return { sector, static_cast<std::int32_t>(i) };
        }
    }
    throw std::runtime_error("no face in that direction");
}

Surface& at(Level& level, const SurfaceRef ref)
{
    return level.sectors.at(static_cast<std::size_t>(ref.sector)).surfaces.at(static_cast<std::size_t>(ref.surface));
}

const TVector kFloor{ 0.0, 0.0, 1.0 };
const TVector kEast{ -1.0, 0.0, 0.0 }; ///< The wall at the high end of x looks back along -x.
const TVector kWest{ 1.0, 0.0, 0.0 };

std::int32_t addBox(Level& level, const TVector& low, const TVector& high)
{
    static const Sector cube = makeSectorPrimitiveShape(ProjectType::JKDF2, SectorPrimitive::Cube);
    const auto index = levelCreateSectorFromShapeBox(level, cube, low, high);
    for ( Surface& surface : level.sectors.at(static_cast<std::size_t>(index)).surfaces )
    {
        surface.surfaceFlags = SF_Collision;
        surfaceCheckIfFloor(surface);
    }
    return index;
}

/** Joins two boxes and leaves both sides of the doorway free of the collision flag, as the swoop wants. */
void join(Level& level, const std::int32_t a, const std::int32_t b)
{
    if ( !levelAdjoinSectors(level, a, b) )
    {
        throw std::runtime_error("rooms do not meet");
    }
    for ( const std::int32_t sector : { a, b } )
    {
        for ( Surface& surface : level.sectors[static_cast<std::size_t>(sector)].surfaces )
        {
            if ( surface.adjoin )
            {
                surface.surfaceFlags = 0;
                surface.adjoinFlags = SAF_Visible | SAF_Move | SAF_AllowSoundPass;
            }
        }
    }
}

Thing& addThing(Level& level, const std::string& tpl, const std::int32_t sector, const TVector& position)
{
    Thing& thing = level.newThing();
    thing.name = tpl;
    thing.templateName = tpl;
    thing.sector = sector;
    thing.x = position.x;
    thing.y = position.y;
    thing.z = position.z;
    return thing;
}

void addTemplate(Level& level, const std::string& name, const std::vector<std::pair<std::string, std::string>>& values)
{
    std::string line = name + " none";
    for ( const auto& [key, value] : values )
    {
        line += " " + key + "=" + value;
    }
    std::istringstream text(line + "\n");
    const assets::Templates parsed = assets::loadTemplates(text);
    if ( parsed.size() != 1 )
    {
        throw std::runtime_error("template line not understood: " + line);
    }
    level.templates.push_back(*parsed.get(0));
}

/** Four rooms in a ring, four units wide each, with a rider at the start line. */
struct Ring
{
    Level level{};
    std::vector<TVector> route{ { 2.0, 2.0, 0.2 }, { 6.0, 2.0, 0.2 }, { 6.0, 6.0, 0.2 }, { 2.0, 6.0, 0.2 } };
};

Ring makeRing()
{
    Ring out{};
    Level& level = out.level;
    level.kind = ProjectType::JKDF2;
    level.header.version = 1;
    addBox(level, { 0.0, 0.0, 0.0 }, { 4.0, 4.0, 2.0 });
    addBox(level, { 4.0, 0.0, 0.0 }, { 8.0, 4.0, 2.0 });
    addBox(level, { 4.0, 4.0, 0.0 }, { 8.0, 8.0, 2.0 });
    addBox(level, { 0.0, 4.0, 0.0 }, { 4.0, 8.0, 2.0 });
    join(level, 0, 1);
    join(level, 1, 2);
    join(level, 2, 3);
    join(level, 3, 0);
    addTemplate(level, "walkplayer", { { "type", "player" }, { "move", "physics" }, { "physflags", "0x4a4f" } });
    addThing(level, "walkplayer", 0, { 2.0, 2.0, 0.15 });
    return out;
}

const RideFinding* find(const RideAuditReport& report, const std::string_view code)
{
    const auto found = std::find_if(report.findings.begin(), report.findings.end(),
        [code](const RideFinding& finding) { return finding.code == code; });
    return found == report.findings.end() ? nullptr : &*found;
}

std::string codes(const RideAuditReport& report)
{
    std::string out;
    for ( const auto& finding : report.findings )
    {
        out += finding.code + "(" + std::to_string(finding.count) + ") ";
    }
    return out;
}

RideAuditReport audit(const Ring& ring)
{
    RideAuditOptions options{};
    options.route = ring.route;
    return levelAuditRide(ring.level, options);
}

/** The ring with one fault: exactly this finding, and nothing else unless listed in `also`. */
const RideFinding* expectOnly(const Ring& ring, const std::string& code, const RideSeverity severity, const bool rideable,
    const std::string& what, const std::vector<std::string>& also = {})
{
    static RideAuditReport report;
    report = audit(ring);
    const auto* finding = find(report, code);
    check(finding != nullptr, what + ": reports " + code + ", got " + codes(report));
    for ( const auto& other : report.findings )
    {
        check(other.code == code || std::find(also.begin(), also.end(), other.code) != also.end(),
            what + ": also reports " + other.code + ": " + other.message);
    }
    check(report.routeComplete == rideable, what + (rideable ? ": the lap can still be ridden" : ": the lap cannot be ridden"));
    if ( finding )
    {
        check(finding->severity == severity && finding->count > 0 && !finding->examples.empty() && !finding->message.empty(),
            what + ": the finding has its weight, a count, a place and a message");
    }
    return finding;
}

void testSoundRing()
{
    const auto report = audit(makeRing());
    check(report.findings.empty(), "a sound ring has no findings: " + codes(report));
    check(report.routeChecked && report.routeComplete, "its lap can be ridden");
    check(std::abs(report.routeLength - 16.0) < 0.5, "the lap is as long as the ring");
    check(report.reachableSectors == 4 && report.playerStarts == 1, "every room can be reached from the start");
    check(report.routeMinWidth >= 2.0 && report.routeMinHeadroom > 1.9, "it is wide and high enough");
    check(!report.notChecked.empty(), "the report says what it did not look at");

    const auto level = levelAuditRide(makeRing().level);
    check(!level.routeChecked && !level.routeComplete && level.findings.empty(), "without a route only the level is checked");

    // A level in progress has neither starts nor a lap. Every room is judged then.
    Ring bare = makeRing();
    bare.level.things.clear();
    at(bare.level, faceToward(bare.level, 3, kWest)).surfaceFlags = 0;
    const auto unfinished = levelAuditRide(bare.level);
    check(unfinished.reachableSectors == 4 && find(unfinished, "faceWithoutCollision"), "without starts every room is judged");
}

void testLoosePoints()
{
    // Points in opposite rooms only: the way between them leads through the openings.
    Ring ring = makeRing();
    ring.route = { { 2.0, 2.0, 0.2 }, { 6.0, 6.0, 0.2 } };
    const auto report = audit(ring);
    check(report.findings.empty() && report.routeComplete, "the way round a corner is found: " + codes(report));

    ring.route = { { 2.0, 2.0, 0.2 }, { 60.0, 6.0, 0.2 } };
    expectOnly(ring, "routePointOutside", RideSeverity::Error, false, "a point outside the level");
}

void testOpenings()
{
    {
        Ring ring = makeRing();
        at(ring.level, faceToward(ring.level, 0, kEast)).surfaceFlags = SF_Collision;
        const auto* finding = expectOnly(ring, "openingMarkedSolid", RideSeverity::Error, false, "a doorway with the collision flag");
        check(finding && finding->examples.front().sector == 0, "it names the doorway");
    }
    {
        // Away from the lap it only deserves a warning.
        Ring ring = makeRing();
        addBox(ring.level, { -4.0, 0.0, 0.0 }, { 0.0, 4.0, 2.0 });
        join(ring.level, 0, 4);
        at(ring.level, faceToward(ring.level, 0, kWest)).surfaceFlags = SF_Collision;
        expectOnly(ring, "openingMarkedSolid", RideSeverity::Warning, true, "a doorway beside the lap with the collision flag");
    }
    for ( const std::int32_t flags : { SAF_Visible, SAF_Visible | SAF_Move | SAF_NoPlayerMove } )
    {
        Ring ring = makeRing();
        at(ring.level, faceToward(ring.level, 0, kEast)).adjoinFlags = flags;
        expectOnly(ring, "openingClosed", RideSeverity::Error, false, "a doorway players cannot pass", { "oneWayOpening" });
    }
    {
        Ring ring = makeRing();
        ring.level.sectors[1].flags |= SECF_Underwater;
        expectOnly(ring, "openingUnderwater", RideSeverity::Error, false, "a flooded room on the lap");
    }
    {
        Ring ring = makeRing();
        at(ring.level, faceToward(ring.level, 1, kWest)).adjoinFlags = SAF_Visible;
        expectOnly(ring, "oneWayOpening", RideSeverity::Advisory, true, "a doorway that closes behind the rider");
    }
    {
        Ring ring = makeRing();
        const auto gone = addBox(ring.level, { 20.0, 0.0, 0.0 }, { 24.0, 4.0, 2.0 });
        ring.route.push_back({ 22.0, 2.0, 0.2 });
        check(gone == 4, "fixture island");
        expectOnly(ring, "noWay", RideSeverity::Error, false, "a point on an island");
    }
}

void testRoughWalls()
{
    // Saved coordinates are rounded, so the pieces of one wall lie in slightly different planes. A sliver of wall that
    // leans a hair into the room must not hide the doorway beside it.
    Ring ring = makeRing();
    Sector& room = ring.level.sectors[0];
    const SurfaceRef door = faceToward(ring.level, 0, kEast);
    Surface sliver = at(ring.level, door);
    sliver.adjoin.reset();
    sliver.adjoinFlags = 0;
    sliver.surfaceFlags = SF_Collision;
    sliver.vertices = { room.newVertex(3.9995, 0.0, 1.9), room.newVertex(3.9995, 0.0, 2.0), room.newVertex(3.9995, 0.1, 2.0) };
    sliver.texVertices.resize(3);
    sliver.normal = surfaceCalcNormalNewell(room, sliver);
    if ( sliver.normal.x > 0.0 )
    {
        std::swap(sliver.vertices[0], sliver.vertices[1]);
        sliver.normal = surfaceCalcNormalNewell(room, sliver);
    }
    room.surfaces.push_back(sliver);
    const auto report = audit(ring);
    check(report.findings.empty() && report.routeComplete, "a doorway beside a rough piece of wall stays open: " + codes(report));
}

void testGround()
{
    {
        Ring ring = makeRing();
        at(ring.level, faceToward(ring.level, 2, kFloor)).surfaceFlags = SF_Collision;
        expectOnly(ring, "floorNotMarked", RideSeverity::Warning, true, "level ground without the floor flag");
    }
    for ( const bool uphill : { true, false } )
    {
        // One room whose ground rises toward +x. Without the floor flag the swoop goes down it but not up.
        Ring ramp = makeRing();
        ramp.level.sectors.clear();
        addBox(ramp.level, { 0.0, 0.0, 0.0 }, { 8.0, 4.0, 4.0 });
        Sector& room = ramp.level.sectors.front();
        for ( Vertex& vertex : room.vertices )
        {
            vertex.z += vertex.x > 4.0 && vertex.z < 1.0 ? 2.0 : 0.0;
        }
        for ( Surface& surface : room.surfaces )
        {
            surface.normal = surfaceCalcNormalNewell(room, surface);
            surface.surfaceFlags = SF_Collision;
        }
        ramp.route = { { 1.0, 2.0, 0.5 }, { 7.0, 2.0, 2.0 } };
        if ( !uphill )
        {
            std::swap(ramp.route.front(), ramp.route.back());
        }
        RideAuditOptions options{};
        options.route = ramp.route;
        options.closed = false;
        const auto report = levelAuditRide(ramp.level, options);
        const auto* finding = find(report, "floorNotMarked");
        check(finding && finding->severity == (uphill ? RideSeverity::Error : RideSeverity::Warning) && report.routeComplete != uphill,
            uphill ? "a climb without the floor flag cannot be ridden" : "the same slope can be ridden down");
    }
    {
        Ring ring = makeRing();
        at(ring.level, faceToward(ring.level, 2, kFloor)).surfaceFlags = SF_Floor;
        expectOnly(ring, "faceWithoutCollision", RideSeverity::Error, false, "a floor without the collision flag");
    }
    {
        // A wall without collision beside the lap: riders fall out of the level there, and the swoop's probe can crash.
        Ring ring = makeRing();
        at(ring.level, faceToward(ring.level, 0, kWest)).surfaceFlags = 0;
        expectOnly(ring, "faceWithoutCollision", RideSeverity::Error, true, "a wall without the collision flag");
    }
    {
        // Swoops stay out of the water, and nobody walks on its bed. A hole in it still lets swimmers out.
        Ring ring = makeRing();
        addBox(ring.level, { 0.0, 0.0, -2.0 }, { 4.0, 4.0, 0.0 });
        join(ring.level, 0, 4);
        ring.level.sectors[4].flags |= SECF_Underwater;
        at(ring.level, faceToward(ring.level, 4, kFloor)).surfaceFlags = SF_Collision;
        at(ring.level, faceToward(ring.level, 4, { 0.0, 0.0, -1.0 })).surfaceFlags = SF_Collision;
        check(audit(ring).findings.empty(), "a sea bed needs no floor flag: " + codes(audit(ring)));
        at(ring.level, faceToward(ring.level, 4, kWest)).surfaceFlags = 0;
        expectOnly(ring, "faceWithoutCollision", RideSeverity::Error, true, "a hole under water");
    }
    {
        // Where nobody can go it does not matter.
        Ring ring = makeRing();
        addBox(ring.level, { 20.0, 0.0, 0.0 }, { 24.0, 4.0, 2.0 });
        at(ring.level, faceToward(ring.level, 4, kWest)).surfaceFlags = 0;
        check(audit(ring).findings.empty(), "a sealed room is left alone");
    }
}

/** The ring again, with room 2 replaced by a room whose floor or ceiling lies elsewhere. */
Ring makeRingWith(const double floor, const double ceiling)
{
    Ring out = makeRing();
    Level level{};
    level.kind = out.level.kind;
    level.header.version = 1;
    level.templates = out.level.templates;
    addBox(level, { 0.0, 0.0, 0.0 }, { 4.0, 4.0, 2.0 });
    addBox(level, { 4.0, 0.0, 0.0 }, { 8.0, 4.0, 2.0 });
    addBox(level, { 4.0, 4.0, floor }, { 8.0, 8.0, ceiling });
    addBox(level, { 0.0, 4.0, 0.0 }, { 4.0, 8.0, 2.0 });
    join(level, 0, 1);
    join(level, 3, 0);
    for ( const auto& [room, direction] : { std::pair<std::int32_t, TVector>{ 1, { 0.0, -1.0, 0.0 } }, { 3, kEast } } )
    {
        // Connect cuts the doorway to the part both rooms share.
        const auto far = room == 1 ? faceToward(level, 2, { 0.0, 1.0, 0.0 }) : faceToward(level, 2, kWest);
        if ( !levelConnectSurfaces(level, faceToward(level, room, direction), far) )
        {
            throw std::runtime_error("rooms cannot be connected");
        }
    }
    for ( auto& sector : level.sectors )
    {
        for ( Surface& surface : sector.surfaces )
        {
            surface.surfaceFlags = surface.adjoin ? 0 : SF_Collision;
            surface.adjoinFlags = surface.adjoin ? SAF_Visible | SAF_Move | SAF_AllowSoundPass : surface.adjoinFlags;
            if ( !surface.adjoin )
            {
                surfaceCheckIfFloor(surface);
            }
        }
    }
    addThing(level, "walkplayer", 0, { 2.0, 2.0, 0.15 });
    out.level = std::move(level);
    out.route[2].z = floor + 0.2;
    return out;
}

void testHeights()
{
    check(audit(makeRingWith(0.1, 2.0)).findings.empty(), "a low step is no fault: " + codes(audit(makeRingWith(0.1, 2.0))));
    expectOnly(makeRingWith(0.5, 2.0), "ledge", RideSeverity::Error, false, "a step higher than the bike climbs");
    const auto* low = expectOnly(makeRingWith(0.0, 0.3), "lowCeiling", RideSeverity::Error, false, "a ceiling lower than the rider");
    check(low && low->count == 1, "a low room counts once, however many steps lead through it");
    Ring drop = makeRingWith(-6.0, 2.0);
    expectOnly(drop, "ledge", RideSeverity::Error, false, "a pit the bike cannot climb out of", { "bigDrop" });
}

/** Joins two rooms through the part of their walls that both share, and marks every face as a road needs it. */
void joinWalls(Level& level, const SurfaceRef a, const SurfaceRef b)
{
    if ( !levelConnectSurfaces(level, a, b) )
    {
        throw std::runtime_error("rooms cannot be connected");
    }
}

void markRoad(Level& level)
{
    for ( auto& sector : level.sectors )
    {
        for ( Surface& surface : sector.surfaces )
        {
            surface.surfaceFlags = surface.adjoin ? 0 : SF_Collision;
            surface.adjoinFlags = surface.adjoin ? SAF_Visible | SAF_Move | SAF_AllowSoundPass : 0;
            if ( !surface.adjoin )
            {
                surfaceCheckIfFloor(surface);
            }
        }
    }
}

/** A straight road with a gap from x = 4 to x = 4 + `length`, whose far side lies at `landing`. */
RideAuditReport auditGap(const double length, const double landing, const int pointsBetween = 0)
{
    Ring road = makeRing();
    road.level.sectors.clear();
    const double far = 4.0 + length;
    addBox(road.level, { 0.0, 0.0, 0.0 }, { 4.0, 4.0, 3.0 });
    addBox(road.level, { 4.0, 0.0, -1.0 }, { far, 4.0, 3.0 });
    addBox(road.level, { far, 0.0, landing }, { far + 4.0, 4.0, 3.0 });
    joinWalls(road.level, faceToward(road.level, 0, kEast), faceToward(road.level, 1, kWest));
    joinWalls(road.level, faceToward(road.level, 1, kEast), faceToward(road.level, 2, kWest));
    markRoad(road.level);
    RideAuditOptions options{};
    for ( int i = 0; i <= pointsBetween + 1; ++i )
    {
        const double x = 1.0 + (far + 2.0) * i / (pointsBetween + 1);
        options.route.push_back({ x, 2.0, x < far ? 0.2 : landing + 0.2 });
    }
    options.closed = false;
    return levelAuditRide(road.level, options);
}

void testJumps()
{
    {
        const auto report = auditGap(3.0, -0.2);
        const auto* jump = find(report, "jump");
        check(jump && jump->severity == RideSeverity::Warning && jump->count == 1 && report.findings.size() == 1 && report.routeComplete,
            "a gap with a lower far side is a jump, not a fault: " + codes(report));
        check(jump && std::abs(jump->examples.front().position.x - 7.0) < 0.3, "it names the landing");
    }
    {
        const auto report = auditGap(3.0, -0.2, 11);
        check(find(report, "jump") && report.findings.size() == 1 && report.routeComplete,
            "a jump stays one when the route has points in the air: " + codes(report));
    }
    {
        const auto report = auditGap(3.0, 0.6);
        check(find(report, "ledge") && !find(report, "jump") && !report.routeComplete,
            "a far side above the take-off cannot be landed on: " + codes(report));
    }
    {
        const auto report = auditGap(20.0, -0.2);
        check(find(report, "ledge") && !find(report, "jump") && !report.routeComplete, "no swoop flies this far: " + codes(report));
    }
    {
        // The gap as a room of its own below the road. The far wall is in the pit, and the way over it in the room above.
        Ring road = makeRing();
        road.level.sectors.clear();
        addBox(road.level, { 0.0, 0.0, 0.0 }, { 4.0, 4.0, 3.0 });
        addBox(road.level, { 4.0, 0.0, 0.0 }, { 7.0, 4.0, 3.0 });
        addBox(road.level, { 7.0, 0.0, 0.0 }, { 11.0, 4.0, 3.0 });
        addBox(road.level, { 4.0, 0.0, -1.5 }, { 7.0, 4.0, 0.0 });
        join(road.level, 0, 1);
        join(road.level, 1, 2);
        join(road.level, 1, 3);
        // The pit's walls come in two pieces, one above the other.
        check(levelCleaveSurface(road.level, faceToward(road.level, 3, kEast), { 0.0, 0.0, 1.0 }, 7.0, 0.0, -0.7), "fixture wall is cut");
        markRoad(road.level);
        RideAuditOptions options{};
        options.route = { { 1.0, 2.0, 0.2 }, { 10.0, 2.0, 0.2 } };
        options.closed = false;
        const auto report = levelAuditRide(road.level, options);
        check(find(report, "jump") && report.findings.size() == 1 && report.routeComplete, "a pit under the road: " + codes(report));
    }
}

void testSteepGround()
{
    // Down a slope of 76 degrees, which the swoop takes for a wall.
    Ring road = makeRing();
    Level& level = road.level;
    level.sectors.clear();
    addBox(level, { 0.0, 0.0, 4.0 }, { 4.0, 4.0, 6.0 });
    addBox(level, { 4.0, 0.0, 0.0 }, { 5.0, 4.0, 6.0 });
    addBox(level, { 5.0, 0.0, 0.0 }, { 9.0, 4.0, 6.0 });
    for ( Vertex& vertex : level.sectors[1].vertices )
    {
        vertex.z = vertex.x < 4.5 && vertex.z < 1.0 ? 4.0 : vertex.z;
    }
    for ( Surface& surface : level.sectors[1].surfaces )
    {
        surface.normal = surfaceCalcNormalNewell(level.sectors[1], surface);
    }
    join(level, 0, 1);
    join(level, 1, 2);
    markRoad(level);
    level.things.front().z = 4.15;
    RideAuditOptions options{};
    options.route = { { 1.0, 2.0, 4.2 }, { 8.0, 2.0, 0.2 } };
    options.closed = false;
    const auto report = levelAuditRide(level, options);
    const auto* steep = find(report, "groundTooSteep");
    check(steep && steep->severity == RideSeverity::Error && steep->examples.front().sector == 1 && !report.routeComplete,
        "ground too steep to ride: " + codes(report));
}

void testLayers()
{
    // Old levels cut the road surface out of the room as a layer of its own, lower than the bike's ride height.
    Ring ring = makeRing();
    const std::vector<std::pair<TVector, TVector>> places{ { { 0.0, 0.0, -0.05 }, { 4.0, 4.0, 0.0 } },
        { { 4.0, 0.0, -0.05 }, { 8.0, 4.0, 0.0 } }, { { 4.0, 4.0, -0.05 }, { 8.0, 8.0, 0.0 } },
        { { 0.0, 4.0, -0.05 }, { 4.0, 8.0, 0.0 } } };
    for ( std::size_t i = 0; i < places.size(); ++i )
    {
        const auto layer = addBox(ring.level, places[i].first, places[i].second);
        join(ring.level, static_cast<std::int32_t>(i), layer);
    }
    addTemplate(ring.level, "swoop0", { { "type", "cog" }, { "collide", "3" } });
    addThing(ring.level, "swoop0", 4, { 3.0, 2.0, -0.02 });
    RideAuditOptions options{};
    options.route = ring.route;
    options.vehicles = { 1 };
    // Inside so thin a layer the bike lies too low for a rider. Here only the walls around it matter.
    options.vehicle.mountTolerance = 0.1;
    const auto report = levelAuditRide(ring.level, options);
    check(report.findings.empty() && report.routeComplete, "a road in thin layers: " + codes(report));
    check(report.routeMinHeadroom > 2.0 && report.routeMinWidth > 2.0, "height and width are those of both rooms together");
}

void testWidth()
{
    Ring ring = makeRing();
    // A side passage 0.2 wide, with a point at its far end.
    addBox(ring.level, { -4.0, 1.9, 0.0 }, { 0.0, 2.1, 2.0 });
    if ( !levelConnectSurfaces(ring.level, faceToward(ring.level, 0, kWest), faceToward(ring.level, 4, kEast)) )
    {
        throw std::runtime_error("passage cannot be connected");
    }
    for ( auto& sector : ring.level.sectors )
    {
        for ( Surface& surface : sector.surfaces )
        {
            surface.surfaceFlags = surface.adjoin ? 0 : surface.surfaceFlags | SF_Collision;
            surface.adjoinFlags = surface.adjoin ? SAF_Visible | SAF_Move : 0;
        }
    }
    ring.route.push_back({ -3.0, 2.0, 0.2 });
    expectOnly(ring, "tooNarrow", RideSeverity::Error, false, "a passage narrower than the bike");
}

void testRiders()
{
    {
        Ring ring = makeRing();
        ring.level.templates.clear();
        addTemplate(ring.level, "walkplayer", { { "type", "player" }, { "physflags", "0x4a0f" } });
        const auto* finding = expectOnly(ring, "riderCannotMount", RideSeverity::Error, true, "a player without the needed physics flag");
        check(finding && finding->message.find("0x40") != std::string::npos, "it names the missing flag");
    }
    {
        Ring ring = makeRing();
        ring.level.things.front().z = 40.0;
        expectOnly(ring, "startOutside", RideSeverity::Error, true, "a player start outside the level");
    }
    {
        Ring ring = makeRing();
        ring.level.templates.clear();
        const auto report = audit(ring);
        check(!find(report, "riderCannotMount")
                && std::any_of(report.notChecked.begin(), report.notChecked.end(),
                    [](const std::string& text) { return text.find("walkplayer") != std::string::npos; }),
            "an unknown player template is said to be unchecked, not faulty");
        std::istringstream text("walkplayer none type=player physflags=0x4a4f\n");
        const assets::Templates game = assets::loadTemplates(text);
        RideAuditOptions options{};
        options.templates = &game;
        check(levelAuditRide(ring.level, options).findings.empty(), "the game's own templates fill the gap");
    }
}

void testVehicles()
{
    const auto withBike = [](const TVector& position, const std::int32_t sector, const bool named, const RideVehicle& size = {})
    {
        Ring ring = makeRing();
        addTemplate(ring.level, "swoop0", { { "type", "cog" }, { "collide", "3" } });
        addThing(ring.level, "swoop0", sector, position);
        RideAuditOptions options{};
        options.route = ring.route;
        options.vehicle = size;
        if ( named )
        {
            options.vehicles = { 1 };
        }
        else
        {
            Cog cog{};
            cog.name = "swp_ride.cog";
            CogValue bike{};
            bike.name = "bike0";
            bike.type = ValueType::ptr;
            bike.cogType = CogType::thing;
            bike.intValue = 1;
            cog.values.push_back(bike);
            ring.level.cogs.push_back(cog);
        }
        return levelAuditRide(ring.level, options);
    };
    for ( const bool named : { true, false } )
    {
        const auto sound = withBike({ 3.0, 2.0, 0.1 }, 0, named);
        check(sound.vehicles == 1 && sound.findings.empty(), "a bike in the open is fine: " + codes(sound));
    }
    const auto wall = withBike({ 0.05, 2.0, 0.1 }, 0, true);
    check(find(wall, "vehicleInWall") && find(wall, "vehicleInWall")->examples.front().thing == 1, "a bike parked in a wall: " + codes(wall));
    {
        // Ahead of the bike the ground rises at 45 degrees. The swoop rides up that; it is no wall.
        Ring slope = makeRing();
        slope.level.sectors.clear();
        addBox(slope.level, { 0.0, 0.0, 0.0 }, { 4.0, 4.0, 4.0 });
        addBox(slope.level, { 0.0, 4.0, 0.0 }, { 4.0, 6.0, 4.0 });
        Sector& bank = slope.level.sectors[1];
        for ( Vertex& vertex : bank.vertices )
        {
            vertex.z = vertex.y > 5.0 && vertex.z < 1.0 ? 2.0 : vertex.z;
        }
        for ( Surface& surface : bank.surfaces )
        {
            surface.normal = surfaceCalcNormalNewell(bank, surface);
        }
        join(slope.level, 0, 1);
        markRoad(slope.level);
        addTemplate(slope.level, "swoop0", { { "type", "cog" }, { "collide", "3" } });
        addThing(slope.level, "swoop0", 0, { 2.0, 3.9, 0.1 });
        RideAuditOptions options{};
        options.vehicles = { 1 };
        const auto report = levelAuditRide(slope.level, options);
        check(report.findings.empty(), "a bike at the foot of a slope: " + codes(report));
    }
    // A standing rider's middle is 0.12 above the ground, and the swoop takes him only when it is level with him.
    for ( const double height : { 0.02, 0.3 } )
    {
        const auto tilted = withBike({ 3.0, 2.0, height }, 0, true);
        check(find(tilted, "vehicleNotLevel") && tilted.findings.size() == 1
                && find(tilted, "vehicleNotLevel")->message.find("0.08 to 0.16") != std::string::npos,
            "a bike too low or too high to mount: " + codes(tilted));
    }
    check(withBike({ 3.0, 2.0, 0.15 }, 0, true).findings.empty(), "a bike a little higher than its rider is fine");
    RideVehicle patient{};
    patient.mountTolerance = 0.22;
    check(withBike({ 3.0, 2.0, 0.3 }, 0, true, patient).findings.empty(), "other scripts may take a rider from further below");
    const auto air = withBike({ 3.0, 2.0, 1.5 }, 0, true);
    check(find(air, "vehicleOffGround"), "a bike in the air: " + codes(air));
    const auto lost = withBike({ 3.0, 2.0, 30.0 }, 0, true);
    check(find(lost, "vehicleOutside"), "a bike outside the level: " + codes(lost));
}

void testThings()
{
    {
        Ring ring = makeRing();
        addThing(ring.level, "nosuchthing", 1, { 6.0, 1.0, 0.1 });
        assets::Templates game;
        std::istringstream text("walkplayer none type=player physflags=0x4a4f\n");
        game = assets::loadTemplates(text);
        RideAuditOptions options{};
        options.route = ring.route;
        options.templates = &game;
        const auto report = levelAuditRide(ring.level, options);
        check(find(report, "templateMissing") && find(report, "templateMissing")->severity == RideSeverity::Warning,
            "a thing without a template: " + codes(report));
    }
    {
        Ring ring = makeRing();
        addTemplate(ring.level, "post", { { "type", "cog" }, { "collide", "1" }, { "movesize", "0.3" }, { "size", "0.3" } });
        addThing(ring.level, "post", 1, { 6.0, 2.1, 0.3 });
        expectOnly(ring, "thingInTheWay", RideSeverity::Warning, true, "a solid post on the lap");
        ring.level.things.back().x = 7.6;
        ring.level.things.back().y = 0.4;
        check(audit(ring).findings.empty(), "a post in the corner is not in the way");
    }
}

void testOutdoors()
{
    // Windows onto an outdoor sector are walls to a rider, and the outdoor sector itself is out of reach.
    Ring ring = makeRing();
    OutdoorSectorOptions options{};
    options.minCorner = { -40.0, -40.0, -20.0 };
    options.maxCorner = { 40.0, 40.0, 40.0 };
    const auto outdoors = levelAddOutdoorSector(ring.level, options);
    const std::vector<std::int32_t> rooms{ 0, 1, 2, 3 };
    const auto faces = levelOutdoorWindowCandidates(ring.level, outdoors.sector, rooms, { .sides = true, .top = true });
    check(levelOpenOutdoorWindows(ring.level, outdoors.sector, faces).ok, "fixture windows open");
    at(ring.level, faceToward(ring.level, outdoors.sector, kEast)).surfaceFlags = 0;
    const auto report = audit(ring);
    check(report.findings.empty() && report.routeComplete, "a road with open sides is sound: " + codes(report));
    check(report.reachableSectors == 4, "nobody can ride outdoors");

    // A house of its own that looks into the same outdoor room is still out of reach.
    Ring house = ring;
    const auto island = addBox(house.level, { 20.0, 0.0, 0.0 }, { 24.0, 4.0, 2.0 });
    const std::vector<std::int32_t> islands{ island };
    const auto views = levelOutdoorWindowCandidates(house.level, outdoors.sector, islands, { .sides = true, .top = false });
    check(levelOpenOutdoorWindows(house.level, outdoors.sector, views).ok, "fixture house has windows");
    house.route.push_back({ 22.0, 2.0, 0.2 });
    expectOnly(house, "noWay", RideSeverity::Error, false, "a house that is only seen");

    at(ring.level, faces.front()).adjoinFlags = SAF_Visible | SAF_Move;
    const auto leak = audit(ring);
    check(find(leak, "windowLetsPlayersOut") && find(leak, "windowLetsPlayersOut")->severity == RideSeverity::Error,
        "a window that players can fall through: " + codes(leak));
}

void testCrowdedRooms()
{
    // The swoop looks at sixteen rooms around it. A road in slices thinner than that hides its own walls.
    Level level{};
    level.kind = ProjectType::JKDF2;
    level.header.version = 1;
    for ( int i = 0; i < 40; ++i )
    {
        addBox(level, { 0.1 * i, 0.0, 0.0 }, { 0.1 * i + 0.1, 4.0, 2.0 });
        if ( i > 0 )
        {
            join(level, i - 1, i);
        }
    }
    addTemplate(level, "walkplayer", { { "type", "player" }, { "physflags", "0x4a4f" } });
    addThing(level, "walkplayer", 0, { 0.05, 2.0, 0.15 });
    RideAuditOptions options{};
    options.route = { { 0.05, 2.0, 0.2 }, { 3.95, 2.0, 0.2 } };
    options.closed = false;
    const auto report = levelAuditRide(level, options);
    const auto* crowded = find(report, "tooManyRooms");
    check(crowded && crowded->severity == RideSeverity::Advisory, "slices thinner than the swoop's reach: " + codes(report));
    check(crowded && crowded->examples.front().sector >= 0, "it names a room");
    check(report.routeComplete && std::abs(report.routeLength - 3.9) < 0.1, "an open route ends at its last point");
}

void testExamplesAreLimited()
{
    Ring ring = makeRing();
    for ( auto& sector : ring.level.sectors )
    {
        for ( Surface& surface : sector.surfaces )
        {
            surface.surfaceFlags &= surface.normal.z < -0.5 ? 0 : ~0;
        }
    }
    RideAuditOptions options{};
    options.route = ring.route;
    options.maxExamples = 2;
    const auto report = levelAuditRide(ring.level, options);
    const auto* finding = find(report, "faceWithoutCollision");
    check(finding && finding->count == 4 && finding->examples.size() == 2, "the count is whole and the list is short");
    check(report.errorCount == 1 && report.warningCount == 0 && report.advisoryCount == 0, "findings are counted by weight");
}

void testDamagedLevel()
{
    Ring ring = makeRing();
    at(ring.level, faceToward(ring.level, 0, kEast)).adjoin = SurfaceRef{ 99, 0 };
    ring.level.things.front().sector = 77;
    ring.level.sectors[3].surfaces[0].vertices = { 0, 1000, -4 };
    ring.level.sectors[2].surfaces[1].vertices.clear();
    (void)audit(ring);
    Level empty{};
    empty.kind = ProjectType::JKDF2;
    RideAuditOptions options{};
    options.route = { { 0.0, 0.0, 0.0 }, { std::nan(""), 0.0, 0.0 } };
    options.vehicles = { 5, -1 };
    check(!levelAuditRide(empty, options).routeComplete, "damaged input is survived");
}

void run(const char* const name, void (*scenario)())
{
    try
    {
        scenario();
    }
    catch ( const std::exception& error )
    {
        check(false, std::string(name) + ": " + error.what());
    }
}

} // namespace

int main()
{
    run("sound ring", testSoundRing);
    run("loose points", testLoosePoints);
    run("openings", testOpenings);
    run("rough walls", testRoughWalls);
    run("ground", testGround);
    run("heights", testHeights);
    run("jumps", testJumps);
    run("steep ground", testSteepGround);
    run("layers", testLayers);
    run("width", testWidth);
    run("riders", testRiders);
    run("vehicles", testVehicles);
    run("things", testThings);
    run("outdoors", testOutdoors);
    run("crowded rooms", testCrowdedRooms);
    run("limited examples", testExamplesAreLimited);
    run("damaged level", testDamagedLevel);
    std::cout << "ride audit tests failures=" << g_failures << '\n';
    return g_failures == 0 ? 0 : 1;
}
