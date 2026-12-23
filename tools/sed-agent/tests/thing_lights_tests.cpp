#include "../agent_workspace.hpp"
#include "sed/assets/sed.hpp"
#include "sed/level.hpp"
#include "sed/level/build.hpp"
#include "sed/level/geometry.hpp"
#include "sed/values.hpp"

#include <chrono>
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

void write(const fs::path& path, const std::string& value)
{
    std::ofstream out(path, std::ios::binary);
    out.write(value.data(), static_cast<std::streamsize>(value.size()));
    if ( !out )
    {
        throw std::runtime_error("fixture write failed");
    }
}

void addTemplate(sed::Level& level, const char* name, const char* parent,
    const std::initializer_list<std::pair<const char*, const char*>> params)
{
    sed::ThingTemplate row{};
    row.name = name;
    row.parent = parent;
    for ( const auto& [key, value] : params )
    {
        row.values.push_back(sed::deserializeTplValue(key, value));
    }
    level.templates.push_back(std::move(row));
}

void place(sed::Level& level, const char* templateName, const std::int32_t sector)
{
    sed::Thing thing{};
    thing.templateName = templateName;
    thing.name = templateName;
    thing.sector = sector;
    const sed::TVector middle = sed::level::sectorCalcCenter(level.sectors[static_cast<std::size_t>(sector)]);
    thing.x = middle.x;
    thing.y = middle.y;
    thing.z = middle.z;
    level.things.push_back(std::move(thing));
}

// Six rooms in a row along +Y. Rooms 2 to 5 hold nine lamps each; room 1 holds a guard with a headlight and a
// Thing whose template is based on one the level lacks.
sed::Level rooms(const sed::ProjectType kind)
{
    sed::Level level{};
    level.kind = kind;
    level.header.version = kind == sed::ProjectType::IJIM ? 3 : 1;
    level.header.gravity = 4.0;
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
            sed::Surface& surface = level.sectors[static_cast<std::size_t>(ref.sector)]
                                        .surfaces[static_cast<std::size_t>(ref.surface)];
            surface.geo = 0;
            surface.adjoinFlags = sed::SAF_Visible | sed::SAF_Move | sed::SAF_AllowSoundPass;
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
    addTemplate(level, "lamp", "none", { { "light", "0.4" } });
    addTemplate(level, "guard", "none", { { "type", "actor" }, { "typeflags", "0x4" }, { "lightintensity", "0.5" } });
    addTemplate(level, "stray", "_structure", { { "light", "0.3" } });
    place(level, "guard", 1);
    place(level, "stray", 1);
    for ( std::int32_t room = 2; room < 6; ++room )
    {
        for ( int i = 0; i < 9; ++i )
        {
            place(level, "lamp", room);
        }
    }
    return level;
}

class Workspace
{
public:
    Workspace()
        : root_(fs::temp_directory_path()
              / ("red_thing_lights_cli_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())))
    {
        fs::create_directories(root_);
        for ( const auto& [name, kind] : { std::pair{ "hall.sed", sed::ProjectType::JKDF2 },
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

    [[nodiscard]] Json query(const std::string& request, const std::string& level = "hall.sed") const
    {
        write(root_ / "query.json", request);
        return sed_agent::runCommand("query", { (root_ / level).string(), (root_ / "query.json").string() });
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

void testReport(const Workspace& work)
{
    const Json report = work.query(R"({"schemaVersion":1,"collection":"thingLights","yawSteps":4,"pitchDegrees":[0]})");
    check(field(report, "ok").boolean && field(report, "command").str == "query"
            && field(report, "collection").str == "thingLights" && field(report, "slots").number == 32
            && field(report, "reserve").number == 8 && !field(report, "runtimeVerified").boolean
            && field(report, "inputSha256").str.size() == 64,
        "the query names the list of 32 and the level it read");
    const Json& sources = field(report, "sources");
    check(field(sources, "things").number == 37 && field(sources, "places").number == 37
            && field(sources, "headlights").number == 1 && field(sources, "passedOverInView").number == 0
            && field(sources, "unresolvedTemplates").number == 1
            && field(field(sources, "unresolvedThings").array.at(0), "template").str == "stray",
        "it counts the Things that give light and names the ones it cannot follow");
    // From room 0 looking up the corridor: a headlight in room 1 and 36 lamps beyond it.
    check(field(report, "viewpoints").number == 6 && field(report, "frames").number == 24
            && field(report, "complete").boolean && field(report, "maxWanted").number == 37
            && field(report, "overLimit").number == 6 && field(report, "tight").number == 0
            && field(report, "total").number == 6,
        "every viewpoint here has a frame that asks for more than 32");
    const Json& first = field(report, "items").array.at(0);
    check(field(first, "sector").number == 0 && field(first, "yawDegrees").number == 0
            && field(first, "visibleSectors").number == 6 && field(first, "wanted").number == 37
            && field(first, "fromSectorsOutOfView").number == 0 && field(first, "free").number == 0
            && field(first, "overLimit").boolean && field(first, "unlitCount").number == 5
            && field(first, "unlitThings").array.size() == 5,
        "a row gives the heaviest frame of its viewpoint and what it leaves without light");
    const Json& unlit = field(first, "unlitThings").array.at(0);
    check(field(unlit, "template").str == "lamp" && field(unlit, "sector").number == 5
            && field(unlit, "thing").number == 33,
        "the Things left out are named with their template and sector, in the engine's order");

    const Json page = work.query(R"({"collection":"thingLights","yawSteps":4,"pitchDegrees":[0],"offset":4,"limit":1})");
    check(field(page, "items").array.size() == 1 && field(page, "offset").number == 4
            && field(page, "nextOffset").number == 5 && field(page, "total").number == 6
            && field(field(page, "items").array.at(0), "sector").number == 4,
        "rows are paged and the counts stay complete");
    const Json last = work.query(R"({"collection":"thingLights","yawSteps":4,"pitchDegrees":[0],"offset":5})");
    check(field(last, "nextOffset").type == Json::Type::Null, "the last page has no next offset");
}

void testViewpointsAndReserve(const Workspace& work)
{
    // Room 0 with its back to the corridor: the guard's headlight next door, and the lamps of room 2 at 1.5.
    const Json turned = work.query(
        R"({"collection":"thingLights","viewpoints":[{"position":[0.5,0.5,0.5],"yawDegrees":180}]})");
    const Json& row = field(turned, "items").array.at(0);
    check(field(turned, "frames").number == 1 && field(row, "sector").number == 0
            && field(row, "visibleSectors").number == 1 && field(row, "wanted").number == 10
            && field(row, "fromSectorsOutOfView").number == 10 && field(row, "free").number == 22
            && !field(row, "overLimit").boolean && field(turned, "overLimit").number == 0
            && field(turned, "tight").number == 0,
        "a viewpoint with a heading is one frame, and rooms behind the camera still give light");

    const Json reserved = work.query(
        R"({"collection":"thingLights","viewpoints":[{"position":[0.5,0.5,0.5],"yawDegrees":180}],"reserve":23})");
    check(field(reserved, "reserve").number == 23 && field(reserved, "tight").number == 1,
        "a frame that leaves fewer places than the reserve is counted as tight");

    const Json chosen = work.query(R"({"collection":"thingLights","sectors":[5],"yawSteps":4,"pitchDegrees":[0]})");
    check(field(chosen, "viewpoints").number == 1 && field(field(chosen, "items").array.at(0), "sector").number == 5,
        "sectors picks the viewpoints to check");

    const Json mots = work.query(R"({"collection":"thingLights","sectors":[0],"yawSteps":4,"pitchDegrees":[0]})",
        "mots.sed");
    check(field(mots, "maxWanted").number == 37, "MotS levels are counted the same way");
}

void testRefusals(const Workspace& work)
{
    for ( const char* malformed : { R"({"collection":"thingLights","extra":1})",
              R"({"collection":"thingLights","schemaVersion":2})", R"({"collection":"thingLights","yawSteps":0})",
              R"({"collection":"thingLights","yawSteps":73})", R"({"collection":"thingLights","reserve":33})",
              R"({"collection":"thingLights","reserve":1.5})", R"({"collection":"thingLights","limit":0})",
              R"({"collection":"thingLights","limit":201})", R"({"collection":"thingLights","pitchDegrees":[]})",
              R"({"collection":"thingLights","pitchDegrees":[90]})",
              R"({"collection":"thingLights","fieldOfViewDegrees":180})",
              R"({"collection":"thingLights","sectors":[6]})", R"({"collection":"thingLights","sectors":[]})",
              R"({"collection":"thingLights","sectors":[0],"viewpoints":[{"position":[0.5,0.5,0.5]}]})",
              R"({"collection":"thingLights","viewpoints":[{"position":[0.5,0.5]}]})",
              R"({"collection":"thingLights","viewpoints":[{"position":[0.5,0.5,0.5],"pitchDegrees":10}]})",
              R"({"collection":"thingLights","viewpoints":[{"position":[0.5,0.5,0.5],"roll":1}]})",
              R"({"collection":"thingLights","runtimeProfile":"jkweb"})" } )
    {
        check(refusal([&] { return work.query(malformed); }).exit == sed_agent::kExitUsage,
            std::string("a malformed request is a usage error: ") + malformed);
    }
    const Refusal outside = refusal([&]
    {
        return work.query(R"({"collection":"thingLights","viewpoints":[{"position":[9,9,9]}]})");
    });
    check(outside.exit == sed_agent::kExitRefusal && outside.code == "thingLightsViewpointOutside",
        "a viewpoint outside the level is refused");
    const Refusal other = refusal([&] { return work.query(R"({"collection":"thingLights"})", "ijim.sed"); });
    check(other.exit == sed_agent::kExitRefusal && other.code == "thingLightsUnsupported",
        "Infernal Machine levels are refused: the list is the JK and MotS renderer's");
}

} // namespace

int main()
{
    try
    {
        const Workspace work;
        testReport(work);
        testViewpointsAndReserve(work);
        testRefusals(work);
    }
    catch ( const std::exception& error )
    {
        check(false, std::string("unexpected exception: ") + error.what());
    }
    if ( failures != 0 )
    {
        std::cerr << failures << " thing lights query check(s) failed\n";
        return 1;
    }
    std::cout << "thing lights query tests passed\n";
    return 0;
}
