#include "agent_modern_gfx.hpp"

#include "agent_workspace.hpp"
#include "sed/assets/cmp.hpp"
#include "sed/assets/jed.hpp"
#include "sed/assets/jkgm_pbr.hpp"
#include "sed/assets/jkl.hpp"
#include "sed/assets/level_fog.hpp"
#include "sed/assets/png.hpp"
#include "sed/assets/sed.hpp"
#include "sed/text.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <limits>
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

std::string severityName(const sed::assets::LevelFogSeverity sev)
{
    switch ( sev )
    {
        case sed::assets::LevelFogSeverity::Info: return "info";
        case sed::assets::LevelFogSeverity::Warning: return "warning";
        case sed::assets::LevelFogSeverity::Error: return "error";
    }
    return "error";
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

Json fogDiagToJson(const sed::assets::LevelFogDiagnostic& d)
{
    Json obj = Json::makeObject();
    obj.set("severity", Json::makeString(severityName(d.severity)));
    obj.set("code", Json::makeString(d.code));
    obj.set("path", Json::makeString(d.path));
    obj.set("message", Json::makeString(d.message));
    return obj;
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

Json fogProfileToJson(const sed::assets::LevelFogProfile& p)
{
    Json obj = Json::makeObject();
    obj.set("enabled", Json::makeBool(p.enabled));
    obj.set("mode", Json::makeString(std::string(sed::assets::levelFogModeName(p.mode))));
    obj.set("radial", Json::makeBool(p.radial));
    Json col = Json::makeArray();
    col.array = { Json::makeNumber(p.color[0]), Json::makeNumber(p.color[1]), Json::makeNumber(p.color[2]) };
    obj.set("color", std::move(col));
    obj.set("start", Json::makeNumber(p.start));
    obj.set("end", Json::makeNumber(p.end));
    obj.set("density", Json::makeNumber(p.density));
    obj.set("maxOpacity", Json::makeNumber(p.maxOpacity));
    obj.set("skyFogFactor", Json::makeNumber(p.skyFogFactor));
    obj.set("emissiveAttenuation", Json::makeNumber(p.emissiveAttenuation));
    obj.set("transitionSec", Json::makeNumber(p.transitionSec));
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

sed::assets::LevelFogPatch parseBaseOverrideObject(const Json& obj)
{
    if ( !obj.isObject() )
    {
        failUsage("fog-author 'base' must be a JSON object");
    }
    sed::assets::LevelFogPatch patch{};
    for ( const auto& [key, val] : obj.object )
    {
        if ( key == "enabled" )
        {
            if ( val.type != Json::Type::Bool ) failUsage("fog-author base.enabled must be boolean");
            patch.enabled = val.boolean;
        }
        else if ( key == "mode" )
        {
            if ( val.type != Json::Type::String ) failUsage("fog-author base.mode must be linear, exp2, or off");
            const std::string m = sed::text::lowerAscii(val.str);
            if ( m == "off" || m == "none" ) patch.mode = sed::assets::LevelFogMode::Off;
            else if ( m == "linear" ) patch.mode = sed::assets::LevelFogMode::Linear;
            else if ( m == "exp2" || m == "exp" ) patch.mode = sed::assets::LevelFogMode::Exp2;
            else failUsage("fog-author base.mode must be linear, exp2, or off");
        }
        else if ( key == "radial" )
        {
            if ( val.type != Json::Type::Bool ) failUsage("fog-author base.radial must be boolean");
            patch.radial = val.boolean;
        }
        else if ( key == "color" )
        {
            if ( val.type != Json::Type::Array || val.array.size() != 3u )
                failUsage("fog-author base.color must be [r, g, b]");
            std::array<double, 3> c{};
            for ( std::size_t i = 0u; i < 3u; ++i )
            {
                if ( val.array[i].type != Json::Type::Number || !std::isfinite(val.array[i].number) )
                    failUsage("fog-author base.color entries must be finite numbers");
                c[i] = val.array[i].number;
            }
            if ( c[0] > 1.0 || c[1] > 1.0 || c[2] > 1.0 )
            {
                c[0] /= 255.0; c[1] /= 255.0; c[2] /= 255.0;
            }
            patch.color = std::array<float, 3>{
                static_cast<float>(std::clamp(c[0], 0.0, 1.0)),
                static_cast<float>(std::clamp(c[1], 0.0, 1.0)),
                static_cast<float>(std::clamp(c[2], 0.0, 1.0)),
            };
        }
        else if ( key == "start" || key == "end" || key == "density" || key == "maxOpacity"
                  || key == "skyFogFactor" || key == "emissiveAttenuation" || key == "transitionSec" )
        {
            if ( val.type != Json::Type::Number || !std::isfinite(val.number) )
                failUsage("fog-author base." + key + " must be a finite number");
            const float f = static_cast<float>(val.number);
            if ( key == "start" ) patch.start = std::clamp(f, -10000.0f, 10000.0f);
            else if ( key == "end" ) patch.end = std::clamp(f, 0.001f, 10000.0f);
            else if ( key == "density" ) patch.density = std::clamp(f, 0.0f, 10.0f);
            else if ( key == "maxOpacity" ) patch.maxOpacity = std::clamp(f, 0.0f, 1.0f);
            else if ( key == "skyFogFactor" ) patch.skyFogFactor = std::clamp(f, 0.0f, 1.0f);
            else if ( key == "emissiveAttenuation" ) patch.emissiveAttenuation = std::clamp(f, 0.0f, 1.0f);
            else if ( key == "transitionSec" ) patch.transitionSec = std::clamp(f, 0.0f, 10.0f);
        }
        else
        {
            failUsage("unknown field '" + key + "' in fog-author base override");
        }
    }
    return patch;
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
        "sector": { "type": "integer", "minimum": -1, "default": -1 },
        "underwater": { "type": "boolean", "default": false },
        "cameraZ": { "type": "number", "default": 0 },
        "distance": { "type": "number", "minimum": 0 },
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

    std::string requestedLevelKey{};
    if ( const Json* lk = request.find("levelKey") )
    {
        if ( lk->type != Json::Type::String || lk->str.empty() )
            failUsage("fog-author 'levelKey' must be a non-empty string");
        requestedLevelKey = sed::assets::normalizeFogLevelKey(lk->str);
    }

    sed::assets::LevelFogDocument doc{};
    std::vector<sed::assets::LevelFogDiagnostic> diags{};
    bool parseOk = true;

    const auto loadFogSource = [&]() -> bool
    {
        const Json* fp = request.find("fogPath");
        const Json* ft = request.find("fogText");
        if ( fp && ft ) failUsage("fog-author accepts either 'fogPath' or 'fogText', not both");
        std::string text{};
        if ( fp )
        {
            if ( fp->type != Json::Type::String || fp->str.empty() )
                failUsage("fog-author 'fogPath' must be a non-empty string");
            text = readFileBytes(fp->str, sed::assets::kLevelFogMaxJsonBytes + 1u);
        }
        else if ( ft )
        {
            if ( ft->type != Json::Type::String )
                failUsage("fog-author 'fogText' must be a string");
            text = ft->str;
        }
        else
        {
            return false;
        }
        const auto parsed = sed::assets::parseLevelFogJson(text);
        parseOk = parsed.ok;
        doc = parsed.document;
        diags = parsed.diagnostics;
        return true;
    };

    if ( action == "scaffold" )
    {
        if ( !level )
        {
            failUsage("fog-author action='scaffold' requires 'levelPath'");
        }
        sed::assets::LevelFogScaffoldOptions scOpts{};
        if ( const Json* pr = request.find("preset") )
        {
            if ( pr->type != Json::Type::String ) failUsage("fog-author 'preset' must be a string");
            const std::string p = sed::text::lowerAscii(pr->str);
            if ( p != "mist" && p != "canyon" && p != "underwater" && p != "horror" && p != "clear" )
                failUsage("fog-author 'preset' must be mist, canyon, underwater, horror, or clear");
            scOpts.preset = p;
        }
        if ( const Json* b = request.find("base") )
        {
            scOpts.baseOverride = parseBaseOverrideObject(*b);
        }
        const std::string keyName = requestedLevelKey.empty()
            ? levelPath.filename().string() : requestedLevelKey;
        doc = sed::assets::scaffoldLevelFogForLevel(*level, keyName, scOpts);
        for ( const auto& [k, e] : doc.levels )
        {
            auto lDiags = sed::assets::validateLevelFogForLevel(e, *level, k);
            diags.insert(diags.end(), std::make_move_iterator(lDiags.begin()), std::make_move_iterator(lDiags.end()));
        }
    }
    else
    {
        if ( !loadFogSource() )
        {
            failUsage("fog-author action='" + action + "' requires 'fogPath' or 'fogText'");
        }
        if ( parseOk && level )
        {
            std::string targetKey = requestedLevelKey;
            if ( targetKey.empty() && !levelPath.empty() )
            {
                targetKey = sed::assets::normalizeFogLevelKey(levelPath.filename().string());
            }
            if ( !targetKey.empty() && doc.levels.contains(targetKey) )
            {
                auto lDiags = sed::assets::validateLevelFogForLevel(doc.levels.at(targetKey), *level, targetKey);
                diags.insert(diags.end(), std::make_move_iterator(lDiags.begin()), std::make_move_iterator(lDiags.end()));
            }
            else if ( doc.levels.size() == 1u )
            {
                const auto& [k, e] = *doc.levels.begin();
                auto lDiags = sed::assets::validateLevelFogForLevel(e, *level, k);
                diags.insert(diags.end(), std::make_move_iterator(lDiags.begin()), std::make_move_iterator(lDiags.end()));
            }
            else
            {
                diags.push_back({ sed::assets::LevelFogSeverity::Warning, "fogLevelKeyNotFound", "levels",
                    "level key '" + targetKey + "' was not found in fog.json; specify 'levelKey' explicitly" });
            }
        }
    }

    bool anyError = !parseOk;
    for ( const auto& d : diags )
    {
        if ( d.severity == sed::assets::LevelFogSeverity::Error )
        {
            anyError = true;
            break;
        }
    }

    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("fog-author"));
    out.set("action", Json::makeString(action));
    out.set("valid", Json::makeBool(!anyError));
    out.set("schemaVersion", Json::makeNumber(doc.schemaVersion));

    Json diagArr = Json::makeArray();
    for ( const auto& d : diags ) diagArr.array.push_back(fogDiagToJson(d));
    out.set("diagnostics", std::move(diagArr));

    Json levelsArr = Json::makeArray();
    for ( const auto& [k, e] : doc.levels )
    {
        Json row = Json::makeObject();
        row.set("levelKey", Json::makeString(k));
        row.set("base", fogProfileToJson(e.base));
        row.set("hasUnderwater", Json::makeBool(e.underwater.has_value()));
        row.set("heightZoneCount", Json::makeNumber(static_cast<double>(e.heightZones.size())));
        row.set("sectorOverrideCount", Json::makeNumber(static_cast<double>(e.sectorOverrides.size())));
        Json skyArr = Json::makeArray();
        for ( const auto& sm : e.skyMaterials ) skyArr.array.push_back(Json::makeString(sm));
        row.set("skyMaterials", std::move(skyArr));
        Json exclArr = Json::makeArray();
        for ( const auto& em : e.excludeMaterials ) exclArr.array.push_back(Json::makeString(em));
        row.set("excludeMaterials", std::move(exclArr));
        levelsArr.array.push_back(std::move(row));
    }
    out.set("levels", std::move(levelsArr));

    if ( action == "evaluate" && parseOk )
    {
        std::string evalKey = requestedLevelKey;
        if ( evalKey.empty() && !levelPath.empty() )
            evalKey = sed::assets::normalizeFogLevelKey(levelPath.filename().string());
        if ( evalKey.empty() && !doc.levels.empty() )
            evalKey = doc.levels.begin()->first;

        if ( !doc.levels.contains(evalKey) )
        {
            failInput("fog-author evaluate: level key '" + evalKey + "' not found in fog.json");
        }
        std::int32_t sectorId = -1;
        bool underwater = false;
        float cameraZ = 0.0f;
        std::optional<float> distance{};
        sed::assets::LevelFogSurfaceClass surfClass = sed::assets::LevelFogSurfaceClass::Normal;
        if ( const Json* ev = request.find("evaluate") )
        {
            if ( !ev->isObject() ) failUsage("fog-author 'evaluate' must be an object");
            if ( const Json* s = ev->find("sector") )
            {
                if ( s->type != Json::Type::Number || !s->isInteger() || s->number < -1.0 )
                    failUsage("fog-author evaluate.sector must be an integer >= -1");
                sectorId = static_cast<std::int32_t>(s->number);
            }
            if ( const Json* u = ev->find("underwater") )
            {
                if ( u->type != Json::Type::Bool ) failUsage("fog-author evaluate.underwater must be boolean");
                underwater = u->boolean;
            }
            if ( const Json* z = ev->find("cameraZ") )
            {
                if ( z->type != Json::Type::Number || !std::isfinite(z->number) )
                    failUsage("fog-author evaluate.cameraZ must be a finite number");
                cameraZ = static_cast<float>(z->number);
            }
            if ( const Json* d = ev->find("distance") )
            {
                if ( d->type != Json::Type::Number || !std::isfinite(d->number) || d->number < 0.0 )
                    failUsage("fog-author evaluate.distance must be a non-negative finite number");
                distance = static_cast<float>(d->number);
            }
            if ( const Json* sc = ev->find("surfaceClass") )
            {
                if ( sc->type != Json::Type::String ) failUsage("fog-author evaluate.surfaceClass must be string");
                const std::string sLower = sed::text::lowerAscii(sc->str);
                if ( sLower == "normal" ) surfClass = sed::assets::LevelFogSurfaceClass::Normal;
                else if ( sLower == "sky" ) surfClass = sed::assets::LevelFogSurfaceClass::Sky;
                else if ( sLower == "exempt" ) surfClass = sed::assets::LevelFogSurfaceClass::Exempt;
                else failUsage("fog-author evaluate.surfaceClass must be normal, sky, or exempt");
            }
        }
        const auto resolved = sed::assets::evaluateLevelFog(doc.levels.at(evalKey), sectorId, underwater, cameraZ);
        Json evalOut = Json::makeObject();
        evalOut.set("levelKey", Json::makeString(evalKey));
        evalOut.set("sector", Json::makeNumber(sectorId));
        evalOut.set("underwater", Json::makeBool(underwater));
        evalOut.set("cameraZ", Json::makeNumber(cameraZ));
        evalOut.set("profile", fogProfileToJson(resolved));
        if ( distance )
        {
            evalOut.set("distance", Json::makeNumber(*distance));
            evalOut.set("fogFactor",
                Json::makeNumber(sed::assets::computeLevelFogFactor(resolved, *distance, surfClass)));
        }
        out.set("evaluated", std::move(evalOut));
    }

    const std::string canonicalJson = parseOk ? sed::assets::serializeLevelFogJson(doc) : std::string{};
    if ( parseOk )
    {
        out.set("fogJson", Json::makeString(canonicalJson));
    }

    if ( args.size() == 2u )
    {
        if ( anyError )
        {
            failRefusal("fog-author refuses to write output while validation errors are present", "fogValidationFailed");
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
        writeNewFileAtomic(outputPath, canonicalJson);
        out.set("output", Json::makeString(outputPath.string()));
        out.set("outputSha256", Json::makeString(sha256Hex(canonicalJson)));
        out.set("bytes", Json::makeNumber(static_cast<double>(canonicalJson.size())));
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

std::optional<sed::assets::LevelFogEntry> resolveSnapshotFogOption(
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
        fogText = readFileBytes(fogJson->str, sed::assets::kLevelFogMaxJsonBytes + 1u);
    }
    else if ( fogJson->isObject() )
    {
        fogText = toJsonString(*fogJson);
    }
    else
    {
        failUsage("snapshot 'fogJson' must be a path string or an inline misc/fog.json object");
    }

    const auto parsed = sed::assets::parseLevelFogJson(fogText);
    if ( !parsed.ok )
    {
        std::string msg = "snapshot invalid fogJson";
        if ( !parsed.diagnostics.empty() ) msg += ": " + parsed.diagnostics.front().message;
        failInput(msg);
    }

    std::string key{};
    if ( const Json* lk = request.find("fogLevelKey") )
    {
        if ( lk->type != Json::Type::String || lk->str.empty() )
            failUsage("snapshot 'fogLevelKey' must be a non-empty string");
        key = sed::assets::normalizeFogLevelKey(lk->str);
    }
    else if ( !levelPath.empty() )
    {
        key = sed::assets::normalizeFogLevelKey(levelPath.filename().string());
    }

    const sed::assets::LevelFogEntry* entry = nullptr;
    if ( !key.empty() && parsed.document.levels.contains(key) )
    {
        entry = &parsed.document.levels.at(key);
        outResolvedLevelKey = key;
    }
    else if ( parsed.document.levels.size() == 1u )
    {
        outResolvedLevelKey = parsed.document.levels.begin()->first;
        entry = &parsed.document.levels.begin()->second;
    }
    else
    {
        failInput("snapshot fogJson has no entry matching level '" + key + "'; set 'fogLevelKey'");
    }

    outSectorId = findCameraSector(level, cameraPos);
    if ( const Json* fsJson = request.find("fogSector") )
    {
        if ( fsJson->type != Json::Type::Number || !fsJson->isInteger() || fsJson->number < -1.0 )
            failUsage("snapshot 'fogSector' must be an integer >= -1");
        outSectorId = static_cast<std::int32_t>(fsJson->number);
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

    return *entry;
}

} // namespace sed_agent
