#include "sed/assets/png.hpp"
#include "sed/level/level_fog.hpp"
#include "sed/level/level_fog_scaffold.hpp"
#include "sed/render/software_snapshot.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <map>
#include <span>
#include <string>
#include <string_view>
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

// What RED finds in a level's entry of a file and in its fit to the level, as fog-author reports it.
std::vector<sed::level::LevelFogDiagnostic> findingsOf(const std::string& text, const std::string& key,
    const sed::Level& level)
{
    const sed::level::LevelFogDocument document = sed::level::readLevelFogDocument(text);
    std::vector<sed::level::LevelFogDiagnostic> out = document.diagnostics;
    if ( const auto found = document.levels.find(key); found != document.levels.end() )
    {
        const auto audit = sed::level::auditLevelFog(level, found->second);
        out.insert(out.end(), audit.diagnostics.begin(), audit.diagnostics.end());
    }
    return out;
}

bool reports(const std::vector<sed::level::LevelFogDiagnostic>& findings, const std::string_view code,
    const sed::level::LevelFogSeverity severity)
{
    return std::any_of(findings.begin(), findings.end(), [&](const sed::level::LevelFogDiagnostic& finding)
        { return finding.code == code && finding.severity == severity; });
}

void testReadWriteAndPrecedence()
{
    using namespace sed::level;

    // 1. Reject invalid JSON, bad schemaVersion, oversized (> 4 MiB) input.
    check(!readLevelFogDocument("{ bad json").loads, "malformed fog JSON rejected");
    check(!readLevelFogDocument(R"({"schemaVersion":2,"levels":{"a.jkl":{}}})").loads, "schemaVersion 2 rejected");
    check(!readLevelFogDocument(R"({"schemaVersion":"1","levels":{"a.jkl":{}}})").loads, "string schemaVersion rejected");
    check(!readLevelFogDocument(R"({"schemaVersion":4294967297,"levels":{"a.jkl":{}}})").loads,
          "wrapped u32 schemaVersion rejected");
    {
        const std::string fine = R"({"schemaVersion":1,"levels":{"a.jkl":{}}})";
        check(readLevelFogDocument(fine + std::string(kLevelFogMaxFileBytes - fine.size(), ' ')).loads,
              "4 MiB fog.json read");
        check(!readLevelFogDocument(fine + std::string(kLevelFogMaxFileBytes - fine.size() + 1u, ' ')).loads,
              ">4 MiB fog.json rejected");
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

    const LevelFogDocument document = readLevelFogDocument(json);
    check(document.loads, "valid multi-level fog.json parses cleanly");
    check(document.levels.size() == 2u, "parsed 2 normalized level entries");
    check(document.levels.contains("alpine.jkl") && document.levels.contains("cistern.jkl"),
          "level keys normalized to lowercase basenames");

    if ( !document.loads || !document.levels.contains("alpine.jkl") || !document.levels.contains("cistern.jkl") )
    {
        return;
    }

    const LevelFogEntry& alpine = document.levels.at("alpine.jkl");
    const auto alpineEval = evaluateLevelFog(alpine, 0, false, 0.0f);
    check(alpineEval.enabled && alpineEval.mode == LevelFogMode::Linear && alpineEval.radial,
          "alpine base mode/radial");
    check(near(alpineEval.color.r, 220.0 / 255.0) && near(alpineEval.color.b, 230.0 / 255.0),
          "alpine 0..255 color normalized to 0..1");
    check(near(alpineEval.start, -2.0) && near(alpineEval.end, 18.0), "alpine signed start and end preserved");
    check(near(alpineEval.skyFogFactor, 0.35) && near(alpineEval.emissiveAttenuation, 0.65),
          "alpine skyFogFactor and emissiveAttenuation");

    // Material classification: exclusion wins over sky!
    check(levelFogSurface(alpine, "mat\\ALPSKY.MAT", true) == LevelFogSurface::Exempt,
          "excludeMaterials wins over skyMaterials and sky flag");
    check(levelFogSurface(alpine, "skybox.mat", false) == LevelFogSurface::Sky,
          "skyMaterials classifies model sky as Sky");
    check(levelFogSurface(alpine, "rock01.mat", true) == LevelFogSurface::Sky,
          "surface sky flag classifies surface as Sky");
    check(levelFogSurface(alpine, "rock01.mat", false) == LevelFogSurface::Normal,
          "ordinary surface classified as Normal");

    // Precedence order: base < heightZones (array order) < sector range < exact sector < underwater
    const LevelFogEntry& cistern = document.levels.at("cistern.jkl");
    const auto baseOnly = evaluateLevelFog(cistern, 0, false, 5.0f);
    check(baseOnly.enabled && baseOnly.mode == LevelFogMode::Exp2 && !baseOnly.radial
              && near(baseOnly.color.r, 0.2) && near(baseOnly.density, 0.12),
          "cistern base exp2 profile");

    const auto hzEval = evaluateLevelFog(cistern, 0, false, -3.0f);
    check(near(hzEval.color.r, 200.0 / 255.0) && near(hzEval.start, 0.5) && near(hzEval.end, 4.0),
          "heightZones apply in declaration order (zone 1 color/start, zone 2 overrides end)");

    const auto rangeEval = evaluateLevelFog(cistern, 5, false, -3.0f);
    check(near(rangeEval.color.r, 0.5) && near(rangeEval.end, 10.0),
          "sector range override beats heightZones");

    const auto exactEval = evaluateLevelFog(cistern, 6, false, -3.0f);
    check(!exactEval.enabled, "exact sector override beats sector range (sector 6 disabled)");

    const auto underwaterEval = evaluateLevelFog(cistern, 6, true, -3.0f);
    check(underwaterEval.enabled && near(underwaterEval.color.g, 75.0 / 255.0)
              && near(underwaterEval.end, 4.0) && near(underwaterEval.skyFogFactor, 0.96),
          "underwater override beats exact sector disabled");

    // Fog factor math matching default_f.glsl
    // Linear: start=-2, end=18 -> dist=0 => 2/20 = 0.10, dist=8 => 10/20 = 0.50, clamped to maxOpacity=0.90
    check(near(levelFogFactor(alpineEval, 0.0f, LevelFogSurface::Normal), 0.10),
          "linear fog factor at eye with negative start");
    check(near(levelFogFactor(alpineEval, 8.0f, LevelFogSurface::Normal), 0.50),
          "linear fog factor mid-range");
    check(near(levelFogFactor(alpineEval, 100.0f, LevelFogSurface::Normal), 0.90),
          "linear fog factor capped by maxOpacity");
    check(near(levelFogFactor(alpineEval, 100.0f, LevelFogSurface::Sky), 0.35),
          "sky fog factor uses skyFogFactor");
    check(near(levelFogFactor(alpineEval, 100.0f, LevelFogSurface::Exempt), 0.0),
          "exempt surface gets zero fog");

    // Exp2: start=1.0, density=0.12, dist=6.0 -> d = 5 * 0.12 = 0.6 -> 1 - exp(-0.36)
    const double expectedExp2 = 1.0 - std::exp(-(0.6 * 0.6));
    check(near(levelFogFactor(baseOnly, 6.0f, LevelFogSurface::Normal), expectedExp2),
          "exp2 fog factor matches 1 - exp(-((dist - start) * density)^2)");

    // With the fog off nothing is fogged, whatever the surface.
    check(near(levelFogFactor(exactEval, 100.0f, LevelFogSurface::Normal), 0.0)
              && near(levelFogFactor(exactEval, 100.0f, LevelFogSurface::Sky), 0.0),
          "disabled fog has a factor of zero for world and sky");

    // Writing keeps every entry, and the same entries give the same text.
    const LevelFogWrite written = writeLevelFogDocument(document.levels);
    check(written.ok && readLevelFogDocument(written.text).levels == document.levels,
          "written fog.json reads back as the same entries");
    check(writeLevelFogDocument(readLevelFogDocument(written.text).levels).text == written.text,
          "writing what was read back gives the same bytes");
    if ( const auto reread = readLevelFogDocument(written.text); reread.levels.contains("cistern.jkl") )
    {
        const auto rtEval = evaluateLevelFog(reread.levels.at("cistern.jkl"), 6, true, -3.0f);
        check(rtEval.enabled && near(rtEval.color.g, 75.0 / 255.0) && near(rtEval.end, 4.0),
              "round-tripped cistern underwater evaluation matches");
    }
    std::map<std::string, LevelFogEntry> beyond = document.levels;
    beyond.at("alpine.jkl").base.end = 20000.0f;
    const LevelFogWrite refused = writeLevelFogDocument(beyond);
    check(!refused.ok && refused.errorCode == "fogWriteMismatch" && refused.text.empty(),
          "an entry the engine would clamp is refused, not written");
    check(!writeLevelFogDocument(std::map<std::string, LevelFogEntry>{}).ok,
          "a file without a level is refused, because the engine ignores it");
}

void testLevelAwareValidationAndScaffold()
{
    using namespace sed::level;

    sed::Level lvl{};
    lvl.kind = sed::ProjectType::MOTS;
    lvl.sectors.push_back(makeBoxSector(0, 0, 10, 0, 10, 0, 6, 0, true, "stone01.mat", "mat\\Canyon_Sky.MAT"));
    lvl.sectors.push_back(makeBoxSector(1, 10, 20, 0, 10, -4, 0, sed::SECF_Underwater, false, "wetwall.mat", ""));

    // Auto-scaffold detects skyMaterials + underwater sector!
    const LevelFogEntry entry = scaffoldLevelFog(lvl);
    check(evaluateLevelFog(entry, 0, false, 0.0f).enabled && entry.underwater.has_value(),
          "scaffold auto-suggests underwater override when SECF_Underwater exists");
    check(entry.skyMaterials.size() == 1u && entry.skyMaterials[0] == "canyon_sky.mat",
          "scaffold auto-detects skyMaterials from SF_SkyCeiling/SF_SkyHorizon faces");

    // Trigger level-aware errors/warnings: out-of-range sector, overlapping range, out-of-bounds heightZone, missing underwater.
    const auto bad = findingsOf(R"({"schemaVersion":1,"levels":{"my_canyon.jkl":{
        "sectors": { "0-1": { "end": 5 }, "1-5": { "end": 6 }, "7": { "end": 7 } },
        "heightZones": [ { "minZ": 50, "maxZ": 60, "end": 8 } ] }}})", "my_canyon.jkl", lvl);
    check(reports(bad, "fogSectorMissing", LevelFogSeverity::Error), "flags a sector key past the level's last sector");
    check(reports(bad, "fogSectorMissing", LevelFogSeverity::Warning), "flags a sector range that runs past the last sector");
    check(reports(bad, "fogSectorRangesOverlap", LevelFogSeverity::Warning), "flags overlapping sector ranges");
    check(reports(bad, "fogHeightZoneOutsideLevel", LevelFogSeverity::Warning), "flags heightZone outside level Z bounds");
    check(reports(bad, "fogUnderwaterUnset", LevelFogSeverity::Note),
          "advises adding underwater override when SECF_Underwater sectors exist");

    // RED's own starting points pass RED's own check, in a level with sky and water and in one without.
    sed::Level plain{};
    plain.kind = sed::ProjectType::JKDF2;
    plain.sectors.push_back(makeBoxSector(0, 0, 10, 0, 10, 0, 6));
    for ( const char* name : { "mist", "canyon", "horror", "underwater", "clear" } )
    {
        const auto preset = levelFogPresetFromName(name);
        check(preset.has_value(), std::string("preset is known: ") + name);
        if ( !preset )
        {
            continue;
        }
        for ( const sed::Level* level : { &lvl, &plain } )
        {
            const LevelFogWrite text = writeLevelFogDocument({ { "my_canyon.jkl", scaffoldLevelFog(*level, { *preset, {} }) } });
            check(text.ok, std::string("scaffold can be written: ") + name);
            for ( const LevelFogDiagnostic& finding : findingsOf(text.text, "my_canyon.jkl", *level) )
            {
                // A level whose fog is off everywhere is what "clear" means.
                const bool meant = *preset == LevelFogPreset::Clear && finding.code == "fogNeverOn";
                check(finding.severity == LevelFogSeverity::Note ? finding.code != "fogFieldUnusedByMode" : meant,
                      std::string("scaffold ") + name + " draws no complaint: " + finding.code);
            }
        }
    }
    check(!levelFogPresetFromName("Mist") && !levelFogPresetFromName("") && !levelFogPresetFromName("fog"),
          "unknown preset names give no preset");

    // Only fields the mode reads are written, and what the caller sets stays.
    const LevelFogEntry haze = scaffoldLevelFog(plain, { LevelFogPreset::Mist, {} });
    check(haze.base.end && !haze.base.density, "a linear scaffold has an end and no density");
    const LevelFogEntry dark = scaffoldLevelFog(plain, { LevelFogPreset::Horror, {} });
    check(dark.base.density && !dark.base.end && evaluateLevelFog(dark, -1, false, 0.0f).mode == LevelFogMode::Exp2,
          "an exp2 scaffold has a density and no end");
    check(!haze.base.skyFogFactor && !haze.underwater && haze.skyMaterials.empty(),
          "a level without sky or water gets no fields for them");
    LevelFogPatch wanted{};
    wanted.mode = LevelFogMode::Exp2;
    wanted.color = LevelFogColor{ 0.5f, 0.25f, 0.125f };
    wanted.end = 30.0f;
    const LevelFogEntry changed = scaffoldLevelFog(plain, { LevelFogPreset::Mist, wanted });
    check(changed.base.mode == LevelFogMode::Exp2 && changed.base.color == wanted.color && changed.base.end == 30.0f
              && changed.base.density.has_value(),
          "base fields replace the preset's, and the new mode gets the field it needs");
    LevelFogPatch off{};
    off.mode = LevelFogMode::Off;
    check(scaffoldLevelFog(plain, { LevelFogPreset::Mist, off }).base.enabled == false, "mode off switches the fog off");

    // The far end follows the level's size within limits.
    sed::Level wide{};
    wide.sectors.push_back(makeBoxSector(0, 0, 300, 0, 400, 0, 6));
    sed::Level tiny{};
    tiny.sectors.push_back(makeBoxSector(0, 0, 3, 0, 4, 0, 6));
    sed::Level middling{};
    middling.sectors.push_back(makeBoxSector(0, 0, 30, 0, 40, 0, 6));
    check(scaffoldLevelFog(wide).base.end == 80.0f && scaffoldLevelFog(tiny).base.end == 8.0f
              && near(*scaffoldLevelFog(middling).base.end, 42.5),
          "scaffolded end is 85 % of the level's diagonal, from 8 to 80");

    // The engine fogs every surface with a listed material as sky, alike at any distance. A texture that covers more
    // ordinary surfaces than sky stays off the list. The sky surface itself is known by its flag.
    sed::Level grass{};
    grass.sectors.push_back(makeBoxSector(0, 0, 10, 0, 10, 0, 6, 0, true, "grass.mat", "grass.mat"));
    const LevelFogEntry grassy = scaffoldLevelFog(grass);
    check(grassy.skyMaterials.empty() && grassy.base.skyFogFactor.has_value(),
          "a texture that is mostly not sky is not listed, and the sky still gets its share of fog");
    sed::Level clouds{};
    clouds.sectors.push_back(makeBoxSector(0, 0, 10, 0, 10, 0, 6, 0, true, "wall01.mat", "clouds.mat"));
    clouds.sectors.push_back(makeBoxSector(1, 10, 20, 0, 10, 0, 6, 0, true, "wall01.mat", "clouds.mat"));
    clouds.sectors[0].surfaces[2].material = "clouds.mat";
    check(scaffoldLevelFog(clouds).skyMaterials == std::vector<std::string>{ "clouds.mat" },
          "a sky texture stays listed when one ordinary surface has it as well");
    sed::Level undrawn{};
    undrawn.sectors.push_back(makeBoxSector(0, 0, 10, 0, 10, 0, 6, 0, true, "clouds.mat", "clouds.mat"));
    for ( sed::Surface& surface : undrawn.sectors[0].surfaces )
    {
        surface.geo = (surface.surfaceFlags & sed::SF_SkyCeiling) != 0 ? surface.geo : 0;
    }
    check(scaffoldLevelFog(undrawn).skyMaterials == std::vector<std::string>{ "clouds.mat" },
          "surfaces that are never drawn do not count");

    // The engine compares whole file names, so a sky surface without a MAT name is not listed.
    sed::Level odd{};
    odd.sectors.push_back(makeBoxSector(0, 0, 10, 0, 10, 0, 6, 0, true, "wall01.mat", "sky"));
    check(scaffoldLevelFog(odd).skyMaterials.empty(), "a sky material without .mat is left out");
}

void testSoftwareSnapshotDepthFogComposite()
{
    using namespace sed::level;
    using sed::assets::decodePng;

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
    fog.base.color = LevelFogColor{ 1.0f, 0.0f, 0.0f };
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
    testReadWriteAndPrecedence();
    testLevelAwareValidationAndScaffold();
    testSoftwareSnapshotDepthFogComposite();
    if ( g_failures > 0 )
    {
        std::cerr << g_failures << " check(s) failed\n";
        return 1;
    }
    return 0;
}
