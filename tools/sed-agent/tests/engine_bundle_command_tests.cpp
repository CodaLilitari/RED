#include "../agent_workspace.hpp"
#include "sed/assets/gob.hpp"
#include "sed/assets/mat_write.hpp"
#include "sed/assets/png.hpp"

#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace
{

namespace fs = std::filesystem;
using sed_agent::Json;

int gFailures = 0;

void check(const bool condition, const std::string& message)
{
    if ( !condition )
    {
        ++gFailures;
        std::cerr << "FAIL: " << message << '\n';
    }
}

struct TempWorkspace
{
    fs::path root{};

    TempWorkspace()
    {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        root = fs::temp_directory_path() / ("red-engine-bundle-cmd-" + std::to_string(stamp));
        fs::create_directories(root);
    }

    ~TempWorkspace()
    {
        std::error_code ec;
        fs::remove_all(root, ec);
    }

    fs::path writeFile(const std::string& name, const std::string& bytes) const
    {
        const fs::path p = root / name;
        fs::create_directories(p.parent_path());
        std::ofstream out(p, std::ios::binary);
        out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        out.close();
        return p;
    }
};

std::string makeRgb565Mat(const int w, const int h, const int cels, const int mips)
{
    sed::assets::RgbaImage img{};
    img.width = w;
    img.height = h;
    img.rgba.assign(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4u, 190u);
    std::vector<sed::assets::RgbaImage> images(static_cast<std::size_t>(cels), img);
    sed::assets::Rgb565MatOptions opts{};
    opts.mipmaps = mips;
    return sed::assets::buildRgb565Mat(images, opts).bytes;
}

void testEngineBudgetAuditCli(const TempWorkspace& ws)
{
    const fs::path lvl = ws.root / "arena.jkl";
    (void)sed_agent::runCommand("new", { lvl.string(), "jk" });

    // Create resource GOB containing scaffold.mat (64x64, 2 cels, 4 mips -> 8 GPU slots)
    const fs::path resGob = ws.writeFile("res.gob",
        sed::assets::buildGobBytes({ { "mat/scaffold.mat", makeRgb565Mat(64, 64, 2, 4) } }));

    const fs::path reqPath = ws.writeFile("budget_req.json",
        R"({"schemaVersion":1,"engineProfile":"jkweb","gobs":[")" + resGob.generic_string()
        + R"("],"heatmapWidth":128,"heatmapHeight":128})");
    const fs::path heatmapPath = ws.root / "budget_heatmap.png";

    const Json res = sed_agent::runCommand("engine-budget-audit",
        { lvl.string(), reqPath.string(), heatmapPath.string() });
    check(res.object.at("ok").boolean
            && res.object.at("command").str == "engine-budget-audit"
            && res.object.at("engineProfile").str == "jkweb",
        "engine-budget-audit runs with jkweb profile");
    check(res.object.at("textures").object.at("totalGpuTextureSlots").number == 8.0
            && res.object.at("textures").object.at("gpuTextureSlotLimit").number == 4096.0,
        "engine-budget-audit reports exact 8 / 4096 GPU texture slots");
    check(fs::exists(heatmapPath) && res.object.at("heatmapWidth").number == 128.0
            && res.object.at("heatmapHeight").number == 128.0,
        "engine-budget-audit writes create-only 2D heatmap PNG");

    if ( fs::exists(heatmapPath) )
    {
        const std::string pngBytes = sed_agent::readFileBytes(heatmapPath);
        const auto decoded = sed::assets::decodePng(
            std::as_bytes(std::span(pngBytes.data(), pngBytes.size())));
        check(decoded.width == 128 && decoded.height == 128,
            "written heatmap PNG decodes cleanly to 128x128 RGBA8");
    }

    // Refuses overwriting existing heatmap output
    bool refusedOverwrite = false;
    try
    {
        (void)sed_agent::runCommand("engine-budget-audit",
            { lvl.string(), reqPath.string(), heatmapPath.string() });
    }
    catch ( const sed_agent::AgentError& err )
    {
        refusedOverwrite = (err.code == sed_agent::kExitRefusal);
    }
    check(refusedOverwrite, "engine-budget-audit refuses overwriting existing heatmap PNG");

    // Refuses unknown field
    const fs::path badReq = ws.writeFile("bad_budget.json", R"({"unknownFlag":true})");
    bool rejectedUnknown = false;
    try
    {
        (void)sed_agent::runCommand("engine-budget-audit", { lvl.string(), badReq.string() });
    }
    catch ( const sed_agent::AgentError& err )
    {
        rejectedUnknown = (err.code == sed_agent::kExitUsage);
    }
    check(rejectedUnknown, "engine-budget-audit rejects unknown request field with exit 2");
}

void testJkWebBundleCliEpisodeAndMod(const TempWorkspace& ws)
{
    const fs::path lvl = ws.root / "mp_map.jkl";
    (void)sed_agent::runCommand("new", { lvl.string(), "jk" });
    const fs::path resGob = ws.writeFile("mp_res.gob",
        sed::assets::buildGobBytes({
            { "mat/scaffold.mat", makeRgb565Mat(32, 32, 1, 1) },
            { "misc/cmp/scaffold.cmp", std::string(16, '\0') },
        }));
    const fs::path fogFile = ws.writeFile("fog.json",
        R"({"schemaVersion":1,"levels":{"mp_map.jkl":{"enabled":true,"mode":"exp2","density":0.03}}})");

    // 1. Reserved retail episode basename MUST be blocked with exit 3
    const fs::path reservedReq = ws.writeFile("bundle_reserved.json",
        R"({"schemaVersion":1,"mode":"episode","engineProfile":"jkweb","outputBasename":"jk1mp",)"
        R"("episode":{"episodeTitle":"Bad Name","episodeType":2},)"
        R"("archives":[")" + resGob.generic_string() + R"("],"autoGenerateCogStrings":true})");
    bool blockedReserved = false;
    try
    {
        (void)sed_agent::runCommand("jkweb-bundle", { lvl.string(), reservedReq.string() });
    }
    catch ( const sed_agent::AgentError& err )
    {
        blockedReserved = (err.code == sed_agent::kExitInput && err.hasPayload
            && !err.payload.object.at("canBuild").boolean);
    }
    check(blockedReserved, "jkweb-bundle blocks reserved retail episode name jk1mp with exit 3");

    // 2. Valid JKWeb episode with stripUnsupported=true strips fog.json and builds create-only GOB
    const fs::path webReq = ws.writeFile("bundle_jkweb.json",
        R"({"schemaVersion":1,"mode":"episode","engineProfile":"jkweb","outputBasename":"custom_duel",)"
        R"("stripUnsupported":true,"autoGenerateCogStrings":true,)"
        R"("fogJsonPath":")" + fogFile.generic_string() + R"(",)"
        R"("episode":{"episodeTitle":"Custom Duel","episodeType":2,"levelDisplayName":"Duel Hall"},)"
        R"("archives":[")" + resGob.generic_string() + R"("]})");
    const fs::path outGob = ws.root / "custom_duel.gob";
    const Json bundled = sed_agent::runCommand("jkweb-bundle", { lvl.string(), webReq.string(), outGob.string() });
    check(bundled.object.at("ok").boolean
            && bundled.object.at("canBuild").boolean
            && bundled.object.at("written").boolean
            && !bundled.object.at("fogJsonIncluded").boolean
            && bundled.object.at("strippedEntries").array.size() == 1u
            && bundled.object.at("cogStringsHasLevelName").boolean
            && fs::exists(outGob),
        "jkweb-bundle builds valid JKWeb episode GOB, auto-generates cogstrings.uni, and strips fog.json");

    // 3. Same episode targeting openjkdf2-mots-fixes KEEPS misc/fog.json!
    const fs::path mfReq = ws.writeFile("bundle_mf.json",
        R"({"schemaVersion":1,"mode":"episode","engineProfile":"openjkdf2-mots-fixes","outputBasename":"custom_duel_mf",)"
        R"("stripUnsupported":true,"autoGenerateCogStrings":true,)"
        R"("fogJsonPath":")" + fogFile.generic_string() + R"(",)"
        R"("episode":{"episodeTitle":"Custom Duel MF","episodeType":2},)"
        R"("archives":[")" + resGob.generic_string() + R"("]})");
    const fs::path outMfGob = ws.root / "custom_duel_mf.gob";
    const Json mfBundled = sed_agent::runCommand("jkweb-bundle", { lvl.string(), mfReq.string(), outMfGob.string() });
    check(mfBundled.object.at("ok").boolean && mfBundled.object.at("fogJsonIncluded").boolean
            && mfBundled.object.at("strippedEntries").array.empty(),
        "jkweb-bundle targeting openjkdf2-mots-fixes retains misc/fog.json");

    // 4. -path mod pack merging multiple models.dat and sabers.dat files
    const fs::path modMat = ws.writeFile("mod_src/mat/extra.mat", makeRgb565Mat(16, 16, 1, 1));
    const fs::path m1 = ws.writeFile("mod_src/m1.dat", "nummodels: 1\n0: ky.3do ky.snd\n");
    const fs::path m2 = ws.writeFile("mod_src/m2.dat", "nummodels: 2\n0: ky.3do ky.snd\n1: jedi.3do jedi.snd\n");
    const fs::path s1 = ws.writeFile("mod_src/s1.dat", "numsabers: 1\n0: sg.bm sg0.mat sg1.mat\n");
    const fs::path s2 = ws.writeFile("mod_src/s2.dat", "numsabers: 1\n0: sb.bm sb0.mat sb1.mat\n");
    const fs::path modReq = ws.writeFile("bundle_mod.json",
        R"({"schemaVersion":1,"mode":"mod","engineProfile":"jkweb","outputBasename":"arena_pack",)"
        R"("modFiles":[{"relativePath":"mat/extra.mat","path":")" + modMat.generic_string() + R"("}],)"
        R"("modelsDatFiles":[")" + m1.generic_string() + R"(",")" + m2.generic_string() + R"("],)"
        R"("sabersDatFiles":[")" + s1.generic_string() + R"(",")" + s2.generic_string() + R"("],)"
        R"("optionalGraphicsPacks":["jke.gob"]})");
    const fs::path outModGob = ws.root / "arena_pack.gob";
    const Json modRes = sed_agent::runCommand("jkweb-bundle", { modReq.string(), outModGob.string() });
    check(modRes.object.at("ok").boolean
            && modRes.object.at("mode").str == "mod"
            && modRes.object.at("mergedModelsCount").number == 2.0
            && modRes.object.at("mergedSabersCount").number == 2.0
            && modRes.object.at("optionalLocalPacks").array.size() == 1u
            && fs::exists(outModGob),
        "jkweb-bundle mode='mod' merges models.dat + sabers.dat and builds pack");
}

void testEngineProfileWiringOnExistingCommands(const TempWorkspace& ws)
{
    const fs::path lvl = ws.root / "profile_wire.jkl";
    (void)sed_agent::runCommand("new", { lvl.string(), "jk" });

    // craft-audit accepts engineProfile
    const fs::path craftReq = ws.writeFile("craft_prof.json", R"({"engineProfile":"openjkdf2-mots-fixes"})");
    const Json craftRes = sed_agent::runCommand("craft-audit", { lvl.string(), craftReq.string() });
    check(craftRes.object.at("ok").boolean
            && craftRes.object.at("engineProfile").str == "openjkdf2-mots-fixes",
        "craft-audit honors engineProfile='openjkdf2-mots-fixes'");

    // audit-runtime-headroom accepts engineProfile
    const fs::path hrReq = ws.writeFile("hr_prof.json", R"({"engineProfile":"jkweb"})");
    const Json hrRes = sed_agent::runCommand("audit-runtime-headroom", { lvl.string(), hrReq.string() });
    check(hrRes.object.at("ok").boolean
            && hrRes.object.at("engineProfile").str == "jkweb"
            && hrRes.object.at("profileThingSlotLimit").number == 32000.0,
        "audit-runtime-headroom honors engineProfile='jkweb' with 32000 limit");

    // query renderBudget accepts runtimeProfile='openjkdf2-mots-fixes'
    const fs::path rbReq = ws.writeFile("rb_mf.json",
        R"({"collection":"renderBudget","runtimeProfile":"openjkdf2-mots-fixes","sectors":[0],"yawSteps":4,"pitchDegrees":[0]})");
    const Json rbRes = sed_agent::runCommand("query", { lvl.string(), rbReq.string() });
    check(rbRes.object.at("ok").boolean
            && rbRes.object.at("runtimeProfile").str == "openjkdf2-mots-fixes"
            && rbRes.object.at("limits").object.at("visibleSectors").number == 1024.0
            && rbRes.object.at("limits").object.at("batchTriangles").number == 8192.0,
        "query renderBudget supports openjkdf2-mots-fixes profile with 1024/1024/8192 limits");

    // The current name selects the same JK/MotS budgets as the original profile ID.
    const fs::path ojReq = ws.writeFile("oj.json", R"({"engineProfile":"openjedaii"})");
    const Json ojRes = sed_agent::runCommand("craft-audit", { lvl.string(), ojReq.string() });
    check(ojRes.object.at("ok").boolean && ojRes.object.at("engineProfile").str == "openjkdf2-mots-fixes",
        "craft-audit accepts openjedaii and preserves the profile ID");
    const fs::path ojBudget = ws.writeFile("oj_budget.json",
        R"({"collection":"renderBudget","runtimeProfile":"OpenJedaii","sectors":[0],"yawSteps":4,"pitchDegrees":[0]})");
    const Json ojBudgetRes = sed_agent::runCommand("query", { lvl.string(), ojBudget.string() });
    check(ojBudgetRes.object.at("runtimeProfile").str == "openjkdf2-mots-fixes"
            && ojBudgetRes.object.at("limits").object.at("visibleSectors").number == 1024.0,
        "renderBudget accepts OpenJedaii and preserves the desktop limits");

    // package-plan accepts engineProfile + outputBasename and catches reserved name
    const fs::path pkgReq = ws.writeFile("pkg_prof.json",
        R"({"schemaVersion":1,"engineProfile":"jkweb","outputBasename":"jk1",)"
        R"("episode":{"episodeTitle":"Test","episodeType":2},"options":{"allowUnverifiedReferences":true}})");
    bool pkgBlocked = false;
    try
    {
        (void)sed_agent::runCommand("package-plan", { lvl.string(), pkgReq.string() });
    }
    catch ( const sed_agent::AgentError& err )
    {
        pkgBlocked = (err.code == sed_agent::kExitInput && err.hasPayload
            && !err.payload.object.at("canBuild").boolean);
    }
    check(pkgBlocked, "package-plan with engineProfile='jkweb' blocks reserved outputBasename='jk1'");

    // Focused schemas discoverable
    const Json s1 = sed_agent::runCommand("schema", { "engine-budget-audit" });
    const Json s2 = sed_agent::runCommand("schema", { "jkweb-bundle" });
    check(s1.find("$schema") != nullptr && s2.find("$schema") != nullptr,
        "focused schemas exist for engine-budget-audit and jkweb-bundle");
}

} // namespace

int main()
{
    try
    {
        const TempWorkspace ws;
        testEngineBudgetAuditCli(ws);
        testJkWebBundleCliEpisodeAndMod(ws);
        testEngineProfileWiringOnExistingCommands(ws);
    }
    catch ( const sed_agent::AgentError& err )
    {
        check(false, "unexpected AgentError: " + err.errorCode + ": " + err.message);
    }
    catch ( const std::exception& err )
    {
        check(false, std::string("unexpected exception: ") + err.what());
    }

    if ( gFailures != 0 )
    {
        std::cerr << gFailures << " engine/bundle CLI command test(s) FAILED\n";
        return 1;
    }
    std::cout << "engine/bundle CLI command tests passed\n";
    return 0;
}
