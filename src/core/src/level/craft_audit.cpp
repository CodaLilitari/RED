#include "sed/level/craft_audit.hpp"

#include "sed/assets/3do.hpp"
#include "sed/assets/cmp.hpp"
#include "sed/assets/episode.hpp"
#include "sed/assets/mat.hpp"
#include "sed/level/sealed_seams.hpp"
#include "sed/level/thing.hpp"
#include "sed/text.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <set>
#include <sstream>
#include <unordered_map>
#include <unordered_set>

namespace sed::level
{
namespace
{

constexpr std::size_t kMaxAssetReadBytes = 16u * 1024u * 1024u;

double polygonArea3d(const Sector& sec, const Surface& surf) noexcept
{
    if ( surf.vertices.size() < 3 ) return 0.0;
    const std::int32_t i0 = surf.vertices[0];
    if ( i0 < 0 || static_cast<std::size_t>(i0) >= sec.vertices.size() ) return 0.0;
    const Vertex& v0 = sec.vertices[static_cast<std::size_t>(i0)];
    const TVector p0{ v0.x, v0.y, v0.z };
    double area = 0.0;
    for ( std::size_t k = 1; k + 1 < surf.vertices.size(); ++k )
    {
        const std::int32_t i1 = surf.vertices[k];
        const std::int32_t i2 = surf.vertices[k + 1];
        if ( i1 < 0 || i2 < 0
            || static_cast<std::size_t>(i1) >= sec.vertices.size()
            || static_cast<std::size_t>(i2) >= sec.vertices.size() )
        {
            return 0.0;
        }
        const Vertex& v1 = sec.vertices[static_cast<std::size_t>(i1)];
        const Vertex& v2 = sec.vertices[static_cast<std::size_t>(i2)];
        const TVector e1{ v1.x - p0.x, v1.y - p0.y, v1.z - p0.z };
        const TVector e2{ v2.x - p0.x, v2.y - p0.y, v2.z - p0.z };
        area += 0.5 * e1.Cross(e2).Length();
    }
    return area;
}

TVector surfaceCentroid(const Sector& sec, const Surface& surf) noexcept
{
    if ( surf.vertices.empty() ) return {};
    TVector sum{};
    for ( const std::int32_t vi : surf.vertices )
    {
        if ( vi < 0 || static_cast<std::size_t>(vi) >= sec.vertices.size() ) return {};
        const Vertex& v = sec.vertices[static_cast<std::size_t>(vi)];
        sum.x += v.x;
        sum.y += v.y;
        sum.z += v.z;
    }
    const double inv = 1.0 / static_cast<double>(surf.vertices.size());
    return { sum.x * inv, sum.y * inv, sum.z * inv };
}

double directPointLightAt(const std::vector<SedLight>& lights, const TVector& point, const TVector& normal) noexcept
{
    double sum = 0.0;
    for ( const SedLight& l : lights )
    {
        if ( l.intensity <= 0.0 || l.range <= 1e-6 ) continue;
        // Skip multiply/sun flags for local point falloff approximation
        if ( (l.flags & 0x4) != 0 ) continue;
        const TVector toL{ l.position.x - point.x, l.position.y - point.y, l.position.z - point.z };
        const double dist = toL.Length();
        if ( dist <= 1e-9 || dist >= l.range ) continue;
        const double ndotl = std::max(0.0, (toL.x * normal.x + toL.y * normal.y + toL.z * normal.z) / dist);
        if ( ndotl <= 0.0 ) continue;
        const double atten = 1.0 - (dist / l.range);
        sum += ndotl * atten * atten * l.intensity * static_cast<double>(l.color.intensity());
    }
    return sum;
}

double rgbSaturation(const double r, const double g, const double b) noexcept
{
    const double mx = std::max({ r, g, b });
    const double mn = std::min({ r, g, b });
    if ( mx <= 1e-6 ) return 0.0;
    return (mx - mn) / mx;
}

double medianOf(std::vector<double> v)
{
    if ( v.empty() ) return 0.0;
    std::sort(v.begin(), v.end());
    const std::size_t mid = v.size() / 2;
    if ( v.size() % 2 == 1 ) return v[mid];
    return 0.5 * (v[mid - 1] + v[mid]);
}

bool isPlayerStartTemplate(const Level& level, const Thing& thing)
{
    const std::string lowerName = text::lowerAscii(thing.templateName.empty() ? thing.name : thing.templateName);
    if ( lowerName == "walkplayer" || lowerName == "kyle" ) return true;
    // Walk local template parent chain up to 8 hops
    std::string cur = lowerName;
    for ( int depth = 0; depth < 8 && !cur.empty(); ++depth )
    {
        bool found = false;
        for ( const ThingTemplate& tpl : level.templates )
        {
            if ( text::iequalsAscii(tpl.name, cur) )
            {
                const std::string parent = text::lowerAscii(tpl.parent);
                if ( parent == "walkplayer" ) return true;
                cur = parent;
                found = true;
                break;
            }
        }
        if ( !found ) break;
    }
    return false;
}

struct CachedMatAudit
{
    bool loaded{ false };
    std::int32_t width{ 64 };
    std::int32_t height{ 64 };
    std::int32_t storedMips{ 0 };
    double meanSaturation{ 0.0 };
};

CachedMatAudit inspectMatResource(
    const assets::ResourceLocator* resources,
    const assets::CmpPalette* masterPalette,
    const std::string& matName)
{
    CachedMatAudit out{};
    if ( resources == nullptr || matName.empty() || matName == "-" ) return out;
    const auto bytes = resources->tryReadBinary(matName, kMaxAssetReadBytes);
    if ( !bytes || bytes->empty() ) return out;
    try
    {
        const assets::MatPreviewCel preview = assets::MatFile::inspectPreviewCel(*bytes);
        out.loaded = true;
        out.width = preview.width > 0 ? preview.width : 64;
        out.height = preview.height > 0 ? preview.height : 64;
        out.storedMips = preview.storedMipLevels;

        double satSum = 0.0;
        std::size_t satCount = 0;
        if ( preview.kind == assets::MatPreviewKind::TrueColor && !preview.rgba.empty() )
        {
            for ( std::size_t i = 0; i + 3 < preview.rgba.rgba.size(); i += 4 )
            {
                if ( preview.rgba.rgba[i + 3] < 128 ) continue;
                satSum += rgbSaturation(
                    preview.rgba.rgba[i] / 255.0,
                    preview.rgba.rgba[i + 1] / 255.0,
                    preview.rgba.rgba[i + 2] / 255.0);
                ++satCount;
            }
        }
        else if ( preview.kind == assets::MatPreviewKind::Indexed && masterPalette != nullptr )
        {
            for ( const std::uint8_t idx : preview.indices )
            {
                if ( preview.keyed && idx == 0 ) continue;
                const assets::CmpColor c = (*masterPalette)[idx];
                satSum += rgbSaturation(c.r / 255.0, c.g / 255.0, c.b / 255.0);
                ++satCount;
            }
        }
        else if ( preview.kind == assets::MatPreviewKind::SolidIndexed && masterPalette != nullptr )
        {
            const assets::CmpColor c = (*masterPalette)[preview.solidColorIndex];
            satSum = rgbSaturation(c.r / 255.0, c.g / 255.0, c.b / 255.0);
            satCount = 1;
        }
        if ( satCount > 0 )
        {
            out.meanSaturation = satSum / static_cast<double>(satCount);
        }
    }
    catch ( ... )
    {
        out.loaded = false;
    }
    return out;
}

double surfaceMinHorizontalExtent(const Sector& sec, const Surface& surf) noexcept
{
    if ( surf.vertices.size() < 3 ) return 0.0;
    double bestMinSpan = std::numeric_limits<double>::infinity();
    const std::size_t n = surf.vertices.size();
    for ( std::size_t i = 0; i < n; ++i )
    {
        const Vertex& a = sec.vertices[static_cast<std::size_t>(surf.vertices[i])];
        const Vertex& b = sec.vertices[static_cast<std::size_t>(surf.vertices[(i + 1) % n])];
        const double dx = b.x - a.x;
        const double dy = b.y - a.y;
        const double len = std::hypot(dx, dy);
        if ( len < 1e-6 ) continue;
        // Normal perpendicular to edge in XY plane
        const double nx = -dy / len;
        const double ny = dx / len;
        double lo = std::numeric_limits<double>::infinity();
        double hi = -std::numeric_limits<double>::infinity();
        for ( const std::int32_t vi : surf.vertices )
        {
            const Vertex& v = sec.vertices[static_cast<std::size_t>(vi)];
            const double p = v.x * nx + v.y * ny;
            lo = std::min(lo, p);
            hi = std::max(hi, p);
        }
        bestMinSpan = std::min(bestMinSpan, hi - lo);
    }
    return std::isfinite(bestMinSpan) ? bestMinSpan : 0.0;
}

} // namespace

CraftAuditReport levelRunCraftAudit(
    const Level& level,
    const CraftAuditOptions& options)
{
    CraftAuditReport report{};
    const EngineProfileId profileId = options.engineProfile.value_or(defaultRetailProfileForLevel(level));
    const EngineProfileSpec& profile = engineProfileSpec(profileId);
    report.effectiveEngineProfile = profileId;
    report.health = levelComputeHealthMetrics(level);
    report.spareMaterialSlots = level.exportBufferExtras.materials;
    if ( options.mode == CraftAuditMode::Multiplayer )
    {
        report.multiplayer = true;
    }
    else if ( options.mode == CraftAuditMode::SinglePlayer )
    {
        report.multiplayer = false;
    }
    else
    {
        report.multiplayer = (report.health.playerStarts >= 2);
    }

    // Load optional master CMP palette & per-slot CMP header tints if resources are mounted.
    std::optional<assets::CmpPalette> masterPalette;
    std::vector<assets::CmpTint> cmpTints(level.colormaps.size());
    std::vector<bool> cmpTintLoaded(level.colormaps.size(), false);
    if ( options.resources != nullptr )
    {
        if ( !level.colormaps.empty() )
        {
            if ( const auto bytes = options.resources->tryReadBinary(level.colormaps[0], kMaxAssetReadBytes) )
            {
                masterPalette = assets::parseCmpPalette(*bytes);
            }
        }
        if ( !masterPalette )
        {
            if ( const auto bytes = options.resources->tryReadBinary("dflt.cmp", kMaxAssetReadBytes) )
            {
                masterPalette = assets::parseCmpPalette(*bytes);
            }
        }
        for ( std::size_t slot = 1; slot < level.colormaps.size(); ++slot )
        {
            if ( const auto bytes = options.resources->tryReadBinary(level.colormaps[slot], kMaxAssetReadBytes) )
            {
                if ( const auto t = assets::parseCmpTint(*bytes) )
                {
                    cmpTints[slot] = *t;
                    cmpTintLoaded[slot] = true;
                }
            }
        }
    }

    // Cache MAT inspection results by lowercased material name.
    std::unordered_map<std::string, CachedMatAudit> matCache;
    auto getMatAudit = [&](const std::string& matName) -> const CachedMatAudit& {
        const std::string key = text::lowerAscii(matName);
        auto it = matCache.find(key);
        if ( it != matCache.end() ) return it->second;
        auto [ins, _] = matCache.emplace(key, inspectMatResource(
            options.resources, masterPalette ? &(*masterPalette) : nullptr, matName));
        return ins->second;
    };

    // Identify sectors containing player starts.
    std::unordered_set<std::int32_t> startSectors;
    for ( const Thing& thing : level.things )
    {
        if ( thing.sector >= 0 && isPlayerStartTemplate(level, thing) )
        {
            startSectors.insert(thing.sector);
        }
    }

    // Per-surface / per-sector sweeps.
    std::vector<LightInterpolationTarget> interpTargets;
    double interpLossSum = 0.0;
    std::size_t interpLossCount = 0;

    std::vector<SurfaceRef> defaultMatSurfs;
    std::vector<SurfaceRef> nearCornerSurfs;
    std::vector<SurfaceRef> overCornerSurfs;
    std::vector<SurfaceRef> steepRampSurfs;
    std::vector<SurfaceRef> narrowTreadSurfs;
    std::vector<SurfaceRef> doubleTintSurfs;
    std::vector<SurfaceRef> skyExtraMipSurfs;
    std::vector<SurfaceRef> overRetailMipSurfs;
    std::vector<SurfaceRef> oversizedMultiMipSurfs;
    std::vector<std::int32_t> lowAmbient025Sectors;
    std::vector<std::int32_t> lowAmbient030Sectors;

    struct TpuSample
    {
        SurfaceRef ref{};
        double tpu{};
    };
    std::vector<TpuSample> tpuSamples;
    std::unordered_set<std::string> skyMatsSeen;
    std::unordered_set<std::string> overRetailMipsSeen;
    std::unordered_set<std::string> oversizedMultiMipsSeen;

    double minPlayableAmb = 1.0;
    double steepestNz = 1.0;
    double minTreadDepth = std::numeric_limits<double>::infinity();

    for ( std::size_t s = 0; s < level.sectors.size(); ++s )
    {
        const Sector& sec = level.sectors[s];
        const double secAmb = static_cast<double>(sec.ambient.intensity());
        bool hasWalkableDryFloor = false;
        const bool isUnderwater = (sec.flags & 0x2) != 0;

        // Check if this sector carries a chromatic CMP tint or explicit sector tint.
        bool sectorIsChromaticTinted = false;
        if ( !sec.tint.isRGBZero() && rgbSaturation(sec.tint.r, sec.tint.g, sec.tint.b) > 0.12 )
        {
            sectorIsChromaticTinted = true;
        }
        const std::int32_t cmpSlot = sec.colormapIndex;
        if ( cmpSlot > 0 && static_cast<std::size_t>(cmpSlot) < cmpTintLoaded.size() )
        {
            if ( cmpTintLoaded[static_cast<std::size_t>(cmpSlot)] )
            {
                const auto& ct = cmpTints[static_cast<std::size_t>(cmpSlot)];
                if ( rgbSaturation(ct.r, ct.g, ct.b) > 0.10 )
                {
                    sectorIsChromaticTinted = true;
                }
            }
            else if ( !sec.tint.isRGBZero() )
            {
                // Stacked non-master CMP + explicit sector tint without mounted CMP bytes.
                sectorIsChromaticTinted = true;
            }
        }

        // Collect vertical riser heights in this sector for stair-tread detection.
        std::vector<std::pair<double, double>> riserBands;
        for ( const Surface& surf : sec.surfaces )
        {
            if ( surf.adjoin.has_value() || surf.vertices.size() < 3 ) continue;
            if ( std::abs(surf.normal.z) < 0.2 )
            {
                double z0 = std::numeric_limits<double>::infinity();
                double z1 = -std::numeric_limits<double>::infinity();
                for ( const std::int32_t vi : surf.vertices )
                {
                    if ( vi < 0 || static_cast<std::size_t>(vi) >= sec.vertices.size() ) continue;
                    const double z = sec.vertices[static_cast<std::size_t>(vi)].z;
                    z0 = std::min(z0, z);
                    z1 = std::max(z1, z);
                }
                const double dz = z1 - z0;
                if ( dz >= 0.005 && dz <= 0.085 )
                {
                    riserBands.emplace_back(z0, z1);
                }
            }
        }

        for ( std::size_t f = 0; f < sec.surfaces.size(); ++f )
        {
            const Surface& surf = sec.surfaces[f];
            const SurfaceRef ref{ static_cast<std::int32_t>(s), static_cast<std::int32_t>(f) };
            const std::size_t corners = surf.vertices.size();
            report.maxSurfaceCorners = std::max(report.maxSurfaceCorners, corners);
            if ( corners > 24 )
            {
                overCornerSurfs.push_back(ref);
            }
            else if ( corners >= 18 )
            {
                nearCornerSurfs.push_back(ref);
            }

            if ( surf.adjoin.has_value() || surf.geo == 0 || corners < 3 )
            {
                continue;
            }

            const bool isSky = (surf.surfaceFlags & (SF_SkyHorizon | SF_SkyCeiling)) != 0;
            const std::string matLower = text::lowerAscii(surf.material);

            // Visible dflt.mat check
            if ( matLower == "dflt.mat" )
            {
                defaultMatSurfs.push_back(ref);
            }

            // Sky MAT mips == 1 check, >4 retail mip crash check, and double-tint detector
            bool matLoaded = false;
            if ( options.resources != nullptr && !matLower.empty() && matLower != "-" )
            {
                const CachedMatAudit& ma = getMatAudit(surf.material);
                if ( ma.loaded )
                {
                    matLoaded = true;
                    if ( isSky )
                    {
                        if ( skyMatsSeen.insert(matLower).second )
                        {
                            ++report.skyMatsChecked;
                            if ( ma.storedMips > 1 )
                            {
                                ++report.skyMatsWithExtraMips;
                                skyExtraMipSurfs.push_back(ref);
                            }
                        }
                    }
                    else if ( ma.storedMips > assets::kRetailMatMipLevels )
                    {
                        if ( overRetailMipsSeen.insert(matLower).second )
                        {
                            ++report.matsOverRetailMipLimit;
                            overRetailMipSurfs.push_back(ref);
                        }
                    }
                    if ( profile.isModern && std::max(ma.width, ma.height) > 256 && ma.storedMips > 1 )
                    {
                        if ( oversizedMultiMipsSeen.insert(matLower).second )
                        {
                            oversizedMultiMipSurfs.push_back(ref);
                        }
                    }

                    // Double-tint detector: chromatic CMP/sector tint x saturated MAT (> 0.35 mean HSV saturation).
                    if ( !isSky && sectorIsChromaticTinted && ma.meanSaturation > 0.35 )
                    {
                        doubleTintSurfs.push_back(ref);
                    }
                }
            }
            if ( !matLoaded && !isSky && sectorIsChromaticTinted && cmpSlot > 0 && !sec.tint.isRGBZero() )
            {
                doubleTintSurfs.push_back(ref);
            }

            // Walkable floor / ramp slope / stair tread checks
            if ( surf.normal.z > 0.50 )
            {
                if ( !isUnderwater )
                {
                    hasWalkableDryFloor = true;
                }
                if ( surf.normal.z < steepestNz )
                {
                    steepestNz = surf.normal.z;
                }
                if ( surf.normal.z <= 0.82 )
                {
                    steepRampSurfs.push_back(ref);
                }
                if ( surf.normal.z > 0.95 && !riserBands.empty() )
                {
                    // Check if this horizontal tread sits atop a short step riser (0.005..0.085)
                    double zMean = 0.0;
                    for ( const std::int32_t vi : surf.vertices )
                    {
                        zMean += sec.vertices[static_cast<std::size_t>(vi)].z;
                    }
                    zMean /= static_cast<double>(corners);
                    bool adjacentToRiser = false;
                    for ( const auto& [rz0, rz1] : riserBands )
                    {
                        if ( std::abs(zMean - rz1) < 0.008 || std::abs(zMean - rz0) < 0.008 )
                        {
                            adjacentToRiser = true;
                            break;
                        }
                    }
                    if ( adjacentToRiser )
                    {
                        const double span = surfaceMinHorizontalExtent(sec, surf);
                        if ( span > 1e-4 )
                        {
                            minTreadDepth = std::min(minTreadDepth, span);
                            if ( span < 0.09 )
                            {
                                narrowTreadSurfs.push_back(ref);
                            }
                        }
                    }
                }
            }

            // Texel density (texels per world unit) on textured non-sky surfaces
            if ( !isSky && surf.geo >= 4 && surf.texVertices.size() == corners )
            {
                double matW = 64.0;
                double matH = 64.0;
                if ( options.resources != nullptr && !matLower.empty() && matLower != "-" )
                {
                    const CachedMatAudit& ma = getMatAudit(surf.material);
                    if ( ma.loaded )
                    {
                        matW = static_cast<double>(ma.width);
                        matH = static_cast<double>(ma.height);
                    }
                }
                const double scaleU = (level.uvCoordinateSpace == UvCoordinateSpace::Normalized) ? matW : 1.0;
                const double scaleV = (level.uvCoordinateSpace == UvCoordinateSpace::Normalized) ? matH : 1.0;
                double tpuWeighted = 0.0;
                double edgeLenSum = 0.0;
                for ( std::size_t i = 0; i < corners; ++i )
                {
                    const std::size_t j = (i + 1) % corners;
                    const Vertex& a = sec.vertices[static_cast<std::size_t>(surf.vertices[i])];
                    const Vertex& b = sec.vertices[static_cast<std::size_t>(surf.vertices[j])];
                    const double d3 = std::sqrt((b.x - a.x) * (b.x - a.x)
                        + (b.y - a.y) * (b.y - a.y) + (b.z - a.z) * (b.z - a.z));
                    if ( d3 < 1e-4 ) continue;
                    const double du = (surf.texVertices[j].u - surf.texVertices[i].u) * scaleU;
                    const double dv = (surf.texVertices[j].v - surf.texVertices[i].v) * scaleV;
                    const double dUV = std::hypot(du, dv);
                    if ( dUV > 1e-4 )
                    {
                        tpuWeighted += dUV;
                        edgeLenSum += d3;
                    }
                }
                if ( edgeLenSum > 1e-4 )
                {
                    tpuSamples.push_back({ ref, tpuWeighted / edgeLenSum });
                }
            }

            // Holocron interior-vs-corner light interpolation loss check:
            // compares direct illumination at face centroid vs average direct illumination at corners.
            if ( !isSky && surf.light != 0 && !level.lights.empty() && surf.texVertices.size() == corners )
            {
                const TVector center = surfaceCentroid(sec, surf);
                const double faceExtra = static_cast<double>(surf.extraLight.intensity());
                const double cDirect = directPointLightAt(level.lights, center, surf.normal);
                const double cExpected = std::clamp(secAmb + faceExtra + cDirect, 0.0, 1.0);
                double cornerExpectedSum = 0.0;
                for ( const std::int32_t vi : surf.vertices )
                {
                    const Vertex& v = sec.vertices[static_cast<std::size_t>(vi)];
                    const double vDirect = directPointLightAt(level.lights, { v.x, v.y, v.z }, surf.normal);
                    cornerExpectedSum += std::clamp(secAmb + faceExtra + vDirect, 0.0, 1.0);
                }
                const double cornerMeanExpected = cornerExpectedSum / static_cast<double>(corners);
                const double loss = std::max(0.0, cExpected - cornerMeanExpected);
                interpLossSum += loss;
                ++interpLossCount;
                report.maxLightInterpolationLoss = std::max(report.maxLightInterpolationLoss, loss);
                if ( loss > 0.08 )
                {
                    interpTargets.push_back({
                        ref,
                        cornerMeanExpected,
                        cExpected,
                        loss,
                        polygonArea3d(sec, surf)
                    });
                }
            }
        }

        if ( hasWalkableDryFloor || startSectors.contains(static_cast<std::int32_t>(s)) )
        {
            ++report.playableSectorsChecked;
            minPlayableAmb = std::min(minPlayableAmb, secAmb);
            if ( secAmb < 0.25 - 1e-6 )
            {
                lowAmbient025Sectors.push_back(static_cast<std::int32_t>(s));
            }
            else if ( secAmb < 0.30 - 1e-6 )
            {
                lowAmbient030Sectors.push_back(static_cast<std::int32_t>(s));
            }
        }
    }

    report.minPlayableSectorAmbient = report.playableSectorsChecked > 0 ? minPlayableAmb : 0.0;
    report.sectorsBelowAmbient025 = lowAmbient025Sectors.size();
    report.sectorsBelowAmbient030 = lowAmbient030Sectors.size();
    report.visibleDefaultMatSurfaces = defaultMatSurfs.size();
    report.surfacesNearCornerLimit = nearCornerSurfs.size();
    report.surfacesOverCornerLimit = overCornerSurfs.size();
    report.steepRampSurfaces = steepRampSurfs.size();
    report.steepestWalkableNormalZ = steepestNz;
    report.narrowStairTreads = narrowTreadSurfs.size();
    report.minStairTreadDepth = std::isfinite(minTreadDepth) ? minTreadDepth : 0.0;
    report.doubleTintSurfaces = doubleTintSurfs.size();

    if ( interpLossCount > 0 )
    {
        report.meanLightInterpolationLoss = interpLossSum / static_cast<double>(interpLossCount);
    }
    std::sort(interpTargets.begin(), interpTargets.end(),
        [](const LightInterpolationTarget& a, const LightInterpolationTarget& b) {
            if ( std::abs(a.interpolationLoss - b.interpolationLoss) > 1e-6 )
                return a.interpolationLoss > b.interpolationLoss;
            return a.surfaceArea > b.surfaceArea;
        });
    if ( interpTargets.size() > options.maxLightTargets )
    {
        interpTargets.resize(options.maxLightTargets);
    }
    report.lightSubdivisionTargets = std::move(interpTargets);

    // Texel density median and >25% outlier detection
    std::vector<SurfaceRef> tpuOutlierSurfs;
    if ( !tpuSamples.empty() )
    {
        std::vector<double> values;
        values.reserve(tpuSamples.size());
        for ( const TpuSample& ts : tpuSamples ) values.push_back(ts.tpu);
        report.medianTexelsPerUnit = medianOf(std::move(values));
        if ( report.medianTexelsPerUnit > 1e-4 )
        {
            const double lo = report.medianTexelsPerUnit * 0.75;
            const double hi = report.medianTexelsPerUnit * 1.25;
            for ( const TpuSample& ts : tpuSamples )
            {
                if ( ts.tpu < lo || ts.tpu > hi )
                {
                    tpuOutlierSurfs.push_back(ts.ref);
                }
            }
            report.texelDensityOutliers = tpuOutlierSurfs.size();
            report.texelDensityOutlierShare = static_cast<double>(tpuOutlierSurfs.size())
                / static_cast<double>(tpuSamples.size());
        }
    }

    // Cross-sector 3DO ambient continuity check:
    // If a 3DO Thing actually crosses (or sits right on) a portal between two sectors with
    // |ambientA - ambientB| > 0.05, retail draws the entire 3DO at its owning sector's ambient,
    // creating a jarring brightness seam across the portal. When resources are mounted, inspect the
    // 3DO's real world-rotated AABB corners instead of relying solely on spherical `size` (so thin
    // mitred wall reliefs that never cross their bay portal do not false-positive).
    struct CachedModelBounds
    {
        bool loaded{ false };
        TVector lo{};
        TVector hi{};
    };
    std::unordered_map<std::string, CachedModelBounds> modelBoundsCache;
    auto getModelBounds = [&](const std::string& modelName) -> const CachedModelBounds& {
        const std::string key = text::lowerAscii(modelName);
        auto it = modelBoundsCache.find(key);
        if ( it != modelBoundsCache.end() ) return it->second;
        CachedModelBounds b{};
        if ( options.resources != nullptr )
        {
            if ( const auto bytes = options.resources->tryReadBinary(modelName, kMaxAssetReadBytes) )
            {
                try
                {
                    assets::Model3doLoadOptions lo{};
                    lo.applyHierarchyTransforms = true;
                    const assets::Model3do m = assets::loadFrom3DO(*bytes, lo);
                    TVector mn{ std::numeric_limits<double>::infinity(), std::numeric_limits<double>::infinity(), std::numeric_limits<double>::infinity() };
                    TVector mx{ -std::numeric_limits<double>::infinity(), -std::numeric_limits<double>::infinity(), -std::numeric_limits<double>::infinity() };
                    bool any = false;
                    for ( const auto& mesh : m.meshes )
                    {
                        for ( const auto& v : mesh.vertices )
                        {
                            mn.x = std::min(mn.x, v.x); mn.y = std::min(mn.y, v.y); mn.z = std::min(mn.z, v.z);
                            mx.x = std::max(mx.x, v.x); mx.y = std::max(mx.y, v.y); mx.z = std::max(mx.z, v.z);
                            any = true;
                        }
                    }
                    if ( any )
                    {
                        b.loaded = true;
                        b.lo = mn;
                        b.hi = mx;
                    }
                }
                catch ( ... ) {}
            }
        }
        auto [ins, _] = modelBoundsCache.emplace(key, b);
        return ins->second;
    };

    std::vector<std::int32_t> seamThings;
    for ( std::size_t ti = 0; ti < level.things.size(); ++ti )
    {
        const Thing& thing = level.things[ti];
        if ( thing.sector < 0 || static_cast<std::size_t>(thing.sector) >= level.sectors.size() ) continue;
        if ( isPlayerStartTemplate(level, thing) ) continue;
        const TplValue* modelVal = thingFindValue(level, nullptr, thing, "model3d");
        if ( !modelVal ) modelVal = thingFindValue(level, nullptr, thing, "model3do");
        if ( !modelVal ) continue;
        const std::string modelName = modelVal->asString();
        if ( modelName.empty() || text::iequalsAscii(modelName, "none") ) continue;

        double reach = 0.35;
        if ( const TplValue* sz = thingFindValue(level, nullptr, thing, "size") )
        {
            const double parsed = sz->floatValue > 0.0 ? sz->floatValue : 0.0;
            if ( parsed > 0.0 ) reach = std::clamp(parsed, 0.15, 1.5);
            else
            {
                try { reach = std::clamp(std::stod(sz->asString()), 0.15, 1.5); } catch ( ... ) {}
            }
        }
        const CachedModelBounds& mb = getModelBounds(modelName);
        std::array<TVector, 8> worldCorners{};
        if ( mb.loaded )
        {
            constexpr double kDegToRad = 3.14159265358979323846 / 180.0;
            const double rad = thing.yaw * kDegToRad;
            const double cy = std::cos(rad);
            const double sy = std::sin(rad);
            const double xs[2]{ mb.lo.x, mb.hi.x };
            const double ys[2]{ mb.lo.y, mb.hi.y };
            const double zs[2]{ mb.lo.z, mb.hi.z };
            std::size_t idx = 0;
            for ( int ix = 0; ix < 2; ++ix )
                for ( int iy = 0; iy < 2; ++iy )
                    for ( int iz = 0; iz < 2; ++iz )
                        worldCorners[idx++] = {
                            thing.x + xs[ix] * cy - ys[iy] * sy,
                            thing.y + xs[ix] * sy + ys[iy] * cy,
                            thing.z + zs[iz]
                        };
        }

        const Sector& sec = level.sectors[static_cast<std::size_t>(thing.sector)];
        const double ambA = static_cast<double>(sec.ambient.intensity());
        bool hasSeam = false;
        for ( const Surface& surf : sec.surfaces )
        {
            if ( !surf.adjoin.has_value() || surf.vertices.size() < 3 ) continue;
            const std::int32_t nb = surf.adjoin->sector;
            if ( nb < 0 || static_cast<std::size_t>(nb) >= level.sectors.size() || nb == thing.sector ) continue;
            const double ambB = static_cast<double>(level.sectors[static_cast<std::size_t>(nb)].ambient.intensity());
            if ( std::abs(ambA - ambB) <= 0.05 + 1e-6 ) continue;

            // Compute inward portal normal (pointing into owning sector `sec`) and portal AABB.
            const TVector pc = surfaceCentroid(sec, surf);
            TVector pLo{ std::numeric_limits<double>::infinity(), std::numeric_limits<double>::infinity(), std::numeric_limits<double>::infinity() };
            TVector pHi{ -std::numeric_limits<double>::infinity(), -std::numeric_limits<double>::infinity(), -std::numeric_limits<double>::infinity() };
            for ( const std::int32_t vi : surf.vertices )
            {
                const Vertex& v = sec.vertices[static_cast<std::size_t>(vi)];
                pLo.x = std::min(pLo.x, v.x); pLo.y = std::min(pLo.y, v.y); pLo.z = std::min(pLo.z, v.z);
                pHi.x = std::max(pHi.x, v.x); pHi.y = std::max(pHi.y, v.y); pHi.z = std::max(pHi.z, v.z);
            }
            TVector nIn = surf.normal;
            // Verify sign points from portal toward Thing origin (which sits inside `sec`).
            const TVector toThing{ thing.x - pc.x, thing.y - pc.y, thing.z - pc.z };
            if ( toThing.Dot(nIn) < 0.0 )
            {
                nIn = { -nIn.x, -nIn.y, -nIn.z };
            }

            if ( mb.loaded )
            {
                // True geometric check: does any corner of the 3DO's oriented AABB poke > 0.02 JKU
                // past the portal plane AND overlap the portal's bounding box?
                bool pokesPastPlane = false;
                TVector mLo{ std::numeric_limits<double>::infinity(), std::numeric_limits<double>::infinity(), std::numeric_limits<double>::infinity() };
                TVector mHi{ -std::numeric_limits<double>::infinity(), -std::numeric_limits<double>::infinity(), -std::numeric_limits<double>::infinity() };
                for ( const TVector& wc : worldCorners )
                {
                    mLo.x = std::min(mLo.x, wc.x); mLo.y = std::min(mLo.y, wc.y); mLo.z = std::min(mLo.z, wc.z);
                    mHi.x = std::max(mHi.x, wc.x); mHi.y = std::max(mHi.y, wc.y); mHi.z = std::max(mHi.z, wc.z);
                    const double signedDist = (wc.x - pc.x) * nIn.x + (wc.y - pc.y) * nIn.y + (wc.z - pc.z) * nIn.z;
                    if ( signedDist < -0.02 )
                    {
                        pokesPastPlane = true;
                    }
                }
                const bool overlapsPortalBox =
                    mHi.x >= pLo.x - 0.02 && mLo.x <= pHi.x + 0.02
                    && mHi.y >= pLo.y - 0.02 && mLo.y <= pHi.y + 0.02
                    && mHi.z >= pLo.z - 0.02 && mLo.z <= pHi.z + 0.02;
                if ( pokesPastPlane && overlapsPortalBox )
                {
                    hasSeam = true;
                    break;
                }
            }
            else
            {
                const double planeDist = std::abs(toThing.Dot(nIn));
                const bool nearPortalBox =
                    thing.x >= pLo.x - reach && thing.x <= pHi.x + reach
                    && thing.y >= pLo.y - reach && thing.y <= pHi.y + reach
                    && thing.z >= pLo.z - reach && thing.z <= pHi.z + reach;
                if ( planeDist <= reach && nearPortalBox )
                {
                    hasSeam = true;
                    break;
                }
            }
        }
        if ( hasSeam )
        {
            seamThings.push_back(static_cast<std::int32_t>(ti));
        }
    }
    report.crossSector3doAmbientSeams = seamThings.size();

    // T-junction count via inspectSealedSeams
    {
        SealedSeamLimits limits{};
        const SealedSeamReport seams = inspectSealedSeams(level, limits);
        report.tJunctionScanComplete = (seams.status == SealedSeamStatus::Complete);
        report.tJunctionCount = seams.issues.size();
    }

    // episode.jk TYPE 2 check (either explicit option or from mounted resources)
    if ( options.episodeType.has_value() )
    {
        report.episodeTypeChecked = true;
        report.episodeType = *options.episodeType;
    }
    else if ( options.resources != nullptr )
    {
        if ( const auto epBytes = options.resources->tryReadBinary("episode.jk", 1024u * 1024u) )
        {
            try
            {
                const std::string epText(reinterpret_cast<const char*>(epBytes->data()), epBytes->size());
                std::istringstream epIn(epText);
                const assets::EpisodeFile ep = assets::loadFromEpisodeJk(epIn);
                report.episodeTypeChecked = true;
                report.episodeType = ep.type;
            }
            catch ( ... )
            {
            }
        }
    }

    // Assemble structured findings and compute quantitative craftScore (0..100).
    int score = 100;
    auto addFinding = [&](
        std::string code,
        const CraftFindingSeverity sev,
        std::string category,
        std::string metric,
        const double value,
        std::string target,
        std::string message,
        const int penalty,
        std::vector<SurfaceRef> surfs = {},
        std::vector<std::int32_t> secs = {},
        std::vector<std::int32_t> things = {})
    {
        if ( sev == CraftFindingSeverity::Error ) ++report.errorCount;
        else if ( sev == CraftFindingSeverity::Warning ) ++report.warningCount;
        else ++report.advisoryCount;
        score -= penalty;
        if ( surfs.size() > 16 ) surfs.resize(16);
        if ( secs.size() > 16 ) secs.resize(16);
        if ( things.size() > 16 ) things.resize(16);
        report.findings.push_back(CraftAuditFinding{
            std::move(code), sev, std::move(category), std::move(metric),
            value, std::move(target), std::move(message),
            std::move(surfs), std::move(secs), std::move(things)
        });
    };

    // 1. Lighting & Contrast (Massassi 3,680-level findings)
    if ( report.health.medianCornerLight >= 0.85 )
    {
        addFinding("lighting-flat-bright", CraftFindingSeverity::Warning, "lighting",
            "medianCornerLight", report.health.medianCornerLight, "0.30..0.70 (Massassi admired ~0.50)",
            "Median surface corner light is near fullbright — bake lighting with contrast instead of flat brightness.",
            10);
    }
    else if ( report.health.medianCornerLight <= 0.15 && report.health.surfaces > 0 )
    {
        addFinding("lighting-too-dark", CraftFindingSeverity::Warning, "lighting",
            "medianCornerLight", report.health.medianCornerLight, "0.30..0.70",
            "Median surface corner light is extremely dark; check light ranges and sector ambient.",
            6);
    }
    if ( report.health.shadowSurfaceShare < 0.15 && report.health.surfaces > 0 )
    {
        addFinding("lighting-low-shadow-share", CraftFindingSeverity::Warning, "lighting",
            "shadowSurfaceShare", report.health.shadowSurfaceShare, ">= 0.15 (Massassi admired 0.29..0.37)",
            "Too few surfaces sit in shadow (< 0.35); admired levels keep ~29-37% of faces in shadow for value hierarchy.",
            8);
    }
    if ( report.health.lightContrastP90MinusP10 < 0.35 && report.health.surfaces > 0 )
    {
        addFinding("lighting-low-contrast", CraftFindingSeverity::Warning, "lighting",
            "lightContrastP90MinusP10", report.health.lightContrastP90MinusP10, ">= 0.35 (Massassi admired ~0.61)",
            "Dynamic light range (p90 - p10) is flat; introduce key pools of light and dark recesses.",
            8);
    }
    if ( report.health.meanWithinSurfaceLightFalloff < 0.08 && report.health.surfaces > 0 )
    {
        addFinding("lighting-low-surface-gradient", CraftFindingSeverity::Advisory, "lighting",
            "meanWithinSurfaceLightFalloff", report.health.meanWithinSurfaceLightFalloff, ">= 0.08 (Massassi admired ~0.13)",
            "Mean light gradient across individual surfaces is low; subdivide large walls/floors near lights.",
            3);
    }
    if ( report.maxLightInterpolationLoss > 0.25 )
    {
        std::vector<SurfaceRef> topSurfs;
        for ( const auto& t : report.lightSubdivisionTargets ) topSurfs.push_back(t.surface);
        addFinding("lighting-interpolation-loss", CraftFindingSeverity::Warning, "lighting",
            "maxLightInterpolationLoss", report.maxLightInterpolationLoss, "<= 0.25",
            "Large unsubdivided surfaces sit directly under lights, losing interior brightness to vertex-only Gouraud interpolation (see lightSubdivisionTargets).",
            5, std::move(topSurfs));
    }

    // 2. Playable ambient floor & 3DO cross-sector continuity
    if ( report.sectorsBelowAmbient025 > 0 )
    {
        addFinding("ambient-below-025", CraftFindingSeverity::Warning, "lighting",
            "sectorsBelowAmbient025", static_cast<double>(report.sectorsBelowAmbient025), "0 (playable ambient >= 0.25/0.30)",
            "Playable dry sectors have ambient < 0.25, causing unreadable player/3DO silhouettes in retail 8-bit and hardware modes.",
            6, {}, lowAmbient025Sectors);
    }
    else if ( report.sectorsBelowAmbient030 > 0 )
    {
        addFinding("ambient-below-030", CraftFindingSeverity::Advisory, "lighting",
            "sectorsBelowAmbient030", static_cast<double>(report.sectorsBelowAmbient030), "0 (recommended >= 0.30)",
            "Some playable dry sectors have ambient between 0.25 and 0.30.",
            2, {}, lowAmbient030Sectors);
    }
    if ( report.crossSector3doAmbientSeams > 0 )
    {
        addFinding("3do-cross-sector-ambient-seam", CraftFindingSeverity::Warning, "lighting",
            "crossSector3doAmbientSeams", static_cast<double>(report.crossSector3doAmbientSeams), "0 (|ambientA - ambientB| <= 0.05)",
            "3DO Things near portals straddle sectors with ambient jump > 0.05; clip models with model-clip-sectors or match sector ambients.",
            5, {}, {}, seamThings);
    }
    if ( report.doubleTintSurfaces > 0 )
    {
        addFinding("material-double-tint", CraftFindingSeverity::Warning, "materials",
            "doubleTintSurfaces", static_cast<double>(report.doubleTintSurfaces), "0",
            "Tinted colormap/sector multiplies already-saturated MATs (double-tint muddy color crush); use neutral greyscale/low-sat MATs under tinted CMPs.",
            5, doubleTintSurfs);
    }

    // 3. Materials, dflt.mat, texel density, sky mips, spare slots
    if ( report.visibleDefaultMatSurfaces > 0 )
    {
        addFinding("material-visible-dflt", CraftFindingSeverity::Error, "materials",
            "visibleDefaultMatSurfaces", static_cast<double>(report.visibleDefaultMatSurfaces), "0",
            "Visible solid surfaces still use placeholder dflt.mat.",
            15, defaultMatSurfs);
    }
    if ( report.health.topMaterialShare > 0.40 && report.health.surfaces > 0 )
    {
        addFinding("material-dominant-share", CraftFindingSeverity::Warning, "materials",
            "topMaterialShare", report.health.topMaterialShare, "<= 0.40 (Massassi admired 0.31..0.40)",
            "A single material covers more than 40% of visible faces; add trim, plinth, cornice, and secondary material breaks.",
            7);
    }
    if ( report.texelDensityOutlierShare > 0.25 && tpuSamples.size() >= 8 )
    {
        addFinding("uv-texel-density-outliers", CraftFindingSeverity::Warning, "uv",
            "texelDensityOutlierShare", report.texelDensityOutlierShare, "<= 0.25 (within +/-25% of median tpu)",
            "Over 25% of textured surfaces deviate >25% from median texel density; normalize UV scale across architecture.",
            5, tpuOutlierSurfs);
    }
    if ( report.skyMatsWithExtraMips > 0 )
    {
        addFinding("sky-mat-extra-mips", CraftFindingSeverity::Error, "materials",
            "skyMatsWithExtraMips", static_cast<double>(report.skyMatsWithExtraMips), "0 (sky MATs must have mips == 1)",
            "Sky surfaces reference MATs with >1 mip level; retail JK sky projection blurs/seams mipmapped sky MATs.",
            12, skyExtraMipSurfs);
    }
    if ( report.matsOverRetailMipLimit > 0 )
    {
        if ( profile.isRetail )
        {
            addFinding("mat-over-retail-mip-limit", CraftFindingSeverity::Error, "materials",
                "matsOverRetailMipLimit", static_cast<double>(report.matsOverRetailMipLimit), "0 (<= 4 mips for retail JK.EXE)",
                "MATs declare >4 mip levels, which overflows JK.EXE 1.01's 4-slot heap texture record.",
                15, overRetailMipSurfs);
        }
        else
        {
            addFinding("mat-extra-resident-mips", CraftFindingSeverity::Advisory, "materials",
                "matsOverRetailMipLimit", static_cast<double>(report.matsOverRetailMipLimit), "<= 4 resident mips",
                "MATs declare >4 disk mip levels; OpenJKDF2/JKWeb keep only 4 resident mips per cel.",
                0, overRetailMipSurfs);
        }
    }
    if ( profile.isModern && !oversizedMultiMipSurfs.empty() )
    {
        addFinding("oversized-mat-extra-mips", CraftFindingSeverity::Warning, "materials",
            "oversizedMultiMipMaterials", static_cast<double>(oversizedMultiMipSurfs.size()), "0 (>256px MATs must store 1 mip)",
            "Oversized (>256px) MATs store >1 mip level; author oversized MATs with 1 mip and a 256-unit UV domain (std3D_GetValidDimension).",
            4, oversizedMultiMipSurfs);
    }

    // 4. Geometry & engine safety
    if ( report.surfacesOverCornerLimit > 0 )
    {
        addFinding("geometry-over-24-corners", CraftFindingSeverity::Error, "geometry",
            "surfacesOverCornerLimit", static_cast<double>(report.surfacesOverCornerLimit), "0 (<= 24 corners)",
            "Surfaces exceed JK's hard 24-corner polygon limit and will crash or refuse to load.",
            15, overCornerSurfs);
    }
    else if ( report.surfacesNearCornerLimit > 0 )
    {
        addFinding("geometry-near-24-corners", CraftFindingSeverity::Warning, "geometry",
            "surfacesNearCornerLimit", static_cast<double>(report.surfacesNearCornerLimit), "0 (< 18 corners)",
            "Surfaces have 18..24 corners (near JK's 24-corner ceiling); use horizontal-first carveWallFixture or split faces.",
            4, nearCornerSurfs);
    }
    if ( report.tJunctionCount > 0 )
    {
        addFinding("geometry-t-junctions", CraftFindingSeverity::Warning, "geometry",
            "tJunctionCount", static_cast<double>(report.tJunctionCount), "0",
            "Unconformed T-junction sealed seams detected; run conformSeams before final bake to avoid pinhole cracks.",
            6);
    }

    // 5. Traversal, verticality, loops & MP flow
    if ( report.steepRampSurfaces > 0 )
    {
        addFinding("traversal-steep-ramp", CraftFindingSeverity::Warning, "traversal",
            "steepRampSurfaces", static_cast<double>(report.steepRampSurfaces), "0 (walkable normal.z > 0.82)",
            "Walkable ramp surfaces have normal.z <= 0.82 (retail slides uncontrollably at <= 0.80 / rise:run >= 0.75).",
            6, steepRampSurfs);
    }
    if ( report.narrowStairTreads > 0 )
    {
        addFinding("traversal-narrow-stair-tread", CraftFindingSeverity::Warning, "traversal",
            "narrowStairTreads", static_cast<double>(report.narrowStairTreads), "0 (tread depth >= 0.09 JKU)",
            "Stair treads narrower than 0.09 JKU snag player step-up physics.",
            5, narrowTreadSurfs);
    }
    if ( report.health.distinctFloorHeights < 8 && report.health.sectors >= 8 )
    {
        addFinding("layout-low-verticality", CraftFindingSeverity::Advisory, "layout",
            "distinctFloorHeights", static_cast<double>(report.health.distinctFloorHeights), ">= 8 (Massassi admired 10..12)",
            "Low floor-height variety; add multi-storey terraces, overlooks, and vertical traversal.",
            4);
    }
    if ( report.health.sectorLoopsPer100Sectors < 45.0 && report.health.sectors >= 6 )
    {
        addFinding("layout-low-loop-ratio", CraftFindingSeverity::Advisory, "layout",
            "sectorLoopsPer100Sectors", report.health.sectorLoopsPer100Sectors, ">= 45 (Massassi admired 54..86)",
            "Sector graph has low loop density (corridor/tree layout); add flanking loops and vertical return paths.",
            4);
    }

    if ( report.multiplayer )
    {
        if ( report.health.floorAreaPerStart > 0.0
            && (report.health.floorAreaPerStart < 8.0 || report.health.floorAreaPerStart > 40.0) )
        {
            addFinding("mp-floor-per-start", CraftFindingSeverity::Warning, "multiplayer",
                "floorAreaPerStart", report.health.floorAreaPerStart, "8..40 JKU^2/start (Massassi admired ~17)",
                report.health.floorAreaPerStart < 8.0
                    ? "Arena is cramped relative to player starts (< 8 JKU^2/start)."
                    : "Arena is sparse relative to player starts (> 40 JKU^2/start); add spawns or tighten loop distance.",
                5);
        }
        if ( report.health.weaponsPer100Jku2 > 7.0 )
        {
            addFinding("mp-weapon-oversaturation", CraftFindingSeverity::Warning, "multiplayer",
                "weaponsPer100Jku2", report.health.weaponsPer100Jku2, "<= 7.0 (Massassi admired ~4.8)",
                "Weapon density exceeds curated Massassi MP levels; curate fewer, better-placed power weapons.",
                5);
        }
        if ( report.spareMaterialSlots < 32u )
        {
            if ( profile.isRetail )
            {
                addFinding("mp-spare-material-slots", CraftFindingSeverity::Warning, "multiplayer",
                    "spareMaterialSlots", static_cast<double>(report.spareMaterialSlots), ">= 32",
                    "Fewer than 32 spare material slots (exportBufferExtras.materials); retail MP players/sabers/projectiles require dynamic material headroom.",
                    6);
            }
            else
            {
                addFinding("mp-spare-material-slots", CraftFindingSeverity::Advisory, "multiplayer",
                    "spareMaterialSlots", static_cast<double>(report.spareMaterialSlots), ">= 32 (advisory on modern engines)",
                    "Fewer than 32 spare material slots in JKL header; modern engines expand dynamically up to 32,767 IDs.",
                    0);
            }
        }
        if ( report.episodeTypeChecked )
        {
            const int hostMask = profile.isRetail
                ? 2
                : (level.kind == ProjectType::MOTS ? (2 | 4 | 8 | 16) : (2 | 4 | 8));
            if ( (report.episodeType & hostMask) == 0 )
            {
                addFinding("mp-episode-not-type-2", CraftFindingSeverity::Error, "multiplayer",
                    "episodeType", static_cast<double>(report.episodeType),
                    profile.isRetail ? "TYPE 2 (multiplayer bit 0x2 set)" : "HOST_TYPES bitmask (2|4|8 JK1; 2|4|8|16 MotS)",
                    "episode.jk declares single-player TYPE without MP flag bits; multiplayer levels will not appear in MP lobby.",
                    12);
            }
        }
    }

    report.craftScore = std::clamp(score, 0, 100);
    if ( report.errorCount == 0 && report.craftScore >= 80 )
    {
        report.grade = "lumen";
    }
    else if ( report.errorCount == 0 && report.craftScore >= 55 )
    {
        report.grade = "solid";
    }
    else
    {
        report.grade = "amateur-1997";
    }
    return report;
}

} // namespace sed::level
