#include "sed/geometry.hpp"
#include "sed/level.hpp"
#include "sed/level/build.hpp"
#include "sed/level/geometry.hpp"
#include "sed/level/outdoor_windows.hpp"
#include "sed/level/ride_audit.hpp"
#include "sed/level/road_builder.hpp"
#include "sed/level/sector_carve_tools.hpp"
#include "sed/level/shared_openings.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <iostream>
#include <iterator>
#include <limits>
#include <map>
#include <numbers>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace
{

using sed::Level;
using sed::Sector;
using sed::Surface;
using sed::SurfaceRef;
using sed::TVector;
using sed::level::RoadKnot;
using sed::level::RoadOptions;
using sed::level::RoadProfile;
using sed::level::RoadResult;
using sed::level::RoadStation;
using sed::level::RoadStyle;
using sed::level::RoadThing;

int g_failures = 0;

void check(const bool condition, const std::string& message)
{
    if ( !condition )
    {
        ++g_failures;
        std::cerr << "FAIL: " << message << '\n';
    }
}

bool near(const double a, const double b, const double tolerance = 1e-6)
{
    return std::abs(a - b) <= tolerance;
}

Level emptyLevel()
{
    Level level{};
    level.kind = sed::ProjectType::JKDF2;
    level.header.version = 1;
    level.uvCoordinateSpace = sed::UvCoordinateSpace::TexturePixels;
    level.colormaps = { "dflt.cmp" };
    level.masterCMP = "dflt.cmp";
    return level;
}

const Sector& room(const Level& level, const std::int32_t index)
{
    return level.sectors.at(static_cast<std::size_t>(index));
}

const Surface& face(const Level& level, const SurfaceRef ref)
{
    return room(level, ref.sector).surfaces.at(static_cast<std::size_t>(ref.surface));
}

TVector corner(const Sector& sector, const Surface& surface, const std::size_t i)
{
    const auto& v = sector.vertices.at(static_cast<std::size_t>(surface.vertices.at(i)));
    return { v.x, v.y, v.z };
}

RoadKnot knot(const double x, const double y, const double z = 0.0)
{
    RoadKnot out{};
    out.position = { x, y, z };
    return out;
}

RoadStyle dressed(const std::string& name)
{
    RoadStyle style{};
    style.floor.material = name + "_floor.mat";
    style.walls.material = name + "_wall.mat";
    style.ceiling.material = name + "_top.mat";
    style.curb.material = name + "_curb.mat";
    return style;
}

/** A ring of eight knots, ten units from the middle. */
RoadOptions ring()
{
    RoadOptions options{};
    options.closedLoop = true;
    for ( int i = 0; i < 8; ++i )
    {
        const double a = i * std::numbers::pi / 4.0;
        options.knots.push_back(knot(10.0 * std::cos(a), 10.0 * std::sin(a)));
    }
    options.styles = { dressed("ring") };
    return options;
}

/** Every edge of a room belongs to exactly two faces, which run along it in opposite directions. */
bool isWatertight(const Sector& sector)
{
    std::map<std::pair<std::int32_t, std::int32_t>, int> uses;
    for ( const Surface& surface : sector.surfaces )
    {
        for ( std::size_t i = 0; i < surface.vertices.size(); ++i )
        {
            ++uses[{ surface.vertices[i], surface.vertices[(i + 1) % surface.vertices.size()] }];
        }
    }
    return std::all_of(uses.begin(), uses.end(), [&uses](const auto& use)
    {
        const auto back = uses.find({ use.first.second, use.first.first });
        return use.second == 1 && back != uses.end() && back->second == 1;
    });
}

/** Every room is convex and closed by flat convex faces, and each opening has its partner. */
void checkSound(const Level& level, const RoadResult& road, const std::string& name)
{
    bool shapes = true;
    bool openings = true;
    bool corners = true;
    bool closed = true;
    for ( const std::int32_t index : road.sectors )
    {
        const Sector& sector = room(level, index);
        shapes = shapes && sed::level::sectorIsConvex(sector);
        closed = closed && isWatertight(sector);
        for ( std::size_t i = 0; i < sector.surfaces.size(); ++i )
        {
            const Surface& surface = sector.surfaces[i];
            const SurfaceRef here{ index, static_cast<std::int32_t>(i) };
            shapes = shapes && sed::level::surfaceIsPlanar(sector, surface) && sed::level::surfaceIsConvex(sector, surface);
            corners = corners && surface.texVertices.size() == surface.vertices.size() && surface.vertices.size() <= 24
                && surface.nMat >= 0
                && level.materials.at(static_cast<std::size_t>(surface.nMat)) == surface.material;
            if ( surface.adjoin )
            {
                openings = openings && (sed::level::openingStandsAlone(level, here)
                    || sed::level::levelOpeningLink(level, here) == sed::level::OpeningLink::Paired);
            }
        }
    }
    check(shapes, name + ": every room and face is flat and convex");
    check(closed, name + ": the faces of every room share all their edges");
    check(openings, name + ": every opening has its partner");
    check(corners, name + ": every corner has a texture position and every texture is registered");
}

/** The opening from one room of the road into another. */
bool joined(const Level& level, const std::int32_t from, const std::int32_t to)
{
    const auto& surfaces = room(level, from).surfaces;
    return std::any_of(surfaces.begin(), surfaces.end(),
        [to](const Surface& surface) { return surface.adjoin && surface.adjoin->sector == to; });
}

std::vector<SurfaceRef> facesWith(const Level& level, const RoadResult& road, const std::string& material)
{
    std::vector<SurfaceRef> out;
    for ( const std::int32_t index : road.sectors )
    {
        const auto& surfaces = room(level, index).surfaces;
        for ( std::size_t i = 0; i < surfaces.size(); ++i )
        {
            if ( surfaces[i].material == material && !surfaces[i].adjoin )
            {
                out.push_back({ index, static_cast<std::int32_t>(i) });
            }
        }
    }
    return out;
}

void testStraight()
{
    Level level = emptyLevel();
    RoadOptions options{};
    options.knots = { knot(3.0, 1.0, 2.0), knot(3.0, 13.0, 2.0) };
    options.styles = { dressed("plain") };
    const RoadResult road = sed::level::levelBuildRoad(level, options);
    check(road.ok && road.error.empty(), "straight: built: " + road.error);
    if ( !road.ok )
    {
        return;
    }
    check(road.sectors == std::vector<std::int32_t>{ 0, 1, 2 } && road.stations.size() == 4,
        "straight: twelve units make three rooms of at most four units");
    checkSound(level, road, "straight");
    check(near(road.length, 12.0, 1e-4) && std::isinf(road.tightestRadius), "straight: length and radius");
    check(joined(level, 0, 1) && joined(level, 1, 0) && joined(level, 1, 2) && !joined(level, 0, 2),
        "straight: the rooms follow each other");
    const RoadStation& first = road.stations.front();
    const RoadStation& last = road.stations.back();
    check(near(first.headingDegrees, 0.0, 1e-4) && near(first.slope, 0.0) && near(first.width, 2.4) && near(first.height, 2.0)
            && first.sector == 0,
        "straight: the first station looks along +Y");
    check(near(last.distance, 12.0, 1e-4) && last.position == TVector{ 3.0, 13.0, 2.0 } && last.sector == 2,
        "straight: the last station ends the last room");
    check(road.knots.size() == 2 && road.knots.front().sector == 0 && road.knots.back().sector == 2
            && near(road.knots.back().distance, 12.0, 1e-4),
        "straight: the first and the last room hold the knots");
    check(road.startFace && road.endFace && !face(level, *road.startFace).adjoin && !face(level, *road.endFace).adjoin
            && near(face(level, *road.startFace).normal.y, 1.0) && near(face(level, *road.endFace).normal.y, -1.0),
        "straight: solid faces close both ends");

    const auto floors = facesWith(level, road, "plain_floor.mat");
    const auto walls = facesWith(level, road, "plain_wall.mat");
    const auto tops = facesWith(level, road, "plain_top.mat");
    check(floors.size() == 3 && tops.size() == 3 && walls.size() == 8, "straight: one floor, one top and two walls a room");
    for ( const SurfaceRef ref : floors )
    {
        const Surface& floor = face(level, ref);
        check((floor.surfaceFlags & sed::SF_Floor) != 0 && (floor.surfaceFlags & sed::SF_Collision) != 0 && near(floor.normal.z, 1.0),
            "straight: the road is a floor");
        for ( std::size_t i = 0; i < floor.vertices.size(); ++i )
        {
            const TVector p = corner(room(level, ref.sector), floor, i);
            check(near(std::abs(p.x - 3.0), 1.2) && near(p.z, 2.0), "straight: the road has its full width");
            const double density = sed::level::levelPixelPerUnit(level);
            check(near(std::abs(floor.texVertices[i].u), 1.2 * density, 1e-2) && near(floor.texVertices[i].v, -(p.y - 1.0) * density, 1e-2),
                "straight: the floor texture runs along the road from its start, its top ahead");
        }
    }
}

void testDensity()
{
    Level level = emptyLevel();
    RoadOptions options{};
    options.knots = { knot(0.0, 0.0), knot(6.0, 0.0) };
    options.styles = { dressed("wide") };
    options.styles[0].floor.pixelsPerUnit = 100.0;
    options.styles[0].floor.size = { 256.0, 128.0 };
    options.styles[0].fitFloor = true;
    options.styles[0].walls.pixelsPerUnit = 50.0;
    options.knots[1].width = 3.6;
    const RoadResult road = sed::level::levelBuildRoad(level, options);
    check(road.ok, "density: built: " + road.error);
    if ( !road.ok )
    {
        return;
    }
    checkSound(level, road, "density");
    check(near(road.stations.front().headingDegrees, -90.0, 1e-4), "density: +X is a quarter turn clockwise");
    for ( const SurfaceRef ref : facesWith(level, road, "wide_floor.mat") )
    {
        const Surface& floor = face(level, ref);
        for ( std::size_t i = 0; i < floor.vertices.size(); ++i )
        {
            const TVector p = corner(room(level, ref.sector), floor, i);
            const double edge = p.y < 0.0 ? 256.0 : 0.0;
            check(near(floor.texVertices[i].u, edge, 1e-2), "density: a fitted floor shows its texture once from edge to edge");
            check(near(floor.texVertices[i].v, -p.x * 100.0, 1e-1), "density: a texture can have its own density");
        }
    }
    for ( const SurfaceRef ref : facesWith(level, road, "wide_wall.mat") )
    {
        const Surface& wall = face(level, ref);
        if ( std::abs(wall.normal.x) > 0.9 )
        {
            continue;
        }
        for ( std::size_t i = 0; i < wall.vertices.size(); ++i )
        {
            // Whoever looks at the right wall has the way ahead on his left.
            const TVector p = corner(room(level, ref.sector), wall, i);
            const double ahead = wall.normal.y > 0.0 ? -p.x : p.x;
            check(near(wall.texVertices[i].u, ahead * 50.0, 1e-1) && near(wall.texVertices[i].v, -p.z * 50.0, 1e-1),
                "density: wall textures stand upright, run along the road and are not mirrored");
        }
    }

    // A level whose textures are measured in repeats instead of pixels.
    Level repeats = emptyLevel();
    repeats.uvCoordinateSpace = sed::UvCoordinateSpace::Normalized;
    const RoadResult second = sed::level::levelBuildRoad(repeats, options);
    check(second.ok, "density: built with textures in repeats");
    for ( const SurfaceRef ref : facesWith(repeats, second, "wide_floor.mat") )
    {
        for ( const auto& tv : face(repeats, ref).texVertices )
        {
            check(near(tv.u, 0.0, 1e-4) || near(tv.u, 1.0, 1e-4), "density: a fitted floor is one repeat wide");
        }
    }
}

void testNoOvershoot()
{
    Level level = emptyLevel();
    RoadOptions options{};
    options.knots = { knot(0.0, 0.0), knot(0.0, 10.0), knot(0.0, 20.0, 2.0), knot(0.0, 30.0, 2.0) };
    options.knots[2].width = 4.0;
    options.knots[3].width = 4.0;
    const RoadResult road = sed::level::levelBuildRoad(level, options);
    check(road.ok, "climb: built: " + road.error);
    checkSound(level, road, "climb");
    double before = 0.0;
    std::size_t climbing = 0;
    for ( const RoadStation& station : road.stations )
    {
        check(station.position.z >= before - 1e-9 && station.position.z <= 2.0 + 1e-9, "climb: the road only climbs");
        check(station.width >= 2.4 - 1e-9 && station.width <= 4.0 + 1e-9, "climb: the width stays between its knots");
        if ( station.position.y <= 10.0 )
        {
            check(near(station.position.z, 0.0), "climb: a road between two level knots is level");
        }
        climbing += station.position.y > 10.0 && station.position.y < 20.0;
        before = station.position.z;
    }
    check(climbing > 3, "climb: a change of slope gets more rooms");
    for ( std::size_t i = 1; i < road.stations.size(); ++i )
    {
        check(std::abs(road.stations[i].slope - road.stations[i - 1].slope) <= options.maxSlopeChange + 0.02,
            "climb: the slope changes little from room to room");
    }
}

void testBend()
{
    Level level = emptyLevel();
    RoadOptions options{};
    // A quarter circle to the left, eight units in radius.
    for ( int i = 0; i <= 4; ++i )
    {
        const double a = i * std::numbers::pi / 8.0;
        options.knots.push_back(knot(8.0 * std::cos(a), 8.0 * std::sin(a)));
    }
    options.knots[2].bankDegrees = 10.0;
    const RoadResult road = sed::level::levelBuildRoad(level, options);
    check(road.ok, "bend: built: " + road.error);
    if ( !road.ok )
    {
        return;
    }
    checkSound(level, road, "bend");
    check(road.tightestRadius > 6.5 && road.tightestRadius < 8.5, "bend: the radius is that of the circle");
    double turned = 0.0;
    for ( std::size_t i = 1; i < road.stations.size(); ++i )
    {
        const double step = road.stations[i].headingDegrees - road.stations[i - 1].headingDegrees;
        check(step > -0.5 && step <= options.maxTurnDegrees + 0.75, "bend: a room turns no further than asked");
        turned += step;
    }
    check(near(turned, 90.0, 6.0), "bend: left is counterclockwise");

    options.maxTurnDegrees = 15.0;
    Level coarse = emptyLevel();
    const RoadResult fewer = sed::level::levelBuildRoad(coarse, options);
    check(fewer.ok && fewer.sectors.size() < road.sectors.size(), "bend: a larger turn makes fewer rooms");

    // The banked knot is the middle of the bend; the outer edge is the right one.
    const auto middle = std::max_element(road.stations.begin(), road.stations.end(),
        [](const RoadStation& a, const RoadStation& b) { return a.bankDegrees < b.bankDegrees; });
    check(near(middle->bankDegrees, 10.0, 1.0), "bend: the bank reaches its knot");
    double inner = std::numeric_limits<double>::infinity();
    double outer = -std::numeric_limits<double>::infinity();
    const Sector& banked = room(level, middle->sector);
    for ( const auto& v : banked.vertices )
    {
        const double radius = std::hypot(v.x, v.y);
        if ( v.z < 0.5 && radius < 7.5 )
        {
            inner = std::min(inner, v.z);
        }
        if ( v.z < 0.5 && radius > 8.5 )
        {
            outer = std::max(outer, v.z);
        }
    }
    check(outer > 0.17 && inner < -0.17, "bend: a positive bank lifts the right edge and lowers the left one");
}

void testLoop()
{
    Level level = emptyLevel();
    RoadOptions options = ring();
    options.styles[0].floor.size = { 64.0, 128.0 };
    const RoadResult road = sed::level::levelBuildRoad(level, options);
    check(road.ok, "loop: built: " + road.error);
    if ( !road.ok )
    {
        return;
    }
    checkSound(level, road, "loop");
    check(road.stations.size() == road.sectors.size() && !road.startFace && !road.endFace, "loop: it has no ends");
    check(near(road.length, 2.0 * std::numbers::pi * 10.0, 0.7), "loop: the length of the circle");
    check(joined(level, road.sectors.back(), road.sectors.front()) && joined(level, road.sectors.front(), road.sectors.back()),
        "loop: the last room opens into the first");
    check(road.overlaps.empty(), "loop: no rooms share space");
    check(road.knots.size() == options.knots.size(), "loop: every knot is described");
    for ( std::size_t i = 0; i < road.knots.size(); ++i )
    {
        const RoadStation& at = road.knots[i];
        check(at.position == options.knots[i].position && near(at.headingDegrees, std::remainder(45.0 * static_cast<double>(i), 360.0), 0.5),
            "loop: the road passes through its knots along the circle");
        const sed::Sector& holder = room(level, at.sector);
        check(sed::level::sectorContainsPoint(holder, at.position.x, at.position.y, at.position.z + 1.0), "loop: a knot's room holds it");
    }
    float most = 0.0f;
    for ( const SurfaceRef ref : facesWith(level, road, "ring_floor.mat") )
    {
        for ( const auto& tv : face(level, ref).texVertices )
        {
            most = std::max(most, -tv.v);
        }
    }
    check(most > 0.0f && near(most / 128.0, std::round(most / 128.0), 1e-3), "loop: the texture ends on a whole repeat");
}

/** Knots on a circle make a circle, however unevenly they are spread, and also when the road is open. */
void testRoundBends()
{
    for ( const bool closed : { true, false } )
    {
        const std::string name = closed ? "round ring" : "round bend";
        Level level = emptyLevel();
        RoadOptions options{};
        options.closedLoop = closed;
        options.styles = { dressed("round") };
        for ( const double degrees : closed ? std::vector<double>{ 0.0, 30.0, 90.0, 130.0, 200.0, 240.0, 300.0 }
                                            : std::vector<double>{ 10.0, 40.0, 100.0 } )
        {
            const double a = degrees * std::numbers::pi / 180.0;
            options.knots.push_back(knot(30.0 + 10.0 * std::cos(a), 10.0 * std::sin(a), 0.02 * degrees * (closed ? 0.0 : 1.0)));
        }
        const RoadResult road = sed::level::levelBuildRoad(level, options);
        check(road.ok, name + ": built: " + road.error);
        if ( !road.ok )
        {
            continue;
        }
        checkSound(level, road, name);
        double worst = 0.0;
        for ( const RoadStation& station : road.stations )
        {
            worst = std::max(worst, std::abs(std::hypot(station.position.x - 30.0, station.position.y) - 10.0));
        }
        check(worst < 0.03, name + ": the road keeps to the circle, but strays by " + std::to_string(worst));
        check(near(road.tightestRadius, 10.0, 0.5), name + ": the bend is even, but its tightest radius is "
            + std::to_string(road.tightestRadius));
    }
}

/** In a level bend and on a straight slope, every side of a room is one face, whatever the shape of the road. */
void testWholeFaces()
{
    const std::array<std::pair<RoadProfile, std::size_t>, 4> shapes{ {
        { RoadProfile::Box, 6 }, { RoadProfile::Canyon, 6 }, { RoadProfile::Arch, 10 }, { RoadProfile::Tube, 12 } } };
    for ( const auto& [shape, faces] : shapes )
    {
        const std::string name = "whole faces of shape " + std::to_string(static_cast<int>(shape));
        RoadOptions options = ring();
        options.styles[0].profile = shape;
        options.styles[0].flare = 1.4;
        for ( RoadKnot& each : options.knots )
        {
            each.position.x *= 1.3;
            each.bankDegrees = 4.0;
        }
        options.knots[3].position.x -= 3.0;
        Level level = emptyLevel();
        const RoadResult bend = sed::level::levelBuildRoad(level, options);
        check(bend.ok, name + ": bend built: " + bend.error);
        checkSound(level, bend, name);
        const auto isWhole = [&](const std::int32_t sector) { return room(level, sector).surfaces.size() == faces; };
        check(bend.ok && std::all_of(bend.sectors.begin(), bend.sectors.end(), isWhole), name + ": a level bend splits a side");

        options.closedLoop = false;
        options.knots = { knot(3.0, 4.0, 1.0), knot(15.0, 20.0, 5.0) };
        const RoadResult slope = sed::level::levelBuildRoad(level, options);
        check(slope.ok, name + ": slope built: " + slope.error);
        check(slope.ok && std::all_of(slope.sectors.begin(), slope.sectors.end(), isWhole), name + ": a straight slope splits a side");
    }
}

/** A straight is straight although a short bend follows it, and the bend takes up the whole turn. */
void testStraights()
{
    Level level = emptyLevel();
    RoadOptions options{};
    options.styles = { dressed("grid") };
    options.knots = { knot(0.0, 0.0), knot(20.0, 0.0), knot(26.0, 6.0, 1.0), knot(26.0, 26.0, 3.0) };
    options.knots[0].straight = true;
    options.knots[2].straight = true;
    const RoadResult road = sed::level::levelBuildRoad(level, options);
    check(road.ok, "straights: built: " + road.error);
    if ( !road.ok )
    {
        return;
    }
    checkSound(level, road, "straights");
    int onStraights = 0;
    for ( const RoadStation& station : road.stations )
    {
        if ( station.position.x <= 20.0 )
        {
            check(station.position.y == 0.0 && near(station.headingDegrees, -90.0), "straights: the first leaves its line");
            ++onStraights;
        }
        else if ( station.position.y >= 6.0 )
        {
            check(near(station.position.x, 26.0, 1e-9) && near(station.headingDegrees, 0.0), "straights: the second leaves its line");
            ++onStraights;
        }
    }
    check(onStraights > 10, "straights: both have rooms");
    check(near(road.tightestRadius, 6.0, 0.2), "straights: a quarter circle joins them, but its tightest radius is "
        + std::to_string(road.tightestRadius));

    options.knots = { knot(0.0, 0.0), knot(0.0, 10.0), knot(0.0, 20.0), knot(0.0, 40.0) };
    for ( RoadKnot& each : options.knots )
    {
        each.straight = &each != &options.knots.back();
    }
    Level line = emptyLevel();
    const RoadResult plain = sed::level::levelBuildRoad(line, options);
    check(plain.ok && near(plain.length, 40.0) && std::isinf(plain.tightestRadius), "straights: they may follow each other in line: "
        + plain.error);
}

void testOneBankedBend()
{
    // The bank fades to nothing between the knots. What rounding leaves of it must not tilt the level rooms.
    Level level = emptyLevel();
    RoadOptions options = ring();
    options.knots[4].bankDegrees = 4.0;
    const RoadResult road = sed::level::levelBuildRoad(level, options);
    check(road.ok, "one banked bend: built: " + road.error);
    if ( !road.ok )
    {
        return;
    }
    checkSound(level, road, "one banked bend");
    int levelRooms = 0;
    for ( std::size_t i = 0; i < road.stations.size(); ++i )
    {
        const RoadStation& from = road.stations[i];
        const RoadStation& to = road.stations[(i + 1) % road.stations.size()];
        if ( std::abs(from.bankDegrees) > 1e-9 || std::abs(to.bankDegrees) > 1e-9 )
        {
            continue;
        }
        ++levelRooms;
        const sed::Sector& sector = room(level, road.sectors[i]);
        check(sector.surfaces.size() == 6, "one banked bend: a level room keeps six faces, this one has "
            + std::to_string(sector.surfaces.size()));
        check(std::all_of(sector.vertices.begin(), sector.vertices.end(),
                  [](const sed::Vertex& v) { return v.z == 0.0 || v.z > 1.0; }),
            "one banked bend: a level floor is exactly level");
    }
    check(levelRooms > 4, "one banked bend: the far side of the ring stays level");
}

void testStyles()
{
    Level level = emptyLevel();
    RoadOptions options{};
    options.knots = { knot(0.0, 0.0), knot(0.0, 9.0), knot(0.0, 20.0), knot(0.0, 30.0) };
    options.styles = { dressed("street"), dressed("cave"), dressed("glass") };
    options.styles[1].profile = RoadProfile::Arch;
    options.styles[2].profile = RoadProfile::Tube;
    options.styles[2].flare = 1.4;
    options.knots[1].style = 1;
    options.knots[2].style = 2;
    const RoadResult road = sed::level::levelBuildRoad(level, options);
    check(road.ok, "styles: built: " + road.error);
    if ( !road.ok )
    {
        return;
    }
    checkSound(level, road, "styles");
    for ( const double at : { 9.0, 20.0 } )
    {
        check(std::any_of(road.stations.begin(), road.stations.end(),
                  [at](const RoadStation& station) { return near(station.distance, at, 1e-3); }),
            "styles: a room begins where the style changes");
    }
    for ( const auto& [name, from, to] : { std::tuple{ "street", 0.0, 9.0 }, { "cave", 9.0, 20.0 }, { "glass", 20.0, 30.0 } } )
    {
        const auto floors = facesWith(level, road, std::string(name) + "_floor.mat");
        check(!floors.empty(), std::string("styles: ") + name + " is used");
        for ( const SurfaceRef ref : floors )
        {
            for ( std::size_t i = 0; i < face(level, ref).vertices.size(); ++i )
            {
                const TVector p = corner(room(level, ref.sector), face(level, ref), i);
                check(p.y >= from - 1e-6 && p.y <= to + 1e-6 && near(std::abs(p.x), 1.2) && near(p.z, 0.0),
                    std::string("styles: ") + name + " covers its own stretch at the full width");
            }
        }
    }
    double widest = 0.0;
    double highest = 0.0;
    for ( const auto& v : room(level, road.sectors.back()).vertices )
    {
        widest = std::max(widest, std::abs(v.x));
        highest = std::max(highest, v.z);
    }
    check(near(widest, 1.2 * 1.4) && near(highest, 2.0), "styles: a tube bulges out beside the road and keeps its height");

    Level valley = emptyLevel();
    RoadOptions canyon{};
    canyon.knots = { knot(0.0, 0.0), knot(0.0, 8.0) };
    canyon.styles = { dressed("rock") };
    canyon.styles[0].profile = RoadProfile::Canyon;
    canyon.styles[0].flare = 1.5;
    const RoadResult rock = sed::level::levelBuildRoad(valley, canyon);
    check(rock.ok, "styles: canyon built: " + rock.error);
    checkSound(valley, rock, "canyon");
    double top = 0.0;
    for ( const auto& v : room(valley, rock.sectors.front()).vertices )
    {
        top = std::max(top, v.z > 1.0 ? std::abs(v.x) : 0.0);
    }
    check(near(top, 1.8), "styles: a canyon is wider at the top");
}

void testCurbs()
{
    Level level = emptyLevel();
    RoadOptions options = ring();
    options.styles[0].curbHeight = 0.15;
    options.styles[0].profile = RoadProfile::Tube;
    const RoadResult road = sed::level::levelBuildRoad(level, options);
    check(road.ok, "curbs: built: " + road.error);
    if ( !road.ok )
    {
        return;
    }
    checkSound(level, road, "curbs");
    double lowestWall = std::numeric_limits<double>::infinity();
    double highestCurb = 0.0;
    double curbLength = 0.0;
    for ( const SurfaceRef ref : facesWith(level, road, "ring_curb.mat") )
    {
        double left = std::numeric_limits<double>::infinity();
        double right = -left;
        for ( std::size_t i = 0; i < face(level, ref).vertices.size(); ++i )
        {
            const TVector p = corner(room(level, ref.sector), face(level, ref), i);
            highestCurb = std::max(highestCurb, p.z);
            left = std::min(left, static_cast<double>(face(level, ref).texVertices[i].u));
            right = std::max(right, static_cast<double>(face(level, ref).texVertices[i].u));
        }
        curbLength += right - left;
    }
    for ( const SurfaceRef ref : facesWith(level, road, "ring_wall.mat") )
    {
        for ( std::size_t i = 0; i < face(level, ref).vertices.size(); ++i )
        {
            lowestWall = std::min(lowestWall, corner(room(level, ref.sector), face(level, ref), i).z);
        }
    }
    check(near(highestCurb, 0.15, 1e-5) && near(lowestWall, 0.15, 1e-5), "curbs: walls begin where the curb ends");

    // Neighbours with other curbs, or none, still share every corner of the joint.
    Level mixed = emptyLevel();
    RoadOptions changing{};
    changing.knots = { knot(0.0, 0.0), knot(0.0, 6.0), knot(2.0, 12.0, 0.6), knot(8.0, 16.0, 0.6) };
    changing.styles = { dressed("low"), dressed("high"), dressed("bare") };
    changing.styles[0].curbHeight = 0.1;
    changing.styles[1].curbHeight = 0.44;
    changing.styles[1].profile = RoadProfile::Tube;
    changing.knots[1].style = 1;
    changing.knots[2].style = 2;
    const RoadResult third = sed::level::levelBuildRoad(mixed, changing);
    check(third.ok, "curbs: built with three heights: " + third.error);
    checkSound(mixed, third, "mixed curbs");
    const double repeats = std::round(road.length * sed::level::levelPixelPerUnit(level) / 64.0);
    check(near(curbLength, 2.0 * repeats * 64.0, 1.0), "curbs: both edges have one all the way round");
}

void testWindows()
{
    Level level = emptyLevel();
    sed::level::OutdoorSectorOptions shell{};
    shell.minCorner = { -40.0, -40.0, -10.0 };
    shell.maxCorner = { 40.0, 40.0, 30.0 };
    const auto outdoors = sed::level::levelAddOutdoorSector(level, shell);
    check(outdoors.ok, "windows: fixture");
    RoadOptions options = ring();
    options.styles[0].curbHeight = 0.12;
    options.styles[0].openRight = true;
    options.styles[0].openTop = true;
    options.styles[0].glassMaterial = "pane.mat";
    options.outdoorSector = outdoors.sector;
    const RoadResult road = sed::level::levelBuildRoad(level, options);
    check(road.ok, "windows: built: " + road.error);
    if ( !road.ok )
    {
        return;
    }
    checkSound(level, road, "windows");
    std::size_t right = 0;
    std::size_t top = 0;
    std::size_t left = 0;
    for ( const std::int32_t index : road.sectors )
    {
        const auto& surfaces = room(level, index).surfaces;
        for ( std::size_t i = 0; i < surfaces.size(); ++i )
        {
            const Surface& surface = surfaces[i];
            if ( !surface.adjoin || surface.adjoin->sector != outdoors.sector )
            {
                continue;
            }
            check(surface.material == "pane.mat" && (surface.surfaceFlags & sed::SF_Collision) != 0,
                "windows: a pane that riders cannot leave through");
            // The road turns left around the middle, so its right side faces away from it.
            const TVector p = corner(room(level, index), surface, 0);
            const double outward = -(surface.normal.x * p.x + surface.normal.y * p.y);
            top += surface.normal.z < -0.8;
            right += surface.normal.z > -0.5 && outward > 0.0;
            left += surface.normal.z > -0.5 && outward < 0.0;
        }
    }
    check(right >= road.sectors.size() && top >= road.sectors.size() && left == 0 && road.windows == right + top,
        "windows: only the asked sides are open");
    check(!facesWith(level, road, "ring_curb.mat").empty() && facesWith(level, road, "ring_top.mat").empty(),
        "windows: the curb stays solid under a window");
    check(sed::level::levelSharedOpenings(level).size() == 1, "windows: they share one way back");

    // One stretch behind glass, the next in the open air.
    Level half = emptyLevel();
    const auto around = sed::level::levelAddOutdoorSector(half, shell);
    RoadOptions two = ring();
    two.outdoorSector = around.sector;
    two.styles = { dressed("glazed"), dressed("bare") };
    two.styles[0].openTop = true;
    two.styles[0].glassMaterial = "pane.mat";
    two.styles[1].openTop = true;
    two.knots[4].style = 1;
    const RoadResult mixed = sed::level::levelBuildRoad(half, two);
    check(mixed.ok, "windows: built with two kinds: " + mixed.error);
    std::size_t panes = 0;
    std::size_t clear = 0;
    for ( const std::int32_t index : mixed.sectors )
    {
        for ( const Surface& surface : room(half, index).surfaces )
        {
            if ( surface.adjoin && surface.adjoin->sector == around.sector )
            {
                const bool pane = surface.material == "pane.mat" && surface.geo != 0;
                panes += pane;
                clear += !pane;
            }
        }
    }
    check(panes > 0 && clear > 0 && panes + clear == mixed.windows && sed::level::levelSharedOpenings(half).size() == 1,
        "windows: each style has its own pane, or none, and all share one way back");

    sed::level::RideAuditOptions ride{};
    for ( const RoadStation& station : road.stations )
    {
        ride.route.push_back(station.position);
    }
    const auto report = sed::level::levelAuditRide(level, ride);
    check(report.routeChecked && report.routeComplete, "windows: the finished road can be ridden all the way round");
    check(report.routeMinWidth > 2.0 && report.routeMinHeadroom > 1.9, "windows: at its full width and height");
}

void testDoorToDoor()
{
    Level level = emptyLevel();
    const auto cube = sed::level::makeSectorPrimitiveShape(level.kind, sed::level::SectorPrimitive::Cube);
    (void)sed::level::levelCreateSectorFromShapeBox(level, cube, { -2.0, -4.0, 0.0 }, { 2.0, 0.0, 3.0 });
    (void)sed::level::levelCreateSectorFromShapeBox(level, cube, { 14.0, 10.0, 1.0 }, { 18.0, 14.0, 4.0 });
    const auto wall = [&level](const std::int32_t sector, const TVector& normal)
    {
        const auto& surfaces = room(level, sector).surfaces;
        const auto found = std::find_if(surfaces.begin(), surfaces.end(),
            [&normal](const Surface& surface) { return surface.normal.Dot(normal) > 0.99; });
        return SurfaceRef{ sector, static_cast<std::int32_t>(found - surfaces.begin()) };
    };
    RoadOptions options{};
    options.knots = { knot(0.0, 0.0), knot(0.0, 6.0), knot(5.0, 12.0, 1.0), knot(14.0, 12.0, 1.0) };
    options.startAt = wall(0, { 0.0, -1.0, 0.0 });
    options.endAt = wall(1, { 1.0, 0.0, 0.0 });
    const RoadResult road = sed::level::levelBuildRoad(level, options);
    check(road.ok, "door to door: built: " + road.error);
    if ( !road.ok )
    {
        return;
    }
    checkSound(level, road, "door to door");
    check(joined(level, 0, road.sectors.front()) && joined(level, road.sectors.back(), 1) && !road.startFace && !road.endFace,
        "door to door: the road opens into both rooms");
    check(near(road.stations.front().headingDegrees, 0.0, 1e-3) && near(road.stations.back().headingDegrees, -90.0, 1e-3),
        "door to door: the road stands square to both doors");

    Level reversed = emptyLevel();
    (void)sed::level::levelCreateSectorFromShapeBox(reversed, cube, { -2.0, -4.0, 0.0 }, { 2.0, 0.0, 3.0 });
    RoadOptions inward = options;
    inward.endAt.reset();
    inward.knots = { knot(0.0, 0.0), knot(0.0, -6.0) };
    const RoadResult refused = sed::level::levelBuildRoad(reversed, inward);
    check(!refused.ok && reversed.sectors.size() == 1, "door to door: a road that leaves through the room itself is refused");
}

void testOverlaps()
{
    // A figure of eight: the two middle stretches cross.
    const auto eight = [](const double bridge)
    {
        RoadOptions options{};
        options.closedLoop = true;
        options.height = 1.2;
        options.knots = { knot(-10.0, -10.0), knot(0.0, 0.0), knot(10.0, 10.0), knot(18.0, 0.0), knot(10.0, -10.0),
            knot(0.0, 0.0, bridge), knot(-10.0, 10.0), knot(-18.0, 0.0) };
        return options;
    };
    Level level = emptyLevel();
    const RoadResult flat = sed::level::levelBuildRoad(level, eight(0.0));
    check(flat.ok && !flat.overlaps.empty(), "overlaps: a crossing at one height is reported: " + flat.error);
    Level bridged = emptyLevel();
    const RoadResult over = sed::level::levelBuildRoad(bridged, eight(2.0));
    check(over.ok && over.overlaps.empty(), "overlaps: a bridge over the road is no overlap: " + over.error);
    checkSound(bridged, over, "overlaps");
}

RoadThing thing(const std::string& templateName, const double distance, const double side = 0.0, const double above = 0.0)
{
    RoadThing out{};
    out.templateName = templateName;
    out.distance = distance;
    out.side = side;
    out.above = above;
    return out;
}

const sed::Thing& placed(const Level& level, const RoadResult& road, const std::size_t entry, const std::size_t which = 0)
{
    return level.things.at(static_cast<std::size_t>(road.things.at(entry).at(which)));
}

/** Things are placed by their distance along the road and stand in the room that holds them. */
void testThings()
{
    Level level = emptyLevel();
    level.newThing().name = "Lamp";
    RoadOptions options{};
    options.knots = { knot(3.0, 1.0, 2.0), knot(3.0, 13.0, 2.0) };
    options.things = { thing("lamp", 3.0, 0.8, 0.5), thing("lamp", 1.0), thing("post", -0.5, -1.0) };
    options.things[0].turn = 270.0;
    options.things[1].count = 3;
    options.things[1].every = 4.0;
    options.things[2].name = "finish";
    options.things[2].knot = 1;
    const RoadResult road = sed::level::levelBuildRoad(level, options);
    check(road.ok && road.things.size() == 3 && road.things[0] == std::vector<std::int32_t>{ 1 }
            && road.things[1] == std::vector<std::int32_t>{ 2, 3, 4 } && road.things[2] == std::vector<std::int32_t>{ 5 }
            && level.things.size() == 6,
        "things: every entry gives the Things it placed: " + road.error);
    if ( !road.ok || level.things.size() != 6 )
    {
        return;
    }
    const sed::Thing& lamp = placed(level, road, 0);
    check(near(lamp.x, 3.8) && near(lamp.y, 4.0, 1e-4) && near(lamp.z, 2.5) && near(lamp.yaw, -90.0, 1e-4) && near(lamp.pch, 0.0)
            && near(lamp.rol, 0.0) && lamp.sector == 0 && lamp.templateName == "lamp",
        "things: a lamp stands three units along, to the right of the middle, above the road and turned from it");
    for ( std::size_t i = 0; i < 3; ++i )
    {
        const sed::Thing& each = placed(level, road, 1, i);
        check(near(each.y, 2.0 + 4.0 * static_cast<double>(i), 1e-4) && each.sector == static_cast<std::int32_t>(i) && near(each.yaw, 0.0, 1e-4),
            "things: a row stands at even distances, each in its own room");
    }
    const sed::Thing& finish = placed(level, road, 2);
    check(near(finish.x, 2.0) && near(finish.y, 12.5, 1e-4) && finish.name == "finish" && finish.sector == 2,
        "things: a distance can count from a knot, backward as well");
    std::vector<std::string> names;
    std::transform(level.things.begin(), level.things.end(), std::back_inserter(names), [](const sed::Thing& each) { return each.name; });
    check(names == std::vector<std::string>{ "Lamp", "lamp_1", "lamp_2", "lamp_3", "lamp_4", "finish" },
        "things: no two of them share a name, whatever the case");
}

/** In a banked bend that climbs, a Thing keeps its height above the road, at its middle and at its edges. */
void testThingsInABend()
{
    Level level = emptyLevel();
    RoadOptions options = ring();
    for ( std::size_t i = 0; i < options.knots.size(); ++i )
    {
        options.knots[i].position.z = i < 5 ? 0.4 * static_cast<double>(i) : 0.5 * static_cast<double>(8 - i);
        options.knots[i].bankDegrees = 8.0;
    }
    for ( const double side : { -1.1, 0.0, 1.1 } )
    {
        options.things.push_back(thing("marker", 0.3, side, 0.25));
        options.things.back().count = 80;
        options.things.back().every = 0.9;
    }
    const RoadResult road = sed::level::levelBuildRoad(level, options);
    check(road.ok && road.things.size() == 3, "things in a bend: built: " + road.error);
    double off = 0.0;
    double turned = 0.0;
    bool inside = true;
    for ( const auto& row : road.things )
    {
        for ( const std::int32_t index : row )
        {
            const sed::Thing& each = level.things.at(static_cast<std::size_t>(index));
            const Sector& holder = room(level, each.sector);
            inside = inside && sed::level::sectorContainsPoint(holder, each.x, each.y, each.z);
            double above = std::numeric_limits<double>::infinity();
            for ( const Surface& surface : holder.surfaces )
            {
                if ( surface.material == "ring_floor.mat" )
                {
                    const TVector on = corner(holder, surface, 0);
                    above = std::min(above, each.z - on.z
                        + (surface.normal.x * (each.x - on.x) + surface.normal.y * (each.y - on.y)) / surface.normal.z);
                }
            }
            off = std::max(off, std::abs(above - 0.25));
            const double along = std::atan2(each.x, -each.y) * 180.0 / std::numbers::pi - 90.0;
            turned = std::max(turned, std::abs(std::remainder(each.yaw - along, 360.0)));
        }
    }
    check(inside, "things in a bend: each stands in its room");
    check(off < 0.012, "things in a bend: each keeps its height above the road, off by " + std::to_string(off));
    check(turned < 2.0, "things in a bend: each looks along the road, off by " + std::to_string(turned));
    check(placed(level, road, 0, 79).sector == placed(level, road, 0, 9).sector || road.length < 71.0,
        "things in a bend: a row goes on round a closed road");
}

/** Beside the road, above it and under it is outdoors, if there is an outdoor room. */
void testThingsBesideTheRoad()
{
    const auto build = [](Level& level, const bool outdoors, const RoadThing& what)
    {
        RoadOptions options{};
        options.knots = { knot(0.0, 0.0, 4.0), knot(0.0, 12.0, 4.0) };
        options.styles = { dressed("deck") };
        if ( outdoors )
        {
            sed::level::OutdoorSectorOptions around{};
            around.minCorner = { -40.0, -40.0, 0.0 };
            around.maxCorner = { 40.0, 40.0, 30.0 };
            options.outdoorSector = sed::level::levelAddOutdoorSector(level, around).sector;
            options.styles[0].openLeft = true;
        }
        options.things = { what };
        return sed::level::levelBuildRoad(level, options);
    };
    for ( const RoadThing& what : { thing("tower", 6.0, 3.0), thing("pier", 6.0, 0.0, -2.0), thing("ship", 6.0, 0.0, 9.0) } )
    {
        Level level = emptyLevel();
        const RoadResult road = build(level, true, what);
        check(road.ok && level.things.size() == 1 && level.things.front().sector == 0,
            "things beside the road: a " + what.templateName + " stands outdoors: " + road.error);
        Level closed = emptyLevel();
        const RoadResult refused = build(closed, false, what);
        check(!refused.ok && refused.error.find(what.templateName) != std::string::npos && closed.sectors.empty() && closed.things.empty(),
            "things beside the road: without an outdoor room a " + what.templateName + " has no place");
    }
}

void testRefusals()
{
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const auto straight = []
    {
        RoadOptions options{};
        options.knots = { knot(0.0, 0.0), knot(0.0, 12.0) };
        options.styles = { dressed("plain") };
        return options;
    };
    const std::vector<std::pair<std::string, std::function<void(RoadOptions&)>>> cases{
        { "one knot", [](RoadOptions& o) { o.knots.resize(1); } },
        { "a loop of two knots", [](RoadOptions& o) { o.closedLoop = true; } },
        { "a knot without a place", [nan](RoadOptions& o) { o.knots[1].position.x = nan; } },
        { "a knot too far away", [](RoadOptions& o) { o.knots[1].position.x = 1.0e9; } },
        { "two knots over each other", [](RoadOptions& o) { o.knots[1].position = { 0.0, 0.0, 5.0 }; } },
        { "no width", [](RoadOptions& o) { o.width = 0.0; } },
        { "a knot without height", [](RoadOptions& o) { o.knots[0].height = -1.0; } },
        { "a bank past the vertical", [](RoadOptions& o) { o.knots[0].bankDegrees = 80.0; } },
        { "an unknown style", [](RoadOptions& o) { o.knots[0].style = 1; } },
        { "a curb as high as the road", [](RoadOptions& o) { o.styles[0].curbHeight = 2.0; } },
        { "a curb thinner than a hair", [](RoadOptions& o) { o.styles[0].curbHeight = 0.001; } },
        { "a canyon that closes", [](RoadOptions& o) { o.styles[0].flare = 0.5; } },
        { "a texture without size", [](RoadOptions& o) { o.styles[0].floor.size.width = 0.0; } },
        { "a room that may not turn", [](RoadOptions& o) { o.maxTurnDegrees = 0.0; } },
        { "a longest room below the shortest", [](RoadOptions& o) { o.maxLength = 0.1; } },
        { "a hairpin tighter than the road", [](RoadOptions& o)
            { o.knots = { knot(0.0, 0.0), knot(0.0, 6.0), knot(0.6, 6.6), knot(1.2, 6.0), knot(1.2, 0.0) }; } },
        { "two straights that meet at an angle", [](RoadOptions& o)
            { o.knots = { knot(0.0, 0.0), knot(0.0, 12.0), knot(9.0, 16.0) }; o.knots[0].straight = o.knots[1].straight = true; } },
        { "a straight that leads nowhere", [](RoadOptions& o) { o.knots.back().straight = true; } },
        { "open sides without an outdoor room", [](RoadOptions& o) { o.styles[0].openLeft = true; } },
        { "an outdoor room that does not exist", [](RoadOptions& o) { o.styles[0].openLeft = true; o.outdoorSector = 7; } },
        { "an outdoor room that does not hold the road", [](RoadOptions& o) { o.styles[0].openLeft = true; o.outdoorSector = 0; } },
        { "a Thing without a template", [](RoadOptions& o) { o.things = { thing("", 1.0) }; } },
        { "a Thing past the end of an open road", [](RoadOptions& o) { o.things = { thing("lamp", 12.5) }; } },
        { "a Thing before its beginning", [](RoadOptions& o) { o.things = { thing("lamp", -0.5) }; } },
        { "a Thing at a knot that does not exist", [](RoadOptions& o) { o.things = { thing("lamp", 0.0) }; o.things[0].knot = 2; } },
        { "a Thing at no distance", [nan](RoadOptions& o) { o.things = { thing("lamp", nan) }; } },
        { "a row of none", [](RoadOptions& o) { o.things = { thing("lamp", 1.0) }; o.things[0].count = 0; } },
        { "a row in one spot", [](RoadOptions& o) { o.things = { thing("lamp", 1.0) }; o.things[0].count = 2; } },
        { "a row without end", [](RoadOptions& o) { o.things = { thing("lamp", 1.0) }; o.things[0].count = 5000; o.things[0].every = 0.001; } },
        { "a start that is no face", [](RoadOptions& o) { o.startAt = SurfaceRef{ 0, 99 }; } },
        { "a loop with a start", [](RoadOptions& o) { o = ring(); o.startAt = SurfaceRef{ 0, 0 }; } },
    };
    for ( const auto& [name, spoil] : cases )
    {
        Level level = emptyLevel();
        const auto cube = sed::level::makeSectorPrimitiveShape(level.kind, sed::level::SectorPrimitive::Cube);
        (void)sed::level::levelCreateSectorFromShapeBox(level, cube, { 20.0, 20.0, 0.0 }, { 22.0, 22.0, 2.0 });
        const std::vector<std::string> materials = level.materials;
        RoadOptions options = straight();
        spoil(options);
        const RoadResult road = sed::level::levelBuildRoad(level, options);
        check(!road.ok && !road.error.empty() && road.sectors.empty(), "refuses " + name);
        check(level.sectors.size() == 1 && level.materials == materials && level.things.empty(), "changes nothing for " + name);
    }
}

/** A refused bend says where it is. */
void testBendMessage()
{
    Level level = emptyLevel();
    RoadOptions options{};
    options.knots = { knot(50.0, 0.0), knot(50.0, 6.0), knot(50.6, 6.6), knot(51.2, 6.0), knot(51.2, 0.0) };
    const RoadResult road = sed::level::levelBuildRoad(level, options);
    const auto place = road.error.find("near (5");
    check(!road.ok && road.error.find("bends too tightly") != std::string::npos && place != std::string::npos,
        "a bend that is too tight is refused with its place: " + road.error);
}

} // namespace

int main()
{
    testStraight();
    testDensity();
    testNoOvershoot();
    testBend();
    testLoop();
    testRoundBends();
    testStraights();
    testWholeFaces();
    testOneBankedBend();
    testStyles();
    testCurbs();
    testWindows();
    testDoorToDoor();
    testOverlaps();
    testThings();
    testThingsInABend();
    testThingsBesideTheRoad();
    testRefusals();
    testBendMessage();
    if ( g_failures != 0 )
    {
        std::cerr << g_failures << " road builder checks failed\n";
        return 1;
    }
    std::cout << "road builder tests passed\n";
    return 0;
}
