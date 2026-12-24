#include "sed/assets/episode.hpp"
#include "sed/assets/gob.hpp"
#include "sed/assets/models_dat.hpp"
#include "sed/level/jkweb_bundle.hpp"
#include "sed/level/package.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace
{

int gFailures = 0;

void check(const bool condition, const std::string& message)
{
    if ( !condition )
    {
        ++gFailures;
        std::cerr << "FAIL: " << message << '\n';
    }
}

const char* kMinimalMpJkl =
    "SECTION: MATERIALS\n"
    "World Materials 1\n"
    "0: wall.mat\n"
    "END\n"
    "SECTION: THINGS\n"
    "World things 8\n"
    "0: walkplayer walkplayer 0 0 0 0 0 0 0\n"
    "1: walkplayer walkplayer 1 0 0 0 0 0 0\n"
    "END\n";

sed::level::JkWebBundleRequest baseEpisodeRequest()
{
    sed::level::JkWebBundleRequest req{};
    req.mode = sed::level::JkWebBundleMode::EpisodeArchive;
    req.targetProfile = sed::level::EngineProfileId::JkWeb;
    req.game = sed::ProjectType::JKDF2;
    req.outputBasename = "custom_arena";
    req.archiveExtension = ".gob";
    req.packageRequest.inputBytes = kMinimalMpJkl;
    req.packageRequest.levelFileName = "arena01.jkl";
    req.packageRequest.episodeTitle = "Custom Arena";
    req.packageRequest.episodeType = 2; // MP
    req.packageRequest.archiveExtension = ".gob";
    sed::level::PackageArchiveInput arch{};
    arch.label = "res.gob";
    arch.entries = {
        { "mat/wall.mat", "MAT_PAYLOAD_BYTES_0123456789" },
        { "misc/cogstrings.uni", "MSGS 1\n\"ARENA01.JKL\" 0 \"Custom Arena Map\"\nEND\n" },
    };
    req.packageRequest.archives.push_back(std::move(arch));
    req.packageRequest.extraResources.push_back({ "cogstrings.uni", "misc" });
    return req;
}

void testReservedRetailNamesAndBasenameRules()
{
    using namespace sed::level;

    check(reservedRetailEpisodeNames().size() == 10u, "exactly 10 reserved retail episode names");
    const std::array<std::string_view, 10> allReserved = {
        "jk1", "jk1ctf", "jk1mp", "jk1demo", "jk1mpdem",
        "jk1mpdemo", "jkm", "jkm_kfy", "jkm_mp", "jkm_saber"
    };
    for ( const std::string_view name : allReserved )
    {
        check(isReservedRetailEpisodeName(name), "rejects reserved retail name: " + std::string(name));
        std::string upper(name);
        std::transform(upper.begin(), upper.end(), upper.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
        check(isReservedRetailEpisodeName(upper + ".GOB"), "rejects uppercase reserved name with .GOB: " + upper);
        check(isReservedRetailEpisodeName(upper + ".goo"), "rejects reserved name with .goo: " + upper);

        auto req = baseEpisodeRequest();
        req.outputBasename = std::string(name);
        const auto plan = planJkWebBundle(req);
        check(!plan.canBuild && plan.hasIssue("ReservedRetailEpisodeName"),
            "bundler blocks reserved retail episode name: " + std::string(name));
    }

    check(!isReservedRetailEpisodeName("my_arena"), "custom episode name is not reserved");
    check(isValidJkWebEpisodeBasename(std::string(31u, 'a')), "31-char basename is valid");
    check(!isValidJkWebEpisodeBasename(std::string(32u, 'a')), "32-char basename is rejected");
    check(!isValidJkWebEpisodeBasename(""), "empty basename is rejected");
    check(!isValidJkWebEpisodeBasename(".hidden"), "leading dot basename is rejected");
    check(!isValidJkWebEpisodeBasename("bad..name"), "double-dot basename is rejected");
    for ( const std::string bad : { "a/b", "a\\b", "a:b", "a*b", "a?b", "a\"b", "a<b", "a>b", "a|b" } )
    {
        check(!isValidJkWebEpisodeBasename(bad), "Windows-illegal basename rejected: " + bad);
    }

    auto longReq = baseEpisodeRequest();
    longReq.outputBasename = std::string(32u, 'x');
    const auto longPlan = planJkWebBundle(longReq);
    check(!longPlan.canBuild && longPlan.hasIssue("InvalidEpisodeBasename"),
        "bundler blocks >31-char episode basename");
}

void testHostTypesAndCogStringsAndTargetAwareFogJkgm()
{
    using namespace sed::level;

    check(isHostableEpisodeType(2, sed::ProjectType::JKDF2), "JK1 TYPE 2 hostable");
    check(isHostableEpisodeType(4, sed::ProjectType::JKDF2), "JK1 TYPE 4 hostable");
    check(isHostableEpisodeType(8, sed::ProjectType::JKDF2), "JK1 TYPE 8 hostable");
    check(!isHostableEpisodeType(16, sed::ProjectType::JKDF2), "JK1 TYPE 16 not hostable");
    check(isHostableEpisodeType(16, sed::ProjectType::MOTS), "MotS TYPE 16 hostable");
    check(!isHostableEpisodeType(1, sed::ProjectType::JKDF2), "TYPE 1 is SP/Co-op, not MP HOST_TYPES");

    // 1. Valid JKWeb MP episode builds cleanly with SHA-256 fingerprint & wire estimate
    auto req = baseEpisodeRequest();
    const auto okPlan = planJkWebBundle(req);
    check(okPlan.canBuild && !okPlan.outputData.empty() && okPlan.outputSha256.size() == 64u
            && okPlan.fingerprintSha256 == okPlan.outputSha256,
        "valid JKWeb MP episode builds with deterministic SHA-256 fingerprint");
    check(okPlan.cogStringsChecked && okPlan.cogStringsHasLevelName,
        "cogstrings.uni level name verified");
    check(okPlan.wireTransfer.rawBytes == okPlan.outputBytes
            && okPlan.wireTransfer.blockCount == 1u
            && okPlan.wireTransfer.estimatedDeflateWireBytes > 0u
            && okPlan.wireTransfer.estimatedP2pSeconds >= 0.0,
        "wire transfer estimate populated");

    // 2. TYPE 1 episode warns on JKWeb (or errors when requireHostableMultiplayer=true), OK for MotS-Fixes Co-op
    auto spReq = baseEpisodeRequest();
    spReq.packageRequest.episodeType = 1;
    const auto spWarn = planJkWebBundle(spReq);
    check(spWarn.canBuild && spWarn.hasIssue("EpisodeTypeSinglePlayerRequiresCoopToggle"),
        "TYPE 1 warns about JKWeb Experimental Co-op toggle");
    spReq.requireHostableMultiplayer = true;
    const auto spErr = planJkWebBundle(spReq);
    check(!spErr.canBuild && spErr.hasIssue("EpisodeTypeNotHostable"),
        "TYPE 1 errors when requireHostableMultiplayer=true");
    spReq.targetProfile = EngineProfileId::OpenJkdf2MotsFixes;
    spReq.requireHostableMultiplayer = false;
    const auto coopPlan = planJkWebBundle(spReq);
    check(coopPlan.canBuild && !coopPlan.hasIssue("EpisodeTypeSinglePlayerRequiresCoopToggle"),
        "TYPE 1 is cleanly accepted for OpenJKDF2-MotS-Fixes Online Co-op");

    // 3. Auto-generate misc/cogstrings.uni when missing and requested
    auto noUniReq = baseEpisodeRequest();
    noUniReq.packageRequest.extraResources.clear();
    noUniReq.packageRequest.archives[0].entries.pop_back();
    const auto warnMissingUni = planJkWebBundle(noUniReq);
    check(warnMissingUni.canBuild && warnMissingUni.hasIssue("MissingCogStringsLevelName"),
        "missing misc/cogstrings.uni emits warning");
    noUniReq.autoGenerateCogStrings = true;
    noUniReq.levelDisplayName = "Bespin Foundry";
    const auto genUni = planJkWebBundle(noUniReq);
    check(genUni.canBuild && genUni.cogStringsHasLevelName && !genUni.hasIssue("MissingCogStringsLevelName"),
        "autoGenerateCogStrings emits valid misc/cogstrings.uni entry");
    if ( genUni.canBuild )
    {
        std::vector<std::byte> raw(genUni.outputData.size());
        std::memcpy(raw.data(), genUni.outputData.data(), genUni.outputData.size());
        const auto gob = sed::assets::GobArchive::fromBytes(std::move(raw));
        check(gob.contains("misc/cogstrings.uni"), "auto-generated misc/cogstrings.uni present inside GOB");
    }

    // 4. Target-aware misc/fog.json & jkgm/ bundling: include on MotS-Fixes; warn or strip on JKWeb
    auto gfxReq = baseEpisodeRequest();
    gfxReq.fogJsonBytes = R"({"schemaVersion":1,"levels":{"arena01.jkl":{"enabled":true,"mode":"exp2","density":0.04}}})";
    gfxReq.jkgmFiles.push_back({ "jkgm/materials/arena/metadata.json", R"({"materials":[]})", "jkgm" });

    gfxReq.targetProfile = EngineProfileId::OpenJkdf2MotsFixes;
    const auto mfPlan = planJkWebBundle(gfxReq);
    check(mfPlan.canBuild && mfPlan.fogJsonIncluded && mfPlan.jkgmFilesIncluded == 1u
            && mfPlan.strippedEntries.empty() && !mfPlan.hasIssue("UnsupportedAssetForTargetProfile"),
        "OpenJKDF2-MotS-Fixes includes misc/fog.json and jkgm/ without warnings");
    if ( mfPlan.canBuild )
    {
        std::vector<std::byte> raw(mfPlan.outputData.size());
        std::memcpy(raw.data(), mfPlan.outputData.data(), mfPlan.outputData.size());
        const auto gob = sed::assets::GobArchive::fromBytes(std::move(raw));
        check(gob.contains("misc/fog.json") && gob.contains("jkgm/materials/arena/metadata.json"),
            "MotS-Fixes GOB physically contains misc/fog.json and jkgm/materials/arena/metadata.json");
    }

    gfxReq.targetProfile = EngineProfileId::JkWeb;
    gfxReq.stripUnsupported = false;
    const auto webWarnPlan = planJkWebBundle(gfxReq);
    check(webWarnPlan.canBuild && webWarnPlan.hasIssue("UnsupportedAssetForTargetProfile")
            && webWarnPlan.fogJsonIncluded && webWarnPlan.jkgmFilesIncluded == 1u,
        "JKWeb with stripUnsupported=false warns on misc/fog.json and jkgm/");

    gfxReq.stripUnsupported = true;
    const auto webStripPlan = planJkWebBundle(gfxReq);
    check(webStripPlan.canBuild && !webStripPlan.fogJsonIncluded && webStripPlan.jkgmFilesIncluded == 0u
            && webStripPlan.strippedEntries.size() == 2u
            && webStripPlan.hasIssue("StrippedUnsupportedTargetAsset"),
        "JKWeb with stripUnsupported=true strips misc/fog.json and jkgm/ cleanly");
    if ( webStripPlan.canBuild )
    {
        std::vector<std::byte> raw(webStripPlan.outputData.size());
        std::memcpy(raw.data(), webStripPlan.outputData.data(), webStripPlan.outputData.size());
        const auto gob = sed::assets::GobArchive::fromBytes(std::move(raw));
        check(!gob.contains("misc/fog.json") && !gob.contains("jkgm/materials/arena/metadata.json"),
            "stripped JKWeb GOB omits misc/fog.json and jkgm/");
    }

    // 5. IndexedDB 2 GiB cap check
    auto dbReq = baseEpisodeRequest();
    dbReq.existingStoredIndexedDbBytes = kJkWebMaxIndexedDbBytes;
    const auto dbPlan = planJkWebBundle(dbReq);
    check(!dbPlan.canBuild && dbPlan.hasIssue("IndexedDbQuotaExceeded"),
        "exceeding 2 GiB IndexedDB cap blocks JKWeb bundle");
}

void testPathModPackRulesAndMerge()
{
    using namespace sed::level;

    // Excluded extensions (all 14 from mods.js) + thumbs.db / desktop.ini / __macosx / dotfiles
    const std::array<std::string_view, 14> excludedExts = {
        ".exe", ".dll", ".ico", ".ini", ".txt", ".url", ".pdf",
        ".htm", ".html", ".zip", ".rar", ".7z", ".bak", ".tmp"
    };
    for ( const std::string_view ext : excludedExts )
    {
        check(isJkWebExcludedExtension(ext), "recognizes excluded extension: " + std::string(ext));
        check(!isJkWebPackableModPath("misc/readme" + std::string(ext)),
            "packable rejects excluded extension: " + std::string(ext));
    }
    check(!isJkWebPackableModPath("misc/Thumbs.db"), "rejects Thumbs.db");
    check(!isJkWebPackableModPath("misc/desktop.ini"), "rejects desktop.ini");
    check(!isJkWebPackableModPath("__MACOSX/mat/wall.mat"), "rejects __MACOSX");
    check(!isJkWebPackableModPath("mat/.DS_Store"), "rejects dotfiles");

    // Path length (127 vs 128) & depth (8 vs 9)
    const std::string path127 = "mat/" + std::string(119u, 'a') + ".mat";
    check(path127.size() == 127u && isValidJkWebRelativePath(path127), "127-byte relative path is valid");
    const std::string path128 = "mat/" + std::string(120u, 'a') + ".mat";
    check(path128.size() == 128u && !isValidJkWebRelativePath(path128), "128-byte relative path is rejected");
    check(isValidJkWebRelativePath("mat/a/b/c/d/e/f/g/x.mat"), "depth 8 (8 slashes) is valid");
    check(!isValidJkWebRelativePath("mat/a/b/c/d/e/f/g/h/x.mat"), "depth 9 (9 slashes) is rejected");
    check(!isValidJkWebRelativePath("mat/trailingdot./x.mat"), "trailing dot component is rejected");

    // MOD_RESOURCE_DIRS (13 dirs)
    check(jkWebModResourceDirs().size() == 13u, "13 MOD_RESOURCE_DIRS");

    // Build a valid multi-mod -path pack merging 2 models.dat + 2 sabers.dat + optional graphics pack
    JkWebBundleRequest modReq{};
    modReq.mode = JkWebBundleMode::PathModPack;
    modReq.targetProfile = EngineProfileId::JkWeb;
    modReq.outputBasename = "arena_mod";
    modReq.modFiles = {
        { "mat/custom.mat", "MATDATA", "mod" },
        { "3do/hero.3do", "3DODATA", "mod" },
        { "cog/arena.cog", "COGDATA", "mod" },
    };
    modReq.modelsDatLayers = {
        "nummodels: 2\n0: ky.3do ky.snd\n1: hero.3do hero.snd\n",
        "nummodels: 2\n0: HERO.3DO override.snd\n1: droid.3do droid.snd\n",
    };
    modReq.sabersDatLayers = {
        "numsabers: 1\n0: sabergreen.bm sabergreen0.mat sabergreen1.mat\n",
        "numsabers: 2\n0: sabergreen.bm sabergreen0.mat sabergreen1.mat\n1: saberblue.bm saberblue0.mat saberblue1.mat\n",
    };
    modReq.optionalGraphicsPacks = { "jke.gob" };

    const auto modPlan = planJkWebBundle(modReq);
    check(modPlan.canBuild && modPlan.mergedModelsCount == 3u && modPlan.mergedSabersCount == 2u
            && modPlan.optionalLocalPacks.size() == 1u && modPlan.fingerprintSha256.size() == 64u,
        "valid -path mod pack merges models.dat (3 unique) + sabers.dat (2 unique) and isolates optional packs");

    // Adding an optional graphics pack MUST NOT change mod fingerprint!
    auto modReqNoOpt = modReq;
    modReqNoOpt.optionalGraphicsPacks.clear();
    const auto modPlanNoOpt = planJkWebBundle(modReqNoOpt);
    check(modPlan.fingerprintSha256 == modPlanNoOpt.fingerprintSha256,
        "optional graphics packs (jke.gob) never taint mod fingerprint");

    // Excluded extension inside modFiles blocks pack
    auto badExtReq = modReq;
    badExtReq.modFiles.push_back({ "misc/installer.exe", "MZ", "bad" });
    const auto badExtPlan = planJkWebBundle(badExtReq);
    check(!badExtPlan.canBuild && badExtPlan.hasIssue("ExcludedModFile"),
        "excluded .exe inside modFiles blocks JKWeb mod pack");

    // Unrecognized top-level dir blocks JKWeb mod pack
    auto badDirReq = modReq;
    badDirReq.modFiles.push_back({ "shaders/custom.glsl", "void main(){}", "bad" });
    const auto badDirPlan = planJkWebBundle(badDirReq);
    check(!badDirPlan.canBuild && badDirPlan.hasIssue("UnsupportedModResourceDir"),
        "top-level dir outside MOD_RESOURCE_DIRS blocks JKWeb mod pack");

    // File-vs-directory prefix collision blocks pack
    auto collideReq = modReq;
    collideReq.modFiles.push_back({ "mat/custom.mat/nested.mat", "X", "bad" });
    const auto collidePlan = planJkWebBundle(collideReq);
    check(!collidePlan.canBuild && collidePlan.hasIssue("ModPathPrefixCollision"),
        "file-vs-directory path prefix collision blocks JKWeb mod pack");
}

void testModelsDatAndSabersDatReadWriteMerge()
{
    using namespace sed::assets;

    // models.dat round-trip with nummodels: header (matching jkGUIBuildMulti.c)
    ModelsDatFile m1{};
    m1.a3dos = { "ky.3do", "boba.3do" };
    m1.snds = { "ky.snd", "boba.snd" };
    const std::string mText = saveToModelsDatText(m1);
    check(mText.find("nummodels: 2") != std::string::npos
            && mText.find("0: ky.3do ky.snd") != std::string::npos,
        "saveToModelsDatText emits engine-exact nummodels header and indexed rows");

    std::istringstream mIn(mText);
    const ModelsDatFile mReloaded = loadFromModelsDat(mIn);
    check(mReloaded.a3dos == m1.a3dos && mReloaded.snds == m1.snds,
        "models.dat round-trips identically through loadFromModelsDat");

    // Multi-mod models.dat dedup merge (case-insensitive dedup on model filename)
    ModelsDatFile m2{};
    m2.a3dos = { "BOBA.3DO", "storm.3do" };
    m2.snds = { "boba_alt.snd", "storm.snd" };
    const std::array<ModelsDatFile, 2> mLayers = { m1, m2 };
    const ModelsDatFile mMerged = mergeModelsDatFiles(mLayers);
    check(mMerged.a3dos.size() == 3u
            && mMerged.a3dos[0] == "ky.3do"
            && mMerged.a3dos[1] == "boba.3do"
            && mMerged.a3dos[2] == "storm.3do"
            && mMerged.snds[1] == "boba.snd",
        "mergeModelsDatFiles deduplicates case-insensitively on 3DO model name preserving deterministic order");

    // sabers.dat 3-field round-trip (BM, sideMat, tipMat matching jkGUIBuildMulti.c:462)
    SabersDatFile s1{};
    s1.sabers = {
        { "sabergreen.bm", "sabergreen0.mat", "sabergreen1.mat" },
        { "saberred.bm", "saberred0.mat", "saberred1.mat" },
    };
    const std::string sText = saveToSabersDatText(s1);
    check(sText.find("numsabers: 2") != std::string::npos
            && sText.find("0: sabergreen.bm sabergreen0.mat sabergreen1.mat") != std::string::npos,
        "saveToSabersDatText emits engine-exact numsabers header and 3-field rows");

    std::istringstream sIn(sText);
    const SabersDatFile sReloaded = loadFromSabersDat(sIn);
    check(sReloaded.sabers.size() == 2u
            && sReloaded.sabers[0].bm == "sabergreen.bm"
            && sReloaded.sabers[0].sideMat == "sabergreen0.mat"
            && sReloaded.sabers[0].tipMat == "sabergreen1.mat"
            && sReloaded.sabers[1].bm == "saberred.bm",
        "sabers.dat round-trips identically through loadFromSabersDat");

    // Multi-mod sabers.dat dedup merge
    SabersDatFile s2{};
    s2.sabers = {
        { "SABERRED.BM", "SABERRED0.MAT", "SABERRED1.MAT" },
        { "saberpurple.bm", "saberpurple0.mat", "saberpurple1.mat" },
    };
    const std::array<SabersDatFile, 2> sLayers = { s1, s2 };
    const SabersDatFile sMerged = mergeSabersDatFiles(sLayers);
    check(sMerged.sabers.size() == 3u
            && sMerged.sabers[2].bm == "saberpurple.bm",
        "mergeSabersDatFiles deduplicates case-insensitively across mod layers");

    // Verify wire deflate estimator compresses repetitive data well and doesn't claim impossible ratio on pseudo-random
    const std::string repetitive(128u * 1024u, 'A');
    const auto repEst = sed::level::estimateJkWebWireTransfer(repetitive);
    check(repEst.estimatedDeflateWireBytes < repetitive.size() / 4u && repEst.blockCount == 1u,
        "wire estimator reflects high compressibility on repetitive input");

    std::string noisy(64u * 1024u, '\0');
    std::uint32_t rng = 0x12345678u;
    for ( char& c : noisy )
    {
        rng ^= rng << 13u;
        rng ^= rng >> 17u;
        rng ^= rng << 5u;
        c = static_cast<char>(rng & 0xFFu);
    }
    const auto noisyEst = sed::level::estimateJkWebWireTransfer(noisy);
    check(noisyEst.estimatedDeflateWireBytes >= noisy.size() * 9u / 10u,
        "wire estimator stays honest (~1:1) on incompressible random payload");

    // Multi-block (2.5 MiB) spans 3 exact 1 MiB blocks
    const std::string multiBlock(2u * 1024u * 1024u + 512u * 1024u, 'Z');
    const auto mbEst = sed::level::estimateJkWebWireTransfer(multiBlock);
    check(mbEst.blockCount == 3u, "2.5 MiB payload spans 3 1-MiB deflate blocks");
}

void testPackageRequestProfileIntegration()
{
    using namespace sed::level;

    PackageRequest req{};
    req.inputBytes = kMinimalMpJkl;
    req.levelFileName = "arena01.jkl";
    req.episodeTitle = "Arena";
    req.episodeType = 2;
    req.archiveExtension = ".gob";
    req.archives.push_back({ "res.gob", false, { { "mat/wall.mat", "MATBYTES" } } });

    const auto retailDefault = planLevelPackage(req);
    check(retailDefault.canBuild, "default planLevelPackage succeeds");

    // Setting engineProfile = JkWeb with a reserved outputBasename flags an error!
    req.engineProfile = EngineProfileId::JkWeb;
    req.outputBasename = "jk1mp";
    const auto reservedBlocked = planLevelPackage(req);
    check(!reservedBlocked.canBuild
            && std::any_of(reservedBlocked.issues.begin(), reservedBlocked.issues.end(),
                [](const PackageIssue& i) { return i.code == "ReservedRetailEpisodeName"; }),
        "planLevelPackage with JkWeb profile blocks reserved retail episode name");

    req.outputBasename = "arena_custom";
    const auto customOk = planLevelPackage(req);
    check(customOk.canBuild, "planLevelPackage with JkWeb profile allows non-reserved basename");

    // Loose additionalEntries satisfy level dependencies inside EpisodeArchive mode.
    JkWebBundleRequest looseReq{};
    looseReq.mode = JkWebBundleMode::EpisodeArchive;
    looseReq.targetProfile = EngineProfileId::JkWeb;
    looseReq.game = sed::ProjectType::JKDF2;
    looseReq.outputBasename = "loose_custom_mp";
    looseReq.autoGenerateCogStrings = true;
    looseReq.packageRequest.inputBytes = kMinimalMpJkl;
    looseReq.packageRequest.levelFileName = "arena01.jkl";
    looseReq.packageRequest.episodeTitle = "Loose Custom";
    looseReq.packageRequest.episodeType = 2;
    looseReq.additionalEntries.push_back({ "mat/wall.mat", "MATBYTES", "wall.mat" });
    const auto loosePlan = planJkWebBundle(looseReq);
    check(loosePlan.canBuild && !loosePlan.hasErrors() && !loosePlan.outputData.empty(),
        "EpisodeArchive mode resolves level dependencies supplied via additionalEntries");
}

} // namespace

int main()
{
    testReservedRetailNamesAndBasenameRules();
    testHostTypesAndCogStringsAndTargetAwareFogJkgm();
    testPathModPackRulesAndMerge();
    testModelsDatAndSabersDatReadWriteMerge();
    testPackageRequestProfileIntegration();

    if ( gFailures != 0 )
    {
        std::cerr << gFailures << " JKWeb bundle test(s) FAILED\n";
        return 1;
    }
    std::cout << "JKWeb bundle & models/sabers.dat tests passed\n";
    return 0;
}
