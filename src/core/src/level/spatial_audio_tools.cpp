#include "sed/level/spatial_audio_tools.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <iomanip>
#include <set>
#include <sstream>
#include <string>
#include <utility>

#include "sed/assets/cog_compiler.hpp"
#include "sed/level/geometry.hpp"
#include "sed/level/thing.hpp"
#include "sed/text.hpp"

namespace sed::level
{
namespace
{

constexpr std::string_view kRedSpatialSoundCogText =
    "# Spatial 3D audio emitter with SECF_Underwater muffling and Doppler shift\n"
    "symbols\n"
    "thing       emitter                             desc=emitter_thing\n"
    "sound       clip=00underwater.wav               desc=emitter_wav\n"
    "sector      trig_sec=-1                         desc=optional_trigger_sector\n"
    "flex        base_vol=1.0                        desc=dry_volume\n"
    "flex        base_pitch=1.0                      desc=nominal_pitch\n"
    "flex        min_dist=0.5                        desc=min_radius\n"
    "flex        max_dist=3.0                        desc=max_radius\n"
    "flex        sound_speed=12.0                    desc=wave_speed_jku\n"
    "flex        wet_vol_scale=0.45                  desc=underwater_volume_scale\n"
    "flex        wet_pitch_scale=0.75                desc=underwater_pitch_scale\n"
    "flex        pulse_dt=0.05                       desc=update_interval\n"
    "int         loop_on_start=1                     desc=auto_start_loop\n"
    "\n"
    "int         channel=-1                          local\n"
    "int         has_prev=0                          local\n"
    "vector      prev_listener_pos                   local\n"
    "vector      prev_emit_pos                       local\n"
    "vector      cur_listener_pos                    local\n"
    "vector      cur_emit_pos                        local\n"
    "vector      listener_vel                        local\n"
    "vector      emit_vel                            local\n"
    "vector      rel_vel                             local\n"
    "vector      to_listener                         local\n"
    "vector      r_hat                               local\n"
    "flex        dist=0.0                            local\n"
    "flex        v_radial=0.0                        local\n"
    "flex        denom=12.0                          local\n"
    "flex        doppler=1.0                         local\n"
    "flex        cur_vol=1.0                         local\n"
    "flex        cur_pitch=1.0                       local\n"
    "int         listener=-1                         local\n"
    "int         listener_sec=-1                     local\n"
    "int         sec_flags=0                         local\n"
    "int         play_flags=65                       local\n"
    "\n"
    "message     startup\n"
    "message     entered\n"
    "message     pulse\n"
    "end\n"
    "\n"
    "code\n"
    "startup:\n"
    "    if (emitter == -1) return;\n"
    "    cur_vol = base_vol;\n"
    "    cur_pitch = base_pitch;\n"
    "    if (loop_on_start != 0)\n"
    "    {\n"
    "        channel = PlaySoundThing(clip, emitter, cur_vol, min_dist, max_dist, play_flags);\n"
    "        listener = GetLocalPlayerThing();\n"
    "        if (listener != -1)\n"
    "        {\n"
    "            prev_listener_pos = GetThingPos(listener);\n"
    "            prev_emit_pos = GetThingPos(emitter);\n"
    "            has_prev = 1;\n"
    "        }\n"
    "        SetPulse(pulse_dt);\n"
    "    }\n"
    "    return;\n"
    "\n"
    "entered:\n"
    "    if (trig_sec == -1) return;\n"
    "    if (GetSenderRef() != trig_sec) return;\n"
    "    if (emitter == -1) return;\n"
    "    if (channel == -1)\n"
    "    {\n"
    "        channel = PlaySoundPos(clip, GetThingPos(emitter), base_vol, min_dist, max_dist, play_flags);\n"
    "        listener = GetLocalPlayerThing();\n"
    "        if (listener != -1)\n"
    "        {\n"
    "            prev_listener_pos = GetThingPos(listener);\n"
    "            prev_emit_pos = GetThingPos(emitter);\n"
    "            has_prev = 1;\n"
    "        }\n"
    "        SetPulse(pulse_dt);\n"
    "    }\n"
    "    return;\n"
    "\n"
    "pulse:\n"
    "    if (channel == -1 || emitter == -1) return;\n"
    "    listener = GetLocalPlayerThing();\n"
    "    if (listener == -1) return;\n"
    "    cur_listener_pos = GetThingPos(listener);\n"
    "    cur_emit_pos = GetThingPos(emitter);\n"
    "    doppler = 1.0;\n"
    "    if (has_prev != 0 && pulse_dt > 0.0001 && sound_speed > 0.1)\n"
    "    {\n"
    "        listener_vel = VectorScale(VectorSub(cur_listener_pos, prev_listener_pos), 1.0 / pulse_dt);\n"
    "        emit_vel = VectorScale(VectorSub(cur_emit_pos, prev_emit_pos), 1.0 / pulse_dt);\n"
    "        rel_vel = VectorSub(listener_vel, emit_vel);\n"
    "        to_listener = VectorSub(cur_listener_pos, cur_emit_pos);\n"
    "        dist = VectorLen(to_listener);\n"
    "        if (dist > 0.0001)\n"
    "        {\n"
    "            r_hat = VectorScale(to_listener, 1.0 / dist);\n"
    "            v_radial = VectorDot(rel_vel, r_hat);\n"
    "            denom = sound_speed + v_radial;\n"
    "            if (denom < 0.25 * sound_speed) denom = 0.25 * sound_speed;\n"
    "            doppler = sound_speed / denom;\n"
    "            if (doppler < 0.5) doppler = 0.5;\n"
    "            if (doppler > 2.0) doppler = 2.0;\n"
    "        }\n"
    "    }\n"
    "    prev_listener_pos = cur_listener_pos;\n"
    "    prev_emit_pos = cur_emit_pos;\n"
    "    has_prev = 1;\n"
    "\n"
    "    cur_vol = base_vol;\n"
    "    cur_pitch = base_pitch * doppler;\n"
    "    listener_sec = GetThingSector(listener);\n"
    "    if (listener_sec != -1)\n"
    "    {\n"
    "        sec_flags = GetSectorFlags(listener_sec);\n"
    "        if (BitTest(sec_flags, 2) != 0)\n"
    "        {\n"
    "            cur_vol = cur_vol * wet_vol_scale;\n"
    "            cur_pitch = cur_pitch * wet_pitch_scale;\n"
    "        }\n"
    "    }\n"
    "    ChangeSoundVol(channel, cur_vol, pulse_dt);\n"
    "    ChangeSoundPitch(channel, cur_pitch, pulse_dt);\n"
    "    return;\n"
    "end\n";

[[nodiscard]] std::string lowerAscii(const std::string_view s)
{
    std::string out(s);
    std::transform(out.begin(), out.end(), out.begin(), [](const unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
    });
    return out;
}

[[nodiscard]] bool hasActiveAmbientSound(const Sector& sector) noexcept
{
    const std::string_view trimmed = sed::text::trimView(sector.sound);
    return !trimmed.empty() && !sed::text::iequalsAscii(trimmed, "none") && sector.soundVolume > 0.0;
}

[[nodiscard]] bool isSkyOnlyExteriorSector(const Sector& sector) noexcept
{
    if (sector.surfaces.empty())
    {
        return true;
    }
    bool anyDrawnNonSky = false;
    for (const Surface& surf : sector.surfaces)
    {
        if (surf.adjoin.has_value() || surf.geo == 0)
        {
            continue;
        }
        if ((surf.surfaceFlags & (SF_SkyHorizon | SF_SkyCeiling)) == 0)
        {
            anyDrawnNonSky = true;
            break;
        }
    }
    return !anyDrawnNonSky;
}

[[nodiscard]] CogValue makeCogInt(std::string name, const std::int32_t v, const CogType ct)
{
    CogValue cv{};
    cv.name = std::move(name);
    cv.type = ValueType::integer;
    cv.cogType = ct;
    cv.intValue = v;
    cv.stringValue = std::to_string(v);
    return cv;
}

[[nodiscard]] CogValue makeCogFlex(std::string name, const double v)
{
    CogValue cv{};
    cv.name = std::move(name);
    cv.type = ValueType::floating;
    cv.cogType = CogType::float_;
    cv.floatValue = v;
    std::ostringstream oss;
    oss << std::setprecision(8) << v;
    cv.stringValue = oss.str();
    return cv;
}

[[nodiscard]] CogValue makeCogWav(std::string name, std::string wav)
{
    CogValue cv{};
    cv.name = std::move(name);
    cv.type = ValueType::str;
    cv.cogType = CogType::wav;
    cv.stringValue = std::move(wav);
    return cv;
}

} // namespace

std::string_view spatialSoundAssistantScriptText() noexcept
{
    return kRedSpatialSoundCogText;
}

SoundCoverageReport auditLevelSoundCoverage(
    const Level& level,
    const assets::Templates* templates,
    const SoundRadiusResolver& resolver)
{
    SoundCoverageReport report{};

    struct PositionalEmitter
    {
        TVector pos{};
        double maxDist{ 2.5 };
    };
    std::vector<PositionalEmitter> emitters;
    std::set<std::string> referencedWavsLower;
    std::vector<std::string> referencedWavsOrdered;
    auto recordWav = [&](const std::string_view wav) {
        const std::string_view trimmed = sed::text::trimView(wav);
        if (trimmed.empty() || sed::text::iequalsAscii(trimmed, "none"))
        {
            return;
        }
        const std::string low = lowerAscii(trimmed);
        if (low.ends_with(".wav") && referencedWavsLower.insert(low).second)
        {
            referencedWavsOrdered.emplace_back(trimmed);
        }
    };

    // Collect positional Thing sound emitters (`snd` or `sound` fields).
    for (const Thing& th : level.things)
    {
        if ((th.editorFlags & EF_DoNotExport) != 0u)
        {
            continue;
        }
        const TplValue* sndVal = thingFindValue(level, templates, th, "snd");
        if (sndVal == nullptr)
        {
            sndVal = thingFindValue(level, templates, th, "sound");
        }
        if (sndVal != nullptr)
        {
            const std::string sndName(sed::text::trimView(
                sndVal->stringValue.empty() ? sndVal->asString() : sndVal->stringValue));
            if (!sndName.empty() && !sed::text::iequalsAscii(sndName, "none"))
            {
                double maxDist = 2.5;
                if (resolver)
                {
                    if (const auto info = resolver(sndName))
                    {
                        maxDist = std::max(0.0, info->maxDist);
                        if (!info->wav.empty())
                        {
                            recordWav(info->wav);
                        }
                    }
                }
                recordWav(sndName);
                emitters.push_back(PositionalEmitter{ TVector{ th.x, th.y, th.z }, maxDist });
            }
        }
    }

    // Collect placed COG sound emitters (e.g. red_spatial_sound.cog or COGs binding a Thing + WAV).
    for (const Cog& cog : level.cogs)
    {
        std::int32_t emitterThing = -1;
        double cogMaxDist = 2.5;
        bool hasWav = false;
        for (const CogValue& v : cog.values)
        {
            if (v.cogType == CogType::wav || (!v.stringValue.empty() && lowerAscii(v.stringValue).ends_with(".wav")))
            {
                hasWav = true;
                recordWav(v.stringValue);
                if (resolver)
                {
                    if (const auto info = resolver(v.stringValue))
                    {
                        cogMaxDist = std::max(cogMaxDist, info->maxDist);
                    }
                }
            }
            else if (v.cogType == CogType::thing && emitterThing < 0 && v.intValue >= 0)
            {
                emitterThing = v.intValue;
            }
            else if (sed::text::iequalsAscii(v.name, "max_dist") || sed::text::iequalsAscii(v.name, "maxdist"))
            {
                if (v.floatValue > 0.0)
                {
                    cogMaxDist = v.floatValue;
                }
            }
        }
        if (hasWav && emitterThing >= 0 && static_cast<std::size_t>(emitterThing) < level.things.size())
        {
            const Thing& th = level.things[static_cast<std::size_t>(emitterThing)];
            emitters.push_back(PositionalEmitter{ TVector{ th.x, th.y, th.z }, cogMaxDist });
        }
    }

    // Audit sectors for silent dead zones and dry <-> SECF_Underwater transitions.
    for (std::size_t s = 0; s < level.sectors.size(); ++s)
    {
        const Sector& sec = level.sectors[s];
        if ((sec.editorFlags & EF_DoNotExport) != 0u)
        {
            continue;
        }
        const bool hasAmbient = hasActiveAmbientSound(sec);
        if (hasAmbient)
        {
            recordWav(sec.sound);
        }

        const TVector center = sectorCalcCenter(sec);
        bool reachedByEmitter = false;
        for (const PositionalEmitter& em : emitters)
        {
            if (center.Distance(em.pos) <= em.maxDist + 1e-6)
            {
                reachedByEmitter = true;
                break;
            }
        }

        if (hasAmbient || reachedByEmitter)
        {
            ++report.coveredSectorCount;
        }
        else if (!isSkyOnlyExteriorSector(sec))
        {
            const auto secIdx = static_cast<std::int32_t>(s);
            report.silentSectors.push_back(secIdx);
            report.issues.push_back(SoundCoverageIssue{
                .severity = "warning",
                .code = "silent_interior_sector",
                .message = "Interior sector " + std::to_string(s)
                    + " has no ambient sound and lies outside all 3D emitter radii.",
                .sector = secIdx,
            });
        }

        const bool secUnderwater = (sec.flags & SECF_Underwater) != 0;
        if (!secUnderwater)
        {
            for (std::size_t f = 0; f < sec.surfaces.size(); ++f)
            {
                const Surface& surf = sec.surfaces[f];
                if (!surf.adjoin.has_value() || surf.adjoin->sector < 0
                    || static_cast<std::size_t>(surf.adjoin->sector) >= level.sectors.size())
                {
                    continue;
                }
                const Sector& neighbor = level.sectors[static_cast<std::size_t>(surf.adjoin->sector)];
                if ((neighbor.flags & SECF_Underwater) != 0 && !hasActiveAmbientSound(neighbor))
                {
                    const SurfaceRef portalRef{ static_cast<std::int32_t>(s), static_cast<std::int32_t>(f) };
                    report.dryToUnderwaterMissingAmbientPortals.push_back(portalRef);
                    report.issues.push_back(SoundCoverageIssue{
                        .severity = "warning",
                        .code = "underwater_transition_missing_ambient",
                        .message = "Dry sector " + std::to_string(s) + " adjoins SECF_Underwater sector "
                            + std::to_string(surf.adjoin->sector) + " which has no underwater ambient sound.",
                        .sector = surf.adjoin->sector,
                        .portal = portalRef,
                    });
                }
            }
        }
    }

    // Check WAV preloads against level.jklSoundPreloads.rows.
    std::set<std::string> preloadedLower;
    for (const std::string& row : level.jklSoundPreloads.rows)
    {
        const auto words = sed::text::splitWords(row);
        if (!words.empty())
        {
            preloadedLower.insert(lowerAscii(words.front()));
        }
    }
    for (const std::string& wav : referencedWavsOrdered)
    {
        if (!preloadedLower.contains(lowerAscii(wav)))
        {
            report.unpreloadedWavs.push_back(wav);
            report.issues.push_back(SoundCoverageIssue{
                .severity = "warning",
                .code = "unpreloaded_wav",
                .message = "Sound '" + wav + "' is referenced by the level but missing from WORLD SOUNDS preloads.",
                .sound = wav,
            });
        }
    }

    return report;
}

AssistantResult levelSpatialSoundEmitterAssistant(
    Level& level,
    const SpatialSoundEmitterRequest& request)
{
    AssistantResult res{};
    auto fail = [&](std::string code, std::string msg) {
        res.failure = WorkbenchFailure{ std::move(code), std::move(msg) };
        return res;
    };

    if (request.wavName.empty() || sed::text::iequalsAscii(request.wavName, "none"))
    {
        return fail("assistantInvalidSetting", "wavName must name a non-empty sound asset.");
    }
    if (!std::isfinite(request.baseVolume) || request.baseVolume < 0.0
        || !std::isfinite(request.basePitch) || request.basePitch <= 0.0
        || !std::isfinite(request.minDistance) || request.minDistance <= 0.0
        || !std::isfinite(request.maxDistance) || request.maxDistance < request.minDistance
        || !std::isfinite(request.speedOfSoundJku) || request.speedOfSoundJku <= 0.1
        || !std::isfinite(request.pulseInterval) || request.pulseInterval <= 0.001)
    {
        return fail("assistantInvalidSetting", "Invalid spatial sound volume, distance, wave speed, or pulse interval.");
    }
    if (request.triggerSector.has_value()
        && (*request.triggerSector < 0
            || static_cast<std::size_t>(*request.triggerSector) >= level.sectors.size()))
    {
        return fail("assistantTargetOutOfRange", "triggerSector index is out of range.");
    }

    // Verify canonical script compiles cleanly before mutating level.
    const assets::CogCompileResult compiled = assets::compileCog(
        kSpatialSoundAssistantScript, kRedSpatialSoundCogText, assets::CogPreflightTarget::jk);
    if (!compiled.loads || compiled.count(assets::CogDiagnosticSeverity::error) > 0)
    {
        return fail("assistantScriptMismatch", "Internal red_spatial_sound.cog failed retail compile verification.");
    }

    std::int32_t emitterIdx = request.existingEmitterThing;
    if (emitterIdx >= 0)
    {
        if (static_cast<std::size_t>(emitterIdx) >= level.things.size())
        {
            return fail("assistantTargetOutOfRange", "existingEmitterThing index is out of range.");
        }
    }
    else
    {
        if (request.sector < 0 || static_cast<std::size_t>(request.sector) >= level.sectors.size())
        {
            return fail("assistantTargetOutOfRange", "Emitter sector index is out of range.");
        }
        if (!level.canAllocateIds(2))
        {
            return fail("assistantIdSpaceExhausted", "Level cannot allocate IDs for emitter Thing and COG.");
        }
        Thing& ghost = level.newThing();
        ghost.sector = request.sector;
        ghost.name = "ghost";
        ghost.templateName = "ghost";
        ghost.x = request.position.x;
        ghost.y = request.position.y;
        ghost.z = request.position.z;
        emitterIdx = static_cast<std::int32_t>(level.things.size() - 1);
    }

    if (!level.canAllocateIds(1))
    {
        return fail("assistantIdSpaceExhausted", "Level cannot allocate ID for spatial sound COG.");
    }

    Cog& placed = level.newCog();
    placed.name = std::string(kSpatialSoundAssistantScript);
    placed.values.push_back(makeCogInt("emitter", emitterIdx, CogType::thing));
    placed.values.push_back(makeCogWav("clip", request.wavName));
    placed.values.push_back(makeCogInt("trig_sec", request.triggerSector.value_or(-1), CogType::sec));
    placed.values.push_back(makeCogFlex("base_vol", request.baseVolume));
    placed.values.push_back(makeCogFlex("base_pitch", request.basePitch));
    placed.values.push_back(makeCogFlex("min_dist", request.minDistance));
    placed.values.push_back(makeCogFlex("max_dist", request.maxDistance));
    placed.values.push_back(makeCogFlex("sound_speed", request.speedOfSoundJku));
    placed.values.push_back(makeCogFlex("wet_vol_scale", request.underwaterVolumeScale));
    placed.values.push_back(makeCogFlex("wet_pitch_scale", request.underwaterPitchScale));
    placed.values.push_back(makeCogFlex("pulse_dt", request.pulseInterval));
    placed.values.push_back(makeCogInt("loop_on_start", request.loopOnStartup ? 1 : 0, CogType::int_));

    if (request.ensureWavPreloaded)
    {
        const std::string targetLow = lowerAscii(request.wavName);
        const bool already = std::any_of(
            level.jklSoundPreloads.rows.begin(),
            level.jklSoundPreloads.rows.end(),
            [&](const std::string& row) { return lowerAscii(sed::text::trimView(row)) == targetLow; });
        if (!already && level.jklSoundPreloads.rows.size() < kJklSoundPreloadMaxRows)
        {
            level.jklSoundPreloads.rows.push_back(request.wavName);
        }
    }

    res.cog = static_cast<std::int32_t>(level.cogs.size() - 1);
    return res;
}

} // namespace sed::level
