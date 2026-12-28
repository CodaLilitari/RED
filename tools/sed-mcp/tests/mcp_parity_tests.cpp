// Real transport dispatch linked to the complete sed-agent/sed_core domain.
#define main sedMcpTransportMain
#include "../main.cpp"
#undef main

#include "../../../src/core/tests/assets/raven_bsp_fixture.hpp"
#include "sed/assets/cog_template_library.hpp"
#include "sed/assets/cmp.hpp"
#include "sed/assets/jkl.hpp"
#include "sed/assets/gob.hpp"
#include "sed/assets/mat_write.hpp"
#include "sed/assets/sed.hpp"
#include "sed/assets/sed_extensions.hpp"
#include "sed/values.hpp"

#include <chrono>
#include <cstring>
#include <utility>
#include <cstdint>
#include <set>
#include <regex>

namespace
{
int failures{};
void check(bool condition, const std::string& message)
{
    if ( !condition )
    {
        ++failures;
        std::cerr << "FAIL: " << message << '\n';
    }
}
Json object(const std::string& source) { return sed_agent::parseJson(source); }
std::string stringField(const Json& value, const char* key)
{
    const auto* field = value.find(key);
    return field && field->type == Json::Type::String ? field->str : "";
}
Json call(const std::string& name, const Json& arguments, bool expectedError = false)
{
    bool isError{}, known{};
    Json result = callTool(name, arguments, isError, known);
    check(known && isError == expectedError, name + " expected dispatch/error status: " + sed_agent::toJsonString(result));
    return result;
}
void writeFile(const fs::path& path, const std::string& bytes)
{
    fs::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary);
    out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    out.close();
    if ( !out ) throw std::runtime_error("cannot write parity fixture");
}
Json bound(const std::string& path)
{
    Json result = Json::makeObject();
    result.set("path", Json::makeString(path));
    result.set("sha256", Json::makeString(sed_agent::sha256Hex(sed_agent::readFileBytes(g_workspace / path))));
    return result;
}
Json args(const char* path = "level.jkl")
{
    Json result = Json::makeObject();
    result.set("path", Json::makeString(path));
    return result;
}
Json requestArgs(const char* path, Json request)
{
    Json result = args(path);
    result.set("request", std::move(request));
    return result;
}
void checkNativeOutputNames(const Json& reviewed);

void nativeModelParity()
{
    auto original = sed_agent::readFileBytes(NATIVE_RELAY_FIXTURE);
    const auto shared = original.find("0x00001 1 0 -1");
    original.replace(shared, std::string("0x00001 1").size(), "0x00001 0");
    const auto model = g_workspace / "shared.3do";
    writeFile(model, original);
    const Json inspect = call("sed_model_native_inspect", args("shared.3do"));
    const auto& rows = inspect.object.at("items").array;
    check(rows.size() == 4 && rows[2].object.at("affectedNodeCount").number == 2
        && rows[3].object.at("affectedNodeCount").number == 0, "raw source mesh ordinals retain shared instances and an orphan");
    auto request = object(R"({"schemaVersion":1,"profile":"classic2.1","operations":[{"op":"transformMesh","geoset":1,
        "sourceMesh":1,"scale":1.25,"translation":[0.125,-0.25,0.5],"radiusPolicy":"preserve"}]})");
    request.set("inputSha256", inspect.object.at("inputSha256"));
    auto mcpArgs = requestArgs("shared.3do", request);
    const auto requestPath = g_workspace / "mesh-edit.json";
    writeFile(requestPath, sed_agent::toJsonString(request));
    const auto cliPlan = sed_agent::runCommand("model-native-plan", { model.string(), requestPath.string() });
    const auto mcpPlan = call("sed_model_native_plan", mcpArgs);
    check(sed_agent::toJsonString(mcpPlan) == sed_agent::toJsonString(cliPlan), "MCP and CLI transform plans agree byte for byte");
    const auto& change = mcpPlan.object.at("operations").array.front();
    check(change.object.at("affectedNodeCount").number == 0 && change.object.at("authoredRadius").number == 0.1
        && change.object.at("beforeBounds").object.at("min").array[2].number == 0
        && change.object.at("afterBounds").object.at("min").array[2].number == 0.5
        && change.object.at("changedComponents").number == 9 && change.object.at("changedPositionRows").number == 3,
        "orphan transform receipt exposes stored changes and retained mesh radius");
    mcpArgs.set("expectedRequestSha256", cliPlan.object.at("requestSha256"));
    mcpArgs.set("expectedOutputSha256", cliPlan.object.at("outputSha256"));
    mcpArgs.set("output", Json::makeString("orphan-new.3do"));
    auto invalidId = mcpArgs;
    invalidId.set("operationId", Json::makeString(std::string("bad\xff", 4)));
    const auto refusal = call("sed_model_native_apply", invalidId, true);
    check(stringField(refusal, "code") == "invalidArguments" && !fs::exists(g_workspace / "orphan-new.3do"),
        "native journal refuses an operation ID that could not be returned as JSON");
    (void)call("sed_model_native_apply", mcpArgs);
    checkNativeOutputNames(mcpArgs);
    auto expected = original;
    const auto start = expected.rfind("VERTICES 3\n0: 0.000000");
    expected.replace(start, expected.find("TEXTURE VERTICES", start) - start,
        "VERTICES 3\n0: 0.125 -0.25 0.5 1.000000\n1: 0.1625 -0.25 0.5 1.000000\n"
        "2: 0.125 -0.2125 0.5 1.000000\n");
    check(sed_agent::readFileBytes(g_workspace / "orphan-new.3do") == expected && sed_agent::readFileBytes(model) == original,
        "MCP publishes exact mesh-local XYZ tokens and preserves all unrelated source bytes");
}

void joJaRoutes()
{
    const auto bytes = sed::tests::makeRavenBspFixture(false);
    writeFile(g_workspace / "scene.bsp", { reinterpret_cast<const char*>(bytes.data()), bytes.size() });
    auto inspected = call("sed_jo_ja_inspect", args("scene.bsp"));
    check(stringField(inspected, "sourceSha256") == stringField(bound("scene.bsp"), "sha256"),
        "JO/JA inspect hashes the admitted BSP");
    sed::tests::raven_fixture::Fixture lit;
    lit.lumps[14].resize(128 * 128 * 3);
    sed::tests::raven_fixture::write32(lit.lumps[13], 36, 0);
    const auto litBytes = lit.bytes();
    writeFile(g_workspace / "lightmap.bsp", {reinterpret_cast<const char*>(litBytes.data()), litBytes.size()});
    auto lightmapArgs = args("lightmap.bsp");
    lightmapArgs.set("sourceLightmap", object(R"({"surface":0,"patchSubdivisions":3})"));
    const auto lightmap = call("sed_jo_ja_inspect", lightmapArgs);
    const auto cliInspect = sed_agent::runCommand("jo-ja-inspect",
        {(g_workspace / "lightmap.bsp").string(), "--lightmap", "0", "3"});
    check(sed_agent::toJsonString(lightmap.object.at("sourceLightmap")) ==
              sed_agent::toJsonString(cliInspect.object.at("sourceLightmap")) &&
              lightmap.object.at("sourceLightmap").object.at("sampleCount").number == 28 &&
              stringField(lightmap, "sourceSha256") == stringField(bound("lightmap.bsp"), "sha256"),
          "MCP and CLI inspect the same lightmap selection and source revision");
    auto mixed = lightmapArgs;
    auto rankArgs = args("lightmap.bsp");
    rankArgs.set("sourceLightmapRanking", object(R"({"top":8,"patchSubdivisions":3})"));
    const auto ranking = call("sed_jo_ja_inspect", rankArgs);
    const auto cliRanking = sed_agent::runCommand("jo-ja-inspect",
        {(g_workspace / "lightmap.bsp").string(), "--lightmap-rank", "8", "3"});
    check(sed_agent::toJsonString(ranking.object.at("sourceLightmapRanking")) ==
              sed_agent::toJsonString(cliRanking.object.at("sourceLightmapRanking")), "MCP map ranking matches CLI");
    mixed.set("brush", Json::makeNumber(0));
    check(stringField(call("sed_jo_ja_inspect", mixed, true), "code") == "invalidArguments",
          "MCP rejects competing lightmap and collision selectors");
    lightmapArgs.object.at("sourceLightmap").set("unknown", Json::makeBool(true));
    check(stringField(call("sed_jo_ja_inspect", lightmapArgs, true), "code") == "invalidArguments",
          "MCP rejects unknown lightmap fields");
    Json request = Json::makeObject();
    request.set("sourceProfile", Json::makeString("jo-mp"));
    request.set("worldModelRenderPass", Json::makeString("ordinaryThing"));
    request.set("source", bound("scene.bsp"));
    request.set("allowPlaceholders", Json::makeBool(true));
    Json wrap = Json::makeObject();
    wrap.set("request", request);
    const auto plan = call("sed_jo_ja_plan", wrap);
    check(stringField(plan, "sourceProfile") == "jo-mp", "MCP preserves the selected source multiplayer profile");
    check(stringField(plan, "worldModelRenderPass") == "ordinaryThing",
          "MCP plans and publishes the selected JK world model render pass");
    check(!fs::exists(g_workspace / "scene.gob"), "JO/JA plan publishes no archive");
    wrap.set("output", Json::makeString("scene.gob"));
    wrap.set("expectedOutputSha256", Json::makeString(stringField(plan, "outputSha256")));
    wrap.set("expectedManifestSha256", Json::makeString(stringField(plan, "manifestSha256")));
    wrap.set("operationId", Json::makeString("jo-ja-parity"));
    call("sed_jo_ja_apply", wrap);
    const auto replay = call("sed_jo_ja_apply", wrap);
    check(replay.find("journaled") && replay.find("journaled")->boolean
        && sed_agent::sha256Hex(sed_agent::readFileBytes(g_workspace / "scene.gob")) == stringField(plan, "outputSha256"),
        "JO/JA replay returns the journaled outcome and preserves the archive");
    wrap.set("expectedManifestSha256", Json::makeString(std::string(64, '0')));
    auto collision = call("sed_jo_ja_apply", wrap, true);
    check(stringField(collision, "errorCode") == "operationIdConflict", "MCP operation identity binds the reviewed manifest hash");

    const auto rooms = sed::tests::makeRavenBspRoomsFixture(true);
    writeFile(g_workspace / "rooms.bsp", { reinterpret_cast<const char*>(rooms.data()), rooms.size() });
    const auto visibility = object(R"({"viewCluster":0})");
    auto sourceArgs = args("rooms.bsp");
    sourceArgs.set("sourceVisibility", visibility);
    const auto sourceInfo = call("sed_jo_ja_inspect", sourceArgs);
    check(sourceInfo.object.at("sourceVisibility").object.at("surfaces").array.at(1).object.at("state").str == "outside-pvs",
          "MCP passes the source PVS inspection through its workspace policy");
    request.set("sourceVisibility", visibility);
    request.set("source", bound("rooms.bsp"));
    request.set("geometryMode", Json::makeString("hybrid-sectors"));
    request.set("trianglesPerModel", Json::makeNumber(400));
    Json hybrid = Json::makeObject();
    hybrid.set("request", request);
    const auto plannedRooms = call("sed_jo_ja_plan", hybrid);
    check(plannedRooms.object.at("sourceVisibility").object.at("rowUsable").boolean,
          "MCP hybrid plan returns the same generated-target visibility evidence");
    check(stringField(plannedRooms, "geometryMode") == "hybrid-sectors"
            && plannedRooms.object.at("sectors").number == 2 && plannedRooms.object.at("portalPairs").number > 0,
        "MCP passes hybrid geometry options and returns the native rooms and portals");
}

const Json* property(const Json& tools, const std::string& tool, const char* key)
{
    for ( const auto& entry : tools.array )
    {
        if ( stringField(entry, "name") != tool ) continue;
        const auto* schema = entry.find("inputSchema");
        const auto* props = schema ? schema->find("properties") : nullptr;
        return props ? props->find(key) : nullptr;
    }
    return nullptr;
}
void checkNativeOutputNames(const Json& reviewed)
{
    const auto catalog = toolCatalog();
    const auto* outputSchema = property(catalog, "sed_model_native_apply", "output");
    if ( !outputSchema )
    {
        check(false, "native apply advertises an output schema");
        return;
    }
    const std::regex pattern(outputSchema->object.at("pattern").str);
    fs::create_directory(g_workspace / "subdir");
    fs::create_directory(g_workspace / "backslash-dir");
    for ( const auto& [name, admitted] : { std::pair{ ".3do", false }, std::pair{ "subdir/.3do", false },
            std::pair{ ".edited.3do", true }, std::pair{ "asset.3DO", true },
            std::pair{ R"(backslash-dir\.3do)", fs::path::preferred_separator != '\\' } } )
    {
        check(std::regex_search(name, pattern) == admitted, std::string("native output schema basename: ") + name);
        auto args = reviewed;
        args.set("output", Json::makeString(name));
        const auto result = call("sed_model_native_apply", args, !admitted);
        check(fs::is_regular_file(g_workspace / name) == admitted &&
                (admitted || stringField(result, "code") == "modelNativeInvalidRequest"),
            std::string("native output publication basename: ") + name);
    }
}

void campaignRoutes(const fs::path& outside)
{
    writeFile(g_workspace / "episode.jk", "\"Example\"\nTYPE 1\nSEQ 1\n10: 0 1 LEVEL room.jkl 0 0 -1 -1\nEND\n");
    writeFile(g_workspace / "room.jkl", "original synthetic export");
    Json args = object(R"({"request":{"schemaVersion":1,"episode":{"path":"episode.jk"},
        "inputs":[{"id":"room","path":"room.jkl"}],
        "sequences":[{"line":10,"input":"room","entry":{},"exits":{}}]}})");
    const auto report = call("sed_campaign_check", args);
    check(report.find("inputsComplete") && report.find("inputsComplete")->boolean,
        "campaign check reads the episode and its declared relative inputs");
    for ( const char* key : {"schemaVersion", "entry"} )
    {
        auto rounded = args;
        auto& request = rounded.object.at("request");
        if ( std::string_view(key) == "schemaVersion" )
        {
            request.set(key, object("1.0000000000000001"));
        }
        else
        {
            request.object.at("sequences").array.front().set(key, object(R"({"score":4503599627370496.25})"));
        }
        check(stringField(call("sed_campaign_check", rounded, true), "code") == "campaignContractInvalid",
            "campaign MCP rejects exact decimal fractions before staging its request");
    }
    auto exact = args;
    exact.object.at("request").object.at("sequences").array.front().set("entry", object(R"({"score":120e-1})"));
    check(call("sed_campaign_check", exact).find("sequences") != nullptr,
        "campaign MCP accepts an exact integer written with a negative exponent");
    const auto baseline = sed_agent::toJsonString(report);
    writeFile(g_workspace / "campaign-baseline.json", baseline);
    auto& request = args.object.at("request");
    request.set("baseline", bound("campaign-baseline.json"));
    const auto current = call("sed_campaign_check", args);
    check(current.find("sequences") && stringField(current.object.at("sequences").array.at(0), "freshness") == "current",
        "MCP admits the hash-bound baseline and returns its comparison");
    for ( const char* key : {"episode", "inputs", "baseline"} )
    {
        auto escaped = args;
        auto& descriptor = escaped.object.at("request").object.at(key);
        auto& file = descriptor.isObject() ? descriptor : descriptor.array.front();
        file.set("path", Json::makeString(sed_agent::pathToUtf8(outside / "outside.dat")));
        check(stringField(call("sed_campaign_check", escaped, true), "code") == "outsideWorkspace",
            "each nested campaign filesystem path is admitted before use");
    }
    auto missing = args;
    const auto missingName = sed_agent::pathToUtf8(fs::path(u8"missing-\u00e9pisode.jk"));
    missing.object.at("request").object.at("episode").set("path", Json::makeString(missingName));
    const auto absent = call("sed_campaign_check", missing, true);
    const auto diagnostic = stringField(absent, "error");
    check(sed_agent::isValidJsonUtf8(diagnostic) && diagnostic.find(missingName) != std::string::npos,
        "a missing non-ASCII episode retains its UTF-8 name in the error receipt");

    auto extra = args;
    extra.set("path", Json::makeString("unrelated.jkl"));
    check(stringField(call("sed_campaign_check", extra, true), "code") == "invalidArguments",
        "the read-only campaign route takes only the request");
    const auto external = outside / "room.jkl";
    writeFile(external, "original synthetic export");
    g_resourceRoots.push_back(outside);
    request.object.at("inputs").array.front().set("path", Json::makeString(sed_agent::pathToUtf8(external)));
    const auto admitted = call("sed_campaign_check", args);
    check(admitted.find("sequences") && stringField(admitted.object.at("sequences").array.at(0), "freshness") == "current",
        "an explicitly admitted resource root with identical named bytes reproduces the receipt");
    g_resourceRoots.pop_back();
}

void catalogAndDiscovery()
{
    const std::set<std::string> expected{
        "sed_discover", "sed_schema", "sed_inspect", "sed_statistics", "sed_level_metrics", "sed_craft_audit", "sed_player_view_audit", "sed_ride_audit", "sed_fog_check", "sed_fog_profile",
        "sed_coop_audit", "sed_mp_flow_audit", "sed_openjkdf2_verify_plan", "sed_model_lint",
        "sed_uv_align_edge", "sed_carve_polygon", "sed_hollow_block", "sed_split_oversized_faces",
        "sed_light_loss_cuts", "sed_cog_wiring_graph", "sed_template_provenance", "sed_mat_convert_16bit", "sed_export_floorplan",
        "sed_thing_resize", "sed_surface_stamp_decal", "sed_bake_lightmap_mat", "sed_arch_bake", "sed_terrain_bake_atlas",
        "sed_destructible_wall", "sed_slash_grate", "sed_conveyor", "sed_wind_tunnel", "sed_hazard_sector", "sed_teleporter",
        "sed_preset_capture", "sed_preset_mount",
        "sed_spline_corridor", "sed_bevel", "sed_cleave_beam", "sed_cut_sector_stairs",
        "sed_water_fill", "sed_model_topology_op", "sed_simplify_wall_patches",
        "sed_surface_shell_op", "sed_uv_stitch_chain", "sed_uv_transfer_congruent", "sed_model_uv_project",
        "sed_scatter_things", "sed_thing_align_surface", "sed_array_sectors", "sed_parity_sector_op",
        "sed_merge_static_things", "sed_audit_runtime_headroom", "sed_prepare_dynamic_rgb", "sed_compile_lighting_states",
        "sed_mission_script_assistant", "sed_retail_portal_hygiene",
        "sed_model_articulation_op", "sed_sky_panorama_op", "sed_gameplay_sight_jump", "sed_par_audio_op",
        "sed_level_structural_diff", "sed_export_level_glb",
        "sed_engine_budget_audit", "sed_jkweb_bundle",
        "sed_lower_split_cogs", "sed_play_from_here", "sed_cog_trace_parse", "sed_model_dissolve",
        "sed_model_transplant_hierarchy", "sed_mat_recipe_compile", "sed_mat_batch_cmp", "sed_mat_fullbright", "sed_terrain_3do_tiles",
        "sed_cutscene_dialogue_script",
        "sed_query", "sed_select", "sed_diagnose",
        "sed_workbench_query", "sed_map_requirements", "sed_arch_validate", "sed_plan", "sed_apply", "sed_new", "sed_convert", "sed_archive",
        "sed_campaign_check", "sed_archive_create", "sed_dependencies", "sed_package_plan", "sed_package_apply", "sed_snapshot", "sed_overview", "sed_bindings",
        "sed_cog_links", "sed_cog_check", "sed_cog_compile", "sed_cog_run", "sed_cog_templates", "sed_cog_template_write",
        "sed_mots_bake_delta", "sed_mots_jk_light", "sed_model_arch_bake", "sed_item_placement_check", "sed_projectile_audit",
        "sed_assistant_check", "sed_assistant_script", "sed_model_hierarchy", "sed_model_hierarchy_edit", "sed_key_from_model", "sed_prefab_capture", "sed_export_dxf", "sed_export_sectors_model", "sed_model_clip_sectors", "sed_dxf_inspect", "sed_dxf_import", "sed_mat_inspect",
        "sed_mat_export_png", "sed_mat_create", "sed_cmp_create", "sed_cmp_master_create", "sed_model_import", "sed_terrain_3do", "sed_model_lighting_inspect",
        "sed_model_lighting_plan", "sed_model_lighting_apply", "sed_model_native_inspect", "sed_model_native_plan", "sed_model_native_apply", "sed_model_collision_compare", "sed_key_inspect", "sed_key_plan", "sed_key_apply",
        "sed_jo_ja_inspect", "sed_jo_ja_plan", "sed_jo_ja_apply",
        "sed_launch_plan", "sed_native_inspect", "sed_outcome",
        "sed_fog_author", "sed_jkgm_pbr"
    };
    const auto catalog = toolCatalog();
    std::set<std::string> actual;
    for ( const auto& entry : catalog.array ) actual.insert(stringField(entry, "name"));
    check(catalog.array.size() == expected.size() && actual == expected, "catalog has exactly the documented named routes");
    for ( const auto& name : expected )
    {
        bool error{}, known{};
        (void)callTool(name, Json::makeObject(), error, known);
        check(known, name + " is implemented, not merely advertised");
    }
    bool error{}, known{};
    (void)callTool("sed_exec", object(R"({"command":"inspect","argv":[]})"), error, known);
    check(!known && error, "arbitrary CLI execution has no route");
    const auto inventory = call("sed_discover", Json::makeObject());
    check(inventory.find("commands") != nullptr, "path-free discovery returns command inventory");
    const auto* preview = inventory.find("semanticPreview");
    check(preview && preview->isObject() && stringField(*preview, "coverage") == "level-model-v1",
        "MCP discovery advertises the shared semantic preview scope");
    for ( const char* topic : { "commands", "patch", "setVertexPosition", "bakeThingArchitecture", "bake-lightmap-mat", "arch-bake", "package-plan", "package-apply", "mat-create", "cmp-create", "cmp-master-create",
             "model-import", "archive-create", "snapshot", "overview", "buildStairs", "buildSwitchbackStairs",
             "fog-author", "jkgm-pbr" } )
    {
        Json argument = Json::makeObject(); argument.set("topic", Json::makeString(topic));
        const auto discovered = call("sed_schema", argument);
        check(sed_agent::toJsonString(discovered) == sed_agent::toJsonString(sed_agent::runCommand("schema", { topic })),
            std::string("focused schema is the domain schema: ") + topic);
    }
    const auto bad = call("sed_schema", object(R"({"topic":"unknown-operation"})"), true);
    check(stringField(bad, "code") == "schemaTopicUnknown" && bad.find("exitCode"), "unknown topic retains domain code and exit");
    (void)call("sed_discover", object(R"({"path":"level.jkl","topic":"patch"})"), true);
    (void)call("sed_schema", args(), true);
    const auto typed = call("sed_schema", object(R"({"topic":"patch"})"));
    for ( const char* name : { "sed_plan", "sed_apply" } )
    {
        const auto* patch = property(catalog, name, "request");
        check(patch && sed_agent::toJsonString(*patch) == sed_agent::toJsonString(typed), std::string(name) + " embeds shared typed patch schema");
    }
    const auto querySchema = sed_agent::runCommand("schema", { "model-native-inspect" });
    const auto* nativeQuery = property(catalog, "sed_model_native_inspect", "query");
    check(nativeQuery && sed_agent::toJsonString(*nativeQuery) == sed_agent::toJsonString(querySchema),
        "native inspect query schema matches the CLI");
    const auto matCreate = call("sed_schema", object(R"({"topic":"mat-create"})"));
    const auto matDiscover = call("sed_discover", object(R"({"topic":"mat-create"})"));
    const auto* matRequest = property(catalog, "sed_mat_create", "request");
    check(matRequest && sed_agent::toJsonString(*matRequest) == sed_agent::toJsonString(matCreate),
        "MAT creation embeds the exact focused request schema");
    check(sed_agent::toJsonString(matDiscover) == sed_agent::toJsonString(matCreate),
        "path-free MAT schema discovery agrees across MCP discovery routes");
    for ( const auto& [topic, toolName] : { std::pair{ "model-import", "sed_model_import" },
             std::pair{ "model-native", "sed_model_native_plan" }, std::pair{ "model-native", "sed_model_native_apply" },
             std::pair{ "campaign-check", "sed_campaign_check" }, std::pair{ "cmp-create", "sed_cmp_create" }, std::pair{ "cmp-master-create", "sed_cmp_master_create" },
             std::pair{ "archive-create", "sed_archive_create" }, std::pair{ "snapshot", "sed_snapshot" },
             std::pair{ "overview", "sed_overview" }, std::pair{ "jo-ja-plan", "sed_jo_ja_plan" },
             std::pair{ "jo-ja-apply", "sed_jo_ja_apply" },
             std::pair{ "engine-budget-audit", "sed_engine_budget_audit" },
             std::pair{ "jkweb-bundle", "sed_jkweb_bundle" },
             std::pair{ "fog-author", "sed_fog_author" }, std::pair{ "jkgm-pbr", "sed_jkgm_pbr" } } )
    {
        Json argument = Json::makeObject(); argument.set("topic", Json::makeString(topic));
        const auto focused = call("sed_schema", argument);
        const auto* embedded = property(catalog, toolName, "request");
        check(embedded && sed_agent::toJsonString(*embedded) == sed_agent::toJsonString(focused),
            std::string(toolName) + " embeds the exact focused request schema");
        check(sed_agent::toJsonString(call("sed_discover", argument)) == sed_agent::toJsonString(focused),
            std::string("path-free discovery agrees across MCP routes: ") + topic);
    }
    const auto package = call("sed_schema", object(R"({"topic":"package-plan"})"));
    check(sed_agent::toJsonString(package)
        == sed_agent::toJsonString(call("sed_discover", object(R"({"topic":"package-apply"})"))),
        "both discovery routes expose the shared package request");
    for ( const char* name : { "sed_package_plan", "sed_package_apply" } )
    {
        const auto* request = property(catalog, name, "request");
        check(request && sed_agent::toJsonString(*request) == sed_agent::toJsonString(package),
            std::string(name) + " embeds the exact focused package request schema");
    }
    const auto* height = property(catalog, "sed_dxf_import", "height");
    const auto* cel = property(catalog, "sed_mat_export_png", "cel");
    const auto* strict = property(catalog, "sed_cog_check", "strict");
    check(height && stringField(*height, "type") == "number", "DXF height schema is numeric");
    check(cel && stringField(*cel, "type") == "integer", "MAT cel schema is integral");
    check(strict && stringField(*strict, "type") == "boolean", "COG strict schema is boolean");
}

void stairWalkabilityRoutes()
{
    const auto original = sed_agent::readFileBytes(g_workspace / "level.jkl");
    Json patch = object(R"({"schemaVersion":1,"operations":[{"op":"buildStairs","origin":[10,0,0],"direction":"+x","width":0.5,"run":0.1,"rise":0.0625,"headroom":0.5,"steps":9,"walkability":{"maxStepRise":0.03125}}]})");
    patch.set("inputSha256", Json::makeString(sed_agent::sha256Hex(original)));
    Json arguments = requestArgs("level.jkl", patch);
    const auto planned = call("sed_plan", arguments);
    const auto* reports = planned.find("stairWalkabilityReports");
    check(reports && reports->array.size() == 1, "MCP plan forwards the shared stair advisory");
    if ( !reports )
    {
        return;
    }
    writeFile(g_workspace / "stair-patch.json", sed_agent::toJsonString(patch));
    const auto direct = sed_agent::runCommand("plan",
        { (g_workspace / "level.jkl").string(), (g_workspace / "stair-patch.json").string() });
    const auto* directReports = direct.find("stairWalkabilityReports");
    check(directReports && sed_agent::toJsonString(*directReports) == sed_agent::toJsonString(*reports),
        "MCP retains exact shared-domain advisory content");
    arguments.set("output", Json::makeString("stair-advisory.jkl"));
    arguments.set("expectedOutputSha256", Json::makeString(stringField(planned, "outputSha256")));
    arguments.set("operationId", Json::makeString("stair-advisory-apply"));
    const auto applied = call("sed_apply", arguments);
    const auto* appliedReports = applied.find("stairWalkabilityReports");
    check(appliedReports && sed_agent::toJsonString(*appliedReports) == sed_agent::toJsonString(*reports),
        "MCP apply returns the same non-blocking report");
    const auto replayed = call("sed_apply", arguments);
    const auto* replayedReports = replayed.find("stairWalkabilityReports");
    check(replayedReports && replayed.find("journaled") && replayed.find("journaled")->boolean
        && sed_agent::toJsonString(*replayedReports) == sed_agent::toJsonString(*reports),
        "journal replay preserves the original stair advisory");
    Json changed = arguments;
    changed.object.at("request").object.at("operations").array[0].object.at("walkability")
        .set("maxStepRise", Json::makeNumber(0.125));
    check(stringField(call("sed_apply", changed, true), "code") == "operationIdConflict",
        "changed advisory configuration still conflicts under an existing operation ID");
    check(sed_agent::readFileBytes(g_workspace / "level.jkl") == original, "MCP advisory preserves source bytes");
    const auto catalog = toolCatalog();
    const auto* requestSchema = property(catalog, "sed_plan", "request");
    check(requestSchema && sed_agent::toJsonString(*requestSchema).find("maxStepRise") != std::string::npos,
        "MCP catalog exposes the optional stair policy through shared patch schema");
}

void semanticPreviewRoutes()
{
    const auto sourceBytes = sed_agent::readFileBytes(g_workspace / "level.jkl");
    Json patch = object(R"({"schemaVersion":1,"operations":[{"op":"setLevelHeader","gravity":6}]})");
    patch.set("inputSha256", Json::makeString(sed_agent::sha256Hex(sourceBytes)));
    Json arguments = requestArgs("level.jkl", patch);
    const auto planned = call("sed_plan", arguments);
    const auto* preview = planned.find("semanticPreview");
    check(preview && preview->isObject(), "MCP plan returns semantic preview");
    if ( !preview || !preview->isObject() ) return;
    check(stringField(*preview, "inputSha256") == sed_agent::sha256Hex(sourceBytes)
        && stringField(*preview, "outputSha256") == stringField(planned, "outputSha256"),
        "MCP preview binds the actual source and reviewed output bytes");
    writeFile(g_workspace / "semantic-patch.json", sed_agent::toJsonString(patch));
    const auto direct = sed_agent::runCommand("plan",
        { (g_workspace / "level.jkl").string(), (g_workspace / "semantic-patch.json").string() });
    const auto* directPreview = direct.find("semanticPreview");
    check(directPreview && sed_agent::toJsonString(*directPreview) == sed_agent::toJsonString(*preview),
        "MCP plan preserves both exact domain comparison views");
    arguments.set("output", Json::makeString("semantic-edited.jkl"));
    arguments.set("expectedOutputSha256", Json::makeString(stringField(planned, "outputSha256")));
    arguments.set("operationId", Json::makeString("semantic-apply"));
    const auto applied = call("sed_apply", arguments);
    const auto* appliedPreview = applied.find("semanticPreview");
    check(appliedPreview && sed_agent::toJsonString(*appliedPreview) == sed_agent::toJsonString(*preview),
        "MCP apply returns the preview reviewed by plan");
    const auto outputBytes = sed_agent::readFileBytes(g_workspace / "semantic-edited.jkl");
    check(sed_agent::sha256Hex(outputBytes) == stringField(planned, "outputSha256"),
        "MCP apply publishes the exact preview-bound bytes");
    const auto recorded = lookupOperation("semantic-apply");
    check(recorded.state == "completed" && recorded.fingerprint == fingerprintOf("sed_apply", arguments),
        "semantic receipt is journaled under the original relative arguments");
    const auto replayed = call("sed_apply", arguments);
    const auto* replayedPreview = replayed.find("semanticPreview");
    check(replayed.find("journaled") && replayed.find("journaled")->boolean
        && replayedPreview && sed_agent::toJsonString(*replayedPreview) == sed_agent::toJsonString(*preview),
        "completed operation replays its original semantic receipt");
    check(sed_agent::readFileBytes(g_workspace / "semantic-edited.jkl") == outputBytes
        && sed_agent::readFileBytes(g_workspace / "level.jkl") == sourceBytes,
        "semantic receipt replay preserves output and source bytes");

    Json legacyArguments = arguments;
    legacyArguments.set("operationId", Json::makeString("semantic-legacy"));
    Json legacyResult = object(R"({"ok":true,"legacy":true})");
    appendJournal("semantic-legacy", "sed_apply", "completed",
        fingerprintOf("sed_apply", legacyArguments), &legacyResult);
    const auto legacy = call("sed_apply", legacyArguments);
    check(legacy.find("legacy") && !legacy.find("semanticPreview") && legacy.find("journaled"),
        "older completed receipts are replayed without inventing a new preview");
}
void cogLinkRoutes(const fs::path& outside)
{
    const std::string level = "SECTION: COGS\nWorld cogs 32\n0: relay.cog 0\nEND\n";
    const std::string archive = sed::assets::buildGobBytes({ { "cog/relay.cog", "symbols\ncog peer\nend\n" } });
    writeFile(g_workspace / "audit.jkl", level);
    writeFile(g_workspace / "audit.gob", archive);
    Json request = object(R"({"schemaVersion":1,"resourceArchives":[]})");
    request.set("inputSha256", Json::makeString(sed_agent::sha256Hex(level)));
    request.object.at("resourceArchives").array.push_back(bound("audit.gob"));
    auto arguments = requestArgs("audit.jkl", request);
    const auto receipt = call("sed_cog_links", arguments);
    check(stringField(receipt, "command") == "cog-links" && receipt.find("resolvedReferences")
        && receipt.find("resolvedReferences")->number == 1, "MCP reports a self-bound placed COG");
    request.object.at("resourceArchives").array.front().set("path", Json::makeString((g_workspace / "audit.gob").string()));
    writeFile(g_workspace / "audit.json", sed_agent::toJsonString(request));
    const auto direct = sed_agent::runCommand("cog-links", { (g_workspace / "audit.jkl").string(),
        (g_workspace / "audit.json").string() });
    check(sed_agent::toJsonString(receipt) == sed_agent::toJsonString(direct), "MCP and domain audit receipts are identical");
    const auto catalog = toolCatalog();
    const auto* schema = property(catalog, "sed_cog_links", "request");
    check(schema && sed_agent::toJsonString(*schema) == sed_agent::toJsonString(sed_agent::runCommand("schema", { "cog-links" })),
        "MCP advertises the CLI audit schema");
    auto extra = arguments;
    extra.set("output", Json::makeString("unused.jkl"));
    check(stringField(call("sed_cog_links", extra, true), "code") == "invalidArguments", "COG audit accepts no output");
    for (const auto* field : { "schemaVersion", "offset", "limit" })
    {
        auto fractional = arguments;
        fractional.object.at("request").set(field, sed_agent::parseJson("1.0000000000000001"));
        check(stringField(call("sed_cog_links", fractional, true), "code") == "cogLinksInvalidRequest",
            std::string("MCP validates exact ") + field + " before serializing its staged request");
    }
    const fs::path unicodeDir = fs::path(u8"mission-\u6F22");
    const auto levelPath = unicodeDir / u8"carte-\u03A9.jkl";
    const auto archivePath = unicodeDir / u8"stock-\u00E9.gob";
    const auto requestPath = g_workspace / unicodeDir / u8"audit-\u00E9.json";
    writeFile(g_workspace / levelPath, level);
    writeFile(g_workspace / archivePath, archive);
    auto unicodeRequest = arguments.object.at("request");
    unicodeRequest.object.at("resourceArchives").array.front().set("path", Json::makeString(sed_agent::pathToUtf8(archivePath)));
    const auto sourceText = sed_agent::pathToUtf8(levelPath);
    const auto unicodeMcp = call("sed_cog_links", requestArgs(sourceText.c_str(), unicodeRequest));
    unicodeRequest.object.at("resourceArchives").array.front().set("path",
        Json::makeString(sed_agent::pathToUtf8(g_workspace / archivePath)));
    writeFile(requestPath, sed_agent::toJsonString(unicodeRequest));
    const auto unicodeDomain = sed_agent::runCommand("cog-links", { sed_agent::pathToUtf8(g_workspace / levelPath),
        sed_agent::pathToUtf8(requestPath) });
    check(sed_agent::toJsonString(unicodeMcp) == sed_agent::toJsonString(receipt)
        && sed_agent::toJsonString(unicodeDomain) == sed_agent::toJsonString(receipt),
        "UTF-8 level, archive and request paths preserve the bound COG audit receipt");
    const auto modelBytes = sed_agent::readFileBytes(NATIVE_RELAY_FIXTURE);
    writeFile(g_workspace / "renamed-model.jkl", modelBytes);
    auto foreignRequest = arguments.object.at("request");
    foreignRequest.set("inputSha256", Json::makeString(sed_agent::sha256Hex(modelBytes)));
    const auto foreign = call("sed_cog_links", requestArgs("renamed-model.jkl", foreignRequest), true);
    check(sed_agent::toJsonString(foreign).find("no level identity") != std::string::npos
        && sed_agent::readFileBytes(g_workspace / "renamed-model.jkl") == modelBytes,
        "MCP refuses an actual 3DO renamed to .jkl without changing its bytes");
    const std::string ndy = "SECTION: HEADER\nVERSION 3\nEND\n" + level;
    writeFile(g_workspace / "mission.ndy", ndy);
    const auto digest = sed_agent::sha256Hex(ndy);
    auto indyRequest = arguments.object.at("request");
    indyRequest.set("inputSha256", Json::makeString(digest));
    auto expected = receipt;
    expected.set("inputSha256", Json::makeString(digest));
    const auto indy = call("sed_cog_links", requestArgs("mission.ndy", indyRequest));
    check(sed_agent::toJsonString(indy) == sed_agent::toJsonString(expected)
        && sed_agent::readFileBytes(g_workspace / "mission.ndy") == ndy,
        "MCP audits matching Indy placements and preserves the NDY");
    writeFile(g_workspace / "missing-value.gob",
        sed::assets::buildGobBytes({ { "cog/relay.cog", "symbols\ncog peer mask\nend\n" } }));
    auto malformed = indyRequest;
    malformed.object.at("resourceArchives").array.front() = bound("missing-value.gob");
    const auto partial = call("sed_cog_links", requestArgs("mission.ndy", malformed));
    const auto* records = partial.find("items");
    const auto* issue = records && records->array.size() == 1 ? records->array[0].find("schemaIssue") : nullptr;
    check(issue && stringField(*issue, "code") == "unknownModifier" && issue->find("line")
        && issue->find("line")->number == 2 && issue->find("total") && issue->find("total")->number == 1,
        "MCP explains an incomplete script without returning inferred references");
    const std::string positions =
        "symbols\ncog peer\nint PEER local\nmessage startup\nend\ncode\nstartup: return;\nend\n";
    writeFile(g_workspace / "positions.gob", sed::assets::buildGobBytes({ { "cog/relay.cog", positions } }));
    auto positional = indyRequest;
    positional.object.at("resourceArchives").array.front() = bound("positions.gob");
    const auto ordered = call("sed_cog_links", requestArgs("mission.ndy", positional));
    check(ordered.find("positionalOnlyInstances") && ordered.find("positionalOnlyInstances")->number == 1
        && ordered.find("typedInstances") && ordered.find("typedInstances")->number == 1
        && ordered.find("resolvedReferences") && ordered.find("resolvedReferences")->number == 1
        && sed_agent::toJsonString(ordered).find("\"positionalOnly\":true") != std::string::npos
        && sed_agent::readFileBytes(g_workspace / "mission.ndy") == ndy,
        "MCP reports positional Indy bindings and preserves the NDY");
    writeFile(g_workspace / "classic.ndy", level);
    const auto wrong = call("sed_cog_links", requestArgs("classic.ndy", arguments.object.at("request")), true);
    check(wrong.find("exitCode") && wrong.find("exitCode")->number == 3,
        "MCP requires an Indy document for NDY link inspection");
    writeFile(outside / "audit.gob", archive);
    arguments.object.at("request").object.at("resourceArchives").array.front().set("path", Json::makeString((outside / "audit.gob").string()));
    check(stringField(call("sed_cog_links", arguments, true), "code") == "outsideWorkspace", "COG archive policy precedes capture");
}

void dependencyRoutes(const fs::path& outside)
{
    // Lexical inspection accepts raw section text without loading a Level.
    const std::string source = "not a complete JKL\nSECTION: MATERIALS\nWORLD MATERIALS 1\n0: wall.mat\nEND\n";
    const std::string archive = sed::assets::buildGobBytes({ { "mat/wall.mat", "opaque material" } });
    writeFile(g_workspace / "dependency.jkl", source);
    writeFile(g_workspace / "dependency.gob", archive);
    Json request = object(R"({"schemaVersion":1,"archives":[]})");
    request.set("inputSha256", Json::makeString(sed_agent::sha256Hex(source)));
    request.object.at("archives").array.push_back(bound("dependency.gob"));
    Json arguments = requestArgs("dependency.jkl", request);
    const auto receipt = call("sed_dependencies", arguments);
    check(stringField(receipt, "command") == "dependencies" && receipt.find("nodes") && receipt.find("edges"),
        "dependency route returns a raw-JKL graph");
    if ( stringField(receipt, "command") != "dependencies" ) return;
    check(receipt.find("scanComplete") && receipt.find("scanComplete")->boolean
        && receipt.find("allReferencesResolved") && receipt.find("allReferencesResolved")->boolean,
        "dependency fixture resolves the selected material");
    Json directRequest = request;
    directRequest.object.at("archives").array.front().set("path", Json::makeString((g_workspace / "dependency.gob").string()));
    writeFile(g_workspace / "dependency-request.json", sed_agent::toJsonString(directRequest));
    const auto direct = sed_agent::runCommand("dependencies",
        { (g_workspace / "dependency.jkl").string(), (g_workspace / "dependency-request.json").string() });
    check(sed_agent::toJsonString(receipt) == sed_agent::toJsonString(direct), "dependency MCP receipt equals CLI domain receipt");
    const auto catalog = toolCatalog();
    const auto* embedded = property(catalog, "sed_dependencies", "request");
    check(embedded && sed_agent::toJsonString(*embedded)
        == sed_agent::toJsonString(sed_agent::runCommand("schema", { "dependencies" })),
        "dependency catalog embeds the exact shared request schema");
    const auto* sourcePathSchema = property(catalog, "sed_dependencies", "path");
    const auto* requestProperties = embedded ? embedded->find("properties") : nullptr;
    const auto* archivesSchema = requestProperties ? requestProperties->find("archives") : nullptr;
    const auto* archiveSchema = archivesSchema ? archivesSchema->find("items") : nullptr;
    const auto* archiveProperties = archiveSchema ? archiveSchema->find("properties") : nullptr;
    const auto* archivePathSchema = archiveProperties ? archiveProperties->find("path") : nullptr;
    check(sourcePathSchema && archivePathSchema
        && sed_agent::toJsonString(*sourcePathSchema) == sed_agent::toJsonString(*archivePathSchema),
        "dependency source and archive paths expose identical NUL exclusion and UTF-8 byte constraints");
    Json nulSource = arguments;
    nulSource.set("path", Json::makeString(std::string("dependency.jkl") + '\0' + "ignored"));
    const auto nulSourceError = call("sed_dependencies", nulSource, true);
    check(nulSourceError.find("exitCode") && nulSourceError.find("exitCode")->number == sed_agent::kExitUsage,
        "dependency source path rejects embedded NUL before filesystem access");
    for ( const char* key : { "output", "operationId", "surprise" } )
    {
        Json bad = arguments; bad.set(key, Json::makeString("must-not-exist"));
        check(stringField(call("sed_dependencies", bad, true), "code") == "invalidArguments",
            std::string("dependency outer request rejects ") + key);
    }
    Json nonUtf8Argument = arguments;
    nonUtf8Argument.set(std::string(1, static_cast<char>(0xff)), Json::makeBool(true));
    const auto nonUtf8Error = call("sed_dependencies", nonUtf8Argument, true);
    check(stringField(nonUtf8Error, "code") == "invalidArguments"
        && sed_agent::toJsonString(nonUtf8Error).find(static_cast<char>(0xff)) == std::string::npos,
        "dependency unknown outer argument returns JSON-safe diagnostics for arbitrary key bytes");
    for ( const char* invalid : { R"({"maxNodes":0})", R"({"maxDepth":0.5})", R"({"maxEdges":-1})",
        R"({"unknown":1})", R"({"maxWorkUnits":4000001})" } )
    {
        Json bad = arguments; bad.object.at("request").set("limits", object(invalid));
        const auto refused = call("sed_dependencies", bad, true);
        check(refused.find("exitCode") && refused.find("exitCode")->number == sed_agent::kExitUsage,
            "dependency nested limits reject with shared usage exit");
    }
    Json malformed = arguments;
    malformed.object.at("request").set("unknown", Json::makeBool(true));
    malformed.set("path", Json::makeString((outside / "missing.jkl").string()));
    const auto preflight = call("sed_dependencies", malformed, true);
    check(preflight.find("exitCode") && preflight.find("exitCode")->number == sed_agent::kExitUsage,
        "dependency request validation precedes filesystem admission");
    Json invalidHash = arguments;
    invalidHash.object.at("request").set("inputSha256", Json::makeString(std::string(64, '0')));
    const auto mismatch = call("sed_dependencies", invalidHash, true);
    check(mismatch.find("exitCode") && mismatch.find("exitCode")->number == sed_agent::kExitConflict,
        "dependency source hash conflict retains CLI exit");
    invalidHash = arguments;
    invalidHash.object.at("request").object.at("archives").array.front().set("sha256", Json::makeString(std::string(64, '0')));
    const auto archiveMismatch = call("sed_dependencies", invalidHash, true);
    check(archiveMismatch.find("exitCode") && archiveMismatch.find("exitCode")->number == sed_agent::kExitConflict,
        "dependency archive hash conflict retains CLI exit");
    Json limited = arguments;
    limited.object.at("request").set("limits", object(R"({"maxEdges":0})"));
    const auto stopped = call("sed_dependencies", limited);
    check(stopped.find("scanComplete") && !stopped.find("scanComplete")->boolean,
        "dependency budget stop is a successful diagnostic report");
    writeFile(outside / "dependency.jkl", source); writeFile(outside / "dependency.gob", archive);
    Json external = arguments; external.set("path", Json::makeString((outside / "dependency.jkl").string()));
    check(stringField(call("sed_dependencies", external, true), "code") == "outsideWorkspace", "dependency source path policy");
    external = arguments;
    external.object.at("request").object.at("archives").array.front().set("path", Json::makeString((outside / "dependency.gob").string()));
    check(stringField(call("sed_dependencies", external, true), "code") == "outsideWorkspace", "dependency archive path policy before capture");
    g_resourceRoots.push_back(outside);
    (void)call("sed_dependencies", external);
    g_resourceRoots.clear();
#ifndef _WIN32
    fs::create_symlink(outside / "dependency.jkl", g_workspace / "dependency-link.jkl");
    external = arguments; external.set("path", Json::makeString("dependency-link.jkl"));
    check(stringField(call("sed_dependencies", external, true), "code") == "outsideWorkspace", "dependency source symlink policy");
    fs::create_symlink(outside / "dependency.gob", g_workspace / "dependency-link.gob");
    external = arguments;
    external.object.at("request").object.at("archives").array.front().set("path", Json::makeString("dependency-link.gob"));
    check(stringField(call("sed_dependencies", external, true), "code") == "outsideWorkspace", "dependency archive symlink policy");
#endif
    Json logical = arguments;
    logical.object.at("request").set("extraResources", object(R"([{"name":"../../outside/absent.wav","folder":"../../outside"}])"));
    const auto missing = call("sed_dependencies", logical);
    check(missing.find("allReferencesResolved") && !missing.find("allReferencesResolved")->boolean,
        "dependency logical names are scanned without filesystem admission");
    const fs::path savedWorkspace = g_workspace;
    g_workspace /= "dependency-no-journal";
    fs::create_directories(g_workspace);
    writeFile(g_workspace / ".sed-mcp", "journal directory blocked");
    writeFile(g_workspace / "dependency.jkl", source); writeFile(g_workspace / "dependency.gob", archive);
    const auto unjournaled = call("sed_dependencies", arguments);
    check(stringField(unjournaled, "command") == "dependencies"
        && sed_agent::readFileBytes(g_workspace / ".sed-mcp") == "journal directory blocked",
        "dependency inspection works with an unavailable journal and leaves it untouched");
    check(sed_agent::readFileBytes(g_workspace / "dependency.jkl") == source
        && sed_agent::readFileBytes(g_workspace / "dependency.gob") == archive,
        "dependency inspection preserves captured inputs");
    g_workspace = savedWorkspace;
}
void packageRoutes(const fs::path& outside)
{
    const std::string source = "SECTION: MATERIALS\nWORLD MATERIALS 1\n0: wall.mat\nEND\n";
    const std::string archive = sed::assets::buildGobBytes({ { "mat/wall.mat", "opaque material" } });
    const std::string stock = sed::assets::buildGobBytes({ { "sound/stock.wav", "opaque sound" } });
    writeFile(g_workspace / "package-schema.jkl", source);
    writeFile(g_workspace / "package-schema.gob", archive);
    writeFile(g_workspace / "package-stock.gob", stock);
    Json request = object(R"({"schemaVersion":1,"episode":{"episodeTitle":"Package schema","levelFileName":"Mission.JKL","episodeType":1},"archives":[],"stockArchives":["package-stock.gob"],"extraResources":[{"fileName":"stock.wav","folder":"sound"}],"options":{"maxNodes":4,"maxDepth":0}})");
    request.set("inputSha256", Json::makeString(sed_agent::sha256Hex(source)));
    Json archiveBinding = bound("package-schema.gob");
    archiveBinding.set("fileName", *archiveBinding.find("path")); archiveBinding.object.erase("path");
    request.object.at("archives").array.push_back(archiveBinding);
    auto arguments = requestArgs("package-schema.jkl", request);
    const auto planned = call("sed_package_plan", arguments);
    check(planned.find("canBuild") && planned.find("canBuild")->boolean
        && planned.find("stockOmissions") && planned.find("stockOmissions")->array.size() == 1,
        "legacy alias and stock-string fixture produces a buildable package with a stock omission");
    Json directRequest = request;
    directRequest.object.at("archives").array.front().set("fileName", Json::makeString((g_workspace / "package-schema.gob").string()));
    directRequest.object.at("stockArchives").array.front() = Json::makeString((g_workspace / "package-stock.gob").string());
    const auto direct = [&](const Json& body)
    {
        const auto path = g_workspace / "package-schema-request.json";
        writeFile(path, sed_agent::toJsonString(body));
        try { return sed_agent::runCommand("package-plan", { (g_workspace / "package-schema.jkl").string(), path.string() }); }
        catch ( const sed_agent::AgentError& error ) { return agentErrorPayload(error); }
    };
    check(sed_agent::toJsonString(planned) == sed_agent::toJsonString(direct(directRequest)),
        "package MCP and CLI domain receipts remain byte-equivalent");
    Json legacy = directRequest;
    auto& primary = legacy.object.at("archives").array.front();
    primary.set("path", *primary.find("fileName")); primary.set("fileName", Json::makeNumber(17));
    legacy.object.at("extraResources").array.front().set("name", Json::makeString("stock.wav"));
    legacy.object.at("extraResources").array.front().set("fileName", Json::makeBool(false));
    legacy.set("legacyExtension", Json::makeBool(true));
    check(sed_agent::toJsonString(planned) == sed_agent::toJsonString(direct(legacy)),
        "CLI primary aliases shadow ignored fields without altering the reviewed package receipt");
    Json shadowed = arguments;
    shadowed.object.at("request").object.at("archives").array.front().set("path", Json::makeString("package-schema.gob"));
    shadowed.object.at("request").object.at("archives").array.front().set("fileName", Json::makeNumber(17));
    check(stringField(call("sed_package_plan", shadowed, true), "code") == "invalidArguments",
        "MCP still admits every supplied filesystem alias even when CLI would ignore one");
    for ( const char* option : { "maxNodes", "maxPackageBytes" } )
    {
        Json limited = arguments;
        limited.object.at("request").object.at("options").set(option, Json::makeNumber(0));
        const auto blocked = call("sed_package_plan", limited, true);
        Json directLimited = directRequest;
        directLimited.object.at("options").set(option, Json::makeNumber(0));
        check(sed_agent::toJsonString(blocked) == sed_agent::toJsonString(direct(directLimited))
            && blocked.find("exitCode") && blocked.find("exitCode")->number == sed_agent::kExitInput
            && blocked.find("canBuild") && !blocked.find("canBuild")->boolean,
            std::string(option) + " zero remains a schema-valid blocked plan with the same CLI/MCP receipt");
    }
    Json stale = arguments;
    stale.object.at("request").set("inputSha256", Json::makeString(std::string(64, '0')));
    const auto conflict = call("sed_package_plan", stale, true);
    check(conflict.find("exitCode") && conflict.find("exitCode")->number == sed_agent::kExitConflict,
        "schema-shaped but stale source hash remains a runtime conflict");
    Json external = arguments;
    external.object.at("request").object.at("stockArchives").array.front() = Json::makeString((outside / "stock.gob").string());
    check(stringField(call("sed_package_plan", external, true), "code") == "outsideWorkspace",
        "stock archive filesystem strings retain MCP resource-root admission");
    Json apply = arguments;
    apply.set("output", Json::makeString("package-schema-output.gob"));
    apply.set("expectedOutputSha256", *planned.find("outputSha256"));
    apply.set("expectedManifestSha256", *planned.find("manifestSha256"));
    const auto written = call("sed_package_apply", apply);
    check(written.find("written") && written.find("written")->boolean
        && sed_agent::sha256Hex(sed_agent::readFileBytes(g_workspace / "package-schema-output.gob")) == stringField(planned, "outputSha256"),
        "shared package request applies only the exact reviewed archive bytes");
    const auto duplicate = call("sed_package_apply", apply, true);
    check(duplicate.find("exitCode") && duplicate.find("exitCode")->number == sed_agent::kExitRefusal,
        "package apply remains create-only after schema discovery");
    check(sed_agent::readFileBytes(g_workspace / "package-schema.jkl") == source
        && sed_agent::readFileBytes(g_workspace / "package-schema.gob") == archive
        && sed_agent::readFileBytes(g_workspace / "package-stock.gob") == stock,
        "package schema workflow preserves all captured inputs");
}
void portalRouteQuery()
{
    const auto path = g_workspace / "portals.sed";
    auto level = sed::assets::loadFromJKL(g_workspace / "level.jkl");
    level.sectors.resize(2, level.sectors.front());
    level.sectors[0].surfaces[0].adjoin = sed::SurfaceRef{ 1, 0 };
    level.sectors[1].surfaces[0].adjoin = sed::SurfaceRef{ 0, 0 };
    level.sectors[0].surfaces[0].adjoinFlags = 2;
    level.sectors[1].surfaces[0].adjoinFlags = 1;
    sed::Cog unmodeled;
    unmodeled.name = "synthetic-door.cog";
    level.cogs.push_back(std::move(unmodeled));
    const auto bytes = sed::assets::saveToSedBytes(level);
    const std::string source(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    writeFile(path, source);
    auto request = object(R"({"collection":"portalRoutes","startSector":0,"targetSector":1,
        "excludePortals":[{"sector":1,"surface":0}]})");
    request.set("inputSha256", Json::makeString(sed_agent::sha256Hex(source)));
    const auto requestPath = g_workspace / "portal-query.json";
    writeFile(requestPath, sed_agent::toJsonString(request));
    const auto cli = sed_agent::runCommand("query", { path.string(), requestPath.string() });
    const auto mcp = call("sed_query", requestArgs("portals.sed", request));
    check(sed_agent::toJsonString(mcp) == sed_agent::toJsonString(cli), "CLI and MCP route reports agree");
    check(mcp.object.at("baseline").object.at("targetPath").array.size() == 1
        && mcp.object.at("after").object.at("targetPath").type == Json::Type::Null
        && mcp.object.at("lostSectors").array.at(0).number == 1
        && mcp.object.at("movementMismatchCount").number == 1
        && mcp.object.at("inputSha256").str == sed_agent::sha256Hex(source)
        && !mcp.object.at("sourceRevision").str.empty(), "bound closure report describes the directional saved pair");
    for ( const auto& invalid : {
        R"({"collection":"portalRoutes"})", R"({"collection":"portalRoutes","startSector":-1})",
        R"({"collection":"portalRoutes","startSector":0,"targetSector":0.5})",
        R"({"collection":"portalRoutes","startSector":2})",
        R"({"collection":"portalRoutes","startSector":0,"policy":"moving"})",
        R"({"collection":"portalRoutes","startSector":0,"excludePortals":[{"sector":1,"surface":1}]})",
        R"({"collection":"portalRoutes","startSector":0,"excludePortals":[{"sector":0}]})",
        R"({"collection":"portalRoutes","startSector":0,"excludePortal":[]})" } )
    {
        const auto refused = call("sed_query", requestArgs("portals.sed", object(invalid)), true);
        check(stringField(refused, "errorCode") == "portalRouteInvalid", "malformed route request has a stable refusal");
    }
    request.set("inputSha256", Json::makeString(std::string(64, '0')));
    const auto stale = call("sed_query", requestArgs("portals.sed", request), true);
    check(stale.object.at("exitCode").number == sed_agent::kExitConflict, "stale portal addresses refuse");
    check(sed_agent::readFileBytes(path) == source, "route queries preserve source bytes");
}

void progressionRouteQuery()
{
    const auto path = g_workspace / "portals.sed"; // one-way saved pair from portalRouteQuery
    const auto source = sed_agent::readFileBytes(path);
    auto request = object(R"({"collection":"progressionRoutes","startSector":0,"targetSector":1,
        "abilities":["switch","key"],"requiredAbilities":["key"],
        "grants":[{"sector":0,"requires":["switch"],"provides":["key"]},{"sector":0,"provides":["switch"]}],
        "gates":[{"portal":{"sector":1,"surface":0},"requires":["key"]}]})");
    request.set("schemaVersion", Json::makeNumber(1));
    request.set("inputSha256", Json::makeString(sed_agent::sha256Hex(source)));
    const auto requestPath = g_workspace / "progression-query.json";
    const auto canonical = sed_agent::toJsonString(request);
    writeFile(requestPath, canonical);
    const auto cli = sed_agent::runCommand("query", { path.string(), requestPath.string() });
    const auto mcp = call("sed_query", requestArgs("portals.sed", request));
    check(sed_agent::toJsonString(cli) == sed_agent::toJsonString(mcp), "CLI/MCP progression receipts agree");
    check(stringField(mcp, "modelScope") == "declaredMonotonePortalModel"
        && !mcp.object.at("runtimeVerified").boolean && !mcp.object.at("geometryVerified").boolean
        && !mcp.object.at("scriptsEvaluated").boolean && mcp.object.at("unmodeledPlacedCogs").number == 1,
        "progression scope reports the limits of declared rules");
    check(mcp.object.at("complete").boolean && mcp.object.at("targetReachable").boolean
        && mcp.object.at("returnPossible").type == Json::Type::Bool && !mcp.object.at("returnPossible").boolean
        && !mcp.object.at("possibleSoftlock").boolean && mcp.object.at("roundTripPath").type == Json::Type::Null,
        "two grants at spawn open the one-way gate without implying a return path");
    const auto& pathReport = mcp.object.at("targetPath");
    const auto& rows = pathReport.object.at("steps").array;
    check(pathReport.object.at("stepCount").number == 2 && pathReport.object.at("complete").boolean
        && sed_agent::toJsonString(pathReport.object.at("endState")) == sed_agent::toJsonString(rows.at(1))
        && rows.at(0).object.at("via").type == Json::Type::Null
        && sed_agent::toJsonString(rows.at(0).object.at("abilities")) == R"(["switch","key"])"
        && rows.at(1).object.at("sector").number == 1
        && rows.at(1).object.at("via").object.at("fromFlags").number == 2
        && rows.at(1).object.at("via").object.at("to").object.at("sector").number == 1,
        "witness preserves exact abilities, departing masks and saved face addresses");
    check(stringField(mcp, "requestSha256") == sed_agent::sha256Hex(canonical)
        && stringField(mcp, "inputSha256") == sed_agent::sha256Hex(source)
        && !stringField(mcp, "sourceRevision").empty(), "request and saved level bind independently");
    auto blocked = request;
    blocked.set("grants", Json::makeArray());
    const auto trap = call("sed_query", requestArgs("portals.sed", blocked));
    check(stringField(trap, "requestSha256") != stringField(mcp, "requestSha256")
        && stringField(trap, "inputSha256") == stringField(mcp, "inputSha256")
        && trap.object.at("possibleSoftlock").boolean && !trap.object.at("targetReachable").boolean
        && trap.object.at("returnPossible").type == Json::Type::Null
        && trap.object.at("softlockPath").object.at("stepCount").number == 1,
        "changing only grants binds a different model and exposes a self-locking start");
    auto limited = request;
    limited.set("maxStates", Json::makeNumber(1));
    const auto partial = call("sed_query", requestArgs("portals.sed", limited));
    check(!partial.object.at("complete").boolean && stringField(partial, "stoppedBy") == "stateBudget"
        && partial.object.at("targetReachable").type == Json::Type::Null
        && partial.object.at("possibleSoftlock").type == Json::Type::Null,
        "budget exhaustion leaves unsettled outcomes unknown");
    for ( const auto& [field, value] : std::vector<std::pair<std::string, std::string>>{
        {"abilities", R"(["key","key"])"}, {"abilities", R"(["  "])"}, {"abilities", R"(["\u3000"])"},
        {"initialAbilities", R"(["KEY"])"}, {"requiredAbilities", R"(["key","key"])"},
        {"grants", R"([{"sector":0,"provides":[]}])"}, {"grants", R"([{"sector":0,"provides":["key"],"once":true}])"},
        {"gates", R"([{"portal":{"sector":0,"surface":0},"requires":[]}])"},
        {"gates", R"([{"portal":{"sector":0,"surface":0},"requires":["key"]},{"portal":{"sector":1,"surface":0},"requires":["key"]}])"},
        {"excludePortals", R"([{"sector":0,"surface":0,"typo":1}])"}, {"returnSector","0.5"},
        {"maxWorkUnits","2000001"}, {"maxStates","0"}, {"startSector","true"}, {"policy",R"("script")"},
        {"typo","true"} } )
    {
        auto malformed = request;
        malformed.set(field, object(value));
        const auto error = call("sed_query", requestArgs("portals.sed", malformed), true);
        check(stringField(error, "errorCode") == "progressionRouteInvalid", "reject malformed " + field);
    }
    request.set("sourceRevision", Json::makeString(std::string(64, '0')));
    const auto stale = call("sed_query", requestArgs("portals.sed", request), true);
    check(stale.object.at("exitCode").number == sed_agent::kExitConflict, "stale progression model refuses");
    check(sed_agent::readFileBytes(path) == source && sed_agent::readFileBytes(requestPath) == canonical,
        "successful and refused progression queries preserve both inputs");
}

void mapRequirementRoutes(const fs::path& outside)
{
    const auto request = object(R"({"schemaVersion":1,"checks":[{"name":"one room","query":{"collection":"sectors"},"expect":{"exactly":2}}]})");
    auto arguments = requestArgs("level.jkl", request);
    const auto report = call("sed_map_requirements", arguments);
    writeFile(g_workspace / "checks.json", sed_agent::toJsonString(request));
    const auto direct = sed_agent::runCommand("map-requirements",
        { (g_workspace / "level.jkl").string(), (g_workspace / "checks.json").string() });
    check(sed_agent::toJsonString(report) == sed_agent::toJsonString(direct)
            && report.find("passed") && !report.find("passed")->boolean,
        "a completed mismatch returns the full CLI report through MCP");
    const auto catalog = toolCatalog();
    const auto* embedded = property(catalog, "sed_map_requirements", "request");
    check(embedded && sed_agent::toJsonString(*embedded)
        == sed_agent::toJsonString(sed_agent::runCommand("schema", { "map-requirements" })),
        "MCP exposes the same saved requirements schema");
    for ( const char* key : { "output", "operationId", "unknown" } )
    {
        auto invalid = arguments;
        invalid.set(key, Json::makeString("unwritten"));
        check(stringField(call("sed_map_requirements", invalid, true), "code") == "invalidArguments",
            "map requirement route rejects extra arguments");
    }
    writeFile(outside / "restricted.jkl", "SECTION: HEADER\nEND\n");
    arguments.set("path", Json::makeString((outside / "restricted.jkl").string()));
    check(stringField(call("sed_map_requirements", arguments, true), "code") == "outsideWorkspace",
        "map requirements enforce permitted read roots");
}

void documentRoutes()
{
    portalRouteQuery();
    progressionRouteQuery();
    const auto inspect = call("sed_inspect", args());
    check(sed_agent::toJsonString(inspect) == sed_agent::toJsonString(call("sed_discover", args())), "legacy path discovery still inspects");
    for ( const auto& mapping : { std::pair{ "sed_statistics", "statistics" }, { "sed_inspect", "inspect" } } )
        check(sed_agent::toJsonString(call(mapping.first, args())) == sed_agent::toJsonString(sed_agent::runCommand(mapping.second, { (g_workspace / "level.jkl").string() })), std::string(mapping.first) + " matches real domain output");
    const auto binding = call("sed_bindings", requestArgs("level.jkl", object(R"({"cog":0})")), true);
    check(binding.find("exitCode") && binding.find("exitCode")->number == sed_agent::kExitInput, "bindings reaches real cog selector validation");
    Json overview = requestArgs("level.jkl", object(R"({"view":"overhead","width":64,"height":64,"fullbright":true,"output":"overview.png"})"));
    overview.set("operationId", Json::makeString("overview-output"));
    (void)call("sed_overview", overview);
    check(fs::exists(g_workspace / "overview.png") && lookupOperation("overview-output").state == "completed", "nested overview output is published and journaled");
    (void)call("sed_overview", overview);
    const auto framed = call("sed_overview", requestArgs("level.jkl",
        object(R"({"view":"overhead","width":64,"height":64,"cutHeight":0})")));
    check(framed.find("cutHeight") && framed.find("cutHeight")->number == 0,
        "MCP returns the applied section height in the read-only framing receipt");
    Json capture = requestArgs("level.jkl", object(R"({"sectors":[0]})")); capture.set("output", Json::makeString("room.prefab"));
    (void)call("sed_prefab_capture", capture);
    check(fs::exists(g_workspace / "room.prefab"), "prefab capture forwards output after request");
    Json dxf = args(); dxf.set("output", Json::makeString("room.dxf")); (void)call("sed_export_dxf", dxf);
    (void)call("sed_dxf_inspect", args("room.dxf"));
    Json import = args("room.dxf"); import.set("height", Json::makeString("2")); import.set("output", Json::makeString("bad.jkl"));
    const auto refused = call("sed_dxf_import", import, true);
    check(stringField(refused, "code") == "invalidArguments" && !fs::exists(g_workspace / "bad.jkl"), "DXF rejects string height without output");
    writeFile(g_workspace / "outline.dxf", "0\nSECTION\n2\nENTITIES\n0\n3DFACE\n8\nWALL\n10\n0\n20\n0\n30\n0\n11\n1\n21\n0\n31\n0\n12\n1\n22\n1\n32\n0\n13\n0\n23\n1\n33\n0\n0\nENDSEC\n0\nEOF\n");
    import.set("path", Json::makeString("outline.dxf")); import.set("height", Json::makeNumber(1.5)); import.set("output", Json::makeString("outline.jkl"));
    const auto imported = call("sed_dxf_import", import);
    check(fs::exists(g_workspace / "outline.jkl") && stringField(imported, "command") == "dxf-import", "DXF numeric height precedes explicit output in domain dispatch");
    Json strict = args("fixture.cog"); strict.set("game", Json::makeString("jk")); strict.set("strict", Json::makeString("false"));
    check(stringField(call("sed_cog_check", strict, true), "code") == "invalidArguments", "COG booleans do not coerce strings");
    writeFile(g_workspace / "fixture.cog", "symbols\nend\ncode\nend\n");
    strict.set("strict", Json::makeBool(false));
    const auto cog = call("sed_cog_check", strict);
    check(stringField(cog, "command") == "cog-check" && stringField(cog, "target") == "jk", "COG wrapper forwards real game target and boolean option");
    writeFile(g_workspace / "part.cog", "symbols\nmessage laserhit\nend\ncode\nlaserhit: DWEnableEscape(); return;\nend\n");
    Json part = args("part.cog");
    part.set("game", Json::makeString("droidworks"));
    part.set("strict", Json::makeBool(true));
    const auto dw = call("sed_cog_compile", part);
    check(stringField(dw, "target") == "droidworks" && stringField(dw, "analysisProfile") == "shared-grammar"
            && stringField(dw, "retailBinarySha256").size() == 64,
        "MCP exposes the DroidWorks registry, profile and identity");
    part.set("game", Json::makeString("ijim"));
    const auto crossed = call("sed_cog_check", part, true);
    check(stringField(crossed, "errorCode") == "cogPreflightFindings" && crossed.find("absentMessages")
            && crossed.find("absentCalls") && stringField(crossed, "target") == "ijim",
        "MCP keeps game-specific strict preflight findings");
    Json snapshot = requestArgs("level.jkl", object(R"({"width":64,"height":64,"camera":{"position":[3,-3,3],"target":[0,0,0]},"fullbright":true})"));
    snapshot.set("output", Json::makeString("snapshot.png")); snapshot.set("operationId", Json::makeString("snapshot-output"));
    (void)call("sed_snapshot", snapshot);
    check(fs::exists(g_workspace / "snapshot.png") && lookupOperation("snapshot-output").state == "completed", "snapshot uses write journal");
    auto failure = call("sed_package_plan", requestArgs("level.jkl", object(R"({"episode":{"episodeTitle":"Parity","levelFileName":"level.jkl"}})")), true);
    check(failure.find("exitCode") && failure.find("issues") && failure.find("canBuild") && failure.find("unverifiedScopes"), "blocked package preserves full real structured domain payload and exit status");
}
void assetRoutes()
{
    writeFile(g_workspace / "anim.key", "SECTION: HEADER\nFLAGS 16\nTYPE 0x3\nFRAMES 100\nFPS 29.97\nJOINTS 4\nSECTION: MARKERS\nMARKERS 1\n2.5 7\nSECTION: KEYFRAME\nNODES 1\nNODE 3\nMESH NAME mesh0\nENTRIES 1\n0: 0.25 0x1 1 2 3 10 20 30\n0.1 0.2 0.3 1 2 3\n");
    (void)call("sed_key_inspect", args("anim.key"));
    Json key = requestArgs("anim.key", object(R"({"operations":[{"op":"sortNode","node":0}]})"));
    const auto plan = call("sed_key_plan", key);
    key.set("output", Json::makeString("edited.key")); key.set("expectedOutputSha256", Json::makeString(stringField(plan, "outputSha256")));
    (void)call("sed_key_apply", key);
    check(fs::exists(g_workspace / "edited.key") && sed_agent::sha256Hex(sed_agent::readFileBytes(g_workspace / "edited.key")) == stringField(plan, "outputSha256"), "KEY apply passes expected hash before output");
    key.object.at("request") = object(R"({"operations":[{"op":"sortNode","node":99}]})"); key.object.erase("output"); key.object.erase("expectedOutputSha256");
    const auto bad = call("sed_key_plan", key, true);
    check(stringField(bad, "code") == "keyNodeOutOfRange" && bad.find("exitCode"), "KEY domain refusal retains stable code");
    std::string mat = "MAT ";
    const auto word = [&](std::uint32_t value) { for ( int shift = 0; shift < 32; shift += 8 ) mat.push_back(static_cast<char>((value >> shift) & 255)); };
    word(0x32); word(2); word(1); word(1); word(0); word(8); for ( int i = 0; i < 12; ++i ) word(0);
    word(8); word(0); for ( int i = 0; i < 8; ++i ) word(0);
    word(16); word(8); word(0); word(0); word(0); word(1); mat.append(128, '\1');
    writeFile(g_workspace / "seed.mat", mat);
    std::string cmp = "CMP "; cmp.resize(64, '\0'); for ( int i = 0; i < 256; ++i ) cmp.append(3, static_cast<char>(i));
    writeFile(g_workspace / "pal.cmp", cmp);
    (void)call("sed_mat_inspect", args("seed.mat"));
    Json png = args("seed.mat"); png.set("output", Json::makeString("cel.png"));
    (void)call("sed_mat_export_png", png);
    check(fs::exists(g_workspace / "cel.png"), "MAT export supports omitted cel and palette");
    png.set("output", Json::makeString("palette.png")); png.set("palette", Json::makeString("pal.cmp")); (void)call("sed_mat_export_png", png);
    png.set("cel", Json::makeNumber(0.5)); png.set("output", Json::makeString("fractional.png"));
    check(stringField(call("sed_mat_export_png", png, true), "code") == "invalidArguments", "MAT cel rejects fractions");
    Json create = Json::makeObject(); Json request = Json::makeObject(); Json cels = Json::makeArray(); cels.array.push_back(bound("cel.png"));
    request.set("cels", cels); request.set("palette", bound("pal.cmp")); create.set("request", request); create.set("output", Json::makeString("made.mat"));
    create.set("operationId", Json::makeString("relative-cels"));
    (void)call("sed_mat_create", create);
    const auto prior = lookupOperation("relative-cels");
    check(prior.state == "completed" && prior.fingerprint == fingerprintOf("sed_mat_create", create), "journal fingerprints original relative nested arguments");
    (void)call("sed_mat_create", create);
    Json legacy = create; legacy.set("operationId", Json::makeString("legacy-raw"));
    Json result = Json::makeObject(); result.set("ok", Json::makeBool(true)); result.set("legacy", Json::makeBool(true));
    appendJournal("legacy-raw", "sed_mat_create", "completed", fingerprintOf("sed_mat_create", legacy), &result);
    const auto replay = call("sed_mat_create", legacy);
    check(replay.find("legacy") && replay.find("journaled"), "preexisting raw fingerprint replays after request path normalization");
    Json rgbRequest = object(R"({"format":"rgb565"})");
    rgbRequest.set("cels", cels);
    Json rgb = Json::makeObject(); rgb.set("request", rgbRequest);
    rgb.set("output", Json::makeString("rgb565.mat"));
    rgb.set("operationId", Json::makeString("rgb565-cels"));
    const auto rgbResult = call("sed_mat_create", rgb);
    check(stringField(rgbResult, "format") == "rgb565" && rgbResult.find("bitsPerPixel")
            && rgbResult.find("bitsPerPixel")->number == 16 && !rgbResult.find("paletteSha256"),
        "MCP RGB565 forwards palette-free request and preserves format receipt");
    if ( fs::exists(g_workspace / "rgb565.mat") )
    {
        const auto bytes = sed_agent::readFileBytes(g_workspace / "rgb565.mat");
        check(bytes.size() == 396 && bytes.substr(140, 2) == std::string(2, '\0')
                && sed_agent::sha256Hex(bytes) == stringField(rgbResult, "outputSha256"),
            "MCP RGB565 publishes expected pixels and captured output hash");
        const auto rgbReplay = call("sed_mat_create", rgb);
        check(lookupOperation("rgb565-cels").state == "completed"
                && stringField(rgbReplay, "outputSha256") == stringField(rgbResult, "outputSha256"),
            "MCP RGB565 journal replays without recreating the asset");
    }
    Json archive = Json::makeObject(); Json entry = bound("made.mat"); entry.set("name", Json::makeString("mat/made.mat")); Json entries = Json::makeArray(); entries.array.push_back(entry);
    Json archiveRequest = Json::makeObject(); archiveRequest.set("entries", entries); archive.set("request", archiveRequest); archive.set("output", Json::makeString("assets.gob"));
    (void)call("sed_archive_create", archive); (void)call("sed_archive", args("assets.gob"));
    writeFile(g_workspace / "triangle.obj", "o Triangle\nv 0 0 0\nv 1 0 0\nv 0 1 0\nvt 0 0\nvt 1 0\nvt 0 1\nusemtl ground\nf 1/1 2/2 3/3\n");
    Json modelRequest = object(R"({"materials":[{"name":"ground","mat":"ground.mat"}]})"); modelRequest.object.at("materials").array.front().set("matFile", bound("seed.mat")); modelRequest.set("source", bound("triangle.obj"));
    Json model = Json::makeObject(); model.set("request", modelRequest); model.set("output", Json::makeString("triangle.3do"));
    (void)call("sed_model_import", model);
    check(fs::exists(g_workspace / "triangle.3do"), "model import consumes workspace-relative bound source and publishes 3DO");
    Json terrain = Json::makeObject(); terrain.set("request", object(R"({"origin":[0,0,0],"cellSize":1,"headroom":2,"columns":2,"rows":2,"heights":[0,0,0,0],"material":"ground.mat"})")); terrain.set("output", Json::makeString("terrain.3do"));
    (void)call("sed_terrain_3do", terrain);
    check(fs::exists(g_workspace / "terrain.3do"), "terrain wrapper publishes actual 3DO");
}

void nativePolicyRootSpelling(const fs::path& parent)
{
    const fs::path configured = parent / u8"Case-\u6f22";
    const fs::path otherSpelling = parent / u8"CASE-\u6f22";
    fs::create_directory(configured);
    if ( fs::exists(otherSpelling) )
    {
#ifdef _WIN32
        // Exercise the prefix comparison directly even when weakly_canonical
        // happens to normalize the spelling before isWithin calls it.
        check(fs::equivalent(configured, otherSpelling)
                && hasPolicyRoot(otherSpelling / "new.3do", configured)
                && isWithin(otherSpelling / "new.3do", configured),
            "the same Unicode policy root with a different spelling admits its child");
#endif
    }
    else
    {
        fs::create_directory(otherSpelling);
        check(!fs::equivalent(configured, otherSpelling)
                && !hasPolicyRoot(otherSpelling / "new.3do", configured)
                && !isWithin(otherSpelling / "new.3do", configured),
            "distinct similarly spelled Unicode roots stay separate on a case-sensitive filesystem");
    }
}

void staticSnapshotRoutes()
{
    auto level = sed::assets::loadFromJKL(g_workspace / "level.jkl");
    level.things.clear();
    sed::Thing thing;
    thing.name.clear(); // Direct model placement, independent of any player template.
    thing.sector = 0;
    thing.values = { sed::deserializeTplValue("model3d", "triangle.3do") };
    level.things.push_back(thing);
    const auto levelBytes = sed::assets::saveToSedBytes(level);
    writeFile(g_workspace / "static.sed", { reinterpret_cast<const char*>(levelBytes.data()), levelBytes.size() });
    writeFile(g_workspace / "static.gob", sed::assets::buildGobBytes({
        { "3do\\triangle.3do", sed_agent::readFileBytes(g_workspace / "triangle.3do") },
        { "mat\\ground.mat", sed_agent::readFileBytes(g_workspace / "seed.mat") } }));
    Json request = object(R"({"width":64,"height":64,"fullbright":true,"thingMode":"static"})");
    Json archives = Json::makeArray();
    archives.array.push_back(bound("static.gob"));
    request.set("resourceArchives", archives);
    auto owner = object(R"({"collection":"thingModelSector","thing":0})");
    owner.set("resourceArchives", archives);
    const auto measured = call("sed_query", requestArgs("static.sed", owner));
    check(stringField(measured, "modelSha256") == sed_agent::sha256Hex(sed_agent::readFileBytes(g_workspace / "triangle.3do"))
        && stringField(measured, "inputSha256") == sed_agent::sha256Hex(levelBytes),
        "MCP binds the static sector query to the workspace model archive and saved document: "
        + sed_agent::toJsonString(measured));
    auto arguments = requestArgs("static.sed", request);
    arguments.set("output", Json::makeString("static.png"));
    arguments.set("operationId", Json::makeString("static-preview"));
    const auto result = call("sed_snapshot", arguments);
    const auto* preview = result.find("thingPreview");
    const auto* models = preview ? preview->find("modelsPrepared") : nullptr;
    check(models && models->type == Json::Type::Number && models->number == 1,
        "MCP forwards static mode and actual captured model resources");
    const auto replay = call("sed_snapshot", arguments);
    check(stringField(replay, "imageSha256") == stringField(result, "imageSha256")
        && lookupOperation("static-preview").state == "completed", "MCP static image replays without overwrite");
    arguments.object.at("request").set("thingMode", Json::makeString("none"));
    check(stringField(call("sed_snapshot", arguments, true), "code") == "operationIdConflict",
        "MCP journal binds static versus world-only rendering choice");
    request.set("view", Json::makeString("overhead"));
    request.set("output", Json::makeString("static-overview.png"));
    const auto overview = call("sed_overview", requestArgs("static.sed", request));
    check(overview.find("thingPreview") && stringField(overview, "renderScope") == "world-surfaces-and-static-things",
        "MCP overview retains static render receipt");
}

void pathsAndResourcePolicy(const fs::path& outside)
{
    fs::create_directories(g_workspace / "game"); fs::create_directories(g_workspace / "project"); writeFile(g_workspace / "game" / "openjkdf2", "fixture");
    Json launch = Json::makeObject(); launch.set("request", object(R"({"game":"JediKnight","gameDirectory":"game","projectDirectory":"project","executable":"openjkdf2","levelFileName":"level.jkl","engine":"OpenJKDF2"})"));
    const auto plan = call("sed_launch_plan", launch);
    check(fs::path(stringField(plan, "executable")) == g_workspace / "game" / "openjkdf2", "launch executable is relative to admitted game directory");
    const std::string outsidePath = (outside / "escape.bin").string(); writeFile(outside / "escape.bin", "private fixture bytes");
    for ( const auto& item : { std::pair{ "sed_plan", R"({"operations":[{"op":"insertPrefab","prefabFile":"OUTSIDE"}]})" },
        { "sed_plan", R"({"operations":[{"op":"bakeLighting","gobs":["OUTSIDE"]}]})" },
        { "sed_plan", R"({"operations":[{"op":"addCog","resourceArchives":[{"path":"OUTSIDE"}]}]})" },
        { "sed_plan", R"({"templateSource":{"path":"OUTSIDE"},"operations":[]})" },
        { "sed_diagnose", R"({"resourceArchives":[{"path":"OUTSIDE","sha256":"x"}]})" },
        { "sed_query", R"({"collection":"thingModelSector","thing":0,"resourceArchives":[{"path":"OUTSIDE","sha256":"x"}]})" },
        { "sed_arch_validate", R"({"models":[{"path":"OUTSIDE"}]})" },
        { "sed_bake_lightmap_mat", R"({"resourceRoots":["OUTSIDE"]})" },
        { "sed_bake_lightmap_mat", R"({"matOutputDir":"OUTSIDE"})" },
        { "sed_bake_lightmap_mat", R"({"backupPath":"OUTSIDE"})" },
        { "sed_bake_lightmap_mat", R"({"priorBackupPath":"OUTSIDE"})" },
        { "sed_arch_bake", R"({"resourceRoots":["OUTSIDE"]})" },
        { "sed_package_plan", R"({"archives":[{"fileName":"OUTSIDE"}]})" },
        { "sed_model_import", R"({"source":{"path":"OUTSIDE"}})" },
        { "sed_mat_create", R"({"palette":{"path":"OUTSIDE"}})" },
        { "sed_archive_create", R"({"entries":[{"path":"OUTSIDE"}]})" },
        { "sed_overview", R"({"output":"OUTSIDE"})" } } )
    {
        std::string source = item.second; source.replace(source.find("\"OUTSIDE\""), 9, sed_agent::toJsonString(Json::makeString(outsidePath)));
        auto argument = requestArgs("level.jkl", object(source)); argument.set("output", Json::makeString("must-not-exist.bin"));
        check(stringField(call(item.first, argument, true), "code") == "outsideWorkspace", std::string(item.first) + " admits documented nested disk paths");
    }
#ifndef _WIN32
    // Windows symbolic links require an elevated or Developer Mode host;
    // the portable path-policy cases above remain enabled on every platform.
    writeFile(g_workspace / "worker" / "worker-config.json", "{}");
    fs::create_symlink(outside / "escape.bin", g_workspace / "worker" / "sed-cpp-bridge.exe");
    Json native = args(); native.set("game", Json::makeString("jk")); native.set("format", Json::makeString("jkl")); native.set("workerConfig", Json::makeString("worker/worker-config.json"));
    check(stringField(call("sed_native_inspect", native, true), "code") == "outsideWorkspace", "native inspection admits the adjacent worker executable");
#endif
    Json logical = requestArgs("level.jkl", object(R"({"episode":{"episodeTitle":"Parity"},"extraResources":[{"name":"missing.wav","folder":"logical/sound"}]})"));
    check(stringField(call("sed_package_plan", logical, true), "code") != "outsideWorkspace", "package logical resource folders are not disk read paths");
    // The real document names this material; the bake must refuse the winning
    // external target before loading it, rather than accepting omitted emissives.
    auto level = sed::assets::loadFromJKL(g_workspace / "level.jkl");
    check(!level.materials.empty() && !level.sectors.empty(), "starter document actually references a material");
    if ( level.materials.empty() || level.sectors.empty() ) return;
    for ( auto& sector : level.sectors )
        for ( auto& surface : sector.surfaces ) { surface.light = 0; surface.material = level.materials.front(); }
    writeFile(g_workspace / "emissive.jkl", sed::assets::buildJklExport(level).text);
    fs::create_directories(g_workspace / "resources");
    const auto referenced = fs::path(level.materials.front()).filename();
#ifndef _WIN32
    writeFile(outside / referenced, sed_agent::readFileBytes(g_workspace / "seed.mat"));
    fs::create_symlink(outside / referenced, g_workspace / "resources" / referenced);
    const auto bake = requestArgs("emissive.jkl", object(R"({"operations":[{"op":"bakeLighting","resourceRoots":["resources"]}]})"));
    const auto rayBake = requestArgs("emissive.jkl",
        object(R"({"operations":[{"op":"bakeLighting","transport":"ray","resourceRoots":["resources"]}]})"));
    check(stringField(call("sed_plan", rayBake, true), "code") == "outsideWorkspace",
        "ray material lookup enforces MCP workspace policy before decoding");
    const auto refused = call("sed_plan", bake, true);
    check(stringField(refused, "code") == "outsideWorkspace", "actual document-referenced external MAT is refused");
    Json apply = bake; apply.set("output", Json::makeString("external-refused.jkl")); apply.set("expectedOutputSha256", Json::makeString(std::string(64, '0')));
    check(stringField(call("sed_apply", apply, true), "code") == "outsideWorkspace" && !fs::exists(g_workspace / "external-refused.jkl"), "actual external MAT refuses apply without publishing output");
    check(sed_agent::toJsonString(refused).find("private fixture bytes") == std::string::npos, "resource refusal does not expose outside bytes");
    fs::remove(g_workspace / "resources" / referenced);
#endif
    writeFile(g_workspace / "resources" / referenced, sed_agent::readFileBytes(g_workspace / "seed.mat"));
    // An unrelated alias is deliberately irrelevant to the winning resource.
    // Repeating the same roots/operations must not recursively inspect it again.
#ifndef _WIN32
    fs::create_directory_symlink(outside, g_workspace / "resources" / "unused-outside");
#endif
    Json repeated = requestArgs("emissive.jkl", object(R"({"operations":[]})"));
    Json roots = Json::makeArray(); for ( int i = 0; i < 64; ++i ) roots.array.push_back(Json::makeString("resources"));
    for ( int i = 0; i < 8; ++i ) { Json op = object(R"({"op":"bakeLighting"})"); op.set("resourceRoots", roots); repeated.object.at("request").object.at("operations").array.push_back(op); }
    const auto admitted = call("sed_plan", repeated);
    check(admitted.find("outputSha256") != nullptr, "repeated resource roots do not recursively scan unused descendants");
    Json forbidden = requestArgs("level.jkl", object(R"({"operations":[{"op":"bakeLighting","resourceRoots":[]}]})"));
    forbidden.object.at("request").object.at("operations").array.front().set("resourceRoots", Json::makeArray());
    forbidden.object.at("request").object.at("operations").array.front().object.at("resourceRoots").array.push_back(Json::makeString(outside.string()));
    check(stringField(call("sed_plan", forbidden, true), "code") == "outsideWorkspace", "initial resource-root admission remains enforced");
    g_resourceRoots.push_back(outside);
    (void)call("sed_plan", forbidden);
    g_resourceRoots.clear();
}
void communityParityRoutes()
{
    // 1. sed_level_metrics matches red-agent level-metrics verbatim.
    const auto cliMetrics = sed_agent::runCommand("level-metrics", { (g_workspace / "level.jkl").string() });
    const auto mcpMetrics = call("sed_level_metrics", args("level.jkl"));
    check(sed_agent::toJsonString(cliMetrics) == sed_agent::toJsonString(mcpMetrics),
        "sed_level_metrics matches CLI level-metrics verbatim");

    // 2. sed_model_lint with parsec=true matches CLI model-lint --parsec.
    const fs::path relayCopy = g_workspace / "relay_parity.3do";
    writeFile(relayCopy, sed_agent::readFileBytes(fs::path(NATIVE_RELAY_FIXTURE)));
    const auto cliLint = sed_agent::runCommand("model-lint", { "--parsec", relayCopy.string() });
    Json lintArgs = Json::makeObject();
    Json lintPaths = Json::makeArray();
    lintPaths.array.push_back(Json::makeString("relay_parity.3do"));
    lintArgs.set("paths", std::move(lintPaths));
    lintArgs.set("parsec", Json::makeBool(true));
    const auto mcpLint = call("sed_model_lint", lintArgs);
    check(mcpLint.find("passed") != nullptr && mcpLint.find("assets") != nullptr
        && cliLint.find("passed")->boolean == mcpLint.find("passed")->boolean,
        "sed_model_lint --parsec parity holds against CLI");

    // 3. sed_cog_trace_parse matches CLI cog-trace-parse.
    const fs::path tracePath = g_workspace / "trace.txt";
    writeFile(tracePath, "engine openjkdf2\nrevision abc123\ncogtrace 1.500 0 touched 3 4 2 0\ncogstatus 0 door.cog active 2.0\n");
    const auto cliTrace = sed_agent::runCommand("cog-trace-parse", { tracePath.string(), "abc123" });
    Json traceArgs = args("trace.txt");
    traceArgs.set("expectedRevision", Json::makeString("abc123"));
    const auto mcpTrace = call("sed_cog_trace_parse", traceArgs);
    check(sed_agent::toJsonString(cliTrace) == sed_agent::toJsonString(mcpTrace),
        "sed_cog_trace_parse matches CLI cog-trace-parse verbatim");

    // 4. sed_play_from_here produces valid test JKL matching CLI.
    Json playArgs = args("level.jkl");
    playArgs.set("x", Json::makeNumber(0.0));
    playArgs.set("y", Json::makeNumber(0.0));
    playArgs.set("z", Json::makeNumber(0.0));
    playArgs.set("yawDeg", Json::makeNumber(90.0));
    playArgs.set("output", Json::makeString("play_from_here_mcp.jkl"));
    const auto mcpPlay = call("sed_play_from_here", playArgs);
    const auto cliPlay = sed_agent::runCommand("play-from-here",
        { (g_workspace / "level.jkl").string(), "0", "0", "0", "90", (g_workspace / "play_from_here_cli.jkl").string() });
    check(stringField(mcpPlay, "outputSha256") == stringField(cliPlay, "outputSha256"),
        "sed_play_from_here matches CLI outputSha256 byte-for-byte");

    // 5. sed_cutscene_dialogue_script matches CLI byte-for-byte.
    const Json dlgReq = object(R"({"speed":2.0,"hold":1.0,"once":true,"dialogueCues":[{"uniStringKey":1001,"duration":2.0,"skippable":true}]})");
    Json dlgArgs = Json::makeObject();
    dlgArgs.set("request", dlgReq);
    dlgArgs.set("output", Json::makeString("dialogue_mcp.cog"));
    const auto mcpDlg = call("sed_cutscene_dialogue_script", dlgArgs);
    check(mcpDlg.find("outputSha256") != nullptr && fs::exists(g_workspace / "dialogue_mcp.cog"),
        "sed_cutscene_dialogue_script compiles and publishes retail dialogue COG");

    // 6. sed_model_dissolve writes valid fresh 3DO matching CLI on a single-geoset 3DO.
    const Json singleTerrainReq = object(R"({"schemaVersion":1,"origin":[0,0,0],"cellSize":2.0,"headroom":4.0,"columns":1,"rows":1,"heights":[0],"material":"dflt.mat"})");
    Json singleTerrainArgs = Json::makeObject();
    singleTerrainArgs.set("request", singleTerrainReq);
    singleTerrainArgs.set("output", Json::makeString("single_terrain.3do"));
    (void)call("sed_terrain_3do", singleTerrainArgs);
    Json dissolveArgs = args("single_terrain.3do");
    dissolveArgs.set("output", Json::makeString("single_dissolved_mcp.3do"));
    const auto mcpDissolve = call("sed_model_dissolve", dissolveArgs);
    const auto cliDissolve = sed_agent::runCommand("model-dissolve",
        { (g_workspace / "single_terrain.3do").string(), (g_workspace / "single_dissolved_cli.3do").string() });
    check(stringField(mcpDissolve, "outputSha256") == stringField(cliDissolve, "outputSha256"),
        "sed_model_dissolve matches CLI outputSha256 byte-for-byte");

    // 7. sed_terrain_3do_tiles with radial sculpt stroke writes seamless tiles.
    const Json tileReq = object(R"({"origin":[0,0,0],"cellSize":2.0,"headroom":4.0,"columns":2,"rows":2,"heights":[0,0,0,0],"tileCells":1,"sculptStrokes":[{"centerX":1.0,"centerY":1.0,"radius":2.0,"strength":0.5,"op":"raise"}]})");
    Json tileArgs = Json::makeObject();
    tileArgs.set("request", tileReq);
    tileArgs.set("output", Json::makeString("terrain_tiles_mcp"));
    const auto mcpTiles = call("sed_terrain_3do_tiles", tileArgs);
    check(mcpTiles.find("tileCount") && mcpTiles.find("tileCount")->number == 4.0,
        "sed_terrain_3do_tiles exports 4 per-sector terrain tiles");

    // 8. sed_apply + sed_query end-to-end with new patch ops + new query collections + sed_convert --strip-do-not-export.
    const auto levelSed = g_workspace / "parity_community.sed";
    (void)sed_agent::runCommand("new", { levelSed.string(), "jk" });
    const std::string sedBytes = sed_agent::readFileBytes(levelSed);
    Json patch = object(R"({
        "schemaVersion": 1,
        "operations": [
            {"op": "addLight", "position": [0, 0, 0.5], "rgb": [1, 1, 1], "intensity": 1.0, "range": 5.0},
            {"op": "setSpotlight", "light": 0, "direction": [0, 0, -1], "innerConeDeg": 20, "outerConeDeg": 45},
            {"op": "setLightingAdjustment", "sector": 0, "surface": 0, "corner": 0, "rgb": [0.2, 0.2, 0.2]},
            {"op": "relightSurfaces", "surfaces": [[0, 0]]},
            {"op": "setEmissiveOverride", "material": "glow.mat", "enabled": true, "rgb": [1, 0.5, 0], "intensity": 1.5, "range": 6.0},
            {"op": "setExtendedRgbLightingForJk", "enabled": true},
            {"op": "registerLinkedPrefab", "name": "box1", "sectors": [0]},
            {"op": "compileCsgBrushes", "brushes": [{"op": "add", "min": [10, 0, 0], "max": [14, 4, 4]}], "autoAdjoin": true},
            {"op": "upsertSelectionSet", "name": "main", "sectors": [0]},
            {"op": "setEditorFlags", "sectors": [1], "pinned": true, "doNotExport": true},
            {"op": "buildOptimizedTerrain", "origin": [30, 0, 0], "cellSize": 2.0, "headroom": 4.0, "columns": 2, "rows": 2, "heights": [0, 0, 0, 0]},
            {"op": "buildFlowingWater", "sectors": [0], "thrustSpeed": 1.25},
            {"op": "scatterThings", "surfaces": [[0, 0]], "templates": ["crate"], "seed": 7, "count": 2, "minSpacing": 0.1, "wallClearance": 0.05},
            {"op": "ensureLogicalCogBindings"}
        ]
    })");
    patch.set("inputSha256", Json::makeString(sed_agent::sha256Hex(sedBytes)));
    Json applyArgs = requestArgs("parity_community.sed", patch);
    applyArgs.set("output", Json::makeString("parity_community_out.sed"));
    const auto applied = call("sed_apply", applyArgs);
    check(applied.find("outputSha256") != nullptr && fs::exists(g_workspace / "parity_community_out.sed"),
        "sed_apply executes all new community parity patch operations cleanly");

    for ( const char* coll : { "selectionSets", "linkedPrefabs", "emissiveOverrides", "lightingAdjustments", "logicalCogBindings" } )
    {
        Json q = Json::makeObject();
        q.set("collection", Json::makeString(coll));
        const auto qr = call("sed_query", requestArgs("parity_community_out.sed", q));
        check(qr.find("items") && qr.find("items")->type == Json::Type::Array && !qr.find("items")->array.empty(),
            std::string("sed_query returns non-empty collection: ") + coll);
    }
    Json hopQ = object(R"({"collection":"adjoinHops","seedSectors":[0],"maxHops":1})");
    const auto hopRes = call("sed_query", requestArgs("parity_community_out.sed", hopQ));
    check(hopRes.find("items") && !hopRes.find("items")->array.empty(),
        "sed_query adjoinHops returns reachable sectors");

    // Verify sed_convert stripDoNotExport omits sector 1 (marked doNotExport=true above).
    Json convArgs = args("parity_community_out.sed");
    convArgs.set("output", Json::makeString("parity_stripped.jkl"));
    convArgs.set("stripDoNotExport", Json::makeBool(true));
    const auto convRes = call("sed_convert", convArgs);
    check(convRes.find("strippedDoNotExport") && convRes.find("strippedDoNotExport")->boolean,
        "sed_convert stripDoNotExport strips guide entities on JKL export");

    // Verify sed_diagnose reports jk-extended-rgb-non-retail warning.
    const auto diag = call("sed_diagnose", args("parity_community_out.sed"));
    bool sawRgbWarning = false;
    if ( const auto* issues = diag.find("issues"); issues && issues->type == Json::Type::Array )
    {
        for ( const auto& row : issues->array )
            if ( const auto* c = row.find("code"); c && c->str == "jk-extended-rgb-non-retail" )
                sawRgbWarning = true;
    }
    check(sawRgbWarning, "sed_diagnose emits jk-extended-rgb-non-retail warning on JK level with extendedRgbLightingForJk");

    // 9. Verify the 5 newly exposed MCP parity tools match CLI byte-for-byte.
    {
        // sed_projectile_audit
        Json paArgs = args("level.jkl");
        paArgs.set("game", Json::makeString("jk"));
        const auto mcpPa = call("sed_projectile_audit", paArgs);
        const auto cliPa = sed_agent::runCommand("projectile-audit", { (g_workspace / "level.jkl").string(), "jk" });
        check(sed_agent::toJsonString(mcpPa) == sed_agent::toJsonString(cliPa),
            "sed_projectile_audit matches CLI output byte-for-byte");

        // sed_mots_bake_delta
        const auto motsDay = g_workspace / "mots_day.jkl";
        const auto motsNight = g_workspace / "mots_night.jkl";
        (void)sed_agent::runCommand("new", { motsDay.string(), "mots" });
        writeFile(motsNight, sed_agent::readFileBytes(motsDay));
        Json mbdArgs = Json::makeObject();
        mbdArgs.set("dayPath", Json::makeString("mots_day.jkl"));
        mbdArgs.set("nightPath", Json::makeString("mots_night.jkl"));
        const auto mcpMbd = call("sed_mots_bake_delta", mbdArgs);
        const auto cliMbd = sed_agent::runCommand("mots-bake-delta", { motsDay.string(), motsNight.string() });
        check(sed_agent::toJsonString(mcpMbd) == sed_agent::toJsonString(cliMbd),
            "sed_mots_bake_delta matches CLI output byte-for-byte");

        // sed_mots_jk_light and sed_model_arch_bake: plan parity, then a reviewed publish.
        // A new MotS level has an empty surface table; the domain tests cover reduction itself.
        const auto mjl = g_workspace / "mots_light.jkl";
        writeFile(mjl, sed_agent::readFileBytes(motsDay));
        Json mjlArgs = Json::makeObject();
        mjlArgs.set("path", Json::makeString("mots_light.jkl"));
        mjlArgs.set("profile", Json::makeString("peak"));
        const auto mcpMjl = call("sed_mots_jk_light", mjlArgs);
        const auto cliMjl = sed_agent::runCommand("mots-jk-light", { mjl.string(), "peak" });
        check(sed_agent::toJsonString(mcpMjl) == sed_agent::toJsonString(cliMjl),
            "sed_mots_jk_light plan matches CLI output byte-for-byte");
        mjlArgs.set("output", Json::makeString("mots_light_jk.jkl"));
        mjlArgs.set("expectedOutputSha256", Json::makeString(stringField(cliMjl, "outputSha256")));
        const auto publishedMjl = call("sed_mots_jk_light", mjlArgs);
        check(fs::exists(g_workspace / "mots_light_jk.jkl")
                && sed_agent::sha256Hex(sed_agent::readFileBytes(g_workspace / "mots_light_jk.jkl"))
                    == stringField(cliMjl, "outputSha256"),
            "sed_mots_jk_light publishes the reviewed bytes");
        Json archArgs = Json::makeObject();
        archArgs.set("path", Json::makeString("mots_light.jkl"));
        archArgs.set("thingRow", Json::makeNumber(0));
        archArgs.set("model", Json::makeString("missing.3do"));
        archArgs.set("profile", Json::makeString("mono"));
        (void)call("sed_model_arch_bake", archArgs, true);
        archArgs.set("thingRow", Json::makeNumber(-1));
        (void)call("sed_model_arch_bake", archArgs, true);

        // sed_item_placement_check
        const auto ipcJkl = g_workspace / "ipc_level.jkl";
        (void)sed_agent::runCommand("new", { ipcJkl.string(), "jk" });
        const std::string ipcSha = sed_agent::sha256Hex(sed_agent::readFileBytes(ipcJkl));
        const auto ipcWithThing = g_workspace / "ipc_with_thing.jkl";
        Json addThingPatch = object(R"({"schemaVersion":1,"operations":[{"op":"defineTemplate","name":"crate_test","parent":"none","values":{"collide":"1"}},{"op":"addThing","name":"crate_test","template":"crate_test","sector":0,"position":[0,0,0.2]}]})");
        addThingPatch.set("inputSha256", Json::makeString(ipcSha));
        Json addThingArgs = requestArgs("ipc_level.jkl", addThingPatch);
        addThingArgs.set("output", Json::makeString("ipc_with_thing.jkl"));
        (void)call("sed_apply", addThingArgs);
        const auto ipcGob = g_workspace / "ipc_assets.gob";
        writeFile(ipcGob, sed::assets::buildGobBytes({ { "misc\\readme.txt", "ok" } }));
        Json ipcReq = object(R"({"schemaVersion":1,"things":[0]})");
        Json archives = Json::makeArray();
        archives.array.push_back(bound("ipc_assets.gob"));
        ipcReq.set("resourceArchives", archives);
        const auto mcpIpc = call("sed_item_placement_check", requestArgs("ipc_with_thing.jkl", ipcReq));
        Json cliIpcReq = ipcReq;
        cliIpcReq.object.at("resourceArchives").array[0].set("path", Json::makeString(ipcGob.string()));
        const auto ipcReqFile = g_workspace / "ipc_req.json";
        writeFile(ipcReqFile, sed_agent::toJsonString(cliIpcReq));
        const auto cliIpc = sed_agent::runCommand("item-placement-check", { ipcWithThing.string(), ipcReqFile.string() });
        check(sed_agent::toJsonString(mcpIpc) == sed_agent::toJsonString(cliIpc),
            "sed_item_placement_check matches CLI output byte-for-byte");

        // sed_cog_templates & sed_cog_template_write
        const auto libDir = g_workspace / "cog_tpl_lib";
        fs::create_directories(libDir);
        const auto catalogSets = sed::assets::cogTemplateCatalog();
        if ( !catalogSets.empty() )
        {
            const auto& firstSet = catalogSets.front();
            for ( const auto& sc : firstSet.scripts )
            {
                writeFile(libDir / sc.file, "# dummy cog\nsymbols\nend\ncode\nend\n");
            }
            writeFile(libDir / std::string(sed::assets::kCogTemplateRows), "dummy_tpl none\n");
            Json listArgs = Json::makeObject();
            listArgs.set("library", Json::makeString("cog_tpl_lib"));
            const auto mcpList = call("sed_cog_templates", listArgs);
            const auto cliList = sed_agent::runCommand("cog-templates", { "-", libDir.string() });
            check(sed_agent::toJsonString(mcpList) == sed_agent::toJsonString(cliList),
                "sed_cog_templates matches CLI output byte-for-byte");

            Json writeArgs = Json::makeObject();
            writeArgs.set("set", Json::makeString(firstSet.id));
            writeArgs.set("projectDir", Json::makeString("cog_tpl_proj"));
            writeArgs.set("library", Json::makeString("cog_tpl_lib"));
            const auto mcpWrite = call("sed_cog_template_write", writeArgs);
            check(mcpWrite.find("ok") && mcpWrite.find("ok")->boolean
                    && fs::exists(g_workspace / "cog_tpl_proj" / "cog" / firstSet.scripts.front().file),
                "sed_cog_template_write copies template set into workspace project folder");
        }

        // sed_export_sectors_model (both 3DO and OBJ)
        Json exp3doArgs = requestArgs("level.jkl", object(R"({"sectors":[0]})"));
        exp3doArgs.set("output", Json::makeString("exported_sec0.3do"));
        const auto mcp3do = call("sed_export_sectors_model", exp3doArgs);
        const auto expReqFile = g_workspace / "exp_sec0.json";
        writeFile(expReqFile, R"({"sectors":[0]})");
        const auto cli3do = sed_agent::runCommand("export-sectors-model",
            { (g_workspace / "level.jkl").string(), expReqFile.string(), (g_workspace / "exported_sec0_cli.3do").string() });
        check(stringField(mcp3do, "outputSha256") == stringField(cli3do, "outputSha256")
                && fs::exists(g_workspace / "exported_sec0.3do"),
            "sed_export_sectors_model 3DO matches CLI outputSha256 byte-for-byte");

        Json expObjArgs = requestArgs("level.jkl", object(R"({"sectors":[0],"format":"obj"})"));
        expObjArgs.set("output", Json::makeString("exported_sec0.obj"));
        const auto mcpObj = call("sed_export_sectors_model", expObjArgs);
        check(mcpObj.find("ok") && mcpObj.find("ok")->boolean
                && sed_agent::readFileBytes(g_workspace / "exported_sec0.obj").find("usemtl ") != std::string::npos,
            "sed_export_sectors_model OBJ exports valid Wavefront OBJ text");

        // sed_model_clip_sectors (clip exported_sec0.3do against level.jkl + place Things into new level)
        Json clipArgs = requestArgs("level.jkl", object(R"({"namePrefix":"secclip","sortWalkableFacesFirst":true,"placeThings":true})"));
        clipArgs.set("modelPath", Json::makeString("exported_sec0.3do"));
        clipArgs.set("output", Json::makeString("clipped_parts"));
        clipArgs.set("levelOutput", Json::makeString("level_clipped.jkl"));
        const auto mcpClip = call("sed_model_clip_sectors", clipArgs);
        check(mcpClip.find("ok") && mcpClip.find("ok")->boolean
                && mcpClip.find("partCount") && mcpClip.find("partCount")->number >= 1.0
                && fs::exists(g_workspace / "level_clipped.jkl"),
            "sed_model_clip_sectors clips 3DO to sectors and publishes updated level");

        // buildArchitecturalRelief + carveWallFixture via sed_plan (surface 2 is a wall in the starter cube)
        const auto lumenPlan = call("sed_plan", requestArgs("level.jkl", object(R"({
            "operations": [
                {"op": "buildArchitecturalRelief", "sector": 0, "surface": 2, "pilasters": true, "plinth": true, "cornice": true},
                {"op": "carveWallFixture", "sector": 0, "surface": 2, "width": 0.3, "height": 0.3, "lightMode": 0, "addPointLight": true}
            ]
        })")));
        check(lumenPlan.find("ok") && lumenPlan.find("ok")->boolean,
            "buildArchitecturalRelief and carveWallFixture plan cleanly via sed_plan");

        // uvDiagnostic: "asymmetric-f" via sed_snapshot
        Json asymArgs = requestArgs("level.jkl", object(R"({"width":64,"height":64,"uvDiagnostic":"asymmetric-f"})"));
        asymArgs.set("output", Json::makeString("asym_f.png"));
        const auto mcpAsym = call("sed_snapshot", asymArgs);
        check(mcpAsym.find("ok") && mcpAsym.find("ok")->boolean
                && stringField(mcpAsym, "uvDiagnostic") == "asymmetric-f"
                && fs::exists(g_workspace / "asym_f.png"),
            "sed_snapshot accepts uvDiagnostic='asymmetric-f' non-destructively");

        // World-space raytraced 3DO vertex-AO & bounce baking via sed_model_lighting_plan
        const auto inspExported = call("sed_model_lighting_inspect", object(R"({"path":"exported_sec0.3do"})"));
        const std::string expSha = stringField(inspExported, "inputSha256");
        Json wbReq = object(R"({
            "schemaVersion": 1,
            "profile": "jk",
            "worldBake": {
                "level": "level.jkl",
                "sector": 0,
                "position": [0, 0, 0],
                "aoSamples": 16,
                "aoStrength": 0.5,
                "skyBounceIntensity": 0.2,
                "wallBounceStrength": 0.3,
                "relativeToSectorAmbient": true
            }
        })");
        wbReq.set("inputSha256", Json::makeString(expSha));
        const auto wbPlan = call("sed_model_lighting_plan", requestArgs("exported_sec0.3do", wbReq));
        check(wbPlan.find("ok") && wbPlan.find("ok")->boolean
                && stringField(wbPlan, "coordinateSpace") == "world-space-raytraced"
                && wbPlan.find("worldBake") != nullptr,
            "sed_model_lighting_plan runs world-space raytraced AO & bounce baking against a level");

        // sed_craft_audit CLI <-> MCP byte-for-byte parity
        const auto mcpCraft = call("sed_craft_audit", object(R"({"path":"level.jkl"})"));
        const auto cliCraft = sed_agent::runCommand("craft-audit", { (g_workspace / "level.jkl").string() });
        check(sed_agent::toJsonString(mcpCraft) == sed_agent::toJsonString(cliCraft)
                && mcpCraft.find("craftScore") != nullptr && mcpCraft.find("grade") != nullptr,
            "sed_craft_audit matches CLI craft-audit output byte-for-byte");

        // sed_player_view_audit CLI <-> MCP byte-for-byte parity, and its files stay in the workspace
        const auto mcpView = call("sed_player_view_audit", object(R"({"path":"level.jkl"})"));
        const auto cliView = sed_agent::runCommand("player-view-audit", { (g_workspace / "level.jkl").string() });
        check(sed_agent::toJsonString(mcpView) == sed_agent::toJsonString(cliView)
                && mcpView.find("reach") != nullptr && mcpView.find("counts") != nullptr,
            "sed_player_view_audit matches CLI player-view-audit output byte-for-byte");
        writeFile(g_workspace / "view_assets.gob", sed::assets::buildGobBytes({ { "misc\\readme.txt", "ok" } }));
        Json viewRequest = object(R"({"schemaVersion":1,"gobs":["view_assets.gob"],"climb":1.2,"limit":3})");
        const auto mcpViewSet = call("sed_player_view_audit", requestArgs("level.jkl", viewRequest));
        viewRequest.object.at("gobs").array.at(0) = Json::makeString((g_workspace / "view_assets.gob").string());
        const auto viewRequestFile = g_workspace / "view_request.json";
        writeFile(viewRequestFile, sed_agent::toJsonString(viewRequest));
        const auto cliViewSet = sed_agent::runCommand(
            "player-view-audit", { (g_workspace / "level.jkl").string(), viewRequestFile.string() });
        check(sed_agent::toJsonString(mcpViewSet) == sed_agent::toJsonString(cliViewSet)
                && mcpViewSet.object.at("settings").object.at("climb").number == 1.2,
            "sed_player_view_audit passes its settings on");
        (void)call("sed_player_view_audit", object(R"({"path":"level.jkl","request":[]})"), true);
        (void)call("sed_player_view_audit", object(R"({"path":"level.jkl","request":{"unknown":1}})"), true);
        for ( const char* key : { "gobs", "resourceRoots", "templateSource" } )
        {
            const auto away = Json::makeString((g_workspace.parent_path() / "outside.dat").string());
            Json request = Json::makeObject();
            Json list = Json::makeArray();
            list.array.push_back(away);
            request.set(key, std::string(key) == "templateSource" ? away : list);
            check(stringField(call("sed_player_view_audit", requestArgs("level.jkl", request), true), "code")
                    == "outsideWorkspace",
                std::string("sed_player_view_audit keeps ") + key + " inside the workspace");
        }

        // sed_ride_audit CLI <-> MCP byte-for-byte parity, with and without a route
        const auto mcpRide = call("sed_ride_audit", object(R"({"path":"level.jkl"})"));
        const auto cliRide = sed_agent::runCommand("ride-audit", { (g_workspace / "level.jkl").string() });
        check(sed_agent::toJsonString(mcpRide) == sed_agent::toJsonString(cliRide)
                && mcpRide.find("findings") != nullptr && mcpRide.find("notChecked") != nullptr,
            "sed_ride_audit matches CLI ride-audit output byte-for-byte");
        const std::string rideRequest = R"({"route":{"points":[[0.5,0.5,0.5],[0.6,0.5,0.5]],"closed":false}})";
        writeFile(g_workspace / "ride-request.json", rideRequest);
        Json rideArguments = object(R"({"path":"level.jkl"})");
        rideArguments.set("request", object(rideRequest));
        const auto mcpLap = call("sed_ride_audit", rideArguments);
        const auto cliLap = sed_agent::runCommand(
            "ride-audit", { (g_workspace / "level.jkl").string(), (g_workspace / "ride-request.json").string() });
        check(sed_agent::toJsonString(mcpLap) == sed_agent::toJsonString(cliLap)
                && mcpLap.find("route") != nullptr && mcpLap.find("route")->find("checked")->boolean,
            "sed_ride_audit rides the same route through both");
        for ( const char* const outsideFile : { R"({"templateSource":{"path":"../outside.tpl","sha256":"00"}})", R"({"gobs":["../outside.gob"]})",
                  R"({"resourceRoots":["../outside"]})" } )
        {
            rideArguments.set("request", object(outsideFile));
            check(stringField(call("sed_ride_audit", rideArguments, true), "code") == "outsideWorkspace",
                "sed_ride_audit keeps the game's files inside the admitted roots");
        }

        // The thingLights query goes through sed_query like any other collection.
        {
            const std::string lightsText = R"({"schemaVersion":1,"collection":"thingLights","yawSteps":4,"pitchDegrees":[0]})";
            const auto lightsFile = g_workspace / "thing_lights_query.json";
            writeFile(lightsFile, lightsText);
            const auto mcpLights = call("sed_query", requestArgs("level.jkl", object(lightsText)));
            const auto cliLights = sed_agent::runCommand("query", { (g_workspace / "level.jkl").string(), lightsFile.string() });
            check(sed_agent::toJsonString(mcpLights) == sed_agent::toJsonString(cliLights)
                    && stringField(mcpLights, "collection") == "thingLights" && mcpLights.find("sources") != nullptr,
                "sed_query thingLights matches CLI query output byte-for-byte");
            (void)call("sed_query", requestArgs("level.jkl", object(R"({"collection":"thingLights","reserve":99})")), true);
        }

        // sed_fog_profile and sed_fog_check: plan parity, a reviewed publish, check parity, and files kept in the workspace
        const std::string fogRequestText =
            R"({"schemaVersion":1,"fog":{"color":[176,190,214],"start":-1.5,"end":40},"sectorGroups":[{"sectors":[0],"end":9}]})";
        const auto fogRequestFile = g_workspace / "fog_request.json";
        writeFile(fogRequestFile, fogRequestText);
        Json fogArgs = requestArgs("level.jkl", object(fogRequestText));
        const auto mcpFogPlan = call("sed_fog_profile", fogArgs);
        const auto cliFogPlan = sed_agent::runCommand("fog-profile", { (g_workspace / "level.jkl").string(), fogRequestFile.string() });
        check(sed_agent::toJsonString(mcpFogPlan) == sed_agent::toJsonString(cliFogPlan)
                && mcpFogPlan.find("text") != nullptr && !fs::exists(g_workspace / "fog_out.json"),
            "sed_fog_profile plan matches CLI fog-profile output byte-for-byte and writes nothing");
        fogArgs.set("output", Json::makeString("fog_out.json"));
        fogArgs.set("expectedOutputSha256", Json::makeString(stringField(cliFogPlan, "outputSha256")));
        const auto publishedFog = call("sed_fog_profile", fogArgs);
        check(fs::exists(g_workspace / "fog_out.json")
                && sed_agent::sha256Hex(sed_agent::readFileBytes(g_workspace / "fog_out.json"))
                    == stringField(cliFogPlan, "outputSha256")
                && sed_agent::readFileBytes(g_workspace / "fog_out.json") == stringField(cliFogPlan, "text"),
            "sed_fog_profile publishes the reviewed bytes");
        (void)call("sed_fog_profile", fogArgs, true);
        Json fogHalf = requestArgs("level.jkl", object(fogRequestText));
        fogHalf.set("output", Json::makeString("fog_half.json"));
        (void)call("sed_fog_profile", fogHalf, true);
        (void)call("sed_fog_profile", object(R"({"path":"level.jkl"})"), true);
        (void)call("sed_fog_profile", object(R"({"path":"level.jkl","request":[]})"), true);
        Json fogCheckArgs = object(R"({"path":"level.jkl","fog":"fog_out.json"})");
        const auto mcpFogCheck = call("sed_fog_check", fogCheckArgs);
        const auto cliFogCheck = sed_agent::runCommand(
            "fog-check", { (g_workspace / "level.jkl").string(), (g_workspace / "fog_out.json").string() });
        check(sed_agent::toJsonString(mcpFogCheck) == sed_agent::toJsonString(cliFogCheck)
                && mcpFogCheck.find("fogs") != nullptr && mcpFogCheck.find("engine") != nullptr,
            "sed_fog_check matches CLI fog-check output byte-for-byte");
        fogCheckArgs.set("request", object(R"({"probes":[{"sector":0}],"distances":[4,16]})"));
        const auto fogCheckRequestFile = g_workspace / "fog_check_request.json";
        writeFile(fogCheckRequestFile, R"({"probes":[{"sector":0}],"distances":[4,16]})");
        const auto mcpFogProbe = call("sed_fog_check", fogCheckArgs);
        const auto cliFogProbe = sed_agent::runCommand("fog-check",
            { (g_workspace / "level.jkl").string(), (g_workspace / "fog_out.json").string(), fogCheckRequestFile.string() });
        check(sed_agent::toJsonString(mcpFogProbe) == sed_agent::toJsonString(cliFogProbe)
                && mcpFogProbe.object.at("probes").array.size() == 1,
            "sed_fog_check passes its request on");
        (void)call("sed_fog_check", object(R"({"path":"level.jkl"})"), true);
        (void)call("sed_fog_check", object(R"({"path":"level.jkl","fog":"fog_out.json","request":[]})"), true);
        (void)call("sed_fog_check", object(R"({"path":"level.jkl","fog":"fog_out.json","request":{"unknown":1}})"), true);
        {
            const auto away = (g_workspace.parent_path() / "outside.json").string();
            Json outsideFog = object(R"({"path":"level.jkl"})");
            outsideFog.set("fog", Json::makeString(away));
            check(stringField(call("sed_fog_check", outsideFog, true), "code") == "outsideWorkspace",
                "sed_fog_check keeps the fog file inside the workspace");
            Json mergeRequest = object(fogRequestText);
            mergeRequest.set("mergeFrom", Json::makeString(away));
            check(stringField(call("sed_fog_profile", requestArgs("level.jkl", mergeRequest), true), "code") == "outsideWorkspace",
                "sed_fog_profile keeps mergeFrom inside the workspace");
            Json outsideOut = requestArgs("level.jkl", object(fogRequestText));
            outsideOut.set("output", Json::makeString(away));
            outsideOut.set("expectedOutputSha256", Json::makeString(stringField(cliFogPlan, "outputSha256")));
            check(stringField(call("sed_fog_profile", outsideOut, true), "code") == "outsideWorkspace",
                "sed_fog_profile keeps its output inside the workspace");
        }

        // PR4 CLI <-> MCP byte-for-byte parity & workspace confinement (coop-audit, mp-flow-audit, openjkdf2-verify-plan)
        const auto mcpCoop = call("sed_coop_audit", object(R"({"path":"level.jkl"})"));
        const auto cliCoop = sed_agent::runCommand("coop-audit", { (g_workspace / "level.jkl").string() });
        check(sed_agent::toJsonString(mcpCoop) == sed_agent::toJsonString(cliCoop)
                && mcpCoop.find("sharedStarts") != nullptr && mcpCoop.find("respawnProbes") != nullptr,
            "sed_coop_audit matches CLI coop-audit byte-for-byte");
        {
            Json outsideEp = Json::makeObject();
            outsideEp.set("episodePath", Json::makeString((g_workspace.parent_path() / "outside.jk").string()));
            check(stringField(call("sed_coop_audit", requestArgs("level.jkl", outsideEp), true), "code")
                    == "outsideWorkspace",
                "sed_coop_audit keeps episodePath inside the workspace");
        }

        const auto mcpMpFlow = call("sed_mp_flow_audit", object(R"({"path":"level.jkl"})"));
        const auto cliMpFlow = sed_agent::runCommand("mp-flow-audit", { (g_workspace / "level.jkl").string() });
        check(sed_agent::toJsonString(mcpMpFlow) == sed_agent::toJsonString(cliMpFlow)
                && mcpMpFlow.find("losMatrix") != nullptr && mcpMpFlow.find("portalHopMatrix") != nullptr,
            "sed_mp_flow_audit matches CLI mp-flow-audit byte-for-byte");
        {
            Json outsideCs = Json::makeObject();
            outsideCs.set("cogStringsPath", Json::makeString((g_workspace.parent_path() / "outside.uni").string()));
            check(stringField(call("sed_mp_flow_audit", requestArgs("level.jkl", outsideCs), true), "code")
                    == "outsideWorkspace",
                "sed_mp_flow_audit keeps cogStringsPath inside the workspace");
        }

        const auto mcpVerify = call("sed_openjkdf2_verify_plan", object(R"({"path":"level.jkl"})"));
        const auto cliVerify = sed_agent::runCommand("openjkdf2-verify-plan", { (g_workspace / "level.jkl").string() });
        check(sed_agent::toJsonString(mcpVerify) == sed_agent::toJsonString(cliVerify)
                && mcpVerify.find("plan") != nullptr,
            "sed_openjkdf2_verify_plan matches CLI openjkdf2-verify-plan byte-for-byte");
        {
            Json outsideFog = Json::makeObject();
            outsideFog.set("fogJsonPath", Json::makeString((g_workspace.parent_path() / "fog.json").string()));
            check(stringField(call("sed_openjkdf2_verify_plan", requestArgs("level.jkl", outsideFog), true), "code")
                    == "outsideWorkspace",
                "sed_openjkdf2_verify_plan keeps fogJsonPath inside the workspace");
        }

        // Batch A + Batch B CLI <-> MCP parity routes
        const auto mcpCogWiring = call("sed_cog_wiring_graph", object(R"({"path":"level.jkl"})"));
        const auto cliCogWiring = sed_agent::runCommand("cog-wiring-graph", { (g_workspace / "level.jkl").string() });
        check(sed_agent::toJsonString(mcpCogWiring) == sed_agent::toJsonString(cliCogWiring)
                && mcpCogWiring.find("nodes") != nullptr && mcpCogWiring.find("tethers") != nullptr,
            "sed_cog_wiring_graph matches CLI cog-wiring-graph byte-for-byte");

        const auto mcpLightLoss = call("sed_light_loss_cuts", object(R"({"path":"level.jkl"})"));
        const auto cliLightLoss = sed_agent::runCommand("light-loss-cuts", { (g_workspace / "level.jkl").string() });
        check(sed_agent::toJsonString(mcpLightLoss) == sed_agent::toJsonString(cliLightLoss)
                && mcpLightLoss.find("analyzedCount") != nullptr,
            "sed_light_loss_cuts read-only analysis matches CLI light-loss-cuts byte-for-byte");

        const auto mcpUvAlign = call("sed_uv_align_edge", object(R"({
            "path": "level.jkl",
            "request": { "mode": "bottom", "texelsPerUnit": 64.0 },
            "output": "uv_aligned.jkl"
        })"));
        check(mcpUvAlign.find("ok") && mcpUvAlign.find("ok")->boolean
                && mcpUvAlign.find("surfacesAligned")->number >= 6 && fs::exists(g_workspace / "uv_aligned.jkl"),
            "sed_uv_align_edge aligns surfaces and writes output level");

        const auto mcpSplitFaces = call("sed_split_oversized_faces", object(R"({
            "path": "level.jkl",
            "request": { "maxCorners": 24 },
            "output": "split_faces.jkl"
        })"));
        check(mcpSplitFaces.find("ok") && mcpSplitFaces.find("ok")->boolean
                && fs::exists(g_workspace / "split_faces.jkl"),
            "sed_split_oversized_faces runs cleanly and writes output level");

        const auto mcpCarve = call("sed_carve_polygon", object(R"({
            "path": "level.jkl",
            "request": { "center": [0.0, 0.0], "radius": 0.4, "sides": 4, "zMin": -1.0, "zMax": 1.0, "wallMaterial": "dflt.mat" },
            "output": "carved.jkl"
        })"));
        check(mcpCarve.find("ok") && mcpCarve.find("ok")->boolean
                && mcpCarve.find("interiorPiecesDeleted")->number >= 1
                && fs::exists(g_workspace / "carved.jkl"),
            "sed_carve_polygon carves convex prism atomically");

        const auto mcpFloorplan = call("sed_export_floorplan", object(R"({
            "path": "level.jkl",
            "request": { "mode": "floorplan", "width": 128, "height": 128, "theme": "black-on-white" },
            "output": "floorplan.png"
        })"));
        check(mcpFloorplan.find("ok") && mcpFloorplan.find("ok")->boolean
                && mcpFloorplan.find("renderedSectorCount")->number >= 1
                && fs::exists(g_workspace / "floorplan.png"),
            "sed_export_floorplan renders China-ink floorplan PNG");

        const auto mcpHeightmap = call("sed_export_floorplan", object(R"({
            "path": "level.jkl",
            "request": { "mode": "heightmap16", "width": 128, "height": 128 },
            "output": "heightmap16.png"
        })"));
        check(mcpHeightmap.find("ok") && mcpHeightmap.find("ok")->boolean
                && fs::exists(g_workspace / "heightmap16.png"),
            "sed_export_floorplan renders 16-bit heightmap PNG");

        writeFile(g_workspace / "prov.tpl", "none none\n_base none size=0.5\nchild _base size=1.0 health=50\n");
        const auto mcpProv = call("sed_template_provenance", object(R"({
            "path": "level.jkl",
            "request": { "templateName": "child", "templateSource": "prov.tpl" }
        })"));
        check(mcpProv.find("ok") && mcpProv.find("ok")->boolean
                && mcpProv.find("chain")->array.size() == 2
                && mcpProv.find("fieldCount")->number >= 2,
            "sed_template_provenance resolves root-to-leaf inheritance chain");

        // Create minimal valid indexed8 MAT + CMP fixture to verify sed_mat_convert_16bit
        sed::assets::CmpPalette pal{};
        pal[0] = { 0, 0, 0 };
        pal[1] = { 240, 80, 40 };
        std::string cmpBytes(832 + 64 * 256, '\0');
        std::memcpy(cmpBytes.data(), "CMP ", 4);
        cmpBytes[4] = 30;
        for ( std::size_t i = 0; i < 256; ++i )
        {
            cmpBytes[64 + i * 3 + 0] = static_cast<char>(pal[i].r);
            cmpBytes[64 + i * 3 + 1] = static_cast<char>(pal[i].g);
            cmpBytes[64 + i * 3 + 2] = static_cast<char>(pal[i].b);
        }
        writeFile(g_workspace / "test_conv.cmp", cmpBytes);
        sed::assets::RgbaImage img{};
        img.width = 8;
        img.height = 8;
        img.rgba.resize(8u * 8u * 4u);
        for ( std::size_t p = 0; p < 64; ++p )
        {
            img.rgba[p * 4 + 0] = 240;
            img.rgba[p * 4 + 1] = 80;
            img.rgba[p * 4 + 2] = 40;
            img.rgba[p * 4 + 3] = 255;
        }
        sed::assets::IndexedMatOptions mbo{};
        mbo.mipmaps = 1;
        mbo.dither = false;
        const auto builtMat = sed::assets::buildIndexedMat({ img }, pal, mbo);
        writeFile(g_workspace / "test_idx8.mat",
            std::string(reinterpret_cast<const char*>(builtMat.bytes.data()), builtMat.bytes.size()));

        const auto mcpMat16 = call("sed_mat_convert_16bit", object(R"({
            "request": { "matPath": "test_idx8.mat", "cmpPath": "test_conv.cmp", "levelCmpPath": "test_conv.cmp" },
            "output": "test_rgb565.mat"
        })"));
        check(mcpMat16.find("ok") && mcpMat16.find("ok")->boolean
                && mcpMat16.find("paletteMismatch") != nullptr
                && !mcpMat16.find("paletteMismatch")->find("mismatchWarning")->boolean
                && fs::exists(g_workspace / "test_rgb565.mat"),
            "sed_mat_convert_16bit assesses palette mismatch and promotes indexed8 MAT to 16-bit RGB565");

        // A tinted copy: request.tint multiplies each channel before packing; the planned and written bytes agree.
        const auto mcpTinted = call("sed_mat_convert_16bit", object(R"({
            "request": { "matPath": "test_idx8.mat", "cmpPath": "test_conv.cmp", "tint": [0.25, 0.5, 1.0] },
            "output": "test_rgb565_tinted.mat"
        })"));
        const auto plannedTinted = call("sed_mat_convert_16bit", object(R"({
            "request": { "matPath": "test_idx8.mat", "cmpPath": "test_conv.cmp", "tint": [0.25, 0.5, 1.0] }
        })"));
        const auto plannedPlain = call("sed_mat_convert_16bit", object(R"({
            "request": { "matPath": "test_idx8.mat", "cmpPath": "test_conv.cmp" }
        })"));
        check(mcpTinted.find("ok") && mcpTinted.find("ok")->boolean
                && mcpTinted.find("tint") && mcpTinted.find("tint")->array.size() == 3
                && mcpTinted.find("fullbrightTexelShare") != nullptr
                && fs::exists(g_workspace / "test_rgb565_tinted.mat")
                && stringField(plannedTinted, "outputSha256")
                    == sed_agent::sha256Hex(sed_agent::readFileBytes(g_workspace / "test_rgb565_tinted.mat"))
                && stringField(plannedTinted, "outputSha256") != stringField(plannedPlain, "outputSha256"),
            "sed_mat_convert_16bit applies request.tint, and the written copy matches the planned bytes");
        call("sed_mat_convert_16bit", object(R"({
            "request": { "matPath": "test_idx8.mat", "cmpPath": "test_conv.cmp", "tint": [1.5, 0.5, 1.0] }
        })"), true);

        // Batch C2 CLI <-> MCP parity routes
        const auto mcpDecal = call("sed_surface_stamp_decal", object(R"({
            "path": "level.jkl",
            "request": {
                "sector": 0, "surface": 0,
                "overrideWidth": 32, "overrideHeight": 32, "mipmaps": 2,
                "matOutputPath": "baked_decal.mat",
                "strokes": [ { "worldCenter": [0.0, 0.0, 0.0], "radiusJku": 0.4, "rgb": [220, 40, 30], "strength": 1.0 } ]
            },
            "output": "decal_stamped.jkl"
        })"));
        check(mcpDecal.find("ok") && mcpDecal.find("ok")->boolean
                && fs::exists(g_workspace / "baked_decal.mat")
                && fs::exists(g_workspace / "decal_stamped.jkl"),
            "sed_surface_stamp_decal bakes deduplicated 16-bit MAT and updates surface UVs");

        const auto mcpAtlas = call("sed_terrain_bake_atlas", object(R"({
            "request": {
                "origin": [0, 0, 0], "cellSize": 1.0, "headroom": 2.0,
                "columns": 1, "rows": 1, "heights": [0],
                "resolution": 64,
                "layers": [
                    { "name": "grass", "solidRgb": [40, 160, 40], "vertexWeights": [1, 1, 0, 0] },
                    { "name": "rock", "solidRgb": [120, 110, 100], "vertexWeights": [0, 0, 1, 1] }
                ]
            },
            "output": "terrain_atlas.mat"
        })"));
        check(mcpAtlas.find("ok") && mcpAtlas.find("ok")->boolean
                && mcpAtlas.find("width")->number == 64
                && fs::exists(g_workspace / "terrain_atlas.mat"),
            "sed_terrain_bake_atlas bakes multi-layer RGB565 terrain MAT");

        const auto mcpConveyor = call("sed_conveyor", object(R"({
            "path": "level.jkl",
            "request": { "surfaces": [ {"sector": 0, "surface": 0} ], "worldDirection": [1, 0, 0], "speed": 1.5 },
            "output": "conveyor.jkl"
        })"));
        check(mcpConveyor.find("ok") && mcpConveyor.find("ok")->boolean
                && fs::exists(g_workspace / "conveyor.jkl"),
            "sed_conveyor wires 00_conveyor.cog on target surface");

        const auto mcpWind = call("sed_wind_tunnel", object(R"({
            "path": "level.jkl",
            "request": { "sectors": [0], "direction": [0, 0, 1], "speed": 4.0 },
            "output": "wind.jkl"
        })"));
        check(mcpWind.find("ok") && mcpWind.find("ok")->boolean
                && fs::exists(g_workspace / "wind.jkl"),
            "sed_wind_tunnel wires red_wind.cog and SectorThrust");

        const auto mcpHazard = call("sed_hazard_sector", object(R"({
            "path": "level.jkl",
            "request": { "sectors": [0], "kind": "lava", "damagePerTick": 12.0, "tickIntervalSec": 0.5 },
            "output": "hazard.jkl"
        })"));
        check(mcpHazard.find("ok") && mcpHazard.find("ok")->boolean
                && fs::exists(g_workspace / "hazard.jkl"),
            "sed_hazard_sector configures lava hazard sector and red_hazard.cog");

        const auto mcpTeleport = call("sed_teleporter", object(R"({
            "path": "level.jkl",
            "request": { "sectorA": 0, "sectorB": 0, "positionA": [-0.3, 0, 0], "positionB": [0.3, 0, 0], "twoWay": true },
            "output": "teleporter.jkl"
        })"));
        check(mcpTeleport.find("ok") && mcpTeleport.find("ok")->boolean
                && mcpTeleport.find("padAThing")->number >= 0
                && mcpTeleport.find("padBThing")->number >= 0
                && fs::exists(g_workspace / "teleporter.jkl"),
            "sed_teleporter spawns ghost pads and wires red_teleport.cog");

        writeFile(g_workspace / "resize.tpl", "none none\nghost none size=0.1 movesize=0.1 height=0.2\n");
        const auto mcpResize = call("sed_thing_resize", object(R"({
            "path": "teleporter.jkl",
            "request": { "thing": 0, "scale": 1.5, "templateSource": "resize.tpl" }
        })"));
        check(mcpResize.find("ok") && mcpResize.find("ok")->boolean
                && stringField(mcpResize, "sourceTemplateName") == "ghost"
                && !stringField(mcpResize, "derivedTemplateName").empty(),
            "sed_thing_resize plans deep scaled variant for Thing 0");

        const auto mcpPresetCap = call("sed_preset_capture", object(R"({
            "path": "level.jkl",
            "request": { "sectors": [0], "mountingFace": {"sector": 0, "surface": 2}, "name": "test_room", "format": "json" },
            "output": "test_room.redpreset"
        })"));
        check(mcpPresetCap.find("ok") && mcpPresetCap.find("ok")->boolean
                && !stringField(mcpPresetCap, "manifestSha256Hex").empty()
                && fs::exists(g_workspace / "test_room.redpreset"),
            "sed_preset_capture writes SHA-256-verified .redpreset JSON assembly");

        // Batch C1 CLI <-> MCP parity routes
        const auto mcpSpline = call("sed_spline_corridor", object(R"({
            "path": "level.jkl",
            "request": {
                "mode": "sector",
                "knots": [ { "position": [4, 0, 0] }, { "position": [8, 2, 0] }, { "position": [12, 0, 0] } ],
                "segments": 6, "crossSectionSides": 6, "width": 0.8, "height": 0.8
            },
            "output": "spline_corridor.jkl"
        })"));
        check(mcpSpline.find("ok") && mcpSpline.find("ok")->boolean
                && mcpSpline.find("createdSectorCount")->number == 6
                && fs::exists(g_workspace / "spline_corridor.jkl"),
            "sed_spline_corridor sweeps Bishop-frame convex corridor sectors");

        const auto mcpBevel = call("sed_bevel", object(R"({
            "path": "level.jkl",
            "request": { "mode": "edges", "edges": [ { "sector": 0, "surface": 0, "edge": 0 } ], "width": 0.1 },
            "output": "beveled.jkl"
        })"));
        check(mcpBevel.find("ok") && mcpBevel.find("ok")->boolean
                && mcpBevel.find("edgesBeveled")->number == 1
                && fs::exists(g_workspace / "beveled.jkl"),
            "sed_bevel chamfers solid sector edges symmetrically");

        const auto mcpSpiral = call("sed_cut_sector_stairs", object(R"({
            "path": "level.jkl",
            "request": {
                "mode": "spiral",
                "center": [5, 5, 0], "innerRadius": 0.3, "outerRadius": 1.2,
                "steps": 6, "rise": 0.12, "headroom": 1.2, "solidCenterPost": true
            },
            "output": "spiral_stairs.jkl"
        })"));
        check(mcpSpiral.find("ok") && mcpSpiral.find("ok")->boolean
                && mcpSpiral.find("stepSectorCount")->number == 6
                && fs::exists(g_workspace / "spiral_stairs.jkl"),
            "sed_cut_sector_stairs builds enclosed spiral stairs");

        const auto mcpWater = call("sed_water_fill", object(R"({
            "path": "level.jkl",
            "request": { "sourceSector": 0, "targetSurfaceZ": -0.2 },
            "output": "water_filled.jkl"
        })"));
        check(mcpWater.find("ok") && mcpWater.find("ok")->boolean
                && mcpWater.find("submergedSectorCount")->number >= 1
                && fs::exists(g_workspace / "water_filled.jkl"),
            "sed_water_fill solves hydrostatic pool and bakes underwater sector");

        const auto mcpPrimLod2 = call("sed_model_topology_op", object(R"({
            "request": { "op": "appendPrimitive", "kind": "box", "meshName": "crate_lod", "extents": [1, 1, 1], "lodCount": 2 },
            "output": "prim_box_lod2.3do"
        })"));
        check(mcpPrimLod2.find("ok") && mcpPrimLod2.find("ok")->boolean
                && mcpPrimLod2.find("lodCount")->number == 2
                && fs::exists(g_workspace / "prim_box_lod2.3do"),
            "sed_model_topology_op creates multi-LOD primitive 3DO");

        const auto mcpPrim3do = call("sed_model_topology_op", object(R"({
            "request": { "op": "appendPrimitive", "kind": "box", "meshName": "crate", "extents": [1, 1, 1], "lodCount": 1 },
            "output": "prim_box.3do"
        })"));
        check(mcpPrim3do.find("ok") && mcpPrim3do.find("ok")->boolean
                && fs::exists(g_workspace / "prim_box.3do"),
            "sed_model_topology_op creates single-LOD primitive 3DO");

        const auto mcpMirror3do = call("sed_model_topology_op", object(R"({
            "path": "prim_box.3do",
            "request": { "op": "mirror", "axis": "x" },
            "output": "prim_box_mirrored.3do"
        })"));
        check(mcpMirror3do.find("ok") && mcpMirror3do.find("ok")->boolean
                && fs::exists(g_workspace / "prim_box_mirrored.3do"),
            "sed_model_topology_op mirrors 3DO with outward winding");

        const auto mcpSimp = call("sed_simplify_wall_patches", object(R"({
            "path": "level.jkl",
            "request": { "sectors": [0] },
            "output": "simplified_walls.jkl"
        })"));
        check(mcpSimp.find("ok") && mcpSimp.find("ok")->boolean
                && fs::exists(g_workspace / "simplified_walls.jkl"),
            "sed_simplify_wall_patches simplifies coplanar wall patches cleanly");

        // Batch D1 CLI <-> MCP parity routes
        const auto mcpInset = call("sed_surface_shell_op", object(R"({
            "path": "level.jkl",
            "request": { "op": "inset-plane", "target": {"sector": 0, "surface": 2}, "setback": 0.1 },
            "output": "inset_plane.jkl"
        })"));
        check(mcpInset.find("ok") && mcpInset.find("ok")->boolean
                && mcpInset.find("borderQuadCount")->number == 4
                && fs::exists(g_workspace / "inset_plane.jkl"),
            "sed_surface_shell_op inset-plane creates 4 convex border quads");

        const auto mcpSpire = call("sed_surface_shell_op", object(R"({
            "path": "level.jkl",
            "request": { "op": "extrude-to-point", "source": {"sector": 0, "surface": 0}, "length": 1.0 },
            "output": "spire.jkl"
        })"));
        check(mcpSpire.find("ok") && mcpSpire.find("ok")->boolean
                && mcpSpire.find("createdSector")->number >= 1
                && fs::exists(g_workspace / "spire.jkl"),
            "sed_surface_shell_op extrude-to-point creates convex adjoined pyramid sector");

        const auto mcpStitch = call("sed_uv_stitch_chain", object(R"({
            "path": "level.jkl",
            "request": {
                "anchor": {"sector": 0, "surface": 2},
                "targets": [ {"sector": 0, "surface": 3}, {"sector": 0, "surface": 4}, {"sector": 0, "surface": 5} ]
            },
            "output": "uv_stitched.jkl"
        })"));
        check(mcpStitch.find("ok") && mcpStitch.find("ok")->boolean
                && mcpStitch.find("stitchedCount")->number >= 2
                && fs::exists(g_workspace / "uv_stitched.jkl"),
            "sed_uv_stitch_chain unfolds multi-hop BFS UV chain seamlessly");

        const auto mcpTransfer = call("sed_uv_transfer_congruent", object(R"({
            "path": "level.jkl",
            "request": {
                "source": {"sector": 0, "surface": 2},
                "targets": [ {"sector": 0, "surface": 3} ],
                "copyFields": ["uvScale"]
            },
            "output": "uv_transferred.jkl"
        })"));
        check(mcpTransfer.find("ok") && mcpTransfer.find("ok")->boolean
                && mcpTransfer.find("transferredCount")->number == 1
                && fs::exists(g_workspace / "uv_transferred.jkl"),
            "sed_uv_transfer_congruent matches congruent N-gon and transfers UVs");

        const auto mcpModelUv = call("sed_model_uv_project", object(R"({
            "path": "prim_box.3do",
            "request": { "mode": "box-auto", "space": "mesh-local", "texelsPerUnit": 64.0 },
            "output": "prim_box_uv.3do"
        })"));
        check(mcpModelUv.find("ok") && mcpModelUv.find("ok")->boolean
                && mcpModelUv.find("facesProjected")->number >= 6
                && fs::exists(g_workspace / "prim_box_uv.3do"),
            "sed_model_uv_project runs ForceRemap BoxAuto projection on 3DO");

        const auto mcpScatter = call("sed_scatter_things", object(R"({
            "path": "level.jkl",
            "request": {
                "seed": 42,
                "surfaces": [ {"sector": 0, "surface": 1}, {"sector": 0, "surface": 0} ],
                "templateNames": ["ghost"],
                "targetCount": 4,
                "minSpacing": 0.1,
                "wallMargin": 0.05,
                "maxSlopeDegrees": 90.0
            },
            "output": "scattered.jkl"
        })"));
        check(mcpScatter.find("ok") && mcpScatter.find("ok")->boolean
                && mcpScatter.find("placedCount")->number >= 1
                && fs::exists(g_workspace / "scattered.jkl"),
            "sed_scatter_things places deterministic Poisson-spaced Things");

        const auto mcpAlign = call("sed_thing_align_surface", object(R"({
            "path": "teleporter.jkl",
            "request": {
                "things": [0],
                "mode": "move2sc",
                "sectorIndex": 0
            },
            "output": "aligned_thing.jkl"
        })"));
        check(mcpAlign.find("ok") && mcpAlign.find("ok")->boolean
                && mcpAlign.find("alignedCount")->number == 1
                && fs::exists(g_workspace / "aligned_thing.jkl"),
            "sed_thing_align_surface aligns Thing to sector center");

        const auto mcpArray = call("sed_array_sectors", object(R"({
            "path": "level.jkl",
            "request": { "mode": "linear", "sectors": [0], "count": 3, "step": [2.0, 0.0, 0.0] },
            "output": "array_sectors.jkl"
        })"));
        check(mcpArray.find("ok") && mcpArray.find("ok")->boolean
                && mcpArray.find("createdSectorCount")->number == 2
                && fs::exists(g_workspace / "array_sectors.jkl"),
            "sed_array_sectors builds linear multi-sector pattern array");

        const auto mcpCone = call("sed_parity_sector_op", object(R"({
            "path": "level.jkl",
            "request": { "op": "add-cone", "baseCenter": [5, 0, 0], "baseRadius": 1.0, "height": 2.0, "sides": 6 },
            "output": "cone_sector.jkl"
        })"));
        check(mcpCone.find("ok") && mcpCone.find("ok")->boolean
                && mcpCone.find("createdSector")->number >= 1
                && fs::exists(g_workspace / "cone_sector.jkl"),
            "sed_parity_sector_op builds closed convex cone sector");

        // Batch D2 + Batch E1 CLI <-> MCP parity routes
        const auto mcpHeadroom = call("sed_audit_runtime_headroom", object(R"({"path":"level.jkl"})"));
        check(mcpHeadroom.find("ok") && mcpHeadroom.find("ok")->boolean
                && mcpHeadroom.find("placedThingCount") != nullptr
                && !mcpHeadroom.find("hasErrors")->boolean,
            "sed_audit_runtime_headroom reports retail slot headroom cleanly");

        const auto mcpMergePlan = call("sed_merge_static_things", object(R"({
            "path": "level.jkl",
            "request": { "apply": false }
        })"));
        check(mcpMergePlan.find("ok") && mcpMergePlan.find("ok")->boolean
                && mcpMergePlan.find("clusterCount") != nullptr,
            "sed_merge_static_things plans static 3DO merging cleanly");

        const auto mcpLStates = call("sed_compile_lighting_states", object(R"({
            "request": {
                "states": [
                    { "name": "normal", "levelPath": "level.jkl", "wallCels": [ { "sector": 0, "surface": 2, "cel": 0 } ] },
                    { "name": "alert", "levelPath": "level.jkl", "wallCels": [ { "sector": 0, "surface": 2, "cel": 1 } ] }
                ]
            }
        })"));
        check(mcpLStates.find("ok") && mcpLStates.find("ok")->boolean
                && mcpLStates.find("stateCount")->number == 2
                && mcpLStates.find("cogCount")->number >= 1,
            "sed_compile_lighting_states compiles finite lighting state COGs");

        const auto mcpGoals = call("sed_mission_script_assistant", object(R"({
            "path": "level.jkl",
            "request": {
                "op": "goals-uni",
                "goalBase": 1000,
                "goals": [ { "text": "Enter room", "triggerKind": "reach-sector", "targetIndex": 0 } ],
                "uniOutputPath": "cogstrings.uni"
            },
            "output": "mission_goals.jkl"
        })"));
        check(mcpGoals.find("ok") && mcpGoals.find("ok")->boolean
                && fs::exists(g_workspace / "cogstrings.uni")
                && fs::exists(g_workspace / "mission_goals.jkl"),
            "sed_mission_script_assistant authors goals COG and cogstrings.uni");

        const auto mcpHygiene = call("sed_retail_portal_hygiene", object(R"({
            "path": "level.jkl",
            "request": { "liftZeroAmbients": true, "purgeHiddenAdjoinMaterials": true },
            "output": "hygiene_repaired.jkl"
        })"));
        check(mcpHygiene.find("ok") && mcpHygiene.find("ok")->boolean
                && fs::exists(g_workspace / "hygiene_repaired.jkl"),
            "sed_retail_portal_hygiene audits and repairs ambient/portal hygiene");

        const auto mcpArtic = call("sed_model_articulation_op", object(R"({
            "path": "prim_box.3do",
            "request": { "op": "audit-seams" }
        })"));
        check(mcpArtic.find("ok") && mcpArtic.find("ok")->boolean
                && mcpArtic.find("jointsInspected") != nullptr
                && mcpArtic.find("hasGaps") != nullptr && !mcpArtic.find("hasGaps")->boolean,
            "sed_model_articulation_op audits 3DO seams and hierarchy links");

        const auto mcpSkyVal = call("sed_sky_panorama_op", object(R"({
            "path": "level.jkl",
            "request": { "op": "validate" }
        })"));
        check(mcpSkyVal.find("ok") && mcpSkyVal.find("ok")->boolean
                && mcpSkyVal.find("issueCount") != nullptr,
            "sed_sky_panorama_op validates level sky configuration");

        const auto mcpSkyRes = call("sed_sky_panorama_op", object(R"({
            "request": { "op": "resample", "solidRgb": [40, 80, 140], "sourceSize": 32, "targetSize": 32 },
            "output": "sky_resampled.mat"
        })"));
        check(mcpSkyRes.find("ok") && mcpSkyRes.find("ok")->boolean
                && fs::exists(g_workspace / "sky_resampled.mat"),
            "sed_sky_panorama_op resamples panorama to 16-bit RGB565 MAT");

        const auto mcpJump = call("sed_gameplay_sight_jump", object(R"({
            "path": "level.jkl",
            "request": { "op": "jump-arc", "startPos": [0, 0, 0], "horizontalDir": [0, 1, 0], "startSector": 0, "preset": "run-jump" }
        })"));
        check(mcpJump.find("ok") && mcpJump.find("ok")->boolean
                && mcpJump.find("landed")->boolean,
            "sed_gameplay_sight_jump traces sphere-swept ballistic jump arc");

        const auto mcpPar = call("sed_par_audio_op", object(R"({
            "request": { "op": "par-build", "shape": "sphere", "generatedCount": 16, "shapeRadius": 0.4, "assetStem": "testcloud" },
            "output": "testcloud.par"
        })"));
        check(mcpPar.find("ok") && mcpPar.find("ok")->boolean
                && mcpPar.find("vertexCount")->number == 16
                && fs::exists(g_workspace / "testcloud.par"),
            "sed_par_audio_op generates Sith ASCII .par particle cloud");

        const auto mcpSound = call("sed_par_audio_op", object(R"({
            "path": "level.jkl",
            "request": { "op": "audit-sound-reach" }
        })"));
        check(mcpSound.find("ok") && mcpSound.find("ok")->boolean
                && mcpSound.find("silentSectorCount") != nullptr,
            "sed_par_audio_op audits 3D sound coverage across sectors");

        const auto mcpDiff = call("sed_level_structural_diff", object(R"({
            "before": "level.jkl",
            "after": "cone_sector.jkl"
        })"));
        check(mcpDiff.find("ok") && mcpDiff.find("ok")->boolean
                && mcpDiff.find("recordCount")->number >= 1,
            "sed_level_structural_diff detects added sector structurally");

        const auto mcpGlb = call("sed_export_level_glb", object(R"({
            "path": "level.jkl",
            "output": "scene.glb"
        })"));
        check(mcpGlb.find("ok") && mcpGlb.find("ok")->boolean
                && mcpGlb.find("outputBytes")->number > 32
                && fs::exists(g_workspace / "scene.glb"),
            "sed_export_level_glb exports self-contained binary glTF 2.0 (.glb)");

        const auto mcpBudget = call("sed_engine_budget_audit", object(R"({
            "path": "level.jkl",
            "request": { "engineProfile": "jkweb", "heatmapWidth": 128, "heatmapHeight": 128 },
            "output": "budget_heatmap.png"
        })"));
        check(mcpBudget.find("ok") && mcpBudget.find("ok")->boolean
                && stringField(mcpBudget, "engineProfile") == "jkweb"
                && fs::exists(g_workspace / "budget_heatmap.png"),
            "sed_engine_budget_audit profiles target budgets and renders heatmap PNG");

        writeFile(g_workspace / "bundle_res.gob", sed::assets::buildGobBytes({
            { "mat/scaffold.mat", "MAT" },
            { "misc/cmp/scaffold.cmp", "CMP" },
        }));
        const auto mcpBundle = call("sed_jkweb_bundle", object(R"({
            "path": "level.jkl",
            "request": {
                "mode": "episode",
                "engineProfile": "jkweb",
                "outputBasename": "mcp_arena",
                "autoGenerateCogStrings": true,
                "episode": { "episodeTitle": "MCP Arena", "episodeType": 2 },
                "archives": ["bundle_res.gob"]
            },
            "output": "mcp_arena.gob"
        })"));
        check(mcpBundle.find("ok") && mcpBundle.find("ok")->boolean
                && mcpBundle.find("canBuild")->boolean
                && fs::exists(g_workspace / "mcp_arena.gob"),
            "sed_jkweb_bundle validates and writes JKWeb episode GOB");

        // PR 1: sed_bake_lightmap_mat (plan -> apply -> restore) & sed_arch_bake parity.
        {
            const auto lmPlan = call("sed_bake_lightmap_mat", object(R"({
                "path": "level.jkl",
                "request": {
                    "schemaVersion": 1,
                    "mode": "plan",
                    "targets": [{ "sector": 0, "surface": 0 }],
                    "overrideWidth": 32,
                    "overrideHeight": 32,
                    "raySamples": 4,
                    "rayBounces": 0
                }
            })"));
            check(lmPlan.find("ok") && lmPlan.find("ok")->boolean
                    && stringField(lmPlan, "mode") == "plan"
                    && lmPlan.find("slotBudget") != nullptr,
                "sed_bake_lightmap_mat plans without writing");

            const auto lmApply = call("sed_bake_lightmap_mat", object(R"({
                "path": "level.jkl",
                "request": {
                    "schemaVersion": 1,
                    "mode": "apply",
                    "targets": [{ "sector": 0, "surface": 0 }],
                    "overrideWidth": 32,
                    "overrideHeight": 32,
                    "raySamples": 4,
                    "rayBounces": 0,
                    "emitPngSidecar": true,
                    "matOutputDir": "lm_mats",
                    "pngOutputDir": "lm_pngs"
                },
                "output": "level_lm_baked.sed",
                "operationId": "lm-bake-op-1"
            })"));
            check(lmApply.find("ok") && lmApply.find("ok")->boolean
                    && fs::exists(g_workspace / "level_lm_baked.sed")
                    && lmApply.find("writtenMaterials") && !lmApply.find("writtenMaterials")->array.empty()
                    && lmApply.find("writtenPngs") && !lmApply.find("writtenPngs")->array.empty(),
                "sed_bake_lightmap_mat applies and emits RGB565 MAT + PNG sidecar + sbak .sed");

            const auto lmRestore = call("sed_bake_lightmap_mat", object(R"({
                "path": "level_lm_baked.sed",
                "request": { "schemaVersion": 1 },
                "restore": true,
                "output": "level_lm_restored.sed"
            })"));
            check(lmRestore.find("ok") && lmRestore.find("ok")->boolean
                    && stringField(lmRestore, "mode") == "restore"
                    && lmRestore.find("restoredCount")->number == 1.0
                    && fs::exists(g_workspace / "level_lm_restored.sed"),
                "sed_bake_lightmap_mat restores original MAT and UVs via sbak");

            // Prepare a minimal JKDF2 extended-RGB .sed with one 0x8 3DO Thing for sed_arch_bake.
            fs::create_directories(g_workspace / "arch_res" / "3do");
            writeFile(g_workspace / "arch_res" / "3do" / "box.3do",
                "SECTION: HEADER\n3DO 2.1\nSECTION: MODELRESOURCE\nMATERIALS 1\n0: dflt.mat\n"
                "SECTION: GEOMETRYDEF\nRADIUS 1.0\nINSERT OFFSET 0 0 0\nGEOSETS 1\nGEOSET 0\nMESHES 1\nMESH 0\n"
                "NAME box\nRADIUS 1.0\nGEOMETRYMODE 4\nLIGHTINGMODE 3\nTEXTUREMODE 0\n"
                "VERTICES 3\n0: 0 0 0 0\n1: 0.2 0 0 0\n2: 0 0.2 0.2 0\n"
                "TEXTURE VERTICES 3\n0: 0 0\n1: 1 0\n2: 0 1\n"
                "VERTEX NORMALS\n0: 0 -1 0\n1: 0 -1 0\n2: 0 -1 0\n"
                "FACES 1\n0: 0 0x0 4 3 0 0.0 3 0,0 1,1 2,2\n"
                "FACE NORMALS\n0: 0 -1 0\n"
                "SECTION: HIERARCHYDEF\nHIERARCHY NODES 1\n0: 0x0 0x1 0 -1 -1 -1 0 0 0 0 0 0 0 0 0 0 box\n");
            auto archLvl = sed::assets::loadFromJKL(g_workspace / "level.jkl");
            archLvl.kind = sed::ProjectType::JKDF2;
            archLvl.extendedRgbLightingForJk = true;
            sed::ThingTemplate archTpl{};
            archTpl.name = "mcp_arch_box";
            archTpl.parent = "none";
            archTpl.values.push_back(sed::deserializeTplValue("thingflags", "0x8"));
            archTpl.values.push_back(sed::deserializeTplValue("model3d", "box.3do"));
            archLvl.templates.push_back(std::move(archTpl));
            sed::Thing& archTh = archLvl.newThing();
            archTh.name = "mcp_arch_box";
            archTh.sector = 0;
            archTh.x = 0.0; archTh.y = 0.0; archTh.z = 0.2;
            std::vector<sed::assets::SedOptionalSection> archSecs{};
            sed::assets::appendSedExtendedSections(archLvl, archSecs);
            const auto archBytes = sed::assets::saveToSedBytes(archLvl, archSecs);
            writeFile(g_workspace / "jk_ext_arch.sed",
                std::string(reinterpret_cast<const char*>(archBytes.data()), archBytes.size()));

            const auto archBaked = call("sed_arch_bake", object(R"({
                "path": "jk_ext_arch.sed",
                "request": {
                    "schemaVersion": 1,
                    "profile": "ray-gi-v1",
                    "raySamples": 4,
                    "rayBounces": 1,
                    "resourceRoots": ["arch_res"]
                },
                "output": "jk_ext_arch_baked.jkl"
            })"));
            check(archBaked.find("ok") && archBaked.find("ok")->boolean
                    && archBaked.find("bakedCount")->number == 1.0
                    && fs::exists(g_workspace / "jk_ext_arch_baked.jkl"),
                "sed_arch_bake bakes JKDF2 extended-RGB ARCHLIGHTING via ray-gi-v1");
        }

        const auto mcpFog = call("sed_fog_author", object(R"({
            "request": { "action": "scaffold", "levelPath": "level.jkl", "preset": "mist" },
            "output": "misc/fog.json"
        })"));
        check(mcpFog.find("ok") && mcpFog.find("ok")->boolean
                && mcpFog.find("valid") && mcpFog.find("valid")->boolean
                && fs::exists(g_workspace / "misc/fog.json"),
            "sed_fog_author scaffolds and writes misc/fog.json inside workspace");

        const auto mcpFogVal = call("sed_fog_author", object(R"({
            "request": { "action": "validate", "fogPath": "misc/fog.json", "levelPath": "level.jkl" }
        })"));
        check(mcpFogVal.find("ok") && mcpFogVal.find("ok")->boolean
                && mcpFogVal.find("valid") && mcpFogVal.find("valid")->boolean,
            "sed_fog_author validates written misc/fog.json");

        const auto mcpJkgmAudit = call("sed_jkgm_pbr", object(R"({
            "request": { "action": "audit-level", "levelPath": "level.jkl" }
        })"));
        check(mcpJkgmAudit.find("ok") && mcpJkgmAudit.find("ok")->boolean
                && mcpJkgmAudit.find("atlasBudget") != nullptr
                && mcpJkgmAudit.find("lightBudget") != nullptr,
            "sed_jkgm_pbr audits level modern graphics budgets");

        // Non-scaffold jkgm-pbr refuses output arg; scaffold refuses absolute textureSubdir & traversal stem
        const auto mcpJkgmBadOut = call("sed_jkgm_pbr", object(R"({
            "request": { "action": "audit-level", "levelPath": "level.jkl" },
            "output": "should_not_accept"
        })"), true);
        check(mcpJkgmBadOut.find("exitCode") && mcpJkgmBadOut.find("exitCode")->number == 2.0,
            "sed_jkgm_pbr audit-level rejects unexpected output argument");

        const fs::path mcpEsc = g_workspace.parent_path() / "outside" / "jkgm_escape";
        const auto mcpJkgmAbsSub = call("sed_jkgm_pbr", object(
            R"({"request":{"action":"scaffold","matPath":"sky_resampled.mat","textureSubdir":")"
            + mcpEsc.generic_string() + R"("},"output":"jkgm_sandbox"})"), true);
        check(mcpJkgmAbsSub.find("exitCode") && mcpJkgmAbsSub.find("exitCode")->number == 2.0
                && !fs::exists(mcpEsc),
            "sed_jkgm_pbr scaffold refuses absolute textureSubdir and writes nothing outside workspace");

        const auto mcpJkgmTravStem = call("sed_jkgm_pbr", object(R"({
            "request": { "action": "scaffold", "matPath": "sky_resampled.mat", "stem": "../../../outside_stem" },
            "output": "jkgm_sandbox"
        })"), true);
        check(mcpJkgmTravStem.find("exitCode") && mcpJkgmTravStem.find("exitCode")->number == 2.0
                && !fs::exists(g_workspace.parent_path() / "outside_stem_albedo.png"),
            "sed_jkgm_pbr scaffold refuses traversal stem and preserves MCP workspace sandbox");
    }
}
} // namespace

int main()
{
    const auto root = fs::temp_directory_path() / ("red-mcp-parity-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    g_workspace = root / "workspace"; fs::create_directories(g_workspace); fs::create_directories(root / "outside");
    try
    {
        // Run catalog tests before domain fixtures so missing parity fails clearly.
        catalogAndDiscovery();
        campaignRoutes(root / "outside");
        nativeModelParity();
        nativePolicyRootSpelling(root);
        (void)sed_agent::runCommand("new", { (g_workspace / "level.jkl").string() });
        mapRequirementRoutes(root / "outside");
        cogLinkRoutes(root / "outside"); dependencyRoutes(root / "outside"); packageRoutes(root / "outside"); stairWalkabilityRoutes(); semanticPreviewRoutes(); joJaRoutes(); documentRoutes(); assetRoutes(); staticSnapshotRoutes(); pathsAndResourcePolicy(root / "outside");
        communityParityRoutes();
        sed_agent::AgentError rich{ sed_agent::kExitRefusal, "rich refusal", "richCode", object(R"({"ok":false,"details":{"preserved":true}})"), true };
        const auto payload = agentErrorPayload(rich);
        check(payload.find("details") && payload.find("exitCode") && stringField(payload, "code") == "richCode", "full structured AgentError payload survives transport");
    }
    catch ( const sed_agent::AgentError& error ) { check(false, "unexpected domain error: " + error.message); }
    catch ( const std::exception& error ) { check(false, std::string("unexpected error: ") + error.what()); }
    std::error_code cleanup; fs::remove_all(root, cleanup);
    std::cout << "MCP parity failures=" << failures << '\n';
    return failures == 0 ? 0 : 1;
}
