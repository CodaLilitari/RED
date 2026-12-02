#include "sed/level/lighting_loss_cuts.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <set>
#include <utility>

#include "sed/level/cleave.hpp"
#include "sed/level/cog_logical_bindings.hpp"
#include "sed/level/geometry.hpp"
#include "sed/text.hpp"

namespace sed::level
{

namespace
{

struct Rgb3
{
    double r{};
    double g{};
    double b{};
};

constexpr double clampUnit(const double v) noexcept
{
    return v < 0.0 ? 0.0 : (v > 1.0 ? 1.0 : v);
}

bool storesScalarInAlpha(const Level& level) noexcept
{
    if (level.kind == ProjectType::JKDF2 && level.extendedRgbLightingForJk)
    {
        return false;
    }
    return level.kind == ProjectType::JKDF2 || level.kind == ProjectType::DroidWorks;
}

Rgb3 readStoredCornerLight(const Level& level, const ColorF& c) noexcept
{
    const auto safe = [](const float v) noexcept -> double
    {
        return std::isfinite(v) ? static_cast<double>(v) : 0.0;
    };
    const double r = safe(c.r);
    const double g = safe(c.g);
    const double b = safe(c.b);
    const double a = safe(c.a);
    if (storesScalarInAlpha(level))
    {
        if (std::abs(r - 1.0) <= 1e-6 && std::abs(g - 1.0) <= 1e-6 && std::abs(b - 1.0) <= 1e-6)
        {
            return { a, a, a };
        }
        if (std::abs(a - 1.0) <= 1e-6 && (r < 1.0 - 1e-6 || g < 1.0 - 1e-6 || b < 1.0 - 1e-6))
        {
            return { r, g, b };
        }
        return { a, a, a };
    }
    return { r, g, b };
}

ColorF packStoredCornerLight(const Level& level, const Rgb3& rgb, const float preserveAlpha) noexcept
{
    const float r = static_cast<float>(clampUnit(rgb.r));
    const float g = static_cast<float>(clampUnit(rgb.g));
    const float b = static_cast<float>(clampUnit(rgb.b));
    if (storesScalarInAlpha(level))
    {
        const float mono = static_cast<float>(clampUnit((rgb.r + rgb.g + rgb.b) / 3.0));
        return { mono, mono, mono, mono };
    }
    return { r, g, b, std::isfinite(preserveAlpha) ? preserveAlpha : 1.0f };
}

Rgb3 combineSurfaceLight(const Rgb3& base, const Surface& surf, const Sector& sec) noexcept
{
    const auto ch = [](const double c, const float faceExtra, const float secExtra) noexcept -> double
    {
        const double fe = std::isfinite(faceExtra) ? static_cast<double>(faceExtra) : 0.0;
        const double se = std::isfinite(secExtra) ? static_cast<double>(secExtra) : 0.0;
        return std::max(clampUnit(se), clampUnit(c + fe));
    };
    return {
        ch(base.r, surf.extraLight.r, sec.extraLight.r),
        ch(base.g, surf.extraLight.g, sec.extraLight.g),
        ch(base.b, surf.extraLight.b, sec.extraLight.b)
    };
}

bool extractSurfacePolygon(
    const Sector& sector,
    const Surface& surface,
    std::vector<TVector>& outVerts,
    TVector& outUnitNormal) noexcept
{
    outVerts.clear();
    if (surface.vertices.size() < 3)
    {
        return false;
    }
    outVerts.reserve(surface.vertices.size());
    for (const std::int32_t vi : surface.vertices)
    {
        if (vi < 0 || static_cast<std::size_t>(vi) >= sector.vertices.size())
        {
            return false;
        }
        const Vertex& v = sector.vertices[static_cast<std::size_t>(vi)];
        if (!std::isfinite(v.x) || !std::isfinite(v.y) || !std::isfinite(v.z))
        {
            return false;
        }
        outVerts.push_back({ v.x, v.y, v.z });
    }

    TVector n = surface.normal;
    double nLen = n.Length();
    if (!std::isfinite(nLen) || nLen < 1e-6)
    {
        n = surfaceCalcNormalNewell(sector, surface);
        nLen = n.Length();
        if (!std::isfinite(nLen) || nLen < 1e-6)
        {
            return false;
        }
    }
    outUnitNormal = n.Scaled(1.0 / nLen);
    return true;
}

double polygonArea3D(const std::vector<TVector>& poly) noexcept
{
    if (poly.size() < 3)
    {
        return 0.0;
    }
    double area = 0.0;
    for (std::size_t i = 1; i + 1 < poly.size(); ++i)
    {
        const TVector e1 = poly[i].Sub(poly[0]);
        const TVector e2 = poly[i + 1].Sub(poly[0]);
        area += 0.5 * e1.Cross(e2).Length();
    }
    return area;
}

void buildTangentBasis(const TVector& unitNormal, TVector& outU, TVector& outV) noexcept
{
    if (std::abs(unitNormal.z) > 0.7071067811865475)
    {
        // Floor/ceiling: project world +X onto surface plane so grid-snapped cuts align to X/Y.
        const TVector rawU = TVector{ 1.0, 0.0, 0.0 }.Sub(unitNormal.Scaled(unitNormal.x));
        const double len = rawU.Length();
        outU = len > 1e-8 ? rawU.Scaled(1.0 / len) : TVector{ 1.0, 0.0, 0.0 };
    }
    else
    {
        // Wall/slope: horizontal tangent first, then surface-upward tangent.
        const TVector rawU{ -unitNormal.y, unitNormal.x, 0.0 };
        const double len = rawU.Length();
        outU = len > 1e-8 ? rawU.Scaled(1.0 / len) : TVector{ 1.0, 0.0, 0.0 };
    }
    outV = unitNormal.Cross(outU).Normalized();
}

bool pointInsideConvexPolygon3D(
    const Sector& sector,
    const Surface& surface,
    const TVector& point,
    const double edgeTolerance) noexcept
{
    const std::size_t n = surface.vertices.size();
    if (n < 3)
    {
        return false;
    }
    TVector normal = surface.normal;
    double nLen = normal.Length();
    if (!std::isfinite(nLen) || nLen < 1e-6)
    {
        normal = surfaceCalcNormalNewell(sector, surface);
        nLen = normal.Length();
        if (!std::isfinite(nLen) || nLen < 1e-6)
        {
            return false;
        }
    }
    const TVector unitN = normal.Scaled(1.0 / nLen);

    bool hasPos = false;
    bool hasNeg = false;
    for (std::size_t i = 0; i < n; ++i)
    {
        const std::int32_t ia = surface.vertices[i];
        const std::int32_t ib = surface.vertices[(i + 1) % n];
        if (ia < 0 || ib < 0
            || static_cast<std::size_t>(ia) >= sector.vertices.size()
            || static_cast<std::size_t>(ib) >= sector.vertices.size())
        {
            return false;
        }
        const Vertex& va = sector.vertices[static_cast<std::size_t>(ia)];
        const Vertex& vb = sector.vertices[static_cast<std::size_t>(ib)];
        const TVector edge{ vb.x - va.x, vb.y - va.y, vb.z - va.z };
        const double edgeLen = edge.Length();
        if (edgeLen < 1e-12)
        {
            continue;
        }
        const TVector toP{ point.x - va.x, point.y - va.y, point.z - va.z };
        const double signedDist = unitN.Dot(edge.Cross(toP)) / edgeLen;
        if (signedDist > edgeTolerance)
        {
            hasPos = true;
        }
        else if (signedDist < -edgeTolerance)
        {
            hasNeg = true;
        }
        if (hasPos && hasNeg)
        {
            return false;
        }
    }
    return true;
}

class SceneLightEvaluator
{
public:
    SceneLightEvaluator(
        const Level& level,
        const bool angleShading,
        const bool raycastShadows,
        const std::int32_t maxPortalDepth)
        : level_(level)
        , angleShading_(angleShading)
        , raycastShadows_(raycastShadows)
        , maxPortalDepth_(std::max<std::int32_t>(1, maxPortalDepth))
    {
        if (raycastShadows_)
        {
            sectorContainment_.rebuild(level_);
            solidPickIndex_.rebuild(level_);
        }

        const bool isMots = (level_.kind == ProjectType::MOTS);
        for (const SedLight& light : level_.lights)
        {
            const double intensity = isMots ? light.effectiveRgbIntensity() : light.intensity;
            if (!std::isfinite(intensity) || !std::isfinite(light.range)
                || intensity <= 0.0 || light.range <= 1e-6
                || !std::isfinite(light.position.x)
                || !std::isfinite(light.position.y)
                || !std::isfinite(light.position.z))
            {
                continue;
            }
            // Skip sun anchors, directional suns, and non-MotS multiply lights.
            if ((light.flags & LF_SunAnchor) != 0 || (light.flags & LF_Sun) != 0)
            {
                continue;
            }
            if (!isMots && (light.flags & LF_Multiply) != 0)
            {
                continue;
            }

            PreparedLight pl{};
            pl.light = &light;
            pl.intensity = intensity;
            pl.sectorIndex = raycastShadows_
                ? sectorContainment_.findContainingSector(
                    level_, light.position.x, light.position.y, light.position.z)
                : -1;
            lights_.push_back(pl);
        }
    }

    [[nodiscard]] std::int32_t locateSector(const TVector& p, const std::int32_t preferred = -1) const noexcept
    {
        if (!raycastShadows_)
        {
            return preferred;
        }
        return sectorContainment_.findContainingSector(level_, p.x, p.y, p.z, preferred);
    }

    [[nodiscard]] bool hasUnoccludedPath(
        const TVector& srcPos,
        const std::int32_t srcSector,
        const TVector& dstPos,
        const TVector& dstInwardNormal,
        const std::int32_t dstSector) const noexcept
    {
        if (!raycastShadows_)
        {
            return true;
        }
        const TVector dstInset = dstPos.Add(dstInwardNormal.Scaled(1e-4));
        const TVector delta = dstInset.Sub(srcPos);
        const double dist = delta.Length();
        if (dist <= 2e-4)
        {
            return true;
        }

        // Portal walk when the source lies inside a known convex sector.
        if (srcSector >= 0 && static_cast<std::size_t>(srcSector) < level_.sectors.size()
            && dstSector >= 0 && static_cast<std::size_t>(dstSector) < level_.sectors.size())
        {
            std::int32_t curSector = srcSector;
            std::int32_t prevSector = -1;
            double tCur = 0.0;
            for (std::int32_t step = 0; step <= maxPortalDepth_; ++step)
            {
                if (curSector == dstSector)
                {
                    return true;
                }
                const Sector& sec = level_.sectors[static_cast<std::size_t>(curSector)];
                double bestT = std::numeric_limits<double>::infinity();
                std::int32_t nextSector = -1;
                bool hitBlockingFace = false;

                for (const Surface& surf : sec.surfaces)
                {
                    if (surf.vertices.size() < 3)
                    {
                        continue;
                    }
                    // Surface normals point inward; an exiting ray has dot(delta, normal) < 0.
                    const double denom = delta.Dot(surf.normal);
                    if (denom >= -1e-12)
                    {
                        continue;
                    }
                    const std::int32_t v0Idx = surf.vertices[0];
                    if (v0Idx < 0 || static_cast<std::size_t>(v0Idx) >= sec.vertices.size())
                    {
                        continue;
                    }
                    const Vertex& v0 = sec.vertices[static_cast<std::size_t>(v0Idx)];
                    const TVector toPlane{ v0.x - srcPos.x, v0.y - srcPos.y, v0.z - srcPos.z };
                    const double t = toPlane.Dot(surf.normal) / denom;
                    if (t < tCur - 1e-5 || t > 1.0 + 1e-5)
                    {
                        continue;
                    }
                    const TVector hitPt = srcPos.Add(delta.Scaled(t));
                    if (!pointInsideConvexPolygon3D(sec, surf, hitPt, 1e-4))
                    {
                        continue;
                    }

                    if (t < bestT - 1e-5)
                    {
                        bestT = t;
                        if (surf.adjoin.has_value()
                            && (surf.adjoinFlags & SAF_BlockLight) == 0
                            && surf.adjoin->sector >= 0
                            && static_cast<std::size_t>(surf.adjoin->sector) < level_.sectors.size()
                            && surf.adjoin->sector != prevSector)
                        {
                            nextSector = surf.adjoin->sector;
                            hitBlockingFace = false;
                        }
                        else
                        {
                            nextSector = -1;
                            hitBlockingFace = true;
                        }
                    }
                    else if (std::abs(t - bestT) <= 1e-5 && nextSector < 0)
                    {
                        // Coplanar subdivided portal seam: admit if any coplanar piece is an open portal.
                        if (surf.adjoin.has_value()
                            && (surf.adjoinFlags & SAF_BlockLight) == 0
                            && surf.adjoin->sector >= 0
                            && static_cast<std::size_t>(surf.adjoin->sector) < level_.sectors.size()
                            && surf.adjoin->sector != prevSector)
                        {
                            nextSector = surf.adjoin->sector;
                            hitBlockingFace = false;
                        }
                    }
                }

                if (bestT >= 1.0 - 1e-4
                    && sectorContainsPoint(level_.sectors[static_cast<std::size_t>(dstSector)],
                        dstInset.x, dstInset.y, dstInset.z))
                {
                    return true;
                }
                if (hitBlockingFace || nextSector < 0)
                {
                    return false;
                }
                prevSector = curSector;
                curSector = nextSector;
                tCur = bestT + 1e-6;
            }
            return false;
        }

        // Fallback segment raycast when source lies outside sectors.
        const TVector dir = delta.Scaled(1.0 / dist);
        const auto hits = solidPickIndex_.pickSurfaces(level_, srcPos, dir, dist - 2e-4);
        for (const SurfacePickHit& hit : hits)
        {
            if (hit.distance <= 2e-4 || hit.distance >= dist - 2e-4)
            {
                continue;
            }
            const Sector& sec = level_.sectors[static_cast<std::size_t>(hit.surface.sector)];
            const Surface& surf = sec.surfaces[static_cast<std::size_t>(hit.surface.surface)];
            if (!surf.adjoin.has_value() || (surf.adjoinFlags & SAF_BlockLight) != 0)
            {
                return false;
            }
        }
        return true;
    }

    [[nodiscard]] Rgb3 evaluateDirectPointLights(
        const TVector& worldPoint,
        const TVector& unitNormal,
        const std::int32_t sectorIndex) const noexcept
    {
        Rgb3 accum{};
        const bool mono = storesScalarInAlpha(level_);
        for (const PreparedLight& pl : lights_)
        {
            const SedLight& light = *pl.light;
            const TVector toLight = light.position.Sub(worldPoint);
            const double distSq = toLight.LengthSqr();
            const double rangeSq = light.range * light.range;
            if (distSq <= 1e-18 || distSq >= rangeSq)
            {
                continue;
            }
            const double nDotToLight = toLight.Dot(unitNormal);
            if (nDotToLight <= 0.0)
            {
                continue;
            }

            const double dist = std::sqrt(distSq);
            double spotFactor = 1.0;
            if (light.spotDirection.has_value())
            {
                TVector spotDir = *light.spotDirection;
                const double sLen = spotDir.Length();
                if (sLen > 1e-8)
                {
                    spotDir = spotDir.Scaled(1.0 / sLen);
                    const TVector lightToPoint = toLight.Scaled(-1.0 / dist);
                    const double cosAngle = spotDir.Dot(lightToPoint);
                    const double outerRad = DegToRad(std::clamp(light.spotOuterConeDeg, 0.1, 179.9));
                    const double innerRad = DegToRad(std::clamp(light.spotInnerConeDeg, 0.0, light.spotOuterConeDeg));
                    const double cosOuter = std::cos(outerRad);
                    const double cosInner = std::cos(innerRad);
                    if (cosAngle <= cosOuter)
                    {
                        continue;
                    }
                    if (cosAngle < cosInner && cosInner > cosOuter + 1e-9)
                    {
                        const double t = (cosAngle - cosOuter) / (cosInner - cosOuter);
                        spotFactor = t * t * (3.0 - 2.0 * t);
                    }
                }
            }

            if (raycastShadows_ && (light.flags & LF_NoBlock) == 0)
            {
                if (!hasUnoccludedPath(light.position, pl.sectorIndex, worldPoint, unitNormal, sectorIndex))
                {
                    continue;
                }
            }

            const double falloff = (light.range - dist) / light.range;
            double weight = pl.intensity * falloff * falloff * spotFactor;
            if (angleShading_)
            {
                weight *= std::max(0.0, nDotToLight / dist);
            }

            if (mono)
            {
                const double scalar = weight * static_cast<double>(light.color.intensity());
                accum.r += scalar;
                accum.g += scalar;
                accum.b += scalar;
            }
            else
            {
                accum.r += weight * static_cast<double>(light.color.r);
                accum.g += weight * static_cast<double>(light.color.g);
                accum.b += weight * static_cast<double>(light.color.b);
            }
        }
        return accum;
    }

private:
    struct PreparedLight
    {
        const SedLight* light{};
        double intensity{};
        std::int32_t sectorIndex{ -1 };
    };

    const Level& level_;
    bool angleShading_{ true };
    bool raycastShadows_{ true };
    std::int32_t maxPortalDepth_{ 16 };
    SectorContainmentIndex sectorContainment_{};
    SurfacePickIndex solidPickIndex_{};
    std::vector<PreparedLight> lights_{};
};

bool isEligibleGouraudSurface(const Sector& sector, const Surface& surface, const bool skipSky) noexcept
{
    if (surface.geo == 0 || surface.adjoin.has_value() || surface.light == 0)
    {
        return false;
    }
    if (skipSky && (surface.surfaceFlags & (SF_SkyHorizon | SF_SkyCeiling)) != 0)
    {
        return false;
    }
    if (surface.vertices.size() < 3 || surface.texVertices.size() != surface.vertices.size())
    {
        return false;
    }
    for (const std::int32_t vi : surface.vertices)
    {
        if (vi < 0 || static_cast<std::size_t>(vi) >= sector.vertices.size())
        {
            return false;
        }
    }
    return true;
}

std::optional<SurfaceLightingLoss> evaluateSingleSurfaceLoss(
    const Level& level,
    const SurfaceRef ref,
    const SceneLightEvaluator& evaluator,
    const LightingLossOptions& options)
{
    if (ref.sector < 0 || static_cast<std::size_t>(ref.sector) >= level.sectors.size())
    {
        return std::nullopt;
    }
    const Sector& sector = level.sectors[static_cast<std::size_t>(ref.sector)];
    if (ref.surface < 0 || static_cast<std::size_t>(ref.surface) >= sector.surfaces.size())
    {
        return std::nullopt;
    }
    const Surface& surface = sector.surfaces[static_cast<std::size_t>(ref.surface)];
    if (!isEligibleGouraudSurface(sector, surface, options.skipSky))
    {
        return std::nullopt;
    }

    std::vector<TVector> verts3d;
    TVector unitNormal{};
    if (!extractSurfacePolygon(sector, surface, verts3d, unitNormal))
    {
        return std::nullopt;
    }
    if (polygonArea3D(verts3d) <= 1e-10)
    {
        return std::nullopt;
    }

    const std::size_t n = verts3d.size();
    std::vector<Rgb3> cornerEffective(n);
    for (std::size_t i = 0; i < n; ++i)
    {
        const Rgb3 rawCorner = readStoredCornerLight(level, surface.texVertices[i].color);
        cornerEffective[i] = combineSurfaceLight(rawCorner, surface, sector);
    }

    TVector uAxis{}, vAxis{};
    buildTangentBasis(unitNormal, uAxis, vAxis);
    const TVector origin = verts3d[0];

    struct Vec2
    {
        double u{};
        double v{};
    };
    std::vector<Vec2> verts2d(n);
    double minU = 0.0;
    double maxU = 0.0;
    double minV = 0.0;
    double maxV = 0.0;
    for (std::size_t i = 0; i < n; ++i)
    {
        const TVector rel = verts3d[i].Sub(origin);
        verts2d[i] = { rel.Dot(uAxis), rel.Dot(vAxis) };
        if (i == 0)
        {
            minU = maxU = verts2d[i].u;
            minV = maxV = verts2d[i].v;
        }
        else
        {
            minU = std::min(minU, verts2d[i].u);
            maxU = std::max(maxU, verts2d[i].u);
            minV = std::min(minV, verts2d[i].v);
            maxV = std::max(maxV, verts2d[i].v);
        }
    }

    const double spacing = (std::isfinite(options.sampleSpacing) && options.sampleSpacing > 1e-4)
        ? options.sampleSpacing
        : 0.25;
    const std::size_t loSteps = std::max<std::size_t>(1, options.minSamplesPerAxis);
    const std::size_t hiSteps = std::max<std::size_t>(loSteps, options.maxSamplesPerAxis);
    const auto stepsForSpan = [&](const double span) noexcept -> std::size_t
    {
        const auto raw = static_cast<std::size_t>(std::ceil(std::max(0.0, span) / spacing));
        return std::clamp(raw, loSteps, hiSteps);
    };
    const std::size_t stepsU = stepsForSpan(maxU - minU);
    const std::size_t stepsV = stepsForSpan(maxV - minV);
    const double stepU = (maxU - minU) / static_cast<double>(stepsU);
    const double stepV = (maxV - minV) / static_cast<double>(stepsV);

    std::vector<Vec2> candidates;
    candidates.reserve(stepsU * stepsV + n);
    for (std::size_t iv = 0; iv < stepsV; ++iv)
    {
        const double v = minV + (static_cast<double>(iv) + 0.5) * stepV;
        for (std::size_t iu = 0; iu < stepsU; ++iu)
        {
            const double u = minU + (static_cast<double>(iu) + 0.5) * stepU;
            candidates.push_back({ u, v });
        }
    }
    // Always include fan-triangle centroids so thin/triangular faces have guaranteed interior coverage.
    for (std::size_t k = 1; k + 1 < n; ++k)
    {
        candidates.push_back({
            (verts2d[0].u + verts2d[k].u + verts2d[k + 1].u) / 3.0,
            (verts2d[0].v + verts2d[k].v + verts2d[k + 1].v) / 3.0
        });
    }

    SurfaceLightingLoss loss{};
    loss.surface = ref;
    double sumSq = 0.0;

    // Evaluate against Sith Engine's exact triangle-fan Gouraud decomposition (0, k, k+1).
    for (const Vec2& sample : candidates)
    {
        for (std::size_t k = 1; k + 1 < n; ++k)
        {
            const Vec2& a = verts2d[0];
            const Vec2& b = verts2d[k];
            const Vec2& c = verts2d[k + 1];
            const double denom = (b.v - c.v) * (a.u - c.u) + (c.u - b.u) * (a.v - c.v);
            if (std::abs(denom) <= 1e-12)
            {
                continue;
            }
            double w0 = ((b.v - c.v) * (sample.u - c.u) + (c.u - b.u) * (sample.v - c.v)) / denom;
            double wk = ((c.v - a.v) * (sample.u - c.u) + (a.u - c.u) * (sample.v - c.v)) / denom;
            double wk1 = 1.0 - w0 - wk;
            if (w0 < -1e-7 || wk < -1e-7 || wk1 < -1e-7)
            {
                continue;
            }
            w0 = std::max(0.0, w0);
            wk = std::max(0.0, wk);
            wk1 = std::max(0.0, wk1);
            const double wSum = w0 + wk + wk1;
            if (wSum <= 1e-12)
            {
                continue;
            }
            w0 /= wSum;
            wk /= wSum;
            wk1 /= wSum;

            // Exclude samples practically sitting on an original vertex.
            if (w0 > 0.999 && (k == 1 || k + 2 == n))
            {
                break;
            }
            if (wk > 0.999 || wk1 > 0.999)
            {
                break;
            }

            const TVector worldPt{
                verts3d[0].x * w0 + verts3d[k].x * wk + verts3d[k + 1].x * wk1,
                verts3d[0].y * w0 + verts3d[k].y * wk + verts3d[k + 1].y * wk1,
                verts3d[0].z * w0 + verts3d[k].z * wk + verts3d[k + 1].z * wk1
            };

            const Rgb3 gouraud{
                cornerEffective[0].r * w0 + cornerEffective[k].r * wk + cornerEffective[k + 1].r * wk1,
                cornerEffective[0].g * w0 + cornerEffective[k].g * wk + cornerEffective[k + 1].g * wk1,
                cornerEffective[0].b * w0 + cornerEffective[k].b * wk + cornerEffective[k + 1].b * wk1
            };

            const Rgb3 directRaw = evaluator.evaluateDirectPointLights(worldPt, unitNormal, ref.sector);
            const Rgb3 directEff = combineSurfaceLight(directRaw, surface, sector);

            const double err = std::max({
                std::abs(directEff.r - gouraud.r),
                std::abs(directEff.g - gouraud.g),
                std::abs(directEff.b - gouraud.b)
            });

            if (loss.sampleCount == 0 || err > loss.maxError)
            {
                loss.maxError = err;
                loss.peakWorldPoint = worldPt;
            }
            sumSq += err * err;
            ++loss.sampleCount;
            break; // Point handled by the first containing fan triangle.
        }
    }

    if (loss.sampleCount == 0)
    {
        return std::nullopt;
    }
    loss.rmsError = std::sqrt(sumSq / static_cast<double>(loss.sampleCount));
    return loss;
}

void recomputeSurfaceDirectCorners(
    Level& level,
    const SurfaceRef ref,
    const SceneLightEvaluator& evaluator) noexcept
{
    if (ref.sector < 0 || static_cast<std::size_t>(ref.sector) >= level.sectors.size())
    {
        return;
    }
    Sector& sector = level.sectors[static_cast<std::size_t>(ref.sector)];
    if (ref.surface < 0 || static_cast<std::size_t>(ref.surface) >= sector.surfaces.size())
    {
        return;
    }
    Surface& surface = sector.surfaces[static_cast<std::size_t>(ref.surface)];
    if (surface.light == 0 || surface.texVertices.size() != surface.vertices.size())
    {
        return;
    }
    std::vector<TVector> verts3d;
    TVector unitNormal{};
    if (!extractSurfacePolygon(sector, surface, verts3d, unitNormal))
    {
        return;
    }
    for (std::size_t i = 0; i < verts3d.size(); ++i)
    {
        const Rgb3 direct = evaluator.evaluateDirectPointLights(verts3d[i], unitNormal, ref.sector);
        surface.texVertices[i].color = packStoredCornerLight(level, direct, surface.texVertices[i].color.a);
    }
}

struct CandidateAxisCut
{
    TVector axis{};
    double coord{};
    double minSideSpan{};
    bool valid{ false };
};

CandidateAxisCut chooseCutOnAxis(
    const std::vector<TVector>& poly,
    const TVector& axis,
    const TVector& peakPoint,
    const double minPieceSpan,
    const double gridSnapStep) noexcept
{
    CandidateAxisCut out{};
    out.axis = axis;
    if (poly.size() < 3)
    {
        return out;
    }
    double projMin = poly[0].Dot(axis);
    double projMax = projMin;
    for (std::size_t i = 1; i < poly.size(); ++i)
    {
        const double p = poly[i].Dot(axis);
        projMin = std::min(projMin, p);
        projMax = std::max(projMax, p);
    }
    const double span = projMax - projMin;
    if (span < 2.0 * minPieceSpan + 1e-6)
    {
        return out;
    }

    const double loBound = projMin + minPieceSpan;
    const double hiBound = projMax - minPieceSpan;
    const double softMargin = std::max(minPieceSpan, 0.15 * span);
    double target = peakPoint.Dot(axis);
    // Keep cuts near peakWorldPoint when interior; pull inward from extreme edges so cuts stay clean.
    if (target < projMin + softMargin || target > projMax - softMargin)
    {
        target = std::clamp(target, projMin + softMargin, projMax - softMargin);
    }
    target = std::clamp(target, loBound, hiBound);

    double chosen = target;
    if (std::isfinite(gridSnapStep) && gridSnapStep > 1e-6)
    {
        const double nearest = std::round(target / gridSnapStep) * gridSnapStep;
        if (nearest >= loBound && nearest <= hiBound)
        {
            chosen = nearest;
        }
        else
        {
            const double down = std::floor(target / gridSnapStep) * gridSnapStep;
            const double up = std::ceil(target / gridSnapStep) * gridSnapStep;
            const bool downOk = (down >= loBound && down <= hiBound);
            const bool upOk = (up >= loBound && up <= hiBound);
            if (downOk && upOk)
            {
                chosen = (std::abs(target - down) <= std::abs(up - target)) ? down : up;
            }
            else if (downOk)
            {
                chosen = down;
            }
            else if (upOk)
            {
                chosen = up;
            }
        }
    }

    const double sideA = chosen - projMin;
    const double sideB = projMax - chosen;
    if (sideA < minPieceSpan - 1e-9 || sideB < minPieceSpan - 1e-9)
    {
        return out;
    }
    out.coord = chosen;
    out.minSideSpan = std::min(sideA, sideB);
    out.valid = true;
    return out;
}

} // namespace

std::vector<SurfaceLightingLoss> analyzeSurfaceLightingLoss(
    const Level& level,
    const LightingLossOptions& options)
{
    std::vector<SurfaceLightingLoss> results;
    if (level.sectors.empty())
    {
        return results;
    }

    const SceneLightEvaluator evaluator(
        level, options.angleShading, options.raycastShadows, options.maxPortalDepth);

    if (!options.targetSurfaces.empty())
    {
        std::set<std::pair<std::int32_t, std::int32_t>> seen;
        for (const SurfaceRef ref : options.targetSurfaces)
        {
            if (!seen.emplace(ref.sector, ref.surface).second)
            {
                continue;
            }
            if (const auto loss = evaluateSingleSurfaceLoss(level, ref, evaluator, options))
            {
                results.push_back(*loss);
            }
        }
    }
    else
    {
        for (std::size_t s = 0; s < level.sectors.size(); ++s)
        {
            const Sector& sec = level.sectors[s];
            for (std::size_t f = 0; f < sec.surfaces.size(); ++f)
            {
                const SurfaceRef ref{ static_cast<std::int32_t>(s), static_cast<std::int32_t>(f) };
                if (const auto loss = evaluateSingleSurfaceLoss(level, ref, evaluator, options))
                {
                    results.push_back(*loss);
                }
            }
        }
    }

    std::sort(results.begin(), results.end(),
        [](const SurfaceLightingLoss& a, const SurfaceLightingLoss& b) noexcept
        {
            if (std::abs(a.maxError - b.maxError) > 1e-9)
            {
                return a.maxError > b.maxError;
            }
            if (std::abs(a.rmsError - b.rmsError) > 1e-9)
            {
                return a.rmsError > b.rmsError;
            }
            if (a.surface.sector != b.surface.sector)
            {
                return a.surface.sector < b.surface.sector;
            }
            return a.surface.surface < b.surface.surface;
        });
    return results;
}

LightingDetailCutResult levelCutSurfacesForLightingDetail(
    Level& level,
    const LightingDetailCutOptions& options)
{
    LightingDetailCutResult result{};
    if (!std::isfinite(options.errorThreshold) || options.errorThreshold < 0.0
        || !std::isfinite(options.minPieceSpan) || options.minPieceSpan <= 0.0
        || options.maxPiecesPerSurface < 1 || options.maxNewSurfaces < 0)
    {
        result.ok = false;
        result.refusal = "badOptions";
        return result;
    }

    if (!level.cogs.empty())
    {
        (void)levelEnsureCogLogicalBindings(level);
    }

    LightingLossOptions initialLossOpts = options.analysis;
    initialLossOpts.targetSurfaces = options.targetSurfaces;
    const std::vector<SurfaceLightingLoss> initialLosses = analyzeSurfaceLightingLoss(level, initialLossOpts);
    result.surfacesAnalyzed = static_cast<std::int32_t>(initialLosses.size());
    if (!initialLosses.empty())
    {
        result.maxErrorBefore = initialLosses.front().maxError;
        result.maxErrorAfter = initialLosses.front().maxError;
    }

    if (initialLosses.empty() || options.maxPiecesPerSurface == 1 || options.maxNewSurfaces == 0)
    {
        return result;
    }

    std::vector<SurfaceRef> candidates;
    for (const SurfaceLightingLoss& entry : initialLosses)
    {
        if (entry.maxError >= options.errorThreshold)
        {
            candidates.push_back(entry.surface);
        }
    }
    if (candidates.empty())
    {
        return result;
    }

    for (const SurfaceRef origRef : candidates)
    {
        if (result.newSurfacesCreated >= options.maxNewSurfaces)
        {
            break;
        }
        if (origRef.sector < 0 || static_cast<std::size_t>(origRef.sector) >= level.sectors.size())
        {
            continue;
        }
        const Sector& checkSec = level.sectors[static_cast<std::size_t>(origRef.sector)];
        if (origRef.surface < 0 || static_cast<std::size_t>(origRef.surface) >= checkSec.surfaces.size())
        {
            continue;
        }
        if (options.skipCogProtectedSurfaces && levelIsSurfaceCogProtected(level, origRef, false))
        {
            ++result.cogProtectedSkips;
            continue;
        }

        std::vector<TVector> basePoly;
        TVector unitNormal{};
        if (!extractSurfacePolygon(checkSec, checkSec.surfaces[static_cast<std::size_t>(origRef.surface)],
                basePoly, unitNormal))
        {
            continue;
        }
        TVector axisU{}, axisV{};
        buildTangentBasis(unitNormal, axisU, axisV);

        std::vector<std::int32_t> pieceSurfaces{ origRef.surface };
        std::set<std::int32_t> exhaustedPieces;
        bool subdividedThisFace = false;

        while (static_cast<std::int32_t>(pieceSurfaces.size()) < options.maxPiecesPerSurface
            && result.newSurfacesCreated < options.maxNewSurfaces)
        {
            // Rebuild scene evaluator whenever sector topology changes so raycast/containment stay exact.
            const SceneLightEvaluator evaluator(
                level,
                options.analysis.angleShading,
                options.analysis.raycastShadows,
                options.analysis.maxPortalDepth);

            std::int32_t worstPiece = -1;
            SurfaceLightingLoss worstLoss{};
            for (const std::int32_t pieceIdx : pieceSurfaces)
            {
                if (exhaustedPieces.contains(pieceIdx))
                {
                    continue;
                }
                const SurfaceRef pieceRef{ origRef.sector, pieceIdx };
                const auto pieceLoss = evaluateSingleSurfaceLoss(level, pieceRef, evaluator, options.analysis);
                if (!pieceLoss || pieceLoss->maxError < options.errorThreshold)
                {
                    continue;
                }
                if (worstPiece < 0 || pieceLoss->maxError > worstLoss.maxError)
                {
                    worstPiece = pieceIdx;
                    worstLoss = *pieceLoss;
                }
            }

            if (worstPiece < 0)
            {
                break;
            }

            const SurfaceRef worstRef{ origRef.sector, worstPiece };
            std::vector<TVector> piecePoly;
            TVector pieceNormal{};
            if (!extractSurfacePolygon(
                    level.sectors[static_cast<std::size_t>(worstRef.sector)],
                    level.sectors[static_cast<std::size_t>(worstRef.sector)].surfaces[static_cast<std::size_t>(worstRef.surface)],
                    piecePoly,
                    pieceNormal))
            {
                exhaustedPieces.insert(worstPiece);
                continue;
            }

            std::array<CandidateAxisCut, 2> cuts{
                chooseCutOnAxis(piecePoly, axisU, worstLoss.peakWorldPoint, options.minPieceSpan, options.gridSnapStep),
                chooseCutOnAxis(piecePoly, axisV, worstLoss.peakWorldPoint, options.minPieceSpan, options.gridSnapStep)
            };
            if (cuts[1].valid && (!cuts[0].valid || cuts[1].minSideSpan > cuts[0].minSideSpan + 1e-6))
            {
                std::swap(cuts[0], cuts[1]);
            }

            bool cutApplied = false;
            bool hitCornerLimit = false;
            for (const CandidateAxisCut& cand : cuts)
            {
                if (!cand.valid)
                {
                    continue;
                }
                const double curProj = worstLoss.peakWorldPoint.Dot(cand.axis);
                const TVector cutPoint = worstLoss.peakWorldPoint.Add(cand.axis.Scaled(cand.coord - curProj));
                const std::size_t surfCountBefore =
                    level.sectors[static_cast<std::size_t>(worstRef.sector)].surfaces.size();

                const SurfaceCleaveResult cleaveRes = levelCleaveSurface(
                    level,
                    worstRef,
                    cand.axis,
                    cutPoint.x,
                    cutPoint.y,
                    cutPoint.z,
                    kMaxSurfaceVertices);

                if (cleaveRes == SurfaceCleaveResult::cornerLimit)
                {
                    hitCornerLimit = true;
                    continue;
                }
                if (cleaveRes != SurfaceCleaveResult::applied)
                {
                    continue;
                }

                const std::size_t surfCountAfter =
                    level.sectors[static_cast<std::size_t>(worstRef.sector)].surfaces.size();
                if (surfCountAfter <= surfCountBefore)
                {
                    continue;
                }

                const auto newPieceIdx = static_cast<std::int32_t>(surfCountAfter - 1);
                pieceSurfaces.push_back(newPieceIdx);
                ++result.newSurfacesCreated;
                subdividedThisFace = true;
                cutApplied = true;

                if (options.recomputeCornerLights)
                {
                    const SceneLightEvaluator postCutEval(
                        level,
                        options.analysis.angleShading,
                        options.analysis.raycastShadows,
                        options.analysis.maxPortalDepth);
                    recomputeSurfaceDirectCorners(level, worstRef, postCutEval);
                    recomputeSurfaceDirectCorners(level, { worstRef.sector, newPieceIdx }, postCutEval);
                }
                break;
            }

            if (!cutApplied)
            {
                if (hitCornerLimit)
                {
                    ++result.cornerLimitSkips;
                }
                exhaustedPieces.insert(worstPiece);
            }
        }

        if (subdividedThisFace)
        {
            ++result.surfacesSubdivided;
            for (const std::int32_t pieceIdx : pieceSurfaces)
            {
                result.resultingPieces.push_back({ origRef.sector, pieceIdx });
            }
        }
    }

    // Measure post-cut maximum lighting loss across the inspected scope (including newly created pieces).
    LightingLossOptions finalLossOpts = options.analysis;
    if (!options.targetSurfaces.empty())
    {
        std::set<std::pair<std::int32_t, std::int32_t>> scope;
        for (const SurfaceRef r : options.targetSurfaces)
        {
            scope.emplace(r.sector, r.surface);
        }
        for (const SurfaceRef r : result.resultingPieces)
        {
            scope.emplace(r.sector, r.surface);
        }
        finalLossOpts.targetSurfaces.clear();
        for (const auto& [s, f] : scope)
        {
            finalLossOpts.targetSurfaces.push_back({ s, f });
        }
    }
    const std::vector<SurfaceLightingLoss> finalLosses = analyzeSurfaceLightingLoss(level, finalLossOpts);
    result.maxErrorAfter = finalLosses.empty() ? 0.0 : finalLosses.front().maxError;
    return result;
}

std::vector<VirtualAreaLightSample> collectFullyLitSurfaceEmitters(
    const Level& level,
    const MaterialColorCallback& resolveMaterialColor,
    const FullyLitEmitterOptions& options)
{
    std::vector<VirtualAreaLightSample> emitters;
    if (!resolveMaterialColor
        || !std::isfinite(options.fullyLitBounceScale) || options.fullyLitBounceScale <= 0.0
        || !std::isfinite(options.range) || options.range <= 0.0)
    {
        return emitters;
    }

    const std::size_t maxPerFace = std::max<std::size_t>(1, options.maxSamplesPerSurface);
    const double spacing = (std::isfinite(options.sampleSpacing) && options.sampleSpacing > 1e-3)
        ? options.sampleSpacing
        : 0.5;

    for (std::size_t s = 0; s < level.sectors.size(); ++s)
    {
        const Sector& sec = level.sectors[s];
        for (std::size_t f = 0; f < sec.surfaces.size(); ++f)
        {
            const Surface& surf = sec.surfaces[f];
            // Non-sky FULLYLIT textured world surfaces:
            // lightMode == 0, geo != 0, adjoin < 0, !(surfaceFlags & (0x200 | 0x400))
            if (surf.light != 0 || surf.geo == 0 || surf.adjoin.has_value())
            {
                continue;
            }
            if ((surf.surfaceFlags & (SF_SkyHorizon | SF_SkyCeiling)) != 0)
            {
                continue;
            }
            const std::string_view matTrimmed = text::trimView(surf.material);
            if (matTrimmed.empty() || matTrimmed == "-" || text::iequalsAscii(matTrimmed, "none"))
            {
                continue;
            }

            std::vector<TVector> verts3d;
            TVector unitNormal{};
            if (!extractSurfacePolygon(sec, surf, verts3d, unitNormal))
            {
                continue;
            }
            const double faceArea = polygonArea3D(verts3d);
            if (faceArea <= 1e-8)
            {
                continue;
            }

            const std::optional<ColorF> resolvedColor = resolveMaterialColor(matTrimmed);
            if (!resolvedColor.has_value())
            {
                continue;
            }
            ColorF col = *resolvedColor;
            if (!std::isfinite(col.r) || !std::isfinite(col.g) || !std::isfinite(col.b))
            {
                continue;
            }
            col.r = clamp01(col.r);
            col.g = clamp01(col.g);
            col.b = clamp01(col.b);
            col.a = 1.0f;
            if (col.r <= 0.0f && col.g <= 0.0f && col.b <= 0.0f)
            {
                continue;
            }

            // Generate area sample positions across the polygon.
            TVector uAxis{}, vAxis{};
            buildTangentBasis(unitNormal, uAxis, vAxis);
            const TVector origin = verts3d[0];
            double minU = 0.0, maxU = 0.0, minV = 0.0, maxV = 0.0;
            for (std::size_t i = 0; i < verts3d.size(); ++i)
            {
                const TVector rel = verts3d[i].Sub(origin);
                const double u = rel.Dot(uAxis);
                const double v = rel.Dot(vAxis);
                if (i == 0)
                {
                    minU = maxU = u;
                    minV = maxV = v;
                }
                else
                {
                    minU = std::min(minU, u);
                    maxU = std::max(maxU, u);
                    minV = std::min(minV, v);
                    maxV = std::max(maxV, v);
                }
            }

            const auto maxAxisSteps = static_cast<std::size_t>(std::max(1.0, std::floor(std::sqrt(static_cast<double>(maxPerFace)))));
            const std::size_t stepsU = std::clamp<std::size_t>(
                static_cast<std::size_t>(std::ceil((maxU - minU) / spacing)), 1, maxAxisSteps);
            const std::size_t stepsV = std::clamp<std::size_t>(
                static_cast<std::size_t>(std::ceil((maxV - minV) / spacing)), 1, maxAxisSteps);

            std::vector<TVector> samplePts;
            if (stepsU > 1 || stepsV > 1)
            {
                const double du = (maxU - minU) / static_cast<double>(stepsU);
                const double dv = (maxV - minV) / static_cast<double>(stepsV);
                for (std::size_t iv = 0; iv < stepsV && samplePts.size() < maxPerFace; ++iv)
                {
                    for (std::size_t iu = 0; iu < stepsU && samplePts.size() < maxPerFace; ++iu)
                    {
                        const double u = minU + (static_cast<double>(iu) + 0.5) * du;
                        const double v = minV + (static_cast<double>(iv) + 0.5) * dv;
                        const TVector pt = origin.Add(uAxis.Scaled(u)).Add(vAxis.Scaled(v));
                        if (pointInsideConvexPolygon3D(sec, surf, pt, -1e-4))
                        {
                            samplePts.push_back(pt);
                        }
                    }
                }
            }

            if (samplePts.empty())
            {
                TVector centroid{};
                for (const TVector& p : verts3d)
                {
                    centroid = centroid.Add(p);
                }
                centroid = centroid.Scaled(1.0 / static_cast<double>(verts3d.size()));
                samplePts.push_back(centroid);
            }

            const double perSampleArea = faceArea / static_cast<double>(samplePts.size());
            // Scale total emitted power sublinearly/proportionally with area while keeping small panels crisp,
            // divided evenly across the surface's virtual area samples so subdividing samples preserves energy.
            const double areaFactor = std::clamp(std::sqrt(faceArea), 0.25, 2.5);
            const double perSampleIntensity =
                (options.fullyLitBounceScale * areaFactor) / static_cast<double>(samplePts.size());

            const SurfaceRef srcRef{ static_cast<std::int32_t>(s), static_cast<std::int32_t>(f) };
            for (const TVector& pt : samplePts)
            {
                VirtualAreaLightSample sample{};
                sample.sourceSurface = srcRef;
                sample.position = pt.Add(unitNormal.Scaled(1e-3));
                sample.normal = unitNormal;
                sample.color = col;
                sample.intensity = perSampleIntensity;
                sample.range = options.range;
                sample.area = perSampleArea;
                emitters.push_back(sample);
            }
        }
    }
    return emitters;
}

std::size_t applyFullyLitSurfaceBounce(
    Level& level,
    const std::span<const VirtualAreaLightSample> emitters,
    const bool raycastOcclusion,
    const std::int32_t maxPortalDepth)
{
    if (emitters.empty() || level.sectors.empty())
    {
        return 0;
    }

    const SceneLightEvaluator evaluator(level, true, raycastOcclusion, maxPortalDepth);
    std::vector<std::int32_t> emitterSectors(emitters.size(), -1);
    for (std::size_t e = 0; e < emitters.size(); ++e)
    {
        emitterSectors[e] = evaluator.locateSector(emitters[e].position, emitters[e].sourceSurface.sector);
    }

    std::size_t modifiedCorners = 0;
    for (std::size_t s = 0; s < level.sectors.size(); ++s)
    {
        Sector& sec = level.sectors[s];
        const TBox secBounds = sectorCalcBBox(sec);

        std::vector<std::size_t> activeEmitters;
        for (std::size_t e = 0; e < emitters.size(); ++e)
        {
            const VirtualAreaLightSample& em = emitters[e];
            if (!(em.intensity > 0.0) || !(em.range > 0.0))
            {
                continue;
            }
            const double nx = std::clamp(em.position.x, secBounds.x1, secBounds.x2);
            const double ny = std::clamp(em.position.y, secBounds.y1, secBounds.y2);
            const double nz = std::clamp(em.position.z, secBounds.z1, secBounds.z2);
            const double d2 = (em.position.x - nx) * (em.position.x - nx)
                + (em.position.y - ny) * (em.position.y - ny)
                + (em.position.z - nz) * (em.position.z - nz);
            if (d2 < em.range * em.range)
            {
                activeEmitters.push_back(e);
            }
        }
        if (activeEmitters.empty())
        {
            continue;
        }

        const auto secIdx = static_cast<std::int32_t>(s);
        for (std::size_t f = 0; f < sec.surfaces.size(); ++f)
        {
            Surface& surf = sec.surfaces[f];
            if (!isEligibleGouraudSurface(sec, surf, true))
            {
                continue;
            }
            std::vector<TVector> verts3d;
            TVector recvNormal{};
            if (!extractSurfacePolygon(sec, surf, verts3d, recvNormal))
            {
                continue;
            }

            TVector polyCenter{};
            for (const TVector& p : verts3d)
            {
                polyCenter = polyCenter.Add(p);
            }
            polyCenter = polyCenter.Scaled(1.0 / static_cast<double>(verts3d.size()));

            for (std::size_t ci = 0; ci < verts3d.size(); ++ci)
            {
                // Offset evaluation point slightly inward toward the receiver face centroid so
                // 90-degree wall-floor crease corners receive realistic hemisphere form-factor
                // irradiance and avoid multi-wall corner grazing during portal raycasts.
                const TVector toCenter = polyCenter.Sub(verts3d[ci]);
                const double toCenterLen = toCenter.Length();
                const double inwardPull = std::min(0.04, 0.12 * toCenterLen);
                const TVector vPos = (toCenterLen > 1e-8)
                    ? verts3d[ci].Add(toCenter.Scaled(inwardPull / toCenterLen))
                    : verts3d[ci];

                Rgb3 delta{};
                for (const std::size_t eIdx : activeEmitters)
                {
                    const VirtualAreaLightSample& em = emitters[eIdx];
                    if (em.sourceSurface.sector == secIdx
                        && em.sourceSurface.surface == static_cast<std::int32_t>(f))
                    {
                        continue;
                    }
                    const TVector emitterToRecv = vPos.Sub(em.position);
                    const double distSq = emitterToRecv.LengthSqr();
                    if (distSq <= 1e-12 || distSq >= em.range * em.range)
                    {
                        continue;
                    }
                    const double dist = std::sqrt(distSq);
                    // Gate strictly against the emitter's front plane, then apply finite-patch
                    // disk regularization (patchRadius = sqrt(area / pi)) so near-field crease
                    // corners right against a FULLYLIT panel receive continuous hemisphere bounce.
                    const TVector planeOrigin = em.position.Sub(em.normal.Scaled(1e-3));
                    const double frontHeight = vPos.Sub(planeOrigin).Dot(em.normal);
                    if (frontHeight < -1e-4)
                    {
                        continue;
                    }
                    const double patchRadius = std::sqrt(std::max(0.0, em.area) * 0.3183098861837907);
                    const double effCosEmit =
                        ( std::max(0.0, frontHeight) + 0.35 * patchRadius ) / ( dist + 0.35 * patchRadius );
                    const double cosRecv = (-emitterToRecv.x * recvNormal.x
                        - emitterToRecv.y * recvNormal.y
                        - emitterToRecv.z * recvNormal.z) / dist;
                    if (effCosEmit <= 1e-6 || cosRecv <= 1e-6)
                    {
                        continue;
                    }
                    if (raycastOcclusion && !evaluator.hasUnoccludedPath(
                            em.position, emitterSectors[eIdx], vPos, recvNormal, secIdx))
                    {
                        continue;
                    }

                    const double falloff = (em.range - dist) / em.range;
                    const double irrad = em.intensity * falloff * falloff * effCosEmit * cosRecv;
                    delta.r += irrad * static_cast<double>(em.color.r);
                    delta.g += irrad * static_cast<double>(em.color.g);
                    delta.b += irrad * static_cast<double>(em.color.b);
                }

                if (delta.r > 1e-7 || delta.g > 1e-7 || delta.b > 1e-7)
                {
                    const Rgb3 existing = readStoredCornerLight(level, surf.texVertices[ci].color);
                    const Rgb3 combined{
                        existing.r + delta.r,
                        existing.g + delta.g,
                        existing.b + delta.b
                    };
                    surf.texVertices[ci].color =
                        packStoredCornerLight(level, combined, surf.texVertices[ci].color.a);
                    ++modifiedCorners;
                }
            }
        }
    }
    return modifiedCorners;
}

std::size_t applyFullyLitSurfaceBounce(
    Level& level,
    const MaterialColorCallback& resolveMaterialColor,
    const FullyLitEmitterOptions& options)
{
    const auto emitters = collectFullyLitSurfaceEmitters(level, resolveMaterialColor, options);
    return applyFullyLitSurfaceBounce(level, emitters, options.raycastOcclusion, options.maxPortalDepth);
}

} // namespace sed::level
