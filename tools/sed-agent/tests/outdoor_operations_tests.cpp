#include "../agent_workspace.hpp"

#include "sed/assets/jkl.hpp"
#include "sed/level/shared_openings.hpp"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

// addOutdoorSector and openOutdoorWindows, from request to saved level.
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

fs::path writeRequest(const fs::path& root, const std::string& operations)
{
    const auto path = root / ("request-" + std::to_string(++requestNumber) + ".json");
    std::ofstream output(path, std::ios::binary);
    output << "{\"schemaVersion\":1,\"operations\":[" << operations << "]}";
    return path;
}

/** Applies a patch to a new file and returns the report of its last operation. */
Json apply(const fs::path& root, const fs::path& source, const fs::path& output, const std::string& operations)
{
    const auto patch = writeRequest(root, operations);
    const auto planned = sed_agent::runCommand("plan", { source.string(), patch.string() });
    const auto* hash = planned.find("outputSha256");
    if ( !hash )
    {
        throw std::runtime_error("the plan has no output hash");
    }
    const auto applied = sed_agent::runCommand("apply", { source.string(), patch.string(), output.string(), hash->str });
    const auto* reports = applied.find("editReports");
    return reports && !reports->array.empty() ? reports->array.back() : Json::makeObject();
}

void refuses(const fs::path& root, const fs::path& source, const std::string& operations, const std::string& code)
{
    const auto patch = writeRequest(root, operations);
    try
    {
        (void)sed_agent::runCommand("plan", { source.string(), patch.string() });
        check(false, "must refuse with " + code + ": " + operations);
    }
    catch ( const sed_agent::AgentError& error )
    {
        check(error.errorCode == code, "expected " + code + ", received " + error.errorCode + ": " + error.message);
    }
}

double number(const Json& report, const std::string& name)
{
    const auto* value = report.find(name);
    return value && value->type == Json::Type::Number ? value->number : -1.0;
}

std::vector<double> numbers(const Json& report, const std::string& name)
{
    std::vector<double> out;
    if ( const auto* list = report.find(name) )
    {
        for ( const auto& value : list->array )
        {
            out.push_back(value.number);
        }
    }
    return out;
}

int faceAlongX(const sed::Sector& sector)
{
    for ( std::size_t i = 0; i < sector.surfaces.size(); ++i )
    {
        if ( sector.surfaces[i].normal.x < -0.99 )
        {
            return static_cast<int>(i);
        }
    }
    throw std::runtime_error("the room has no wall toward +X");
}

/** Three joined rooms in a row along +X, made from the starter room. */
fs::path makeRoad(const fs::path& root)
{
    const auto starter = root / "starter.jkl";
    (void)sed_agent::runCommand("new", { starter.string(), "jk" });
    auto path = starter;
    for ( int room = 0; room < 2; ++room )
    {
        const auto level = sed::assets::loadFromJKL(path);
        const auto next = root / ("road-" + std::to_string(room) + ".jkl");
        (void)apply(root, path, next, "{\"op\":\"extrudeSurface\",\"sector\":" + std::to_string(room) + ",\"surface\":"
            + std::to_string(faceAlongX(level.sectors.at(static_cast<std::size_t>(room)))) + ",\"distance\":4}");
        path = next;
    }
    return path;
}

bool isValid(const fs::path& level)
{
    const auto result = sed_agent::runCommand("validate", { level.string() });
    const auto* valid = result.find("valid");
    if ( valid && valid->boolean )
    {
        return true;
    }
    std::cerr << sed_agent::toJsonString(result).substr(0, 1500) << '\n';
    return false;
}

void testBuildsAndOpens(const fs::path& root, const fs::path& road)
{
    const auto outdoors = root / "outdoors.jkl";
    const auto added = apply(root, road, outdoors,
        R"({"op":"addOutdoorSector","margin":[20,30,10],"sideMaterial":"horizon.mat","topMaterial":"clouds.mat",)"
        R"("groundMaterial":"sand.mat","ambient":[0.3,0.2,0.1]})");
    check(number(added, "sector") == 3 && numbers(added, "inside") == std::vector<double>({ 0, 1, 2 })
            && numbers(added, "crossing").empty(),
        "the report names the new sector and the rooms inside it");
    const auto before = sed::assets::loadFromJKL(road);
    const auto level = sed::assets::loadFromJKL(outdoors);
    double lowest = 1.0e9;
    for ( const auto& vertex : before.sectors[0].vertices )
    {
        lowest = std::min(lowest, vertex.y);
    }
    check(!numbers(added, "min").empty() && numbers(added, "min")[1] == lowest - 30.0, "the margin is measured from the rooms");
    check(level.sectors.size() == 4 && isValid(outdoors), "a level with an outdoor sector is valid");

    const auto opened = root / "opened.jkl";
    const auto windows = apply(root, outdoors, opened,
        R"({"op":"openOutdoorWindows","outdoorSector":3,"sectors":[0,1,2],"top":true})");
    // Two long sides and a top per room, and the two ends of the road.
    check(number(windows, "opened") == 11, "every side and top opens");
    const auto open = sed::assets::loadFromJKL(opened);
    const auto shared = sed::level::levelSharedOpenings(open);
    check(shared.size() == 1 && shared.front().borrowers.size() == 10
            && numbers(windows, "back") == std::vector<double>({ 3.0, static_cast<double>(shared.front().back.surface) }),
        "the windows share the reported face");
    check(isValid(opened), "a level with shared windows is valid");

    // Both steps in one patch, with glass that also stops shots, on named faces only.
    const auto once = root / "once.jkl";
    const int end = faceAlongX(before.sectors[2]);
    const auto glazed = apply(root, road, once,
        "{\"op\":\"addOutdoorSector\",\"min\":[-50,-50,-50],\"max\":[50,50,50],\"sky\":false},"
        "{\"op\":\"openOutdoorWindows\",\"outdoorSector\":3,\"surfaces\":[[2," + std::to_string(end)
        + "]],\"glassMaterial\":\"glass.mat\",\"passShots\":false}");
    check(number(glazed, "opened") == 1, "one named face opens");
    const auto pane = sed::assets::loadFromJKL(once).sectors[2].surfaces[static_cast<std::size_t>(end)];
    check(pane.material == "glass.mat" && pane.geo == 4 && (pane.faceFlags & sed::FF_Transluent) != 0
            && pane.adjoinFlags == (sed::SAF_Visible | sed::SAF_AllowSoundPass),
        "the pane is drawn and solid");

    // Closing windows again: one of them, then all of them through the face they share.
    const auto material = std::to_string(std::find(open.materials.begin(), open.materials.end(), "sand.mat") - open.materials.begin());
    const auto partner = shared.front().partner;
    const auto fewer = root / "fewer.jkl";
    const auto one = apply(root, opened, fewer, "{\"op\":\"unadjoinSurfaces\",\"surfaces\":[[" + std::to_string(partner.sector) + ","
        + std::to_string(partner.surface) + "]],\"materialIndex\":" + material + "}");
    check(one.find("sealedFaces") && one.find("sealedFaces")->array.size() == 1, "only the closed window needs a wall");
    const auto rest = sed::level::levelSharedOpenings(sed::assets::loadFromJKL(fewer));
    check(rest.size() == 1 && rest.front().borrowers.size() == 9, "the other windows stay open");
    const std::string back = "[[3," + std::to_string(shared.front().back.surface) + "]]";
    refuses(root, opened, "{\"op\":\"unadjoinSurfaces\",\"surfaces\":" + back + "}", "parityUnadjoinNeedsMaterial");
    const auto closed = root / "closed.jkl";
    const auto all = apply(root, opened, closed,
        "{\"op\":\"unadjoinSurfaces\",\"surfaces\":" + back + ",\"materialIndex\":" + material + "}");
    check(all.find("sealedFaces") && all.find("sealedFaces")->array.size() == 11, "every window gets a wall");
    const auto shut = sed::assets::loadFromJKL(closed);
    check(sed::level::levelSharedOpenings(shut).empty(), "nothing opens onto the outdoor sector any more");
    std::size_t undrawn = 0;
    for ( const auto& sector : shut.sectors )
    {
        for ( const auto& surface : sector.surfaces )
        {
            undrawn += !surface.adjoin && surface.geo == 0;
        }
    }
    check(undrawn == 0 && isValid(closed), "no hole is left");
}

/** Things and lights go on the road and beside it, although the road lies inside the outdoor room. */
void testFurnishing(const fs::path& root, const fs::path& road)
{
    const auto open = root / "to-furnish.jkl";
    (void)apply(root, road, open, R"({"op":"addOutdoorSector","min":[-50,-50,-50],"max":[50,50,50]},)"
        R"({"op":"openOutdoorWindows","outdoorSector":3,"sectors":[0,1,2]},)"
        R"({"op":"defineTemplate","name":"marker","parent":"none","values":{"type":"ghost"}})");
    const auto level = sed::assets::loadFromJKL(open);
    double middle[3]{};
    const auto& corners = level.sectors.at(1).vertices;
    for ( const auto& vertex : corners )
    {
        middle[0] += vertex.x / static_cast<double>(corners.size());
        middle[1] += vertex.y / static_cast<double>(corners.size());
        middle[2] += vertex.z / static_cast<double>(corners.size());
    }
    const auto place = [&](const double up)
    { return "[" + std::to_string(middle[0]) + "," + std::to_string(middle[1]) + "," + std::to_string(middle[2] + up) + "]"; };
    const auto thing = [&](const int sector, const double up)
    {
        return "{\"op\":\"addThing\",\"template\":\"marker\",\"name\":\"marker" + std::to_string(sector) + "\",\"sector\":"
            + std::to_string(sector) + ",\"position\":" + place(up) + "}";
    };
    const auto count = static_cast<int>(level.things.size());
    const auto furnished = root / "furnished.jkl";
    (void)apply(root, open, furnished, thing(1, 0.0) + "," + thing(3, 20.0) + ",{\"op\":\"addLight\",\"position\":" + place(0.1)
        + ",\"rgb\":[1,1,1],\"intensity\":1,\"range\":3}");
    const auto result = sed::assets::loadFromJKL(furnished);
    check(result.things.size() == level.things.size() + 2 && result.things.at(static_cast<std::size_t>(count)).sector == 1
            && result.things.back().sector == 3 && isValid(furnished),
        "a Thing on the road stands in the road's room, one above it outdoors");
    const auto query = root / "containment.json";
    std::ofstream(query, std::ios::binary) << R"({"collection":"thingContainment"})";
    const auto rows = sed_agent::runCommand("query", { furnished.string(), query.string() });
    const auto* items = rows.find("items");
    check(items && !items->array.empty() && std::all_of(items->array.begin(), items->array.end(), [](const Json& row)
        {
            const auto* matches = row.find("assignedSectorMatches");
            return matches && matches->type == Json::Type::Bool && matches->boolean;
        }), "the containment query agrees with every Thing's room");
    refuses(root, open, thing(3, 0.0), "entityPositionOutsideSector");
    const auto moved = root / "moved.jkl";
    (void)apply(root, furnished, moved, "{\"op\":\"setThingPosition\",\"thing\":" + std::to_string(count) + ",\"sector\":3,\"position\":"
        + place(25.0) + "}");
    check(sed::assets::loadFromJKL(moved).things.at(static_cast<std::size_t>(count)).sector == 3, "a Thing moves from the road outdoors");
}

void testRefusals(const fs::path& root, const fs::path& road)
{
    const std::string outdoors = R"({"op":"addOutdoorSector","min":[-50,-50,-50],"max":[50,50,50]})";
    refuses(root, road, R"({"op":"addOutdoorSector"})", "parityOperationInvalid");
    refuses(root, road, R"({"op":"addOutdoorSector","min":[0,0,0]})", "parityOperationInvalid");
    refuses(root, road, R"({"op":"addOutdoorSector","min":[0,0,0],"max":[1,1,1],"margin":4})", "parityOperationInvalid");
    refuses(root, road, R"({"op":"addOutdoorSector","min":[0,0,0],"max":[1,1,1],"sectors":[0]})", "parityOperationInvalid");
    refuses(root, road, R"({"op":"addOutdoorSector","margin":-1})", "parityOperationInvalid");
    refuses(root, road, R"({"op":"addOutdoorSector","min":[0,0,0],"max":[1,1,0]})", "outdoorSectorRefused");
    refuses(root, road, outdoors + R"(,{"op":"openOutdoorWindows","outdoorSector":3})", "parityOperationInvalid");
    refuses(root, road, outdoors + R"(,{"op":"openOutdoorWindows","outdoorSector":9,"sectors":[0]})", "parityOperationInvalid");
    refuses(root, road, outdoors + R"(,{"op":"openOutdoorWindows","outdoorSector":3,"sectors":[0],"surfaces":[[0,0]]})",
        "parityOperationInvalid");
    refuses(root, road, outdoors + R"(,{"op":"openOutdoorWindows","outdoorSector":3,"sectors":[0],"sides":false})",
        "parityOperationInvalid");
    refuses(root, road, outdoors + R"(,{"op":"openOutdoorWindows","outdoorSector":3,"sectors":[0],"facing":"up"})",
        "parityOperationInvalid");
    const auto open = sed::assets::loadFromJKL(road);
    std::int32_t doorway = -1;
    for ( std::size_t i = 0; i < open.sectors[0].surfaces.size(); ++i )
    {
        doorway = open.sectors[0].surfaces[i].adjoin ? static_cast<std::int32_t>(i) : doorway;
    }
    refuses(root, road, outdoors + ",{\"op\":\"openOutdoorWindows\",\"outdoorSector\":3,\"surfaces\":[[0,"
        + std::to_string(doorway) + "]]}", "outdoorWindowsRefused");
    refuses(root, road, R"({"op":"addOutdoorSector","min":[-1,-1,-1],"max":[0,0,0]},)"
        R"({"op":"openOutdoorWindows","outdoorSector":3,"sectors":[0,1,2]})", "outdoorWindowsRefused");
}

} // namespace

int main()
{
    const auto root = fs::temp_directory_path() / ("red-outdoor-operations-"
        + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directory(root);
    try
    {
        const auto road = makeRoad(root);
        testBuildsAndOpens(root, road);
        testFurnishing(root, road);
        testRefusals(root, road);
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
    std::cout << "outdoor operation failures=" << failures << '\n';
    return failures == 0 ? 0 : 1;
}
