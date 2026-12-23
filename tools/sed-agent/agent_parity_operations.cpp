#include "agent_parity_operations.hpp"

#include "agent_workspace.hpp"
#include "agent_topology_identity.hpp"
#include "utf8_path.hpp"

#include "sed/assets/3do.hpp"
#include "sed/geometry.hpp"
#include "sed/level.hpp"
#include "sed/level/cog_logical_bindings.hpp"
#include "sed/level/csg_sectors.hpp"
#include "sed/level/geometry_accelerators.hpp"
#include "sed/level/lighting_layers.hpp"
#include "sed/level/ray_lighting.hpp"
#include "sed/level/linked_prefabs.hpp"
#include "sed/level/architectural_relief.hpp"
#include "sed/level/shadow_cuts.hpp"
#include "sed/level/terrain_water_tools.hpp"
#include "sed/level/workspace_sets.hpp"
#include "sed/level/arch_authoring.hpp"
#include "sed/level/edit.hpp"
#include "sed/level/geometry.hpp"
#include "sed/level/merge.hpp"
#include "sed/level/outdoor_windows.hpp"
#include "sed/level/recipe_requests.hpp"
#include "sed/level/recipes.hpp"
#include "sed/level/shared_openings.hpp"
#include "sed/level/spatial_selection.hpp"
#include "sed/level/surface_flag_repair.hpp"
#include "sed/level/thing.hpp"
#include "sed/level/transform.hpp"
#include "sed/level/workbench.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

namespace sed_agent
{
namespace
{
constexpr std::size_t kSelectionLimit = 4096;

[[noreturn]] void invalid(const std::string& message)
{
    throw AgentError{ kExitUsage, message, "parityOperationInvalid" };
}

[[noreturn]] void refuse(const std::string& code, const std::string& message)
{
    throw AgentError{ kExitRefusal, message, code };
}

void fields(const Json& operation, const std::initializer_list<std::string_view> allowed)
{
    for ( const auto& [name, value] : operation.object )
    {
        (void)value;
        if ( std::find(allowed.begin(), allowed.end(), name) == allowed.end() )
        {
            invalid("Unknown field '" + name + "'");
        }
    }
}

const Json& field(const Json& operation, const std::string_view name, const Json::Type type)
{
    const auto* value = operation.find(name);
    if ( !value || value->type != type )
    {
        invalid("Field '" + std::string(name) + "' is missing or has the wrong type");
    }
    return *value;
}

std::int32_t indexValue(const Json& value, const std::string_view name, const std::size_t count)
{
    if ( value.type != Json::Type::Number || !std::isfinite(value.number) || value.number < 0
        || std::floor(value.number) != value.number || value.number >= static_cast<double>(count) )
    {
        invalid("'" + std::string(name) + "' must address an existing record");
    }
    return static_cast<std::int32_t>(value.number);
}

double bounded(const Json& value, const double minimum, const double maximum, const std::string_view name)
{
    if ( value.type != Json::Type::Number || !std::isfinite(value.number) || value.number < minimum || value.number > maximum )
    {
        invalid("'" + std::string(name) + "' must be a finite number within " + std::to_string(minimum) + ".."
            + std::to_string(maximum));
    }
    return value.number;
}

// A non-empty list of distinct indices into a table of `count` records.
std::vector<std::int32_t> indexList(const Json& operation, const std::string_view name, const std::size_t count)
{
    const auto& list = field(operation, name, Json::Type::Array).array;
    if ( list.empty() || list.size() > kSelectionLimit )
    {
        invalid("'" + std::string(name) + "' must list 1.." + std::to_string(kSelectionLimit) + " records");
    }
    std::vector<std::int32_t> result;
    std::set<std::int32_t> seen;
    for ( const Json& value : list )
    {
        const auto i = indexValue(value, name, count);
        if ( !seen.insert(i).second )
        {
            invalid("'" + std::string(name) + "' must name each record once");
        }
        result.push_back(i);
    }
    return result;
}

std::vector<sed::SurfaceRef> surfaceList(const sed::Level& level, const Json& operation)
{
    const auto& list = field(operation, "surfaces", Json::Type::Array).array;
    if ( list.empty() || list.size() > kSelectionLimit )
    {
        invalid("'surfaces' must list 1.." + std::to_string(kSelectionLimit) + " [sector, surface] pairs");
    }
    std::vector<sed::SurfaceRef> result;
    std::set<std::pair<std::int32_t, std::int32_t>> seen;
    for ( const Json& pair : list )
    {
        if ( pair.type != Json::Type::Array || pair.array.size() != 2 )
        {
            invalid("'surfaces' entries must be [sector, surface]");
        }
        const auto sector = indexValue(pair.array[0], "surfaces sector", level.sectors.size());
        const auto surface = indexValue(pair.array[1], "surfaces surface",
            level.sectors[static_cast<std::size_t>(sector)].surfaces.size());
        if ( !seen.insert({ sector, surface }).second )
        {
            invalid("'surfaces' must name each surface once");
        }
        result.push_back({ sector, surface });
    }
    return result;
}

// A light value: one number (all channels, as JK stores it) or [r, g, b].
sed::ColorF lightValue(const Json& value, const std::string_view name, const double maximum)
{
    if ( value.type == Json::Type::Number )
    {
        const auto v = static_cast<float>(bounded(value, 0.0, maximum, name));
        return sed::ColorF{ v, v, v };
    }
    if ( value.type != Json::Type::Array || value.array.size() != 3 )
    {
        invalid("'" + std::string(name) + "' must be a number or [r, g, b]");
    }
    return sed::ColorF{ static_cast<float>(bounded(value.array[0], 0.0, maximum, name)),
        static_cast<float>(bounded(value.array[1], 0.0, maximum, name)),
        static_cast<float>(bounded(value.array[2], 0.0, maximum, name)) };
}

std::string resourceName(const Json& value, const std::string_view name)
{
    if ( value.type != Json::Type::String || value.str.size() > 63 )
    {
        invalid("'" + std::string(name) + "' must be a file name of at most 63 characters");
    }
    for ( const char c : value.str )
    {
        if ( c <= ' ' || c == '"' || c == '/' || c == '\\' || static_cast<unsigned char>(c) > 126 )
        {
            invalid("'" + std::string(name) + "' must be a plain file name without spaces or paths");
        }
    }
    return value.str;
}

Json numbers(const std::vector<std::int32_t>& values)
{
    Json list = Json::makeArray();
    for ( const auto v : values ) list.array.push_back(Json::makeNumber(static_cast<double>(v)));
    return list;
}

void requireEditableKind(const sed::Level& level, const std::string& name)
{
    if ( level.kind != sed::ProjectType::JKDF2 && level.kind != sed::ProjectType::MOTS )
    {
        refuse("parityOperationUnsupported", name + " currently supports JK and MotS projects");
    }
}

Json deleteRecords(sed::Level& level, const Json& operation, const std::string& name)
{
    const bool things = name == "deleteThings";
    const bool lights = name == "deleteLights";
    const char* listName = things ? "things" : lights ? "lights" : "cogs";
    fields(operation, { "op", listName });
    const std::size_t count = things ? level.things.size() : lights ? level.lights.size() : level.cogs.size();
    auto doomed = indexList(operation, listName, count);
    std::size_t referencesCleared = 0;
    if ( things )
    {
        for ( const auto t : doomed )
        {
            if ( level.things[static_cast<std::size_t>(t)].archLightingIndex >= 0 )
            {
                refuse("parityThingHasArchitecture", "Thing " + std::to_string(t)
                    + " carries MotS architectural lighting; clearThingArchitecture first");
            }
        }
    }
    // References the core clears to -1: COG values pointing at a deleted record.
    for ( const auto& cog : level.cogs )
    {
        for ( const auto& value : cog.values )
        {
            const bool thingRef = things && value.type == sed::ValueType::ptr && value.cogType == sed::CogType::thing;
            const bool cogRef = !things && !lights && value.type == sed::ValueType::integer && value.cogType == sed::CogType::cog;
            if ( (thingRef || cogRef) && std::find(doomed.begin(), doomed.end(), value.intValue) != doomed.end() )
            {
                ++referencesCleared;
            }
        }
    }
    std::sort(doomed.begin(), doomed.end(), std::greater<>());
    for ( const auto i : doomed )
    {
        const bool ok = things ? sed::level::levelDeleteThing(level, i)
            : lights ? sed::level::levelDeleteLight(level, i) : sed::level::levelDeleteCog(level, i);
        if ( !ok )
        {
            refuse("parityOperationUnsupported", "The shared core could not delete " + std::string(listName) + " "
                + std::to_string(i));
        }
    }
    Json report = Json::makeObject();
    report.set("deleted", Json::makeNumber(static_cast<double>(doomed.size())));
    if ( !lights )
    {
        report.set("cogReferencesCleared", Json::makeNumber(static_cast<double>(referencesCleared)));
    }
    return report;
}

Json setSectorProperties(sed::Level& level, const Json& operation)
{
    fields(operation, { "op", "sectors", "extraLight", "tint", "sound", "soundVolume" });
    const auto sectors = indexList(operation, "sectors", level.sectors.size());
    const Json* extra = operation.find("extraLight");
    const Json* tint = operation.find("tint");
    const Json* sound = operation.find("sound");
    const Json* volume = operation.find("soundVolume");
    if ( !extra && !tint && !sound && !volume )
    {
        invalid("setSectorProperties needs at least one of extraLight, tint, sound, soundVolume");
    }
    std::optional<sed::ColorF> extraValue, tintValue;
    std::optional<std::string> soundValue;
    std::optional<double> volumeValue;
    if ( extra ) extraValue = lightValue(*extra, "extraLight", 1.0);
    if ( tint ) tintValue = lightValue(*tint, "tint", 1.0);
    if ( sound ) soundValue = sound->type == Json::Type::String && sound->str.empty() ? std::string{} : resourceName(*sound, "sound");
    if ( volume ) volumeValue = bounded(*volume, 0.0, 1.0, "soundVolume");
    for ( const auto s : sectors )
    {
        auto& sector = level.sectors[static_cast<std::size_t>(s)];
        if ( extraValue )
        {
            sector.extraLight.r = extraValue->r;
            sector.extraLight.g = extraValue->g;
            sector.extraLight.b = extraValue->b;
        }
        if ( tintValue )
        {
            sector.tint.r = tintValue->r;
            sector.tint.g = tintValue->g;
            sector.tint.b = tintValue->b;
        }
        if ( soundValue ) sector.sound = *soundValue;
        if ( volumeValue ) sector.soundVolume = *volumeValue;
    }
    Json report = Json::makeObject();
    report.set("sectors", numbers(sectors));
    return report;
}

Json setSurfaceProperties(sed::Level& level, const Json& operation)
{
    fields(operation, { "op", "surfaces", "extraLight", "uvScale" });
    const auto surfaces = surfaceList(level, operation);
    const Json* extra = operation.find("extraLight");
    const Json* scale = operation.find("uvScale");
    if ( !extra && !scale )
    {
        invalid("setSurfaceProperties needs extraLight or uvScale");
    }
    std::optional<sed::ColorF> extraValue;
    std::optional<std::array<float, 2>> scaleValue;
    if ( extra ) extraValue = lightValue(*extra, "extraLight", 1.0);
    if ( scale )
    {
        if ( scale->type != Json::Type::Array || scale->array.size() != 2 )
        {
            invalid("'uvScale' must be [u, v]");
        }
        scaleValue = std::array<float, 2>{ static_cast<float>(bounded(scale->array[0], 0.001, 1000.0, "uvScale")),
            static_cast<float>(bounded(scale->array[1], 0.001, 1000.0, "uvScale")) };
    }
    for ( const auto ref : surfaces )
    {
        auto& surface = level.sectors[static_cast<std::size_t>(ref.sector)].surfaces[static_cast<std::size_t>(ref.surface)];
        if ( extraValue )
        {
            surface.extraLight.r = extraValue->r;
            surface.extraLight.g = extraValue->g;
            surface.extraLight.b = extraValue->b;
        }
        if ( scaleValue )
        {
            surface.uScale = (*scaleValue)[0];
            surface.vScale = (*scaleValue)[1];
        }
    }
    Json report = Json::makeObject();
    report.set("surfaces", Json::makeNumber(static_cast<double>(surfaces.size())));
    return report;
}

// Unadjoining leaves both faces solid walls. A side that was an undrawn or
// material-less portal would become a hole in the world (the core falls back
// to dflt.mat, which the level may not even list), so each such side takes
// materialIndex, drawn textured and lit, as deleteSectors seals a face.
Json unadjoinSurfaces(sed::Level& level, const Json& operation)
{
    fields(operation, { "op", "surfaces", "materialIndex" });
    const auto surfaces = surfaceList(level, operation);
    std::optional<std::int32_t> material;
    if ( const Json* value = operation.find("materialIndex") )
    {
        material = indexValue(*value, "materialIndex", level.materials.size());
    }
    std::vector<sed::SurfaceRef> needsWall;
    for ( const auto ref : surfaces )
    {
        const auto& surface = level.sectors[static_cast<std::size_t>(ref.sector)].surfaces[static_cast<std::size_t>(ref.surface)];
        if ( !surface.adjoin )
        {
            refuse("parityNotAdjoined", "Surface " + std::to_string(ref.sector) + ":" + std::to_string(ref.surface)
                + " is not a portal");
        }
        // Closing the far face that several windows share closes every one of them.
        std::vector<sed::SurfaceRef> sides{ ref, *surface.adjoin };
        if ( sed::level::surfaceIsClosedBack(surface) && sed::level::openingStandsAlone(level, ref) )
        {
            sides = sed::level::levelOpeningsOnto(level, ref);
            sides.push_back(ref);
        }
        else if ( sed::level::openingStandsAlone(level, ref) )
        {
            sides = { ref };
        }
        for ( const sed::SurfaceRef side : sides )
        {
            if ( side.sector < 0 || static_cast<std::size_t>(side.sector) >= level.sectors.size() || side.surface < 0
                || static_cast<std::size_t>(side.surface) >= level.sectors[static_cast<std::size_t>(side.sector)].surfaces.size() )
            {
                continue;
            }
            const auto& face = level.sectors[static_cast<std::size_t>(side.sector)].surfaces[static_cast<std::size_t>(side.surface)];
            if ( face.material.empty() || face.geo == 0 )
            {
                needsWall.push_back(side);
            }
        }
    }
    if ( !needsWall.empty() && !material )
    {
        refuse("parityUnadjoinNeedsMaterial", "Surface " + std::to_string(needsWall.front().sector) + ":"
            + std::to_string(needsWall.front().surface) + " would be a wall with no drawn material; give materialIndex");
    }
    for ( const auto ref : surfaces )
    {
        if ( level.sectors[static_cast<std::size_t>(ref.sector)].surfaces[static_cast<std::size_t>(ref.surface)].adjoin
            && !sed::level::levelUnadjoinSurface(level, ref) )
        {
            refuse("parityOperationUnsupported", "The shared core could not unadjoin the surface");
        }
    }
    Json sealed = Json::makeArray();
    for ( const auto ref : needsWall )
    {
        auto& face = level.sectors[static_cast<std::size_t>(ref.sector)].surfaces[static_cast<std::size_t>(ref.surface)];
        face.material = level.materials[static_cast<std::size_t>(*material)];
        face.nMat = *material;
        face.geo = 4;
        face.light = 3;
        face.tex = 1;
        face.surfaceFlags |= sed::SF_Collision;
        Json row = Json::makeArray();
        row.array = { Json::makeNumber(ref.sector), Json::makeNumber(ref.surface) };
        sealed.array.push_back(std::move(row));
    }
    Json report = Json::makeObject();
    report.set("unadjoined", Json::makeNumber(static_cast<double>(surfaces.size())));
    report.set("sealedFaces", std::move(sealed));
    return report;
}

Json makeUnderwater(sed::Level& level, const Json& operation)
{
    fields(operation, { "op", "sectors", "tint", "sound", "soundVolume", "waterSurfaces", "waterMaterialIndex" });
    const auto sectors = indexList(operation, "sectors", level.sectors.size());
    sed::level::UnderwaterSettings settings{};
    if ( const Json* tint = operation.find("tint") )
    {
        const auto c = lightValue(*tint, "tint", 1.0);
        settings.tint = sed::ColorF{ c.r, c.g, c.b, settings.tint.a };
    }
    if ( const Json* sound = operation.find("sound") ) settings.sound = resourceName(*sound, "sound");
    if ( const Json* volume = operation.find("soundVolume") ) settings.soundVolume = bounded(*volume, 0.0, 1.0, "soundVolume");
    if ( const Json* water = operation.find("waterSurfaces") )
    {
        if ( water->type != Json::Type::Bool ) invalid("'waterSurfaces' must be a boolean");
        settings.configureWaterSurfaces = water->boolean;
    }
    if ( const Json* materialIndex = operation.find("waterMaterialIndex") )
    {
        settings.waterSurfaceMaterial = level.materials[static_cast<std::size_t>(
            indexValue(*materialIndex, "waterMaterialIndex", level.materials.size()))];
    }
    const auto result = sed::level::levelMakeUnderwaterSectors(level, sectors, settings);
    Json report = Json::makeObject();
    report.set("sectors", Json::makeNumber(static_cast<double>(result.sectors)));
    report.set("boundarySurfaces", Json::makeNumber(static_cast<double>(result.boundarySurfaces)));
    return report;
}

Json placeSectorLights(sed::Level& level, const Json& operation)
{
    fields(operation, { "op", "sectors", "intensity" });
    const auto sectors = indexList(operation, "sectors", level.sectors.size());
    const double intensity = bounded(field(operation, "intensity", Json::Type::Number), 0.01, 1000.0, "intensity");
    const auto lights = sed::level::levelPlaceSectorLights(level, sectors, intensity);
    Json report = Json::makeObject();
    report.set("lights", numbers(lights));
    report.set("skippedSectors", Json::makeNumber(static_cast<double>(sectors.size() - lights.size())));
    return report;
}

Json removeRedundantVertices(sed::Level& level, const Json& operation)
{
    fields(operation, { "op", "sectors" });
    const auto sectors = indexList(operation, "sectors", level.sectors.size());
    const auto result = sed::level::levelRemoveRedundantVertices(level, sectors);
    Json report = Json::makeObject();
    report.set("mergedDuplicates", Json::makeNumber(static_cast<double>(result.mergedDuplicates)));
    report.set("removedUnused", Json::makeNumber(static_cast<double>(result.removedUnused)));
    report.set("removedCollinear", Json::makeNumber(static_cast<double>(result.removedCollinear)));
    report.set("skippedSectors", Json::makeNumber(static_cast<double>(result.skippedSectors)));
    return report;
}

// Rooms built from a formula beside rooms read from a file miss their rounded
// corners by a few billionths, and a portal needs coincident boundaries.
Json snapCorners(sed::Level& level, const Json& operation)
{
    fields(operation, { "op", "sectors", "tolerance", "toSectors" });
    const auto sectors = indexList(operation, "sectors", level.sectors.size());
    double tolerance = 1e-6;
    if ( const auto* value = operation.find("tolerance") )
    {
        if ( value->type != Json::Type::Number || !std::isfinite(value->number) || !(value->number > 0.0)
            || value->number > 0.01 )
        {
            invalid("'tolerance' must be a number above 0 and at most 0.01");
        }
        tolerance = value->number;
    }
    std::vector<std::int32_t> references;
    if ( operation.find("toSectors") )
    {
        references = indexList(operation, "toSectors", level.sectors.size());
        for ( const auto reference : references )
        {
            if ( std::find(sectors.begin(), sectors.end(), reference) != sectors.end() )
            {
                invalid("'toSectors' must not name a sector that 'sectors' moves");
            }
        }
    }
    const auto result = sed::level::levelSnapCorners(level, sectors, tolerance, references);
    using Status = sed::level::CornerSnapResult::Status;
    const std::string where = "Sector " + std::to_string(result.sector);
    switch ( result.status )
    {
    case Status::Done:
        break;
    case Status::InvalidSelection:
        invalid("snapCorners needs existing sectors, each named once");
    case Status::Ambiguous:
        refuse("paritySnapAmbiguous", where + " vertex " + std::to_string(result.vertex)
            + " has two different corners of other rooms within the tolerance, or shares a coordinate value with a "
              "corner that snaps elsewhere; lower 'tolerance' or name the rooms to snap to in 'toSectors'");
    case Status::GeometryRefused:
        refuse("paritySnapGeometry", result.surface >= 0
            ? where + " surface " + std::to_string(result.surface) + " would stop being a simple planar convex face"
            : where + " would stop being convex");
    case Status::AdjoinBroken:
        refuse("paritySnapAdjoin", where + " surface " + std::to_string(result.surface)
            + " is a portal that would no longer meet its other side; snap both rooms together or unadjoin it first");
    }
    Json report = Json::makeObject();
    report.set("moved", Json::makeNumber(static_cast<double>(result.moved)));
    report.set("followed", Json::makeNumber(static_cast<double>(result.followed)));
    report.set("coincident", Json::makeNumber(static_cast<double>(result.coincident)));
    report.set("untouched", Json::makeNumber(static_cast<double>(result.untouched)));
    report.set("maxDistance", Json::makeNumber(result.maxDistance));
    report.set("tolerance", Json::makeNumber(tolerance));
    report.set("movedSectors", numbers(result.movedSectors));
    return report;
}

// A hall's storeys made taller in one step, or a ramp made longer: knots along an axis say where
// each place goes, and what lies between two knots stretches evenly. Lumen Cistern's galleries
// were raised to twice their height this way, with the masonry keeping its block size.
Json remapAxis(sed::Level& level, const Json& operation)
{
    fields(operation, { "op", "sectors", "axis", "knots", "keepTextureScale" });
    const auto sectors = indexList(operation, "sectors", level.sectors.size());
    sed::TVector axis{ 0.0, 0.0, 1.0 };
    if ( const auto* value = operation.find("axis") )
    {
        if ( value->type != Json::Type::Array || value->array.size() != 3 )
        {
            invalid("'axis' must be [x, y, z]");
        }
        axis = { bounded(value->array[0], -1000000.0, 1000000.0, "axis"),
            bounded(value->array[1], -1000000.0, 1000000.0, "axis"),
            bounded(value->array[2], -1000000.0, 1000000.0, "axis") };
        if ( !(axis.Length() > 1e-12) )
        {
            invalid("'axis' must be a nonzero direction");
        }
    }
    const auto& knotList = field(operation, "knots", Json::Type::Array).array;
    if ( knotList.size() < 2 || knotList.size() > 64 )
    {
        invalid("'knots' must list 2 to 64 [from, to] pairs");
    }
    std::vector<sed::level::AxisKnot> knots;
    for ( const Json& entry : knotList )
    {
        if ( entry.type != Json::Type::Array || entry.array.size() != 2 )
        {
            invalid("each knot must be [from, to]");
        }
        knots.push_back({ bounded(entry.array[0], -1000000.0, 1000000.0, "knots"),
            bounded(entry.array[1], -1000000.0, 1000000.0, "knots") });
        if ( knots.size() > 1 && (!(knots.back().from > knots[knots.size() - 2].from)
                || !(knots.back().to > knots[knots.size() - 2].to)) )
        {
            invalid("knots must rise: each 'from' above the one before it, and each 'to' above the one before it");
        }
    }
    bool keepTextureScale = true;
    if ( const auto* value = operation.find("keepTextureScale") )
    {
        if ( value->type != Json::Type::Bool )
        {
            invalid("'keepTextureScale' must be a boolean");
        }
        keepTextureScale = value->boolean;
    }
    const auto result = sed::level::levelRemapAxis(level, sectors, axis, knots, keepTextureScale);
    using Status = sed::level::AxisRemapResult::Status;
    const std::string where = "Sector " + std::to_string(result.sector);
    switch ( result.status )
    {
    case Status::Done:
        break;
    case Status::InvalidSelection:
        invalid("remapAxis needs existing sectors, each named once");
    case Status::InvalidAxis:
        invalid("'axis' must be a finite nonzero direction");
    case Status::InvalidKnots:
        invalid("remapAxis needs at least two finite knots that rise in both 'from' and 'to'");
    case Status::GeometryRefused:
        refuse("parityRemapGeometry", result.surface >= 0
            ? where + " surface " + std::to_string(result.surface) + " would stop being a simple planar convex face: "
                "a sloped face with a corner between its ends bends where a knot crosses it. Put the knot where no "
                "such face crosses, or leave that room out and reshape it on its own"
            : where + " would stop being convex");
    case Status::AdjoinBroken:
        refuse("parityRemapAdjoin", where + " surface " + std::to_string(result.surface)
            + " is a portal that would no longer meet its other side; name the room on its other side too, or "
              "unadjoin it first");
    }
    Json report = Json::makeObject();
    report.set("movedCorners", Json::makeNumber(static_cast<double>(result.movedCorners)));
    report.set("unchangedCorners", Json::makeNumber(static_cast<double>(result.unchangedCorners)));
    report.set("retexturedFaces", Json::makeNumber(static_cast<double>(result.retexturedFaces)));
    report.set("maxForward", Json::makeNumber(result.maxForward));
    report.set("maxBackward", Json::makeNumber(result.maxBackward));
    report.set("keepTextureScale", Json::makeBool(keepTextureScale));
    report.set("movedSectors", numbers(result.movedSectors));
    report.set("note", Json::makeString("Things and lights keep their positions; move them with translateThings, "
        "setThingPosition and translateLights, and bake the lighting again."));
    return report;
}


// ------------------------------------------------------------------------------------------- second batch

constexpr double kCoordinateLimit = 1000000.0;

sed::TVector vec3(const Json& operation, const std::string_view name, const bool nonzero = false)
{
    const auto& list = field(operation, name, Json::Type::Array).array;
    if ( list.size() != 3 )
    {
        invalid("'" + std::string(name) + "' must be [x, y, z]");
    }
    const sed::TVector v{ bounded(list[0], -kCoordinateLimit, kCoordinateLimit, name),
        bounded(list[1], -kCoordinateLimit, kCoordinateLimit, name),
        bounded(list[2], -kCoordinateLimit, kCoordinateLimit, name) };
    if ( nonzero && !(v.Length() > 1e-12) )
    {
        invalid("'" + std::string(name) + "' must be a nonzero vector");
    }
    return v;
}

sed::SurfaceRef surfaceRef(const sed::Level& level, const Json& operation, const char* sectorName,
    const char* surfaceName)
{
    const auto sector = indexValue(field(operation, sectorName, Json::Type::Number), sectorName, level.sectors.size());
    const auto surface = indexValue(field(operation, surfaceName, Json::Type::Number), surfaceName,
        level.sectors[static_cast<std::size_t>(sector)].surfaces.size());
    return { sector, surface };
}

bool optionalBool(const Json& operation, const std::string_view name, const bool fallback)
{
    const auto* value = operation.find(name);
    if ( !value ) return fallback;
    if ( value->type != Json::Type::Bool )
    {
        invalid("'" + std::string(name) + "' must be a boolean");
    }
    return value->boolean;
}

// Operations that renumber surfaces or sectors refuse once COGs are placed,
// like the cleaves: a COG initializer may address a surface or sector by number.
void requireNoCogs(const sed::Level& level, const std::string& name)
{
    if ( !level.cogs.empty() )
    {
        refuse("parityCogBindings", name + " renumbers surfaces or sectors that placed COG initializers may address; "
            "do it before placing COGs or use the editor");
    }
}

Json surfaceRows(const std::vector<sed::SurfaceRef>& refs)
{
    Json list = Json::makeArray();
    for ( const auto& ref : refs )
    {
        Json pair = Json::makeArray();
        pair.array.push_back(Json::makeNumber(static_cast<double>(ref.sector)));
        pair.array.push_back(Json::makeNumber(static_cast<double>(ref.surface)));
        list.array.push_back(std::move(pair));
    }
    return list;
}

Json flipSurfaces(sed::Level& level, const Json& operation)
{
    fields(operation, { "op", "surfaces" });
    const auto surfaces = surfaceList(level, operation);
    sed::level::levelFlipSurfaces(level, surfaces);
    Json report = Json::makeObject();
    report.set("surfaces", Json::makeNumber(static_cast<double>(surfaces.size())));
    return report;
}

Json mirrorSectors(sed::Level& level, const Json& operation)
{
    fields(operation, { "op", "sectors", "normal", "point" });
    const auto sectors = indexList(operation, "sectors", level.sectors.size());
    const auto normal = vec3(operation, "normal", true).Normalized();
    const auto point = vec3(operation, "point");
    if ( !sed::level::levelFlipSectorsOverPlaneChecked(level, sectors, normal, point.x, point.y, point.z) )
    {
        refuse("parityTransformRefused", "The shared core refused to mirror these sectors over that plane");
    }
    Json report = Json::makeObject();
    report.set("sectors", numbers(sectors));
    return report;
}

Json duplicateSector(sed::Level& level, const Json& operation)
{
    fields(operation, { "op", "sector", "offset" });
    const auto sector = indexValue(field(operation, "sector", Json::Type::Number), "sector", level.sectors.size());
    const auto offset = vec3(operation, "offset");
    auto input = sectorIdentity(level, sector);
    const std::int32_t copy = sed::level::levelDuplicateSector(level, sector, 0.0, 0.0, 0.0,
        sed::TVector{ 1, 0, 0 }, sed::TVector{ 0, 1, 0 }, sed::TVector{ 0, 0, 1 }, offset.x, offset.y, offset.z);
    if ( copy < 0 )
    {
        refuse("parityTransformRefused", "The shared core refused to duplicate the sector");
    }
    Json report = Json::makeObject();
    report.set("sector", Json::makeNumber(static_cast<double>(sector)));
    report.set("newSector", Json::makeNumber(static_cast<double>(copy)));
    report.set("sectorLineage", sectorLineage("duplicate", sectorIdentities({input}),
        sectorIdentities({sectorIdentity(level, sector), sectorIdentity(level, copy)})));
    return report;
}

Json surfacePair(sed::Level& level, const Json& operation, const std::string& name)
{
    fields(operation, { "op", "sector", "surface", "otherSector", "otherSurface" });
    const auto first = surfaceRef(level, operation, "sector", "surface");
    const auto second = surfaceRef(level, operation, "otherSector", "otherSurface");
    if ( first == second )
    {
        invalid(name + " needs two different surfaces");
    }
    const bool done = name == "fitAndAdjoin" ? sed::level::levelFitAndAdjoinSurfaces(level, first, second)
                                            : sed::level::levelStitchSurfaces(level, first, second);
    if ( !done )
    {
        refuse(name == "fitAndAdjoin" ? "parityFitRefused" : "parityStitchRefused",
            name == "fitAndAdjoin"
                ? "The faces cannot be fitted and adjoined: the moved sector must stay planar and convex, and no moved "
                  "corner may belong to another adjoined surface"
                : "The target face cannot take the source face's texture mapping across their shared edge");
    }
    Json report = Json::makeObject();
    report.set("surface", surfaceRows({ first }).array[0]);
    report.set("otherSurface", surfaceRows({ second }).array[0]);
    return report;
}

// The editor's "Stitch UV Across Connected Selection": the reference face's mapping carried outward
// over the listed faces along shared edges. It refuses a run that leaves a listed face behind,
// because a face nobody stitched keeps a mapping that no longer matches its neighbours and looks
// like a success; allowPartial takes the faces that can be reached and reports the rest.
Json stitchConnected(sed::Level& level, const Json& operation)
{
    fields(operation, { "op", "reference", "surfaces", "allowPartial" });
    const Json& pair = field(operation, "reference", Json::Type::Array);
    if ( pair.array.size() != 2 )
    {
        invalid("'reference' must be [sector, surface]");
    }
    const auto sector = indexValue(pair.array[0], "reference sector", level.sectors.size());
    const sed::SurfaceRef reference{ sector, indexValue(pair.array[1], "reference surface",
        level.sectors[static_cast<std::size_t>(sector)].surfaces.size()) };
    const auto surfaces = surfaceList(level, operation);
    const bool allowPartial = optionalBool(operation, "allowPartial", false);
    const auto result = sed::level::levelStitchConnectedSurfaces(level, reference, surfaces);
    const auto named = [](const std::vector<sed::SurfaceRef>& faces)
    {
        std::string text;
        for ( std::size_t i = 0; i < faces.size() && i < 8; ++i )
        {
            text += (i ? ", [" : "[") + std::to_string(faces[i].sector) + "," + std::to_string(faces[i].surface) + "]";
        }
        return faces.size() > 8 ? text + " and " + std::to_string(faces.size() - 8) + " more" : text;
    };
    if ( !allowPartial && !result.unreached.empty() )
    {
        refuse("stitchConnectedUnreached", std::to_string(result.unreached.size()) + " listed face(s) share no whole edge, "
            "directly or through other listed faces, with the reference: " + named(result.unreached)
            + ". List the faces between them, or pass allowPartial to stitch the ones that connect");
    }
    if ( !allowPartial && !result.refused.empty() )
    {
        refuse("stitchConnectedRefused", std::to_string(result.refused.size()) + " face(s) cannot take a neighbour's texture "
            "mapping: " + named(result.refused));
    }
    Json report = Json::makeObject();
    report.set("reference", surfaceRows({ reference }).array[0]);
    report.set("stitched", Json::makeNumber(static_cast<double>(result.stitched.size())));
    report.set("order", surfaceRows(result.stitched));
    report.set("unreached", surfaceRows(result.unreached));
    report.set("refused", surfaceRows(result.refused));
    return report;
}

Json surfaceAddress(const sed::SurfaceRef ref)
{
    Json address = Json::makeArray();
    address.array = {Json::makeNumber(ref.sector), Json::makeNumber(ref.surface)};
    return address;
}

Json mergeReferenceMap(const sed::level::SurfaceMergeReferenceMap& mapping)
{
    const auto alias = [](const sed::level::SurfaceMergeAlias& pair)
    {
        Json row = Json::makeObject();
        row.set("removed", surfaceAddress(pair.source));
        row.set("survivor", surfaceAddress(pair.survivor));
        row.set("removedGlobalBefore", Json::makeNumber(pair.sourceGlobal));
        row.set("survivorGlobalBefore", Json::makeNumber(pair.survivorGlobalBefore));
        row.set("survivorGlobalAfter", Json::makeNumber(pair.survivorGlobalAfter));
        return row;
    };
    Json steps = Json::makeArray();
    for (const auto& step : mapping.steps)
    {
        Json entry = Json::makeObject();
        entry.set("primary", alias(step.primary));
        if (step.reciprocal) entry.set("reciprocal", alias(*step.reciprocal));
        steps.array.push_back(std::move(entry));
    }
    Json bindings = Json::makeArray();
    for (const auto& binding : mapping.surfaceBindings)
    {
        Json row = Json::makeObject();
        row.set("cog", Json::makeNumber(static_cast<double>(binding.cog)));
        row.set("argument", Json::makeNumber(static_cast<double>(binding.argument)));
        row.set("oldSurface", surfaceAddress(binding.before));
        row.set("newSurface", surfaceAddress(binding.after));
        row.set("oldGlobal", Json::makeNumber(binding.globalBefore));
        row.set("newGlobal", Json::makeNumber(binding.globalAfter));
        row.set("addressChanged", Json::makeBool(binding.globalBefore != binding.globalAfter
            || binding.before.sector != binding.after.sector
            || binding.before.surface != binding.after.surface));
        bindings.array.push_back(std::move(row));
    }
    Json result = Json::makeObject();
    result.set("kind", Json::makeString("surfaceMergeV1"));
    result.set("steps", std::move(steps));
    result.set("surfaceCogBindings", std::move(bindings));
    return result;
}

Json mergeTopologyCounts(const sed::Level& level)
{
    std::size_t surfaces = 0;
    std::size_t adjoinedFaces = 0;
    for (const auto& sector : level.sectors)
    {
        surfaces += sector.surfaces.size();
        for (const auto& face : sector.surfaces)
            if (face.adjoin) ++adjoinedFaces;
    }
    Json counts = Json::makeObject();
    counts.set("sectors", Json::makeNumber(static_cast<double>(level.sectors.size())));
    counts.set("surfaces", Json::makeNumber(static_cast<double>(surfaces)));
    counts.set("adjoinedFaces", Json::makeNumber(static_cast<double>(adjoinedFaces)));
    return counts;
}

// A merged face keeps one set of render and light properties (the survivor's). When the faces it
// absorbed carried different ones, those values are gone from the level: Lumen stage W merged a wall
// at 0.2 extra light with a former doorway at 0 and lost the wall's light without a word. Replays the
// merge steps over the faces' original properties and names, for each final face, every property one
// of its pieces had that the result does not.
Json mergedPropertyLosses(const sed::Level& before, const sed::Level& after,
    const sed::level::SurfaceMergeReferenceMap& mapping)
{
    struct Piece
    {
        std::vector<const sed::Surface*> members;
    };
    std::map<std::int32_t, std::vector<Piece>> sectors;
    const auto pieces = [&](const std::int32_t sector) -> std::vector<Piece>&
    {
        auto [entry, inserted] = sectors.try_emplace(sector);
        if ( inserted )
        {
            for ( const auto& face : before.sectors[static_cast<std::size_t>(sector)].surfaces )
            {
                entry->second.push_back({ { &face } });
            }
        }
        return entry->second;
    };
    const auto absorb = [&](const sed::level::SurfaceMergeAlias& alias)
    {
        auto& faces = pieces(alias.survivor.sector);
        const auto keep = static_cast<std::size_t>(alias.survivor.surface);
        const auto drop = static_cast<std::size_t>(alias.source.surface);
        if ( alias.source.sector != alias.survivor.sector || keep >= faces.size() || drop >= faces.size() || keep == drop )
        {
            return false;
        }
        auto& members = faces[keep].members;
        members.insert(members.end(), faces[drop].members.begin(), faces[drop].members.end());
        faces.erase(faces.begin() + static_cast<std::ptrdiff_t>(drop));
        return true;
    };
    for ( const auto& step : mapping.steps )
    {
        if ( !absorb(step.primary) || (step.reciprocal && !absorb(*step.reciprocal)) )
        {
            return Json::makeArray(); // a step this replay cannot follow: claim nothing
        }
    }
    const auto mean = [](const sed::ColorF& c) { return (static_cast<double>(c.r) + c.g + c.b) / 3.0; };
    Json losses = Json::makeArray();
    for ( const auto& [sector, faces] : sectors )
    {
        const auto& result = after.sectors[static_cast<std::size_t>(sector)].surfaces;
        if ( faces.size() != result.size() )
        {
            return Json::makeArray();
        }
        for ( std::size_t i = 0; i < faces.size(); ++i )
        {
            if ( faces[i].members.size() < 2 )
            {
                continue;
            }
            const auto& kept = result[i];
            Json fields = Json::makeArray();
            const auto note = [&](const char* field, Json value, Json dropped)
            {
                Json row = Json::makeObject();
                row.set("field", Json::makeString(field));
                row.set("kept", std::move(value));
                row.set("dropped", std::move(dropped));
                fields.array.push_back(std::move(row));
            };
            Json extra = Json::makeArray(), material = Json::makeArray(), flags = Json::makeArray(), modes = Json::makeArray();
            for ( const auto* piece : faces[i].members )
            {
                if ( piece->extraLight != kept.extraLight ) extra.array.push_back(Json::makeNumber(mean(piece->extraLight)));
                if ( piece->material != kept.material ) material.array.push_back(Json::makeString(piece->material));
                if ( piece->surfaceFlags != kept.surfaceFlags || piece->faceFlags != kept.faceFlags )
                {
                    Json pair = Json::makeArray();
                    pair.array = { Json::makeNumber(static_cast<double>(static_cast<std::uint32_t>(piece->surfaceFlags))),
                        Json::makeNumber(static_cast<double>(piece->faceFlags)) };
                    flags.array.push_back(std::move(pair));
                }
                if ( piece->geo != kept.geo || piece->light != kept.light || piece->tex != kept.tex )
                {
                    Json triple = Json::makeArray();
                    triple.array = { Json::makeNumber(piece->geo), Json::makeNumber(piece->light), Json::makeNumber(piece->tex) };
                    modes.array.push_back(std::move(triple));
                }
            }
            if ( !extra.array.empty() ) note("extraLight", Json::makeNumber(mean(kept.extraLight)), std::move(extra));
            if ( !material.array.empty() ) note("material", Json::makeString(kept.material), std::move(material));
            if ( !flags.array.empty() )
            {
                Json pair = Json::makeArray();
                pair.array = { Json::makeNumber(static_cast<double>(static_cast<std::uint32_t>(kept.surfaceFlags))),
                    Json::makeNumber(static_cast<double>(kept.faceFlags)) };
                note("surfaceFlags,faceFlags", std::move(pair), std::move(flags));
            }
            if ( !modes.array.empty() )
            {
                Json triple = Json::makeArray();
                triple.array = { Json::makeNumber(kept.geo), Json::makeNumber(kept.light), Json::makeNumber(kept.tex) };
                note("geometryMode,lightMode,textureMode", std::move(triple), std::move(modes));
            }
            if ( fields.array.empty() )
            {
                continue;
            }
            Json row = Json::makeObject();
            row.set("surface", surfaceAddress({ sector, static_cast<std::int32_t>(i) }));
            row.set("pieces", Json::makeNumber(static_cast<double>(faces[i].members.size())));
            row.set("fields", std::move(fields));
            losses.array.push_back(std::move(row));
        }
    }
    return losses;
}

Json mergeSurfaces(sed::Level& level, const Json& operation)
{
    fields(operation, { "op", "surfaces" });
    const auto surfaces = surfaceList(level, operation);
    std::string blocker;
    const sed::Level original = level;
    Json before = mergeTopologyCounts(level);
    sed::level::SurfaceMergeReferenceMap mapping;
    const auto result = sed::level::levelMergeSelectedSurfaces(level, surfaces,
        sed::level::SurfaceMergePolicy::keepSurvivorMapping, {}, mapping, &blocker);
    if (!blocker.empty()) refuse("parityOpaqueSurfaceReference", blocker);
    if ( !result || result->mergeCount == 0 )
    {
        refuse("parityMergeRefused", "No two of these faces share an edge in one sector and can merge into one convex face");
    }
    Json report = Json::makeObject();
    report.set("merges", Json::makeNumber(static_cast<double>(result->mergeCount)));
    report.set("surfaces", surfaceRows(result->selection));
    Json topology = Json::makeObject();
    topology.set("before", std::move(before));
    topology.set("after", mergeTopologyCounts(level));
    topology.set("scriptCodeAnalyzed", Json::makeBool(false));
    report.set("topology", std::move(topology));
    report.set("referenceMap", mergeReferenceMap(mapping));
    // Always present, empty when the pieces agreed, so a caller can rely on the field.
    report.set("propertiesDropped", mergedPropertyLosses(original, level, mapping));
    return report;
}

Json mergeSectors(sed::Level& level, const Json& operation)
{
    fields(operation, { "op", "sector", "otherSector" });
    requireNoCogs(level, "mergeSectors");
    const auto sector = indexValue(field(operation, "sector", Json::Type::Number), "sector", level.sectors.size());
    const auto other = indexValue(field(operation, "otherSector", Json::Type::Number), "otherSector", level.sectors.size());
    if ( sector == other )
    {
        invalid("mergeSectors needs two different sectors");
    }
    auto inputs = sectorIdentities({sectorIdentity(level, sector), sectorIdentity(level, other)});
    const auto merged = sed::level::levelMergeSectors(level, sector, other);
    if ( !merged )
    {
        refuse("parityMergeRefused", "The sectors must be adjoined and merge into one closed convex sector");
    }
    Json report = Json::makeObject();
    report.set("sector", Json::makeNumber(static_cast<double>(*merged)));
    report.set("sectorLineage", sectorLineage("merge", std::move(inputs), sectorIdentities({sectorIdentity(level, *merged)})));
    return report;
}

Json subdivideSurfaces(sed::Level& level, const Json& operation)
{
    fields(operation, { "op", "surfaces" });
    requireNoCogs(level, "subdivideSurfaces");
    const auto surfaces = surfaceList(level, operation);
    const std::size_t done = sed::level::levelSubdivideSurfaces(level, surfaces);
    Json report = Json::makeObject();
    report.set("subdivided", Json::makeNumber(static_cast<double>(done)));
    report.set("skipped", Json::makeNumber(static_cast<double>(surfaces.size() - done)));
    return report;
}

std::map<std::int32_t, std::size_t> sectorIdCounts(const sed::Level& level)
{
    std::map<std::int32_t, std::size_t> counts;
    for ( const auto& sector : level.sectors ) ++counts[sector.id];
    return counts;
}

std::vector<std::array<double, 3>> receiverContour(const sed::Level& level, const sed::SurfaceRef ref)
{
    std::vector<std::array<double, 3>> corners;
    if ( ref.sector < 0 || static_cast<std::size_t>(ref.sector) >= level.sectors.size() ) return {};
    const auto& sector = level.sectors[ref.sector];
    if ( ref.surface < 0 || static_cast<std::size_t>(ref.surface) >= sector.surfaces.size() ) return {};
    const auto& indices = sector.surfaces[ref.surface].vertices;
    if ( indices.size() > 24 ) return {};
    for ( const auto index : indices )
    {
        if ( index < 0 || static_cast<std::size_t>(index) >= sector.vertices.size() ) return {};
        const auto& v = sector.vertices[index];
        corners.push_back({v.x, v.y, v.z});
    }
    return corners;
}

Json shadowCuts(sed::Level& level, const Json& operation, ReceiverPatchState& receivers,
    const std::size_t reportIndex)
{
    fields(operation, { "op", "mode", "lights", "surfaces", "maxEdge", "minPiece", "maxNewSurfaces", "maxDepth",
        "skipCogBoundSurfaces", "allowCogBindings" });
    sed::level::ShadowCutOptions options;
    bool allowCogBindings = false;
    if ( const auto* skip = operation.find("skipCogBoundSurfaces") )
    {
        if ( skip->type != Json::Type::Bool ) invalid("shadowCuts skipCogBoundSurfaces must be a boolean");
        options.skipCogBoundSurfaces = skip->boolean;
    }
    if ( const auto* allow = operation.find("allowCogBindings") )
    {
        if ( allow->type != Json::Type::Bool ) invalid("shadowCuts allowCogBindings must be a boolean");
        allowCogBindings = allow->boolean;
    }
    if ( !options.skipCogBoundSurfaces && !allowCogBindings )
    {
        requireNoCogs(level, "shadowCuts");
    }
    if ( const auto* mode = operation.find("mode") )
    {
        if ( mode->type != Json::Type::String
            || (mode->str != "shadowEdges" && mode->str != "sizeLimit" && mode->str != "selectedReceivers") )
        {
            invalid("shadowCuts mode is shadowEdges, sizeLimit or selectedReceivers");
        }
        options.mode = mode->str == "selectedReceivers" ? sed::level::ShadowCutMode::selectedReceivers
            : mode->str == "sizeLimit" ? sed::level::ShadowCutMode::sizeLimit : sed::level::ShadowCutMode::shadowEdges;
    }
    const bool selected = options.mode == sed::level::ShadowCutMode::selectedReceivers;
    if ( selected )
    {
        if ( operation.find("lights") || operation.find("minPiece") || operation.find("maxDepth") )
        {
            invalid("selectedReceivers takes surfaces, maxEdge and maxNewSurfaces; it does not follow lights");
        }
        options.surfaces = surfaceList(level, operation);
        if ( options.surfaces.size() > sed::level::kMaxSelectedLightReceivers )
        {
            invalid("selectedReceivers admits at most 256 surfaces");
        }
    }
    else if ( operation.find("surfaces") )
    {
        invalid("shadowCuts surfaces requires mode selectedReceivers");
    }
    if ( const auto* lights = operation.find("lights") )
    {
        if ( lights->type != Json::Type::Array || lights->array.empty() ) invalid("shadowCuts lights must be a non-empty array");
        for ( const Json& light : lights->array )
        {
            options.lights.push_back(static_cast<std::int32_t>(indexValue(light, "lights", level.lights.size())));
        }
    }
    if ( const auto* value = operation.find("maxEdge") ) options.maxEdge = bounded(*value, 0.001, 1000.0, "maxEdge");
    if ( const auto* value = operation.find("minPiece") ) options.minPiece = bounded(*value, 0.0, 10.0, "minPiece");
    if ( const auto* value = operation.find("maxNewSurfaces") )
    {
        const double count = bounded(*value, 0.0, 100000.0, "maxNewSurfaces");
        if ( selected && std::floor(count) != count ) invalid("maxNewSurfaces must be an integer");
        options.maxNewSurfaces = static_cast<std::int32_t>(count);
    }
    if ( const auto* value = operation.find("maxDepth") )
    {
        options.maxDepth = static_cast<std::int32_t>(bounded(*value, 0.0, 64.0, "maxDepth"));
    }
    const sed::level::ShadowCutResult result = sed::level::levelShadowCuts(level, options, receivers.budget);
    if ( result.refusal == "overBudget" )
    {
        refuse("shadowCutsOverBudget", "The cuts would add " + std::to_string(selected ? options.maxNewSurfaces + 1 : result.newSurfaces)
            + " surfaces or more, over maxNewSurfaces (" + std::to_string(options.maxNewSurfaces)
            + "); raise it, reduce the target scope, or use a larger maxEdge");
    }
    if ( selected && result.refusal == "receiverWorkLimit" )
        refuse("shadowCutsReceiverWorkLimit", "Receiver refinement exceeded its cumulative geometry work budget; reduce the selection or increase maxEdge");
    if ( selected && result.refusal == "badReceiver" )
        refuse("shadowCutsReceiverUnsupported", "Select valid non-adjoined Gouraud world faces (light mode 3, geometry 3 or 4) with a named material; blank/none materials, sky and explicit translucency are unsupported");
    if ( selected && result.refusal == "cornerLimit" )
        refuse("shadowCutsReceiverCornerLimit", "A required cut would exceed the 24-corner limit; use a larger maxEdge or prepare adjacent faces first");
    if ( selected && result.refusal == "receiverGeometry" )
        refuse("shadowCutsReceiverGeometry", "A required receiver cut failed geometry checks; no cuts were applied");
    if ( !result.ok ) invalid("shadowCuts options are out of range");
    Json report = Json::makeObject();
    report.set("mode", Json::makeString(selected ? "selectedReceivers"
        : options.mode == sed::level::ShadowCutMode::sizeLimit ? "sizeLimit" : "shadowEdges"));
    if ( selected )
    {
        report.set("receiverSurfaces", Json::makeNumber(static_cast<double>(options.surfaces.size())));
        auto& check = receivers.checks.emplace_back();
        check.reportIndex = reportIndex;
        check.maxEdge = options.maxEdge;
        const auto counts = sectorIdCounts(level);
        for ( const auto ref : result.receivers )
        {
            const auto ownerId = level.sectors[ref.sector].id;
            check.faces.push_back({ref, ownerId, counts.at(ownerId), receiverContour(level, ref)});
        }
    }
    report.set("plannedCuts", Json::makeNumber(result.plannedCuts));
    report.set("surfacesCut", Json::makeNumber(result.surfacesCut));
    report.set("newSurfaces", Json::makeNumber(result.newSurfaces));
    report.set("refusedCuts", Json::makeNumber(result.refusedCuts));
    report.set("cornerLimitSkips", Json::makeNumber(result.cornerLimitSkips));
    report.set("lightsOutside", Json::makeNumber(result.lightsOutside));
    report.set("walkTruncated", Json::makeBool(result.walkTruncated));
    report.set("pieces", surfaceRows(result.pieces));
    return report;
}

Json removeShadowCuts(sed::Level& level, const Json& operation)
{
    fields(operation, { "op", "sectors" });
    requireNoCogs(level, "removeShadowCuts");
    std::vector<std::int32_t> sectors;
    if ( const auto* list = operation.find("sectors") )
    {
        if ( list->type != Json::Type::Array || list->array.empty() ) invalid("removeShadowCuts sectors must be a non-empty array");
        for ( const Json& sector : list->array )
        {
            sectors.push_back(static_cast<std::int32_t>(indexValue(sector, "sectors", level.sectors.size())));
        }
    }
    const sed::level::ShadowCutRemoval removal = sed::level::levelRemoveShadowCuts(level, sectors);
    Json report = Json::makeObject();
    report.set("merges", Json::makeNumber(removal.merges));
    report.set("sectorsChanged", Json::makeNumber(removal.sectorsChanged));
    return report;
}

Json insetSurface(sed::Level& level, const Json& operation)
{
    fields(operation, { "op", "sector", "surface", "factor", "adjoinPair" });
    const auto ref = surfaceRef(level, operation, "sector", "surface");
    const double factor = bounded(field(operation, "factor", Json::Type::Number), 1e-6, 1.0 - 1e-6, "factor");
    const bool pair = optionalBool(operation, "adjoinPair", false);
    const bool done = pair ? sed::level::levelInsetAdjoinPair(level, ref, factor)
                           : sed::level::levelInsetSurface(level, ref, factor);
    if ( !done )
    {
        refuse("parityInsetRefused", pair
            ? "The adjoin pair cannot be inset: another adjoined face would change, or the two sides would stop matching"
            : "The face cannot be inset: it is adjoined (use adjoinPair), or the result would change another adjoined "
              "face or break planarity or convexity");
    }
    Json report = Json::makeObject();
    report.set("surface", surfaceRows({ ref }).array[0]);
    report.set("factor", Json::makeNumber(factor));
    return report;
}

Json planarizeSurfaces(sed::Level& level, const Json& operation)
{
    fields(operation, { "op", "surfaces" });
    const auto surfaces = surfaceList(level, operation);
    const auto result = sed::level::levelPlanarizeSurfaces(level, surfaces);
    Json report = Json::makeObject();
    report.set("changed", Json::makeBool(result.changed));
    report.set("stillNonPlanar", Json::makeNumber(static_cast<double>(result.stillNonPlanar)));
    return report;
}

Json repairSurfaces(sed::Level& level, const Json& operation)
{
    fields(operation, { "op", "surfaces", "solid", "passable" });
    const auto surfaces = surfaceList(level, operation);
    const bool solid = optionalBool(operation, "solid", true);
    const bool passable = optionalBool(operation, "passable", true);
    if ( !solid && !passable )
    {
        invalid("repairSurfaces needs solid, passable or both");
    }
    Json report = Json::makeObject();
    report.set("solidRepaired", Json::makeNumber(static_cast<double>(
        solid ? sed::level::levelFixSolidSurfaces(level, surfaces) : 0u)));
    report.set("passableRepaired", Json::makeNumber(static_cast<double>(
        passable ? sed::level::levelFixPassableAdjoins(level, surfaces) : 0u)));
    return report;
}

// After a rotation or a mirror each Thing must lie strictly inside exactly one sector, which becomes its sector.
void rehomeThings(sed::Level& level, const std::vector<std::int32_t>& things)
{
    for ( const std::int32_t index : things )
    {
        auto& thing = level.things[static_cast<std::size_t>(index)];
        const sed::TVector position{ thing.x, thing.y, thing.z };
        const auto selection = sed::level::selectSectorAtPoint(level, {}, position);
        if ( selection.match != sed::level::SpatialMatch::unique )
        {
            refuse("parityThingOutsideLevel", "Thing " + std::to_string(index)
                + " would not lie strictly inside exactly one sector after the transform");
        }
        thing.sector = selection.target.sector;
        if ( const auto problem = sed::level::validatePlacementPointInsideSector(level, position, thing.sector) )
        {
            refuse("parityThingOutsideLevel", problem->message);
        }
    }
}

std::vector<std::int32_t> movableThings(const sed::Level& level, const Json& operation)
{
    const auto things = indexList(operation, "things", level.things.size());
    for ( const std::int32_t index : things )
    {
        const auto& thing = level.things[static_cast<std::size_t>(index)];
        if ( thing.archLightingIndex >= 0
            || std::any_of(level.motsArchAuthoring.begin(), level.motsArchAuthoring.end(),
                [index](const auto& entry) { return entry.thingIndex == index; }) )
        {
            refuse("parityThingHasArchitecture", "Clear Thing " + std::to_string(index)
                + "'s ARCH binding before moving it");
        }
        if ( sed::level::thingCountFrames(thing) != 0 )
        {
            refuse("parityThingHasFrames", "Thing " + std::to_string(index)
                + " has path frames; move it with translateThings, which moves its frames too");
        }
    }
    return things;
}

Json rotateRecords(sed::Level& level, const Json& operation, const std::string& name)
{
    const bool things = name == "rotateThings";
    if ( things ) fields(operation, { "op", "things", "pivot", "angleDegrees", "axis", "orientation" });
    else fields(operation, { "op", "lights", "pivot", "angleDegrees", "axis" });
    const auto indices = things ? movableThings(level, operation) : indexList(operation, "lights", level.lights.size());
    const auto pivot = vec3(operation, "pivot");
    const double angle = bounded(field(operation, "angleDegrees", Json::Type::Number), -36000.0, 36000.0, "angleDegrees");
    const auto axis = operation.find("axis") ? vec3(operation, "axis", true).Normalized() : sed::TVector{ 0, 0, 1 };
    if ( things )
    {
        sed::level::levelRotateThings(level, indices, axis, pivot.x, pivot.y, pivot.z, angle,
            optionalBool(operation, "orientation", true));
        rehomeThings(level, indices);
    }
    else
    {
        sed::level::levelRotateLights(level, indices, axis, pivot.x, pivot.y, pivot.z, angle);
    }
    Json report = Json::makeObject();
    report.set(things ? "things" : "lights", numbers(indices));
    return report;
}

Json mirrorRecords(sed::Level& level, const Json& operation, const std::string& name)
{
    const bool things = name == "mirrorThings";
    fields(operation, { "op", things ? "things" : "lights", "normal", "point" });
    const auto indices = things ? movableThings(level, operation) : indexList(operation, "lights", level.lights.size());
    const auto normal = vec3(operation, "normal", true).Normalized();
    const auto point = vec3(operation, "point");
    if ( things )
    {
        sed::level::levelFlipThingsOverPlane(level, indices, normal, point.x, point.y, point.z);
        rehomeThings(level, indices);
    }
    else
    {
        sed::level::levelFlipLightsOverPlane(level, indices, normal, point.x, point.y, point.z);
    }
    Json report = Json::makeObject();
    report.set(things ? "things" : "lights", numbers(indices));
    return report;
}

Json ensureLogicalCogBindings(sed::Level& level, const Json& operation)
{
    fields(operation, { "op" });
    const std::size_t assigned = sed::level::levelEnsureCogLogicalBindings(level);
    Json report = Json::makeObject();
    report.set("assigned", Json::makeNumber(static_cast<double>(assigned)));
    report.set("bindings", Json::makeNumber(static_cast<double>(level.cogLogicalBindings.size())));
    return report;
}

Json setCogSplitPolicy(sed::Level& level, const Json& operation)
{
    fields(operation, { "op", "cog", "parameter", "policy" });
    const auto cog = indexValue(field(operation, "cog", Json::Type::Number), "cog", level.cogs.size());
    const auto param = static_cast<std::size_t>(indexValue(field(operation, "parameter", Json::Type::Number),
        "parameter", level.cogs[static_cast<std::size_t>(cog)].values.size()));
    const std::string& policyText = field(operation, "policy", Json::Type::String).str;
    sed::CogSplitPolicy policy = sed::CogSplitPolicy::Auto;
    if ( policyText == "auto" ) policy = sed::CogSplitPolicy::Auto;
    else if ( policyText == "protect" ) policy = sed::CogSplitPolicy::Protect;
    else if ( policyText == "fanOut" ) policy = sed::CogSplitPolicy::FanOut;
    else if ( policyText == "routerProxy" ) policy = sed::CogSplitPolicy::RouterProxy;
    else if ( policyText == "primaryOnly" ) policy = sed::CogSplitPolicy::PrimaryOnly;
    else invalid("policy must be auto, protect, fanOut, routerProxy or primaryOnly");
    if ( !sed::level::levelSetCogSplitPolicy(level, cog, param, policy) )
    {
        refuse("cogSplitPolicyTargetInvalid",
            "COG parameter does not reference a valid surface or sector");
    }
    Json report = Json::makeObject();
    report.set("cog", Json::makeNumber(static_cast<double>(cog)));
    report.set("parameter", Json::makeNumber(static_cast<double>(param)));
    report.set("policy", Json::makeString(policyText));
    return report;
}

Json setSpotlight(sed::Level& level, const Json& operation)
{
    fields(operation, { "op", "light", "direction", "innerConeDeg", "outerConeDeg", "clear" });
    const auto lightIdx = indexValue(field(operation, "light", Json::Type::Number), "light", level.lights.size());
    auto& light = level.lights[static_cast<std::size_t>(lightIdx)];
    const bool clear = optionalBool(operation, "clear", false);
    if ( clear )
    {
        light.spotDirection.reset();
    }
    else
    {
        const auto dir = vec3(operation, "direction", true).Normalized();
        const double inner = operation.find("innerConeDeg")
            ? bounded(*operation.find("innerConeDeg"), 0.0, 179.0, "innerConeDeg")
            : light.spotInnerConeDeg;
        const double outer = operation.find("outerConeDeg")
            ? bounded(*operation.find("outerConeDeg"), 0.1, 180.0, "outerConeDeg")
            : std::max(light.spotOuterConeDeg, inner + 1.0);
        if ( outer < inner )
        {
            invalid("outerConeDeg must be >= innerConeDeg");
        }
        light.spotDirection = dir;
        light.spotInnerConeDeg = inner;
        light.spotOuterConeDeg = outer;
    }
    Json report = Json::makeObject();
    report.set("light", Json::makeNumber(static_cast<double>(lightIdx)));
    report.set("spotlight", Json::makeBool(light.spotDirection.has_value()));
    return report;
}

Json setLightingAdjustment(sed::Level& level, const Json& operation)
{
    fields(operation, { "op", "sector", "surface", "corner", "rgb", "override" });
    const auto ref = surfaceRef(level, operation, "sector", "surface");
    const auto& surface = level.sectors[static_cast<std::size_t>(ref.sector)].surfaces[static_cast<std::size_t>(ref.surface)];
    const auto corner = indexValue(field(operation, "corner", Json::Type::Number), "corner", surface.vertices.size());
    const Json& rgbValue = operation.object.at("rgb");
    sed::ColorF rgb{};
    if ( rgbValue.type == Json::Type::Number )
    {
        const float v = static_cast<float>(bounded(rgbValue, -10.0, 10.0, "rgb"));
        rgb = sed::ColorF{ v, v, v, v };
    }
    else if ( rgbValue.type == Json::Type::Array && rgbValue.array.size() == 3 )
    {
        rgb.r = static_cast<float>(bounded(rgbValue.array[0], -10.0, 10.0, "rgb"));
        rgb.g = static_cast<float>(bounded(rgbValue.array[1], -10.0, 10.0, "rgb"));
        rgb.b = static_cast<float>(bounded(rgbValue.array[2], -10.0, 10.0, "rgb"));
        rgb.a = (rgb.r + rgb.g + rgb.b) / 3.0f;
    }
    else
    {
        invalid("'rgb' must be a number or [r, g, b]");
    }
    const bool overrideMode = optionalBool(operation, "override", false);
    if ( !sed::level::levelSetLightingAdjustment(level, ref, corner, rgb, overrideMode) )
    {
        refuse("lightingAdjustmentInvalid", "Could not record lighting adjustment for the target corner");
    }
    Json report = Json::makeObject();
    report.set("sector", Json::makeNumber(static_cast<double>(ref.sector)));
    report.set("surface", Json::makeNumber(static_cast<double>(ref.surface)));
    report.set("corner", Json::makeNumber(static_cast<double>(corner)));
    report.set("adjustments", Json::makeNumber(static_cast<double>(level.lightingAdjustments.size())));
    return report;
}

Json clearLightingAdjustments(sed::Level& level, const Json& operation)
{
    fields(operation, { "op", "sectors" });
    std::vector<std::int32_t> sectors;
    if ( operation.find("sectors") )
    {
        sectors = indexList(operation, "sectors", level.sectors.size());
    }
    const std::size_t removed = sed::level::levelClearLightingAdjustments(level, sectors);
    Json report = Json::makeObject();
    report.set("removed", Json::makeNumber(static_cast<double>(removed)));
    return report;
}

Json relightPartial(sed::Level& level, const Json& operation, const bool byLayers)
{
    fields(operation, { "op", byLayers ? "layers" : "surfaces", "transport", "raySamples", "rayBounces",
        "rayReflectivity", "intensity", "range", "bounceStrength", "bounceRange", "skyIntensity", "skyRange",
        "skyColor", "lightFloor", "lightCap", "angleShading", "waterAbsorption" });
    const bool reusedLastBake = level.lastLightingBake.has_value();
    sed::LastLightingBakeParameters params = level.lastLightingBake.value_or(sed::LastLightingBakeParameters{});
    if ( const auto* transport = operation.find("transport") )
    {
        if ( transport->type != Json::Type::String || (transport->str != "legacy" && transport->str != "ray") )
            invalid("transport must be 'legacy' or 'ray'");
        params.rayTransport = (transport->str == "ray");
    }
    params.angleShading = optionalBool(operation, "angleShading", params.angleShading);
    params.waterAbsorption = optionalBool(operation, "waterAbsorption", params.waterAbsorption);
    if ( const auto* v = operation.find("intensity") )
        params.emissiveIntensity = bounded(*v, 1e-6, 1000.0, "intensity");
    if ( const auto* v = operation.find("range") )
        params.emissiveRange = bounded(*v, 1e-6, 10000.0, "range");
    if ( const auto* v = operation.find("bounceStrength") )
        params.bounceStrength = bounded(*v, 0.0, 100.0, "bounceStrength");
    if ( const auto* v = operation.find("bounceRange") )
        params.bounceRange = bounded(*v, 1e-6, 10000.0, "bounceRange");
    if ( const auto* v = operation.find("skyIntensity") )
        params.skyIntensity = bounded(*v, 0.0, 1000.0, "skyIntensity");
    if ( const auto* v = operation.find("skyRange") )
        params.skyRange = bounded(*v, 1e-6, 10000.0, "skyRange");
    if ( const auto* v = operation.find("skyColor") )
        params.skyColor = lightValue(*v, "skyColor", 1.0);
    if ( const auto* v = operation.find("raySamples") )
    {
        const double n = bounded(*v, 1.0, static_cast<double>(sed::level::kRayLightingMaxSamples), "raySamples");
        if ( std::floor(n) != n ) invalid("raySamples must be an integer");
        params.raySamples = static_cast<std::uint32_t>(n);
    }
    if ( const auto* v = operation.find("rayBounces") )
    {
        const double n = bounded(*v, 0.0, static_cast<double>(sed::level::kRayLightingMaxBounces), "rayBounces");
        if ( std::floor(n) != n ) invalid("rayBounces must be an integer");
        params.rayBounces = static_cast<std::uint32_t>(n);
    }
    if ( const auto* v = operation.find("rayReflectivity") )
        params.rayReflectivity = bounded(*v, 0.0, 1.0, "rayReflectivity");
    if ( operation.find("lightFloor") || operation.find("lightCap") )
    {
        params.hasLightLimits = true;
        if ( const auto* v = operation.find("lightFloor") )
            params.lightFloor = bounded(*v, 0.0, 1.0, "lightFloor");
        if ( const auto* v = operation.find("lightCap") )
            params.lightCap = bounded(*v, 0.0, 1.0, "lightCap");
        if ( params.lightFloor > params.lightCap )
            invalid("relight requires 0 <= lightFloor <= lightCap <= 1");
    }

    std::size_t relit = 0;
    try
    {
        if ( byLayers )
        {
            const auto& rawLayers = field(operation, "layers", Json::Type::Array).array;
            if ( rawLayers.empty() || rawLayers.size() > kSelectionLimit )
                invalid("'layers' must list 1..4096 layer indices");
            std::vector<std::int32_t> layers;
            for ( const auto& v : rawLayers )
            {
                const double num = bounded(v, 0.0, 1000000.0, "layers");
                if ( std::floor(num) != num ) invalid("'layers' entries must be integers");
                layers.push_back(static_cast<std::int32_t>(num));
            }
            relit = sed::level::levelBakeLightingLayersWithProfile(level, layers, params);
        }
        else
        {
            const auto surfaces = surfaceList(level, operation);
            relit = sed::level::levelBakeLightingSelectedSurfacesWithProfile(level, surfaces, params);
        }
    }
    catch ( const std::exception& error )
    {
        refuse("relightFailed", error.what());
    }
    Json report = Json::makeObject();
    report.set("relit", Json::makeNumber(static_cast<double>(relit)));
    report.set("reusedLastBake", Json::makeBool(reusedLastBake));
    report.set("transport", Json::makeString(params.rayTransport ? "ray" : "legacy"));
    report.set("angleShading", Json::makeBool(params.angleShading));
    report.set("waterAbsorption", Json::makeBool(params.waterAbsorption));
    return report;
}

Json setEmissiveOverride(sed::Level& level, const Json& operation)
{
    fields(operation, { "op", "material", "enabled", "rgb", "intensity", "range", "remove" });
    const std::string material = resourceName(field(operation, "material", Json::Type::String), "material");
    const bool remove = optionalBool(operation, "remove", false);
    Json report = Json::makeObject();
    report.set("material", Json::makeString(material));
    if ( remove )
    {
        const bool removed = sed::level::levelRemoveEmissiveMaterialOverride(level, material);
        report.set("removed", Json::makeBool(removed));
        return report;
    }
    sed::EmissiveMaterialOverride entry{};
    entry.material = material;
    entry.enabled = optionalBool(operation, "enabled", true);
    if ( const auto* rgb = operation.find("rgb") )
    {
        entry.emission = lightValue(*rgb, "rgb", 1.0);
    }
    if ( const auto* intensity = operation.find("intensity") )
        entry.intensity = bounded(*intensity, 0.0, 100.0, "intensity");
    if ( const auto* range = operation.find("range") )
        entry.range = bounded(*range, 0.001, 1000.0, "range");
    if ( !sed::level::levelSetEmissiveMaterialOverride(level, entry) )
    {
        refuse("emissiveOverrideInvalid", "Could not store emissive material override");
    }
    report.set("enabled", Json::makeBool(entry.enabled));
    report.set("overrides", Json::makeNumber(static_cast<double>(level.emissiveMaterialOverrides.size())));
    return report;
}

Json setExtendedRgbLightingForJk(sed::Level& level, const Json& operation)
{
    fields(operation, { "op", "enabled" });
    const bool enabled = field(operation, "enabled", Json::Type::Bool).boolean;
    level.extendedRgbLightingForJk = enabled;
    Json report = Json::makeObject();
    report.set("enabled", Json::makeBool(enabled));
    return report;
}

Json registerLinkedPrefab(sed::Level& level, const Json& operation)
{
    fields(operation, { "op", "name", "sectors", "primarySector" });
    const std::string& name = field(operation, "name", Json::Type::String).str;
    if ( name.empty() || name.size() > 64 ) invalid("'name' must be 1..64 characters");
    const auto sectors = indexList(operation, "sectors", level.sectors.size());
    std::int32_t primary = -1;
    if ( const auto* p = operation.find("primarySector") )
    {
        primary = indexValue(*p, "primarySector", level.sectors.size());
    }
    const auto defId = sed::level::levelRegisterLinkedPrefab(level, name, sectors, primary);
    if ( !defId )
    {
        refuse("linkedPrefabRegisterFailed", "Could not register linked prefab from selected sectors");
    }
    Json report = Json::makeObject();
    report.set("definitionId", Json::makeString(*defId));
    report.set("definitions", Json::makeNumber(static_cast<double>(level.linkedPrefabDefinitions.size())));
    return report;
}

Json placeLinkedPrefab(sed::Level& level, const Json& operation)
{
    fields(operation, { "op", "definitionId", "origin", "rotation", "materialOverrides" });
    const std::string& defId = field(operation, "definitionId", Json::Type::String).str;
    const auto origin = vec3(operation, "origin");
    const auto rotation = operation.find("rotation") ? vec3(operation, "rotation") : sed::TVector{};
    std::vector<std::pair<std::string, std::string>> overrides;
    if ( const auto* list = operation.find("materialOverrides") )
    {
        if ( list->type != Json::Type::Array || list->array.size() > 256 )
            invalid("'materialOverrides' must be an array of at most 256 pairs");
        for ( const auto& item : list->array )
        {
            if ( !item.isObject() ) invalid("materialOverrides entries must be objects");
            overrides.emplace_back(
                resourceName(field(item, "from", Json::Type::String), "from"),
                resourceName(field(item, "to", Json::Type::String), "to"));
        }
    }
    const auto placed = sed::level::levelPlaceLinkedPrefabInstance(level, defId, origin, rotation, overrides);
    if ( !placed.ok )
    {
        refuse("linkedPrefabPlaceFailed", placed.error.empty() ? "Could not place linked prefab instance" : placed.error);
    }
    Json report = Json::makeObject();
    report.set("instanceId", Json::makeString(placed.instanceId));
    report.set("sectors", numbers(placed.sectorIndices));
    return report;
}

Json detachLinkedPrefab(sed::Level& level, const Json& operation)
{
    fields(operation, { "op", "instanceId" });
    const std::string& instanceId = field(operation, "instanceId", Json::Type::String).str;
    if ( !sed::level::levelDetachLinkedPrefabInstance(level, instanceId) )
    {
        refuse("linkedPrefabNotFound", "Linked prefab instance '" + instanceId + "' was not found");
    }
    Json report = Json::makeObject();
    report.set("instanceId", Json::makeString(instanceId));
    report.set("detached", Json::makeBool(true));
    return report;
}

Json compileCsgBrushes(sed::Level& level, const Json& operation)
{
    fields(operation, { "op", "brushes", "autoAdjoin" });
    const auto& rawBrushes = field(operation, "brushes", Json::Type::Array).array;
    if ( rawBrushes.empty() || rawBrushes.size() > 256 )
        invalid("'brushes' must contain 1..256 box brushes");
    std::vector<sed::level::CsgBrushBox> brushes;
    brushes.reserve(rawBrushes.size());
    for ( const auto& item : rawBrushes )
    {
        if ( !item.isObject() ) invalid("Each CSG brush must be an object");
        fields(item, { "op", "min", "max", "material", "logicalSectorId", "logicalFaceId" });
        sed::level::CsgBrushBox brush{};
        const std::string& opStr = field(item, "op", Json::Type::String).str;
        if ( opStr == "add" ) brush.op = sed::level::CsgBrushOp::Add;
        else if ( opStr == "subtract" ) brush.op = sed::level::CsgBrushOp::Subtract;
        else invalid("CSG brush op must be 'add' or 'subtract'");
        brush.minCorner = vec3(item, "min");
        brush.maxCorner = vec3(item, "max");
        if ( const auto* mat = item.find("material") )
            brush.material = resourceName(*mat, "material");
        if ( const auto* lsid = item.find("logicalSectorId") )
        {
            const double v = bounded(*lsid, 0.0, 9007199254740991.0, "logicalSectorId");
            if ( std::floor(v) != v ) invalid("logicalSectorId must be an integer");
            brush.logicalSectorId = static_cast<std::uint64_t>(v);
        }
        if ( const auto* lfid = item.find("logicalFaceId") )
        {
            const double v = bounded(*lfid, 0.0, 9007199254740991.0, "logicalFaceId");
            if ( std::floor(v) != v ) invalid("logicalFaceId must be an integer");
            brush.logicalFaceId = static_cast<std::uint64_t>(v);
        }
        brushes.push_back(std::move(brush));
    }
    const bool autoAdjoin = optionalBool(operation, "autoAdjoin", true);
    const auto result = sed::level::levelCompileCsgBrushes(level, brushes, autoAdjoin);
    if ( !result.ok )
    {
        refuse("csgCompileFailed", result.error.empty() ? "CSG brush compilation failed" : result.error);
    }
    Json report = Json::makeObject();
    report.set("createdSectors", numbers(result.createdSectors));
    report.set("adjoinsCreated", Json::makeNumber(static_cast<double>(result.adjoinsCreated)));
    return report;
}

Json importConvexMeshSector(sed::Level& level, const Json& operation)
{
    fields(operation, { "op", "modelFile", "meshIndex", "material", "autoAdjoin" });
    const std::string& modelPath = field(operation, "modelFile", Json::Type::String).str;
    if ( modelPath.empty() ) invalid("'modelFile' must be a non-empty path");
    const std::string bytes = readFileBytes(pathFromUtf8(modelPath), 16u * 1024u * 1024u);
    sed::assets::Model3do model;
    try
    {
        model = sed::assets::loadFrom3DO(
            std::as_bytes(std::span(bytes.data(), bytes.size())),
            { .lod = 0, .applyHierarchyTransforms = true });
    }
    catch ( const std::exception& e )
    {
        refuse("convexMeshLoadFailed", std::string("Cannot parse 3DO model: ") + e.what());
    }
    if ( model.meshes.empty() )
    {
        refuse("convexMeshEmpty", "3DO model contains no meshes");
    }
    std::size_t meshIndex = 0;
    if ( const auto* idx = operation.find("meshIndex") )
    {
        meshIndex = static_cast<std::size_t>(indexValue(*idx, "meshIndex", model.meshes.size()));
    }
    std::string material = "dflt.mat";
    if ( const auto* mat = operation.find("material") )
    {
        material = resourceName(*mat, "material");
    }
    const bool autoAdjoin = optionalBool(operation, "autoAdjoin", true);
    const auto built = sed::level::levelBuildSectorFromConvexMesh(level, model.meshes[meshIndex], material, autoAdjoin);
    if ( !built.ok )
    {
        refuse("convexMeshSectorRefused", built.error.empty() ? "Mesh cannot form a valid convex sector" : built.error);
    }
    Json report = Json::makeObject();
    report.set("sector", Json::makeNumber(static_cast<double>(built.sectorIndex)));
    report.set("adjoinsCreated", Json::makeNumber(static_cast<double>(built.adjoinsCreated)));
    return report;
}

Json upsertSelectionSet(sed::Level& level, const Json& operation)
{
    fields(operation, { "op", "name", "sectors", "surfaces", "things", "lights" });
    sed::SelectionSet set{};
    set.name = field(operation, "name", Json::Type::String).str;
    if ( set.name.empty() || set.name.size() > 64 ) invalid("'name' must be 1..64 characters");
    if ( const auto* s = operation.find("sectors"); s && !s->array.empty() )
        set.sectors = indexList(operation, "sectors", level.sectors.size());
    if ( const auto* f = operation.find("surfaces"); f && !f->array.empty() )
        set.surfaces = surfaceList(level, operation);
    if ( const auto* t = operation.find("things"); t && !t->array.empty() )
        set.things = indexList(operation, "things", level.things.size());
    if ( const auto* l = operation.find("lights"); l && !l->array.empty() )
        set.lights = indexList(operation, "lights", level.lights.size());
    if ( !sed::level::levelUpsertSelectionSet(level, set) )
    {
        refuse("selectionSetInvalid", "Could not store selection set");
    }
    Json report = Json::makeObject();
    report.set("name", Json::makeString(set.name));
    report.set("selectionSets", Json::makeNumber(static_cast<double>(level.selectionSets.size())));
    return report;
}

Json removeSelectionSet(sed::Level& level, const Json& operation)
{
    fields(operation, { "op", "name" });
    const std::string& name = field(operation, "name", Json::Type::String).str;
    const bool removed = sed::level::levelRemoveSelectionSet(level, name);
    Json report = Json::makeObject();
    report.set("name", Json::makeString(name));
    report.set("removed", Json::makeBool(removed));
    return report;
}

Json setEditorFlags(sed::Level& level, const Json& operation)
{
    fields(operation, { "op", "sectors", "things", "pinned", "ghost", "doNotExport" });
    if ( !operation.find("sectors") && !operation.find("things") )
        invalid("setEditorFlags requires 'sectors' and/or 'things'");
    std::uint32_t setMask = 0;
    std::uint32_t clearMask = 0;
    const auto applyFlag = [&](const char* key, const std::uint32_t bit)
    {
        if ( const auto* v = operation.find(key) )
        {
            if ( v->type != Json::Type::Bool ) invalid(std::string("'") + key + "' must be boolean");
            if ( v->boolean ) setMask |= bit;
            else clearMask |= bit;
        }
    };
    applyFlag("pinned", sed::EF_Pinned);
    applyFlag("ghost", sed::EF_Ghost);
    applyFlag("doNotExport", sed::EF_DoNotExport);
    if ( setMask == 0 && clearMask == 0 )
        invalid("setEditorFlags requires at least one of pinned, ghost, doNotExport");
    std::size_t updatedSectors = 0;
    std::size_t updatedThings = 0;
    if ( operation.find("sectors") )
    {
        const auto sectors = indexList(operation, "sectors", level.sectors.size());
        sed::level::levelSetSectorEditorFlags(level, sectors, setMask, clearMask);
        updatedSectors = sectors.size();
    }
    if ( operation.find("things") )
    {
        const auto things = indexList(operation, "things", level.things.size());
        sed::level::levelSetThingEditorFlags(level, things, setMask, clearMask);
        updatedThings = things.size();
    }
    Json report = Json::makeObject();
    report.set("sectorsUpdated", Json::makeNumber(static_cast<double>(updatedSectors)));
    report.set("thingsUpdated", Json::makeNumber(static_cast<double>(updatedThings)));
    return report;
}

Json buildOptimizedTerrain(sed::Level& level, const Json& operation)
{
    fields(operation, { "op", "origin", "cellSize", "headroom", "columns", "rows", "heights", "heightTolerance" });
    sed::level::TerrainParameters params{};
    params.origin = vec3(operation, "origin");
    params.cellSize = bounded(field(operation, "cellSize", Json::Type::Number), 0.001, 100.0, "cellSize");
    params.headroom = bounded(field(operation, "headroom", Json::Type::Number), 0.001, 100.0, "headroom");
    const double cols = bounded(field(operation, "columns", Json::Type::Number), 1.0, 128.0, "columns");
    const double rows = bounded(field(operation, "rows", Json::Type::Number), 1.0, 128.0, "rows");
    if ( std::floor(cols) != cols || std::floor(rows) != rows )
        invalid("columns and rows must be integers");
    params.columns = static_cast<std::int32_t>(cols);
    params.rows = static_cast<std::int32_t>(rows);
    const auto& heights = field(operation, "heights", Json::Type::Array).array;
    params.heights.reserve(heights.size());
    for ( const auto& h : heights )
    {
        params.heights.push_back(bounded(h, -1000.0, 1000.0, "heights"));
    }
    const double tol = operation.find("heightTolerance")
        ? bounded(*operation.find("heightTolerance"), 0.0, 10.0, "heightTolerance") : 1e-4;
    const auto result = sed::level::levelBuildOptimizedHeightmapTerrain(level, params, tol);
    if ( !result.ok )
    {
        refuse("optimizedTerrainFailed", result.error.empty() ? "Optimized terrain build failed" : result.error);
    }
    Json report = Json::makeObject();
    report.set("createdSectors", numbers(result.createdSectors));
    report.set("rawCellCount", Json::makeNumber(static_cast<double>(result.rawCellCount)));
    report.set("mergedSectorCount", Json::makeNumber(static_cast<double>(result.mergedSectorCount)));
    report.set("adjoinPairs", Json::makeNumber(static_cast<double>(result.adjoinPairs)));
    return report;
}

Json pointValue(const sed::TVector& value)
{
    Json out = Json::makeArray();
    out.array = { Json::makeNumber(value.x), Json::makeNumber(value.y), Json::makeNumber(value.z) };
    return out;
}

Json indexArray(const std::vector<std::int32_t>& indices)
{
    Json out = Json::makeArray();
    for ( const std::int32_t index : indices )
    {
        out.array.push_back(Json::makeNumber(index));
    }
    return out;
}

Json surfaceValue(const sed::SurfaceRef ref)
{
    Json out = Json::makeArray();
    out.array = { Json::makeNumber(ref.sector), Json::makeNumber(ref.surface) };
    return out;
}

/** The corners of a box that lies `margin` outside the given sectors, or outside every sector that is not one already. */
std::pair<sed::TVector, sed::TVector> boxAround(const sed::Level& level, const Json& operation)
{
    std::vector<std::int32_t> sectors;
    if ( operation.find("sectors") )
    {
        sectors = indexList(operation, "sectors", level.sectors.size());
    }
    else
    {
        for ( std::size_t i = 0; i < level.sectors.size(); ++i )
        {
            if ( !sed::level::sectorIsLookedInto(level, static_cast<std::int32_t>(i)) )
            {
                sectors.push_back(static_cast<std::int32_t>(i));
            }
        }
    }
    sed::TVector margin{};
    const Json& given = *operation.find("margin");
    if ( given.type == Json::Type::Array && given.array.size() == 3 )
    {
        margin = { bounded(given.array[0], 0.0, 100000.0, "margin"), bounded(given.array[1], 0.0, 100000.0, "margin"),
            bounded(given.array[2], 0.0, 100000.0, "margin") };
    }
    else
    {
        const double all = bounded(given, 0.0, 100000.0, "margin");
        margin = { all, all, all };
    }
    constexpr double kFar = std::numeric_limits<double>::infinity();
    sed::TVector low{ kFar, kFar, kFar };
    sed::TVector high{ -kFar, -kFar, -kFar };
    for ( const std::int32_t sector : sectors )
    {
        for ( const auto& vertex : level.sectors[static_cast<std::size_t>(sector)].vertices )
        {
            low = { std::min(low.x, vertex.x), std::min(low.y, vertex.y), std::min(low.z, vertex.z) };
            high = { std::max(high.x, vertex.x), std::max(high.y, vertex.y), std::max(high.z, vertex.z) };
        }
    }
    if ( !(low.x <= high.x) )
    {
        invalid("'margin' needs sectors to measure from");
    }
    return { low - margin, high + margin };
}

Json addOutdoorSector(sed::Level& level, const Json& operation)
{
    fields(operation, { "op", "min", "max", "margin", "sectors", "sideMaterial", "topMaterial", "groundMaterial", "sky",
        "ambient" });
    const bool byCorners = operation.find("min") || operation.find("max");
    if ( byCorners == (operation.find("margin") != nullptr) || (byCorners && operation.find("sectors")) )
    {
        invalid("Give either 'min' and 'max', or 'margin' with optional 'sectors'");
    }
    sed::level::OutdoorSectorOptions options{};
    if ( byCorners )
    {
        options.minCorner = vec3(operation, "min");
        options.maxCorner = vec3(operation, "max");
    }
    else
    {
        std::tie(options.minCorner, options.maxCorner) = boxAround(level, operation);
    }
    const auto material = [&operation](const std::string_view name)
    {
        const auto* value = operation.find(name);
        return value ? resourceName(*value, name) : std::string{};
    };
    options.sideMaterial = material("sideMaterial");
    options.topMaterial = material("topMaterial");
    options.groundMaterial = material("groundMaterial");
    options.sky = optionalBool(operation, "sky", true);
    if ( const auto* ambient = operation.find("ambient") )
    {
        options.ambient = lightValue(*ambient, "ambient", 1.0);
    }
    const auto result = sed::level::levelAddOutdoorSector(level, options);
    if ( !result.ok )
    {
        refuse("outdoorSectorRefused", result.error);
    }
    Json report = Json::makeObject();
    report.set("sector", Json::makeNumber(result.sector));
    report.set("min", pointValue(options.minCorner));
    report.set("max", pointValue(options.maxCorner));
    report.set("inside", indexArray(result.inside));
    report.set("crossing", indexArray(result.crossing));
    return report;
}

Json openOutdoorWindows(sed::Level& level, const Json& operation)
{
    fields(operation, { "op", "outdoorSector", "surfaces", "sectors", "sides", "top", "glassMaterial", "passShots",
        "backSurface" });
    const std::int32_t outdoors = indexValue(
        field(operation, "outdoorSector", Json::Type::Number), "outdoorSector", level.sectors.size());
    const bool byFace = operation.find("surfaces") != nullptr;
    if ( byFace == (operation.find("sectors") != nullptr) || (byFace && (operation.find("sides") || operation.find("top"))) )
    {
        invalid("Give either 'surfaces', or 'sectors' with optional 'sides' and 'top'");
    }
    std::vector<sed::SurfaceRef> faces;
    if ( byFace )
    {
        faces = surfaceList(level, operation);
    }
    else
    {
        const sed::level::OutdoorWindowFacing facing{
            optionalBool(operation, "sides", true), optionalBool(operation, "top", false) };
        if ( !facing.sides && !facing.top )
        {
            invalid("'sides' and 'top' cannot both be false");
        }
        faces = sed::level::levelOutdoorWindowCandidates(
            level, outdoors, indexList(operation, "sectors", level.sectors.size()), facing);
        if ( faces.empty() )
        {
            refuse("outdoorWindowsRefused", "No solid face of these sectors lies inside the outdoor sector and faces that way");
        }
    }
    sed::level::OutdoorWindowOptions options{};
    if ( const auto* glass = operation.find("glassMaterial") )
    {
        options.glassMaterial = resourceName(*glass, "glassMaterial");
    }
    options.passShots = optionalBool(operation, "passShots", true);
    if ( const auto* back = operation.find("backSurface") )
    {
        options.backSurface = indexValue(*back, "backSurface", level.sectors[static_cast<std::size_t>(outdoors)].surfaces.size());
    }
    const auto result = sed::level::levelOpenOutdoorWindows(level, outdoors, faces, options);
    if ( !result.ok )
    {
        refuse("outdoorWindowsRefused", result.error + (result.refused ? " Surface " + std::to_string(result.refused->sector)
            + ":" + std::to_string(result.refused->surface) + "." : std::string{}));
    }
    constexpr std::size_t kListed = 64;
    Json windows = Json::makeArray();
    for ( std::size_t i = 0; i < std::min(faces.size(), kListed); ++i )
    {
        windows.array.push_back(surfaceValue(faces[i]));
    }
    Json report = Json::makeObject();
    report.set("back", surfaceValue(result.back));
    report.set("opened", Json::makeNumber(static_cast<double>(result.opened)));
    report.set("windows", std::move(windows));
    report.set("windowsTruncated", Json::makeBool(faces.size() > kListed));
    return report;
}

Json buildFlowingWater(sed::Level& level, const Json& operation)
{
    fields(operation, { "op", "sectors", "thrustSpeed", "surfaceScrollSpeed", "tint", "waterMaterial", "floodgateDoorThing" });
    sed::level::FlowingWaterOptions options{};
    options.sectorChain = indexList(operation, "sectors", level.sectors.size());
    if ( const auto* ts = operation.find("thrustSpeed") )
        options.thrustSpeed = bounded(*ts, 0.0, 100.0, "thrustSpeed");
    if ( const auto* ss = operation.find("surfaceScrollSpeed") )
        options.surfaceScrollSpeed = bounded(*ss, 0.0, 100.0, "surfaceScrollSpeed");
    if ( const auto* tint = operation.find("tint") )
    {
        const auto c = lightValue(*tint, "tint", 1.0);
        options.tint = sed::ColorF{ c.r, c.g, c.b, 1.0f };
    }
    if ( const auto* mat = operation.find("waterMaterial") )
        options.waterMaterial = resourceName(*mat, "waterMaterial");
    if ( const auto* door = operation.find("floodgateDoorThing") )
        options.floodgateDoorThing = indexValue(*door, "floodgateDoorThing", level.things.size());
    const auto result = sed::level::levelBuildFlowingWaterChannel(level, options);
    if ( !result.ok )
    {
        refuse("flowingWaterFailed", result.error.empty() ? "Flowing water channel build failed" : result.error);
    }
    Json report = Json::makeObject();
    report.set("sectorsConfigured", Json::makeNumber(static_cast<double>(result.sectorsConfigured)));
    report.set("waterSurfacesConfigured", Json::makeNumber(static_cast<double>(result.waterSurfacesConfigured)));
    Json flowDirs = Json::makeArray();
    for ( const sed::TVector& dir : result.sectorFlowDirections )
    {
        Json v = Json::makeArray();
        v.array.push_back(Json::makeNumber(dir.x));
        v.array.push_back(Json::makeNumber(dir.y));
        v.array.push_back(Json::makeNumber(dir.z));
        flowDirs.array.push_back(std::move(v));
    }
    report.set("sectorFlowDirections", std::move(flowDirs));
    report.set("placedCogIndex", Json::makeNumber(static_cast<double>(result.placedCogIndex)));
    report.set("generatedScriptName", Json::makeString(result.generatedScriptName));
    report.set("generatedScriptText", Json::makeString(result.generatedScriptText));
    return report;
}

Json cleaveSectorByThreeVertices(sed::Level& level, const Json& operation)
{
    fields(operation, { "op", "sector", "a", "b", "c" });
    const auto sector = indexValue(field(operation, "sector", Json::Type::Number), "sector", level.sectors.size());
    const auto readVertexRef = [&](const char* key) -> sed::VertexRef
    {
        const auto& pair = field(operation, key, Json::Type::Array).array;
        if ( pair.size() != 2 ) invalid(std::string("'") + key + "' must be [sector, vertex]");
        const auto s = indexValue(pair[0], key, level.sectors.size());
        const auto v = indexValue(pair[1], key, level.sectors[static_cast<std::size_t>(s)].vertices.size());
        return sed::VertexRef{ s, v };
    };
    const auto a = readVertexRef("a");
    const auto b = readVertexRef("b");
    const auto c = readVertexRef("c");
    const std::size_t beforeCount = level.sectors.size();
    if ( !sed::level::levelCleaveSectorByThreeVertices(level, sector, a, b, c) )
    {
        refuse("threeVertexCleaveRefused",
            "Could not cleave sector using those three vertices (points may be collinear or plane does not split sector)");
    }
    Json report = Json::makeObject();
    report.set("sector", Json::makeNumber(static_cast<double>(sector)));
    report.set("sectorsAdded", Json::makeNumber(static_cast<double>(level.sectors.size() - beforeCount)));
    return report;
}

Json extrudeSurfaceDirectional(sed::Level& level, const Json& operation)
{
    fields(operation, { "op", "sector", "surface", "offset", "capScale" });
    const auto ref = surfaceRef(level, operation, "sector", "surface");
    const auto offset = vec3(operation, "offset", true);
    const double capScale = operation.find("capScale")
        ? bounded(*operation.find("capScale"), 0.01, 100.0, "capScale") : 1.0;
    const auto created = sed::level::levelExtrudeSurfaceDirectional(level, ref, offset, capScale);
    if ( !created )
    {
        refuse("directionalExtrudeRefused",
            "Directional extrusion could not build a valid convex sector");
    }
    Json report = Json::makeObject();
    report.set("createdSector", Json::makeNumber(static_cast<double>(*created)));
    return report;
}

Json scatterThings(sed::Level& level, const Json& operation)
{
    fields(operation, { "op", "surfaces", "templates", "seed", "count", "minSpacing", "maxSlopeDegrees",
        "wallClearance", "heightOffset", "randomYaw", "layer" });
    sed::level::ThingScatterOptions options{};
    options.targetSurfaces = surfaceList(level, operation);
    const auto& templates = field(operation, "templates", Json::Type::Array).array;
    if ( templates.empty() || templates.size() > 64 ) invalid("'templates' must list 1..64 template names");
    for ( const auto& t : templates )
    {
        if ( t.type != Json::Type::String || t.str.empty() || t.str.size() > 63 )
            invalid("Each template name must be 1..63 characters");
        options.templates.push_back(t.str);
    }
    if ( const auto* seed = operation.find("seed") )
    {
        const double v = bounded(*seed, 0.0, 9007199254740991.0, "seed");
        if ( std::floor(v) != v ) invalid("seed must be an integer");
        options.seed = static_cast<std::uint64_t>(v);
    }
    if ( const auto* count = operation.find("count") )
    {
        const double v = bounded(*count, 1.0, 1024.0, "count");
        if ( std::floor(v) != v ) invalid("count must be an integer");
        options.count = static_cast<std::size_t>(v);
    }
    if ( const auto* ms = operation.find("minSpacing") )
        options.minSpacing = bounded(*ms, 0.0, 100.0, "minSpacing");
    if ( const auto* slope = operation.find("maxSlopeDegrees") )
        options.maxSlopeDegrees = bounded(*slope, 0.0, 90.0, "maxSlopeDegrees");
    if ( const auto* wc = operation.find("wallClearance") )
        options.wallClearance = bounded(*wc, 0.0, 100.0, "wallClearance");
    if ( const auto* ho = operation.find("heightOffset") )
        options.heightOffset = bounded(*ho, -100.0, 100.0, "heightOffset");
    options.randomYaw = optionalBool(operation, "randomYaw", true);
    if ( const auto* layer = operation.find("layer") )
    {
        const double v = bounded(*layer, 0.0, 1000000.0, "layer");
        if ( std::floor(v) != v ) invalid("layer must be an integer");
        options.layer = static_cast<std::int32_t>(v);
    }
    const auto result = sed::level::levelScatterThings(level, options);
    if ( !result.ok )
    {
        refuse("scatterThingsFailed", result.error.empty() ? "Thing scatter failed" : result.error);
    }
    Json report = Json::makeObject();
    report.set("placedThings", numbers(result.placedThings));
    report.set("attempts", Json::makeNumber(static_cast<double>(result.attempts)));
    report.set("rejectedSlope", Json::makeNumber(static_cast<double>(result.rejectedSlope)));
    report.set("rejectedSpacing", Json::makeNumber(static_cast<double>(result.rejectedSpacing)));
    report.set("rejectedClearance", Json::makeNumber(static_cast<double>(result.rejectedClearance)));
    return report;
}

Json buildArchitecturalRelief(sed::Level& level, const Json& operation)
{
    fields(operation, { "op", "sector", "surface", "mitreAngleDeg", "stoneMaterial", "darkMaterial",
        "fieldMaterial", "trimMaterial", "texelsPerUnit", "lightGain", "pilasters", "pilasterLeft",
        "pilasterRight", "plinth", "cornice", "arch", "portal", "panels", "namePrefix", "placeThing" });
    const auto ref = surfaceRef(level, operation, "sector", "surface");
    sed::level::ArchitecturalReliefOptions options{};
    options.sector = ref.sector;
    options.surface = ref.surface;
    if ( const auto* ma = operation.find("mitreAngleDeg") )
        options.mitreAngleDeg = bounded(*ma, 0.0, 60.0, "mitreAngleDeg");
    auto readOptMat = [&](const char* key, std::string& dest) {
        if ( const auto* v = operation.find(key) )
        {
            if ( v->type != Json::Type::String || v->str.empty() || v->str.size() > 63 )
                invalid(std::string("'") + key + "' must be a 1..63 character string");
            dest = v->str;
        }
    };
    readOptMat("stoneMaterial", options.stoneMaterial);
    readOptMat("darkMaterial", options.darkMaterial);
    readOptMat("fieldMaterial", options.fieldMaterial);
    readOptMat("trimMaterial", options.trimMaterial);
    readOptMat("namePrefix", options.namePrefix);
    if ( const auto* tpu = operation.find("texelsPerUnit") )
        options.texelsPerUnit = bounded(*tpu, 1.0, 4096.0, "texelsPerUnit");
    if ( const auto* lg = operation.find("lightGain") )
        options.lightGain = bounded(*lg, 0.05, 3.0, "lightGain");
    options.pilasters = optionalBool(operation, "pilasters", true);
    options.pilasterLeft = optionalBool(operation, "pilasterLeft", true);
    options.pilasterRight = optionalBool(operation, "pilasterRight", true);
    options.plinth = optionalBool(operation, "plinth", true);
    options.cornice = optionalBool(operation, "cornice", true);
    options.placeThing = optionalBool(operation, "placeThing", true);

    if ( const auto* arch = operation.find("arch") )
    {
        if ( !arch->isObject() ) invalid("'arch' must be an object");
        fields(*arch, { "halfWidth", "bandWidth", "springHeight", "chamfer", "depth", "centerY",
            "includeField", "includeImposts", "includeKeystone" });
        sed::level::ReliefArchSpec spec{};
        if ( const auto* v = arch->find("halfWidth") ) spec.halfWidth = bounded(*v, 0.05, 100.0, "arch.halfWidth");
        if ( const auto* v = arch->find("bandWidth") ) spec.bandWidth = bounded(*v, 0.01, 20.0, "arch.bandWidth");
        if ( const auto* v = arch->find("springHeight") ) spec.springHeight = bounded(*v, 0.05, 100.0, "arch.springHeight");
        if ( const auto* v = arch->find("chamfer") ) spec.chamfer = bounded(*v, 0.0, 50.0, "arch.chamfer");
        if ( const auto* v = arch->find("depth") ) spec.depth = bounded(*v, 0.005, 5.0, "arch.depth");
        if ( const auto* v = arch->find("centerY") ) spec.centerY = bounded(*v, -100.0, 100.0, "arch.centerY");
        spec.includeField = optionalBool(*arch, "includeField", true);
        spec.includeImposts = optionalBool(*arch, "includeImposts", true);
        spec.includeKeystone = optionalBool(*arch, "includeKeystone", true);
        options.arch = spec;
    }
    if ( const auto* portal = operation.find("portal") )
    {
        if ( !portal->isObject() ) invalid("'portal' must be an object");
        fields(*portal, { "y0", "y1", "height", "jambLeft", "jambRight", "litMaterial" });
        sed::level::ReliefPortalSpec spec{};
        if ( const auto* v = portal->find("y0") ) spec.y0 = bounded(*v, -100.0, 100.0, "portal.y0");
        if ( const auto* v = portal->find("y1") ) spec.y1 = bounded(*v, -100.0, 100.0, "portal.y1");
        if ( const auto* v = portal->find("height") ) spec.height = bounded(*v, 0.1, 100.0, "portal.height");
        spec.jambLeft = optionalBool(*portal, "jambLeft", true);
        spec.jambRight = optionalBool(*portal, "jambRight", true);
        if ( const auto* lm = portal->find("litMaterial") )
        {
            if ( lm->type != Json::Type::String || lm->str.empty() || lm->str.size() > 63 )
                invalid("'portal.litMaterial' must be a 1..63 character string");
            spec.litMaterial = lm->str;
        }
        options.portal = spec;
    }
    if ( const auto* panels = operation.find("panels") )
    {
        if ( panels->type != Json::Type::Array || panels->array.size() > 32 )
            invalid("'panels' must be an array of at most 32 objects");
        for ( const Json& p : panels->array )
        {
            if ( !p.isObject() ) invalid("Each panel entry must be an object");
            fields(p, { "y0", "y1", "z0", "z1", "bandWidth", "depth", "includeGrille", "grilleMaterial", "grilleFullbright" });
            sed::level::ReliefPanelSpec spec{};
            if ( const auto* v = p.find("y0") ) spec.y0 = bounded(*v, -100.0, 100.0, "panel.y0");
            if ( const auto* v = p.find("y1") ) spec.y1 = bounded(*v, -100.0, 100.0, "panel.y1");
            if ( const auto* v = p.find("z0") ) spec.z0 = bounded(*v, 0.0, 100.0, "panel.z0");
            if ( const auto* v = p.find("z1") ) spec.z1 = bounded(*v, 0.0, 100.0, "panel.z1");
            if ( const auto* v = p.find("bandWidth") ) spec.bandWidth = bounded(*v, 0.01, 10.0, "panel.bandWidth");
            if ( const auto* v = p.find("depth") ) spec.depth = bounded(*v, 0.005, 5.0, "panel.depth");
            spec.includeGrille = optionalBool(p, "includeGrille", false);
            spec.grilleFullbright = optionalBool(p, "grilleFullbright", false);
            if ( const auto* gm = p.find("grilleMaterial") )
            {
                if ( gm->type != Json::Type::String || gm->str.empty() || gm->str.size() > 63 )
                    invalid("'panel.grilleMaterial' must be a 1..63 character string");
                spec.grilleMaterial = gm->str;
            }
            options.panels.push_back(std::move(spec));
        }
    }

    const auto result = sed::level::levelBuildArchitecturalRelief(level, options);
    if ( !result.ok )
    {
        refuse("buildArchitecturalReliefFailed",
            result.error.empty() ? "Architectural relief build failed" : result.error);
    }
    Json report = Json::makeObject();
    report.set("sector", Json::makeNumber(static_cast<double>(result.sector)));
    Json origin = Json::makeArray();
    origin.array = { Json::makeNumber(result.origin.x), Json::makeNumber(result.origin.y), Json::makeNumber(result.origin.z) };
    report.set("origin", std::move(origin));
    report.set("modelName", Json::makeString(result.modelName));
    report.set("modelSha256", Json::makeString(sha256Hex(result.model3doText)));
    report.set("model3doText", Json::makeString(result.model3doText));
    report.set("templateName", Json::makeString(result.templateName));
    report.set("thingIndex", Json::makeNumber(static_cast<double>(result.thingIndex)));
    report.set("faces", Json::makeNumber(static_cast<double>(result.faces)));
    report.set("meshes", Json::makeNumber(static_cast<double>(result.meshes)));
    report.set("radius", Json::makeNumber(result.radius));
    return report;
}

Json carveWallFixture(sed::Level& level, const Json& operation)
{
    fields(operation, { "op", "sector", "surface", "width", "height", "offsetAlong", "centerZ",
        "materialIndex", "uvSize", "lightMode", "fixtureExtraLight", "addPointLight",
        "lightOffsetFromWall", "lightIntensity", "lightRange", "lightColor" });
    requireNoCogs(level, "carveWallFixture");
    const auto ref = surfaceRef(level, operation, "sector", "surface");
    sed::level::CarveWallFixtureOptions options{};
    options.sector = ref.sector;
    options.surface = ref.surface;
    options.width = bounded(field(operation, "width", Json::Type::Number), 1e-4, 1000.0, "width");
    options.height = bounded(field(operation, "height", Json::Type::Number), 1e-4, 1000.0, "height");
    if ( const auto* oa = operation.find("offsetAlong") )
        options.offsetAlong = bounded(*oa, -1000.0, 1000.0, "offsetAlong");
    if ( const auto* cz = operation.find("centerZ") )
        options.centerZ = bounded(*cz, -1000.0, 1000.0, "centerZ");
    if ( const auto* mi = operation.find("materialIndex") )
        options.materialIndex = indexValue(*mi, "materialIndex", level.materials.size());
    if ( const auto* lm = operation.find("lightMode") )
        options.lightMode = indexValue(*lm, "lightMode", 4);
    if ( const auto* uv = operation.find("uvSize") )
    {
        if ( uv->type != Json::Type::Array || uv->array.size() != 2 )
            invalid("'uvSize' must contain exactly two numbers");
        options.uvSize = std::array<double, 2>{
            bounded(uv->array[0], 1e-3, 65536.0, "uvSize"),
            bounded(uv->array[1], 1e-3, 65536.0, "uvSize")
        };
    }
    if ( const auto* el = operation.find("fixtureExtraLight") )
        options.fixtureExtraLight = lightValue(*el, "fixtureExtraLight", 2.0);
    options.addPointLight = optionalBool(operation, "addPointLight", false);
    if ( const auto* lo = operation.find("lightOffsetFromWall") )
        options.lightOffsetFromWall = bounded(*lo, 0.005, 10.0, "lightOffsetFromWall");
    if ( const auto* li = operation.find("lightIntensity") )
        options.lightIntensity = bounded(*li, 0.0, 100.0, "lightIntensity");
    if ( const auto* lr = operation.find("lightRange") )
        options.lightRange = bounded(*lr, 0.01, 100.0, "lightRange");
    if ( const auto* lc = operation.find("lightColor") )
        options.lightColor = lightValue(*lc, "lightColor", 1.0);

    const auto result = sed::level::levelCarveWallFixture(level, options);
    if ( !result.ok )
    {
        refuse("carveWallFixtureFailed",
            result.error.empty() ? "Wall fixture carve failed" : result.error);
    }
    Json report = Json::makeObject();
    report.set("sector", Json::makeNumber(static_cast<double>(result.sector)));
    report.set("fixtureSurfaces", numbers(result.fixtureSurfaces));
    report.set("surroundingSurfaces", numbers(result.surroundingSurfaces));
    report.set("cuts", Json::makeNumber(static_cast<double>(result.cuts)));
    report.set("maxNeighborCorners", Json::makeNumber(static_cast<double>(result.maxNeighborCorners)));
    report.set("addedLightIndex", Json::makeNumber(static_cast<double>(result.addedLightIndex)));
    return report;
}

} // namespace

void verifyReceiverOutput(const ReceiverPatchState& state, const sed::Level& edited,
    const sed::Level& persisted, Json& editReports)
{
    if ( state.checks.empty() ) return;
    const auto counts = sectorIdCounts(edited);
    for ( const auto& check : state.checks )
    {
        double maximum = 0;
        for ( const auto& face : check.faces )
        {
            // Another operation in the same patch can split, delete or
            // renumber a face. A valid span at its old slot is insufficient.
            if ( static_cast<std::size_t>(face.ref.sector) >= edited.sectors.size()
                || edited.sectors[face.ref.sector].id != face.ownerId
                || counts.at(face.ownerId) != face.ownersWithId
                || receiverContour(edited, face.ref) != face.corners )
            {
                refuse("shadowCutsReceiverOutput", "A later edit changed the receiver owner, address or contour; refine the final geometry");
            }
            const auto span = sed::level::levelReceiverSpan(persisted, face.ref);
            if ( !span || *span > check.maxEdge )
                refuse("shadowCutsReceiverOutput", "A receiver in the serialized output fails geometry checks or exceeds maxEdge");
            maximum = std::max(maximum, *span);
        }
        editReports.array.at(check.reportIndex).set("maxReceiverSpan", Json::makeNumber(maximum));
    }
}

bool tryApplyParityOperation(sed::Level& level, const Json& operation, Json& report,
    ReceiverPatchState& receivers, const std::size_t reportIndex)
{
    const auto* nameValue = operation.find("op");
    if ( !nameValue || nameValue->type != Json::Type::String )
    {
        return false;
    }
    const std::string& name = nameValue->str;
    constexpr std::string_view names[] = { "deleteThings", "deleteLights", "deleteCogs", "setSectorProperties",
        "setSurfaceProperties", "unadjoinSurfaces", "makeUnderwater", "placeSectorLights", "removeRedundantVertices",
        "snapCorners", "remapAxis",
        "flipSurfaces", "mirrorSectors", "duplicateSector", "fitAndAdjoin", "stitchSurfaces", "stitchConnected", "mergeSurfaces",
        "mergeSectors", "subdivideSurfaces", "insetSurface", "planarizeSurfaces", "repairSurfaces", "rotateThings",
        "rotateLights", "mirrorThings", "mirrorLights", "shadowCuts", "removeShadowCuts",
        "ensureLogicalCogBindings", "setCogSplitPolicy", "setSpotlight", "setLightingAdjustment",
        "clearLightingAdjustments", "relightSurfaces", "relightLayers", "setEmissiveOverride",
        "setExtendedRgbLightingForJk", "registerLinkedPrefab", "placeLinkedPrefab", "detachLinkedPrefab",
        "compileCsgBrushes", "importConvexMeshSector", "upsertSelectionSet", "removeSelectionSet",
        "setEditorFlags", "buildOptimizedTerrain", "buildFlowingWater", "cleaveSectorByThreeVertices",
        "extrudeSurfaceDirectional", "scatterThings", "buildArchitecturalRelief", "carveWallFixture",
        "addOutdoorSector", "openOutdoorWindows" };
    if ( std::find(std::begin(names), std::end(names), name) == std::end(names) )
    {
        return false;
    }
    requireEditableKind(level, name);
    if ( name == "deleteThings" || name == "deleteLights" || name == "deleteCogs" ) report = deleteRecords(level, operation, name);
    else if ( name == "setSectorProperties" ) report = setSectorProperties(level, operation);
    else if ( name == "setSurfaceProperties" ) report = setSurfaceProperties(level, operation);
    else if ( name == "unadjoinSurfaces" ) report = unadjoinSurfaces(level, operation);
    else if ( name == "makeUnderwater" ) report = makeUnderwater(level, operation);
    else if ( name == "placeSectorLights" ) report = placeSectorLights(level, operation);
    else if ( name == "removeRedundantVertices" ) report = removeRedundantVertices(level, operation);
    else if ( name == "snapCorners" ) report = snapCorners(level, operation);
    else if ( name == "remapAxis" ) report = remapAxis(level, operation);
    else if ( name == "flipSurfaces" ) report = flipSurfaces(level, operation);
    else if ( name == "mirrorSectors" ) report = mirrorSectors(level, operation);
    else if ( name == "duplicateSector" ) report = duplicateSector(level, operation);
    else if ( name == "fitAndAdjoin" || name == "stitchSurfaces" ) report = surfacePair(level, operation, name);
    else if ( name == "stitchConnected" ) report = stitchConnected(level, operation);
    else if ( name == "mergeSurfaces" ) report = mergeSurfaces(level, operation);
    else if ( name == "mergeSectors" ) report = mergeSectors(level, operation);
    else if ( name == "subdivideSurfaces" ) report = subdivideSurfaces(level, operation);
    else if ( name == "insetSurface" ) report = insetSurface(level, operation);
    else if ( name == "shadowCuts" ) report = shadowCuts(level, operation, receivers, reportIndex);
    else if ( name == "removeShadowCuts" ) report = removeShadowCuts(level, operation);
    else if ( name == "planarizeSurfaces" ) report = planarizeSurfaces(level, operation);
    else if ( name == "repairSurfaces" ) report = repairSurfaces(level, operation);
    else if ( name == "rotateThings" || name == "rotateLights" ) report = rotateRecords(level, operation, name);
    else if ( name == "mirrorThings" || name == "mirrorLights" ) report = mirrorRecords(level, operation, name);
    else if ( name == "ensureLogicalCogBindings" ) report = ensureLogicalCogBindings(level, operation);
    else if ( name == "setCogSplitPolicy" ) report = setCogSplitPolicy(level, operation);
    else if ( name == "setSpotlight" ) report = setSpotlight(level, operation);
    else if ( name == "setLightingAdjustment" ) report = setLightingAdjustment(level, operation);
    else if ( name == "clearLightingAdjustments" ) report = clearLightingAdjustments(level, operation);
    else if ( name == "relightSurfaces" ) report = relightPartial(level, operation, false);
    else if ( name == "relightLayers" ) report = relightPartial(level, operation, true);
    else if ( name == "setEmissiveOverride" ) report = setEmissiveOverride(level, operation);
    else if ( name == "setExtendedRgbLightingForJk" ) report = setExtendedRgbLightingForJk(level, operation);
    else if ( name == "registerLinkedPrefab" ) report = registerLinkedPrefab(level, operation);
    else if ( name == "placeLinkedPrefab" ) report = placeLinkedPrefab(level, operation);
    else if ( name == "detachLinkedPrefab" ) report = detachLinkedPrefab(level, operation);
    else if ( name == "compileCsgBrushes" ) report = compileCsgBrushes(level, operation);
    else if ( name == "importConvexMeshSector" ) report = importConvexMeshSector(level, operation);
    else if ( name == "upsertSelectionSet" ) report = upsertSelectionSet(level, operation);
    else if ( name == "removeSelectionSet" ) report = removeSelectionSet(level, operation);
    else if ( name == "setEditorFlags" ) report = setEditorFlags(level, operation);
    else if ( name == "buildOptimizedTerrain" ) report = buildOptimizedTerrain(level, operation);
    else if ( name == "buildFlowingWater" ) report = buildFlowingWater(level, operation);
    else if ( name == "cleaveSectorByThreeVertices" ) report = cleaveSectorByThreeVertices(level, operation);
    else if ( name == "extrudeSurfaceDirectional" ) report = extrudeSurfaceDirectional(level, operation);
    else if ( name == "scatterThings" ) report = scatterThings(level, operation);
    else if ( name == "buildArchitecturalRelief" ) report = buildArchitecturalRelief(level, operation);
    else if ( name == "addOutdoorSector" ) report = addOutdoorSector(level, operation);
    else if ( name == "openOutdoorWindows" ) report = openOutdoorWindows(level, operation);
    else report = carveWallFixture(level, operation);
    report.set("op", Json::makeString(name));
    return true;
}

} // namespace sed_agent
