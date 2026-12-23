#include "agent_modern_gfx.hpp"

#include "agent_level_fog.hpp"
#include "agent_workspace.hpp"
#include "sed/assets/cmp.hpp"
#include "sed/assets/jed.hpp"
#include "sed/assets/jkgm_pbr.hpp"
#include "sed/assets/jkl.hpp"
#include "sed/assets/png.hpp"
#include "sed/assets/sed.hpp"
#include "sed/level/level_fog.hpp"
#include "sed/level/level_fog_scaffold.hpp"
#include "sed/text.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <map>
#include <optional>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace sed_agent
{
namespace
{

namespace fs = std::filesystem;

constexpr std::size_t kMaxLevelBytes = 64u * 1024u * 1024u;
constexpr std::size_t kMaxMatBytes = 64u * 1024u * 1024u;
constexpr std::size_t kMaxCmpBytes = 2u * 1024u * 1024u;
constexpr std::size_t kMaxPngBytes = 32u * 1024u * 1024u;
// Heights and distances a request may ask about. No level is this large.
constexpr double kMaxFogCoordinate = 1.0e6;

[[noreturn]] void failUsage(const std::string& msg, const std::string& code = "modernGfxInvalidRequest")
{
    throw AgentError{ kExitUsage, msg, code };
}

[[noreturn]] void failInput(const std::string& msg, const std::string& code = "modernGfxInputError")
{
    throw AgentError{ kExitInput, msg, code };
}

[[noreturn]] void failRefusal(const std::string& msg, const std::string& code = "modernGfxRefused")
{
    throw AgentError{ kExitRefusal, msg, code };
}

std::span<const std::byte> asBytes(const std::string& text) noexcept
{
    return std::as_bytes(std::span(text.data(), text.size()));
}

sed::Level loadLevelFromPath(const fs::path& path)
{
    const std::string raw = readFileBytes(path, kMaxLevelBytes);
    const std::string ext = sed::text::lowerAscii(path.extension().string());
    try
    {
        if ( ext == ".sed" )
        {
            return sed::assets::loadFromSedBytes(asBytes(raw));
        }
        if ( ext == ".jed" || ext == ".ned" )
        {
            std::istringstream iss(raw);
            return sed::assets::loadFromJED(iss);
        }
        std::istringstream iss(raw);
        return sed::assets::loadFromJKL(iss);
    }
    catch ( const std::exception& ex )
    {
        failInput("cannot parse level '" + path.string() + "': " + ex.what());
    }
}

std::string severityName(const sed::assets::JkgmSeverity sev)
{
    switch ( sev )
    {
        case sed::assets::JkgmSeverity::Info: return "info";
        case sed::assets::JkgmSeverity::Warning: return "warning";
        case sed::assets::JkgmSeverity::Error: return "error";
    }
    return "error";
}

Json jkgmDiagToJson(const sed::assets::JkgmDiagnostic& d)
{
    Json obj = Json::makeObject();
    obj.set("severity", Json::makeString(severityName(d.severity)));
    obj.set("code", Json::makeString(d.code));
    obj.set("path", Json::makeString(d.path));
    obj.set("message", Json::makeString(d.message));
    return obj;
}

// Every value of a fog, those its mode does not read included.
Json fogStateToJson(const sed::level::LevelFogState& state)
{
    Json obj = Json::makeObject();
    obj.set("enabled", Json::makeBool(state.enabled));
    obj.set("mode", Json::makeString(std::string(sed::level::levelFogModeName(state.mode))));
    obj.set("radial", Json::makeBool(state.radial));
    Json color = Json::makeArray();
    color.array = { levelFogNumber(state.color.r), levelFogNumber(state.color.g), levelFogNumber(state.color.b) };
    obj.set("color", std::move(color));
    obj.set("start", levelFogNumber(state.start));
    obj.set("end", levelFogNumber(state.end));
    obj.set("density", levelFogNumber(state.density));
    obj.set("maxOpacity", levelFogNumber(state.maxOpacity));
    obj.set("skyFogFactor", levelFogNumber(state.skyFogFactor));
    obj.set("emissiveAttenuation", levelFogNumber(state.emissiveAttenuation));
    obj.set("transitionSec", levelFogNumber(state.transitionSec));
    return obj;
}

Json normalAuditToJson(const sed::assets::JkgmNormalMapAudit& a)
{
    Json obj = Json::makeObject();
    obj.set("valid", Json::makeBool(a.valid));
    obj.set("width", Json::makeNumber(a.width));
    obj.set("height", Json::makeNumber(a.height));
    obj.set("meanNormalZ", Json::makeNumber(std::round(a.meanNormalZ * 10000.0) / 10000.0));
    obj.set("meanLengthError", Json::makeNumber(std::round(a.meanLengthError * 10000.0) / 10000.0));
    obj.set("positiveZFraction", Json::makeNumber(std::round(a.positiveZFraction * 10000.0) / 10000.0));
    if ( a.openGlPlusYCorrelation )
    {
        obj.set("openGlPlusYCorrelation",
            Json::makeNumber(std::round(*a.openGlPlusYCorrelation * 10000.0) / 10000.0));
    }
    obj.set("likelyDirectXMinusY", Json::makeBool(a.likelyDirectXMinusY));
    Json diags = Json::makeArray();
    for ( const auto& d : a.diagnostics ) diags.array.push_back(jkgmDiagToJson(d));
    obj.set("diagnostics", std::move(diags));
    return obj;
}

// The sector a request names, or -1 for a camera outside every sector.
std::int32_t fogSectorOf(const Json& value, const std::string& field)
{
    if ( value.type != Json::Type::Number || !value.isInteger() || value.number < -1.0
        || value.number > static_cast<double>(std::numeric_limits<std::int32_t>::max()) )
    {
        failUsage(field + " must be a sector number, or -1 for none");
    }
    return static_cast<std::int32_t>(value.number);
}

// The name a `levelKey` or `fogLevelKey` stands for. Both take a file name with or without its folder and extension.
std::string fogNameOf(const Json& value, const std::string& field)
{
    std::string name = value.type == Json::Type::String ? sed::text::lowerAscii(value.str) : std::string{};
    if ( name.empty() || name.back() == '/' || name.back() == '\\' )
    {
        failUsage(field + " must be a level's file name, such as canyon.jkl");
    }
    // A name typed without its extension may have a dot of its own, as in "ctf_v1.2".
    constexpr std::array<std::string_view, 4> kLevelExtensions{ ".jkl", ".sed", ".jed", ".ned" };
    if ( std::none_of(kLevelExtensions.begin(), kLevelExtensions.end(),
             [&name](const std::string_view extension) { return std::string_view(name).ends_with(extension); }) )
    {
        name += ".jkl";
    }
    return levelFogNameForPath(name);
}

std::int32_t findCameraSector(const sed::Level& level, const sed::TVector& pos) noexcept
{
    for ( std::size_t si = 0u; si < level.sectors.size(); ++si )
    {
        const sed::Sector& sec = level.sectors[si];
        if ( sec.vertices.empty() ) continue;
        double minX = sec.vertices[0].x, maxX = minX;
        double minY = sec.vertices[0].y, maxY = minY;
        double minZ = sec.vertices[0].z, maxZ = minZ;
        for ( const sed::Vertex& v : sec.vertices )
        {
            minX = std::min(minX, v.x); maxX = std::max(maxX, v.x);
            minY = std::min(minY, v.y); maxY = std::max(maxY, v.y);
            minZ = std::min(minZ, v.z); maxZ = std::max(maxZ, v.z);
        }
        if ( pos.x >= minX - 1e-4 && pos.x <= maxX + 1e-4
             && pos.y >= minY - 1e-4 && pos.y <= maxY + 1e-4
             && pos.z >= minZ - 1e-4 && pos.z <= maxZ + 1e-4 )
        {
            return static_cast<std::int32_t>(si);
        }
    }
    return -1;
}

} // namespace

Json fogAuthorRequestSchema()
{
    return parseJson(R"JSON({
  "$schema": "https://json-schema.org/draft/2020-12/schema",
  "title": "RED per-level depth fog (misc/fog.json) authoring request",
  "description": "Shared fog-author and sed_fog_author request for validating, scaffolding, and evaluating OpenJKDF2-MotS-Fixes misc/fog.json (schemaVersion 1) depth fog profiles.",
  "type": "object",
  "additionalProperties": false,
  "properties": {
    "schemaVersion": { "type": "integer", "const": 1 },
    "action": {
      "type": "string",
      "enum": ["validate", "scaffold", "evaluate"],
      "description": "validate checks fogPath/fogText (and optionally levelPath); scaffold generates a level-aware misc/fog.json from levelPath; evaluate resolves effective FogProfile and fogFactor for a camera state."
    },
    "levelPath": { "type": "string", "minLength": 1, "description": "Optional JKL/SED/JED level path for level-aware validation or scaffolding." },
    "levelKey": { "type": "string", "minLength": 1, "description": "Optional JKL basename key inside levels{} (defaults to levelPath basename or sole entry)." },
    "fogPath": { "type": "string", "minLength": 1, "description": "Path to an existing misc/fog.json file (<= 4 MiB)." },
    "fogText": { "type": "string", "minLength": 1, "description": "Inline misc/fog.json text (alternative to fogPath)." },
    "preset": { "type": "string", "enum": ["mist", "canyon", "underwater", "horror", "clear"], "default": "mist" },
    "base": {
      "type": "object",
      "additionalProperties": false,
      "properties": {
        "enabled": { "type": "boolean" },
        "mode": { "type": "string", "enum": ["linear", "exp2", "off"] },
        "radial": { "type": "boolean" },
        "color": { "type": "array", "items": { "type": "number" }, "minItems": 3, "maxItems": 3 },
        "start": { "type": "number", "minimum": -10000, "maximum": 10000 },
        "end": { "type": "number", "minimum": 0.001, "maximum": 10000 },
        "density": { "type": "number", "minimum": 0, "maximum": 10 },
        "maxOpacity": { "type": "number", "minimum": 0, "maximum": 1 },
        "skyFogFactor": { "type": "number", "minimum": 0, "maximum": 1 },
        "emissiveAttenuation": { "type": "number", "minimum": 0, "maximum": 1 },
        "transitionSec": { "type": "number", "minimum": 0, "maximum": 10 }
      }
    },
    "evaluate": {
      "type": "object",
      "additionalProperties": false,
      "properties": {
        "sector": { "type": "integer", "minimum": -1, "maximum": 2147483647, "default": -1 },
        "underwater": { "type": "boolean", "default": false },
        "cameraZ": { "type": "number", "minimum": -1000000, "maximum": 1000000, "default": 0 },
        "distance": { "type": "number", "minimum": 0, "maximum": 1000000 },
        "surfaceClass": { "type": "string", "enum": ["normal", "sky", "exempt"], "default": "normal" }
      }
    }
  },
  "x-runtimeConstraints": "fog.json files are capped at 4 MiB matching sithFog.cpp. Writing an output file is create-only and refuses existing destinations (exit 5)."
})JSON");
}

Json jkgmPbrRequestSchema()
{
    return parseJson(R"JSON({
  "$schema": "https://json-schema.org/draft/2020-12/schema",
  "title": "RED Modern Graphics JKGM PBR sidecar request",
  "description": "Shared jkgm-pbr and sed_jkgm_pbr request for validating metadata.json, computing exact jkgm.cpp replaces_signatures MD5s, auditing levels against std3D_sceneInferPbrDefaults/Vulkan RT/GL light caps, and scaffolding PBR PNG sidecars from 8-bit MAT+CMP.",
  "type": "object",
  "additionalProperties": false,
  "required": ["action"],
  "properties": {
    "schemaVersion": { "type": "integer", "const": 1 },
    "action": {
      "type": "string",
      "enum": ["validate", "signature", "audit-level", "scaffold"]
    },
    "metadataPath": { "type": "string", "minLength": 1, "description": "Path to jkgm/materials/<pack>/metadata.json or materials.json." },
    "metadataText": { "type": "string", "minLength": 1, "description": "Inline metadata.json text." },
    "packDir": { "type": "string", "minLength": 1, "description": "Optional pack directory for verifying referenced PNG maps and auditing tangent-space OpenGL +Y normal maps." },
    "checkNormalMaps": { "type": "boolean", "default": true },
    "matPath": { "type": "string", "minLength": 1, "description": "Path to a .mat file (for signature or scaffold)." },
    "cmpPath": { "type": "string", "minLength": 1, "description": "Path to a .cmp colormap (required for 8-bit indexed MAT signatures and row-0 fullbright emissive extraction)." },
    "cel": { "type": "integer", "minimum": 0, "maximum": 15, "description": "Optional cel index (default 0 for scaffold; omitted computes all cels for signature)." },
    "levelPath": { "type": "string", "minLength": 1, "description": "Path to a JKL/SED/JED level (for audit-level)." },
    "matName": { "type": "string", "minLength": 1, "description": "Virtual MAT path recorded in replaces[0].name (e.g. mat/panel01.mat)." },
    "stem": { "type": "string", "minLength": 1, "description": "Filename stem for scaffolded PNGs (defaults to MAT stem)." },
    "textureSubdir": { "type": "string", "default": "textures" },
    "generateNormal": { "type": "boolean", "default": true },
    "normalStrength": { "type": "number", "exclusiveMinimum": 0, "maximum": 16, "default": 2.0 },
    "generateRoughness": { "type": "boolean", "default": true },
    "emissiveFactor": { "type": "array", "items": { "type": "number", "minimum": 0 }, "minItems": 3, "maxItems": 3 },
    "roughnessFactor": { "type": "number", "minimum": 0.04, "maximum": 1.0 },
    "metallicFactor": { "type": "number", "minimum": 0.0, "maximum": 1.0 }
  },
  "x-runtimeConstraints": "Scaffold with an output directory writes metadata.json and generated PNGs create-only and refuses if any target file already exists (exit 5). Pack paths with '..' or root prefixes are rejected."
})JSON");
}

Json cmdFogAuthor(const std::vector<std::string>& args)
{
    if ( args.empty() || args.size() > 2u )
    {
        failUsage("fog-author requires <request.json|-> [new-output.json]");
    }
    const Json request = readRequest(args[0]);
    if ( !request.isObject() )
    {
        failUsage("fog-author request must be a JSON object");
    }
    for ( const auto& [key, val] : request.object )
    {
        (void)val;
        if ( key != "schemaVersion" && key != "action" && key != "levelPath" && key != "levelKey"
             && key != "fogPath" && key != "fogText" && key != "preset" && key != "base" && key != "evaluate" )
        {
            failUsage("unknown field '" + key + "' in fog-author request");
        }
    }
    if ( const Json* sv = request.find("schemaVersion") )
    {
        if ( sv->type != Json::Type::Number || !sv->isInteger() || sv->number != 1.0 )
        {
            failUsage("fog-author unsupported schemaVersion (expected 1)");
        }
    }

    std::string action{};
    if ( const Json* a = request.find("action") )
    {
        if ( a->type != Json::Type::String ) failUsage("fog-author 'action' must be a string");
        action = sed::text::lowerAscii(a->str);
    }
    else
    {
        action = (request.find("fogPath") || request.find("fogText")) ? "validate" : "scaffold";
    }
    if ( action != "validate" && action != "scaffold" && action != "evaluate" )
    {
        failUsage("fog-author 'action' must be validate, scaffold, or evaluate");
    }

    std::optional<sed::Level> level{};
    fs::path levelPath{};
    if ( const Json* lp = request.find("levelPath") )
    {
        if ( lp->type != Json::Type::String || lp->str.empty() )
            failUsage("fog-author 'levelPath' must be a non-empty string");
        levelPath = lp->str;
        level = loadLevelFromPath(levelPath);
    }

    // The entry the request is about: the one it names, or the level file's.
    std::string levelName{};
    if ( const Json* key = request.find("levelKey") )
    {
        levelName = fogNameOf(*key, "fog-author 'levelKey'");
    }
    else if ( level )
    {
        levelName = levelFogNameForPath(levelPath.filename().string());
    }

    std::string fogText{};
    if ( action == "scaffold" )
    {
        if ( !level )
        {
            failUsage("fog-author action='scaffold' requires 'levelPath'");
        }
        sed::level::LevelFogScaffoldOptions options{};
        if ( const Json* value = request.find("preset") )
        {
            const auto preset = value->type == Json::Type::String
                ? sed::level::levelFogPresetFromName(sed::text::lowerAscii(value->str))
                : std::nullopt;
            if ( !preset )
            {
                failUsage("fog-author 'preset' must be mist, canyon, underwater, horror, or clear");
            }
            options.preset = *preset;
        }
        if ( const Json* value = request.find("base") )
        {
            options.base = levelFogPatchFromJson(*value, "base");
        }
        const sed::level::LevelFogWrite written
            = sed::level::writeLevelFogDocument({ { levelName, sed::level::scaffoldLevelFog(*level, options) } });
        if ( !written.ok )
        {
            failRefusal(written.error, written.errorCode);
        }
        fogText = written.text;
    }
    else
    {
        const Json* fogPath = request.find("fogPath");
        const Json* inlineText = request.find("fogText");
        if ( fogPath && inlineText )
        {
            failUsage("fog-author accepts either 'fogPath' or 'fogText', not both");
        }
        if ( !fogPath && !inlineText )
        {
            failUsage("fog-author action='" + action + "' requires 'fogPath' or 'fogText'");
        }
        if ( fogPath )
        {
            if ( fogPath->type != Json::Type::String || fogPath->str.empty() )
            {
                failUsage("fog-author 'fogPath' must be a non-empty string");
            }
            fogText = readFileBytes(fogPath->str, sed::level::kLevelFogMaxFileBytes + 1u);
        }
        else
        {
            if ( inlineText->type != Json::Type::String )
            {
                failUsage("fog-author 'fogText' must be a string");
            }
            fogText = inlineText->str;
        }
    }

    // What the engine makes of the text, a new one's as well as an existing one's.
    const sed::level::LevelFogDocument document = sed::level::readLevelFogDocument(fogText);
    std::vector<LevelFogFinding> findings{};
    for ( const sed::level::LevelFogDiagnostic& finding : document.diagnostics )
    {
        findings.emplace_back(finding, "file");
    }
    if ( level && document.loads )
    {
        const auto named = document.levels.find(levelName);
        const sed::level::LevelFogEntry* checked = named != document.levels.end() ? &named->second : nullptr;
        if ( !checked )
        {
            std::string message = "the file has no fog for " + levelName + "; this level plays without fog";
            if ( document.levels.size() == 1u )
            {
                checked = &document.levels.begin()->second;
                message += ". Its only entry, " + document.levels.begin()->first
                    + ", was checked instead; name that in 'levelKey' when the level ships under it";
            }
            findings.emplace_back(sed::level::LevelFogDiagnostic{ sed::level::LevelFogSeverity::Error,
                                      "fogNoEntryForLevel", std::move(message), "levels", 0u },
                "level");
        }
        if ( checked )
        {
            for ( const sed::level::LevelFogDiagnostic& finding :
                sed::level::auditLevelFog(*level, *checked).diagnostics )
            {
                findings.emplace_back(finding, "level");
            }
        }
    }

    // The same fog as RED writes it, without anything the engine does not read.
    sed::level::LevelFogWrite canonical{};
    if ( document.loads )
    {
        canonical = sed::level::writeLevelFogDocument(document.levels);
        if ( !canonical.ok )
        {
            findings.emplace_back(sed::level::LevelFogDiagnostic{ sed::level::LevelFogSeverity::Warning,
                                      canonical.errorCode, canonical.error, "", 0u },
                "file");
        }
    }

    const auto firstError = std::find_if(findings.begin(), findings.end(),
        [](const LevelFogFinding& finding)
        { return finding.first.severity == sed::level::LevelFogSeverity::Error; });
    const bool valid = document.loads && firstError == findings.end();

    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("fog-author"));
    out.set("action", Json::makeString(action));
    out.set("valid", Json::makeBool(valid));
    out.set("schemaVersion", Json::makeNumber(1));

    bool findingsCut = false;
    out.set("diagnostics", levelFogFindingsJson(findings, findingsCut));
    out.set("diagnosticsTruncated", Json::makeBool(findingsCut));

    Json levelsArr = Json::makeArray();
    for ( const auto& [name, entry] : document.levels )
    {
        sed::level::LevelFogEntry base{};
        base.base = entry.base;
        Json row = Json::makeObject();
        row.set("levelKey", Json::makeString(name));
        row.set("base", fogStateToJson(sed::level::evaluateLevelFog(base, -1, false, 0.0f)));
        row.set("hasUnderwater", Json::makeBool(entry.underwater.has_value()));
        row.set("heightZoneCount", Json::makeNumber(static_cast<double>(entry.heightZones.size())));
        row.set("sectorOverrideCount", Json::makeNumber(static_cast<double>(entry.sectors.size())));
        for ( const auto& [field, names] : { std::pair{ "skyMaterials", &entry.skyMaterials },
                  std::pair{ "excludeMaterials", &entry.excludeMaterials } } )
        {
            Json list = Json::makeArray();
            for ( const std::string& material : *names )
            {
                list.array.push_back(Json::makeString(material));
            }
            row.set(field, std::move(list));
        }
        levelsArr.array.push_back(std::move(row));
    }
    out.set("levels", std::move(levelsArr));

    if ( action == "evaluate" && document.loads )
    {
        const auto evaluatedEntry = levelName.empty() ? document.levels.begin() : document.levels.find(levelName);
        if ( evaluatedEntry == document.levels.end() )
        {
            failInput("fog-author evaluate: level key '" + levelName + "' not found in fog.json");
        }
        std::int32_t sectorId = -1;
        bool underwater = false;
        float cameraZ = 0.0f;
        std::optional<float> distance{};
        sed::level::LevelFogSurface surface = sed::level::LevelFogSurface::Normal;
        if ( const Json* ev = request.find("evaluate") )
        {
            if ( !ev->isObject() ) failUsage("fog-author 'evaluate' must be an object");
            if ( const Json* s = ev->find("sector") )
            {
                sectorId = fogSectorOf(*s, "fog-author evaluate.sector");
            }
            if ( const Json* u = ev->find("underwater") )
            {
                if ( u->type != Json::Type::Bool ) failUsage("fog-author evaluate.underwater must be boolean");
                underwater = u->boolean;
            }
            if ( const Json* z = ev->find("cameraZ") )
            {
                if ( z->type != Json::Type::Number || !(std::abs(z->number) <= kMaxFogCoordinate) )
                {
                    failUsage("fog-author evaluate.cameraZ must be a number from -1000000 to 1000000");
                }
                cameraZ = static_cast<float>(z->number);
            }
            if ( const Json* d = ev->find("distance") )
            {
                if ( d->type != Json::Type::Number || !(d->number >= 0.0 && d->number <= kMaxFogCoordinate) )
                {
                    failUsage("fog-author evaluate.distance must be a number from 0 to 1000000");
                }
                distance = static_cast<float>(d->number);
            }
            if ( const Json* sc = ev->find("surfaceClass") )
            {
                if ( sc->type != Json::Type::String ) failUsage("fog-author evaluate.surfaceClass must be string");
                const std::string name = sed::text::lowerAscii(sc->str);
                if ( name == "sky" )
                {
                    surface = sed::level::LevelFogSurface::Sky;
                }
                else if ( name == "exempt" )
                {
                    surface = sed::level::LevelFogSurface::Exempt;
                }
                else if ( name != "normal" )
                {
                    failUsage("fog-author evaluate.surfaceClass must be normal, sky, or exempt");
                }
            }
        }
        const sed::level::LevelFogState resolved
            = sed::level::evaluateLevelFog(evaluatedEntry->second, sectorId, underwater, cameraZ);
        Json evalOut = Json::makeObject();
        evalOut.set("levelKey", Json::makeString(evaluatedEntry->first));
        evalOut.set("sector", Json::makeNumber(sectorId));
        evalOut.set("underwater", Json::makeBool(underwater));
        evalOut.set("cameraZ", Json::makeNumber(cameraZ));
        evalOut.set("profile", fogStateToJson(resolved));
        if ( distance )
        {
            evalOut.set("distance", Json::makeNumber(*distance));
            evalOut.set("fogFactor", levelFogNumber(sed::level::levelFogFactor(resolved, *distance, surface)));
        }
        out.set("evaluated", std::move(evalOut));
    }

    if ( canonical.ok )
    {
        out.set("fogJson", Json::makeString(canonical.text));
    }

    if ( args.size() == 2u )
    {
        if ( !valid )
        {
            failRefusal("fog-author refuses to write output while validation errors are present: "
                    + (firstError != findings.end() ? firstError->first.message : "the engine ignores this fog.json"),
                "fogValidationFailed");
        }
        if ( !canonical.ok )
        {
            failRefusal(canonical.error, canonical.errorCode);
        }
        const fs::path outputPath = args[1];
        if ( fs::exists(outputPath) )
        {
            failRefusal("fog-author output already exists; refusing to overwrite: " + outputPath.string());
        }
        if ( outputPath.has_parent_path() )
        {
            fs::create_directories(outputPath.parent_path());
        }
        writeNewFileAtomic(outputPath, canonical.text);
        out.set("output", Json::makeString(outputPath.string()));
        out.set("outputSha256", Json::makeString(sha256Hex(canonical.text)));
        out.set("bytes", Json::makeNumber(static_cast<double>(canonical.text.size())));
    }

    return out;
}

Json cmdJkgmPbr(const std::vector<std::string>& args)
{
    if ( args.empty() || args.size() > 2u )
    {
        failUsage("jkgm-pbr requires <request.json|-> [output-dir]");
    }
    const Json request = readRequest(args[0]);
    if ( !request.isObject() )
    {
        failUsage("jkgm-pbr request must be a JSON object");
    }
    for ( const auto& [key, val] : request.object )
    {
        (void)val;
        if ( key != "schemaVersion" && key != "action" && key != "metadataPath" && key != "metadataText"
             && key != "packDir" && key != "checkNormalMaps" && key != "matPath" && key != "cmpPath"
             && key != "cel" && key != "levelPath" && key != "matName" && key != "stem"
             && key != "textureSubdir" && key != "generateNormal" && key != "normalStrength"
             && key != "generateRoughness" && key != "emissiveFactor" && key != "roughnessFactor"
             && key != "metallicFactor" )
        {
            failUsage("unknown field '" + key + "' in jkgm-pbr request");
        }
    }
    if ( const Json* sv = request.find("schemaVersion") )
    {
        if ( sv->type != Json::Type::Number || !sv->isInteger() || sv->number != 1.0 )
            failUsage("jkgm-pbr unsupported schemaVersion (expected 1)");
    }

    const Json* actJson = request.find("action");
    if ( !actJson || actJson->type != Json::Type::String )
    {
        failUsage("jkgm-pbr requires string 'action' (validate|signature|audit-level|scaffold)");
    }
    const std::string action = sed::text::lowerAscii(actJson->str);
    if ( action != "validate" && action != "signature" && action != "audit-level" && action != "scaffold" )
    {
        failUsage("jkgm-pbr 'action' must be validate, signature, audit-level, or scaffold");
    }
    if ( action != "scaffold" && args.size() > 1u )
    {
        failUsage("jkgm-pbr action '" + action + "' does not accept an output directory (only 'scaffold' writes files)");
    }

    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("jkgm-pbr"));
    out.set("action", Json::makeString(action));

    if ( action == "validate" )
    {
        const Json* mp = request.find("metadataPath");
        const Json* mt = request.find("metadataText");
        if ( (!mp && !mt) || (mp && mt) )
            failUsage("jkgm-pbr validate requires exactly one of 'metadataPath' or 'metadataText'");
        std::string text{};
        fs::path inferredPackDir{};
        if ( mp )
        {
            if ( mp->type != Json::Type::String || mp->str.empty() )
                failUsage("jkgm-pbr 'metadataPath' must be a non-empty string");
            text = readFileBytes(mp->str, sed::assets::kJkgmMetadataMaxBytes + 1u);
            inferredPackDir = fs::path(mp->str).parent_path();
        }
        else
        {
            if ( mt->type != Json::Type::String ) failUsage("jkgm-pbr 'metadataText' must be a string");
            text = mt->str;
        }

        auto parsed = sed::assets::parseJkgmMetadataJson(text);
        bool checkNormals = true;
        if ( const Json* cn = request.find("checkNormalMaps") )
        {
            if ( cn->type != Json::Type::Bool ) failUsage("jkgm-pbr 'checkNormalMaps' must be boolean");
            checkNormals = cn->boolean;
        }

        fs::path packDir{};
        if ( const Json* pd = request.find("packDir") )
        {
            if ( pd->type != Json::Type::String || pd->str.empty() )
                failUsage("jkgm-pbr 'packDir' must be a non-empty string");
            packDir = pd->str;
        }
        else if ( mp && !inferredPackDir.empty() && fs::is_directory(inferredPackDir) )
        {
            packDir = inferredPackDir;
        }

        Json normalAudits = Json::makeArray();
        if ( !packDir.empty() && parsed.ok )
        {
            for ( std::size_t i = 0u; i < parsed.document.materials.size(); ++i )
            {
                const auto& m = parsed.document.materials[i];
                const std::string p = "materials[" + std::to_string(i) + "]";
                std::optional<sed::assets::RgbaImage> decodedAlbedo{};
                const auto checkPngFile = [&](const char* field, const std::string& rel,
                                              std::optional<sed::assets::RgbaImage>* keepDecoded)
                {
                    if ( rel.empty() ) return;
                    const fs::path full = packDir / rel;
                    if ( !fs::is_regular_file(full) )
                    {
                        parsed.diagnostics.push_back({ sed::assets::JkgmSeverity::Error, "jkgmMissingTextureFile",
                            p + "." + field, "referenced PNG does not exist: " + rel });
                        parsed.ok = false;
                        return;
                    }
                    try
                    {
                        const std::string bytes = readFileBytes(full, kMaxPngBytes);
                        auto decoded = sed::assets::decodePng(asBytes(bytes));
                        if ( keepDecoded ) *keepDecoded = std::move(decoded);
                    }
                    catch ( const std::exception& ex )
                    {
                        parsed.diagnostics.push_back({ sed::assets::JkgmSeverity::Error, "jkgmInvalidPng",
                            p + "." + field, "failed to decode PNG '" + rel + "': " + ex.what() });
                        parsed.ok = false;
                    }
                };
                checkPngFile("albedo_map", m.albedoMap, &decodedAlbedo);
                checkPngFile("emissive_map", m.emissiveMap, nullptr);
                checkPngFile("roughness_map", m.roughnessMap, nullptr);
                checkPngFile("metallic_map", m.metallicMap, nullptr);
                checkPngFile("displacement_map", m.displacementMap, nullptr);

                std::optional<sed::assets::RgbaImage> decodedNormal{};
                checkPngFile("normal_map", m.normalMap, checkNormals ? &decodedNormal : nullptr);
                if ( checkNormals && decodedNormal )
                {
                    const auto audit = sed::assets::inspectTangentNormalMap(
                        *decodedNormal, decodedAlbedo ? &*decodedAlbedo : nullptr);
                    Json row = normalAuditToJson(audit);
                    row.set("materialIndex", Json::makeNumber(static_cast<double>(i)));
                    row.set("normalMap", Json::makeString(m.normalMap));
                    normalAudits.array.push_back(std::move(row));
                    if ( !audit.valid )
                    {
                        parsed.ok = false;
                    }
                    for ( const auto& d : audit.diagnostics )
                    {
                        auto copy = d;
                        copy.path = p + ".normal_map";
                        if ( copy.severity == sed::assets::JkgmSeverity::Error ) parsed.ok = false;
                        parsed.diagnostics.push_back(std::move(copy));
                    }
                }
            }
        }

        out.set("valid", Json::makeBool(parsed.ok));
        out.set("materialCount", Json::makeNumber(static_cast<double>(parsed.document.materials.size())));
        Json dArr = Json::makeArray();
        for ( const auto& d : parsed.diagnostics ) dArr.array.push_back(jkgmDiagToJson(d));
        out.set("diagnostics", std::move(dArr));
        if ( !normalAudits.array.empty() ) out.set("normalAudits", std::move(normalAudits));
        return out;
    }

    if ( action == "signature" )
    {
        const Json* mp = request.find("matPath");
        if ( !mp || mp->type != Json::Type::String || mp->str.empty() )
            failUsage("jkgm-pbr signature requires non-empty string 'matPath'");
        const std::string matRaw = readFileBytes(mp->str, kMaxMatBytes);

        std::optional<sed::assets::CmpPalette> palette{};
        if ( const Json* cp = request.find("cmpPath") )
        {
            if ( cp->type != Json::Type::String || cp->str.empty() )
                failUsage("jkgm-pbr 'cmpPath' must be a non-empty string");
            const std::string cmpRaw = readFileBytes(cp->str, kMaxCmpBytes);
            palette = sed::assets::parseCmpPalette(asBytes(cmpRaw));
            if ( !palette ) failInput("cannot parse CMP palette: " + cp->str);
        }

        std::optional<std::int32_t> onlyCel{};
        if ( const Json* c = request.find("cel") )
        {
            if ( c->type != Json::Type::Number || !c->isInteger() || c->number < 0.0 || c->number >= 16.0 )
                failUsage("jkgm-pbr 'cel' must be an integer in 0..15");
            onlyCel = static_cast<std::int32_t>(c->number);
        }

        std::vector<sed::assets::JkgmCelSignature> sigs{};
        try
        {
            sigs = sed::assets::computeJkgmMatCelSignatures(asBytes(matRaw), palette ? &*palette : nullptr);
        }
        catch ( const std::exception& ex )
        {
            failInput(std::string("jkgm-pbr signature failed: ") + ex.what());
        }

        Json arr = Json::makeArray();
        for ( const auto& s : sigs )
        {
            if ( onlyCel && s.cel != *onlyCel ) continue;
            Json row = Json::makeObject();
            row.set("cel", Json::makeNumber(s.cel));
            row.set("width", Json::makeNumber(s.width));
            row.set("height", Json::makeNumber(s.height));
            row.set("is16Bit", Json::makeBool(s.is16Bit));
            row.set("alphaEnabled", Json::makeBool(s.alphaEnabled));
            row.set("md5", Json::makeString(s.md5Hex));
            arr.array.push_back(std::move(row));
        }
        if ( onlyCel && arr.array.empty() )
        {
            failUsage("jkgm-pbr requested cel " + std::to_string(*onlyCel) + " does not exist in MAT");
        }
        out.set("matPath", Json::makeString(mp->str));
        out.set("signatures", std::move(arr));
        return out;
    }

    if ( action == "audit-level" )
    {
        const Json* lp = request.find("levelPath");
        if ( !lp || lp->type != Json::Type::String || lp->str.empty() )
            failUsage("jkgm-pbr audit-level requires non-empty string 'levelPath'");
        const sed::Level level = loadLevelFromPath(lp->str);

        std::optional<sed::assets::JkgmMetadataDocument> sidecar{};
        if ( const Json* mp = request.find("metadataPath") )
        {
            if ( mp->type != Json::Type::String || mp->str.empty() )
                failUsage("jkgm-pbr 'metadataPath' must be a non-empty string");
            const auto parsed = sed::assets::parseJkgmMetadataJson(
                readFileBytes(mp->str, sed::assets::kJkgmMetadataMaxBytes + 1u));
            if ( !parsed.ok ) failInput("jkgm-pbr metadataPath failed validation");
            sidecar = parsed.document;
        }
        else if ( const Json* mt = request.find("metadataText") )
        {
            if ( mt->type != Json::Type::String ) failUsage("jkgm-pbr 'metadataText' must be a string");
            const auto parsed = sed::assets::parseJkgmMetadataJson(mt->str);
            if ( !parsed.ok ) failInput("jkgm-pbr metadataText failed validation");
            sidecar = parsed.document;
        }

        const auto report = sed::assets::auditLevelModernGraphics(level, sidecar ? &*sidecar : nullptr);
        Json matsArr = Json::makeArray();
        std::size_t misleadingCount = 0u;
        for ( const auto& m : report.materials )
        {
            if ( m.misleadingName ) ++misleadingCount;
            Json row = Json::makeObject();
            row.set("material", Json::makeString(m.material));
            row.set("surfaceCount", Json::makeNumber(static_cast<double>(m.surfaceCount)));
            row.set("hasSkyFlag", Json::makeBool(m.hasSkyFlag));
            row.set("hasWaterFlag", Json::makeBool(m.hasWaterFlag));
            row.set("hasMetalFlag", Json::makeBool(m.hasMetalFlag));
            row.set("hasFullbrightLightMode", Json::makeBool(m.hasFullbrightLightMode));
            row.set("coveredByJkgm", Json::makeBool(m.coveredByJkgm));
            row.set("inferredClass", Json::makeString(m.stockPbr.matchedClass));
            row.set("inferredToken", Json::makeString(m.stockPbr.matchedToken));
            row.set("roughness", Json::makeNumber(m.stockPbr.roughness));
            row.set("metallic", Json::makeNumber(m.stockPbr.metallic));
            row.set("displacement", Json::makeNumber(m.stockPbr.displacement));
            row.set("misleadingName", Json::makeBool(m.misleadingName));
            if ( !m.misleadingReason.empty() ) row.set("misleadingReason", Json::makeString(m.misleadingReason));
            matsArr.array.push_back(std::move(row));
        }

        Json atlas = Json::makeObject();
        atlas.set("uniqueMaterials", Json::makeNumber(report.uniqueMaterialCount));
        atlas.set("maxTiles", Json::makeNumber(report.vulkanAtlasMaxTiles));
        atlas.set("utilization", Json::makeNumber(
            std::round(static_cast<double>(report.uniqueMaterialCount) * 10000.0 / report.vulkanAtlasMaxTiles) / 10000.0));
        atlas.set("exceedsLimit", Json::makeBool(report.exceedsVulkanAtlasCap));

        Json sky = Json::makeObject();
        sky.set("totalSectors", Json::makeNumber(static_cast<double>(report.totalSectors)));
        sky.set("outdoorSkySectors", Json::makeNumber(static_cast<double>(report.outdoorSkySectors)));
        sky.set("indoorSectorsAdjacentToSky", Json::makeNumber(static_cast<double>(report.indoorSectorsAdjacentToSky)));
        sky.set("outdoorSunActiveInAnySector", Json::makeBool(report.outdoorSunActiveInAnySector));

        Json lights = Json::makeObject();
        lights.set("totalLevelLights", Json::makeNumber(report.totalLevelLights));
        lights.set("maxSectorClusterLights", Json::makeNumber(report.maxSectorClusterLights));
        lights.set("glMaxPointLights", Json::makeNumber(report.glMaxPointLights));
        lights.set("glMaxCapsuleLights", Json::makeNumber(report.glMaxCapsuleLights));
        lights.set("rtMaxShadowLights", Json::makeNumber(report.rtMaxShadowLights));
        lights.set("exceedsRtShadowCap", Json::makeBool(report.exceedsRtShadowCap));
        lights.set("exceedsGlPointCap", Json::makeBool(report.exceedsGlPointCap));

        Json diags = Json::makeArray();
        for ( const auto& d : report.diagnostics ) diags.array.push_back(jkgmDiagToJson(d));

        out.set("levelPath", Json::makeString(lp->str));
        out.set("misleadingMaterialCount", Json::makeNumber(static_cast<double>(misleadingCount)));
        out.set("materials", std::move(matsArr));
        out.set("atlasBudget", std::move(atlas));
        out.set("skySunGating", std::move(sky));
        out.set("lightBudget", std::move(lights));
        out.set("diagnostics", std::move(diags));
        return out;
    }

    // action == "scaffold"
    const Json* mp = request.find("matPath");
    if ( !mp || mp->type != Json::Type::String || mp->str.empty() )
        failUsage("jkgm-pbr scaffold requires non-empty string 'matPath'");
    const fs::path matFsPath = mp->str;
    const std::string matRaw = readFileBytes(matFsPath, kMaxMatBytes);

    std::optional<sed::assets::CmpFile> cmp{};
    if ( const Json* cp = request.find("cmpPath") )
    {
        if ( cp->type != Json::Type::String || cp->str.empty() )
            failUsage("jkgm-pbr 'cmpPath' must be a non-empty string");
        const std::string cmpRaw = readFileBytes(cp->str, kMaxCmpBytes);
        cmp = sed::assets::parseCmp(asBytes(cmpRaw));
        if ( !cmp ) failInput("cannot parse CMP file: " + cp->str);
    }

    sed::assets::JkgmScaffoldOptions opts{};
    opts.stem = sed::text::lowerAscii(matFsPath.stem().string());
    opts.replaceName = "mat/" + sed::text::lowerAscii(matFsPath.filename().string());
    if ( const Json* c = request.find("cel") )
    {
        if ( c->type != Json::Type::Number || !c->isInteger() || c->number < 0.0 || c->number >= 16.0 )
            failUsage("jkgm-pbr 'cel' must be integer 0..15");
        opts.cel = static_cast<std::int32_t>(c->number);
    }
    if ( const Json* mn = request.find("matName") )
    {
        if ( mn->type != Json::Type::String || mn->str.empty() ) failUsage("jkgm-pbr 'matName' must be non-empty string");
        opts.replaceName = mn->str;
    }
    if ( const Json* st = request.find("stem") )
    {
        if ( st->type != Json::Type::String || !sed::assets::isSafeJkgmFilenameStem(st->str) )
            failUsage("jkgm-pbr 'stem' must be a single safe filename component without separators, ':', or '..'");
        opts.stem = st->str;
    }
    if ( const Json* sd = request.find("textureSubdir") )
    {
        if ( sd->type != Json::Type::String ) failUsage("jkgm-pbr 'textureSubdir' must be string");
        if ( sed::assets::isUnsafeJkgmRelativePath(sd->str) )
            failUsage("jkgm-pbr 'textureSubdir' must be a pack-relative path without leading root, drive prefix, or '..'");
        opts.textureSubdir = sd->str;
    }
    if ( !sed::assets::isSafeJkgmFilenameStem(opts.stem) )
    {
        failUsage("jkgm-pbr derived 'stem' is not a safe filename component; specify 'stem' explicitly");
    }
    if ( const Json* gn = request.find("generateNormal") )
    {
        if ( gn->type != Json::Type::Bool ) failUsage("jkgm-pbr 'generateNormal' must be boolean");
        opts.generateNormal = gn->boolean;
    }
    if ( const Json* ns = request.find("normalStrength") )
    {
        if ( ns->type != Json::Type::Number || !(ns->number > 0.0 && ns->number <= 16.0) )
            failUsage("jkgm-pbr 'normalStrength' must be in (0, 16]");
        opts.normalStrength = static_cast<float>(ns->number);
    }
    if ( const Json* gr = request.find("generateRoughness") )
    {
        if ( gr->type != Json::Type::Bool ) failUsage("jkgm-pbr 'generateRoughness' must be boolean");
        opts.generateRoughness = gr->boolean;
    }
    if ( const Json* ef = request.find("emissiveFactor") )
    {
        if ( ef->type != Json::Type::Array || ef->array.size() != 3u )
            failUsage("jkgm-pbr 'emissiveFactor' must be [r, g, b]");
        for ( std::size_t i = 0u; i < 3u; ++i )
        {
            if ( ef->array[i].type != Json::Type::Number || !(ef->array[i].number >= 0.0) || !std::isfinite(ef->array[i].number) )
                failUsage("jkgm-pbr 'emissiveFactor' values must be finite >= 0");
            opts.emissiveFactor[i] = static_cast<float>(ef->array[i].number);
        }
    }
    if ( const Json* rf = request.find("roughnessFactor") )
    {
        if ( rf->type != Json::Type::Number || !(rf->number >= 0.04 && rf->number <= 1.0) )
            failUsage("jkgm-pbr 'roughnessFactor' must be in [0.04, 1.0]");
        opts.roughnessFactor = static_cast<float>(rf->number);
    }
    if ( const Json* mf = request.find("metallicFactor") )
    {
        if ( mf->type != Json::Type::Number || !(mf->number >= 0.0 && mf->number <= 1.0) )
            failUsage("jkgm-pbr 'metallicFactor' must be in [0.0, 1.0]");
        opts.metallicFactor = static_cast<float>(mf->number);
    }

    const auto built = sed::assets::scaffoldJkgmPbrFromMat(asBytes(matRaw), cmp ? &*cmp : nullptr, opts);
    if ( !built.ok )
    {
        failInput("jkgm-pbr scaffold failed: " + built.error);
    }

    const std::string metaJson = sed::assets::serializeJkgmMetadataJson(built.metadata);
    out.set("width", Json::makeNumber(built.width));
    out.set("height", Json::makeNumber(built.height));
    out.set("cel", Json::makeNumber(opts.cel));
    out.set("md5Signature", Json::makeString(built.md5Signature));
    out.set("fullbrightTexelCount", Json::makeNumber(static_cast<double>(built.fullbrightTexelCount)));
    out.set("fullbrightTexelShare", Json::makeNumber(std::round(built.fullbrightTexelShare * 100000.0) / 100000.0));
    out.set("hasEmissiveMap", Json::makeBool(built.hasEmissiveMap));
    out.set("metadataJson", Json::makeString(metaJson));
    if ( opts.generateNormal )
    {
        out.set("normalAudit", normalAuditToJson(built.normalAudit));
    }

    struct PlannedFile
    {
        std::string relPath{};
        std::string_view kind{};
        std::string bytes{};
    };
    auto vecToStr = [](const std::vector<std::uint8_t>& v)
    {
        return std::string(reinterpret_cast<const char*>(v.data()), v.size());
    };

    std::vector<PlannedFile> files{};
    files.push_back({ "metadata.json", "metadata", metaJson });
    files.push_back({ built.entry.albedoMap, "albedo", vecToStr(built.albedoPng) });
    if ( built.hasEmissiveMap )
    {
        files.push_back({ built.entry.emissiveMap, "emissive", vecToStr(built.emissivePng) });
    }
    if ( !built.normalPng.empty() )
    {
        files.push_back({ built.entry.normalMap, "normal", vecToStr(built.normalPng) });
    }
    if ( !built.roughnessPng.empty() )
    {
        files.push_back({ built.entry.roughnessMap, "roughness", vecToStr(built.roughnessPng) });
    }

    Json filesArr = Json::makeArray();
    if ( args.size() == 2u )
    {
        fs::path outDir = fs::absolute(fs::path(args[1])).lexically_normal();
        while ( outDir.has_relative_path() && (outDir.filename().empty() || outDir.filename() == ".") )
        {
            outDir = outDir.parent_path();
        }
        const auto resolveInsideOutDir = [&](const std::string& rel) -> fs::path
        {
            if ( rel.empty() || sed::assets::isUnsafeJkgmRelativePath(rel) )
            {
                failUsage("jkgm-pbr scaffold target path is unsafe: " + rel);
            }
            const fs::path candidate = (outDir / fs::path(rel)).lexically_normal();
            const fs::path relToOut = candidate.lexically_relative(outDir);
            if ( relToOut.empty() || relToOut == "." || relToOut.is_absolute()
                 || *relToOut.begin() == ".." )
            {
                failUsage("jkgm-pbr scaffold target escapes output directory: " + rel);
            }
            return candidate;
        };
        // Pre-check containment and create-only across all targets so failure is atomic.
        std::vector<fs::path> resolvedTargets{};
        resolvedTargets.reserve(files.size());
        for ( const auto& f : files )
        {
            const fs::path dst = resolveInsideOutDir(f.relPath);
            if ( fs::exists(dst) )
            {
                failRefusal("jkgm-pbr scaffold refuses to overwrite existing file: " + dst.string());
            }
            resolvedTargets.push_back(dst);
        }
        for ( std::size_t fi = 0u; fi < files.size(); ++fi )
        {
            const auto& f = files[fi];
            const fs::path& dst = resolvedTargets[fi];
            if ( dst.has_parent_path() )
            {
                fs::create_directories(dst.parent_path());
            }
            writeNewFileAtomic(dst, f.bytes);
            Json row = Json::makeObject();
            row.set("kind", Json::makeString(std::string(f.kind)));
            row.set("relativePath", Json::makeString(f.relPath));
            row.set("path", Json::makeString(dst.string()));
            row.set("bytes", Json::makeNumber(static_cast<double>(f.bytes.size())));
            row.set("sha256", Json::makeString(sha256Hex(f.bytes)));
            filesArr.array.push_back(std::move(row));
        }
        out.set("outputDir", Json::makeString(outDir.string()));
        out.set("written", Json::makeBool(true));
    }
    else
    {
        for ( const auto& f : files )
        {
            Json row = Json::makeObject();
            row.set("kind", Json::makeString(std::string(f.kind)));
            row.set("relativePath", Json::makeString(f.relPath));
            row.set("bytes", Json::makeNumber(static_cast<double>(f.bytes.size())));
            row.set("sha256", Json::makeString(sha256Hex(f.bytes)));
            filesArr.array.push_back(std::move(row));
        }
        out.set("written", Json::makeBool(false));
    }
    out.set("files", std::move(filesArr));
    return out;
}

std::optional<sed::level::LevelFogEntry> resolveSnapshotFogOption(
    const Json& request,
    const sed::Level& level,
    const fs::path& levelPath,
    const sed::TVector& cameraPos,
    std::int32_t& outSectorId,
    bool& outUnderwater,
    std::string& outResolvedLevelKey)
{
    const Json* fogJson = request.find("fogJson");
    if ( !fogJson )
    {
        return std::nullopt;
    }

    std::string fogText{};
    if ( fogJson->type == Json::Type::String )
    {
        if ( fogJson->str.empty() )
        {
            failUsage("snapshot 'fogJson' path must be non-empty");
        }
        fogText = readFileBytes(fogJson->str, sed::level::kLevelFogMaxFileBytes + 1u);
    }
    else if ( fogJson->isObject() )
    {
        fogText = toJsonString(*fogJson);
    }
    else
    {
        failUsage("snapshot 'fogJson' must be a path string or an inline misc/fog.json object");
    }

    const sed::level::LevelFogDocument document = sed::level::readLevelFogDocument(fogText);
    if ( !document.loads )
    {
        const auto reason = std::find_if(document.diagnostics.begin(), document.diagnostics.end(),
            [](const sed::level::LevelFogDiagnostic& finding)
            { return finding.severity == sed::level::LevelFogSeverity::Error; });
        failInput("snapshot invalid fogJson: "
            + (reason != document.diagnostics.end() ? reason->message : "the engine ignores this fog.json"));
    }

    std::string name{};
    if ( const Json* key = request.find("fogLevelKey") )
    {
        name = fogNameOf(*key, "snapshot 'fogLevelKey'");
    }
    else if ( !levelPath.empty() )
    {
        name = levelFogNameForPath(levelPath.filename().string());
    }
    auto entry = document.levels.find(name);
    if ( entry == document.levels.end() && document.levels.size() == 1u )
    {
        entry = document.levels.begin();
    }
    if ( entry == document.levels.end() )
    {
        failInput("snapshot fogJson has no entry matching level '" + name + "'; set 'fogLevelKey'");
    }
    outResolvedLevelKey = entry->first;

    outSectorId = findCameraSector(level, cameraPos);
    if ( const Json* fsJson = request.find("fogSector") )
    {
        outSectorId = fogSectorOf(*fsJson, "snapshot 'fogSector'");
    }

    outUnderwater = false;
    if ( outSectorId >= 0 && static_cast<std::size_t>(outSectorId) < level.sectors.size() )
    {
        outUnderwater = (level.sectors[static_cast<std::size_t>(outSectorId)].flags & sed::SECF_Underwater) != 0;
    }
    if ( const Json* fuJson = request.find("fogUnderwater") )
    {
        if ( fuJson->type != Json::Type::Bool ) failUsage("snapshot 'fogUnderwater' must be boolean");
        outUnderwater = fuJson->boolean;
    }

    return entry->second;
}

} // namespace sed_agent
