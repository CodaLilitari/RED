#include "sed/level/level_fog_scaffold.hpp"

#include "sed/level.hpp"
#include "sed/values.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace sed::level
{
namespace
{

constexpr LevelFogColor kWaterColor{ 24.0f / 255.0f, 75.0f / 255.0f, 85.0f / 255.0f };

// The level's extent on the ground, or a middling one when it has no usable vertex.
double groundSpan(const Level& level)
{
    std::optional<std::array<double, 4>> box{};
    for ( const Sector& sector : level.sectors )
    {
        for ( const Vertex& vertex : sector.vertices )
        {
            if ( !std::isfinite(vertex.x) || !std::isfinite(vertex.y) )
            {
                continue;
            }
            if ( !box )
            {
                box = { vertex.x, vertex.x, vertex.y, vertex.y };
            }
            auto& [lowX, highX, lowY, highY] = *box;
            lowX = std::min(lowX, vertex.x);
            highX = std::max(highX, vertex.x);
            lowY = std::min(lowY, vertex.y);
            highY = std::max(highY, vertex.y);
        }
    }
    return box ? std::hypot((*box)[1] - (*box)[0], (*box)[3] - (*box)[2]) : 24.0;
}

struct SkyUse
{
    bool drawn{};
    /// Sorted file names, each once.
    std::vector<std::string> materials{};
};

// Whether the level draws a sky, and the textures it draws more often as sky than on ordinary surfaces. The engine
// fogs every surface with a listed material as sky, so grass that also covers one sky surface must stay off the list.
SkyUse skyUseOf(const Level& level)
{
    constexpr std::string_view kExtension = ".mat";
    SkyUse out{};
    std::map<std::string, std::int64_t> balance{};
    for ( const Sector& sector : level.sectors )
    {
        for ( const Surface& surface : sector.surfaces )
        {
            if ( surface.geo == 0 )
            {
                continue;
            }
            const bool sky = (surface.surfaceFlags & (SF_SkyCeiling | SF_SkyHorizon)) != 0;
            out.drawn = out.drawn || sky;
            // The engine compares whole file names and never matches one without its extension.
            std::string name = levelFogLevelKey(surface.material);
            if ( name.size() > kExtension.size() && std::string_view(name).ends_with(kExtension) )
            {
                balance[std::move(name)] += sky ? 1 : -1;
            }
        }
    }
    for ( const auto& [name, more] : balance )
    {
        if ( more > 0 )
        {
            out.materials.push_back(name);
        }
    }
    return out;
}

template <typename Value>
void replaceField(std::optional<Value>& field, const std::optional<Value>& with)
{
    if ( with )
    {
        field = with;
    }
}

} // namespace

std::optional<LevelFogPreset> levelFogPresetFromName(const std::string_view name) noexcept
{
    constexpr std::array<std::pair<std::string_view, LevelFogPreset>, 5> kPresets{ {
        { "mist", LevelFogPreset::Mist },
        { "canyon", LevelFogPreset::Canyon },
        { "horror", LevelFogPreset::Horror },
        { "underwater", LevelFogPreset::Underwater },
        { "clear", LevelFogPreset::Clear },
    } };
    for ( const auto& [known, preset] : kPresets )
    {
        if ( name == known )
        {
            return preset;
        }
    }
    return std::nullopt;
}

LevelFogEntry scaffoldLevelFog(const Level& level, const LevelFogScaffoldOptions& options)
{
    LevelFogEntry entry{};
    const SkyUse use = skyUseOf(level);
    entry.skyMaterials = use.materials;
    // Without a sky surface the field does nothing.
    const auto sky = [&use](const float factor) { return use.drawn ? std::optional{ factor } : std::nullopt; };
    const auto farEnd = static_cast<float>(std::clamp(groundSpan(level) * 0.85, 8.0, 80.0));

    LevelFogPatch& base = entry.base;
    base.enabled = true;
    base.mode = LevelFogMode::Linear;
    base.radial = true;
    base.color = LevelFogColor{ 0.65f, 0.72f, 0.80f };
    base.start = 2.0f;
    base.end = farEnd;
    base.density = 0.05f;
    base.maxOpacity = 0.90f;
    base.skyFogFactor = sky(0.30f);
    base.emissiveAttenuation = 0.70f;
    base.transitionSec = 0.40f;
    switch ( options.preset )
    {
        case LevelFogPreset::Mist:
            break;
        case LevelFogPreset::Canyon:
            base.color = LevelFogColor{ 180.0f / 255.0f, 196.0f / 255.0f, 215.0f / 255.0f };
            base.radial = false;
            base.start = -2.0f;
            base.end = std::max(18.0f, farEnd);
            base.skyFogFactor = sky(0.35f);
            break;
        case LevelFogPreset::Horror:
            base.mode = LevelFogMode::Exp2;
            base.color = LevelFogColor{ 0.06f, 0.07f, 0.09f };
            base.start = 0.5f;
            base.end = 10.0f;
            base.density = 0.14f;
            base.maxOpacity = 0.96f;
            base.emissiveAttenuation = 0.50f;
            break;
        case LevelFogPreset::Underwater:
            base.color = kWaterColor;
            base.start = -1.0f;
            base.end = 5.0f;
            base.maxOpacity = 0.95f;
            base.skyFogFactor = sky(0.95f);
            break;
        case LevelFogPreset::Clear:
            base.enabled = false;
            base.mode = LevelFogMode::Off;
            break;
    }

    const LevelFogPatch& wanted = options.base;
    replaceField(base.enabled, wanted.enabled);
    replaceField(base.mode, wanted.mode);
    replaceField(base.radial, wanted.radial);
    replaceField(base.color, wanted.color);
    replaceField(base.start, wanted.start);
    replaceField(base.end, wanted.end);
    replaceField(base.density, wanted.density);
    replaceField(base.maxOpacity, wanted.maxOpacity);
    replaceField(base.skyFogFactor, wanted.skyFogFactor);
    replaceField(base.emissiveAttenuation, wanted.emissiveAttenuation);
    replaceField(base.transitionSec, wanted.transitionSec);
    if ( base.mode == LevelFogMode::Off )
    {
        base.enabled = false;
    }
    // Exp2 fog reads the density and no end, the others the end and no density.
    if ( base.mode == LevelFogMode::Exp2 )
    {
        base.end = wanted.end;
    }
    else
    {
        base.density = wanted.density;
    }

    if ( std::any_of(level.sectors.begin(), level.sectors.end(),
             [](const Sector& sector) { return (sector.flags & SECF_Underwater) != 0; }) )
    {
        LevelFogPatch water{};
        water.enabled = true;
        water.mode = LevelFogMode::Linear;
        water.color = kWaterColor;
        water.start = -1.0f;
        water.end = 4.5f;
        water.maxOpacity = 0.95f;
        water.skyFogFactor = sky(0.95f);
        water.transitionSec = 0.25f;
        entry.underwater = water;
    }
    return entry;
}

} // namespace sed::level
