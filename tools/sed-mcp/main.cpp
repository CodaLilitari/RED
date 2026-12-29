// sed-mcp: a thin stdio JSON-RPC (MCP) transport over the F-01
// sed-agent domain layer (sed_agent::runCommand over sed_core).
//
// This file contains ONLY transport, file policy, and the operation
// journal. It contains no level parsing, geometry, or edit logic:
// every tool call is translated into the same sed-agent command the
// CLI runs, so a reviewer can confirm there is no second edit path
// by checking that domain behaviour lives in tools/sed-agent and
// src/core, never here.
#include "agent_workspace.hpp"
#include "agent_campaign.hpp"
#include "agent_model_lighting.hpp"
#include "agent_model_native.hpp"
#include "agent_modern_gfx.hpp"
#include "utf8_path.hpp"
#include "windows_arguments.hpp"
#include "agent_lightmap_bake.hpp"
#include "agent_schema.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <limits>
#include <optional>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace fs = std::filesystem;
using sed_agent::Json;

namespace
{

constexpr std::size_t kMaxLineBytes = 1024 * 1024; // mirrors the agent cap

fs::path g_workspace;
std::vector<fs::path> g_resourceRoots;

Json textResult(Json payload, bool isError)
{
    Json content = Json::makeArray();
    Json item = Json::makeObject();
    item.set("type", Json::makeString("text"));
    item.set("text", Json::makeString(sed_agent::toJsonString(payload)));
    content.array.push_back(std::move(item));
    Json result = Json::makeObject();
    result.set("content", std::move(content));
    result.set("isError", Json::makeBool(isError));
    return result;
}

Json agentErrorPayload(const sed_agent::AgentError& e)
{
    Json out = e.hasPayload && e.payload.isObject() ? e.payload : Json::makeObject();
    if ( e.hasPayload && !e.payload.isObject() )
    {
        out.set("payload", e.payload);
    }
    out.set("ok", Json::makeBool(false));
    out.set("exitCode", Json::makeNumber(static_cast<double>(e.code)));
    if ( !out.find("error") ) out.set("error", Json::makeString(e.message));
    if (!e.errorCode.empty())
    {
        out.set("code", Json::makeString(e.errorCode));
        out.set("errorCode", Json::makeString(e.errorCode));
    }
    return out;
}

Json policyErrorPayload(const std::string& code, const std::string& message)
{
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(false));
    out.set("code", Json::makeString(code));
    out.set("errorCode", Json::makeString(code));
    out.set("error", Json::makeString(message));
    return out;
}

// --- file policy ----------------------------------------------------------
// Writes are confined to the workspace; reads may also come from the
// workspace or an explicitly configured read-only resource root.

fs::path normalizedAbsolute(const fs::path& p)
{
    std::error_code ec;
    fs::path abs = fs::absolute(p, ec);
    if (ec) abs = p;
    return abs.lexically_normal();
}

bool hasPolicyRoot(const fs::path& resolvedPath, const fs::path& resolvedRoot)
{
    auto candidate = resolvedPath.begin();
    bool exact = true;
    for ( const auto& component : resolvedRoot )
    {
        if ( candidate == resolvedPath.end() )
        {
            return false;
        }
        exact = exact && candidate->native() == component.native();
        ++candidate;
    }
    if ( exact )
    {
        return true;
    }
#ifdef _WIN32
    // A case difference can denote either the same directory or a sibling on
    // a case-sensitive volume. Let the filesystem establish directory identity.
    fs::path prefix;
    for ( auto item = resolvedPath.begin(); item != candidate; ++item )
    {
        prefix /= *item;
    }
    std::error_code error;
    return fs::equivalent(prefix, resolvedRoot, error) && !error;
#else
    return false;
#endif
}

bool isWithin(const fs::path& path, const fs::path& root)
{
    // Resolve existing parents before admitting a path. Missing tails remain
    // valid for create-only output paths.
    std::error_code error;
    const auto resolvedPath = fs::weakly_canonical(normalizedAbsolute(path), error);
    if ( error )
    {
        return false;
    }
    const auto resolvedRoot = fs::weakly_canonical(normalizedAbsolute(root), error);
    return !error && hasPolicyRoot(resolvedPath, resolvedRoot);
}

fs::path resolveAgainstWorkspace(const fs::path& p)
{
    if ( p.is_absolute() )
    {
        return normalizedAbsolute(p);
    }
    return normalizedAbsolute(g_workspace / p);
}

bool checkReadablePath(const fs::path& resolved, const std::string& raw, Json& errorOut)
{
    if ( isWithin(resolved, g_workspace) )
    {
        return true;
    }
    for ( const auto& root : g_resourceRoots )
    {
        if ( isWithin(resolved, root) )
        {
            return true;
        }
    }
    errorOut = policyErrorPayload("outsideWorkspace",
        "path is outside the workspace and resource roots: " + raw);
    return false;
}

bool checkReadable(const std::string& raw, Json& errorOut)
{
    return checkReadablePath(resolveAgainstWorkspace(raw), raw, errorOut);
}

bool checkWritablePath(const fs::path& resolved, const std::string& raw, Json& errorOut)
{
    if ( isWithin(resolved, g_workspace) )
    {
        return true;
    }
    errorOut = policyErrorPayload("outsideWorkspace",
        "write path is outside the workspace: " + raw);
    return false;
}

bool checkWritable(const std::string& raw, Json& errorOut)
{
    return checkWritablePath(resolveAgainstWorkspace(raw), raw, errorOut);
}

// Most agent commands read their path arguments in the native narrow
// encoding: the system code page on Windows. A workspace given as a wide
// argument can hold characters that code page cannot represent.
struct NativePathUnavailable : std::runtime_error
{
    using std::runtime_error::runtime_error;
};

Json nativePathUnavailablePayload()
{
    return policyErrorPayload("nativePathUnavailable",
        "This tool passes paths to the agent in the system code page, which cannot represent this path. "
        "The level and native-model tools accept any Unicode path; for this tool, use a workspace and "
        "files whose names the system code page can represent");
}

std::string workspaceRelativeArg(const std::string& raw)
{
    // The agent layer resolves paths as given; hand it the absolute
    // in-workspace path so behaviour does not depend on our cwd.
    const auto resolved = resolveAgainstWorkspace(raw);
    try
    {
        return resolved.string();
    }
    catch ( const std::system_error& )
    {
        throw NativePathUnavailable("native path conversion failed");
    }
}

// Admit named loose resource roots, then let the domain enforce policy on the
// actual resolved winning file before reading it. Recursively scanning every
// descendant here duplicates locator work and can repeat per root/operation.
// Normalize only documented filesystem fields, never arbitrary strings named
// "path" inside level/template data. Keep the original arguments for journal
// fingerprints: staging absolute paths must not change replay identity.
bool normalizeRequestPaths(const std::string& tool, Json& arguments, Json& errorOut)
{
    auto requestIt = arguments.object.find("request");
    if (requestIt == arguments.object.end() || !requestIt->second.isObject()) return true;
    Json& request = requestIt->second;
    auto path = [&](Json& object, const char* key, bool writable = false)
    {
        if (!object.isObject()) return true; // The domain validates structure.
        auto it = object.object.find(key);
        if (it == object.object.end()) return true;
        if (it->second.type != Json::Type::String || it->second.str.empty())
        {
            errorOut = policyErrorPayload("invalidArguments", tool + " request field '" + key + "' must be a non-empty path string");
            return false;
        }
        const auto raw = it->second.str;
        if ( tool == "sed_campaign_check" )
        {
            if ( !sed_agent::isUtf8PathText(raw) )
            {
                errorOut = policyErrorPayload("invalidArguments", "Campaign input paths must be valid UTF-8");
                return false;
            }
            const auto resolved = resolveAgainstWorkspace(sed_agent::pathFromUtf8(raw));
            if ( !checkReadablePath(resolved, raw, errorOut) )
            {
                return false;
            }
            it->second = Json::makeString(sed_agent::pathToUtf8(resolved));
            return true;
        }
        if (!(writable ? checkWritable(raw, errorOut) : checkReadable(raw, errorOut))) return false;
        it->second = Json::makeString(workspaceRelativeArg(raw));
        return true;
    };
    auto boundFile = [&](Json& object, const char* key)
    {
        auto it = object.object.find(key);
        return it == object.object.end() || path(it->second, "path");
    };
    auto fileArray = [&](Json& object, const char* key, bool aliases = false)
    {
        auto it = object.object.find(key);
        if (it == object.object.end() || it->second.type != Json::Type::Array) return true;
        for (auto& entry : it->second.array)
            if (!path(entry, "path") || (aliases && !path(entry, "fileName"))) return false;
        return true;
    };
    auto stringPaths = [&](Json& object, const char* key)
    {
        auto it = object.object.find(key);
        if (it == object.object.end() || it->second.type != Json::Type::Array) return true;
        for (auto& entry : it->second.array)
        {
            Json holder = Json::makeObject(); holder.set("path", entry);
            if (!path(holder, "path")) return false;
            entry = holder.object.at("path");
        }
        return true;
    };
    const bool patch = tool == "sed_plan" || tool == "sed_apply";
    const auto* collection = request.find("collection");
    if (tool == "sed_query" && collection && collection->type == Json::Type::String
        && collection->str == "thingModelSector" && !fileArray(request, "resourceArchives")) return false;
    if (tool == "sed_export_sectors_model")
        if (!stringPaths(request, "resourceRoots") || !stringPaths(request, "gobs")) return false;
    if (tool == "sed_craft_audit")
    {
        if (!stringPaths(request, "resourceRoots") || !stringPaths(request, "gobs")) return false;
        if (request.find("episodePath") && !path(request, "episodePath")) return false;
    }
    if (tool == "sed_player_view_audit" || tool == "sed_ride_audit")
    {
        if (!stringPaths(request, "resourceRoots") || !stringPaths(request, "gobs")) return false;
        const Json* templates = request.find("templateSource");
        const bool bare = templates && templates->type == Json::Type::String;
        if (!(bare ? path(request, "templateSource") : boundFile(request, "templateSource"))) return false;
    }
    if (tool == "sed_fog_profile" && !path(request, "mergeFrom")) return false;
    if (tool == "sed_coop_audit")
    {
        if (!stringPaths(request, "resourceRoots") || !stringPaths(request, "gobs")) return false;
        if (request.find("episodePath") && !path(request, "episodePath")) return false;
        const Json* templates = request.find("templateSource");
        const bool bare = templates && templates->type == Json::Type::String;
        if (!(bare ? path(request, "templateSource") : boundFile(request, "templateSource"))) return false;
    }
    if (tool == "sed_mp_flow_audit")
    {
        if (request.find("episodePath") && !path(request, "episodePath")) return false;
        if (request.find("cogStringsPath") && !path(request, "cogStringsPath")) return false;
        const Json* templates = request.find("templateSource");
        const bool bare = templates && templates->type == Json::Type::String;
        if (!(bare ? path(request, "templateSource") : boundFile(request, "templateSource"))) return false;
    }
    if (tool == "sed_openjkdf2_verify_plan")
    {
        if (!stringPaths(request, "episodeFiles")) return false;
        if (request.find("startupDir") && !path(request, "startupDir")) return false;
        if (request.find("fogJsonPath") && !path(request, "fogJsonPath")) return false;
        if (request.find("jkgmDir") && !path(request, "jkgmDir")) return false;
    }
    if (tool == "sed_template_provenance")
    {
        if (const Json* ts = request.find("templateSource"))
        {
            if (ts->type == Json::Type::String) { if (!path(request, "templateSource")) return false; }
            else if (!boundFile(request, "templateSource")) return false;
        }
    }
    if (tool == "sed_mat_convert_16bit")
    {
        if (request.find("matPath") && !path(request, "matPath")) return false;
        if (request.find("cmpPath") && !path(request, "cmpPath")) return false;
        if (request.find("levelCmpPath") && !path(request, "levelCmpPath")) return false;
    }
    if (tool == "sed_fog_author")
    {
        if (request.find("levelPath") && !path(request, "levelPath")) return false;
        if (request.find("fogPath") && !path(request, "fogPath")) return false;
    }
    if (tool == "sed_jkgm_pbr")
    {
        if (request.find("metadataPath") && !path(request, "metadataPath")) return false;
        if (request.find("packDir") && !path(request, "packDir")) return false;
        if (request.find("matPath") && !path(request, "matPath")) return false;
        if (request.find("cmpPath") && !path(request, "cmpPath")) return false;
        if (request.find("levelPath") && !path(request, "levelPath")) return false;
    }
    if (tool == "sed_thing_resize")
    {
        if (const Json* ts = request.find("templateSource"))
        {
            if (ts->type == Json::Type::String) { if (!path(request, "templateSource")) return false; }
            else if (!boundFile(request, "templateSource")) return false;
        }
        if (!stringPaths(request, "resourceRoots") || !stringPaths(request, "gobs")) return false;
        if (request.find("projectDir") && !path(request, "projectDir", true)) return false;
    }
    if (tool == "sed_surface_stamp_decal")
    {
        if (!stringPaths(request, "resourceRoots") || !stringPaths(request, "gobs")) return false;
        if (request.find("cmpPath") && !path(request, "cmpPath")) return false;
        if (request.find("matOutputPath") && !path(request, "matOutputPath", true)) return false;
        if (request.find("projectDir") && !path(request, "projectDir", true)) return false;
        if (auto it = request.object.find("decals"); it != request.object.end() && it->second.type == Json::Type::Array)
            for (auto& entry : it->second.array)
                if (entry.isObject() && entry.find("imagePath") && !path(entry, "imagePath")) return false;
    }
    if (tool == "sed_bake_lightmap_mat")
    {
        if (!stringPaths(request, "resourceRoots") || !stringPaths(request, "gobs")) return false;
        if (request.find("cmpPath") && !path(request, "cmpPath")) return false;
        if (request.find("templateSource") && !path(request, "templateSource")) return false;
        const auto* modeField = request.find("mode");
        const auto* restoreFlag = arguments.find("restore");
        const bool isRestore = (restoreFlag && restoreFlag->type == Json::Type::Bool && restoreFlag->boolean)
            || (modeField && modeField->type == Json::Type::String && sed::text::iequalsAscii(modeField->str, "restore"));
        const bool hasOut = arguments.find("output") != nullptr;
        const bool writesAssets = hasOut && !isRestore
            && (!modeField || modeField->type != Json::Type::String || !sed::text::iequalsAscii(modeField->str, "plan"));
        if (request.find("projectDir") && !path(request, "projectDir", writesAssets)) return false;
        if (request.find("matOutputDir") && !path(request, "matOutputDir", true)) return false;
        if (request.find("pngOutputDir") && !path(request, "pngOutputDir", true)) return false;
        if (request.find("priorBackupPath") && !path(request, "priorBackupPath", false)) return false;
        if (request.find("backupPath") && !path(request, "backupPath", !isRestore)) return false;
    }
    if (tool == "sed_arch_bake")
    {
        if (!stringPaths(request, "resourceRoots") || !stringPaths(request, "gobs")) return false;
        if (request.find("projectDir") && !path(request, "projectDir")) return false;
        if (request.find("templateSource") && !path(request, "templateSource")) return false;
    }
    if (tool == "sed_terrain_bake_atlas")
    {
        if (auto it = request.object.find("layers"); it != request.object.end() && it->second.type == Json::Type::Array)
            for (auto& entry : it->second.array)
                if (entry.isObject() && entry.find("pngPath") && !path(entry, "pngPath")) return false;
    }
    if (tool == "sed_destructible_wall" || tool == "sed_slash_grate" || tool == "sed_conveyor"
        || tool == "sed_wind_tunnel" || tool == "sed_hazard_sector" || tool == "sed_teleporter")
    {
        if (request.find("assetOutputDir") && !path(request, "assetOutputDir", true)) return false;
    }
    if (tool == "sed_preset_capture")
    {
        if (!stringPaths(request, "resourceRoots") || !stringPaths(request, "gobs")) return false;
    }
    if (tool == "sed_preset_mount")
    {
        if (request.find("presetPath") && !path(request, "presetPath")) return false;
        if (request.find("projectDir") && !path(request, "projectDir", true)) return false;
        if (const Json* ts = request.find("templateSource"))
        {
            if (ts->type == Json::Type::String) { if (!path(request, "templateSource")) return false; }
            else if (!boundFile(request, "templateSource")) return false;
        }
    }
    if (tool == "sed_spline_corridor" || tool == "sed_water_fill")
    {
        if (request.find("assetOutputDir") && !path(request, "assetOutputDir", true)) return false;
    }
    if (tool == "sed_model_topology_op")
    {
        if (request.find("inputPath") && !path(request, "inputPath")) return false;
    }
    if (tool == "sed_scatter_things" || tool == "sed_thing_align_surface")
    {
        if (const Json* ts = request.find("templateSource"))
        {
            if (ts->type == Json::Type::String) { if (!path(request, "templateSource")) return false; }
            else if (!boundFile(request, "templateSource")) return false;
        }
    }
    if (tool == "sed_merge_static_things" || tool == "sed_audit_runtime_headroom"
        || tool == "sed_gameplay_sight_jump" || tool == "sed_export_level_glb"
        || tool == "sed_engine_budget_audit")
    {
        if (const Json* ts = request.find("templateSource"))
        {
            if (ts->type == Json::Type::String) { if (!path(request, "templateSource")) return false; }
            else if (!boundFile(request, "templateSource")) return false;
        }
        if (!stringPaths(request, "resourceRoots") || !stringPaths(request, "gobs")) return false;
        if (tool == "sed_merge_static_things" && request.find("modelOutDir") && !path(request, "modelOutDir", true)) return false;
    }
    if (tool == "sed_jkweb_bundle")
    {
        if (auto it = request.object.find("archives"); it != request.object.end() && it->second.type == Json::Type::Array)
        {
            for (auto& entry : it->second.array)
            {
                if (entry.type == Json::Type::String)
                {
                    Json holder = Json::makeObject();
                    holder.set("path", entry);
                    if (!path(holder, "path")) return false;
                    entry = holder.object.at("path");
                }
                else if (entry.isObject() && !path(entry, "path"))
                {
                    return false;
                }
            }
        }
        if (!stringPaths(request, "stockArchives")) return false;
        if (request.find("fogJsonPath") && !path(request, "fogJsonPath")) return false;
        if (!fileArray(request, "jkgmFiles") || !fileArray(request, "additionalFiles") || !fileArray(request, "modFiles")) return false;
        if (!stringPaths(request, "modelsDatFiles") || !stringPaths(request, "sabersDatFiles") || !stringPaths(request, "jkStringsUniFiles")) return false;
    }
    if (tool == "sed_compile_lighting_states")
    {
        if (auto it = request.object.find("states"); it != request.object.end() && it->second.type == Json::Type::Array)
            for (auto& st : it->second.array)
                if (st.isObject() && st.find("levelPath") && !path(st, "levelPath")) return false;
        if (request.find("assetOutputDir") && !path(request, "assetOutputDir", true)) return false;
    }
    if (tool == "sed_mission_script_assistant")
    {
        if (request.find("uniInputPath") && !path(request, "uniInputPath")) return false;
        if (request.find("uniOutputPath") && !path(request, "uniOutputPath", true)) return false;
        if (request.find("assetOutputDir") && !path(request, "assetOutputDir", true)) return false;
        if (const Json* ts = request.find("templateSource"))
        {
            if (ts->type == Json::Type::String) { if (!path(request, "templateSource")) return false; }
            else if (!boundFile(request, "templateSource")) return false;
        }
    }
    if (tool == "sed_retail_portal_hygiene")
    {
        if (!stringPaths(request, "resourceRoots") || !stringPaths(request, "gobs")) return false;
        if (request.find("cogPath") && !path(request, "cogPath")) return false;
    }
    if (tool == "sed_model_articulation_op")
    {
        if (!stringPaths(request, "keyPaths")) return false;
        if (request.find("pupPath") && !path(request, "pupPath")) return false;
    }
    if (tool == "sed_sky_panorama_op")
    {
        if (request.find("levelPath") && !path(request, "levelPath")) return false;
        if (request.find("imagePath") && !path(request, "imagePath")) return false;
        if (request.find("cmpPath") && !path(request, "cmpPath")) return false;
        if (request.find("indexedOutputPath") && !path(request, "indexedOutputPath", true)) return false;
        if (!stringPaths(request, "resourceRoots") || !stringPaths(request, "gobs")) return false;
    }
    if (tool == "sed_par_audio_op")
    {
        if (request.find("levelPath") && !path(request, "levelPath")) return false;
        if (request.find("assetOutputDir") && !path(request, "assetOutputDir", true)) return false;
        if (const Json* ts = request.find("templateSource"))
        {
            if (ts->type == Json::Type::String) { if (!path(request, "templateSource")) return false; }
            else if (!boundFile(request, "templateSource")) return false;
        }
    }
    if (tool == "sed_model_lighting_plan" || tool == "sed_model_lighting_apply")
    {
        auto wbIt = request.object.find("worldBake");
        if (wbIt != request.object.end() && wbIt->second.isObject())
        {
            auto lvlIt = wbIt->second.object.find("level");
            if (lvlIt != wbIt->second.object.end())
            {
                if (lvlIt->second.type == Json::Type::String)
                {
                    if (!path(wbIt->second, "level")) return false;
                }
                else if (lvlIt->second.isObject())
                {
                    if (!path(lvlIt->second, "path")) return false;
                }
            }
        }
    }
    if (patch || tool == "sed_snapshot" || tool == "sed_overview" || tool == "sed_bindings"
        || tool == "sed_diagnose" || tool == "sed_item_placement_check")
    {
        if (!fileArray(request, "resourceArchives") || !boundFile(request, "templateSource")) return false;
        if (tool == "sed_snapshot")
        {
            if (const Json* fj = request.find("fogJson"); fj && fj->type == Json::Type::String)
            {
                if (!path(request, "fogJson")) return false;
            }
        }
    }
    if (patch)
    {
        auto operations = request.object.find("operations");
        if (operations != request.object.end() && operations->second.type == Json::Type::Array)
            for (auto& operation : operations->second.array)
            {
                if (!operation.isObject()) continue;
                if (!fileArray(operation, "resourceArchives") || !boundFile(operation, "templateSource")) return false;
                const auto* op = operation.find("op");
                if (!op || op->type != Json::Type::String) continue;
                if (op->str == "insertPrefab" && !path(operation, "prefabFile")) return false;
                if (op->str == "importConvexMeshSector" && !path(operation, "modelFile")) return false;
                if (op->str == "bakeLighting"
                    && (!stringPaths(operation, "resourceRoots") || !stringPaths(operation, "gobs"))) return false;
            }
    }
    if (tool == "sed_lower_split_cogs" && !fileArray(request, "resourceArchives")) return false;
    if (tool == "sed_mat_recipe_compile")
        if (!boundFile(request, "recipe") || !fileArray(request, "cels") || !boundFile(request, "palette")) return false;
    if (tool == "sed_mat_batch_cmp")
    {
        if (!boundFile(request, "sourcePalette") || !boundFile(request, "targetPalette")) return false;
        auto inputs = request.object.find("inputs");
        if (inputs != request.object.end() && inputs->second.type == Json::Type::Array)
            for (auto& entry : inputs->second.array)
                if (!path(entry, "path", false) || !path(entry, "output", true)) return false;
    }
    if ( tool == "sed_campaign_check" )
    {
        return boundFile(request, "episode") && fileArray(request, "inputs") && boundFile(request, "baseline");
    }
    if (tool == "sed_arch_validate" && !fileArray(request, "models")) return false;
    if (tool == "sed_dependencies" && !fileArray(request, "archives")) return false;
    if (tool == "sed_package_plan" || tool == "sed_package_apply")
        if (!fileArray(request, "archives", true) || !stringPaths(request, "stockArchives")) return false;
    if (tool == "sed_mat_create")
        if (!fileArray(request, "cels") || !boundFile(request, "palette")) return false;
    if (tool == "sed_cmp_create" && !boundFile(request, "master")) return false;
    if (tool == "sed_assistant_check" && (!boundFile(request, "level") || !boundFile(request, "script"))) return false;
    if (tool == "sed_cog_run")
    {
        if (!boundFile(request, "level")) return false;
        auto cogs = request.object.find("cogs");
        if (cogs != request.object.end() && cogs->second.type == Json::Type::Array)
            for (auto& cog : cogs->second.array)
                if (cog.isObject() && !boundFile(cog, "script")) return false;
    }
    if (tool == "sed_cmp_master_create"
        && (!boundFile(request, "master") || !fileArray(request, "protectMaterials") || !fileArray(request, "protectArchives")))
        return false;
    if (tool == "sed_archive_create" && !fileArray(request, "entries")) return false;
    if (tool == "sed_jo_ja_plan" || tool == "sed_jo_ja_apply")
    {
        const auto normalizeRecipe = [&](Json& recipe) {
            if (!boundFile(recipe, "source") || !boundFile(recipe, "palette")) return false;
            auto materials = recipe.object.find("materials");
            if (materials != recipe.object.end() && materials->second.type == Json::Type::Array)
                for (auto& material : materials->second.array)
                    if (material.isObject() && !boundFile(material, "source")) return false;
            return true;
        };
        if (!normalizeRecipe(request)) return false;
        auto reimport = request.object.find("reimport");
        if (reimport != request.object.end() && reimport->second.isObject())
        {
            if (!boundFile(reimport->second, "authoredArchive")) return false;
            auto baseline = reimport->second.object.find("baselineRecipe");
            if (baseline != reimport->second.object.end() && baseline->second.isObject()
                && !normalizeRecipe(baseline->second)) return false;
        }
    }
    if (tool == "sed_model_import")
    {
        if (!boundFile(request, "source") || !path(request, "exportBaseColor", true)) return false;
        auto materials = request.object.find("materials");
        if (materials != request.object.end() && materials->second.type == Json::Type::Array)
            for (auto& material : materials->second.array)
                if (material.isObject() && !boundFile(material, "matFile")) return false;
    }
    if (tool == "sed_overview" && !path(request, "output", true)) return false;
    if (tool == "sed_launch_plan")
    {
        if (!path(request, "gameDirectory") || !path(request, "projectDirectory")) return false;
        auto executable = request.object.find("executable");
        const auto* gameDirectory = request.find("gameDirectory");
        if (executable != request.object.end() && executable->second.type == Json::Type::String
            && gameDirectory && gameDirectory->type == Json::Type::String
            && !executable->second.str.empty() && fs::path(executable->second.str).is_relative())
        {
            executable->second = Json::makeString((fs::path(gameDirectory->str) / executable->second.str).string());
        }
        if (!path(request, "executable")) return false;
    }
    return true;
}

// --- operation journal ----------------------------------------------------
// Append-only JSONL under <workspace>/.sed-mcp/journal.jsonl. The last
// record for an operationId wins. A write first records "started";
// only after the agent call returns is it "completed" or "failed".
// A "started" record left behind means the outcome is uncertain: the
// write is never silently retried under that operationId.

fs::path journalPath() { return g_workspace / ".sed-mcp" / "journal.jsonl"; }

class JournalError final : public std::runtime_error
{
public:
    explicit JournalError(const std::string& message) : std::runtime_error(message) {}
};

fs::file_status journalStatus(const fs::path& path)
{
    std::error_code error;
    const auto status = fs::symlink_status(path, error);
    if ( error && error != std::errc::no_such_file_or_directory )
    {
        throw JournalError("Cannot inspect the operation journal: " + error.message());
    }
    return status;
}

// Internal journal paths must be ordinary files/directories, not aliases.
// In particular, weakly_canonical alone does not resolve a dangling symlink:
// opening that leaf for append could create its target outside the workspace.
bool journalExists()
{
    const auto parent = journalStatus(journalPath().parent_path());
    if ( !fs::exists(parent) )
    {
        return false;
    }
    if ( fs::is_symlink(parent) || !fs::is_directory(parent) )
    {
        throw JournalError("The operation journal parent must be a real directory");
    }
    const auto file = journalStatus(journalPath());
    if ( fs::is_symlink(file) || (fs::exists(file) && !fs::is_regular_file(file)) )
    {
        throw JournalError("The operation journal must be a regular file, not a symlink or special file");
    }
    if ( !isWithin(journalPath(), g_workspace) )
    {
        throw JournalError("The operation journal is outside the workspace");
    }
    return fs::exists(file);
}

struct JournalEntry
{
    std::string operationId;
    std::string tool;
    std::string state; // started | completed | failed
    std::string fingerprint;
    Json result; // journaled result payload for completed writes
    bool found = false;
};

std::string fingerprintOf(const std::string& tool, const Json& arguments)
{
    // The fingerprint binds the intent (tool + arguments) but not the
    // operationId itself, so an interrupted caller re-issuing the same
    // call under the same operationId matches its journal record.
    Json intent = arguments;
    intent.object.erase("operationId");
    return sed_agent::sha256Hex(tool + "\n" + sed_agent::toJsonString(intent));
}

JournalEntry lookupOperation(const std::string& operationId)
{
    JournalEntry latest;
    if ( !journalExists() )
    {
        return latest;
    }
    std::ifstream in(journalPath(), std::ios::binary);
    if ( !in )
    {
        throw JournalError("Cannot open the operation journal for reading");
    }
    std::string line;
    while ( std::getline(in, line) )
    {
        if ( in.eof() )
        {
            throw JournalError("The operation journal has an unterminated record; its history must be recovered before another write");
        }
        if ( line.empty() )
        {
            continue;
        }
        Json row;
        try
        {
            row = sed_agent::parseJson(line);
        }
        catch ( const std::runtime_error& )
        {
            throw JournalError("The operation journal contains malformed JSON; its history must be recovered before another write");
        }
        const auto field = [&](const char* name) -> const std::string&
        {
            const Json* value = row.find(name);
            if ( !value || value->type != Json::Type::String || value->str.empty() )
            {
                throw JournalError("The operation journal contains an incomplete record");
            }
            return value->str;
        };
        const std::string& id = field("operationId");
        const std::string& tool = field("tool");
        const std::string& state = field("state");
        const std::string& fingerprint = field("fingerprint");
        const Json* result = row.find("result");
        if ( state != "started" && state != "completed" && state != "failed" )
        {
            throw JournalError("The operation journal contains an unknown state");
        }
        if ( state != "started" )
        {
            const Json* ok = result ? result->find("ok") : nullptr;
            if ( !result || !result->isObject() || !ok || ok->type != Json::Type::Bool
                || ok->boolean != (state == "completed") )
            {
                throw JournalError("The operation journal is missing a consistent command result");
            }
        }
        if ( id != operationId )
        {
            continue;
        }
        latest.found = true;
        latest.operationId = operationId;
        latest.tool = tool;
        latest.state = state;
        latest.fingerprint = fingerprint;
        latest.result = result ? *result : Json{};
    }
    if ( in.bad() || (in.fail() && !in.eof()) )
    {
        throw JournalError("Cannot finish reading the operation journal");
    }
    return latest;
}

void appendJournal(const std::string& operationId, const std::string& tool,
                   const std::string& state, const std::string& fingerprint,
                   const Json* result)
{
    (void)journalExists();
    std::error_code ec;
    fs::create_directories(journalPath().parent_path(), ec);
    if ( ec )
    {
        throw JournalError("Cannot create the operation journal directory: " + ec.message());
    }
    (void)journalExists();
    Json row = Json::makeObject();
    row.set("operationId", Json::makeString(operationId));
    row.set("tool", Json::makeString(tool));
    row.set("state", Json::makeString(state));
    row.set("fingerprint", Json::makeString(fingerprint));
    if (result) row.set("result", *result);
    std::ofstream out(journalPath(), std::ios::binary | std::ios::app);
    if ( !out )
    {
        throw JournalError("Cannot open the operation journal for append");
    }
    out << sed_agent::toJsonString(row) << '\n';
    out.flush();
    if ( !out )
    {
        throw JournalError("Cannot write and flush the operation journal");
    }
    out.close();
    if ( !out )
    {
        throw JournalError("Cannot close the operation journal after append");
    }
}

Json journalFailure(const std::string& operationId, const JournalError& error, const Json* commandResult = nullptr)
{
    Json output = policyErrorPayload(commandResult ? "journalOutcomeUncertain" : "journalUnavailable",
        commandResult ? "The command returned, but its journal completion could not be recorded: " + std::string(error.what())
            : "The operation journal is unavailable; this request did not execute the command: " + std::string(error.what()));
    output.set("operationId", Json::makeString(operationId));
    output.set("commandExecuted", Json::makeBool(commandResult != nullptr));
    output.set("journaled", Json::makeBool(false));
    output.set("state", Json::makeString(commandResult ? "uncertain" : "unavailable"));
    output.set("outcome", Json::makeString("uncertain"));
    if ( commandResult )
    {
        output.set("commandResult", *commandResult);
    }
    return output;
}

const Json* findArg(const Json& args, const char* key)
{
    return args.isObject() ? args.find(key) : nullptr;
}

bool requiredPathArg(const Json& args, const char* key, std::string& out)
{
    const Json* v = findArg(args, key);
    if (!v || v->type != Json::Type::String || v->str.empty()) return false;
    out = v->str;
    return true;
}

Json missingArg(const char* tool, const char* key)
{
    return policyErrorPayload("invalidArguments",
        std::string(tool) + " requires string argument '" + key + "'");
}

Json runAgent(const std::string& command, const std::vector<std::string>& args, bool& isError,
    const Json* request = nullptr, std::size_t nativeReceiptLimit = sed_agent::kMaxRequestBytes)
{
    try
    {
        // The MCP transport retains stdin for the next JSON-RPC message.
        std::istringstream input(request ? sed_agent::toJsonString(*request) : std::string{});
        sed_agent::CommandOptions options;
        options.requestInput = &input;
        options.nativeReceiptLimit = nativeReceiptLimit;
        options.resourceReadPolicy = [](const fs::path& resolved)
        {
            Json error;
            if (!checkReadablePath(resolved, sed_agent::pathForDiagnostic(resolved), error))
                throw sed_agent::AgentError{ sed_agent::kExitRefusal,
                    error.object.at("error").str, "outsideWorkspace" };
        };
        Json result = sed_agent::runCommand(command, args, options);
        isError = false;
        return result;
    }
    catch (const sed_agent::AgentError& e)
    {
        isError = true;
        return agentErrorPayload(e);
    }
}

// Runs a mutating agent command under the operation journal. With an
// operationId, a completed journal record is replayed from the journal
// (the write is NOT executed again); a leftover "started" record is
// reported as uncertain; a fingerprint mismatch is a conflict.
Json runWrite(const std::string& tool, const Json& arguments,
              const std::string& command, const std::vector<std::string>& args,
              bool& isError, const Json* request = nullptr, std::size_t nativeReceiptLimit = sed_agent::kMaxRequestBytes)
{
    std::string operationId;
    if (const Json* v = findArg(arguments, "operationId"))
    {
        if (v->type != Json::Type::String || v->str.empty())
        {
            isError = true;
            return policyErrorPayload("invalidArguments", tool + " operationId must be a non-empty string");
        }
        operationId = v->str;
    }
    if (operationId.empty())
    {
        Json result = runAgent(command, args, isError, request, nativeReceiptLimit);
        result.set("operationId", Json{});
        return result;
    }
    const std::string fingerprint = fingerprintOf(tool, arguments);
    JournalEntry prior;
    try
    {
        prior = lookupOperation(operationId);
    }
    catch ( const JournalError& error )
    {
        isError = true;
        return journalFailure(operationId, error);
    }
    if (prior.found)
    {
        if (prior.fingerprint != fingerprint)
        {
            isError = true;
            Json out = policyErrorPayload("operationIdConflict",
                "operationId '" + operationId + "' was already used for a different request");
            out.set("operationId", Json::makeString(operationId));
            return out;
        }
        if (prior.state == "completed")
        {
            isError = false;
            Json out = prior.result;
            out.set("operationId", Json::makeString(operationId));
            out.set("journaled", Json::makeBool(true));
            return out;
        }
        // started (uncertain) or failed: never silently retry the write.
        isError = true;
        Json out = Json::makeObject();
        out.set("ok", Json::makeBool(false));
        out.set("operationId", Json::makeString(operationId));
        out.set("state", Json::makeString(prior.state));
        out.set("outcome", Json::makeString("uncertain"));
        out.set("error", Json::makeString(
            "operation '" + operationId + "' has no completed journal record; "
            "query sed_outcome instead of replaying the write"));
        return out;
    }
    try
    {
        appendJournal(operationId, tool, "started", fingerprint, nullptr);
    }
    catch ( const JournalError& error )
    {
        isError = true;
        return journalFailure(operationId, error);
    }
    Json result = runAgent(command, args, isError, request, nativeReceiptLimit);
    result.set("operationId", Json::makeString(operationId));
    try
    {
        appendJournal(operationId, tool, isError ? "failed" : "completed", fingerprint, &result);
    }
    catch ( const JournalError& error )
    {
        isError = true;
        return journalFailure(operationId, error, &result);
    }
    return result;
}

Json outcomeTool(const Json& arguments, bool& isError)
{
    std::string operationId;
    if (!requiredPathArg(arguments, "operationId", operationId))
    {
        isError = true;
        return missingArg("sed_outcome", "operationId");
    }
    isError = false;
    JournalEntry entry;
    try
    {
        entry = lookupOperation(operationId);
    }
    catch ( const JournalError& error )
    {
        isError = true;
        return journalFailure(operationId, error);
    }
    Json out = Json::makeObject();
    out.set("operationId", Json::makeString(operationId));
    if (!entry.found)
    {
        out.set("ok", Json::makeBool(true));
        out.set("state", Json::makeString("unknown"));
        out.set("outcome", Json::makeString("unknown"));
        return out;
    }
    out.set("ok", Json::makeBool(true));
    out.set("tool", Json::makeString(entry.tool));
    out.set("state", Json::makeString(entry.state));
    out.set("outcome", Json::makeString(
        entry.state == "completed" ? "completed"
        : entry.state == "failed" ? "failed" : "uncertain"));
    if (entry.state == "completed") out.set("result", entry.result);
    return out;
}

// --- tool dispatch ----------------------------------------------------------
// Each branch only checks file policy, binds the caller's request JSON,
// and forwards to the identical sed-agent command. Read tools never touch
// the journal; write tools go through runWrite (journal + no-overwrite is
// enforced by the agent layer's create-new apply).

std::optional<std::string> levelToolPath(const std::string& name, const Json& arguments,
    const char* key, bool writable, Json& error)
{
    std::string raw;
    if ( !requiredPathArg(arguments, key, raw) || !sed_agent::isUtf8PathText(raw) )
    {
        error = policyErrorPayload("invalidArguments",
            name + " requires a non-empty UTF-8 filesystem path without NUL bytes in '" + key + "'");
        return std::nullopt;
    }
    const auto resolved = resolveAgainstWorkspace(sed_agent::pathFromUtf8(raw));
    const bool admitted = writable ? checkWritablePath(resolved, raw, error) : checkReadablePath(resolved, raw, error);
    if ( !admitted ) return std::nullopt;
    return sed_agent::pathToUtf8(resolved);
}

Json createLevelTool(const Json& arguments, std::vector<std::string> args, bool& isError)
{
    const Json* request = nullptr;
    std::string kind;
    if ( requiredPathArg(arguments, "kind", kind) )
    {
        if ( !sed_agent::isNewLevelKind(kind) )
        {
            isError = true;
            return policyErrorPayload("invalidArguments", "sed_new kind must be jk, jkdf2, mots, droidworks, ijim or indy");
        }
        args.push_back(kind);
    }
    else
    {
        request = findArg(arguments, "request");
        if ( request && !request->isObject() )
        {
            isError = true;
            return policyErrorPayload("invalidArguments", "sed_new request must be an object");
        }
        if ( request )
        {
            args.push_back("-");
        }
    }
    return runWrite("sed_new", arguments, "new", args, isError, request);
}

Json callLevelTool(const std::string& name, const Json& arguments, bool& isError)
{
    if ( name == "sed_map_requirements"
        && (!arguments.isObject() || arguments.object.size() != 2 || !arguments.find("path") || !arguments.find("request")) )
    {
        isError = true;
        return policyErrorPayload("invalidArguments", "sed_map_requirements requires only path and request");
    }
    const bool create = name == "sed_new";
    const bool apply = name == "sed_apply";
    Json policyError;
    const auto path = levelToolPath(name, arguments, create ? "output" : "path", create, policyError);
    if ( !path )
    {
        isError = true;
        return policyError;
    }
    std::vector<std::string> args{ *path };
    if ( name == "sed_inspect" || name == "sed_discover" ) return runAgent("inspect", args, isError);
    const auto* id = findArg(arguments, "operationId");
    if ( (create || apply) && id && id->type == Json::Type::String && !sed_agent::isValidJsonUtf8(id->str) )
    {
        isError = true;
        return policyErrorPayload("invalidArguments", name + " operationId must be a UTF-8 string");
    }
    if ( create ) return createLevelTool(arguments, std::move(args), isError);

    std::optional<std::string> output;
    if ( apply )
    {
        output = levelToolPath(name, arguments, "output", true, policyError);
        if ( !output )
        {
            isError = true;
            return policyError;
        }
    }
    Json normalizedArguments = arguments;
    if ( !normalizeRequestPaths(name, normalizedArguments, policyError) )
    {
        isError = true;
        return policyError;
    }
    const Json* request = findArg(normalizedArguments, "request");
    if ( (request && !request->isObject()) || (!request && name != "sed_diagnose") )
    {
        isError = true;
        return policyErrorPayload("invalidArguments", name + " requires a 'request' object");
    }
    if ( request ) args.push_back("-");
    if ( name == "sed_map_requirements" )
    {
        return runAgent("map-requirements", args, isError, request);
    }
    if ( !output ) return runAgent(name == "sed_diagnose" ? "validate" : name.substr(4), args, isError, request);

    args.push_back(*output);
    std::string expected;
    if ( requiredPathArg(arguments, "expectedOutputSha256", expected) ) args.push_back(expected);
    return runWrite(name, arguments, "apply", args, isError, request);
}

Json callNativeModelTool(const std::string& name, const Json& arguments, bool& isError)
{
    std::string path, output, expected;
    Json policyError;
    const bool inspect = name == "sed_model_native_inspect";
    const bool apply = name == "sed_model_native_apply";
    const bool compare = name == "sed_model_collision_compare";
    if ( !arguments.isObject() )
    {
        isError = true;
        return policyErrorPayload("invalidArguments", name + " requires an argument object");
    }
    for ( const auto& [key, value] : arguments.object )
    {
        if ( key == "path" || (inspect && key == "query") || (!inspect && !compare && key == "request")
            || (compare && key == "candidate")
            || (apply && (key == "output" || key == "expectedRequestSha256"
                || key == "expectedOutputSha256" || key == "operationId")) )
        {
            continue;
        }
        isError = true;
        return policyErrorPayload("invalidArguments", name + " contains an unknown argument");
    }
    if ( !requiredPathArg(arguments, "path", path) || !sed_agent::isUtf8PathText(path) )
    {
        isError = true;
        return missingArg(name.c_str(), "path");
    }
    const auto source = resolveAgainstWorkspace(sed_agent::pathFromUtf8(path));
    if ( !checkReadablePath(source, path, policyError) )
    {
        isError = true;
        return policyError;
    }
    std::vector<std::string> args{ sed_agent::pathToUtf8(source) };
    if ( compare )
    {
        std::string candidate;
        if ( !requiredPathArg(arguments, "candidate", candidate) || !sed_agent::isUtf8PathText(candidate) )
        {
            isError = true;
            return missingArg(name.c_str(), "candidate");
        }
        const auto candidatePath = resolveAgainstWorkspace(sed_agent::pathFromUtf8(candidate));
        if ( !checkReadablePath(candidatePath, candidate, policyError) )
        {
            isError = true;
            return policyError;
        }
        args.push_back(sed_agent::pathToUtf8(candidatePath));
        return runAgent("model-collision-compare", args, isError);
    }
    if ( inspect )
    {
        const auto* query = findArg(arguments, "query");
        if ( query )
        {
            if ( !query->isObject() )
            {
                isError = true;
                return policyErrorPayload("invalidArguments", "query must be an object");
            }
            args.push_back("-");
        }
        return runAgent("model-native-inspect", args, isError, query);
    }
    const Json* request = findArg(arguments, "request");
    if ( !request || !request->isObject() )
    {
        isError = true;
        return policyErrorPayload("invalidArguments", "request must be an object");
    }
    args.push_back("-");
    if ( !apply )
    {
        return runAgent("model-native-plan", args, isError, request);
    }
    std::string intent;
    if ( !requiredPathArg(arguments, "expectedRequestSha256", intent)
        || !requiredPathArg(arguments, "expectedOutputSha256", expected)
        || !requiredPathArg(arguments, "output", output) || !sed_agent::isUtf8PathText(output) )
    {
        isError = true;
        return missingArg(name.c_str(), "expectedRequestSha256/expectedOutputSha256/output");
    }
    const auto* id = arguments.find("operationId");
    if ( id && (id->type != Json::Type::String || id->str.empty() || !sed_agent::isValidJsonUtf8(id->str)) )
    {
        isError = true;
        return policyErrorPayload("invalidArguments", "operationId must be a non-empty UTF-8 string");
    }
    const auto destination = resolveAgainstWorkspace(sed_agent::pathFromUtf8(output));
    if ( !checkWritablePath(destination, output, policyError) )
    {
        isError = true;
        return policyError;
    }
    args.insert(args.end(), { intent, expected, sed_agent::pathToUtf8(destination) });
    // Reserve the exact additional keys that a completed receipt or its replay will carry.
    Json additions = Json::makeObject();
    additions.set("operationId", id ? *id : Json{});
    if ( id )
    {
        additions.set("journaled", Json::makeBool(true));
    }
    const auto extra = sed_agent::toJsonString(additions).size() - 1; // Replace braces with a leading comma.
    const auto cap = sed_agent::kMaxRequestBytes;
    return runWrite(name, arguments, "model-native-apply", args, isError, request, cap - std::min(cap, extra));
}

Json callTool(const std::string& name, const Json& arguments, bool& isError, bool& known)
{
    known = true;
    isError = false;
    std::string path, output, expected;
    Json policyError;
    const bool levelTool = name == "sed_new" || name == "sed_inspect" || name == "sed_query"
        || name == "sed_select" || name == "sed_map_requirements" || name == "sed_diagnose" || name == "sed_plan" || name == "sed_apply"
        || (name == "sed_discover" && findArg(arguments, "path") && !findArg(arguments, "topic"));
    if ( levelTool || name == "sed_model_native_inspect" || name == "sed_model_native_plan" || name == "sed_model_native_apply"
        || name == "sed_model_collision_compare" )
    {
        try
        {
            return levelTool ? callLevelTool(name, arguments, isError) : callNativeModelTool(name, arguments, isError);
        }
        catch ( const std::system_error& ) // also fs::filesystem_error; MSVC narrow conversion throws the base
        {
            isError = true;
            return policyErrorPayload("nativePathUnavailable", "Cannot prepare a native filesystem path");
        }
    }
    if ( name == "sed_campaign_check" )
    {
        const auto* request = arguments.find("request");
        if ( arguments.object.size() != 1 || !request || !request->isObject() )
        {
            isError = true;
            return policyErrorPayload("invalidArguments", "sed_campaign_check requires exactly one request object");
        }
        if ( !sed_agent::campaignNumbersAreIntegers(*request) )
        {
            isError = true;
            return agentErrorPayload({sed_agent::kExitUsage, "Campaign numbers must be exact integers", "campaignContractInvalid"});
        }
    }
    if ( name == "sed_dependencies" || name == "sed_cog_links" )
    {
        if ( !arguments.isObject() )
        {
            isError = true;
            return policyErrorPayload("invalidArguments", name + " requires an argument object");
        }
        for ( const auto& [key, value] : arguments.object )
        {
            (void)value;
            if ( key != "path" && key != "request" )
            {
                isError = true;
                return policyErrorPayload("invalidArguments", name + " accepts only path and request arguments");
            }
        }
        if ( !requiredPathArg(arguments, "path", path) )
        {
            isError = true;
            return missingArg(name.c_str(), "path");
        }
        const Json* request = findArg(arguments, "request");
        if ( !request || !request->isObject() )
        {
            isError = true;
            return policyErrorPayload("invalidArguments", name + " requires a 'request' object");
        }
        // Validate original values before path normalization or any capture.
        // The same domain validator also governs direct CLI invocation.
        try
        {
            sed_agent::validateDependencyPath(path);
            if ( name == "sed_cog_links" )
            {
                sed_agent::validateCogLinksRequest(*request);
                const auto source = levelToolPath(name, arguments, "path", false, policyError);
                if ( !source )
                {
                    isError = true;
                    return policyError;
                }
                Json normalized = *request;
                for ( auto& archive : normalized.object.at("resourceArchives").array )
                {
                    const auto resolved = levelToolPath(name, archive, "path", false, policyError);
                    if ( !resolved )
                    {
                        isError = true;
                        return policyError;
                    }
                    archive.set("path", Json::makeString(*resolved));
                }
                return runAgent("cog-links", { *source, "-" }, isError, &normalized);
            }
            sed_agent::validateDependencyRequest(*request);
        }
        catch ( const sed_agent::AgentError& error )
        {
            isError = true;
            return agentErrorPayload(error);
        }
        catch ( const std::system_error& ) // also fs::filesystem_error; MSVC narrow conversion throws the base
        {
            isError = true;
            return policyErrorPayload("nativePathUnavailable", "Cannot prepare a native filesystem path");
        }
        if ( !checkReadable(path, policyError) )
        {
            isError = true;
            return policyError;
        }
        Json normalized = arguments;
        if ( !normalizeRequestPaths(name, normalized, policyError) )
        {
            isError = true;
            return policyError;
        }
        return runAgent("dependencies", { workspaceRelativeArg(path), "-" }, isError, normalized.find("request"));
    }
    if (name == "sed_jo_ja_inspect" || name == "sed_jo_ja_plan" || name == "sed_jo_ja_apply")
    {
        for (const auto& field : arguments.object)
        {
            const auto& key = field.first;
            const bool allowed = name == "sed_jo_ja_inspect" ? (key == "path" || key == "brush" || key == "sideOffset" || key == "target" || key == "sourceVisibility" || key == "sourceLightmap" || key == "sourceLightmapRanking") : key == "request"
                || (name == "sed_jo_ja_apply" && (key == "output" || key == "expectedOutputSha256"
                    || key == "expectedManifestSha256" || key == "operationId"));
            if (!allowed)
            {
                isError = true;
                return policyErrorPayload("invalidArguments", name + " has an unknown argument: " + key);
            }
        }
    }
    Json normalizedArguments = arguments;
    if (!normalizeRequestPaths(name, normalizedArguments, policyError))
    {
        isError = true;
        return policyError;
    }
    auto needPath = [&]() { return requiredPathArg(arguments, "path", path); };
    auto readOk = [&]() { return checkReadable(path, policyError); };
    auto writeOk = [&](const std::string& raw) { return checkWritable(raw, policyError); };

    if (name == "sed_outcome") return outcomeTool(arguments, isError);

    // Additional domain commands use explicit routes. This deliberately does
    // not expose an arbitrary command/argv tool that could bypass file policy.
    if (name == "sed_statistics" || name == "sed_level_metrics" || name == "sed_dxf_inspect" || name == "sed_mat_inspect")
    {
        if (!needPath()) { isError = true; return missingArg(name.c_str(), "path"); }
        if (!readOk()) { isError = true; return policyError; }
        const std::string command = name == "sed_statistics" ? "statistics"
            : name == "sed_level_metrics" ? "level-metrics"
            : name == "sed_dxf_inspect" ? "dxf-inspect" : "mat-inspect";
        return runAgent(command, { workspaceRelativeArg(path) }, isError);
    }
    if (name == "sed_model_lint")
    {
        const Json* pathsArg = findArg(arguments, "paths");
        if (!pathsArg || pathsArg->type != Json::Type::Array || pathsArg->array.empty() || pathsArg->array.size() > 32)
        { isError = true; return policyErrorPayload("invalidArguments", "sed_model_lint requires 1..32 'paths'"); }
        std::vector<std::string> args;
        if (const auto* cm = findArg(arguments, "checkMaterials"))
        {
            if (cm->type != Json::Type::Bool) { isError = true; return policyErrorPayload("invalidArguments", "checkMaterials must be boolean"); }
            if (cm->boolean) args.push_back("--check-materials");
        }
        if (const auto* p = findArg(arguments, "parsec"))
        {
            if (p->type != Json::Type::Bool) { isError = true; return policyErrorPayload("invalidArguments", "parsec must be boolean"); }
            if (p->boolean) args.push_back("--parsec");
        }
        for (const Json& entry : pathsArg->array)
        {
            if (entry.type != Json::Type::String || entry.str.empty())
            { isError = true; return policyErrorPayload("invalidArguments", "sed_model_lint paths must be non-empty strings"); }
            if (!checkReadable(entry.str, policyError)) { isError = true; return policyError; }
            args.push_back(workspaceRelativeArg(entry.str));
        }
        return runAgent("model-lint", args, isError);
    }
    if (name == "sed_mat_fullbright")
    {
        std::string colormap;
        if (!requiredPathArg(arguments, "colormap", colormap)) { isError = true; return missingArg(name.c_str(), "colormap"); }
        if (!checkReadable(colormap, policyError)) { isError = true; return policyError; }
        const Json* pathsArg = findArg(arguments, "paths");
        if (!pathsArg || pathsArg->type != Json::Type::Array || pathsArg->array.empty() || pathsArg->array.size() > 256)
        { isError = true; return policyErrorPayload("invalidArguments", "sed_mat_fullbright requires 1..256 'paths'"); }
        std::vector<std::string> args{ workspaceRelativeArg(colormap) };
        for (const Json& entry : pathsArg->array)
        {
            if (entry.type != Json::Type::String || entry.str.empty())
            { isError = true; return policyErrorPayload("invalidArguments", "sed_mat_fullbright paths must be non-empty strings"); }
            if (!checkReadable(entry.str, policyError)) { isError = true; return policyError; }
            args.push_back(workspaceRelativeArg(entry.str));
        }
        return runAgent("mat-fullbright", args, isError);
    }
    if (name == "sed_lower_split_cogs")
    {
        if (!needPath()) { isError = true; return missingArg(name.c_str(), "path"); }
        if (!readOk()) { isError = true; return policyError; }
        const Json* request = findArg(normalizedArguments, "request");
        if (!request || !request->isObject())
        { isError = true; return policyErrorPayload("invalidArguments", "sed_lower_split_cogs requires a 'request' object"); }
        std::vector<std::string> args{ workspaceRelativeArg(path), "-" };
        if (requiredPathArg(arguments, "output", output))
        {
            if (!writeOk(output)) { isError = true; return policyError; }
            args.push_back(workspaceRelativeArg(output));
            return runWrite(name, arguments, "lower-split-cogs", args, isError, request);
        }
        return runAgent("lower-split-cogs", args, isError, request);
    }
    if (name == "sed_play_from_here")
    {
        if (!needPath()) { isError = true; return missingArg(name.c_str(), "path"); }
        if (!requiredPathArg(arguments, "output", output)) { isError = true; return missingArg(name.c_str(), "output"); }
        if (!readOk() || !writeOk(output)) { isError = true; return policyError; }
        std::vector<std::string> args{ workspaceRelativeArg(path) };
        for (const char* k : { "x", "y", "z", "yawDeg" })
        {
            const Json* v = findArg(arguments, k);
            if (!v || v->type != Json::Type::Number || !std::isfinite(v->number))
            { isError = true; return policyErrorPayload("invalidArguments", std::string("sed_play_from_here requires finite number '") + k + "'"); }
            args.push_back(sed_agent::toJsonString(*v));
        }
        args.push_back(workspaceRelativeArg(output));
        return runWrite(name, arguments, "play-from-here", args, isError);
    }
    if (name == "sed_cog_trace_parse")
    {
        if (!needPath()) { isError = true; return missingArg(name.c_str(), "path"); }
        if (!readOk()) { isError = true; return policyError; }
        std::vector<std::string> args{ workspaceRelativeArg(path) };
        if (const Json* rev = findArg(arguments, "expectedRevision"))
        {
            if (rev->type != Json::Type::String) { isError = true; return policyErrorPayload("invalidArguments", "expectedRevision must be a string"); }
            if (!rev->str.empty()) args.push_back(rev->str);
        }
        return runAgent("cog-trace-parse", args, isError);
    }
    if (name == "sed_model_dissolve")
    {
        if (!needPath()) { isError = true; return missingArg(name.c_str(), "path"); }
        if (!requiredPathArg(arguments, "output", output)) { isError = true; return missingArg(name.c_str(), "output"); }
        if (!readOk() || !writeOk(output)) { isError = true; return policyError; }
        return runWrite(name, arguments, "model-dissolve", { workspaceRelativeArg(path), workspaceRelativeArg(output) }, isError);
    }
    if (name == "sed_model_transplant_hierarchy")
    {
        std::string donor;
        if (!needPath()) { isError = true; return missingArg(name.c_str(), "path"); }
        if (!requiredPathArg(arguments, "donor", donor)) { isError = true; return missingArg(name.c_str(), "donor"); }
        if (!requiredPathArg(arguments, "output", output)) { isError = true; return missingArg(name.c_str(), "output"); }
        if (!readOk() || !checkReadable(donor, policyError) || !writeOk(output)) { isError = true; return policyError; }
        const Json* request = findArg(normalizedArguments, "request");
        if (!request || !request->isObject())
        { isError = true; return policyErrorPayload("invalidArguments", "sed_model_transplant_hierarchy requires a 'request' object"); }
        return runWrite(name, arguments, "model-transplant-hierarchy",
            { workspaceRelativeArg(path), workspaceRelativeArg(donor), "-", workspaceRelativeArg(output) }, isError, request);
    }
    if (name == "sed_model_clip_sectors")
    {
        std::string modelPath, levelOutput;
        if (!needPath()) { isError = true; return missingArg(name.c_str(), "path"); }
        if (!requiredPathArg(arguments, "modelPath", modelPath)) { isError = true; return missingArg(name.c_str(), "modelPath"); }
        if (!requiredPathArg(arguments, "output", output)) { isError = true; return missingArg(name.c_str(), "output"); }
        const bool hasLevelOut = requiredPathArg(arguments, "levelOutput", levelOutput);
        if (!readOk() || !checkReadable(modelPath, policyError) || !writeOk(output)
            || (hasLevelOut && !writeOk(levelOutput)))
        { isError = true; return policyError; }
        const Json* request = findArg(normalizedArguments, "request");
        if (!request || !request->isObject())
        { isError = true; return policyErrorPayload("invalidArguments", "sed_model_clip_sectors requires a 'request' object"); }
        std::vector<std::string> cmdArgs{
            workspaceRelativeArg(path), workspaceRelativeArg(modelPath), "-", workspaceRelativeArg(output)
        };
        if (hasLevelOut) cmdArgs.push_back(workspaceRelativeArg(levelOutput));
        return runWrite(name, arguments, "model-clip-sectors", std::move(cmdArgs), isError, request);
    }
    if (name == "sed_mat_recipe_compile" || name == "sed_terrain_3do_tiles" || name == "sed_cutscene_dialogue_script")
    {
        if (!requiredPathArg(arguments, "output", output)) { isError = true; return missingArg(name.c_str(), "output"); }
        if (!writeOk(output)) { isError = true; return policyError; }
        const Json* request = findArg(normalizedArguments, "request");
        if (!request || !request->isObject())
        { isError = true; return policyErrorPayload("invalidArguments", name + " requires a 'request' object"); }
        std::string command = name.substr(4);
        std::replace(command.begin(), command.end(), '_', '-');
        return runWrite(name, arguments, command, { "-", workspaceRelativeArg(output) }, isError, request);
    }
    if (name == "sed_mat_batch_cmp")
    {
        const Json* request = findArg(normalizedArguments, "request");
        if (!request || !request->isObject())
        { isError = true; return policyErrorPayload("invalidArguments", "sed_mat_batch_cmp requires a 'request' object"); }
        return runWrite(name, arguments, "mat-batch-cmp", { "-" }, isError, request);
    }
    if (name == "sed_bindings" || name == "sed_overview" || name == "sed_launch_plan"
        || name == "sed_prefab_capture" || name == "sed_export_sectors_model" || name == "sed_mat_create" || name == "sed_cmp_create" || name == "sed_cmp_master_create" || name == "sed_archive_create"
        || name == "sed_campaign_check" || name == "sed_cog_run" || name == "sed_assistant_check" || name == "sed_model_import" || name == "sed_terrain_3do" || name == "sed_key_plan" || name == "sed_key_apply")
    {
        const bool input = name == "sed_bindings" || name == "sed_overview" || name == "sed_prefab_capture"
            || name == "sed_export_sectors_model" || name == "sed_key_plan" || name == "sed_key_apply";
        const bool outputArg = name == "sed_prefab_capture" || name == "sed_export_sectors_model" || name == "sed_mat_create" || name == "sed_cmp_create"
            || name == "sed_cmp_master_create"
            || name == "sed_archive_create"
            || name == "sed_model_import" || name == "sed_terrain_3do" || name == "sed_key_apply";
        if (input)
        {
            if (!needPath()) { isError = true; return missingArg(name.c_str(), "path"); }
            if (!readOk()) { isError = true; return policyError; }
        }
        if (outputArg)
        {
            if (!requiredPathArg(arguments, "output", output)) { isError = true; return missingArg(name.c_str(), "output"); }
            if (!writeOk(output)) { isError = true; return policyError; }
        }
        if (name == "sed_key_apply" && !requiredPathArg(arguments, "expectedOutputSha256", expected))
        { isError = true; return missingArg(name.c_str(), "expectedOutputSha256"); }
        const Json* request = findArg(normalizedArguments, "request");
        if ( !request || !request->isObject() )
        { isError = true; return policyErrorPayload("invalidArguments", name + " requires a 'request' object"); }
        std::string command = name.substr(4);
        std::replace(command.begin(), command.end(), '_', '-');
        std::vector<std::string> args;
        if (input) args.push_back(workspaceRelativeArg(path));
        args.push_back("-");
        if (name == "sed_key_apply") args.push_back(expected);
        if (outputArg) args.push_back(workspaceRelativeArg(output));
        const bool writesOverview = name == "sed_overview" && request->find("output");
        return outputArg || writesOverview ? runWrite(name, arguments, command, args, isError, request) : runAgent(command, args, isError, request);
    }
    if (name == "sed_export_dxf" || name == "sed_dxf_import" || name == "sed_mat_export_png")
    {
        if (!needPath()) { isError = true; return missingArg(name.c_str(), "path"); }
        if (!requiredPathArg(arguments, "output", output)) { isError = true; return missingArg(name.c_str(), "output"); }
        if (!readOk() || !writeOk(output)) { isError = true; return policyError; }
        std::vector<std::string> args{ workspaceRelativeArg(path) };
        if (name == "sed_dxf_import")
        {
            const auto* height = findArg(arguments, "height");
            if (!height || height->type != Json::Type::Number || !std::isfinite(height->number))
            { isError = true; return policyErrorPayload("invalidArguments", "sed_dxf_import requires finite numeric height"); }
            args.push_back(sed_agent::toJsonString(*height));
        }
        args.push_back(workspaceRelativeArg(output));
        if (name == "sed_mat_export_png")
        {
            const auto* cel = findArg(arguments, "cel");
            const auto* palette = findArg(arguments, "palette");
            if (cel && (cel->type != Json::Type::Number || !std::isfinite(cel->number)
                || std::floor(cel->number) != cel->number || cel->number < 0 || cel->number > std::numeric_limits<int>::max()))
            { isError = true; return policyErrorPayload("invalidArguments", "sed_mat_export_png cel must be a nonnegative 32-bit integer"); }
            if (cel || palette) args.push_back(cel ? sed_agent::toJsonString(*cel) : "0");
            if (palette)
            {
                std::string palettePath;
                if (!requiredPathArg(arguments, "palette", palettePath)) { isError = true; return missingArg(name.c_str(), "palette"); }
                if (!checkReadable(palettePath, policyError)) { isError = true; return policyError; }
                args.push_back(workspaceRelativeArg(palettePath));
            }
        }
        return runWrite(name, arguments, name == "sed_export_dxf" ? "export-dxf" : name == "sed_dxf_import" ? "dxf-import" : "mat-export-png", args, isError);
    }
    if (name == "sed_key_inspect" || name == "sed_cog_check" || name == "sed_cog_compile" || name == "sed_native_inspect")
    {
        if (!needPath()) { isError = true; return missingArg(name.c_str(), "path"); }
        if (!readOk()) { isError = true; return policyError; }
        std::vector<std::string> args{ workspaceRelativeArg(path) };
        if (name == "sed_key_inspect")
        {
            if (findArg(arguments, "model"))
            {
                std::string model;
                if (!requiredPathArg(arguments, "model", model)) { isError = true; return missingArg(name.c_str(), "model"); }
                if (!checkReadable(model, policyError)) { isError = true; return policyError; }
                args.push_back(workspaceRelativeArg(model));
            }
            return runAgent("key-inspect", args, isError);
        }
        std::string game;
        if (!requiredPathArg(arguments, "game", game)) { isError = true; return missingArg(name.c_str(), "game"); }
        args.push_back(game);
        if (name == "sed_cog_check")
        {
            if (const auto* strict = findArg(arguments, "strict"))
            {
                if (strict->type != Json::Type::Bool)
                { isError = true; return policyErrorPayload("invalidArguments", "sed_cog_check strict must be boolean"); }
                if (strict->boolean) args.push_back("--strict");
            }
            return runAgent("cog-check", args, isError);
        }
        if (name == "sed_cog_compile")
        {
            for (const char* option : { "strict", "listing" })
            {
                if (const auto* flag = findArg(arguments, option))
                {
                    if (flag->type != Json::Type::Bool)
                    { isError = true; return policyErrorPayload("invalidArguments", std::string("sed_cog_compile ") + option + " must be boolean"); }
                    if (flag->boolean) args.push_back(std::string("--") + option);
                }
            }
            return runAgent("cog-compile", args, isError);
        }
        std::string format, workerConfig;
        if (!requiredPathArg(arguments, "format", format) || !requiredPathArg(arguments, "workerConfig", workerConfig))
        { isError = true; return missingArg(name.c_str(), "format/workerConfig"); }
        if (!checkReadable(workerConfig, policyError)
            || !checkReadable((resolveAgainstWorkspace(workerConfig).parent_path() / "sed-cpp-bridge.exe").string(), policyError))
        { isError = true; return policyError; }
        args.push_back(format); args.push_back(workspaceRelativeArg(workerConfig));
        return runAgent("native-inspect", args, isError);
    }
    if ( name == "sed_model_lighting_inspect" || name == "sed_model_lighting_plan"
        || name == "sed_model_lighting_apply" )
    {
        const bool inspect = name == "sed_model_lighting_inspect";
        const bool apply = name == "sed_model_lighting_apply";
        for ( const auto& [key, value] : arguments.object )
        {
            (void)value;
            if ( key != "path" && !(key == "request" && !inspect)
                && !(apply && (key == "output" || key == "expectedOutputSha256" || key == "operationId")) )
            {
                isError = true;
                return policyErrorPayload("invalidArguments", name + ": unknown argument '" + key + "'");
            }
        }
        if ( !needPath() )
        {
            isError = true;
            return missingArg(name.c_str(), "path");
        }
        if ( !readOk() )
        {
            isError = true;
            return policyError;
        }
        if ( inspect )
        {
            return runAgent("model-lighting-inspect", { workspaceRelativeArg(path) }, isError);
        }
        if ( apply )
        {
            if ( !requiredPathArg(arguments, "output", output)
                || !requiredPathArg(arguments, "expectedOutputSha256", expected) )
            {
                isError = true;
                return missingArg(name.c_str(), "output/expectedOutputSha256");
            }
            if ( !writeOk(output) )
            {
                isError = true;
                return policyError;
            }
        }
        const Json* request = findArg(normalizedArguments, "request");
        if ( !request || !request->isObject() )
        {
            isError = true;
            return policyErrorPayload("invalidArguments", name + " requires a 'request' object");
        }
        if ( apply )
        {
            return runWrite(name, arguments, "model-lighting-apply",
                { workspaceRelativeArg(path), "-", expected, workspaceRelativeArg(output) }, isError, request);
        }
        return runAgent("model-lighting-plan", { workspaceRelativeArg(path), "-" }, isError, request);
    }

    if (name == "sed_discover" || name == "sed_schema")
    {
        const auto* pathValue = findArg(arguments, "path");
        const auto* topic = findArg(arguments, "topic");
        if (pathValue && (topic || name == "sed_schema"))
        { isError = true; return policyErrorPayload("invalidArguments", name + " accepts either a discovery topic or the legacy inspect path"); }
        std::vector<std::string> args;
        if (topic)
        {
            if (topic->type != Json::Type::String || topic->str.empty())
            { isError = true; return missingArg(name.c_str(), "topic"); }
            args.push_back(topic->str);
        }
        return runAgent("schema", args, isError);
    }
    if (name == "sed_workbench_query" || name == "sed_arch_validate")
    {
        if (!needPath()) { isError = true; return missingArg(name.c_str(), "path"); }
        if (!readOk()) { isError = true; return policyError; }
        const Json* request = findArg(normalizedArguments, "request");
        if ( !request || !request->isObject() )
        { isError = true; return policyErrorPayload("invalidArguments", name + " requires a 'request' object"); }
        const std::string command = name == "sed_workbench_query" ? "workbench-query" : "arch-validate";
        return runAgent(command, { workspaceRelativeArg(path), "-" }, isError, request);
    }
    if (name == "sed_jo_ja_inspect")
    {
        if (!needPath()) { isError = true; return missingArg(name.c_str(), "path"); }
        if (!readOk()) { isError = true; return policyError; }
        std::vector<std::string> args{workspaceRelativeArg(path)};
        const auto* brush = findArg(arguments, "brush");
        const auto* offset = findArg(arguments, "sideOffset");
        const auto* target = findArg(arguments,"target");
        const auto* visibility = findArg(arguments, "sourceVisibility");
        const auto validIndex = [](const Json* v) {
            return v && v->type == Json::Type::Number && std::isfinite(v->number)
                && std::floor(v->number) == v->number && v->number >= 0 && v->number <= std::numeric_limits<int>::max();
        };
        const auto indexArg = [](const Json* v) { return std::to_string(static_cast<int>(v->number)); };
        if (const auto* ranking = findArg(arguments, "sourceLightmapRanking"))
        {
            const auto* top = ranking->find("top");
            const auto* steps = ranking->find("patchSubdivisions");
            if (!ranking->isObject() || visibility || target || brush || offset || findArg(arguments, "sourceLightmap") ||
                (top && (!validIndex(top) || top->number < 1 || top->number > 64)) ||
                (steps && (!validIndex(steps) || steps->number < 1 || steps->number > 16)) ||
                ranking->object.size() != (top ? 1u : 0u) + (steps ? 1u : 0u))
            {
                isError = true;
                return policyErrorPayload("invalidArguments", "Choose one map ranking with top 1 to 64 and patch subdivisions 1 to 16");
            }
            args.insert(args.end(), {"--lightmap-rank", top ? indexArg(top) : "12", steps ? indexArg(steps) : "4"});
        }
        else if ( const auto* lightmap = findArg(arguments, "sourceLightmap") )
        {
            const auto* surface = lightmap->find("surface");
            const auto* steps = lightmap->find("patchSubdivisions");
            if ( visibility || target || brush || offset || !validIndex(surface) ||
                 (steps && (!validIndex(steps) || steps->number < 1 || steps->number > 16)) ||
                 lightmap->object.size() != 1u + (steps ? 1u : 0u) )
            {
                isError = true;
                return policyErrorPayload("invalidArguments", "Choose one lightmap surface and optional patch subdivisions from 1 to 16");
            }
            args.insert(args.end(), {"--lightmap", indexArg(surface)});
            if ( steps )
            {
                args.push_back(indexArg(steps));
            }
        }
        else if ( visibility )
        {
            const auto* viewer = visibility->find("viewCluster");
            const auto* page = visibility->find("offset");
            if ( !visibility->isObject() || target || brush || offset || !viewer || viewer->type != Json::Type::Number ||
                 !std::isfinite(viewer->number) || std::floor(viewer->number) != viewer->number ||
                 viewer->number < -1 || viewer->number > 1048575 || (page && !validIndex(page)) ||
                 visibility->object.size() != 1u + (page ? 1u : 0u) )
            {
                isError = true;
                return policyErrorPayload("invalidArguments", "Choose a source visibility viewCluster and optional offset");
            }
            args.insert(args.end(), {"--visibility", indexArg(viewer)});
            if ( page ) args.push_back(indexArg(page));
        }
        else if (target)
        {
            const auto* level = target->find("level");
            const auto* sector = target->find("sector");
            const auto* subject = target->find("subject");
            const auto* surfaces = target->find("surfaceOffset");
            const auto* faces = target->find("faceOffset");
            if (!target->isObject() || brush || offset || !level || level->type != Json::Type::String
                || !subject || subject->type != Json::Type::String || !validIndex(sector)
                || (surfaces && !validIndex(surfaces)) || (faces && !validIndex(faces))
                || target->object.size() != 3u + (surfaces ? 1u : 0u) + (faces ? 1u : 0u))
            {
                isError=true;
                return policyErrorPayload("invalidArguments", "Choose a target level, sector, subject and optional page offsets");
            }
            args.insert(args.end(),{"--target",level->str,indexArg(sector),subject->str});
            if (surfaces || faces) args.push_back(surfaces ? indexArg(surfaces) : "0");
            if (faces) args.push_back(indexArg(faces));
        }
        else if (brush || offset)
        {
            if (!validIndex(brush) || (offset && !validIndex(offset)))
            {
                isError = true;
                return policyErrorPayload("invalidArguments", "Use a nonnegative brush index and optional sideOffset");
            }
            args.insert(args.end(),{"--brush",indexArg(brush)});
            if (offset) args.push_back(indexArg(offset));
        }
        return runAgent("jo-ja-inspect", args, isError);
    }
    if (name == "sed_jo_ja_plan" || name == "sed_jo_ja_apply")
    {
        const bool apply = name == "sed_jo_ja_apply";
        std::string manifest;
        if (apply)
        {
            if (!requiredPathArg(arguments, "output", output)
                || !requiredPathArg(arguments, "expectedOutputSha256", expected)
                || !requiredPathArg(arguments, "expectedManifestSha256", manifest))
            { isError = true; return missingArg(name.c_str(), "output/expectedOutputSha256/expectedManifestSha256"); }
            if (!writeOk(output)) { isError = true; return policyError; }
        }
        const Json* request = findArg(normalizedArguments, "request");
        if ( !request || !request->isObject() )
        { isError = true; return policyErrorPayload("invalidArguments", name + " requires a request object"); }
        if (apply) return runWrite(name, arguments, "jo-ja-apply",
            { "-", workspaceRelativeArg(output), expected, manifest }, isError, request);
        return runAgent("jo-ja-plan", { "-" }, isError, request);
    }
    if (name == "sed_package_plan")
    {
        if (!needPath()) { isError = true; return missingArg(name.c_str(), "path"); }
        if (!readOk()) { isError = true; return policyError; }
        const Json* request = findArg(normalizedArguments, "request");
        if ( !request || !request->isObject() )
        { isError = true; return policyErrorPayload("invalidArguments", "sed_package_plan requires a 'request' object"); }
        return runAgent("package-plan", { workspaceRelativeArg(path), "-" }, isError, request);
    }
    if (name == "sed_package_apply")
    {
        if (!needPath()) { isError = true; return missingArg(name.c_str(), "path"); }
        if (!requiredPathArg(arguments, "output", output))
        { isError = true; return missingArg(name.c_str(), "output"); }
        std::string expectedManifest;
        if (!requiredPathArg(arguments, "expectedOutputSha256", expected)
            || !requiredPathArg(arguments, "expectedManifestSha256", expectedManifest))
        { isError = true; return missingArg(name.c_str(), "expectedOutputSha256/expectedManifestSha256"); }
        if (!readOk()) { isError = true; return policyError; }
        if (!writeOk(output)) { isError = true; return policyError; }
        const Json* request = findArg(normalizedArguments, "request");
        if ( !request || !request->isObject() )
        { isError = true; return policyErrorPayload("invalidArguments", "sed_package_apply requires a 'request' object"); }
        return runWrite(name, arguments, "package-apply",
            { workspaceRelativeArg(path), "-",
              workspaceRelativeArg(output), expected, expectedManifest }, isError, request);
    }
    if (name == "sed_convert")
    {
        if (!needPath()) { isError = true; return missingArg(name.c_str(), "path"); }
        if (!requiredPathArg(arguments, "output", output))
        { isError = true; return missingArg(name.c_str(), "output"); }
        if (!readOk()) { isError = true; return policyError; }
        if (!writeOk(output)) { isError = true; return policyError; }
        std::vector<std::string> args{ workspaceRelativeArg(path), workspaceRelativeArg(output) };
        if (requiredPathArg(arguments, "expectedOutputSha256", expected)) args.push_back(expected);
        if (const auto* strip = findArg(arguments, "stripDoNotExport"))
        {
            if (strip->type != Json::Type::Bool)
            { isError = true; return policyErrorPayload("invalidArguments", "sed_convert stripDoNotExport must be boolean"); }
            if (strip->boolean) args.push_back("--strip-do-not-export");
        }
        return runWrite(name, arguments, "convert", args, isError);
    }
    if (name == "sed_archive")
    {
        if (!needPath()) { isError = true; return missingArg(name.c_str(), "path"); }
        if (!readOk()) { isError = true; return policyError; }
        std::string entry;
        if (requiredPathArg(arguments, "entry", entry))
        {
            if (!requiredPathArg(arguments, "output", output))
            { isError = true; return missingArg(name.c_str(), "output"); }
            if (!writeOk(output)) { isError = true; return policyError; }
            return runWrite(name, arguments, "extract",
                { workspaceRelativeArg(path), entry, workspaceRelativeArg(output) }, isError);
        }
        return runAgent("archive", { workspaceRelativeArg(path) }, isError);
    }
    if (name == "sed_snapshot")
    {
        // Delegate to the agent's bounded software renderer. Its snapshot
        // contract is deliberately world-surfaces-only, without Things,
        // models, sprites, or dynamic lights.
        if (!needPath()) { isError = true; return missingArg(name.c_str(), "path"); }
        if (!requiredPathArg(arguments, "output", output))
        { isError = true; return missingArg(name.c_str(), "output"); }
        if (!readOk()) { isError = true; return policyError; }
        if (!writeOk(output)) { isError = true; return policyError; }
        const Json* request = findArg(normalizedArguments, "request");
        if ( request && !request->isObject() )
        { isError = true; return policyErrorPayload("invalidArguments", "sed_snapshot request must be an object"); }
        const Json empty = Json::makeObject();
        return runWrite(name, arguments, "snapshot", { workspaceRelativeArg(path), "-",
                                      workspaceRelativeArg(output) }, isError, request ? request : &empty);
    }
    if (name == "sed_model_hierarchy")
    {
        if (!needPath()) { isError = true; return missingArg(name.c_str(), "path"); }
        if (!readOk()) { isError = true; return policyError; }
        return runAgent("model-hierarchy", { workspaceRelativeArg(path) }, isError);
    }
    if (name == "sed_key_from_model")
    {
        if (!needPath()) { isError = true; return missingArg(name.c_str(), "path"); }
        std::string keyOutput;
        if (!requiredPathArg(arguments, "output", keyOutput)) { isError = true; return missingArg(name.c_str(), "output"); }
        if (!readOk() || !writeOk(keyOutput)) { isError = true; return policyError; }
        std::vector<std::string> args{ workspaceRelativeArg(path), workspaceRelativeArg(keyOutput) };
        const Json* frames = findArg(arguments, "frames");
        const Json* fps = findArg(arguments, "fps");
        for (const Json* v : { frames, fps })
        {
            if (v && (v->type != Json::Type::Number || !std::isfinite(v->number)))
            { isError = true; return policyErrorPayload("invalidArguments", "sed_key_from_model frames and fps must be numbers"); }
        }
        if (frames || fps) args.push_back(frames ? sed_agent::toJsonString(*frames) : "30");
        if (fps) args.push_back(sed_agent::toJsonString(*fps));
        return runWrite(name, arguments, "key-from-model", args, isError);
    }
    if (name == "sed_model_hierarchy_edit")
    {
        if (!needPath()) { isError = true; return missingArg(name.c_str(), "path"); }
        std::string modelOutput;
        if (!requiredPathArg(arguments, "output", modelOutput)) { isError = true; return missingArg(name.c_str(), "output"); }
        if (!readOk() || !writeOk(modelOutput)) { isError = true; return policyError; }
        const Json* request = findArg(arguments, "request");
        if ( !request || !request->isObject() )
        { isError = true; return policyErrorPayload("invalidArguments", name + " requires a 'request' object"); }
        return runWrite(name, arguments, "model-hierarchy-edit",
            { workspaceRelativeArg(path), "-", workspaceRelativeArg(modelOutput) }, isError, request);
    }
    if (name == "sed_mots_bake_delta")
    {
        std::string dayPath, nightPath;
        if (!requiredPathArg(arguments, "dayPath", dayPath)) { isError = true; return missingArg(name.c_str(), "dayPath"); }
        if (!requiredPathArg(arguments, "nightPath", nightPath)) { isError = true; return missingArg(name.c_str(), "nightPath"); }
        if (!checkReadable(dayPath, policyError) || !checkReadable(nightPath, policyError)) { isError = true; return policyError; }
        std::vector<std::string> args{ workspaceRelativeArg(dayPath), workspaceRelativeArg(nightPath) };
        const Json* changeOffset = findArg(arguments, "changeOffset");
        const Json* storageOffset = findArg(arguments, "storageOffset");
        auto checkOff = [&](const Json* v, const char* label) -> bool {
            if (!v) return true;
            if (v->type != Json::Type::Number || !std::isfinite(v->number) || v->number < 0 || std::floor(v->number) != v->number)
            { isError = true; policyError = policyErrorPayload("invalidArguments", std::string("sed_mots_bake_delta ") + label + " must be a nonnegative integer"); return false; }
            return true;
        };
        if (!checkOff(changeOffset, "changeOffset") || !checkOff(storageOffset, "storageOffset")) return policyError;
        if (changeOffset || storageOffset)
            args.push_back(changeOffset ? std::to_string(static_cast<long long>(changeOffset->number)) : "0");
        if (storageOffset)
            args.push_back(std::to_string(static_cast<long long>(storageOffset->number)));
        return runAgent("mots-bake-delta", args, isError);
    }
    if (name == "sed_craft_audit" || name == "sed_player_view_audit" || name == "sed_ride_audit"
        || name == "sed_coop_audit" || name == "sed_mp_flow_audit" || name == "sed_openjkdf2_verify_plan")
    {
        std::string command = "craft-audit";
        if (name == "sed_player_view_audit") command = "player-view-audit";
        else if (name == "sed_ride_audit") command = "ride-audit";
        else if (name == "sed_coop_audit") command = "coop-audit";
        else if (name == "sed_mp_flow_audit") command = "mp-flow-audit";
        else if (name == "sed_openjkdf2_verify_plan") command = "openjkdf2-verify-plan";
        if (!needPath()) { isError = true; return missingArg(name.c_str(), "path"); }
        if (!readOk()) { isError = true; return policyError; }
        const Json* request = findArg(normalizedArguments, "request");
        if (request)
        {
            if (!request->isObject())
            { isError = true; return policyErrorPayload("invalidArguments", name + " 'request' must be an object"); }
            return runAgent(command, { workspaceRelativeArg(path), "-" }, isError, request);
        }
        return runAgent(command, { workspaceRelativeArg(path) }, isError);
    }
    if (name == "sed_fog_check")
    {
        if (!needPath()) { isError = true; return missingArg(name.c_str(), "path"); }
        if (!readOk()) { isError = true; return policyError; }
        std::string fog;
        if (!requiredPathArg(arguments, "fog", fog)) { isError = true; return missingArg(name.c_str(), "fog"); }
        if (!checkReadable(fog, policyError)) { isError = true; return policyError; }
        const Json* request = findArg(normalizedArguments, "request");
        if (!request)
            return runAgent("fog-check", { workspaceRelativeArg(path), workspaceRelativeArg(fog) }, isError);
        if (!request->isObject())
        { isError = true; return policyErrorPayload("invalidArguments", "sed_fog_check 'request' must be an object"); }
        return runAgent("fog-check", { workspaceRelativeArg(path), workspaceRelativeArg(fog), "-" }, isError, request);
    }
    if (name == "sed_fog_profile")
    {
        if (!needPath()) { isError = true; return missingArg(name.c_str(), "path"); }
        if (!readOk()) { isError = true; return policyError; }
        const Json* request = findArg(normalizedArguments, "request");
        if (!request) { isError = true; return missingArg(name.c_str(), "request"); }
        if (!request->isObject())
        { isError = true; return policyErrorPayload("invalidArguments", "sed_fog_profile 'request' must be an object"); }
        std::vector<std::string> args{ workspaceRelativeArg(path), "-" };
        const Json* outArg = findArg(arguments, "output");
        const Json* expectedArg = findArg(arguments, "expectedOutputSha256");
        if (!outArg && !expectedArg)
            return runAgent("fog-profile", args, isError, request);
        std::string out, expected;
        if (!requiredPathArg(arguments, "output", out) || !requiredPathArg(arguments, "expectedOutputSha256", expected))
        { isError = true; return missingArg(name.c_str(), "output/expectedOutputSha256"); }
        if (!writeOk(out)) { isError = true; return policyError; }
        args.push_back(expected);
        args.push_back(workspaceRelativeArg(out));
        return runWrite(name, arguments, "fog-profile", args, isError, request);
    }
    if (name == "sed_uv_align_edge")
    {
        if (!needPath()) { isError = true; return missingArg(name.c_str(), "path"); }
        if (!readOk()) { isError = true; return policyError; }
        const Json* request = findArg(normalizedArguments, "request");
        if (!request || !request->isObject())
        { isError = true; return policyErrorPayload("invalidArguments", "sed_uv_align_edge requires a 'request' object"); }
        std::string outPath;
        if (!requiredPathArg(arguments, "output", outPath)) { isError = true; return missingArg(name.c_str(), "output"); }
        if (!writeOk(outPath)) { isError = true; return policyError; }
        return runWrite(name, arguments, "uv-align-edge", { workspaceRelativeArg(path), "-", workspaceRelativeArg(outPath) }, isError, request);
    }
    if (name == "sed_carve_polygon")
    {
        if (!needPath()) { isError = true; return missingArg(name.c_str(), "path"); }
        if (!readOk()) { isError = true; return policyError; }
        const Json* request = findArg(normalizedArguments, "request");
        if (!request || !request->isObject())
        { isError = true; return policyErrorPayload("invalidArguments", "sed_carve_polygon requires a 'request' object"); }
        std::string outPath;
        if (!requiredPathArg(arguments, "output", outPath)) { isError = true; return missingArg(name.c_str(), "output"); }
        if (!writeOk(outPath)) { isError = true; return policyError; }
        return runWrite(name, arguments, "carve-polygon", { workspaceRelativeArg(path), "-", workspaceRelativeArg(outPath) }, isError, request);
    }
    if (name == "sed_hollow_block")
    {
        if (!needPath()) { isError = true; return missingArg(name.c_str(), "path"); }
        if (!readOk()) { isError = true; return policyError; }
        const Json* request = findArg(normalizedArguments, "request");
        if (!request || !request->isObject())
        { isError = true; return policyErrorPayload("invalidArguments", "sed_hollow_block requires a 'request' object"); }
        std::string outPath;
        if (!requiredPathArg(arguments, "output", outPath)) { isError = true; return missingArg(name.c_str(), "output"); }
        if (!writeOk(outPath)) { isError = true; return policyError; }
        return runWrite(name, arguments, "hollow-block", { workspaceRelativeArg(path), "-", workspaceRelativeArg(outPath) }, isError, request);
    }
    if (name == "sed_split_oversized_faces")
    {
        if (!needPath()) { isError = true; return missingArg(name.c_str(), "path"); }
        if (!readOk()) { isError = true; return policyError; }
        std::string outPath;
        if (!requiredPathArg(arguments, "output", outPath)) { isError = true; return missingArg(name.c_str(), "output"); }
        if (!writeOk(outPath)) { isError = true; return policyError; }
        const Json* request = findArg(normalizedArguments, "request");
        if (request)
        {
            if (!request->isObject())
            { isError = true; return policyErrorPayload("invalidArguments", "sed_split_oversized_faces 'request' must be an object"); }
            return runWrite(name, arguments, "split-oversized-faces", { workspaceRelativeArg(path), "-", workspaceRelativeArg(outPath) }, isError, request);
        }
        return runWrite(name, arguments, "split-oversized-faces", { workspaceRelativeArg(path), workspaceRelativeArg(outPath) }, isError);
    }
    if (name == "sed_mots_jk_light" || name == "sed_model_arch_bake")
    {
        const bool arch = name == "sed_model_arch_bake";
        if (!needPath()) { isError = true; return missingArg(name.c_str(), "path"); }
        if (!readOk()) { isError = true; return policyError; }
        std::string profile, model;
        if (!requiredPathArg(arguments, "profile", profile)) { isError = true; return missingArg(name.c_str(), "profile"); }
        std::vector<std::string> args{ workspaceRelativeArg(path) };
        if (arch)
        {
            const Json* row = findArg(arguments, "thingRow");
            if (!row || row->type != Json::Type::Number || !std::isfinite(row->number) || row->number < 0
                || std::floor(row->number) != row->number)
            { isError = true; return policyErrorPayload("invalidArguments", "sed_model_arch_bake thingRow must be a nonnegative integer"); }
            if (!requiredPathArg(arguments, "model", model)) { isError = true; return missingArg(name.c_str(), "model"); }
            if (!checkReadable(model, policyError)) { isError = true; return policyError; }
            args.push_back(std::to_string(static_cast<long long>(row->number)));
            args.push_back(workspaceRelativeArg(model));
        }
        args.push_back(profile);
        const Json* outArg = findArg(arguments, "output");
        const Json* expectedArg = findArg(arguments, "expectedOutputSha256");
        if (!outArg && !expectedArg)
            return runAgent(arch ? "model-arch-bake" : "mots-jk-light", args, isError);
        std::string out, expected;
        if (!requiredPathArg(arguments, "output", out) || !requiredPathArg(arguments, "expectedOutputSha256", expected))
        { isError = true; return missingArg(name.c_str(), "output/expectedOutputSha256"); }
        if (!writeOk(out)) { isError = true; return policyError; }
        args.push_back(expected);
        args.push_back(workspaceRelativeArg(out));
        return runWrite(name, arguments, arch ? "model-arch-bake" : "mots-jk-light", args, isError);
    }
    if (name == "sed_light_loss_cuts")
    {
        if (!needPath()) { isError = true; return missingArg(name.c_str(), "path"); }
        if (!readOk()) { isError = true; return policyError; }
        const Json* request = findArg(normalizedArguments, "request");
        if (request && !request->isObject())
        { isError = true; return policyErrorPayload("invalidArguments", "sed_light_loss_cuts 'request' must be an object"); }
        const Json* outArg = findArg(arguments, "output");
        if (outArg)
        {
            if (outArg->type != Json::Type::String || outArg->str.empty())
            { isError = true; return policyErrorPayload("invalidArguments", "sed_light_loss_cuts 'output' must be a non-empty path string"); }
            if (!writeOk(outArg->str)) { isError = true; return policyError; }
            Json effectiveReq = request ? *request : Json::makeObject();
            return runWrite(name, arguments, "light-loss-cuts",
                { workspaceRelativeArg(path), "-", workspaceRelativeArg(outArg->str) }, isError, &effectiveReq);
        }
        if (request)
            return runAgent("light-loss-cuts", { workspaceRelativeArg(path), "-" }, isError, request);
        return runAgent("light-loss-cuts", { workspaceRelativeArg(path) }, isError);
    }
    if (name == "sed_cog_wiring_graph")
    {
        if (!needPath()) { isError = true; return missingArg(name.c_str(), "path"); }
        if (!readOk()) { isError = true; return policyError; }
        const Json* request = findArg(normalizedArguments, "request");
        if (request)
        {
            if (!request->isObject())
            { isError = true; return policyErrorPayload("invalidArguments", "sed_cog_wiring_graph 'request' must be an object"); }
            return runAgent("cog-wiring-graph", { workspaceRelativeArg(path), "-" }, isError, request);
        }
        return runAgent("cog-wiring-graph", { workspaceRelativeArg(path) }, isError);
    }
    if (name == "sed_template_provenance")
    {
        if (!needPath()) { isError = true; return missingArg(name.c_str(), "path"); }
        if (!readOk()) { isError = true; return policyError; }
        const Json* request = findArg(normalizedArguments, "request");
        if (!request || !request->isObject())
        { isError = true; return policyErrorPayload("invalidArguments", "sed_template_provenance requires a 'request' object"); }
        return runAgent("template-provenance", { workspaceRelativeArg(path), "-" }, isError, request);
    }
    if (name == "sed_mat_convert_16bit")
    {
        const Json* request = findArg(normalizedArguments, "request");
        if (!request || !request->isObject())
        { isError = true; return policyErrorPayload("invalidArguments", "sed_mat_convert_16bit requires a 'request' object"); }
        const Json* outArg = findArg(arguments, "output");
        if (outArg)
        {
            if (outArg->type != Json::Type::String || outArg->str.empty())
            { isError = true; return policyErrorPayload("invalidArguments", "sed_mat_convert_16bit 'output' must be a non-empty path string"); }
            if (!writeOk(outArg->str)) { isError = true; return policyError; }
            return runWrite(name, arguments, "mat-convert-16bit", { "-", workspaceRelativeArg(outArg->str) }, isError, request);
        }
        return runAgent("mat-convert-16bit", { "-" }, isError, request);
    }
    if (name == "sed_fog_author" || name == "sed_jkgm_pbr")
    {
        const Json* request = findArg(normalizedArguments, "request");
        if (!request || !request->isObject())
        { isError = true; return policyErrorPayload("invalidArguments", name + " requires a 'request' object"); }
        const std::string command = (name == "sed_fog_author") ? "fog-author" : "jkgm-pbr";
        const Json* outArg = findArg(arguments, "output");
        if (outArg)
        {
            if (outArg->type != Json::Type::String || outArg->str.empty())
            { isError = true; return policyErrorPayload("invalidArguments", name + " 'output' must be a non-empty path string"); }
            if (!writeOk(outArg->str)) { isError = true; return policyError; }
            return runWrite(name, arguments, command, { "-", workspaceRelativeArg(outArg->str) }, isError, request);
        }
        return runAgent(command, { "-" }, isError, request);
    }
    if (name == "sed_export_floorplan")
    {
        if (!needPath()) { isError = true; return missingArg(name.c_str(), "path"); }
        if (!readOk()) { isError = true; return policyError; }
        std::string outPath;
        if (!requiredPathArg(arguments, "output", outPath)) { isError = true; return missingArg(name.c_str(), "output"); }
        if (!writeOk(outPath)) { isError = true; return policyError; }
        const Json* request = findArg(normalizedArguments, "request");
        if (request)
        {
            if (!request->isObject())
            { isError = true; return policyErrorPayload("invalidArguments", "sed_export_floorplan 'request' must be an object"); }
            return runWrite(name, arguments, "export-floorplan", { workspaceRelativeArg(path), "-", workspaceRelativeArg(outPath) }, isError, request);
        }
        return runWrite(name, arguments, "export-floorplan", { workspaceRelativeArg(path), workspaceRelativeArg(outPath) }, isError);
    }
    if (name == "sed_thing_resize")
    {
        if (!needPath()) { isError = true; return missingArg(name.c_str(), "path"); }
        if (!readOk()) { isError = true; return policyError; }
        const Json* request = findArg(normalizedArguments, "request");
        if (!request || !request->isObject())
        { isError = true; return policyErrorPayload("invalidArguments", "sed_thing_resize requires a 'request' object"); }
        if (const Json* outArg = findArg(arguments, "output"))
        {
            if (outArg->type != Json::Type::String || outArg->str.empty())
            { isError = true; return policyErrorPayload("invalidArguments", "sed_thing_resize 'output' must be a non-empty path string"); }
            if (!writeOk(outArg->str)) { isError = true; return policyError; }
            return runWrite(name, arguments, "thing-resize", { workspaceRelativeArg(path), "-", workspaceRelativeArg(outArg->str) }, isError, request);
        }
        return runAgent("thing-resize", { workspaceRelativeArg(path), "-" }, isError, request);
    }
    if (name == "sed_surface_stamp_decal")
    {
        if (!needPath()) { isError = true; return missingArg(name.c_str(), "path"); }
        if (!readOk()) { isError = true; return policyError; }
        const Json* request = findArg(normalizedArguments, "request");
        if (!request || !request->isObject())
        { isError = true; return policyErrorPayload("invalidArguments", "sed_surface_stamp_decal requires a 'request' object"); }
        std::string outPath;
        if (!requiredPathArg(arguments, "output", outPath)) { isError = true; return missingArg(name.c_str(), "output"); }
        if (!writeOk(outPath)) { isError = true; return policyError; }
        return runWrite(name, arguments, "surface-stamp-decal", { workspaceRelativeArg(path), "-", workspaceRelativeArg(outPath) }, isError, request);
    }
    if (name == "sed_bake_lightmap_mat")
    {
        if (!needPath()) { isError = true; return missingArg(name.c_str(), "path"); }
        if (!readOk()) { isError = true; return policyError; }
        const Json* request = findArg(normalizedArguments, "request");
        if (!request || !request->isObject())
        { isError = true; return policyErrorPayload("invalidArguments", "sed_bake_lightmap_mat requires a 'request' object"); }
        std::vector<std::string> args{ workspaceRelativeArg(path), "-" };
        bool restore = false;
        if (const Json* restoreArg = findArg(arguments, "restore"))
        {
            if (restoreArg->type != Json::Type::Bool)
            { isError = true; return policyErrorPayload("invalidArguments", "sed_bake_lightmap_mat 'restore' must be a boolean"); }
            restore = restoreArg->boolean;
        }
        if (const Json* outArg = findArg(arguments, "output"))
        {
            if (outArg->type != Json::Type::String || outArg->str.empty())
            { isError = true; return policyErrorPayload("invalidArguments", "sed_bake_lightmap_mat 'output' must be a non-empty path string"); }
            if (!writeOk(outArg->str)) { isError = true; return policyError; }
            args.push_back(workspaceRelativeArg(outArg->str));
            if (restore) args.push_back("--restore");
            return runWrite(name, arguments, "bake-lightmap-mat", args, isError, request);
        }
        if (restore) args.push_back("--restore");
        return runAgent("bake-lightmap-mat", args, isError, request);
    }
    if (name == "sed_arch_bake")
    {
        if (!needPath()) { isError = true; return missingArg(name.c_str(), "path"); }
        if (!readOk()) { isError = true; return policyError; }
        const Json* request = findArg(normalizedArguments, "request");
        if (!request || !request->isObject())
        { isError = true; return policyErrorPayload("invalidArguments", "sed_arch_bake requires a 'request' object"); }
        if (const Json* outArg = findArg(arguments, "output"))
        {
            if (outArg->type != Json::Type::String || outArg->str.empty())
            { isError = true; return policyErrorPayload("invalidArguments", "sed_arch_bake 'output' must be a non-empty path string"); }
            if (!writeOk(outArg->str)) { isError = true; return policyError; }
            return runWrite(name, arguments, "arch-bake", { workspaceRelativeArg(path), "-", workspaceRelativeArg(outArg->str) }, isError, request);
        }
        return runAgent("arch-bake", { workspaceRelativeArg(path), "-" }, isError, request);
    }
    if (name == "sed_terrain_bake_atlas")
    {
        const Json* request = findArg(normalizedArguments, "request");
        if (!request || !request->isObject())
        { isError = true; return policyErrorPayload("invalidArguments", "sed_terrain_bake_atlas requires a 'request' object"); }
        std::string outPath;
        if (!requiredPathArg(arguments, "output", outPath)) { isError = true; return missingArg(name.c_str(), "output"); }
        if (!writeOk(outPath)) { isError = true; return policyError; }
        return runWrite(name, arguments, "terrain-bake-atlas", { "-", workspaceRelativeArg(outPath) }, isError, request);
    }
    if (name == "sed_destructible_wall" || name == "sed_slash_grate" || name == "sed_conveyor"
        || name == "sed_wind_tunnel" || name == "sed_hazard_sector" || name == "sed_teleporter"
        || name == "sed_preset_capture" || name == "sed_preset_mount"
        || name == "sed_spline_corridor" || name == "sed_bevel" || name == "sed_cleave_beam"
        || name == "sed_cut_sector_stairs" || name == "sed_water_fill"
        || name == "sed_surface_shell_op" || name == "sed_uv_stitch_chain"
        || name == "sed_uv_transfer_congruent" || name == "sed_model_uv_project"
        || name == "sed_scatter_things" || name == "sed_thing_align_surface"
        || name == "sed_array_sectors" || name == "sed_parity_sector_op"
        || name == "sed_prepare_dynamic_rgb" || name == "sed_mission_script_assistant")
    {
        if (!needPath()) { isError = true; return missingArg(name.c_str(), "path"); }
        if (!readOk()) { isError = true; return policyError; }
        const Json* request = findArg(normalizedArguments, "request");
        if (!request || !request->isObject())
        { isError = true; return policyErrorPayload("invalidArguments", name + " requires a 'request' object"); }
        std::string outPath;
        if (!requiredPathArg(arguments, "output", outPath)) { isError = true; return missingArg(name.c_str(), "output"); }
        if (!writeOk(outPath)) { isError = true; return policyError; }
        std::string cliCmd = name.substr(4);
        for (char& ch : cliCmd) if (ch == '_') ch = '-';
        return runWrite(name, arguments, cliCmd, { workspaceRelativeArg(path), "-", workspaceRelativeArg(outPath) }, isError, request);
    }
    if (name == "sed_merge_static_things" || name == "sed_model_articulation_op")
    {
        if (!needPath()) { isError = true; return missingArg(name.c_str(), "path"); }
        if (!readOk()) { isError = true; return policyError; }
        const Json* request = findArg(normalizedArguments, "request");
        if (!request || !request->isObject())
        { isError = true; return policyErrorPayload("invalidArguments", name + " requires a 'request' object"); }
        std::string cliCmd = name.substr(4);
        for (char& ch : cliCmd) if (ch == '_') ch = '-';
        if (const Json* outArg = findArg(arguments, "output"))
        {
            if (outArg->type != Json::Type::String || outArg->str.empty())
            { isError = true; return policyErrorPayload("invalidArguments", name + " 'output' must be a non-empty path string"); }
            if (!writeOk(outArg->str)) { isError = true; return policyError; }
            return runWrite(name, arguments, cliCmd, { workspaceRelativeArg(path), "-", workspaceRelativeArg(outArg->str) }, isError, request);
        }
        return runAgent(cliCmd, { workspaceRelativeArg(path), "-" }, isError, request);
    }
    if (name == "sed_audit_runtime_headroom" || name == "sed_retail_portal_hygiene")
    {
        if (!needPath()) { isError = true; return missingArg(name.c_str(), "path"); }
        if (!readOk()) { isError = true; return policyError; }
        const Json* request = findArg(normalizedArguments, "request");
        if (request && !request->isObject())
        { isError = true; return policyErrorPayload("invalidArguments", name + " 'request' must be an object"); }
        std::string cliCmd = name.substr(4);
        for (char& ch : cliCmd) if (ch == '_') ch = '-';
        if (const Json* outArg = findArg(arguments, "output"))
        {
            if (outArg->type != Json::Type::String || outArg->str.empty())
            { isError = true; return policyErrorPayload("invalidArguments", name + " 'output' must be a non-empty path string"); }
            if (!writeOk(outArg->str)) { isError = true; return policyError; }
            Json emptyReq = Json::makeObject();
            return runWrite(name, arguments, cliCmd, { workspaceRelativeArg(path), "-", workspaceRelativeArg(outArg->str) }, isError, request ? request : &emptyReq);
        }
        if (request) return runAgent(cliCmd, { workspaceRelativeArg(path), "-" }, isError, request);
        return runAgent(cliCmd, { workspaceRelativeArg(path) }, isError);
    }
    if (name == "sed_compile_lighting_states")
    {
        const Json* request = findArg(normalizedArguments, "request");
        if (!request || !request->isObject())
        { isError = true; return policyErrorPayload("invalidArguments", "sed_compile_lighting_states requires a 'request' object"); }
        if (const Json* outArg = findArg(arguments, "output"))
        {
            if (outArg->type != Json::Type::String || outArg->str.empty())
            { isError = true; return policyErrorPayload("invalidArguments", "sed_compile_lighting_states 'output' must be a non-empty path string"); }
            if (!writeOk(outArg->str)) { isError = true; return policyError; }
            return runWrite(name, arguments, "compile-lighting-states", { "-", workspaceRelativeArg(outArg->str) }, isError, request);
        }
        return runAgent("compile-lighting-states", { "-" }, isError, request);
    }
    if (name == "sed_sky_panorama_op" || name == "sed_par_audio_op")
    {
        const Json* request = findArg(normalizedArguments, "request");
        if (!request || !request->isObject())
        { isError = true; return policyErrorPayload("invalidArguments", name + " requires a 'request' object"); }
        std::string cliCmd = name.substr(4);
        for (char& ch : cliCmd) if (ch == '_') ch = '-';
        std::vector<std::string> cliArgs;
        if (const Json* inArg = findArg(arguments, "path"))
        {
            if (inArg->type != Json::Type::String || inArg->str.empty())
            { isError = true; return policyErrorPayload("invalidArguments", name + " 'path' must be a non-empty path string"); }
            if (!checkReadable(inArg->str, policyError)) { isError = true; return policyError; }
            cliArgs.push_back(workspaceRelativeArg(inArg->str));
        }
        cliArgs.push_back("-");
        if (const Json* outArg = findArg(arguments, "output"))
        {
            if (outArg->type != Json::Type::String || outArg->str.empty())
            { isError = true; return policyErrorPayload("invalidArguments", name + " 'output' must be a non-empty path string"); }
            if (!writeOk(outArg->str)) { isError = true; return policyError; }
            cliArgs.push_back(workspaceRelativeArg(outArg->str));
            return runWrite(name, arguments, cliCmd, cliArgs, isError, request);
        }
        return runAgent(cliCmd, cliArgs, isError, request);
    }
    if (name == "sed_gameplay_sight_jump")
    {
        if (!needPath()) { isError = true; return missingArg(name.c_str(), "path"); }
        if (!readOk()) { isError = true; return policyError; }
        const Json* request = findArg(normalizedArguments, "request");
        if (!request || !request->isObject())
        { isError = true; return policyErrorPayload("invalidArguments", "sed_gameplay_sight_jump requires a 'request' object"); }
        return runAgent("gameplay-sight-jump", { workspaceRelativeArg(path), "-" }, isError, request);
    }
    if (name == "sed_level_structural_diff")
    {
        std::string beforePath, afterPath;
        if (!requiredPathArg(arguments, "before", beforePath)) { isError = true; return missingArg(name.c_str(), "before"); }
        if (!requiredPathArg(arguments, "after", afterPath)) { isError = true; return missingArg(name.c_str(), "after"); }
        if (!checkReadable(beforePath, policyError) || !checkReadable(afterPath, policyError)) { isError = true; return policyError; }
        const Json* request = findArg(normalizedArguments, "request");
        if (request)
        {
            if (!request->isObject()) { isError = true; return policyErrorPayload("invalidArguments", "sed_level_structural_diff 'request' must be an object"); }
            return runAgent("level-structural-diff", { workspaceRelativeArg(beforePath), workspaceRelativeArg(afterPath), "-" }, isError, request);
        }
        return runAgent("level-structural-diff", { workspaceRelativeArg(beforePath), workspaceRelativeArg(afterPath) }, isError);
    }
    if (name == "sed_export_level_glb")
    {
        if (!needPath()) { isError = true; return missingArg(name.c_str(), "path"); }
        if (!readOk()) { isError = true; return policyError; }
        std::string outPath;
        if (!requiredPathArg(arguments, "output", outPath)) { isError = true; return missingArg(name.c_str(), "output"); }
        if (!writeOk(outPath)) { isError = true; return policyError; }
        if (const Json* request = findArg(normalizedArguments, "request"))
        {
            if (!request->isObject()) { isError = true; return policyErrorPayload("invalidArguments", "sed_export_level_glb 'request' must be an object"); }
            return runWrite(name, arguments, "export-level-glb", { workspaceRelativeArg(path), "-", workspaceRelativeArg(outPath) }, isError, request);
        }
        return runWrite(name, arguments, "export-level-glb", { workspaceRelativeArg(path), workspaceRelativeArg(outPath) }, isError);
    }
    if (name == "sed_engine_budget_audit")
    {
        if (!needPath()) { isError = true; return missingArg(name.c_str(), "path"); }
        if (!readOk()) { isError = true; return policyError; }
        const Json* request = findArg(normalizedArguments, "request");
        if (request && !request->isObject())
        { isError = true; return policyErrorPayload("invalidArguments", "sed_engine_budget_audit 'request' must be an object"); }
        if (const Json* outArg = findArg(arguments, "output"))
        {
            if (outArg->type != Json::Type::String || outArg->str.empty())
            { isError = true; return policyErrorPayload("invalidArguments", "sed_engine_budget_audit 'output' must be a non-empty path string"); }
            if (!writeOk(outArg->str)) { isError = true; return policyError; }
            Json emptyReq = Json::makeObject();
            return runWrite(name, arguments, "engine-budget-audit",
                { workspaceRelativeArg(path), "-", workspaceRelativeArg(outArg->str) },
                isError, request ? request : &emptyReq);
        }
        if (request) return runAgent("engine-budget-audit", { workspaceRelativeArg(path), "-" }, isError, request);
        return runAgent("engine-budget-audit", { workspaceRelativeArg(path) }, isError);
    }
    if (name == "sed_jkweb_bundle")
    {
        const Json* request = findArg(normalizedArguments, "request");
        if (!request || !request->isObject())
        { isError = true; return policyErrorPayload("invalidArguments", "sed_jkweb_bundle requires a 'request' object"); }
        std::vector<std::string> cliArgs;
        if (const Json* inArg = findArg(arguments, "path"))
        {
            if (inArg->type != Json::Type::String || inArg->str.empty())
            { isError = true; return policyErrorPayload("invalidArguments", "sed_jkweb_bundle 'path' must be a non-empty path string"); }
            if (!checkReadable(inArg->str, policyError)) { isError = true; return policyError; }
            cliArgs.push_back(workspaceRelativeArg(inArg->str));
        }
        cliArgs.push_back("-");
        if (const Json* outArg = findArg(arguments, "output"))
        {
            if (outArg->type != Json::Type::String || outArg->str.empty())
            { isError = true; return policyErrorPayload("invalidArguments", "sed_jkweb_bundle 'output' must be a non-empty path string"); }
            if (!writeOk(outArg->str)) { isError = true; return policyError; }
            cliArgs.push_back(workspaceRelativeArg(outArg->str));
            return runWrite(name, arguments, "jkweb-bundle", cliArgs, isError, request);
        }
        return runAgent("jkweb-bundle", cliArgs, isError, request);
    }
    if (name == "sed_simplify_wall_patches")
    {
        if (!needPath()) { isError = true; return missingArg(name.c_str(), "path"); }
        if (!readOk()) { isError = true; return policyError; }
        std::string outPath;
        if (!requiredPathArg(arguments, "output", outPath)) { isError = true; return missingArg(name.c_str(), "output"); }
        if (!writeOk(outPath)) { isError = true; return policyError; }
        if (const Json* request = findArg(normalizedArguments, "request"))
        {
            if (!request->isObject())
            { isError = true; return policyErrorPayload("invalidArguments", "sed_simplify_wall_patches 'request' must be an object"); }
            return runWrite(name, arguments, "simplify-wall-patches", { workspaceRelativeArg(path), "-", workspaceRelativeArg(outPath) }, isError, request);
        }
        return runWrite(name, arguments, "simplify-wall-patches", { workspaceRelativeArg(path), workspaceRelativeArg(outPath) }, isError);
    }
    if (name == "sed_model_topology_op")
    {
        const Json* request = findArg(normalizedArguments, "request");
        if (!request || !request->isObject())
        { isError = true; return policyErrorPayload("invalidArguments", "sed_model_topology_op requires a 'request' object"); }
        std::string outPath;
        if (!requiredPathArg(arguments, "output", outPath)) { isError = true; return missingArg(name.c_str(), "output"); }
        if (!writeOk(outPath)) { isError = true; return policyError; }
        if (const Json* inArg = findArg(arguments, "path"))
        {
            if (inArg->type != Json::Type::String || inArg->str.empty())
            { isError = true; return policyErrorPayload("invalidArguments", "sed_model_topology_op 'path' must be a non-empty path string"); }
            if (!checkReadable(inArg->str, policyError)) { isError = true; return policyError; }
            return runWrite(name, arguments, "model-topology-op", { workspaceRelativeArg(inArg->str), "-", workspaceRelativeArg(outPath) }, isError, request);
        }
        return runWrite(name, arguments, "model-topology-op", { "-", workspaceRelativeArg(outPath) }, isError, request);
    }
    if (name == "sed_item_placement_check")
    {
        if (!needPath()) { isError = true; return missingArg(name.c_str(), "path"); }
        if (!readOk()) { isError = true; return policyError; }
        const Json* request = findArg(normalizedArguments, "request");
        if (!request || !request->isObject())
        { isError = true; return policyErrorPayload("invalidArguments", "sed_item_placement_check requires a 'request' object"); }
        return runAgent("item-placement-check", { workspaceRelativeArg(path), "-" }, isError, request);
    }
    if (name == "sed_projectile_audit")
    {
        if (!needPath()) { isError = true; return missingArg(name.c_str(), "path"); }
        if (!readOk()) { isError = true; return policyError; }
        const Json* game = findArg(arguments, "game");
        if (!game || game->type != Json::Type::String || game->str.empty()) { isError = true; return missingArg(name.c_str(), "game"); }
        return runAgent("projectile-audit", { workspaceRelativeArg(path), game->str }, isError);
    }
    if (name == "sed_cog_templates")
    {
        std::vector<std::string> args;
        const Json* set = findArg(arguments, "set");
        const Json* library = findArg(arguments, "library");
        if (set && set->type != Json::Type::String)
        { isError = true; return policyErrorPayload("invalidArguments", "sed_cog_templates 'set' must be a string"); }
        if (library)
        {
            if (library->type != Json::Type::String || library->str.empty())
            { isError = true; return policyErrorPayload("invalidArguments", "sed_cog_templates 'library' must be a non-empty path string"); }
            if (!checkReadable(library->str, policyError)) { isError = true; return policyError; }
        }
        if (set && !set->str.empty()) args.push_back(set->str);
        else if (library) args.push_back("-");
        if (library) args.push_back(workspaceRelativeArg(library->str));
        return runAgent("cog-templates", args, isError);
    }
    if (name == "sed_cog_template_write")
    {
        const Json* set = findArg(arguments, "set");
        if (!set || set->type != Json::Type::String || set->str.empty()) { isError = true; return missingArg(name.c_str(), "set"); }
        std::string projectDir;
        if (!requiredPathArg(arguments, "projectDir", projectDir)) { isError = true; return missingArg(name.c_str(), "projectDir"); }
        if (!writeOk(projectDir)) { isError = true; return policyError; }
        std::vector<std::string> args{ set->str, workspaceRelativeArg(projectDir) };
        if (const Json* library = findArg(arguments, "library"))
        {
            if (library->type != Json::Type::String || library->str.empty())
            { isError = true; return policyErrorPayload("invalidArguments", "sed_cog_template_write 'library' must be a non-empty path string"); }
            if (!checkReadable(library->str, policyError)) { isError = true; return policyError; }
            args.push_back(workspaceRelativeArg(library->str));
        }
        return runWrite(name, arguments, "cog-template-write", args, isError);
    }
    if (name == "sed_assistant_script")
    {
        const Json* script = findArg(arguments, "script");
        if (!script || script->type != Json::Type::String) { isError = true; return missingArg(name.c_str(), "script"); }
        std::string scriptOutput;
        if (!requiredPathArg(arguments, "output", scriptOutput)) { isError = true; return missingArg(name.c_str(), "output"); }
        if (!writeOk(scriptOutput)) { isError = true; return policyError; }
        return runWrite(name, arguments, "assistant-script", { script->str, workspaceRelativeArg(scriptOutput) }, isError);
    }
    known = false;
    isError = true;
    return policyErrorPayload("unknownTool", "unknown tool '" + name + "'");
}

Json toolCatalog()
{
    auto schema = [](std::initializer_list<const char*> required,
                     std::initializer_list<const char*> properties) {
        Json s = Json::makeObject();
        s.set("type", Json::makeString("object"));
        Json props = Json::makeObject();
        for (const char* p : properties)
        {
            Json prop = Json::makeObject();
            prop.set("type", Json::makeString(
                std::string(p) == "request" ? "object"
                : std::string(p) == "paths" ? "array"
                : (std::string(p) == "height" || std::string(p) == "x" || std::string(p) == "y"
                    || std::string(p) == "z" || std::string(p) == "yawDeg") ? "number"
                : (std::string(p) == "cel" || std::string(p) == "changeOffset"
                    || std::string(p) == "storageOffset") ? "integer"
                : (std::string(p) == "strict" || std::string(p) == "listing"
                    || std::string(p) == "checkMaterials" || std::string(p) == "parsec"
                    || std::string(p) == "stripDoNotExport") ? "boolean" : "string"));
            props.set(p, std::move(prop));
        }
        s.set("properties", std::move(props));
        Json req = Json::makeArray();
        for (const char* r : required) req.array.push_back(Json::makeString(r));
        s.set("required", std::move(req));
        return s;
    };
    auto patchSchema = [&](std::initializer_list<const char*> required,
                           std::initializer_list<const char*> properties)
    {
        Json result = schema(required, properties);
        result.object.at("properties").set("request", sed_agent::patchRequestSchema());
        return result;
    };
    auto tool = [](const char* name, const char* description, Json inputSchema) {
        Json t = Json::makeObject();
        t.set("name", Json::makeString(name));
        t.set("description", Json::makeString(description));
        t.set("inputSchema", std::move(inputSchema));
        return t;
    };
    Json tools = Json::makeArray();
    auto nativeInspect = schema({ "path" }, { "path", "query" });
    auto collisionCompare = schema({ "path", "candidate" }, { "path", "candidate" });
    auto nativePlan = schema({ "path", "request" }, { "path", "request" });
    auto nativeApply = schema({ "path", "request", "expectedRequestSha256", "expectedOutputSha256", "output" },
        { "path", "request", "expectedRequestSha256", "expectedOutputSha256", "output", "operationId" });
    for ( Json* spec : { &nativeInspect, &nativePlan, &nativeApply, &collisionCompare } )
    {
        spec->set("additionalProperties", Json::makeBool(false));
        auto& path = spec->object.at("properties").object.at("path");
        path.set("minLength", Json::makeNumber(1));
        path.set("pattern", Json::makeString(R"(^[^\u0000]*$)"));
    }
    collisionCompare.object.at("properties").set("candidate", collisionCompare.object.at("properties").object.at("path"));
    nativeInspect.object.at("properties").set("query", sed_agent::modelNativeInspectQuerySchema());
    const auto nativeRequest = sed_agent::modelNativeRequestSchema();
    nativePlan.object.at("properties").set("request", nativeRequest);
    auto& applyFields = nativeApply.object.at("properties");
    applyFields.set("request", nativeRequest);
    const auto& hash = nativeRequest.object.at("properties").object.at("inputSha256");
    applyFields.set("expectedRequestSha256", hash);
    applyFields.set("expectedOutputSha256", hash);
    // A leading dot starts a basename, not an extension. On POSIX a backslash is a filename byte.
    const char* outputPattern = fs::path::preferred_separator == '\\'
        ? R"(^[^\u0000]*[^/\\:\u0000]\.3[dD][oO]$(?![\s\S]))"
        : R"(^[^\u0000]*[^/\u0000]\.3[dD][oO]$(?![\s\S]))";
    applyFields.object.at("output").set("pattern", Json::makeString(outputPattern));
    applyFields.object.at("operationId").set("minLength", Json::makeNumber(1));
    tools.array.push_back(tool("sed_model_native_inspect", "Page source meshes, mesh-local positions or texture-pixel UV rows.", std::move(nativeInspect)));
    tools.array.push_back(tool("sed_model_collision_compare", "Compare first-geoset oriented face records and duplicate counts in two captured native models; does not certify runtime collision.", std::move(collisionCompare)));
    tools.array.push_back(tool("sed_model_native_plan", "Review native UV edits or positive uniform mesh transforms and both digests.", std::move(nativePlan)));
    tools.array.push_back(tool("sed_model_native_apply", "Publish a fresh .3do bound to reviewed request and output digests.", std::move(nativeApply)));
    Json modelInspect = schema({ "path" }, { "path" });
    modelInspect.set("additionalProperties", Json::makeBool(false));
    tools.array.push_back(tool("sed_model_lighting_inspect",
        "Inspect every 3DO LOD's stored lighting, normals and modes; returns the exact source hash.", std::move(modelInspect)));
    Json modelPlan = schema({ "path", "request" }, { "path", "request" });
    modelPlan.set("additionalProperties", Json::makeBool(false));
    modelPlan.object.at("properties").set("request", sed_agent::modelLightingRequestSchema());
    tools.array.push_back(tool("sed_model_lighting_plan",
        "Plan a loss-preserving bind-pose model bake; writes nothing and returns outputSha256.", std::move(modelPlan)));
    Json modelApply = schema({ "path", "request", "output", "expectedOutputSha256" },
        { "path", "request", "output", "expectedOutputSha256", "operationId" });
    modelApply.set("additionalProperties", Json::makeBool(false));
    modelApply.object.at("properties").set("request", sed_agent::modelLightingRequestSchema());
    tools.array.push_back(tool("sed_model_lighting_apply",
        "Apply a reviewed model-lighting plan to a fresh .3do; source/output hashes are required. Supports operationId outcome lookup.",
        std::move(modelApply)));
    tools.array.push_back(tool("sed_discover", "Discover command, patch, dependency or package schemas, or inspect using the legacy path-only form.",
        schema({}, { "path", "topic" })));
    tools.array.push_back(tool("sed_query", "Query saved level collections, JK/MotS thingCensus groups, thingModelSector extents, the renderBudget audit of frame and map capacity (runtimeProfile defaults to retail, also accepts openjedaii, openjkdf2-mots-fixes and jkweb), the thingLights audit of which placed Things get one of the engine's 32 light places in a frame, portalRoutes structural closures and progressionRoutes abilities, gates and softlocks.",
        schema({ "path", "request" }, { "path", "request" })));
    tools.array.push_back(tool("sed_select", "Geometry-bound spatial selection (agent select).",
        schema({ "path", "request" }, { "path", "request" })));
    tools.array.push_back(tool("sed_diagnose", "Validate a level document (agent validate). request.strict checks raw JKL MATERIALS/GEORESOURCE framing and present TEMPLATES/MODELS/THINGS capacities before compatibility import. request.resourceArchives supplies scripts for binding checks and placed JK/MotS compilation.",
        schema({ "path" }, { "path", "request" })));
    Json requirements = schema({ "path", "request" }, { "path", "request" });
    requirements.set("additionalProperties", Json::makeBool(false));
    requirements.object.at("properties").set("request", sed_agent::mapRequirementsSchema());
    tools.array.push_back(tool("sed_map_requirements", "Check named authored-record counts on a level. "
        "A completed report includes every check; inspect passed for the overall verdict.", std::move(requirements)));
    tools.array.push_back(tool("sed_workbench_query", "Exact workbench query over level collections (agent workbench-query).",
        schema({ "path", "request" }, { "path", "request" })));
    tools.array.push_back(tool("sed_arch_validate", "Validate ARCH bindings against explicitly supplied 3DO models (agent arch-validate).",
        schema({ "path", "request" }, { "path", "request" })));
    Json cogLinks = schema({ "path", "request" }, { "path", "request" });
    cogLinks.set("additionalProperties", Json::makeBool(false));
    cogLinks.object.at("properties").set("path", sed_agent::dependencyPathSchema());
    cogLinks.object.at("properties").set("request", sed_agent::cogLinksRequestSchema());
    tools.array.push_back(tool("sed_cog_links",
        "Audit the initial references and message declarations of placed COGs in a saved JKL or Indy NDY.",
        std::move(cogLinks)));
    Json dependencies = schema({ "path", "request" }, { "path", "request" });
    dependencies.set("additionalProperties", Json::makeBool(false));
    dependencies.object.at("properties").set("request", sed_agent::dependencyRequestSchema());
    dependencies.object.at("properties").set("path", sed_agent::dependencyPathSchema());
    tools.array.push_back(tool("sed_dependencies",
        "Inspect a bounded dependency graph from raw JKL and ordered hash-bound archives; writes no output or journal and does not prove runtime closure.",
        std::move(dependencies)));
    tools.array.push_back(tool("sed_jo_ja_inspect", "Inspect a Raven RBSP map, source lightmap fidelity, PVS ownership or clip brushes, or target sector and model geometry in a GOB/GOO.",
        sed_agent::joJaInspectSchema()));
    Json joJaPlan = schema({ "request" }, { "request" });
    joJaPlan.set("additionalProperties", Json::makeBool(false));
    joJaPlan.object.at("properties").set("request", sed_agent::joJaRequestSchema());
    tools.array.push_back(tool("sed_jo_ja_plan", "Prepare a JO/JA model scene or hybrid sector import and review the geometry and package hashes.", std::move(joJaPlan)));
    Json joJaApply = schema({ "request", "output", "expectedOutputSha256", "expectedManifestSha256" },
        { "request", "output", "expectedOutputSha256", "expectedManifestSha256", "operationId" });
    joJaApply.set("additionalProperties", Json::makeBool(false));
    joJaApply.object.at("properties").set("request", sed_agent::joJaRequestSchema());
    tools.array.push_back(tool("sed_jo_ja_apply", "Publish a new reviewed JK/MotS scene archive with hash revalidation.", std::move(joJaApply)));
    Json packagePlan = schema({ "path", "request" }, { "path", "request" });
    packagePlan.object.at("properties").set("request", sed_agent::packageRequestSchema());
    tools.array.push_back(tool("sed_package_plan", "Plan a reviewed level package; writes nothing (agent package-plan). (D-03)", std::move(packagePlan)));
    Json packageApply = schema({ "path", "request", "output", "expectedOutputSha256", "expectedManifestSha256" },
        { "path", "request", "output", "expectedOutputSha256", "expectedManifestSha256", "operationId" });
    packageApply.object.at("properties").set("request", sed_agent::packageRequestSchema());
    tools.array.push_back(tool("sed_package_apply", "Build a reviewed level package to a new .gob/.goo after hash revalidation; never overwrites (agent package-apply). (D-03)", std::move(packageApply)));
    tools.array.push_back(tool("sed_plan", "Plan a patch; writes nothing, returns outputSha256 (agent plan).",
        patchSchema({ "path", "request" }, { "path", "request" })));
    tools.array.push_back(tool("sed_apply", "Apply a reviewed patch to a new file; never overwrites (agent apply).",
        patchSchema({ "path", "request", "output" }, { "path", "request", "output", "expectedOutputSha256", "operationId" })));
    tools.array.push_back(tool("sed_new", "Create a JK, MotS, DroidWorks or Indy (ijim) level scaffold at a new path. Use .ndy or .sed for Indy.",
        schema({ "output" }, { "output", "kind", "request", "operationId" })));
    tools.array.push_back(tool("sed_convert", "Convert a level to a new .jkl/.ndy/.sed/.jed file (agent convert).",
        schema({ "path", "output" }, { "path", "output", "expectedOutputSha256", "stripDoNotExport", "operationId" })));
    tools.array.push_back(tool("sed_archive", "List a GOB/GOO archive, or extract one exact entry to a new file (agent archive/extract).",
        schema({ "path" }, { "path", "entry", "output", "operationId" })));
    auto snapshot = schema({ "path", "output" }, { "path", "request", "output", "operationId" });
    snapshot.object.at("properties").set("request", sed_agent::snapshotRequestSchema());
    tools.array.push_back(tool("sed_snapshot", "Render a PNG: world surfaces by default; request.thingMode=static adds bounded LOD0/rest-pose 3DO models and classic cel0 sprites. No runtime lighting or animation.",
        std::move(snapshot)));
    tools.array.push_back(tool("sed_schema", "Discover the inventory or a focused command, patch, dependency, package, MAT creation, model import, archive creation, snapshot, overview, or operation schema.",
        schema({}, { "topic" })));
    tools.array.push_back(tool("sed_inspect", "Inspect a level document (agent inspect).",
        schema({ "path" }, { "path" })));
    tools.array.push_back(tool("sed_statistics", "Compute read-only whole-level statistics (agent statistics).",
        schema({ "path" }, { "path" })));
    tools.array.push_back(tool("sed_level_metrics", "Compute read-only structural level health metrics (agent level-metrics).",
        schema({ "path" }, { "path" })));
    tools.array.push_back(tool("sed_craft_audit", "Run the quantitative Anti-1997 Craft Critic combining Massassi 3,680-level benchmarks with Lumen Cistern engine/craft traps (agent craft-audit).",
        schema({ "path" }, { "path", "request" })));
    tools.array.push_back(tool("sed_player_view_audit", "Walk a JK or MotS level from its player starts and report what a player meets there: models they can see through or get inside, walls that do not stop them, pickups sharing a spot, stored model light lost with distance and, for MotS, light the original game shows differently (agent player-view-audit). Give the level's GOBs or resource folders in request; its fields are under sed_schema topic player-view-audit.",
        schema({ "path" }, { "path", "request" })));
    tools.array.push_back(tool("sed_ride_audit", "Check whether a level can be ridden with RED's swoop: openings, ground, faces that let players fall out, starts and parked bikes; with request.route {points|things|sectors, closed?} also ride the lap and report ledges, low ceilings, narrow places and missing ways (agent ride-audit). The request's fields are under sed_schema topic ride-audit.",
        schema({ "path" }, { "path", "request" })));
    tools.array.push_back(tool("sed_fog_check", "Read a fog.json the way the OpenJedaii engine reads it and check it against a JK or MotS level: what the engine drops without a message, sector entries past the level's last sector, the fog each sector gets, portals where fog changes, and the fog at chosen places (agent fog-check). 'fog' is the fog.json; request fields are under sed_schema topic fog-check.",
        schema({ "path", "fog" }, { "path", "fog", "request" })));
    tools.array.push_back(tool("sed_fog_profile", "Build a level's fog for the OpenJedaii engine from typed fields, sector lists or editor layers, into a new fog.json or merged into an existing one; plan without output, or publish a fresh .json with the reviewed expectedOutputSha256 (agent fog-profile). Request fields are under sed_schema topic fog-profile.",
        schema({ "path", "request" }, { "path", "request", "output", "expectedOutputSha256", "operationId" })));
    tools.array.push_back(tool("sed_coop_audit", "Audit a JK or MotS level against OpenJKDF2 Online SP Co-op rules (episode TYPE 1, NOEASY/NOMED/NOHARD hygiene, sithThing_AddSharedStarts 32p ring, jkCoop_FindSafeRespawnSpot 0.22u ring + 0.20u floor ray, boss HP scaling, quest/goal bins & MotS 120..140 collision, stranding softlocks, and friendly -1 kill hazards) (agent coop-audit).",
        schema({ "path" }, { "path", "request" })));
    tools.array.push_back(tool("sed_mp_flow_audit", "Audit a JK or MotS multiplayer map for 16-32 player JKWeb lobbies: distinct walkplayer starts & separation, exact N x N spawn-to-spawn raycast LOS matrix, portal-hop connectivity, pickup reachability & spatial parity, CTF route symmetry, and episode.jk HOST_TYPES + cogstrings.uni (agent mp-flow-audit).",
        schema({ "path" }, { "path", "request" })));
    tools.array.push_back(tool("sed_openjkdf2_verify_plan", "Emit deterministic sed-engine-capture-v1 shot manifests and paired OpenJKDF2 MCP 1.3.0 verification plans across --gfx-preset classic|modern|ultra|pathtrace with optional C++ receipt grading (agent openjkdf2-verify-plan).",
        schema({ "path" }, { "path", "request" })));
    tools.array.push_back(tool("sed_uv_align_edge", "Align surface UVs at 1:1 3D face-plane scale pinned to the lowest world-Z edge or an explicit vertex-pair edge (agent uv-align-edge).",
        schema({ "path", "request", "output" }, { "path", "request", "output", "operationId" })));
    tools.array.push_back(tool("sed_carve_polygon", "Atomically carve a 3..24-sided convex prism/block across overlapping rooms, texturing exposed faces and nudging interior Things outside (agent carve-polygon).",
        schema({ "path", "request", "output" }, { "path", "request", "output", "operationId" })));
    tools.array.push_back(tool("sed_hollow_block", "Hollow a closed convex void bounded by selected surrounding walls via 3D half-space intersection, capping floor/ceiling and adjoining walls (agent hollow-block).",
        schema({ "path", "request", "output" }, { "path", "request", "output", "operationId" })));
    tools.array.push_back(tool("sed_split_oversized_faces", "Split any surface exceeding maxCorners (default 24) along balanced convex diagonals while preserving UVs, corner lights, flags, logicalId, and adjoins (agent split-oversized-faces).",
        schema({ "path", "output" }, { "path", "request", "output", "operationId" })));
    tools.array.push_back(tool("sed_light_loss_cuts", "Analyze interior Gouraud lighting interpolation loss and optionally subdivide high-error walls with optional FULLYLIT bounce (agent light-loss-cuts).",
        schema({ "path" }, { "path", "request", "output", "operationId" })));
    tools.array.push_back(tool("sed_cog_wiring_graph", "Build the spatial 3D/2D hub-and-spoke COG wiring graph across placed COGs and Things/Sectors/Surfaces, with optional reverse entity lookup (agent cog-wiring-graph).",
        schema({ "path" }, { "path", "request" })));
    tools.array.push_back(tool("sed_template_provenance", "Resolve root-to-leaf template inheritance chain, per-field defining source and override history, plus optional placed Thing overrides (agent template-provenance).",
        schema({ "path", "request" }, { "path", "request" })));
    tools.array.push_back(tool("sed_mat_convert_16bit", "Assess 8-bit indexed MAT palette mismatch against a level CMP and promote all cels and mips to 16-bit RGB565/ARGB1555, losslessly or with an optional request.tint [r, g, b] in [0, 1]; reports the fullbright texel share (agent mat-convert-16bit).",
        schema({ "request" }, { "request", "output", "operationId" })));
    tools.array.push_back(tool("sed_export_floorplan", "Export a clean China-ink 2D top-down floorplan PNG or 16-bit grayscale floor heightmap PNG (agent export-floorplan).",
        schema({ "path", "output" }, { "path", "request", "output", "operationId" })));
    tools.array.push_back(tool("sed_thing_resize", "Plan or apply a deep resource-family scaled variant for a placed Thing (agent thing-resize).",
        schema({ "path", "request" }, { "path", "request", "output", "operationId" })));
    tools.array.push_back(tool("sed_surface_stamp_decal", "Composite projected decals and radial brush strokes onto a face MAT into a deduplicated 16-bit RGB565 MAT with remapped UVs (agent surface-stamp-decal).",
        schema({ "path", "request", "output" }, { "path", "request", "output", "operationId" })));
    auto bakeLightmapMat = schema({ "path", "request" }, { "path", "request", "output", "restore", "operationId" });
    bakeLightmapMat.object.at("properties").set("request", sed_agent::bakeLightmapMatRequestSchema());
    {
        Json restoreProp = Json::makeObject();
        restoreProp.set("type", Json::makeString("boolean"));
        bakeLightmapMat.object.at("properties").set("restore", std::move(restoreProp));
    }
    tools.array.push_back(tool("sed_bake_lightmap_mat", "Bake per-surface ray-traced lightmaps (direct lights with 3DO blocker shadows, sky, emissive, diffuse GI) multiplied by base MAT albedo into 16-bit RGB565 MATs with >256px 1-mip/256-UV guard, STD3D_MAX_TEXTURES slot accounting, optional PNG sidecars, and lossless sbak restore (agent bake-lightmap-mat).",
        std::move(bakeLightmapMat)));
    auto archBake = schema({ "path", "request" }, { "path", "request", "output", "operationId" });
    archBake.object.at("properties").set("request", sed_agent::archBakeRequestSchema());
    tools.array.push_back(tool("sed_arch_bake", "Bake per-vertex RGB ARCHLIGHTING onto 0x8 LEVELGEO 3DO Things in MotS or JKDF2 extended-RGB levels using ray-gi-v1, source-points-world-occluded-v1, or source-points-v1 (agent arch-bake).",
        std::move(archBake)));
    tools.array.push_back(tool("sed_terrain_bake_atlas", "Barycentrically splat multi-layer terrain vertex weights into a <= 2048x2048 16-bit RGB565 MAT with mipmaps (agent terrain-bake-atlas).",
        schema({ "request", "output" }, { "request", "output", "operationId" })));
    tools.array.push_back(tool("sed_destructible_wall", "Convert selected sectors into a Voronoi-fractured destructible _walkstruct 3DO wall with debris shards and red_destructible.cog (agent destructible-wall).",
        schema({ "path", "request", "output" }, { "path", "request", "output", "operationId" })));
    tools.array.push_back(tool("sed_slash_grate", "Configure an impassable two-sided grate adjoin wired to 00_slashgrate.cog for saber-cuttable vents (agent slash-grate).",
        schema({ "path", "request", "output" }, { "path", "request", "output", "operationId" })));
    tools.array.push_back(tool("sed_conveyor", "Project a world belt vector onto selected surfaces and idempotently wire 00_conveyor.cog / SlideWall (agent conveyor).",
        schema({ "path", "request", "output" }, { "path", "request", "output", "operationId" })));
    tools.array.push_back(tool("sed_wind_tunnel", "Configure 3D SectorThrust across selected sectors and wire startup-persistent red_wind.cog (agent wind-tunnel).",
        schema({ "path", "request", "output" }, { "path", "request", "output", "operationId" })));
    tools.array.push_back(tool("sed_hazard_sector", "Configure lava, underwater acid, or electricity hazard sectors with tint, FX, and periodic DamageThing red_hazard.cog (agent hazard-sector).",
        schema({ "path", "request", "output" }, { "path", "request", "output", "operationId" })));
    tools.array.push_back(tool("sed_teleporter", "Configure a one-way or two-way ghost teleporter pair wired to red_teleport.cog with exit-radius hysteresis (agent teleporter).",
        schema({ "path", "request", "output" }, { "path", "request", "output", "operationId" })));
    tools.array.push_back(tool("sed_preset_capture", "Capture selected sectors, Things, PlacedCogs, templates, and custom assets into a SHA-256-verified .redpreset assembly (agent preset-capture).",
        schema({ "path", "request", "output" }, { "path", "request", "output", "operationId" })));
    tools.array.push_back(tool("sed_preset_mount", "Align and mount a .redpreset assembly onto a target wall surface, carving and adjoining the portal and remapping references (agent preset-mount).",
        schema({ "path", "request", "output" }, { "path", "request", "output", "operationId" })));
    tools.array.push_back(tool("sed_spline_corridor", "Sweep a Rotation-Minimizing Bishop-frame 3D spline corridor (open/closed sectors, bent sector chain, or per-sector clipped walkstruct 3DO tube) (agent spline-corridor).",
        schema({ "path", "request", "output" }, { "path", "request", "output", "operationId" })));
    tools.array.push_back(tool("sed_bevel", "Apply symmetric inward dihedral chamfer on solid sector edges or tapered convex frustum collar bevels on adjoin openings (agent bevel).",
        schema({ "path", "request", "output" }, { "path", "request", "output", "operationId" })));
    tools.array.push_back(tool("sed_cleave_beam", "Cleave an Oriented Bounding Prism enclosed 3D beam, pillar, or duct between two surfaces without fragmenting the outer room (agent cleave-beam).",
        schema({ "path", "request", "output" }, { "path", "request", "output", "operationId" })));
    tools.array.push_back(tool("sed_cut_sector_stairs", "Cut smooth non-snagging invisible-ramp stairs inside a sector or build enclosed spiral stairs with riser gaps and center post (agent cut-sector-stairs).",
        schema({ "path", "request", "output" }, { "path", "request", "output", "operationId" })));
    tools.array.push_back(tool("sed_water_fill", "Flood-solve hydrostatic pools and sloped spillways across passable portals (<=1 cleave/sector) with underwater flags, 3-band wade footsteps, and SectorThrust COG (agent water-fill).",
        schema({ "path", "request", "output" }, { "path", "request", "output", "operationId" })));
    tools.array.push_back(tool("sed_model_topology_op", "Run native 3DO modeling operations: appendPrimitive (Box/Cylinder/Sphere/Pyramid with LODs), crack-free cleaveFaces, extrudeFaces, dissolve, or outward-wound mirror (agent model-topology-op).",
        schema({ "request", "output" }, { "path", "request", "output", "operationId" })));
    tools.array.push_back(tool("sed_simplify_wall_patches", "Simplify fragmented coplanar solid wall triangles/shards around portals and UV seams into minimal strictly convex polygons while remapping PlacedCog references (agent simplify-wall-patches).",
        schema({ "path", "output" }, { "path", "request", "output", "operationId" })));
    tools.array.push_back(tool("sed_surface_shell_op", "Run coplanar surface/shell geometry operations: inset-plane, extrude-to-point, build-shell, or revolve-profile (agent surface-shell-op).",
        schema({ "path", "request", "output" }, { "path", "request", "output", "operationId" })));
    tools.array.push_back(tool("sed_uv_stitch_chain", "Unfold and stitch UVs across a multi-hop BFS spanning tree of connected surfaces at 1:1 texel scale while preserving corner lights (agent uv-stitch-chain).",
        schema({ "path", "request", "output" }, { "path", "request", "output", "operationId" })));
    tools.array.push_back(tool("sed_uv_transfer_congruent", "Transfer per-corner UVs (Copy_SF) onto congruent N-gons via optimal cyclic shift or reflection while preserving target corner lights (agent uv-transfer-congruent).",
        schema({ "path", "request", "output" }, { "path", "request", "output", "operationId" })));
    tools.array.push_back(tool("sed_model_uv_project", "Project ForceRemap-compatible 6-way ortho, BoxAuto, Cylindrical, or Spherical UVs onto 3DO faces within <=768 TVs/mesh (agent model-uv-project).",
        schema({ "path", "request", "output" }, { "path", "request", "output", "operationId" })));
    tools.array.push_back(tool("sed_scatter_things", "Deterministically scatter Things across surfaces via SplitMix64 + Poisson-disk spacing, slope/edge-margin guards, and normal alignment (agent scatter-things).",
        schema({ "path", "request", "output" }, { "path", "request", "output", "operationId" })));
    tools.array.push_back(tool("sed_thing_align_surface", "Align placed Things to a sector center (Move2SC) or surface plane/normal (Move2SF/Rotate2SF) with quadrant-safe Sith PYR extraction (agent thing-align-surface).",
        schema({ "path", "request", "output" }, { "path", "request", "output", "operationId" })));
    tools.array.push_back(tool("sed_array_sectors", "Duplicate multi-sector groups along linear, 2D grid, or radial arrays with coincident portal auto-adjoining, or spawn oriented radial Thing arrays (agent array-sectors).",
        schema({ "path", "request", "output" }, { "path", "request", "output", "operationId" })));
    tools.array.push_back(tool("sed_parity_sector_op", "Run convexity-preserving sector builders and dissolve ops: add-cone, add-sphere, sector-from-points (3D Quickhull), dissolve-vertex, or delete-surface-merge (agent parity-sector-op).",
        schema({ "path", "request", "output" }, { "path", "request", "output", "operationId" })));
    tools.array.push_back(tool("sed_merge_static_things", "Plan or apply SAH/k-means merging of static move=none 3DO Things per (sector, collide, thingflags) with schema-typed COG Thing renumbering (agent merge-static-things).",
        schema({ "path", "request" }, { "path", "request", "output", "operationId" })));
    tools.array.push_back(tool("sed_audit_runtime_headroom", "Audit retail 640-slot World-Things ceiling, per-difficulty/MP active Things, dynamic spawn headroom, COG spawners, and template drift; optionally clamp export buffer (agent audit-runtime-headroom).",
        schema({ "path" }, { "path", "request", "output", "operationId" })));
    tools.array.push_back(tool("sed_prepare_dynamic_rgb", "Prepare explicitly selected MotS surfaces for 4N dynamic vertex-color storage (LIGHT-04) via reversible LightingAdjustmentEntry (agent prepare-dynamic-rgb).",
        schema({ "path", "request", "output" }, { "path", "request", "output", "operationId" })));
    tools.array.push_back(tool("sed_compile_lighting_states", "Compile S>=2 topology-matched level lighting states into symbol-budget-chunked master + SendMessageEx worker crossfade COGs (agent compile-lighting-states).",
        schema({ "request" }, { "request", "output", "operationId" })));
    tools.array.push_back(tool("sed_mission_script_assistant", "Author mission objectives + cogstrings.uni (goals-uni), AI waypoint patrols (actor-patrol), or multi-camera timed cutscenes with skip handler (timeline-cutscene) (agent mission-script-assistant).",
        schema({ "path", "request", "output" }, { "path", "request", "output", "operationId" })));
    tools.array.push_back(tool("sed_retail_portal_hygiene", "Audit unreachable Use switches, COG label-shadow/int32/pulse perf hazards, zero-ambient playable sectors, MotS palette clashes, and portal/HOM/sky/fog hygiene; optionally repair (agent retail-portal-hygiene).",
        schema({ "path" }, { "path", "request", "output", "operationId" })));
    tools.array.push_back(tool("sed_model_articulation_op", "Run articulated 3DO rigging ops: audit-seams, insert-plug, stance-reanchor, or companion-split (>64-HNode primary + companion bundle) (agent model-articulation-op).",
        schema({ "path", "request" }, { "path", "request", "output", "operationId" })));
    tools.array.push_back(tool("sed_sky_panorama_op", "Validate Sith 0x200/0x400 sky configuration (validate), render per-pixel sky ray preview PNG (preview), or resample a panorama to 256x256 MAT (resample) (agent sky-panorama-op).",
        schema({ "request" }, { "path", "request", "output", "operationId" })));
    tools.array.push_back(tool("sed_gameplay_sight_jump", "Evaluate retail sithAI sightlines (ai-sight), ballistic jump/Force-leap parabolas (jump-arc), Snell/TIR water optical rays (water-optical-ray), or static LEVELGEO blockers (agent gameplay-sight-jump).",
        schema({ "path", "request" }, { "path", "request" })));
    tools.array.push_back(tool("sed_par_audio_op", "Build Sith ASCII .par particle clouds (par-build), audit 3D sound coverage (audit-sound-reach), or wire Doppler/underwater muffled spatial sound COG (spatial-sound-emitter) (agent par-audio-op).",
        schema({ "request" }, { "path", "request", "output", "operationId" })));
    tools.array.push_back(tool("sed_level_structural_diff", "Compute compaction-immune structural level diff matching sectors by persistent editor ID + 3D AABB/vertex IoU (>= 0.85) (agent level-structural-diff).",
        schema({ "before", "after" }, { "before", "after", "request" })));
    tools.array.push_back(tool("sed_export_level_glb", "Export a level to a self-contained binary glTF 2.0 (.glb) scene with Y-up conversion, deduplicated PNG textures, hardware-matched COLOR_0 lighting, 3DO hierarchies, and overview cameras. request.engineProfile and request.droidWorksEnhanced set the size of MATs over 256 pixels, as in sed_snapshot (agent export-level-glb).",
        schema({ "path", "output" }, { "path", "request", "output", "operationId" })));
    auto engineBudget = schema({ "path" }, { "path", "request", "output", "operationId" });
    engineBudget.object.at("properties").set("request", sed_agent::engineBudgetRequestSchema());
    tools.array.push_back(tool("sed_engine_budget_audit", "Audit target engine budgets (retail / openjedaii / jkweb): STD3D_MAX_TEXTURES = 4096 resident mip slots, WebGL2/WASM VRAM + RAM, 8,192-tri GL flush splits, unique-MAT drawcalls, and optional top-down 2D heatmap PNG (agent engine-budget-audit).",
        std::move(engineBudget)));
    auto jkwebBundle = schema({ "request" }, { "path", "request", "output", "operationId" });
    jkwebBundle.object.at("properties").set("request", sed_agent::jkWebBundleRequestSchema());
    tools.array.push_back(tool("sed_jkweb_bundle", "Validate and build JKWeb/JKZone or OpenJedaii episode archives (.gob/.goo) and -path mod packs (reserved retail names, HOST_TYPES, cogstrings.uni, MOD_RESOURCE_DIRS, fog.json/jkgm handling, models.dat/sabers.dat merge, 1 MiB deflate P2P estimates) (agent jkweb-bundle).",
        std::move(jkwebBundle)));
    tools.array.push_back(tool("sed_model_lint", "Audit selected native 3DO models (including optional deep Parsec checks) and loose MAT dependencies (agent model-lint).",
        schema({ "paths" }, { "paths", "checkMaterials", "parsec" })));
    tools.array.push_back(tool("sed_mat_fullbright", "List which indexed8 MATs draw palette entries a colormap shows at full brightness (agent mat-fullbright).",
        schema({ "colormap", "paths" }, { "colormap", "paths" })));
    tools.array.push_back(tool("sed_lower_split_cogs", "Lower split logical COG bindings into retail-valid placed COGs and generated .cog scripts, optionally writing a fresh JKL (agent lower-split-cogs).",
        schema({ "path", "request" }, { "path", "request", "output", "operationId" })));
    tools.array.push_back(tool("sed_play_from_here", "Export a fresh test-ready JKL with walkplayer moved to (x, y, z, yawDeg) and guides stripped (agent play-from-here).",
        schema({ "path", "x", "y", "z", "yawDeg", "output" }, { "path", "x", "y", "z", "yawDeg", "output", "operationId" })));
    tools.array.push_back(tool("sed_cog_trace_parse", "Parse bounded OpenJKDF2/OpenMotS runtime cogtrace/cogstatus captures into JSON (agent cog-trace-parse).",
        schema({ "path" }, { "path", "expectedRevision" })));
    tools.array.push_back(tool("sed_model_dissolve", "Dissolve coplanar triangle pairs in a 3DO into convex quads into a fresh 3DO (agent model-dissolve).",
        schema({ "path", "output" }, { "path", "output", "operationId" })));
    tools.array.push_back(tool("sed_model_transplant_hierarchy", "Transplant a donor 3DO node hierarchy onto a target 3DO using explicit mappings into a fresh 3DO (agent model-transplant-hierarchy).",
        schema({ "path", "donor", "request", "output" }, { "path", "donor", "request", "output", "operationId" })));
    tools.array.push_back(tool("sed_mat_recipe_compile", "Compile a reversible .redmat.json material recipe into a fresh MAT (agent mat-recipe-compile).",
        schema({ "request", "output" }, { "request", "output", "operationId" })));
    tools.array.push_back(tool("sed_mat_batch_cmp", "Batch-remap indexed8 MAT files from source CMP to target CMP into fresh output MATs (agent mat-batch-cmp).",
        schema({ "request" }, { "request", "operationId" })));
    tools.array.push_back(tool("sed_terrain_3do_tiles", "Apply optional sculpt strokes and export per-sector seamless 3DO heightmap terrain tiles (agent terrain-3do-tiles).",
        schema({ "request", "output" }, { "request", "output", "operationId" })));
    tools.array.push_back(tool("sed_cutscene_dialogue_script", "Generate and retail-compile a skip-safe cutscene dialogue COG script (agent cutscene-dialogue-script).",
        schema({ "request", "output" }, { "request", "output", "operationId" })));
    tools.array.push_back(tool("sed_bindings", "Inspect one placed COG's bindings using captured resources (agent bindings).",
        schema({ "path", "request" }, { "path", "request" })));
    auto overview = schema({ "path", "request" }, { "path", "request", "operationId" });
    overview.object.at("properties").set("request", sed_agent::overviewRequestSchema());
    tools.array.push_back(tool("sed_overview", "Compute world-surface overview framing; optional request.output publishes a PNG with journal support. request.thingMode=static includes bounded static Thing geometry.",
        std::move(overview)));
    tools.array.push_back(tool("sed_launch_plan", "Prepare a launch plan without starting a process (agent launch-plan).",
        schema({ "request" }, { "request" })));
    tools.array.push_back(tool("sed_native_inspect", "Inspect using the verified adjacent native worker on supported hosts (agent native-inspect).",
        schema({ "path", "game", "format", "workerConfig" }, { "path", "game", "format", "workerConfig" })));
    tools.array.push_back(tool("sed_prefab_capture", "Capture selected sectors into a fresh prefab file (agent prefab-capture).",
        schema({ "path", "request", "output" }, { "path", "request", "output", "operationId" })));
    tools.array.push_back(tool("sed_export_dxf", "Export world faces into a fresh DXF (agent export-dxf).",
        schema({ "path", "output" }, { "path", "output", "operationId" })));
    tools.array.push_back(tool("sed_export_sectors_model", "Export selected sectors (or all sectors) as a deterministic 3DO or Wavefront OBJ model (agent export-sectors-model).",
        schema({ "path", "request", "output" }, { "path", "request", "output", "operationId" })));
    tools.array.push_back(tool("sed_model_clip_sectors", "Clip a world-space 3DO against convex sector boundary planes, auto-split meshes within retail limits, optionally sort walkable faces first, and place per-sector Things (agent model-clip-sectors).",
        schema({ "path", "modelPath", "request", "output" }, { "path", "modelPath", "request", "output", "levelOutput", "operationId" })));
    tools.array.push_back(tool("sed_dxf_inspect", "Inspect a DXF face inventory (agent dxf-inspect).",
        schema({ "path" }, { "path" })));
    tools.array.push_back(tool("sed_dxf_import", "Import DXF outlines at an explicit numeric height into a fresh level (agent dxf-import).",
        schema({ "path", "height", "output" }, { "path", "height", "output", "operationId" })));
    tools.array.push_back(tool("sed_cog_check", "Check a COG against the measured jk, mots, ijim or droidworks registry (agent cog-check).",
        schema({ "path", "game" }, { "path", "game", "strict" })));
    tools.array.push_back(tool("sed_cog_compile", "Compile a COG for jk or mots, or review ijim or droidworks using the shared grammar and measured message IDs (agent cog-compile).",
        schema({ "path", "game" }, { "path", "game", "strict", "listing" })));
    tools.array.push_back(tool("sed_model_hierarchy", "List a 3DO's hierarchy as a tree and what the engine would trip over (agent model-hierarchy).",
        schema({ "path" }, { "path" })));
    tools.array.push_back(tool("sed_model_hierarchy_edit", "Rename, reparent, move, add and remove 3DO hierarchy nodes into a fresh 3DO; request {schemaVersion, inputSha256, operations} (agent model-hierarchy-edit).",
        schema({ "path", "request", "output" }, { "path", "request", "output", "operationId" })));
    auto keyFromModel = schema({ "path", "output" }, { "path", "output", "operationId" });
    for (const char* field : { "frames", "fps" })
    {
        Json number = Json::makeObject();
        number.set("type", Json::makeString("number"));
        keyFromModel.object.at("properties").set(field, std::move(number));
    }
    tools.array.push_back(tool("sed_key_from_model", "Start a KEY for a 3DO: a track per hierarchy node at its rest pose, into a fresh file (agent key-from-model).",
        std::move(keyFromModel)));
    tools.array.push_back(tool("sed_assistant_check", "Run a placed assistant COG (door, elevator, switch, objectives, cutscene) in the COG runtime with its kind's scenario and report each expectation and the timeline; request {schemaVersion, level {path, sha256}, kind, cog, script? {path, sha256}, target?, strict?} (agent assistant-check).",
        schema({ "request" }, { "request" })));
    tools.array.push_back(tool("sed_mots_bake_delta", "Compare two matching version-one MotS world-corner bakes and infer serialized RGB storage (agent mots-bake-delta).",
        schema({ "dayPath", "nightPath" }, { "dayPath", "nightPath", "changeOffset", "storageOffset" })));
    tools.array.push_back(tool("sed_mots_jk_light", "Reduce a MotS world's four-channel surface light to one Jedi Knight scalar per corner (profile mono, luma or peak); plan without output, or publish a fresh .jkl with the reviewed expectedOutputSha256 (agent mots-jk-light).",
        schema({ "path", "profile" }, { "path", "profile", "output", "expectedOutputSha256", "operationId" })));
    tools.array.push_back(tool("sed_model_arch_bake", "Store a MotS Thing's ARCHLIGHTING record as its model's scalar vertex light (thingRow is the World things row; model must be the Thing's model3d); plan without output, or publish a fresh .3do with the reviewed expectedOutputSha256 (agent model-arch-bake).",
        schema({ "path", "thingRow", "model", "profile" }, { "path", "thingRow", "model", "profile", "output", "expectedOutputSha256", "operationId" })));
    tools.array.push_back(tool("sed_item_placement_check", "Check static Thing placement and collider support against captured 3DO archives (agent item-placement-check).",
        schema({ "path", "request" }, { "path", "request" })));
    tools.array.push_back(tool("sed_projectile_audit", "Run read-only stock projectile binding checks on a serialized JK or MotS JKL (agent projectile-audit).",
        schema({ "path", "game" }, { "path", "game" })));
    tools.array.push_back(tool("sed_cog_templates", "List RED's COG template library or inspect one template set in detail (agent cog-templates).",
        schema({}, { "set", "library" })));
    tools.array.push_back(tool("sed_cog_template_write", "Copy a COG template set's scripts, template rows, and notes into a project folder without overwriting conflicts (agent cog-template-write).",
        schema({ "set", "projectDir" }, { "set", "projectDir", "library", "operationId" })));
    tools.array.push_back(tool("sed_assistant_script", "Write red_goals.cog or red_cutscene.cog, the scripts the objectives and cutscene assistants place, to a fresh file (agent assistant-script).",
        schema({ "script", "output" }, { "script", "output", "operationId" })));
    auto campaign = schema({ "request" }, { "request" });
    campaign.set("additionalProperties", Json::makeBool(false));
    campaign.object.at("properties").set("request", sed_agent::campaignCheckSchema());
    tools.array.push_back(tool("sed_campaign_check", "Check declared state across episode branches and compare "
        "the captured input revisions with a previous audit (agent campaign-check).", std::move(campaign)));

    auto cogRun = schema({ "request" }, { "request" });
    cogRun.object.at("properties").set("request", sed_agent::cogRunRequestSchema());
    tools.array.push_back(tool("sed_cog_run", "Run COGs on a simulated clock against a stand-in world from a level, with timed activate/enter/cross/damage/message events; returns the event log and the things that moved (agent cog-run).",
        std::move(cogRun)));
    tools.array.push_back(tool("sed_mat_inspect",
        "Inspect stored MAT cel layout and retail mip notices (agent mat-inspect). "
        "For editing individual mips, see the optional Coda Prism kit in sed_schema {} (materialCompanion).",
        schema({ "path" }, { "path" })));
    tools.array.push_back(tool("sed_mat_export_png", "Export a MAT cel as a fresh PNG; cel and palette are optional (agent mat-export-png).",
        schema({ "path", "output" }, { "path", "output", "cel", "palette", "operationId" })));
    auto matCreate = schema({ "request", "output" }, { "request", "output", "operationId" });
    matCreate.object.at("properties").set("request", sed_agent::matCreateRequestSchema());
    tools.array.push_back(tool("sed_mat_create", "Create an indexed8 MAT with a CMP and optional color key, an opaque RGB565 MAT, or a 1-bit alpha-cutout ARGB1555 MAT (up to 2048x2048) from captured image cels (agent mat-create).",
        std::move(matCreate)));
    auto fogAuthor = schema({ "request" }, { "request", "output", "operationId" });
    fogAuthor.object.at("properties").set("request", sed_agent::fogAuthorRequestSchema());
    tools.array.push_back(tool("sed_fog_author", "Validate, scaffold, and evaluate OpenJedaii per-level depth fog (misc/fog.json, schemaVersion 1) with optional create-only JSON publication (agent fog-author).",
        std::move(fogAuthor)));
    auto jkgmPbr = schema({ "request" }, { "request", "output", "operationId" });
    jkgmPbr.object.at("properties").set("request", sed_agent::jkgmPbrRequestSchema());
    tools.array.push_back(tool("sed_jkgm_pbr", "Validate JKGM PBR metadata.json and OpenGL +Y normal maps, compute exact jkgm.cpp replaces_signatures MD5s, audit levels for Modern Graphics Phases 1-3, and scaffold 8-bit MAT+CMP PBR PNG packs (agent jkgm-pbr).",
        std::move(jkgmPbr)));
    auto cmpCreate = schema({ "request", "output" }, { "request", "output", "operationId" });
    cmpCreate.object.at("properties").set("request", sed_agent::cmpCreateRequestSchema());
    tools.array.push_back(tool("sed_cmp_create", "Create a fresh tinted colormap from a captured master CMP and an RGB tint (agent cmp-create).",
        std::move(cmpCreate)));
    auto cmpMasterCreate = schema({ "request", "output" }, { "request", "output", "operationId" });
    cmpMasterCreate.object.at("properties").set("request", sed_agent::cmpMasterCreateRequestSchema());
    tools.array.push_back(tool("sed_cmp_master_create", "Create a fresh level master colormap with new colours in the per-level palette slots (agent cmp-master-create).",
        std::move(cmpMasterCreate)));
    auto archiveCreate = schema({ "request", "output" }, { "request", "output", "operationId" });
    archiveCreate.object.at("properties").set("request", sed_agent::archiveCreateRequestSchema());
    tools.array.push_back(tool("sed_archive_create", "Create a fresh GOB from captured loose entries (agent archive-create).",
        std::move(archiveCreate)));
    auto modelImport = schema({ "request", "output" }, { "request", "output", "operationId" });
    modelImport.object.at("properties").set("request", sed_agent::modelImportRequestSchema());
    tools.array.push_back(tool("sed_model_import", "Import an explicitly captured source into a fresh 3DO (agent model-import).",
        std::move(modelImport)));
    tools.array.push_back(tool("sed_terrain_3do", "Build an explicit heightmap as a fresh 3DO (agent terrain-3do).",
        schema({ "request", "output" }, { "request", "output", "operationId" })));
    tools.array.push_back(tool("sed_key_inspect", "Inspect a KEY timeline, optionally against an explicit 3DO (agent key-inspect).",
        schema({ "path" }, { "path", "model" })));
    tools.array.push_back(tool("sed_key_plan", "Plan KEY edits without writing output (agent key-plan).",
        schema({ "path", "request" }, { "path", "request" })));
    tools.array.push_back(tool("sed_key_apply", "Publish reviewed KEY edits to a fresh output (agent key-apply).",
        schema({ "path", "request", "expectedOutputSha256", "output" }, { "path", "request", "expectedOutputSha256", "output", "operationId" })));
    tools.array.push_back(tool("sed_outcome", "Look up the journaled outcome of an operationId after an interrupted or uncertain write. Never replays the write.",
        schema({ "operationId" }, { "operationId" })));
    return tools;
}

// --- JSON-RPC over stdio -----------------------------------------------------

void writeMessage(const Json& message)
{
    std::cout << sed_agent::toJsonString(message) << "\n";
    std::cout.flush();
}

Json rpcResult(const Json& id, Json result)
{
    Json out = Json::makeObject();
    out.set("jsonrpc", Json::makeString("2.0"));
    out.set("id", id);
    out.set("result", std::move(result));
    return out;
}

Json rpcError(const Json& id, double code, const std::string& message)
{
    Json error = Json::makeObject();
    error.set("code", Json::makeNumber(code));
    error.set("message", Json::makeString(message));
    Json out = Json::makeObject();
    out.set("jsonrpc", Json::makeString("2.0"));
    out.set("id", id);
    out.set("error", std::move(error));
    return out;
}

bool handleMessage(const Json& message)
{
    if (!message.isObject()) return true;
    const Json* methodJson = message.find("method");
    if (!methodJson || methodJson->type != Json::Type::String) return true;
    const std::string method = methodJson->str;
    const bool isNotification = message.find("id") == nullptr;
    if (method.rfind("notifications/", 0) == 0) return true; // never answered
    Json id;
    if (const Json* v = message.find("id")) id = *v;

    if (method == "initialize")
    {
        Json result = Json::makeObject();
        result.set("protocolVersion", Json::makeString("2024-11-05"));
        Json capabilities = Json::makeObject();
        capabilities.set("tools", Json::makeObject());
        result.set("capabilities", std::move(capabilities));
        Json serverInfo = Json::makeObject();
        serverInfo.set("name", Json::makeString("sed-mcp"));
        serverInfo.set("version", Json::makeString("0.1.0"));
        result.set("serverInfo", std::move(serverInfo));
        result.set("instructions", Json::makeString(sed_agent::kMaterialCompanion));
        writeMessage(rpcResult(id, std::move(result)));
        return true;
    }
    if (method == "ping")
    {
        if (!isNotification) writeMessage(rpcResult(id, Json::makeObject()));
        return true;
    }
    if (method == "tools/list")
    {
        Json result = Json::makeObject();
        result.set("tools", toolCatalog());
        writeMessage(rpcResult(id, std::move(result)));
        return true;
    }
    if (method == "tools/call")
    {
        const Json* params = message.find("params");
        const Json* nameJson = params ? params->find("name") : nullptr;
        if (!nameJson || nameJson->type != Json::Type::String)
        {
            writeMessage(rpcError(id, -32602, "tools/call requires a string 'name'"));
            return true;
        }
        Json arguments = Json::makeObject();
        if (params)
            if (const Json* a = params->find("arguments")) arguments = *a;
        if (!arguments.isObject())
        {
            writeMessage(rpcError(id, -32602, "tools/call 'arguments' must be an object"));
            return true;
        }
        bool isError = false, known = true;
        Json payload;
        // A tool failure must become a tool error, never end the server.
        try
        {
            payload = callTool(nameJson->str, arguments, isError, known);
        }
        catch ( const NativePathUnavailable& )
        {
            isError = true;
            payload = nativePathUnavailablePayload();
        }
        catch ( const std::exception& e )
        {
            isError = true;
            payload = policyErrorPayload("internalError", std::string("tool failed: ") + e.what());
        }
        if (!known)
        {
            writeMessage(rpcError(id, -32602, "unknown tool '" + nameJson->str + "'"));
            return true;
        }
        writeMessage(rpcResult(id, textResult(std::move(payload), isError)));
        return true;
    }
    if (!isNotification)
        writeMessage(rpcError(id, -32601, "method not found: " + method));
    return true;
}

} // namespace

int main(int argc, char** argv)
{
    g_workspace = fs::current_path();
#ifdef _WIN32
    (void)argc;
    (void)argv;
    const auto wide = sed_agent::windowsArguments();
    if ( !wide )
    {
        std::cerr << "sed-mcp: cannot decode Windows command line\n";
        return 2;
    }
    const std::vector<fs::path> args(wide->begin() + 1, wide->end());
#else
    const std::vector<fs::path> args(argv + 1, argv + argc);
#endif
    for ( std::size_t i = 0; i < args.size(); ++i )
    {
        const auto& arg = args[i];
        if ( arg == "--workspace" || arg == "--resource-root" )
        {
            if ( ++i == args.size() )
            {
                std::cerr << "sed-mcp: " << sed_agent::pathForDiagnostic(arg) << " requires a value\n";
                return 2;
            }
            if ( arg == "--workspace" )
            {
                g_workspace = args[i];
            }
            else
            {
                g_resourceRoots.push_back(args[i]);
            }
        }
        else if (arg == "help" || arg == "--help" || arg == "-h")
        {
            Json out = Json::makeObject();
            out.set("ok", Json::makeBool(true));
            out.set("protocol", Json::makeString("mcp"));
            out.set("transport", Json::makeString("stdio JSON-RPC, newline-delimited"));
            out.set("usage", Json::makeString(
                "sed-mcp [--workspace <dir>] [--resource-root <dir>]..."));
            out.set("note", Json::makeString(
                "Thin MCP adapter over sed-agent/sed_core; no domain logic in this binary."));
            std::cout << sed_agent::toJsonString(out) << "\n";
            return 0;
        }
        else
        {
            std::cerr << "sed-mcp: unknown argument '" << sed_agent::pathForDiagnostic(arg) << "'\n";
            return 2;
        }
    }
    std::error_code ec;
    fs::create_directories(g_workspace, ec);
    g_workspace = normalizedAbsolute(g_workspace);
    for (auto& root : g_resourceRoots) root = normalizedAbsolute(root);

    std::string line;
    while (std::getline(std::cin, line))
    {
        if (line.size() > kMaxLineBytes)
        {
            writeMessage(rpcError(Json{}, -32600, "request exceeds the 1 MiB line cap"));
            continue;
        }
        if (line.empty()) continue;
        Json message;
        try { message = sed_agent::parseJson(line); }
        catch (const std::exception& e)
        {
            writeMessage(rpcError(Json{}, -32700, std::string("parse error: ") + e.what()));
            continue;
        }
        handleMessage(message);
    }
    return 0;
}




