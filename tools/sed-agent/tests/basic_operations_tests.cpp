#include "../agent_workspace.hpp"

#include "sed/assets/jkl.hpp"
#include "sed/assets/gob.hpp"
#include "sed/assets/sed.hpp"
#include "sed/level/geometry.hpp"
#include "sed/level/prefab.hpp"
#include "sed/values.hpp"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <filesystem>
#include <sstream>
#include <iomanip>
#include <fstream>
#include <iostream>
#include <numbers>
#include <stdexcept>
#include <string>
#include <vector>

namespace
{
namespace fs = std::filesystem;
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

void writeText(const fs::path& path, const std::string& text)
{
    std::ofstream output(path, std::ios::binary);
    output << text;
    if ( !output )
    {
        throw std::runtime_error("cannot write synthetic request/fixture");
    }
}

fs::path request(const fs::path& root, const std::string& operations)
{
    const auto path = root / ("request-" + std::to_string(++requestNumber) + ".json");
    writeText(path, "{\"schemaVersion\":1,\"operations\":[" + operations + "]}");
    return path;
}

sed_agent::Json apply(const fs::path& root, const fs::path& source, const fs::path& output,
    const std::string& operations)
{
    const auto patch = request(root, operations);
    const std::string before = sed_agent::readFileBytes(source);
    const auto planned = sed_agent::runCommand("plan", { source.string(), patch.string() });
    const auto* hash = planned.find("outputSha256");
    check(hash && hash->type == sed_agent::Json::Type::String, "plan provides output hash");
    check(!fs::exists(output), "plan publishes no level output");
    if ( !hash )
    {
        return planned;
    }
    (void)sed_agent::runCommand("apply", { source.string(), patch.string(), output.string(), hash->str });
    check(sed_agent::sha256Hex(sed_agent::readFileBytes(output)) == hash->str,
        "applied output matches reviewed bytes");
    check(sed_agent::readFileBytes(source) == before, "editing leaves source bytes unchanged");
    return planned;
}

int face(const sed::Sector& sector, const double xNormal)
{
    for ( std::size_t i = 0; i < sector.surfaces.size(); ++i )
    {
        if ( sector.surfaces[i].normal.x * xNormal > 0.99 )
        {
            return static_cast<int>(i);
        }
    }
    throw std::runtime_error("synthetic room has no requested X face");
}

void expectRefusal(const fs::path& root, const fs::path& source,
    const std::string& operations, const std::string& code)
{
    const auto patch = request(root, operations);
    const auto output = root / ("refused-" + std::to_string(requestNumber) + source.extension().string());
    const std::string before = sed_agent::readFileBytes(source);
    try
    {
        (void)sed_agent::runCommand("apply", { source.string(), patch.string(), output.string() });
        check(false, "operation must refuse with " + code);
    }
    catch ( const sed_agent::AgentError& error )
    {
        check(error.errorCode == code, "expected " + code + ", received " + error.errorCode
            + ": " + error.message);
    }
    check(!fs::exists(output), "refusal publishes no output");
    check(sed_agent::readFileBytes(source) == before, "refusal leaves source unchanged");
}

void connectedRooms(const fs::path& root, const fs::path& starter)
{
    const auto original = sed::assets::loadFromJKL(starter);
    const int sourceFace = face(original.sectors[0], -1.0);
    const auto twoRooms = root / "two-rooms.jkl";
    apply(root, starter, twoRooms, "{\"op\":\"extrudeSurface\",\"sector\":0,\"surface\":"
        + std::to_string(sourceFace) + ",\"distance\":2}");
    auto two = sed::assets::loadFromJKL(twoRooms);
    check(two.sectors.size() == 2, "extrusion appends one room");
    check(two.sectors[0].surfaces[sourceFace].adjoin.has_value(), "extrusion connects source");
    const auto threeRooms = root / "three-rooms.jkl";
    apply(root, twoRooms, threeRooms, R"({"op":"addBox","center":[4,0,0],"halfSize":[1,1,1]})");
    auto three = sed::assets::loadFromJKL(threeRooms);
    check(three.sectors.size() == 3, "box appends third room");
    const int joinFrom = face(three.sectors[1], -1.0);
    const int joinTo = face(three.sectors[2], 1.0);
    const auto finished = root / "connected-material-lit.jkl";
    int wall = 0;
    while ( three.sectors[0].surfaces[wall].adjoin )
    {
        ++wall;
    }
    const int vertex = three.sectors[0].surfaces[wall].vertices[0];
    const std::string target = ",\"sector\":0,\"surface\":" + std::to_string(wall);
    const std::string vertexTarget = ",\"sector\":0,\"vertex\":" + std::to_string(vertex);
    const std::string operations = "{\"op\":\"adjoinSurfaces\",\"sector\":1,\"surface\":"
        + std::to_string(joinFrom) + ",\"otherSector\":2,\"otherSurface\":" + std::to_string(joinTo) + "},"
        + R"({"op":"registerMaterial","name":"review-wall.mat"},{"op":"registerColormap","name":"review-room.cmp"},)"
        + "{\"op\":\"setSurfaceMaterial\"" + target + ",\"materialIndex\":1},"
        + R"({"op":"setSectorColormap","sector":0,"colormapIndex":1},)"
        + "{\"op\":\"setSurfaceRenderModes\"" + target + ",\"geometryMode\":3,\"lightMode\":3,\"textureMode\":1},"
        + "{\"op\":\"setVertexLight\"" + vertexTarget + ",\"channel\":\"mono\",\"value\":0.125},"
        + "{\"op\":\"setVertexLight\"" + vertexTarget + ",\"channel\":\"red\",\"value\":0.75},"
        + "{\"op\":\"setVertexLight\"" + vertexTarget + ",\"channel\":\"green\",\"value\":0.5},"
        + "{\"op\":\"setVertexLight\"" + vertexTarget + ",\"channel\":\"blue\",\"value\":0.25},"
        + "{\"op\":\"setSurfaceUv\"" + target + ",\"uv\":[[-16,0],[64,0],[64,96],[-16,96]]}";
    apply(root, threeRooms, finished, operations);
    const auto result = sed::assets::loadFromJKL(finished);
    check(result.sectors.size() == 3, "three connected rooms reopen");
    int portals = 0;
    for ( std::size_t s = 0; s < result.sectors.size(); ++s )
    {
        const auto& sector = result.sectors[s];
        check(sed::level::sectorIsConvex(sector), "each reopened room is convex");
        for ( std::size_t f = 0; f < sector.surfaces.size(); ++f )
        {
            const auto& surface = sector.surfaces[f];
            if ( surface.adjoin )
            {
                ++portals;
                const auto& peer = result.sectors[surface.adjoin->sector].surfaces[surface.adjoin->surface];
                check(peer.adjoin == sed::SurfaceRef{ static_cast<int>(s), static_cast<int>(f) },
                    "every portal is reciprocal");
                check(surface.geo == 0, "joined surface is not drawn");
            }
        }
    }
    check(portals == 4, "three-room route has exactly two reciprocal connections");
    check(result.materials.size() == 2 && result.materials[0] == original.materials[0]
            && result.materials[1] == "review-wall.mat", "registration preserves ordered material identity");
    check(result.colormaps.size() == 2 && result.colormaps[0] == original.colormaps[0]
            && result.sectors[0].colormapIndex == 1, "colormap identity survives reopen");
    const auto& wallResult = result.sectors[0].surfaces[wall];
    check(wallResult.material == "review-wall.mat" && wallResult.nMat == 1, "material assignment survives reopen");
    check(wallResult.geo == 3 && wallResult.light == 3 && wallResult.tex == 1, "render modes survive reopen");
    check(wallResult.texVertices[0].u == -16 && wallResult.texVertices[2].v == 96, "UVs retain signed texel coordinates");
    int affectedCorners = 0;
    for ( std::size_t f = 0; f < result.sectors[0].surfaces.size(); ++f )
    {
        const auto& surface = result.sectors[0].surfaces[f];
        for ( std::size_t c = 0; c < surface.vertices.size(); ++c )
        {
            const auto color = surface.texVertices[c].color;
            if ( surface.vertices[c] == vertex )
            {
                ++affectedCorners;
                check(color == sed::ColorF{ 0.75f, 0.5f, 0.25f, 0.125f },
                    "shared vertex corners preserve independent mono/RGB after UV edit");
            }
            else
            {
                check(color == three.sectors[0].surfaces[f].texVertices[c].color,
                    "unselected vertex light is unchanged");
            }
        }
    }
    check(affectedCorners == 3, "cube vertex edits every incident corner");
    expectRefusal(root, finished, "{\"op\":\"extrudeSurface\",\"sector\":1,\"surface\":"
        + std::to_string(joinFrom) + ",\"distance\":2}", "basicGeometryUnsupported");
}

void remainingBoundaries(const fs::path& root, const fs::path& starter)
{
    auto level = sed::assets::loadFromJKL(starter);
    auto& cog = level.newCog();
    cog.name = "review_binding.cog";
    sed::CogValue parameter{};
    parameter.name = "param0";
    parameter.type = sed::ValueType::str;
    parameter.stringValue = "4";
    cog.values.push_back(parameter);
    const auto source = root / "raw-cog-source.jkl";
    writeText(source, sed::assets::buildJklExport(level).text);
    const auto before = sed::assets::loadFromJKL(source);
    check(before.hasPendingJklCogValues(), "COG fixture actually has an unresolved imported binding");
    const auto output = root / "raw-cog-box.jkl";
    apply(root, source, output, R"({"op":"addBox","center":[4,0,0],"halfSize":1})");
    const auto result = sed::assets::loadFromJKL(output);
    check(result.sectors.size() == 2, "legacy scalar halfSize appends a cube");
    check(result.cogs.size() == 1 && result.cogs[0].name == before.cogs[0].name
            && result.cogs[0].values[0].asString() == "4", "geometry append preserves raw COG arguments");
    check(result.importedJklSurfaceRefs[4] == before.importedJklSurfaceRefs[4],
        "retained COG surface slot still addresses the same existing face");
    const auto& oldFace = before.sectors[0].surfaces[4];
    const auto& keptFace = result.sectors[0].surfaces[4];
    check(oldFace.vertices == keptFace.vertices, "existing face corner identity is unchanged after append");
    expectRefusal(root, output, "{\"op\":\"adjoinSurfaces\",\"sector\":0,\"surface\":"
        + std::to_string(face(result.sectors[0], -1.0)) + ",\"otherSector\":1,\"otherSurface\":"
        + std::to_string(face(result.sectors[1], 1.0)) + "}", "basicGeometryUnsupported");

    auto malformed = sed::assets::loadFromJKL(starter);
    malformed.sectors[0].surfaces.pop_back();
    const auto openRoom = root / "open-room.jkl";
    writeText(openRoom, sed::assets::buildJklExport(malformed).text);
    expectRefusal(root, openRoom,
        R"({"op":"extrudeSurface","sector":0,"surface":0,"distance":1})", "basicGeometryUnsupported");

    auto normalized = sed::assets::loadFromJKL(starter);
    normalized.uvCoordinateSpace = sed::UvCoordinateSpace::Normalized;
    const auto native = root / "normalized-uv.sed";
    const auto bytes = sed::assets::saveToSedBytes(normalized);
    std::ofstream stream(native, std::ios::binary);
    stream.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    stream.close();
    expectRefusal(root, native,
        R"({"op":"setSurfaceUv","sector":0,"surface":0,"uv":[[0,0],[64,0],[64,64],[0,64]]})",
        "basicUvCoordinateSpaceUnsupported");
}

void futureGeometryReferences(const fs::path& root, const fs::path& starter)
{
    struct Scenario
    {
        const char* name;
        sed::CogType cogType;
        sed::ValueType valueType;
        std::int32_t value;
        const char* spelling;
        bool textContainer;
        bool refuse;
    };
    const Scenario scenarios[] = {
        { "raw-future-surface", sed::CogType::unk, sed::ValueType::str, 6, "6", true, true },
        { "raw-future-sector", sed::CogType::unk, sed::ValueType::str, 1, "1", true, true },
        { "typed-future-surface", sed::CogType::surface, sed::ValueType::ptr, 6, "6", false, true },
        { "typed-future-sector", sed::CogType::sec, sed::ValueType::ptr, 1, "1", false, true },
        { "typed-scalar-six", sed::CogType::int_, sed::ValueType::integer, 6, "6", false, false },
        { "typed-existing-surface-one", sed::CogType::surface, sed::ValueType::ptr, 1, "1", false, false },
        { "typed-still-invalid-sector-six", sed::CogType::sec, sed::ValueType::ptr, 6, "6", false, false },
        { "typed-negative-surface", sed::CogType::surface, sed::ValueType::ptr, -1, "-1", false, false },
        { "raw-negative-sentinel", sed::CogType::unk, sed::ValueType::str, -1, "-1", true, false },
        { "typed-future-surface-pair", sed::CogType::surface, sed::ValueType::ptr, -1, "1 0", false, true },
        { "typed-stable-surface-pair", sed::CogType::surface, sed::ValueType::ptr, 6, "0 1", false, false }
    };
    for ( const auto& scenario : scenarios )
    {
        auto level = sed::assets::loadFromJKL(starter);
        auto& cog = level.newCog();
        cog.name = "review_future.cog";
        sed::CogValue value{};
        value.name = scenario.textContainer ? "param0" : "target";
        value.type = scenario.valueType;
        value.cogType = scenario.cogType;
        value.intValue = scenario.value;
        value.stringValue = scenario.spelling;
        cog.values.push_back(value);
        const std::string extension = scenario.textContainer ? ".jkl" : ".sed";
        const auto source = root / (std::string(scenario.name) + extension);
        if ( scenario.textContainer )
        {
            writeText(source, sed::assets::buildJklExport(level).text);
        }
        else
        {
            const auto bytes = sed::assets::saveToSedBytes(level);
            std::ofstream stream(source, std::ios::binary);
            stream.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        }
        const std::string box = R"({"op":"addBox","center":[4,0,0],"halfSize":1})";
        if ( scenario.refuse )
        {
            expectRefusal(root, source, box, "basicGeometryReferenceCapture");
            if ( std::string(scenario.name) == "raw-future-surface" )
            {
                expectRefusal(root, source, "{\"op\":\"extrudeSurface\",\"sector\":0,\"surface\":"
                    + std::to_string(face(level.sectors[0], -1.0)) + ",\"distance\":2}",
                    "basicGeometryReferenceCapture");
                expectRefusal(root, source,
                    R"({"op":"buildSectorArray","sectors":[0],"layout":{"kind":"linear","origin":[10,0,0],"step":[3,0,0],"count":1}})",
                    "basicGeometryReferenceCapture");
            }
        }
        else
        {
            // Typed references use their own index space; known scalars and
            // negative sentinels do not acquire geometry-reference semantics.
            const auto output = root / (std::string(scenario.name) + "-box" + extension);
            apply(root, source, output, box);
            sed::Level result;
            if ( scenario.textContainer )
            {
                result = sed::assets::loadFromJKL(output);
            }
            else
            {
                const auto encoded = sed_agent::readFileBytes(output);
                std::vector<std::byte> buffer(encoded.size());
                std::transform(encoded.begin(), encoded.end(), buffer.begin(),
                    [](const char c) { return static_cast<std::byte>(c); });
                result = sed::assets::loadSedFileBytes(buffer).level;
            }
            const auto& retained = result.cogs[0].values[0];
            check(retained.cogType == scenario.cogType && retained.type == scenario.valueType
                    && retained.asString() == value.asString(),
                std::string(scenario.name) + " retains its original declaration and value");
            if ( !scenario.textContainer )
            {
                check(retained.stringValue == value.stringValue,
                    std::string(scenario.name) + " retains preferred native reference text");
            }
        }
    }
}

void opaqueGeometryRecipes(const fs::path& root, const fs::path& starter)
{
    const auto clean = sed::assets::loadFromJKL(starter);
    check(clean.cogs.empty(), "opaque recipe fixture has no COGs to trigger the independent COG guard");
    const auto source = root / "opaque-recipe-source.jkl";
    writeText(source, sed_agent::readFileBytes(starter)
        + "\nSection: FUTURE_GEOMETRY\nsector_target 1\nsurface_target 6\nend\n");
    const std::int32_t selected[] = { 0 };
    const auto prefab = sed::level::makePrefab(clean, selected, 0);
    if ( !prefab )
    {
        throw std::runtime_error("cannot create the synthetic recipe prefab");
    }
    const auto prefabText = sed::level::savePrefabText(*prefab);
    if ( !prefabText )
    {
        throw std::runtime_error("cannot encode the synthetic recipe prefab");
    }
    const auto prefabPath = root / "opaque-recipe-prefab.txt";
    writeText(prefabPath, *prefabText);
    const std::string operations[] = {
        R"({"op":"buildSweptCorridor","center":[10,0,0],"innerRadius":1,"outerRadius":2,"startAngleDegrees":0,"sweepDegrees":90,"segments":3,"risePerSegment":0,"headroom":1})",
        R"({"op":"buildDome","center":[10,0,0],"radius":1,"headroom":1,"segments":4,"rings":2})",
        R"({"op":"buildSectorArray","sectors":[0],"layout":{"kind":"linear","origin":[10,0,0],"step":[3,0,0],"count":1}})",
        R"({"op":"buildSpiralStairs","center":[10,0,0],"innerRadius":1,"outerRadius":2,"startAngleDegrees":0,"stepAngleDegrees":30,"rise":0.25,"headroom":1,"steps":3})",
        R"({"op":"buildHeightmapTerrain","origin":[10,0,0],"cellSize":1,"headroom":2,"columns":1,"rows":1,"heights":[0]})",
        "{\"op\":\"insertPrefab\",\"prefabFile\":"
            + sed_agent::toJsonString(sed_agent::Json::makeString(prefabPath.string())) + ",\"target\":[10,0,0]}"
    };
    int recipe = 0;
    for ( const auto& operation : operations )
    {
        // The same valid recipe succeeds without opaque dependencies, so the
        // refusal proves source admission rather than malformed parameters.
        const auto output = root / ("clean-recipe-" + std::to_string(recipe++) + ".jkl");
        apply(root, starter, output, operation);
        expectRefusal(root, source, operation, "basicGeometryUnknownState");
    }
}

void translateSectors(const fs::path& root, const fs::path& starter)
{
    const auto twoRooms = root / "translate-two-rooms.jkl";
    apply(root, starter, twoRooms, R"({"op":"addBox","center":[4,0,0],"halfSize":[1,1,1]})");
    const auto before = sed::assets::loadFromJKL(twoRooms);
    check(before.sectors.size() == 2, "translate fixture has two rooms");
    const auto moved = root / "translate-moved.jkl";
    apply(root, twoRooms, moved, R"({"op":"translateSectors","sectors":[1],"delta":[10,20,30]})");
    const auto after = sed::assets::loadFromJKL(moved);
    check(after.sectors.size() == 2, "translation keeps the sector count");
    bool still = after.sectors[0].vertices.size() == before.sectors[0].vertices.size();
    for ( std::size_t i = 0; still && i < before.sectors[0].vertices.size(); ++i )
    {
        const auto& a = after.sectors[0].vertices[i];
        const auto& b = before.sectors[0].vertices[i];
        still = a.x == b.x && a.y == b.y && a.z == b.z;
    }
    check(still, "unlisted sector vertices are unchanged by translation");
    bool shifted = after.sectors[1].vertices.size() == before.sectors[1].vertices.size();
    for ( std::size_t i = 0; shifted && i < before.sectors[1].vertices.size(); ++i )
    {
        const auto& a = after.sectors[1].vertices[i];
        const auto& b = before.sectors[1].vertices[i];
        shifted = a.x == b.x + 10.0 && a.y == b.y + 20.0 && a.z == b.z + 30.0;
    }
    check(shifted, "listed sector vertices move by exactly delta");
    const auto movedOnce = root / "translate-once.jkl";
    apply(root, twoRooms, movedOnce, R"({"op":"translateSectors","sectors":[1,1],"delta":[1,0,0]})");
    const auto once = sed::assets::loadFromJKL(movedOnce);
    check(once.sectors[1].vertices.front().x == before.sectors[1].vertices.front().x + 1.0,
        "duplicate sector entries move once");
    expectRefusal(root, twoRooms, R"({"op":"translateSectors","sectors":[],"delta":[1,0,0]})",
        "basicOperationInvalid");
    expectRefusal(root, twoRooms, R"({"op":"translateSectors","sectors":[7],"delta":[1,0,0]})",
        "basicOperationInvalid");
    expectRefusal(root, twoRooms, R"({"op":"translateSectors","sectors":[1],"delta":[1,0]})",
        "basicOperationInvalid");
    expectRefusal(root, twoRooms, R"({"op":"translateSectors","sectors":[1],"delta":[1,0,0],"ignored":true})",
        "basicOperationInvalid");
}

void scaleAndRotateSectors(const fs::path& root, const fs::path& starter)
{
    const auto twoRooms = root / "transform-two-rooms.jkl";
    apply(root, starter, twoRooms, R"({"op":"addBox","center":[4,0,0],"halfSize":[1,1,1]})");
    const auto hasVertex = [](const sed::Sector& sector, const double x, const double y, const double z) {
        for ( const auto& v : sector.vertices )
        {
            if ( v.x == x && v.y == y && v.z == z )
            {
                return true;
            }
        }
        return false;
    };
    const auto scaled = root / "scale-moved.jkl";
    apply(root, twoRooms, scaled,
        R"({"op":"scaleSectors","sectors":[1],"pivot":[3,-1,-1],"factors":[2,3,4]})");
    const auto scaledLevel = sed::assets::loadFromJKL(scaled);
    check(hasVertex(scaledLevel.sectors[1], 3.0, -1.0, -1.0),
        "scale keeps the pivot corner in place");
    check(hasVertex(scaledLevel.sectors[1], 7.0, 5.0, 7.0),
        "per-axis factors land the far corner exactly");
    check(hasVertex(scaledLevel.sectors[0], -1.0, -1.0, -1.0)
            && hasVertex(scaledLevel.sectors[0], 1.0, 1.0, 1.0),
        "scale leaves the unlisted sector in place");
    const auto uniform = root / "scale-uniform.jkl";
    apply(root, twoRooms, uniform,
        R"({"op":"scaleSectors","sectors":[1],"pivot":[0,0,0],"factor":2,"scaleTextures":false})");
    const auto uniformLevel = sed::assets::loadFromJKL(uniform);
    check(hasVertex(uniformLevel.sectors[1], 6.0, -2.0, -2.0)
            && hasVertex(uniformLevel.sectors[1], 10.0, 2.0, 2.0),
        "uniform factor scales about the pivot exactly");
    const auto rotated = root / "rotate-moved.jkl";
    apply(root, twoRooms, rotated,
        R"({"op":"rotateSectors","sectors":[1],"pivot":[0,0,0],"axis":[0,0,1],"angleDegrees":90})");
    const auto rotatedLevel = sed::assets::loadFromJKL(rotated);
    // Core rotation convention: +90 degrees about +Z maps +X towards -Y.
    check(hasVertex(rotatedLevel.sectors[1], 1.0, -5.0, 1.0)
            && hasVertex(rotatedLevel.sectors[1], -1.0, -3.0, -1.0),
        "rotation follows the core angle convention exactly");
    check(hasVertex(rotatedLevel.sectors[0], -1.0, -1.0, -1.0),
        "rotation leaves the unlisted sector in place");
    expectRefusal(root, twoRooms, R"({"op":"scaleSectors","sectors":[1],"pivot":[0,0,0],"factor":0})",
        "basicOperationInvalid");
    expectRefusal(root, twoRooms, R"({"op":"scaleSectors","sectors":[1],"pivot":[0,0,0],"factor":-2})",
        "basicOperationInvalid");
    expectRefusal(root, twoRooms,
        R"({"op":"scaleSectors","sectors":[1],"pivot":[0,0,0],"factor":2,"factors":[1,1,1]})",
        "basicOperationInvalid");
    expectRefusal(root, twoRooms, R"({"op":"scaleSectors","sectors":[1],"pivot":[0,0,0]})",
        "basicOperationInvalid");
    expectRefusal(root, twoRooms, R"({"op":"scaleSectors","sectors":[1],"pivot":[0,0,0],"factors":[1,0,1]})",
        "basicOperationInvalid");
    expectRefusal(root, twoRooms,
        R"({"op":"rotateSectors","sectors":[1],"pivot":[0,0,0],"axis":[0,0,0],"angleDegrees":45})",
        "basicOperationInvalid");
    expectRefusal(root, twoRooms,
        R"({"op":"rotateSectors","sectors":[1],"pivot":[0,0,0],"axis":[0,0,1],"angleDegrees":40000})",
        "basicOperationInvalid");
}

void adjoinedMatesFollowTransforms(const fs::path& root, const fs::path& starter)
{
    // Extrude an adjoined second room off the starter's -X face, then move
    // only the new sector: the starter's adjoined mate face must follow
    // (core transform semantics), its far wall must not.
    const auto original = sed::assets::loadFromJKL(starter);
    const int sourceFace = face(original.sectors[0], -1.0);
    const auto joined = root / "adjoined-rooms.jkl";
    apply(root, starter, joined, "{\"op\":\"extrudeSurface\",\"sector\":0,\"surface\":"
        + std::to_string(sourceFace) + ",\"distance\":2}");
    const auto moved = root / "adjoined-moved.jkl";
    apply(root, joined, moved, R"({"op":"translateSectors","sectors":[1],"delta":[0,0,10]})");
    const auto after = sed::assets::loadFromJKL(moved);
    const auto hasVertex = [](const sed::Sector& sector, const double x, const double y, const double z) {
        for ( const auto& v : sector.vertices )
        {
            if ( v.x == x && v.y == y && v.z == z )
            {
                return true;
            }
        }
        return false;
    };
    // The extruded room spans x in [1, 3]; its mate face is the starter
    // wall at x = 1 (inward normal -X, as face() selects it).
    check(hasVertex(after.sectors[0], 1.0, -1.0, 9.0),
        "adjoined mate face corners follow the moved sector");
    check(!hasVertex(after.sectors[0], 1.0, -1.0, -1.0),
        "no stale mate corner remains at the old portal plane");
    check(hasVertex(after.sectors[0], -1.0, -1.0, -1.0),
        "unconnected starter corners stay in place");
    check(hasVertex(after.sectors[1], 3.0, -1.0, 9.0),
        "moved sector far corner translated exactly");
}

std::string exactNumber(double value);

double reportNumber(const sed_agent::Json& receipt, const char* name)
{
    const auto* reports = receipt.find("seamConformReports");
    if ( !reports || reports->type != sed_agent::Json::Type::Array || reports->array.size() != 1 )
    {
        return -1.0;
    }
    const auto* value = reports->array[0].find(name);
    return value && value->type == sed_agent::Json::Type::Number ? value->number : -1.0;
}

std::size_t seamIssues(const fs::path& level)
{
    const auto receipt = sed_agent::runCommand("validate", { level.string() });
    std::size_t count = 0;
    if ( const auto* issues = receipt.find("issues") )
    {
        for ( const auto& issue : issues->array )
        {
            const auto* code = issue.find("code");
            if ( code && code->str == "sealed-seam" )
            {
                ++count;
            }
        }
    }
    return count;
}

int faceWhere(const sed::Sector& sector, const double sed::Vertex::* axis, const double value)
{
    for ( std::size_t i = 0; i < sector.surfaces.size(); ++i )
    {
        bool all = true;
        for ( const auto index : sector.surfaces[i].vertices )
        {
            all = all && sector.vertices[static_cast<std::size_t>(index)].*axis == value;
        }
        if ( all )
        {
            return static_cast<int>(i);
        }
    }
    throw std::runtime_error("synthetic room has no requested axis face");
}

// conformSeams exists so that the T-junctions validate reports do not need an
// outer validate/cleave loop: a small room built against half of the
// starter's wall leaves the starter's floor, ceiling and wall each missing a
// corner the small room has.
void conformSeams(const fs::path& root, const fs::path& starter)
{
    const auto original = sed::assets::loadFromJKL(starter);
    double low = original.sectors[0].vertices[0].x;
    double high = low;
    for ( const auto& vertex : original.sectors[0].vertices )
    {
        low = std::min({ low, vertex.x, vertex.y, vertex.z });
        high = std::max({ high, vertex.x, vertex.y, vertex.z });
    }
    const double middle = (low + high) / 2.0;
    const auto number = [](const double value) { return exactNumber(value); };
    const std::string annex = "{\"op\":\"addBox\",\"min\":[" + number(high) + "," + number(low) + "," + number(low)
        + "],\"max\":[" + number(high + 1.0) + "," + number(middle) + "," + number(high) + "]}";
    const auto tee = root / "seam-tee.jkl";
    apply(root, starter, tee, annex);
    check(seamIssues(tee) == 3, "the annex leaves floor, ceiling and wall sealed seams for validate to report");

    const std::string conform = R"({"op":"conformSeams"})";
    const auto planned = sed_agent::runCommand("plan", { tee.string(), request(root, conform).string() });
    check(reportNumber(planned, "operation") == 0 && reportNumber(planned, "issuesBefore") == 3
        && reportNumber(planned, "issuesRemaining") == 0 && reportNumber(planned, "insertions") == 2
        && reportNumber(planned, "exactInsertions") == 2 && reportNumber(planned, "approximateInsertions") == 0
        && reportNumber(planned, "maxDeviation") == 0 && reportNumber(planned, "changedSectorCount") == 1
        && reportNumber(planned, "uncheckedSectors") == 0,
        "the plan receipt reports what conformSeams found, inserted and checked");
    const auto conformed = root / "seam-conformed.jkl";
    apply(root, tee, conformed, conform);
    check(seamIssues(conformed) == 0, "validate finds no sealed seam after conformSeams");
    const auto before = sed::assets::loadFromJKL(tee);
    const auto after = sed::assets::loadFromJKL(conformed);
    check(after.sectors.size() == before.sectors.size()
        && after.sectors[0].surfaces.size() == before.sectors[0].surfaces.size()
        && after.sectors[1].surfaces.size() == before.sectors[1].surfaces.size(),
        "conformSeams adds no sector and splits no surface");
    const int floor = faceWhere(after.sectors[0], &sed::Vertex::z, low);
    const int wall = faceWhere(after.sectors[0], &sed::Vertex::x, high);
    check(after.sectors[0].surfaces[floor].vertices.size() == 5
        && after.sectors[0].surfaces[wall].vertices.size() == 6
        && after.sectors[0].surfaces[floor].texVertices.size() == 5,
        "the starter's floor and wall hold the annex's corners, each with a texture corner");
    check(after.sectors[1].vertices.size() == before.sectors[1].vertices.size(),
        "the room that already had the corner is not edited");

    // A conformed room is still a room the agent can build on.
    const auto extended = root / "seam-extended.jkl";
    apply(root, conformed, extended, "{\"op\":\"extrudeSurface\",\"sector\":0,\"surface\":"
        + std::to_string(face(after.sectors[0], 1.0)) + ",\"distance\":2}");
    check(sed::assets::loadFromJKL(extended).sectors.size() == 3, "a conformed room still extrudes");

    // Running it again is a no-op with an honest receipt, not a second edit.
    const auto again = sed_agent::runCommand("plan", { conformed.string(), request(root, conform).string() });
    check(reportNumber(again, "issuesBefore") == 0 && reportNumber(again, "insertions") == 0,
        "conformSeams on a conformed level inserts nothing");

    // Refusals leave nothing behind and say which limit or rule stopped them.
    expectRefusal(root, tee, R"({"op":"conformSeams","maxInsertions":1})", "seamConformBudgetExceeded");
    expectRefusal(root, tee, R"({"op":"conformSeams","seamLimits":{"maxSurfacePairs":0}})",
        "seamConformInspectionIncomplete");
    expectRefusal(root, tee, R"({"op":"conformSeams","maxInsertions":0})", "basicOperationInvalid");
    expectRefusal(root, tee, R"({"op":"conformSeams","maxInsertions":1.5})", "basicOperationInvalid");
    expectRefusal(root, tee, R"({"op":"conformSeams","allowApproximate":1})", "basicOperationInvalid");
    expectRefusal(root, tee, R"({"op":"conformSeams","sector":0})", "basicOperationInvalid");
    expectRefusal(root, tee, R"({"op":"conformSeams","seamLimits":{"maxCorners":1}})", "");

    // Rotated rooms carry no certificate that the corner lies on the edge:
    // refused whole by default, conformed and labelled on request.
    const auto turned = root / "seam-turned.jkl";
    apply(root, tee,
        turned, R"({"op":"rotateSectors","sectors":[0,1],"pivot":[0,0,0],"axis":[0,0,1],"angleDegrees":30})");
    check(seamIssues(turned) == 3, "rotating both rooms keeps their sealed seams");
    expectRefusal(root, turned, conform, "seamConformUnresolved");
    const std::string relaxed = R"({"op":"conformSeams","allowApproximate":true})";
    const auto turnedPlan = sed_agent::runCommand("plan", { turned.string(), request(root, relaxed).string() });
    check(reportNumber(turnedPlan, "insertions") == 2 && reportNumber(turnedPlan, "approximateInsertions") == 2
        && reportNumber(turnedPlan, "issuesRemaining") == 0 && reportNumber(turnedPlan, "maxDeviation") >= 0
        && reportNumber(turnedPlan, "maxDeviation") < 0.002,
        "allowApproximate conforms rotated rooms and reports the deviation");
    const auto turnedOut = root / "seam-turned-conformed.jkl";
    apply(root, turned, turnedOut, relaxed);
    check(seamIssues(turnedOut) == 0, "validate finds no sealed seam after an approximate conform");

    // A cleave renumbers surfaces and is refused once COGs are placed.
    // conformSeams renumbers nothing, so the typed reference keeps its face.
    auto scripted = sed::assets::loadFromJKL(tee);
    auto& cog = scripted.newCog();
    cog.name = "review_seam.cog";
    sed::CogValue target{};
    target.name = "target";
    target.type = sed::ValueType::ptr;
    target.cogType = sed::CogType::surface;
    target.intValue = wall;
    target.stringValue = std::to_string(wall);
    cog.values.push_back(target);
    const auto scriptedSource = root / "seam-scripted.sed";
    {
        const auto bytes = sed::assets::saveToSedBytes(scripted);
        std::ofstream stream(scriptedSource, std::ios::binary);
        stream.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    }
    expectRefusal(root, scriptedSource, "{\"op\":\"cleaveSurface\",\"sector\":0,\"surface\":"
        + std::to_string(wall) + ",\"normal\":[0,1,0],\"point\":[" + number(high) + "," + number(middle) + ","
        + number(middle) + "]}", "basicCleaveCogBindings");
    const auto scriptedOut = root / "seam-scripted-conformed.sed";
    apply(root, scriptedSource, scriptedOut, conform);
    const auto encoded = sed_agent::readFileBytes(scriptedOut);
    std::vector<std::byte> buffer(encoded.size());
    std::transform(encoded.begin(), encoded.end(), buffer.begin(),
        [](const char c) { return static_cast<std::byte>(c); });
    const auto scriptedResult = sed::assets::loadSedFileBytes(buffer).level;
    check(scriptedResult.cogs.size() == 1 && scriptedResult.cogs[0].values.size() == 1
        && scriptedResult.cogs[0].values[0].intValue == wall
        && scriptedResult.sectors[0].surfaces[static_cast<std::size_t>(wall)].vertices.size() == 6,
        "a placed COG keeps its surface while that surface receives the corners");
}

// Shortest text that reads back as the same double, so a box built from it
// shares a wall plane exactly.
std::string exactNumber(const double value)
{
    char text[32]{};
    const auto end = std::to_chars(text, text + sizeof text, value).ptr;
    return std::string(text, end);
}

std::string boxOperation(const double x0, const double y0, const double z0,
    const double x1, const double y1, const double z1)
{
    return "{\"op\":\"addBox\",\"min\":[" + exactNumber(x0) + "," + exactNumber(y0) + "," + exactNumber(z0)
        + "],\"max\":[" + exactNumber(x1) + "," + exactNumber(y1) + "," + exactNumber(z1) + "]}";
}

std::string surfacePair(const char* op, const int sector, const int surface, const int otherSector,
    const int otherSurface)
{
    return std::string("{\"op\":\"") + op + "\",\"sector\":" + std::to_string(sector) + ",\"surface\":"
        + std::to_string(surface) + ",\"otherSector\":" + std::to_string(otherSector) + ",\"otherSurface\":"
        + std::to_string(otherSurface) + "}";
}

std::size_t adjoinedFaces(const sed::Sector& sector)
{
    return static_cast<std::size_t>(std::count_if(sector.surfaces.begin(), sector.surfaces.end(),
        [](const sed::Surface& surface) { return surface.adjoin.has_value(); }));
}

bool levelValid(const fs::path& level)
{
    const auto receipt = sed_agent::runCommand("validate", { level.string() });
    const auto* valid = receipt.find("valid");
    return valid && valid->type == sed_agent::Json::Type::Bool && valid->boolean;
}

// connectSurfaces is the editor's Connect for the agent: where two rooms'
// walls overlap, both are cut along each other's outline and the shared area
// becomes the portal. Before it, a doorway was four cleaves and an adjoin.
void connectSurfaces(const fs::path& root, const fs::path& starter)
{
    const auto original = sed::assets::loadFromJKL(starter);
    double low = original.sectors[0].vertices[0].x;
    double high = low;
    for ( const auto& vertex : original.sectors[0].vertices )
    {
        low = std::min({ low, vertex.x, vertex.y, vertex.z });
        high = std::max({ high, vertex.x, vertex.y, vertex.z });
    }
    const double middle = (low + high) / 2.0;

    // Two walls that already match are the adjoinSurfaces case; Connect must
    // produce the same level, not a second way to spell a portal.
    const auto twins = root / "connect-twins.jkl";
    apply(root, starter, twins, boxOperation(high, low, low, high + 2.0, high, high));
    const auto twinLevel = sed::assets::loadFromJKL(twins);
    const int twinWall = faceWhere(twinLevel.sectors[0], &sed::Vertex::x, high);
    const int twinOther = faceWhere(twinLevel.sectors[1], &sed::Vertex::x, high);
    const auto adjoinPlan = sed_agent::runCommand("plan", { twins.string(),
        request(root, surfacePair("adjoinSurfaces", 0, twinWall, 1, twinOther)).string() });
    const auto connectPlan = sed_agent::runCommand("plan", { twins.string(),
        request(root, surfacePair("connectSurfaces", 0, twinWall, 1, twinOther)).string() });
    const auto* adjoinHash = adjoinPlan.find("outputSha256");
    const auto* connectHash = connectPlan.find("outputSha256");
    check(adjoinHash && connectHash && adjoinHash->str == connectHash->str,
        "connecting two matching walls writes the level adjoinSurfaces writes");

    // A small room against half of a larger wall: the larger wall is cut at
    // the small room's edge and only the shared half becomes the portal.
    const auto tee = root / "connect-tee.jkl";
    apply(root, starter, tee, boxOperation(high, low, low, high + 1.0, middle, high));
    const auto teeLevel = sed::assets::loadFromJKL(tee);
    const int wall = faceWhere(teeLevel.sectors[0], &sed::Vertex::x, high);
    const int annexWall = faceWhere(teeLevel.sectors[1], &sed::Vertex::x, high);
    expectRefusal(root, tee, surfacePair("adjoinSurfaces", 0, wall, 1, annexWall), "basicGeometryUnsupported");
    const std::string connect = surfacePair("connectSurfaces", 0, wall, 1, annexWall);
    const auto teePlan = sed_agent::runCommand("plan", { tee.string(), request(root, connect).string() });
    const auto* reports = teePlan.find("connectSurfacesReports");
    const sed_agent::Json* portals = reports && reports->array.size() == 1
        ? reports->array[0].find("portals") : nullptr;
    check(portals && portals->array.size() == 1 && reports->array[0].find("addedSurfaces")->number == 1
        && reports->array[0].find("otherAddedSurfaces")->number == 0
        && reports->array[0].find("operation")->number == 0,
        "the receipt names the one portal and the face the larger wall gained");
    const auto joined = root / "connect-tee-joined.jkl";
    apply(root, tee, joined, connect);
    const auto joinedLevel = sed::assets::loadFromJKL(joined);
    check(joinedLevel.sectors.size() == 2
        && joinedLevel.sectors[0].surfaces.size() == teeLevel.sectors[0].surfaces.size() + 1
        && joinedLevel.sectors[1].surfaces.size() == teeLevel.sectors[1].surfaces.size(),
        "the larger wall is split once and the smaller wall is used whole");
    check(adjoinedFaces(joinedLevel.sectors[0]) == 1 && adjoinedFaces(joinedLevel.sectors[1]) == 1,
        "exactly the shared area is adjoined");
    if ( portals && portals->array.size() == 1 )
    {
        const auto portal = static_cast<std::size_t>(portals->array[0].find("surface")->number);
        const auto otherPortal = static_cast<std::size_t>(portals->array[0].find("otherSurface")->number);
        check(portal < joinedLevel.sectors[0].surfaces.size()
            && joinedLevel.sectors[0].surfaces[portal].adjoin == sed::SurfaceRef{ 1, static_cast<std::int32_t>(otherPortal) }
            && joinedLevel.sectors[1].surfaces[otherPortal].adjoin == sed::SurfaceRef{ 0, static_cast<std::int32_t>(portal) },
            "the reported portal faces are the adjoined pair in the written level");
    }
    check(seamIssues(joined) == 0 && levelValid(joined),
        "the cut gives the floor and ceiling the new corners, so the joined level validates");

    // A doorway: a frame between two rooms, connected to each in one patch.
    const auto rooms = root / "connect-door-rooms.jkl";
    apply(root, starter, rooms, boxOperation(high + 0.5, low, low, high + 2.5, high, high) + ","
        + boxOperation(high, middle - 0.25, low, high + 0.5, middle + 0.25, low + 1.0));
    const auto roomsLevel = sed::assets::loadFromJKL(rooms);
    check(roomsLevel.sectors.size() == 3, "two rooms and a door frame are built");
    const int nearWall = faceWhere(roomsLevel.sectors[0], &sed::Vertex::x, high);
    const int farWall = faceWhere(roomsLevel.sectors[1], &sed::Vertex::x, high + 0.5);
    const int frameNear = faceWhere(roomsLevel.sectors[2], &sed::Vertex::x, high);
    const int frameFar = faceWhere(roomsLevel.sectors[2], &sed::Vertex::x, high + 0.5);
    const auto door = root / "connect-door.jkl";
    apply(root, rooms, door, surfacePair("connectSurfaces", 0, nearWall, 2, frameNear) + ","
        + surfacePair("connectSurfaces", 2, frameFar, 1, farWall));
    const auto doorLevel = sed::assets::loadFromJKL(door);
    check(adjoinedFaces(doorLevel.sectors[2]) == 2 && adjoinedFaces(doorLevel.sectors[0]) == 1
        && adjoinedFaces(doorLevel.sectors[1]) == 1 && doorLevel.sectors[2].surfaces.size() == 6,
        "the frame is a portal on both sides and is not cut itself");
    check(doorLevel.sectors[0].surfaces.size() > roomsLevel.sectors[0].surfaces.size() + 1
        && doorLevel.sectors[1].surfaces.size() > roomsLevel.sectors[1].surfaces.size() + 1,
        "each room's wall is cut around the doorway");
    check(seamIssues(door) == 0 && levelValid(door), "the doorway level validates without a conform pass");

    // Refusals publish nothing and say why.
    const int farSide = faceWhere(teeLevel.sectors[1], &sed::Vertex::x, high + 1.0);
    expectRefusal(root, tee, surfacePair("connectSurfaces", 0, wall, 1, farSide), "basicConnectNoOverlap");
    expectRefusal(root, tee, surfacePair("connectSurfaces", 0, wall, 0, wall), "basicGeometryUnsupported");
    expectRefusal(root, joined, surfacePair("connectSurfaces", 0,
        static_cast<int>(portals && portals->array.size() == 1 ? portals->array[0].find("surface")->number : 0),
        1, annexWall), "basicGeometryUnsupported");
    expectRefusal(root, tee, R"({"op":"connectSurfaces","sector":0,"surface":0,"otherSector":1})",
        "basicOperationInvalid");
    expectRefusal(root, tee, R"({"op":"connectSurfaces","sector":0,"surface":0,"otherSector":1,"otherSurface":0,"distance":1})",
        "basicOperationInvalid");

    // Cutting a face renumbers surfaces, so like the cleaves it is refused
    // once a COG is placed.
    auto scripted = sed::assets::loadFromJKL(tee);
    auto& cog = scripted.newCog();
    cog.name = "review_connect.cog";
    sed::CogValue target{};
    target.name = "target";
    target.type = sed::ValueType::ptr;
    target.cogType = sed::CogType::surface;
    target.intValue = 0;
    target.stringValue = "0";
    cog.values.push_back(target);
    const auto scriptedSource = root / "connect-scripted.sed";
    {
        const auto bytes = sed::assets::saveToSedBytes(scripted);
        std::ofstream stream(scriptedSource, std::ios::binary);
        stream.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    }
    expectRefusal(root, scriptedSource, connect, "basicCleaveCogBindings");
}

// deleteSectors is the carving half of cleave-and-delete: a room cut out of a
// larger volume (the slab under a bridge, a pillar) is removed, and each face
// that was a portal into it becomes a wall with the given material.
void carveSurfaceRect(const fs::path& root, const fs::path& starter)
{
    // A lamp face cut into the west wall: band first, so the floor keeps its corners.
    const auto original = sed::assets::loadFromJKL(starter);
    const auto& room = original.sectors[0];
    double lo[3] = { 1e9, 1e9, 1e9 }, hi[3] = { -1e9, -1e9, -1e9 };
    for ( const auto& v : room.vertices )
    {
        const double c[3] = { v.x, v.y, v.z };
        for ( int k = 0; k < 3; ++k ) { lo[k] = std::min(lo[k], c[k]); hi[k] = std::max(hi[k], c[k]); }
    }
    const auto floorCorners = [](const sed::Sector& sector, const double z) {
        for ( const auto& s : sector.surfaces )
        {
            bool flat = !s.vertices.empty();
            for ( const auto vi : s.vertices ) flat = flat && std::abs(sector.vertices[static_cast<std::size_t>(vi)].z - z) < 1e-9;
            if ( flat ) return s.vertices.size();
        }
        return std::size_t{ 0 };
    };
    const double y0 = lo[1] + (hi[1] - lo[1]) * 0.25, y1 = lo[1] + (hi[1] - lo[1]) * 0.5;
    const double z0 = lo[2] + (hi[2] - lo[2]) * 0.4, z1 = lo[2] + (hi[2] - lo[2]) * 0.6;
    const auto num = [](const double v) { std::ostringstream s; s << std::setprecision(17) << v; return s.str(); };
    const std::string material = std::to_string(original.materials.size());
    const std::string carve = "{\"op\":\"carveSurfaceRect\",\"sector\":0,\"axis\":\"x\",\"at\":" + num(lo[0])
        + ",\"min\":[" + num(y0) + "," + num(z0) + "],\"max\":[" + num(y1) + "," + num(z1) + "],\"materialIndex\":" + material
        + ",\"uvSize\":[64,16],\"lightMode\":0}";
    const auto plan = sed_agent::runCommand("plan", { starter.string(),
        request(root, R"({"op":"registerMaterial","name":"lamp.mat"},)" + carve).string() });
    const auto* reports = plan.find("carveSurfaceRectReports");
    check(reports && reports->array.size() == 1 && reports->array[0].find("surfaces")
              && !reports->array[0].find("surfaces")->array.empty(),
        "carveSurfaceRect reports the pieces");
    const auto out = root / "carved.jkl";
    apply(root, starter, out, R"({"op":"registerMaterial","name":"lamp.mat"},)" + carve);
    check(levelValid(out), "the carved room validates");
    const auto carved = sed::assets::loadFromJKL(out);
    const auto& s0 = carved.sectors[0];
    bool inside = true, lit = true, uvSpan = true;
    double umin = 1e9, umax = -1e9, vmin = 1e9, vmax = -1e9;
    for ( const auto& piece : reports->array[0].find("surfaces")->array )
    {
        const auto& f = s0.surfaces[static_cast<std::size_t>(piece.number)];
        lit = lit && f.light == 0 && f.material == "lamp.mat";
        for ( std::size_t i = 0; i < f.vertices.size(); ++i )
        {
            const auto& v = s0.vertices[static_cast<std::size_t>(f.vertices[i])];
            inside = inside && std::abs(v.x - lo[0]) < 1e-6 && v.y > y0 - 1e-6 && v.y < y1 + 1e-6 && v.z > z0 - 1e-6 && v.z < z1 + 1e-6;
            umin = std::min(umin, static_cast<double>(f.texVertices[i].u)); umax = std::max(umax, static_cast<double>(f.texVertices[i].u));
            vmin = std::min(vmin, static_cast<double>(f.texVertices[i].v)); vmax = std::max(vmax, static_cast<double>(f.texVertices[i].v));
        }
    }
    uvSpan = std::abs(umin) < 1e-3 && std::abs(umax - 64) < 1e-3 && std::abs(vmin) < 1e-3 && std::abs(vmax - 16) < 1e-3;
    check(inside, "the pieces lie inside the rectangle on the wall plane");
    check(lit, "the pieces take the material and the light mode");
    check(uvSpan, "uvSize stretches the texture across the rectangle exactly");
    check(floorCorners(s0, lo[2]) == floorCorners(room, lo[2]),
        "the floor keeps its corners: the cuts across stay inside the lamp band");
    expectRefusal(root, starter, "{\"op\":\"carveSurfaceRect\",\"sector\":0,\"axis\":\"w\",\"at\":0,\"min\":[0,0],\"max\":[1,1]}",
        "basicOperationInvalid");
    expectRefusal(root, starter, "{\"op\":\"carveSurfaceRect\",\"sector\":0,\"axis\":\"x\",\"at\":" + num(lo[0] - 5)
        + ",\"min\":[" + num(y0) + "," + num(z0) + "],\"max\":[" + num(y1) + "," + num(z1) + "]}", "basicCarveEmpty");
    expectRefusal(root, starter, "{\"op\":\"carveSurfaceRect\",\"sector\":0,\"axis\":\"x\",\"at\":" + num(lo[0])
        + ",\"min\":[" + num(y1) + "," + num(z0) + "],\"max\":[" + num(y0) + "," + num(z1) + "]}", "basicOperationInvalid");
}

// mirrorFloor: the room copied upside down under a translucent, walk-on floor
// portal; the bake keeps the reflection lit like the room.
void mirrorFloor(const fs::path& root, const fs::path& starter)
{
    const auto original = sed::assets::loadFromJKL(starter);
    double lo[3] = { 1e9, 1e9, 1e9 }, hi[3] = { -1e9, -1e9, -1e9 };
    for ( const auto& v : original.sectors[0].vertices )
    {
        const double c[3] = { v.x, v.y, v.z };
        for ( int k = 0; k < 3; ++k ) { lo[k] = std::min(lo[k], c[k]); hi[k] = std::max(hi[k], c[k]); }
    }
    const int floor = faceWhere(original.sectors[0], &sed::Vertex::z, lo[2]);
    const int wall = faceWhere(original.sectors[0], &sed::Vertex::x, lo[0]);
    check(floor >= 0 && wall >= 0, "mirror floor: the starter room has a floor and a wall");
    if ( floor < 0 || wall < 0 ) return;
    const auto mirrorOp = [](const int sector, const int surface, const std::string& extra = "") {
        return "{\"op\":\"mirrorFloor\",\"sector\":" + std::to_string(sector) + ",\"surface\":" + std::to_string(surface)
            + extra + "}";
    };
    const auto plan = sed_agent::runCommand("plan", { starter.string(), request(root, mirrorOp(0, floor)).string() });
    const auto* reports = plan.find("mirrorFloorReports");
    const sed_agent::Json* report = reports && reports->array.size() == 1 ? &reports->array[0] : nullptr;
    check(report && report->find("mirrorSector")->number == 1 && report->find("mirrorSurface")->number == floor
            && report->find("reflectivity")->number == 0.5 && report->find("overlapsSectors")->array.empty(),
        "mirrorFloor reports the copy, the portal face and the default reflectivity");

    const auto mirrored = root / "mirrored.jkl";
    apply(root, starter, mirrored, mirrorOp(0, floor));
    check(levelValid(mirrored), "the mirrored level validates");
    const auto level = sed::assets::loadFromJKL(mirrored);
    check(level.sectors.size() == 2, "the copy is one new sector");
    if ( level.sectors.size() != 2 ) return;
    const auto& walkOn = level.sectors[0].surfaces[static_cast<std::size_t>(floor)];
    check(walkOn.adjoin == sed::SurfaceRef{ 1, floor } && walkOn.adjoinFlags == sed::SAF_Visible
            && (walkOn.faceFlags & 0x2) != 0 && (walkOn.surfaceFlags & 0x5) == 0x5 && walkOn.geo == 4,
        "the written floor is a visible, translucent portal that does not let anyone through");
    bool reflected = true;
    for ( std::size_t v = 0; v < level.sectors[0].vertices.size(); ++v )
    {
        reflected = reflected && std::abs(level.sectors[1].vertices[v].z - (2 * lo[2] - level.sectors[0].vertices[v].z)) < 1e-6;
    }
    check(reflected, "the copy is the room reflected across the floor plane");

    // The bake lights the room as if the floor were solid, then copies the
    // room's light into the reflection; the editor's light-blocking bit it
    // sets for the bake is not left in the level.
    const auto baked = root / "mirrored-baked.jkl";
    const std::string light = "{\"op\":\"addLight\",\"position\":[" + exactNumber((lo[0] + hi[0]) / 2) + ","
        + exactNumber((lo[1] + hi[1]) / 2) + "," + exactNumber(lo[2] + (hi[2] - lo[2]) * 0.8) + "],\"rgb\":[1,1,1],\"intensity\":1,\"range\":"
        + exactNumber((hi[0] - lo[0]) * 2) + "}";
    const auto bakePlan = sed_agent::runCommand("plan", { mirrored.string(),
        request(root, light + R"(,{"op":"bakeLighting","mirrorReflectivity":0.25})").string() });
    const auto* bakeReports = bakePlan.find("bakeLightingReports");
    check(bakeReports && bakeReports->array.size() == 1 && bakeReports->array[0].find("mirrorFloors")
            && bakeReports->array[0].find("mirrorFloors")->number == 1,
        "the bake reports the mirror it refreshed");
    apply(root, mirrored, baked, light + R"(,{"op":"bakeLighting","mirrorReflectivity":0.25})");
    const auto bakedLevel = sed::assets::loadFromJKL(baked);
    bool copied = bakedLevel.sectors.size() == 2;
    bool lit = false;
    for ( std::size_t s = 0; copied && s < bakedLevel.sectors[0].surfaces.size(); ++s )
    {
        const auto& a = bakedLevel.sectors[0].surfaces[s].texVertices;
        const auto& b = bakedLevel.sectors[1].surfaces[s].texVertices;
        copied = a.size() == b.size();
        for ( std::size_t k = 0; copied && k < a.size(); ++k )
        {
            lit = lit || a[k].color.r > 0.05f;
            copied = std::abs(b[k].color.r - a[a.size() - 1 - k].color.r * 0.25f) < 1e-4f;
        }
    }
    check(copied && lit, "the baked reflection carries the room's light at mirrorReflectivity, corner for corner");
    const auto& bakedFloor = bakedLevel.sectors[0].surfaces[static_cast<std::size_t>(floor)];
    check(bakedFloor.adjoinFlags == sed::SAF_Visible
            && bakedLevel.sectors[1].surfaces[static_cast<std::size_t>(floor)].adjoinFlags == sed::SAF_Visible,
        "the bake restores the portal's flags: no light-blocking bit reaches the level");
    // During the bake the floor stands solid: a light inside the reflection
    // (a mirrored lamp, say) does not light the room up through it.
    const auto underLit = root / "mirrored-under-lit.jkl";
    const std::string lightBelow = "{\"op\":\"addLight\",\"position\":[" + exactNumber((lo[0] + hi[0]) / 2) + ","
        + exactNumber((lo[1] + hi[1]) / 2) + "," + exactNumber(lo[2] - (hi[2] - lo[2]) * 0.2) + "],\"rgb\":[1,1,1],\"intensity\":1,\"range\":"
        + exactNumber((hi[0] - lo[0]) * 2) + "}";
    apply(root, mirrored, underLit, lightBelow + R"(,{"op":"bakeLighting"})");
    const auto underLevel = sed::assets::loadFromJKL(underLit);
    bool roomDark = !underLevel.sectors.empty();
    for ( const auto& surface : underLevel.sectors[0].surfaces )
    {
        for ( const auto& corner : surface.texVertices ) roomDark = roomDark && corner.color.r < 0.01f;
    }
    check(roomDark, "a light inside the reflection does not light the room through the floor during the bake");

    expectRefusal(root, starter, mirrorOp(0, wall), "mirrorFloorNotFloor");
    expectRefusal(root, mirrored, mirrorOp(0, floor), "mirrorFloorAdjoined");
    expectRefusal(root, starter, mirrorOp(0, floor, ",\"reflectivity\":2"), "basicOperationInvalid");
    expectRefusal(root, starter, mirrorOp(0, floor, ",\"allowOverlap\":1"), "basicOperationInvalid");
    // A room below the floor: refused unless asked for, and then reported.
    const auto below = root / "mirror-below.jkl";
    apply(root, starter, below, boxOperation(lo[0], lo[1], lo[2] - 0.5, hi[0], hi[1], lo[2] - 0.1));
    expectRefusal(root, below, mirrorOp(0, floor), "mirrorFloorOverlap");
    const auto overlapPlan = sed_agent::runCommand("plan", { below.string(),
        request(root, mirrorOp(0, floor, ",\"allowOverlap\":true")).string() });
    const auto* overlapReports = overlapPlan.find("mirrorFloorReports");
    check(overlapReports && overlapReports->array.size() == 1
            && overlapReports->array[0].find("overlapsSectors")->array.size() == 1
            && overlapReports->array[0].find("overlapsSectors")->array[0].number == 1,
        "allowOverlap builds the mirror and names the room it overlaps");
}

// The app's remaining Edit, Sector and Surface commands, as patch operations.
void parityOperations(const fs::path& root, const fs::path& starter)
{
    const auto original = sed::assets::loadFromJKL(starter);
    double lo[3] = { 1e9, 1e9, 1e9 }, hi[3] = { -1e9, -1e9, -1e9 };
    for ( const auto& v : original.sectors[0].vertices )
    {
        const double c[3] = { v.x, v.y, v.z };
        for ( int k = 0; k < 3; ++k ) { lo[k] = std::min(lo[k], c[k]); hi[k] = std::max(hi[k], c[k]); }
    }
    const auto mid = [&](const int k) { return exactNumber((lo[k] + hi[k]) / 2); };
    // Two rooms joined by a portal, two lights and two Things.
    const auto rooms = root / "parity-rooms.jkl";
    apply(root, starter, rooms, boxOperation(hi[0], lo[1], lo[2], hi[0] + 1.0, hi[1], hi[2]));
    const auto roomsLevel = sed::assets::loadFromJKL(rooms);
    const int east = faceWhere(roomsLevel.sectors[0], &sed::Vertex::x, hi[0]);
    const int west = faceWhere(roomsLevel.sectors[1], &sed::Vertex::x, hi[0]);
    const std::string light = "{\"op\":\"addLight\",\"position\":[" + mid(0) + "," + mid(1) + "," + mid(2)
        + "],\"rgb\":[1,1,1],\"intensity\":1,\"range\":2}";
    const auto thing = [&](const std::string& name) {
        return "{\"op\":\"addThing\",\"sector\":0,\"template\":\"parity_crate\",\"name\":\"" + name + "\",\"position\":["
            + mid(0) + "," + mid(1) + "," + exactNumber(lo[2] + 0.1) + "]}";
    };
    const auto base = root / "parity-base.jkl";
    apply(root, rooms, base, surfacePair("adjoinSurfaces", 0, east, 1, west) + "," + light + "," + light
        + R"(,{"op":"defineTemplate","name":"parity_crate","parent":"none","values":{"type":"cog","collide":1}},)" + thing("crate_a") + "," + thing("crate_b")
        + R"(,{"op":"registerMaterial","name":"wall.mat"})");
    const auto baseLevel = sed::assets::loadFromJKL(base);
    check(baseLevel.lights.size() == original.lights.size() + 2 && baseLevel.things.size() == original.things.size() + 2,
        "parity fixture: two rooms, two more lights and Things");
    const std::string wall = std::to_string(baseLevel.materials.size() - 1);

    const auto edited = root / "parity-edited.jkl";
    const std::string ops = R"({"op":"deleteLights","lights":[0]},{"op":"deleteThings","things":[)"
        + std::to_string(baseLevel.things.size() - 1) + R"(]},)"
        R"({"op":"setSectorProperties","sectors":[0],"extraLight":0.25,"tint":[0.2,0.4,0.6],"sound":"drip.wav","soundVolume":0.5},)"
        R"({"op":"setSurfaceProperties","surfaces":[[0,0]],"extraLight":0.3},)"
        R"({"op":"placeSectorLights","sectors":[0,1],"intensity":0.5},)"
        R"({"op":"removeRedundantVertices","sectors":[0,1]})";
    const auto plan = sed_agent::runCommand("plan", { base.string(), request(root, ops).string() });
    const auto* reports = plan.find("editReports");
    check(reports && reports->array.size() == 6 && reports->array[4].find("lights")
            && reports->array[4].find("lights")->array.size() == 2,
        "each parity operation reports in editReports; placeSectorLights names the two new lights");
    apply(root, base, edited, ops);
    check(levelValid(edited), "the edited level validates");
    const auto level = sed::assets::loadFromJKL(edited);
    check(level.lights.size() == baseLevel.lights.size() - 1 + 2, "deleteLights removes one; placeSectorLights adds one per room");
    check(level.things.size() == baseLevel.things.size() - 1, "deleteThings removes the Thing");
    const auto& sector = level.sectors[0];
    check(std::abs(sector.extraLight.r - 0.25f) < 1e-4f && std::abs(sector.tint.g - 0.4f) < 1e-4f && sector.sound == "drip.wav"
            && std::abs(sector.soundVolume - 0.5) < 1e-4,
        "setSectorProperties writes extra light, tint and sound that survive the JKL");
    check(std::abs(level.sectors[0].surfaces[0].extraLight.r - 0.3f) < 1e-4f, "setSurfaceProperties writes the face's extra light");

    // Unadjoining a portal with no drawn material needs a wall material.
    const auto hidden = root / "parity-hidden.jkl";
    apply(root, base, hidden, "{\"op\":\"setSurfaceRenderModes\",\"sector\":0,\"surface\":" + std::to_string(east)
        + ",\"geometryMode\":0,\"lightMode\":0,\"textureMode\":0},{\"op\":\"setSurfaceRenderModes\",\"sector\":1,\"surface\":"
        + std::to_string(west) + ",\"geometryMode\":0,\"lightMode\":0,\"textureMode\":0}");
    const std::string unadjoin = "{\"op\":\"unadjoinSurfaces\",\"surfaces\":[[0," + std::to_string(east) + "]]";
    expectRefusal(root, hidden, unadjoin + "}", "parityUnadjoinNeedsMaterial");
    const auto split = root / "parity-split.jkl";
    apply(root, hidden, split, unadjoin + ",\"materialIndex\":" + wall + "}");
    const auto splitLevel = sed::assets::loadFromJKL(split);
    const auto& a = splitLevel.sectors[0].surfaces[static_cast<std::size_t>(east)];
    const auto& b = splitLevel.sectors[1].surfaces[static_cast<std::size_t>(west)];
    check(!a.adjoin && !b.adjoin && a.material == "wall.mat" && b.material == "wall.mat" && a.geo == 4 && b.geo == 4,
        "unadjoinSurfaces seals both sides as drawn walls");
    check(levelValid(split), "the unadjoined level validates");
    expectRefusal(root, split, unadjoin + ",\"materialIndex\":" + wall + "}", "parityNotAdjoined");

    // Water: the second room underwater, its portal a water surface.
    const auto wet = root / "parity-wet.jkl";
    apply(root, base, wet, R"({"op":"makeUnderwater","sectors":[1],"tint":[0.1,0.3,0.5]})");
    const auto wetLevel = sed::assets::loadFromJKL(wet);
    check((wetLevel.sectors[1].flags & 0x2) != 0 && (wetLevel.sectors[0].flags & 0x2) == 0
            && std::abs(wetLevel.sectors[1].tint.b - 0.5f) < 1e-4f,
        "makeUnderwater floods the named room and tints it");
    const auto& waterFace = wetLevel.sectors[0].surfaces[static_cast<std::size_t>(east)];
    check(waterFace.adjoin && (waterFace.faceFlags & 0x2) != 0, "the portal into the water becomes a translucent water surface");

    expectRefusal(root, base, R"({"op":"deleteLights","lights":[0,0]})", "parityOperationInvalid");
    expectRefusal(root, base, R"({"op":"setSectorProperties","sectors":[0]})", "parityOperationInvalid");
    expectRefusal(root, base, R"({"op":"setSectorProperties","sectors":[0],"sound":"../x.wav"})", "parityOperationInvalid");
    expectRefusal(root, base, R"({"op":"placeSectorLights","sectors":[0],"intensity":0})", "parityOperationInvalid");

    // Second batch: transforms, merges and repairs.
    {
        // duplicateSector appends a copy of a room, moved by the offset.
        const auto copied = root / "parity-duplicate.jkl";
        apply(root, base, copied, R"({"op":"duplicateSector","sector":1,"offset":[0,0,20]})");
        const auto copyLevel = sed::assets::loadFromJKL(copied);
        const auto& source = baseLevel.sectors[1];
        const auto& copy = copyLevel.sectors.back();
        check(copyLevel.sectors.size() == baseLevel.sectors.size() + 1 && copy.vertices.size() == source.vertices.size()
                && std::abs(copy.vertices[0].z - (source.vertices[0].z + 20.0)) < 1e-6
                && std::abs(copy.vertices[0].x - source.vertices[0].x) < 1e-6,
            "duplicateSector appends the room moved by its offset");
        check(levelValid(copied), "the level with a duplicated room validates");
    }
    {
        // flipSurfaces reverses a face's winding; twice restores it.
        const auto once = root / "parity-flip1.jkl";
        apply(root, base, once, R"({"op":"flipSurfaces","surfaces":[[1,0]]})");
        const auto onceLevel = sed::assets::loadFromJKL(once);
        check(onceLevel.sectors[1].surfaces[0].normal.Dot(baseLevel.sectors[1].surfaces[0].normal) < -0.99,
            "flipSurfaces turns the face around");
        const auto twice = root / "parity-flip2.jkl";
        apply(root, once, twice, R"({"op":"flipSurfaces","surfaces":[[1,0]]})");
        check(sed::assets::loadFromJKL(twice).sectors[1].surfaces[0].vertices == baseLevel.sectors[1].surfaces[0].vertices,
            "flipping twice restores the corner order");
    }
    {
        // rotateLights and mirrorLights move lights about a pivot or over a plane.
        const auto& l0 = baseLevel.lights[0].position;
        const auto moved = root / "parity-lights.jkl";
        apply(root, base, moved, "{\"op\":\"rotateLights\",\"lights\":[0],\"pivot\":[" + exactNumber(l0.x - 0.5) + ","
            + exactNumber(l0.y) + "," + exactNumber(l0.z) + "],\"angleDegrees\":90},{\"op\":\"mirrorLights\",\"lights\":[1],"
            "\"normal\":[1,0,0],\"point\":[" + exactNumber(hi[0]) + ",0,0]}");
        const auto movedLevel = sed::assets::loadFromJKL(moved);
        const auto& r = movedLevel.lights[0].position;
        const auto& m = movedLevel.lights[1].position;
        // the core's convention, as for rotateSectors: +90 degrees about +Z turns +X towards -Y
        check(std::abs(r.x - (l0.x - 0.5)) < 1e-6 && std::abs(r.y - (l0.y - 0.5)) < 1e-6 && std::abs(r.z - l0.z) < 1e-6,
            "rotateLights turns a light 90 degrees about the pivot");
        check(std::abs(m.x - (2 * hi[0] - baseLevel.lights[1].position.x)) < 1e-6, "mirrorLights reflects a light over the plane");
    }
    {
        // rotateThings moves a Thing about a pivot and keeps it in its room.
        const int crate = static_cast<int>(baseLevel.things.size()) - 2;
        const auto& t = baseLevel.things[static_cast<std::size_t>(crate)];
        const auto turned = root / "parity-things.jkl";
        apply(root, base, turned, "{\"op\":\"rotateThings\",\"things\":[" + std::to_string(crate) + "],\"pivot\":["
            + exactNumber(t.x + 0.1) + "," + exactNumber(t.y) + "," + exactNumber(t.z) + "],\"angleDegrees\":180}");
        const auto turnedLevel = sed::assets::loadFromJKL(turned);
        const auto& after = turnedLevel.things[static_cast<std::size_t>(crate)];
        check(std::abs(after.x - (t.x + 0.2)) < 1e-6 && after.sector == t.sector, "rotateThings moves the crate about the pivot");
        check(levelValid(turned), "the level with a rotated Thing validates");
        // A Thing sent out of the level is refused.
        expectRefusal(root, base, "{\"op\":\"rotateThings\",\"things\":[" + std::to_string(crate)
            + "],\"pivot\":[" + exactNumber(t.x + 50) + "," + exactNumber(t.y) + "," + exactNumber(t.z)
            + "],\"angleDegrees\":180}", "parityThingOutsideLevel");
    }
    {
        // mergeSectors joins the two rooms into one; their Things move with them.
        const auto merged = root / "parity-merged.jkl";
        apply(root, base, merged, R"({"op":"mergeSectors","sector":0,"otherSector":1})");
        const auto mergedLevel = sed::assets::loadFromJKL(merged);
        check(mergedLevel.sectors.size() == baseLevel.sectors.size() - 1, "mergeSectors leaves one room");
        check(levelValid(merged), "the merged level validates");
        expectRefusal(root, base, R"({"op":"mergeSectors","sector":0,"otherSector":0})", "parityOperationInvalid");
    }
    {
        // subdivideSurfaces fans a face around its centre; mergeSurfaces puts it back together.
        const auto fanned = root / "parity-subdivided.jkl";
        apply(root, base, fanned, R"({"op":"subdivideSurfaces","surfaces":[[1,0]]})");
        const auto fannedLevel = sed::assets::loadFromJKL(fanned);
        const std::size_t fannedFaces = fannedLevel.sectors[1].surfaces.size();
        check(fannedFaces > baseLevel.sectors[1].surfaces.size(), "subdivideSurfaces adds faces");
        check(levelValid(fanned), "the subdivided level validates");
        std::string all = "[";
        for ( std::size_t f = 0; f < fannedFaces; ++f ) all += (f ? ",[1," : "[1,") + std::to_string(f) + "]";
        all += "]";
        const auto rejoined = root / "parity-rejoined.jkl";
        const auto merged = apply(root, fanned, rejoined, "{\"op\":\"mergeSurfaces\",\"surfaces\":" + all + "}");
        check(sed::assets::loadFromJKL(rejoined).sectors[1].surfaces.size() < fannedFaces, "mergeSurfaces merges the fan");
        check(levelValid(rejoined), "the re-merged level validates");
        const auto* mergeReports = merged.find("editReports");
        const auto* agreed = mergeReports && !mergeReports->array.empty()
            ? mergeReports->array[0].find("propertiesDropped") : nullptr;
        check(agreed && agreed->type == sed_agent::Json::Type::Array && agreed->array.empty(),
            "a merge of pieces that agree reports no dropped properties");
        // One piece lit differently: the merged face keeps one value, and the receipt names the other.
        const auto lit = root / "parity-subdivided-lit.jkl";
        apply(root, fanned, lit, "{\"op\":\"setSurfaceProperties\",\"surfaces\":[[1," + std::to_string(fannedFaces - 1)
            + "]],\"extraLight\":0.25}");
        const auto litMerged = apply(root, lit, root / "parity-rejoined-lit.jkl",
            "{\"op\":\"mergeSurfaces\",\"surfaces\":" + all + "}");
        const auto* litReports = litMerged.find("editReports");
        const auto* dropped = litReports && !litReports->array.empty()
            ? litReports->array[0].find("propertiesDropped") : nullptr;
        bool namesLight = false;
        if ( dropped && dropped->type == sed_agent::Json::Type::Array )
        {
            for ( const auto& row : dropped->array )
            {
                const auto* fields = row.find("fields");
                for ( const auto& field : fields ? fields->array : std::vector<sed_agent::Json>{} )
                {
                    const auto* name = field.find("field");
                    const auto* lost = field.find("dropped");
                    namesLight |= name && name->str == "extraLight" && lost && !lost->array.empty();
                }
            }
        }
        check(namesLight, "mergeSurfaces names the extra light a merged piece had and the merged face dropped");
    }
    {
        // Moving runtime lights need receiving corners without authored bake sources.
        auto receiverLevel = baseLevel;
        receiverLevel.lights.clear();
        const int receiverFace = faceWhere(receiverLevel.sectors[1], &sed::Vertex::z, lo[2]);
        auto& receiverSurface = receiverLevel.sectors[1].surfaces[receiverFace];
        receiverSurface.light = 3;
        receiverSurface.geo = 4;
        receiverSurface.material = receiverLevel.materials.front();
        const std::string selected = "[[1," + std::to_string(receiverFace) + "]]";
        const auto receiver = root / "parity-receiver.jkl";
        sed::assets::saveToJKL(receiverLevel, receiver);
        const auto refined = root / "parity-receiver-refined.jkl";
        const auto receiverPlan = apply(root, receiver, refined,
            R"({"op":"shadowCuts","mode":"selectedReceivers","surfaces":)" + selected + R"(,"maxEdge":0.5})");
        const auto* reports = receiverPlan.find("editReports");
        check(reports && reports->type == sed_agent::Json::Type::Array && reports->array.size() == 1,
            "selected receiver plan exposes its edit report");
        if ( reports && reports->array.size() == 1 )
        {
            const auto& report = reports->array.front();
            const auto* mode = report.find("mode");
            const auto* count = report.find("receiverSurfaces");
            const auto* span = report.find("maxReceiverSpan");
            check(mode && mode->type == sed_agent::Json::Type::String && mode->str == "selectedReceivers"
                    && count && count->type == sed_agent::Json::Type::Number && count->number == 1
                    && span && span->type == sed_agent::Json::Type::Number && span->number > 0 && span->number <= 0.5,
                "selected receiver report binds its mode, selection count and attained polygon span");
        }
        const auto refinedLevel = sed::assets::loadFromJKL(refined);
        check(refinedLevel.lights.empty(), "selected receivers need no bake source and create no lights");
        check(refinedLevel.sectors.size() == receiverLevel.sectors.size()
                && refinedLevel.things.size() == receiverLevel.things.size(),
            "selected receivers add no sectors or model Things");
        check(refinedLevel.sectors[1].surfaces.size() > receiverLevel.sectors[1].surfaces.size(),
            "selected receivers refine the explicit floor without converting it to a model");
        check(refinedLevel.sectors[0].surfaces.size() == receiverLevel.sectors[0].surfaces.size(),
            "selected receivers do not split surfaces outside the selection");
        check(adjoinedFaces(refinedLevel.sectors[0]) == adjoinedFaces(receiverLevel.sectors[0])
                && adjoinedFaces(refinedLevel.sectors[1]) == adjoinedFaces(receiverLevel.sectors[1]),
            "selected receivers keep the existing reciprocal portal pair");
        check(levelValid(refined), "selected receiver geometry validates after JKL round trip");
        expectRefusal(root, receiver,
            R"({"op":"shadowCuts","mode":"selectedReceivers","surfaces":)" + selected
                + R"(,"maxEdge":0.01,"maxNewSurfaces":1})",
            "shadowCutsOverBudget");
        expectRefusal(root, receiver, R"({"op":"shadowCuts","mode":"selectedReceivers"})", "parityOperationInvalid");
        expectRefusal(root, receiver,
            R"({"op":"shadowCuts","mode":"sizeLimit","surfaces":)" + selected + "}", "parityOperationInvalid");
        expectRefusal(root, receiver,
            R"({"op":"shadowCuts","mode":"selectedReceivers","surfaces":[[1,0],[1,0]]})", "parityOperationInvalid");
        expectRefusal(root, receiver,
            R"({"op":"shadowCuts","mode":"selectedReceivers","surfaces":)" + selected + R"(,"lights":[0]})", "parityOperationInvalid");
        const auto firstNewPiece = receiverLevel.sectors[1].surfaces.size();
        expectRefusal(root, receiver,
            R"({"op":"shadowCuts","mode":"selectedReceivers","surfaces":)" + selected
                + R"(,"maxEdge":0.5},{"op":"setSurfaceRenderModes","sector":1,"surface":)"
                + std::to_string(firstNewPiece) + R"(,"geometryMode":4,"lightMode":0,"textureMode":1})",
            "shadowCutsReceiverOutput");

        // The input square is just narrower than 1 JKU. JKL's documented
        // coordinate rounding writes its right edge at x=101 exactly.
        auto square = original;
        auto& squareSector = square.sectors.front();
        const int squareFloor = faceWhere(squareSector, &sed::Vertex::z, lo[2]);
        auto& squareFace = squareSector.surfaces[squareFloor];
        squareFace.light = 3;
        squareFace.geo = 4;
        squareFace.material = square.materials.front();
        for ( auto& vertex : squareSector.vertices )
        {
            vertex.x = vertex.x == lo[0] ? 100.0 : 101.0;
            vertex.y = vertex.y == lo[1] ? 0.0 : 1.0;
        }
        const auto precise = root / "parity-receiver-precise.jkl";
        sed::assets::saveToJKL(square, precise);
        auto source = sed_agent::readFileBytes(precise);
        const std::string roundedX = "101.00000000";
        std::size_t pos = 0;
        check(source.find(roundedX) != std::string::npos, "fixture contains the rounded world coordinate");
        while ( (pos = source.find(roundedX, pos)) != std::string::npos )
        {
            source.replace(pos, roundedX.size(), "100.999999999999");
        }
        writeText(precise, source);
        const std::string squareOp = R"({"op":"shadowCuts","mode":"selectedReceivers","surfaces":[[0,)"
            + std::to_string(squareFloor) + R"(]],"maxEdge":)";
        const std::string strict = squareOp + "1.4142135623728}";
        try
        {
            (void)sed_agent::runCommand("plan", {precise.string(), request(root, strict).string()});
            check(false, "a receiver plan must refuse an unpublishable diameter");
        }
        catch ( const sed_agent::AgentError& error )
        {
            check(error.errorCode == "shadowCutsReceiverOutput", "strict receiver plan reports the serialized geometry");
        }
        expectRefusal(root, precise, strict, "shadowCutsReceiverOutput");
        const auto rounded = apply(root, precise, root / "parity-rounded-square.jkl", squareOp + "2}");
        const auto* roundReports = rounded.find("editReports");
        if ( !roundReports || roundReports->array.size() != 1 )
            throw std::runtime_error("receiver plan omitted the rounded square report");
        const auto& roundedReport = roundReports->array.front();
        const auto* outputSpan = roundedReport.find("maxReceiverSpan");
        const auto* newSurfaces = roundedReport.find("newSurfaces");
        check(outputSpan && std::abs(outputSpan->number - std::sqrt(2.0)) < 1e-15
                && newSurfaces && newSurfaces->number == 0,
            "unsplit receiver reports the maximum measured on the reopened square");
        // A later fan leaves a smaller face at the original address, with
        // additional descendants outside the original receipt's address list.
        expectRefusal(root, precise, squareOp + "2}," + R"({"op":"subdivideSurfaces","surfaces":[[0,)"
            + std::to_string(squareFloor) + "]]}", "shadowCutsReceiverOutput");
        // Deleting and recreating a box reuses its slot and vertex positions
        // while allocating a new sector ID.
        const std::string box = boxOperation(10, 10, 0, 11, 11, 1)
            + R"(,{"op":"setSurfaceRenderModes","sector":1,"surface":0,"geometryMode":4,"lightMode":3,"textureMode":3})"
            + R"(,{"op":"setSurfaceMaterial","sector":1,"surface":0,"materialIndex":0})";
        expectRefusal(root, starter, box
            + R"(,{"op":"shadowCuts","mode":"selectedReceivers","surfaces":[[1,0]],"maxEdge":2})"
            + R"(,{"op":"deleteSectors","sectors":[1]},)" + box, "shadowCutsReceiverOutput");
        // Legacy native sectors can share the same ID. A coincident sibling
        // with that ID can slide into the deleted owner's slot.
        auto twins = square;
        twins.things.clear();
        twins.lights.clear();
        twins.sectors.push_back(squareSector);
        twins.sectors.back().num = 1;
        const auto twinSource = root / "receiver-coincident-owners.sed";
        sed::assets::saveToSED(twins, twinSource);
        expectRefusal(root, twinSource, squareOp + "2}," + R"({"op":"deleteSectors","sectors":[0]})",
            "shadowCutsReceiverOutput");
        // Each 3x3 floor refines within the budget on its own; all of their
        // repeated geometry copies draw on the same patch budget.
        std::string repeated;
        for ( int i = 0; i < 40; ++i )
        {
            const auto sector = std::to_string(1 + i);
            repeated += boxOperation(4 * i, 10, 0, 4 * i + 3, 13, 1)
                + R"(,{"op":"setSurfaceRenderModes","sector":)" + sector
                + R"(,"surface":0,"geometryMode":4,"lightMode":3,"textureMode":3})"
                + R"(,{"op":"setSurfaceMaterial","sector":)" + sector + R"(,"surface":0,"materialIndex":0})"
                + R"(,{"op":"shadowCuts","mode":"selectedReceivers","surfaces":[[)" + sector
                + R"(,0]],"maxEdge":0.5},)";
        }
        expectRefusal(root, precise, repeated + squareOp + "2}", "shadowCutsReceiverWorkLimit");
        receiverSurface.material.clear();
        const auto untextured = root / "parity-receiver-untextured.jkl";
        sed::assets::saveToJKL(receiverLevel, untextured);
        expectRefusal(root, untextured,
            R"({"op":"shadowCuts","mode":"selectedReceivers","surfaces":)" + selected + "}",
            "shadowCutsReceiverUnsupported");
    }
    {
        // shadowCuts splits the faces a light reaches; removeShadowCuts merges them back.
        const auto& room = baseLevel.sectors[1];
        double cx = 0.0, cy = 0.0, cz = 0.0;
        for ( const auto& v : room.vertices ) { cx += v.x; cy += v.y; cz += v.z; }
        const double n = static_cast<double>(room.vertices.size());
        const auto lit = root / "parity-lit.jkl";
        apply(root, base, lit, "{\"op\":\"addLight\",\"position\":[" + std::to_string(cx / n) + "," + std::to_string(cy / n)
            + "," + std::to_string(cz / n) + "],\"rgb\":[1,1,1],\"intensity\":1,\"range\":20}");
        const auto cut = root / "parity-shadow-cut.jkl";
        apply(root, lit, cut, R"({"op":"shadowCuts","mode":"sizeLimit","maxEdge":0.25})");
        const std::size_t cutFaces = sed::assets::loadFromJKL(cut).sectors[1].surfaces.size();
        check(cutFaces > room.surfaces.size(), "shadowCuts (size limit) splits the faces the light reaches");
        check(levelValid(cut), "the shadow-cut level validates: no surface passes the 24-corner limit");
        const auto removed = root / "parity-shadow-removed.jkl";
        apply(root, cut, removed, R"({"op":"removeShadowCuts","sectors":[1]})");
        check(sed::assets::loadFromJKL(removed).sectors[1].surfaces.size() < cutFaces, "removeShadowCuts merges the pieces back");
        expectRefusal(root, lit, R"({"op":"shadowCuts","mode":"sizeLimit","maxEdge":0.01,"maxNewSurfaces":1})",
            "shadowCutsOverBudget");
    }
    {
        // planarizeSurfaces leaves flat faces alone; repairSurfaces reports what it fixed.
        const auto plan = sed_agent::runCommand("plan", { base.string(), request(root,
            R"({"op":"planarizeSurfaces","surfaces":[[0,0],[1,0]]},{"op":"repairSurfaces","surfaces":[[0,0],[1,0]]})").string() });
        const auto* reports = plan.find("editReports");
        check(reports && reports->array.size() == 2 && reports->array[0].find("changed")
                && !reports->array[0].find("changed")->boolean && reports->array[1].find("solidRepaired"),
            "planarizeSurfaces leaves flat faces alone and repairSurfaces reports its counts");
    }
    {
        // fitAndAdjoin joins the two coincident walls the unadjoin sealed; stitch refuses faces without a shared edge.
        const auto refit = root / "parity-refit.jkl";
        apply(root, split, refit, surfacePair("fitAndAdjoin", 0, east, 1, west));
        const auto refitLevel = sed::assets::loadFromJKL(refit);
        check(refitLevel.sectors[0].surfaces[static_cast<std::size_t>(east)].adjoin
                && refitLevel.sectors[1].surfaces[static_cast<std::size_t>(west)].adjoin,
            "fitAndAdjoin adjoins two coincident walls");
        check(levelValid(refit), "the refitted level validates");
        // an adjoined face insets only as a pair
        expectRefusal(root, base, "{\"op\":\"insetSurface\",\"sector\":0,\"surface\":" + std::to_string(east)
            + ",\"factor\":0.5}", "parityInsetRefused");
    }
    {
        // mirrorSectors reflects a room over a plane through its middle: a box maps onto itself.
        const auto mirrored = root / "parity-mirrored.jkl";
        apply(root, rooms, mirrored, "{\"op\":\"mirrorSectors\",\"sectors\":[1],\"normal\":[0,1,0],\"point\":[0,"
            + mid(1) + ",0]}");
        check(levelValid(mirrored), "a room mirrored over its own middle validates");
        expectRefusal(root, rooms, R"({"op":"mirrorSectors","sectors":[1],"normal":[0,0,0],"point":[0,0,0]})",
            "parityOperationInvalid");
    }
}

// A room on top of the starter room, joined through the deck between them. remapAxis makes the lower storey three
// times as tall and carries the upper one up whole.
void remapAxis(const fs::path& root, const fs::path& starter)
{
    const auto original = sed::assets::loadFromJKL(starter);
    double lo[3] = { 1e9, 1e9, 1e9 }, hi[3] = { -1e9, -1e9, -1e9 };
    for ( const auto& v : original.sectors[0].vertices )
    {
        const double c[3] = { v.x, v.y, v.z };
        for ( int k = 0; k < 3; ++k ) { lo[k] = std::min(lo[k], c[k]); hi[k] = std::max(hi[k], c[k]); }
    }
    const double storey = hi[2] - lo[2];
    const auto rowNumber = [](const sed_agent::Json& row, const char* name)
    {
        const auto* value = row.find(name);
        return value && value->type == sed_agent::Json::Type::Number ? value->number : -1.0;
    };
    const auto stackedRooms = root / "remap-rooms.jkl";
    apply(root, starter, stackedRooms, boxOperation(lo[0], lo[1], hi[2], hi[0], hi[1], hi[2] + storey));
    const auto roomsLevel = sed::assets::loadFromJKL(stackedRooms);
    const int ceiling = faceWhere(roomsLevel.sectors[0], &sed::Vertex::z, hi[2]);
    const int floor = faceWhere(roomsLevel.sectors[1], &sed::Vertex::z, hi[2]);
    check(ceiling >= 0 && floor >= 0, "remap fixture: a second room stands on the first");
    const auto joined = root / "remap-joined.jkl";
    apply(root, stackedRooms, joined, surfacePair("adjoinSurfaces", 0, ceiling, 1, floor));

    const std::string knots = "[[" + exactNumber(lo[2]) + "," + exactNumber(lo[2]) + "],[" + exactNumber(hi[2]) + ","
        + exactNumber(hi[2] + 2.0 * storey) + "],[" + exactNumber(hi[2] + storey) + "," + exactNumber(hi[2] + 3.0 * storey) + "]]";
    const std::string remap = R"({"op":"remapAxis","sectors":[0,1],"knots":)" + knots + "}";
    const auto plan = sed_agent::runCommand("plan", { joined.string(), request(root, remap).string() });
    const auto* reports = plan.find("editReports");
    check(reports && reports->array.size() == 1 && reports->array[0].find("op")->str == "remapAxis"
            && rowNumber(reports->array[0], "movedCorners") == 12 && rowNumber(reports->array[0], "unchangedCorners") == 4
            && std::abs(rowNumber(reports->array[0], "maxForward") - 2.0 * storey) < 1e-12
            && rowNumber(reports->array[0], "maxBackward") == 0
            && reports->array[0].find("keepTextureScale") && reports->array[0].find("keepTextureScale")->boolean
            && reports->array[0].find("movedSectors")->array.size() == 2,
        "remapAxis reports the corners it moved, how far, and the rooms that changed");

    const auto taller = root / "remap-taller.jkl";
    apply(root, joined, taller, remap);
    const auto tallerLevel = sed::assets::loadFromJKL(taller);
    bool heights = true;
    for ( const auto& v : tallerLevel.sectors[0].vertices ) heights = heights && (v.z == lo[2] || v.z == hi[2] + 2.0 * storey);
    for ( const auto& v : tallerLevel.sectors[1].vertices )
        heights = heights && (v.z == hi[2] + 2.0 * storey || v.z == hi[2] + 3.0 * storey);
    check(heights && tallerLevel.sectors[0].surfaces[static_cast<std::size_t>(ceiling)].adjoin
            && tallerLevel.sectors[1].surfaces[static_cast<std::size_t>(floor)].adjoin && levelValid(taller),
        "the lower room is three times as tall, the upper one rode up whole, the portal holds and the level validates");

    // The lower room alone would leave its portal behind; a leaning axis and its knots are checked like the rest.
    expectRefusal(root, joined, R"({"op":"remapAxis","sectors":[0],"knots":)" + knots + "}", "parityRemapAdjoin");
    expectRefusal(root, joined, R"({"op":"remapAxis","sectors":[0,1],"knots":[[0,0]]})", "parityOperationInvalid");
    expectRefusal(root, joined, R"({"op":"remapAxis","sectors":[0,1],"knots":[[0,0],[1,0]]})", "parityOperationInvalid");
    expectRefusal(root, joined, R"({"op":"remapAxis","sectors":[0,1],"knots":[[1,0],[0,1]]})", "parityOperationInvalid");
    expectRefusal(root, joined, R"({"op":"remapAxis","sectors":[0,0],"knots":)" + knots + "}", "parityOperationInvalid");
    expectRefusal(root, joined, R"({"op":"remapAxis","sectors":[0,1],"axis":[0,0,0],"knots":)" + knots + "}",
        "parityOperationInvalid");
    expectRefusal(root, joined, R"({"op":"remapAxis","sectors":[0,1],"knots":)" + knots + R"(,"keepTextureScale":1})",
        "parityOperationInvalid");
}

// A room built beside one read from a file lands a few billionths from the
// corners the file rounded. snapCorners moves it onto them so they can adjoin.
void snapCorners(const fs::path& root, const fs::path& starter)
{
    const auto original = sed::assets::loadFromJKL(starter);
    double lo[3] = { 1e9, 1e9, 1e9 }, hi[3] = { -1e9, -1e9, -1e9 };
    for ( const auto& v : original.sectors[0].vertices )
    {
        const double c[3] = { v.x, v.y, v.z };
        for ( int k = 0; k < 3; ++k ) { lo[k] = std::min(lo[k], c[k]); hi[k] = std::max(hi[k], c[k]); }
    }
    const auto rowNumber = [](const sed_agent::Json& row, const char* name)
    {
        const auto* value = row.find(name);
        return value && value->type == sed_agent::Json::Type::Number ? value->number : -1.0;
    };
    const double near = hi[0] + 3e-9;
    const auto rooms = root / "snap-rooms.jkl";
    apply(root, starter, rooms, boxOperation(near, lo[1], lo[2], hi[0] + 1.0, hi[1], hi[2]));
    const auto roomsLevel = sed::assets::loadFromJKL(rooms);
    const int east = faceWhere(roomsLevel.sectors[0], &sed::Vertex::x, hi[0]);
    const int west = faceWhere(roomsLevel.sectors[1], &sed::Vertex::x, near);
    check(east >= 0 && west >= 0, "snap fixture: the new room's wall is three billionths from the first room's");

    try
    {
        (void)sed_agent::runCommand("plan", { rooms.string(),
            request(root, surfacePair("adjoinSurfaces", 0, east, 1, west)).string() });
        check(false, "walls three billionths apart must not adjoin");
    }
    catch ( const sed_agent::AgentError& error )
    {
        check(error.errorCode == "basicGeometryUnsupported" && error.message.find("snapCorners") != std::string::npos
                && error.message.find("3e-09") != std::string::npos,
            "the adjoin refusal measures the near miss and names snapCorners: " + error.message);
    }

    const std::string snap = R"({"op":"snapCorners","sectors":[1]})";
    const auto plan = sed_agent::runCommand("plan", { rooms.string(), request(root, snap).string() });
    const auto* reports = plan.find("editReports");
    check(reports && reports->array.size() == 1 && reports->array[0].find("op")->str == "snapCorners"
            && rowNumber(reports->array[0], "moved") == 4 && rowNumber(reports->array[0], "followed") == 0
            && rowNumber(reports->array[0], "coincident") == 0
            && rowNumber(reports->array[0], "untouched") == 4 && rowNumber(reports->array[0], "tolerance") == 1e-6
            && rowNumber(reports->array[0], "maxDistance") > 2.9e-9
            && rowNumber(reports->array[0], "maxDistance") < 3.1e-9
            && reports->array[0].find("movedSectors")->array.size() == 1
            && reports->array[0].find("movedSectors")->array[0].number == 1,
        "snapCorners reports the corners it moved, how far, and the rooms that changed");

    const auto joined = root / "snap-joined.jkl";
    apply(root, rooms, joined, snap + "," + surfacePair("adjoinSurfaces", 0, east, 1, west));
    const auto joinedLevel = sed::assets::loadFromJKL(joined);
    bool onWall = true;
    for ( const auto corner : joinedLevel.sectors[1].surfaces[static_cast<std::size_t>(west)].vertices )
    {
        onWall = onWall && joinedLevel.sectors[1].vertices[static_cast<std::size_t>(corner)].x == hi[0];
    }
    check(onWall && joinedLevel.sectors[0].surfaces[static_cast<std::size_t>(east)].adjoin
            && joinedLevel.sectors[1].surfaces[static_cast<std::size_t>(west)].adjoin && levelValid(joined),
        "the snapped room adjoins in the same patch and the level validates");

    expectRefusal(root, rooms, R"({"op":"snapCorners","sectors":[1],"tolerance":0})", "parityOperationInvalid");
    expectRefusal(root, rooms, R"({"op":"snapCorners","sectors":[1],"tolerance":0.02})", "parityOperationInvalid");
    expectRefusal(root, rooms, R"({"op":"snapCorners","sectors":[1],"toSectors":[1]})", "parityOperationInvalid");
    expectRefusal(root, rooms, R"({"op":"snapCorners","sectors":[1],"near":true})", "parityOperationInvalid");

    // A third room a billionth further along: two candidates for one corner.
    const auto crowded = root / "snap-crowded.jkl";
    apply(root, rooms, crowded, boxOperation(hi[0] + 1e-9, lo[1], lo[2] - 1.0, hi[0] + 1.0, hi[1], lo[2]));
    expectRefusal(root, crowded, snap, "paritySnapAmbiguous");
    const auto chosen = sed_agent::runCommand("plan", { crowded.string(),
        request(root, R"({"op":"snapCorners","sectors":[1],"toSectors":[0]})").string() });
    check(chosen.find("editReports") && rowNumber(chosen.find("editReports")->array[0], "moved") == 4,
        "toSectors names the rooms to snap to");

    // A portal to a room that stays would be pulled apart; both rooms move together.
    const auto stacked = root / "snap-stacked.jkl";
    apply(root, rooms, stacked, boxOperation(near, lo[1], lo[2] - 1.0, hi[0] + 1.0, hi[1], lo[2]));
    const auto stackedLevel = sed::assets::loadFromJKL(stacked);
    const int floor = faceWhere(stackedLevel.sectors[1], &sed::Vertex::z, lo[2]);
    const int ceiling = faceWhere(stackedLevel.sectors[2], &sed::Vertex::z, lo[2]);
    const auto portal = root / "snap-portal.jkl";
    apply(root, stacked, portal, surfacePair("adjoinSurfaces", 1, floor, 2, ceiling));
    expectRefusal(root, portal, R"({"op":"snapCorners","sectors":[1],"toSectors":[0]})", "paritySnapAdjoin");
    const auto together = root / "snap-together.jkl";
    apply(root, portal, together, R"({"op":"snapCorners","sectors":[1,2],"toSectors":[0]})");
    check(levelValid(together)
            && sed::assets::loadFromJKL(together).sectors[1].surfaces[static_cast<std::size_t>(floor)].adjoin,
        "two adjoined rooms snap together and keep their portal");

    // A slab thinner than the tolerance would fold flat.
    const auto slab = root / "snap-slab.jkl";
    apply(root, starter, slab, boxOperation(hi[0], lo[1], lo[2], hi[0] + 0.0004, hi[1], hi[2]));
    expectRefusal(root, slab, R"({"op":"snapCorners","sectors":[1],"tolerance":0.001})", "paritySnapGeometry");
}

// buildRamp is a flight's climb as one room, for levels that must fit the
// retail renderer's 128 rooms a frame.
void ramp(const fs::path& root, const fs::path& starter)
{
    const auto before = sed::assets::loadFromJKL(starter).sectors.size();
    const auto built = root / "ramp.jkl";
    apply(root, starter, built,
        R"({"op":"buildRamp","origin":[10,0,0],"direction":"+x","width":0.6,"run":1.3,"rise":0.4,"headroom":0.45})");
    const auto level = sed::assets::loadFromJKL(built);
    double low = 1e9, high = -1e9;
    for ( const auto& vertex : level.sectors.back().vertices )
    {
        low = std::min(low, vertex.z);
        high = std::max(high, vertex.z);
    }
    check(level.sectors.size() == before + 1 && low == 0.0 && std::abs(high - 0.85) < 1e-9 && levelValid(built),
        "buildRamp adds one valid room that climbs its rise under a parallel ceiling");
    expectRefusal(root, starter,
        R"({"op":"buildRamp","origin":[10,0,0],"direction":"+x","width":0.6,"run":1.3,"rise":2,"headroom":0.45})",
        "invalidRampParameters");

    // Steep ramp (rise/run = 0.80 > 0.72, normal.z = 0.7809 <= 0.81): warns in receipt and validate; refuses when requested.
    const auto steep = root / "ramp-steep.jkl";
    const auto steepReceipt = apply(root, starter, steep,
        R"({"op":"buildRamp","origin":[10,0,0],"direction":"+x","width":0.6,"run":1.0,"rise":0.8,"headroom":0.45})");
    const auto* reports = steepReceipt.find("editReports");
    bool sawRampWarn = false;
    if ( reports && reports->type == sed_agent::Json::Type::Array )
    {
        for ( const auto& r : reports->array )
        {
            if ( const auto* opName = r.find("op"); opName && opName->str == "buildRamp"
                && r.find("walkable") && !r.find("walkable")->boolean && r.find("warning") )
            {
                sawRampWarn = true;
            }
        }
    }
    check(sawRampWarn, "buildRamp emits slide-slope warning when rise/run exceeds 0.72");
    const auto steepVal = sed_agent::runCommand("validate", { steep.string() });
    bool sawValidateRampWarn = false;
    if ( const auto* issues = steepVal.find("issues"); issues && issues->type == sed_agent::Json::Type::Array )
    {
        for ( const auto& issue : issues->array )
        {
            if ( const auto* c = issue.find("code"); c && c->str == "ramp-steep-slope" )
                sawValidateRampWarn = true;
        }
    }
    check(sawValidateRampWarn, "validate emits ramp-steep-slope warning for steep ramp floors");
    expectRefusal(root, starter,
        R"({"op":"buildRamp","origin":[10,0,0],"direction":"+x","width":0.6,"run":1.0,"rise":0.8,"headroom":0.45,"walkability":"refuse"})",
        "rampSlideSlopeExceeded");

    // relightSurfaces / relightLayers remember last bakeLighting settings across .sed save/reload.
    const auto sedBase = root / "relight-base.sed";
    (void)sed_agent::runCommand("new", { sedBase.string(), "jk" });
    const auto sedBaked = root / "relight-baked.sed";
    apply(root, sedBase, sedBaked,
        R"({"op":"addLight","position":[0,0,0.4],"rgb":[1,1,1],"intensity":1.0,"range":5.0},)"
        R"({"op":"bakeLighting","angleShading":true,"lightFloor":0.35,"lightCap":0.75})");
    const auto sedRelit = root / "relight-after.sed";
    const auto relitReceipt = apply(root, sedBaked, sedRelit,
        R"({"op":"relightSurfaces","surfaces":[[0,0]]})");
    bool reusedBake = false;
    if ( const auto* ed = relitReceipt.find("editReports"); ed && ed->type == sed_agent::Json::Type::Array )
    {
        for ( const auto& r : ed->array )
        {
            if ( r.find("reusedLastBake") && r.find("reusedLastBake")->boolean
                && r.find("angleShading") && r.find("angleShading")->boolean )
                reusedBake = true;
        }
    }
    const auto relitLevel = sed::assets::loadFromSED(sedRelit);
    const float cornerL = relitLevel.sectors[0].surfaces[0].texVertices[0].color.intensity();
    check(reusedBake && cornerL >= 0.349f && cornerL <= 0.751f,
        "relightSurfaces reuses persisted last bakeLighting angleShading and light limits from .sed");
}

void deleteSectors(const fs::path& root, const fs::path& starter)
{
    const auto original = sed::assets::loadFromJKL(starter);
    double low = original.sectors[0].vertices[0].x;
    double high = low;
    for ( const auto& vertex : original.sectors[0].vertices )
    {
        low = std::min({ low, vertex.x, vertex.y, vertex.z });
        high = std::max({ high, vertex.x, vertex.y, vertex.z });
    }
    const auto row = root / "delete-row.jkl";
    apply(root, starter, row, boxOperation(high, low, low, high + 1.0, high, high) + ","
        + boxOperation(high + 1.0, low, low, high + 2.0, high, high));
    const auto rowLevel = sed::assets::loadFromJKL(row);
    const auto joined = root / "delete-row-joined.jkl";
    apply(root, row, joined,
        surfacePair("adjoinSurfaces", 0, faceWhere(rowLevel.sectors[0], &sed::Vertex::x, high),
            1, faceWhere(rowLevel.sectors[1], &sed::Vertex::x, high)) + ","
        + surfacePair("adjoinSurfaces", 1, faceWhere(rowLevel.sectors[1], &sed::Vertex::x, high + 1.0),
            2, faceWhere(rowLevel.sectors[2], &sed::Vertex::x, high + 1.0)));
    check(levelValid(joined), "three rooms in a row validate");
    // Portals as the game usually has them: not drawn. A second material
    // shows that the sealed walls take the one asked for.
    const auto portals = root / "delete-row-portals.jkl";
    {
        const auto joinedLevel = sed::assets::loadFromJKL(joined);
        const auto hidden = [&](const int sector, const double x)
        {
            return "{\"op\":\"setSurfaceRenderModes\",\"sector\":" + std::to_string(sector) + ",\"surface\":"
                + std::to_string(faceWhere(joinedLevel.sectors[static_cast<std::size_t>(sector)], &sed::Vertex::x, x))
                + ",\"geometryMode\":0,\"lightMode\":0,\"textureMode\":0}";
        };
        apply(root, joined, portals, R"({"op":"registerMaterial","name":"carved.mat"},)" + hidden(0, high) + ","
            + hidden(2, high + 1.0));
    }

    expectRefusal(root, portals, R"({"op":"deleteSectors","sectors":[1]})", "basicDeleteNeedsMaterial");
    expectRefusal(root, portals, R"({"op":"deleteSectors","sectors":[],"materialIndex":0})", "basicOperationInvalid");
    expectRefusal(root, portals, R"({"op":"deleteSectors","sectors":[1,1],"materialIndex":0})", "basicOperationInvalid");
    expectRefusal(root, portals, R"({"op":"deleteSectors","sectors":[3],"materialIndex":0})", "basicOperationInvalid");
    expectRefusal(root, portals, R"({"op":"deleteSectors","sectors":[1],"materialIndex":9})", "basicOperationInvalid");
    expectRefusal(root, portals, R"({"op":"deleteSectors","sectors":[0,1,2],"materialIndex":0})", "basicOperationInvalid");

    const auto plan = sed_agent::runCommand("plan", { portals.string(),
        request(root, R"({"op":"deleteSectors","sectors":[1],"materialIndex":1})").string() });
    const auto* reports = plan.find("deleteSectorsReports");
    const sed_agent::Json* sealed = reports && reports->array.size() == 1 ? reports->array[0].find("sealedFaces") : nullptr;
    check(sealed && sealed->array.size() == 2, "the receipt names the two faces that were portals into the room");
    const auto carved = root / "delete-carved.jkl";
    apply(root, portals, carved, R"({"op":"deleteSectors","sectors":[1],"materialIndex":1})");
    const auto carvedLevel = sed::assets::loadFromJKL(carved);
    check(carvedLevel.sectors.size() == 2, "one room is deleted and two remain");
    check(adjoinedFaces(carvedLevel.sectors[0]) == 0 && adjoinedFaces(carvedLevel.sectors[1]) == 0,
        "no portal points at the deleted room or past it");
    if ( sealed && sealed->array.size() == 2 )
    {
        for ( const auto& face : sealed->array )
        {
            const auto sector = static_cast<std::size_t>(face.find("sector")->number);
            const auto surface = static_cast<std::size_t>(face.find("surface")->number);
            const auto& wall = carvedLevel.sectors.at(sector).surfaces.at(surface);
            check(wall.nMat == 1 && wall.material == "carved.mat" && wall.geo == 4 && wall.light == 3
                && (wall.surfaceFlags & 0x4) != 0 && !wall.adjoin,
                "a former portal becomes a textured wall with the given material");
        }
    }
    check(levelValid(carved), "the carved level validates");

    // A Thing standing in the room would lose its sector; it is refused.
    auto occupied = sed::assets::loadFromJKL(joined);
    sed::Thing thing{};
    thing.sector = 1;
    thing.templateName = "walkplayer";
    thing.x = high + 0.5;
    thing.y = (low + high) / 2.0;
    thing.z = low + 0.1;
    occupied.things.push_back(thing);
    const auto withThing = root / "delete-occupied.jkl";
    sed::assets::saveToJKL(occupied, withThing);
    expectRefusal(root, withThing, R"({"op":"deleteSectors","sectors":[1],"materialIndex":0})", "basicDeleteOccupied");
}

void inspectSharedPickupTemplates(const fs::path& root)
{
    std::ostringstream source;
    source << "SECTION: TEMPLATES\nWorld templates 16\n"
           << "base none type=actor type=item cog=pow_darkside.cog cog=pow_mana.cog\n";
    std::string parent = "base";
    for ( int i = 0; i < 12; ++i )
    {
        const auto child = "row" + std::to_string(i);
        source << child << ' ' << parent << '\n';
        parent = child;
    }
    source << "loopA loopB\nloopB loopA\norphan absent\nEND\n"
           << "SECTION: THINGS\nWorld things 1005\n"
           << "0: row11 local 0 0 0 0 0 0 0 cog=pow_darkside.cog cog=pow_lightside.cog\n";
    for ( int i = 1; i <= 1000; ++i )
    {
        source << i << ": ROW11 item" << i << " 0 0 0 0 0 0 0\n";
    }
    source << "1001: loopA a 0 0 0 0 0 0 0\n1002: loopB b 0 0 0 0 0 0 0\n"
           << "1003: orphan c 0 0 0 0 0 0 0\n1004: ROW11 actor 0 0 0 0 0 0 0 type=actor\nEND\n";
    const auto path = root / "shared-pickup-templates.jkl";
    writeText(path, source.str());
    const auto review = sed_agent::runCommand("inspect", {path.string(), "--mots-pickups"});
    const auto& rows = review.object.at("placements").array;
    check(review.object.at("itemCount").number == 1001 && review.object.at("unknownTypeCount").number == 3
        && review.object.at("truncated").boolean && rows.size() == 1000,
        "pickup inspection counts all placements, including unresolved cycles and missing parents");
    check(rows.size() >= 2 && rows[0].object.at("sourceCog").str == "pow_lightside.cog"
        && rows[1].object.at("sourceCog").str == "pow_mana.cog",
        "last local scalar and last inherited scalar win independently of placement count");
    const auto* work = review.find("templateEdgesExamined");
    check(work && work->number == 24, "type and COG traverse the 12 shared inheritance edges once each");
}

// The texture coordinate a face stores at the corner standing on `position`; NaN when it has none there.
std::pair<double, double> uvAtPosition(const sed::Sector& sector, const sed::Surface& face, const sed::Vertex& position)
{
    for ( std::size_t i = 0; i < face.vertices.size(); ++i )
    {
        const auto& v = sector.vertices[static_cast<std::size_t>(face.vertices[i])];
        if ( std::abs(v.x - position.x) < 1e-9 && std::abs(v.y - position.y) < 1e-9 && std::abs(v.z - position.z) < 1e-9 )
        {
            return { face.texVertices[i].u, face.texVertices[i].v };
        }
    }
    return { std::nan(""), std::nan("") };
}

// Whether two faces carry one mapping across an edge they share: equal coordinates at both ends of it.
bool continuousAcrossSharedEdge(const sed::Level& level, const sed::SurfaceRef a, const sed::SurfaceRef b)
{
    const auto& sectorA = level.sectors[static_cast<std::size_t>(a.sector)];
    const auto& faceA = sectorA.surfaces[static_cast<std::size_t>(a.surface)];
    const auto& sectorB = level.sectors[static_cast<std::size_t>(b.sector)];
    const auto& faceB = sectorB.surfaces[static_cast<std::size_t>(b.surface)];
    int shared = 0;
    for ( std::size_t i = 0; i < faceA.vertices.size(); ++i )
    {
        const auto& corner = sectorA.vertices[static_cast<std::size_t>(faceA.vertices[i])];
        const auto other = uvAtPosition(sectorB, faceB, corner);
        if ( std::isnan(other.first) )
        {
            continue;
        }
        if ( std::abs(other.first - faceA.texVertices[i].u) > 1e-6 || std::abs(other.second - faceA.texVertices[i].v) > 1e-6 )
        {
            return false;
        }
        ++shared;
    }
    return shared >= 2;
}

// stitchConnected carries one wall's mapping round a room and on into the next room, and says so
// when a listed face cannot be reached.
void stitchConnected(const fs::path& root, const fs::path& starter)
{
    const auto original = sed::assets::loadFromJKL(starter);
    double lo[3] = { 1e9, 1e9, 1e9 }, hi[3] = { -1e9, -1e9, -1e9 };
    for ( const auto& v : original.sectors[0].vertices )
    {
        const double c[3] = { v.x, v.y, v.z };
        for ( int k = 0; k < 3; ++k ) { lo[k] = std::min(lo[k], c[k]); hi[k] = std::max(hi[k], c[k]); }
    }
    // A second room against the first one's +X wall, and a third standing apart.
    const auto rooms = root / "stitch-rooms.jkl";
    apply(root, starter, rooms, boxOperation(hi[0], lo[1], lo[2], hi[0] + 3.0, hi[1], hi[2]) + ","
        + boxOperation(hi[0] + 10.0, lo[1], lo[2], hi[0] + 12.0, hi[1], hi[2]));
    const auto before = sed::assets::loadFromJKL(rooms);
    const int south0 = faceWhere(before.sectors[0], &sed::Vertex::y, lo[1]);
    const int west0 = faceWhere(before.sectors[0], &sed::Vertex::x, lo[0]);
    const int north0 = faceWhere(before.sectors[0], &sed::Vertex::y, hi[1]);
    const int south1 = faceWhere(before.sectors[1], &sed::Vertex::y, lo[1]);
    const int east1 = faceWhere(before.sectors[1], &sed::Vertex::x, hi[0] + 3.0);
    const int south2 = faceWhere(before.sectors[2], &sed::Vertex::y, lo[1]);
    check(south0 >= 0 && west0 >= 0 && north0 >= 0 && south1 >= 0 && east1 >= 0 && south2 >= 0, "stitch fixture: walls found");
    const auto pair = [](const int sector, const int surface)
    {
        return "[" + std::to_string(sector) + "," + std::to_string(surface) + "]";
    };
    // The reference wall's mapping is slid by an amount no default has, so a face that continues
    // it was stitched. It is slid, not rescaled: a stitch carries a face's direction and its stored
    // texture scale, and joins at one corner only when the coordinates were set to another scale.
    std::string slid;
    for ( const auto& corner : before.sectors[0].surfaces[static_cast<std::size_t>(south0)].texVertices )
    {
        slid += (slid.empty() ? "[" : ",[") + exactNumber(corner.u + 7.0) + "," + exactNumber(corner.v + 3.0) + "]";
    }
    const std::string mark = R"({"op":"setSurfaceUv","sector":0,"surface":)" + std::to_string(south0)
        + R"(,"uv":[)" + slid + "]}";
    const std::string run = R"({"op":"stitchConnected","reference":)" + pair(0, south0) + R"(,"surfaces":[)"
        + pair(1, east1) + "," + pair(1, south1) + "," + pair(0, west0) + "," + pair(0, north0) + "]}";
    const auto plan = sed_agent::runCommand("plan", { rooms.string(), request(root, mark + "," + run).string() });
    const auto* reports = plan.find("editReports");
    const sed_agent::Json* report = nullptr;
    if ( reports )
    {
        for ( const auto& row : reports->array )
        {
            if ( row.find("op") && row.find("op")->str == "stitchConnected" ) report = &row;
        }
    }
    check(report && report->find("stitched")->number == 4 && report->find("order")->array.size() == 4
            && report->find("unreached")->array.empty() && report->find("refused")->array.empty(),
        "stitchConnected reports the four faces it carried the mapping to");
    // Nearest first: the two walls that touch the reference come before the walls beyond them.
    const auto first = report ? static_cast<int>(report->find("order")->array[0].array[0].number) * 100
        + static_cast<int>(report->find("order")->array[0].array[1].number) : -1;
    check(first == 100 + south1 || first == west0, "stitchConnected starts with a face that touches the reference");

    const auto stitched = root / "stitch-done.jkl";
    apply(root, rooms, stitched, mark + "," + run);
    const auto after = sed::assets::loadFromJKL(stitched);
    check(continuousAcrossSharedEdge(after, { 0, south0 }, { 0, west0 })
            && continuousAcrossSharedEdge(after, { 0, south0 }, { 1, south1 })
            && continuousAcrossSharedEdge(after, { 1, south1 }, { 1, east1 })
            && continuousAcrossSharedEdge(after, { 0, west0 }, { 0, north0 }),
        "the mapping runs unbroken from the reference round the corner and into the next room");
    const auto& marked = after.sectors[0].surfaces[static_cast<std::size_t>(south0)];
    const auto& markedBefore = before.sectors[0].surfaces[static_cast<std::size_t>(south0)];
    check(marked.texVertices.size() == 4 && marked.material == markedBefore.material
            && std::abs(marked.texVertices[0].u - (markedBefore.texVertices[0].u + 7.0)) < 1e-6
            && std::abs(marked.texVertices[0].v - (markedBefore.texVertices[0].v + 3.0)) < 1e-6,
        "the reference keeps its own mapping and material");
    // Before the stitch the neighbours did not continue the slid wall.
    const auto markedOnly = root / "stitch-marked.jkl";
    apply(root, rooms, markedOnly, mark);
    check(!continuousAcrossSharedEdge(sed::assets::loadFromJKL(markedOnly), { 0, south0 }, { 0, west0 }),
        "stitch fixture: the neighbour does not continue the slid wall until it is stitched");

    // A wall of the room standing apart shares no edge with any listed face.
    const std::string apart = R"({"op":"stitchConnected","reference":)" + pair(0, south0) + R"(,"surfaces":[)"
        + pair(1, south1) + "," + pair(2, south2) + "]";
    expectRefusal(root, rooms, apart + "}", "stitchConnectedUnreached");
    const auto partial = sed_agent::runCommand("plan", { rooms.string(), request(root, apart + R"(,"allowPartial":true})").string() });
    const auto* partialReports = partial.find("editReports");
    check(partialReports && partialReports->array.size() == 1 && partialReports->array[0].find("stitched")->number == 1
            && partialReports->array[0].find("unreached")->array.size() == 1
            && partialReports->array[0].find("unreached")->array[0].array[0].number == 2,
        "allowPartial stitches what connects and names the face left behind");
    expectRefusal(root, rooms, R"({"op":"stitchConnected","reference":[0,99],"surfaces":[[0,0]]})", "parityOperationInvalid");
}

// validate warns when a player start stands in a room with almost no ambient light: the engine
// lights the player by that, not by the walls' baked light.
void unlitPlayerStart(const fs::path& root, const fs::path& starter)
{
    const auto warned = [](const fs::path& level) -> const double
    {
        const auto receipt = sed_agent::runCommand("validate", { level.string() });
        const auto* issues = receipt.find("issues");
        for ( const auto& issue : issues->array )
        {
            if ( issue.find("code")->str == "player-start-unlit" )
            {
                return issue.find("starts")->number * 100.0 + issue.find("sectorCount")->number;
            }
        }
        return 0.0;
    };
    const std::string start = R"({"op":"defineTemplate","name":"mpstart","parent":"none","values":{"type":"player"}},)"
        R"({"op":"addThing","sector":0,"template":"mpstart","name":"start1","position":[0,0,0]},)"
        R"({"op":"addThing","sector":0,"template":"mpstart","name":"start2","position":[0.2,0,0]})";
    const auto dark = root / "start-dark.jkl";
    apply(root, starter, dark, start + R"(,{"op":"setSectorAmbient","sector":0,"value":0.02})");
    check(warned(dark) == 201.0, "validate warns of two player starts in one room with ambient 0.02");
    const auto lit = root / "start-lit.jkl";
    apply(root, dark, lit, R"({"op":"setSectorAmbient","sector":0,"value":0.3})");
    check(warned(lit) == 0.0 && levelValid(lit), "the warning goes once the room has ambient light");

    // fallDamage reads the level's gravity and the player template's airdrag and health.
    const auto fallQuery = root / "fall-query.json";
    writeText(fallQuery, R"({"schemaVersion":1,"collection":"fallDamage","heights":[0.8,3.2]})");
    const auto asked = sed_agent::runCommand("query", { lit.string(), fallQuery.string() });
    const auto* rows = asked.find("items");
    const bool four = rows && rows->array.size() == 4;
    check(four && rows->array[0].find("kind")->str == "firstDamage" && rows->array[1].find("kind")->str == "lethal"
            && rows->array[0].find("template")->str == "mpstart" && rows->array[0].find("templateDefined")->boolean
            && rows->array[0].find("height")->number > 1.0 && rows->array[1].find("height")->number > 2.9
            && rows->array[2].find("damage")->number == 0 && rows->array[3].find("lethal")->boolean,
        "fallDamage gives the first costly drop, the lethal drop and each asked height for the level's player template");
}

// addPrism builds an upright room on a regular polygon: sides, radius to the corners or to the walls, a turn.
void addPrism(const fs::path& root, const fs::path& starter)
{
    const auto before = sed::assets::loadFromJKL(starter);
    const auto built = root / "prism.jkl";
    apply(root, starter, built,
        R"({"op":"addPrism","center":[20,0,0],"radius":2,"height":3,"sides":8},)"
        R"({"op":"addPrism","center":[30,0,0],"wallDistance":2,"height":1.5,"sides":6,"rotationDegrees":30})");
    const auto level = sed::assets::loadFromJKL(built);
    check(level.sectors.size() == before.sectors.size() + 2 && levelValid(built), "addPrism adds two rooms and the level validates");
    if ( level.sectors.size() != before.sectors.size() + 2 )
    {
        return;
    }
    const auto& octagon = level.sectors[before.sectors.size()];
    bool onCircle = octagon.vertices.size() == 16 && octagon.surfaces.size() == 10;
    bool firstAlongX = false;
    for ( const auto& v : octagon.vertices )
    {
        onCircle = onCircle && std::abs(std::hypot(v.x - 20.0, v.y) - 2.0) < 1e-9 && (std::abs(v.z) < 1e-12 || std::abs(v.z - 3.0) < 1e-12);
        firstAlongX = firstAlongX || (std::abs(v.x - 22.0) < 1e-9 && std::abs(v.y) < 1e-9);
    }
    check(onCircle && firstAlongX, "an octagon of radius 2 has sixteen corners on that circle, the first along +X, floor at the centre's height");
    check(std::all_of(octagon.surfaces.begin(), octagon.surfaces.end(), [](const sed::Surface& face) { return face.material.empty(); }),
        "addPrism registers no material, as addBox does not");

    // wallDistance 2 on a hexagon: corners at 2 / cos(30 deg); turned 30 degrees a corner points along +Y.
    const auto& hexagon = level.sectors[before.sectors.size() + 1];
    const double cornerRadius = 2.0 / std::cos(std::numbers::pi / 6.0);
    bool hexagonOk = hexagon.vertices.size() == 12 && hexagon.surfaces.size() == 8;
    bool cornerAlongY = false;
    for ( const auto& v : hexagon.vertices )
    {
        hexagonOk = hexagonOk && std::abs(std::hypot(v.x - 30.0, v.y) - cornerRadius) < 1e-9;
        cornerAlongY = cornerAlongY || (std::abs(v.x - 30.0) < 1e-9 && std::abs(v.y - cornerRadius) < 1e-9);
    }
    double nearestWall = 1e9;
    for ( const auto& face : hexagon.surfaces )
    {
        if ( std::abs(face.normal.z) > 0.5 ) continue;
        const auto& v = hexagon.vertices[static_cast<std::size_t>(face.vertices[0])];
        nearestWall = std::min(nearestWall, std::abs(face.normal.x * (v.x - 30.0) + face.normal.y * v.y));
    }
    check(hexagonOk && cornerAlongY && std::abs(nearestWall - 2.0) < 1e-9,
        "wallDistance sets the clear radius and rotationDegrees turns the room about its axis");

    expectRefusal(root, starter, R"({"op":"addPrism","center":[20,0,0],"radius":2,"wallDistance":2,"height":3,"sides":8})",
        "basicOperationInvalid");
    expectRefusal(root, starter, R"({"op":"addPrism","center":[20,0,0],"radius":2,"height":3,"sides":25})", "basicOperationInvalid");
    expectRefusal(root, starter, R"({"op":"addPrism","center":[20,0,0],"radius":2,"height":3,"sides":6.5})", "basicOperationInvalid");
    // Inside the starter room.
    expectRefusal(root, starter, R"({"op":"addPrism","center":[0,0,0],"radius":0.2,"height":0.2,"sides":5})", "basicGeometryOverlap");
}

// Agent-created rooms exercise both the engine text and native transaction
// paths without game data. A JKL texel and an NDY repeat must stay distinct.
void missionSurfaceEdits(const fs::path& root, const bool indy)
{
    const std::string game = indy ? "ijim" : "droidworks";
    const std::string ext = indy ? ".ndy" : ".jkl";
    const auto source = root / (game + ext);
    const auto created = sed_agent::runCommand("new", { source.string(), game });
    check(created.object.at("kind").str == game, game + " new returns the selected profile");
    const auto original = sed::assets::loadFromJKL(source);
    const auto expectedSpace = indy ? sed::UvCoordinateSpace::Normalized : sed::UvCoordinateSpace::TexturePixels;
    check(original.kind == (indy ? sed::ProjectType::IJIM : sed::ProjectType::DroidWorks)
            && original.header.version == (indy ? 3 : 1)
            && original.header.gravity == (indy ? 2.0 : 4.0)
            && original.uvCoordinateSpace == expectedSpace && original.sectors.size() == 1
            && original.materials.size() == 1, game + " scaffold opens in its own wire format");
    const auto& first = original.sectors.at(0).surfaces.at(0);
    const int vertex = first.vertices.at(0);
    const std::string uv = R"({"op":"setSurfaceUv","sector":0,"surface":0,"uv":[[-0.25,0],[1,0],[1,2],[-0.25,2]])";
    const std::string units = indy ? "normalized" : "texturePixels";
    const std::string light = R"({"op":"setVertexLight","sector":0,"vertex":)"
        + std::to_string(vertex) + R"(,"value":0.375,"channel":")";
    const std::string operations =
        R"({"op":"registerMaterial","name":"relay.mat"},)"
        R"({"op":"setSurfaceMaterial","sector":0,"surface":0,"materialIndex":1},)"
        R"({"op":"setSurfaceRenderModes","sector":0,"surface":0,"geometryMode":4,"lightMode":2,"textureMode":3},)"
        + uv + R"(,"uvCoordinateSpace":")" + units + "\"},"
        + light + (indy ? "green" : "mono") + "\"}";
    for ( const bool native : { false, true } )
    {
        const auto input = native ? root / (game + ".sed") : source;
        const auto edited = root / (game + (native ? "-edited.sed" : "-edited" + ext));
        const auto exported = native ? root / (game + "-export" + ext) : edited;
        if ( native )
            (void)sed_agent::runCommand("convert", { source.string(), input.string() });
        apply(root, input, edited, operations);
        if ( native )
            (void)sed_agent::runCommand("convert", { edited.string(), exported.string() });
        const auto reopened = sed::assets::loadFromJKL(exported);
        const auto& face = reopened.sectors.at(0).surfaces.at(0);
        const auto& corner = face.texVertices.at(0);
        check(reopened.kind == original.kind && reopened.uvCoordinateSpace == expectedSpace
                && reopened.materials.size() == 2 && reopened.materials.at(0) == original.materials.at(0)
                && face.material == "relay.mat" && face.nMat == 1 && face.light == 2 && face.tex == 3
                && corner.u == -0.25f && face.texVertices.at(2).v == 2.0f, game + " material, render mode and UV persist");
        const auto& color = corner.color;
        check(indy ? color.g == 0.375f && color.r == first.texVertices.at(0).color.r
                    && color.b == first.texVertices.at(0).color.b
                : color.a == 0.375f && color.r == color.a && color.g == color.a && color.b == color.a,
            game + " preserves its corner light channels");
        check(reopened.sectors.at(0).surfaces.at(1).nMat == 0, game + " other face keeps its original slot");
    }
    expectRefusal(root, source, light + (indy ? "mono" : "red") + "\"}", "basicOperationUnsupported");
    expectRefusal(root, source, uv + R"(,"uvCoordinateSpace":")" + (indy ? "texturePixels" : "normalized") + "\"}",
        "basicUvCoordinateSpaceUnsupported");
    if ( indy )
    {
        expectRefusal(root, source, uv + "}", "basicUvCoordinateSpaceUnsupported");
        expectRefusal(root, source, R"({"op":"registerColormap","name":"palette.cmp"})", "basicOperationUnsupported");
        expectRefusal(root, source,
            R"({"op":"setSurfaceRenderModes","sector":0,"surface":0,"geometryMode":4,"lightMode":2,"textureMode":2})",
            "basicOperationUnsupported");
    }
    else
    {
        const auto palette = root / "mission-palette.jkl";
        apply(root, source, palette, R"({"op":"registerColormap","name":"test.cmp"},)"
            R"({"op":"setSectorColormap","sector":0,"colormapIndex":1})");
        check(sed::assets::loadFromJKL(palette).sectors.at(0).colormap == "test.cmp",
            "DroidWorks CMP registration and assignment survive export");
    }
}

void missionGeometry(const fs::path& root, const bool indy)
{
    const std::string game = indy ? "ijim" : "droidworks";
    const std::string ext = indy ? ".ndy" : ".jkl";
    const auto source = root / ("build-" + game + ext);
    (void)sed_agent::runCommand("new", { source.string(), game });
    const auto original = sed::assets::loadFromJKL(source);
    const int start = face(original.sectors[0], -1.0);
    const std::string build = R"({"op":"extrudeSurface","sector":0,"surface":)"
        + std::to_string(start) + R"(,"distance":2},)"
        R"({"op":"addBox","center":[4,0,0],"halfSize":1},)"
        R"({"op":"addPrism","center":[0,10,0],"sides":6,"radius":1,"height":2},)"
        R"({"op":"translateSectors","sectors":[3],"delta":[0,-10,0]},)"
        R"({"op":"scaleSectors","sectors":[3],"pivot":[0,0,0],"factor":0.5,"scaleTextures":false},)"
        R"({"op":"rotateSectors","sectors":[3],"pivot":[0,0,0],"axis":[0,0,1],"angleDegrees":90},)"
        R"({"op":"translateSectors","sectors":[3],"delta":[0,8,0]})";
    const auto rooms = root / ("rooms-" + game + ext);
    apply(root, source, rooms, build);
    const auto level = sed::assets::loadFromJKL(rooms);
    check(level.importedGeoVertexIndices.at(0) == original.importedGeoVertexIndices.at(0)
            && level.importedGeoSurfaceIndices.at(0) == original.importedGeoSurfaceIndices.at(0)
            && level.importedGeoTexVertexIndices.at(0) == original.importedGeoTexVertexIndices.at(0),
        game + " extrusion and disconnected additions preserve the original slot prefix");
    check(level.kind == original.kind && level.sectors.size() == 4, game + " persists additional rooms");
    check(level.sectors.at(0).surfaces.at(start).adjoin.has_value(), game + " extrusion keeps the source portal");
    check(level.sectors.at(3).surfaces.size() == 8, game + " hexagonal prism keeps its side count");
    for ( const auto& point : level.sectors.at(3).vertices )
        check(std::abs(point.x) < 0.44 && std::abs(point.y - 8.0) <= 0.50001
                && point.z >= 0 && point.z <= 1.00001, game + " transformed prism stays inside expected bounds");

    // A two-unit side in an NDY is not a 640-repeat surface. Test both
    // axes, including the two caps that inherit the original mapping.
    for ( const auto& wall : level.sectors.at(1).surfaces )
    {
        const auto& first = wall.texVertices.at(0);
        double span = 0;
        for ( const auto& v : wall.texVertices )
            span = std::max({ span, std::abs(double(v.u - first.u)), std::abs(double(v.v - first.v)) });
        check(std::abs(span - (indy ? 2.0 : 640.0)) < 0.001, game + " extrusion maps new faces in project units");
        check(!indy || wall.tex == 3, "Indy extruded walls use NDY texture mode");
    }
    const auto joined = root / ("joined-" + game + ext);
    apply(root, rooms, joined, surfacePair("adjoinSurfaces", 1, face(level.sectors[1], -1.0),
        2, face(level.sectors[2], 1.0)));
    const auto after = sed::assets::loadFromJKL(joined);
    const auto& portal = after.sectors.at(1).surfaces.at(face(level.sectors[1], -1.0)).adjoin;
    check(portal && portal->sector == 2
            && after.sectors.at(2).surfaces.at(portal->surface).adjoin.has_value()
            && after.sectors.at(2).surfaces.at(portal->surface).adjoin->sector == 1,
        game + " complete-boundary adjoin is reciprocal after export");

    const auto native = root / ("build-" + game + ".sed");
    const auto edited = root / ("rooms-" + game + ".sed");
    const auto exported = root / ("roundtrip-" + game + ext);
    (void)sed_agent::runCommand("convert", { source.string(), native.string() });
    apply(root, native, edited, build);
    (void)sed_agent::runCommand("convert", { edited.string(), exported.string() });
    check(sed_agent::readFileBytes(exported) == sed_agent::readFileBytes(rooms),
        game + " geometry edits agree through the native and direct paths");
}

void missionThings(const fs::path& root, const bool indy)
{
    const std::string game = indy ? "ijim" : "droidworks";
    const std::string ext = indy ? ".ndy" : ".jkl";
    const auto starter = root / ("pose-base-" + game + ext);
    (void)sed_agent::runCommand("new", { starter.string(), game });
    auto level = sed::assets::loadFromJKL(starter);
    check(!indy || level.sectors[0].tint.isZero(), "Indy starter uses the engine's untinted defaults");
    sed::ThingTemplate proto{};
    proto.name = "testplayer";
    proto.parent = "none";
    proto.values.push_back(sed::deserializeTplValue("type", "ghost"));
    level.templates.push_back(proto);
    // The DroidWorks starter already supplies a walkplayer in slot 0.
    level.things.clear();
    auto& actor = level.newThing();
    actor.templateName = proto.name;
    actor.name = "start";
    actor.sector = 0;
    const auto source = root / ("pose-src-" + game + ext);
    writeText(source, sed::assets::buildJklExport(level).text);
    const auto moved = root / ("pose-" + game + ext);
    const std::string edit =
        R"({"op":"addBox","center":[4,0,0],"halfSize":1},)"
        R"({"op":"setThingPosition","thing":0,"sector":1,"position":[4,0,0]},)"
        R"({"op":"setThingOrientation","thing":0,"orientation":[0,90,0]},)"
        R"({"op":"translateThings","things":[0],"delta":[0,0.25,0]})";
    const auto plan = apply(root, source, moved, edit);
    const auto rowNumber = [](const sed_agent::Json& row, const char* name)
    {
        const auto* value = row.find(name);
        return value && value->type == sed_agent::Json::Type::Number ? value->number : -1.0;
    };
    const auto* changes = plan.find("missionPlacement");
    const auto* examples = changes ? changes->find("examples") : nullptr;
    check(changes && rowNumber(*changes, "movedBetweenSectors") == 1 && rowNumber(*changes, "noRoute") == 1
        && rowNumber(*changes, "notChecked") == 0 && examples && examples->array.size() == 1
        && rowNumber(examples->array[0], "thing") == 0 && rowNumber(examples->array[0], "fromSector") == 0
        && rowNumber(examples->array[0], "toSector") == 1 && examples->array[0].find("code")
        && examples->array[0].find("code")->str == "missionNoPortalRoute",
        game + " reports a disconnected placement without blocking it");
    const auto result = sed::assets::loadFromJKL(moved);
    const auto& spot = result.things.at(0);
    check(spot.sector == 1 && spot.x == 4.0 && spot.y == 0.25 && spot.z == 0.0,
        game + " mission placement updates the position and sector");
    check(spot.yaw == 90.0 && spot.pch == 0.0 && spot.rol == 0.0,
        game + " mission placement updates the requested orientation");
    check(spot.name == "start" && spot.templateName == proto.name,
        game + " mission placement keeps the name and template");
    check(!indy || result.sectors[1].tint.isZero(), "a new Indy room is untinted");
    expectRefusal(root, moved, R"({"op":"setThingPosition","thing":0,"sector":0,"position":[4,0,0]})",
        "entityPositionOutsideSector");
    expectRefusal(root, moved, R"({"op":"setThingPosition","thing":0,"sector":1,"position":[5,0,0]})",
        "entityPositionOutsideSector");
    const auto native = root / ("pose-src-" + game + ".sed");
    const auto changed = root / ("pose-out-" + game + ".sed");
    const auto exported = root / ("pose-out-" + game + ext);
    (void)sed_agent::runCommand("convert", { source.string(), native.string() });
    const auto nativePlan = apply(root, native, changed, edit);
    const auto* warning = nativePlan.find("missionPlacement");
    check(warning && rowNumber(*warning, "noRoute") == 1,
        game + " reports a disconnected placement even through a native project");
    (void)sed_agent::runCommand("convert", { changed.string(), exported.string() });
    check(sed_agent::readFileBytes(moved) == sed_agent::readFileBytes(exported),
        "mission placement via SED and direct export agrees");

    const auto door = face(level.sectors[0], -1.0);
    const auto joined = root / ("pose-joined-" + game + ext);
    const auto through = apply(root, source, joined,
        R"({"op":"extrudeSurface","sector":0,"surface":)" + std::to_string(door)
        + R"(,"distance":2},{"op":"translateThings","things":[0],"delta":[2,0,0]})");
    const auto* route = through.find("missionPlacement");
    check(route && rowNumber(*route, "movedBetweenSectors") == 1 && rowNumber(*route, "noRoute") == 0
        && rowNumber(*route, "notChecked") == 0, game + " uses exported adjoins when checking a translation");
    const auto restored = apply(root, source, root / ("restored-" + game + ext),
        edit + R"(,{"op":"setThingPosition","thing":0,"sector":0,"position":[0,0,0]})");
    check(!restored.find("missionPlacement"), game + " ignores temporary visits to a disconnected sector");
}

void missionAppendBindings(const fs::path& root, const bool indy)
{
    const std::string game = indy ? "ijim" : "droidworks";
    const std::string ext = indy ? ".ndy" : ".jkl";
    const auto base = root / ("bind-" + game + ext);
    (void)sed_agent::runCommand("new", { base.string(), game });
    const auto starter = sed::assets::loadFromJKL(base);
    const std::string add = R"({"op":"addBox","center":[4,0,0],"halfSize":1})";

    auto irregular = starter;
    irregular.sectors[0].vertices[0].x += 0.05;
    const auto remote = root / ("distant-" + game + ext);
    writeText(remote, sed::assets::buildJklExport(irregular).text);
    const auto appended = root / ("appended-" + game + ext);
    apply(root, remote, appended, add);
    const auto preserved = sed::assets::loadFromJKL(appended);
    check(preserved.sectors.size() == 2 && preserved.sectors[0].vertices[0].x
            == sed::assets::loadFromJKL(remote).sectors[0].vertices[0].x,
        "disjoint additions preserve imported nonplanar distant faces");
    expectRefusal(root, remote, R"({"op":"addBox","center":[0,0,0],"halfSize":1})", "basicGeometryUnsupported");

    auto level = starter;
    auto& cog = level.newCog();
    cog.name = "test_binding.cog";
    sed::CogValue value{};
    value.name = "param0";
    value.cogType = sed::CogType::unk;
    value.type = sed::ValueType::str;
    value.stringValue = "1";
    cog.values.push_back(value);
    const auto script = root / ("typed-" + game + ext);
    writeText(script, sed::assets::buildJklExport(level).text);
    expectRefusal(root, script, add, "basicGeometryReferenceCapture");
    for ( const std::string kind : { "sector", "surface" } )
    {
        const auto archive = root / (game + kind + ".gob");
        const auto payload = sed::assets::buildGobBytes({
            { indy ? "cog/test_binding.cog" : "mission/cog/test_binding.cog",
                "symbols\n" + kind + " target\nend\ncode\nend\n" } });
        writeText(archive, payload);
        const auto patch = root / (game + kind + ".json");
        writeText(patch, "{\"operations\":[" + add + "],\"resourceArchives\":[{\"path\":"
            + sed_agent::toJsonString(sed_agent::Json::makeString(archive.string()))
            + ",\"sha256\":\"" + sed_agent::sha256Hex(payload) + "\"}]}");
        try
        {
            const auto plan = sed_agent::runCommand("plan", { script.string(), patch.string() });
            check(kind == "surface", "a newly valid typed sector target must still be refused");
            const auto* hash = plan.find("outputSha256");
            if (!hash)
                throw std::runtime_error("missing plan hash");
            const auto out = root / (game + kind + "-out" + ext);
            (void)sed_agent::runCommand("apply", { script.string(), patch.string(), out.string(), hash->str });
            const auto saved = sed::assets::loadFromJKL(out);
            check(saved.sectors.size() == 2 && saved.cogs.at(0).values.at(0).asString() == "1",
                "an existing surface reference stays bound when adding sector 1");
        }
        catch (const sed_agent::AgentError& error)
        {
            check(kind == "sector" && error.errorCode == "basicGeometryReferenceCapture",
                "mounted " + kind + " binding failed: " + error.errorCode + " " + error.message);
        }
    }
}

void indyVisibility(const fs::path& root)
{
    const auto starter = root / "visibility-base.ndy";
    const auto source = root / "visibility.ndy";
    (void)sed_agent::runCommand("new", { starter.string(), "ijim" });
    const auto bytes = sed_agent::readFileBytes(starter);
    const std::string pvs = "\r\nSECTION: pVs\r\nPVS size: 4\r\n0x01020304\r\n0x0\r\n";
    writeText(source, bytes + pvs);
    const std::string add = R"({"op":"addBox","center":[4,0,0],"halfSize":1})";
    const std::string remove = R"({"op":"removeIndyPvs"})";
    expectRefusal(root, source, add, "basicGeometryUnknownState");
    expectRefusal(root, starter, remove, "indyPvsUnavailable");
    const auto droid = root / "no-visibility.jkl";
    (void)sed_agent::runCommand("new", { droid.string(), "droidworks" });
    expectRefusal(root, droid, remove, "indyPvsUnavailable");

    const auto duplicate = root / "visibility-duplicates.ndy";
    writeText(duplicate, bytes + pvs + pvs);
    expectRefusal(root, duplicate, remove, "indyPvsUnavailable");
    expectRefusal(root, source, remove + "," + remove, "indyPvsUnavailable");

    const auto direct = root / "visibility-out.ndy";
    const auto plan = apply(root, source, direct, remove + "," + add);
    const auto* reports = plan.find("editReports");
    check(reports && reports->array.size() == 1 && reports->array[0].find("removedBytes")
            && reports->array[0].find("removedBytes")->number == double(pvs.size() - 2),
        "Indy PVS removal reports the section length in original bytes");
    const auto result = sed::assets::loadFromJKL(direct);
    check(result.sectors.size() == 2 && result.retainedJklUnknownSections.empty()
            && sed_agent::readFileBytes(direct).find("0x01020304") == std::string::npos,
        "Indy direct edit drops the requested PVS before changing topology");
    const auto native = root / "visibility.sed";
    const auto changed = root / "visibility-out.sed";
    const auto exported = root / "visibility-export.ndy";
    (void)sed_agent::runCommand("convert", { source.string(), native.string() });
    apply(root, native, changed, remove + "," + add);
    (void)sed_agent::runCommand("convert", { changed.string(), exported.string() });
    check(sed_agent::readFileBytes(direct) == sed_agent::readFileBytes(exported),
        "Indy native export cannot restore the discarded PVS from the source extension");
    const auto opaque = root / "visibility-extra.ndy";
    const auto stripped = root / "visibility-extra-out.ndy";
    writeText(opaque, bytes + pvs + "END\r\nSECTION: CUSTOM\r\nretain this\r\nEND\r\n");
    expectRefusal(root, opaque, remove + "," + add, "basicGeometryUnknownState");
    apply(root, opaque, stripped, remove);
    check(sed_agent::readFileBytes(stripped).find("retain this") != std::string::npos
            && sed::assets::loadFromJKL(stripped).retainedJklUnknownSections.size() == 1,
        "Indy visibility removal leaves unrelated opaque records intact");
}

void runTests(const fs::path& root)
{
    for ( const bool indy : { false, true } )
    {
        try
        {
            missionSurfaceEdits(root, indy);
            missionGeometry(root, indy);
            if ( indy ) indyVisibility(root);
            for (const auto exercise : { missionAppendBindings, missionThings })
            {
                try
                {
                    exercise(root, indy);
                }
                catch ( const sed_agent::AgentError& error )
                {
                    check(false, (indy ? "Indy: " : "DroidWorks: ") + error.message);
                }
            }
        }
        catch ( const sed_agent::AgentError& error )
        {
            check(false, (indy ? "Indy: " : "DroidWorks: ") + error.message);
        }
    }
    inspectSharedPickupTemplates(root);
    const auto starter = root / "starter.jkl";
    (void)sed_agent::runCommand("new", { starter.string(), "mots" });
    try
    {
        connectedRooms(root, starter);
    }
    catch ( const sed_agent::AgentError& error )
    {
        check(false, "connected-room recipe: " + error.message);
    }
    try
    {
        stitchConnected(root, starter);
        addPrism(root, starter);
    }
    catch ( const sed_agent::AgentError& error )
    {
        check(false, "stitchConnected/addPrism: " + error.message);
    }
    try
    {
        unlitPlayerStart(root, starter);
    }
    catch ( const sed_agent::AgentError& error )
    {
        check(false, "unlit start and fall damage: " + error.message);
    }
    const auto jk = root / "mots-copy-source.jkl";
    (void)sed_agent::runCommand("new", {jk.string(), "jk"});
    const auto output = root / "mots-copy-output.jkl";
    const auto lit = root / "mots-copy-lit.jkl";
    apply(root, jk, lit, R"({"op":"setVertexLight","sector":0,"vertex":0,"channel":"mono","value":0.375})");
    apply(root, lit, output, R"({"op":"makeMotsGeometryCopy"})");
    if ( fs::exists(output) )
    {
        sed::assets::JklLoadOptions target;
        target.projectType = sed::ProjectType::MOTS;
        const auto copy = sed::assets::loadFromJKL(output, target);
        check(copy.kind == sed::ProjectType::MOTS && copy.sectors.size() == 1
            && copy.things.empty() && copy.motsArchLighting.empty(),
            "MotS geometry copy keeps the room and starts with no ARCH data");
        bool foundLitCorner = false;
        for ( const auto& face : copy.sectors.at(0).surfaces )
        {
            for ( const auto& corner : face.texVertices )
            {
                const auto& c = corner.color;
                foundLitCorner |= c.a == 0.375f;
                check(c.r == c.a && c.g == c.a && c.b == c.a,
                    "MotS serialization round-trips neutral W/R/G/B corners");
            }
        }
        check(foundLitCorner, "MotS copy preserves a non-default authored scalar");
    }
    expectRefusal(root, starter, R"({"op":"makeMotsGeometryCopy"})", "motsGeometryCopySource");
    auto withThing = sed::assets::loadFromJKL(jk);
    auto& pickup = withThing.newThing();
    pickup.templateName = "fixture_pickup";
    sed::ThingTemplate pickupTemplate;
    pickupTemplate.name = "fixture_pickup";
    for ( const auto& [key, value] : {std::pair{"type", "item"}, std::pair{"cog", "pow_lightside.cog"}} )
    {
        sed::TplValue field;
        field.name = key;
        field.type = sed::ValueType::str;
        field.stringValue = value;
        pickupTemplate.values.push_back(field);
    }
    withThing.templates.push_back(pickupTemplate);
    pickup.sector = 0;
    const auto jkGameplay = root / "mots-copy-gameplay.sed";
    const auto bytes = sed::assets::saveToSedBytes(withThing);
    writeText(jkGameplay, std::string(reinterpret_cast<const char*>(bytes.data()), bytes.size()));
    const auto review = sed_agent::runCommand("inspect", {jkGameplay.string(), "--mots-pickups"});
    const auto* placements = review.find("placements");
    check(placements && placements->array.size() == 1
        && placements->array.front().find("targetTemplate")
        && placements->array.front().find("targetTemplate")->str == "darkside"
        && placements->array.front().find("targetVerified")
        && !placements->array.front().find("targetVerified")->boolean,
        "read-only review identifies the known Surge candidate without certifying its target");
    check(sed_agent::readFileBytes(jkGameplay).size() == bytes.size(),
        "read-only review does not rewrite the source snapshot");
    expectRefusal(root, jkGameplay, R"({"op":"makeMotsGeometryCopy"})", "motsGeometryCopyGameplayUnmapped");
    const auto jkUnknown = root / "mots-copy-unknown.jkl";
    writeText(jkUnknown, sed_agent::readFileBytes(jk) + "\nSection: FUTURE_GEOMETRY\nslots 0 1 2\nend\n");
    expectRefusal(root, jkUnknown, R"({"op":"makeMotsGeometryCopy"})", "basicGeometryUnknownState");
    expectRefusal(root, jk, R"({"op":"makeMotsGeometryCopy"},{"op":"makeMotsGeometryCopy"})",
        "motsGeometryCopyStandalone");
    expectRefusal(root, starter, R"({"op":"addBox","center":[0,0,0],"halfSize":[1,1,1]})", "basicGeometryOverlap");
    expectRefusal(root, starter, R"({"op":"addBox","center":[4,0,0],"halfSize":[1,0,1]})", "basicOperationInvalid");
    expectRefusal(root, starter, R"({"op":"registerMaterial","name":"../bad.mat"})", "basicOperationInvalid");
    expectRefusal(root, starter, R"({"op":"registerMaterial","name":"SCAFFOLD.MAT"})", "basicOperationInvalid");
    expectRefusal(root, starter, R"({"op":"setSurfaceMaterial","sector":0,"surface":0,"materialIndex":99})", "basicOperationInvalid");
    expectRefusal(root, starter, R"({"op":"setSurfaceUv","sector":0,"surface":0,"uv":[[0,0]]})", "basicOperationInvalid");
    expectRefusal(root, starter, R"({"op":"setSurfaceRenderModes","sector":0,"surface":0,"geometryMode":5,"lightMode":3,"textureMode":1})", "basicOperationInvalid");
    expectRefusal(root, starter, R"({"op":"setVertexLight","sector":0,"vertex":0,"channel":"alpha","value":0.5})", "basicOperationInvalid");
    expectRefusal(root, starter, R"({"op":"registerColormap","name":"valid.cmp","ignored":true})", "basicOperationInvalid");
    expectRefusal(root, starter, R"({"op":"adjoinSurfaces","sector":0,"surface":0,"otherSector":0,"otherSurface":1})", "basicGeometryUnsupported");
    const auto unknown = root / "unknown.jkl";
    writeText(unknown, sed_agent::readFileBytes(starter) + "\nSection: FUTURE_GEOMETRY\nslots 0 1 2\nend\n");
    expectRefusal(root, unknown, R"({"op":"addBox","center":[4,0,0],"halfSize":[1,1,1]})", "basicGeometryUnknownState");
    try
    {
        translateSectors(root, starter);
        scaleAndRotateSectors(root, starter);
        adjoinedMatesFollowTransforms(root, starter);
        remainingBoundaries(root, starter);
        futureGeometryReferences(root, starter);
        opaqueGeometryRecipes(root, starter);
        conformSeams(root, starter);
        connectSurfaces(root, starter);
        deleteSectors(root, starter);
        carveSurfaceRect(root, starter);
        mirrorFloor(root, starter);
        parityOperations(root, starter);
        snapCorners(root, starter);
        remapAxis(root, starter);
        ramp(root, starter);
    }
    catch ( const sed_agent::AgentError& error )
    {
        check(false, "remaining geometry boundaries: " + error.message);
    }
}
} // namespace

int main()
{
    const auto root = fs::temp_directory_path() / ("red-basic-operations-"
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
    std::cout << "basic operation failures=" << failures << '\n';
    return failures == 0 ? 0 : 1;
}
