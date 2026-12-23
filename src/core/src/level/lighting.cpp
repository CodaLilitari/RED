#include "sed/level/lighting.hpp"

#include "sed/level/geometry.hpp"
#include "sed/level/lighting_layers.hpp"
#include "sed/level/shared_openings.hpp"
#include "sed/level/thing.hpp"
#include "sed/text.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <stdexcept>
#include <vector>

namespace sed::level
{

namespace
{

// The JKL writer stores one light value per corner, from alpha, for the
// VERSION 1 levels other than MotS: JK and DroidWorks. Their bakes keep alpha
// equal to the grey they accumulate (see jkBakedLight); MotS and IJIM bake RGB.
bool storesCornerLightInAlpha(const Level& level) noexcept
{
    if ( level.kind == ProjectType::JKDF2 && level.extendedRgbLightingForJk )
    {
        return false;
    }
    return level.kind == ProjectType::JKDF2 || level.kind == ProjectType::DroidWorks;
}

struct SurfaceLightingData
{
    double d{};
    TBox bbox{};
    bool valid{};
};

bool calcSurfacePlaneD(const Sector& sector, const Surface& surface, double& d) noexcept
{
    if (surface.vertices.empty())
    {
        return false;
    }

    const std::int32_t v0Index = surface.vertices[0];
    if (v0Index < 0 || static_cast<std::size_t>(v0Index) >= sector.vertices.size())
    {
        return false;
    }

    const Vertex& v0 = sector.vertices[static_cast<std::size_t>(v0Index)];
    d = surface.normal.Dot(v0.x, v0.y, v0.z);
    return true;
}

bool lightRangeIntersectsBounds(const SedLight& light, const TBox& bounds) noexcept
{
    const double nearestX = std::clamp(light.position.x, bounds.x1, bounds.x2);
    const double nearestY = std::clamp(light.position.y, bounds.y1, bounds.y2);
    const double nearestZ = std::clamp(light.position.z, bounds.z1, bounds.z2);
    const double dx = light.position.x - nearestX;
    const double dy = light.position.y - nearestY;
    const double dz = light.position.z - nearestZ;
    return (dx * dx) + (dy * dy) + (dz * dz) < light.range * light.range;
}

bool emissiveRangeIntersectsBounds(
    const TVector& center,
    const double range,
    const TBox& bounds) noexcept
{
    const double nearestX = std::clamp(center.x, bounds.x1, bounds.x2);
    const double nearestY = std::clamp(center.y, bounds.y1, bounds.y2);
    const double nearestZ = std::clamp(center.z, bounds.z1, bounds.z2);
    const double dx = center.x - nearestX;
    const double dy = center.y - nearestY;
    const double dz = center.z - nearestZ;
    return (dx * dx) + (dy * dy) + (dz * dz) < range * range;
}

bool vertexWithinDirtyInfluences(
    const Vertex& vertex,
    const std::span<const LightingInfluenceSphere> dirtyInfluences) noexcept
{
    if (dirtyInfluences.empty())
    {
        return true;
    }

    return std::any_of(
        dirtyInfluences.begin(),
        dirtyInfluences.end(),
        [&vertex](const LightingInfluenceSphere& influence)
        {
            if (!(influence.radius > 0.0)
                || !std::isfinite(influence.radius)
                || !std::isfinite(influence.center.x)
                || !std::isfinite(influence.center.y)
                || !std::isfinite(influence.center.z))
            {
                return false;
            }

            const double dx = vertex.x - influence.center.x;
            const double dy = vertex.y - influence.center.y;
            const double dz = vertex.z - influence.center.z;
            return (dx * dx) + (dy * dy) + (dz * dz)
                < influence.radius * influence.radius;
        });
}

void zeroVertexLightsWithinInfluences(
    Level& level,
    const std::span<const std::int32_t> sectorIndices,
    const std::span<const LightingInfluenceSphere> dirtyInfluences) noexcept
{
    if (dirtyInfluences.empty())
    {
        levelZeroVertexLights(level, sectorIndices);
        return;
    }

    for (const std::int32_t sectorIndex : sectorIndices)
    {
        if (sectorIndex < 0 || static_cast<std::size_t>(sectorIndex) >= level.sectors.size())
        {
            continue;
        }

        Sector& sector = level.sectors[static_cast<std::size_t>(sectorIndex)];
        for (Surface& surface : sector.surfaces)
        {
            const std::size_t pairedCount = std::min(surface.vertices.size(), surface.texVertices.size());
            for (std::size_t vertexOffset = 0; vertexOffset < pairedCount; ++vertexOffset)
            {
                const std::int32_t vertexIndex = surface.vertices[vertexOffset];
                if (vertexIndex < 0 || static_cast<std::size_t>(vertexIndex) >= sector.vertices.size())
                {
                    continue;
                }
                if (!vertexWithinDirtyInfluences(
                        sector.vertices[static_cast<std::size_t>(vertexIndex)], dirtyInfluences))
                {
                    continue;
                }

                ColorF& color = surface.texVertices[vertexOffset].color;
                color.r = 0.0f;
                color.g = 0.0f;
                color.b = 0.0f;
                if (storesCornerLightInAlpha(level))
                {
                    color.a = 0.0f;
                }
            }
        }
    }
}

// JKDF stores one light value per corner and the JKL writer emits it from the
// alpha channel. A JKDF bake therefore keeps alpha equal to the grey it
// accumulates; leaving alpha alone exports the level with its old light.
ColorF jkBakedLight(const float intensity) noexcept
{
    // NaN-safe: a non-finite or negative sum stores 0, never NaN, because
    // the writer exports this channel and the reader refuses NaN.
    const float value = !(intensity > 0.0f) ? 0.0f : (intensity < 1.0f ? intensity : 1.0f);
    return { value, value, value, value };
}

double worldBakeIntensity(const SedLight& light, const ProjectType kind) noexcept
{
    return kind == ProjectType::MOTS ? light.effectiveRgbIntensity() : light.intensity;
}

// World baking preserves MotS alpha, so its source admission and contribution
// depend on effective RGB only. Other projects retain their scalar contract.
bool usableBakeLight(const SedLight& light, const ProjectType kind) noexcept
{
    const double intensity = worldBakeIntensity(light, kind);
    return std::isfinite(light.range) && std::isfinite(intensity)
        && light.range > 0.0 && intensity > 0.0
        && std::isfinite(light.position.x) && std::isfinite(light.position.y) && std::isfinite(light.position.z);
}

} // namespace

void levelZeroVertexLights(Level& level, const std::span<const std::int32_t> sectorIndices) noexcept
{
    for (const std::int32_t sectorIndex : sectorIndices)
    {
        if (sectorIndex < 0 || static_cast<std::size_t>(sectorIndex) >= level.sectors.size())
        {
            continue;
        }

        Sector& sector = level.sectors[static_cast<std::size_t>(sectorIndex)];
        for (Surface& surface : sector.surfaces)
        {
            for (TexVertex& tv : surface.texVertices)
            {
                tv.color.r = 0.0f;
                tv.color.g = 0.0f;
                tv.color.b = 0.0f;
                if (storesCornerLightInAlpha(level))
                {
                    // The stored JK/DroidWorks light lives in alpha; see jkBakedLight.
                    tv.color.a = 0.0f;
                }
            }
        }
    }
}

void levelCalcSectorAmbients(Level& level, const std::span<const std::int32_t> sectorIndices) noexcept
{
    for (const std::int32_t sectorIndex : sectorIndices)
    {
        if (sectorIndex < 0 || static_cast<std::size_t>(sectorIndex) >= level.sectors.size())
        {
            continue;
        }

        Sector& sector = level.sectors[static_cast<std::size_t>(sectorIndex)];
        if ((sector.flags & SECF_NOAMBINETLIGHT) != 0)
        {
            continue;
        }

        ColorF vlight{};
        ColorF sflight{};
        vlight.setToZero();
        sflight.setToZero();

        std::size_t vertexCount = 0;

        for (Surface& surface : sector.surfaces)
        {
            sflight = sflight + surface.extraLight;
            vertexCount += surface.vertices.size();

            for (TexVertex& tv : surface.texVertices)
            {
                // Original SED clamps the stored baked color while deriving
                // ambient light, not merely a temporary copy.
                tv.color.normalize();
                vlight = vlight + tv.color;
            }
        }

        if (vertexCount > 0)
        {
            vlight = vlight / static_cast<float>(vertexCount);
        }

        if (!sector.surfaces.empty())
        {
            sflight = sflight / static_cast<float>(sector.surfaces.size());
        }

        if ((sector.flags & SECF_NORGBAMBINETLIGHT) != 0)
        {
            const float vi = vlight.intensity();
            const float si = sflight.intensity();
            vlight = ColorF{ vi, vi, vi, vlight.a };
            sflight = ColorF{ si, si, si, sflight.a };
        }

        sector.ambient = (vlight.intensity() > sflight.intensity()) ? vlight : sflight;
        sector.ambient.a = 0.0f;
    }
}

void levelCalcLighting(Level& level, const std::span<const std::int32_t> sectorIndices) noexcept
{
    levelZeroVertexLights(level, sectorIndices);

    std::int32_t totalSurfaces = 0;
    for (Sector& sector : level.sectors)
    {
        for (std::size_t i = 0; i < sector.surfaces.size(); ++i)
        {
            sector.surfaces[i].mark = totalSurfaces + static_cast<std::int32_t>(i);
        }

        totalSurfaces += static_cast<std::int32_t>(sector.surfaces.size());
    }

    std::vector<SurfaceLightingData> surfaceData;
    surfaceData.resize(static_cast<std::size_t>(std::max(totalSurfaces, 0)));

    for (const Sector& sector : level.sectors)
    {
        for (const Surface& surface : sector.surfaces)
        {
            if (surface.mark < 0 || static_cast<std::size_t>(surface.mark) >= surfaceData.size())
            {
                continue;
            }

            SurfaceLightingData& sd = surfaceData[static_cast<std::size_t>(surface.mark)];
            sd.bbox = surfaceCalcBBox(sector, surface);

            double d = 0.0;
            if (calcSurfacePlaneD(sector, surface, d))
            {
                sd.d = d;
                sd.valid = true;
            }
        }
    }

    for (SedLight& light : level.lights)
    {
        light.mark = levelFindSectorForXYZ(level, light.position.x, light.position.y, light.position.z);
    }

    auto isPointWithinLineLoose = [](const double x,
                                     const double y,
                                     const double z,
                                     const double x1,
                                     const double y1,
                                     const double z1,
                                     const double x2,
                                     const double y2,
                                     const double z2) noexcept
    {
        constexpr double eps = 1e-4;
        return (x - std::min(x1, x2) > -eps) && (std::max(x1, x2) - x > -eps)
            && (y - std::min(y1, y2) > -eps) && (std::max(y1, y2) - y > -eps)
            && (z - std::min(z1, z2) > -eps) && (std::max(z1, z2) - z > -eps);
    };

    auto isBlocked = [&](const SedLight& light,
                         const Surface& currentSurface,
                         const std::int32_t currentSectorIndex,
                         const double x1,
                         const double y1,
                         const double z1,
                         const double x2,
                         const double y2,
                         const double z2) noexcept
    {
        TBox lbox{};
        setBox(lbox, x1, x2, y1, y2, z1, z2);

        auto surfBlocks = [&](const Sector& sector, const Surface& surface) noexcept
        {
            if (&surface == &currentSurface)
            {
                return false;
            }

            if (surface.adjoin && ((surface.adjoinFlags & SAF_BlockLight) == 0))
            {
                return false;
            }

            if (surface.mark < 0 || static_cast<std::size_t>(surface.mark) >= surfaceData.size())
            {
                return false;
            }

            const SurfaceLightingData& sd = surfaceData[static_cast<std::size_t>(surface.mark)];
            if (!sd.valid)
            {
                return false;
            }

            if (!doBoxesIntersect(sd.bbox, lbox))
            {
                return false;
            }

            double ix = 0.0;
            double iy = 0.0;
            double iz = 0.0;
            if (!planeLineIntersection(surface.normal, sd.d, x1, y1, z1, x2, y2, z2, ix, iy, iz))
            {
                return false;
            }

            if (!isPointWithinLineLoose(ix, iy, iz, x1, y1, z1, x2, y2, z2))
            {
                return false;
            }

            if (VectorDistSqr3(ix, iy, iz, x2, y2, z2) < 0.0001)
            {
                return false;
            }
            if (VectorDistSqr3(ix, iy, iz, x1, y1, z1) < 0.0001)
            {
                return false;
            }

            return surfaceIsPointOn(sector, surface, ix, iy, iz);
        };

        if (light.mark != -1 && static_cast<std::size_t>(light.mark) < level.sectors.size())
        {
            const Sector& lightSector = level.sectors[static_cast<std::size_t>(light.mark)];
            for (const Surface& s : lightSector.surfaces)
            {
                if (surfBlocks(lightSector, s))
                {
                    return true;
                }
            }
        }

        if (currentSectorIndex >= 0 && static_cast<std::size_t>(currentSectorIndex) < level.sectors.size())
        {
            const Sector& curSector = level.sectors[static_cast<std::size_t>(currentSectorIndex)];
            for (const Surface& s : curSector.surfaces)
            {
                if (surfBlocks(curSector, s))
                {
                    return true;
                }
            }
        }

        for (std::int32_t i = 0; i < static_cast<std::int32_t>(level.sectors.size()); ++i)
        {
            if (i == currentSectorIndex || i == light.mark)
            {
                continue;
            }

            const Sector& other = level.sectors[static_cast<std::size_t>(i)];
            for (const Surface& s : other.surfaces)
            {
                if (surfBlocks(other, s))
                {
                    return true;
                }
            }
        }

        return false;
    };

    for (const std::int32_t selectedSectorIndex : sectorIndices)
    {
        if (selectedSectorIndex < 0 || static_cast<std::size_t>(selectedSectorIndex) >= level.sectors.size())
        {
            continue;
        }

        Sector& sector = level.sectors[static_cast<std::size_t>(selectedSectorIndex)];

        for (Surface& surface : sector.surfaces)
        {
            if (surface.vertices.empty())
            {
                continue;
            }
            if (surface.texVertices.size() != surface.vertices.size())
            {
                continue;
            }

            const std::int32_t v0Index = surface.vertices[0];
            if (v0Index < 0 || static_cast<std::size_t>(v0Index) >= sector.vertices.size())
            {
                continue;
            }
            const Vertex& v0 = sector.vertices[static_cast<std::size_t>(v0Index)];

            for (const SedLight& light : level.lights)
            {
                const double surfaceFacing = surface.normal.Dot(light.position.Sub(v0.x, v0.y, v0.z));
                if (surfaceFacing < 0.001)
                {
                    continue;
                }
                if ( !usableBakeLight(light, level.kind) )
                {
                    continue;
                }

                for (std::size_t i = 0; i < surface.vertices.size(); ++i)
                {
                    const std::int32_t vi = surface.vertices[i];
                    if (vi < 0 || static_cast<std::size_t>(vi) >= sector.vertices.size())
                    {
                        continue;
                    }

                    const Vertex& vx = sector.vertices[static_cast<std::size_t>(vi)];
                    const double dist = light.position.Distance(vx.x, vx.y, vx.z);
                    if (dist >= light.range)
                    {
                        continue;
                    }

                    if (selectedSectorIndex != light.mark && ((light.flags & LF_NoBlock) == 0))
                    {
                        if (isBlocked(light, surface, selectedSectorIndex, light.position.x, light.position.y, light.position.z, vx.x, vx.y, vx.z))
                        {
                            continue;
                        }
                    }

                    const double falloff = (light.range - dist) / light.range;
                    const double intf = worldBakeIntensity(light, level.kind) * sqr(falloff);

                    TexVertex& tv = surface.texVertices[i];
                    if (storesCornerLightInAlpha(level))
                    {
                        tv.color = jkBakedLight(tv.color.intensity() + static_cast<float>(intf));
                    }
                    else
                    {
                        tv.color.r += light.color.r * static_cast<float>(intf);
                        tv.color.g += light.color.g * static_cast<float>(intf);
                        tv.color.b += light.color.b * static_cast<float>(intf);
                    }
                }
            }
        }
    }

    levelCalcSectorAmbients(level, sectorIndices);
}

namespace
{

// Water absorption after LadyEebs' JED Light Baker: light crossing an
// underwater sector takes on the sector's tint, settling at the full tint
// after 1 m (0.1 JKU) of water. A body of water that spans several sectors
// absorbs once, and the next body along the way absorbs on its own.
constexpr double kWaterAbsorptionDepth = 0.1;

struct WaterAbsorber
{
    ColorF transmission{ 1.0f, 1.0f, 1.0f, 1.0f };
    double depth{};

    void cross(const Sector& sector, const double length) noexcept
    {
        if ((sector.flags & SECF_Underwater) == 0)
        {
            depth = 0.0;
            return;
        }
        const double before = std::min(depth / kWaterAbsorptionDepth, 1.0);
        depth += std::max(length, 0.0);
        const double after = std::min(depth / kWaterAbsorptionDepth, 1.0);
        const double share = after - before;
        const auto absorb = [share](const float tint)
        {
            const double clamped = std::isfinite(tint) ? std::clamp(static_cast<double>(tint), 0.001, 1.0) : 1.0;
            return static_cast<float>(std::pow(clamped, share));
        };
        transmission.r *= absorb(sector.tint.r);
        transmission.g *= absorb(sector.tint.g);
        transmission.b *= absorb(sector.tint.b);
    }

    float grey() const noexcept
    {
        return transmission.intensity();
    }
};

// Where the segment from `a` to `b` meets the plane of `surface`: 0 at `a`, 1 at `b`.
double segmentPlaneParameter(const Sector& sector, const Surface& surface, const TVector& a, const TVector& b) noexcept
{
    if (surface.vertices.empty() || surface.vertices[0] < 0
        || static_cast<std::size_t>(surface.vertices[0]) >= sector.vertices.size())
    {
        return 0.0;
    }
    const Vertex& v0 = sector.vertices[static_cast<std::size_t>(surface.vertices[0])];
    const double da = surface.normal.Dot(a.x - v0.x, a.y - v0.y, a.z - v0.z);
    const double db = surface.normal.Dot(b.x - v0.x, b.y - v0.y, b.z - v0.z);
    const double denominator = da - db;
    if (!(std::abs(denominator) > 1e-12))
    {
        return 0.0;
    }
    return std::clamp(da / denominator, 0.0, 1.0);
}

// A light flagged LF_Sun, resolved to the direction that points at it.
struct ResolvedSun
{
    TVector direction{};
    ColorF color{ ColorWhite };
    double intensity{};
};

// Only the ray transport worker uses this budget. The compatibility baker
// retains its original traversal, source order and cancellation behavior.
struct RayDirectWork
{
    static constexpr std::size_t maxQuery = 65'536;
    static constexpr std::size_t maxDepth = 256;
    std::size_t remaining{64'000'000};
    std::size_t query{maxQuery};

    void charge(std::size_t amount)
    {
        if ( amount > remaining )
        {
            throw std::runtime_error("Ray lighting direct-light scene work budget exceeded.");
        }
        remaining -= amount;
    }

    void visit(std::size_t amount)
    {
        if ( amount > query )
        {
            throw std::runtime_error("Ray lighting direct-light visibility query budget exceeded.");
        }
        charge(amount);
        query -= amount;
    }

    void depth(std::size_t crossings) const
    {
        if ( crossings > maxDepth )
        {
            throw std::runtime_error("Ray lighting direct-light portal depth limit exceeded.");
        }
    }
};

/**
 * How light treats windows that share one far face. The far face is a wall
 * wherever it is, and its room is one that light finds only from the windows'
 * side.
 */
class SharedWindows
{
public:
    explicit SharedWindows(const Level& level)
        : standalone_(level), lookedInto_(level.sectors.size(), false)
    {
        for ( std::size_t sector = 0; sector < level.sectors.size(); ++sector )
        {
            for ( const Surface& surface : level.sectors[sector].surfaces )
            {
                lookedInto_[sector] = lookedInto_[sector] || isWall(level, static_cast<std::int32_t>(sector), surface);
            }
        }
    }

    /** True for an adjoined face of `sector` that stops light all the same. */
    bool isWall(const Level& level, const std::int32_t sector, const Surface& surface) const noexcept
    {
        return surfaceIsClosedBack(surface)
            && standalone_.contains(SurfaceRef{ sector,
                static_cast<std::int32_t>(&surface - level.sectors[static_cast<std::size_t>(sector)].surfaces.data()) });
    }

    /** True when a path from `sector` may exist only as a path back to it. */
    bool isLookedInto(const std::int32_t sector) const noexcept
    {
        return sector >= 0 && static_cast<std::size_t>(sector) < lookedInto_.size()
            && lookedInto_[static_cast<std::size_t>(sector)];
    }

private:
    StandaloneOpenings standalone_{};
    std::vector<bool> lookedInto_{};
};

struct SkyRay
{
    bool reachesSky{};
    double fade{ 1.0 };
    WaterAbsorber water{};
};

// Follows a ray from a corner toward a sun, through adjoins, the way Light
// Baker's sun pass does: the sun reaches the corner only when the ray leaves
// the level through a sky surface. The whole segment is tested in every
// sector, so a ray that passes close to a portal's corner is not lost.
SkyRay traceToSky(
    const Level& level,
    const SharedWindows& windows,
    std::int32_t sectorIndex,
    const TVector& from,
    const TVector& direction,
    const bool waterAbsorption,
    RayDirectWork* work)
{
    constexpr double kLength = 1.0e5; // JKU: past the edge of any level
    constexpr int kMaxSectors = 4096;
    const TVector to = from.Add(direction.Scaled(kLength));
    SkyRay ray{};
    double enteredAt = 0.0;
    if ( work )
    {
        work->query = RayDirectWork::maxQuery;
    }
    for (int step = 0; step < kMaxSectors; ++step)
    {
        if (sectorIndex < 0 || static_cast<std::size_t>(sectorIndex) >= level.sectors.size())
        {
            return ray;
        }
        const Sector& sector = level.sectors[static_cast<std::size_t>(sectorIndex)];
        if ( work )
        {
            work->depth(static_cast<std::size_t>(step));
            work->visit(1 + sector.surfaces.size());
        }
        const Surface* exit = nullptr;
        for (const Surface& surface : sector.surfaces)
        {
            if (surface.vertices.empty() || !(surface.normal.Dot(direction) < 0.0))
            {
                continue;
            }
            if ( work )
            {
                work->visit(surface.vertices.size());
            }
            if (surfaceIsCrossed(sector, surface, from.x, from.y, from.z, to.x, to.y, to.z))
            {
                exit = &surface;
                break;
            }
        }
        if (exit == nullptr)
        {
            return ray;
        }
        const double leftAt = segmentPlaneParameter(sector, *exit, from, to);
        if (waterAbsorption)
        {
            ray.water.cross(sector, (leftAt - enteredAt) * kLength);
        }
        enteredAt = leftAt;
        if (exit->adjoin && !windows.isWall(level, sectorIndex, *exit))
        {
            if ((exit->adjoinFlags & SAF_BlockLight) != 0)
            {
                return ray;
            }
            sectorIndex = exit->adjoin->sector;
            continue;
        }
        if ((exit->surfaceFlags & (SF_SkyHorizon | SF_SkyCeiling)) == 0)
        {
            return ray;
        }
        ray.reachesSky = true;
        // As in Light Baker, a ceiling sky lets the sun fade out as it nears the horizon.
        if ((exit->surfaceFlags & SF_SkyCeiling) != 0)
        {
            ray.fade = std::clamp(direction.z * 100.0, 0.0, 1.0);
        }
        return ray;
    }
    return ray;
}

bool isMultiplyLight(const SedLight& light, const ProjectType kind) noexcept
{
    return (light.flags & LF_Multiply) != 0 && (light.flags & LF_Sun) == 0 && kind != ProjectType::MOTS;
}

bool calcLightingNewImpl(
    Level& level,
    const std::span<const std::int32_t> sectorIndices,
    const LightingProgressCallback& progress,
    const std::span<const LightingInfluenceSphere> requestedDirtyInfluences,
    const std::span<const LightingEmissiveSurface> emissives,
    const std::span<const LightingEmissiveSurface> bounceEmitters,
    const LightingBakeOptions& options,
    RayDirectWork* work = nullptr)
{
    const bool transportSeed = work != nullptr;
    const auto scalarLight = [transportSeed](const float value)
    {
        if ( !transportSeed )
        {
            return jkBakedLight(value);
        }
        // Preserve JK's lower bound and source order, deferring its upper
        // display cap. Keep invalid arithmetic visible to the owning worker.
        const float intensity = value < 0.0f ? 0.0f : value;
        return ColorF{ intensity, intensity, intensity, intensity };
    };
    const std::size_t total = sectorIndices.size();
    if (progress && !progress(0, total))
    {
        return false;
    }

    const SharedWindows windows(level);
    // Suns, anchors and multiply lights follow Light Baker's conventions and
    // are not point lights.
    const SedLight* anchor = nullptr;
    for (const SedLight& light : level.lights)
    {
        if ((light.flags & LF_SunAnchor) != 0 && (light.flags & LF_Sun) == 0
            && std::isfinite(light.position.x) && std::isfinite(light.position.y) && std::isfinite(light.position.z))
        {
            anchor = &light;
            break;
        }
    }
    std::vector<ResolvedSun> suns;
    std::vector<const SedLight*> validLights;
    std::vector<const SedLight*> multiplyLights;
    validLights.reserve(level.lights.size());
    for (SedLight& light : level.lights)
    {
        if ( work )
        {
            // Same first-containing-sector semantics as levelFindSectorForXYZ,
            // charging its per-face containment checks before each sector.
            light.mark = -1;
            for ( std::size_t i = 0; i < level.sectors.size(); ++i )
            {
                if ( (i & 63u) == 0 && progress && !progress(0, total) )
                {
                    return false;
                }
                const auto& sector = level.sectors[i];
                work->charge(1 + sector.surfaces.size());
                if ( !sectorContainsPoint(sector, light.position.x, light.position.y, light.position.z) )
                {
                    continue;
                }
                const auto index = static_cast<std::int32_t>(i);
                if ( !windows.isLookedInto(index) )
                {
                    light.mark = index;
                    break;
                }
                light.mark = light.mark < 0 ? index : light.mark;
            }
        }
        else
        {
            light.mark = levelFindSectorForXYZ(level, light.position.x, light.position.y, light.position.z);
        }
        if ((light.flags & LF_Sun) != 0)
        {
            const double intensity = worldBakeIntensity(light, level.kind);
            TVector direction = anchor != nullptr ? light.position.Sub(anchor->position) : light.position;
            const double length = direction.Length();
            if (std::isfinite(intensity) && intensity > 0.0 && std::isfinite(length) && length > 1e-9)
            {
                suns.push_back(ResolvedSun{ direction.Scaled(1.0 / length), light.color, intensity });
            }
            continue;
        }
        if ((light.flags & LF_SunAnchor) != 0)
        {
            continue;
        }
        if ( light.mark != -1 && usableBakeLight(light, level.kind) )
        {
            (isMultiplyLight(light, level.kind) ? multiplyLights : validLights).push_back(&light);
        }
    }
    // A sun reaches past any range, so a partial re-bake cannot bound it.
    const std::span<const LightingInfluenceSphere> dirtyInfluences =
        suns.empty() ? requestedDirtyInfluences : std::span<const LightingInfluenceSphere>{};

    // Resolve the E-17 emissive profile once. The core never invents an
    // emission color: only caller-resolved inputs whose surface is still a
    // finite, non-degenerate FULLYLIT (light mode 0) surface are honored.
    struct ResolvedEmissive
    {
        std::int32_t sectorIndex{ -1 };
        TVector centroid{};
        TVector normal{};
        ColorF emission{ ColorBlack };
        double intensity{};
        double range{};
    };
    std::vector<ResolvedEmissive> resolvedEmissives;
    resolvedEmissives.reserve(emissives.size() + bounceEmitters.size());
    const auto resolveEmitters = [&resolvedEmissives, &level](
        const std::span<const LightingEmissiveSurface> inputs, const bool requireFullyLit)
    {
        for (const LightingEmissiveSurface& input : inputs)
        {
        if (input.sectorIndex < 0
            || static_cast<std::size_t>(input.sectorIndex) >= level.sectors.size()
            || !std::isfinite(input.emission.r) || !std::isfinite(input.emission.g)
            || !std::isfinite(input.emission.b) || !std::isfinite(input.intensity)
            || !std::isfinite(input.range) || input.intensity <= 0.0 || input.range <= 0.0)
        {
            continue;
        }
        const Sector& emitterSector = level.sectors[static_cast<std::size_t>(input.sectorIndex)];
        if (input.surfaceIndex < 0
            || static_cast<std::size_t>(input.surfaceIndex) >= emitterSector.surfaces.size())
        {
            continue;
        }
        const Surface& emitterSurface =
            emitterSector.surfaces[static_cast<std::size_t>(input.surfaceIndex)];
        const EmissiveMaterialOverride* overrideEntry =
            levelFindEmissiveMaterialOverride(level, emitterSurface.material);
        const bool explicitlyEnabled = overrideEntry != nullptr && overrideEntry->enabled;
        const bool explicitlyDisabled = overrideEntry != nullptr && !overrideEntry->enabled;
        if (explicitlyDisabled
            || (requireFullyLit && !explicitlyEnabled
                && emitterSurface.light != static_cast<std::int32_t>(TLightMode::None))
            || emitterSurface.vertices.empty()
            || !std::isfinite(emitterSurface.normal.x)
            || !std::isfinite(emitterSurface.normal.y)
            || !std::isfinite(emitterSurface.normal.z)
            || emitterSurface.normal.LengthSqr() <= 0.0)
        {
            continue;
        }
        TVector centroid{};
        bool finiteCentroid = true;
        for (const std::int32_t vertexIndex : emitterSurface.vertices)
        {
            if (vertexIndex < 0
                || static_cast<std::size_t>(vertexIndex) >= emitterSector.vertices.size())
            {
                finiteCentroid = false;
                break;
            }
            const Vertex& vertex = emitterSector.vertices[static_cast<std::size_t>(vertexIndex)];
            if (!std::isfinite(vertex.x) || !std::isfinite(vertex.y) || !std::isfinite(vertex.z))
            {
                finiteCentroid = false;
                break;
            }
            centroid.x += vertex.x;
            centroid.y += vertex.y;
            centroid.z += vertex.z;
        }
        if (!finiteCentroid)
        {
            continue;
        }
        const double vertexCount = static_cast<double>(emitterSurface.vertices.size());
        centroid.x /= vertexCount;
        centroid.y /= vertexCount;
        centroid.z /= vertexCount;
            resolvedEmissives.push_back(ResolvedEmissive{
                input.sectorIndex, centroid, emitterSurface.normal,
                input.emission, input.intensity, input.range });
        }
    };
    resolveEmitters(emissives, true);
    resolveEmitters(bounceEmitters, false);

    if (validLights.empty() && resolvedEmissives.empty() && suns.empty())
    {
        // Removing or disabling the last usable light must clear the previous
        // bake in the requested full/dirty scope instead of leaving stale
        // vertex colors and sector ambients.
        zeroVertexLightsWithinInfluences(level, sectorIndices, dirtyInfluences);
        if ( !transportSeed )
        {
            levelCalcSectorAmbients(level, sectorIndices);
        }
        return !progress || progress(total, total);
    }

    zeroVertexLightsWithinInfluences(level, sectorIndices, dirtyInfluences);

    // The Pascal implementation reused Sector.mark as a visited flag and
    // cleared every sector before every light-to-vertex portal walk. On large
    // levels that O(sectors) clear dwarfs the actual graph traversal. A local
    // generation table preserves the traversal semantics without touching the
    // level or repeatedly sweeping all sectors.
    std::vector<std::uint32_t> portalVisitGeneration(level.sectors.size(), 0u);
    std::uint32_t currentPortalVisitGeneration = 0u;
    std::size_t workUnitsSinceProgressCheck = 0;
    std::vector<const SedLight*> sectorLights;
    sectorLights.reserve(validLights.size());
    std::vector<const SedLight*> sectorMultiplyLights;
    sectorMultiplyLights.reserve(multiplyLights.size());
    std::vector<const ResolvedEmissive*> sectorEmissives;
    sectorEmissives.reserve(resolvedEmissives.size());
    std::vector<std::uint8_t> surfaceDirtyVertices;

    std::size_t completed = 0;
    bool cancellationRequested = false;
    auto continueLightingWork = [&]() -> bool
    {
        if (cancellationRequested)
        {
            return false;
        }
        if (++workUnitsSinceProgressCheck < 64)
        {
            return true;
        }
        workUnitsSinceProgressCheck = 0;
        if (progress && !progress(completed, total))
        {
            cancellationRequested = true;
            return false;
        }
        return true;
    };

    // JED's light-to-corner test: walk the adjoins from the source's sector
    // toward the corner's sector through every portal the segment between
    // them crosses. With `record`, portalPath receives the portals crossed,
    // in order from the source, as (parameter along the segment, sector
    // entered).
    std::vector<std::pair<double, std::int32_t>> portalPath;
    auto portalPathExists = [&](const std::int32_t sourceSector, const TVector& source,
                                const Vertex& vx, const std::int32_t targetSector, const bool record) -> bool
    {
        if ( work )
        {
            work->query = RayDirectWork::maxQuery;
        }
        const TVector corner{ vx.x, vx.y, vx.z };
        auto walk = [&](auto&& self, const TVector& from, const TVector& to, const std::int32_t goalSector,
                        const std::int32_t viaSectorIndex, const std::size_t depth) -> bool
        {
            if (!continueLightingWork())
            {
                return false;
            }
            if (viaSectorIndex < 0 || static_cast<std::size_t>(viaSectorIndex) >= level.sectors.size())
            {
                return false;
            }

            if ( work )
            {
                work->depth(depth);
                work->visit(1);
            }
            if (viaSectorIndex == goalSector)
            {
                return true;
            }

            const std::size_t viaSectorOffset = static_cast<std::size_t>(viaSectorIndex);
            if (portalVisitGeneration[viaSectorOffset] == currentPortalVisitGeneration)
            {
                return false;
            }
            portalVisitGeneration[viaSectorOffset] = currentPortalVisitGeneration;

            const Sector& viaSec = level.sectors[viaSectorOffset];

            if ( work )
            {
                work->visit(viaSec.surfaces.size());
            }
            for (const Surface& portal : viaSec.surfaces)
            {
                if (!portal.adjoin)
                {
                    continue;
                }
                if (portal.vertices.empty())
                {
                    continue;
                }
                if ((portal.adjoinFlags & SAF_BlockLight) != 0 || windows.isWall(level, viaSectorIndex, portal))
                {
                    continue;
                }

                if (from.Sub(to).Dot(portal.normal) <= -0.0001)
                {
                    continue;
                }

                if ( work )
                {
                    work->visit(portal.vertices.size());
                }
                if (!surfaceIsCrossed(viaSec, portal, from.x, from.y, from.z, to.x, to.y, to.z))
                {
                    continue;
                }

                if (record)
                {
                    portalPath.emplace_back(segmentPlaneParameter(viaSec, portal, from, to), portal.adjoin->sector);
                }
                if (self(self, from, to, goalSector, portal.adjoin->sector, depth + 1))
                {
                    return true;
                }
                if (record)
                {
                    portalPath.pop_back();
                }
            }

            return false;
        };
        const auto startWalk = [&](const TVector& from, const TVector& to, const std::int32_t fromSector,
                                   const std::int32_t goalSector)
        {
            portalPath.clear();
            ++currentPortalVisitGeneration;
            if (currentPortalVisitGeneration == 0u)
            {
                std::fill(portalVisitGeneration.begin(), portalVisitGeneration.end(), 0u);
                currentPortalVisitGeneration = 1u;
            }
            return walk(walk, from, to, goalSector, fromSector, 0);
        };
        if ( startWalk(source, corner, sourceSector, targetSector) )
        {
            return true;
        }
        // A room that is only looked into has no way out through its windows,
        // so the path from a light in it is found from the corner instead.
        if ( !windows.isLookedInto(sourceSector) || !startWalk(corner, source, targetSector, sourceSector) )
        {
            return false;
        }
        // The path runs from the corner. Turn it round to run from the source.
        std::int32_t entered = targetSector;
        for ( auto& [crossedAt, nextSector] : portalPath )
        {
            crossedAt = 1.0 - crossedAt;
            std::swap(entered, nextSector);
        }
        std::reverse(portalPath.begin(), portalPath.end());
        return true;
    };
    // The water the segment from the source to the corner crosses, along the
    // path the last recorded walk found.
    auto pathWater = [&](const std::int32_t sourceSector, const TVector& source, const Vertex& vx) -> WaterAbsorber
    {
        WaterAbsorber water{};
        const double length = source.Distance(vx.x, vx.y, vx.z);
        double enteredAt = 0.0;
        std::int32_t sectorIndex = sourceSector;
        for (const auto& [crossedAt, nextSector] : portalPath)
        {
            if (sectorIndex >= 0 && static_cast<std::size_t>(sectorIndex) < level.sectors.size())
            {
                water.cross(level.sectors[static_cast<std::size_t>(sectorIndex)], (crossedAt - enteredAt) * length);
            }
            enteredAt = crossedAt;
            sectorIndex = nextSector;
        }
        if (sectorIndex >= 0 && static_cast<std::size_t>(sectorIndex) < level.sectors.size())
        {
            water.cross(level.sectors[static_cast<std::size_t>(sectorIndex)], (1.0 - enteredAt) * length);
        }
        return water;
    };

    for (const std::int32_t selectedSectorIndex : sectorIndices)
    {
        if (completed > 0 && progress && !progress(completed, total))
        {
            return false;
        }

        if (selectedSectorIndex < 0 || static_cast<std::size_t>(selectedSectorIndex) >= level.sectors.size())
        {
            ++completed;
            continue;
        }

        Sector& sector = level.sectors[static_cast<std::size_t>(selectedSectorIndex)];

        // A light cannot affect any vertex in this sector when its range
        // sphere does not intersect the sector AABB. This conservative broad
        // phase avoids surface/portal work for distant lights while leaving
        // the original per-vertex range test authoritative.
        sectorLights.clear();
        sectorEmissives.clear();
        sectorMultiplyLights.clear();
        if (!sector.vertices.empty())
        {
            if ( work )
            {
                work->charge(sector.vertices.size() + validLights.size() + multiplyLights.size());
            }
            const TBox sectorBounds = sectorCalcBBox(sector);
            for (const SedLight* light : validLights)
            {
                if (lightRangeIntersectsBounds(*light, sectorBounds))
                {
                    sectorLights.push_back(light);
                }
            }
            for (const SedLight* light : multiplyLights)
            {
                if (lightRangeIntersectsBounds(*light, sectorBounds))
                {
                    sectorMultiplyLights.push_back(light);
                }
            }
            for (const ResolvedEmissive& emissive : resolvedEmissives)
            {
                if (emissiveRangeIntersectsBounds(emissive.centroid, emissive.range, sectorBounds))
                {
                    sectorEmissives.push_back(&emissive);
                }
            }
        }

        for (Surface& surface : sector.surfaces)
        {
            if (!continueLightingWork())
            {
                return false;
            }
            if (surface.vertices.empty())
            {
                continue;
            }
            if (surface.texVertices.size() != surface.vertices.size())
            {
                continue;
            }

            const std::int32_t v0Index = surface.vertices[0];
            if (v0Index < 0 || static_cast<std::size_t>(v0Index) >= sector.vertices.size())
            {
                continue;
            }
            const Vertex& v0 = sector.vertices[static_cast<std::size_t>(v0Index)];
            const double normalLength = surface.normal.Length();

            if (!dirtyInfluences.empty())
            {
                surfaceDirtyVertices.assign(surface.vertices.size(), std::uint8_t{0});
                for (std::size_t vertexOffset = 0; vertexOffset < surface.vertices.size(); ++vertexOffset)
                {
                    const std::int32_t vertexIndex = surface.vertices[vertexOffset];
                    if (vertexIndex >= 0
                        && static_cast<std::size_t>(vertexIndex) < sector.vertices.size()
                        && vertexWithinDirtyInfluences(
                            sector.vertices[static_cast<std::size_t>(vertexIndex)], dirtyInfluences))
                    {
                        surfaceDirtyVertices[vertexOffset] = std::uint8_t{1};
                    }
                }
                if (std::none_of(
                        surfaceDirtyVertices.begin(),
                        surfaceDirtyVertices.end(),
                        [](const std::uint8_t dirty) { return dirty != std::uint8_t{0}; }))
                {
                    continue;
                }
            }

            for (const SedLight* lightPtr : sectorLights)
            {
                if (!continueLightingWork())
                {
                    return false;
                }
                const SedLight& light = *lightPtr;

                const double surfaceFacing = light.position.Sub(v0.x, v0.y, v0.z).Dot(surface.normal);
                if (surfaceFacing <= 0.0)
                {
                    continue;
                }

                const double range2 = light.range * light.range;

                for (std::size_t i = 0; i < surface.vertices.size(); ++i)
                {
                    if (!continueLightingWork())
                    {
                        return false;
                    }

                    if (!dirtyInfluences.empty() && surfaceDirtyVertices[i] == std::uint8_t{0})
                    {
                        continue;
                    }

                    const std::int32_t vi = surface.vertices[i];
                    if (vi < 0 || static_cast<std::size_t>(vi) >= sector.vertices.size())
                    {
                        continue;
                    }

                    const Vertex& vx = sector.vertices[static_cast<std::size_t>(vi)];
                    const TVector lvec = light.position.Sub(vx.x, vx.y, vx.z);

                    const double dist2 = lvec.Dot(lvec);
                    if (dist2 >= range2)
                    {
                        continue;
                    }

                    WaterAbsorber water{};
                    if ((light.flags & LF_NoBlock) == 0)
                    {
                        const bool blocked = !portalPathExists(
                            light.mark, light.position, vx, selectedSectorIndex, options.waterAbsorption);
                        if (cancellationRequested)
                        {
                            return false;
                        }
                        if (blocked)
                        {
                            continue;
                        }
                        if (options.waterAbsorption)
                        {
                            water = pathWater(light.mark, light.position, vx);
                        }
                    }

                    const double dist = std::sqrt(dist2);
                    const double falloff = (light.range - dist) / light.range;
                    double intf = worldBakeIntensity(light, level.kind) * sqr(falloff);
                    if ( light.spotDirection.has_value() )
                    {
                        const double spot = evaluateSpotlightAttenuation(
                            light, TVector{ vx.x - light.position.x, vx.y - light.position.y, vx.z - light.position.z });
                        if ( spot <= 0.0 )
                        {
                            continue;
                        }
                        intf *= spot;
                    }
                    if (options.angleShading)
                    {
                        intf *= dist > 0.0 && normalLength > 0.0
                            ? std::max(0.0, lvec.Dot(surface.normal) / (dist * normalLength))
                            : 1.0;
                    }

                    TexVertex& tv = surface.texVertices[i];
                    if (storesCornerLightInAlpha(level))
                    {
                        tv.color = scalarLight(tv.color.intensity() + static_cast<float>(intf) * water.grey());
                    }
                    else
                    {
                        tv.color.r += light.color.r * static_cast<float>(intf) * water.transmission.r;
                        tv.color.g += light.color.g * static_cast<float>(intf) * water.transmission.g;
                        tv.color.b += light.color.b * static_cast<float>(intf) * water.transmission.b;
                    }
                }
            }

            for (const ResolvedEmissive* emissivePtr : sectorEmissives)
            {
                if (!continueLightingWork())
                {
                    return false;
                }
                const ResolvedEmissive& emissive = *emissivePtr;

                if (surface.normal.Dot(emissive.centroid.Sub(v0.x, v0.y, v0.z)) <= 0.0)
                {
                    continue;
                }

                const double emissiveRange2 = emissive.range * emissive.range;

                for (std::size_t i = 0; i < surface.vertices.size(); ++i)
                {
                    if (!continueLightingWork())
                    {
                        return false;
                    }

                    if (!dirtyInfluences.empty() && surfaceDirtyVertices[i] == std::uint8_t{0})
                    {
                        continue;
                    }

                    const std::int32_t vi = surface.vertices[i];
                    if (vi < 0 || static_cast<std::size_t>(vi) >= sector.vertices.size())
                    {
                        continue;
                    }

                    const Vertex& vx = sector.vertices[static_cast<std::size_t>(vi)];
                    const TVector fromEmitter = TVector{ vx.x, vx.y, vx.z }.Sub(emissive.centroid);
                    if (fromEmitter.Dot(emissive.normal) <= 0.0)
                    {
                        continue;
                    }

                    const TVector evec = emissive.centroid.Sub(vx.x, vx.y, vx.z);
                    const double edist2 = evec.Dot(evec);
                    if (edist2 >= emissiveRange2)
                    {
                        continue;
                    }

                    WaterAbsorber water{};
                    if (emissive.sectorIndex != selectedSectorIndex)
                    {
                        const bool emissiveBlocked = !portalPathExists(
                            emissive.sectorIndex, emissive.centroid, vx, selectedSectorIndex, options.waterAbsorption);
                        if (cancellationRequested)
                        {
                            return false;
                        }
                        if (emissiveBlocked)
                        {
                            continue;
                        }
                    }
                    else
                    {
                        portalPath.clear();
                    }
                    if (options.waterAbsorption)
                    {
                        water = pathWater(emissive.sectorIndex, emissive.centroid, vx);
                    }

                    const double edist = std::sqrt(edist2);
                    const double efalloff = (emissive.range - edist) / emissive.range;
                    double eintf = emissive.intensity * sqr(efalloff);
                    if (options.angleShading)
                    {
                        eintf *= edist > 0.0 && normalLength > 0.0
                            ? std::max(0.0, evec.Dot(surface.normal) / (edist * normalLength))
                            : 1.0;
                    }

                    TexVertex& tv = surface.texVertices[i];
                    if (storesCornerLightInAlpha(level))
                    {
                        tv.color = scalarLight(tv.color.intensity()
                            + emissive.emission.intensity() * static_cast<float>(eintf) * water.grey());
                    }
                    else
                    {
                        tv.color.r += emissive.emission.r * static_cast<float>(eintf) * water.transmission.r;
                        tv.color.g += emissive.emission.g * static_cast<float>(eintf) * water.transmission.g;
                        tv.color.b += emissive.emission.b * static_cast<float>(eintf) * water.transmission.b;
                    }
                }
            }

            // Suns: directional, always shaded by angle, and only through sky.
            for (const ResolvedSun& sun : suns)
            {
                if (!continueLightingWork())
                {
                    return false;
                }
                const double cosine = normalLength > 0.0 ? sun.direction.Dot(surface.normal) / normalLength : 0.0;
                if (!(cosine > 0.0))
                {
                    continue;
                }
                for (std::size_t i = 0; i < surface.vertices.size(); ++i)
                {
                    if (!continueLightingWork())
                    {
                        return false;
                    }
                    const std::int32_t vi = surface.vertices[i];
                    if (vi < 0 || static_cast<std::size_t>(vi) >= sector.vertices.size())
                    {
                        continue;
                    }
                    const Vertex& vx = sector.vertices[static_cast<std::size_t>(vi)];
                    const SkyRay ray = traceToSky(
                        level, windows, selectedSectorIndex, TVector{ vx.x, vx.y, vx.z }, sun.direction, options.waterAbsorption,
                        work);
                    if (!ray.reachesSky)
                    {
                        continue;
                    }
                    const double sintf = sun.intensity * cosine * ray.fade;
                    TexVertex& tv = surface.texVertices[i];
                    if (storesCornerLightInAlpha(level))
                    {
                        tv.color = scalarLight(tv.color.intensity()
                            + sun.color.intensity() * static_cast<float>(sintf) * ray.water.grey());
                    }
                    else
                    {
                        tv.color.r += sun.color.r * static_cast<float>(sintf) * ray.water.transmission.r;
                        tv.color.g += sun.color.g * static_cast<float>(sintf) * ray.water.transmission.g;
                        tv.color.b += sun.color.b * static_cast<float>(sintf) * ray.water.transmission.b;
                    }
                }
            }

            // Multiply lights scale the light this surface has gathered, from
            // their color at the center to no change at their range.
            for (const SedLight* lightPtr : sectorMultiplyLights)
            {
                if (!continueLightingWork())
                {
                    return false;
                }
                const SedLight& light = *lightPtr;
                const double range2 = light.range * light.range;
                const double scale = worldBakeIntensity(light, level.kind);
                for (std::size_t i = 0; i < surface.vertices.size(); ++i)
                {
                    if (!continueLightingWork())
                    {
                        return false;
                    }
                    if (!dirtyInfluences.empty() && surfaceDirtyVertices[i] == std::uint8_t{0})
                    {
                        continue;
                    }
                    const std::int32_t vi = surface.vertices[i];
                    if (vi < 0 || static_cast<std::size_t>(vi) >= sector.vertices.size())
                    {
                        continue;
                    }
                    const Vertex& vx = sector.vertices[static_cast<std::size_t>(vi)];
                    const double dist2 = light.position.DistanceSqr(vx.x, vx.y, vx.z);
                    if (dist2 >= range2)
                    {
                        continue;
                    }
                    if ((light.flags & LF_NoBlock) == 0)
                    {
                        const bool blocked = !portalPathExists(light.mark, light.position, vx, selectedSectorIndex, false);
                        if (cancellationRequested)
                        {
                            return false;
                        }
                        if (blocked)
                        {
                            continue;
                        }
                    }
                    const double weight = sqr((light.range - std::sqrt(dist2)) / light.range);
                    const auto factor = [weight, scale](const float channel)
                    {
                        return static_cast<float>(1.0 + (static_cast<double>(channel) * scale - 1.0) * weight);
                    };
                    TexVertex& tv = surface.texVertices[i];
                    if (storesCornerLightInAlpha(level))
                    {
                        tv.color = scalarLight(tv.color.intensity() * factor(light.color.intensity()));
                    }
                    else
                    {
                        tv.color.r *= factor(light.color.r);
                        tv.color.g *= factor(light.color.g);
                        tv.color.b *= factor(light.color.b);
                    }
                }
            }
        }
        ++completed;
    }

    if ( !transportSeed )
    {
        (void)levelApplyLightingAdjustments(level, sectorIndices);
        levelCalcSectorAmbients(level, sectorIndices);
    }
    return !progress || progress(total, total);
}

} // namespace

bool levelCalcRayDirectLightingSeed(
    Level& snapshot, const std::span<const std::int32_t> sectorIndices,
    const LightingProgressCallback& progress, const LightingBakeOptions& options)
{
    RayDirectWork work;
    return calcLightingNewImpl(snapshot, sectorIndices, progress, {}, {}, {}, options, &work);
}

bool levelCalcLightingNewInterruptible(
    Level& level,
    const std::span<const std::int32_t> sectorIndices,
    const LightingProgressCallback& progress,
    const std::span<const LightingInfluenceSphere> dirtyInfluences,
    const std::span<const LightingEmissiveSurface> emissives,
    const LightingBakeOptions& options)
{
    return calcLightingNewImpl(level, sectorIndices, progress, dirtyInfluences, emissives, {}, options);
}

bool levelCalcLightingNewWithBounce(
    Level& level,
    const std::span<const std::int32_t> sectorIndices,
    const std::span<const LightingEmissiveSurface> emissives,
    const double bounceStrength,
    const double bounceRange,
    const LightingBakeOptions& options)
{
    return levelCalcLightingNewWithBounceInterruptible(
        level, sectorIndices, {}, {}, emissives, bounceStrength, bounceRange, options);
}

bool levelCalcLightingNewWithBounceInterruptible(
    Level& level,
    const std::span<const std::int32_t> sectorIndices,
    const LightingProgressCallback& progress,
    const std::span<const LightingInfluenceSphere> dirtyInfluences,
    const std::span<const LightingEmissiveSurface> emissives,
    const double bounceStrength,
    const double bounceRange,
    const LightingBakeOptions& options)
{
    if (!calcLightingNewImpl(level, sectorIndices, progress, dirtyInfluences, emissives, {}, options))
    {
        return false;
    }
    if (!std::isfinite(bounceStrength) || !std::isfinite(bounceRange)
        || bounceStrength <= 0.0 || bounceRange <= 0.0)
    {
        return true;
    }
    std::vector<LightingEmissiveSurface> bounceEmitters;
    for (std::size_t sectorIndex = 0; sectorIndex < level.sectors.size(); ++sectorIndex)
    {
        const Sector& sector = level.sectors[sectorIndex];
        for (std::size_t surfaceIndex = 0; surfaceIndex < sector.surfaces.size(); ++surfaceIndex)
        {
            const Surface& surface = sector.surfaces[surfaceIndex];
            if (surface.texVertices.empty()
                || surface.texVertices.size() != surface.vertices.size())
            {
                continue;
            }
            ColorF sum{ ColorBlack };
            for (const TexVertex& texVertex : surface.texVertices)
            {
                sum.r += texVertex.color.r;
                sum.g += texVertex.color.g;
                sum.b += texVertex.color.b;
            }
            const double count = static_cast<double>(surface.texVertices.size());
            const ColorF average{ static_cast<float>(sum.r / count),
                static_cast<float>(sum.g / count), static_cast<float>(sum.b / count), 1.0f };
            if (!std::isfinite(average.r) || !std::isfinite(average.g) || !std::isfinite(average.b)
                || (average.r <= 0.0f && average.g <= 0.0f && average.b <= 0.0f))
            {
                continue;
            }
            bounceEmitters.push_back(LightingEmissiveSurface{
                static_cast<std::int32_t>(sectorIndex), static_cast<std::int32_t>(surfaceIndex),
                average, bounceStrength, bounceRange });
        }
    }
    if (bounceEmitters.empty())
    {
        return true;
    }
    return calcLightingNewImpl(level, sectorIndices, progress, dirtyInfluences, emissives, bounceEmitters, options);
}

void levelCalcLightingNew(
    Level& level,
    const std::span<const std::int32_t> sectorIndices,
    const std::span<const LightingEmissiveSurface> emissives,
    const LightingBakeOptions& options) noexcept
{
    (void)levelCalcLightingNewInterruptible(level, sectorIndices, {}, {}, emissives, options);
}

MotsArchLightingBakeResult levelCalcMotsArchLighting(
    Level& level,
    const std::span<const MotsArchLightingBakeTarget> targets,
    const assets::Templates* templates,
    const LightingProgressCallback& progress)
{
    constexpr std::string_view kProjectMessage =
        "MotS ARCH baked-light calculation requires a MotS level.";
    constexpr std::string_view kNoopMessage =
        "MotS ARCH baked-light calculation produced no changes.";
    constexpr std::string_view kAppliedMessage =
        "Updated MotS ARCHLIGHTING from flagged baked lights.";
    constexpr std::string_view kCancelledMessage =
        "MotS ARCH baked-light calculation was cancelled.";
    constexpr std::string_view kIndexMessage =
        "MotS ARCH bake target has an invalid Thing index.";
    constexpr std::string_view kIdentityMessage =
        "MotS ARCH bake target no longer matches its Thing identity.";
    constexpr std::string_view kModelMessage =
        "MotS ARCH bake target no longer matches its Thing model.";
    constexpr std::string_view kSectorMessage =
        "MotS ARCH bake target no longer matches its Thing sector.";
    constexpr std::string_view kFlagMessage =
        "MotS ARCH bake target is not an effective MotS Arch Thing.";
    constexpr std::string_view kTopologyMessage =
        "MotS ARCH bake target has invalid or incompatible all-LOD topology.";
    constexpr std::string_view kRecordMessage =
        "MotS ARCH bake target has an invalid existing ARCHLIGHTING record.";
    constexpr std::string_view kLightMessage =
        "MotS ARCH bake requires finite baked-light inputs.";
    constexpr std::string_view kVertexMessage =
        "MotS ARCH bake target contains a non-finite world-space vertex.";
    constexpr std::string_view kBudgetMessage =
        "MotS ARCH bake exceeds the bounded ARCHLIGHTING record budget.";
    constexpr std::size_t kMaxBakeItems = 1'000'000u;
    constexpr std::int32_t kAffectArchThingsFlag = 0x20;
    constexpr std::int32_t kNoBlockFlag = 0x01;

    const auto rejected = [](const std::string_view message)
    {
        return MotsArchLightingBakeResult{
            MotsArchLightingBakeStatus::Rejected,
            std::string(message),
            {},
        };
    };
    if (level.kind != ProjectType::MOTS)
    {
        return rejected(kProjectMessage);
    }
    if (targets.size() > kMaxBakeItems)
    {
        return rejected(kBudgetMessage);
    }

    const auto canonicalModelName = [](const std::string_view value)
    {
        std::string name(text::trimView(value));
        if (name.empty() || text::iequalsAscii(name, "none"))
        {
            return std::string{};
        }
        name = text::lowerAscii(name);
        if (name.size() < 4 || name.substr(name.size() - 4) != ".3do")
        {
            name += ".3do";
        }
        return name;
    };
    const auto modelNameForThing = [&](const Thing& thing)
    {
        const TplValue* model = thingFindValue(level, templates, thing, "model3d");
        if (!model)
        {
            model = thingFindValue(level, templates, thing, "model3do");
        }
        return model ? canonicalModelName(model->asString()) : std::string{};
    };
    const auto finiteVector = [](const TVector& point) noexcept
    {
        return std::isfinite(point.x) && std::isfinite(point.y)
            && std::isfinite(point.z);
    };
    const auto maximumVertexCounts = [&](const MotsArchLightingTopology& topology,
                                        std::vector<std::size_t>& counts)
    {
        if (topology.geosets.empty() || topology.geosets.size() > kMaxBakeItems)
        {
            return false;
        }
        std::size_t meshCount = 0;
        for (const std::vector<std::size_t>& geoset : topology.geosets)
        {
            if (geoset.size() > kMaxBakeItems)
            {
                return false;
            }
            for (const std::size_t count : geoset)
            {
                if (count > kMaxBakeItems)
                {
                    return false;
                }
            }
            meshCount = std::max(meshCount, geoset.size());
        }
        if (meshCount == 0)
        {
            return false;
        }
        counts.assign(meshCount, 0u);
        std::size_t totalVertices = 0;
        for (const std::vector<std::size_t>& geoset : topology.geosets)
        {
            for (std::size_t meshIndex = 0; meshIndex < geoset.size(); ++meshIndex)
            {
                counts[meshIndex] = std::max(counts[meshIndex], geoset[meshIndex]);
            }
        }
        for (const std::size_t count : counts)
        {
            if (totalVertices > kMaxBakeItems - count)
            {
                return false;
            }
            totalVertices += count;
        }
        return true;
    };
    const auto sameChannels = [](const MotsArchLightVertex& lhs,
                                 const MotsArchLightVertex& rhs) noexcept
    {
        return lhs.mono == rhs.mono && lhs.red == rhs.red
            && lhs.green == rhs.green && lhs.blue == rhs.blue;
    };
    const auto validRecord = [](const MotsArchLightObject& object)
    {
        if (object.wireIndex < 0 || object.meshes.size() > kMaxBakeItems)
        {
            return false;
        }
        std::unordered_set<std::int32_t> meshWireIndices{};
        meshWireIndices.reserve(object.meshes.size());
        std::size_t vertexCount = 0;
        for (const MotsArchLightMesh& mesh : object.meshes)
        {
            if (mesh.wireIndex < 0
                || !meshWireIndices.insert(mesh.wireIndex).second
                || mesh.vertices.size() > kMaxBakeItems
                || vertexCount > kMaxBakeItems - mesh.vertices.size())
            {
                return false;
            }
            vertexCount += mesh.vertices.size();
            for (const MotsArchLightVertex& vertex : mesh.vertices)
            {
                if (!std::isfinite(vertex.mono) || !std::isfinite(vertex.red)
                    || !std::isfinite(vertex.green) || !std::isfinite(vertex.blue))
                {
                    return false;
                }
            }
        }
        return true;
    };
    const auto sameRecordChannels = [&](const MotsArchLightObject& lhs,
                                        const MotsArchLightObject& rhs)
    {
        if (lhs.meshes.size() != rhs.meshes.size())
        {
            return false;
        }
        for (std::size_t meshIndex = 0; meshIndex < lhs.meshes.size(); ++meshIndex)
        {
            if (lhs.meshes[meshIndex].vertices.size()
                != rhs.meshes[meshIndex].vertices.size())
            {
                return false;
            }
            for (std::size_t vertexIndex = 0;
                 vertexIndex < lhs.meshes[meshIndex].vertices.size();
                 ++vertexIndex)
            {
                if (!sameChannels(lhs.meshes[meshIndex].vertices[vertexIndex],
                                  rhs.meshes[meshIndex].vertices[vertexIndex]))
                {
                    return false;
                }
            }
        }
        return true;
    };

    bool hasFlaggedSource = false;
    for (const SedLight& light : level.lights)
    {
        hasFlaggedSource = hasFlaggedSource
            || (light.flags & kAffectArchThingsFlag) != 0;
    }

    std::unordered_map<std::int32_t, std::size_t> baselineForThing{};
    baselineForThing.reserve(level.motsArchLightingBakeBaselines.size());
    for (std::size_t index = 0;
         index < level.motsArchLightingBakeBaselines.size(); ++index)
    {
        const MotsArchLightingBakeBaseline& baseline =
            level.motsArchLightingBakeBaselines[index];
        if (baseline.originalArchLightingIndex < -1
            || (baseline.originalArchLightingIndex == -1)
                != !baseline.originalArchLighting.has_value()
            || canonicalModelName(baseline.modelName) != baseline.modelName
            || baseline.modelName.empty()
            || (baseline.originalArchLighting
                && !validRecord(*baseline.originalArchLighting))
            || !baselineForThing.emplace(baseline.thingId, index).second)
        {
            return rejected("MotS ARCH bake provenance is invalid or duplicated.");
        }
    }

    if (!hasFlaggedSource)
    {
        if (level.motsArchLightingBakeBaselines.empty())
        {
            return { MotsArchLightingBakeStatus::Noop, std::string(kNoopMessage), {} };
        }

        std::unordered_map<std::int32_t, std::size_t> thingForId{};
        std::unordered_set<std::int32_t> duplicateThingIds{};
        thingForId.reserve(level.things.size());
        for (std::size_t index = 0; index < level.things.size(); ++index)
        {
            if (!thingForId.emplace(level.things[index].id, index).second)
            {
                duplicateThingIds.insert(level.things[index].id);
            }
        }

        std::vector<MotsArchLightObject> stagedRecords = level.motsArchLighting;
        std::vector<std::int32_t> stagedReferences{};
        stagedReferences.reserve(level.things.size());
        for (const Thing& thing : level.things)
        {
            stagedReferences.push_back(thing.archLightingIndex);
        }
        std::vector<std::size_t> recordReferences(stagedRecords.size(), 0u);
        for (const std::int32_t reference : stagedReferences)
        {
            if (reference >= 0
                && static_cast<std::size_t>(reference) < recordReferences.size())
            {
                ++recordReferences[static_cast<std::size_t>(reference)];
            }
        }
        std::size_t aggregateMeshCount = 0;
        std::size_t aggregateVertexCount = 0;
        std::unordered_set<std::int32_t> usedWireIndices{};
        for (const MotsArchLightObject& object : stagedRecords)
        {
            usedWireIndices.insert(object.wireIndex);
        }
        std::int64_t nextWireIndex = 0;
        auto appendOriginal = [&](const MotsArchLightObject& original)
        {
            if (stagedRecords.size() >= kMaxBakeItems
                || original.meshes.size() > kMaxBakeItems - aggregateMeshCount)
            {
                return std::int32_t{ -1 };
            }
            std::size_t vertexCount = 0;
            for (const MotsArchLightMesh& mesh : original.meshes)
            {
                if (mesh.vertices.size() > kMaxBakeItems - vertexCount)
                {
                    return std::int32_t{ -1 };
                }
                vertexCount += mesh.vertices.size();
            }
            if (vertexCount > kMaxBakeItems - aggregateVertexCount)
            {
                return std::int32_t{ -1 };
            }
            MotsArchLightObject copy = original;
            if (usedWireIndices.contains(copy.wireIndex))
            {
                while (nextWireIndex <= std::numeric_limits<std::int32_t>::max()
                    && usedWireIndices.contains(static_cast<std::int32_t>(nextWireIndex)))
                {
                    ++nextWireIndex;
                }
                if (nextWireIndex > std::numeric_limits<std::int32_t>::max())
                {
                    return std::int32_t{ -1 };
                }
                copy.wireIndex = static_cast<std::int32_t>(nextWireIndex++);
            }
            usedWireIndices.insert(copy.wireIndex);
            aggregateMeshCount += copy.meshes.size();
            aggregateVertexCount += vertexCount;
            stagedRecords.push_back(std::move(copy));
            return static_cast<std::int32_t>(stagedRecords.size() - 1u);
        };

        if (stagedRecords.size() > kMaxBakeItems)
        {
            return rejected(kBudgetMessage);
        }
        for (const MotsArchLightObject& object : stagedRecords)
        {
            if (object.meshes.size() > kMaxBakeItems - aggregateMeshCount)
            {
                return rejected(kBudgetMessage);
            }
            aggregateMeshCount += object.meshes.size();
            for (const MotsArchLightMesh& mesh : object.meshes)
            {
                if (mesh.vertices.size() > kMaxBakeItems - aggregateVertexCount)
                {
                    return rejected(kBudgetMessage);
                }
                aggregateVertexCount += mesh.vertices.size();
            }
        }

        std::vector<std::int32_t> changedThings{};
        changedThings.reserve(level.motsArchLightingBakeBaselines.size());
        for (const MotsArchLightingBakeBaseline& baseline :
             level.motsArchLightingBakeBaselines)
        {
            if (duplicateThingIds.contains(baseline.thingId))
            {
                return rejected("MotS ARCH bake provenance matches duplicate Thing IDs.");
            }
            const auto found = thingForId.find(baseline.thingId);
            if (found == thingForId.end())
            {
                continue; // The owner was deleted; discard only its provenance.
            }
            const std::size_t thingIndex = found->second;
            const std::int32_t currentReference = stagedReferences[thingIndex];
            std::int32_t restoredReference = -1;
            bool recordChanged = false;
            if (baseline.originalArchLighting)
            {
                const MotsArchLightObject& original = *baseline.originalArchLighting;
                const auto exact = std::find(stagedRecords.begin(), stagedRecords.end(), original);
                if (exact != stagedRecords.end())
                {
                    restoredReference = static_cast<std::int32_t>(
                        std::distance(stagedRecords.begin(), exact));
                }
                else if (currentReference >= 0
                    && static_cast<std::size_t>(currentReference) < stagedRecords.size()
                    && recordReferences[static_cast<std::size_t>(currentReference)] == 1u)
                {
                    MotsArchLightObject& current = stagedRecords[
                        static_cast<std::size_t>(currentReference)];
                    recordChanged = current != original;
                    current = original;
                    restoredReference = currentReference;
                }
                else
                {
                    restoredReference = appendOriginal(original);
                    if (restoredReference < 0) return rejected(kBudgetMessage);
                }
            }
            if (currentReference != restoredReference || recordChanged)
            {
                stagedReferences[thingIndex] = restoredReference;
                changedThings.push_back(static_cast<std::int32_t>(thingIndex));
            }
        }

        level.motsArchLighting.swap(stagedRecords);
        for (std::size_t index = 0; index < level.things.size(); ++index)
        {
            level.things[index].archLightingIndex = stagedReferences[index];
        }
        level.motsArchLightingBakeBaselines.clear();
        std::sort(changedThings.begin(), changedThings.end());
        changedThings.erase(std::unique(changedThings.begin(), changedThings.end()),
            changedThings.end());
        MotsArchLightingBakeResult result{};
        result.status = MotsArchLightingBakeStatus::Applied;
        result.message = "Restored authored MotS ARCHLIGHTING after flagged baked lights were removed.";
        result.changedThingIndices = std::move(changedThings);
        result.provenanceChanged = true;
        return result;
    }

    std::vector<MotsArchLightingBakeBaseline> stagedBaselines =
        level.motsArchLightingBakeBaselines;
    bool provenanceChanged = false;

    struct StagedBakeTarget
    {
        const MotsArchLightingBakeTarget* target{};
        MotsArchLightObject object{};
        MotsArchLightObject generated{};
        std::vector<std::vector<std::uint8_t>> seenLodValues{};
        std::int32_t originalIndex{ -1 };
        std::int32_t destinationIndex{ -1 };
        bool baselineAdded{};
        bool changed{};
    };
    std::vector<StagedBakeTarget> staged{};
    staged.reserve(targets.size());
    std::unordered_set<std::int32_t> seenTargets{};
    seenTargets.reserve(targets.size());
    std::unordered_set<std::int32_t> seenTargetThingIds{};
    seenTargetThingIds.reserve(targets.size());
    std::size_t totalVertexSamples = 0;

    for (const MotsArchLightingBakeTarget& target : targets)
    {
        if (target.thingIndex < 0
            || static_cast<std::size_t>(target.thingIndex) >= level.things.size())
        {
            return rejected(kIndexMessage);
        }
        if (!seenTargets.insert(target.thingIndex).second)
        {
            return rejected("MotS ARCH bake target list contains a duplicate Thing.");
        }
        const Thing& thing = level.things[static_cast<std::size_t>(target.thingIndex)];
        if (!seenTargetThingIds.insert(target.thingId).second)
        {
            return rejected("MotS ARCH bake targets contain a duplicate stable Thing ID.");
        }
        if (thing.id != target.thingId || thing.name != target.thingName)
        {
            return rejected(kIdentityMessage);
        }
        if (thing.sector != target.sectorIndex)
        {
            return rejected(kSectorMessage);
        }
        if (thing.sector < 0 || static_cast<std::size_t>(thing.sector) >= level.sectors.size())
        {
            return rejected(kSectorMessage);
        }
        if (!isMotsArchThing(level, thing, templates))
        {
            return rejected(kFlagMessage);
        }
        if (canonicalModelName(target.modelName) != modelNameForThing(thing)
            || canonicalModelName(target.modelName).empty())
        {
            return rejected(kModelMessage);
        }
        if (thing.archLightingIndex < -1
            || (thing.archLightingIndex >= 0
                && static_cast<std::size_t>(thing.archLightingIndex)
                    >= level.motsArchLighting.size()))
        {
            return rejected(kRecordMessage);
        }

        std::vector<std::size_t> meshVertexCounts{};
        if (!maximumVertexCounts(target.topology, meshVertexCounts)
            || target.lods.size() != target.topology.geosets.size())
        {
            return rejected(kTopologyMessage);
        }
        std::size_t meshVertexTotal = 0;
        for (const std::size_t count : meshVertexCounts)
        {
            if (meshVertexTotal > kMaxBakeItems - count)
            {
                return rejected(kBudgetMessage);
            }
            meshVertexTotal += count;
        }
        std::size_t targetVertexSamples = 0;
        for (const MotsArchLightingBakeGeoset& lod : target.lods)
        {
            for (const MotsArchLightingBakeMesh& mesh : lod.meshes)
            {
                if (mesh.worldVertices.size() > kMaxBakeItems - targetVertexSamples)
                {
                    return rejected(kBudgetMessage);
                }
                targetVertexSamples += mesh.worldVertices.size();
            }
        }
        if (targetVertexSamples > kMaxBakeItems - totalVertexSamples)
        {
            return rejected(kBudgetMessage);
        }
        totalVertexSamples += targetVertexSamples;

        if (thing.archLightingIndex >= 0)
        {
            const MotsArchLightObject& current = level.motsArchLighting[
                static_cast<std::size_t>(thing.archLightingIndex)];
            if (!validRecord(current) || current.meshes.size() != meshVertexCounts.size())
            {
                return rejected(kRecordMessage);
            }
            for (std::size_t meshIndex = 0; meshIndex < meshVertexCounts.size(); ++meshIndex)
            {
                if (current.meshes[meshIndex].vertices.size() != meshVertexCounts[meshIndex])
                {
                    return rejected(kTopologyMessage);
                }
            }
        }

        std::size_t baselineIndex = 0;
        const auto existingBaseline = baselineForThing.find(thing.id);
        bool baselineAdded = existingBaseline == baselineForThing.end();
        if (!baselineAdded)
        {
            baselineIndex = existingBaseline->second;
            const MotsArchLightingBakeBaseline& baseline =
                stagedBaselines[baselineIndex];
            if (baseline.modelName != canonicalModelName(target.modelName))
            {
                return rejected("MotS ARCH bake baseline model no longer matches Thing "
                    + std::to_string(target.thingId) + " '" + target.thingName + "'.");
            }
            if (baseline.originalArchLighting)
            {
                const MotsArchLightObject& original = *baseline.originalArchLighting;
                if (original.meshes.size() != meshVertexCounts.size())
                {
                    return rejected(kTopologyMessage);
                }
                for (std::size_t meshIndex = 0;
                     meshIndex < meshVertexCounts.size(); ++meshIndex)
                {
                    if (original.meshes[meshIndex].vertices.size()
                        != meshVertexCounts[meshIndex])
                    {
                        return rejected(kTopologyMessage);
                    }
                }
            }
        }
        else
        {
            baselineIndex = stagedBaselines.size();
            MotsArchLightingBakeBaseline baseline{};
            baseline.thingId = thing.id;
            baseline.modelName = canonicalModelName(target.modelName);
            baseline.originalArchLightingIndex = thing.archLightingIndex;
            if (thing.archLightingIndex >= 0)
            {
                baseline.originalArchLighting = level.motsArchLighting[
                    static_cast<std::size_t>(thing.archLightingIndex)];
            }
            stagedBaselines.push_back(std::move(baseline));
            baselineForThing.emplace(thing.id, baselineIndex);
            provenanceChanged = true;
        }

        for (std::size_t lodIndex = 0; lodIndex < target.lods.size(); ++lodIndex)
        {
            const MotsArchLightingBakeGeoset& lod = target.lods[lodIndex];
            for (const MotsArchLightingBakeMesh& mesh : lod.meshes)
            {
                if (mesh.sourceMeshIndex >= meshVertexCounts.size()
                    || mesh.sourceMeshIndex >= target.topology.geosets[lodIndex].size())
                {
                    return rejected(kTopologyMessage);
                }
                // Multiple hierarchy nodes may clone one source mesh in a LOD.
                // Each rendered instance contributes independently; the shared
                // ARCH source-vertex stream receives the per-channel maximum.
                if (mesh.worldVertices.size()
                    != target.topology.geosets[lodIndex][mesh.sourceMeshIndex])
                {
                    return rejected(kTopologyMessage);
                }
                for (const TVector& vertex : mesh.worldVertices)
                {
                    if (!finiteVector(vertex))
                    {
                        return rejected(kVertexMessage);
                    }
                }
            }
        }

        StagedBakeTarget stagedTarget{};
        stagedTarget.target = &target;
        stagedTarget.originalIndex = thing.archLightingIndex;
        stagedTarget.destinationIndex = thing.archLightingIndex;
        stagedTarget.baselineAdded = baselineAdded;
        const MotsArchLightingBakeBaseline& baseline = stagedBaselines[baselineIndex];
        stagedTarget.object.wireIndex = baseline.originalArchLighting
            ? baseline.originalArchLighting->wireIndex : -1;
        stagedTarget.generated.wireIndex = stagedTarget.object.wireIndex;
        stagedTarget.object.meshes.reserve(meshVertexCounts.size());
        stagedTarget.generated.meshes.reserve(meshVertexCounts.size());
        stagedTarget.seenLodValues.reserve(meshVertexCounts.size());
        for (std::size_t meshIndex = 0; meshIndex < meshVertexCounts.size(); ++meshIndex)
        {
            MotsArchLightMesh outputMesh{};
            MotsArchLightMesh generatedMesh{};
            if (baseline.originalArchLighting)
            {
                outputMesh = baseline.originalArchLighting->meshes[meshIndex];
            }
            else
            {
                outputMesh.wireIndex = static_cast<std::int32_t>(meshIndex);
                outputMesh.vertices.assign(meshVertexCounts[meshIndex],
                    MotsArchLightVertex{});
            }
            generatedMesh.wireIndex = outputMesh.wireIndex;
            generatedMesh.vertices.assign(meshVertexCounts[meshIndex],
                MotsArchLightVertex{});
            stagedTarget.seenLodValues.emplace_back(
                meshVertexCounts[meshIndex], std::uint8_t{ 0 });
            stagedTarget.object.meshes.push_back(std::move(outputMesh));
            stagedTarget.generated.meshes.push_back(std::move(generatedMesh));
        }
        staged.push_back(std::move(stagedTarget));
    }

    for (std::size_t thingIndex = 0; thingIndex < level.things.size(); ++thingIndex)
    {
        const Thing& thing = level.things[thingIndex];
        if (isMotsArchThing(level, thing, templates)
            && !modelNameForThing(thing).empty()
            && !seenTargets.contains(static_cast<std::int32_t>(thingIndex)))
        {
            return rejected("MotS ARCH bake target geometry is missing for Thing "
                + std::to_string(thing.id) + " '" + thing.name
                + "'; the model resource could not be resolved.");
        }
    }

    struct BakeLight
    {
        const SedLight* source{};
        std::int32_t sector{ -1 };
    };
    std::vector<BakeLight> bakeLights{};
    bakeLights.reserve(level.lights.size());
    for (const SedLight& light : level.lights)
    {
        if ((light.flags & kAffectArchThingsFlag) == 0)
        {
            continue;
        }
        if (!finiteVector(light.position)
            || !std::isfinite(light.range)
            || !std::isfinite(light.intensity)
            || !std::isfinite(light.effectiveRgbIntensity())
            || !std::isfinite(light.color.r)
            || !std::isfinite(light.color.g)
            || !std::isfinite(light.color.b)
            || !std::isfinite(light.color.a))
        {
            return rejected(kLightMessage);
        }
        if ( !(light.range > 0.0)
            || (!(light.intensity > 0.0) && !(light.effectiveRgbIntensity() > 0.0)) )
        {
            continue;
        }
        bakeLights.push_back(BakeLight{
            &light,
            levelFindSectorForXYZ(level, light.position.x, light.position.y, light.position.z),
        });
    }

    std::size_t workTotal = 0;
    if (totalVertexSamples != 0
        && bakeLights.size() > (std::numeric_limits<std::size_t>::max() / totalVertexSamples))
    {
        return rejected(kBudgetMessage);
    }
    workTotal = totalVertexSamples * bakeLights.size();
    if (workTotal == 0)
    {
        workTotal = std::max<std::size_t>(totalVertexSamples, 1u);
    }
    if (progress && !progress(0, workTotal))
    {
        return { MotsArchLightingBakeStatus::Cancelled, std::string(kCancelledMessage), {} };
    }

    std::size_t workSinceProgress = 0;
    std::size_t progressDone = 0;
    bool cancelled = false;
    std::vector<std::uint32_t> portalVisitGeneration(level.sectors.size(), 0u);
    std::uint32_t currentPortalVisitGeneration = 0u;
    std::vector<std::int32_t> portalPending{};
    portalPending.reserve(std::min<std::size_t>(level.sectors.size(), 256u));
    const auto continueWork = [&]()
    {
        if (++workSinceProgress < 64u)
        {
            return true;
        }
        workSinceProgress = 0;
        if (progress && !progress(progressDone, workTotal))
        {
            cancelled = true;
            return false;
        }
        return true;
    };
    const SharedWindows windows(level);
    const auto pathExists = [&](const std::int32_t fromSector,
                                const std::int32_t goalSector,
                                const TVector& from,
                                const TVector& to)
    {
        ++currentPortalVisitGeneration;
        if (currentPortalVisitGeneration == 0u)
        {
            std::fill(portalVisitGeneration.begin(), portalVisitGeneration.end(), 0u);
            currentPortalVisitGeneration = 1u;
        }
        const TVector toStart = from.Sub(to);
        portalPending.clear();
        portalPending.push_back(fromSector);
        portalVisitGeneration[static_cast<std::size_t>(fromSector)] =
            currentPortalVisitGeneration;
        while (!portalPending.empty())
        {
            if (!continueWork())
            {
                return false;
            }
            const std::int32_t viaSectorIndex = portalPending.back();
            portalPending.pop_back();
            if (viaSectorIndex == goalSector)
            {
                return true;
            }
            const Sector& viaSector = level.sectors[static_cast<std::size_t>(viaSectorIndex)];
            for (const Surface& portal : viaSector.surfaces)
            {
                if (!portal.adjoin || portal.vertices.empty()
                    || (portal.adjoinFlags & SAF_BlockLight) != 0
                    || windows.isWall(level, viaSectorIndex, portal)
                    || toStart.Dot(portal.normal) <= -0.0001
                    || !surfaceIsCrossed(
                        viaSector, portal,
                        from.x, from.y, from.z,
                        to.x, to.y, to.z))
                {
                    continue;
                }
                const std::int32_t nextSector = portal.adjoin->sector;
                if (nextSector < 0
                    || static_cast<std::size_t>(nextSector) >= level.sectors.size()
                    || portalVisitGeneration[static_cast<std::size_t>(nextSector)]
                        == currentPortalVisitGeneration)
                {
                    continue;
                }
                portalVisitGeneration[static_cast<std::size_t>(nextSector)] =
                    currentPortalVisitGeneration;
                portalPending.push_back(nextSector);
            }
        }
        return false;
    };
    const auto lightCanReach = [&](const std::int32_t sourceSector,
                                   const std::int32_t targetSector,
                                   const TVector& lightPosition,
                                   const TVector& vertex)
    {
        // As above, a light in a room that is only looked into is found from the vertex.
        return sourceSector == targetSector
            || pathExists(sourceSector, targetSector, lightPosition, vertex)
            || (!cancelled && windows.isLookedInto(sourceSector)
                && pathExists(targetSector, sourceSector, vertex, lightPosition));
    };

    // Validate candidate light output and calculate one independent result per
    // LOD occurrence. Each source-mesh/vertex pair stores the channel-wise max
    // across alternative LODs; repeated lights in one LOD are summed.
    for (std::size_t targetOrdinal = 0; targetOrdinal < staged.size(); ++targetOrdinal)
    {
        StagedBakeTarget& stagedTarget = staged[targetOrdinal];
        const MotsArchLightingBakeTarget& target = *stagedTarget.target;
        const std::int32_t ownerSector = target.sectorIndex;
        for (std::size_t lodIndex = 0; lodIndex < target.lods.size(); ++lodIndex)
        {
            for (const MotsArchLightingBakeMesh& mesh : target.lods[lodIndex].meshes)
            {
                MotsArchLightMesh& outputMesh =
                    stagedTarget.generated.meshes[mesh.sourceMeshIndex];
                for (std::size_t vertexIndex = 0;
                     vertexIndex < mesh.worldVertices.size();
                     ++vertexIndex)
                {
                    const TVector& vertex = mesh.worldVertices[vertexIndex];
                    double mono = 0.0;
                    double red = 0.0;
                    double green = 0.0;
                    double blue = 0.0;
                    if (bakeLights.empty())
                    {
                        ++progressDone;
                        if (!continueWork())
                        {
                            return { MotsArchLightingBakeStatus::Cancelled,
                                std::string(kCancelledMessage), {} };
                        }
                    }
                    for (const BakeLight& bakeLight : bakeLights)
                    {
                        const SedLight& light = *bakeLight.source;
                        const double dx = light.position.x - vertex.x;
                        const double dy = light.position.y - vertex.y;
                        const double dz = light.position.z - vertex.z;
                        const double distSquared = dx * dx + dy * dy + dz * dz;
                        const double rangeSquared = light.range * light.range;
                        if (!std::isfinite(distSquared) || !std::isfinite(rangeSquared))
                        {
                            return rejected(kLightMessage);
                        }
                        if (distSquared >= rangeSquared)
                        {
                            ++progressDone;
                            if (!continueWork())
                            {
                                return { MotsArchLightingBakeStatus::Cancelled,
                                    std::string(kCancelledMessage), {} };
                            }
                            continue;
                        }
                        if (bakeLight.sector < 0)
                        {
                            ++progressDone;
                            if (!continueWork())
                            {
                                return { MotsArchLightingBakeStatus::Cancelled,
                                    std::string(kCancelledMessage), {} };
                            }
                            continue;
                        }
                        if ((light.flags & kNoBlockFlag) == 0
                            && !lightCanReach(
                                bakeLight.sector,
                                ownerSector,
                                light.position,
                                vertex))
                        {
                            if (cancelled)
                            {
                                return { MotsArchLightingBakeStatus::Cancelled,
                                    std::string(kCancelledMessage), {} };
                            }
                            ++progressDone;
                            if (!continueWork())
                            {
                                return { MotsArchLightingBakeStatus::Cancelled,
                                    std::string(kCancelledMessage), {} };
                            }
                            continue;
                        }

                        const double distance = std::sqrt(distSquared);
                        const double falloff = (light.range - distance) / light.range;
                        const double monoFactor = std::max(light.intensity, 0.0) * falloff * falloff;
                        const double rgbFactor = std::max(light.effectiveRgbIntensity(), 0.0) * falloff * falloff;
                        mono += static_cast<double>(light.color.intensity()) * monoFactor;
                        red += static_cast<double>(light.color.r) * rgbFactor;
                        green += static_cast<double>(light.color.g) * rgbFactor;
                        blue += static_cast<double>(light.color.b) * rgbFactor;
                        if (!std::isfinite(mono) || !std::isfinite(red)
                            || !std::isfinite(green) || !std::isfinite(blue))
                        {
                            return rejected(kLightMessage);
                        }
                        ++progressDone;
                        if (!continueWork())
                        {
                            return { MotsArchLightingBakeStatus::Cancelled,
                                std::string(kCancelledMessage), {} };
                        }
                    }

                    const MotsArchLightVertex generated{
                        static_cast<float>(mono),
                        static_cast<float>(red),
                        static_cast<float>(green),
                        static_cast<float>(blue),
                    };
                    if (!std::isfinite(generated.mono) || !std::isfinite(generated.red)
                        || !std::isfinite(generated.green) || !std::isfinite(generated.blue))
                    {
                        return rejected(kLightMessage);
                    }
                    const bool wasSeen = stagedTarget.seenLodValues
                        [mesh.sourceMeshIndex][vertexIndex] != 0;
                    MotsArchLightVertex& destination = outputMesh.vertices[vertexIndex];
                    if (!wasSeen)
                    {
                        destination = generated;
                        stagedTarget.seenLodValues
                            [mesh.sourceMeshIndex][vertexIndex] = 1;
                    }
                    else
                    {
                        destination.mono = std::max(destination.mono, generated.mono);
                        destination.red = std::max(destination.red, generated.red);
                        destination.green = std::max(destination.green, generated.green);
                        destination.blue = std::max(destination.blue, generated.blue);
                    }
                }
            }
        }

        for (std::size_t meshIndex = 0;
             meshIndex < stagedTarget.object.meshes.size(); ++meshIndex)
        {
            MotsArchLightMesh& outputMesh = stagedTarget.object.meshes[meshIndex];
            const MotsArchLightMesh& generatedMesh =
                stagedTarget.generated.meshes[meshIndex];
            for (std::size_t vertexIndex = 0;
                 vertexIndex < outputMesh.vertices.size(); ++vertexIndex)
            {
                MotsArchLightVertex& output = outputMesh.vertices[vertexIndex];
                const MotsArchLightVertex& contribution =
                    generatedMesh.vertices[vertexIndex];
                output.mono += contribution.mono;
                output.red += contribution.red;
                output.green += contribution.green;
                output.blue += contribution.blue;
                if (!std::isfinite(output.mono) || !std::isfinite(output.red)
                    || !std::isfinite(output.green) || !std::isfinite(output.blue))
                {
                    return rejected(kLightMessage);
                }
            }
        }
    }

    if (progress && !progress(workTotal, workTotal))
    {
        return { MotsArchLightingBakeStatus::Cancelled, std::string(kCancelledMessage), {} };
    }

    // Restore provenance for deleted, unflagged, or model-less owners before
    // applying current targets. Keep every mutation staged until all validation
    // and archive-budget checks have completed.
    std::vector<MotsArchLightObject> stagedRecords = level.motsArchLighting;
    std::vector<std::int32_t> stagedReferences{};
    stagedReferences.reserve(level.things.size());
    std::unordered_map<std::int32_t, std::size_t> thingForId{};
    std::unordered_set<std::int32_t> duplicateThingIds{};
    thingForId.reserve(level.things.size());
    for (std::size_t thingIndex = 0; thingIndex < level.things.size(); ++thingIndex)
    {
        const Thing& thing = level.things[thingIndex];
        stagedReferences.push_back(thing.archLightingIndex);
        if (!thingForId.emplace(thing.id, thingIndex).second)
        {
            duplicateThingIds.insert(thing.id);
        }
    }
    std::unordered_set<std::int32_t> activeTargetThingIds{};
    activeTargetThingIds.reserve(staged.size());
    for (const StagedBakeTarget& target : staged)
    {
        activeTargetThingIds.insert(target.target->thingId);
    }

    std::size_t aggregateMeshCount = 0;
    std::size_t aggregateVertexCount = 0;
    bool existingRecordBudgetValid = stagedRecords.size() <= kMaxBakeItems;
    std::unordered_set<std::int32_t> usedWireIndices{};
    usedWireIndices.reserve(stagedRecords.size() + staged.size());
    for (const MotsArchLightObject& object : stagedRecords)
    {
        if (object.wireIndex >= 0) usedWireIndices.insert(object.wireIndex);
        if (object.meshes.size() > kMaxBakeItems - aggregateMeshCount)
        {
            existingRecordBudgetValid = false;
        }
        else aggregateMeshCount += object.meshes.size();
        for (const MotsArchLightMesh& mesh : object.meshes)
        {
            if (mesh.vertices.size() > kMaxBakeItems - aggregateVertexCount)
            {
                existingRecordBudgetValid = false;
            }
            else aggregateVertexCount += mesh.vertices.size();
        }
    }
    if (!existingRecordBudgetValid) return rejected(kBudgetMessage);

    std::int64_t nextWireIndex = 0;
    const auto appendRecord = [&](MotsArchLightObject object)
        -> std::int32_t
    {
        if (stagedRecords.size() >= kMaxBakeItems
            || object.meshes.size() > kMaxBakeItems - aggregateMeshCount)
        {
            return -1;
        }
        std::size_t vertexCount = 0;
        for (const MotsArchLightMesh& mesh : object.meshes)
        {
            if (mesh.vertices.size() > kMaxBakeItems - vertexCount)
            {
                return -1;
            }
            vertexCount += mesh.vertices.size();
        }
        if (vertexCount > kMaxBakeItems - aggregateVertexCount)
        {
            return -1;
        }
        while (nextWireIndex <= std::numeric_limits<std::int32_t>::max()
            && usedWireIndices.contains(static_cast<std::int32_t>(nextWireIndex)))
        {
            ++nextWireIndex;
        }
        if (nextWireIndex > std::numeric_limits<std::int32_t>::max()) return -1;
        if (object.wireIndex < 0 || usedWireIndices.contains(object.wireIndex))
        {
            object.wireIndex = static_cast<std::int32_t>(nextWireIndex++);
        }
        usedWireIndices.insert(object.wireIndex);
        aggregateMeshCount += object.meshes.size();
        aggregateVertexCount += vertexCount;
        stagedRecords.push_back(std::move(object));
        return static_cast<std::int32_t>(stagedRecords.size() - 1u);
    };

    std::vector<std::int32_t> restoredThingIndices{};
    std::vector<MotsArchLightingBakeBaseline> retainedBaselines{};
    retainedBaselines.reserve(stagedBaselines.size());
    for (const MotsArchLightingBakeBaseline& baseline : stagedBaselines)
    {
        if (duplicateThingIds.contains(baseline.thingId))
        {
            return rejected("MotS ARCH bake provenance matches duplicate Thing IDs.");
        }
        const auto owner = thingForId.find(baseline.thingId);
        if (owner != thingForId.end())
        {
            const Thing& thing = level.things[owner->second];
            const bool stillBakeTarget =
                isMotsArchThing(level, thing, templates)
                && !modelNameForThing(thing).empty()
                && activeTargetThingIds.contains(baseline.thingId);
            if (stillBakeTarget)
            {
                retainedBaselines.push_back(baseline);
                continue;
            }
        }

        provenanceChanged = true;
        if (owner == thingForId.end()) continue; // Deleted owner: prune metadata only.

        const std::size_t thingIndex = owner->second;
        const std::int32_t currentReference = stagedReferences[thingIndex];
        std::int32_t restoredReference = -1;
        bool recordChanged = false;
        if (baseline.originalArchLighting)
        {
            const MotsArchLightObject& original = *baseline.originalArchLighting;
            const auto exact = std::find(
                stagedRecords.begin(), stagedRecords.end(), original);
            if (exact != stagedRecords.end())
            {
                restoredReference = static_cast<std::int32_t>(
                    std::distance(stagedRecords.begin(), exact));
            }
            else if (currentReference >= 0
                && static_cast<std::size_t>(currentReference) < stagedRecords.size())
            {
                // Do not overwrite a record still shared by another Thing.
                std::size_t currentReferences = 0;
                for (const std::int32_t reference : stagedReferences)
                {
                    currentReferences += reference == currentReference ? 1u : 0u;
                }
                if (currentReferences == 1u)
                {
                    MotsArchLightObject& current = stagedRecords[
                        static_cast<std::size_t>(currentReference)];
                    recordChanged = current != original;
                    current = original;
                    restoredReference = currentReference;
                }
                else
                {
                    restoredReference = appendRecord(original);
                    if (restoredReference < 0) return rejected(kBudgetMessage);
                }
            }
            else
            {
                restoredReference = appendRecord(original);
                if (restoredReference < 0) return rejected(kBudgetMessage);
            }
        }
        if (currentReference != restoredReference || recordChanged)
        {
            stagedReferences[thingIndex] = restoredReference;
            restoredThingIndices.push_back(static_cast<std::int32_t>(thingIndex));
        }
    }
    stagedBaselines.swap(retainedBaselines);

    std::vector<std::size_t> recordReferences(stagedRecords.size(), 0u);
    for (const std::int32_t reference : stagedReferences)
    {
        if (reference >= 0
            && static_cast<std::size_t>(reference) < recordReferences.size())
        {
            ++recordReferences[static_cast<std::size_t>(reference)];
        }
    }

    MotsArchLightingBakeResult appliedResult{};
    appliedResult.status = MotsArchLightingBakeStatus::Applied;
    appliedResult.message = kAppliedMessage;
    appliedResult.changedThingIndices.reserve(
        staged.size() + restoredThingIndices.size());
    appliedResult.changedThingIndices.insert(
        appliedResult.changedThingIndices.end(),
        restoredThingIndices.begin(), restoredThingIndices.end());
    for (StagedBakeTarget& target : staged)
    {
        const std::int32_t existingIndex = target.originalIndex;
        const MotsArchLightObject* existing = existingIndex >= 0
            ? &level.motsArchLighting[static_cast<std::size_t>(existingIndex)]
            : nullptr;
        target.changed = target.baselineAdded || existing == nullptr
            || !sameRecordChannels(*existing, target.object);
        if (!target.changed)
        {
            continue;
        }
        const bool canUpdateInPlace = existing != nullptr
            && recordReferences[static_cast<std::size_t>(existingIndex)] == 1u;
        if (canUpdateInPlace)
        {
            target.object.wireIndex = existing->wireIndex;
            for (std::size_t meshIndex = 0;
                 meshIndex < target.object.meshes.size();
                 ++meshIndex)
            {
                target.object.meshes[meshIndex].wireIndex =
                    existing->meshes[meshIndex].wireIndex;
            }
            stagedRecords[static_cast<std::size_t>(existingIndex)] = target.object;
            continue;
        }

        if (!existingRecordBudgetValid
            || stagedRecords.size() >= kMaxBakeItems
            || target.object.meshes.size() > kMaxBakeItems - aggregateMeshCount)
        {
            return rejected(kBudgetMessage);
        }
        std::size_t targetVertexCount = 0;
        for (const MotsArchLightMesh& mesh : target.object.meshes)
        {
            if (mesh.vertices.size() > kMaxBakeItems - targetVertexCount)
            {
                return rejected(kBudgetMessage);
            }
            targetVertexCount += mesh.vertices.size();
        }
        if (targetVertexCount > kMaxBakeItems - aggregateVertexCount)
        {
            return rejected(kBudgetMessage);
        }
        while (nextWireIndex <= std::numeric_limits<std::int32_t>::max()
            && usedWireIndices.contains(static_cast<std::int32_t>(nextWireIndex)))
        {
            ++nextWireIndex;
        }
        if (nextWireIndex > std::numeric_limits<std::int32_t>::max())
        {
            return rejected(kBudgetMessage);
        }
        target.object.wireIndex = static_cast<std::int32_t>(nextWireIndex);
        aggregateMeshCount += target.object.meshes.size();
        aggregateVertexCount += targetVertexCount;
        usedWireIndices.insert(target.object.wireIndex);
        ++nextWireIndex;
        stagedRecords.push_back(target.object);
        target.destinationIndex = static_cast<std::int32_t>(stagedRecords.size() - 1u);
    }

    for (const StagedBakeTarget& target : staged)
    {
        if (target.changed)
        {
            appliedResult.changedThingIndices.push_back(target.target->thingIndex);
        }
    }
    appliedResult.provenanceChanged = provenanceChanged;
    if (appliedResult.changedThingIndices.empty() && !provenanceChanged)
    {
        return { MotsArchLightingBakeStatus::Noop, std::string(kNoopMessage), {} };
    }

    // All allocations and validation are complete. Swap the new ARCH table
    // and provenance, then publish already-validated owner references.
    for (const StagedBakeTarget& target : staged)
    {
        if (target.changed)
        {
            stagedReferences[static_cast<std::size_t>(target.target->thingIndex)] =
                target.destinationIndex;
        }
    }
    level.motsArchLighting.swap(stagedRecords);
    level.motsArchLightingBakeBaselines.swap(stagedBaselines);
    for (std::size_t thingIndex = 0; thingIndex < level.things.size(); ++thingIndex)
    {
        level.things[thingIndex].archLightingIndex = stagedReferences[thingIndex];
    }
    std::sort(appliedResult.changedThingIndices.begin(),
        appliedResult.changedThingIndices.end());
    appliedResult.changedThingIndices.erase(
        std::unique(appliedResult.changedThingIndices.begin(),
            appliedResult.changedThingIndices.end()),
        appliedResult.changedThingIndices.end());
    return appliedResult;
}

} // namespace sed::level
