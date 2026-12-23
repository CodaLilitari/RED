#include "../agent_workspace.hpp"

#include "sed/assets/episode.hpp"
#include "sed/assets/jkl.hpp"
#include "sed/assets/sed.hpp"
#include "sed/level.hpp"
#include "sed/level/coop_audit.hpp"

#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace
{

namespace fs = std::filesystem;
using sed_agent::Json;

int g_failures = 0;

void check(const bool condition, const std::string& message)
{
    if ( !condition )
    {
        ++g_failures;
        std::cerr << "FAIL: " << message << '\n';
    }
}

struct TempDir
{
    fs::path path;
    TempDir()
    {
        path = fs::temp_directory_path() / "red-coop-mp-verify-cmd-tests";
        std::error_code ec;
        fs::remove_all(path, ec);
        fs::create_directories(path);
    }
    ~TempDir()
    {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
};

void writeText(const fs::path& p, const std::string& s)
{
    std::ofstream out(p, std::ios::binary);
    out << s;
}

std::int32_t addRoom(
    sed::Level& level,
    const double x0,
    const double y0,
    const double z0,
    const double x1,
    const double y1,
    const double z1)
{
    const std::int32_t idx = static_cast<std::int32_t>(level.sectors.size());
    sed::Sector& sec = level.newSector();
    sec.num = idx;
    sec.ambient = sed::ColorF{ 0.5f, 0.5f, 0.5f, 1.0f };
    sec.vertices = {
        { x0, y0, z0, 0 }, { x1, y0, z0, 0 }, { x1, y1, z0, 0 }, { x0, y1, z0, 0 },
        { x0, y0, z1, 0 }, { x1, y0, z1, 0 }, { x1, y1, z1, 0 }, { x0, y1, z1, 0 },
    };
    const std::array<std::array<std::int32_t, 4>, 6> faces{ {
        { 0, 1, 2, 3 }, { 4, 7, 6, 5 }, { 0, 4, 5, 1 },
        { 2, 6, 7, 3 }, { 0, 3, 7, 4 }, { 1, 5, 6, 2 },
    } };
    const std::array<sed::TVector, 6> normals{ {
        { 0, 0, 1 }, { 0, 0, -1 }, { 0, 1, 0 }, { 0, -1, 0 }, { 1, 0, 0 }, { -1, 0, 0 },
    } };
    for ( std::size_t i = 0; i < faces.size(); ++i )
    {
        sed::Surface surf{};
        surf.num = static_cast<std::int32_t>(i);
        surf.geo = 4;
        surf.light = 3;
        surf.tex = 1;
        surf.surfaceFlags = (i == 0 ? sed::SF_Floor : 0) | sed::SF_Collision;
        surf.material = "dflt.mat";
        surf.normal = normals[i];
        surf.vertices.assign(faces[i].begin(), faces[i].end());
        surf.texVertices = { { 0, 0 }, { 1, 0 }, { 1, 1 }, { 0, 1 } };
        sec.addSurface(std::move(surf));
    }
    return idx;
}

void adjoinRooms(sed::Level& level, const std::int32_t a, const std::int32_t sa, const std::int32_t b, const std::int32_t sb)
{
    auto& fa = level.sectors[static_cast<std::size_t>(a)].surfaces[static_cast<std::size_t>(sa)];
    auto& fb = level.sectors[static_cast<std::size_t>(b)].surfaces[static_cast<std::size_t>(sb)];
    fa.adjoin = sed::SurfaceRef{ b, sb };
    fb.adjoin = sed::SurfaceRef{ a, sa };
    fa.adjoinFlags = sed::SAF_Visible | sed::SAF_Move | sed::SAF_AllowSoundPass;
    fb.adjoinFlags = sed::SAF_Visible | sed::SAF_Move | sed::SAF_AllowSoundPass;
    fa.geo = 0;
    fb.geo = 0;
    fa.surfaceFlags &= ~sed::SF_Collision;
    fb.surfaceFlags &= ~sed::SF_Collision;
}

sed::Level buildTestLevel()
{
    sed::Level level{};
    level.kind = sed::ProjectType::JKDF2;
    level.header.gravity = 4.0;
    level.materials = { "dflt.mat" };
    level.colormaps = { "dflt.cmp" };
    level.masterCMP = "dflt.cmp";

    const auto s0 = addRoom(level, 0.0, 0.0, 0.0, 3.0, 3.0, 2.0);
    const auto sPit = addRoom(level, 3.0, 0.0, -6.0, 6.0, 3.0, 2.0);
    adjoinRooms(level, s0, 5, sPit, 4);

    // Cramped Start 0 at (0.08, 0.08) plus a second walkplayer with direct LOS
    sed::Thing& t0 = level.newThing();
    t0.templateName = "walkplayer";
    t0.name = "walkplayer";
    t0.sector = s0;
    t0.x = 0.08;
    t0.y = 0.08;
    t0.z = 0.12;

    sed::Thing& t1 = level.newThing();
    t1.templateName = "walkplayer";
    t1.name = "walkplayer";
    t1.sector = s0;
    t1.x = 2.0;
    t1.y = 1.5;
    t1.z = 0.12;

    return level;
}

void testCommandsAndPatchOp()
{
    TempDir tmp;
    const fs::path levelPath = tmp.path / "coop_mp.sed";
    const sed::Level level = buildTestLevel();
    sed::assets::saveToSED(level, levelPath);

    // 1. coop-audit
    const Json coopRes = sed_agent::runCommand("coop-audit", { levelPath.string() });
    check(coopRes.object.at("ok").boolean && coopRes.object.at("command").str == "coop-audit",
        "coop-audit succeeds");
    check(coopRes.object.at("softlocks").object.at("untaggedLethalPits").array.size() == 1,
        "coop-audit CLI reports untagged lethal pit");
    check(coopRes.object.at("sharedStarts").object.at("start0WalkableLedgeClearance").number < 0.30,
        "coop-audit CLI reports cramped Start 0 clearance");

    // 2. repairCoopReadiness patch op via plan + apply
    const fs::path patchPath = tmp.path / "repair.json";
    writeText(patchPath, R"({"schemaVersion":1,"operations":[{"op":"repairCoopReadiness"}]})");
    const Json planRes = sed_agent::runCommand("plan", { levelPath.string(), patchPath.string() });
    check(planRes.object.at("ok").boolean && !planRes.object.at("outputSha256").str.empty(),
        "plan repairCoopReadiness succeeds");
    const fs::path repairedPath = tmp.path / "repaired.sed";
    const Json applyRes = sed_agent::runCommand(
        "apply",
        { levelPath.string(), patchPath.string(), repairedPath.string(), planRes.object.at("outputSha256").str });
    check(applyRes.object.at("ok").boolean && fs::is_regular_file(repairedPath),
        "apply repairCoopReadiness writes repaired level");

    const Json afterCoop = sed_agent::runCommand("coop-audit", { repairedPath.string() });
    check(afterCoop.object.at("softlocks").object.at("untaggedLethalPits").array.empty(),
        "repaired level has zero untagged lethal pits");
    check(afterCoop.object.at("sharedStarts").object.at("start0WalkableLedgeClearance").number >= 0.30,
        "repaired level has >=0.30u Start 0 clearance");

    // 3. mp-flow-audit with episode & cogstrings checks
    const fs::path epPath = tmp.path / "episode.jk";
    writeText(epPath, "\"Test MP\"\nTYPE 2\nSEQ 1\n10: 0 1 LEVEL arena.jkl 0 0 -1 -1\nEND\n");
    const fs::path csPath = tmp.path / "cogstrings.uni";
    writeText(csPath, "MSGS 1\n\"arena.jkl\" 0 \"Test Arena\"\nEND\n");
    const fs::path mpReqPath = tmp.path / "mp-req.json";
    Json mpReq = Json::makeObject();
    mpReq.set("episodePath", Json::makeString(epPath.string()));
    mpReq.set("cogStringsPath", Json::makeString(csPath.string()));
    writeText(mpReqPath, sed_agent::toJsonString(mpReq));

    const Json mpRes = sed_agent::runCommand("mp-flow-audit", { levelPath.string(), mpReqPath.string() });
    check(mpRes.object.at("ok").boolean && mpRes.object.at("command").str == "mp-flow-audit",
        "mp-flow-audit succeeds");
    check(mpRes.object.at("distinctSpawnCount").number == 2 && mpRes.object.at("ringClusteringRisk").boolean,
        "mp-flow-audit reports 2 spawns and ring clustering risk");
    check(mpRes.object.at("spawnKillSightlines").array.size() == 1,
        "mp-flow-audit detects direct spawn-kill sightline");
    check(mpRes.object.at("episodeCheck").object.at("hostTypeValid").boolean
            && mpRes.object.at("episodeCheck").object.at("missingLevelNameEntries").number == 0,
        "mp-flow-audit validates HOST_TYPES and cogstrings.uni");

    // 4. openjkdf2-verify-plan (plan generation + embedded C++ receipt grading)
    const fs::path verReqPath = tmp.path / "verify-req.json";
    const std::string h1(64, '1');
    const std::string h2(64, '2');
    writeText(verReqPath,
        R"({"episode":"redtest","map":"arena.jkl","presets":["classic","modern"],)"
        R"("savedViewpoints":[{"name":"Hall","position":[1.5,1.5,1.0],"pyr":[0,90,0]}],)"
        R"("gradeReceipt":{"requireDistinctPresets":true,"minExpectedJkgmUploads":1,)"
        R"("renderProbeStdout":"RENDERPROBE_JKGM_UPLOAD {\"status\":\"uploaded\",\"kind\":\"albedo\",\"material\":\"mat/a.mat\",\"cel\":0,\"path\":\"jkgm/materials/p/a.png\"}\n",)"
        R"("shots":[)"
        R"({"name":"spawn-1","preset":"classic","ok":true,"width":960,"height":640,"meanLuma8":45.0,"allBlack":false,"pngSha256":")"
        + h1 + R"("},)"
        R"({"name":"spawn-1","preset":"modern","ok":true,"width":960,"height":640,"meanLuma8":70.0,"allBlack":false,"pngSha256":")"
        + h2 + R"("}]}})");

    const Json verRes = sed_agent::runCommand("openjkdf2-verify-plan", { levelPath.string(), verReqPath.string() });
    check(verRes.object.at("ok").boolean && verRes.object.at("command").str == "openjkdf2-verify-plan",
        "openjkdf2-verify-plan succeeds");
    check(verRes.object.at("plan").object.at("shots").array.size() >= 2
            && verRes.object.at("plan").object.at("presets").array.size() == 2,
        "openjkdf2-verify-plan emits shots and paired presets");
    check(verRes.object.at("receiptGrade").object.at("passed").boolean
            && verRes.object.at("receiptGrade").object.at("jkgmUploadCount").number == 1
            && verRes.object.at("receiptGrade").object.at("jkgmFailedUploadCount").number == 0,
        "openjkdf2-verify-plan grades receipt and status=uploaded JKGM uploads cleanly");

    // Failed JKGM upload via jkgmUploads JSON array (real engine schema: status=decode_failed) must fail grading!
    const fs::path badUploadReqPath = tmp.path / "verify-bad-upload.json";
    writeText(badUploadReqPath,
        R"({"episode":"redtest","map":"arena.jkl","presets":["classic"],)"
        R"("gradeReceipt":{"minExpectedJkgmUploads":1,)"
        R"("jkgmUploads":[{"status":"decode_failed","kind":"emissive","material":"mat/bad.mat","cel":0,"path":"jkgm/materials/p/bad.png"}],)"
        R"("shots":[{"name":"spawn-1","preset":"classic","ok":true,"width":960,"height":640,"meanLuma8":45.0,"allBlack":false,"pngSha256":")"
        + h1 + R"("}]}})");
    const Json badUploadRes = sed_agent::runCommand("openjkdf2-verify-plan", { levelPath.string(), badUploadReqPath.string() });
    check(badUploadRes.object.at("ok").boolean
            && !badUploadRes.object.at("receiptGrade").object.at("passed").boolean
            && badUploadRes.object.at("receiptGrade").object.at("jkgmUploadCount").number == 0
            && badUploadRes.object.at("receiptGrade").object.at("jkgmFailedUploadCount").number == 1,
        "decode_failed JKGM upload fails CLI receipt grading and does not satisfy minExpectedJkgmUploads");
}

} // namespace

int main()
{
    try
    {
        testCommandsAndPatchOp();
    }
    catch ( const sed_agent::AgentError& err )
    {
        check(false, "unexpected AgentError: " + err.errorCode + ": " + err.message);
    }
    catch ( const std::exception& ex )
    {
        check(false, std::string("unexpected exception: ") + ex.what());
    }
    if ( g_failures != 0 )
    {
        std::cerr << g_failures << " coop_mp_verify command test(s) failed\n";
        return 1;
    }
    std::cout << "coop_mp_verify command tests passed\n";
    return 0;
}
