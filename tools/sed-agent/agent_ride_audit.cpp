#include "agent_ride_audit.hpp"

#include "agent_workspace.hpp"

#include "sed/level/geometry.hpp"
#include "sed/level/ride_audit.hpp"
#include "sed/text.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace sed_agent
{
namespace
{

[[noreturn]] void invalid(const std::string& message)
{
    throw AgentError{ kExitUsage, message, "rideAuditInvalid" };
}

void onlyFields(const Json& object, const std::initializer_list<std::string_view> allowed, const std::string& where)
{
    for ( const auto& [name, value] : object.object )
    {
        (void)value;
        if ( std::find(allowed.begin(), allowed.end(), name) == allowed.end() )
        {
            invalid("Unknown field '" + name + "' in " + where);
        }
    }
}

double boundedNumber(const Json& value, const double minimum, const double maximum, const std::string& name)
{
    if ( value.type != Json::Type::Number || !std::isfinite(value.number) || value.number < minimum || value.number > maximum )
    {
        invalid("'" + name + "' must be a number within " + std::to_string(minimum) + ".." + std::to_string(maximum));
    }
    return value.number;
}

std::vector<std::int32_t> indices(const Json& list, const std::size_t count, const std::string& name)
{
    if ( list.type != Json::Type::Array || list.array.empty() || list.array.size() > kMaxRideRoutePoints )
    {
        invalid("'" + name + "' must list 1.." + std::to_string(kMaxRideRoutePoints) + " records");
    }
    std::vector<std::int32_t> out;
    for ( const Json& value : list.array )
    {
        const double index = boundedNumber(value, 0.0, static_cast<double>(count) - 1.0, name);
        if ( std::floor(index) != index )
        {
            invalid("'" + name + "' must hold whole numbers");
        }
        out.push_back(static_cast<std::int32_t>(index));
    }
    return out;
}

void readRoute(const sed::Level& level, const Json& route, sed::level::RideAuditOptions& options)
{
    if ( !route.isObject() )
    {
        invalid("'route' must be an object with points, things or sectors");
    }
    onlyFields(route, { "points", "things", "sectors", "closed" }, "route");
    const Json* points = route.find("points");
    const Json* things = route.find("things");
    const Json* sectors = route.find("sectors");
    if ( (points != nullptr) + (things != nullptr) + (sectors != nullptr) != 1 )
    {
        invalid("'route' takes exactly one of points, things and sectors");
    }
    if ( points )
    {
        if ( points->type != Json::Type::Array || points->array.empty() || points->array.size() > kMaxRideRoutePoints )
        {
            invalid("'route.points' must list 1.." + std::to_string(kMaxRideRoutePoints) + " points");
        }
        for ( const Json& point : points->array )
        {
            if ( point.type != Json::Type::Array || point.array.size() != 3 )
            {
                invalid("'route.points' entries must be [x, y, z]");
            }
            constexpr double kLimit = 1.0e6;
            options.route.push_back({ boundedNumber(point.array[0], -kLimit, kLimit, "route.points"),
                boundedNumber(point.array[1], -kLimit, kLimit, "route.points"),
                boundedNumber(point.array[2], -kLimit, kLimit, "route.points") });
        }
    }
    if ( things )
    {
        for ( const std::int32_t index : indices(*things, level.things.size(), "route.things") )
        {
            const sed::Thing& thing = level.things[static_cast<std::size_t>(index)];
            options.route.push_back({ thing.x, thing.y, thing.z });
        }
    }
    if ( sectors )
    {
        for ( const std::int32_t index : indices(*sectors, level.sectors.size(), "route.sectors") )
        {
            options.route.push_back(sed::level::sectorCalcCenter(level.sectors[static_cast<std::size_t>(index)]));
        }
    }
    if ( const Json* closed = route.find("closed") )
    {
        if ( closed->type != Json::Type::Bool )
        {
            invalid("'route.closed' must be true or false");
        }
        options.closed = closed->boolean;
    }
}

void readVehicle(const Json& vehicle, sed::level::RideVehicle& out)
{
    if ( !vehicle.isObject() )
    {
        invalid("'vehicle' must be an object");
    }
    onlyFields(vehicle, { "halfWidth", "nose", "tail", "headroom", "stepUp", "mountTolerance" }, "vehicle");
    const std::array<std::pair<const char*, double*>, 6> sizes{ { { "halfWidth", &out.halfWidth }, { "nose", &out.nose },
        { "tail", &out.tail }, { "headroom", &out.headroom }, { "stepUp", &out.stepUp }, { "mountTolerance", &out.mountTolerance } } };
    for ( const auto& [name, value] : sizes )
    {
        if ( const Json* given = vehicle.find(name) )
        {
            *value = boundedNumber(*given, kMinRideVehicleSize, kMaxRideVehicleSize, std::string("vehicle.") + name);
        }
    }
}

const char* severityName(const sed::level::RideSeverity severity) noexcept
{
    switch ( severity )
    {
        case sed::level::RideSeverity::Error: return "error";
        case sed::level::RideSeverity::Warning: return "warning";
        case sed::level::RideSeverity::Advisory: break;
    }
    return "advisory";
}

Json count(const std::size_t value)
{
    return Json::makeNumber(static_cast<double>(value));
}

} // namespace

sed::assets::Templates templatesInJkl(const std::string_view text)
{
    std::istringstream in{ std::string(text) };
    std::string rows;
    std::string line;
    bool isInside = false;
    while ( std::getline(in, line) )
    {
        const std::string trimmed = sed::text::lowerAscii(sed::text::trim(line));
        if ( trimmed.starts_with("section:") )
        {
            isInside = trimmed.find("templates") != std::string::npos;
        }
        else if ( isInside && trimmed == "end" )
        {
            break;
        }
        else if ( isInside && !trimmed.starts_with("world templates") )
        {
            rows += line + "\n";
        }
    }
    std::istringstream found(rows);
    return sed::assets::loadTemplates(found);
}

Json rideAuditReport(const sed::Level& level, const Json& request, const sed::assets::Templates* const templates)
{
    onlyFields(request, { "schemaVersion", "inputSha256", "route", "vehicles", "vehicle", "maxExamples", "resourceRoots", "gobs",
        "templateSource" }, "ride-audit request");
    sed::level::RideAuditOptions options{};
    options.templates = templates;
    if ( const Json* route = request.find("route") )
    {
        readRoute(level, *route, options);
    }
    if ( const Json* vehicles = request.find("vehicles") )
    {
        options.vehicles = indices(*vehicles, level.things.size(), "vehicles");
    }
    if ( const Json* vehicle = request.find("vehicle") )
    {
        readVehicle(*vehicle, options.vehicle);
    }
    if ( const Json* most = request.find("maxExamples") )
    {
        options.maxExamples = static_cast<std::size_t>(boundedNumber(*most, 1.0, kMaxRideExamples, "maxExamples"));
    }

    const auto report = sed::level::levelAuditRide(level, options);
    Json findings = Json::makeArray();
    for ( const auto& finding : report.findings )
    {
        Json examples = Json::makeArray();
        for ( const auto& example : finding.examples )
        {
            Json place = Json::makeObject();
            const std::array<std::pair<const char*, std::int32_t>, 3> parts{ { { "sector", example.sector },
                { "surface", example.surface }, { "thing", example.thing } } };
            for ( const auto& [name, index] : parts )
            {
                if ( index >= 0 )
                {
                    place.set(name, Json::makeNumber(index));
                }
            }
            Json position = Json::makeArray();
            position.array = { Json::makeNumber(example.position.x), Json::makeNumber(example.position.y),
                Json::makeNumber(example.position.z) };
            place.set("position", std::move(position));
            examples.array.push_back(std::move(place));
        }
        Json row = Json::makeObject();
        row.set("code", Json::makeString(finding.code));
        row.set("severity", Json::makeString(severityName(finding.severity)));
        row.set("count", count(finding.count));
        row.set("message", Json::makeString(finding.message));
        row.set("examples", std::move(examples));
        findings.array.push_back(std::move(row));
    }
    Json route = Json::makeObject();
    route.set("checked", Json::makeBool(report.routeChecked));
    route.set("rideable", Json::makeBool(report.routeComplete));
    if ( report.routeChecked )
    {
        route.set("points", count(options.route.size()));
        route.set("length", Json::makeNumber(report.routeLength));
        route.set("samples", count(report.routeSamples));
        route.set("minWidth", Json::makeNumber(report.routeMinWidth));
        route.set("minHeadroom", Json::makeNumber(report.routeMinHeadroom));
    }
    Json notChecked = Json::makeArray();
    for ( const std::string& text : report.notChecked )
    {
        notChecked.array.push_back(Json::makeString(text));
    }
    Json out = Json::makeObject();
    out.set("errorCount", count(report.errorCount));
    out.set("warningCount", count(report.warningCount));
    out.set("advisoryCount", count(report.advisoryCount));
    out.set("playerStarts", count(report.playerStarts));
    out.set("vehicles", count(report.vehicles));
    out.set("reachableSectors", count(report.reachableSectors));
    out.set("route", std::move(route));
    out.set("findings", std::move(findings));
    out.set("notChecked", std::move(notChecked));
    return out;
}

} // namespace sed_agent
