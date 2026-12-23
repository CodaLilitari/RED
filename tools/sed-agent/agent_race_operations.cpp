#include "agent_race_operations.hpp"

#include "agent_request.hpp"
#include "agent_workspace.hpp"

#include "sed/assets/cog_script.hpp"
#include "sed/level/race_assistants.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace sed_agent
{
namespace
{

constexpr RequestReader kRequest{ "raceInvalid" };
constexpr std::string_view kSwoops = "swoopAssistant";
constexpr std::string_view kRace = "raceAssistant";

/** The courses in the order in which the race script numbers them. */
constexpr std::array<std::string_view, 3> kCourses{ "main", "sprint", "free" };

std::vector<sed::CogValue> symbols(const std::filesystem::path& library, const std::string_view script)
{
    std::ifstream file(library / script, std::ios::binary);
    const std::string text{ std::istreambuf_iterator<char>(file), {} };
    auto loaded = sed::assets::loadCogSymbolsFromTextResult(text, false);
    if ( !loaded.loaded() )
    {
        throw AgentError{ kExitRefusal, "RED's template library has no readable " + std::string(script), "assistantScriptUnavailable" };
    }
    return std::move(loaded.symbols);
}

std::vector<std::int32_t> things(const sed::Level& level, const Json& operation, const std::string& name, const std::size_t most)
{
    std::vector<std::int32_t> out;
    if ( const Json* list = operation.find(name) )
    {
        for ( const Json& entry : kRequest.entries(*list, most, name) )
        {
            out.push_back(kRequest.index(entry, level.things.size(), name));
        }
    }
    return out;
}

std::optional<std::int32_t> thing(const sed::Level& level, const Json& operation, const std::string& name)
{
    const Json* value = operation.find(name);
    return value ? std::optional<std::int32_t>(kRequest.index(*value, level.things.size(), name)) : std::nullopt;
}

void readInteger(const Json& operation, const std::string& name, std::int32_t& out)
{
    if ( const Json* value = operation.find(name) )
    {
        out = kRequest.integer(*value, name);
    }
}

/** A barrier and the courses on which it stands; `raised` counts the barriers as bits, course by course. */
void readBarrier(const sed::Level& level, const Json& barrier, sed::level::RaceAssistantRequest& out)
{
    kRequest.requireObject(barrier, { "thing", "standsOn" }, "a barrier");
    const auto which = thing(level, barrier, "thing");
    const Json* courses = barrier.find("standsOn");
    if ( !which || !courses )
    {
        kRequest.invalid("A barrier needs its 'thing' and the courses it 'standsOn'");
    }
    for ( const Json& name : kRequest.entries(*courses, kCourses.size(), "standsOn") )
    {
        const auto course = name.type == Json::Type::String
            ? std::find(kCourses.begin(), kCourses.end(), name.str) : kCourses.end();
        if ( course == kCourses.end() )
        {
            kRequest.invalid("A barrier stands on main, sprint or free");
        }
        out.raised[static_cast<std::size_t>(course - kCourses.begin())] |= 1U << out.barriers.size();
    }
    out.barriers.push_back(*which);
}

sed::level::RaceAssistantRequest readRace(const sed::Level& level, const Json& operation)
{
    using namespace sed::level;
    kRequest.requireObject(operation, { "op", "line", "gates", "sprintGates", "plates", "grid", "waters", "waterSize", "goPost",
        "coursePost", "barriers", "laps", "sprintLaps", "reach", "names", "lights" }, std::string(kRace));
    RaceAssistantRequest out{};
    const auto line = thing(level, operation, "line");
    if ( !line )
    {
        kRequest.invalid("A race needs its 'line'");
    }
    out.line = *line;
    out.gates = things(level, operation, "gates", kMaxRaceGates);
    out.sprintGates = things(level, operation, "sprintGates", kMaxRaceSprintGates);
    out.plates = things(level, operation, "plates", kMaxRacePlates);
    out.grid = things(level, operation, "grid", kMaxRaceGrid);
    out.waters = things(level, operation, "waters", kMaxRaceWaters);
    out.goPost = thing(level, operation, "goPost");
    out.coursePost = thing(level, operation, "coursePost");
    kRequest.readNumber(operation, "waterSize", out.waterSize);
    kRequest.readNumber(operation, "reach", out.reach);
    readInteger(operation, "laps", out.laps);
    readInteger(operation, "sprintLaps", out.sprintLaps);
    readInteger(operation, "names", out.names);
    if ( const Json* lights = operation.find("lights") )
    {
        out.lights = kRequest.word(*lights, 31, "lights");
    }
    if ( const Json* barriers = operation.find("barriers") )
    {
        for ( const Json& barrier : kRequest.entries(*barriers, kMaxRaceBarriers, "barriers") )
        {
            readBarrier(level, barrier, out);
        }
    }
    return out;
}

sed::level::RaceAssistantResult place(sed::Level& level, const Json& operation, const std::filesystem::path& library)
{
    using namespace sed::level;
    if ( operation.find("op")->str == kSwoops )
    {
        kRequest.requireObject(operation, { "op", "bikes" }, std::string(kSwoops));
        const auto bikes = things(level, operation, "bikes", kMaxLevelSwoops);
        if ( bikes.empty() )
        {
            kRequest.invalid("swoopAssistant needs the 'bikes' that players shall ride");
        }
        return levelSwoopAssistant(level, bikes, { symbols(library, kSwoopFleetScript), symbols(library, kSwoopRideScript),
            symbols(library, kSwoopAuxScript), symbols(library, kSwoopRamScript) });
    }
    const RaceAssistantRequest race = readRace(level, operation);
    return levelRaceAssistant(level, race, { symbols(library, kRaceLapScript), symbols(library, kRaceControlScript),
        symbols(library, kSwoopRideScript) });
}

} // namespace

bool isRaceOperation(const std::string_view name) noexcept
{
    return name == kSwoops || name == kRace;
}

Json applyRaceOperation(sed::Level& level, const Json& operation, const std::filesystem::path& library)
{
    const auto result = place(level, operation, library);
    if ( !result.ok() )
    {
        throw AgentError{ kExitRefusal, result.failure->message, result.failure->code };
    }
    Json cogs = Json::makeArray();
    std::transform(result.cogs.begin(), result.cogs.end(), std::back_inserter(cogs.array),
        [](const std::int32_t cog) { return Json::makeNumber(cog); });
    Json warnings = Json::makeArray();
    std::transform(result.warnings.begin(), result.warnings.end(), std::back_inserter(warnings.array),
        [](const std::string& warning) { return Json::makeString(warning); });
    Json out = Json::makeObject();
    out.set("cogs", std::move(cogs));
    out.set("warnings", std::move(warnings));
    return out;
}

} // namespace sed_agent
