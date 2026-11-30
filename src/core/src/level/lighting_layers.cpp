#include "sed/level/lighting_layers.hpp"

#include "sed/level/emissive_resolution.hpp"
#include "sed/level/light_limits.hpp"
#include "sed/level/ray_lighting.hpp"
#include "sed/text.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <set>
#include <unordered_set>

namespace sed::level
{
namespace
{

bool usesScalarAlphaLight(const Level& level) noexcept
{
    if ( level.kind == ProjectType::JKDF2 && level.extendedRgbLightingForJk )
    {
        return false;
    }
    return level.kind == ProjectType::JKDF2 || level.kind == ProjectType::DroidWorks;
}

bool isFiniteColor(const ColorF& c) noexcept
{
    return std::isfinite(c.r) && std::isfinite(c.g) && std::isfinite(c.b) && std::isfinite(c.a);
}

float clamp01(const float v) noexcept
{
    return std::isfinite(v) ? std::clamp(v, 0.0f, 1.0f) : 0.0f;
}

} // namespace

double evaluateSpotlightAttenuation(const SedLight& light, const TVector& toCorner) noexcept
{
    if ( !light.spotDirection.has_value() )
    {
        return 1.0;
    }
    const TVector& dir = *light.spotDirection;
    const double dirLen = dir.Length();
    const double cornerLen = toCorner.Length();
    if ( !(dirLen > 1e-9) || !(cornerLen > 1e-9) || !std::isfinite(dirLen) || !std::isfinite(cornerLen) )
    {
        return 1.0;
    }

    const double innerDeg = std::clamp(light.spotInnerConeDeg, 0.0, 180.0);
    const double outerDeg = std::clamp(std::max(light.spotOuterConeDeg, innerDeg), 0.0, 180.0);
    const double cosAngle = std::clamp(dir.Dot(toCorner) / (dirLen * cornerLen), -1.0, 1.0);
    const double cosInner = std::cos(innerDeg * std::numbers::pi / 180.0);
    const double cosOuter = std::cos(outerDeg * std::numbers::pi / 180.0);

    if ( cosAngle >= cosInner )
    {
        return 1.0;
    }
    if ( cosAngle <= cosOuter || !(cosInner > cosOuter + 1e-12) )
    {
        return 0.0;
    }
    const double t = std::clamp((cosAngle - cosOuter) / (cosInner - cosOuter), 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}

bool levelSetLightingAdjustment(
    Level& level,
    const SurfaceRef surfaceRef,
    const std::int32_t corner,
    const ColorF& delta,
    const bool overrideMode)
{
    if ( !isFiniteColor(delta) || surfaceRef.sector < 0
        || static_cast<std::size_t>(surfaceRef.sector) >= level.sectors.size() )
    {
        return false;
    }
    const Sector& sector = level.sectors[static_cast<std::size_t>(surfaceRef.sector)];
    if ( surfaceRef.surface < 0 || static_cast<std::size_t>(surfaceRef.surface) >= sector.surfaces.size() )
    {
        return false;
    }
    const Surface& surface = sector.surfaces[static_cast<std::size_t>(surfaceRef.surface)];
    if ( corner < 0 || static_cast<std::size_t>(corner) >= surface.texVertices.size() )
    {
        return false;
    }

    for ( LightingAdjustmentEntry& entry : level.lightingAdjustments )
    {
        if ( entry.sector == surfaceRef.sector && entry.surface == surfaceRef.surface && entry.corner == corner )
        {
            entry.delta = delta;
            entry.overrideMode = overrideMode;
            return true;
        }
    }
    level.lightingAdjustments.push_back(LightingAdjustmentEntry{
        surfaceRef.sector,
        surfaceRef.surface,
        corner,
        delta,
        overrideMode,
    });
    return true;
}

std::size_t levelCaptureLightingAdjustmentsFromBaseline(
    Level& authored,
    const Level& bakedBaseline,
    const std::span<const std::int32_t> sectorFilter,
    const float epsilon)
{
    std::unordered_set<std::int32_t> allowed(sectorFilter.begin(), sectorFilter.end());
    std::size_t captured = 0;
    const std::size_t secCount = std::min(authored.sectors.size(), bakedBaseline.sectors.size());
    for ( std::size_t s = 0; s < secCount; ++s )
    {
        const std::int32_t secIdx = static_cast<std::int32_t>(s);
        if ( !allowed.empty() && !allowed.contains(secIdx) )
        {
            continue;
        }
        const Sector& secAuth = authored.sectors[s];
        const Sector& secBase = bakedBaseline.sectors[s];
        const std::size_t surfCount = std::min(secAuth.surfaces.size(), secBase.surfaces.size());
        for ( std::size_t f = 0; f < surfCount; ++f )
        {
            const Surface& surfAuth = secAuth.surfaces[f];
            const Surface& surfBase = secBase.surfaces[f];
            const std::size_t cornerCount = std::min(surfAuth.texVertices.size(), surfBase.texVertices.size());
            for ( std::size_t c = 0; c < cornerCount; ++c )
            {
                const ColorF& a = surfAuth.texVertices[c].color;
                const ColorF& b = surfBase.texVertices[c].color;
                const ColorF diff{ a.r - b.r, a.g - b.g, a.b - b.b, a.a - b.a };
                if ( std::abs(diff.r) > epsilon || std::abs(diff.g) > epsilon
                    || std::abs(diff.b) > epsilon || std::abs(diff.a) > epsilon )
                {
                    if ( levelSetLightingAdjustment(
                            authored,
                            SurfaceRef{ secIdx, static_cast<std::int32_t>(f) },
                            static_cast<std::int32_t>(c),
                            diff,
                            false) )
                    {
                        ++captured;
                    }
                }
            }
        }
    }
    return captured;
}

std::size_t levelApplyLightingAdjustments(
    Level& level,
    const std::span<const std::int32_t> sectorFilter) noexcept
{
    if ( level.lightingAdjustments.empty() )
    {
        return 0;
    }
    std::unordered_set<std::int32_t> allowed(sectorFilter.begin(), sectorFilter.end());
    const bool scalar = usesScalarAlphaLight(level);
    std::size_t applied = 0;

    for ( const LightingAdjustmentEntry& adj : level.lightingAdjustments )
    {
        if ( adj.sector < 0 || static_cast<std::size_t>(adj.sector) >= level.sectors.size() )
        {
            continue;
        }
        if ( !allowed.empty() && !allowed.contains(adj.sector) )
        {
            continue;
        }
        Sector& sector = level.sectors[static_cast<std::size_t>(adj.sector)];
        if ( adj.surface < 0 || static_cast<std::size_t>(adj.surface) >= sector.surfaces.size() )
        {
            continue;
        }
        Surface& surface = sector.surfaces[static_cast<std::size_t>(adj.surface)];
        if ( adj.corner < 0 || static_cast<std::size_t>(adj.corner) >= surface.texVertices.size() )
        {
            continue;
        }
        ColorF& dst = surface.texVertices[static_cast<std::size_t>(adj.corner)].color;
        if ( adj.overrideMode )
        {
            if ( scalar )
            {
                const float g = clamp01(adj.delta.intensity());
                dst = ColorF{ g, g, g, g };
            }
            else
            {
                dst.r = clamp01(adj.delta.r);
                dst.g = clamp01(adj.delta.g);
                dst.b = clamp01(adj.delta.b);
            }
        }
        else
        {
            if ( scalar )
            {
                const float g = clamp01(dst.intensity() + adj.delta.intensity());
                dst = ColorF{ g, g, g, g };
            }
            else
            {
                dst.r = clamp01(dst.r + adj.delta.r);
                dst.g = clamp01(dst.g + adj.delta.g);
                dst.b = clamp01(dst.b + adj.delta.b);
            }
        }
        ++applied;
    }
    return applied;
}

std::size_t levelClearLightingAdjustments(
    Level& level,
    const std::span<const std::int32_t> sectorFilter)
{
    if ( sectorFilter.empty() )
    {
        const std::size_t count = level.lightingAdjustments.size();
        level.lightingAdjustments.clear();
        return count;
    }
    std::unordered_set<std::int32_t> target(sectorFilter.begin(), sectorFilter.end());
    const std::size_t before = level.lightingAdjustments.size();
    level.lightingAdjustments.erase(
        std::remove_if(
            level.lightingAdjustments.begin(),
            level.lightingAdjustments.end(),
            [&](const LightingAdjustmentEntry& entry)
            {
                return target.contains(entry.sector);
            }),
        level.lightingAdjustments.end());
    return before - level.lightingAdjustments.size();
}

namespace
{
void bakeTargetsWithProfile(
    Level& targetLevel,
    const std::span<const std::int32_t> sectors,
    const LastLightingBakeParameters& params,
    const std::span<const LightingEmissiveSurface> extraEmissives)
{
    LightingBakeOptions direct{};
    direct.angleShading = params.angleShading;
    direct.waterAbsorption = params.waterAbsorption;

    if ( params.rayTransport )
    {
        RayLightingOptions rayOpts{};
        rayOpts.samples = params.raySamples;
        rayOpts.bounces = params.rayBounces;
        rayOpts.reflectivity = params.rayReflectivity;
        rayOpts.skyIntensity = params.skyIntensity;
        rayOpts.skyColor = params.skyColor;
        rayOpts.direct = direct;
        const RayLightingResult rayRes = bakeRayLighting(targetLevel, sectors, rayOpts);
        if ( !rayRes.succeeded )
        {
            throw std::runtime_error(rayRes.message.empty() ? "Ray relight failed." : rayRes.message);
        }
    }
    else
    {
        std::vector<LightingEmissiveSurface> emissives(extraEmissives.begin(), extraEmissives.end());
        if ( params.skyIntensity > 0.0 && emissiveProfileValid(params.skyIntensity, params.skyRange) )
        {
            const auto sky = resolveSkyEmissiveSurfaces(
                targetLevel, params.skyColor, params.skyIntensity, params.skyRange);
            emissives.insert(emissives.end(), sky.surfaces.begin(), sky.surfaces.end());
        }
        if ( params.bounceStrength > 0.0 && emissiveProfileValid(params.bounceStrength, params.bounceRange) )
        {
            (void)levelCalcLightingNewWithBounce(
                targetLevel, sectors, emissives, params.bounceStrength, params.bounceRange, direct);
        }
        else
        {
            levelCalcLightingNew(targetLevel, sectors, emissives, direct);
        }
    }

    if ( params.hasLightLimits && targetLevel.kind != ProjectType::DroidWorks )
    {
        LightLimits limits{};
        limits.floor = params.lightFloor;
        limits.cap = params.lightCap;
        (void)applyLightLimits(targetLevel, limits);
    }
}
} // namespace

std::size_t levelBakeLightingSelectedSurfacesWithProfile(
    Level& level,
    const std::span<const SurfaceRef> surfaces,
    const LastLightingBakeParameters& bakeParams,
    const std::span<const LightingEmissiveSurface> emissives)
{
    std::set<std::pair<std::int32_t, std::int32_t>> selectedSet{};
    std::set<std::int32_t> touchedSectors{};
    for ( const SurfaceRef ref : surfaces )
    {
        if ( ref.sector < 0 || static_cast<std::size_t>(ref.sector) >= level.sectors.size() )
        {
            continue;
        }
        const Sector& sec = level.sectors[static_cast<std::size_t>(ref.sector)];
        if ( ref.surface < 0 || static_cast<std::size_t>(ref.surface) >= sec.surfaces.size() )
        {
            continue;
        }
        selectedSet.emplace(ref.sector, ref.surface);
        touchedSectors.insert(ref.sector);
    }
    if ( selectedSet.empty() )
    {
        return 0;
    }

    std::vector<std::int32_t> sectorList(touchedSectors.begin(), touchedSectors.end());
    Level snapshot = level;
    bakeTargetsWithProfile(snapshot, sectorList, bakeParams, emissives);

    std::size_t updated = 0;
    for ( const auto& [secIdx, surfIdx] : selectedSet )
    {
        level.sectors[static_cast<std::size_t>(secIdx)].surfaces[static_cast<std::size_t>(surfIdx)].texVertices =
            snapshot.sectors[static_cast<std::size_t>(secIdx)].surfaces[static_cast<std::size_t>(surfIdx)].texVertices;
        ++updated;
    }
    return updated;
}

std::size_t levelBakeLightingLayersWithProfile(
    Level& level,
    const std::span<const std::int32_t> layers,
    const LastLightingBakeParameters& bakeParams,
    const std::span<const LightingEmissiveSurface> emissives)
{
    std::unordered_set<std::int32_t> targetLayers(layers.begin(), layers.end());
    std::vector<std::int32_t> targetSectors{};
    for ( std::size_t i = 0; i < level.sectors.size(); ++i )
    {
        if ( targetLayers.contains(level.sectors[i].layer) )
        {
            targetSectors.push_back(static_cast<std::int32_t>(i));
        }
    }
    if ( targetSectors.empty() )
    {
        return 0;
    }
    Level snapshot = level;
    bakeTargetsWithProfile(snapshot, targetSectors, bakeParams, emissives);
    for ( const std::int32_t secIdx : targetSectors )
    {
        const auto s = static_cast<std::size_t>(secIdx);
        for ( std::size_t f = 0; f < level.sectors[s].surfaces.size(); ++f )
        {
            level.sectors[s].surfaces[f].texVertices = snapshot.sectors[s].surfaces[f].texVertices;
        }
    }
    return targetSectors.size();
}

std::size_t levelBakeLightingSelectedSurfaces(
    Level& level,
    const std::span<const SurfaceRef> surfaces,
    const std::span<const LightingEmissiveSurface> emissives,
    const LightingBakeOptions& options)
{
    std::set<std::pair<std::int32_t, std::int32_t>> selectedSet{};
    std::set<std::int32_t> touchedSectors{};
    for ( const SurfaceRef ref : surfaces )
    {
        if ( ref.sector < 0 || static_cast<std::size_t>(ref.sector) >= level.sectors.size() )
        {
            continue;
        }
        const Sector& sec = level.sectors[static_cast<std::size_t>(ref.sector)];
        if ( ref.surface < 0 || static_cast<std::size_t>(ref.surface) >= sec.surfaces.size() )
        {
            continue;
        }
        selectedSet.emplace(ref.sector, ref.surface);
        touchedSectors.insert(ref.sector);
    }
    if ( selectedSet.empty() )
    {
        return 0;
    }

    std::vector<std::int32_t> sectorList(touchedSectors.begin(), touchedSectors.end());
    Level snapshot = level;
    levelCalcLightingNew(snapshot, sectorList, emissives, options);

    std::size_t updated = 0;
    for ( const auto& [secIdx, surfIdx] : selectedSet )
    {
        level.sectors[static_cast<std::size_t>(secIdx)].surfaces[static_cast<std::size_t>(surfIdx)].texVertices =
            snapshot.sectors[static_cast<std::size_t>(secIdx)].surfaces[static_cast<std::size_t>(surfIdx)].texVertices;
        ++updated;
    }
    return updated;
}

std::size_t levelBakeLightingLayers(
    Level& level,
    const std::span<const std::int32_t> layers,
    const std::span<const LightingEmissiveSurface> emissives,
    const LightingBakeOptions& options)
{
    std::unordered_set<std::int32_t> targetLayers(layers.begin(), layers.end());
    std::vector<std::int32_t> targetSectors{};
    for ( std::size_t i = 0; i < level.sectors.size(); ++i )
    {
        if ( targetLayers.contains(level.sectors[i].layer) )
        {
            targetSectors.push_back(static_cast<std::int32_t>(i));
        }
    }
    if ( targetSectors.empty() )
    {
        return 0;
    }
    levelCalcLightingNew(level, targetSectors, emissives, options);
    return targetSectors.size();
}

bool levelSetEmissiveMaterialOverride(Level& level, const EmissiveMaterialOverride& entry)
{
    if ( entry.material.empty() || !isFiniteColor(entry.emission)
        || !std::isfinite(entry.intensity) || !std::isfinite(entry.range)
        || (entry.enabled && (entry.intensity <= 0.0 || entry.range <= 0.0)) )
    {
        return false;
    }
    const std::string key = sed::text::lowerAscii(entry.material);
    for ( EmissiveMaterialOverride& existing : level.emissiveMaterialOverrides )
    {
        if ( sed::text::lowerAscii(existing.material) == key )
        {
            existing = entry;
            return true;
        }
    }
    level.emissiveMaterialOverrides.push_back(entry);
    return true;
}

bool levelRemoveEmissiveMaterialOverride(Level& level, const std::string_view material)
{
    const std::string key = sed::text::lowerAscii(material);
    const std::size_t before = level.emissiveMaterialOverrides.size();
    level.emissiveMaterialOverrides.erase(
        std::remove_if(
            level.emissiveMaterialOverrides.begin(),
            level.emissiveMaterialOverrides.end(),
            [&](const EmissiveMaterialOverride& ov)
            {
                return sed::text::lowerAscii(ov.material) == key;
            }),
        level.emissiveMaterialOverrides.end());
    return level.emissiveMaterialOverrides.size() != before;
}

const EmissiveMaterialOverride* levelFindEmissiveMaterialOverride(
    const Level& level, const std::string_view material) noexcept
{
    const std::string key = sed::text::lowerAscii(material);
    for ( const EmissiveMaterialOverride& ov : level.emissiveMaterialOverrides )
    {
        if ( sed::text::lowerAscii(ov.material) == key )
        {
            return &ov;
        }
    }
    return nullptr;
}

} // namespace sed::level
