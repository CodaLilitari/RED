#include "operation_test_support.hpp"

#include "sed/assets/jkl.hpp"
#include "sed/level/shared_openings.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <numbers>
#include <stdexcept>
#include <string>
#include <vector>

// buildRoad, from request to saved level.
namespace
{

using namespace operation_tests;

/** Eight knots on a circle of ten units around the origin. The second half of them names a style. */
std::string ringKnots()
{
    std::string out = "[";
    for ( int i = 0; i < 8; ++i )
    {
        const double a = i * std::numbers::pi / 4.0;
        const std::string at = "[" + std::to_string(10.0 * std::cos(a)) + "," + std::to_string(10.0 * std::sin(a)) + ",0]";
        out += (i ? "," : "") + (i == 4 ? "{\"at\":" + at + ",\"style\":1,\"bankDegrees\":4}" : at);
    }
    return out + "]";
}

void testLoopWithWindows(const fs::path& root, const fs::path& starter)
{
    const auto level = root / "loop.jkl";
    const auto road = apply(root, starter, level,
        R"({"op":"addOutdoorSector","min":[-60,-60,-20],"max":[60,60,40],"sideMaterial":"sky.mat","topMaterial":"sky.mat",)"
        R"("groundMaterial":"sand.mat"},{"op":"buildRoad","closed":true,"width":2.6,"height":1.8,"outdoorSector":1,)"
        R"("listStations":true,"styles":[{"floor":{"material":"road.mat","size":[128,128]},)"
        R"("walls":"rock.mat","curb":"curb.mat","curbHeight":0.12,"open":["right","top"],"glass":"pane.mat"},)"
        R"({"profile":"arch","floor":"mud.mat","walls":"cave.mat"}],"knots":)"
            + ringKnots() + "}");
    const auto& sectors = field(road, "sectors").array;
    check(sectors.size() > 20 && sectors.front().number == 2.0
            && sectors.back().number == 1.0 + static_cast<double>(sectors.size()),
        "the new rooms follow the existing ones");
    check(std::abs(field(road, "length").number - 62.5) < 1.0 && std::abs(field(road, "tightestRadius").number - 10.0) < 1.0
            && field(road, "overlaps").array.empty() && field(road, "windows").number > static_cast<double>(sectors.size()) / 2.0
            && field(road, "startFace").type == Json::Type::Null && field(road, "endFace").type == Json::Type::Null,
        "the report describes the loop");
    const auto& knots = field(road, "knots").array;
    check(knots.size() == 8 && std::abs(field(knots[2], "heading").number - 90.0) < 0.5
            && std::abs(field(knots[2], "distance").number - 15.6) < 0.5,
        "the report says where each knot lies and which way the road runs there");
    const auto& stations = field(road, "stations").array;
    check(stations.size() == sectors.size() && field(stations.front(), "position").array.size() == 3
            && field(stations.front(), "width").number == 2.6 && field(stations.front(), "height").number == 1.8
            && field(stations.front(), "style").number == 0.0 && field(stations.back(), "style").number == 1.0,
        "the full list has every room");

    const auto saved = sed::assets::loadFromJKL(level);
    check(saved.sectors.size() == 2 + sectors.size() && sed::level::levelSharedOpenings(saved).size() == 1 && isValid(level),
        "the saved level has the rooms and one outdoor face behind every window");
    for ( const char* material : { "road.mat", "rock.mat", "curb.mat", "pane.mat", "mud.mat", "cave.mat" } )
    {
        check(std::find(saved.materials.begin(), saved.materials.end(), material) != saved.materials.end(),
            std::string("the level uses ") + material);
    }

    std::string lap = R"({"route":{"sectors":[)";
    for ( std::size_t i = 0; i < sectors.size(); ++i )
    {
        lap += (i ? "," : "") + std::to_string(static_cast<int>(sectors[i].number));
    }
    const auto ride = sed_agent::runCommand("ride-audit", { level.string(), writeRequest(root, lap + "]}}").string() });
    check(field(field(ride, "route"), "rideable").boolean, "a swoop can ride the finished loop");
}

void testFromARoom(const fs::path& root, const fs::path& starter)
{
    const auto before = sed::assets::loadFromJKL(starter);
    const auto& room = before.sectors.at(0);
    int wall = -1;
    for ( std::size_t i = 0; i < room.surfaces.size(); ++i )
    {
        wall = room.surfaces[i].normal.x < -0.99 ? static_cast<int>(i) : wall;
    }
    double foot = 1.0e9;
    double middle = 0.0;
    double x = 0.0;
    const auto& corners = room.surfaces.at(static_cast<std::size_t>(wall)).vertices;
    for ( const auto vertex : corners )
    {
        const auto& p = room.vertices.at(static_cast<std::size_t>(vertex));
        foot = std::min(foot, p.z);
        middle += p.y / static_cast<double>(corners.size());
        x = p.x;
    }
    const auto at = [&](const double along)
    {
        return "[" + std::to_string(x + along) + "," + std::to_string(middle) + "," + std::to_string(foot) + "]";
    };
    const std::string operation = "{\"op\":\"buildRoad\",\"startAt\":[0," + std::to_string(wall) + "],\"knots\":[" + at(0.0) + ","
        + at(6.0) + "]}";
    const auto level = root / "door.jkl";
    const auto road = apply(root, starter, level, operation);
    const auto saved = sed::assets::loadFromJKL(level);
    const auto& opened = saved.sectors.at(0).surfaces.at(static_cast<std::size_t>(wall));
    check(opened.adjoin && opened.adjoin->sector == 1 && field(road, "startFace").type == Json::Type::Null
            && field(road, "endFace").array.size() == 2 && field(road, "tightestRadius").type == Json::Type::Null
            && road.find("stations") == nullptr && isValid(level),
        "a road opens into the room it begins at, and names the face at its other end");

    // The road goes on where the last one ended.
    const auto& end = field(road, "endFace").array;
    const auto further = apply(root, level, root / "further.jkl", "{\"op\":\"buildRoad\",\"startAt\":["
        + std::to_string(static_cast<int>(end[0].number)) + "," + std::to_string(static_cast<int>(end[1].number)) + "],\"knots\":["
        + at(6.0) + "," + at(12.0) + "]}");
    check(field(further, "sectors").array.size() == 2 && isValid(root / "further.jkl"), "a road can be continued from its end");
}

/** Where a knot says so, the road runs straight to the next one, and only the other knots share out the turn. */
void testStraights(const fs::path& root, const fs::path& starter)
{
    const auto corner = [&](const char* name, const std::string& first)
    {
        return apply(root, starter, root / name,
            R"({"op":"buildRoad","listStations":true,"knots":[)" + first + R"(,[0,40,0],[12,52,0]]})");
    };
    const auto mostTurnBefore = [](const Json& road, const double distance)
    {
        double most = 0.0;
        for ( const Json& station : field(road, "stations").array )
        {
            if ( field(station, "distance").number < distance )
            {
                most = std::max(most, std::abs(field(station, "heading").number));
            }
        }
        return most;
    };
    const auto bent = corner("bent.jkl", R"({"at":[0,20,0]})");
    const auto straight = corner("straight.jkl", R"({"at":[0,20,0],"straight":true})");
    check(mostTurnBefore(bent, 19.5) > 5.0, "without the word, the bend begins before its knot");
    check(mostTurnBefore(straight, 19.5) < 1.0e-9 && std::abs(field(field(straight, "knots").array[1], "distance").number - 20.0) < 1.0e-3
            && isValid(root / "straight.jkl"),
        "a straight stretch keeps its heading up to the next knot");
}

/** The request that docs/agent_workflow.md gives as an example builds a road that a swoop can ride. */
void testDocumentedExample(const fs::path& root, const fs::path& starter)
{
    std::ifstream file(fs::path(RED_DOCS_DIR) / "agent_workflow.md", std::ios::binary);
    const std::string text{ std::istreambuf_iterator<char>(file), {} };
    const std::string fence = "```json";
    const auto section = text.find("\n### Roads");
    const auto start = text.find(fence, section);
    const auto end = text.find("```", start + fence.size());
    if ( section == std::string::npos || end == std::string::npos )
    {
        check(false, "the documentation has an example of a road");
        return;
    }
    Json example = sed_agent::parseJson(text.substr(start + fence.size(), end - start - fence.size()));
    example.object.erase("inputSha256");
    const auto level = root / "documented.jkl";
    const auto patch = writeRequest(root, sed_agent::toJsonString(example));
    const auto applied = sed_agent::runCommand("apply", { starter.string(), patch.string(), level.string() });
    const auto& road = field(applied, "editReports").array.back();
    std::string lap = R"({"route":{"sectors":[)";
    for ( const Json& sector : field(road, "sectors").array )
    {
        lap += (lap.back() == '[' ? "" : ",") + std::to_string(static_cast<int>(sector.number));
    }
    const auto ride = sed_agent::runCommand("ride-audit", { level.string(), writeRequest(root, lap + "]}}").string() });
    check(isValid(level) && field(road, "overlaps").array.empty() && field(field(ride, "route"), "rideable").boolean,
        "the documented example builds a road that a swoop can ride");
}

void testRefusals(const fs::path& root, const fs::path& starter)
{
    const auto road = [](const std::string& rest) { return R"({"op":"buildRoad","knots":[[0,20,0],[0,32,0]])" + rest + "}"; };
    refuses(root, starter, R"({"op":"buildRoad"})", "roadInvalid");
    refuses(root, starter, R"({"op":"buildRoad","knots":[]})", "roadInvalid");
    refuses(root, starter, R"({"op":"buildRoad","knots":[[0,0],[0,5]]})", "roadInvalid");
    refuses(root, starter, R"({"op":"buildRoad","knots":[{"width":2},[0,5,0]]})", "roadInvalid");
    refuses(root, starter, R"({"op":"buildRoad","knots":[{"at":[0,0,0],"tilt":2},[0,5,0]]})", "roadInvalid");
    refuses(root, starter, R"({"op":"buildRoad","knots":[{"at":[0,0,0],"style":1},[0,5,0]],"styles":[{}]})", "roadInvalid");
    refuses(root, starter, R"({"op":"buildRoad","knots":[{"at":[0,0,0],"straight":1},[0,5,0]]})", "roadInvalid");
    refuses(root, starter, road(R"(,"speed":3)"), "roadInvalid");
    refuses(root, starter, road(R"(,"closed":1)"), "roadInvalid");
    refuses(root, starter, road(R"(,"width":"2")"), "roadInvalid");
    refuses(root, starter, road(R"(,"styles":{})"), "roadInvalid");
    refuses(root, starter, road(R"(,"styles":[{"profile":"hexagon"}])"), "roadInvalid");
    refuses(root, starter, road(R"(,"styles":[{"floor":"road one.mat"}])"), "roadInvalid");
    refuses(root, starter, road(R"(,"styles":[{"floor":{"size":[64,64]}}])"), "roadInvalid");
    refuses(root, starter, road(R"(,"styles":[{"floor":{"material":"road.mat","size":64}}])"), "roadInvalid");
    refuses(root, starter, road(R"(,"styles":[{"open":["left","left"]}])"), "roadInvalid");
    refuses(root, starter, road(R"(,"styles":[{"open":["floor"]}])"), "roadInvalid");
    refuses(root, starter, road(R"(,"outdoorSector":9)"), "roadInvalid");
    refuses(root, starter, road(R"(,"styles":[{"glass":""}])"), "roadInvalid");
    refuses(root, starter, road(R"(,"startAt":[0,99])"), "roadInvalid");
    refuses(root, starter, road(R"(,"endAt":0)"), "roadInvalid");
    refuses(root, starter, road(R"(,"listStations":"all")"), "roadInvalid");
    refuses(root, starter, road(R"(,"width":0)"), "roadRefused");
    refuses(root, starter, road(R"(,"styles":[{"open":["left"]}])"), "roadRefused");
    refuses(root, starter, R"({"op":"buildRoad","knots":[[0,20,0]]})", "roadRefused");
    refuses(root, starter, R"({"op":"buildRoad","knots":[{"at":[0,20,0],"straight":true},{"at":[0,32,0],"straight":true},[9,32,0]]})",
        "roadRefused");
}

} // namespace

int main()
{
    const auto root = fs::temp_directory_path() / ("red-road-operations-"
        + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directory(root);
    try
    {
        const auto starter = root / "starter.jkl";
        (void)sed_agent::runCommand("new", { starter.string(), "jk" });
        testLoopWithWindows(root, starter);
        testFromARoom(root, starter);
        testStraights(root, starter);
        testDocumentedExample(root, starter);
        testRefusals(root, starter);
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
    std::cout << "road operation failures=" << failures << '\n';
    return failures == 0 ? 0 : 1;
}
