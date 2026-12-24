#include "../agent_workspace.hpp"
#include "sed/assets/sed.hpp"
#include "sed/level.hpp"
#include "sed/level/build.hpp"
#include "sed/level/geometry.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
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

void write(const fs::path& path, const std::string& value)
{
    std::ofstream out(path, std::ios::binary);
    out.write(value.data(), static_cast<std::streamsize>(value.size()));
    if ( !out )
    {
        throw std::runtime_error("fixture write failed");
    }
}

std::string read(const fs::path& path)
{
    std::ifstream in(path, std::ios::binary);
    return { std::istreambuf_iterator<char>(in), {} };
}

// Six rooms in a row along +Y. Room 2 is under water; rooms 3 and 4 are on the layer "caves". The portal between
// rooms 4 and 5 is a window: seen through, not crossed.
sed::Level rooms(const sed::ProjectType kind)
{
    sed::Level level{};
    level.kind = kind;
    level.header.version = kind == sed::ProjectType::IJIM ? 3 : 1;
    level.header.gravity = 4.0;
    level.layers = { "main", "caves", "unused" };
    const auto cube = sed::level::makeSectorPrimitiveShape(kind, sed::level::SectorPrimitive::Cube);
    for ( int i = 0; i < 6; ++i )
    {
        const double y = static_cast<double>(i);
        (void)sed::level::levelCreateSectorFromShapeBox(level, cube, { 0.0, y, 0.0 }, { 1.0, y + 1.0, 1.0 });
    }
    const auto faceToward = [](const sed::Sector& sector, const double normalY)
    {
        for ( std::size_t i = 0; i < sector.surfaces.size(); ++i )
        {
            if ( sector.surfaces[i].normal.y * normalY > 0.999 )
            {
                return static_cast<std::int32_t>(i);
            }
        }
        throw std::runtime_error("fixture room has no end face");
    };
    for ( std::int32_t i = 0; i + 1 < 6; ++i )
    {
        const sed::SurfaceRef out{ i, faceToward(level.sectors[static_cast<std::size_t>(i)], -1.0) };
        const sed::SurfaceRef in{ i + 1, faceToward(level.sectors[static_cast<std::size_t>(i) + 1], 1.0) };
        if ( !sed::level::levelSysAdjoinSurfaces(level, out, in, true) )
        {
            throw std::runtime_error("fixture rooms do not join");
        }
        for ( const sed::SurfaceRef ref : { out, in } )
        {
            level.sectors[static_cast<std::size_t>(ref.sector)].surfaces[static_cast<std::size_t>(ref.surface)].adjoinFlags
                = i == 4 ? sed::SAF_Visible : sed::SAF_Visible | sed::SAF_Move | sed::SAF_AllowSoundPass;
        }
    }
    for ( auto& sector : level.sectors )
    {
        sector.ambient = { 0.2f, 0.2f, 0.2f, 1.0f };
        for ( auto& surface : sector.surfaces )
        {
            if ( !surface.adjoin )
            {
                surface.material = "wall.mat";
                surface.geo = 4;
            }
        }
    }
    level.sectors[2].flags |= sed::SECF_Underwater;
    level.sectors[3].layer = 1;
    level.sectors[4].layer = 1;
    return level;
}

class Workspace
{
public:
    Workspace()
        : root_(fs::temp_directory_path()
              / ("red_level_fog_cli_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())))
    {
        fs::create_directories(root_);
        for ( const auto& [name, kind] : { std::pair{ "Canyon.sed", sed::ProjectType::JKDF2 },
                  std::pair{ "mots.sed", sed::ProjectType::MOTS }, std::pair{ "ijim.sed", sed::ProjectType::IJIM } } )
        {
            const auto bytes = sed::assets::saveToSedBytes(rooms(kind));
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

    [[nodiscard]] Json profile(const std::string& request, const std::vector<std::string>& more = {},
        const std::string& level = "Canyon.sed") const
    {
        write(root_ / "request.json", request);
        std::vector<std::string> args{ path(level).string(), path("request.json").string() };
        args.insert(args.end(), more.begin(), more.end());
        return sed_agent::runCommand("fog-profile", args);
    }

    [[nodiscard]] Json checkFog(const std::string& fog, const std::string& request = {},
        const std::string& level = "Canyon.sed") const
    {
        std::vector<std::string> args{ path(level).string(), path(fog).string() };
        if ( !request.empty() )
        {
            write(root_ / "check.json", request);
            args.push_back(path("check.json").string());
        }
        return sed_agent::runCommand("fog-check", args);
    }

private:
    fs::path root_;
};

struct Refusal
{
    int exit{};
    std::string code{};
};

template <class Run>
Refusal refusal(Run&& run)
{
    try
    {
        (void)run();
    }
    catch ( const sed_agent::AgentError& error )
    {
        return { error.code, error.errorCode };
    }
    return {};
}

const char* const kCanyon = R"({"schemaVersion":1,
  "fog":{"color":[176,190,214],"start":-1.5,"end":40,"radial":false,"skyFogFactor":0.35},
  "underwater":{"color":[10,60,70],"start":-0.5,"end":3},
  "sectorGroups":[{"layer":"caves","end":9,"transitionSec":0},{"sectors":[5],"enabled":false}],
  "excludeMaterials":["Glass.MAT"]})";

void testPlanAndPublish(const Workspace& work)
{
    const Json plan = work.profile(kCanyon);
    const std::string text = field(plan, "text").str;
    const std::string hash = field(plan, "outputSha256").str;
    check(field(plan, "ok").boolean && field(plan, "command").str == "fog-profile" && !field(plan, "published").boolean
            && field(plan, "levelName").str == "canyon.jkl" && hash == sed_agent::sha256Hex(text)
            && field(plan, "bytes").number == static_cast<double>(text.size()) && field(plan, "game").str == "jk"
            && !field(plan, "runtimeVerified").boolean,
        "a plan names the level by its JKL file name and gives the file's text and hash");
    check(text.find("\"canyon.jkl\": {") != std::string::npos && text.find("\"3-4\": {") != std::string::npos
            && text.find("\"5\": {") != std::string::npos && text.find("\"excludeMaterials\": [\"glass.mat\"]") != std::string::npos
            && text.find("\"color\": [176, 190, 214]") != std::string::npos,
        "the text holds the level's fog with a layer's sectors as one key");
    const Json& keys = field(plan, "sectorKeys");
    check(field(plan, "sectorKeyCount").number == 2 && keys.array.size() == 2 && keys.array[0].str == "3-4"
            && keys.array[1].str == "5",
        "the plan lists the sector keys it wrote");
    const Json& summary = field(plan, "summary");
    check(field(summary, "errors").number == 0 && field(summary, "sectors").number == 6
            && field(summary, "foggedSectors").number == 5 && field(summary, "underwaterSectors").number == 1
            && field(summary, "differentFogs").number == 4 && field(summary, "portalsWhereFogChanges").number == 2
            && field(summary, "windowsBetweenDifferentFogs").number == 1,
        "the plan shows what the level gets: four fogs over six rooms, two portals where fog changes and a window");
    const Json& steps = field(plan, "portalSteps");
    check(field(plan, "fogs").array.size() == 4 && field(field(plan, "fogs").array[0], "sectorCount").number == 2
            && steps.array.size() == 3 && field(steps.array[0], "playerCrosses").boolean
            && field(steps.array[1], "playerCrosses").boolean && !field(steps.array[2], "playerCrosses").boolean
            && field(steps.array[2], "switchesFog").boolean && field(steps.array[2], "sector").number == 4
            && field(steps.array[2], "otherSector").number == 5,
        "fogs come with their sectors, the commonest first, and portals the player crosses come before windows");
    bool snaps = false;
    for ( const Json& row : field(plan, "diagnostics").array )
    {
        snaps = snaps || field(row, "code").str == "fogStepSnaps";
    }
    check(snaps, "a transition time of 0 is pointed out in the plan");
    check(!fs::exists(work.path("fog.json")), "a plan writes nothing");

    const Json published = work.profile(kCanyon, { hash, work.path("fog.json").string() });
    check(field(published, "published").boolean && field(published, "outputSha256").str == hash
            && read(work.path("fog.json")) == text,
        "publishing writes exactly the planned bytes");
    check(refusal([&] { return work.profile(kCanyon, { hash, work.path("fog.json").string() }); }).exit == sed_agent::kExitRefusal,
        "an existing output is never replaced");
    const Refusal stale = refusal([&] { return work.profile(kCanyon, { std::string(64, 'a'), work.path("other.json").string() }); });
    check(stale.exit == sed_agent::kExitConflict && stale.code == "levelFogPlanMismatch" && !fs::exists(work.path("other.json")),
        "a hash that is not the plan's publishes nothing");
    check(refusal([&] { return work.profile(kCanyon, { hash, work.path("fog.txt").string() }); }).exit == sed_agent::kExitUsage
            && refusal([&] { return work.profile(kCanyon, { "nothex", work.path("x.json").string() }); }).exit == sed_agent::kExitUsage
            && refusal([&] { return work.profile(kCanyon, { hash }); }).exit == sed_agent::kExitUsage,
        "the output must be a .json path with a 64-digit hash");

    // One component above 1 puts a colour on the 0 to 255 scale, as it does in the engine.
    const Json mixed = work.profile(R"({"fog":{"color":[0,128,255]},"underwater":{"color":[1,1,1]}})");
    check(field(mixed, "text").str.find("\"color\": [0, 128, 255]") != std::string::npos
            && field(mixed, "text").str.find("\"color\": [255, 255, 255]") != std::string::npos
            && field(field(mixed, "levelFog"), "color255").array[1].number == 128,
        "a colour with a zero in it is still read on the 0 to 255 scale, and three ones are white");

    const Json mots = work.profile(R"({"fog":{"mode":"exp2","density":0.08,"color":[0.2,0.25,0.3]}})", {}, "mots.sed");
    check(field(mots, "game").str == "mots" && field(mots, "levelName").str == "mots.jkl"
            && field(mots, "text").str.find("\"mode\": \"exp2\"") != std::string::npos
            && field(field(mots, "levelFog"), "density").number == 0.08 && !field(mots, "levelFog").find("end"),
        "MotS levels get fog the same way, and exp2 fog is described by its density");
}

void testMerge(const Workspace& work)
{
    write(work.path("episode.json"),
        R"({"schemaVersion":1,"levels":{"swamp.jkl":{"end":12.50,"color":[20,40,20]},"CANYON.JKL":{"end":1}},"tool":"hand"})");
    const std::string episodeHash = sed_agent::sha256Hex(read(work.path("episode.json")));
    Json request = sed_agent::parseJson(kCanyon);
    request.set("mergeFrom", Json::makeString(work.path("episode.json").string()));
    request.set("mergeFromSha256", Json::makeString(episodeHash));
    const Json plan = work.profile(sed_agent::toJsonString(request));
    const std::string text = field(plan, "text").str;
    check(field(plan, "mergedIntoExistingFile").boolean && field(plan, "replacedExistingEntry").boolean
            && field(plan, "mergeFromSha256").str == episodeHash && text.find("\"swamp.jkl\"") != std::string::npos
            && text.find("\"end\": 12.50") != std::string::npos && text.find("CANYON.JKL") == std::string::npos
            && text.find("\"tool\": \"hand\"") != std::string::npos,
        "merging replaces this level's entry and keeps the others as written");
    // The plan is about this level. What is wrong with another level's fog is that level's check to report.
    write(work.path("others.json"),
        R"({"schemaVersion":1,"levels":{"swamp.jkl":{"colour":[20,40,20],"start":30,"end":10,"sectors":{"9-4":{"end":2}}}}})");
    Json beside = sed_agent::parseJson(kCanyon);
    beside.set("mergeFrom", Json::makeString(work.path("others.json").string()));
    const Json quiet = work.profile(sed_agent::toJsonString(beside));
    bool foreign = false;
    for ( const Json& row : field(quiet, "diagnostics").array )
    {
        const Json* path = row.find("path");
        foreign = foreign || (path && path->str.find("swamp.jkl") != std::string::npos);
    }
    check(!foreign && field(field(quiet, "summary"), "errors").number == 0
            && field(quiet, "text").str.find("\"colour\": [20, 40, 20]") != std::string::npos,
        "a merge plan reports on its own level and carries the other levels as they are");

    request.set("mergeFromSha256", Json::makeString(std::string(64, 'b')));
    const Refusal changed = refusal([&] { return work.profile(sed_agent::toJsonString(request)); });
    check(changed.exit == sed_agent::kExitConflict && changed.code == "levelFogMergeSourceChanged",
        "a changed merge source is a stale request");
    Json orphan = sed_agent::parseJson(kCanyon);
    orphan.set("mergeFromSha256", Json::makeString(episodeHash));
    check(refusal([&] { return work.profile(sed_agent::toJsonString(orphan)); }).exit == sed_agent::kExitUsage,
        "a merge hash needs a merge source");
    write(work.path("broken.json"), "{ nope");
    Json broken = sed_agent::parseJson(kCanyon);
    broken.set("mergeFrom", Json::makeString(work.path("broken.json").string()));
    const Refusal ignored = refusal([&] { return work.profile(sed_agent::toJsonString(broken)); });
    check(ignored.exit == sed_agent::kExitRefusal && ignored.code == "fogMergeSourceIgnored",
        "a merge source the engine would ignore is refused");
    broken.set("mergeFrom", Json::makeString(work.path("absent.json").string()));
    check(refusal([&] { return work.profile(sed_agent::toJsonString(broken)); }).exit == sed_agent::kExitInput,
        "a merge source that cannot be read is an input error");
}

void testProfileRefusals(const Workspace& work)
{
    const auto exitOf = [&](const std::string& request, const std::string& level = "Canyon.sed")
    {
        return refusal([&] { return work.profile(request, {}, level); });
    };
    for ( const char* malformed : { R"({})", R"({"fog":[]})", R"({"fog":{},"extra":1})", R"({"fog":{"colour":[1,2,3]}})",
              R"({"fog":{"mode":"exp"}})", R"({"fog":{"mode":1}})", R"({"fog":{"enabled":1}})",
              R"({"fog":{"color":[1,2]}})", R"({"fog":{"color":[1,2,300]}})", R"({"fog":{"color":[-1,0,0]}})",
              R"({"fog":{"color":["a",0,0]}})", R"({"fog":{"start":20000}})", R"({"fog":{"end":0}})",
              R"({"fog":{"density":11}})", R"({"fog":{"maxOpacity":1.5}})", R"({"fog":{"transitionSec":-1}})",
              R"({"fog":{},"underwater":4})", R"({"fog":{},"heightZones":{}})", R"({"fog":{},"heightZones":[{"minZ":"a","end":3}]})",
              R"({"fog":{},"sectorGroups":[{"end":3}]})", R"({"fog":{},"sectorGroups":[{"sectors":[1],"layer":"caves","end":3}]})",
              R"({"fog":{},"sectorGroups":[{"sectors":[],"end":3}]})", R"({"fog":{},"sectorGroups":[{"sectors":[1.5],"end":3}]})",
              R"({"fog":{},"sectorGroups":[{"sectors":[1],"end":3,"underwater":{}}]})",
              R"({"fog":{},"skyMaterials":"sky.mat"})", R"({"fog":{},"skyMaterials":[3]})", R"({"fog":{},"levelName":"canyon"})",
              R"({"fog":{},"levelName":"jkl/canyon.jkl"})", R"({"fog":{},"limit":0})", R"({"fog":{},"mergeFrom":""})",
              R"({"schemaVersion":2,"fog":{}})" } )
    {
        const Refusal refused = exitOf(malformed);
        check(refused.exit == sed_agent::kExitUsage, std::string("a malformed request is a usage error: ") + malformed);
    }
    const auto code = [&](const std::string& request) { return exitOf(request).code; };
    check(code(R"({"fog":{"start":30}})") == "fogEndNotAfterStart"
            && code(R"({"fog":{"end":5},"sectorGroups":[{"sectors":[1],"start":6}]})") == "fogEndNotAfterStart"
            && code(R"({"fog":{"mode":"exp2","density":0}})") == "fogDensityZero"
            && code(R"({"fog":{"mode":"off"},"underwater":{"end":3}})") == "fogOverrideStaysOff",
        "fog the engine would draw as a wall, not draw, or leave off is refused with its reason");
    check(code(R"({"fog":{},"sectorGroups":[{"sectors":[1,2],"end":3},{"sectors":[2],"end":4}]})") == "fogSectorGroupsOverlap"
            && code(R"({"fog":{},"sectorGroups":[{"layer":"caves","end":3},{"sectors":[4],"end":4}]})") == "fogSectorGroupsOverlap"
            && code(R"({"fog":{},"sectorGroups":[{"sectors":[6],"end":3}]})") == "fogSectorMissing"
            && code(R"({"fog":{},"sectorGroups":[{"layer":"attic","end":3}]})") == "levelFogLayerMissing"
            && code(R"({"fog":{},"sectorGroups":[{"layer":"unused","end":3}]})") == "levelFogLayerEmpty"
            && code(R"({"fog":{},"sectorGroups":[{"sectors":[1]}]})") == "fogOverrideEmpty"
            && code(R"({"fog":{},"heightZones":[{"end":3}]})") == "fogHeightZoneDropped"
            && code(R"({"fog":{},"skyMaterials":["a.mat"],"excludeMaterials":["A.MAT"]})") == "fogMaterialInBothLists",
        "sector groups, height zones and material lists the engine would not apply as meant are refused");
    for ( const char* refused : { R"({"fog":{"start":30}})", R"({"fog":{},"sectorGroups":[{"sectors":[6],"end":3}]})" } )
    {
        check(exitOf(refused).exit == sed_agent::kExitRefusal, std::string("a refusal exits with 5: ") + refused);
    }
    const Refusal game = exitOf(R"({"fog":{}})", "ijim.sed");
    check(game.exit == sed_agent::kExitRefusal && game.code == "levelFogUnsupportedGame",
        "Infernal Machine levels are refused: its engine has no fog.json");
    check(exitOf(R"({"inputSha256":")" + std::string(64, 'c') + R"(","fog":{}})").exit == sed_agent::kExitConflict,
        "a stale level hash is a conflict");
    check(refusal([&] { return sed_agent::runCommand("fog-profile", { work.path("Canyon.sed").string() }); }).exit
            == sed_agent::kExitUsage,
        "the request is required");
}

void testCheck(const Workspace& work)
{
    const Json plan = work.profile(kCanyon);
    write(work.path("checked.json"), field(plan, "text").str);

    const Json report = work.checkFog("checked.json",
        R"({"probes":[{"sector":0},{"sector":3,"z":0.25},{"position":[0.5,2.5,0.5]},{"sector":0,"underwater":true},{"sector":5}],)"
        R"("distances":[0,10,40]})");
    const Json& engine = field(report, "engine");
    check(field(report, "ok").boolean && field(report, "command").str == "fog-check"
            && field(report, "levelName").str == "canyon.jkl" && field(engine, "readsTheFile").boolean
            && field(engine, "hasFogForThisLevel").boolean && field(engine, "levelCount").number == 1
            && field(report, "fogSha256").str == field(plan, "outputSha256").str && !field(report, "runtimeVerified").boolean,
        "the check says whether the engine reads the file and has fog for this level");
    check(sed_agent::toJsonString(field(report, "summary")) == sed_agent::toJsonString(field(plan, "summary"))
            && sed_agent::toJsonString(field(report, "fogs")) == sed_agent::toJsonString(field(plan, "fogs"))
            && sed_agent::toJsonString(field(report, "portalSteps")) == sed_agent::toJsonString(field(plan, "portalSteps")),
        "checking the written file gives what the plan promised");

    const Json& probes = field(report, "probes");
    check(probes.array.size() == 5, "every probe is answered");
    const auto fogAt = [&](const std::size_t probe, const std::size_t distance)
    {
        return field(field(probes.array[probe], "curve").array[distance], "fog").number;
    };
    check(field(probes.array[0], "z").number == 0.5 && !field(probes.array[0], "underwater").boolean
            && std::fabs(fogAt(0, 0) - 1.5 / 41.5) < 1e-4 && std::fabs(fogAt(0, 1) - 11.5 / 41.5) < 1e-4 && fogAt(0, 2) == 1.0
            && field(probes.array[0], "fullFogDistance").number == 40 && field(probes.array[0], "halfFogDistance").number == 19.25,
        "a sector probe stands at the height of its middle and gives the fog over distance");
    check(field(probes.array[1], "z").number == 0.25 && field(field(probes.array[1], "fog"), "end").number == 9
            && field(field(probes.array[1], "fog"), "transitionSec").number == 0,
        "a probe in a group's sector gets the group's fog");
    check(field(probes.array[2], "sector").number == 2 && field(probes.array[2], "underwater").boolean
            && field(field(probes.array[2], "fog"), "end").number == 3
            && field(field(probes.array[2], "fog"), "color255").array[1].number == 60,
        "a position is placed in its sector, and an underwater sector gets the underwater fog");
    check(field(field(probes.array[3], "fog"), "end").number == 3, "a probe can ask for the underwater fog anywhere");
    check(!field(field(probes.array[4], "fog"), "enabled").boolean && fogAt(4, 2) == 0.0
            && field(probes.array[4], "halfFogDistance").type == Json::Type::Null,
        "a sector with fog off has none at any distance");

    const Json limited = work.checkFog("checked.json", R"({"limit":1})");
    check(field(limited, "fogs").array.size() == 1 && field(limited, "portalSteps").array.size() == 1
            && field(field(limited, "truncated"), "fogs").boolean && field(field(limited, "truncated"), "portalSteps").boolean
            && field(field(limited, "summary"), "differentFogs").number == 4
            && field(field(limited, "summary"), "portalsWhereFogChanges").number == 2
            && field(field(limited, "summary"), "windowsBetweenDifferentFogs").number == 1,
        "lists are cut at the limit and the counts stay complete");

    // The same file under another level name has nothing for this level.
    const Json other = work.checkFog("checked.json", R"({"levelName":"Elsewhere.JKL"})");
    bool missing = false;
    for ( const Json& row : field(other, "diagnostics").array )
    {
        missing = missing || (field(row, "code").str == "fogNoEntryForLevel" && field(row, "severity").str == "error");
    }
    check(field(other, "levelName").str == "elsewhere.jkl" && !field(field(other, "engine"), "hasFogForThisLevel").boolean
            && missing && !other.find("fogs") && field(field(other, "summary"), "errors").number == 1,
        "a file without fog for the level is an error finding, not a failed command");
    const Refusal probe = refusal([&] { return work.checkFog("checked.json", R"({"levelName":"elsewhere.jkl","probes":[{"sector":0}]})"); });
    check(probe.exit == sed_agent::kExitRefusal && probe.code == "levelFogNoEntry", "there is nothing to probe without fog");

    write(work.path("hand.json"), "{\n \"schemaVersion\": 1,\n \"levels\": {\n  \"canyon.jkl\": {\n   \"Color\": [200, 200, 200],\n"
                                  "   \"sectors\": { \"9-4\": { \"end\": 3 }, \"40\": { \"end\": 5 } }\n  }\n }\n}\n");
    const Json hand = work.checkFog("hand.json");
    std::vector<std::string> codes{};
    std::vector<double> lines{};
    for ( const Json& row : field(hand, "diagnostics").array )
    {
        codes.push_back(field(row, "code").str + "/" + field(row, "about").str);
        lines.push_back(row.find("line") ? field(row, "line").number : 0);
    }
    const auto found = [&](const std::string& code) { return std::find(codes.begin(), codes.end(), code) != codes.end(); };
    check(found("fogFieldMisspelled/file") && found("fogSectorKeyDropped/file") && found("fogSectorMissing/level")
            && field(field(hand, "summary"), "errors").number == 3 && lines.at(0) == 5,
        "a hand-written file's dropped fields and dead sector entries are listed with their lines");

    write(work.path("broken.json"), "{ \"levels\": {");
    const Json broken = work.checkFog("broken.json");
    check(field(broken, "ok").boolean && !field(field(broken, "engine"), "readsTheFile").boolean
            && field(field(broken, "diagnostics").array[0], "code").str == "fogJsonInvalid",
        "a file the engine cannot read is reported, not refused");

    for ( const char* malformed : { R"({"probes":{}})", R"({"probes":[{}]})", R"({"probes":[{"sector":0,"position":[0,0,0]}]})",
              R"({"probes":[{"position":[0,0]}]})", R"({"probes":[{"position":[0,0,0],"z":1}]})",
              R"({"probes":[{"sector":0,"depth":1}]})", R"({"distances":[]})", R"({"distances":[-1]})", R"({"levelName":7})",
              R"({"limit":1001})", R"({"fog":{}})" } )
    {
        check(refusal([&] { return work.checkFog("checked.json", malformed); }).exit == sed_agent::kExitUsage,
            std::string("a malformed check request is a usage error: ") + malformed);
    }
    check(refusal([&] { return work.checkFog("checked.json", R"({"probes":[{"sector":6}]})"); }).code == "levelFogProbeOutside"
            && refusal([&] { return work.checkFog("checked.json", R"({"probes":[{"position":[9,9,9]}]})"); }).code == "levelFogProbeOutside",
        "a probe must be inside the level");
    check(refusal([&] { return work.checkFog("checked.json", {}, "ijim.sed"); }).code == "levelFogUnsupportedGame"
            && refusal([&] { return work.checkFog("absent.json"); }).exit == sed_agent::kExitInput
            && refusal([&] { return sed_agent::runCommand("fog-check", { work.path("Canyon.sed").string() }); }).exit
                == sed_agent::kExitUsage,
        "the level must be a JK or MotS level and the file must be readable");
}

} // namespace

int main()
{
    try
    {
        const Workspace work;
        testPlanAndPublish(work);
        testMerge(work);
        testProfileRefusals(work);
        testCheck(work);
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
        std::cerr << failures << " level fog command check(s) failed\n";
        return 1;
    }
    std::cout << "level fog command tests passed\n";
    return 0;
}
