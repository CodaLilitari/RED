#include "agent_thing_lights.hpp"

#include "agent_workspace.hpp"
#include "sed/level.hpp"
#include "sed/level/render_budget.hpp"
#include "sed/level/thing_light_budget.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace sed_agent
{
namespace
{

using sed::level::kThingLightSlots;

[[noreturn]] void invalid(const std::string& message)
{
    throw AgentError{ kExitUsage, message, "thingLightsInvalid" };
}

Json number(const double value)
{
    return std::isfinite(value) ? Json::makeNumber(value) : Json{};
}

Json count(const std::size_t value)
{
    return Json::makeNumber(static_cast<double>(value));
}

std::size_t integer(const Json& request, const char* name, const std::size_t minimum, const std::size_t maximum,
    const std::size_t fallback)
{
    const Json* value = request.find(name);
    if ( !value )
    {
        return fallback;
    }
    if ( value->type != Json::Type::Number || !std::isfinite(value->number)
        || value->number < static_cast<double>(minimum) || value->number > static_cast<double>(maximum)
        || std::floor(value->number) != value->number )
    {
        invalid(std::string(name) + " must be a whole number from " + std::to_string(minimum) + " to "
            + std::to_string(maximum));
    }
    return static_cast<std::size_t>(value->number);
}

std::int32_t sectorIndex(const sed::Level& level, const Json& value, const char* name)
{
    if ( value.type != Json::Type::Number || !std::isfinite(value.number) || value.number < 0
        || std::floor(value.number) != value.number || value.number >= static_cast<double>(level.sectors.size()) )
    {
        invalid(std::string(name) + " must name existing sectors");
    }
    return static_cast<std::int32_t>(value.number);
}

// The same viewpoints the renderBudget query takes, so one request body serves both.
std::vector<sed::level::RenderViewpoint> viewpointsOf(const sed::Level& level, const Json& request)
{
    std::vector<sed::level::RenderViewpoint> viewpoints{};
    const Json* given = request.find("viewpoints");
    const Json* chosen = request.find("sectors");
    if ( given && chosen )
    {
        invalid("Give viewpoints or sectors, not both");
    }
    if ( !given )
    {
        viewpoints = sed::level::sectorCentreViewpoints(level);
        if ( chosen )
        {
            if ( chosen->type != Json::Type::Array || chosen->array.empty() || chosen->array.size() > 4096 )
            {
                invalid("sectors must list 1..4096 sectors");
            }
            std::set<std::int32_t> wanted{};
            for ( const Json& value : chosen->array )
            {
                wanted.insert(sectorIndex(level, value, "sectors"));
            }
            std::erase_if(viewpoints, [&wanted](const sed::level::RenderViewpoint& viewpoint)
            {
                return !wanted.contains(viewpoint.sector);
            });
        }
        return viewpoints;
    }
    if ( given->type != Json::Type::Array || given->array.empty() || given->array.size() > 4096 )
    {
        invalid("viewpoints must list 1..4096 positions");
    }
    for ( const Json& entry : given->array )
    {
        const Json* position = entry.isObject() ? entry.find("position") : nullptr;
        if ( !position || position->type != Json::Type::Array || position->array.size() != 3 )
        {
            invalid("Each viewpoint needs position [x, y, z]");
        }
        for ( const auto& [key, value] : entry.object )
        {
            (void)value;
            if ( key != "position" && key != "sector" && key != "yawDegrees" && key != "pitchDegrees" )
            {
                invalid("Unknown viewpoint field: " + key);
            }
        }
        double xyz[3]{};
        for ( std::size_t axis = 0; axis < 3; ++axis )
        {
            const Json& coordinate = position->array[axis];
            if ( coordinate.type != Json::Type::Number || !std::isfinite(coordinate.number)
                || std::abs(coordinate.number) > 1000000.0 )
            {
                invalid("Viewpoint coordinates must be finite numbers within +/-1000000");
            }
            xyz[axis] = coordinate.number;
        }
        sed::level::RenderViewpoint viewpoint{};
        viewpoint.position = sed::TVector{ xyz[0], xyz[1], xyz[2] };
        if ( const Json* sector = entry.find("sector") )
        {
            viewpoint.sector = sectorIndex(level, *sector, "viewpoint sector");
        }
        else if ( const auto found = sed::level::sectorContainingPoint(level, viewpoint.position) )
        {
            viewpoint.sector = *found;
        }
        else
        {
            throw AgentError{ kExitRefusal, "A viewpoint is not inside any sector; give its sector",
                "thingLightsViewpointOutside" };
        }
        const Json* yaw = entry.find("yawDegrees");
        const Json* pitch = entry.find("pitchDegrees");
        if ( pitch && !yaw )
        {
            invalid("A viewpoint's pitchDegrees needs its yawDegrees");
        }
        if ( yaw )
        {
            if ( yaw->type != Json::Type::Number || !std::isfinite(yaw->number) || std::abs(yaw->number) > 360
                || (pitch && (pitch->type != Json::Type::Number || !std::isfinite(pitch->number)
                                 || std::abs(pitch->number) > 89)) )
            {
                invalid("A viewpoint's yawDegrees must be within +/-360 and its pitchDegrees within +/-89");
            }
            viewpoint.heading = sed::level::RenderHeading{ yaw->number, pitch ? pitch->number : 0.0 };
        }
        viewpoints.push_back(viewpoint);
    }
    return viewpoints;
}

Json thingRow(const sed::Level& level, const std::int32_t index)
{
    Json row = Json::makeObject();
    row.set("thing", number(index));
    if ( index >= 0 && static_cast<std::size_t>(index) < level.things.size() )
    {
        const sed::Thing& thing = level.things[static_cast<std::size_t>(index)];
        row.set("template", Json::makeString(!thing.templateName.empty() ? thing.templateName : thing.name));
        row.set("sector", number(thing.sector));
    }
    return row;
}

constexpr const char* kNote =
    "Counts the Things placed in the level as it starts. Sabers, shots, explosions and lights a COG turns on take "
    "places too, and Things that move change the order. JK.EXE, OpenJKDF2, OpenJKDF2-MotS-Fixes and JKWeb all keep "
    "32 places. Read from the engine source, not measured in a game.";

} // namespace

Json queryThingLights(const sed::Level& level, const Json& request)
{
    for ( const auto& [key, value] : request.object )
    {
        if ( key == "schemaVersion" )
        {
            if ( value.type != Json::Type::Number || value.number != 1 )
            {
                invalid("unsupported schemaVersion (expected 1)");
            }
            continue;
        }
        if ( key != "collection" && key != "offset" && key != "limit" && key != "viewpoints" && key != "sectors"
            && key != "yawSteps" && key != "pitchDegrees" && key != "fieldOfViewDegrees" && key != "reserve"
            && key != "inputSha256" && key != "sourceRevision" )
        {
            invalid("Unknown thingLights field: " + key);
        }
    }
    if ( level.kind != sed::ProjectType::JKDF2 && level.kind != sed::ProjectType::MOTS )
    {
        throw AgentError{ kExitRefusal, "thingLights describes the JK and MotS renderer", "thingLightsUnsupported" };
    }
    const std::size_t offset = integer(request, "offset", 0, std::numeric_limits<std::int32_t>::max(), 0);
    const std::size_t limit = integer(request, "limit", 1, 200, 20);
    sed::level::ThingLightBudgetOptions options{};
    options.yawSteps = integer(request, "yawSteps", 1, 72, 16);
    options.reserve = integer(request, "reserve", 0, kThingLightSlots, 8);
    if ( const Json* value = request.find("fieldOfViewDegrees") )
    {
        if ( value->type != Json::Type::Number || !std::isfinite(value->number) || value->number < 5
            || value->number > 179 )
        {
            invalid("fieldOfViewDegrees must be a number in 5..179");
        }
        options.camera.horizontalFovDegrees = value->number;
    }
    if ( const Json* value = request.find("pitchDegrees") )
    {
        if ( value->type != Json::Type::Array || value->array.empty() || value->array.size() > 9 )
        {
            invalid("pitchDegrees must list 1..9 angles");
        }
        options.pitchDegrees.clear();
        for ( const Json& pitch : value->array )
        {
            if ( pitch.type != Json::Type::Number || !std::isfinite(pitch.number) || pitch.number < -89
                || pitch.number > 89 )
            {
                invalid("pitchDegrees angles must be numbers in -89..89");
            }
            options.pitchDegrees.push_back(pitch.number);
        }
    }
    const std::vector<sed::level::RenderViewpoint> viewpoints = viewpointsOf(level, request);

    const sed::level::ThingLightSources found = sed::level::collectThingLightSources(level);
    const sed::level::ThingLightIndex index = sed::level::buildThingLightIndex(level, found.sources);
    const sed::level::ThingLightBudgetReport report = sed::level::auditThingLightBudget(level, index, viewpoints,
        options);

    Json sources = Json::makeObject();
    std::size_t places = 0;
    std::size_t headlights = 0;
    std::size_t passedOver = 0;
    for ( const sed::level::ThingLightSource& source : found.sources )
    {
        places += source.slots();
        headlights += source.headlight > 0.0 ? 1 : 0;
        passedOver += source.onlyFromNeighbours ? 1 : 0;
    }
    sources.set("things", count(found.sources.size()));
    sources.set("places", count(places));
    sources.set("headlights", count(headlights));
    sources.set("passedOverInView", count(passedOver));
    sources.set("unresolvedTemplates", count(found.unresolved.size()));
    Json unresolved = Json::makeArray();
    for ( std::size_t i = 0; i < std::min(limit, found.unresolved.size()); ++i )
    {
        unresolved.array.push_back(thingRow(level, found.unresolved[i]));
    }
    sources.set("unresolvedThings", std::move(unresolved));

    Json items = Json::makeArray();
    for ( std::size_t at = offset; at < report.views.size() && items.array.size() < limit; ++at )
    {
        const sed::level::ThingLightBudgetView& view = report.views[at];
        Json item = Json::makeObject();
        item.set("sector", number(view.sector));
        Json position = Json::makeArray();
        position.array = { number(view.position.x), number(view.position.y), number(view.position.z) };
        item.set("position", std::move(position));
        item.set("yawDegrees", number(view.yawDegrees));
        item.set("pitchDegrees", number(view.pitchDegrees));
        item.set("visibleSectors", count(view.visibleSectors));
        item.set("wanted", count(view.wanted));
        item.set("fromSectorsOutOfView", count(view.wantedByNeighbours));
        item.set("free", count(kThingLightSlots - std::min(view.wanted, kThingLightSlots)));
        item.set("overLimit", Json::makeBool(view.wanted > kThingLightSlots));
        item.set("unlitCount", count(view.unlitCount));
        Json unlit = Json::makeArray();
        for ( const std::int32_t thing : view.unlit )
        {
            unlit.array.push_back(thingRow(level, thing));
        }
        item.set("unlitThings", std::move(unlit));
        if ( !view.complete )
        {
            item.set("complete", Json::makeBool(false));
        }
        items.array.push_back(std::move(item));
    }

    Json camera = Json::makeObject();
    camera.set("fieldOfViewDegrees", number(options.camera.horizontalFovDegrees));
    camera.set("width", number(options.camera.width));
    camera.set("height", number(options.camera.height));
    camera.set("yawSteps", count(options.yawSteps));
    Json pitches = Json::makeArray();
    for ( const double pitch : options.pitchDegrees )
    {
        pitches.array.push_back(number(pitch));
    }
    camera.set("pitchDegrees", std::move(pitches));

    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("query"));
    out.set("collection", Json::makeString("thingLights"));
    out.set("scope", Json::makeString("thing-light-list"));
    out.set("slots", count(kThingLightSlots));
    out.set("reserve", count(options.reserve));
    out.set("sources", std::move(sources));
    out.set("camera", std::move(camera));
    out.set("viewpoints", count(report.viewpoints));
    out.set("frames", count(report.frames));
    out.set("complete", Json::makeBool(report.complete));
    out.set("maxWanted", count(report.views.empty() ? 0 : report.views.front().wanted));
    out.set("overLimit", count(report.overLimit));
    out.set("tight", count(report.tight));
    out.set("total", count(report.views.size()));
    out.set("offset", count(offset));
    const std::size_t end = offset + items.array.size();
    out.set("nextOffset", end < report.views.size() ? count(end) : Json{});
    out.set("items", std::move(items));
    out.set("note", Json::makeString(kNote));
    out.set("runtimeVerified", Json::makeBool(false));
    return out;
}

} // namespace sed_agent
