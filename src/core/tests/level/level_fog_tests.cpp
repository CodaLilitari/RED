#include "test_common.hpp"

#include "sed/level.hpp"
#include "sed/level/build.hpp"
#include "sed/level/geometry.hpp"
#include "sed/level/level_fog.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

namespace sed::tests
{
namespace
{

using level::LevelFogDocument;
using level::LevelFogEntry;
using level::LevelFogMode;
using level::LevelFogSeverity;
using level::LevelFogState;

bool has(const std::vector<level::LevelFogDiagnostic>& diagnostics, const std::string_view code,
    const std::string_view path = {})
{
    return std::any_of(diagnostics.begin(), diagnostics.end(), [&](const level::LevelFogDiagnostic& diagnostic)
    {
        return diagnostic.code == code && (path.empty() || diagnostic.path == path);
    });
}

const level::LevelFogDiagnostic* find(const std::vector<level::LevelFogDiagnostic>& diagnostics,
    const std::string_view code)
{
    const auto it = std::find_if(diagnostics.begin(), diagnostics.end(),
        [&](const level::LevelFogDiagnostic& diagnostic) { return diagnostic.code == code; });
    return it == diagnostics.end() ? nullptr : &*it;
}

void dump(const LevelFogDocument& document)
{
    for ( const auto& diagnostic : document.diagnostics )
    {
        std::cerr << "  " << level::levelFogSeverityName(diagnostic.severity) << ' ' << diagnostic.code << " @"
                  << diagnostic.path << " line " << diagnostic.line << ": " << diagnostic.message << '\n';
    }
}

bool near(const float a, const float b, const float eps = 1e-5f)
{
    return std::fabs(a - b) <= eps;
}

// One level entry wrapped in a file, for tests of a single rule.
std::string fileFor(const std::string& entry, const std::string& name = "ridge.jkl")
{
    return "{\n\"schemaVersion\": 1,\n\"levels\": {\n\"" + name + "\": " + entry + "\n}\n}\n";
}

// A canyon with haze, a clear cellar, a run of misty caves with one clear cave among them, and a pool.
constexpr std::string_view kCanyon = R"JSON({
  "schemaVersion": 1,
  "levels": {
    "Episode\\CANYON.JKL": {
      "mode": "linear",
      "color": [176, 190, 214],
      "start": -1.5,
      "end": 40,
      "radial": false,
      "maxOpacity": 0.85,
      "skyFogFactor": 0.4,
      "transitionSec": 0.5,
      "skyMaterials": ["MAT\\CanyonSky.MAT"],
      "excludeMaterials": ["hud_glass.mat"],
      "heightZones": [
        { "maxZ": -4, "color": [0.25, 0.5, 0.125], "end": 12 }
      ],
      "sectors": {
        "20-29": { "start": 0.5, "end": 9, "color": [40, 44, 60] },
        "24": { "enabled": false }
      },
      "underwater": { "color": [10, 60, 70], "start": -0.5, "end": 3, "maxOpacity": 1 }
    },
    "vacuum.jkl": { "enabled": false, "color": [255, 255, 255] }
  }
}
)JSON";

void testReadsAFileAsTheEngineDoes()
{
    const LevelFogDocument document = level::readLevelFogDocument(kCanyon);
    check(document.loads && document.levels.size() == 2 && document.levels.contains("canyon.jkl")
            && document.levels.contains("vacuum.jkl"),
        "levels are kept under their lower-case file names without folders");
    check(document.count(LevelFogSeverity::Error) == 0, "a careful file has no errors");
    if ( document.count(LevelFogSeverity::Error) != 0 )
    {
        dump(document);
    }
    check(has(document.diagnostics, "fogLevelKeyFolder", "levels/Episode\\CANYON.JKL")
            && has(document.diagnostics, "fogMaterialFolder", "levels/Episode\\CANYON.JKL/skyMaterials"),
        "a folder in a level or material name is reported, because the engine drops it");

    const LevelFogEntry& canyon = document.levels.at("canyon.jkl");
    check(canyon.base.mode == LevelFogMode::Linear && canyon.base.radial == false && !canyon.base.enabled
            && canyon.base.start == -1.5f && canyon.base.end == 40.0f && canyon.base.maxOpacity == 0.85f
            && canyon.base.skyFogFactor == 0.4f && canyon.base.transitionSec == 0.5f && !canyon.base.density,
        "the entry keeps the fields that are written and leaves the others unset");
    check(canyon.base.color && near(canyon.base.color->r, 176.0f / 255.0f) && near(canyon.base.color->g, 190.0f / 255.0f)
            && near(canyon.base.color->b, 214.0f / 255.0f),
        "a colour with a component above 1 is on the 0 to 255 scale");
    check(canyon.heightZones.size() == 1 && canyon.heightZones[0].maxZ == -4.0f && !canyon.heightZones[0].minZ
            && canyon.heightZones[0].patch.color == level::LevelFogColor{ 0.25f, 0.5f, 0.125f },
        "a colour with no component above 1 is on the 0 to 1 scale");
    check(canyon.sectors.size() == 2 && canyon.sectors[0].key == "20-29" && canyon.sectors[0].first == 20
            && canyon.sectors[0].last == 29 && canyon.sectors[1].key == "24" && canyon.sectors[1].first == 24
            && canyon.sectors[1].last == 24 && canyon.sectors[1].patch.enabled == false,
        "sector entries are kept with their keys and ranges");
    check(canyon.skyMaterials == std::vector<std::string>{ "canyonsky.mat" }
            && canyon.excludeMaterials == std::vector<std::string>{ "hud_glass.mat" },
        "material names are lower-case file names");
    check(canyon.underwater && canyon.underwater->end == 3.0f && canyon.underwater->maxOpacity == 1.0f,
        "the underwater fields are kept");
    check(level::levelFogLevelKey("jkl\\CaNyOn.JKL") == "canyon.jkl" && level::levelFogLevelKey("a/b/") .empty(),
        "a level is looked up by its lower-case file name");
}

void testAppliesOverridesInTheEnginesOrder()
{
    const LevelFogDocument document = level::readLevelFogDocument(kCanyon);
    const LevelFogEntry& canyon = document.levels.at("canyon.jkl");

    const LevelFogState open = level::evaluateLevelFog(canyon, 3, false, 0.0f);
    check(open.enabled && open.mode == LevelFogMode::Linear && !open.radial && open.start == -1.5f && open.end == 40.0f
            && open.maxOpacity == 0.85f && open.skyFogFactor == 0.4f && open.transitionSec == 0.5f
            && open.density == 0.05f && open.emissiveAttenuation == 0.75f,
        "unset fields take the engine's defaults");
    const LevelFogState bare = level::evaluateLevelFog(LevelFogEntry{}, 0, false, 0.0f);
    check(bare.enabled && bare.mode == LevelFogMode::Linear && bare.radial && bare.color == level::LevelFogColor{}
            && bare.start == 2.0f && bare.end == 24.0f && bare.density == 0.05f && bare.maxOpacity == 1.0f
            && bare.skyFogFactor == 0.0f && bare.emissiveAttenuation == 0.75f && bare.transitionSec == 0.4f,
        "an empty entry is black linear fog from 2 to 24, on");

    const LevelFogState deep = level::evaluateLevelFog(canyon, 3, false, -4.0f);
    check(deep.end == 12.0f && deep.color == level::LevelFogColor{ 0.25f, 0.5f, 0.125f } && deep.start == -1.5f,
        "a height zone applies at its bound and keeps the fields it does not set");
    check(level::evaluateLevelFog(canyon, 3, false, -3.999f).end == 40.0f, "just above the bound it does not apply");

    const LevelFogState cave = level::evaluateLevelFog(canyon, 22, false, -10.0f);
    check(cave.start == 0.5f && cave.end == 9.0f && near(cave.color.r, 40.0f / 255.0f),
        "a sector range applies over a height zone");
    check(!level::evaluateLevelFog(canyon, 24, false, 0.0f).enabled
            && level::evaluateLevelFog(canyon, 24, false, 0.0f).mode == LevelFogMode::Off,
        "one sector's own entry applies over the range it lies in");
    check(level::evaluateLevelFog(canyon, 29, false, 0.0f).end == 9.0f
            && level::evaluateLevelFog(canyon, 30, false, 0.0f).end == 40.0f
            && level::evaluateLevelFog(canyon, 19, false, 0.0f).end == 40.0f,
        "a range includes both of its ends and nothing beyond them");

    const LevelFogState pool = level::evaluateLevelFog(canyon, 22, true, -10.0f);
    check(pool.end == 3.0f && pool.start == -0.5f && pool.maxOpacity == 1.0f && near(pool.color.g, 60.0f / 255.0f),
        "underwater applies last");
    const LevelFogState clearPool = level::evaluateLevelFog(canyon, 24, true, 0.0f);
    check(!clearPool.enabled, "underwater fields do not turn fog back on in a sector that turned it off");
    check(level::evaluateLevelFog(canyon, -1, false, 0.0f).end == 40.0f, "without a sector only the level's own fields apply");

    const LevelFogState vacuum = level::evaluateLevelFog(document.levels.at("vacuum.jkl"), 0, false, 0.0f);
    check(!vacuum.enabled && vacuum.mode == LevelFogMode::Off && vacuum.color == level::LevelFogColor{ 1.0f, 1.0f, 1.0f },
        "an entry can turn fog off for its level");
}

void testKeyOrderDecidesOverlaps()
{
    // As text "10-20" comes before "4-15", so sector 12 ends with the fields of "4-15".
    const LevelFogDocument document = level::readLevelFogDocument(fileFor(
        R"({"color":[9,9,9],"sectors":{"4-15":{"end":7},"10-20":{"end":30},"04":{"start":3},"4":{"start":1},"6":{"end":5}}})"));
    const LevelFogEntry& entry = document.levels.at("ridge.jkl");
    check(entry.sectors.size() == 5 && entry.sectors[0].key == "04" && entry.sectors[1].key == "10-20"
            && entry.sectors[2].key == "4" && entry.sectors[3].key == "4-15" && entry.sectors[4].key == "6",
        "sector entries are in the order of their keys as text");
    check(level::evaluateLevelFog(entry, 12, false, 0.0f).end == 7.0f
            && level::evaluateLevelFog(entry, 18, false, 0.0f).end == 30.0f,
        "where two ranges overlap, the later key as text wins");
    check(level::evaluateLevelFog(entry, 4, false, 0.0f).start == 1.0f && level::evaluateLevelFog(entry, 4, false, 0.0f).end == 7.0f,
        "of two keys for one sector the later one as text is kept, over the range");
    check(level::evaluateLevelFog(entry, 6, false, 0.0f).end == 5.0f, "a single sector inside a range is an exception to it");
    const auto* overlap = find(document.diagnostics, "fogSectorRangesOverlap");
    check(overlap && overlap->severity == LevelFogSeverity::Warning
            && overlap->message.find("10 to 15") != std::string::npos,
        "overlapping ranges that set the same field differently are a warning that names the shared sectors");
    check(has(document.diagnostics, "fogSectorRepeated") && has(document.diagnostics, "fogSectorKeySpelling", "levels/ridge.jkl/sectors/04"),
        "two keys for one sector are an error, and an unusual spelling is pointed out");
    check(!has(document.diagnostics, "fogSectorRangesOverlap", "levels/ridge.jkl/sectors/6"),
        "a single sector inside a range is not reported");

    const LevelFogDocument agree = level::readLevelFogDocument(fileFor(
        R"({"sectors":{"1-5":{"end":7},"3-9":{"start":1}}})"));
    const auto* harmless = find(agree.diagnostics, "fogSectorRangesOverlap");
    check(harmless && harmless->severity == LevelFogSeverity::Note,
        "overlapping ranges that set different fields are only a note");
}

void testSectorKeys()
{
    using level::parseLevelFogSectorKey;
    check(parseLevelFogSectorKey("6") == std::pair{ 6, 6 } && parseLevelFogSectorKey("4-9") == std::pair{ 4, 9 }
            && parseLevelFogSectorKey("0") == std::pair{ 0, 0 } && parseLevelFogSectorKey("7-7") == std::pair{ 7, 7 },
        "one sector or a run of sectors");
    check(parseLevelFogSectorKey(" 4") == std::pair{ 4, 4 } && parseLevelFogSectorKey("+4") == std::pair{ 4, 4 }
            && parseLevelFogSectorKey("007") == std::pair{ 7, 7 } && parseLevelFogSectorKey("4- 9") == std::pair{ 4, 9 }
            && parseLevelFogSectorKey("2147483647") == std::pair{ 2147483647, 2147483647 },
        "the engine's number reader allows blanks and a sign in front");
    for ( const char* dropped : { "", "-5", "9-4", "4 ", "4-", "-", "4-9-12", "four", "4.0", "4,5", "0x10", "4 - 9",
              "2147483648", "99999999999999999999", "4--9", "a-b", "*" } )
    {
        check(!parseLevelFogSectorKey(dropped), (std::string("the engine drops the sector key \"") + dropped + "\"").c_str());
    }
}

void testWhatTheEngineDropsIsReported()
{
    const LevelFogDocument document = level::readLevelFogDocument(fileFor(R"({
      "enabled": "yes",
      "mode": "fogexp",
      "radial": 1,
      "color": [200, 200],
      "start": "2",
      "end": null,
      "Density": 0.1,
      "maxopacity": 0.5,
      "colour": [1, 2, 3],
      "skyFog": 0.3,
      "_comment": "people read this",
      "underwater": [],
      "heightZones": [
        { "color": [1, 1, 1] },
        7,
        { "minZ": 5, "maxZ": 1, "end": 3 },
        { "minZ": "low", "maxZ": 2, "sectors": {} },
        { "maxZ": 0 }
      ],
      "sectors": {
        "9-4": { "end": 3 },
        "12": 5,
        "3": { "underwater": { "end": 2 }, "end": 30 },
        "x": {}
      },
      "skyMaterials": ["sky01", 4, "", "ok_sky.mat"],
      "excludeMaterials": "glass.mat"
    })"));
    check(document.loads, "the engine still takes the entry");
    const auto ignored = [&](const std::string_view field)
    {
        return has(document.diagnostics, "fogFieldIgnored", "levels/ridge.jkl/" + std::string(field));
    };
    check(ignored("enabled") && ignored("mode") && ignored("radial") && ignored("color") && ignored("start")
            && ignored("end") && ignored("underwater") && ignored("excludeMaterials") && ignored("heightZones/1")
            && ignored("heightZones/3/minZ") && ignored("sectors/12") && ignored("skyMaterials"),
        "every field of the wrong type is reported as ignored");
    check(has(document.diagnostics, "fogFieldMisspelled", "levels/ridge.jkl/Density")
            && has(document.diagnostics, "fogFieldMisspelled", "levels/ridge.jkl/maxopacity")
            && has(document.diagnostics, "fogFieldMisspelled", "levels/ridge.jkl/colour")
            && has(document.diagnostics, "fogUnknownField", "levels/ridge.jkl/skyFog")
            && !has(document.diagnostics, "fogUnknownField", "levels/ridge.jkl/_comment"),
        "a field name the engine does not read is reported, with the name it does read when one is close");
    check(has(document.diagnostics, "fogHeightZoneDropped", "levels/ridge.jkl/heightZones/0")
            && has(document.diagnostics, "fogHeightZoneEmpty", "levels/ridge.jkl/heightZones/2")
            && has(document.diagnostics, "fogFieldMisplaced", "levels/ridge.jkl/heightZones/3/sectors")
            && has(document.diagnostics, "fogOverrideEmpty", "levels/ridge.jkl/heightZones/4"),
        "height zones without a bound, with crossed bounds, with misplaced members or without effect are reported");
    check(has(document.diagnostics, "fogSectorKeyDropped", "levels/ridge.jkl/sectors/9-4")
            && has(document.diagnostics, "fogSectorKeyDropped", "levels/ridge.jkl/sectors/x")
            && has(document.diagnostics, "fogFieldMisplaced", "levels/ridge.jkl/sectors/3/underwater"),
        "sector keys the engine cannot read and members that only work on the level's entry are reported");
    check(has(document.diagnostics, "fogMaterialNotAFile") && document.levels.at("ridge.jkl").skyMaterials
            == std::vector<std::string>({ "ok_sky.mat", "sky01" }),
        "a material without its extension is kept as the engine keeps it, and reported because it matches nothing");

    const LevelFogEntry& entry = document.levels.at("ridge.jkl");
    check(entry.base.empty() && !entry.underwater && entry.heightZones.size() == 3 && entry.sectors.size() == 1
            && entry.sectors[0].key == "3" && entry.sectors[0].patch.end == 30.0f,
        "what is left is what the engine keeps");
    const auto* line = find(document.diagnostics, "fogFieldMisspelled");
    check(line && line->line == 11, "a finding carries the line of the file it is about");
}

void testFilesTheEngineIgnores()
{
    const auto rejected = [](const std::string_view text, const std::string_view code)
    {
        const LevelFogDocument document = level::readLevelFogDocument(text);
        return !document.loads && document.levels.empty() && has(document.diagnostics, code);
    };
    check(rejected("", "fogFileIgnored") && rejected("[]", "fogFileIgnored") && rejected("7", "fogFileIgnored"),
        "an empty file or one that is not an object is ignored");
    check(rejected(R"({"schemaVersion":2,"levels":{"a.jkl":{}}})", "fogFileIgnored")
            && rejected(R"({"schemaVersion":1.0,"levels":{"a.jkl":{}}})", "fogFileIgnored")
            && rejected(R"({"schemaVersion":"1","levels":{"a.jkl":{}}})", "fogFileIgnored"),
        "only the whole number 1 is a schema version the engine takes");
    check(rejected(R"({"schemaVersion":1})", "fogFileIgnored") && rejected(R"({"schemaVersion":1,"levels":[]})", "fogFileIgnored")
            && rejected(R"({"schemaVersion":1,"levels":{}})", "fogFileIgnored")
            && rejected(R"({"schemaVersion":1,"levels":{"a.jkl":4}})", "fogFileIgnored"),
        "a file without a usable level is ignored");
    for ( const char* broken : { "{ not valid json", R"({"levels":{"a.jkl":{},}})", R"({"levels":{'a.jkl':{}}})",
              "{\"levels\":{\"a.jkl\":{}}} trailing", "{\"levels\":{\"a.jkl\":{}}} // note",
              R"({"levels":{"a.jkl":{"end":1e999}}})", R"({"levels":{"a.jkl":{"end":01}}})",
              R"({"levels":{"a.jkl":{"end":.5}}})", R"({"levels":{"a.jkl":{"end":+5}}})",
              "{\"levels\":{\"a\xff.jkl\":{}}}", R"({"levels":{"a\ud800.jkl":{}}})", R"({"levels":{"a\udc00.jkl":{}}})",
              R"({"levels":{"a\ud800\u0041.jkl":{}}})", "{\"levels\":{\"a\tb.jkl\":{}}}",
              R"({"levels":{"a.jkl":{"end":NaN}}})", R"({"levels":{"a.jkl":{"mode":"\x41"}}})" } )
    {
        check(rejected(broken, "fogJsonInvalid"), (std::string("the engine cannot read: ") + broken).c_str());
    }
    const LevelFogDocument located = level::readLevelFogDocument("{\n\"levels\": {\n\"a.jkl\": {,}\n}\n}");
    check(find(located.diagnostics, "fogJsonInvalid") && find(located.diagnostics, "fogJsonInvalid")->line == 3,
        "a JSON mistake is reported with its line");
    check(rejected(std::string(level::kLevelFogMaxFileBytes + 1, ' '), "fogFileIgnored"),
        "a file over 4 MiB is ignored");

    // Things the engine's reader accepts.
    const LevelFogDocument marked = level::readLevelFogDocument("\xEF\xBB\xBF{\"levels\":{\"a.jkl\":{\"end\":1e-999}}}");
    check(marked.loads && marked.levels.at("a.jkl").base.end == 0.001f && has(marked.diagnostics, "fogSchemaVersionMissing"),
        "a byte order mark, a missing schema version and a number too small to hold are accepted");
    const LevelFogDocument repeated = level::readLevelFogDocument(
        R"({"schemaVersion":1,"levels":{"a.jkl":{"end":5,"end":9,"sectors":{"2":{"end":1},"2":{"end":4}}},"A.JKL":{"end":3}}})");
    check(repeated.loads && repeated.levels.size() == 1 && repeated.levels.at("a.jkl").base.end == 9.0f
            && repeated.levels.at("a.jkl").sectors.size() == 1 && repeated.levels.at("a.jkl").sectors[0].patch.end == 4.0f
            && has(repeated.diagnostics, "fogDuplicateKey") && has(repeated.diagnostics, "fogLevelKeyRepeated"),
        "of a repeated member the last is kept, and of two names for one level the later one as text");
    const LevelFogDocument escaped = level::readLevelFogDocument(
        R"({"schemaVersion":1,"levels":{"caf\u00e9 \ud83c\udf2b\/x.jkl":{"mode":"LINEAR"}}})");
    check(escaped.loads && escaped.levels.contains("x.jkl") && escaped.levels.at("x.jkl").base.mode == LevelFogMode::Linear,
        "escapes are read, and a mode in capitals is the same mode");
}

void testNumbersAsTheEngineKeepsThem()
{
    const LevelFogDocument document = level::readLevelFogDocument(fileFor(R"({
      "start": -20000, "end": 99999, "density": 12, "maxOpacity": 1.5, "skyFogFactor": -0.2,
      "emissiveAttenuation": 2, "transitionSec": 60, "color": [300, -5, 128, 9],
      "heightZones": [ { "minZ": 1e39, "end": 1e39 }, { "maxZ": -1e39, "start": 1e300 } ]
    })"));
    const LevelFogEntry& entry = document.levels.at("ridge.jkl");
    check(entry.base.start == -10000.0f && entry.base.end == 10000.0f && entry.base.density == 10.0f
            && entry.base.maxOpacity == 1.0f && entry.base.skyFogFactor == 0.0f && entry.base.emissiveAttenuation == 1.0f
            && entry.base.transitionSec == 10.0f,
        "values outside their range are clamped to it");
    check(entry.base.color && entry.base.color->r == 1.0f && entry.base.color->g == 0.0f
            && near(entry.base.color->b, 128.0f / 255.0f),
        "colour components are clamped after scaling");
    std::size_t clamps = 0;
    for ( const auto& diagnostic : document.diagnostics )
    {
        clamps += diagnostic.code == "fogValueClamped" ? 1 : 0;
    }
    check(clamps == 10 && has(document.diagnostics, "fogColorExtra"),
        "every clamp is reported, and so is a fourth colour component");
    // Past the range of a float the engine's narrowing gives an infinity, which its clamp turns into the low bound.
    check(entry.heightZones.size() == 2 && std::isinf(*entry.heightZones[0].minZ) && entry.heightZones[0].patch.end == 0.001f
            && std::isinf(*entry.heightZones[1].maxZ) && *entry.heightZones[1].maxZ < 0 && entry.heightZones[1].patch.start == 10000.0f,
        "numbers beyond a float behave as they do in the engine");

    const LevelFogDocument modes = level::readLevelFogDocument(
        R"({"schemaVersion":1,"levels":{"a.jkl":{"mode":0},"b.jkl":{"mode":2},"c.jkl":{"mode":3},"d.jkl":{"mode":1.0},)"
        R"("e.jkl":{"mode":"none"},"f.jkl":{"mode":"exp"},"g.jkl":{"color":[1,1,1.5]},"h.jkl":{"color":[1,1,1]}}})");
    check(modes.levels.at("a.jkl").base.mode == LevelFogMode::Off && modes.levels.at("b.jkl").base.mode == LevelFogMode::Exp2
            && !modes.levels.at("c.jkl").base.mode && !modes.levels.at("d.jkl").base.mode
            && modes.levels.at("e.jkl").base.mode == LevelFogMode::Off && modes.levels.at("f.jkl").base.mode == LevelFogMode::Exp2,
        "a mode is a known word or a whole number from 0 to 2");
    check(near(modes.levels.at("g.jkl").base.color->r, 1.0f / 255.0f) && has(modes.diagnostics, "fogColorScale", "levels/g.jkl/color")
            && modes.levels.at("h.jkl").base.color->r == 1.0f && !has(modes.diagnostics, "fogColorScale", "levels/h.jkl/color"),
        "one component just above 1 moves a colour to the 0 to 255 scale, where it is almost black");
    const LevelFogDocument colours = level::readLevelFogDocument(
        R"({"schemaVersion":1,"levels":{"a.jkl":{"color":["10",20,30]},"b.jkl":{"color":[10,"20",30]},)"
        R"("c.jkl":{"color":[10,20,null]},"d.jkl":{"color":[10,20,30,"x"]}}})");
    check(!colours.levels.at("a.jkl").base.color && !colours.levels.at("b.jkl").base.color
            && !colours.levels.at("c.jkl").base.color && colours.levels.at("d.jkl").base.color
            && has(colours.diagnostics, "fogFieldIgnored", "levels/b.jkl/color"),
        "a colour needs numbers in its first three places, whatever follows them");
}

void testTrapsInWhatAFileMeans()
{
    const auto errors = [](const std::string& entry)
    {
        return level::readLevelFogDocument(fileFor(entry));
    };
    check(has(errors(R"({"start":10,"end":10})").diagnostics, "fogEndNotAfterStart", "levels/ridge.jkl")
            && has(errors(R"({"start":30})").diagnostics, "fogEndNotAfterStart")
            && !has(errors(R"({"start":10,"end":10.5})").diagnostics, "fogEndNotAfterStart")
            && !has(errors(R"({"mode":"exp2","start":30})").diagnostics, "fogEndNotAfterStart")
            && !has(errors(R"({"enabled":false,"start":30})").diagnostics, "fogEndNotAfterStart"),
        "linear fog whose end is not past its start is a wall of fog, also against the default end of 24");
    const LevelFogState wall = level::evaluateLevelFog(errors(R"({"start":30,"end":10})").levels.at("ridge.jkl"), 0, false, 0.0f);
    check(wall.start == 30.0f && wall.end == 30.0f + 0.001f && level::levelFogFactor(wall, 30.0f) == 0.0f
            && level::levelFogFactor(wall, 30.01f) == 1.0f,
        "the engine moves such an end to just past the start");
    check(has(errors(R"({"heightZones":[{"maxZ":0,"start":25}]})").diagnostics, "fogEndNotAfterStart",
              "levels/ridge.jkl/heightZones/0")
            && has(errors(R"({"end":5,"sectors":{"3":{"start":6}}})").diagnostics, "fogEndNotAfterStart",
                "levels/ridge.jkl/sectors/3"),
        "an override that moves one end of the fog past the other is caught against the level's own fields");
    check(has(errors(R"({"mode":"exp2","density":0})").diagnostics, "fogDensityZero")
            && has(errors(R"({"mode":"exp2","end":9})").diagnostics, "fogFieldUnusedByMode", "levels/ridge.jkl/end")
            && has(errors(R"({"density":0.2})").diagnostics, "fogFieldUnusedByMode", "levels/ridge.jkl/density")
            && has(errors(R"({"maxOpacity":0})").diagnostics, "fogInvisible"),
        "fields that do nothing in the chosen mode are pointed out");

    const LevelFogDocument off = errors(
        R"({"mode":"off","sectors":{"1":{"mode":"linear","end":9},"2":{"enabled":true,"end":9},"3":{"enabled":true,"mode":"linear"}},)"
        R"("underwater":{"color":[0,40,60]}})");
    const auto* first = find(off.diagnostics, "fogOverrideStaysOff");
    check(has(off.diagnostics, "fogOverrideStaysOff", "levels/ridge.jkl/sectors/1")
            && has(off.diagnostics, "fogOverrideStaysOff", "levels/ridge.jkl/sectors/2")
            && has(off.diagnostics, "fogOverrideStaysOff", "levels/ridge.jkl/underwater")
            && !has(off.diagnostics, "fogOverrideStaysOff", "levels/ridge.jkl/sectors/3") && first
            && first->severity == LevelFogSeverity::Error,
        "an override on an entry without fog needs both enabled and a mode to bring fog on");
    const LevelFogEntry& entry = off.levels.at("ridge.jkl");
    check(!level::evaluateLevelFog(entry, 1, false, 0.0f).enabled && !level::evaluateLevelFog(entry, 2, false, 0.0f).enabled
            && level::evaluateLevelFog(entry, 3, false, 0.0f).enabled && !level::evaluateLevelFog(entry, 0, true, 0.0f).enabled,
        "and the engine indeed leaves those sectors clear");
    const LevelFogDocument disabled = errors(R"({"enabled":false,"sectors":{"1":{"end":9},"2":{"enabled":true,"end":9}}})");
    check(has(disabled.diagnostics, "fogOverrideStaysOff", "levels/ridge.jkl/sectors/1")
            && !has(disabled.diagnostics, "fogOverrideStaysOff", "levels/ridge.jkl/sectors/2")
            && level::evaluateLevelFog(disabled.levels.at("ridge.jkl"), 2, false, 0.0f).enabled,
        "on an entry that is only disabled, enabled alone brings fog on");
    check(has(errors(R"({"skyMaterials":["a.mat"],"excludeMaterials":["A.MAT"]})").diagnostics, "fogMaterialInBothLists"),
        "a material in both lists is pointed out");
}

void testFogFactor()
{
    LevelFogState linear{};
    linear.enabled = true;
    linear.mode = LevelFogMode::Linear;
    linear.start = -2.0f;
    linear.end = 18.0f;
    linear.maxOpacity = 1.0f;
    // The engine's own example: start -2 and end 18 give 10% at the camera and 50% at eight units.
    check(near(level::levelFogFactor(linear, 0.0f), 0.1f) && near(level::levelFogFactor(linear, 8.0f), 0.5f)
            && level::levelFogFactor(linear, 18.0f) == 1.0f && level::levelFogFactor(linear, 500.0f) == 1.0f
            && level::levelFogFactor(linear, -5.0f) == 0.0f,
        "linear fog rises evenly from its start to its end");
    linear.maxOpacity = 0.6f;
    check(level::levelFogFactor(linear, 500.0f) == 0.6f && near(level::levelFogFactor(linear, 8.0f), 0.5f),
        "the opacity limit caps the fog");
    check(near(*level::levelFogDistanceForFactor(linear, 0.5f), 8.0f) && !level::levelFogDistanceForFactor(linear, 0.7f)
            && *level::levelFogDistanceForFactor(linear, 0.05f) == 0.0f && !level::levelFogDistanceForFactor(linear, 0.0f),
        "the distance for a share of fog is the reverse, and a share the limit forbids has none");

    LevelFogState exp2 = linear;
    exp2.mode = LevelFogMode::Exp2;
    exp2.start = 1.0f;
    exp2.density = 0.25f;
    exp2.maxOpacity = 1.0f;
    check(level::levelFogFactor(exp2, 0.5f) == 0.0f && near(level::levelFogFactor(exp2, 5.0f), 1.0f - std::exp(-1.0f))
            && near(level::levelFogFactor(exp2, 9.0f), 1.0f - std::exp(-4.0f)),
        "exp2 fog is 1 - exp(-((distance - start) * density)^2)");
    check(near(*level::levelFogDistanceForFactor(exp2, 1.0f - std::exp(-1.0f)), 5.0f, 1e-4f)
            && !level::levelFogDistanceForFactor(exp2, 1.0f),
        "exp2 fog never quite reaches 1");

    LevelFogState off = linear;
    off.enabled = false;
    check(level::levelFogFactor(off, 10.0f) == 0.0f && !level::levelFogDistanceForFactor(off, 0.5f), "no fog when off");
}

// Rooms in a row along +Y, one unit each, joined by open portals. `lowered` rooms sit ten units down.
Level rooms(const std::size_t count)
{
    Level level{};
    level.kind = ProjectType::JKDF2;
    for ( std::size_t i = 0; i < count; ++i )
    {
        const double y = static_cast<double>(i);
        (void)level::levelCreateSectorPrimitiveBox(level, level::SectorPrimitive::Cube, TVector::Create(0, y, 0),
            TVector::Create(1, y + 1, 1));
    }
    const auto faceToward = [](const Sector& sector, const TVector& inwardNormal)
    {
        for ( std::size_t i = 0; i < sector.surfaces.size(); ++i )
        {
            if ( sector.surfaces[i].normal.dot(inwardNormal) > 0.999 )
            {
                return static_cast<std::int32_t>(i);
            }
        }
        return -1;
    };
    for ( std::size_t i = 0; i + 1 < count; ++i )
    {
        const auto near = static_cast<std::int32_t>(i);
        const std::int32_t out = faceToward(level.sectors[i], TVector::Create(0, -1, 0));
        const std::int32_t in = faceToward(level.sectors[i + 1], TVector::Create(0, 1, 0));
        check(out >= 0 && in >= 0
                && level::levelSysAdjoinSurfaces(level, SurfaceRef{ near, out }, SurfaceRef{ near + 1, in }, true),
            "test setup joins the rooms");
        for ( const SurfaceRef ref : { SurfaceRef{ near, out }, SurfaceRef{ near + 1, in } } )
        {
            Surface& surface = level.sectors[static_cast<std::size_t>(ref.sector)].surfaces[static_cast<std::size_t>(ref.surface)];
            surface.geo = 0;
            surface.adjoinFlags = 7;
        }
    }
    for ( Sector& sector : level.sectors )
    {
        for ( Surface& surface : sector.surfaces )
        {
            if ( !surface.adjoin )
            {
                surface.material = "Rock01.MAT";
            }
        }
    }
    return level;
}

LevelFogEntry entryOf(const std::string& json)
{
    const LevelFogDocument document = level::readLevelFogDocument(fileFor(json));
    check(document.loads && document.levels.contains("ridge.jkl"), "test setup reads its fog entry");
    return document.loads ? document.levels.at("ridge.jkl") : LevelFogEntry{};
}

void testAuditAgainstALevel()
{
    Level level = rooms(6);
    level.sectors[4].flags |= SECF_Underwater;
    level.sectors[0].surfaces[0].surfaceFlags |= SF_SkyCeiling;

    const LevelFogEntry entry = entryOf(R"({
      "color": [120, 130, 140], "start": 1, "end": 20,
      "sectors": { "2-3": { "end": 6, "transitionSec": 0 }, "3": { "enabled": false }, "5-9": { "end": 12 }, "40": { "end": 3 } },
      "heightZones": [ { "minZ": 0.5, "color": [10, 10, 10] }, { "minZ": 50, "end": 2 } ],
      "skyMaterials": ["rock01.mat", "dome.mat"]
    })");
    const level::LevelFogAudit audit = level::auditLevelFog(level, entry);
    check(audit.sectors.size() == 6 && audit.underwaterSectors == 1 && audit.usesSkySurfaces,
        "the audit reads the level's sectors, water and sky");
    check(audit.sectors[0].state.end == 20.0f && audit.sectors[2].state.end == 6.0f && !audit.sectors[3].state.enabled
            && audit.sectors[5].state.end == 12.0f && audit.sectors[4].underwater && audit.foggedSectors == 5,
        "each sector gets the fog the engine gives a camera in the middle of it");
    check(audit.sectors[0].variesWithHeight && audit.sectors[5].variesWithHeight && !audit.sectors[3].variesWithHeight,
        "a height zone's bound inside a sector means its fog changes with height, unless fog is off there");
    check(audit.distinctStates == 4, "the audit counts the different fogs in the level");
    const auto dead = std::count_if(audit.diagnostics.begin(), audit.diagnostics.end(),
        [](const auto& diagnostic) { return diagnostic.code == "fogSectorMissing"; });
    check(dead == 2 && has(audit.diagnostics, "fogSectorMissing", "sectors/40") && has(audit.diagnostics, "fogSectorMissing", "sectors/5-9")
            && std::count_if(audit.diagnostics.begin(), audit.diagnostics.end(), [](const auto& diagnostic)
                   {
                       return diagnostic.code == "fogSectorMissing"
                           && diagnostic.severity == (diagnostic.path == "sectors/40" ? LevelFogSeverity::Error : LevelFogSeverity::Warning);
                   }) == 2,
        "a sector entry past the level's last sector never applies, and a run that overshoots is pointed out");
    check(has(audit.diagnostics, "fogHeightZoneOutsideLevel", "heightZones/1")
            && !has(audit.diagnostics, "fogHeightZoneOutsideLevel", "heightZones/0"),
        "a height zone no camera in the level can reach is pointed out");
    check(has(audit.diagnostics, "fogMaterialNotOnWorld", "skyMaterials")
            && std::count_if(audit.diagnostics.begin(), audit.diagnostics.end(),
                   [](const auto& diagnostic) { return diagnostic.code == "fogMaterialNotOnWorld"; }) == 1,
        "a listed material is looked for among the level's surfaces without regard to capitals");
    check(has(audit.diagnostics, "fogUnderwaterUnset") && has(audit.diagnostics, "fogSkyUnfogged"),
        "water without its own fog and a sky left clear are noted");

    // Portals: 1|2 changes the end, 2|3 and 3|4 switch fog, 4|5 changes the end. 0|1 is the same fog.
    check(audit.stepCount == 4 && audit.steps.size() == 4 && audit.steps[0].toggles && audit.steps[1].toggles
            && !audit.steps[2].toggles && !audit.steps[3].toggles,
        "portals with different fog on their two sides are listed, those that switch fog first");
    check(audit.steps[2].sector == 1 && audit.steps[2].otherSector == 2 && audit.steps[2].factorChange > audit.steps[3].factorChange
            && audit.steps[2].colorChange == 0.0f,
        "then by how much the fog at a fixed distance changes");
    check(has(audit.diagnostics, "fogStepSnaps") && audit.crossableStepCount == 4
            && std::all_of(audit.steps.begin(), audit.steps.end(), [](const auto& step) { return step.crossable; }),
        "a transition time of 0 at a portal the player crosses is a jump");

    // A window: seen through, never crossed. Its far side is drawn with the near side's fog, so nothing jumps there.
    // Rooms 2 and 3 have a blend time of 0, and 1|2, 2|3 and 3|4 are the portals into them.
    const auto flagsBetween = [](Level& where, const std::size_t first, const std::int32_t flags)
    {
        for ( const std::size_t index : { first, first + 1 } )
        {
            for ( Surface& surface : where.sectors[index].surfaces )
            {
                const auto other = static_cast<std::int32_t>(index == first ? first + 1 : first);
                if ( surface.adjoin && surface.adjoin->sector == other )
                {
                    surface.adjoinFlags = flags;
                }
            }
        }
    };
    Level windows = level;
    flagsBetween(windows, 1, SAF_Visible | SAF_AllowSoundPass);
    flagsBetween(windows, 2, SAF_Visible | SAF_Move | SAF_NoPlayerMove);
    flagsBetween(windows, 3, SAF_Visible);
    const level::LevelFogAudit glazed = level::auditLevelFog(windows, entry);
    check(glazed.stepCount == 4 && glazed.crossableStepCount == 1 && glazed.steps[0].crossable
            && glazed.steps[0].sector == 4 && !glazed.steps[0].toggles && !glazed.steps[1].crossable
            && glazed.steps[1].toggles && glazed.steps[2].toggles && !glazed.steps[3].crossable
            && !has(glazed.diagnostics, "fogStepSnaps"),
        "portals the player only sees through are listed after the ones they cross, and are no jump");
    flagsBetween(windows, 3, SAF_Visible | SAF_Move);
    check(has(level::auditLevelFog(windows, entry).diagnostics, "fogStepSnaps"),
        "crossing into a room whose fog is off with a blend time of 0 is a jump as well");
    Level hidden = level;
    flagsBetween(hidden, 1, SAF_Move);
    flagsBetween(hidden, 2, 0);
    const level::LevelFogAudit passage = level::auditLevelFog(hidden, entry);
    check(passage.stepCount == 3 && passage.crossableStepCount == 3 && has(passage.diagnostics, "fogStepSnaps"),
        "a passage that is crossed without being seen through counts, and a closed adjoin does not");
    // One of the two adjoins of a pair is enough to cross it.
    Level oneWay = level;
    flagsBetween(oneWay, 1, SAF_Visible);
    for ( Surface& surface : oneWay.sectors[2].surfaces )
    {
        if ( surface.adjoin && surface.adjoin->sector == 1 )
        {
            surface.adjoinFlags = SAF_Visible | SAF_Move;
        }
    }
    const level::LevelFogAudit half = level::auditLevelFog(oneWay, entry);
    check(half.crossableStepCount == 4 && half.steps[2].sector == 2 && half.steps[2].otherSector == 1,
        "a pair of rooms counts as crossed when either of its adjoins lets the player through");
    const LevelFogEntry timed = entryOf(R"({"end": 20, "sectors": {"2": {"transitionSec": 2}}})");
    const level::LevelFogAudit blend = level::auditLevelFog(level, timed);
    check(blend.distinctStates == 2 && blend.stepCount == 0,
        "fog that differs only in its blend time is another fog, and no change at a portal");

    level::LevelFogAuditOptions few{};
    few.maxSteps = 1;
    const level::LevelFogAudit capped = level::auditLevelFog(level, entry, few);
    check(capped.stepCount == 4 && capped.steps.size() == 1, "the list is capped and the count stays complete");

    const level::LevelFogAudit sky = level::auditLevelFog(level, entryOf(R"({"skyFogFactor":0.5,"underwater":{"end":3}})"));
    check(!has(sky.diagnostics, "fogSkyUnfogged") && !has(sky.diagnostics, "fogSkyFactorUnused")
            && !has(sky.diagnostics, "fogUnderwaterUnset") && !has(sky.diagnostics, "fogUnderwaterUnused"),
        "fog that covers the sky and the water draws no remark");
    // The engine's modern world shader takes the mode, colour, start, end and density only.
    const auto modern = [&](const std::string& json) -> const level::LevelFogDiagnostic*
    {
        static level::LevelFogAudit kept{};
        kept = level::auditLevelFog(level, entryOf(json));
        return find(kept.diagnostics, "fogModernRendererDiffers");
    };
    check(!modern(R"({"end": 30})") && !modern(R"({"maxOpacity": 1, "skyFogFactor": 0.35, "radial": true, "emissiveAttenuation": 1})"),
        "fog that leaves the fields the modern renderer fixes alone, or sets them to its values, draws no remark");
    const level::LevelFogDiagnostic* thinned = modern(R"({"maxOpacity": 0.5, "sectors": {"2": {"radial": false}}})");
    const std::string named = thinned ? thinned->message.substr(0, thinned->message.find(':')) : std::string{};
    check(thinned && thinned->severity == LevelFogSeverity::Note && named.find("\"maxOpacity\", \"radial\"") != std::string::npos
            && named.find("skyFogFactor") == std::string::npos && named.find("emissiveAttenuation") == std::string::npos,
        "fields the modern renderer does not read are named when they are set to something else");
    check(modern(R"({"underwater": {"skyFogFactor": 0}})") && modern(R"({"heightZones": [{"minZ": 0, "emissiveAttenuation": 0.75}]})"),
        "wherever in the entry they are set");
    // Seen in the engine with its modern world pass on: a wall of an excluded material and a wall of a material
    // listed as sky were fogged like any other wall. That pass knows sky by the level's surface flags alone.
    const auto namedBy = [&](const std::string& json)
    {
        const level::LevelFogDiagnostic* note = modern(json);
        return note ? note->message.substr(0, note->message.find(':')) : std::string{};
    };
    const std::string bothLists = namedBy(R"({"skyMaterials": ["sky.mat"], "excludeMaterials": ["hud.mat"]})");
    check(bothLists.find("\"skyMaterials\", \"excludeMaterials\"") != std::string::npos
            && bothLists.find("maxOpacity") == std::string::npos,
        "the material lists are named too, as the modern renderer does not read them");
    const std::string skyList = namedBy(R"({"skyMaterials": ["sky.mat"]})");
    const std::string excludedList = namedBy(R"({"excludeMaterials": ["hud.mat"]})");
    check(skyList.find("skyMaterials") != std::string::npos && skyList.find("excludeMaterials") == std::string::npos
            && excludedList.find("excludeMaterials") != std::string::npos
            && excludedList.find("skyMaterials") == std::string::npos,
        "each list is named when it alone holds a material");
    check(!modern(R"({"skyMaterials": [], "excludeMaterials": []})") && !modern(R"({"skyMaterials": []})")
            && !modern(R"({"excludeMaterials": []})"),
        "empty lists draw no remark");
    Level dry = rooms(2);
    const level::LevelFogAudit unused = level::auditLevelFog(dry, entryOf(R"({"skyFogFactor":0.5,"underwater":{"end":3}})"));
    check(has(unused.diagnostics, "fogSkyFactorUnused") && has(unused.diagnostics, "fogUnderwaterUnused"),
        "sky and underwater fields are pointed out in a level with neither");
    check(has(level::auditLevelFog(dry, entryOf(R"({"enabled":false})")).diagnostics, "fogNeverOn"),
        "an entry that fogs no sector is pointed out");
}

void testBuildsAnEntryFromARequest()
{
    const Level level = rooms(12);
    level::LevelFogRequest request{};
    request.base.color = level::LevelFogColor{ 176.0f / 255.0f, 190.0f / 255.0f, 214.0f / 255.0f };
    request.base.start = -1.5f;
    request.base.end = 40.0f;
    request.base.skyFogFactor = 0.4f;
    level::LevelFogPatch caves{};
    caves.end = 9.0f;
    level::LevelFogPatch clear{};
    clear.enabled = false;
    request.sectorGroups = { { { 9, 3, 4, 2, 10, 11 }, caves }, { { 6 }, clear } };
    level::LevelFogPatch water{};
    water.end = 3.0f;
    request.underwater = water;
    level::LevelFogHeightZone low{};
    low.maxZ = -4.0f;
    low.patch.end = 12.0f;
    request.heightZones = { low };
    request.skyMaterials = { "Sky.MAT", "sky.mat" };

    const level::LevelFogBuild built = level::buildLevelFogEntry(level, request);
    check(built.ok && built.entry.sectors.size() == 3 && built.entry.sectors[0].key == "2-4"
            && built.entry.sectors[1].key == "6" && built.entry.sectors[2].key == "9-11"
            && built.entry.skyMaterials == std::vector<std::string>{ "sky.mat" },
        "sector groups become the fewest keys, in the engine's order, and material names are made lower case");

    const auto refused = [&](const auto& change, const std::string_view code)
    {
        level::LevelFogRequest broken = request;
        change(broken);
        const level::LevelFogBuild result = level::buildLevelFogEntry(level, broken);
        if ( result.ok || result.errorCode != code )
        {
            std::cerr << "  expected " << code << ", got " << (result.ok ? "ok" : result.errorCode) << '\n';
        }
        return !result.ok && result.errorCode == code && !result.error.empty();
    };
    check(refused([](auto& r) { r.sectorGroups[1].sectors = { 3 }; }, "fogSectorGroupsOverlap")
            && refused([](auto& r) { r.sectorGroups[0].sectors = { 3, 3 }; }, "fogSectorGroupsOverlap")
            && refused([](auto& r) { r.sectorGroups[0].sectors = { 12 }; }, "fogSectorMissing")
            && refused([](auto& r) { r.sectorGroups[0].sectors = { -1 }; }, "fogSectorMissing")
            && refused([](auto& r) { r.sectorGroups[0].sectors.clear(); }, "fogSectorGroupEmpty")
            && refused([](auto& r) { r.sectorGroups[0].patch = {}; }, "fogOverrideEmpty"),
        "sector groups must name sectors of the level, each once, and change something");
    check(refused([](auto& r) { r.base.end = 20000.0f; }, "fogValueOutOfRange")
            && refused([](auto& r) { r.base.start = std::nanf(""); }, "fogValueOutOfRange")
            && refused([](auto& r) { r.base.color = level::LevelFogColor{ 1.5f, 0.0f, 0.0f }; }, "fogValueOutOfRange")
            && refused([](auto& r) { r.underwater->maxOpacity = 1.5f; }, "fogValueOutOfRange")
            && refused([](auto& r) { r.heightZones[0].maxZ = std::numeric_limits<float>::infinity(); }, "fogValueOutOfRange"),
        "a value the engine would clamp is refused");
    check(refused([](auto& r) { r.base.end = -2.0f; }, "fogValueOutOfRange")
            && refused([](auto& r) { r.base.start = 40.0f; }, "fogEndNotAfterStart")
            && refused([](auto& r) { r.sectorGroups[0].patch.start = 9.0f; }, "fogEndNotAfterStart")
            && refused([](auto& r) { r.base.mode = LevelFogMode::Exp2; r.base.density = 0.0f; }, "fogDensityZero")
            && refused([](auto& r) { r.base.mode = LevelFogMode::Off; }, "fogOverrideStaysOff")
            && refused([](auto& r) { r.heightZones[0].maxZ.reset(); }, "fogHeightZoneDropped")
            && refused([](auto& r) { r.heightZones[0].minZ = 3.0f; }, "fogHeightZoneEmpty"),
        "fog the engine would draw as a wall, not draw, or leave off is refused");
    check(refused([](auto& r) { r.skyMaterials = { "sky" }; }, "fogMaterialNotAFile")
            && refused([](auto& r) { r.skyMaterials = { "mat\\sky.mat" }; }, "fogMaterialNotAFile")
            && refused([](auto& r) { r.skyMaterials = { ".mat" }; }, "fogMaterialNotAFile")
            && refused([](auto& r) { r.excludeMaterials = { "SKY.mat" }; }, "fogMaterialInBothLists"),
        "a material must be a MAT file name without a folder, in one list only");
}

// Three places where this reader first disagreed with the engine's own code. Each was found by running both over the
// same files, and each has its rule here.
void testPlacesFoundByRunningTheEnginesCode()
{
    // A number just past the largest float still rounds to it, and is clamped to the high bound. Only from halfway to
    // the next power of two does narrowing give an infinity, which the engine's clamp turns into the low bound.
    const LevelFogDocument edge = level::readLevelFogDocument(
        R"({"schemaVersion":1,"levels":{"a.jkl":{"maxOpacity":3.4028235e38,"end":3.4028235e38},)"
        R"("b.jkl":{"maxOpacity":3.4028236e38,"end":3.4028236e38}}})");
    check(edge.levels.at("a.jkl").base.maxOpacity == 1.0f && edge.levels.at("a.jkl").base.end == 10000.0f,
        "a number that rounds to the largest float is clamped to the top of its range");
    check(edge.levels.at("b.jkl").base.maxOpacity == 0.0f && edge.levels.at("b.jkl").base.end == 0.001f,
        "a number that rounds past the largest float falls to the bottom of its range");

    // The engine's JSON library has no limit on nesting, so a member it never looks at can be nested as deeply as
    // 4 MiB allow.
    const auto nested = [](const std::size_t depth, const std::string_view inner, const std::size_t closed)
    {
        return "{\"schemaVersion\":1,\"levels\":{\"a.jkl\":{\"end\":5,\"notes\":" + std::string(depth, '[')
            + std::string(inner) + std::string(closed, ']') + "}}}";
    };
    const LevelFogDocument deep = level::readLevelFogDocument(nested(1'000'000, "", 1'000'000));
    check(deep.loads && deep.levels.at("a.jkl").base.end == 5.0f && deep.diagnostics.empty(),
        "a member nested a million levels deep does not stop the file from being read");
    const auto broken = [&](const std::string& text)
    {
        const LevelFogDocument document = level::readLevelFogDocument(text);
        return !document.loads && has(document.diagnostics, "fogJsonInvalid");
    };
    check(broken(nested(1'000'000, "", 999'999)) && broken(nested(1'000'000, "", 1'000'001))
            && broken(nested(500, "1,", 500)) && broken(nested(500, "{\"k\":1 \"l\":2}", 500))
            && broken(nested(500, "{\"k\":1,}", 500)) && broken(nested(500, "{k:1}", 500))
            && broken(nested(500, "\"a\tb\"", 500)) && broken(nested(500, "\"\\ud800\"", 500))
            && broken(nested(500, "1e999", 500)) && broken(nested(500, "[}", 500)) && broken(nested(500, "[1}", 500))
            && broken(nested(500, "{\"k\":1]", 500)),
        "a mistake far down in such a member still makes the engine drop the file");
    check(level::readLevelFogDocument(nested(500, "{}, [ ], {\"k\": [ {\"k\": null, \"k\": -0.0e-0} ]}, true", 500)).loads,
        "and correct JSON far down is accepted, empty and repeated members included");

    // What is nested too deep to hold is carried into a rewritten file exactly as it was written.
    const std::string odd = "{\"k\": 1.50,  \"k\": [ ]}";
    LevelFogEntry plain{};
    plain.base.end = 9.0f;
    const level::LevelFogWrite carried = level::writeLevelFogDocument("b.jkl", plain,
        "{\"levels\":{\"a.jkl\":{\"end\":5,\"notes\":" + std::string(60, '[') + odd + std::string(60, ']') + "}}}");
    const LevelFogDocument reread = level::readLevelFogDocument(carried.text);
    check(carried.ok && carried.text.find(odd) != std::string::npos && reread.loads && reread.levels.size() == 2
            && reread.levels.at("a.jkl").base.end == 5.0f && reread.levels.at("b.jkl") == plain,
        "a deeply nested member survives a merge as written");

    // The engine takes a level's name and a material's name as C strings, so a NUL character ends the name.
    const LevelFogDocument cut = level::readLevelFogDocument(
        R"({"schemaVersion":1,"levels":{"ridge.jkl\u0000old":{"end":5,"skyMaterials":["sky.mat\u0000x","\u0000a.mat"]},)"
        R"("\u0000b.jkl":{"end":7},"jkl\\x.jkl\u0000\\y.jkl":{"end":3}}})");
    const auto cuts = std::count_if(cut.diagnostics.begin(), cut.diagnostics.end(),
        [](const level::LevelFogDiagnostic& diagnostic) { return diagnostic.code == "fogNameCutAtNul"; });
    check(cut.loads && cut.levels.size() == 2 && cut.levels.contains("ridge.jkl") && cut.levels.contains("x.jkl")
            && cut.levels.at("ridge.jkl").skyMaterials == std::vector<std::string>{ "sky.mat" } && cuts == 5,
        "a name is read up to its first NUL character, and one that starts with it is skipped");
    const LevelFogDocument later = level::readLevelFogDocument(
        R"({"schemaVersion":1,"levels":{"ridge.jkl\u0000b":{"end":5},"ridge.jkl\u0000a":{"end":7},"RIDGE.JKL":{"end":3}}})");
    check(later.loads && later.levels.size() == 1 && later.levels.at("ridge.jkl").base.end == 5.0f
            && has(later.diagnostics, "fogLevelKeyRepeated"),
        "names that only differ after a NUL are one level, and the last by its whole text is kept");

    const Level level = rooms(4);
    level::LevelFogRequest request{};
    request.base.end = 20.0f;
    request.skyMaterials = { std::string("sky\0.mat", 8) };
    const level::LevelFogBuild built = level::buildLevelFogEntry(level, request);
    request.skyMaterials = { "sky\x01.mat" };
    check(!built.ok && built.errorCode == "fogMaterialNotAFile"
            && level::buildLevelFogEntry(level, request).errorCode == "fogMaterialNotAFile",
        "a requested material name with a control character is refused");
}

void testWritesWhatTheEngineReadsBack()
{
    const Level level = rooms(12);
    level::LevelFogRequest request{};
    request.base.color = level::LevelFogColor{ 176.0f / 255.0f, 190.0f / 255.0f, 214.0f / 255.0f };
    request.base.start = -1.5f;
    request.base.end = 40.0f;
    request.base.radial = false;
    request.base.skyFogFactor = 0.35f;
    level::LevelFogPatch caves{};
    caves.end = 9.0f;
    caves.color = level::LevelFogColor{ 0.25f, 0.5f, 0.1f };
    request.sectorGroups = { { { 2, 3, 4, 9 }, caves } };
    level::LevelFogPatch water{};
    water.color = level::LevelFogColor{ 1.0f / 255.0f, 0.0f, 0.0f };
    water.end = 3.0f;
    request.underwater = water;
    level::LevelFogHeightZone low{};
    low.maxZ = -4.0f;
    low.patch.end = 12.0f;
    request.heightZones = { low };
    request.excludeMaterials = { "glass.mat" };
    const level::LevelFogBuild built = level::buildLevelFogEntry(level, request);
    check(built.ok, "test setup builds its entry");

    const level::LevelFogWrite fresh = level::writeLevelFogDocument("canyon.jkl", built.entry);
    const std::string expected = R"JSON({
  "schemaVersion": 1,
  "levels": {
    "canyon.jkl": {
      "radial": false,
      "color": [176, 190, 214],
      "start": -1.5,
      "end": 40,
      "skyFogFactor": 0.35,
      "excludeMaterials": ["glass.mat"],
      "heightZones": [
        {
          "maxZ": -4,
          "end": 12
        }
      ],
      "sectors": {
        "2-4": {
          "color": [0.25, 0.5, 0.1],
          "end": 9
        },
        "9": {
          "color": [0.25, 0.5, 0.1],
          "end": 9
        }
      },
      "underwater": {
        "color": [0.003921569, 0, 0],
        "end": 3
      }
    }
  }
}
)JSON";
    check(fresh.ok && !fresh.replaced && fresh.text == expected, "a new file is written in a fixed, readable layout");
    if ( fresh.text != expected )
    {
        std::cerr << fresh.text << '\n';
    }
    const LevelFogDocument back = level::readLevelFogDocument(fresh.text);
    check(back.loads && back.diagnostics.empty() && back.levels.at("canyon.jkl") == built.entry,
        "the engine reads back exactly the entry that was built, without a remark");
    check(back.levels.at("canyon.jkl").underwater->color == level::LevelFogColor{ 1.0f / 255.0f, 0.0f, 0.0f },
        "a colour that whole 0 to 255 numbers would put on the wrong scale is written on the 0 to 1 scale");

    // Into a file that already holds other levels and things this module does not know.
    const std::string existing = R"({"levels": {"other.jkl": {"end": 12.50, "extra": {"k": [1, 2.0, 3e0]}, "color":[5,5,5]},
        "CANYON.JKL": {"end": 1}, "last.jkl": {"mode": "exp2", "density": 0.10}}, "tool": "fogger \"2\""})";
    const level::LevelFogWrite merged = level::writeLevelFogDocument("canyon.jkl", built.entry, existing);
    check(merged.ok && merged.replaced, "an entry for the level is replaced where it stood");
    const auto at = [&](const std::string_view needle) { return merged.text.find(needle); };
    check(at("\"schemaVersion\": 1") < at("\"levels\"") && at("\"other.jkl\"") < at("\"canyon.jkl\"")
            && at("\"canyon.jkl\"") < at("\"last.jkl\"") && at("\"last.jkl\"") < at("\"tool\"")
            && at("CANYON.JKL") == std::string::npos,
        "the schema version is added and the other members keep their order");
    check(at("\"end\": 12.50") != std::string::npos && at("\"k\": [1, 2.0, 3e0]") != std::string::npos
            && at("\"density\": 0.10") != std::string::npos && at("\"tool\": \"fogger \\\"2\\\"\"") != std::string::npos,
        "other levels and unknown members keep their values as written");
    const LevelFogDocument all = level::readLevelFogDocument(merged.text);
    check(all.loads && all.levels.size() == 3 && all.levels.at("canyon.jkl") == built.entry
            && all.levels.at("other.jkl").base.end == 12.5f && all.levels.at("last.jkl").base.density == 0.1f,
        "the merged file reads back with every level");
    const level::LevelFogWrite added = level::writeLevelFogDocument("new.jkl", built.entry, merged.text);
    check(added.ok && !added.replaced && level::readLevelFogDocument(added.text).levels.size() == 4,
        "a level the file does not have is added after the others");
    check(level::writeLevelFogDocument("canyon.jkl", built.entry, merged.text).text == merged.text,
        "writing the same entry again changes nothing");

    const auto refused = [&](const std::string_view key, const std::string_view text, const std::string_view code)
    {
        const level::LevelFogWrite result = level::writeLevelFogDocument(key, built.entry, text);
        return !result.ok && result.errorCode == code && result.text.empty();
    };
    check(refused("Canyon.jkl", "", "fogLevelKeyNotJkl") && refused("canyon", "", "fogLevelKeyNotJkl")
            && refused("jkl/canyon.jkl", "", "fogLevelKeyNotJkl") && refused(".jkl", "", "fogLevelKeyNotJkl"),
        "the level is named by its lower-case JKL file name");
    check(refused("canyon.jkl", "{ nope", "fogMergeSourceIgnored") && refused("canyon.jkl", "[]", "fogMergeSourceIgnored")
            && refused("canyon.jkl", R"({"schemaVersion":2,"levels":{}})", "fogMergeSourceIgnored")
            && refused("canyon.jkl", R"({"schemaVersion":1})", "fogMergeSourceIgnored")
            && refused("canyon.jkl", R"({"levels":{},"levels":{}})", "fogMergeSourceIgnored"),
        "an existing file the engine would ignore is not built on");
    check(refused("canyon.jkl", R"({"levels":{"canyon.jkl":{},"a/CANYON.JKL":{}}})", "fogLevelKeyRepeated"),
        "an existing file with two entries for the level is refused");
    LevelFogEntry unreadable = built.entry;
    unreadable.sectors[0].key = "4-2";
    check(!level::writeLevelFogDocument("canyon.jkl", unreadable).ok
            && level::writeLevelFogDocument("canyon.jkl", unreadable).errorCode == "fogWriteMismatch",
        "an entry the engine would not read back as given is never written");
}

} // namespace
} // namespace sed::tests

int main()
{
    using namespace sed::tests;
    try
    {
        testReadsAFileAsTheEngineDoes();
        testAppliesOverridesInTheEnginesOrder();
        testKeyOrderDecidesOverlaps();
        testSectorKeys();
        testWhatTheEngineDropsIsReported();
        testFilesTheEngineIgnores();
        testNumbersAsTheEngineKeepsThem();
        testTrapsInWhatAFileMeans();
        testFogFactor();
        testAuditAgainstALevel();
        testBuildsAnEntryFromARequest();
        testPlacesFoundByRunningTheEnginesCode();
        testWritesWhatTheEngineReadsBack();
    }
    catch ( const std::exception& error )
    {
        check(false, error.what());
    }
    std::cout << "level-fog failures=" << failures << '\n';
    return failures == 0 ? 0 : 1;
}
