#include "test_common.hpp"

#include "sed/level.hpp"
#include "sed/level/build.hpp"
#include "sed/level/geometry.hpp"
#include "sed/level/thing_light_budget.hpp"
#include "sed/values.hpp"

#include <algorithm>
#include <cstdint>
#include <initializer_list>
#include <iostream>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace sed::tests
{
namespace
{

using Params = std::initializer_list<std::pair<const char*, const char*>>;

std::int32_t faceToward(const Sector& sector, const TVector& inwardNormal)
{
    for ( std::size_t i = 0; i < sector.surfaces.size(); ++i )
    {
        if ( sector.surfaces[i].normal.dot(inwardNormal) > 0.999 )
        {
            return static_cast<std::int32_t>(i);
        }
    }
    return -1;
}

// `count` rooms in a row along +Y, each `depth` long and open to the next. A camera in room 0 that looks along +Y
// sees them all, nearest first; one that looks along -Y sees room 0 alone.
Level corridor(const std::size_t count, const double depth = 1.0)
{
    Level level{};
    level.kind = ProjectType::JKDF2;
    for ( std::size_t i = 0; i < count; ++i )
    {
        const double y = static_cast<double>(i) * depth;
        (void)level::levelCreateSectorPrimitiveBox(level, level::SectorPrimitive::Cube, TVector::Create(0, y, 0),
            TVector::Create(1, y + depth, 1));
    }
    for ( std::size_t i = 0; i + 1 < count; ++i )
    {
        const auto near = static_cast<std::int32_t>(i);
        const std::int32_t out = faceToward(level.sectors[i], TVector::Create(0, -1, 0));
        const std::int32_t in = faceToward(level.sectors[i + 1], TVector::Create(0, 1, 0));
        check(out >= 0 && in >= 0
                && level::levelSysAdjoinSurfaces(level, SurfaceRef{ near, out }, SurfaceRef{ near + 1, in }, true),
            "test setup joins the rooms");
        for ( const SurfaceRef ref : { SurfaceRef{ near, out }, SurfaceRef{ near + 1, in } } )
        {
            Surface& surface = level.sectors[static_cast<std::size_t>(ref.sector)]
                                   .surfaces[static_cast<std::size_t>(ref.surface)];
            surface.geo = 0;
            surface.adjoinFlags = 7;
            surface.faceFlags = 0;
        }
    }
    return level;
}

void addTemplate(Level& level, const char* name, const char* parent, const Params params)
{
    ThingTemplate row{};
    row.name = name;
    row.parent = parent;
    for ( const auto& [key, value] : params )
    {
        row.values.push_back(deserializeTplValue(key, value));
    }
    level.templates.push_back(std::move(row));
}

// A Thing in the middle of `sector`. Returns its index.
std::int32_t place(Level& level, const char* templateName, const std::int32_t sector, const Params own = {})
{
    Thing thing{};
    thing.templateName = templateName;
    thing.name = templateName;
    thing.sector = sector;
    if ( sector >= 0 )
    {
        const TVector middle = level::sectorCalcCenter(level.sectors[static_cast<std::size_t>(sector)]);
        thing.x = middle.x;
        thing.y = middle.y;
        thing.z = middle.z;
    }
    for ( const auto& [key, value] : own )
    {
        thing.values.push_back(deserializeTplValue(key, value));
    }
    level.things.push_back(std::move(thing));
    return static_cast<std::int32_t>(level.things.size() - 1);
}

level::ThingLightIndex indexOf(const Level& level)
{
    return level::buildThingLightIndex(level, level::collectThingLightSources(level).sources);
}

const TVector kEye = TVector::Create(0.5, 0.5, 0.5);
constexpr double kAhead = 0.0;
constexpr double kBehind = 180.0;

void testWhichThingsGiveLight()
{
    Level level = corridor(2);
    addTemplate(level, "lamp", "none", { { "light", "0.4" } });
    addTemplate(level, "dim", "lamp", { { "light", "0" } });
    addTemplate(level, "capped", "lamp", { { "thingflags", "0x400" } });
    addTemplate(level, "kept", "lamp", { { "thingflags", "0x401" } });
    addTemplate(level, "late", "none", { { "thingflags", "0x400" }, { "light", "0.3" } });
    addTemplate(level, "early", "none", { { "light", "0.3" }, { "thingflags", "0x400" } });
    addTemplate(level, "minus", "lamp", { { "light", "-1" } });
    addTemplate(level, "gone", "lamp", { { "thingflags", "0x3" } });
    addTemplate(level, "off", "lamp", { { "thingflags", "0x80001" } });
    addTemplate(level, "unseen", "lamp", { { "thingflags", "0x11" } });
    addTemplate(level, "guard", "none", { { "type", "actor" }, { "typeflags", "0x4" }, { "lightintensity", "0.5" } });
    addTemplate(level, "torch", "guard", { { "light", "0.2" } });
    addTemplate(level, "blind", "guard", { { "typeflags", "0x0" } });
    addTemplate(level, "crate", "none", { { "type", "item" }, { "typeflags", "0x4" }, { "lightintensity", "1" } });
    addTemplate(level, "orphan", "nowhere", { { "light", "0.5" } });
    // Actor parameters written before the type are read while the Thing is not an actor yet, and are lost.
    addTemplate(level, "sleeper", "none", { { "typeflags", "0x4" }, { "type", "actor" }, { "lightintensity", "0.5" } });
    addTemplate(level, "dozer", "none", { { "lightintensity", "0.5" }, { "type", "actor" }, { "typeflags", "0x4" } });

    const std::int32_t lamp = place(level, "lamp", 0);
    place(level, "dim", 0);
    place(level, "capped", 0);
    const std::int32_t kept = place(level, "kept", 0);
    const std::int32_t late = place(level, "late", 1);
    place(level, "early", 1);
    const std::int32_t minus = place(level, "minus", 1);
    place(level, "gone", 1);
    place(level, "off", 1);
    const std::int32_t unseen = place(level, "unseen", 1);
    const std::int32_t guard = place(level, "guard", 1);
    const std::int32_t torch = place(level, "torch", 1);
    place(level, "blind", 1);
    place(level, "crate", 1);
    const std::int32_t orphan = place(level, "orphan", 1);
    const std::int32_t missing = place(level, "nosuchtemplate", 1);
    place(level, "lamp", 0, { { "thingflags", "0x80001" } });
    const std::int32_t relit = place(level, "capped", 0, { { "light", "0.2" } });
    place(level, "lamp", -1);
    const std::int32_t capitals = place(level, "LAMP", 0, { { "LIGHT", "0.7" } });
    place(level, "sleeper", 1);
    place(level, "dozer", 1);
    const std::int32_t editorOnly = place(level, "lamp", 0);
    level.things[static_cast<std::size_t>(editorOnly)].editorFlags |= EF_DoNotExport;

    const level::ThingLightSources found = level::collectThingLightSources(level);
    std::vector<std::int32_t> things{};
    for ( const level::ThingLightSource& source : found.sources )
    {
        things.push_back(source.thing);
    }
    const std::vector<std::int32_t> expected{ lamp, kept, late, minus, unseen, guard, torch, relit, capitals };
    check(things == expected, "the Things that give light are found, in level order");
    if ( things != expected )
    {
        for ( const std::int32_t thing : things )
        {
            std::cerr << "  source " << thing << " " << level.things[static_cast<std::size_t>(thing)].templateName << '\n';
        }
    }
    const auto source = [&](const std::int32_t thing)
    {
        const auto it = std::find_if(found.sources.begin(), found.sources.end(),
            [thing](const level::ThingLightSource& candidate) { return candidate.thing == thing; });
        return it == found.sources.end() ? level::ThingLightSource{} : *it;
    };
    check(source(lamp).light == 0.4 && source(lamp).sector == 0 && source(lamp).slots() == 1
            && !source(lamp).onlyFromNeighbours,
        "a template's light is the Thing's light, in its sector");
    check(source(late).light == 0.3 && source(minus).light == 0.4 && source(relit).light == 0.2
            && source(capitals).light == 0.7,
        "parameters apply from the root template to the Thing, in the order they are written");
    check(source(unseen).onlyFromNeighbours && source(unseen).slots() == 1,
        "a Thing with flag 0x10 is marked as one the engine passes over in view");
    check(source(guard).light == 0.0 && source(guard).headlight == 0.5 && source(guard).slots() == 1
            && source(torch).light == 0.2 && source(torch).headlight == 0.5 && source(torch).slots() == 2,
        "an actor with its headlight on takes a place for it, and one more for a light of its own");
    check(found.unresolved == std::vector<std::int32_t>{ orphan, missing },
        "Things whose templates cannot be followed to a root are listed, not guessed");
}

void testAFrameTakesLightsInTheEnginesOrder()
{
    Level level = corridor(4);
    addTemplate(level, "lamp", "none", { { "light", "0.4" } });
    addTemplate(level, "unseen", "lamp", { { "thingflags", "0x11" } });
    const std::int32_t far0 = place(level, "lamp", 3);
    const std::int32_t near0 = place(level, "lamp", 0);
    const std::int32_t mid0 = place(level, "lamp", 2);
    const std::int32_t near1 = place(level, "lamp", 0);
    const std::int32_t hidden = place(level, "unseen", 1);
    const std::int32_t far1 = place(level, "lamp", 3);
    const level::ThingLightIndex index = indexOf(level);

    const level::ThingLightFrame frame = level::traceThingLights(level, index, 0, kEye, kAhead, 0.0);
    check(frame.complete && frame.visibleSectors == 4 && frame.wanted == 5 && frame.wantedByNeighbours == 0
            && frame.unlit.empty(),
        "a frame counts the lights of the sectors it sees");
    check(frame.lit == std::vector<std::int32_t>{ near1, near0, mid0, far1, far0 },
        "lights are taken sector by sector as the frame reaches them, in a sector the last placed Thing first");
    check(std::find(frame.lit.begin(), frame.lit.end(), hidden) == frame.lit.end(),
        "a Thing with flag 0x10 gives no light while its sector is in view");
}

void testTheListEndsAtThirtyTwo()
{
    Level level = corridor(5);
    addTemplate(level, "lamp", "none", { { "light", "0.4" } });
    std::vector<std::int32_t> placed{};
    for ( std::int32_t room = 0; room < 4; ++room )
    {
        for ( int i = 0; i < 10; ++i )
        {
            placed.push_back(place(level, "lamp", room));
        }
    }
    const level::ThingLightIndex index = indexOf(level);
    const level::ThingLightFrame frame = level::traceThingLights(level, index, 0, kEye, kAhead, 0.0);
    check(frame.wanted == 40 && frame.lit.size() == level::kThingLightSlots && frame.unlit.size() == 8,
        "a frame with forty lights keeps thirty-two");
    // Rooms 0 to 2 are complete; of room 3 the two placed last get the remaining places.
    check(frame.lit[0] == placed[9] && frame.lit[29] == placed[20] && frame.lit[30] == placed[39]
            && frame.lit[31] == placed[38] && frame.unlit.front() == placed[37] && frame.unlit.back() == placed[30],
        "the ones left out are the last the engine comes to, not the farthest or the dimmest");

    // An actor that reaches the last place with its own light has none left for its headlight.
    Level edge = corridor(2);
    addTemplate(edge, "lamp", "none", { { "light", "0.4" } });
    addTemplate(edge, "torch", "none",
        { { "type", "actor" }, { "typeflags", "0x4" }, { "lightintensity", "0.5" }, { "light", "0.2" } });
    const std::int32_t lastLamp = place(edge, "lamp", 1);
    const std::int32_t torch = place(edge, "torch", 1);
    for ( int i = 0; i < 31; ++i )
    {
        place(edge, "lamp", 0);
    }
    const level::ThingLightFrame full = level::traceThingLights(edge, indexOf(edge), 0, kEye, kAhead, 0.0);
    check(full.wanted == 34 && full.lit.size() == 32 && full.lit.back() == torch
            && full.unlit == std::vector<std::int32_t>{ lastLamp },
        "an actor's own light can take the last place and leave its headlight without one");
}

void testSectorsOutOfViewWithinReach()
{
    // Rooms are one unit long, so an adjoin is 0.5 from the middle of the rooms on both sides of it.
    Level level = corridor(5);
    addTemplate(level, "lamp", "none", { { "light", "0.4" } });
    addTemplate(level, "unseen", "lamp", { { "thingflags", "0x11" } });
    const std::int32_t own = place(level, "lamp", 0);
    const std::int32_t next = place(level, "lamp", 1);
    const std::int32_t hidden = place(level, "unseen", 1);
    const std::int32_t second = place(level, "lamp", 2);
    const std::int32_t third = place(level, "lamp", 3);
    const level::ThingLightIndex index = indexOf(level);

    const level::ThingLightFrame turned = level::traceThingLights(level, index, 0, kEye, kBehind, 0.0);
    check(turned.visibleSectors == 1 && turned.wanted == 4 && turned.wantedByNeighbours == 3,
        "with the corridor behind the camera, its nearest rooms still give their lights");
    // Room 1 is entered at 0. Room 2 lies 0.5 + 0.5 + 0.5 = 1.5 along, room 3 at 2.5.
    check(turned.lit == std::vector<std::int32_t>{ own, hidden, next, second }
            && std::find(turned.lit.begin(), turned.lit.end(), third) == turned.lit.end(),
        "a sector out of view gives light while the way to it is under two units, flag 0x10 or not");

    // Sound may pass an adjoin that sight does not: such an adjoin is no way for light.
    Level shut = level;
    for ( const std::size_t room : { std::size_t{ 0 }, std::size_t{ 1 } } )
    {
        for ( Surface& surface : shut.sectors[room].surfaces )
        {
            if ( surface.adjoin && surface.adjoin->sector == static_cast<std::int32_t>(1 - room) )
            {
                surface.adjoinFlags = SAF_Move | SAF_AllowSoundPass;
            }
        }
    }
    const level::ThingLightFrame closed = level::traceThingLights(shut, indexOf(shut), 0, kEye, kBehind, 0.0);
    check(closed.wanted == 1 && closed.lit == std::vector<std::int32_t>{ own },
        "light does not come through an adjoin without the visible flag");

    // Lights in view come before lights from out of view, whatever their sectors' numbers.
    Level crowded = corridor(3);
    addTemplate(crowded, "lamp", "none", { { "light", "0.4" } });
    for ( int i = 0; i < 31; ++i )
    {
        place(crowded, "lamp", 1);
    }
    const std::int32_t inView = place(crowded, "lamp", 0);
    const level::ThingLightFrame facingAway = level::traceThingLights(crowded, indexOf(crowded), 0, kEye, kBehind, 0.0);
    check(facingAway.wanted == 32 && facingAway.unlit.empty() && facingAway.lit.front() == inView
            && facingAway.wantedByNeighbours == 31,
        "the camera's own sector is served first");
}

void testDistancesAreTheOnesAJklStates()
{
    // A JKL states an adjoin's distance to two decimals. Rooms 1.332 long have their adjoins 0.666 from the middle,
    // written 0.67, so the second room out of view is 2.01 along: out of reach. Unrounded it would be 1.998.
    Level level = corridor(4, 1.332);
    addTemplate(level, "lamp", "none", { { "light", "0.4" } });
    const std::int32_t next = place(level, "lamp", 1);
    place(level, "lamp", 2);
    const level::ThingLightIndex index = indexOf(level);
    const std::int32_t out = faceToward(level.sectors[0], TVector::Create(0, -1, 0));
    check(out >= 0 && index.adjoinDistance.size() == 4
            && index.adjoinDistance[0][static_cast<std::size_t>(out)] == 0.67,
        "an adjoin's distance is the one the level file states");
    const TVector eye = TVector::Create(0.5, 0.5, 0.5);
    const level::ThingLightFrame frame = level::traceThingLights(level, index, 0, eye, kBehind, 0.0);
    check(frame.wanted == 1 && frame.lit == std::vector<std::int32_t>{ next },
        "reach is measured with the stated distances");

    // Rooms 1.328 long: 0.66 each, 1.98 along, within reach.
    Level shorter = corridor(4, 1.328);
    addTemplate(shorter, "lamp", "none", { { "light", "0.4" } });
    place(shorter, "lamp", 1);
    place(shorter, "lamp", 2);
    check(level::traceThingLights(shorter, indexOf(shorter), 0, eye, kBehind, 0.0).wanted == 2,
        "and a room just short enough is within it");
}

void testAuditKeepsEachViewpointsHeaviestFrame()
{
    Level level = corridor(6);
    addTemplate(level, "lamp", "none", { { "light", "0.4" } });
    for ( std::int32_t room = 2; room < 6; ++room )
    {
        for ( int i = 0; i < 9; ++i )
        {
            place(level, "lamp", room);
        }
    }
    const level::ThingLightIndex index = indexOf(level);
    const std::vector<level::RenderViewpoint> viewpoints = level::sectorCentreViewpoints(level);
    level::ThingLightBudgetOptions options{};
    options.yawSteps = 4;
    options.pitchDegrees = { 0.0 };
    const level::ThingLightBudgetReport report = level::auditThingLightBudget(level, index, viewpoints, options);
    check(report.complete && report.viewpoints == 6 && report.frames == 24 && report.views.size() == 6,
        "the audit traces every heading from every viewpoint");
    // From room 0 looking up the corridor all 36 are in view. From room 5 looking back, its own nine and the
    // 27 of rooms 4 to 2.
    check(report.views.front().wanted == 36 && report.views.front().unlitCount == 4
            && report.views.front().unlit.size() == 4 && report.overLimit >= 2,
        "a viewpoint is judged by the frame that asks for most");
    check(std::is_sorted(report.views.begin(), report.views.end(),
              [](const level::ThingLightBudgetView& a, const level::ThingLightBudgetView& b)
              {
                  return a.wanted != b.wanted ? a.wanted > b.wanted : a.sector < b.sector;
              }),
        "viewpoints are listed with the one that asks for most first");
    const auto room0 = std::find_if(report.views.begin(), report.views.end(),
        [](const level::ThingLightBudgetView& view) { return view.sector == 0; });
    check(room0 != report.views.end() && room0->wanted == 36 && room0->yawDegrees == 0.0 && room0->visibleSectors == 6,
        "with the heading of that frame");

    // Nine lamps in each of three rooms: 27 asked for, five places free. That is within the list and tight.
    Level snug = corridor(3);
    addTemplate(snug, "lamp", "none", { { "light", "0.4" } });
    for ( std::int32_t room = 0; room < 3; ++room )
    {
        for ( int i = 0; i < 9; ++i )
        {
            place(snug, "lamp", room);
        }
    }
    const level::ThingLightBudgetReport tight = level::auditThingLightBudget(snug, indexOf(snug),
        level::sectorCentreViewpoints(snug), options);
    check(tight.overLimit == 0 && tight.tight == 3 && tight.views.front().wanted == 27
            && tight.views.front().unlitCount == 0,
        "a viewpoint that leaves fewer places than the reserve is counted as tight");
    options.reserve = 5;
    check(level::auditThingLightBudget(snug, indexOf(snug), level::sectorCentreViewpoints(snug), options).tight == 0,
        "against the reserve that was asked for");

    // Fifteen lamps in each of three rooms: 45 asked for, 13 left out, of which a row names the first eight.
    Level packed = corridor(3);
    addTemplate(packed, "lamp", "none", { { "light", "0.4" } });
    for ( std::int32_t room = 0; room < 3; ++room )
    {
        for ( int i = 0; i < 15; ++i )
        {
            place(packed, "lamp", room);
        }
    }
    const level::ThingLightBudgetReport many = level::auditThingLightBudget(packed, indexOf(packed),
        level::sectorCentreViewpoints(packed), options);
    // From room 0: rooms 0 and 1 take 30 places, room 2 gives things 44 and 43 the last two; 42 is the first out.
    check(many.overLimit == 3 && many.views.front().sector == 0 && many.views.front().wanted == 45
            && many.views.front().unlitCount == 13 && many.views.front().unlit.size() == 8
            && many.views.front().unlit.front() == 42,
        "a row counts every Thing left out and names the first eight");

    options.workLimit = 3;
    const level::ThingLightBudgetReport starved = level::auditThingLightBudget(level, index, viewpoints, options);
    check(!starved.complete && starved.viewpoints < 6, "an audit that runs out of work says so");
    options = {};
    options.yawSteps = 0;
    check(!level::auditThingLightBudget(level, index, viewpoints, options).complete,
        "an audit without headings checks nothing and says so");

    const level::RenderViewpoint turned{ 0, kEye, level::RenderHeading{ kBehind, 0.0 } };
    const level::ThingLightBudgetReport one = level::auditThingLightBudget(level, index, std::span(&turned, 1));
    // Looking at the end wall of room 0: room 1 behind the camera is empty, and room 2 is 1.5 along.
    check(one.frames == 1 && one.views.size() == 1 && one.views[0].wanted == 9 && one.views[0].wantedByNeighbours == 9
            && one.views[0].visibleSectors == 1 && one.views[0].yawDegrees == kBehind,
        "a viewpoint with a heading of its own is one frame");
}

} // namespace
} // namespace sed::tests

int main()
{
    using namespace sed::tests;
    try
    {
        testWhichThingsGiveLight();
        testAFrameTakesLightsInTheEnginesOrder();
        testTheListEndsAtThirtyTwo();
        testSectorsOutOfViewWithinReach();
        testDistancesAreTheOnesAJklStates();
        testAuditKeepsEachViewpointsHeaviestFrame();
    }
    catch ( const std::exception& error )
    {
        check(false, error.what());
    }
    std::cout << "thing-light-budget failures=" << failures << '\n';
    return failures == 0 ? 0 : 1;
}
