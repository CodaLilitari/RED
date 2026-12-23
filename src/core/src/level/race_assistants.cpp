#include "sed/level/race_assistants.hpp"

#include "sed/text.hpp"

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <iomanip>
#include <set>
#include <sstream>
#include <tuple>
#include <utility>

namespace sed::level
{
namespace
{

constexpr std::int32_t kFirstProtocolBase = 62000;
constexpr std::int32_t kProtocolStep = 100;

/** Size, saddle and hands of the swp_classic model. The script's own defaults are another bike's. */
constexpr std::array<std::pair<const char*, const char*>, 7> kClassicSwoop{ { { "classic", "1" }, { "nose", "0.486088" },
    { "tail", "0.101182" }, { "halfwidth", "0.1284785" }, { "centerX", "0.0661435" }, { "handModel", "swpovcl.3do" },
    { "povView", "1" } } };

RaceAssistantResult refused(std::string code, std::string message)
{
    RaceAssistantResult out{};
    out.failure = WorkbenchFailure{ std::move(code), std::move(message) };
    return out;
}

bool isThing(const Level& level, const std::int32_t index) noexcept
{
    return index >= 0 && static_cast<std::size_t>(index) < level.things.size();
}

std::string label(const Level& level, const std::int32_t index)
{
    const Thing& thing = level.things[static_cast<std::size_t>(index)];
    return "Thing " + std::to_string(index) + " (" + (thing.name.empty() ? thing.templateName : thing.name) + ")";
}

std::string number(const double value)
{
    std::ostringstream out;
    out << std::setprecision(6) << value;
    return out.str();
}

CogValue* findSymbol(std::vector<CogValue>& values, const std::string_view name) noexcept
{
    const auto found = std::find_if(values.begin(), values.end(),
        [name](const CogValue& value) { return text::iequalsAscii(value.name, name); });
    return found == values.end() ? nullptr : &*found;
}

/** The values of one COG to be placed, checked against the script while they are filled in. */
class CogDraft
{
public:
    CogDraft(const std::string_view script, std::vector<CogValue> values)
        : script_(script), values_(std::move(values))
    {
    }

    void set(const std::string& name, const std::string& value)
    {
        CogValue* const symbol = findSymbol(values_, name);
        if ( !symbol || !symbol->parse(value) )
        {
            missing_ = missing_.empty() ? name : missing_;
        }
    }

    void set(const std::string& name, const std::int32_t value)
    {
        set(name, std::to_string(value));
    }

    /** Fills name0, name1, ... with a list and leaves the rest of them at the script's own -1. */
    void setList(const std::string& name, const std::vector<std::int32_t>& things)
    {
        for ( std::size_t i = 0; i < things.size(); ++i )
        {
            set(name + std::to_string(i), things[i]);
        }
    }

    std::optional<WorkbenchFailure> problem() const
    {
        if ( missing_.empty() )
        {
            return std::nullopt;
        }
        return WorkbenchFailure{ "assistantScriptMismatch",
            script_ + " does not take a value for '" + missing_ + "', so it isn't the script this assistant fills in." };
    }

    std::int32_t place(Level& level) &&
    {
        Cog& cog = level.newCog();
        cog.name = script_;
        cog.values = std::move(values_);
        return cog.num;
    }

private:
    std::string script_{};
    std::vector<CogValue> values_{};
    std::string missing_{};
};

RaceAssistantResult place(Level& level, std::vector<CogDraft> drafts, RaceAssistantResult out)
{
    for ( const CogDraft& draft : drafts )
    {
        if ( const auto problem = draft.problem() )
        {
            return refused(problem->code, problem->message);
        }
    }
    if ( !level.canAllocateIds(drafts.size()) )
    {
        return refused("assistantIdSpaceExhausted", "The level has no entity IDs left for the COGs.");
    }
    for ( CogDraft& draft : drafts )
    {
        out.cogs.push_back(std::move(draft).place(level));
    }
    return out;
}

/**
 * One number of a placed COG, or nothing when the COG does not have it. A level file keeps a COG's values in the order of
 * the script's symbols, without their names; the reader calls them param0, param1 and so on.
 */
std::optional<std::int32_t> placedNumber(const Cog& cog, const std::vector<CogValue>& script, const std::string_view name)
{
    const auto isIt = [name](const CogValue& value) { return text::iequalsAscii(value.name, name); };
    auto found = std::find_if(cog.values.begin(), cog.values.end(), isIt);
    if ( found == cog.values.end() )
    {
        const auto place = std::to_string(std::find_if(script.begin(), script.end(), isIt) - script.begin());
        found = std::find_if(cog.values.begin(), cog.values.end(),
            [&place](const CogValue& value) { return value.name == "param" + place; });
    }
    return found == cog.values.end() ? std::nullopt : text::parseInt<std::int32_t>(found->asJedString());
}

std::optional<std::int32_t> findCog(const Level& level, const std::string_view script)
{
    for ( std::size_t i = 0; i < level.cogs.size(); ++i )
    {
        if ( text::iequalsAscii(level.cogs[i].name, script) )
        {
            return static_cast<std::int32_t>(i);
        }
    }
    return std::nullopt;
}

/** Checks a list of Things: how many, that they exist, and that none is named twice. */
std::optional<RaceAssistantResult> checkList(
    const Level& level, const char* const what, const std::vector<std::int32_t>& things, const std::size_t most)
{
    if ( things.size() > most )
    {
        return refused("assistantTooMany", std::string(what) + ": at most " + std::to_string(most) + ".");
    }
    std::set<std::int32_t> seen;
    for ( const std::int32_t thing : things )
    {
        if ( !isThing(level, thing) )
        {
            return refused("assistantTargetOutOfRange", std::string(what) + ": " + std::to_string(thing) + " isn't a Thing in this level.");
        }
        if ( !seen.insert(thing).second )
        {
            return refused("assistantDuplicateTarget", std::string(what) + ": " + label(level, thing) + " is listed twice.");
        }
    }
    return std::nullopt;
}

std::optional<RaceAssistantResult> checkRange(const char* const what, const double value, const double low, const double high)
{
    if ( std::isfinite(value) && value >= low && value <= high )
    {
        return std::nullopt;
    }
    return refused("assistantInvalidSetting", std::string(what) + " must be from " + number(low) + " to " + number(high) + ".");
}

/** A material name that a COG row can hold as one word. */
bool isResourceWord(const std::string& name) noexcept
{
    return name.size() <= 31 && std::all_of(name.begin(), name.end(),
        [](const char c) { return c > ' ' && c <= '~' && c != ',' && c != '=' && c != '#' && c != '"' && c != '/' && c != '\\'; });
}

std::optional<RaceAssistantResult> checkRace(const Level& level, const RaceAssistantRequest& request)
{
    const auto named = [](const std::optional<std::int32_t>& thing)
    { return thing ? std::vector<std::int32_t>{ *thing } : std::vector<std::int32_t>{}; };
    std::vector<std::int32_t> posts = named(request.goPost);
    const std::vector<std::int32_t> course = named(request.coursePost);
    posts.insert(posts.end(), course.begin(), course.end());
    const std::vector<std::int32_t> line{ request.line };
    const std::initializer_list<std::tuple<const char*, const std::vector<std::int32_t>*, std::size_t>> lists{
        { "The line", &line, 1 }, { "Gates", &request.gates, kMaxRaceGates }, { "Sprint gates", &request.sprintGates, kMaxRaceSprintGates },
        { "Boost plates", &request.plates, kMaxRacePlates }, { "Places on the grid", &request.grid, kMaxRaceGrid },
        { "Waters", &request.waters, kMaxRaceWaters }, { "Posts", &posts, 2 }, { "Barriers", &request.barriers, kMaxRaceBarriers } };
    for ( const auto& [what, things, most] : lists )
    {
        if ( auto problem = checkList(level, what, *things, most) )
        {
            return problem;
        }
    }
    for ( const std::int32_t barrier : request.barriers )
    {
        const auto& values = level.things[static_cast<std::size_t>(barrier)].values;
        const auto frames = std::count_if(values.begin(), values.end(),
            [](const TplValue& value) { return text::iequalsAscii(value.name, "frame"); });
        if ( frames < 2 )
        {
            return refused("assistantNotPathMover", label(level, barrier) + " needs two path frames: standing and out of the way.");
        }
    }
    const std::initializer_list<std::tuple<const char*, double, double, double>> settings{
        { "Laps", static_cast<double>(request.laps), 1.0, 99.0 }, { "Sprint laps", static_cast<double>(request.sprintLaps), 1.0, 99.0 },
        { "The gates' reach", request.reach, 0.1, 50.0 }, { "The size of a water", request.waterSize, 0.1, 100.0 },
        { "The number of the first name", static_cast<double>(request.names), 0.0, 99999.0 } };
    for ( const auto& [what, value, low, high] : settings )
    {
        if ( auto problem = checkRange(what, value, low, high) )
        {
            return problem;
        }
    }
    const std::uint32_t every = (1U << request.barriers.size()) - 1U;
    if ( std::any_of(request.raised.begin(), request.raised.end(), [every](const std::uint32_t mask) { return (mask & ~every) != 0U; }) )
    {
        return refused("assistantInvalidSetting", "A course raises a barrier that is not in the list.");
    }
    if ( !isResourceWord(request.lights) )
    {
        return refused("assistantInvalidSetting", "The lights need a plain texture name of at most 31 characters.");
    }
    return std::nullopt;
}

} // namespace

RaceAssistantResult levelSwoopAssistant(Level& level, const std::span<const std::int32_t> bikes, const SwoopScriptSymbols& scripts)
{
    const std::vector<std::int32_t> asked(bikes.begin(), bikes.end());
    if ( asked.empty() )
    {
        return refused("assistantNothingSelected", "Name the parked bikes that players shall ride.");
    }
    std::set<std::int32_t> usedBases;
    std::set<std::int32_t> ridden;
    for ( const Cog& cog : level.cogs )
    {
        if ( text::iequalsAscii(cog.name, kSwoopRideScript) )
        {
            ridden.insert(placedNumber(cog, scripts.ride, "bike0").value_or(-1));
            usedBases.insert(placedNumber(cog, scripts.ride, "protocolbase").value_or(0));
        }
    }
    if ( auto problem = checkList(level, "Swoops", asked, kMaxLevelSwoops - std::min(usedBases.size(), kMaxLevelSwoops)) )
    {
        return *problem;
    }
    RaceAssistantResult out{};
    for ( const std::int32_t bike : asked )
    {
        if ( ridden.contains(bike) )
        {
            return refused("assistantAlreadyPlaced", label(level, bike) + " already has a controller.");
        }
        if ( !text::iequalsAscii(level.things[static_cast<std::size_t>(bike)].templateName, kSwoopTemplate) )
        {
            out.warnings.push_back(label(level, bike) + " isn't a " + std::string(kSwoopTemplate)
                + " Thing; the scripts fit that template's size and saddle.");
        }
    }

    std::vector<CogDraft> drafts;
    auto next = static_cast<std::int32_t>(level.cogs.size());
    std::optional<std::int32_t> fleet = findCog(level, kSwoopFleetScript);
    if ( !fleet )
    {
        fleet = next++;
        drafts.emplace_back(kSwoopFleetScript, scripts.fleet);
    }
    std::int32_t base = kFirstProtocolBase;
    for ( const std::int32_t bike : asked )
    {
        while ( usedBases.contains(base) )
        {
            base += kProtocolStep;
        }
        const std::int32_t rideCog = next++;
        const std::int32_t auxCog = next++;
        const std::int32_t ramCog = next++;
        CogDraft ride(kSwoopRideScript, scripts.ride);
        ride.set("bike0", bike);
        ride.set("fleet", *fleet);
        ride.set("helper", auxCog);
        ride.set("protocolbase", base);
        CogDraft aux(kSwoopAuxScript, scripts.aux);
        aux.set("ride", rideCog);
        aux.set("bike", bike);
        aux.set("ramHelper", ramCog);
        for ( const auto& [name, value] : kClassicSwoop )
        {
            aux.set(name, value);
        }
        CogDraft ram(kSwoopRamScript, scripts.ram);
        ram.set("aux", auxCog);
        drafts.push_back(std::move(ride));
        drafts.push_back(std::move(aux));
        drafts.push_back(std::move(ram));
        usedBases.insert(base);
    }
    return place(level, std::move(drafts), std::move(out));
}

RaceAssistantResult levelRaceAssistant(Level& level, const RaceAssistantRequest& request, const RaceScriptSymbols& scripts)
{
    if ( auto problem = checkRace(level, request) )
    {
        return *problem;
    }
    if ( findCog(level, kRaceLapScript) || findCog(level, kRaceControlScript) )
    {
        return refused("assistantAlreadyPlaced", "The level already has a race. Delete its two COGs first.");
    }
    const std::optional<std::int32_t> fleet = findCog(level, kSwoopFleetScript);
    std::vector<std::int32_t> swoops;
    for ( const Cog& cog : level.cogs )
    {
        const auto bike = text::iequalsAscii(cog.name, kSwoopRideScript) ? placedNumber(cog, scripts.ride, "bike0") : std::nullopt;
        if ( bike && isThing(level, *bike) )
        {
            swoops.push_back(*bike);
        }
    }
    if ( !fleet || swoops.empty() )
    {
        return refused("assistantNoSwoops", "The level has no swoops yet. Place them first.");
    }

    RaceAssistantResult out{};
    if ( swoops.size() > kMaxRaceSwoops )
    {
        swoops.resize(kMaxRaceSwoops);
        out.warnings.push_back("The race brings back only the first " + std::to_string(kMaxRaceSwoops) + " swoops when a rider wrecks his.");
    }
    if ( request.gates.empty() )
    {
        out.warnings.emplace_back("Without gates a rider can turn round behind the line and cross it again.");
    }
    if ( !request.goPost )
    {
        out.warnings.emplace_back("Without a starting post there are only time trials.");
    }
    const auto count = [](const std::vector<std::int32_t>& list) { return static_cast<std::int32_t>(list.size()); };
    CogDraft lap(kRaceLapScript, scripts.lap);
    lap.set("fleet", *fleet);
    lap.set("line", request.line);
    lap.set("gates", count(request.gates));
    lap.set("sprint", count(request.sprintGates));
    lap.set("pads", count(request.plates));
    lap.set("slots", count(request.grid));
    lap.set("waters", count(request.waters));
    lap.set("names", request.names);
    lap.set("reach", number(request.reach));
    if ( !request.lights.empty() )
    {
        lap.set("lights", request.lights);
    }
    lap.setList("gate", request.gates);
    lap.setList("alt", request.sprintGates);
    lap.setList("pad", request.plates);
    lap.setList("slot", request.grid);
    lap.setList("water", request.waters);
    for ( std::size_t i = 0; i < request.waters.size(); ++i )
    {
        lap.set("watersize" + std::to_string(i), number(request.waterSize));
    }
    CogDraft control(kRaceControlScript, scripts.control);
    control.set("goPost", request.goPost.value_or(-1));
    control.set("coursePost", request.coursePost.value_or(-1));
    control.set("sprint", request.sprintGates.empty() ? 0 : 1);
    control.set("racelaps", request.laps);
    control.set("sprintlaps", request.sprintLaps);
    control.set("bars", count(request.barriers));
    control.setList("bar", request.barriers);
    for ( std::size_t i = 0; i < request.raised.size(); ++i )
    {
        control.set("raised" + std::to_string(i), static_cast<std::int32_t>(request.raised[i]));
    }
    control.set("swoops", count(swoops));
    control.setList("swoop", swoops);
    std::vector<CogDraft> drafts;
    drafts.push_back(std::move(lap));
    drafts.push_back(std::move(control));
    return place(level, std::move(drafts), std::move(out));
}

} // namespace sed::level
