#include "sed/level/sky_panorama_tools.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <numbers>
#include <stdexcept>
#include <unordered_set>
#include <utility>

#include "sed/assets/mat.hpp"
#include "sed/text.hpp"

namespace sed::level
{
namespace
{

[[nodiscard]] bool isFiniteVec3(const TVector& v) noexcept
{
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

[[nodiscard]] double wrapPositiveMod(const double value, const double period) noexcept
{
    if (!std::isfinite(value) || !std::isfinite(period) || period <= 0.0)
    {
        return 0.0;
    }
    double r = value - std::floor(value / period) * period;
    if (r < 0.0 || r >= period)
    {
        r = 0.0;
    }
    return r;
}

[[nodiscard]] bool isPowerOfTwoInRange(const std::int32_t v, const std::int32_t lo, const std::int32_t hi) noexcept
{
    return v >= lo && v <= hi && (v & (v - 1)) == 0;
}

[[nodiscard]] double clampUnit(const double x) noexcept
{
    return std::clamp(x, 0.0, 1.0);
}

struct ViewVert
{
    double x{};
    double y{};
    double z{};
    double u{};
    double v{};
    double lr{ 1.0 };
    double lg{ 1.0 };
    double lb{ 1.0 };
};

struct ScreenVert
{
    double sx{};
    double sy{};
    double z{};
    double invZ{};
    double uOverZ{};
    double vOverZ{};
    double lrOverZ{};
    double lgOverZ{};
    double lbOverZ{};
};

[[nodiscard]] bool hasStrongVerticalHorizonGradient(const Rgba8Image& img) noexcept
{
    if (img.width < 8 || img.height < 8
        || img.rgba.size() != static_cast<std::size_t>(img.width) * static_cast<std::size_t>(img.height) * 4u)
    {
        return false;
    }
    std::vector<double> rowMeans(static_cast<std::size_t>(img.height), 0.0);
    double horizVarAccum = 0.0;
    double globalMean = 0.0;

    for (std::int32_t y = 0; y < img.height; ++y)
    {
        double sum = 0.0;
        for (std::int32_t x = 0; x < img.width; ++x)
        {
            const std::size_t idx =
                (static_cast<std::size_t>(y) * static_cast<std::size_t>(img.width) + static_cast<std::size_t>(x)) * 4u;
            const double lum = 0.299 * static_cast<double>(img.rgba[idx])
                + 0.587 * static_cast<double>(img.rgba[idx + 1])
                + 0.114 * static_cast<double>(img.rgba[idx + 2]);
            sum += lum;
        }
        const double mean = sum / static_cast<double>(img.width);
        rowMeans[static_cast<std::size_t>(y)] = mean;
        globalMean += mean;

        double rowVar = 0.0;
        for (std::int32_t x = 0; x < img.width; ++x)
        {
            const std::size_t idx =
                (static_cast<std::size_t>(y) * static_cast<std::size_t>(img.width) + static_cast<std::size_t>(x)) * 4u;
            const double lum = 0.299 * static_cast<double>(img.rgba[idx])
                + 0.587 * static_cast<double>(img.rgba[idx + 1])
                + 0.114 * static_cast<double>(img.rgba[idx + 2]);
            const double diff = lum - mean;
            rowVar += diff * diff;
        }
        horizVarAccum += rowVar / static_cast<double>(img.width);
    }
    globalMean /= static_cast<double>(img.height);
    horizVarAccum /= static_cast<double>(img.height);

    double vertVar = 0.0;
    for (const double m : rowMeans)
    {
        const double d = m - globalMean;
        vertVar += d * d;
    }
    vertVar /= static_cast<double>(img.height);

    return vertVar > 144.0 && vertVar > 8.0 * std::max(1.0, horizVarAccum);
}

} // namespace

std::optional<TVector2> evaluateSkySurfaceRay(
    const LevelHeader& header,
    const std::uint32_t surfaceFlags,
    const TVector cameraPos,
    const TVector worldRayDir,
    const double texWidth,
    const double texHeight) noexcept
{
    const bool isHorizon = (surfaceFlags & static_cast<std::uint32_t>(SF_SkyHorizon)) != 0u;
    const bool isCeiling = (surfaceFlags & static_cast<std::uint32_t>(SF_SkyCeiling)) != 0u;
    if (isHorizon == isCeiling)
    {
        return std::nullopt;
    }
    if (!isFiniteVec3(cameraPos) || !isFiniteVec3(worldRayDir)
        || !std::isfinite(texWidth) || !std::isfinite(texHeight)
        || texWidth <= 0.0 || texHeight <= 0.0)
    {
        return std::nullopt;
    }
    const double dirLen = worldRayDir.Length();
    if (dirLen <= 1e-12)
    {
        return std::nullopt;
    }
    const TVector d = worldRayDir * (1.0 / dirLen);

    if (isHorizon)
    {
        const double ppr = header.horizonSky.pixelsPerRev;
        const double dist = header.horizonSky.distance;
        if (!std::isfinite(ppr) || !std::isfinite(dist) || ppr <= 0.0 || dist <= 0.0
            || !std::isfinite(header.horizonSky.offset.x) || !std::isfinite(header.horizonSky.offset.y))
        {
            return std::nullopt;
        }
        const double horizLen = std::max(std::sqrt(d.x * d.x + d.y * d.y), 1e-6);
        const double uRaw =
            (std::atan2(d.x, d.y) / (2.0 * std::numbers::pi)) * ppr + header.horizonSky.offset.x;
        const double vRaw = -dist * (d.z / horizLen) + header.horizonSky.offset.y;
        return TVector2{
            wrapPositiveMod(uRaw, texWidth),
            wrapPositiveMod(vRaw, texHeight),
        };
    }

    // SF_SkyCeiling (0x400): planar intersection at z = header.ceilingSky.height.
    if (!std::isfinite(header.ceilingSky.height)
        || !std::isfinite(header.ceilingSky.offset.x)
        || !std::isfinite(header.ceilingSky.offset.y))
    {
        return std::nullopt;
    }
    const double dzClamped = std::max(d.z, 1e-4);
    const double t = std::max(0.0, (header.ceilingSky.height - cameraPos.z) / dzClamped);
    const double hitX = cameraPos.x + t * d.x + header.ceilingSky.offset.x;
    const double hitY = cameraPos.y + t * d.y + header.ceilingSky.offset.y;
    return TVector2{
        wrapPositiveMod(hitX, texWidth),
        wrapPositiveMod(hitY, texHeight),
    };
}

SkyPreviewRenderResult renderSkyPreviewImage(
    const Level& level,
    const render::SnapshotMaterialResolver& materials,
    const render::SoftwareSnapshotOptions& options)
{
    if (options.width < 1 || options.height < 1)
    {
        throw std::invalid_argument("renderSkyPreviewImage: dimensions must be positive");
    }
    const render::SnapshotCamera& cam = options.camera;
    const TVector forwardRaw = cam.target.Sub(cam.position);
    if (forwardRaw.Length() < 1e-12)
    {
        throw std::invalid_argument("renderSkyPreviewImage: camera position and target must differ");
    }
    const TVector forward = forwardRaw.Normalized();
    const TVector upHint = (std::abs(forward.Dot(TVector::up)) > 0.999)
        ? TVector{ 0.0, 1.0, 0.0 }
        : TVector::up;
    const TVector right = forward.Cross(upHint).Normalized();
    const TVector up = right.Cross(forward);

    if (!cam.orthographic && (cam.fieldOfViewDegrees <= 0.0 || cam.fieldOfViewDegrees >= 180.0))
    {
        throw std::invalid_argument("renderSkyPreviewImage: fieldOfViewDegrees must be within (0, 180)");
    }
    if (cam.orthographic && cam.orthographicHeight <= 0.0)
    {
        throw std::invalid_argument("renderSkyPreviewImage: orthographicHeight must be positive");
    }

    const double aspect = static_cast<double>(options.width) / static_cast<double>(options.height);
    const double tanV = cam.orthographic
        ? 0.0
        : std::tan(cam.fieldOfViewDegrees * std::numbers::pi / 360.0);
    const double tanH = tanV * aspect;
    const double halfH = cam.orthographicHeight * 0.5;
    const double halfW = halfH * aspect;
    const double nearPlane = std::max(1e-6, cam.nearPlane);

    SkyPreviewRenderResult result{};
    result.image.width = options.width;
    result.image.height = options.height;
    result.image.rgba.assign(
        static_cast<std::size_t>(options.width) * static_cast<std::size_t>(options.height) * 4u, 0u);
    for (std::size_t i = 3; i < result.image.rgba.size(); i += 4)
    {
        result.image.rgba[i] = 255u;
    }

    std::vector<double> zbuffer(
        static_cast<std::size_t>(options.width) * static_cast<std::size_t>(options.height),
        std::numeric_limits<double>::infinity());

    const bool monoCornerLight =
        (level.kind == ProjectType::JKDF2 || level.kind == ProjectType::DroidWorks);
    const bool baked = !options.fullbright && options.lighting == render::SnapshotLighting::baked;
    const assets::MatUnitRule matUnitRule = matUnitRuleFor(level.kind, options.matUnitRule, options.droidWorksEnhanced);

    for (const Sector& sector : level.sectors)
    {
        ColorF tint{ 1.0f, 1.0f, 1.0f };
        if (baked && sector.colormapIndex > 0
            && static_cast<std::size_t>(sector.colormapIndex) < options.colormapTints.size())
        {
            tint = options.colormapTints[static_cast<std::size_t>(sector.colormapIndex)];
        }

        for (const Surface& surface : sector.surfaces)
        {
            if (surface.vertices.size() < 3)
            {
                continue;
            }
            if (surface.geo == 0 || (surface.adjoin && surface.material.empty()))
            {
                continue;
            }

            auto vertexAt = [&](const std::size_t idx) -> TVector {
                const std::int32_t vIdx = surface.vertices[idx];
                if (vIdx < 0 || static_cast<std::size_t>(vIdx) >= sector.vertices.size())
                {
                    throw std::runtime_error("renderSkyPreviewImage: surface vertex index out of range");
                }
                const Vertex& v = sector.vertices[static_cast<std::size_t>(vIdx)];
                return TVector{ v.x, v.y, v.z };
            };

            TVector normal = surface.normal;
            if (normal.Length() < 1e-12)
            {
                normal = vertexAt(1).Sub(vertexAt(0)).Cross(vertexAt(2).Sub(vertexAt(0)));
            }
            if (options.cullBackFaces && normal.Length() > 1e-12
                && normal.Dot(cam.position.Sub(vertexAt(0))) < 0.0)
            {
                continue;
            }

            const auto sFlags = static_cast<std::uint32_t>(surface.surfaceFlags);
            const bool isSky =
                (sFlags & static_cast<std::uint32_t>(SF_SkyHorizon | SF_SkyCeiling)) != 0u;
            const render::SnapshotMaterial* mat =
                (materials && !surface.material.empty()) ? materials(surface.material) : nullptr;

            std::vector<ViewVert> poly;
            poly.reserve(surface.vertices.size());
            for (std::size_t i = 0; i < surface.vertices.size(); ++i)
            {
                const TVector p = vertexAt(i);
                const TVector rel = p.Sub(cam.position);
                ViewVert vv{};
                vv.x = rel.Dot(right);
                vv.y = rel.Dot(up);
                vv.z = rel.Dot(forward);
                if (i < surface.texVertices.size())
                {
                    vv.u = surface.texVertices[i].u;
                    vv.v = surface.texVertices[i].v;
                }
                if (isSky || options.fullbright)
                {
                    vv.lr = 1.0;
                    vv.lg = 1.0;
                    vv.lb = 1.0;
                }
                else if (baked)
                {
                    double r = 1.0;
                    double g = 1.0;
                    double b = 1.0;
                    if (surface.light != 0)
                    {
                        const ColorF c = i < surface.texVertices.size() ? surface.texVertices[i].color : ColorF{};
                        const double cr = monoCornerLight ? c.a : c.r;
                        const double cg = monoCornerLight ? c.a : c.g;
                        const double cb = monoCornerLight ? c.a : c.b;
                        r = std::max(clampUnit(sector.extraLight.r), clampUnit(cr + surface.extraLight.r));
                        g = std::max(clampUnit(sector.extraLight.g), clampUnit(cg + surface.extraLight.g));
                        b = std::max(clampUnit(sector.extraLight.b), clampUnit(cb + surface.extraLight.b));
                    }
                    vv.lr = r * tint.r;
                    vv.lg = g * tint.g;
                    vv.lb = b * tint.b;
                }
                else
                {
                    vv.lr = clampUnit(sector.ambient.r);
                    vv.lg = clampUnit(sector.ambient.g);
                    vv.lb = clampUnit(sector.ambient.b);
                }
                poly.push_back(vv);
            }

            // Clip polygon against z >= nearPlane.
            std::vector<ViewVert> clipped;
            for (std::size_t i = 0; i < poly.size(); ++i)
            {
                const ViewVert& cur = poly[i];
                const ViewVert& prv = poly[(i + poly.size() - 1) % poly.size()];
                const bool curIn = cur.z >= nearPlane;
                const bool prvIn = prv.z >= nearPlane;
                auto intersect = [&]() {
                    const double t = (nearPlane - prv.z) / (cur.z - prv.z);
                    ViewVert out{};
                    out.x = prv.x + (cur.x - prv.x) * t;
                    out.y = prv.y + (cur.y - prv.y) * t;
                    out.z = nearPlane;
                    out.u = prv.u + (cur.u - prv.u) * t;
                    out.v = prv.v + (cur.v - prv.v) * t;
                    out.lr = prv.lr + (cur.lr - prv.lr) * t;
                    out.lg = prv.lg + (cur.lg - prv.lg) * t;
                    out.lb = prv.lb + (cur.lb - prv.lb) * t;
                    return out;
                };
                if (curIn && !prvIn)
                {
                    clipped.push_back(intersect());
                }
                if (curIn)
                {
                    clipped.push_back(cur);
                }
                if (!curIn && prvIn)
                {
                    clipped.push_back(intersect());
                }
            }
            if (clipped.size() < 3)
            {
                continue;
            }

            auto project = [&](const ViewVert& v) {
                ScreenVert sv{};
                sv.z = v.z;
                if (cam.orthographic)
                {
                    sv.invZ = 1.0;
                    sv.sx = (v.x / halfW + 1.0) * 0.5 * static_cast<double>(options.width);
                    sv.sy = (1.0 - v.y / halfH) * 0.5 * static_cast<double>(options.height);
                }
                else
                {
                    sv.invZ = 1.0 / v.z;
                    const double ndcX = (v.x * sv.invZ) / tanH;
                    const double ndcY = (v.y * sv.invZ) / tanV;
                    sv.sx = (ndcX + 1.0) * 0.5 * static_cast<double>(options.width);
                    sv.sy = (1.0 - ndcY) * 0.5 * static_cast<double>(options.height);
                }
                sv.uOverZ = v.u * sv.invZ;
                sv.vOverZ = v.v * sv.invZ;
                sv.lrOverZ = v.lr * sv.invZ;
                sv.lgOverZ = v.lg * sv.invZ;
                sv.lbOverZ = v.lb * sv.invZ;
                return sv;
            };

            std::vector<ScreenVert> screen(clipped.size());
            for (std::size_t i = 0; i < clipped.size(); ++i)
            {
                screen[i] = project(clipped[i]);
            }

            ++result.surfacesDrawn;
            if (isSky)
            {
                ++result.skySurfacesProjected;
            }

            const bool pictured = mat && !mat->image.empty();
            // Units that one copy covers, and the pixels behind each unit.
            const double texW = pictured ? assets::matUnits(mat->image.width, matUnitRule) : 256.0;
            const double texH = pictured ? assets::matUnits(mat->image.height, matUnitRule) : 256.0;
            const double pixelsPerUnitU = pictured ? assets::matPixelsPerUnit(mat->image.width, matUnitRule) : 1.0;
            const double pixelsPerUnitV = pictured ? assets::matPixelsPerUnit(mat->image.height, matUnitRule) : 1.0;

            for (std::size_t tIdx = 1; tIdx + 1 < screen.size(); ++tIdx)
            {
                const ScreenVert& a = screen[0];
                const ScreenVert& b = screen[tIdx];
                const ScreenVert& c = screen[tIdx + 1];

                const double area = (b.sx - a.sx) * (c.sy - a.sy) - (b.sy - a.sy) * (c.sx - a.sx);
                if (std::abs(area) < 1e-12)
                {
                    continue;
                }
                const double invArea = 1.0 / area;

                const double minX = std::max(0.0, std::floor(std::min({ a.sx, b.sx, c.sx })));
                const double maxX = std::min(static_cast<double>(options.width - 1), std::ceil(std::max({ a.sx, b.sx, c.sx })));
                const double minY = std::max(0.0, std::floor(std::min({ a.sy, b.sy, c.sy })));
                const double maxY = std::min(static_cast<double>(options.height - 1), std::ceil(std::max({ a.sy, b.sy, c.sy })));
                if (minX > maxX || minY > maxY)
                {
                    continue;
                }

                for (int py = static_cast<int>(minY); py <= static_cast<int>(maxY); ++py)
                {
                    for (int px = static_cast<int>(minX); px <= static_cast<int>(maxX); ++px)
                    {
                        const double sampleX = static_cast<double>(px) + 0.5;
                        const double sampleY = static_cast<double>(py) + 0.5;

                        const double w0 =
                            ((b.sx - sampleX) * (c.sy - sampleY) - (b.sy - sampleY) * (c.sx - sampleX)) * invArea;
                        const double w1 =
                            ((c.sx - sampleX) * (a.sy - sampleY) - (c.sy - sampleY) * (a.sx - sampleX)) * invArea;
                        const double w2 = 1.0 - w0 - w1;
                        if (w0 < -1e-7 || w1 < -1e-7 || w2 < -1e-7)
                        {
                            continue;
                        }

                        const double depth = cam.orthographic
                            ? (w0 * a.z + w1 * b.z + w2 * c.z)
                            : 1.0 / std::max(1e-12, w0 * a.invZ + w1 * b.invZ + w2 * c.invZ);
                        const std::size_t pixIndex =
                            static_cast<std::size_t>(py) * static_cast<std::size_t>(options.width)
                            + static_cast<std::size_t>(px);
                        if (depth >= zbuffer[pixIndex])
                        {
                            continue;
                        }
                        zbuffer[pixIndex] = depth;

                        std::uint8_t texR = 160u;
                        std::uint8_t texG = 180u;
                        std::uint8_t texB = 220u;
                        double lr = 1.0;
                        double lg = 1.0;
                        double lb = 1.0;

                        if (isSky)
                        {
                            ++result.skyPixelsShaded;
                            const double ndcX = (sampleX / static_cast<double>(options.width)) * 2.0 - 1.0;
                            const double ndcY = 1.0 - (sampleY / static_cast<double>(options.height)) * 2.0;
                            const TVector rayOrigin = cam.orthographic
                                ? (cam.position + right * (ndcX * halfW) + up * (ndcY * halfH))
                                : cam.position;
                            const TVector rayDir = cam.orthographic
                                ? forward
                                : (forward + right * (ndcX * tanH) + up * (ndcY * tanV)).Normalized();

                            const auto skyUv = evaluateSkySurfaceRay(
                                level.header, sFlags, rayOrigin, rayDir, texW, texH);
                            if (skyUv.has_value() && mat && !mat->image.empty())
                            {
                                const int tx = std::clamp(
                                    static_cast<int>(std::floor(skyUv->x * pixelsPerUnitU)), 0, mat->image.width - 1);
                                const int ty = std::clamp(
                                    static_cast<int>(std::floor(skyUv->y * pixelsPerUnitV)), 0, mat->image.height - 1);
                                const std::size_t tOff =
                                    (static_cast<std::size_t>(ty) * static_cast<std::size_t>(mat->image.width)
                                     + static_cast<std::size_t>(tx))
                                    * 4u;
                                texR = mat->image.rgba[tOff];
                                texG = mat->image.rgba[tOff + 1];
                                texB = mat->image.rgba[tOff + 2];
                            }
                        }
                        else
                        {
                            const double invZ = cam.orthographic
                                ? 1.0
                                : std::max(1e-12, w0 * a.invZ + w1 * b.invZ + w2 * c.invZ);
                            const double u = (w0 * a.uOverZ + w1 * b.uOverZ + w2 * c.uOverZ) / invZ;
                            const double v = (w0 * a.vOverZ + w1 * b.vOverZ + w2 * c.vOverZ) / invZ;
                            lr = (w0 * a.lrOverZ + w1 * b.lrOverZ + w2 * c.lrOverZ) / invZ;
                            lg = (w0 * a.lgOverZ + w1 * b.lgOverZ + w2 * c.lgOverZ) / invZ;
                            lb = (w0 * a.lbOverZ + w1 * b.lbOverZ + w2 * c.lbOverZ) / invZ;

                            if (mat && !mat->image.empty())
                            {
                                const double uPix = (level.uvCoordinateSpace == UvCoordinateSpace::Normalized)
                                    ? (u * mat->image.width)
                                    : u;
                                const double vPix = (level.uvCoordinateSpace == UvCoordinateSpace::Normalized)
                                    ? (v * mat->image.height)
                                    : v;
                                const int tx = std::clamp(
                                    static_cast<int>(std::floor(wrapPositiveMod(uPix, texW) * pixelsPerUnitU)),
                                    0,
                                    mat->image.width - 1);
                                const int ty = std::clamp(
                                    static_cast<int>(std::floor(wrapPositiveMod(vPix, texH) * pixelsPerUnitV)),
                                    0,
                                    mat->image.height - 1);
                                const std::size_t tOff =
                                    (static_cast<std::size_t>(ty) * static_cast<std::size_t>(mat->image.width)
                                     + static_cast<std::size_t>(tx))
                                    * 4u;
                                texR = mat->image.rgba[tOff];
                                texG = mat->image.rgba[tOff + 1];
                                texB = mat->image.rgba[tOff + 2];
                            }
                        }

                        const std::size_t outOff = pixIndex * 4u;
                        result.image.rgba[outOff] =
                            static_cast<std::uint8_t>(std::clamp(std::lround(texR * lr), 0L, 255L));
                        result.image.rgba[outOff + 1] =
                            static_cast<std::uint8_t>(std::clamp(std::lround(texG * lg), 0L, 255L));
                        result.image.rgba[outOff + 2] =
                            static_cast<std::uint8_t>(std::clamp(std::lround(texB * lb), 0L, 255L));
                        result.image.rgba[outOff + 3] = 255u;
                    }
                }
            }
        }
    }

    result.png = render::encodePngRgba8(options.width, options.height, result.image.rgba);
    return result;
}

std::vector<SkyValidationIssue> levelValidateSkyConfiguration(
    const Level& level,
    const assets::ResourceLocator* resources,
    const std::optional<EngineProfileId> engineProfile)
{
    const EngineProfileSpec& profile = engineProfileSpec(
        engineProfile.value_or(defaultRetailProfileForLevel(level)));
    std::vector<SkyValidationIssue> issues;
    bool reportedInvalidHorizonHeader = false;
    std::unordered_set<std::string> checkedStretchMats;
    std::unordered_set<std::string> checkedGradientMats;

    for (std::size_t secIdx = 0; secIdx < level.sectors.size(); ++secIdx)
    {
        const Sector& sector = level.sectors[secIdx];
        double sectorMaxZ = -std::numeric_limits<double>::infinity();
        for (const Vertex& v : sector.vertices)
        {
            if (std::isfinite(v.z))
            {
                sectorMaxZ = std::max(sectorMaxZ, v.z);
            }
        }
        bool reportedSectorCeilingBelow = false;

        for (std::size_t surfIdx = 0; surfIdx < sector.surfaces.size(); ++surfIdx)
        {
            const Surface& surf = sector.surfaces[surfIdx];
            const SurfaceRef ref{ static_cast<std::int32_t>(secIdx), static_cast<std::int32_t>(surfIdx) };
            const bool hasHorizon = (surf.surfaceFlags & SF_SkyHorizon) != 0;
            const bool hasCeiling = (surf.surfaceFlags & SF_SkyCeiling) != 0;
            if (!hasHorizon && !hasCeiling)
            {
                continue;
            }

            if (hasHorizon && hasCeiling)
            {
                issues.push_back(SkyValidationIssue{
                    .severity = SkyIssueSeverity::Error,
                    .code = "conflicting_sky_surface_flags",
                    .message = "Surface sets both SF_SkyHorizon (0x200) and SF_SkyCeiling (0x400).",
                    .surface = ref,
                    .material = surf.material,
                });
                continue;
            }

            if (hasHorizon && !reportedInvalidHorizonHeader)
            {
                if (!std::isfinite(level.header.horizonSky.distance)
                    || level.header.horizonSky.distance <= 0.0
                    || !std::isfinite(level.header.horizonSky.pixelsPerRev)
                    || level.header.horizonSky.pixelsPerRev <= 0.0)
                {
                    reportedInvalidHorizonHeader = true;
                    issues.push_back(SkyValidationIssue{
                        .severity = SkyIssueSeverity::Error,
                        .code = "invalid_horizon_sky_parameters",
                        .message = "Level uses SF_SkyHorizon (0x200) while horizonDistance or horizonPixelsPerRev <= 0.",
                        .surface = ref,
                        .material = surf.material,
                    });
                }
            }

            if (hasCeiling && !reportedSectorCeilingBelow && std::isfinite(sectorMaxZ)
                && (!std::isfinite(level.header.ceilingSky.height)
                    || level.header.ceilingSky.height < sectorMaxZ - 1e-4))
            {
                reportedSectorCeilingBelow = true;
                issues.push_back(SkyValidationIssue{
                    .severity = SkyIssueSeverity::Warning,
                    .code = "ceiling_sky_below_sector_ceiling",
                    .message = "Header ceilingSkyZ (" + std::to_string(level.header.ceilingSky.height)
                        + ") lies below sky sector " + std::to_string(secIdx) + " ceiling Z ("
                        + std::to_string(sectorMaxZ) + ").",
                    .surface = ref,
                    .material = surf.material,
                });
            }

            if (resources != nullptr && !surf.material.empty())
            {
                std::string lowerMat = surf.material;
                std::transform(lowerMat.begin(), lowerMat.end(), lowerMat.begin(), [](const unsigned char ch) {
                    return static_cast<char>(std::tolower(ch));
                });

                auto bytes = resources->tryReadBinary(surf.material, 16u * 1024u * 1024u);
                if (!bytes.has_value())
                {
                    bytes = resources->tryReadBinary("mat/" + surf.material, 16u * 1024u * 1024u);
                }
                if (bytes.has_value())
                {
                    try
                    {
                        const assets::MatPreviewCel cel = assets::MatFile::inspectPreviewCel(*bytes);
                        if (hasHorizon && cel.width > 0 && checkedStretchMats.insert(lowerMat).second)
                        {
                            if (cel.width > profile.maxRecommendedSkyMatWidth)
                            {
                                issues.push_back(SkyValidationIssue{
                                    .severity = SkyIssueSeverity::Warning,
                                    .code = "horizon_sky_width_stretch_hazard",
                                    .message = "Horizon sky MAT '" + surf.material + "' is "
                                        + std::to_string(cel.width) + "px wide (> "
                                        + std::to_string(profile.maxRecommendedSkyMatWidth) + "px for "
                                        + std::string(profile.name) + ").",
                                    .surface = ref,
                                    .material = surf.material,
                                });
                            }
                            else if (profile.isModern && std::max(cel.width, cel.height) > 256 && cel.storedMipLevels > 1)
                            {
                                issues.push_back(SkyValidationIssue{
                                    .severity = SkyIssueSeverity::Warning,
                                    .code = "horizon_sky_oversized_extra_mips",
                                    .message = "Oversized (>256px) horizon sky MAT '" + surf.material + "' has "
                                        + std::to_string(cel.storedMipLevels)
                                        + " mips; store 1 mip to avoid std3D_GetValidDimension UV shifts.",
                                    .surface = ref,
                                    .material = surf.material,
                                });
                            }
                            else if ( const std::int32_t turn =
                                    assets::matUnits(cel.width, matUnitRuleFor(level.kind, profile.matUnitRule));
                                level.header.horizonSky.pixelsPerRev > 0.0
                                && std::abs(static_cast<double>(turn) - level.header.horizonSky.pixelsPerRev) > 1e-3 )
                            {
                                issues.push_back(SkyValidationIssue{
                                    .severity = SkyIssueSeverity::Warning,
                                    .code = "horizon_sky_pixels_per_rev_mismatch",
                                    .message = "Horizon sky MAT '" + surf.material + "' width ("
                                        + std::to_string(cel.width)
                                        + (turn == cel.width ? std::string()
                                            : " pixels, " + std::to_string(turn) + " units in " + std::string(profile.name))
                                        + ") differs from horizonPixelsPerRev ("
                                        + std::to_string(level.header.horizonSky.pixelsPerRev) + ").",
                                    .surface = ref,
                                    .material = surf.material,
                                });
                            }
                        }

                        if (hasCeiling && !cel.rgba.empty() && checkedGradientMats.insert(lowerMat).second
                            && hasStrongVerticalHorizonGradient(cel.rgba))
                        {
                            issues.push_back(SkyValidationIssue{
                                .severity = SkyIssueSeverity::Warning,
                                .code = "horizon_gradient_on_ceiling_sky",
                                .message = "Vertical-gradient horizon MAT '" + surf.material
                                    + "' is applied to planar SF_SkyCeiling (0x400).",
                                .surface = ref,
                                .material = surf.material,
                            });
                        }
                    }
                    catch (const std::exception&)
                    {
                        // Ignore unreadable MAT payloads in sky configuration validator.
                    }
                }
            }
        }
    }

    return issues;
}

Result<SkyPanoramaPair> resampleHorizonSkyPanorama(
    const Rgba8Image& src,
    const std::int32_t targetSize,
    const assets::CmpFile* optional8BitCmp)
{
    if (src.empty()
        || src.rgba.size() != static_cast<std::size_t>(src.width) * static_cast<std::size_t>(src.height) * 4u)
    {
        return Result<SkyPanoramaPair>::failure(
            "resampleHorizonSkyPanorama requires a non-empty RGBA8 source image.");
    }
    if (!isPowerOfTwoInRange(targetSize, 8, 1024))
    {
        return Result<SkyPanoramaPair>::failure(
            "targetSize must be a power of two between 8 and 1024 (e.g. 256).");
    }

    try
    {
        const assets::RgbaImage srcImg{ src.width, src.height, src.rgba };
        const assets::RgbaImage filtered = assets::resizeRgbaArea(srcImg, targetSize, targetSize);

        SkyPanoramaPair out{};
        out.resizedImage = Rgba8Image{ filtered.width, filtered.height, filtered.rgba };

        assets::Rgb565MatOptions rgbOpts{};
        rgbOpts.mipmaps = assets::kRetailMatMipLevels;
        rgbOpts.neutralGreys = true;
        const assets::Rgb565MatResult rgbRes = assets::buildRgb565Mat({ filtered }, rgbOpts);
        out.rgb565MatBytes.resize(rgbRes.bytes.size());
        for (std::size_t i = 0; i < rgbRes.bytes.size(); ++i)
        {
            out.rgb565MatBytes[i] = static_cast<std::byte>(static_cast<unsigned char>(rgbRes.bytes[i]));
        }
        out.rgb565Report = rgbRes.report;

        if (optional8BitCmp != nullptr)
        {
            assets::IndexedMatOptions idxOpts{};
            idxOpts.mipmaps = assets::kRetailMatMipLevels;
            idxOpts.dither = true;
            const assets::IndexedMatResult idxRes =
                assets::buildIndexedMat({ filtered }, optional8BitCmp->palette, idxOpts);
            std::vector<std::byte> idxBytes(idxRes.bytes.size());
            for (std::size_t i = 0; i < idxRes.bytes.size(); ++i)
            {
                idxBytes[i] = static_cast<std::byte>(static_cast<unsigned char>(idxRes.bytes[i]));
            }
            out.indexed8BitMatBytes = std::move(idxBytes);
            out.indexed8BitReport = idxRes.report;
        }

        return Result<SkyPanoramaPair>::success(std::move(out));
    }
    catch (const std::exception& ex)
    {
        return Result<SkyPanoramaPair>::failure(ex.what());
    }
}

} // namespace sed::level
