#include "agent_level_fog.hpp"

#include "agent_workspace.hpp"
#include "sed/float_chars.hpp"
#include "sed/level/level_fog.hpp"
#include "sed/level/render_budget.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <initializer_list>
#include <set>
#include <system_error>
#include <utility>
#include <vector>

namespace sed_agent
{
namespace
{

using sed::level::LevelFogAudit;
using sed::level::LevelFogColor;
using sed::level::LevelFogDiagnostic;
using sed::level::LevelFogEntry;
using sed::level::LevelFogMode;
using sed::level::LevelFogPatch;
using sed::level::LevelFogSeverity;
using sed::level::LevelFogState;

[[noreturn]] void usage(const std::string& message)
{
    throw AgentError{ kExitUsage, message, "levelFogInvalidRequest" };
}

[[noreturn]] void refuse(std::string code, std::string message)
{
    throw AgentError{ kExitRefusal, std::move(message), std::move(code) };
}

std::string lowerAscii(std::string value)
{
    for ( char& c : value )
    {
        if ( c >= 'A' && c <= 'Z' )
        {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    return value;
}

Json count(const std::size_t value)
{
    return Json::makeNumber(static_cast<double>(value));
}

// A float as the shortest decimal that gives the same float back, so 0.35f is written 0.35.
Json real(const float value)
{
    std::array<char, 48> buffer{};
    const auto written = std::to_chars(buffer.data(), buffer.data() + buffer.size(), value);
    double parsed = static_cast<double>(value);
    if ( written.ec == std::errc{} )
    {
        (void)sed::text::fromChars(buffer.data(), written.ptr, parsed);
    }
    return Json::makeNumber(parsed);
}

Json rounded(const double value)
{
    const double result = std::round(value * 1.0e4) / 1.0e4;
    return Json::makeNumber(result == 0.0 ? 0.0 : result);
}

void onlyFields(const Json& object, const std::initializer_list<std::string_view> allowed, const std::string& where)
{
    for ( const auto& [key, value] : object.object )
    {
        (void)value;
        if ( std::find(allowed.begin(), allowed.end(), std::string_view(key)) == allowed.end() )
        {
            usage(where + " has no field '" + key + "'");
        }
    }
}

const Json& objectField(const Json& value, const std::string& where)
{
    if ( !value.isObject() )
    {
        usage(where + " must be an object");
    }
    return value;
}

double numberIn(const Json& value, const double low, const double high, const std::string& where)
{
    if ( value.type != Json::Type::Number || !(value.number >= low && value.number <= high) )
    {
        usage(where + " must be a number from " + toJsonString(Json::makeNumber(low)) + " to "
            + toJsonString(Json::makeNumber(high)));
    }
    return value.number;
}

constexpr std::array<std::string_view, 11> kPatchFields{ "enabled", "mode", "radial", "color", "start", "end",
    "density", "maxOpacity", "skyFogFactor", "emissiveAttenuation", "transitionSec" };

bool isPatchField(const std::string_view name) noexcept
{
    return std::find(kPatchFields.begin(), kPatchFields.end(), name) != kPatchFields.end();
}

// The fog fields of one request object. `extra` names the members that belong to the object's own kind.
LevelFogPatch patchOf(const Json& object, const std::initializer_list<std::string_view> extra, const std::string& where)
{
    for ( const auto& [key, value] : object.object )
    {
        (void)value;
        if ( !isPatchField(key) && std::find(extra.begin(), extra.end(), std::string_view(key)) == extra.end() )
        {
            usage(where + " has no field '" + key + "'");
        }
    }
    LevelFogPatch patch{};
    const auto flag = [&](const char* name, std::optional<bool>& into)
    {
        if ( const Json* value = object.find(name) )
        {
            if ( value->type != Json::Type::Bool )
            {
                usage(where + "." + name + " must be true or false");
            }
            into = value->boolean;
        }
    };
    flag("enabled", patch.enabled);
    flag("radial", patch.radial);
    if ( const Json* value = object.find("mode") )
    {
        if ( value->type == Json::Type::String && value->str == "linear" )
        {
            patch.mode = LevelFogMode::Linear;
        }
        else if ( value->type == Json::Type::String && value->str == "exp2" )
        {
            patch.mode = LevelFogMode::Exp2;
        }
        else if ( value->type == Json::Type::String && value->str == "off" )
        {
            patch.mode = LevelFogMode::Off;
        }
        else
        {
            usage(where + ".mode must be \"linear\", \"exp2\" or \"off\"");
        }
    }
    if ( const Json* value = object.find("color") )
    {
        if ( value->type != Json::Type::Array || value->array.size() != 3 )
        {
            usage(where + ".color must be three numbers, each 0 to 255, or each 0 to 1");
        }
        // The engine's own rule: one component above 1 puts all three on the 0 to 255 scale.
        const bool bytes = std::any_of(value->array.begin(), value->array.end(),
            [](const Json& part) { return part.type == Json::Type::Number && part.number > 1.0; });
        std::array<float, 3> parts{};
        for ( std::size_t i = 0; i < 3; ++i )
        {
            const double part = numberIn(value->array[i], 0.0, bytes ? 255.0 : 1.0,
                where + ".color[" + std::to_string(i) + "]");
            parts[i] = static_cast<float>(bytes ? part / 255.0 : part);
        }
        patch.color = LevelFogColor{ parts[0], parts[1], parts[2] };
    }
    const auto number = [&](const char* name, const double low, const double high, std::optional<float>& into)
    {
        if ( const Json* value = object.find(name) )
        {
            into = static_cast<float>(numberIn(*value, low, high, where + "." + name));
        }
    };
    number("start", -10000.0, 10000.0, patch.start);
    number("end", 0.001, 10000.0, patch.end);
    number("density", 0.0, 10.0, patch.density);
    number("maxOpacity", 0.0, 1.0, patch.maxOpacity);
    number("skyFogFactor", 0.0, 1.0, patch.skyFogFactor);
    number("emissiveAttenuation", 0.0, 1.0, patch.emissiveAttenuation);
    number("transitionSec", 0.0, 10.0, patch.transitionSec);
    return patch;
}

std::string levelNameOf(const Json& request, const std::string_view levelFileName)
{
    const Json* value = request.find("levelName");
    if ( !value )
    {
        return levelFogNameForPath(levelFileName);
    }
    if ( value->type != Json::Type::String )
    {
        usage("'levelName' must be the level's JKL file name");
    }
    const std::string name = lowerAscii(value->str);
    if ( name.size() <= 4 || name.substr(name.size() - 4) != ".jkl" || name.find_first_of("/\\") != std::string::npos )
    {
        usage("'levelName' must be the level's JKL file name without a folder, such as canyon.jkl");
    }
    return name;
}

std::size_t limitOf(const Json& request)
{
    const Json* value = request.find("limit");
    if ( !value )
    {
        return 20;
    }
    if ( value->type != Json::Type::Number || !value->isInteger() || value->number < 1 || value->number > 1000 )
    {
        usage("'limit' must be a whole number from 1 to 1000");
    }
    return static_cast<std::size_t>(value->number);
}

Json colorJson(const LevelFogColor& color)
{
    Json out = Json::makeArray();
    out.array = { real(color.r), real(color.g), real(color.b) };
    return out;
}

Json stateJson(const LevelFogState& state)
{
    Json out = Json::makeObject();
    out.set("enabled", Json::makeBool(state.enabled));
    out.set("mode", Json::makeString(std::string(sed::level::levelFogModeName(state.mode))));
    if ( !state.enabled )
    {
        return out;
    }
    out.set("radial", Json::makeBool(state.radial));
    out.set("color", colorJson(state.color));
    Json bytes = Json::makeArray();
    for ( const float part : { state.color.r, state.color.g, state.color.b } )
    {
        bytes.array.push_back(Json::makeNumber(std::round(static_cast<double>(part) * 255.0)));
    }
    out.set("color255", std::move(bytes));
    out.set("start", real(state.start));
    if ( state.mode == LevelFogMode::Linear )
    {
        out.set("end", real(state.end));
    }
    else
    {
        out.set("density", real(state.density));
    }
    out.set("maxOpacity", real(state.maxOpacity));
    out.set("skyFogFactor", real(state.skyFogFactor));
    out.set("emissiveAttenuation", real(state.emissiveAttenuation));
    out.set("transitionSec", real(state.transitionSec));
    return out;
}

Json diagnosticJson(const LevelFogDiagnostic& diagnostic, const char* about)
{
    Json row = Json::makeObject();
    row.set("severity", Json::makeString(std::string(sed::level::levelFogSeverityName(diagnostic.severity))));
    row.set("code", Json::makeString(diagnostic.code));
    row.set("about", Json::makeString(about));
    if ( !diagnostic.path.empty() )
    {
        row.set("path",
            Json::makeString(isValidJsonUtf8(diagnostic.path) ? diagnostic.path : std::string("(not UTF-8)")));
    }
    if ( diagnostic.line != 0 )
    {
        row.set("line", count(diagnostic.line));
    }
    row.set("message", Json::makeString(isValidJsonUtf8(diagnostic.message) ? diagnostic.message
            : std::string("a name in the file is not UTF-8")));
    return row;
}

struct Totals
{
    std::size_t errors{};
    std::size_t warnings{};
    std::size_t notes{};

    void add(const LevelFogSeverity severity) noexcept
    {
        errors += severity == LevelFogSeverity::Error ? 1 : 0;
        warnings += severity == LevelFogSeverity::Warning ? 1 : 0;
        notes += severity == LevelFogSeverity::Note ? 1 : 0;
    }
};

inline constexpr std::size_t kMaxDiagnosticRows = 500;

// The findings about a file and about its fit to the level, errors first, in one capped list.
Json diagnosticsJson(const std::vector<std::pair<LevelFogDiagnostic, const char*>>& all, Totals& totals,
    bool& truncated)
{
    Json rows = Json::makeArray();
    for ( const LevelFogSeverity severity :
        { LevelFogSeverity::Error, LevelFogSeverity::Warning, LevelFogSeverity::Note } )
    {
        for ( const auto& [diagnostic, about] : all )
        {
            if ( diagnostic.severity != severity )
            {
                continue;
            }
            totals.add(severity);
            if ( rows.array.size() < kMaxDiagnosticRows )
            {
                rows.array.push_back(diagnosticJson(diagnostic, about));
            }
            else
            {
                truncated = true;
            }
        }
    }
    return rows;
}

bool sameLook(LevelFogState a, LevelFogState b) noexcept
{
    if ( !a.enabled && !b.enabled )
    {
        return true;
    }
    return a == b;
}

// Sectors grouped by the fog they get, the most common fog first.
Json statesJson(const LevelFogAudit& audit, const std::size_t limit, bool& truncated)
{
    struct Group
    {
        LevelFogState state{};
        std::vector<std::int32_t> sectors{};
        std::size_t varying{};
    };
    std::vector<Group> groups{};
    for ( const sed::level::LevelFogSectorState& row : audit.sectors )
    {
        auto group = std::find_if(groups.begin(), groups.end(),
            [&](const Group& known) { return sameLook(known.state, row.state); });
        if ( group == groups.end() )
        {
            groups.push_back({ row.state, {}, 0 });
            group = groups.end() - 1;
        }
        group->sectors.push_back(row.sector);
        group->varying += row.variesWithHeight ? 1 : 0;
    }
    std::stable_sort(groups.begin(), groups.end(),
        [](const Group& a, const Group& b) { return a.sectors.size() > b.sectors.size(); });
    Json rows = Json::makeArray();
    for ( std::size_t i = 0; i < groups.size(); ++i )
    {
        if ( i == limit )
        {
            truncated = true;
            break;
        }
        const Group& group = groups[i];
        Json row = Json::makeObject();
        row.set("fog", stateJson(group.state));
        row.set("sectorCount", count(group.sectors.size()));
        Json sectors = Json::makeArray();
        for ( std::size_t s = 0; s < std::min(limit, group.sectors.size()); ++s )
        {
            sectors.array.push_back(Json::makeNumber(group.sectors[s]));
        }
        row.set("sectors", std::move(sectors));
        row.set("sectorsWhereItChangesWithHeight", count(group.varying));
        rows.array.push_back(std::move(row));
    }
    return rows;
}

Json stepsJson(const LevelFogAudit& audit, const std::size_t limit)
{
    Json rows = Json::makeArray();
    for ( std::size_t i = 0; i < std::min(limit, audit.steps.size()); ++i )
    {
        const sed::level::LevelFogStep& step = audit.steps[i];
        Json row = Json::makeObject();
        row.set("sector", Json::makeNumber(step.sector));
        row.set("surface", Json::makeNumber(step.surface));
        row.set("otherSector", Json::makeNumber(step.otherSector));
        row.set("playerCrosses", Json::makeBool(step.crossable));
        row.set("switchesFog", Json::makeBool(step.toggles));
        row.set("fogChange", rounded(static_cast<double>(step.factorChange)));
        row.set("colorChange", rounded(static_cast<double>(step.colorChange)));
        row.set("from", stateJson(step.from));
        row.set("to", stateJson(step.to));
        rows.array.push_back(std::move(row));
    }
    return rows;
}

// What both commands report about one entry and its level.
void describeEntry(Json& out, const sed::Level& level, const LevelFogEntry& entry,
    std::vector<std::pair<LevelFogDiagnostic, const char*>> findings, const std::size_t limit)
{
    sed::level::LevelFogAuditOptions options{};
    options.maxSteps = limit;
    const LevelFogAudit audit = sed::level::auditLevelFog(level, entry, options);
    for ( const LevelFogDiagnostic& diagnostic : audit.diagnostics )
    {
        findings.emplace_back(diagnostic, "level");
    }
    Totals totals{};
    bool diagnosticsCut = false;
    bool statesCut = false;
    Json diagnostics = diagnosticsJson(findings, totals, diagnosticsCut);
    Json summary = Json::makeObject();
    summary.set("errors", count(totals.errors));
    summary.set("warnings", count(totals.warnings));
    summary.set("notes", count(totals.notes));
    summary.set("sectors", count(audit.sectors.size()));
    summary.set("foggedSectors", count(audit.foggedSectors));
    summary.set("underwaterSectors", count(audit.underwaterSectors));
    summary.set("differentFogs", count(audit.distinctStates));
    summary.set("portalsWhereFogChanges", count(audit.crossableStepCount));
    summary.set("windowsBetweenDifferentFogs", count(audit.stepCount - audit.crossableStepCount));
    summary.set("levelHasSkySurfaces", Json::makeBool(audit.usesSkySurfaces));
    out.set("summary", std::move(summary));
    out.set("diagnostics", std::move(diagnostics));
    out.set("levelFog", stateJson(sed::level::evaluateLevelFog(entry, -1, false, 0.0f)));
    out.set("fogs", statesJson(audit, limit, statesCut));
    out.set("portalSteps", stepsJson(audit, limit));
    Json truncated = Json::makeObject();
    truncated.set("diagnostics", Json::makeBool(diagnosticsCut));
    truncated.set("fogs", Json::makeBool(statesCut));
    truncated.set("portalSteps", Json::makeBool(audit.stepCount > audit.steps.size() || audit.steps.size() > limit));
    out.set("truncated", std::move(truncated));
}

std::vector<float> distancesOf(const Json& request)
{
    const Json* value = request.find("distances");
    if ( !value )
    {
        return { 1.0f, 2.0f, 4.0f, 8.0f, 16.0f, 32.0f, 64.0f };
    }
    if ( value->type != Json::Type::Array || value->array.empty() || value->array.size() > 32 )
    {
        usage("'distances' must be 1 to 32 numbers");
    }
    std::vector<float> out{};
    for ( const Json& item : value->array )
    {
        out.push_back(static_cast<float>(numberIn(item, 0.0, 10000.0, "a distance")));
    }
    return out;
}

Json probesJson(const sed::Level& level, const LevelFogEntry& entry, const Json& request)
{
    Json rows = Json::makeArray();
    const Json* probes = request.find("probes");
    if ( !probes )
    {
        return rows;
    }
    if ( probes->type != Json::Type::Array || probes->array.size() > kMaxLevelFogProbes )
    {
        usage("'probes' must be an array of at most " + std::to_string(kMaxLevelFogProbes) + " places");
    }
    const std::vector<float> distances = distancesOf(request);
    for ( std::size_t i = 0; i < probes->array.size(); ++i )
    {
        const std::string where = "probes[" + std::to_string(i) + "]";
        const Json& probe = objectField(probes->array[i], where);
        onlyFields(probe, { "sector", "z", "position", "underwater" }, where);
        const Json* sectorField = probe.find("sector");
        const Json* position = probe.find("position");
        if ( (sectorField != nullptr) == (position != nullptr) )
        {
            usage(where + " needs either 'sector' or 'position'");
        }
        std::int32_t sector = -1;
        double z = 0.0;
        if ( sectorField )
        {
            if ( sectorField->type != Json::Type::Number || !sectorField->isInteger() || sectorField->number < 0
                || sectorField->number >= static_cast<double>(level.sectors.size()) )
            {
                refuse("levelFogProbeOutside", where + ".sector is not a sector of the level");
            }
            sector = static_cast<std::int32_t>(sectorField->number);
            const sed::Sector& room = level.sectors[static_cast<std::size_t>(sector)];
            double low = 0.0;
            double high = 0.0;
            bool any = false;
            for ( const sed::Vertex& vertex : room.vertices )
            {
                low = any ? std::min(low, vertex.z) : vertex.z;
                high = any ? std::max(high, vertex.z) : vertex.z;
                any = true;
            }
            z = (low + high) / 2.0;
            if ( const Json* height = probe.find("z") )
            {
                z = numberIn(*height, -1.0e6, 1.0e6, where + ".z");
            }
        }
        else
        {
            if ( position->type != Json::Type::Array || position->array.size() != 3 || probe.find("z") )
            {
                usage(where + ".position must be [x, y, z], without a separate 'z'");
            }
            sed::TVector point{};
            point.x = numberIn(position->array[0], -1.0e6, 1.0e6, where + ".position[0]");
            point.y = numberIn(position->array[1], -1.0e6, 1.0e6, where + ".position[1]");
            point.z = numberIn(position->array[2], -1.0e6, 1.0e6, where + ".position[2]");
            const auto found = sed::level::sectorContainingPoint(level, point);
            if ( !found )
            {
                refuse("levelFogProbeOutside", where + ".position is inside no sector of the level");
            }
            sector = *found;
            z = point.z;
        }
        bool underwater = (level.sectors[static_cast<std::size_t>(sector)].flags & sed::SECF_Underwater) != 0;
        if ( const Json* value = probe.find("underwater") )
        {
            if ( value->type != Json::Type::Bool )
            {
                usage(where + ".underwater must be true or false");
            }
            underwater = value->boolean;
        }
        const LevelFogState state = sed::level::evaluateLevelFog(entry, sector, underwater, static_cast<float>(z));
        Json row = Json::makeObject();
        row.set("sector", Json::makeNumber(sector));
        row.set("z", rounded(z));
        row.set("underwater", Json::makeBool(underwater));
        row.set("fog", stateJson(state));
        Json curve = Json::makeArray();
        for ( const float distance : distances )
        {
            Json point = Json::makeObject();
            point.set("distance", real(distance));
            point.set("fog", rounded(static_cast<double>(sed::level::levelFogFactor(state, distance))));
            curve.array.push_back(std::move(point));
        }
        row.set("curve", std::move(curve));
        const auto distanceFor = [&](const float share) -> Json
        {
            const auto distance = sed::level::levelFogDistanceForFactor(state, share);
            return distance ? rounded(static_cast<double>(*distance)) : Json{};
        };
        row.set("halfFogDistance", distanceFor(0.5f));
        row.set("fullFogDistance", distanceFor(state.maxOpacity));
        rows.array.push_back(std::move(row));
    }
    return rows;
}

constexpr const char* kScope =
    "Level fog is drawn by the OpenJKDF2-MotS-Fixes engine's accelerated renderer when the player has turned "
    "level fog on. Retail Jedi Knight, Mysteries of the Sith and JKWeb do not read fog.json. This is a reading "
    "of the file by the engine's rules, not a game run.";

} // namespace

std::string levelFogNameForPath(const std::string_view levelFileName)
{
    const std::size_t slash = levelFileName.find_last_of("/\\");
    std::string name(slash == std::string_view::npos ? levelFileName : levelFileName.substr(slash + 1));
    const std::size_t dot = name.find_last_of('.');
    if ( dot != std::string::npos && dot != 0 )
    {
        name.resize(dot);
    }
    return lowerAscii(name) + ".jkl";
}

LevelFogPatch levelFogPatchFromJson(const Json& object, const std::string& where)
{
    return patchOf(objectField(object, where), {}, where);
}

Json levelFogNumber(const float value)
{
    return real(value);
}

Json levelFogFindingsJson(const std::vector<LevelFogFinding>& findings, bool& truncated)
{
    Totals totals{};
    return diagnosticsJson(findings, totals, truncated);
}

Json levelFogCheckJson(const sed::Level& level, const std::string_view levelFileName, const std::string_view fogText,
    const Json& request)
{
    onlyFields(request,
        { "schemaVersion", "inputSha256", "sourceRevision", "levelName", "probes", "distances", "limit" },
        "the request");
    const std::string levelName = levelNameOf(request, levelFileName);
    const std::size_t limit = limitOf(request);
    (void)distancesOf(request);

    const sed::level::LevelFogDocument document = sed::level::readLevelFogDocument(fogText);
    std::vector<std::pair<LevelFogDiagnostic, const char*>> findings{};
    for ( const LevelFogDiagnostic& diagnostic : document.diagnostics )
    {
        findings.emplace_back(diagnostic, "file");
    }
    const auto found = document.levels.find(levelName);
    const bool hasEntry = document.loads && found != document.levels.end();

    Json out = Json::makeObject();
    out.set("levelName", Json::makeString(levelName));
    Json engine = Json::makeObject();
    engine.set("readsTheFile", Json::makeBool(document.loads));
    Json names = Json::makeArray();
    for ( const auto& [name, entry] : document.levels )
    {
        (void)entry;
        if ( names.array.size() < limit )
        {
            names.array.push_back(Json::makeString(isValidJsonUtf8(name) ? name : std::string("(not UTF-8)")));
        }
    }
    engine.set("levelCount", count(document.levels.size()));
    engine.set("levels", std::move(names));
    engine.set("hasFogForThisLevel", Json::makeBool(hasEntry));
    out.set("engine", std::move(engine));

    if ( !hasEntry )
    {
        if ( document.loads )
        {
            findings.emplace_back(LevelFogDiagnostic{ LevelFogSeverity::Error, "fogNoEntryForLevel",
                    "the file has no fog for " + levelName + "; this level plays without fog", "levels", 0 },
                "level");
        }
        if ( request.find("probes") )
        {
            refuse("levelFogNoEntry", "the file gives " + levelName + " no fog, so there is nothing to probe");
        }
        Totals totals{};
        bool cut = false;
        Json diagnostics = diagnosticsJson(findings, totals, cut);
        Json summary = Json::makeObject();
        summary.set("errors", count(totals.errors));
        summary.set("warnings", count(totals.warnings));
        summary.set("notes", count(totals.notes));
        summary.set("sectors", count(level.sectors.size()));
        summary.set("foggedSectors", count(0));
        out.set("summary", std::move(summary));
        out.set("diagnostics", std::move(diagnostics));
        Json truncated = Json::makeObject();
        truncated.set("diagnostics", Json::makeBool(cut));
        out.set("truncated", std::move(truncated));
    }
    else
    {
        describeEntry(out, level, found->second, std::move(findings), limit);
        out.set("probes", probesJson(level, found->second, request));
    }
    out.set("scope", Json::makeString(kScope));
    out.set("runtimeVerified", Json::makeBool(false));
    return out;
}

std::optional<std::string> levelFogMergeSource(const Json& request)
{
    const Json* value = request.find("mergeFrom");
    if ( !value )
    {
        return std::nullopt;
    }
    if ( value->type != Json::Type::String || value->str.empty() )
    {
        usage("'mergeFrom' must be the path of an existing fog.json");
    }
    return value->str;
}

LevelFogProfilePlan levelFogProfilePlan(const sed::Level& level, const std::string_view levelFileName,
    const Json& request, const std::optional<std::string>& existingText)
{
    onlyFields(request, { "schemaVersion", "inputSha256", "sourceRevision", "levelName", "fog", "underwater",
                            "heightZones", "sectorGroups", "skyMaterials", "excludeMaterials", "mergeFrom",
                            "mergeFromSha256", "limit" },
        "the request");
    const std::string levelName = levelNameOf(request, levelFileName);
    const std::size_t limit = limitOf(request);
    const Json* fog = request.find("fog");
    if ( !fog )
    {
        usage("the request needs 'fog': the level's own fog fields, such as {\"color\": [176, 190, 214], \"end\": 40}");
    }

    sed::level::LevelFogRequest wanted{};
    wanted.base = patchOf(objectField(*fog, "'fog'"), {}, "fog");
    if ( const Json* value = request.find("underwater") )
    {
        wanted.underwater = patchOf(objectField(*value, "'underwater'"), {}, "underwater");
    }
    if ( const Json* value = request.find("heightZones") )
    {
        if ( value->type != Json::Type::Array || value->array.size() > kMaxLevelFogGroups )
        {
            usage("'heightZones' must be an array of at most " + std::to_string(kMaxLevelFogGroups) + " zones");
        }
        for ( std::size_t i = 0; i < value->array.size(); ++i )
        {
            const std::string where = "heightZones[" + std::to_string(i) + "]";
            const Json& item = objectField(value->array[i], where);
            sed::level::LevelFogHeightZone zone{};
            zone.patch = patchOf(item, { "minZ", "maxZ" }, where);
            if ( const Json* bound = item.find("minZ") )
            {
                zone.minZ = static_cast<float>(numberIn(*bound, -1.0e6, 1.0e6, where + ".minZ"));
            }
            if ( const Json* bound = item.find("maxZ") )
            {
                zone.maxZ = static_cast<float>(numberIn(*bound, -1.0e6, 1.0e6, where + ".maxZ"));
            }
            wanted.heightZones.push_back(std::move(zone));
        }
    }
    if ( const Json* value = request.find("sectorGroups") )
    {
        if ( value->type != Json::Type::Array || value->array.size() > kMaxLevelFogGroups )
        {
            usage("'sectorGroups' must be an array of at most " + std::to_string(kMaxLevelFogGroups) + " groups");
        }
        for ( std::size_t i = 0; i < value->array.size(); ++i )
        {
            const std::string where = "sectorGroups[" + std::to_string(i) + "]";
            const Json& item = objectField(value->array[i], where);
            sed::level::LevelFogSectorGroup group{};
            group.patch = patchOf(item, { "sectors", "layer" }, where);
            const Json* sectors = item.find("sectors");
            const Json* layer = item.find("layer");
            if ( (sectors != nullptr) == (layer != nullptr) )
            {
                usage(where + " needs either 'sectors' or 'layer'");
            }
            if ( sectors )
            {
                if ( sectors->type != Json::Type::Array || sectors->array.empty() )
                {
                    usage(where + ".sectors must be a list of sector numbers");
                }
                for ( const Json& sector : sectors->array )
                {
                    if ( sector.type != Json::Type::Number || !sector.isInteger() || sector.number < 0
                        || sector.number > 2147483647.0 )
                    {
                        usage(where + ".sectors must be whole sector numbers from 0");
                    }
                    group.sectors.push_back(static_cast<std::int32_t>(sector.number));
                }
            }
            else
            {
                if ( layer->type != Json::Type::String || layer->str.empty() )
                {
                    usage(where + ".layer must be the name of an editor layer");
                }
                const auto named = std::find(level.layers.begin(), level.layers.end(), layer->str);
                if ( named == level.layers.end() )
                {
                    refuse("levelFogLayerMissing", where + ": the level has no layer named '" + layer->str + "'");
                }
                const auto index = static_cast<std::int32_t>(named - level.layers.begin());
                for ( std::size_t s = 0; s < level.sectors.size(); ++s )
                {
                    if ( level.sectors[s].layer == index )
                    {
                        group.sectors.push_back(static_cast<std::int32_t>(s));
                    }
                }
                if ( group.sectors.empty() )
                {
                    refuse("levelFogLayerEmpty", where + ": no sector is on the layer '" + layer->str + "'");
                }
            }
            wanted.sectorGroups.push_back(std::move(group));
        }
    }
    for ( const auto& [name, into] : { std::pair{ "skyMaterials", &wanted.skyMaterials },
              std::pair{ "excludeMaterials", &wanted.excludeMaterials } } )
    {
        if ( const Json* value = request.find(name) )
        {
            if ( value->type != Json::Type::Array || value->array.size() > kMaxLevelFogGroups )
            {
                usage(std::string("'") + name + "' must be an array of MAT file names");
            }
            for ( const Json& item : value->array )
            {
                if ( item.type != Json::Type::String )
                {
                    usage(std::string("'") + name + "' must be an array of MAT file names");
                }
                into->push_back(item.str);
            }
        }
    }

    const sed::level::LevelFogBuild built = sed::level::buildLevelFogEntry(level, wanted);
    if ( !built.ok )
    {
        refuse(built.errorCode, built.error);
    }
    const sed::level::LevelFogWrite written = sed::level::writeLevelFogDocument(levelName, built.entry,
        existingText ? std::string_view(*existingText) : std::string_view{});
    if ( !written.ok )
    {
        refuse(written.errorCode, written.error);
    }

    LevelFogProfilePlan plan{};
    plan.text = written.text;
    Json& out = plan.report;
    out = Json::makeObject();
    out.set("levelName", Json::makeString(levelName));
    out.set("bytes", count(written.text.size()));
    out.set("mergedIntoExistingFile", Json::makeBool(existingText.has_value()));
    out.set("replacedExistingEntry", Json::makeBool(written.replaced));
    Json keys = Json::makeArray();
    for ( const sed::level::LevelFogSectorOverride& item : built.entry.sectors )
    {
        if ( keys.array.size() < limit )
        {
            keys.array.push_back(Json::makeString(item.key));
        }
    }
    out.set("sectorKeyCount", count(built.entry.sectors.size()));
    out.set("sectorKeys", std::move(keys));
    // The written file read back the way the engine reads it, so the plan shows what the game will do with it.
    const sed::level::LevelFogDocument document = sed::level::readLevelFogDocument(written.text);
    std::vector<std::pair<LevelFogDiagnostic, const char*>> findings{};
    for ( const LevelFogDiagnostic& diagnostic : document.diagnostics )
    {
        if ( diagnostic.path.rfind("levels/" + levelName, 0) == 0 )
        {
            findings.emplace_back(diagnostic, "file");
        }
    }
    describeEntry(out, level, built.entry, std::move(findings), limit);
    out.set("text", Json::makeString(written.text));
    out.set("install",
        Json::makeString("Pack the file into the level's GOB or GOO as misc\\fog.json, or put it in the game folder "
                         "as jkgm/fog.json. One file serves every level of an episode: pass it as mergeFrom to "
                         "add the next."));
    out.set("scope", Json::makeString(kScope));
    out.set("runtimeVerified", Json::makeBool(false));
    return plan;
}

} // namespace sed_agent
