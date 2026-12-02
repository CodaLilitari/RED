#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "sed/assets/resource_locator.hpp"
#include "sed/assets/tpl.hpp"
#include "sed/geometry.hpp"
#include "sed/level.hpp"

namespace sed::assets
{

struct ThingResizeOptions
{
    /** Uniform scale factor s in [0.1, 16.0]. */
    double scale{ 1.0 };
    /** Scale actor health / maxhealth fields by s when present. */
    bool scaleHealth{ true };
    /** Collapse multi-geoset 3DO output to LOD 0 unconditionally. */
    bool collapseToLod0{ false };
    /** Collapse multi-geoset 3DO output to LOD 0 only when scale > 1.0. */
    bool collapseToLod0WhenEnlarged{ false };
    /** Clone and scale puppet (.pup) and keyframe (.key) assets. */
    bool scaleAnimations{ true };
    /** Clone and scale soundclass (.snd) radii and PCM WAV sample rates. */
    bool scaleSoundAndAudio{ true };
    /** Clone and scale AI (.ai) step and engagement distances. */
    bool scaleAi{ true };
    /** Clone and scale weapon projectiles and capped (4x) explosions. */
    bool scaleProjectilesAndExplosions{ true };
    /** Clone actor drop COGs and pickup templates when present. */
    bool scaleActorDropCogs{ true };
    /** Optional explicit tag override (default formats <scale>x). */
    std::string customSuffix{};
};

struct StagedResizeFile
{
    /** Project-relative destination path (e.g. "3do/st_2x.3do", "sound/fire_2x.wav"). */
    std::filesystem::path relativePath{};
    /** Engine asset basename referenced by templates/PUP/SND/COG. */
    std::string assetName{};
    /** Staged file payload bytes. */
    std::vector<std::byte> bytes{};
};

struct ThingResizePlan
{
    bool ok{ false };
    std::string errorCode{};
    std::string error{};

    std::int32_t thingIndex{ -1 };
    double scale{ 1.0 };
    double clampedPlaybackScale{ 1.0 };
    double explosionCapScale{ 1.0 };

    std::string sourceTemplateName{};
    std::string derivedTemplateName{};

    double supportHeight{ 0.0 };
    TVector upAxis{ 0.0, 0.0, 1.0 };
    TVector originalPosition{};
    TVector groundedPosition{};
    double deltaZ{ 0.0 };

    std::vector<ThingTemplate> derivedTemplates{};
    std::vector<StagedResizeFile> stagedFiles{};
    std::vector<std::string> warnings{};
};

struct ThingResizeReceipt
{
    bool ok{ false };
    std::string errorCode{};
    std::string error{};

    std::int32_t thingIndex{ -1 };
    std::string appliedTemplateName{};
    TVector appliedPosition{};
    std::size_t templatesAdded{};
    std::vector<std::filesystem::path> writtenFiles{};
};

/**
 * Plans a deep resource-family scaled variant for a placed Thing without mutating
 * the Level, Templates, or disk. Scales template bounds/offsets, 3DO hierarchy &
 * LODs, PUP/KEY translations & clamped FPS, SND radii & uncompressed PCM WAV
 * header sample rates (clamped 0.25x..4.0x within [1000, 384000] Hz with zero
 * sample requantization), AI distances, projectiles, and 4x-capped explosions.
 */
[[nodiscard]] ThingResizePlan planScaledThingFamily(
    const Level& level,
    const Templates& templates,
    const ResourceLocator& resources,
    std::int32_t thingIndex,
    const ThingResizeOptions& options = {});

/**
 * Applies a validated ThingResizePlan using create-only file staging in projectDir,
 * registering derived templates in both `templates` and `level.templates`, and
 * updating the target Thing's template and grounded floor-contact position.
 */
[[nodiscard]] ThingResizeReceipt applyScaledThingFamily(
    Level& level,
    Templates& templates,
    const ThingResizePlan& plan,
    const std::filesystem::path& projectDir);

} // namespace sed::assets
