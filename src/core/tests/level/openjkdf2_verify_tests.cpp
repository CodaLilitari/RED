#include "sed/level/openjkdf2_verify.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

namespace
{

int g_failures = 0;

void check(const bool condition, const std::string& message)
{
    if ( !condition )
    {
        ++g_failures;
        std::cerr << "FAIL: " << message << '\n';
    }
}

std::int32_t addBoxSector(
    sed::Level& level,
    const double x0,
    const double y0,
    const double z0,
    const double x1,
    const double y1,
    const double z1,
    const float cornerLight)
{
    const std::int32_t secIdx = static_cast<std::int32_t>(level.sectors.size());
    sed::Sector& sec = level.newSector();
    sec.num = secIdx;
    sec.ambient = sed::ColorF{ cornerLight * 0.5f, cornerLight * 0.5f, cornerLight * 0.5f, 1.0f };
    sec.vertices = {
        { x0, y0, z0, 0 },
        { x1, y0, z0, 0 },
        { x1, y1, z0, 0 },
        { x0, y1, z0, 0 },
        { x0, y0, z1, 0 },
        { x1, y0, z1, 0 },
        { x1, y1, z1, 0 },
        { x0, y1, z1, 0 },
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
        const sed::ColorF col{ cornerLight, cornerLight, cornerLight, cornerLight };
        surf.texVertices = { { 0, 0, col }, { 1, 0, col }, { 1, 1, col }, { 0, 1, col } };
        sec.addSurface(std::move(surf));
    }
    return secIdx;
}

void adjoinSurfaces(
    sed::Level& level,
    const std::int32_t secA,
    const std::int32_t surfA,
    const std::int32_t secB,
    const std::int32_t surfB)
{
    auto& a = level.sectors[static_cast<std::size_t>(secA)].surfaces[static_cast<std::size_t>(surfA)];
    auto& b = level.sectors[static_cast<std::size_t>(secB)].surfaces[static_cast<std::size_t>(surfB)];
    a.adjoin = sed::SurfaceRef{ secB, surfB };
    b.adjoin = sed::SurfaceRef{ secA, surfA };
    a.adjoinFlags = sed::SAF_Visible | sed::SAF_Move | sed::SAF_AllowSoundPass;
    b.adjoinFlags = sed::SAF_Visible | sed::SAF_Move | sed::SAF_AllowSoundPass;
    a.geo = 0;
    b.geo = 0;
}

void testShotSelectionManifestAndPlan()
{
    using namespace sed::level;

    check(toString(OpenJkdf2GfxPreset::Classic) == "classic", "classic preset string");
    check(toString(OpenJkdf2GfxPreset::Modern) == "modern", "modern preset string");
    check(toString(OpenJkdf2GfxPreset::Ultra) == "ultra", "ultra preset string");
    check(toString(OpenJkdf2GfxPreset::Pathtrace) == "pathtrace", "pathtrace preset string");
    check(parseOpenJkdf2GfxPreset("MODERN") == OpenJkdf2GfxPreset::Modern, "case-insensitive preset parse");
    check(!parseOpenJkdf2GfxPreset("invalid").has_value(), "invalid preset rejected");

    sed::Level level{};
    level.kind = sed::ProjectType::MOTS;
    const auto s0 = addBoxSector(level, 0.0, 0.0, 0.0, 2.0, 2.0, 2.0, 0.25f);
    const auto s1 = addBoxSector(level, 2.0, 0.0, 0.0, 10.0, 8.0, 4.0, 0.90f); // large bright chamber
    adjoinSurfaces(level, s0, 5, s1, 4);

    sed::Thing& spawn = level.newThing();
    spawn.templateName = "walkplayer";
    spawn.name = "walkplayer";
    spawn.sector = s0;
    spawn.x = 1.0;
    spawn.y = 1.0;
    spawn.z = 0.12;
    spawn.yaw = 90.0;

    OpenJkdf2VerifyPlanOptions opts{};
    opts.episode = "mots_verify";
    opts.map = "cathedral.jkl";
    opts.presets = { OpenJkdf2GfxPreset::Classic, OpenJkdf2GfxPreset::Modern, OpenJkdf2GfxPreset::Ultra };
    opts.fogJsonPath = "misc/fog.json";
    opts.jkgmDir = "jkgm/materials/cathedral";
    opts.savedViewpoints.push_back(VerificationSavedViewpoint{
        "Balcony View",
        sed::TVector{ 6.0, 4.0, 2.5 },
        sed::TVector{ -10.0, 180.0, 0.0 },
        95.0,
        std::nullopt,
    });

    const auto planA = buildOpenJkdf2VerifyPlan(level, opts);
    const auto planB = buildOpenJkdf2VerifyPlan(level, opts);

    check(planA.game == "mots" && planA.captureFormat == "sed-engine-capture-v1"
            && planA.mcpProtocolTarget == "openjkdf2-mcp-1.3.0",
        "plan metadata targets MotS + MCP 1.3.0 + sed-engine-capture-v1");
    check(planA.presets.size() == 3 && planA.presets[1].cliFlag == "--gfx-preset modern",
        "paired presets include CLI flag");
    check(planA.shots.size() >= 3 && planA.shots.size() <= opts.maxShots,
        "auto-selects spawn, savedViewpoint, and renderBudget/litChamber shots");

    bool hasSpawn = false;
    bool hasSaved = false;
    bool hasChamberOrBudget = false;
    for ( const auto& shot : planA.shots )
    {
        if ( shot.source == "spawn" ) hasSpawn = true;
        if ( shot.source == "savedViewpoint" )
        {
            hasSaved = true;
            check(shot.sector == s1, "savedViewpoint automatically resolves containing sector");
        }
        if ( shot.source == "litChamber" || shot.source == "renderBudget" ) hasChamberOrBudget = true;
    }
    check(hasSpawn && hasSaved && hasChamberOrBudget, "shot sources cover spawn + savedViewpoint + chamber/budget");

    // Determinism check
    check(planA.shots.size() == planB.shots.size(), "shot selection deterministic count");
    for ( std::size_t i = 0; i < planA.shots.size(); ++i )
    {
        check(formatSedEngineCaptureV1(planA.shots[i], "/tmp/out.ppm")
                == formatSedEngineCaptureV1(planB.shots[i], "/tmp/out.ppm"),
            "sed-engine-capture-v1 formatting byte-for-byte deterministic");
    }

    const std::string manifest = formatSedEngineCaptureV1(planA.shots[0], "/tmp/shot-01.ppm");
    check(manifest.starts_with("sed-engine-capture-v1\n"), "manifest starts with sed-engine-capture-v1 header");
    check(manifest.find("/tmp/shot-01.ppm\n") != std::string::npos, "manifest terminates with PPM path");
}

void testSidecarParsingUploadsAndReceiptGrading()
{
    using namespace sed::level;

    const std::string sidecarJson = R"json({
      "width": 960,
      "height": 640,
      "meanLuma8": 74.25,
      "allBlack": false,
      "sha256": "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef",
      "gfxPreset": "modern",
      "graphics": {
        "glRenderer": "llvmpipe (LLVM 19.1.7, 256 bits)",
        "sdlVideoDriver": "offscreen"
      }
    })json";
    const auto parsed = parseCaptureSidecarJson(sidecarJson);
    check(parsed.valid && parsed.width == 960 && parsed.height == 640, "sidecar width/height parsed");
    check(parsed.meanLuma8.has_value() && std::abs(*parsed.meanLuma8 - 74.25) < 1e-6,
        "sidecar meanLuma8 parsed via sed::text::fromChars");
    check(parsed.allBlack.has_value() && !*parsed.allBlack, "sidecar allBlack parsed");
    check(parsed.sdlVideoDriver == "offscreen" && parsed.glRenderer.find("llvmpipe") != std::string::npos,
        "sidecar graphics metadata parsed");

    const std::string probeLog =
        "RENDERPROBE_CAPTURE frame=1 drawable=1280x720 scene_fbo=1280x720 bloom=1 ssao=1 ssaa=1 file=frame-000001.png\n"
        "RENDERPROBE_JKGM_UPLOAD {\"status\":\"uploaded\",\"kind\":\"albedo\",\"material\":\"mat/wall01.mat\",\"cel\":0,\"path\":\"jkgm/materials/cathedral/wall01.png\",\"pack\":\"cathedral\",\"signature\":\"abcd1234\"}\n"
        "RENDERPROBE_COMPLETE frames=300 captures=3 elapsed_ms=1200\n";
    const auto uploads = parseRenderProbeJkgmUploads(probeLog);
    check(uploads.size() == 1 && uploads[0].uploaded && uploads[0].status == "uploaded"
            && uploads[0].kind == "albedo" && uploads[0].material == "mat/wall01.mat"
            && uploads[0].path == "jkgm/materials/cathedral/wall01.png" && uploads[0].cel == 0,
        "real engine RENDERPROBE_JKGM_UPLOAD status=uploaded parsed");

    const std::string failedProbeLog =
        "RENDERPROBE_JKGM_UPLOAD {\"status\":\"decode_failed\",\"kind\":\"emissive\",\"material\":\"mat/glow01.mat\",\"cel\":1,\"path\":\"jkgm/materials/cathedral/glow01_e.png\"}\n"
        "RENDERPROBE_JKGM_UPLOAD {\"status\":\"storage_mismatch\",\"kind\":\"albedo\",\"material\":\"mat/floor01.mat\",\"cel\":0,\"path\":\"jkgm/materials/cathedral/floor01.png\"}\n";
    const auto failedUploads = parseRenderProbeJkgmUploads(failedProbeLog);
    check(failedUploads.size() == 2 && !failedUploads[0].uploaded && failedUploads[0].status == "decode_failed"
            && failedUploads[0].kind == "emissive" && failedUploads[0].cel == 1
            && !failedUploads[1].uploaded && failedUploads[1].status == "storage_mismatch",
        "real engine decode_failed and storage_mismatch RENDERPROBE_JKGM_UPLOAD records parse as uploaded=false");

    const std::string hashA(64, 'a');
    const std::string hashB(64, 'b');
    std::vector<OpenJkdf2ShotReceipt> goodShots{
        { "spawn-01", "classic", true, 960, 640, 48.5, false, hashA, hashA, "llvmpipe", "offscreen", {} },
        { "spawn-01", "modern", true, 960, 640, 62.0, false, hashB, hashB, "llvmpipe", "offscreen", {} },
    };
    OpenJkdf2ReceiptGradeOptions gradeOpts{};
    gradeOpts.requireDistinctPresets = true;
    gradeOpts.minExpectedJkgmUploads = 1;
    const auto passGrade = gradeOpenJkdf2VerifyReceipt(goodShots, uploads, gradeOpts);
    check(passGrade.passed && passGrade.passedShots == 2 && passGrade.presetPairsChecked == 1
            && passGrade.identicalPresetPairs == 0 && passGrade.jkgmUploadCount == 1
            && passGrade.jkgmFailedUploadCount == 0,
        "paired non-black distinct preset receipts with JKGM upload pass grading");

    // Mutation: decode_failed/storage_mismatch uploads MUST FAIL grading and NOT satisfy minExpectedJkgmUploads!
    const auto failedUploadGrade = gradeOpenJkdf2VerifyReceipt(goodShots, failedUploads, gradeOpts);
    check(!failedUploadGrade.passed && failedUploadGrade.jkgmUploadCount == 0
            && failedUploadGrade.jkgmFailedUploadCount == 2 && failedUploadGrade.failures.size() >= 3,
        "failed JKGM uploads fail receipt grading and do not count toward minExpectedJkgmUploads");

    // Mutation: even with minExpectedJkgmUploads=0 and one successful upload alongside a failed one, grading MUST FAIL!
    std::vector<RenderProbeJkgmUpload> mixedUploads{ uploads[0], failedUploads[0] };
    auto zeroMinOpts = gradeOpts;
    zeroMinOpts.minExpectedJkgmUploads = 0;
    const auto mixedGrade = gradeOpenJkdf2VerifyReceipt(goodShots, mixedUploads, zeroMinOpts);
    check(!mixedGrade.passed && mixedGrade.jkgmUploadCount == 1 && mixedGrade.jkgmFailedUploadCount == 1,
        "mixed uploaded + decode_failed fails grading");

    // Mutation: all-black shot must FAIL grading!
    auto blackShots = goodShots;
    blackShots[1].allBlack = true;
    blackShots[1].meanLuma8 = 0.0;
    const auto blackGrade = gradeOpenJkdf2VerifyReceipt(blackShots, uploads, gradeOpts);
    check(!blackGrade.passed && blackGrade.allBlackShots == 1,
        "allBlack / zero-luma shot fails receipt grading");

    // Mutation: missing SHA-256 must FAIL grading!
    auto badHashShots = goodShots;
    badHashShots[0].pngSha256 = "not-a-sha256";
    badHashShots[0].ppmSha256.clear();
    const auto hashGrade = gradeOpenJkdf2VerifyReceipt(badHashShots, uploads, gradeOpts);
    check(!hashGrade.passed && hashGrade.missingSha256Shots == 1,
        "invalid SHA-256 fails receipt grading");

    // Mutation: identical preset hashes fail when requireDistinctPresets=true, warn when false
    auto sameHashShots = goodShots;
    sameHashShots[1].pngSha256 = hashA;
    sameHashShots[1].ppmSha256 = hashA;
    const auto sameStrict = gradeOpenJkdf2VerifyReceipt(sameHashShots, uploads, gradeOpts);
    check(!sameStrict.passed && sameStrict.identicalPresetPairs == 1,
        "identical preset SHA-256 fails when requireDistinctPresets=true");
    auto relaxedOpts = gradeOpts;
    relaxedOpts.requireDistinctPresets = false;
    const auto sameRelaxed = gradeOpenJkdf2VerifyReceipt(sameHashShots, uploads, relaxedOpts);
    check(sameRelaxed.passed && !sameRelaxed.warnings.empty(),
        "identical preset SHA-256 emits warning when requireDistinctPresets=false");

    // Malformed sidecar & empty level fallback safety
    const auto badSidecar = parseCaptureSidecarJson("not json");
    check(!badSidecar.valid && !badSidecar.error.empty(), "malformed sidecar rejected cleanly");
    const auto sciSidecar = parseCaptureSidecarJson(R"json({"width":640,"height":480,"meanLuma8":1.25e+2,"allBlack":false})json");
    check(sciSidecar.valid && sciSidecar.meanLuma8.has_value() && std::abs(*sciSidecar.meanLuma8 - 125.0) < 1e-6,
        "scientific-notation meanLuma8 parsed via sed::text::fromChars");

    sed::Level emptyLevel{};
    const auto emptyPlan = buildOpenJkdf2VerifyPlan(emptyLevel);
    check(emptyPlan.shots.size() == 1 && !emptyPlan.presets.empty(),
        "empty level produces deterministic single fallback shot");
}

} // namespace

int main()
{
    testShotSelectionManifestAndPlan();
    testSidecarParsingUploadsAndReceiptGrading();

    if ( g_failures != 0 )
    {
        std::cerr << g_failures << " openjkdf2_verify test(s) failed\n";
        return 1;
    }
    std::cout << "openjkdf2_verify tests passed\n";
    return 0;
}
