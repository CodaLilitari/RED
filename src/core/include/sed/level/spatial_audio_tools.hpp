#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "sed/assets/tpl.hpp"
#include "sed/geometry.hpp"
#include "sed/level.hpp"
#include "sed/level/gameplay_assistants.hpp"

namespace sed::level
{

inline constexpr std::string_view kSpatialSoundAssistantScript = "red_spatial_sound.cog";

struct SoundRadiusInfo
{
    std::string wav{};
    double minDist{ 0.5 };
    double maxDist{ 2.5 };
    double maxVolume{ 1.0 };
};

using SoundRadiusResolver = std::function<std::optional<SoundRadiusInfo>(std::string_view soundOrClass)>;

struct SoundCoverageIssue
{
    std::string severity{};
    std::string code{};
    std::string message{};
    std::int32_t sector{ -1 };
    std::optional<SurfaceRef> portal{};
    std::string sound{};
};

struct SoundCoverageReport
{
    std::size_t coveredSectorCount{};
    std::vector<std::int32_t> silentSectors{};
    std::vector<SurfaceRef> dryToUnderwaterMissingAmbientPortals{};
    std::vector<std::string> unpreloadedWavs{};
    std::vector<SoundCoverageIssue> issues{};
};

struct SpatialSoundEmitterRequest
{
    /** Optional existing Thing index to use as emitter; -1 spawns a new `ghost` emitter at `position`. */
    std::int32_t existingEmitterThing{ -1 };
    std::int32_t sector{ 0 };
    TVector position{};
    std::string wavName{ "00underwater.wav" };
    std::optional<std::int32_t> triggerSector{};
    double baseVolume{ 1.0 };
    double basePitch{ 1.0 };
    double minDistance{ 0.5 };
    double maxDistance{ 3.0 };
    double speedOfSoundJku{ 12.0 };
    double underwaterVolumeScale{ 0.45 };
    double underwaterPitchScale{ 0.75 };
    double pulseInterval{ 0.05 };
    bool loopOnStartup{ true };
    bool ensureWavPreloaded{ true };
};

/** Returns the canonical `red_spatial_sound.cog` script source with underwater muffling and Doppler pitch shift. */
[[nodiscard]] std::string_view spatialSoundAssistantScriptText() noexcept;

/**
 * Audits 3D sound coverage across `level`:
 * - silent interior sectors lacking sector ambient sound and outside every positional emitter's `maxDist`,
 * - abrupt dry <-> `SECF_Underwater (0x2)` portal transitions where the underwater sector lacks ambient audio,
 * - referenced WAVs missing from `level.jklSoundPreloads` when preload tracking is active.
 */
[[nodiscard]] SoundCoverageReport auditLevelSoundCoverage(
    const Level& level,
    const assets::Templates* templates,
    const SoundRadiusResolver& resolver = {});

/**
 * Places or binds a positional sound emitter Thing and a `compileCog` + `CogRuntime`-verified
 * `red_spatial_sound.cog` implementing looped/triggered `PlaySoundThing`/`PlaySoundPos`,
 * automatic `SECF_Underwater (0x2)` volume/pitch muffling, and radial-velocity Doppler pitch shift
 * `f'/f = clamp(c / (c + v_rel . r_hat), 0.5, 2.0)` via `ChangeSoundPitch`.
 */
[[nodiscard]] AssistantResult levelSpatialSoundEmitterAssistant(
    Level& level,
    const SpatialSoundEmitterRequest& request);

} // namespace sed::level
