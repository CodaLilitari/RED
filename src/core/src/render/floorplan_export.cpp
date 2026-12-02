#include "sed/render/floorplan_export.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "sed/level/geometry.hpp"
#include "sed/render/software_snapshot.hpp"

namespace sed::render
{

namespace
{

constexpr int kMaxExportDimension = 8192;

// 4x4 Bayer ordered dithering matrix normalized to [0, 15].
constexpr std::array<std::array<int, 4>, 4> kBayer4x4{ {
    { 0, 8, 2, 10 },
    { 12, 4, 14, 6 },
    { 3, 11, 1, 9 },
    { 15, 7, 13, 5 }
} };

std::uint32_t pngCrc32(const std::uint8_t* data, const std::size_t size) noexcept
{
    std::uint32_t crc = 0xFFFFFFFFu;
    for (std::size_t i = 0; i < size; ++i)
    {
        crc ^= data[i];
        for (int bit = 0; bit < 8; ++bit)
        {
            crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
        }
    }
    return crc ^ 0xFFFFFFFFu;
}

std::uint32_t pngAdler32(const std::uint8_t* data, const std::size_t size) noexcept
{
    std::uint32_t a = 1u;
    std::uint32_t b = 0u;
    for (std::size_t i = 0; i < size; ++i)
    {
        a = (a + data[i]) % 65521u;
        b = (b + a) % 65521u;
    }
    return (b << 16) | a;
}

void pushU32BE(std::vector<std::uint8_t>& out, const std::uint32_t v)
{
    out.push_back(static_cast<std::uint8_t>((v >> 24) & 0xFFu));
    out.push_back(static_cast<std::uint8_t>((v >> 16) & 0xFFu));
    out.push_back(static_cast<std::uint8_t>((v >> 8) & 0xFFu));
    out.push_back(static_cast<std::uint8_t>(v & 0xFFu));
}

void pushPngChunk(std::vector<std::uint8_t>& out, const char type[4], const std::vector<std::uint8_t>& payload)
{
    pushU32BE(out, static_cast<std::uint32_t>(payload.size()));
    const std::size_t start = out.size();
    out.insert(out.end(), type, type + 4);
    out.insert(out.end(), payload.begin(), payload.end());
    pushU32BE(out, pngCrc32(out.data() + start, 4u + payload.size()));
}

std::vector<std::uint8_t> encodePngGray16BE(
    const int width,
    const int height,
    const std::vector<std::uint16_t>& samples)
{
    if (width < 1 || height < 1
        || samples.size() != static_cast<std::size_t>(width) * static_cast<std::size_t>(height))
    {
        throw std::invalid_argument("encodePngGray16BE: invalid dimensions or sample count");
    }

    const std::size_t w = static_cast<std::size_t>(width);
    const std::size_t h = static_cast<std::size_t>(height);
    std::vector<std::uint8_t> raw;
    raw.reserve(h * (1u + w * 2u));
    for (std::size_t y = 0; y < h; ++y)
    {
        raw.push_back(0u); // Filter type 0 (None)
        const std::uint16_t* row = samples.data() + y * w;
        for (std::size_t x = 0; x < w; ++x)
        {
            const std::uint16_t v = row[x];
            raw.push_back(static_cast<std::uint8_t>((v >> 8) & 0xFFu));
            raw.push_back(static_cast<std::uint8_t>(v & 0xFFu));
        }
    }

    std::vector<std::uint8_t> zlib{ 0x78u, 0x01u };
    std::size_t offset = 0;
    while (offset < raw.size())
    {
        const std::size_t chunk = std::min<std::size_t>(65535u, raw.size() - offset);
        const bool isLast = (offset + chunk == raw.size());
        zlib.push_back(isLast ? 0x01u : 0x00u);
        zlib.push_back(static_cast<std::uint8_t>(chunk & 0xFFu));
        zlib.push_back(static_cast<std::uint8_t>((chunk >> 8) & 0xFFu));
        const auto nlen = static_cast<std::uint16_t>(~static_cast<std::uint16_t>(chunk));
        zlib.push_back(static_cast<std::uint8_t>(nlen & 0xFFu));
        zlib.push_back(static_cast<std::uint8_t>((nlen >> 8) & 0xFFu));
        zlib.insert(
            zlib.end(),
            raw.begin() + static_cast<std::ptrdiff_t>(offset),
            raw.begin() + static_cast<std::ptrdiff_t>(offset + chunk));
        offset += chunk;
    }
    pushU32BE(zlib, pngAdler32(raw.data(), raw.size()));

    std::vector<std::uint8_t> png{ 0x89u, 'P', 'N', 'G', 0x0Du, 0x0Au, 0x1Au, 0x0Au };
    std::vector<std::uint8_t> ihdr;
    pushU32BE(ihdr, static_cast<std::uint32_t>(width));
    pushU32BE(ihdr, static_cast<std::uint32_t>(height));
    ihdr.push_back(16u); // bit_depth = 16
    ihdr.push_back(0u);  // color_type = 0 (Grayscale)
    ihdr.push_back(0u);  // compression = 0
    ihdr.push_back(0u);  // filter = 0
    ihdr.push_back(0u);  // interlace = 0
    pushPngChunk(png, "IHDR", ihdr);
    pushPngChunk(png, "IDAT", zlib);
    pushPngChunk(png, "IEND", {});
    return png;
}

struct FloorPolygon
{
    std::int32_t sectorIndex{ -1 };
    std::int32_t surfaceIndex{ -1 };
    bool underwater{ false };
    TVector unitNormal{ 0.0, 0.0, 1.0 };
    double planeD{};
    double meanZ{};
    TBox2 bounds2d{};
    std::vector<TVector> verts{};

    [[nodiscard]] double zAt(const double x, const double y) const noexcept
    {
        if (std::abs(unitNormal.z) <= 1e-6)
        {
            return meanZ;
        }
        return (planeD - unitNormal.x * x - unitNormal.y * y) / unitNormal.z;
    }
};

struct PortalSpan2D
{
    std::int32_t ownerSector{ -1 };
    std::int32_t targetSector{ -1 };
    double ax{};
    double ay{};
    double bx{};
    double by{};
    bool visibleOnMap{ true };
};

struct PreparedFloorplanScene
{
    std::vector<bool> sectorIncluded{};
    std::vector<double> sectorRepFloorZ{};
    std::vector<FloorPolygon> floors{};
    std::vector<PortalSpan2D> portals{};
    TBox2 worldBounds{};
    double minFloorZ{};
    double maxFloorZ{};
    std::size_t renderedSectorCount{};
    std::vector<FloorplanSkippedSector> skippedSectors{};
    std::vector<std::string> diagnosticLog{};
};

void validateOptions(const FloorplanExportOptions& options)
{
    if (options.width < 1 || options.width > kMaxExportDimension
        || options.height < 1 || options.height > kMaxExportDimension)
    {
        throw std::invalid_argument("FloorplanExportOptions: width and height must be in 1..8192");
    }
    if (!std::isfinite(options.marginPx) || options.marginPx < 0.0
        || options.marginPx * 2.0 >= static_cast<double>(std::min(options.width, options.height)))
    {
        throw std::invalid_argument("FloorplanExportOptions: marginPx is out of range for image dimensions");
    }
    if (options.minZ > options.maxZ)
    {
        throw std::invalid_argument("FloorplanExportOptions: minZ must not exceed maxZ");
    }
}

bool extractSurfaceVertsAndNormal(
    const Sector& sec,
    const Surface& surf,
    std::vector<TVector>& outVerts,
    TVector& outUnitNormal) noexcept
{
    outVerts.clear();
    if (surf.vertices.size() < 3)
    {
        return false;
    }
    outVerts.reserve(surf.vertices.size());
    for (const std::int32_t vi : surf.vertices)
    {
        if (vi < 0 || static_cast<std::size_t>(vi) >= sec.vertices.size())
        {
            return false;
        }
        const Vertex& v = sec.vertices[static_cast<std::size_t>(vi)];
        if (!std::isfinite(v.x) || !std::isfinite(v.y) || !std::isfinite(v.z))
        {
            return false;
        }
        outVerts.push_back({ v.x, v.y, v.z });
    }
    TVector n = surf.normal;
    double nLen = n.Length();
    if (!std::isfinite(nLen) || nLen < 1e-6)
    {
        n = level::surfaceCalcNormalNewell(sec, surf);
        nLen = n.Length();
        if (!std::isfinite(nLen) || nLen < 1e-6)
        {
            return false;
        }
    }
    outUnitNormal = n.Scaled(1.0 / nLen);
    return true;
}

PreparedFloorplanScene prepareScene(const Level& level, const FloorplanExportOptions& options)
{
    PreparedFloorplanScene scene{};
    const std::size_t numSectors = level.sectors.size();
    scene.sectorIncluded.assign(numSectors, false);
    scene.sectorRepFloorZ.assign(numSectors, std::numeric_limits<double>::quiet_NaN());

    bool anyFloorBounds = false;
    double globalMinX = 0.0, globalMaxX = 0.0, globalMinY = 0.0, globalMaxY = 0.0;
    double globalMinZ = std::numeric_limits<double>::infinity();
    double globalMaxZ = -std::numeric_limits<double>::infinity();

    for (std::size_t s = 0; s < numSectors; ++s)
    {
        const auto secIdx = static_cast<std::int32_t>(s);
        const Sector& sec = level.sectors[s];

        auto recordSkip = [&](std::string reason)
        {
            scene.diagnosticLog.push_back("Sector " + std::to_string(secIdx) + " skipped: " + reason);
            scene.skippedSectors.push_back({ secIdx, std::move(reason) });
        };

        if (options.respectAutomapFlags)
        {
            if ((sec.flags & kSectorHideOnAutomap) != 0)
            {
                recordSkip("automap-hidden sector flag (0x10)");
                continue;
            }
            if ((sec.flags & SECF_3DO) != 0)
            {
                recordSkip("3DO preview sector flag");
                continue;
            }
            if ((sec.editorFlags & (EF_Ghost | EF_DoNotExport)) != 0u)
            {
                recordSkip("editor-hidden or non-exported sector");
                continue;
            }
        }

        if (sec.vertices.size() < 3 || sec.surfaces.empty())
        {
            recordSkip("degenerate or empty sector geometry");
            continue;
        }

        std::vector<FloorPolygon> secFloors;
        bool hadAnyUpwardSolid = false;
        bool filteredByZ = false;
        const bool secUnderwater = (sec.flags & SECF_Underwater) != 0;

        for (std::size_t f = 0; f < sec.surfaces.size(); ++f)
        {
            const Surface& surf = sec.surfaces[f];
            if (surf.adjoin.has_value())
            {
                continue;
            }
            if (options.respectAutomapFlags && surf.geo == 0)
            {
                continue;
            }
            if ((surf.surfaceFlags & (SF_SkyCeiling | SF_SkyHorizon)) != 0)
            {
                continue;
            }

            std::vector<TVector> verts;
            TVector unitNormal{};
            if (!extractSurfaceVertsAndNormal(sec, surf, verts, unitNormal))
            {
                continue;
            }
            if (unitNormal.z <= 0.35)
            {
                continue;
            }
            hadAnyUpwardSolid = true;

            double zMin = verts[0].z;
            double zMax = verts[0].z;
            double zSum = 0.0;
            double xMin = verts[0].x, xMax = verts[0].x;
            double yMin = verts[0].y, yMax = verts[0].y;
            for (const TVector& p : verts)
            {
                zMin = std::min(zMin, p.z);
                zMax = std::max(zMax, p.z);
                zSum += p.z;
                xMin = std::min(xMin, p.x);
                xMax = std::max(xMax, p.x);
                yMin = std::min(yMin, p.y);
                yMax = std::max(yMax, p.y);
            }
            const double zMean = zSum / static_cast<double>(verts.size());
            if (zMax < options.minZ - 1e-6 || zMin > options.maxZ + 1e-6)
            {
                filteredByZ = true;
                continue;
            }

            FloorPolygon poly{};
            poly.sectorIndex = secIdx;
            poly.surfaceIndex = static_cast<std::int32_t>(f);
            poly.underwater = secUnderwater || ((surf.surfaceFlags & SF_Water) != 0);
            poly.unitNormal = unitNormal;
            poly.planeD = unitNormal.Dot(verts[0]);
            poly.meanZ = std::clamp(zMean, options.minZ, options.maxZ);
            poly.bounds2d.Set(xMin, yMin, xMax, yMax);
            poly.verts = std::move(verts);
            secFloors.push_back(std::move(poly));
        }

        if (secFloors.empty())
        {
            if (filteredByZ && hadAnyUpwardSolid)
            {
                recordSkip("outside Z-slice bounds");
            }
            else
            {
                recordSkip("no drawable floor surface");
            }
            continue;
        }

        scene.sectorIncluded[s] = true;
        ++scene.renderedSectorCount;

        double zWeighted = 0.0;
        for (const FloorPolygon& fp : secFloors)
        {
            zWeighted += fp.meanZ;
            globalMinZ = std::min(globalMinZ, fp.meanZ);
            globalMaxZ = std::max(globalMaxZ, fp.meanZ);
            if (!anyFloorBounds)
            {
                globalMinX = fp.bounds2d.x1;
                globalMaxX = fp.bounds2d.x2;
                globalMinY = fp.bounds2d.y1;
                globalMaxY = fp.bounds2d.y2;
                anyFloorBounds = true;
            }
            else
            {
                globalMinX = std::min(globalMinX, fp.bounds2d.x1);
                globalMaxX = std::max(globalMaxX, fp.bounds2d.x2);
                globalMinY = std::min(globalMinY, fp.bounds2d.y1);
                globalMaxY = std::max(globalMaxY, fp.bounds2d.y2);
            }
            scene.floors.push_back(fp);
        }
        scene.sectorRepFloorZ[s] = zWeighted / static_cast<double>(secFloors.size());
    }

    if (options.worldBounds.has_value())
    {
        scene.worldBounds = *options.worldBounds;
    }
    else if (anyFloorBounds)
    {
        scene.worldBounds.Set(globalMinX, globalMinY, globalMaxX, globalMaxY);
    }

    if (scene.renderedSectorCount > 0 && std::isfinite(globalMinZ) && std::isfinite(globalMaxZ))
    {
        scene.minFloorZ = globalMinZ;
        scene.maxFloorZ = globalMaxZ;
    }

    // Collect 2D XY projections of vertical/sloped adjoin portals on included sectors.
    for (std::size_t s = 0; s < numSectors; ++s)
    {
        if (!scene.sectorIncluded[s])
        {
            continue;
        }
        const Sector& sec = level.sectors[s];
        for (const Surface& surf : sec.surfaces)
        {
            if (!surf.adjoin.has_value())
            {
                continue;
            }
            const std::int32_t targetSec = surf.adjoin->sector;
            if (targetSec < 0 || static_cast<std::size_t>(targetSec) >= numSectors)
            {
                continue;
            }
            std::vector<TVector> verts;
            TVector unitN{};
            if (!extractSurfaceVertsAndNormal(sec, surf, verts, unitN))
            {
                continue;
            }
            // Project vertical/sloped portal onto its horizontal XY chord.
            if (std::abs(unitN.z) > 0.95)
            {
                continue;
            }
            const TVector horizDir{ -unitN.y, unitN.x, 0.0 };
            const double hLen = std::hypot(horizDir.x, horizDir.y);
            if (hLen <= 1e-8)
            {
                continue;
            }
            const double ux = horizDir.x / hLen;
            const double uy = horizDir.y / hLen;
            double loProj = verts[0].x * ux + verts[0].y * uy;
            double hiProj = loProj;
            TVector loPt = verts[0];
            TVector hiPt = verts[0];
            for (std::size_t i = 1; i < verts.size(); ++i)
            {
                const double p = verts[i].x * ux + verts[i].y * uy;
                if (p < loProj)
                {
                    loProj = p;
                    loPt = verts[i];
                }
                if (p > hiProj)
                {
                    hiProj = p;
                    hiPt = verts[i];
                }
            }
            if (hiProj - loProj <= 1e-5)
            {
                continue;
            }
            PortalSpan2D span{};
            span.ownerSector = static_cast<std::int32_t>(s);
            span.targetSector = targetSec;
            span.ax = loPt.x;
            span.ay = loPt.y;
            span.bx = hiPt.x;
            span.by = hiPt.y;
            span.visibleOnMap = !options.respectAutomapFlags || ((surf.adjoinFlags & SAF_Visible) != 0);
            scene.portals.push_back(span);
        }
    }

    return scene;
}

struct ViewportMapping
{
    int width{};
    int height{};
    double scale{ 1.0 };
    double worldCenterX{};
    double worldCenterY{};
    double screenCenterX{};
    double screenCenterY{};

    [[nodiscard]] std::pair<double, double> toPixel(const double wx, const double wy) const noexcept
    {
        return {
            screenCenterX + (wx - worldCenterX) * scale,
            screenCenterY - (wy - worldCenterY) * scale
        };
    }

    [[nodiscard]] std::pair<double, double> toWorld(const double px, const double py) const noexcept
    {
        return {
            worldCenterX + (px - screenCenterX) / scale,
            worldCenterY - (py - screenCenterY) / scale
        };
    }
};

ViewportMapping makeViewportMapping(const TBox2& bounds, const FloorplanExportOptions& options) noexcept
{
    ViewportMapping vm{};
    vm.width = options.width;
    vm.height = options.height;
    vm.screenCenterX = 0.5 * static_cast<double>(options.width);
    vm.screenCenterY = 0.5 * static_cast<double>(options.height);
    vm.worldCenterX = 0.5 * (bounds.x1 + bounds.x2);
    vm.worldCenterY = 0.5 * (bounds.y1 + bounds.y2);

    const double availW = std::max(1.0, static_cast<double>(options.width) - 2.0 * options.marginPx);
    const double availH = std::max(1.0, static_cast<double>(options.height) - 2.0 * options.marginPx);
    const double spanX = std::max(1e-4, bounds.x2 - bounds.x1);
    const double spanY = std::max(1e-4, bounds.y2 - bounds.y1);
    vm.scale = std::min(availW / spanX, availH / spanY);
    return vm;
}

bool pointInFloorPolygon2D(const FloorPolygon& poly, const double wx, const double wy) noexcept
{
    if (wx < poly.bounds2d.x1 - 1e-6 || wx > poly.bounds2d.x2 + 1e-6
        || wy < poly.bounds2d.y1 - 1e-6 || wy > poly.bounds2d.y2 + 1e-6)
    {
        return false;
    }
    // Fan triangulation in 2D XY (valid for all convex floor polygons and star-shaped planar faces).
    const std::size_t n = poly.verts.size();
    for (std::size_t k = 1; k + 1 < n; ++k)
    {
        const double x0 = poly.verts[0].x, y0 = poly.verts[0].y;
        const double x1 = poly.verts[k].x, y1 = poly.verts[k].y;
        const double x2 = poly.verts[k + 1].x, y2 = poly.verts[k + 1].y;
        const double denom = (y1 - y2) * (x0 - x2) + (x2 - x1) * (y0 - y2);
        if (std::abs(denom) <= 1e-12)
        {
            continue;
        }
        const double w0 = ((y1 - y2) * (wx - x2) + (x2 - x1) * (wy - y2)) / denom;
        const double w1 = ((y2 - y0) * (wx - x2) + (x0 - x2) * (wy - y2)) / denom;
        const double w2 = 1.0 - w0 - w1;
        if (w0 >= -1e-6 && w1 >= -1e-6 && w2 >= -1e-6)
        {
            return true;
        }
    }
    return false;
}

struct RasterizedElevationGrid
{
    std::vector<double> topZ{};
    std::vector<std::int32_t> topSector{};
    std::vector<std::uint8_t> topUnderwater{};
};

RasterizedElevationGrid rasterizeFloorElevations(
    const PreparedFloorplanScene& scene,
    const ViewportMapping& vm,
    const FloorplanExportOptions& options)
{
    const std::size_t pixelCount =
        static_cast<std::size_t>(vm.width) * static_cast<std::size_t>(vm.height);
    RasterizedElevationGrid grid{};
    grid.topZ.assign(pixelCount, -std::numeric_limits<double>::infinity());
    grid.topSector.assign(pixelCount, -1);
    grid.topUnderwater.assign(pixelCount, 0u);

    for (const FloorPolygon& poly : scene.floors)
    {
        const auto [pxA, pyA] = vm.toPixel(poly.bounds2d.x1, poly.bounds2d.y2);
        const auto [pxB, pyB] = vm.toPixel(poly.bounds2d.x2, poly.bounds2d.y1);
        const int x0 = std::clamp(static_cast<int>(std::floor(std::min(pxA, pxB))) - 1, 0, vm.width - 1);
        const int x1 = std::clamp(static_cast<int>(std::ceil(std::max(pxA, pxB))) + 1, 0, vm.width - 1);
        const int y0 = std::clamp(static_cast<int>(std::floor(std::min(pyA, pyB))) - 1, 0, vm.height - 1);
        const int y1 = std::clamp(static_cast<int>(std::ceil(std::max(pyA, pyB))) + 1, 0, vm.height - 1);

        for (int py = y0; py <= y1; ++py)
        {
            for (int px = x0; px <= x1; ++px)
            {
                const auto [wx, wy] = vm.toWorld(static_cast<double>(px) + 0.5, static_cast<double>(py) + 0.5);
                if (!pointInFloorPolygon2D(poly, wx, wy))
                {
                    continue;
                }
                const double z = poly.zAt(wx, wy);
                if (z < options.minZ - 1e-5 || z > options.maxZ + 1e-5)
                {
                    continue;
                }
                const std::size_t idx =
                    static_cast<std::size_t>(py) * static_cast<std::size_t>(vm.width) + static_cast<std::size_t>(px);
                // Higher-Z floor sectors cleanly occlude lower overlapping sectors!
                if (z > grid.topZ[idx] + 1e-6
                    || (std::abs(z - grid.topZ[idx]) <= 1e-6 && poly.underwater && !grid.topUnderwater[idx]))
                {
                    grid.topZ[idx] = z;
                    grid.topSector[idx] = poly.sectorIndex;
                    grid.topUnderwater[idx] = poly.underwater ? 1u : 0u;
                }
            }
        }
    }
    return grid;
}

double sampleSectorFloorZNear(
    const PreparedFloorplanScene& scene,
    const std::int32_t sectorIdx,
    const double wx,
    const double wy) noexcept
{
    double bestDist2 = std::numeric_limits<double>::infinity();
    double bestZ = scene.sectorRepFloorZ[static_cast<std::size_t>(sectorIdx)];
    for (const FloorPolygon& poly : scene.floors)
    {
        if (poly.sectorIndex != sectorIdx)
        {
            continue;
        }
        if (pointInFloorPolygon2D(poly, wx, wy))
        {
            return poly.zAt(wx, wy);
        }
        const double cx = std::clamp(wx, poly.bounds2d.x1, poly.bounds2d.x2);
        const double cy = std::clamp(wy, poly.bounds2d.y1, poly.bounds2d.y2);
        const double d2 = (wx - cx) * (wx - cx) + (wy - cy) * (wy - cy);
        if (d2 < bestDist2)
        {
            bestDist2 = d2;
            bestZ = poly.zAt(cx, cy);
        }
    }
    return bestZ;
}

struct LineSegment2D
{
    double ax{};
    double ay{};
    double bx{};
    double by{};
    double elevationZ{};
    bool exterior{ true };
};

// Subtracts 1D sub-intervals [cutLo, cutHi] from [0, 1].
std::vector<std::pair<double, double>> subtractIntervals(
    std::vector<std::pair<double, double>> base,
    const double cutLo,
    const double cutHi)
{
    std::vector<std::pair<double, double>> next;
    for (const auto& [lo, hi] : base)
    {
        if (cutHi <= lo + 1e-5 || cutLo >= hi - 1e-5)
        {
            next.push_back({ lo, hi });
            continue;
        }
        if (cutLo > lo + 1e-5)
        {
            next.push_back({ lo, cutLo });
        }
        if (cutHi < hi - 1e-5)
        {
            next.push_back({ cutHi, hi });
        }
    }
    return next;
}

bool projectCollinearOverlap(
    const double ax,
    const double ay,
    const double bx,
    const double by,
    const double cx,
    const double cy,
    const double dx,
    const double dy,
    double& outT0,
    double& outT1) noexcept
{
    const double ex = bx - ax;
    const double ey = by - ay;
    const double len2 = ex * ex + ey * ey;
    if (len2 <= 1e-10)
    {
        return false;
    }
    const double len = std::sqrt(len2);
    // Perpendicular distance from C and D to line AB
    const double distC = std::abs(ex * (cy - ay) - ey * (cx - ax)) / len;
    const double distD = std::abs(ex * (dy - ay) - ey * (dx - ax)) / len;
    if (distC > 1e-3 || distD > 1e-3)
    {
        return false;
    }
    double tC = ((cx - ax) * ex + (cy - ay) * ey) / len2;
    double tD = ((dx - ax) * ex + (dy - ay) * ey) / len2;
    if (tC > tD)
    {
        std::swap(tC, tD);
    }
    outT0 = std::max(0.0, tC);
    outT1 = std::min(1.0, tD);
    return (outT1 - outT0) > 1e-4;
}

void classifyFloorplanEdges(
    const PreparedFloorplanScene& scene,
    const FloorplanExportOptions& options,
    std::vector<LineSegment2D>& outExterior,
    std::vector<LineSegment2D>& outInterior,
    std::size_t& outSuppressedCount)
{
    outExterior.clear();
    outInterior.clear();
    outSuppressedCount = 0;

    // 1. Collect raw directed floor edges per sector, suppressing intra-sector floor splits first.
    struct RawEdge
    {
        std::int32_t sectorIndex{};
        std::int32_t polyIndex{};
        double ax{}, ay{}, bx{}, by{};
    };
    std::vector<RawEdge> rawEdges;
    for (std::size_t p = 0; p < scene.floors.size(); ++p)
    {
        const FloorPolygon& poly = scene.floors[p];
        const std::size_t n = poly.verts.size();
        for (std::size_t i = 0; i < n; ++i)
        {
            const TVector& a = poly.verts[i];
            const TVector& b = poly.verts[(i + 1) % n];
            if (std::hypot(b.x - a.x, b.y - a.y) <= 1e-5)
            {
                continue;
            }
            rawEdges.push_back({
                poly.sectorIndex,
                static_cast<std::int32_t>(p),
                a.x, a.y, b.x, b.y
            });
        }
    }

    for (std::size_t i = 0; i < rawEdges.size(); ++i)
    {
        const RawEdge& e = rawEdges[i];
        std::vector<std::pair<double, double>> uncovered{ { 0.0, 1.0 } };

        // Remove portions shared with another floor piece of the SAME sector at the same altitude (shadow/light cuts).
        for (std::size_t j = 0; j < rawEdges.size() && !uncovered.empty(); ++j)
        {
            if (i == j || rawEdges[j].sectorIndex != e.sectorIndex || rawEdges[j].polyIndex == e.polyIndex)
            {
                continue;
            }
            double t0 = 0.0, t1 = 0.0;
            if (!projectCollinearOverlap(e.ax, e.ay, e.bx, e.by,
                    rawEdges[j].ax, rawEdges[j].ay, rawEdges[j].bx, rawEdges[j].by, t0, t1))
            {
                continue;
            }
            const double tm = 0.5 * (t0 + t1);
            const double mx = e.ax + (e.bx - e.ax) * tm;
            const double my = e.ay + (e.by - e.ay) * tm;
            const double zA = scene.floors[static_cast<std::size_t>(e.polyIndex)].zAt(mx, my);
            const double zB = scene.floors[static_cast<std::size_t>(rawEdges[j].polyIndex)].zAt(mx, my);
            if (std::abs(zA - zB) <= options.coplanarFloorTolerance)
            {
                uncovered = subtractIntervals(std::move(uncovered), t0, t1);
            }
            else if (e.polyIndex < rawEdges[j].polyIndex)
            {
                outInterior.push_back({
                    e.ax + (e.bx - e.ax) * t0,
                    e.ay + (e.by - e.ay) * t0,
                    e.ax + (e.bx - e.ax) * t1,
                    e.ay + (e.by - e.ay) * t1,
                    std::max(zA, zB),
                    false
                });
                uncovered = subtractIntervals(std::move(uncovered), t0, t1);
            }
            else
            {
                uncovered = subtractIntervals(std::move(uncovered), t0, t1);
            }
        }

        // Now classify remaining edge spans against adjoin portals of `e.sectorIndex`.
        for (const PortalSpan2D& portal : scene.portals)
        {
            if (uncovered.empty())
            {
                break;
            }
            if (portal.ownerSector != e.sectorIndex)
            {
                continue;
            }
            if (!portal.visibleOnMap
                || portal.targetSector < 0
                || static_cast<std::size_t>(portal.targetSector) >= scene.sectorIncluded.size()
                || !scene.sectorIncluded[static_cast<std::size_t>(portal.targetSector)])
            {
                continue; // Non-visible or culled target sector remains an exterior silhouette wall!
            }

            double t0 = 0.0, t1 = 0.0;
            if (!projectCollinearOverlap(e.ax, e.ay, e.bx, e.by,
                    portal.ax, portal.ay, portal.bx, portal.by, t0, t1))
            {
                continue;
            }

            // Check if any part of `uncovered` overlaps [t0, t1] before emitting/counting.
            const std::size_t beforeSize = uncovered.size();
            double beforeLen = 0.0;
            for (const auto& [lo, hi] : uncovered)
            {
                beforeLen += (hi - lo);
            }
            uncovered = subtractIntervals(std::move(uncovered), t0, t1);
            double afterLen = 0.0;
            for (const auto& [lo, hi] : uncovered)
            {
                afterLen += (hi - lo);
            }
            if (beforeLen - afterLen <= 1e-5 && uncovered.size() == beforeSize)
            {
                continue;
            }

            const double tm = 0.5 * (t0 + t1);
            const double mx = e.ax + (e.bx - e.ax) * tm;
            const double my = e.ay + (e.by - e.ay) * tm;
            const double zHere = scene.floors[static_cast<std::size_t>(e.polyIndex)].zAt(mx, my);
            const double zThere = sampleSectorFloorZNear(scene, portal.targetSector, mx, my);

            // Deduplicate bidirectional portals by emitting once on ownerSector < targetSector.
            if (portal.ownerSector < portal.targetSector)
            {
                if (options.suppressCoplanarAdjoins
                    && std::abs(zHere - zThere) <= options.coplanarFloorTolerance)
                {
                    ++outSuppressedCount;
                }
                else
                {
                    outInterior.push_back({
                        e.ax + (e.bx - e.ax) * t0,
                        e.ay + (e.by - e.ay) * t0,
                        e.ax + (e.bx - e.ax) * t1,
                        e.ay + (e.by - e.ay) * t1,
                        std::max(zHere, zThere),
                        false
                    });
                }
            }
        }

        // Any span not covered by a rendered visible portal is a true exterior silhouette wall!
        for (const auto& [lo, hi] : uncovered)
        {
            if (hi - lo <= 1e-4)
            {
                continue;
            }
            const double tm = 0.5 * (lo + hi);
            const double mx = e.ax + (e.bx - e.ax) * tm;
            const double my = e.ay + (e.by - e.ay) * tm;
            const double zHere = scene.floors[static_cast<std::size_t>(e.polyIndex)].zAt(mx, my);
            outExterior.push_back({
                e.ax + (e.bx - e.ax) * lo,
                e.ay + (e.by - e.ay) * lo,
                e.ax + (e.bx - e.ax) * hi,
                e.ay + (e.by - e.ay) * hi,
                zHere,
                true
            });
        }
    }
}

struct Rgba8Pixel
{
    std::uint8_t r{};
    std::uint8_t g{};
    std::uint8_t b{};
    std::uint8_t a{};
};

void blendOverStraightAlpha(Rgba8Pixel& dst, const Rgba8Pixel src, const double coverage) noexcept
{
    const double srcA = (static_cast<double>(src.a) / 255.0) * std::clamp(coverage, 0.0, 1.0);
    if (srcA <= 1e-6)
    {
        return;
    }
    const double dstA = static_cast<double>(dst.a) / 255.0;
    const double outA = srcA + dstA * (1.0 - srcA);
    if (outA <= 1e-6)
    {
        dst = { 0, 0, 0, 0 };
        return;
    }
    const auto mix = [&](const std::uint8_t sc, const std::uint8_t dc) noexcept -> std::uint8_t
    {
        const double v = (static_cast<double>(sc) * srcA + static_cast<double>(dc) * dstA * (1.0 - srcA)) / outA;
        return static_cast<std::uint8_t>(std::clamp(std::lround(v), 0L, 255L));
    };
    dst.r = mix(src.r, dst.r);
    dst.g = mix(src.g, dst.g);
    dst.b = mix(src.b, dst.b);
    dst.a = static_cast<std::uint8_t>(std::clamp(std::lround(outA * 255.0), 0L, 255L));
}

void drawAntiAliasedSegment(
    std::vector<std::uint8_t>& rgba,
    const ViewportMapping& vm,
    const RasterizedElevationGrid& elevGrid,
    const LineSegment2D& seg,
    const double widthPx,
    const Rgba8Pixel inkColor) noexcept
{
    if (widthPx <= 1e-3)
    {
        return;
    }
    const auto [x0, y0] = vm.toPixel(seg.ax, seg.ay);
    const auto [x1, y1] = vm.toPixel(seg.bx, seg.by);
    const double halfW = 0.5 * widthPx;
    const double pad = halfW + 1.25;

    const int minX = std::clamp(static_cast<int>(std::floor(std::min(x0, x1) - pad)), 0, vm.width - 1);
    const int maxX = std::clamp(static_cast<int>(std::ceil(std::max(x0, x1) + pad)), 0, vm.width - 1);
    const int minY = std::clamp(static_cast<int>(std::floor(std::min(y0, y1) - pad)), 0, vm.height - 1);
    const int maxY = std::clamp(static_cast<int>(std::ceil(std::max(y0, y1) + pad)), 0, vm.height - 1);

    const double dx = x1 - x0;
    const double dy = y1 - y0;
    const double segLen2 = dx * dx + dy * dy;

    for (int py = minY; py <= maxY; ++py)
    {
        for (int px = minX; px <= maxX; ++px)
        {
            const std::size_t idx =
                static_cast<std::size_t>(py) * static_cast<std::size_t>(vm.width) + static_cast<std::size_t>(px);

            // Occlude lower-level walls/steps when covered by a higher overlapping floor!
            if (elevGrid.topSector[idx] >= 0 && seg.elevationZ < elevGrid.topZ[idx] - 1e-2)
            {
                continue;
            }

            const double cx = static_cast<double>(px) + 0.5;
            const double cy = static_cast<double>(py) + 0.5;
            double t = 0.0;
            if (segLen2 > 1e-9)
            {
                t = std::clamp(((cx - x0) * dx + (cy - y0) * dy) / segLen2, 0.0, 1.0);
            }
            const double nearX = x0 + dx * t;
            const double nearY = y0 + dy * t;
            const double dist = std::hypot(cx - nearX, cy - nearY);
            const double coverage = std::clamp((halfW + 0.5) - dist, 0.0, 1.0);
            if (coverage <= 0.0)
            {
                continue;
            }

            Rgba8Pixel cur{
                rgba[idx * 4u + 0],
                rgba[idx * 4u + 1],
                rgba[idx * 4u + 2],
                rgba[idx * 4u + 3]
            };
            blendOverStraightAlpha(cur, inkColor, coverage);
            rgba[idx * 4u + 0] = cur.r;
            rgba[idx * 4u + 1] = cur.g;
            rgba[idx * 4u + 2] = cur.b;
            rgba[idx * 4u + 3] = cur.a;
        }
    }
}

} // namespace

FloorplanExportResult renderCleanFloorplanPng(
    const Level& level,
    const FloorplanExportOptions& options)
{
    validateOptions(options);

    PreparedFloorplanScene scene = prepareScene(level, options);
    FloorplanExportResult result{};
    result.width = options.width;
    result.height = options.height;
    result.renderedSectorCount = scene.renderedSectorCount;
    result.skippedSectorCount = scene.skippedSectors.size();
    result.minElevation = scene.minFloorZ;
    result.maxElevation = scene.maxFloorZ;
    result.worldBounds = scene.worldBounds;
    result.skippedSectors = std::move(scene.skippedSectors);
    result.diagnosticLog = std::move(scene.diagnosticLog);

    Rgba8Pixel bgPixel{ 252, 251, 248, 255 };
    Rgba8Pixel extInk{ 16, 18, 22, 255 };
    Rgba8Pixel intInk{ 82, 86, 94, 255 };
    if (options.theme == FloorplanTheme::WhiteOnBlack)
    {
        bgPixel = { 12, 14, 18, 255 };
        extInk = { 246, 247, 250, 255 };
        intInk = { 148, 154, 166, 255 };
    }
    else if (options.theme == FloorplanTheme::TransparentInk)
    {
        bgPixel = { 0, 0, 0, 0 };
        extInk = { 18, 20, 24, 255 };
        intInk = { 76, 80, 88, 230 };
    }

    const std::size_t pixelCount =
        static_cast<std::size_t>(options.width) * static_cast<std::size_t>(options.height);
    std::vector<std::uint8_t> rgba(pixelCount * 4u, 0u);
    for (std::size_t i = 0; i < pixelCount; ++i)
    {
        rgba[i * 4u + 0] = bgPixel.r;
        rgba[i * 4u + 1] = bgPixel.g;
        rgba[i * 4u + 2] = bgPixel.b;
        rgba[i * 4u + 3] = bgPixel.a;
    }

    if (scene.renderedSectorCount == 0)
    {
        result.png = encodePngRgba8(options.width, options.height, rgba);
        return result;
    }

    const ViewportMapping vm = makeViewportMapping(scene.worldBounds, options);
    const RasterizedElevationGrid elevGrid = rasterizeFloorElevations(scene, vm, options);

    const double normLoZ = std::isfinite(options.minZ) ? options.minZ : scene.minFloorZ;
    const double normHiZ = std::isfinite(options.maxZ) ? options.maxZ : scene.maxFloorZ;
    const double zSpan = normHiZ - normLoZ;

    // 1. Shade floor fills (Flat / Dithered / None) + optional water-sector tint.
    for (int py = 0; py < options.height; ++py)
    {
        for (int px = 0; px < options.width; ++px)
        {
            const std::size_t idx =
                static_cast<std::size_t>(py) * static_cast<std::size_t>(options.width) + static_cast<std::size_t>(px);
            if (elevGrid.topSector[idx] < 0)
            {
                continue;
            }
            const double tZ = (zSpan > 1e-6)
                ? std::clamp((elevGrid.topZ[idx] - normLoZ) / zSpan, 0.0, 1.0)
                : 0.5;
            const bool isWater = options.tintWaterSectors && (elevGrid.topUnderwater[idx] != 0u);

            Rgba8Pixel fill = bgPixel;
            if (options.fillStyle != FloorplanFillStyle::None)
            {
                double shadeT = tZ;
                if (options.fillStyle == FloorplanFillStyle::Dithered)
                {
                    const double bayer =
                        (static_cast<double>(kBayer4x4[static_cast<std::size_t>(py & 3)][static_cast<std::size_t>(px & 3)]) + 0.5) / 16.0;
                    shadeT = (0.25 + 0.55 * tZ > bayer) ? 1.0 : 0.0;
                }

                if (options.theme == FloorplanTheme::BlackOnWhite)
                {
                    const auto v = static_cast<std::uint8_t>(std::lround(214.0 + 26.0 * shadeT));
                    fill = { v, static_cast<std::uint8_t>(v - 1), static_cast<std::uint8_t>(v - 4), 255 };
                }
                else if (options.theme == FloorplanTheme::WhiteOnBlack)
                {
                    const auto v = static_cast<std::uint8_t>(std::lround(32.0 + 34.0 * shadeT));
                    fill = { v, static_cast<std::uint8_t>(v + 2), static_cast<std::uint8_t>(v + 6), 255 };
                }
                else // TransparentInk
                {
                    const auto v = static_cast<std::uint8_t>(std::lround(224.0 + 20.0 * shadeT));
                    fill = { v, v, v, 176 };
                }
            }

            if (isWater)
            {
                if (options.theme == FloorplanTheme::BlackOnWhite)
                {
                    blendOverStraightAlpha(fill, Rgba8Pixel{ 132, 196, 238, 255 }, 0.55);
                }
                else if (options.theme == FloorplanTheme::WhiteOnBlack)
                {
                    blendOverStraightAlpha(fill, Rgba8Pixel{ 28, 92, 148, 255 }, 0.60);
                }
                else
                {
                    fill = Rgba8Pixel{ 84, 168, 232, 196 };
                }
            }

            rgba[idx * 4u + 0] = fill.r;
            rgba[idx * 4u + 1] = fill.g;
            rgba[idx * 4u + 2] = fill.b;
            rgba[idx * 4u + 3] = fill.a;
        }
    }

    // 2. Classify and draw anti-aliased interior step lines first, then exterior silhouette walls on top!
    std::vector<LineSegment2D> exteriorEdges;
    std::vector<LineSegment2D> interiorEdges;
    classifyFloorplanEdges(
        scene,
        options,
        exteriorEdges,
        interiorEdges,
        result.suppressedCoplanarAdjoinCount);

    result.exteriorEdgeCount = exteriorEdges.size();
    result.interiorEdgeCount = interiorEdges.size();

    const double lineScale = (std::isfinite(options.lineScale) && options.lineScale > 0.0)
        ? options.lineScale
        : 1.0;
    const double intWidth = std::max(0.0, options.interiorStepWidthPx * lineScale);
    const double extWidth = std::max(0.0, options.exteriorWallWidthPx * lineScale);

    for (const LineSegment2D& seg : interiorEdges)
    {
        drawAntiAliasedSegment(rgba, vm, elevGrid, seg, intWidth, intInk);
    }
    for (const LineSegment2D& seg : exteriorEdges)
    {
        drawAntiAliasedSegment(rgba, vm, elevGrid, seg, extWidth, extInk);
    }

    result.png = encodePngRgba8(options.width, options.height, rgba);
    return result;
}

FloorplanExportResult renderFloorHeightmap16Png(
    const Level& level,
    const FloorplanExportOptions& options)
{
    validateOptions(options);

    PreparedFloorplanScene scene = prepareScene(level, options);
    FloorplanExportResult result{};
    result.width = options.width;
    result.height = options.height;
    result.renderedSectorCount = scene.renderedSectorCount;
    result.skippedSectorCount = scene.skippedSectors.size();
    result.minElevation = scene.minFloorZ;
    result.maxElevation = scene.maxFloorZ;
    result.worldBounds = scene.worldBounds;
    result.skippedSectors = std::move(scene.skippedSectors);
    result.diagnosticLog = std::move(scene.diagnosticLog);

    const std::size_t pixelCount =
        static_cast<std::size_t>(options.width) * static_cast<std::size_t>(options.height);
    std::vector<std::uint16_t> heightSamples(pixelCount, 0u);

    if (scene.renderedSectorCount == 0)
    {
        result.png = encodePngGray16BE(options.width, options.height, heightSamples);
        return result;
    }

    const ViewportMapping vm = makeViewportMapping(scene.worldBounds, options);
    const RasterizedElevationGrid elevGrid = rasterizeFloorElevations(scene, vm, options);

    const double normLoZ = std::isfinite(options.minZ) ? options.minZ : scene.minFloorZ;
    const double normHiZ = std::isfinite(options.maxZ) ? options.maxZ : scene.maxFloorZ;
    const double zSpan = normHiZ - normLoZ;

    for (std::size_t i = 0; i < pixelCount; ++i)
    {
        if (elevGrid.topSector[i] < 0)
        {
            heightSamples[i] = 0u; // 0 = void / outside sectors
            continue;
        }
        const double t = (zSpan > 1e-9)
            ? std::clamp((elevGrid.topZ[i] - normLoZ) / zSpan, 0.0, 1.0)
            : 0.5;
        const auto quantized =
            static_cast<std::uint16_t>(1u + static_cast<std::uint32_t>(std::lround(t * 65534.0)));
        heightSamples[i] = quantized;
    }

    result.png = encodePngGray16BE(options.width, options.height, heightSamples);
    return result;
}

} // namespace sed::render
