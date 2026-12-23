#include "sed/assets/level_fog.hpp"
#include "sed/assets/png.hpp"
#include "sed/render/software_snapshot.hpp"

#include <cmath>
#include <cstddef>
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

bool near(const double a, const double b, const double eps = 1e-4)
{
    return std::fabs(a - b) <= eps;
}

sed::Sector makeBoxSector(
    const std::int32_t id,
    const double minX, const double maxX,
    const double minY, const double maxY,
    const double minZ, const double maxZ,
    const std::int32_t sectorFlags = 0,
    const bool ceilingSky = false,
    const std::string& wallMat = "wall01.mat",
    const std::string& skyMat = "alpsky.mat")
{
    sed::Sector s{};
    s.id = id;
    s.flags = sectorFlags;
    s.ambient = sed::ColorF{ 1.0f, 1.0f, 1.0f, 1.0f };
    s.vertices = {
        { minX, minY, minZ }, { maxX, minY, minZ }, { maxX, maxY, minZ }, { minX, maxY, minZ },
        { minX, minY, maxZ }, { maxX, minY, maxZ }, { maxX, maxY, maxZ }, { minX, maxY, maxZ },
    };

    auto addQuad = [&](const std::array<std::int32_t, 4> verts, const sed::TVector& normal,
                       const std::string& mat, const std::int32_t surfFlags)
    {
        sed::Surface sf{};
        sf.geo = 4;
        sf.light = 0;
        sf.material = mat;
        sf.surfaceFlags = surfFlags;
        sf.normal = normal;
        sf.vertices.assign(verts.begin(), verts.end());
        sf.texVertices = {
            { 0.0, 0.0, sed::ColorWhite },
            { 1.0, 0.0, sed::ColorWhite },
            { 1.0, 1.0, sed::ColorWhite },
            { 0.0, 1.0, sed::ColorWhite },
        };
        s.surfaces.push_back(std::move(sf));
    };

    // Inward-facing box surfaces
    addQuad({ 0, 1, 2, 3 }, { 0, 0, 1 }, wallMat, sed::SF_Floor);
    addQuad({ 4, 7, 6, 5 }, { 0, 0, -1 }, ceilingSky ? skyMat : wallMat, ceilingSky ? sed::SF_SkyCeiling : 0);
    addQuad({ 0, 4, 5, 1 }, { 0, 1, 0 }, wallMat, 0);
    addQuad({ 1, 5, 6, 2 }, { -1, 0, 0 }, wallMat, 0);
    addQuad({ 2, 6, 7, 3 }, { 0, -1, 0 }, wallMat, 0);
    addQuad({ 3, 7, 4, 0 }, { 1, 0, 0 }, wallMat, 0);
    return s;
}

void testParseSerializeAndPrecedence()
{
    using namespace sed::assets;

    // 1. Reject invalid JSON, bad schemaVersion, oversized (> 4 MiB) input.
    check(!parseLevelFogJson("{ bad json").ok, "malformed fog JSON rejected");
    check(!parseLevelFogJson(R"({"schemaVersion":2,"levels":{"a.jkl":{}}})").ok, "schemaVersion 2 rejected");
    check(!parseLevelFogJson(R"({"schemaVersion":"1","levels":{"a.jkl":{}}})").ok, "string schemaVersion rejected");
    check(!parseLevelFogJson(R"({"schemaVersion":4294967297,"levels":{"a.jkl":{}}})").ok, "wrapped u32 schemaVersion rejected");
    {
        std::string huge(kLevelFogMaxJsonBytes + 1u, ' ');
        check(!parseLevelFogJson(huge).ok, ">4 MiB fog.json rejected");
    }

    // 2. Full sithFog.cpp sample with 0..255 & 0..1 RGB, negative start, heightZones, sector ranges, underwater, materials.
    const std::string json = R"JSON({
        "schemaVersion": 1,
        "levels": {
            "jkl\\ALPINE.JKL": {
                "enabled": true,
                "mode": "linear",
                "radial": true,
                "color": [220, 220, 230],
                "start": -2.0,
                "end": 18.0,
                "maxOpacity": 0.90,
                "skyFogFactor": 0.35,
                "emissiveAttenuation": 0.65,
                "transitionSec": 0.40,
                "skyMaterials": ["ALPSKY.MAT", "mat\\skybox.mat"],
                "excludeMaterials": ["cockpit_glass.mat", "ALPSKY.MAT"]
            },
            "cistern.jkl": {
                "mode": "exp2",
                "radial": false,
                "color": [0.2, 0.4, 0.6],
                "start": 1.0,
                "end": 12.0,
                "density": 0.12,
                "heightZones": [
                    { "maxZ": -2.0, "color": [200, 10, 10], "start": 0.5, "end": 5.0 },
                    { "minZ": -5.0, "maxZ": -1.0, "end": 4.0 }
                ],
                "sectors": {
                    "4-9": { "color": [0.5, 0.25, 0.75], "start": 2.0, "end": 10.0 },
                    "6": { "enabled": false }
                },
                "underwater": {
                    "enabled": true,
                    "color": [24, 75, 85],
                    "start": -1.0,
                    "end": 4.0,
                    "skyFogFactor": 0.96
                }
            }
        }
    })JSON";

    const auto parsed = parseLevelFogJson(json);
    check(parsed.ok, "valid multi-level fog.json parses cleanly");
    check(parsed.document.levels.size() == 2u, "parsed 2 normalized level entries");
    check(parsed.document.levels.contains("alpine.jkl") && parsed.document.levels.contains("cistern.jkl"),
          "level keys normalized to lowercase basenames");

    if ( !parsed.ok || !parsed.document.levels.contains("alpine.jkl") || !parsed.document.levels.contains("cistern.jkl") )
    {
        return;
    }

    const auto& alpine = parsed.document.levels.at("alpine.jkl");
    const auto alpineEval = evaluateLevelFog(alpine, 0, false, 0.0f);
    check(alpineEval.enabled && alpineEval.mode == LevelFogMode::Linear && alpineEval.radial,
          "alpine base mode/radial");
    check(near(alpineEval.color[0], 220.0 / 255.0) && near(alpineEval.color[2], 230.0 / 255.0),
          "alpine 0..255 color normalized to 0..1");
    check(near(alpineEval.start, -2.0) && near(alpineEval.end, 18.0), "alpine signed start and end preserved");
    check(near(alpineEval.skyFogFactor, 0.35) && near(alpineEval.emissiveAttenuation, 0.65),
          "alpine skyFogFactor and emissiveAttenuation");

    // Material classification: exclusion wins over sky!
    check(classifyLevelFogMaterial(alpine, "mat\\ALPSKY.MAT", true) == LevelFogSurfaceClass::Exempt,
          "excludeMaterials wins over skyMaterials and sky flag");
    check(classifyLevelFogMaterial(alpine, "skybox.mat", false) == LevelFogSurfaceClass::Sky,
          "skyMaterials classifies model sky as Sky");
    check(classifyLevelFogMaterial(alpine, "rock01.mat", true) == LevelFogSurfaceClass::Sky,
          "surface sky flag classifies surface as Sky");
    check(classifyLevelFogMaterial(alpine, "rock01.mat", false) == LevelFogSurfaceClass::Normal,
          "ordinary surface classified as Normal");

    // Precedence order: base < heightZones (array order) < sector range < exact sector < underwater
    const auto& cistern = parsed.document.levels.at("cistern.jkl");
    const auto baseOnly = evaluateLevelFog(cistern, 0, false, 5.0f);
    check(baseOnly.enabled && baseOnly.mode == LevelFogMode::Exp2 && !baseOnly.radial
              && near(baseOnly.color[0], 0.2) && near(baseOnly.density, 0.12),
          "cistern base exp2 profile");

    const auto hzEval = evaluateLevelFog(cistern, 0, false, -3.0f);
    check(near(hzEval.color[0], 200.0 / 255.0) && near(hzEval.start, 0.5) && near(hzEval.end, 4.0),
          "heightZones apply in declaration order (zone 1 color/start, zone 2 overrides end)");

    const auto rangeEval = evaluateLevelFog(cistern, 5, false, -3.0f);
    check(near(rangeEval.color[0], 0.5) && near(rangeEval.end, 10.0),
          "sector range override beats heightZones");

    const auto exactEval = evaluateLevelFog(cistern, 6, false, -3.0f);
    check(!exactEval.enabled, "exact sector override beats sector range (sector 6 disabled)");

    const auto underwaterEval = evaluateLevelFog(cistern, 6, true, -3.0f);
    check(underwaterEval.enabled && near(underwaterEval.color[1], 75.0 / 255.0)
              && near(underwaterEval.end, 4.0) && near(underwaterEval.skyFogFactor, 0.96),
          "underwater override beats exact sector disabled");

    // Fog factor math matching default_f.glsl
    // Linear: start=-2, end=18 -> dist=0 => 2/20 = 0.10, dist=8 => 10/20 = 0.50, clamped to maxOpacity=0.90
    check(near(computeLevelFogFactor(alpineEval, 0.0f, LevelFogSurfaceClass::Normal), 0.10),
          "linear fog factor at eye with negative start");
    check(near(computeLevelFogFactor(alpineEval, 8.0f, LevelFogSurfaceClass::Normal), 0.50),
          "linear fog factor mid-range");
    check(near(computeLevelFogFactor(alpineEval, 100.0f, LevelFogSurfaceClass::Normal), 0.90),
          "linear fog factor capped by maxOpacity");
    check(near(computeLevelFogFactor(alpineEval, 100.0f, LevelFogSurfaceClass::Sky), 0.35),
          "sky fog factor uses skyFogFactor");
    check(near(computeLevelFogFactor(alpineEval, 100.0f, LevelFogSurfaceClass::Exempt), 0.0),
          "exempt surface gets zero fog");

    // Exp2: start=1.0, density=0.12, dist=6.0 -> d = 5 * 0.12 = 0.6 -> 1 - exp(-0.36)
    const double expectedExp2 = 1.0 - std::exp(-(0.6 * 0.6));
    check(near(computeLevelFogFactor(baseOnly, 6.0f, LevelFogSurfaceClass::Normal), expectedExp2),
          "exp2 fog factor matches 1 - exp(-((dist - start) * density)^2)");

    // Deterministic serialize -> parse round-trip
    const std::string serialized = serializeLevelFogJson(parsed.document);
    const auto reparsed = parseLevelFogJson(serialized);
    check(reparsed.ok && reparsed.document.levels.size() == 2u, "serialized fog.json round-trips cleanly");
    if ( reparsed.ok && reparsed.document.levels.contains("cistern.jkl") )
    {
        const auto rtEval = evaluateLevelFog(reparsed.document.levels.at("cistern.jkl"), 6, true, -3.0f);
        check(rtEval.enabled && near(rtEval.color[1], 75.0 / 255.0) && near(rtEval.end, 4.0),
              "round-tripped cistern underwater evaluation matches");
    }
}

void testLevelAwareValidationAndScaffold()
{
    using namespace sed::assets;

    sed::Level lvl{};
    lvl.kind = sed::ProjectType::MOTS;
    lvl.sectors.push_back(makeBoxSector(0, 0, 10, 0, 10, 0, 6, 0, true, "stone01.mat", "canyon_sky.mat"));
    lvl.sectors.push_back(makeBoxSector(1, 10, 20, 0, 10, -4, 0, sed::SECF_Underwater, false, "wetwall.mat", ""));

    // Auto-scaffold detects skyMaterials + underwater sector!
    const auto doc = scaffoldLevelFogForLevel(lvl, "jkl\\My_Canyon.JKL");
    check(doc.schemaVersion == 1 && doc.levels.contains("my_canyon.jkl"),
          "scaffold normalizes level key");
    const auto& entry = doc.levels.at("my_canyon.jkl");
    check(entry.base.enabled && entry.underwater.has_value(),
          "scaffold auto-suggests underwater override when SECF_Underwater exists");
    check(entry.skyMaterials.size() == 1u && entry.skyMaterials[0] == "canyon_sky.mat",
          "scaffold auto-detects skyMaterials from SF_SkyCeiling/SF_SkyHorizon faces");

    // Validating scaffolded entry produces zero errors.
    const auto cleanDiags = validateLevelFogForLevel(entry, lvl, "my_canyon.jkl");
    bool hasError = false;
    for ( const auto& d : cleanDiags )
    {
        if ( d.severity == LevelFogSeverity::Error ) hasError = true;
    }
    check(!hasError, "scaffolded fog entry validates with zero errors against level");

    // Trigger level-aware errors/warnings: out-of-range sector, overlapping range, out-of-bounds heightZone, missing underwater.
    LevelFogEntry bad = entry;
    bad.underwater.reset();
    bad.sectorOverrides.push_back({ 0, 1, {} });
    bad.sectorOverrides.push_back({ 1, 5, {} }); // sector 5 >= 2 sectors + overlaps 0-1
    bad.heightZones.push_back({ 50.0f, 60.0f, {} }); // completely above level maxZ=6

    const auto badDiags = validateLevelFogForLevel(bad, lvl, "my_canyon.jkl");
    bool sawOobSector = false;
    bool sawOverlap = false;
    bool sawHeightOob = false;
    bool sawMissingUnderwater = false;
    for ( const auto& d : badDiags )
    {
        if ( d.code == "fogSectorOutOfRange" && d.severity == LevelFogSeverity::Error ) sawOobSector = true;
        if ( d.code == "fogSectorRangeOverlap" ) sawOverlap = true;
        if ( d.code == "fogHeightZoneOutsideLevel" ) sawHeightOob = true;
        if ( d.code == "fogMissingUnderwaterOverride" ) sawMissingUnderwater = true;
    }
    check(sawOobSector, "flags sector override index >= level.sectors.size()");
    check(sawOverlap, "flags overlapping sector ranges");
    check(sawHeightOob, "flags heightZone outside level Z bounds");
    check(sawMissingUnderwater, "advises adding underwater override when SECF_Underwater sectors exist");

    // Editor project extensions (.sed/.jed/.ned) normalize cleanly to canonical .jkl level keys
    check(normalizeFogLevelKey("jkl/My_Arena.SED") == "my_arena.jkl", "normalizes .sed to .jkl key");
    check(normalizeFogLevelKey("C:\\levels\\Map02.JED") == "map02.jkl", "normalizes .jed to .jkl key");
    check(normalizeFogLevelKey("sub/old.ned") == "old.jkl", "normalizes .ned to .jkl key");
    check(normalizeFogLevelKey("01narshadda.jkl") == "01narshadda.jkl", "preserves .jkl key");
    check(normalizeFogLevelKey("bare_map") == "bare_map.jkl", "appends .jkl to bare stem");
    const auto sedScaffold = scaffoldLevelFogForLevel(lvl, "projects/my_arena.sed");
    check(sedScaffold.levels.contains("my_arena.jkl") && !sedScaffold.levels.contains("my_arena.sed.jkl"),
          "scaffoldLevelFogForLevel strips .sed before appending .jkl");
}

void testSoftwareSnapshotDepthFogComposite()
{
    using namespace sed::assets;

    // A long corridor along +Y from Y=0 to Y=20, white walls, camera at (5, 0.5, 2) looking at (5, 20, 2).
    sed::Level lvl{};
    lvl.kind = sed::ProjectType::JKDF2;
    lvl.sectors.push_back(makeBoxSector(0, 0, 10, 0, 20, 0, 4, 0, false, "white.mat", ""));

    sed::render::SoftwareSnapshotOptions baseOpts{};
    baseOpts.width = 64;
    baseOpts.height = 64;
    baseOpts.fullbright = true;
    baseOpts.camera.position = { 5.0, 0.5, 2.0 };
    baseOpts.camera.target = { 5.0, 20.0, 2.0 };
    baseOpts.camera.fieldOfViewDegrees = 70.0;

    const auto clearSnap = sed::render::renderSoftwareSnapshot(lvl, nullptr, baseOpts);
    const auto clearImg = decodePng(std::as_bytes(std::span(clearSnap.png)));

    // Attach strong red depth fog starting at 2u, full opacity at 10u.
    LevelFogEntry fog{};
    fog.base.enabled = true;
    fog.base.mode = LevelFogMode::Linear;
    fog.base.radial = true;
    fog.base.color = { 1.0f, 0.0f, 0.0f };
    fog.base.start = 2.0f;
    fog.base.end = 10.0f;
    fog.base.maxOpacity = 1.0f;

    sed::render::SoftwareSnapshotOptions fogOpts = baseOpts;
    fogOpts.levelFog = fog;
    fogOpts.levelFogSector = 0;
    const auto fogSnap = sed::render::renderSoftwareSnapshot(lvl, nullptr, fogOpts);
    const auto fogImg = decodePng(std::as_bytes(std::span(fogSnap.png)));

    // Center pixel hits the far wall at Y=20 (distance ~19.5 > 10 -> 100% red fog!).
    const std::size_t centerIdx = (32u * 64u + 32u) * 4u;
    check(clearImg.rgba[centerIdx + 0] > 150 && clearImg.rgba[centerIdx + 1] > 150 && clearImg.rgba[centerIdx + 2] > 150,
          "clear snapshot renders neutral grey/white far wall");
    check(fogImg.rgba[centerIdx + 0] > 230 && fogImg.rgba[centerIdx + 1] < 20 && fogImg.rgba[centerIdx + 2] < 20,
          "depth fog composites far wall cleanly toward red fog color");

    // Exempt material should stay un-fogged!
    fogOpts.levelFog->excludeMaterials = { "white.mat" };
    const auto exemptSnap = sed::render::renderSoftwareSnapshot(lvl, nullptr, fogOpts);
    const auto exemptImg = decodePng(std::as_bytes(std::span(exemptSnap.png)));
    check(exemptImg.rgba[centerIdx + 0] == clearImg.rgba[centerIdx + 0]
              && exemptImg.rgba[centerIdx + 1] == clearImg.rgba[centerIdx + 1]
              && exemptImg.rgba[centerIdx + 2] == clearImg.rgba[centerIdx + 2],
          "excludeMaterials keeps surface completely un-fogged in software snapshot");
}

} // namespace

int main()
{
    testParseSerializeAndPrecedence();
    testLevelAwareValidationAndScaffold();
    testSoftwareSnapshotDepthFogComposite();
    if ( g_failures > 0 )
    {
        std::cerr << g_failures << " check(s) failed\n";
        return 1;
    }
    return 0;
}
