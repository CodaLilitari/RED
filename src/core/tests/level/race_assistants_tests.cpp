#include "sed/assets/cog_script.hpp"
#include "sed/assets/jkl.hpp"
#include "sed/level.hpp"
#include "sed/level/race_assistants.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <iterator>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace
{

using sed::Level;
using sed::level::RaceAssistantRequest;
using sed::level::RaceScriptSymbols;
using sed::level::SwoopScriptSymbols;

int g_failures = 0;

void check(const bool condition, const std::string& message)
{
    if ( !condition )
    {
        ++g_failures;
        std::cerr << "FAIL: " << message << '\n';
    }
}

/** The symbols of a script from RED's own library. */
std::vector<sed::CogValue> symbols(const std::string_view script)
{
    std::ifstream in(std::filesystem::path(RED_COG_TEMPLATES) / script, std::ios::binary);
    const std::string text{ std::istreambuf_iterator<char>(in), {} };
    const auto loaded = sed::assets::loadCogSymbolsFromTextResult(text, false);
    check(loaded.loaded(), "the library has " + std::string(script));
    return loaded.symbols;
}

SwoopScriptSymbols swoopScripts()
{
    return { symbols("swp_fleet.cog"), symbols("swp_ride.cog"), symbols("swp_aux.cog"), symbols("swp_ram.cog") };
}

RaceScriptSymbols raceScripts()
{
    return { symbols("swr_lap.cog"), symbols("swr_race.cog"), symbols("swp_ride.cog") };
}

/** Three bikes (Things 0 to 2), a post (3) and markers from 4 on. */
Level paddock()
{
    Level level{};
    level.kind = sed::ProjectType::JKDF2;
    level.header.version = 1;
    for ( int i = 0; i < 60; ++i )
    {
        auto& thing = level.newThing();
        thing.sector = 0;
        thing.templateName = i < 3 ? "swp_classic" : i == 3 ? "console" : "+swrmark";
        thing.name = thing.templateName;
    }
    return level;
}

std::string value(const Level& level, const std::int32_t cog, const std::string_view name)
{
    for ( const auto& entry : level.cogs.at(static_cast<std::size_t>(cog)).values )
    {
        if ( entry.name == name )
        {
            return entry.asJedString();
        }
    }
    return "no such value";
}

std::string text(const std::int32_t number)
{
    return std::to_string(number);
}

void testSwoops()
{
    Level level = paddock();
    const auto scripts = swoopScripts();
    const std::vector<std::int32_t> two{ 0, 1 };
    const auto placed = sed::level::levelSwoopAssistant(level, two, scripts);
    check(placed.ok() && placed.cogs == std::vector<std::int32_t>{ 0, 1, 2, 3, 4, 5, 6 } && placed.warnings.empty(),
        "two swoops need a fleet and three scripts each");
    if ( !placed.ok() )
    {
        return;
    }
    check(level.cogs[0].name == "swp_fleet.cog" && level.cogs[4].name == "swp_ride.cog" && level.cogs[5].name == "swp_aux.cog"
            && level.cogs[6].name == "swp_ram.cog",
        "the scripts come in a fixed order");
    for ( const std::int32_t bike : two )
    {
        const std::int32_t ride = 1 + bike * 3;
        const std::int32_t aux = ride + 1;
        const std::int32_t ram = ride + 2;
        check(value(level, ride, "bike0") == text(bike) && value(level, ride, "fleet") == "0" && value(level, ride, "helper") == text(aux)
                && value(level, ride, "protocolbase") == text(62000 + 100 * bike),
            "the controller knows its bike, the fleet, its helper and its own trigger numbers");
        check(value(level, aux, "ride") == text(ride) && value(level, aux, "bike") == text(bike)
                && value(level, aux, "ramHelper") == text(ram) && value(level, ram, "aux") == text(aux),
            "the helpers know their controller and each other");
    }
    check(value(level, 1, "mount0") == "swp_mount.key" && value(level, 1, "motor0") == "sw61loop.wav",
        "everything else keeps the script's own value");
    check(value(level, 2, "classic") == "1" && value(level, 2, "handModel") == "swpovcl.3do" && value(level, 2, "povView") == "1"
            && std::abs(std::stod(value(level, 2, "nose")) - 0.486088) < 1e-6
            && std::abs(std::stod(value(level, 2, "halfwidth")) - 0.1284785) < 1e-6,
        "the helper gets the size and the hands of the Classic swoop");

    const std::vector<std::int32_t> third{ 2 };
    const auto more = sed::level::levelSwoopAssistant(level, third, scripts);
    check(more.ok() && more.cogs == std::vector<std::int32_t>{ 7, 8, 9 } && value(level, 7, "fleet") == "0"
            && value(level, 7, "protocolbase") == "62200",
        "a later swoop joins the same fleet with trigger numbers of its own");

    Level odd = paddock();
    const std::vector<std::int32_t> post{ 3 };
    const auto warned = sed::level::levelSwoopAssistant(odd, post, scripts);
    check(warned.ok() && warned.warnings.size() == 1, "a Thing that is no swoop is accepted with a warning");
}

/** Saved as a level file and read again. The file keeps the values of a COG in order, but not their names. */
Level reread(const Level& level)
{
    std::ostringstream out;
    sed::assets::saveToJKL(level, out);
    std::istringstream in(out.str());
    return sed::assets::loadFromJKL(in);
}

void testLevelFiles()
{
    Level level = paddock();
    const std::vector<std::int32_t> two{ 0, 1 };
    check(sed::level::levelSwoopAssistant(level, two, swoopScripts()).ok(), "level files: fixture");
    level = reread(level);
    check(level.cogs.size() == 7 && level.cogs[1].values.size() > 4 && value(level, 1, "bike0") == "no such value",
        "level files: the names of the values are gone");
    const auto again = sed::level::levelSwoopAssistant(level, two, swoopScripts());
    check(!again.ok() && again.failure->code == "assistantAlreadyPlaced", "level files: a swoop with a controller is still known");
    const std::vector<std::int32_t> third{ 2 };
    const auto more = sed::level::levelSwoopAssistant(level, third, swoopScripts());
    check(more.ok() && value(level, 7, "protocolbase") == "62200", "level files: another swoop gets trigger numbers of its own");
    RaceAssistantRequest race{};
    race.line = 4;
    level = reread(level);
    const auto placed = sed::level::levelRaceAssistant(level, race, raceScripts());
    check(placed.ok() && value(level, 11, "swoops") == "3" && value(level, 11, "swoop0") == "0" && value(level, 11, "swoop1") == "1"
            && value(level, 11, "swoop2") == "2",
        "level files: the race finds every swoop");
}

void testSwoopRefusals()
{
    const auto scripts = swoopScripts();
    const std::vector<std::pair<std::vector<std::int32_t>, std::string>> cases{
        { {}, "assistantNothingSelected" },
        { { 0, 0 }, "assistantDuplicateTarget" },
        { { 99 }, "assistantTargetOutOfRange" },
        { { -1 }, "assistantTargetOutOfRange" },
    };
    for ( const auto& [bikes, code] : cases )
    {
        Level level = paddock();
        const auto refused = sed::level::levelSwoopAssistant(level, bikes, scripts);
        check(!refused.ok() && refused.failure->code == code && level.cogs.empty(), "swoops are refused with " + code);
    }
    Level level = paddock();
    const std::vector<std::int32_t> first{ 0 };
    check(sed::level::levelSwoopAssistant(level, first, scripts).ok(), "swoops: fixture");
    const auto again = sed::level::levelSwoopAssistant(level, first, scripts);
    check(!again.ok() && again.failure->code == "assistantAlreadyPlaced" && level.cogs.size() == 4, "a swoop has one controller");
    Level wrong = paddock();
    SwoopScriptSymbols other = scripts;
    other.ram = scripts.fleet;
    const auto mismatch = sed::level::levelSwoopAssistant(wrong, first, other);
    check(!mismatch.ok() && mismatch.failure->code == "assistantScriptMismatch" && wrong.cogs.empty(),
        "a script without the expected symbols is refused");
    Level crowd = paddock();
    std::vector<std::int32_t> many;
    for ( std::int32_t i = 0; i <= static_cast<std::int32_t>(sed::level::kMaxLevelSwoops); ++i )
    {
        many.push_back(i);
    }
    const auto full = sed::level::levelSwoopAssistant(crowd, many, scripts);
    check(!full.ok() && full.failure->code == "assistantTooMany" && crowd.cogs.empty(), "a level has only so many trigger numbers");
}

/** A level with two swoops and a race that uses every place. */
std::pair<Level, RaceAssistantRequest> fullRace()
{
    Level level = paddock();
    const std::vector<std::int32_t> two{ 0, 1 };
    check(sed::level::levelSwoopAssistant(level, two, swoopScripts()).ok(), "race: fixture");
    for ( const std::int32_t barrier : { 50, 51 } )
    {
        auto& thing = level.things[static_cast<std::size_t>(barrier)];
        for ( const char* const frame : { "(0/0/0:0/0/0)", "(0/0/1:0/0/0)" } )
        {
            thing.values.push_back(sed::deserializeTplValue("frame", frame));
        }
    }
    RaceAssistantRequest race{};
    race.line = 4;
    race.gates = { 5, 6, 7 };
    race.sprintGates = { 8, 9 };
    race.plates = { 10 };
    race.grid = { 11, 12 };
    race.waters = { 13 };
    race.waterSize = 6.5;
    race.goPost = 3;
    race.coursePost = 14;
    race.barriers = { 50, 51 };
    race.raised = { 1, 2, 0 };
    race.laps = 4;
    race.sprintLaps = 7;
    race.reach = 2.25;
    race.names = 100;
    race.lights = "lights.mat";
    return { std::move(level), std::move(race) };
}

void testRace()
{
    auto [level, race] = fullRace();
    const auto placed = sed::level::levelRaceAssistant(level, race, raceScripts());
    check(placed.ok() && placed.cogs == std::vector<std::int32_t>{ 7, 8 } && placed.warnings.empty(),
        "a race needs two scripts: " + (placed.ok() ? std::string() : placed.failure->message));
    if ( !placed.ok() )
    {
        return;
    }
    check(level.cogs[7].name == "swr_lap.cog" && level.cogs[8].name == "swr_race.cog", "the lap script and the race script");
    const std::vector<std::pair<const char*, const char*>> lap{ { "fleet", "0" }, { "line", "4" }, { "gates", "3" }, { "sprint", "2" },
        { "pads", "1" }, { "slots", "2" }, { "waters", "1" }, { "names", "100" }, { "lights", "lights.mat" }, { "gate0", "5" },
        { "gate2", "7" }, { "gate3", "-1" }, { "alt1", "9" }, { "alt2", "-1" }, { "pad0", "10" }, { "pad1", "-1" }, { "slot1", "12" },
        { "water0", "13" }, { "water1", "-1" } };
    for ( const auto& [name, expected] : lap )
    {
        check(value(level, 7, name) == expected, std::string("lap script: ") + name + " is " + expected);
    }
    check(std::stod(value(level, 7, "reach")) == 2.25 && std::stod(value(level, 7, "watersize0")) == 6.5,
        "lap script: the gates' reach and the size of the water");
    const std::vector<std::pair<const char*, const char*>> control{ { "goPost", "3" }, { "coursePost", "14" }, { "sprint", "1" },
        { "racelaps", "4" }, { "sprintlaps", "7" }, { "bars", "2" }, { "bar0", "50" }, { "bar1", "51" }, { "bar2", "-1" },
        { "raised0", "1" }, { "raised1", "2" }, { "raised2", "0" }, { "swoops", "2" }, { "swoop0", "0" }, { "swoop1", "1" },
        { "swoop2", "-1" } };
    for ( const auto& [name, expected] : control )
    {
        check(value(level, 8, name) == expected, std::string("race script: ") + name + " is " + expected);
    }

    // The least a race needs is a line; everything missing for a good one is said.
    Level bare = paddock();
    const std::vector<std::int32_t> one{ 2 };
    check(sed::level::levelSwoopAssistant(bare, one, swoopScripts()).ok(), "race: second fixture");
    RaceAssistantRequest least{};
    least.line = 4;
    const auto small = sed::level::levelRaceAssistant(bare, least, raceScripts());
    check(small.ok() && value(bare, 4, "gates") == "0" && value(bare, 5, "goPost") == "-1" && value(bare, 5, "swoop0") == "2",
        "a line is enough for a time trial");
    check(small.warnings.size() == 2, "a race without gates and without a starting post is pointed out");

    Level crowd = paddock();
    std::vector<std::int32_t> many;
    for ( std::int32_t i = 20; i < 33; ++i )
    {
        crowd.things[static_cast<std::size_t>(i)].templateName = "swp_classic";
        many.push_back(i);
    }
    check(sed::level::levelSwoopAssistant(crowd, many, swoopScripts()).ok(), "race: third fixture");
    const auto full = sed::level::levelRaceAssistant(crowd, least, raceScripts());
    check(full.ok() && full.warnings.size() == 3 && value(crowd, full.cogs.back(), "swoops") == "12"
            && value(crowd, full.cogs.back(), "swoop11") == "31",
        "a race that cannot look after every swoop says so");
}

void testRaceRefusals()
{
    const std::vector<std::pair<std::string, std::function<void(Level&, RaceAssistantRequest&)>>> cases{
        { "assistantTargetOutOfRange", [](Level&, RaceAssistantRequest& race) { race.line = -1; } },
        { "assistantTargetOutOfRange", [](Level&, RaceAssistantRequest& race) { race.gates.back() = 600; } },
        { "assistantTargetOutOfRange", [](Level&, RaceAssistantRequest& race) { race.goPost = 600; } },
        { "assistantDuplicateTarget", [](Level&, RaceAssistantRequest& race) { race.gates.push_back(5); } },
        { "assistantDuplicateTarget", [](Level&, RaceAssistantRequest& race) { race.coursePost = race.goPost; } },
        { "assistantTooMany", [](Level&, RaceAssistantRequest& race)
            {
                race.gates.clear();
                for ( std::int32_t i = 20; i < 33; ++i )
                {
                    race.gates.push_back(i);
                }
            } },
        { "assistantNotPathMover", [](Level&, RaceAssistantRequest& race) { race.barriers = { 52 }; } },
        { "assistantInvalidSetting", [](Level&, RaceAssistantRequest& race) { race.laps = 0; } },
        { "assistantInvalidSetting", [](Level&, RaceAssistantRequest& race) { race.reach = 0.0; } },
        { "assistantInvalidSetting", [](Level&, RaceAssistantRequest& race) { race.raised[0] = 4; } },
        { "assistantInvalidSetting", [](Level&, RaceAssistantRequest& race) { race.names = -1; } },
        { "assistantInvalidSetting", [](Level&, RaceAssistantRequest& race) { race.lights = "no spaces.mat"; } },
        { "assistantNoSwoops", [](Level& level, RaceAssistantRequest&) { level.cogs.clear(); } },
    };
    for ( const auto& [code, spoil] : cases )
    {
        auto [level, race] = fullRace();
        spoil(level, race);
        const std::size_t before = level.cogs.size();
        const auto refused = sed::level::levelRaceAssistant(level, race, raceScripts());
        check(!refused.ok() && refused.failure->code == code && level.cogs.size() == before,
            "a race is refused with " + code + (refused.ok() ? " but was placed" : ", received " + refused.failure->code));
    }
    auto [level, race] = fullRace();
    check(sed::level::levelRaceAssistant(level, race, raceScripts()).ok(), "race: fourth fixture");
    const auto again = sed::level::levelRaceAssistant(level, race, raceScripts());
    check(!again.ok() && again.failure->code == "assistantAlreadyPlaced" && level.cogs.size() == 9, "a level has one race");
}

} // namespace

int main()
{
    testSwoops();
    testLevelFiles();
    testSwoopRefusals();
    testRace();
    testRaceRefusals();
    if ( g_failures != 0 )
    {
        std::cerr << g_failures << " race assistant checks failed\n";
        return 1;
    }
    std::cout << "race assistant tests passed\n";
    return 0;
}
