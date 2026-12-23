#include "operation_test_support.hpp"

#include "sed/assets/cog_script.hpp"
#include "sed/assets/jkl.hpp"
#include "sed/text.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// Things along a road, swoopAssistant and raceAssistant, from request to saved level.
namespace
{

using namespace operation_tests;

/** The templates that a race names, without the models a test does not need. */
const std::string kTemplates = R"({"op":"defineTemplate","name":"swp_classic","parent":"none","values":{"type":"cog","size":0.18}},)"
    R"({"op":"defineTemplate","name":"+swrmark","parent":"none","values":{"type":"ghost"}},)"
    R"({"op":"defineTemplate","name":"console","parent":"none","values":{"type":"cog"}},)"
    R"({"op":"defineTemplate","name":"barrier","parent":"none","values":{"type":"cog","move":"path"}},)";

/** An oval road, 80 units round, with two bikes, two posts, a barrier and the markers of a race. */
const std::string kRoad = R"({"op":"buildRoad","closed":true,"width":2.6,"knots":[[-12,-8,0],[12,-8,0],[12,8,0],[-12,8,0]],"things":[)"
    R"({"template":"swp_classic","name":"bike","distance":2,"side":-0.6,"above":0.1},)"
    R"({"template":"swp_classic","name":"bike","distance":2,"side":0.6,"above":0.1},)"
    R"({"template":"console","name":"go","distance":1,"side":-1,"above":0.2,"turn":180},)"
    R"({"template":"console","name":"course","distance":1,"side":1,"above":0.2,"turn":180},)"
    R"({"template":"+swrmark","name":"line","distance":6,"above":0.1},)"
    R"({"template":"+swrmark","name":"gate","distance":20,"above":0.1,"count":3,"every":18},)"
    R"({"template":"+swrmark","name":"box","distance":5,"side":-0.6,"above":0.15},)"
    R"({"template":"+swrmark","name":"plate","knot":2,"above":0.05},)"
    R"({"template":"barrier","name":"bar","distance":30,"above":0.4}]})";

const sed::Cog& cog(const sed::Level& level, const std::string_view script, const std::size_t which = 0)
{
    std::size_t seen = 0;
    for ( const auto& entry : level.cogs )
    {
        if ( sed::text::iequalsAscii(entry.name, script) && seen++ == which )
        {
            return entry;
        }
    }
    throw std::runtime_error("the level has no " + std::string(script));
}

/** One value of a placed COG. A level file has the values in the order of the script's symbols, without their names. */
std::string value(const sed::Cog& entry, const std::string_view name)
{
    std::ifstream in(fs::path(RED_COG_TEMPLATES) / entry.name, std::ios::binary);
    const std::string text{ std::istreambuf_iterator<char>(in), {} };
    const auto script = sed::assets::loadCogSymbolsFromTextResult(text, false);
    for ( std::size_t i = 0; i < script.symbols.size() && i < entry.values.size(); ++i )
    {
        if ( sed::text::iequalsAscii(script.symbols[i].name, name) )
        {
            return entry.values[i].asJedString();
        }
    }
    return "no such value";
}

/** A track with everything a race needs, except its scripts. */
fs::path makeTrack(const fs::path& root, const fs::path& starter)
{
    const auto track = root / "track.jkl";
    const auto road = apply(root, starter, track, kTemplates + kRoad);
    const auto level = sed::assets::loadFromJKL(track);
    const auto& placed = field(road, "things").array;
    check(placed.size() == 9 && placed[5].array.size() == 3 && placed[5].array[1].number == 6.0 && level.things.size() == 11,
        "the report numbers the Things of every entry");
    const auto& gate = level.things.at(6);
    const auto& line = level.things.at(4);
    check(gate.templateName == "+swrmark" && gate.name == "gate_1" && line.name == "line" && line.sector >= 1
            && level.things.at(0).name == "bike" && level.things.at(1).name == "bike_1",
        "the Things have the names they were given, each its own");
    check(isValid(track), "a level with Things along its road is valid");
    return track;
}

void testRace(const fs::path& root, const fs::path& track)
{
    // The barrier needs its two places before the race can move it.
    const auto ready = root / "ready.jkl";
    const auto level = sed::assets::loadFromJKL(track);
    const auto& bar = level.things.at(10);
    const auto frame = [&bar](const double up)
    {
        return "{\"position\":[" + std::to_string(bar.x) + "," + std::to_string(bar.y) + "," + std::to_string(bar.z + up)
            + "],\"orientation\":[0,0,0]}";
    };
    const auto swoops = apply(root, track, ready, "{\"op\":\"setThingFrames\",\"thing\":10,\"frames\":[" + frame(0.0) + "," + frame(-1.0)
        + "]},{\"op\":\"swoopAssistant\",\"bikes\":[0,1]}");
    check(field(swoops, "cogs").array.size() == 7 && field(swoops, "cogs").array.front().number == 0.0
            && field(swoops, "warnings").array.empty(),
        "two swoops need seven COGs");
    const auto riding = sed::assets::loadFromJKL(ready);
    check(value(cog(riding, "swp_ride.cog", 1), "bike0") == "1" && value(cog(riding, "swp_ride.cog", 1), "protocolbase") == "62100"
            && value(cog(riding, "swp_aux.cog"), "handModel") == "swpovcl.3do" && isValid(ready),
        "each swoop has its controller");

    const auto raced = root / "raced.jkl";
    const auto race = apply(root, ready, raced, R"({"op":"raceAssistant","line":4,"gates":[5,6,7],"grid":[8],"plates":[9],"goPost":2,)"
        R"("coursePost":3,"barriers":[{"thing":10,"standsOn":["main","free"]}],"laps":4,"reach":1.3,"names":100,"lights":"lights.mat"})");
    check(field(race, "cogs").array.size() == 2 && field(race, "warnings").array.empty(), "a race needs two COGs");
    const auto done = sed::assets::loadFromJKL(raced);
    const auto& lap = cog(done, "swr_lap.cog");
    const auto& control = cog(done, "swr_race.cog");
    const std::vector<std::pair<const char*, const char*>> laps{ { "fleet", "0" }, { "line", "4" }, { "gates", "3" }, { "gate2", "7" },
        { "gate3", "-1" }, { "slots", "1" }, { "slot0", "8" }, { "pads", "1" }, { "pad0", "9" }, { "names", "100" }, { "lights", "lights.mat" } };
    for ( const auto& [name, expected] : laps )
    {
        check(value(lap, name) == expected, std::string("lap script: ") + name + " is " + value(lap, name) + ", not " + expected);
    }
    check(std::abs(std::stod(value(lap, "reach")) - 1.3) < 1e-6, "lap script: the gates' reach");
    const std::vector<std::pair<const char*, const char*>> controls{ { "goPost", "2" }, { "coursePost", "3" }, { "racelaps", "4" },
        { "sprintlaps", "5" }, { "bars", "1" }, { "bar0", "10" }, { "raised0", "1" }, { "raised1", "0" }, { "raised2", "1" },
        { "swoops", "2" }, { "swoop1", "1" } };
    for ( const auto& [name, expected] : controls )
    {
        check(value(control, name) == expected, std::string("race script: ") + name + " is " + value(control, name) + ", not " + expected);
    }
    check(isValid(raced), "a level with a race is valid");

    const auto bare = root / "bare.jkl";
    const auto least = apply(root, ready, bare, R"({"op":"raceAssistant","line":4})");
    check(field(least, "warnings").array.size() == 2, "a race without gates and posts says what it lacks");
}

/** The request that docs/agent_workflow.md gives as an example makes a track that can be raced. */
void testDocumentedExample(const fs::path& root, const fs::path& starter)
{
    std::ifstream file(fs::path(RED_DOCS_DIR) / "agent_workflow.md", std::ios::binary);
    const std::string text{ std::istreambuf_iterator<char>(file), {} };
    const std::string fence = "```json";
    const auto section = text.find("\n### Swoops and races");
    const auto start = text.find(fence, section);
    const auto end = text.find("```", start + fence.size());
    if ( section == std::string::npos || end == std::string::npos )
    {
        check(false, "the documentation has an example of a race");
        return;
    }
    Json example = sed_agent::parseJson(text.substr(start + fence.size(), end - start - fence.size()));
    std::string operations = sed_agent::toJsonString(field(example, "operations"));
    operations = operations.substr(1, operations.size() - 2);
    const auto level = root / "documented.jkl";
    const auto race = apply(root, starter, level, kTemplates + operations);
    check(field(race, "warnings").array.empty() && isValid(level), "the documented example makes a race without a warning");
    const auto ride = sed_agent::runCommand("ride-audit", { level.string() });
    check(field(ride, "vehicles").number == 2.0, "the ride check finds its swoops");
}

void testRefusals(const fs::path& root, const fs::path& starter, const fs::path& track)
{
    const auto road = [](const std::string& things)
    { return R"({"op":"buildRoad","knots":[[0,20,0],[0,32,0]],"things":)" + things + "}"; };
    refuses(root, starter, kTemplates + road("{}"), "roadInvalid");
    refuses(root, starter, kTemplates + road("[]"), "roadInvalid");
    refuses(root, starter, kTemplates + road(R"([{"distance":1}])"), "roadInvalid");
    refuses(root, starter, kTemplates + road(R"([{"template":"no_such","distance":1}])"), "roadInvalid");
    refuses(root, starter, kTemplates + road(R"([{"template":"console","distance":"1"}])"), "roadInvalid");
    refuses(root, starter, kTemplates + road(R"([{"template":"console","at":1}])"), "roadInvalid");
    refuses(root, starter, kTemplates + road(R"([{"template":"console","name":"two words"}])"), "roadInvalid");
    refuses(root, starter, kTemplates + road(R"([{"template":"console","knot":2}])"), "roadInvalid");
    refuses(root, starter, kTemplates + road(R"([{"template":"console","distance":1,"count":2.5,"every":1}])"), "roadInvalid");
    refuses(root, starter, kTemplates + road(R"([{"template":"console","distance":99}])"), "roadRefused");
    refuses(root, starter, kTemplates + road(R"([{"template":"console","side":9}])"), "roadRefused");

    refuses(root, track, R"({"op":"swoopAssistant"})", "raceInvalid");
    refuses(root, track, R"({"op":"swoopAssistant","bikes":[]})", "raceInvalid");
    refuses(root, track, R"({"op":"swoopAssistant","bikes":[0.5]})", "raceInvalid");
    refuses(root, track, R"({"op":"swoopAssistant","bikes":[0],"speed":3})", "raceInvalid");
    refuses(root, track, R"({"op":"swoopAssistant","bikes":[99]})", "raceInvalid");
    refuses(root, track, R"({"op":"swoopAssistant","bikes":[0,0]})", "assistantDuplicateTarget");
    refuses(root, track, R"({"op":"raceAssistant","line":4})", "assistantNoSwoops");
    const std::string swoops = R"({"op":"swoopAssistant","bikes":[0,1]},)";
    refuses(root, track, swoops + R"({"op":"raceAssistant"})", "raceInvalid");
    refuses(root, track, swoops + R"({"op":"raceAssistant","line":"4"})", "raceInvalid");
    refuses(root, track, swoops + R"({"op":"raceAssistant","line":4,"gate":[5]})", "raceInvalid");
    refuses(root, track, swoops + R"({"op":"raceAssistant","line":4,"gates":5})", "raceInvalid");
    refuses(root, track, swoops + R"({"op":"raceAssistant","line":4,"laps":0})", "assistantInvalidSetting");
    refuses(root, track, swoops + R"({"op":"raceAssistant","line":4,"barriers":[10]})", "raceInvalid");
    refuses(root, track, swoops + R"({"op":"raceAssistant","line":4,"barriers":[{"thing":10,"standsOn":["everywhere"]}]})", "raceInvalid");
    refuses(root, track, swoops + R"({"op":"raceAssistant","line":4,"barriers":[{"thing":10,"standsOn":["main"]}]})", "assistantNotPathMover");
    refuses(root, track, swoops + R"({"op":"raceAssistant","line":4,"lights":7})", "raceInvalid");
}

} // namespace

int main()
{
    const auto root = fs::temp_directory_path() / ("red-race-operations-"
        + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directory(root);
    try
    {
        const auto starter = root / "starter.jkl";
        (void)sed_agent::runCommand("new", { starter.string(), "jk" });
        const auto track = makeTrack(root, starter);
        testRace(root, track);
        testDocumentedExample(root, starter);
        testRefusals(root, starter, track);
    }
    catch ( const sed_agent::AgentError& error )
    {
        check(false, "unexpected agent error: " + error.message);
    }
    catch ( const std::exception& error )
    {
        check(false, std::string("unexpected error: ") + error.what());
    }
    fs::remove_all(root);
    std::cout << "race operation failures=" << failures << '\n';
    return failures == 0 ? 0 : 1;
}
