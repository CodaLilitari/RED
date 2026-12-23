#include "sed/level/openjkdf2_verify.hpp"

#include "sed/float_chars.hpp"
#include "sed/level/geometry.hpp"
#include "sed/level/render_budget.hpp"
#include "sed/level/thing.hpp"
#include "sed/text.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iomanip>
#include <locale>
#include <map>
#include <numbers>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace sed::level
{
namespace
{

[[nodiscard]] std::string formatDoubleCompact(const double v)
{
    std::ostringstream oss;
    oss.imbue(std::locale::classic());
    const double clean = (std::abs(v) < 1e-12) ? 0.0 : v;
    oss << std::setprecision(9) << clean;
    return oss.str();
}

[[nodiscard]] std::string sanitizeShotStem(const std::string_view raw, const std::string_view fallback)
{
    std::string out;
    out.reserve(raw.size());
    for ( const char ch : raw )
    {
        if ( std::isalnum(static_cast<unsigned char>(ch)) )
        {
            out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
        }
        else if ( ch == '-' || ch == '_' || ch == ' ' )
        {
            if ( !out.empty() && out.back() != '-' )
            {
                out.push_back('-');
            }
        }
    }
    while ( !out.empty() && out.back() == '-' )
    {
        out.pop_back();
    }
    if ( out.empty() )
    {
        return std::string(fallback);
    }
    if ( out.size() > 36 )
    {
        out.resize(36);
    }
    return out;
}

[[nodiscard]] bool isActiveWalkplayer(const Level& level, const Thing& thing)
{
    if ( (thingFlags(level, thing) & TF_DISABLED) != 0 )
    {
        return false;
    }
    const std::string name = thing.templateName.empty() ? thing.name : thing.templateName;
    if ( sed::text::iequalsAscii(name, "walkplayer") || sed::text::istartsWithAscii(name, "walkplayer_") )
    {
        return true;
    }
    if ( const TplValue* typeVal = thingFindValue(level, thing, "type") )
    {
        return sed::text::iequalsAscii(sed::text::trimView(typeVal->stringValue), "player");
    }
    return false;
}

[[nodiscard]] bool isDuplicateShotPose(
    const std::vector<OpenJkdf2CaptureShot>& existing,
    const std::int32_t sector,
    const TVector& pos,
    const TVector& pyr) noexcept
{
    for ( const OpenJkdf2CaptureShot& s : existing )
    {
        if ( s.sector != sector ) continue;
        if ( (s.pos - pos).LengthSqr() < 0.15 * 0.15 )
        {
            const double dyaw = std::abs(std::fmod(s.pyr.y - pyr.y + 540.0, 360.0) - 180.0);
            if ( dyaw < 15.0 )
            {
                return true;
            }
        }
    }
    return false;
}

[[nodiscard]] double computeSectorMeanLight(const Sector& sec) noexcept
{
    double sum = 0.0;
    std::size_t count = 0;
    for ( const Surface& surf : sec.surfaces )
    {
        for ( const TexVertex& tv : surf.texVertices )
        {
            const double luma = 0.2126 * tv.color.r + 0.7152 * tv.color.g + 0.0722 * tv.color.b;
            const double mono = std::max(luma, static_cast<double>(tv.color.a));
            sum += std::clamp(mono, 0.0, 1.0);
            ++count;
        }
    }
    const double amb = 0.2126 * sec.ambient.r + 0.7152 * sec.ambient.g + 0.0722 * sec.ambient.b;
    if ( count == 0 )
    {
        return std::clamp(amb, 0.0, 1.0);
    }
    return std::clamp(std::max(amb, sum / static_cast<double>(count)), 0.0, 1.0);
}

[[nodiscard]] bool isValidSha256Hex(const std::string_view s) noexcept
{
    if ( s.size() != 64 ) return false;
    for ( const char ch : s )
    {
        if ( !std::isxdigit(static_cast<unsigned char>(ch)) ) return false;
    }
    return true;
}

// Lightweight, strict, Qt-free JSON token extraction helpers for engine sidecars & RENDERPROBE_JKGM_UPLOAD.
[[nodiscard]] std::optional<std::size_t> findJsonValueStart(
    const std::string_view json,
    const std::string_view key) noexcept
{
    const std::string needle = "\"" + std::string(key) + "\"";
    std::size_t pos = 0;
    while ( (pos = json.find(needle, pos)) != std::string_view::npos )
    {
        std::size_t after = pos + needle.size();
        while ( after < json.size() && std::isspace(static_cast<unsigned char>(json[after])) )
        {
            ++after;
        }
        if ( after < json.size() && json[after] == ':' )
        {
            ++after;
            while ( after < json.size() && std::isspace(static_cast<unsigned char>(json[after])) )
            {
                ++after;
            }
            if ( after < json.size() )
            {
                return after;
            }
        }
        pos += needle.size();
    }
    return std::nullopt;
}

[[nodiscard]] std::optional<std::string> extractJsonStringField(
    const std::string_view json,
    const std::string_view key)
{
    const auto startOpt = findJsonValueStart(json, key);
    if ( !startOpt || json[*startOpt] != '"' ) return std::nullopt;
    std::string out;
    for ( std::size_t i = *startOpt + 1; i < json.size(); ++i )
    {
        const char ch = json[i];
        if ( ch == '\\' && i + 1 < json.size() )
        {
            ++i;
            const char esc = json[i];
            if ( esc == '"' || esc == '\\' || esc == '/' ) out.push_back(esc);
            else if ( esc == 'n' ) out.push_back('\n');
            else if ( esc == 't' ) out.push_back('\t');
            else out.push_back(esc);
            continue;
        }
        if ( ch == '"' )
        {
            return out;
        }
        out.push_back(ch);
    }
    return std::nullopt;
}

[[nodiscard]] std::optional<double> extractJsonNumberField(
    const std::string_view json,
    const std::string_view key) noexcept
{
    const auto startOpt = findJsonValueStart(json, key);
    if ( !startOpt ) return std::nullopt;
    std::size_t end = *startOpt;
    while ( end < json.size() )
    {
        const char ch = json[end];
        if ( std::isdigit(static_cast<unsigned char>(ch)) || ch == '-' || ch == '+' || ch == '.'
            || ch == 'e' || ch == 'E' )
        {
            ++end;
        }
        else
        {
            break;
        }
    }
    if ( end == *startOpt ) return std::nullopt;
    double value = 0.0;
    const auto [ptr, ec] = sed::text::fromChars(json.data() + *startOpt, json.data() + end, value);
    if ( ec != std::errc{} || ptr != json.data() + end || !std::isfinite(value) )
    {
        return std::nullopt;
    }
    return value;
}

[[nodiscard]] std::optional<bool> extractJsonBoolField(
    const std::string_view json,
    const std::string_view key) noexcept
{
    const auto startOpt = findJsonValueStart(json, key);
    if ( !startOpt ) return std::nullopt;
    const std::string_view tail = json.substr(*startOpt);
    if ( tail.starts_with("true") ) return true;
    if ( tail.starts_with("false") ) return false;
    return std::nullopt;
}

} // namespace

std::string_view toString(const OpenJkdf2GfxPreset preset) noexcept
{
    switch ( preset )
    {
        case OpenJkdf2GfxPreset::Classic: return "classic";
        case OpenJkdf2GfxPreset::Modern: return "modern";
        case OpenJkdf2GfxPreset::Ultra: return "ultra";
        case OpenJkdf2GfxPreset::Pathtrace: return "pathtrace";
    }
    return "classic";
}

std::optional<OpenJkdf2GfxPreset> parseOpenJkdf2GfxPreset(const std::string_view text) noexcept
{
    const std::string_view trimmed = sed::text::trimView(text);
    if ( sed::text::iequalsAscii(trimmed, "classic") ) return OpenJkdf2GfxPreset::Classic;
    if ( sed::text::iequalsAscii(trimmed, "modern") ) return OpenJkdf2GfxPreset::Modern;
    if ( sed::text::iequalsAscii(trimmed, "ultra") ) return OpenJkdf2GfxPreset::Ultra;
    if ( sed::text::iequalsAscii(trimmed, "pathtrace") ) return OpenJkdf2GfxPreset::Pathtrace;
    return std::nullopt;
}

std::string formatSedEngineCaptureV1(const OpenJkdf2CaptureShot& shot, const std::string_view outputPpmPath)
{
    std::ostringstream oss;
    oss.imbue(std::locale::classic());
    oss << "sed-engine-capture-v1\n"
        << shot.width << ' ' << shot.height << ' ' << shot.sector << ' ' << shot.frame << ' ' << shot.timeoutMs << '\n'
        << formatDoubleCompact(shot.pos.x) << ' '
        << formatDoubleCompact(shot.pos.y) << ' '
        << formatDoubleCompact(shot.pos.z) << ' '
        << formatDoubleCompact(shot.pyr.x) << ' '
        << formatDoubleCompact(shot.pyr.y) << ' '
        << formatDoubleCompact(shot.pyr.z) << ' '
        << formatDoubleCompact(shot.fov) << '\n'
        << outputPpmPath << '\n';
    return oss.str();
}

OpenJkdf2VerifyPlan buildOpenJkdf2VerifyPlan(const Level& level, const OpenJkdf2VerifyPlanOptions& options)
{
    OpenJkdf2VerifyPlan plan{};
    plan.game = (level.kind == ProjectType::MOTS) ? "mots" : "jk";
    plan.episode = options.episode.empty() ? "redverify" : options.episode;
    plan.map = options.map.empty() ? "level.jkl" : options.map;
    plan.backend = options.backend.empty() ? "sdl-offscreen" : options.backend;
    plan.software = options.software;
    plan.noHud = options.noHud;
    plan.includeRenderProbe = options.includeRenderProbe;
    plan.includeNetworkGraphicsRun = options.includeNetworkGraphicsRun;
    plan.startupDir = options.startupDir;
    plan.episodeFiles = options.episodeFiles;
    plan.fogJsonPath = options.fogJsonPath;
    plan.jkgmDir = options.jkgmDir;

    const std::size_t maxShots = std::clamp<std::size_t>(options.maxShots, 1, kOpenJkdf2VerifyMaxShots);
    const std::int32_t width = std::clamp<std::int32_t>(options.width, 64, 2048);
    const std::int32_t height = std::clamp<std::int32_t>(options.height, 64, 2048);
    const std::int32_t frame = std::clamp<std::int32_t>(options.frame, 1, 120);
    const std::int32_t timeoutMs = std::clamp<std::int32_t>(options.timeoutMs, 1000, 60000);
    const double defaultFov = std::clamp(options.defaultFov, 20.0, 140.0);

    auto makeUniqueName = [&](const std::string& base) -> std::string
    {
        std::string cand = base;
        int suffix = 2;
        while ( std::any_of(plan.shots.begin(), plan.shots.end(),
            [&](const OpenJkdf2CaptureShot& s) { return sed::text::iequalsAscii(s.name, cand); }) )
        {
            cand = base + "-" + std::to_string(suffix++);
        }
        return cand;
    };

    auto tryAddShot = [&](const std::string& baseName, const std::string& source,
                          const std::int32_t sector, const TVector& pos, const TVector& pyr, const double fov) -> bool
    {
        if ( plan.shots.size() >= maxShots ) return false;
        if ( sector < 0 || (!level.sectors.empty() && static_cast<std::size_t>(sector) >= level.sectors.size()) )
        {
            return false;
        }
        if ( isDuplicateShotPose(plan.shots, sector, pos, pyr) )
        {
            return false;
        }
        plan.shots.push_back(OpenJkdf2CaptureShot{
            makeUniqueName(baseName),
            source,
            sector,
            pos,
            pyr,
            std::clamp(fov, 20.0, 140.0),
            width,
            height,
            frame,
            timeoutMs,
        });
        return true;
    };

    // 1. Walkplayer spawns
    std::size_t addedSpawns = 0;
    for ( std::size_t i = 0; i < level.things.size() && addedSpawns < options.maxSpawnShots && plan.shots.size() < maxShots; ++i )
    {
        const Thing& t = level.things[i];
        if ( !isActiveWalkplayer(level, t) ) continue;
        const TVector eye{ t.x, t.y, t.z + options.eyeHeight };
        std::int32_t sec = t.sector;
        if ( sec < 0 || static_cast<std::size_t>(sec) >= level.sectors.size() )
        {
            sec = sectorContainingPoint(level, eye).value_or(0);
        }
        if ( tryAddShot("spawn-" + std::to_string(addedSpawns + 1), "spawn",
                sec, eye, TVector{ t.pch, t.yaw, t.rol }, defaultFov) )
        {
            ++addedSpawns;
        }
    }

    // 2. Caller-supplied SavedViewpoints
    std::size_t addedSaved = 0;
    for ( std::size_t i = 0; i < options.savedViewpoints.size()
          && addedSaved < options.maxSavedViewpointShots && plan.shots.size() < maxShots; ++i )
    {
        const VerificationSavedViewpoint& vp = options.savedViewpoints[i];
        std::int32_t sec = vp.sector.value_or(-1);
        if ( sec < 0 || static_cast<std::size_t>(sec) >= level.sectors.size() )
        {
            sec = sectorContainingPoint(level, vp.position).value_or(0);
        }
        const std::string stem = "view-" + sanitizeShotStem(vp.name, "saved-" + std::to_string(i + 1));
        if ( tryAddShot(stem, "savedViewpoint", sec, vp.position, vp.pyr, vp.fov) )
        {
            ++addedSaved;
        }
    }

    // 3. Worst renderBudget cameras
    if ( options.maxRenderBudgetShots > 0 && plan.shots.size() < maxShots && !level.sectors.empty() )
    {
        const auto viewpoints = sectorCentreViewpoints(level);
        if ( !viewpoints.empty() )
        {
            RenderBudgetOptions budgetOpts{};
            budgetOpts.yawSteps = 8;
            budgetOpts.pitchDegrees = { 0.0, -15.0 };
            budgetOpts.workLimit = 50'000'000;
            budgetOpts.frameWorkLimit = 1'000'000;
            const auto report = auditRenderBudget(level, viewpoints, budgetOpts);
            std::size_t addedBudget = 0;
            for ( const RenderBudgetView& view : report.views )
            {
                if ( addedBudget >= options.maxRenderBudgetShots || plan.shots.size() >= maxShots ) break;
                if ( tryAddShot("budget-sec-" + std::to_string(view.sector), "renderBudget",
                        view.sector, view.position, TVector{ view.pitchDegrees, view.yawDegrees, 0.0 }, defaultFov) )
                {
                    ++addedBudget;
                }
            }
        }
    }

    // 4. Largest lit chambers
    if ( options.maxLitChamberShots > 0 && plan.shots.size() < maxShots && !level.sectors.empty() )
    {
        struct ChamberScore
        {
            std::int32_t sector{};
            double score{};
            TVector pos{};
            double yaw{};
        };
        std::vector<ChamberScore> chambers;
        chambers.reserve(level.sectors.size());
        for ( std::size_t i = 0; i < level.sectors.size(); ++i )
        {
            const Sector& sec = level.sectors[i];
            if ( sec.vertices.empty() ) continue;
            const TBox bb = sectorCalcBBox(sec);
            const double dx = std::max(0.0, bb.x2 - bb.x1);
            const double dy = std::max(0.0, bb.y2 - bb.y1);
            const double dz = std::max(0.0, bb.z2 - bb.z1);
            const double vol = dx * dy * dz;
            if ( vol <= 1e-6 ) continue;
            const double light = computeSectorMeanLight(sec);
            const TVector center = sectorCalcCenter(sec);
            // Aim along the longest horizontal axis from a slight back-off inside the sector.
            TVector camPos = center;
            double yawDeg = 0.0; // +Y
            if ( dx >= dy )
            {
                camPos.x = bb.x1 + dx * 0.25;
                yawDeg = 270.0; // +X in Sith yaw (0 = +Y, 90 = -X, 270 = +X)
            }
            else
            {
                camPos.y = bb.y1 + dy * 0.25;
                yawDeg = 0.0;
            }
            chambers.push_back(ChamberScore{
                static_cast<std::int32_t>(i),
                vol * (0.1 + light),
                camPos,
                yawDeg,
            });
        }
        std::sort(chambers.begin(), chambers.end(),
            [](const ChamberScore& a, const ChamberScore& b)
            {
                const auto qa = std::llround(std::clamp(std::isfinite(a.score) ? a.score : 0.0, -1e11, 1e11) * 1e6);
                const auto qb = std::llround(std::clamp(std::isfinite(b.score) ? b.score : 0.0, -1e11, 1e11) * 1e6);
                if ( qa != qb ) return qa > qb;
                return a.sector < b.sector;
            });
        std::size_t addedChambers = 0;
        for ( const ChamberScore& ch : chambers )
        {
            if ( addedChambers >= options.maxLitChamberShots || plan.shots.size() >= maxShots ) break;
            if ( tryAddShot("chamber-sec-" + std::to_string(ch.sector), "litChamber",
                    ch.sector, ch.pos, TVector{ 0.0, ch.yaw, 0.0 }, defaultFov) )
            {
                ++addedChambers;
            }
        }
    }

    // Fallback: if level had zero sectors/spawns, still emit one deterministic origin shot in sector 0.
    if ( plan.shots.empty() )
    {
        const TVector fallbackPos = level.sectors.empty()
            ? TVector{ 0.0, 0.0, options.eyeHeight }
            : sectorCalcCenter(level.sectors[0]);
        plan.shots.push_back(OpenJkdf2CaptureShot{
            "origin-01", "litChamber", 0, fallbackPos, TVector{ 0.0, 0.0, 0.0 }, defaultFov,
            width, height, frame, timeoutMs
        });
    }

    // Build deduplicated preset plans
    const auto addPresetPlan = [&](const OpenJkdf2GfxPreset p)
    {
        const std::string name(toString(p));
        const bool already = std::any_of(plan.presets.begin(), plan.presets.end(),
            [&](const OpenJkdf2PresetPlan& existing) { return existing.preset == p; });
        if ( already )
        {
            return;
        }
        OpenJkdf2PresetPlan pp{};
        pp.preset = p;
        pp.presetName = name;
        pp.cliFlag = "--gfx-preset " + name;
        pp.envVarName = "OPENJKDF2_GFX_PRESET";
        pp.envVarValue = name;
        pp.bloom = (p != OpenJkdf2GfxPreset::Classic) && options.renderProbeBloom;
        pp.ssao = (p != OpenJkdf2GfxPreset::Classic) && options.renderProbeSsao;
        plan.presets.push_back(std::move(pp));
    };
    if ( options.presets.empty() )
    {
        addPresetPlan(OpenJkdf2GfxPreset::Classic);
    }
    else
    {
        for ( const OpenJkdf2GfxPreset p : options.presets )
        {
            addPresetPlan(p);
        }
    }

    return plan;
}

CaptureSidecarSummary parseCaptureSidecarJson(const std::string_view jsonText)
{
    CaptureSidecarSummary out{};
    const std::string_view trimmed = sed::text::trimView(jsonText);
    if ( trimmed.size() < 2 || trimmed.front() != '{' || trimmed.back() != '}' )
    {
        out.error = "Sidecar payload is not a JSON object.";
        return out;
    }

    if ( const auto w = extractJsonNumberField(trimmed, "width") )
    {
        out.width = static_cast<std::int32_t>(std::llround(*w));
    }
    if ( const auto h = extractJsonNumberField(trimmed, "height") )
    {
        out.height = static_cast<std::int32_t>(std::llround(*h));
    }
    out.meanLuma8 = extractJsonNumberField(trimmed, "meanLuma8");
    out.allBlack = extractJsonBoolField(trimmed, "allBlack");
    if ( const auto s = extractJsonStringField(trimmed, "glRenderer") ) out.glRenderer = *s;
    if ( const auto s = extractJsonStringField(trimmed, "sdlVideoDriver") ) out.sdlVideoDriver = *s;
    if ( const auto s = extractJsonStringField(trimmed, "gfxPreset") ) out.gfxPreset = *s;
    if ( const auto s = extractJsonStringField(trimmed, "sha256") ) out.sha256 = *s;
    else if ( const auto s2 = extractJsonStringField(trimmed, "pngSha256") ) out.sha256 = *s2;
    else if ( const auto s3 = extractJsonStringField(trimmed, "ppmSha256") ) out.sha256 = *s3;

    out.valid = (out.width > 0 && out.height > 0) || out.meanLuma8.has_value()
        || !out.sdlVideoDriver.empty() || !out.glRenderer.empty();
    if ( !out.valid )
    {
        out.error = "Sidecar JSON contained no recognized capture telemetry fields.";
    }
    return out;
}

std::vector<RenderProbeJkgmUpload> parseRenderProbeJkgmUploads(const std::string_view stdoutText)
{
    std::vector<RenderProbeJkgmUpload> uploads;
    constexpr std::string_view kPrefix = "RENDERPROBE_JKGM_UPLOAD ";
    std::size_t pos = 0;
    while ( pos < stdoutText.size() )
    {
        const std::size_t end = stdoutText.find('\n', pos);
        const std::string_view line = sed::text::trimView(
            stdoutText.substr(pos, end == std::string_view::npos ? stdoutText.size() - pos : end - pos));
        pos = (end == std::string_view::npos) ? stdoutText.size() : end + 1;
        if ( !line.starts_with(kPrefix) ) continue;
        const std::string_view payload = sed::text::trimView(line.substr(kPrefix.size()));
        if ( payload.size() < 2 || payload.front() != '{' || payload.back() != '}' ) continue;

        RenderProbeJkgmUpload rec{};
        if ( const auto st = extractJsonStringField(payload, "status") ) rec.status = *st;
        if ( const auto k = extractJsonStringField(payload, "kind") ) rec.kind = *k;
        if ( const auto m = extractJsonStringField(payload, "material") ) rec.material = *m;
        if ( const auto p = extractJsonStringField(payload, "pack") ) rec.pack = *p;
        if ( const auto sig = extractJsonStringField(payload, "signature") ) rec.signature = *sig;
        if ( const auto path = extractJsonStringField(payload, "path") ) rec.path = *path;
        if ( const auto cel = extractJsonNumberField(payload, "cel") )
        {
            rec.cel = static_cast<std::int32_t>(std::llround(*cel));
        }
        if ( !rec.status.empty() )
        {
            rec.uploaded = sed::text::iequalsAscii(rec.status, "uploaded");
        }
        else if ( const auto up = extractJsonBoolField(payload, "uploaded") )
        {
            rec.uploaded = *up;
            rec.status = *up ? "uploaded" : "failed";
        }
        else
        {
            rec.uploaded = false;
        }
        uploads.push_back(std::move(rec));
    }
    return uploads;
}

OpenJkdf2ReceiptGrade gradeOpenJkdf2VerifyReceipt(
    const std::vector<OpenJkdf2ShotReceipt>& shots,
    const std::vector<RenderProbeJkgmUpload>& jkgmUploads,
    const OpenJkdf2ReceiptGradeOptions& options)
{
    OpenJkdf2ReceiptGrade grade{};
    grade.totalShots = shots.size();
    for ( const RenderProbeJkgmUpload& up : jkgmUploads )
    {
        const bool okUpload = !up.status.empty()
            ? sed::text::iequalsAscii(up.status, "uploaded")
            : up.uploaded;
        if ( okUpload )
        {
            ++grade.jkgmUploadCount;
        }
        else
        {
            ++grade.jkgmFailedUploadCount;
            const std::string target = !up.material.empty() ? up.material : (!up.path.empty() ? up.path : "<unknown>");
            const std::string statusText = !up.status.empty() ? up.status : "failed";
            const std::string kindText = !up.kind.empty() ? (", kind=" + up.kind) : "";
            grade.failures.push_back("RENDERPROBE_JKGM_UPLOAD failed for '" + target
                + "' (status=" + statusText + kindText + ").");
        }
    }

    if ( shots.empty() )
    {
        grade.failures.push_back("Verification receipt contains zero shots.");
        return grade;
    }

    std::map<std::string, std::vector<const OpenJkdf2ShotReceipt*>> byName;
    for ( const OpenJkdf2ShotReceipt& shot : shots )
    {
        byName[shot.name].push_back(&shot);
        if ( !shot.ok )
        {
            grade.failures.push_back("Shot '" + shot.name + "' (" + shot.preset + ") failed: "
                + (shot.error.empty() ? "unknown error" : shot.error));
            continue;
        }
        const bool isBlack = shot.allBlack
            || (shot.meanLuma8.has_value() && *shot.meanLuma8 < options.minMeanLuma8);
        if ( isBlack )
        {
            ++grade.allBlackShots;
            if ( options.requireNonBlack )
            {
                grade.failures.push_back("Shot '" + shot.name + "' (" + shot.preset
                    + ") rendered black or below minMeanLuma8 threshold.");
                continue;
            }
        }
        const bool hasHash = isValidSha256Hex(shot.pngSha256) || isValidSha256Hex(shot.ppmSha256);
        if ( options.requireSha256 && !hasHash )
        {
            ++grade.missingSha256Shots;
            grade.failures.push_back("Shot '" + shot.name + "' (" + shot.preset
                + ") is missing a valid 64-hex SHA-256 digest.");
            continue;
        }
        ++grade.passedShots;
    }

    for ( const auto& [name, group] : byName )
    {
        for ( std::size_t i = 0; i < group.size(); ++i )
        {
            for ( std::size_t j = i + 1; j < group.size(); ++j )
            {
                const auto* a = group[i];
                const auto* b = group[j];
                if ( a->preset == b->preset ) continue;
                const std::string& ha = !a->pngSha256.empty() ? a->pngSha256 : a->ppmSha256;
                const std::string& hb = !b->pngSha256.empty() ? b->pngSha256 : b->ppmSha256;
                if ( ha.empty() || hb.empty() ) continue;
                ++grade.presetPairsChecked;
                if ( ha == hb )
                {
                    ++grade.identicalPresetPairs;
                    const std::string msg = "Shot '" + name + "' produced identical SHA-256 across presets '"
                        + a->preset + "' and '" + b->preset + "'.";
                    if ( options.requireDistinctPresets )
                    {
                        grade.failures.push_back(msg);
                    }
                    else
                    {
                        grade.warnings.push_back(msg);
                    }
                }
            }
        }
    }

    if ( grade.jkgmUploadCount < options.minExpectedJkgmUploads )
    {
        grade.failures.push_back("Expected at least " + std::to_string(options.minExpectedJkgmUploads)
            + " successful RENDERPROBE_JKGM_UPLOAD record(s), observed "
            + std::to_string(grade.jkgmUploadCount) + ".");
    }

    grade.passed = grade.failures.empty() && !shots.empty();
    return grade;
}

} // namespace sed::level
