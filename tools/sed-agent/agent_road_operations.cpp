#include "agent_road_operations.hpp"

#include "agent_request.hpp"
#include "agent_workspace.hpp"

#include "sed/level/road_builder.hpp"
#include "sed/text.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace sed_agent
{
namespace
{

constexpr RequestReader kRequest{ "roadInvalid" };
constexpr std::size_t kLongestMaterial = 63;
constexpr std::size_t kLongestName = 31;

sed::TVector point(const Json& value, const std::string& name)
{
    if ( value.type != Json::Type::Array || value.array.size() != 3 )
    {
        kRequest.invalid("'" + name + "' must be [x, y, z]");
    }
    return { kRequest.number(value.array[0], name), kRequest.number(value.array[1], name), kRequest.number(value.array[2], name) };
}

sed::SurfaceRef face(const sed::Level& level, const Json& value, const std::string& name)
{
    if ( value.type != Json::Type::Array || value.array.size() != 2 )
    {
        kRequest.invalid("'" + name + "' must be [sector, surface]");
    }
    const std::int32_t sector = kRequest.index(value.array[0], level.sectors.size(), name);
    return { sector, kRequest.index(value.array[1], level.sectors[static_cast<std::size_t>(sector)].surfaces.size(), name) };
}

sed::level::RoadTexture readTexture(const Json& value, const std::string& name)
{
    sed::level::RoadTexture out{};
    if ( value.type == Json::Type::String )
    {
        out.material = kRequest.word(value, kLongestMaterial, name);
        return out;
    }
    kRequest.requireObject(value, { "material", "pixelsPerUnit", "size" }, "'" + name + "'");
    const Json* material = value.find("material");
    if ( !material )
    {
        kRequest.invalid("'" + name + "' needs a material");
    }
    out.material = kRequest.word(*material, kLongestMaterial, name + ".material");
    kRequest.readNumber(value, "pixelsPerUnit", out.pixelsPerUnit);
    if ( const Json* size = value.find("size") )
    {
        if ( size->type != Json::Type::Array || size->array.size() != 2 )
        {
            kRequest.invalid("'" + name + ".size' must be [width, height] in pixels");
        }
        out.size = { kRequest.number(size->array[0], name + ".size"), kRequest.number(size->array[1], name + ".size") };
    }
    return out;
}

sed::level::RoadStyle readStyle(const Json& value)
{
    kRequest.requireObject(value, { "profile", "flare", "floor", "walls", "ceiling", "curb", "curbHeight", "fitFloor", "open", "glass" },
        "a style");
    sed::level::RoadStyle out{};
    if ( const Json* profile = value.find("profile") )
    {
        using sed::level::RoadProfile;
        constexpr std::array<std::pair<std::string_view, RoadProfile>, 4> kProfiles{ { { "box", RoadProfile::Box },
            { "canyon", RoadProfile::Canyon }, { "arch", RoadProfile::Arch }, { "tube", RoadProfile::Tube } } };
        const auto found = std::find_if(kProfiles.begin(), kProfiles.end(),
            [profile](const auto& entry) { return profile->type == Json::Type::String && entry.first == profile->str; });
        if ( found == kProfiles.end() )
        {
            kRequest.invalid("'profile' must be box, canyon, arch or tube");
        }
        out.profile = found->second;
    }
    kRequest.readNumber(value, "flare", out.flare);
    kRequest.readNumber(value, "curbHeight", out.curbHeight);
    out.fitFloor = kRequest.flag(value, "fitFloor");
    const std::array<std::pair<const char*, sed::level::RoadTexture*>, 4> textures{ { { "floor", &out.floor },
        { "walls", &out.walls }, { "ceiling", &out.ceiling }, { "curb", &out.curb } } };
    for ( const auto& [name, texture] : textures )
    {
        if ( const Json* given = value.find(name) )
        {
            *texture = readTexture(*given, name);
        }
    }
    if ( const Json* glass = value.find("glass") )
    {
        out.glassMaterial = kRequest.word(*glass, kLongestMaterial, "glass");
    }
    if ( const Json* open = value.find("open") )
    {
        const std::array<std::pair<std::string_view, bool*>, 3> sides{ { { "left", &out.openLeft }, { "right", &out.openRight },
            { "top", &out.openTop } } };
        if ( open->type != Json::Type::Array || open->array.empty() )
        {
            kRequest.invalid("'open' must list left, right or top");
        }
        for ( const Json& name : open->array )
        {
            const auto side = std::find_if(sides.begin(), sides.end(),
                [&name](const auto& entry) { return name.type == Json::Type::String && entry.first == name.str; });
            if ( side == sides.end() || *side->second )
            {
                kRequest.invalid("'open' must list left, right or top, each once");
            }
            *side->second = true;
        }
    }
    return out;
}

sed::level::RoadKnot readKnot(const Json& value, const std::size_t styles)
{
    sed::level::RoadKnot out{};
    if ( value.type == Json::Type::Array )
    {
        out.position = point(value, "knots");
        return out;
    }
    kRequest.requireObject(value, { "at", "width", "height", "bankDegrees", "style", "straight" }, "a knot");
    const Json* at = value.find("at");
    if ( !at )
    {
        kRequest.invalid("A knot needs its place, 'at'");
    }
    out.position = point(*at, "at");
    if ( const Json* width = value.find("width") )
    {
        out.width = kRequest.number(*width, "width");
    }
    if ( const Json* height = value.find("height") )
    {
        out.height = kRequest.number(*height, "height");
    }
    kRequest.readNumber(value, "bankDegrees", out.bankDegrees);
    out.straight = kRequest.flag(value, "straight");
    if ( const Json* style = value.find("style") )
    {
        out.style = kRequest.index(*style, styles, "style");
    }
    return out;
}

sed::level::RoadThing readThing(const sed::Level& level, const Json& value, const std::size_t knots)
{
    kRequest.requireObject(
        value, { "template", "name", "distance", "knot", "side", "above", "turn", "count", "every" }, "a Thing on the road");
    sed::level::RoadThing out{};
    const Json* templateName = value.find("template");
    if ( !templateName )
    {
        kRequest.invalid("A Thing on the road needs its 'template'");
    }
    out.templateName = kRequest.word(*templateName, kLongestName, "template");
    if ( std::none_of(level.templates.begin(), level.templates.end(),
             [&out](const sed::ThingTemplate& known) { return sed::text::iequalsAscii(known.name, out.templateName); }) )
    {
        kRequest.invalid("Template '" + out.templateName + "' is not defined in this level");
    }
    if ( const Json* name = value.find("name") )
    {
        out.name = kRequest.word(*name, kLongestName, "name");
    }
    if ( const Json* knot = value.find("knot") )
    {
        out.knot = static_cast<std::size_t>(kRequest.index(*knot, knots, "knot"));
    }
    kRequest.readNumber(value, "distance", out.distance);
    kRequest.readNumber(value, "side", out.side);
    kRequest.readNumber(value, "above", out.above);
    kRequest.readNumber(value, "turn", out.turn);
    kRequest.readNumber(value, "every", out.every);
    if ( const Json* count = value.find("count") )
    {
        out.count = static_cast<std::size_t>(std::max(kRequest.integer(*count, "count"), 0));
    }
    return out;
}

/** New Things must not become the target of a script value that points past the end of the list. */
void checkScripts(const sed::Level& level, const std::optional<sed::level::CogSchemaResolver>& scripts)
{
    if ( level.cogs.empty() )
    {
        return;
    }
    if ( !scripts )
    {
        throw AgentError{ kExitRefusal, "The level has COGs already. Build the road with its Things first, or give the scripts in "
            "'resourceArchives'", "roadRefused" };
    }
    if ( const auto problem = sed::level::validateThingAppend(level, *scripts) )
    {
        throw AgentError{ kExitRefusal, problem->message, "roadRefused" };
    }
}

/** Four decimals say where something stands; more only make the report longer. */
Json rounded(const double value)
{
    return Json::makeNumber(std::round(value * 1.0e4) / 1.0e4 + 0.0);
}

Json place(const sed::level::RoadStation& station)
{
    Json out = Json::makeObject();
    out.set("sector", Json::makeNumber(station.sector));
    out.set("distance", rounded(station.distance));
    out.set("heading", rounded(station.headingDegrees));
    return out;
}

Json faceOrNull(const std::optional<sed::SurfaceRef>& ref)
{
    if ( !ref )
    {
        return Json{};
    }
    Json out = Json::makeArray();
    out.array = { Json::makeNumber(ref->sector), Json::makeNumber(ref->surface) };
    return out;
}

Json report(const sed::level::RoadResult& road, const bool withStations)
{
    Json out = Json::makeObject();
    Json sectors = Json::makeArray();
    for ( const std::int32_t sector : road.sectors )
    {
        sectors.array.push_back(Json::makeNumber(sector));
    }
    Json knots = Json::makeArray();
    for ( const auto& knot : road.knots )
    {
        knots.array.push_back(place(knot));
    }
    Json overlaps = Json::makeArray();
    for ( const auto& [a, b] : road.overlaps )
    {
        Json pair = Json::makeArray();
        pair.array = { Json::makeNumber(a), Json::makeNumber(b) };
        overlaps.array.push_back(std::move(pair));
    }
    out.set("sectors", std::move(sectors));
    out.set("length", rounded(road.length));
    out.set("tightestRadius", std::isfinite(road.tightestRadius) ? rounded(road.tightestRadius) : Json{});
    out.set("windows", Json::makeNumber(static_cast<double>(road.windows)));
    out.set("startFace", faceOrNull(road.startFace));
    out.set("endFace", faceOrNull(road.endFace));
    out.set("overlaps", std::move(overlaps));
    out.set("knots", std::move(knots));
    if ( !road.things.empty() )
    {
        Json things = Json::makeArray();
        for ( const auto& placed : road.things )
        {
            Json row = Json::makeArray();
            for ( const std::int32_t thing : placed )
            {
                row.array.push_back(Json::makeNumber(thing));
            }
            things.array.push_back(std::move(row));
        }
        out.set("things", std::move(things));
    }
    if ( withStations )
    {
        Json stations = Json::makeArray();
        for ( const auto& station : road.stations )
        {
            Json row = place(station);
            Json position = Json::makeArray();
            position.array = { rounded(station.position.x), rounded(station.position.y), rounded(station.position.z) };
            row.set("position", std::move(position));
            row.set("width", rounded(station.width));
            row.set("height", rounded(station.height));
            row.set("bankDegrees", rounded(station.bankDegrees));
            row.set("slope", rounded(station.slope));
            row.set("style", Json::makeNumber(station.style));
            stations.array.push_back(std::move(row));
        }
        out.set("stations", std::move(stations));
    }
    return out;
}

} // namespace

Json applyBuildRoad(
    sed::Level& level, const Json& operation, const std::optional<sed::level::CogSchemaResolver>& scripts)
{
    kRequest.requireObject(operation, { "op", "knots", "closed", "width", "height", "styles", "maxTurnDegrees", "maxSlopeChange", "minLength",
        "maxLength", "outdoorSector", "startAt", "endAt", "things", "listStations" }, "buildRoad");
    sed::level::RoadOptions options{};
    options.closedLoop = kRequest.flag(operation, "closed");
    kRequest.readNumber(operation, "width", options.width);
    kRequest.readNumber(operation, "height", options.height);
    kRequest.readNumber(operation, "maxTurnDegrees", options.maxTurnDegrees);
    kRequest.readNumber(operation, "maxSlopeChange", options.maxSlopeChange);
    kRequest.readNumber(operation, "minLength", options.minLength);
    kRequest.readNumber(operation, "maxLength", options.maxLength);
    if ( const Json* styles = operation.find("styles") )
    {
        for ( const Json& style : kRequest.entries(*styles, kMaxRoadStyles, "styles") )
        {
            options.styles.push_back(readStyle(style));
        }
    }
    const Json* knots = operation.find("knots");
    if ( !knots )
    {
        kRequest.invalid("buildRoad needs 'knots'");
    }
    for ( const Json& knot : kRequest.entries(*knots, kMaxRoadKnots, "knots") )
    {
        options.knots.push_back(readKnot(knot, std::max<std::size_t>(options.styles.size(), 1)));
    }
    if ( const Json* outdoors = operation.find("outdoorSector") )
    {
        options.outdoorSector = kRequest.index(*outdoors, level.sectors.size(), "outdoorSector");
    }
    if ( const Json* start = operation.find("startAt") )
    {
        options.startAt = face(level, *start, "startAt");
    }
    if ( const Json* end = operation.find("endAt") )
    {
        options.endAt = face(level, *end, "endAt");
    }
    if ( const Json* things = operation.find("things") )
    {
        checkScripts(level, scripts);
        for ( const Json& thing : kRequest.entries(*things, kMaxRoadThings, "things") )
        {
            options.things.push_back(readThing(level, thing, options.knots.size()));
        }
    }
    const bool withStations = kRequest.flag(operation, "listStations");
    const auto road = sed::level::levelBuildRoad(level, options);
    if ( !road.ok )
    {
        throw AgentError{ kExitRefusal, road.error, "roadRefused" };
    }
    return report(road, withStations);
}

} // namespace sed_agent
