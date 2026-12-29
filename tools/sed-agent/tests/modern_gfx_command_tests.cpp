#include "../agent_modern_gfx.hpp"
#include "../agent_workspace.hpp"
#include "sed/assets/cmp.hpp"
#include "sed/assets/jkgm_pbr.hpp"
#include "sed/assets/jkl.hpp"
#include "sed/assets/mat.hpp"
#include "sed/assets/mat_write.hpp"
#include "sed/assets/png.hpp"
#include "sed/assets/sed.hpp"
#include "sed/render/software_snapshot.hpp"
#include "sed/level.hpp"
#include "sed/level/build.hpp"
#include "sed/level/geometry.hpp"
#include "sed/values.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace
{

namespace fs = std::filesystem;
using sed_agent::Json;

int failures = 0;

void check(const bool ok, const std::string& msg)
{
    if ( !ok )
    {
        ++failures;
        std::cerr << "FAIL: " << msg << '\n';
    }
}

void writeBytes(const fs::path& p, const std::string& data)
{
    if ( p.has_parent_path() )
    {
        fs::create_directories(p.parent_path());
    }
    std::ofstream out(p, std::ios::binary | std::ios::trunc);
    out.write(data.data(), static_cast<std::streamsize>(data.size()));
    if ( !out )
    {
        throw std::runtime_error("failed to write fixture: " + p.string());
    }
}

void writeVec(const fs::path& p, const std::vector<std::uint8_t>& data)
{
    writeBytes(p, std::string(reinterpret_cast<const char*>(data.data()), data.size()));
}

std::string readBytes(const fs::path& p)
{
    std::ifstream in(p, std::ios::binary);
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

std::string boundFileJson(const fs::path& p)
{
    const std::string raw = readBytes(p);
    Json obj = Json::makeObject();
    obj.set("path", Json::makeString(p.string()));
    obj.set("sha256", Json::makeString(sed_agent::sha256Hex(raw)));
    return sed_agent::toJsonString(obj);
}

int runExpectExit(const std::string& cmd, const std::vector<std::string>& args)
{
    try
    {
        (void)sed_agent::runCommand(cmd, args);
        return 0;
    }
    catch ( const sed_agent::AgentError& ex )
    {
        return ex.code;
    }
}

// Build a valid 32-level JKDF2/MotS CMP where palette index 250 is fullbright
// (row 0 = row 31 = 250) and other indices darken monotonically down to row 31.
std::string makeTestCmpBytes()
{
    std::string out(64u + 768u + 64u * 256u, '\0');
    out[0] = 'C'; out[1] = 'M'; out[2] = 'P'; out[3] = ' ';
    const std::uint32_t ver = 30u;
    std::memcpy(out.data() + 4, &ver, 4);
    for ( int i = 0; i < 256; ++i )
    {
        const std::size_t off = 64u + static_cast<std::size_t>(i) * 3u;
        if ( i == 250 )
        {
            out[off] = static_cast<char>(255);
            out[off + 1] = static_cast<char>(220);
            out[off + 2] = static_cast<char>(60);
        }
        else if ( i == 1 )
        {
            out[off] = static_cast<char>(248);
            out[off + 1] = static_cast<char>(0);
            out[off + 2] = static_cast<char>(0);
        }
        else if ( i == 2 )
        {
            out[off] = static_cast<char>(0);
            out[off + 1] = static_cast<char>(252);
            out[off + 2] = static_cast<char>(0);
        }
        else if ( i == 3 )
        {
            out[off] = static_cast<char>(0);
            out[off + 1] = static_cast<char>(0);
            out[off + 2] = static_cast<char>(248);
        }
        else
        {
            out[off] = static_cast<char>(i);
            out[off + 1] = static_cast<char>(i);
            out[off + 2] = static_cast<char>(i);
        }
    }
    for ( int row = 0; row < 64; ++row )
    {
        for ( int idx = 0; idx < 256; ++idx )
        {
            std::uint8_t mapped = static_cast<std::uint8_t>(idx);
            if ( idx != 250 && idx != 0 )
            {
                const int level = std::min(row, 63);
                mapped = static_cast<std::uint8_t>(std::max(1, (idx * level) / 63));
            }
            out[64u + 768u + static_cast<std::size_t>(row) * 256u + static_cast<std::size_t>(idx)] =
                static_cast<char>(mapped);
        }
    }
    return out;
}

std::string makeMinimalMat(const std::uint32_t w, const std::uint32_t h,
                           const bool is16Bit, const std::uint32_t alphaEn,
                           const std::vector<std::uint8_t>& pixelBytes)
{
    std::string out(76u + 40u + 24u + pixelBytes.size(), '\0');
    auto w32 = [&](const std::size_t off, const std::uint32_t v)
    {
        std::memcpy(out.data() + off, &v, 4);
    };
    out[0] = 'M'; out[1] = 'A'; out[2] = 'T'; out[3] = ' ';
    w32(4, 0x32u);
    w32(8, 2u); // texture
    w32(12, 1u);
    w32(16, 1u);
    // ColorInfo at offset 20 (56 bytes)
    w32(20, is16Bit ? 1u : 0u);
    w32(24, is16Bit ? 16u : 8u);
    if ( is16Bit )
    {
        w32(28, 5u); w32(32, 6u); w32(36, 5u);
        w32(40, 11u); w32(44, 5u); w32(48, 0u);
        w32(52, 3u); w32(56, 2u); w32(60, 3u);
    }
    // TexHeader at offset 76 (40 bytes)
    w32(76 + 0, 8u);
    w32(76 + 4, 0u);
    w32(76 + 36, 0u);
    // TexData header at offset 116 (24 bytes)
    w32(116 + 0, w);
    w32(116 + 4, h);
    w32(116 + 8, alphaEn);
    w32(116 + 20, 1u); // mipmaps
    std::memcpy(out.data() + 140u, pixelBytes.data(), pixelBytes.size());
    return out;
}

sed::Level makeModernGfxTestLevel()
{
    sed::Level level{};
    level.kind = sed::ProjectType::JKDF2;
    level.header.version = 1;
    level.header.gravity = 4.0;
    level.header.gouraudDistance = 2.0;
    level.masterCMP = "dflt.cmp";
    level.uvCoordinateSpace = sed::UvCoordinateSpace::TexturePixels;

    const auto cube = sed::level::makeSectorPrimitiveShape(level.kind, sed::level::SectorPrimitive::Cube);
    (void)sed::level::levelCreateSectorFromShapeBox(level, cube, { -4.0, -4.0, 0.0 }, { 4.0, 4.0, 4.0 });
    (void)sed::level::levelCreateSectorFromShapeBox(level, cube, { -4.0, 4.0, -3.0 }, { 4.0, 12.0, 0.0 });

    level.sectors[0].colormap = "dflt.cmp";
    level.sectors[0].ambient = sed::ColorF{ 0.35f, 0.35f, 0.35f, 1.0f };
    for ( auto& s : level.sectors[0].surfaces )
    {
        s.material = "stone_wall.mat";
        s.geo = 4;
        s.light = 3;
        s.tex = 1;
        // Mark the top face (z ≈ 4) as ceiling sky.
        bool isTop = !s.vertices.empty();
        for ( const int vi : s.vertices )
        {
            if ( level.sectors[0].vertices[static_cast<std::size_t>(vi)].z < 3.5 )
            {
                isTop = false;
                break;
            }
        }
        if ( isTop )
        {
            s.surfaceFlags |= sed::SF_SkyCeiling;
            s.material = "sky_clouds.mat";
        }
    }
    // Add one misleadingly named MAT to trigger std3D_sceneInferPbrDefaults audit warning.
    if ( !level.sectors[0].surfaces.empty() )
    {
        level.sectors[0].surfaces[0].material = "metal_brick_trim.mat";
    }

    level.sectors[1].colormap = "dflt.cmp";
    level.sectors[1].flags |= sed::SECF_Underwater;
    level.sectors[1].ambient = sed::ColorF{ 0.25f, 0.35f, 0.4f, 1.0f };
    for ( auto& s : level.sectors[1].surfaces )
    {
        s.material = "water_pool.mat";
        s.geo = 4;
        s.light = 3;
        s.tex = 1;
    }

    sed::SedLight light{};
    light.position = { 0.0, 0.0, 2.0 };
    light.intensity = 1.0;
    light.range = 6.0;
    level.lights.push_back(light);

    return level;
}

void testFogAuthorCommands(const fs::path& root, const fs::path& levelPath)
{
    const fs::path fogOut = root / "misc" / "fog.json";
    const fs::path reqScaffold = root / "fog-scaffold-req.json";
    {
        Json r = Json::makeObject();
        r.set("schemaVersion", Json::makeNumber(1));
        r.set("action", Json::makeString("scaffold"));
        r.set("levelPath", Json::makeString(levelPath.string()));
        r.set("preset", Json::makeString("canyon"));
        writeBytes(reqScaffold, sed_agent::toJsonString(r));
    }

    const Json scRes = sed_agent::runCommand("fog-author", { reqScaffold.string(), fogOut.string() });
    check(scRes.find("valid") && scRes.find("valid")->boolean, "fog-author scaffold returns valid=true");
    check(fs::is_regular_file(fogOut), "fog-author scaffold writes output fog.json");
    check(scRes.find("levels") && scRes.find("levels")->array.size() == 1u, "fog-author scaffold emits one level entry");
    if ( scRes.find("levels") && !scRes.find("levels")->array.empty() )
    {
        const Json& row = scRes.find("levels")->array.front();
        check(row.find("hasUnderwater") && row.find("hasUnderwater")->boolean,
            "fog-author scaffold auto-detects SECF_Underwater sector and populates underwater override");
        bool sawSky = false;
        if ( const Json* sm = row.find("skyMaterials") )
        {
            for ( const Json& s : sm->array )
            {
                if ( s.str == "sky_clouds.mat" ) sawSky = true;
            }
        }
        check(sawSky, "fog-author scaffold auto-detects CEILING_SKY skyMaterials");
    }

    // Create-only protection
    check(runExpectExit("fog-author", { reqScaffold.string(), fogOut.string() }) == sed_agent::kExitRefusal,
        "fog-author refuses to overwrite existing output fog.json");

    // Validate written fog.json against level
    const fs::path reqVal = root / "fog-val-req.json";
    {
        Json r = Json::makeObject();
        r.set("action", Json::makeString("validate"));
        r.set("fogPath", Json::makeString(fogOut.string()));
        r.set("levelPath", Json::makeString(levelPath.string()));
        writeBytes(reqVal, sed_agent::toJsonString(r));
    }
    const Json valRes = sed_agent::runCommand("fog-author", { reqVal.string() });
    check(valRes.find("valid") && valRes.find("valid")->boolean, "fog-author validates scaffolded fog.json against level");

    // Evaluate with ordered overrides (underwater + sky vs normal distance)
    const fs::path reqEval = root / "fog-eval-req.json";
    {
        Json r = Json::makeObject();
        r.set("action", Json::makeString("evaluate"));
        r.set("fogPath", Json::makeString(fogOut.string()));
        r.set("levelKey", Json::makeString(levelPath.filename().string()));
        Json ev = Json::makeObject();
        ev.set("sector", Json::makeNumber(1));
        ev.set("underwater", Json::makeBool(true));
        ev.set("cameraZ", Json::makeNumber(-1.0));
        ev.set("distance", Json::makeNumber(12.0));
        ev.set("surfaceClass", Json::makeString("normal"));
        r.set("evaluate", std::move(ev));
        writeBytes(reqEval, sed_agent::toJsonString(r));
    }
    const Json evalRes = sed_agent::runCommand("fog-author", { reqEval.string() });
    check(evalRes.find("evaluated") != nullptr, "fog-author evaluate returns evaluated object");
    if ( const Json* ev = evalRes.find("evaluated") )
    {
        const Json* ff = ev->find("fogFactor");
        check(ff && ff->number > 0.1 && ff->number <= 1.0, "fog-author evaluate computes nonzero underwater fogFactor");
    }

    // Invalid sector override against level produces valid=false and refuses output write
    const fs::path reqBad = root / "fog-bad-req.json";
    {
        Json r = Json::makeObject();
        r.set("action", Json::makeString("validate"));
        r.set("levelPath", Json::makeString(levelPath.string()));
        r.set("fogText", Json::makeString(
            R"({"schemaVersion":1,"levels":{"test_modern.jkl":{"enabled":true,"mode":"linear","start":1,"end":10,"sectors":{"99":{"density":2}}}}})"));
        writeBytes(reqBad, sed_agent::toJsonString(r));
    }
    const Json badRes = sed_agent::runCommand("fog-author", { reqBad.string() });
    check(badRes.find("valid") && !badRes.find("valid")->boolean,
        "fog-author catches out-of-range sector override against level");
    check(runExpectExit("fog-author", { reqBad.string(), (root / "should-not-exist.json").string() })
            == sed_agent::kExitRefusal,
        "fog-author refuses to write output when validation errors exist");

    // Scaffolding, validating, evaluating, and snapshotting from a .sed project strips .sed -> canonical .jkl key
    const fs::path sedLevelPath = root / "my_arena.sed";
    {
        const auto lvl = makeModernGfxTestLevel();
        const auto bytes = sed::assets::saveToSedBytes(lvl);
        writeBytes(sedLevelPath, std::string(reinterpret_cast<const char*>(bytes.data()), bytes.size()));
    }
    const fs::path reqSedScaff = root / "fog-sed-scaff.json";
    {
        Json r = Json::makeObject();
        r.set("action", Json::makeString("scaffold"));
        r.set("levelPath", Json::makeString(sedLevelPath.string()));
        writeBytes(reqSedScaff, sed_agent::toJsonString(r));
    }
    const Json sedScaffRes = sed_agent::runCommand("fog-author", { reqSedScaff.string() });
    check(sedScaffRes.find("levels") && sedScaffRes.find("levels")->array.size() == 1u
            && sedScaffRes.find("levels")->array[0].find("levelKey")->str == "my_arena.jkl",
        "fog-author scaffold strips .sed extension and writes canonical my_arena.jkl key");

    const fs::path multiFog = root / "multi-fog.json";
    writeBytes(multiFog,
        R"({"schemaVersion":1,"levels":{"other_map.jkl":{"enabled":true,"mode":"linear","start":1,"end":10},"my_arena.jkl":{"enabled":true,"mode":"exp2","color":[0.2,0.5,0.9],"density":0.3,"maxOpacity":0.8}}})");
    const fs::path reqSedEval = root / "fog-sed-eval.json";
    {
        Json r = Json::makeObject();
        r.set("action", Json::makeString("evaluate"));
        r.set("fogPath", Json::makeString(multiFog.string()));
        r.set("levelPath", Json::makeString(sedLevelPath.string()));
        writeBytes(reqSedEval, sed_agent::toJsonString(r));
    }
    const Json sedEvalRes = sed_agent::runCommand("fog-author", { reqSedEval.string() });
    check(sedEvalRes.find("evaluated") && sedEvalRes.find("evaluated")->find("levelKey")->str == "my_arena.jkl"
            && sedEvalRes.find("evaluated")->find("profile")->find("mode")->str == "exp2",
        "fog-author evaluate from .sed resolves my_arena.jkl in multi-level fog.json");

    const fs::path sedSnapPng = root / "sed-snap-fog.png";
    const fs::path sedSnapReq = root / "sed-snap-fog.req.json";
    writeBytes(sedSnapReq,
        R"({"width":64,"height":64,"camera":{"position":[0,-3.2,2.0],"target":[0,3.8,2.0]},"fullbright":true,"fogJson":")"
        + multiFog.generic_string() + "\"}");
    const Json sedSnapRes = sed_agent::runCommand("snapshot",
        { sedLevelPath.string(), sedSnapReq.string(), sedSnapPng.string() });
    check(sedSnapRes.find("fogLevelKey") && sedSnapRes.find("fogLevelKey")->str == "my_arena.jkl"
            && sedSnapRes.find("fogMode") && sedSnapRes.find("fogMode")->str == "exp2",
        "snapshot from .sed resolves my_arena.jkl in multi-level fog.json");
}

// Files as hand edits and other tools leave them. Every expected value was read out of the engine's own fog reader,
// sithFog.cpp of OpenJKDF2-MotS-Fixes, so fog-author must give the same.
void testFogAuthorReadsLikeTheEngine(const fs::path& root, const fs::path& levelPath)
{
    const auto file = [](const std::string& levels)
    {
        return R"({"schemaVersion":1,"levels":{)" + levels + "}}";
    };
    const auto withSectors = [&](const std::string& sectors)
    {
        return file(R"("test_modern.jkl":{"mode":"linear","start":1,"end":40,"sectors":{)" + sectors + "}}");
    };
    const std::string lowerName = R"("test_modern.jkl":{"mode":"linear","start":1,"end":11})";
    const std::string mixedName = R"("Test_Modern.JKL":{"mode":"linear","start":1,"end":12})";
    struct Case
    {
        const char* about;
        std::string text;
        int sector;
        double start;
        double end;
    };
    const std::vector<Case> cases{
        { "overlapping ranges apply in the text order of their keys", withSectors(R"("6-18":{"end":18},"10-22":{"end":22})"),
            12, 1.0, 18.0 },
        { "overlapping ranges do not depend on their order in the file",
            withSectors(R"("10-22":{"end":22},"6-18":{"end":18})"), 12, 1.0, 18.0 },
        { "a byte order mark is read over", "\xEF\xBB\xBF" + withSectors(""), 0, 1.0, 40.0 },
        { "of a member written twice the last one counts",
            file(R"("test_modern.jkl":{"mode":"linear","start":1,"end":9,"end":15})"), 0, 1.0, 15.0 },
        { "of two names for one level the last in text order counts", file(lowerName + "," + mixedName), 0, 1.0, 11.0 },
        { "two names for one level do not depend on their order in the file", file(mixedName + "," + lowerName), 0, 1.0,
            11.0 },
        { "a sector key may have a plus sign", withSectors(R"("+4":{"end":14})"), 4, 1.0, 14.0 },
        { "a sector range may hold spaces before its numbers", withSectors(R"(" 4- 9":{"end":19})"), 7, 1.0, 19.0 },
        { "of two keys for one sector only the last in text order applies",
            withSectors(R"("04":{"end":14},"4":{"start":3})"), 4, 3.0, 40.0 },
        { "two keys for one sector do not depend on their order in the file",
            withSectors(R"("4":{"start":3},"04":{"end":14})"), 4, 3.0, 40.0 },
    };
    const fs::path fogPath = root / "engine-rules-fog.json";
    const fs::path request = root / "engine-rules-req.json";
    for ( const Case& item : cases )
    {
        writeBytes(fogPath, item.text);
        Json r = Json::makeObject();
        r.set("action", Json::makeString("evaluate"));
        r.set("fogPath", Json::makeString(fogPath.string()));
        r.set("levelKey", Json::makeString("test_modern.jkl"));
        Json ev = Json::makeObject();
        ev.set("sector", Json::makeNumber(item.sector));
        r.set("evaluate", std::move(ev));
        writeBytes(request, sed_agent::toJsonString(r));
        const Json res = sed_agent::runCommand("fog-author", { request.string() });
        const Json* evaluated = res.find("evaluated");
        const Json* profile = evaluated ? evaluated->find("profile") : nullptr;
        const Json* start = profile ? profile->find("start") : nullptr;
        const Json* end = profile ? profile->find("end") : nullptr;
        check(start && end && std::fabs(start->number - item.start) < 1e-4 && std::fabs(end->number - item.end) < 1e-4,
            std::string("fog-author evaluate: ") + item.about);
    }

    // The preview reads the file by the same rules.
    const auto preview = [&](const std::string& name, const std::string& fog)
    {
        const fs::path png = root / (name + ".png");
        const fs::path req = root / (name + ".req.json");
        const fs::path json = root / (name + ".fog.json");
        writeBytes(json, fog);
        writeBytes(req,
            R"({"width":64,"height":64,"camera":{"position":[0,-3.2,2.0],"target":[0,3.8,2.0]},"fullbright":true,)"
            R"("fogSector":12,"fogUnderwater":false,"fogJson":)"
                + sed_agent::toJsonString(Json::makeString(json.string())) + "}");
        (void)sed_agent::runCommand("snapshot", { levelPath.string(), req.string(), png.string() });
        return readBytes(png);
    };
    const std::string wins = preview("engine-rules-wins", withSectors(R"("6-18":{"color":[255,0,0],"end":3})"));
    const std::string loses = preview("engine-rules-loses", withSectors(R"("10-22":{"color":[0,0,255],"end":6})"));
    const std::string both = preview("engine-rules-both",
        withSectors(R"("6-18":{"color":[255,0,0],"end":3},"10-22":{"color":[0,0,255],"end":6})"));
    check(wins != loses && both == wins, "snapshot fog of overlapping ranges is the one the engine draws");
}

void testFogAuthorRequestsAndNames(const fs::path& root, const fs::path& levelPath)
{
    const auto run = [&](const std::string& request)
    {
        const fs::path path = root / "fog-names-req.json";
        writeBytes(path, request);
        return path.string();
    };
    const auto text = [](const std::string& value) { return sed_agent::toJsonString(Json::makeString(value)); };
    const std::string level = R"("levelPath":)" + text(levelPath.string());

    // The limits of the request's schema hold: a value the engine would clamp is refused, not changed.
    for ( const char* base : { R"({"end":20000})", R"({"density":-1})", R"({"color":[300,0,0]})", R"({"color":[0.1,0.2]})",
              R"({"mode":"thick"})", R"({"enabled":1})", R"({"fogEnd":5})", R"([5])" } )
    {
        check(runExpectExit("fog-author", { run(R"({"action":"scaffold",)" + level + R"(,"base":)" + base + "}") })
                == sed_agent::kExitUsage,
            std::string("fog-author scaffold refuses base ") + base);
    }
    const Json scaffold = sed_agent::runCommand("fog-author",
        { run(R"({"action":"scaffold",)" + level + R"(,"base":{"end":12.5,"color":[51,102,153]}})") });
    const Json* rows = scaffold.find("levels");
    const Json* base = rows && rows->array.size() == 1u ? rows->array[0].find("base") : nullptr;
    check(base && base->find("end")->number == 12.5 && base->find("color")->array[1].number == 0.4,
        "fog-author scaffold keeps base fields and reports them as written");
    check(scaffold.find("fogJson") && scaffold.find("fogJson")->str.find("\"end\": 12.5") != std::string::npos,
        "fog-author scaffold returns the text it would write");

    // The engine finds fog by the level's own file name, so an entry under another name leaves the level clear.
    const auto codes = [&](const std::string& levels)
    {
        const Json res = sed_agent::runCommand("fog-author",
            { run(R"({"action":"validate",)" + level + R"(,"fogText":)" + text(R"({"schemaVersion":1,"levels":{)" + levels + "}}")
                + "}") });
        std::string out{};
        for ( const Json& row : res.find("diagnostics")->array )
        {
            out += row.find("code")->str + ' ';
        }
        return out;
    };
    const std::string other = R"("other.jkl":{"start":1,"end":10,"sectors":{"99":{"end":5}}})";
    const std::string single = codes(other);
    check(single.find("fogNoEntryForLevel") != std::string::npos && single.find("fogSectorMissing") != std::string::npos,
        "fog-author validate says that a single entry is for another level, and checks it all the same");
    check(codes(other + R"(,"third.jkl":{})").find("fogNoEntryForLevel") != std::string::npos,
        "fog-author validate says that no entry is for the level");
    check(codes(R"("test_modern.jkl":{"start":1,"end":10})").find("fogNoEntryForLevel") == std::string::npos,
        "fog-author validate finds the level's own entry");

    // Numbers no level or camera can have are refused before they are used.
    for ( const char* evaluate : { R"({"sector":3000000000})", R"({"cameraZ":1e300})", R"({"distance":1e300})",
              R"({"distance":-1})", R"({"surfaceClass":"glass"})" } )
    {
        check(runExpectExit("fog-author", { run(R"({"action":"evaluate","fogText":)"
                  + text(R"({"schemaVersion":1,"levels":{"a.jkl":{}}})") + R"(,"evaluate":)" + evaluate + "}") })
                == sed_agent::kExitUsage,
            std::string("fog-author refuses evaluate ") + evaluate);
    }
    const fs::path farRequest = root / "fog-far-sector.req.json";
    writeBytes(farRequest,
        R"({"width":64,"height":64,"camera":{"position":[0,-3.2,2.0],"target":[0,3.8,2.0]},"fogSector":3000000000,)"
        R"("fogJson":{"schemaVersion":1,"levels":{"a.jkl":{}}}})");
    check(runExpectExit("snapshot", { levelPath.string(), farRequest.string(), (root / "fog-far-sector.png").string() })
            == sed_agent::kExitUsage,
        "snapshot refuses a fogSector no level can have");

    // Editor project extensions normalize cleanly to canonical .jkl level keys.
    for ( const auto& [name, key] : { std::pair{ "jkl/My_Arena.SED", "my_arena.jkl" },
              std::pair{ "C:\\levels\\Map02.JED", "map02.jkl" }, std::pair{ "sub/old.ned", "old.jkl" },
              std::pair{ "01narshadda.jkl", "01narshadda.jkl" }, std::pair{ "bare_map", "bare_map.jkl" },
              std::pair{ "ctf_v1.2", "ctf_v1.2.jkl" }, std::pair{ "ctf_v1.2.sed", "ctf_v1.2.jkl" } } )
    {
        const Json res = sed_agent::runCommand("fog-author",
            { run(R"({"action":"scaffold",)" + level + R"(,"levelKey":)" + text(name) + "}") });
        check(res.find("levels")->array.size() == 1u && res.find("levels")->array[0].find("levelKey")->str == key,
            std::string("fog-author reads the level name ") + name + " as " + key);
    }
    check(runExpectExit("fog-author", { run(R"({"action":"scaffold",)" + level + R"(,"levelKey":"jkl/"})") })
            == sed_agent::kExitUsage,
        "fog-author refuses a level key without a name");
}

void testJkgmPbrCommands(const fs::path& root, const fs::path& levelPath)
{
    const fs::path cmpPath = root / "dflt.cmp";
    writeBytes(cmpPath, makeTestCmpBytes());

    // 1. Exact golden MD5 signatures (16-bit and 8-bit)
    const fs::path mat16 = root / "sig16.mat";
    {
        const std::vector<std::uint8_t> px{
            0x00, 0xF8, 0xE0, 0x07, 0x1F, 0x00, 0xFF, 0xFF
        };
        writeBytes(mat16, makeMinimalMat(2u, 2u, true, 0u, px));
    }
    const fs::path reqSig16 = root / "jkgm-sig16.json";
    {
        Json r = Json::makeObject();
        r.set("action", Json::makeString("signature"));
        r.set("matPath", Json::makeString(mat16.string()));
        writeBytes(reqSig16, sed_agent::toJsonString(r));
    }
    const Json sig16Res = sed_agent::runCommand("jkgm-pbr", { reqSig16.string() });
    check(sig16Res.find("signatures") && sig16Res.find("signatures")->array.size() == 1u
            && sig16Res.find("signatures")->array[0].find("md5")->str == "5c704567db2cb1883f223e860a687863",
        "jkgm-pbr signature matches exact 16-bit jkgm.cpp golden MD5");

    const fs::path mat8 = root / "sig8.mat";
    writeBytes(mat8, makeMinimalMat(2u, 2u, false, 0u, { 0u, 1u, 2u, 3u }));
    const fs::path reqSig8 = root / "jkgm-sig8.json";
    {
        Json r = Json::makeObject();
        r.set("action", Json::makeString("signature"));
        r.set("matPath", Json::makeString(mat8.string()));
        r.set("cmpPath", Json::makeString(cmpPath.string()));
        writeBytes(reqSig8, sed_agent::toJsonString(r));
    }
    const Json sig8Res = sed_agent::runCommand("jkgm-pbr", { reqSig8.string() });
    check(sig8Res.find("signatures") && sig8Res.find("signatures")->array.size() == 1u
            && sig8Res.find("signatures")->array[0].find("md5")->str == "7565a2c9cf3e2363853bf227dd9e0d6b",
        "jkgm-pbr signature matches exact 8-bit jkgm.cpp golden MD5");

    // 2. Scaffold 8-bit MAT with fullbright row-0 emissive pixels -> PBR PNG pack
    const fs::path panelMat = root / "panel_glow.mat";
    {
        std::vector<std::uint8_t> px(16u * 16u, 80u);
        for ( std::size_t y = 4u; y < 12u; ++y )
        {
            for ( std::size_t x = 4u; x < 12u; ++x )
            {
                px[y * 16u + x] = 250u; // fullbright emissive lamp center
            }
        }
        writeBytes(panelMat, makeMinimalMat(16u, 16u, false, 0u, px));
    }
    const fs::path packDir = root / "jkgm_pack";
    const fs::path reqScaff = root / "jkgm-scaff.json";
    {
        Json r = Json::makeObject();
        r.set("action", Json::makeString("scaffold"));
        r.set("matPath", Json::makeString(panelMat.string()));
        r.set("cmpPath", Json::makeString(cmpPath.string()));
        r.set("matName", Json::makeString("mat/panel_glow.mat"));
        Json ef = Json::makeArray();
        ef.array = { Json::makeNumber(2.5), Json::makeNumber(2.0), Json::makeNumber(1.5) };
        r.set("emissiveFactor", std::move(ef));
        writeBytes(reqScaff, sed_agent::toJsonString(r));
    }
    const Json scaffRes = sed_agent::runCommand("jkgm-pbr", { reqScaff.string(), packDir.string() });
    check(scaffRes.find("written") && scaffRes.find("written")->boolean, "jkgm-pbr scaffold writes PBR pack files");
    check(scaffRes.find("hasEmissiveMap") && scaffRes.find("hasEmissiveMap")->boolean,
        "jkgm-pbr scaffold extracts row-0 fullbright emissive PNG");
    check(scaffRes.find("fullbrightTexelCount") && scaffRes.find("fullbrightTexelCount")->number == 64.0,
        "jkgm-pbr scaffold counts 64 fullbright texels");
    check(scaffRes.find("normalAudit") && scaffRes.find("normalAudit")->find("valid")->boolean
            && !scaffRes.find("normalAudit")->find("likelyDirectXMinusY")->boolean,
        "jkgm-pbr scaffold produces OpenGL +Y tangent-space normal map");
    check(fs::is_regular_file(packDir / "metadata.json")
            && fs::is_regular_file(packDir / "textures" / "panel_glow_albedo.png")
            && fs::is_regular_file(packDir / "textures" / "panel_glow_emissive.png")
            && fs::is_regular_file(packDir / "textures" / "panel_glow_normal.png")
            && fs::is_regular_file(packDir / "textures" / "panel_glow_roughness.png"),
        "jkgm-pbr scaffold emits metadata.json plus albedo, emissive, normal, and roughness PNGs");

    // Create-only protection
    check(runExpectExit("jkgm-pbr", { reqScaff.string(), packDir.string() }) == sed_agent::kExitRefusal,
        "jkgm-pbr scaffold refuses to overwrite existing files in packDir");

    // Path traversal / absolute subdir / unsafe stem are rejected before any file write
    const fs::path escapeDir = root / "must_stay_empty";
    for ( const auto& [desc, badFields] : std::vector<std::pair<std::string, std::string>>{
              { "absolute textureSubdir", R"("textureSubdir":")" + escapeDir.generic_string() + "\"" },
              { "backslash root textureSubdir", R"("textureSubdir":"\\escaped")" },
              { "drive-prefixed textureSubdir", R"("textureSubdir":"C:\\escaped")" },
              { "traversal stem", R"("stem":"../../../escaped")" },
              { "separator stem", R"("stem":"sub/name")" },
              { "dotdot stem", R"("stem":"..")" },
          } )
    {
        const fs::path reqBad = root / "jkgm-bad-path.json";
        writeBytes(reqBad,
            R"({"action":"scaffold","matPath":")" + panelMat.generic_string()
            + R"(","cmpPath":")" + cmpPath.generic_string() + R"(",)" + badFields + "}");
        check(runExpectExit("jkgm-pbr", { reqBad.string(), (root / "sandbox_out").string() })
                == sed_agent::kExitUsage,
            "jkgm-pbr scaffold rejects " + desc);
    }
    check(!fs::exists(escapeDir), "rejected absolute textureSubdir wrote zero files outside outputDir");

    // Non-scaffold actions refuse unexpected output-dir argument
    check(runExpectExit("jkgm-pbr", { reqSig16.string(), (root / "unused_out").string() }) == sed_agent::kExitUsage,
        "jkgm-pbr signature refuses unexpected output directory argument");

    // 3. Validate written pack (metadata + PNGs + OpenGL +Y normal check)
    const fs::path reqVal = root / "jkgm-val.json";
    {
        Json r = Json::makeObject();
        r.set("action", Json::makeString("validate"));
        r.set("metadataPath", Json::makeString((packDir / "metadata.json").string()));
        writeBytes(reqVal, sed_agent::toJsonString(r));
    }
    const Json valRes = sed_agent::runCommand("jkgm-pbr", { reqVal.string() });
    check(valRes.find("valid") && valRes.find("valid")->boolean, "jkgm-pbr validate accepts scaffolded pack");
    check(valRes.find("normalAudits") && valRes.find("normalAudits")->array.size() == 1u,
        "jkgm-pbr validate audits referenced normal_map PNGs");
    check(runExpectExit("jkgm-pbr", { reqVal.string(), (root / "unused_val_out").string() }) == sed_agent::kExitUsage,
        "jkgm-pbr validate refuses unexpected output directory argument");

    // Validate rejects uppercase MD5 signatures (jkgm.cpp matches case-sensitively in lowercase)
    const fs::path reqUpperSig = root / "jkgm-upper-sig.json";
    {
        Json r = Json::makeObject();
        r.set("action", Json::makeString("validate"));
        r.set("metadataText", Json::makeString(
            R"({"materials":[{"albedo_map":"textures/a.png","replaces_signatures":["5E482BAE680DE877885BD818A497CB76"]}]})"));
        writeBytes(reqUpperSig, sed_agent::toJsonString(r));
    }
    const Json upperRes = sed_agent::runCommand("jkgm-pbr", { reqUpperSig.string() });
    check(upperRes.find("valid") && !upperRes.find("valid")->boolean,
        "jkgm-pbr validate rejects uppercase replaces_signatures MD5");

    // Validate rejects non-unit tangent normal map (128,128,180) with consistent top-level valid=false
    const fs::path badNormDir = root / "bad_norm_pack";
    {
        std::vector<std::uint8_t> nonUnitRgba(8u * 8u * 4u, 255u);
        for ( std::size_t i = 0u; i < 64u; ++i )
        {
            nonUnitRgba[i * 4u + 0u] = 128u;
            nonUnitRgba[i * 4u + 1u] = 128u;
            nonUnitRgba[i * 4u + 2u] = 180u;
        }
        writeVec(badNormDir / "textures" / "a.png", sed::render::encodePngRgba8(8, 8, nonUnitRgba));
        writeVec(badNormDir / "textures" / "n.png", sed::render::encodePngRgba8(8, 8, nonUnitRgba));
        writeBytes(badNormDir / "metadata.json",
            R"({"materials":[{"albedo_map":"textures/a.png","normal_map":"textures/n.png","replaces":[{"name":"mat/a.mat","cel":0}]}]})");
    }
    const fs::path reqBadNorm = root / "jkgm-bad-norm.json";
    {
        Json r = Json::makeObject();
        r.set("action", Json::makeString("validate"));
        r.set("metadataPath", Json::makeString((badNormDir / "metadata.json").string()));
        writeBytes(reqBadNorm, sed_agent::toJsonString(r));
    }
    const Json badNormRes = sed_agent::runCommand("jkgm-pbr", { reqBadNorm.string() });
    check(badNormRes.find("valid") && !badNormRes.find("valid")->boolean
            && badNormRes.find("normalAudits") && !badNormRes.find("normalAudits")->array.empty()
            && !badNormRes.find("normalAudits")->array[0].find("valid")->boolean,
        "jkgm-pbr validate sets top-level valid=false consistently when normal_map fails unit-length audit");

    // Validate rejects "replace" typo root key
    const fs::path reqTypo = root / "jkgm-typo.json";
    {
        Json r = Json::makeObject();
        r.set("action", Json::makeString("validate"));
        r.set("metadataText", Json::makeString(R"({"replace":[{"albedo_map":"textures/a.png"}]})"));
        writeBytes(reqTypo, sed_agent::toJsonString(r));
    }
    const Json typoRes = sed_agent::runCommand("jkgm-pbr", { reqTypo.string() });
    check(typoRes.find("valid") && !typoRes.find("valid")->boolean, "jkgm-pbr validate rejects root 'replace' typo");

    // 4. Audit level against std3D_sceneInferPbrDefaults, Vulkan RT atlas, sky-sun gating, and light caps
    const fs::path reqAudit = root / "jkgm-audit.json";
    {
        Json r = Json::makeObject();
        r.set("action", Json::makeString("audit-level"));
        r.set("levelPath", Json::makeString(levelPath.string()));
        writeBytes(reqAudit, sed_agent::toJsonString(r));
    }
    check(runExpectExit("jkgm-pbr", { reqAudit.string(), (root / "unused_audit_out").string() }) == sed_agent::kExitUsage,
        "jkgm-pbr audit-level refuses unexpected output directory argument");
    const Json auditRes = sed_agent::runCommand("jkgm-pbr", { reqAudit.string() });
    check(auditRes.find("misleadingMaterialCount") && auditRes.find("misleadingMaterialCount")->number >= 1.0,
        "jkgm-pbr audit-level flags misleading MAT name ('metal_brick_trim.mat')");
    check(auditRes.find("atlasBudget") && auditRes.find("atlasBudget")->find("maxTiles")->number == 1024.0,
        "jkgm-pbr audit-level reports Vulkan RT 1024 tile atlas budget");
    check(auditRes.find("skySunGating") && auditRes.find("skySunGating")->find("outdoorSkySectors")->number == 1.0,
        "jkgm-pbr audit-level reports outdoor CEILING_SKY sun gating");
    check(auditRes.find("lightBudget") && auditRes.find("lightBudget")->find("rtMaxShadowLights")->number == 16.0
            && auditRes.find("lightBudget")->find("glMaxPointLights")->number == 64.0,
        "jkgm-pbr audit-level reports 16 RT shadow and 64 GL light caps");
}

void testMatCreateArgb1555AndHiRes(const fs::path& root)
{
    // 1. ARGB1555 cutout with alphaThreshold & guardEdges
    sed::assets::RgbaImage img{ 16, 16, std::vector<std::uint8_t>(16u * 16u * 4u, 0u) };
    for ( int y = 0; y < 16; ++y )
    {
        for ( int x = 0; x < 16; ++x )
        {
            const std::size_t idx = static_cast<std::size_t>(y * 16 + x) * 4u;
            img.rgba[idx] = 200u;
            img.rgba[idx + 1] = 160u;
            img.rgba[idx + 2] = 120u;
            // Center band alpha 150 (opaque at default 128, transparent at 200), core 255.
            img.rgba[idx + 3] = (x >= 4 && x < 12 && y >= 4 && y < 12) ? 255u
                : (x >= 2 && x < 14 && y >= 2 && y < 14) ? 150u : 255u;
        }
    }
    const fs::path cutoutPng = root / "grate.png";
    writeVec(cutoutPng, sed::render::encodePngRgba8(img.width, img.height, img.rgba));

    const fs::path matOut = root / "grate.mat";
    const fs::path reqCutout = root / "mat-argb1555.json";
    writeBytes(reqCutout,
        R"({"schemaVersion":1,"format":"argb1555","mipmaps":2,"alphaThreshold":200,"guardEdges":["top","bottom"],"cels":[)"
        + boundFileJson(cutoutPng) + "]}");

    const Json res = sed_agent::runCommand("mat-create", { reqCutout.string(), matOut.string() });
    check(res.find("format") && res.find("format")->str == "argb1555", "mat-create reports argb1555 format");
    check(res.find("bitsPerPixel") && res.find("bitsPerPixel")->number == 16.0, "mat-create argb1555 reports 16 bpp");
    check(res.find("colorKey") && res.find("colorKey")->boolean, "mat-create argb1555 reports colorKey=true");
    check(res.find("transparentTexels") && res.find("transparentTexels")->number > 0.0,
        "mat-create argb1555 counts transparent texels");
    check(fs::is_regular_file(matOut), "mat-create argb1555 writes MAT file");
    if ( fs::is_regular_file(matOut) )
    {
        const std::string raw = readBytes(matOut);
        std::vector<std::byte> bytes(raw.size());
        std::memcpy(bytes.data(), raw.data(), raw.size());
        const auto parsed = sed::assets::MatFile::parse(std::move(bytes));
        check(parsed.isTrueColor() && parsed.bitsPerPixel() == 16 && parsed.colorInfo().alphaBPP == 1
                && parsed.hasColorKey(),
            "mat-create argb1555 MAT parses back as 16-bit ARGB1555 with 1-bit alpha");
        const auto decoded = parsed.decodeCelRgba8(0);
        // Top row must be cleared by guardEdges=["top","bottom"].
        check(decoded.rgba[3] == 0u && decoded.rgba[(15u * 16u) * 4u + 3u] == 0u,
            "mat-create argb1555 guardEdges clears top and bottom borders");
        // Center pixel (8,8) is opaque.
        check(decoded.rgba[(8u * 16u + 8u) * 4u + 3u] == 255u, "mat-create argb1555 preserves opaque core");
        // Ring pixel (2,2) had alpha 150 < alphaThreshold 200 -> transparent.
        check(decoded.rgba[(2u * 16u + 2u) * 4u + 3u] == 0u, "mat-create argb1555 honors alphaThreshold=200");
    }

    // Refuse palette-only / rgb565-only options on argb1555
    for ( const char* badField : { R"("palette":{})", R"("dither":true)", R"("neutralGreys":true)" } )
    {
        const fs::path badReq = root / "mat-bad-argb.json";
        writeBytes(badReq, std::string(R"({"format":"argb1555","cels":[{}],)") + badField + "}");
        check(runExpectExit("mat-create", { badReq.string(), (root / "bad.mat").string() }) == sed_agent::kExitUsage,
            std::string("mat-create argb1555 refuses ") + badField);
    }

    // 2. High-res 512x512 MAT defaults to 1 stored mip + 256-unit UV domain advisory
    const fs::path hiOut = root / "hires512.mat";
    const fs::path reqHi = root / "mat-hires.json";
    writeBytes(reqHi,
        R"({"schemaVersion":1,"format":"rgb565","mipmaps":4,"resize":[512,512],"cels":[)"
        + boundFileJson(cutoutPng) + "]}");
    const Json hiRes = sed_agent::runCommand("mat-create", { reqHi.string(), hiOut.string() });
    check(hiRes.find("width") && hiRes.find("width")->number == 512.0 && hiRes.find("mipmaps")->number == 1.0,
        "mat-create 512x512 defaults to 1 stored mip for std3D_GetValidDimension UV stability");
    check(hiRes.find("oversizedDimension") && hiRes.find("oversizedDimension")->boolean
            && hiRes.find("uvDomainAdvisory") != nullptr,
        "mat-create 512x512 reports oversizedDimension and uvDomainAdvisory");
    const Json* hiNote = hiRes.find("note");
    check(hiNote && hiNote->str.find("1.600 JKU in the original game") != std::string::npos
            && hiNote->str.find("0.800 JKU in OpenJKDF2, OpenJedaii and JKWeb") != std::string::npos,
        "mat-create says how much wall a 512 MAT covers in each engine");
    const fs::path usualOut = root / "usual256.mat";
    const fs::path reqUsual = root / "mat-usual.json";
    writeBytes(reqUsual, R"({"schemaVersion":1,"format":"rgb565","resize":[256,256],"cels":[)" + boundFileJson(cutoutPng) + "]}");
    const Json usual = sed_agent::runCommand("mat-create", { reqUsual.string(), usualOut.string() });
    check(usual.find("note") && usual.find("note")->str.ends_with("a 256-pixel-wide texture covers 0.800 JKU."),
        "a MAT up to 256 pixels covers the same wall everywhere");

    // Explicit opt-in allowOversizedMipChain retains requested mipmaps (4)
    const fs::path hiChainOut = root / "hires512_chain.mat";
    const fs::path reqHiChain = root / "mat-hires-chain.json";
    writeBytes(reqHiChain,
        R"({"schemaVersion":1,"format":"rgb565","mipmaps":4,"resize":[512,512],"allowOversizedMipChain":true,"cels":[)"
        + boundFileJson(cutoutPng) + "]}");
    const Json hiChainRes = sed_agent::runCommand("mat-create", { reqHiChain.string(), hiChainOut.string() });
    check(hiChainRes.find("mipmaps") && hiChainRes.find("mipmaps")->number == 4.0
            && hiChainRes.find("oversizedDimension")->boolean,
        "mat-create allowOversizedMipChain=true preserves 4 mips while keeping advisory");

    // 2048x2048 ceiling works end-to-end
    const fs::path hi2048Out = root / "hires2048.mat";
    const fs::path req2048 = root / "mat-2048.json";
    writeBytes(req2048,
        R"({"schemaVersion":1,"format":"argb1555","resize":[2048,2048],"cels":[)"
        + boundFileJson(cutoutPng) + "]}");
    const Json res2048 = sed_agent::runCommand("mat-create", { req2048.string(), hi2048Out.string() });
    check(res2048.find("width") && res2048.find("width")->number == 2048.0 && res2048.find("mipmaps")->number == 1.0,
        "mat-create admits 2048x2048 ARGB1555 with 1 stored mip");
}

void testSnapshotDepthFog(const fs::path& root, const fs::path& levelPath)
{
    const fs::path basePng = root / "snap-clear.png";
    const fs::path fogPng = root / "snap-fog.png";
    const fs::path fogFile = root / "snap-fog.json";
    writeBytes(fogFile,
        R"({"schemaVersion":1,"levels":{"test_modern.jkl":{"enabled":true,"mode":"linear","color":[0.95,0.1,0.1],"start":0.2,"end":3.5,"maxOpacity":0.95,"skyFogFactor":0.5}}})");

    const auto makeSnapReq = [&](const fs::path& outPng, const std::string& extra)
    {
        const fs::path reqPath = outPng.string() + ".req.json";
        writeBytes(reqPath,
            R"({"width":64,"height":64,"camera":{"position":[0,-3.2,2.0],"target":[0,3.8,2.0]},"fullbright":true)"
            + extra + "}");
        return reqPath;
    };

    const Json clearRes = sed_agent::runCommand("snapshot",
        { levelPath.string(), makeSnapReq(basePng, "").string(), basePng.string() });
    check(clearRes.find("fogApplied") == nullptr && fs::is_regular_file(basePng),
        "snapshot without fogJson produces baseline PNG without fog receipt");

    const Json fogRes = sed_agent::runCommand("snapshot",
        { levelPath.string(),
          makeSnapReq(fogPng, R"(,"fogJson":")" + fogFile.generic_string() + "\"").string(),
          fogPng.string() });
    check(fogRes.find("fogApplied") && fogRes.find("fogApplied")->boolean
            && fogRes.find("fogMode") && fogRes.find("fogMode")->str == "linear"
            && fs::is_regular_file(fogPng),
        "snapshot with fogJson file renders depth-fogged PNG and emits fog receipt");

    const fs::path inlineFogPng = root / "snap-fog-inline.png";
    const Json inlineRes = sed_agent::runCommand("snapshot",
        { levelPath.string(),
          makeSnapReq(inlineFogPng,
              R"(,"fogJson":{"schemaVersion":1,"levels":{"test_modern.jkl":{"enabled":true,"mode":"linear","color":[0.95,0.1,0.1],"start":0.2,"end":3.5,"maxOpacity":0.95,"skyFogFactor":0.5}}})").string(),
          inlineFogPng.string() });
    check(inlineRes.find("fogApplied") && inlineRes.find("fogApplied")->boolean
            && fs::is_regular_file(inlineFogPng)
            && readBytes(inlineFogPng) == readBytes(fogPng),
        "snapshot with inline fogJson object produces byte-identical depth-fogged PNG");

    if ( fs::is_regular_file(basePng) && fs::is_regular_file(fogPng) )
    {
        const auto dec = [](const fs::path& p)
        {
            const std::string raw = readBytes(p);
            return sed::assets::decodePng(std::as_bytes(std::span(raw.data(), raw.size())));
        };
        const auto a = dec(basePng);
        const auto b = dec(fogPng);
        double meanRedDelta = 0.0;
        const std::size_t pixels = static_cast<std::size_t>(a.width) * static_cast<std::size_t>(a.height);
        for ( std::size_t i = 0u; i < pixels; ++i )
        {
            const double ra = a.rgba[i * 4u];
            const double rb = b.rgba[i * 4u];
            const double ga = a.rgba[i * 4u + 1u];
            const double gb = b.rgba[i * 4u + 1u];
            meanRedDelta += (rb - gb) - (ra - ga);
        }
        meanRedDelta /= static_cast<double>(std::max<std::size_t>(1u, pixels));
        check(meanRedDelta > 40.0,
            "snapshot depth-fog pass measurably shifts distant pixels toward crimson fog color");
    }
}

// A slanted room's bounding box reaches over its neighbours. The fog must be that of the room the camera is in.
void testSnapshotFogUsesTheCameraSector(const fs::path& root)
{
    sed::Level level{};
    level.kind = sed::ProjectType::JKDF2;
    level.header.version = 1;
    level.masterCMP = "dflt.cmp";
    level.uvCoordinateSpace = sed::UvCoordinateSpace::TexturePixels;
    const auto cube = sed::level::makeSectorPrimitiveShape(level.kind, sed::level::SectorPrimitive::Cube);
    (void)sed::level::levelCreateSectorFromShapeBox(level, cube, { -4.0, -4.0, 0.0 }, { 4.0, 4.0, 4.0 });
    for ( auto& vertex : level.sectors[0].vertices )
    {
        vertex.x += vertex.y * 0.5;
    }
    for ( auto& surface : level.sectors[0].surfaces )
    {
        surface.normal = sed::level::surfaceCalcNormalNewell(level.sectors[0], surface);
    }
    (void)sed::level::levelCreateSectorFromShapeBox(level, cube, { 4.0, -4.0, 0.0 }, { 5.5, -2.5, 4.0 });
    const fs::path levelPath = root / "slanted.jkl";
    std::ostringstream text;
    sed::assets::saveToJKL(level, text);
    writeBytes(levelPath, text.str());

    const auto sectorAt = [&](const std::string& position)
    {
        const fs::path png = root / "slanted.png";
        const fs::path req = root / "slanted.req.json";
        fs::remove(png);
        writeBytes(req,
            R"({"width":64,"height":64,"camera":{"position":)" + position
                + R"(,"target":[0,0,2.0]},"fogJson":{"schemaVersion":1,"levels":{"slanted.jkl":{}}}})");
        const Json res = sed_agent::runCommand("snapshot", { levelPath.string(), req.string(), png.string() });
        return res.find("fogSector") ? res.find("fogSector")->number : -99.0;
    };
    check(sectorAt("[4.75,-3.25,2.0]") == 1.0, "snapshot fog is that of the small room beside a slanted one");
    check(sectorAt("[0.5,0.5,2.0]") == 0.0, "snapshot fog is that of the slanted room for a camera inside it");
    check(sectorAt("[-5.0,3.5,2.0]") == -1.0, "a camera outside every room gets the level's own fog");
}

void testSchemaDiscovery()
{
    for ( const char* topic : { "fog-author", "jkgm-pbr" } )
    {
        const Json s = sed_agent::runCommand("schema", { topic });
        check(s.find("$schema") && s.find("$schema")->str == "https://json-schema.org/draft/2020-12/schema",
            std::string("schema topic returns Draft 2020-12 schema: ") + topic);
    }
    const Json snapSchema = sed_agent::runCommand("schema", { "snapshot" });
    check(snapSchema.find("properties") && snapSchema.find("properties")->find("fogJson") != nullptr,
        "snapshot schema exposes fogJson option");
}

} // namespace

int main()
{
    const fs::path root = fs::temp_directory_path()
        / ("red-modern-gfx-cmd-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(root);
    try
    {
        const fs::path levelPath = root / "test_modern.jkl";
        {
            const auto level = makeModernGfxTestLevel();
            std::ostringstream oss;
            sed::assets::saveToJKL(level, oss);
            writeBytes(levelPath, oss.str());
        }
        testSchemaDiscovery();
        testFogAuthorCommands(root, levelPath);
        testFogAuthorReadsLikeTheEngine(root, levelPath);
        testFogAuthorRequestsAndNames(root, levelPath);
        testJkgmPbrCommands(root, levelPath);
        testMatCreateArgb1555AndHiRes(root);
        testSnapshotDepthFog(root, levelPath);
        testSnapshotFogUsesTheCameraSector(root);
    }
    catch ( const sed_agent::AgentError& err )
    {
        check(false, "unexpected AgentError: " + err.message);
    }
    catch ( const std::exception& ex )
    {
        check(false, std::string("unexpected exception: ") + ex.what());
    }
    std::error_code ignored;
    fs::remove_all(root, ignored);
    std::cout << "modern-gfx command failures=" << failures << '\n';
    return failures == 0 ? 0 : 1;
}
