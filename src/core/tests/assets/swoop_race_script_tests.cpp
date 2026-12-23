#include "test_common.hpp"

#include "sed/assets/cog_runtime.hpp"
#include "sed/assets/cog_template_library.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

// Where the race script sets down a new swoop for a rider who lost his. The swoop scripts take a rider only when his
// feet are level with the swoop, within 0.04, so it has to stand on the road at its own place.

namespace sed::tests
{
namespace
{

using namespace sed::assets;

struct Face
{
    std::array<double, 3> normal{};
    std::array<double, 3> corner{};
    /** Surface flag 0x4: solid. A doorway to the next room has none. */
    bool solid{ true };
};

constexpr double kStanding = 0.12;   // a standing player's middle above his floor
constexpr double kParked = 0.10;     // a swoop's, in its bay
constexpr double kMountable = 0.04;

std::string readScript(const std::string& file)
{
    const auto lib = findCogTemplateLibrary({ std::filesystem::path(__FILE__).parent_path() / ".." / ".." / ".." / ".." / "data" / "cog_templates",
        std::filesystem::current_path() / "data" / "cog_templates" });
    std::ifstream in(lib.value_or(std::filesystem::path{}) / file, std::ios::binary);
    std::ostringstream s;
    s << in.rdbuf();
    return s.str();
}

void replaceAll(std::string& text, const std::string& from, const std::string& to)
{
    for (std::size_t at = text.find(from); at != std::string::npos; at = text.find(from, at + to.size()))
        text.replace(at, from.size(), to);
}

/** A room's faces as symbols of the script, since the runtime knows no geometry; the only player is Thing 0 and looks along +y. */
std::string inRoom(std::string text, const std::vector<Face>& room)
{
    std::string symbols;
    for (std::size_t i = 0; i < room.size(); ++i)
    {
        const std::string n = std::to_string(i);
        for (std::size_t axis = 0; axis < 3; ++axis)
        {
            symbols += "flex facen" + std::string(1, "xyz"[axis]) + n + "=" + std::to_string(room[i].normal[axis]) + " local\n";
            symbols += "flex facec" + std::string(1, "xyz"[axis]) + n + "=" + std::to_string(room[i].corner[axis]) + " local\n";
        }
        symbols += "int facef" + n + "=" + (room[i].solid ? "5" : "0") + " local\n";
    }
    // Symbols of one array have to stand next to each other.
    std::vector<std::string> lines;
    std::istringstream in(symbols);
    for (std::string line; std::getline(in, line);) lines.push_back(line);
    std::stable_sort(lines.begin(), lines.end(), [](const std::string& a, const std::string& b) {
        const auto name = [](const std::string& line) { return line.substr(line.find(' ') + 1, 6); };
        return name(a) < name(b);
    });
    symbols.clear();
    for (const std::string& line : lines) symbols += line + "\n";

    const std::size_t end = text.find("\nend\n");
    text.insert(end + 1, symbols);
    replaceAll(text, "GetNumSectorSurfaces(room)", std::to_string(room.size()));
    replaceAll(text, "GetSectorSurfaceRef(room, k)", "k");
    replaceAll(text, "GetSurfaceFlags(face)", "facef0[face]");
    replaceAll(text, "GetSurfaceNormal(face)", "VectorSet(facenx0[face], faceny0[face], facenz0[face])");
    replaceAll(text, "GetSurfaceVertexPos(face, 0)", "VectorSet(facecx0[face], facecy0[face], facecz0[face])");
    replaceAll(text, "GetPlayerThing(", "(0 + ");
    replaceAll(text, "GetMaxPlayers()", "1");
    replaceAll(text, "GetThingLVec(", "VectorSet(0, 1, 0 * ");
    return text;
}

/** Where the new swoop appears for a rider at (x, y), `height` above the floor that `floorAt` describes. */
std::array<double, 3> newSwoop(const std::vector<Face>& room, const std::array<double, 2> rider, const double height,
    const std::array<double, 2> home, const auto& floorAt)
{
    CogWorld world;
    world.things.resize(2);
    world.things[0].position = { rider[0], rider[1], floorAt(rider[0], rider[1]) + height };
    world.things[1].position = { home[0], home[1], floorAt(home[0], home[1]) + kParked };
    for (CogWorldThing& thing : world.things) thing.sector = 0;
    world.sectors.resize(1);
    world.player = 0;
    CogRuntime runtime(world, CogPreflightTarget::jk);
    std::string error;
    const std::int32_t race = runtime.addCog(compileCog("swr_race.cog", inRoom(readScript("swr_race.cog"), room), CogPreflightTarget::jk),
        "swr_race.cog", { { "swoops", CogRuntimeValue::ofInt(1) }, { "swoop0", CogRuntimeValue::ofInt(1) } }, error);
    check(race >= 0, ("swoop race: the script loads (" + error + ")").c_str());
    if (race < 0) return {};
    runtime.startup();
    constexpr std::int32_t kThingSender = 3;
    constexpr std::int32_t kLostSwoop = 64853;
    runtime.sendMessage(race, "trigger", kThingSender, 0, 0, kLostSwoop);
    runtime.advance(2.0);
    check(runtime.world().things.size() == 3, "swoop race: a rider who lost his swoop gets one");
    return runtime.world().things.size() == 3 ? runtime.world().things[2].position : std::array<double, 3>{};
}

/** A road 2.6 wide and 2 long that climbs along y and leans to one side, with doorways at both ends. */
std::vector<Face> road(const double climb, const double lean, const double wallAhead)
{
    const double length = std::sqrt(1 + climb * climb + lean * lean);
    return { Face{ { -lean / length, -climb / length, 1 / length }, { 0, 0, 0 } },
        Face{ { 1, 0, 0 }, { -1.3, 0, 0 } }, Face{ { -1, 0, 0 }, { 1.3, 0, 0 } },
        Face{ { 0, 1, 0 }, { 0, -1, 0 }, false }, Face{ { 0, -1, 0 }, { 0, wallAhead, 0 }, wallAhead < 1 } };
}

void testNewSwoopStandsOnTheRoad()
{
    struct Case
    {
        const char* name;
        double climb;
        double lean;
        double wallAhead;
        double height;
        bool ahead;
    };
    for (const Case& c : { Case{ "on a flat road", 0, 0, 1, kStanding, true }, Case{ "on a gentle climb", 0.06, 0, 1, kStanding, true },
             Case{ "on a gentle descent", -0.06, 0, 1, kStanding, true }, Case{ "on a steep climb", 0.25, 0, 1, kStanding, false },
             Case{ "on a steep descent", -0.25, 0, 1, kStanding, false }, Case{ "in a banked bend", 0.03, 0.16, 1, kStanding, true },
             Case{ "in front of a wall", 0, 0, 0.5, kStanding, false }, Case{ "while he jumps", 0, 0, 1, 0.5, true } })
    {
        const auto floorAt = [&](const double x, const double y) { return c.climb * y + c.lean * x; };
        const std::array<double, 2> rider{ 0.2, 0.1 };
        const auto swoop = newSwoop(road(c.climb, c.lean, c.wallAhead), rider, c.height, { -0.8, -0.6 }, floorAt);
        const std::string name = c.name;
        const double feet = floorAt(rider[0], rider[1]) + kStanding;
        const double above = swoop[2] - floorAt(swoop[0], swoop[1]);
        check(above > kParked - 0.005 && above < kStanding + 0.005, ("swoop race: a new swoop stands on the road, " + name).c_str());
        check(std::abs(swoop[2] - feet) < kMountable, ("swoop race: its rider can mount it from where he stands, " + name).c_str());
        const double far = std::hypot(swoop[0] - rider[0], swoop[1] - rider[1]);
        check(far > 0.35 && far < 0.5, ("swoop race: it stands within reach and leaves him room, " + name).c_str());
        check((swoop[1] - rider[1] > 0.35) == c.ahead,
            ("swoop race: it stands ahead of him, or beside him where the road is steep or a wall is near, " + name).c_str());
    }
}

} // namespace

void runSwoopRaceScriptTests()
{
    testNewSwoopStandsOnTheRoad();
}

} // namespace sed::tests
