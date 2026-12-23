#include "../agent_ride_audit.hpp"
#include "../agent_workspace.hpp"

#include "sed/assets/jkl.hpp"

#include <chrono>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

// The ride-audit command: request, resources and report. The rules themselves are tested in the core.
namespace
{

namespace fs = std::filesystem;
using sed_agent::Json;

int failures = 0;
int requestNumber = 0;

void check(const bool condition, const std::string& message)
{
    if ( !condition )
    {
        ++failures;
        std::cerr << "FAIL: " << message << '\n';
    }
}

fs::path writeFile(const fs::path& path, const std::string& text)
{
    fs::create_directories(path.parent_path());
    std::ofstream output(path, std::ios::binary);
    output << text;
    return path;
}

Json audit(const fs::path& root, const fs::path& level, const std::string& request)
{
    const auto path = writeFile(root / ("audit-" + std::to_string(++requestNumber) + ".json"), request);
    return sed_agent::runCommand("ride-audit", { level.string(), path.string() });
}

const Json& at(const Json& object, const std::string& name)
{
    const Json* found = object.find(name);
    if ( !found )
    {
        throw std::runtime_error("the report has no '" + name + "'");
    }
    return *found;
}

const Json* finding(const Json& report, const std::string& code)
{
    for ( const Json& row : at(report, "findings").array )
    {
        if ( at(row, "code").str == code )
        {
            return &row;
        }
    }
    return nullptr;
}

void refuses(const fs::path& root, const fs::path& level, const std::string& request, const int code)
{
    try
    {
        (void)audit(root, level, request);
        check(false, "must refuse: " + request);
    }
    catch ( const sed_agent::AgentError& error )
    {
        check(error.code == code && (code != sed_agent::kExitUsage || error.errorCode == "rideAuditInvalid"),
            "must refuse " + request + ", received " + error.errorCode + ": " + error.message);
    }
}

fs::path makeRoad(const fs::path& root)
{
    const auto starter = root / "starter.jkl";
    (void)sed_agent::runCommand("new", { starter.string(), "jk" });
    const auto room = sed::assets::loadFromJKL(starter).sectors.at(0);
    int wall = -1;
    for ( std::size_t i = 0; i < room.surfaces.size(); ++i )
    {
        wall = room.surfaces[i].normal.x < -0.99 ? static_cast<int>(i) : wall;
    }
    const auto patch = writeFile(root / "extrude.json", "{\"schemaVersion\":1,\"operations\":[{\"op\":\"extrudeSurface\",\"sector\":0,"
        "\"surface\":" + std::to_string(wall) + ",\"distance\":6},"
        "{\"op\":\"defineTemplate\",\"name\":\"walkplayer\",\"parent\":\"none\",\"values\":{\"type\":\"player\",\"physflags\":\"0x4a0f\"}},"
        "{\"op\":\"addThing\",\"sector\":0,\"template\":\"walkplayer\",\"name\":\"start\",\"position\":[0,0,0]}]}");
    const auto road = root / "road.jkl";
    (void)sed_agent::runCommand("apply", { starter.string(), patch.string(), road.string() });
    return road;
}

void runTests(const fs::path& root)
{
    const auto road = makeRoad(root);
    const auto plain = sed_agent::runCommand("ride-audit", { road.string() });
    check(finding(plain, "riderCannotMount") == nullptr || at(plain, "errorCount").number > 0.0, "errors are counted");
    check(at(plain, "ok").boolean && at(plain, "command").str == "ride-audit" && at(plain, "inputSha256").str.size() == 64,
        "a request is optional");
    check(!at(at(plain, "route"), "checked").boolean && !at(plain, "notChecked").array.empty(),
        "without a route the report says that none was checked");

    const auto lap = audit(root, road, R"({"schemaVersion":1,"route":{"sectors":[0,1]}})");
    const Json& route = at(lap, "route");
    check(at(route, "checked").boolean && at(route, "points").number == 2.0 && at(route, "samples").number > 0.0
            && at(route, "length").number > 1.0,
        "a route through sector centres is followed: " + sed_agent::toJsonString(lap).substr(0, 900));
    const auto line = audit(root, road, R"({"route":{"points":[[0,0,0],[500,0,0]],"closed":false},"maxExamples":1})");
    const Json* outside = finding(line, "routePointOutside");
    check(outside && at(*outside, "severity").str == "error" && at(*outside, "count").number == 1.0
            && at(at(*outside, "examples").array.at(0), "position").array.at(0).number == 500.0 && !at(at(line, "route"), "rideable").boolean,
        "a finding has a code, a weight, a count and a place");

    // The game's own templates come from static.jkl in a mounted folder. The level's own rows come first.
    const auto level = sed::assets::loadFromJKL(road);
    check(level.things.size() == 1, "the road has a player");
    writeFile(root / "game" / "jkl" / "static.jkl",
        "SECTION: SOUNDS\nWorld sounds 1\na.wav 0x0\nend\nSECTION: TEMPLATES\nWorld templates 4\n"
        "walkplayer  none  type=player physflags=0x4a0f\nghost none type=ghost\nend\nSECTION: COGS\nx y z\nend\n");
    const auto known = audit(root, road, "{\"resourceRoots\":[" + sed_agent::toJsonString(Json::makeString((root / "game").string())) + "]}");
    bool saysUnknown = false;
    for ( const Json& text : at(known, "notChecked").array )
    {
        saysUnknown = saysUnknown || text.str.find("template") != std::string::npos;
    }
    const Json* rider = finding(known, "riderCannotMount");
    check(rider && at(*rider, "message").str.find("0x4a0f") != std::string::npos && at(known, "playerStarts").number == 1.0,
        "the level's walkplayer is judged");
    check(!saysUnknown, "with resources the templates are known: " + sed_agent::toJsonString(known).substr(0, 900));
    // A template file serves as well, named alone or with its hash.
    const std::string tpl = "walkplayer none type=player physflags=0x4a0f\n";
    const auto file = writeFile(root / "known.tpl", tpl);
    for ( const std::string& source : { "\"" + file.generic_string() + "\"",
              "{\"path\":\"" + file.generic_string() + "\",\"sha256\":\"" + sed_agent::sha256Hex(tpl) + "\"}" } )
    {
        const auto named = audit(root, road, "{\"templateSource\":" + source + "}");
        bool isUnknown = false;
        for ( const Json& line : at(named, "notChecked").array )
        {
            isUnknown = isUnknown || line.str.find("template") != std::string::npos;
        }
        check(!isUnknown, "the named file's templates are known: " + sed_agent::toJsonString(at(named, "notChecked")));
    }

    const auto templates = sed_agent::templatesInJkl("SECTION: TEMPLATES\nWorld templates 2\nghost none type=ghost\nend\nmore rows here\n");
    check(templates.size() == 1 && templates.find("ghost"), "only the template rows are read");

    refuses(root, road, R"({"route":{}})", sed_agent::kExitUsage);
    refuses(root, road, R"({"route":{"points":[[0,0,0]],"things":[0]}})", sed_agent::kExitUsage);
    refuses(root, road, R"({"route":{"points":[[0,0]]}})", sed_agent::kExitUsage);
    refuses(root, road, R"({"route":{"sectors":[9]}})", sed_agent::kExitUsage);
    refuses(root, road, R"({"route":{"sectors":[0.5]}})", sed_agent::kExitUsage);
    refuses(root, road, R"({"vehicles":[]})", sed_agent::kExitUsage);
    refuses(root, road, R"({"vehicle":{"wings":1}})", sed_agent::kExitUsage);
    refuses(root, road, R"({"vehicle":{"halfWidth":0}})", sed_agent::kExitUsage);
    refuses(root, road, R"({"lap":1})", sed_agent::kExitUsage);
    refuses(root, road, R"({"inputSha256":"0000000000000000000000000000000000000000000000000000000000000000"})", sed_agent::kExitConflict);
}

} // namespace

int main()
{
    const auto root = fs::temp_directory_path() / ("red-ride-audit-"
        + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directory(root);
    try
    {
        runTests(root);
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
    std::cout << "ride audit command failures=" << failures << '\n';
    return failures == 0 ? 0 : 1;
}
