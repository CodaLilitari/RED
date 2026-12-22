#include "../agent_workspace.hpp"
#include "sed/assets/3do.hpp"
#include "sed/assets/gob.hpp"
#include "sed/assets/sed.hpp"
#include "sed/level.hpp"
#include "sed/level/build.hpp"
#include "sed/values.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iostream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace
{

namespace fs = std::filesystem;
using sed_agent::Json;

int failures = 0;

void check(const bool ok, const std::string& message)
{
    if ( !ok )
    {
        ++failures;
        std::cerr << "FAIL: " << message << '\n';
    }
}

const Json& field(const Json& json, const std::string& name)
{
    const auto* value = json.find(name);
    if ( !value )
    {
        throw std::runtime_error("missing field: " + name);
    }
    return *value;
}

double count(const Json& report, const std::string& name)
{
    return field(field(report, "counts"), name).number;
}

void write(const fs::path& path, const std::string& value)
{
    std::ofstream out(path, std::ios::binary);
    out.write(value.data(), static_cast<std::streamsize>(value.size()));
    if ( !out )
    {
        throw std::runtime_error("fixture write failed");
    }
}

/** A crate without its north side. */
sed::assets::Model3do openCrate()
{
    sed::assets::Model3doMesh mesh{};
    mesh.name = "crate";
    mesh.geo = 4;
    mesh.light = 3;
    mesh.tex = 1;
    const sed::ColorF light{ 0.5f, 0.5f, 0.5f, 1.0f };
    mesh.vertices = {
        { -0.3, -0.3, 0.0, light }, { 0.3, -0.3, 0.0, light }, { 0.3, 0.3, 0.0, light }, { -0.3, 0.3, 0.0, light },
        { -0.3, -0.3, 0.5, light }, { 0.3, -0.3, 0.5, light }, { 0.3, 0.3, 0.5, light }, { -0.3, 0.3, 0.5, light },
    };
    mesh.texVertices = { { 0.0f, 0.0f }, { 1.0f, 0.0f }, { 1.0f, 1.0f }, { 0.0f, 1.0f } };
    constexpr std::array<std::array<std::int32_t, 4>, 5> corners{ {
        { 4, 5, 6, 7 }, { 0, 3, 2, 1 }, { 0, 1, 5, 4 }, { 1, 2, 6, 5 }, { 3, 0, 4, 7 },
    } };
    for ( const auto& side : corners )
    {
        sed::assets::Model3doFace face{};
        face.geo = 4;
        face.light = 3;
        face.tex = 1;
        face.vertices.assign(side.begin(), side.end());
        face.texVertices = { 0, 1, 2, 3 };
        mesh.faces.push_back(std::move(face));
    }
    mesh.radius = 0.7;
    mesh.authoredRadius = 0.7;

    sed::assets::Model3do model{};
    model.version = 2.1;
    model.geosetCount = 1;
    model.hierarchyTransformsApplied = false;
    model.materials = { "wall.mat" };
    model.radius = 0.7;
    model.authoredModelRadius = 0.7;
    model.meshes.push_back(std::move(mesh));
    sed::assets::Model3doNode root{};
    root.type = 1;
    root.mesh = 0;
    root.name = "crate";
    model.nodes.push_back(std::move(root));
    return model;
}

sed::Level room(const sed::ProjectType kind)
{
    sed::Level level{};
    level.kind = kind;
    level.header.version = kind == sed::ProjectType::IJIM ? 3 : 1;
    level.header.gravity = 4.0;
    level.header.gouraudDistance = 2.0;
    const auto cube = sed::level::makeSectorPrimitiveShape(kind, sed::level::SectorPrimitive::Cube);
    (void)sed::level::levelCreateSectorFromShapeBox(level, cube, { -2.0, -2.0, 0.0 }, { 2.0, 2.0, 1.0 });
    for ( auto& surface : level.sectors.back().surfaces )
    {
        surface.material = "wall.mat";
        surface.geo = 4;
        surface.surfaceFlags = sed::SF_Collision | (surface.normal.z > 0.9 ? sed::SF_Floor : 0);
    }
    level.sectors.back().ambient = { 0.2f, 0.2f, 0.2f, 1.0f };

    const auto define = [&](const std::string& name,
                            const std::initializer_list<std::pair<const char*, const char*>> values)
    {
        sed::ThingTemplate added{};
        added.name = name;
        added.parent = "none";
        for ( const auto& [key, value] : values )
        {
            added.values.push_back(sed::deserializeTplValue(key, value));
        }
        level.templates.push_back(std::move(added));
    };
    define("walkplayer", { { "type", "player" }, { "size", "0.065" }, { "movesize", "0.065" } });
    define("shield", { { "type", "item" } });
    define("crate", { { "type", "cog" }, { "collide", "3" }, { "thingflags", "0x48" }, { "model3d", "crate.3do" } });
    const auto place = [&](const std::string& name, const sed::TVector& at)
    {
        auto& thing = level.newThing();
        thing.templateName = name;
        thing.name = name;
        thing.sector = 0;
        thing.x = at.x;
        thing.y = at.y;
        thing.z = at.z;
    };
    place("walkplayer", { -1.5, -1.5, 0.12 });
    place("crate", { 0.0, 0.0, 0.0 });
    place("shield", { 1.0, 1.0, 0.10 });
    place("shield", { 1.0, 1.0, 0.13 });
    return level;
}

class Workspace
{
public:
    Workspace()
        : root_(fs::temp_directory_path()
              / ("red_player_view_cli_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())))
    {
        fs::create_directories(root_ / "loose" / "3do");
        sed::assets::saveTo3DO(openCrate(), root_ / "loose" / "3do" / "crate.3do");
        write(root_ / "crate.gob",
            sed::assets::buildGobBytes({ { "3do\\crate.3do", sed::assets::saveTo3DO(openCrate()) } }));
        for ( const auto& [name, kind] : { std::pair{ "jk.sed", sed::ProjectType::JKDF2 },
                  std::pair{ "mots.sed", sed::ProjectType::MOTS }, std::pair{ "ijim.sed", sed::ProjectType::IJIM } } )
        {
            const auto bytes = sed::assets::saveToSedBytes(room(kind));
            write(root_ / name, { reinterpret_cast<const char*>(bytes.data()), bytes.size() });
        }
    }

    ~Workspace()
    {
        std::error_code ignored;
        fs::remove_all(root_, ignored);
    }

    Workspace(const Workspace&) = delete;
    Workspace& operator=(const Workspace&) = delete;

    [[nodiscard]] fs::path path(const std::string& name) const { return root_ / name; }

    [[nodiscard]] Json run(const std::string& level, const Json& request) const
    {
        write(root_ / "request.json", sed_agent::toJsonString(request));
        return sed_agent::runCommand(
            "player-view-audit", { path(level).string(), path("request.json").string() });
    }

    /** The exit code a request is refused with, or 0. */
    [[nodiscard]] int refusal(const std::string& level, const Json& request) const
    {
        try
        {
            (void)run(level, request);
        }
        catch ( const sed_agent::AgentError& error )
        {
            return error.code;
        }
        return 0;
    }

    /** A request that finds the crate's model in the loose folder. */
    [[nodiscard]] Json request(const std::string& extra = {}) const
    {
        Json result = sed_agent::parseJson("{\"schemaVersion\":1" + (extra.empty() ? extra : "," + extra) + "}");
        Json roots = Json::makeArray();
        roots.array.push_back(Json::makeString(path("loose").string()));
        result.set("resourceRoots", std::move(roots));
        return result;
    }

private:
    fs::path root_{};
};

void testReport(const Workspace& work)
{
    const auto before = sed_agent::readFileBytes(work.path("jk.sed"));
    const auto report = work.run("jk.sed", work.request());
    check(field(report, "ok").boolean && field(report, "command").str == "player-view-audit"
            && field(report, "game").str == "jk" && field(report, "inputSha256").str.size() == 64u,
        "report: names the command, the game and the input");
    check(!field(report, "gameplayVerified").boolean, "report: does not claim that anyone played the level");
    check(sed_agent::readFileBytes(work.path("jk.sed")) == before, "report: leaves the level alone");

    const auto& reach = field(report, "reach");
    check(field(reach, "roomsWithFloor").number == 1.0 && field(reach, "roomsReached").number == 1.0
            && field(reach, "places").number > 300.0 && field(reach, "eyes").number > 0.0
            && field(reach, "step").number == 0.075 && !field(reach, "stoppedEarly").boolean,
        "report: says how far the player got");

    check(count(report, "gapModels") == 1.0 && count(report, "gaps") >= 3.0
            && field(report, "gaps").array.size() == static_cast<std::size_t>(count(report, "gaps"))
            && field(report, "truncated").array.empty(),
        "report: the open crate is one model with several gaps");
    const auto& model = field(report, "gapModels").array.at(0);
    check(field(model, "model").str == "crate.3do" && field(model, "things").array.at(0).number == 1.0
            && field(model, "thingCount").number == 1.0 && field(model, "faces").number == count(report, "gaps"),
        "report: the model row counts its Things and faces");
    const auto& gap = field(report, "gaps").array.at(0);
    check(field(gap, "thing").number == 1.0 && field(gap, "template").str == "crate"
            && field(gap, "material").str == "wall.mat" && field(gap, "degrees").number > 1.0
            && field(gap, "views").number >= 2.0,
        "report: a gap names its Thing, template and texture");
    check(sed_agent::toJsonString(field(model, "camera")) == sed_agent::toJsonString(field(gap, "camera")),
        "report: the model row shows its widest gap");

    const auto& pair = field(report, "overlappingPickups").array.at(0);
    check(count(report, "overlappingPickups") == 1.0 && field(pair, "things").array.at(0).number == 2.0
            && field(pair, "things").array.at(1).number == 3.0 && field(pair, "templates").array.at(1).str == "shield"
            && field(pair, "distance").number == 0.03,
        "report: the two pickups on one spot are a pair");
    const auto& inside = field(report, "inside").array.at(0);
    check(count(report, "inside") == 1.0 && field(inside, "model").str == "crate.3do"
            && field(inside, "eyes").number > 1.0 && std::abs(field(inside, "eye").array.at(0).number) < 0.3,
        "report: the player gets into the crate through its open side");
    check(count(report, "walkThrough") == 0.0 && count(report, "pickupsNotReached") == 0.0
            && count(report, "startsWithoutFloor") == 0.0 && count(report, "skipped") == 0.0,
        "report: nothing else is wrong with the room");
    check(report.find("motsLight") == nullptr, "report: a Jedi Knight level has no notes on MotS light");
}

void testCameraFitsSnapshot(const Workspace& work)
{
    const auto report = work.run("jk.sed", work.request());
    Json request = sed_agent::parseJson(R"({"width":64,"height":64,"projection":"perspective"})");
    request.set("camera", field(field(report, "gaps").array.at(0), "camera"));
    write(work.path("snapshot.json"), sed_agent::toJsonString(request));
    const auto shot = sed_agent::runCommand("snapshot",
        { work.path("jk.sed").string(), work.path("snapshot.json").string(), work.path("shot.png").string() });
    check(field(shot, "ok").boolean, "camera: a gap's camera works in a snapshot request as it is");
}

void testLimit(const Workspace& work)
{
    const auto all = work.run("jk.sed", work.request());
    const auto cut = work.run("jk.sed", work.request(R"("limit":1)"));
    check(field(cut, "gaps").array.size() == 1u && count(cut, "gaps") == count(all, "gaps"),
        "limit: cuts the list and keeps the count");
    const auto& truncated = field(cut, "truncated").array;
    check(truncated.size() == 1u && truncated.front().str == "gaps", "limit: names each list it cut");
}

void testSettings(const Workspace& work)
{
    const auto wide = work.run("jk.sed",
        work.request(R"("step":0.16,"climb":0.5,"gapDepth":0.2,"gapDegrees":80,)"
                     R"("pickupSpacing":0.01,"maxPlaces":9000)"));
    check(sed_agent::toJsonString(field(wide, "settings"))
            == R"({"climb":0.5,"gapDegrees":80,"gapDepth":0.2,"maxPlaces":9000,"pickupSpacing":0.01})",
        "settings: the report repeats what it used");
    check(field(field(wide, "reach"), "step").number == 0.16 && count(wide, "overlappingPickups") == 0.0
            && count(wide, "gaps") < count(work.run("jk.sed", work.request()), "gaps"),
        "settings: reach the check");
}

void testResources(const Workspace& work)
{
    const auto without = sed_agent::runCommand("player-view-audit", { work.path("jk.sed").string() });
    const auto& skipped = field(without, "skipped").array;
    check(count(without, "gaps") == 0.0 && skipped.size() == 1u && field(skipped.front(), "thing").number == 1.0
            && field(skipped.front(), "reason").str == "modelMissing"
            && field(skipped.front(), "name").str == "crate.3do",
        "resources: without them the missing model is named");
    check(count(without, "overlappingPickups") == 1.0, "resources: pickups need none");

    Json request = sed_agent::parseJson("{}");
    Json gobs = Json::makeArray();
    gobs.array.push_back(Json::makeString(work.path("crate.gob").string()));
    request.set("gobs", std::move(gobs));
    check(count(work.run("jk.sed", request), "gaps") >= 3.0, "resources: the model may come from an archive");
}

void testMots(const Workspace& work)
{
    const auto report = work.run("mots.sed", work.request());
    const auto& light = field(report, "motsLight");
    check(field(report, "game").str == "mots" && count(report, "motsDoubleLit") == 1.0
            && field(light, "doubleLit").array.at(0).number == 1.0 && field(light, "noDepthTest").array.size() == 1u
            && field(light, "archRecords").array.empty(),
        "MotS: notes how the original game lights the crate");
}

void testRefusals(const Workspace& work)
{
    const auto refused = [&](const std::string& extra)
    { return work.refusal("jk.sed", work.request(extra)) == sed_agent::kExitUsage; };
    for ( const auto* extra : { R"("unknown":1)", R"("step":0)", R"("step":2)", R"("step":"fine")", R"("climb":-1)",
              R"("climb":9)", R"("gapDepth":11)", R"("gapDegrees":0)", R"("gapDegrees":181)", R"("pickupSpacing":-0.1)",
              R"("maxPlaces":999)", R"("maxPlaces":1500.5)", R"("limit":0)", R"("limit":1001)", R"("limit":true)",
              R"("alsoFrom":0)", R"("alsoFrom":[-1])", R"("alsoFrom":[4])", R"("alsoFrom":["0"])" } )
    {
        check(refused(extra), std::string("refusal: ") + extra);
    }
    check(work.refusal("jk.sed", work.request(R"("alsoFrom":[2])")) == 0, "alsoFrom: takes any Thing in the level");
    check(work.refusal("jk.sed", work.request("\"inputSha256\":\"" + std::string(64, 'a') + "\""))
            == sed_agent::kExitConflict,
        "refusal: a request about another version of the level");
    check(work.refusal("ijim.sed", work.request()) == sed_agent::kExitRefusal,
        "refusal: Infernal Machine has other rules");
    try
    {
        (void)sed_agent::runCommand("player-view-audit", {});
        check(false, "refusal: the level is required");
    }
    catch ( const sed_agent::AgentError& error )
    {
        check(error.code == sed_agent::kExitUsage, "refusal: the level is required");
    }
}

} // namespace

int main()
{
    try
    {
        const Workspace work;
        testReport(work);
        testCameraFitsSnapshot(work);
        testLimit(work);
        testSettings(work);
        testResources(work);
        testMots(work);
        testRefusals(work);
    }
    catch ( const sed_agent::AgentError& error )
    {
        std::cerr << "FAIL: refused: " << error.message << '\n';
        return 1;
    }
    catch ( const std::exception& error )
    {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
    if ( failures != 0 )
    {
        std::cerr << failures << " player-view-audit command check(s) failed\n";
        return 1;
    }
    std::cout << "player-view-audit command tests passed\n";
    return 0;
}
