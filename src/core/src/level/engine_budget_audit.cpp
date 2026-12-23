#include "sed/level/engine_budget_audit.hpp"

#include "sed/assets/3do.hpp"
#include "sed/assets/mat.hpp"
#include "sed/assets/obj_import.hpp"
#include "sed/assets/spr.hpp"
#include "sed/level/thing.hpp"
#include "sed/render/software_snapshot.hpp"
#include "sed/text.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace sed::level
{
namespace
{

constexpr std::size_t kMaxBudgetAssetReadBytes = 32u * 1024u * 1024u;
constexpr std::uint64_t kMiB = 1024ull * 1024ull;

struct MatSlotMeta
{
    bool valid{ false };
    bool isColorMat{ false };
    std::int32_t maxWidth{};
    std::int32_t maxHeight{};
    std::uint32_t bitsPerPixel{};
    std::size_t celCount{};
    std::size_t storedMipCount{};
    std::size_t residentMipCount{};
    std::size_t gpuTextureSlots{};
    std::uint64_t vramBytes{};
};

bool readI32Le(std::span<const std::byte> data, std::size_t& off, std::int32_t& out) noexcept
{
    if ( off + 4u > data.size() )
    {
        return false;
    }
    std::uint32_t u = 0u;
    for ( std::size_t i = 0; i < 4u; ++i )
    {
        u |= static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(data[off + i])) << (i * 8u);
    }
    off += 4u;
    out = static_cast<std::int32_t>(u);
    return true;
}

bool readU32Le(std::span<const std::byte> data, std::size_t& off, std::uint32_t& out) noexcept
{
    std::int32_t tmp = 0;
    if ( !readI32Le(data, off, tmp) )
    {
        return false;
    }
    out = static_cast<std::uint32_t>(tmp);
    return true;
}

MatSlotMeta inspectMatSlotMetadata(
    const std::span<const std::byte> bytes,
    const EngineProfileSpec& spec) noexcept
{
    MatSlotMeta meta{};
    if ( bytes.size() < 76u )
    {
        return meta;
    }
    if ( std::to_integer<char>(bytes[0]) != 'M'
        || std::to_integer<char>(bytes[1]) != 'A'
        || std::to_integer<char>(bytes[2]) != 'T'
        || std::to_integer<char>(bytes[3]) != ' ' )
    {
        return meta;
    }
    std::size_t off = 4u;
    std::int32_t version = 0;
    std::int32_t matType = 0;
    std::int32_t celCount = 0;
    std::int32_t textureCount = 0;
    if ( !readI32Le(bytes, off, version)
        || !readI32Le(bytes, off, matType)
        || !readI32Le(bytes, off, celCount)
        || !readI32Le(bytes, off, textureCount) )
    {
        return meta;
    }
    if ( version != 0x32 || celCount < 0 || celCount > 1024 || textureCount < 0 || textureCount > 1024 )
    {
        return meta;
    }
    std::uint32_t colorMode = 0u;
    std::uint32_t bpp = 0u;
    if ( !readU32Le(bytes, off, colorMode) || !readU32Le(bytes, off, bpp) )
    {
        return meta;
    }
    (void)colorMode;
    off = 76u; // end of 76-byte MatHeaderRaw

    meta.celCount = static_cast<std::size_t>(celCount);
    meta.bitsPerPixel = bpp;

    if ( matType == 0 )
    {
        // Color MAT occupies zero GPU texture cache slots.
        meta.valid = true;
        meta.isColorMat = true;
        return meta;
    }
    if ( matType != 2 )
    {
        return meta;
    }
    const std::size_t diskBytesPerPx = (bpp == 8u) ? 1u : (bpp == 16u) ? 2u : (bpp == 32u) ? 4u : 0u;
    if ( diskBytesPerPx == 0u )
    {
        return meta;
    }
    const std::uint64_t vramBytesPerPx =
        (bpp == 8u) ? 1u
        : (bpp == 16u) ? (spec.expands16BitMatToRgba8OnUpload ? 4u : 2u)
        : 4u;

    // Each cel record is 40 bytes (10 int32s); words[9] is texIdx.
    std::vector<std::int32_t> celTexIndices;
    celTexIndices.reserve(static_cast<std::size_t>(celCount));
    for ( std::int32_t c = 0; c < celCount; ++c )
    {
        if ( off + 40u > bytes.size() )
        {
            return meta;
        }
        std::size_t idxOff = off + 36u;
        std::int32_t texIdx = c;
        (void)readI32Le(bytes, idxOff, texIdx);
        celTexIndices.push_back(texIdx);
        off += 40u;
    }

    struct TexInfo
    {
        std::int32_t width{};
        std::int32_t height{};
        std::size_t mipCount{};
        std::size_t residentMips{};
        std::uint64_t vramBytes{};
    };
    std::vector<TexInfo> textures;
    textures.reserve(static_cast<std::size_t>(textureCount));
    for ( std::int32_t t = 0; t < textureCount; ++t )
    {
        std::int32_t w = 0;
        std::int32_t h = 0;
        std::int32_t alphaFlags = 0;
        std::int32_t pad1 = 0;
        std::int32_t pad2 = 0;
        std::int32_t mipCount = 0;
        if ( !readI32Le(bytes, off, w)
            || !readI32Le(bytes, off, h)
            || !readI32Le(bytes, off, alphaFlags)
            || !readI32Le(bytes, off, pad1)
            || !readI32Le(bytes, off, pad2)
            || !readI32Le(bytes, off, mipCount) )
        {
            return meta;
        }
        (void)alphaFlags;
        (void)pad1;
        (void)pad2;
        if ( w <= 0 || h <= 0 || w > 16384 || h > 16384 || mipCount <= 0 || mipCount > 32 )
        {
            return meta;
        }
        TexInfo info{};
        info.width = w;
        info.height = h;
        info.mipCount = static_cast<std::size_t>(mipCount);
        info.residentMips = std::min<std::size_t>(spec.maxResidentMatMips, info.mipCount);

        std::int32_t mw = w;
        std::int32_t mh = h;
        for ( std::int32_t m = 0; m < mipCount; ++m )
        {
            const std::uint64_t pixels = static_cast<std::uint64_t>(mw) * static_cast<std::uint64_t>(mh);
            const std::uint64_t mipBytes = pixels * diskBytesPerPx;
            if ( static_cast<std::size_t>(m) < info.residentMips )
            {
                info.vramBytes += pixels * vramBytesPerPx;
            }
            if ( mipBytes > bytes.size() - off )
            {
                // Allow retail short final mip fallback on mip > 0, matching mat.cpp.
                if ( m == 0 )
                {
                    return meta;
                }
                off = bytes.size();
                break;
            }
            off += static_cast<std::size_t>(mipBytes);
            mw = std::max(1, mw / 2);
            mh = std::max(1, mh / 2);
        }
        textures.push_back(info);
    }

    if ( textures.empty() )
    {
        meta.valid = true;
        return meta;
    }

    const std::size_t activeCels = std::min<std::size_t>(celTexIndices.size(), spec.maxMatCels);
    std::vector<bool> countedTexture(textures.size(), false);
    for ( std::size_t c = 0; c < activeCels; ++c )
    {
        const std::int32_t rawIdx = celTexIndices[c];
        const std::size_t tIdx = (rawIdx >= 0 && static_cast<std::size_t>(rawIdx) < textures.size())
            ? static_cast<std::size_t>(rawIdx)
            : std::min<std::size_t>(c, textures.size() - 1u);
        const TexInfo& tex = textures[tIdx];
        meta.maxWidth = std::max(meta.maxWidth, tex.width);
        meta.maxHeight = std::max(meta.maxHeight, tex.height);
        meta.storedMipCount = std::max(meta.storedMipCount, tex.mipCount);
        meta.residentMipCount = std::max(meta.residentMipCount, tex.residentMips);
        if ( !countedTexture[tIdx] )
        {
            countedTexture[tIdx] = true;
            meta.gpuTextureSlots += tex.residentMips;
            meta.vramBytes += tex.vramBytes;
        }
    }
    meta.valid = true;
    return meta;
}

std::optional<std::vector<std::byte>> tryReadResourceWithPrefixes(
    const assets::ResourceLocator& resources,
    const std::string& name,
    std::initializer_list<const char*> prefixes)
{
    if ( auto raw = resources.tryReadBinary(name, kMaxBudgetAssetReadBytes) )
    {
        return raw;
    }
    for ( const char* prefix : prefixes )
    {
        if ( auto raw = resources.tryReadBinary(std::string(prefix) + name, kMaxBudgetAssetReadBytes) )
        {
            return raw;
        }
    }
    return std::nullopt;
}

// Perceptually crisp 5-stop thermal palette (cool teal -> emerald -> amber -> orange -> crimson).
std::array<std::uint8_t, 3> thermalColor(const double heat) noexcept
{
    const double t = std::clamp(heat, 0.0, 1.0);
    struct Stop
    {
        double pos;
        double r;
        double g;
        double b;
    };
    constexpr std::array<Stop, 5> kStops = { {
        { 0.00, 27.0, 79.0, 114.0 },   // #1B4F72 deep teal
        { 0.28, 46.0, 204.0, 113.0 },  // #2ECC71 emerald
        { 0.55, 241.0, 196.0, 15.0 },  // #F1C40F amber
        { 0.80, 230.0, 126.0, 34.0 },  // #E67E22 orange
        { 1.00, 231.0, 76.0, 60.0 },   // #E74C3C crimson
    } };
    for ( std::size_t i = 0; i + 1u < kStops.size(); ++i )
    {
        if ( t <= kStops[i + 1u].pos )
        {
            const double span = std::max(1e-9, kStops[i + 1u].pos - kStops[i].pos);
            const double u = (t - kStops[i].pos) / span;
            const auto lerp = [u](const double a, const double b) -> std::uint8_t
            {
                return static_cast<std::uint8_t>(std::clamp(std::lround(a + (b - a) * u), 0L, 255L));
            };
            return {
                lerp(kStops[i].r, kStops[i + 1u].r),
                lerp(kStops[i].g, kStops[i + 1u].g),
                lerp(kStops[i].b, kStops[i + 1u].b),
            };
        }
    }
    return { 231u, 76u, 60u };
}

void setPixel(
    std::vector<std::uint8_t>& rgba,
    const int width,
    const int height,
    const int x,
    const int y,
    const std::uint8_t r,
    const std::uint8_t g,
    const std::uint8_t b) noexcept
{
    if ( x < 0 || y < 0 || x >= width || y >= height )
    {
        return;
    }
    const std::size_t off = (static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)) * 4u;
    rgba[off] = r;
    rgba[off + 1u] = g;
    rgba[off + 2u] = b;
    rgba[off + 3u] = 255u;
}

void drawLine(
    std::vector<std::uint8_t>& rgba,
    const int width,
    const int height,
    int x0,
    int y0,
    const int x1,
    const int y1,
    const std::uint8_t r,
    const std::uint8_t g,
    const std::uint8_t b) noexcept
{
    const int dx = std::abs(x1 - x0);
    const int sx = x0 < x1 ? 1 : -1;
    const int dy = -std::abs(y1 - y0);
    const int sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    for ( int iter = 0; iter < width + height + 8; ++iter )
    {
        setPixel(rgba, width, height, x0, y0, r, g, b);
        if ( x0 == x1 && y0 == y1 )
        {
            break;
        }
        const int e2 = 2 * err;
        if ( e2 >= dy )
        {
            err += dy;
            x0 += sx;
        }
        if ( e2 <= dx )
        {
            err += dx;
            y0 += sy;
        }
    }
}

void fillPolygonScanline(
    std::vector<std::uint8_t>& rgba,
    const int width,
    const int height,
    const std::vector<std::pair<double, double>>& pts,
    const std::uint8_t r,
    const std::uint8_t g,
    const std::uint8_t b)
{
    if ( pts.size() < 3u )
    {
        return;
    }
    double minY = pts[0].second;
    double maxY = pts[0].second;
    for ( const auto& p : pts )
    {
        minY = std::min(minY, p.second);
        maxY = std::max(maxY, p.second);
    }
    const int yStart = std::max(0, static_cast<int>(std::floor(minY)));
    const int yEnd = std::min(height - 1, static_cast<int>(std::ceil(maxY)));
    std::vector<double> xs;
    xs.reserve(pts.size());
    for ( int y = yStart; y <= yEnd; ++y )
    {
        const double sy = static_cast<double>(y) + 0.5;
        xs.clear();
        const std::size_t n = pts.size();
        for ( std::size_t i = 0; i < n; ++i )
        {
            const auto& a = pts[i];
            const auto& c = pts[(i + 1u) % n];
            if ( (a.second <= sy && c.second > sy) || (c.second <= sy && a.second > sy) )
            {
                const double t = (sy - a.second) / (c.second - a.second);
                xs.push_back(a.first + (c.first - a.first) * t);
            }
        }
        std::sort(xs.begin(), xs.end());
        for ( std::size_t k = 0; k + 1u < xs.size(); k += 2u )
        {
            const int xStart = std::max(0, static_cast<int>(std::ceil(xs[k] - 0.5)));
            const int xEnd = std::min(width - 1, static_cast<int>(std::floor(xs[k + 1u] - 0.5)));
            for ( int x = xStart; x <= xEnd; ++x )
            {
                setPixel(rgba, width, height, x, y, r, g, b);
            }
        }
    }
}

void renderDiagnosticHeatmap(
    const Level& level,
    const std::unordered_map<std::int32_t, double>& sectorHeat,
    const std::optional<FramePressureSample>& hottestView,
    const int rawWidth,
    const int rawHeight,
    Rgba8Image& outImage,
    std::vector<std::uint8_t>& outPng)
{
    const int width = std::clamp(rawWidth, 64, 2048);
    const int height = std::clamp(rawHeight, 64, 2048);
    outImage.width = width;
    outImage.height = height;
    outImage.rgba.assign(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4u, 0u);

    // Slate dark background (#12161E)
    for ( int y = 0; y < height; ++y )
    {
        for ( int x = 0; x < width; ++x )
        {
            setPixel(outImage.rgba, width, height, x, y, 18u, 22u, 30u);
        }
    }

    const int legendHeight = std::max(14, height / 18);
    const int margin = std::max(10, std::min(width, height) / 24);
    const int plotW = std::max(16, width - 2 * margin);
    const int plotH = std::max(16, height - 2 * margin - legendHeight - 6);

    // Subtle 8x8 background diagnostic grid inside the plot viewport.
    for ( int i = 0; i <= 8; ++i )
    {
        const int gx = margin + (plotW * i) / 8;
        const int gy = margin + (plotH * i) / 8;
        drawLine(outImage.rgba, width, height, gx, margin, gx, margin + plotH, 28u, 34u, 46u);
        drawLine(outImage.rgba, width, height, margin, gy, margin + plotW, gy, 28u, 34u, 46u);
    }

    // Compute world XY bounding box across all finite sector vertices.
    double minX = std::numeric_limits<double>::infinity();
    double maxX = -std::numeric_limits<double>::infinity();
    double minY = std::numeric_limits<double>::infinity();
    double maxY = -std::numeric_limits<double>::infinity();
    for ( const Sector& sec : level.sectors )
    {
        for ( const Vertex& v : sec.vertices )
        {
            if ( std::isfinite(v.x) && std::isfinite(v.y) )
            {
                minX = std::min(minX, v.x);
                maxX = std::max(maxX, v.x);
                minY = std::min(minY, v.y);
                maxY = std::max(maxY, v.y);
            }
        }
    }

    if ( std::isfinite(minX) && std::isfinite(maxX) && std::isfinite(minY) && std::isfinite(maxY) )
    {
        const double spanX = std::max(1e-3, maxX - minX);
        const double spanY = std::max(1e-3, maxY - minY);
        const double scale = std::min(static_cast<double>(plotW) / spanX, static_cast<double>(plotH) / spanY);
        const double offsetX = static_cast<double>(margin) + (static_cast<double>(plotW) - spanX * scale) * 0.5;
        const double offsetY = static_cast<double>(margin) + (static_cast<double>(plotH) - spanY * scale) * 0.5;

        auto toScreen = [&](const double wx, const double wy) -> std::pair<double, double>
        {
            const double sx = offsetX + (wx - minX) * scale;
            const double sy = offsetY + (maxY - wy) * scale;
            return { sx, sy };
        };

        // Pass 1: Fill sector footprints ordered by sector index (higher-heat sectors also redraw on top).
        std::vector<std::size_t> order(level.sectors.size());
        for ( std::size_t i = 0; i < order.size(); ++i )
        {
            order[i] = i;
        }
        std::stable_sort(order.begin(), order.end(), [&](const std::size_t a, const std::size_t b)
        {
            const auto ita = sectorHeat.find(static_cast<std::int32_t>(a));
            const auto itb = sectorHeat.find(static_cast<std::int32_t>(b));
            const std::int64_t ka = quantizeBudgetHeatScore(ita != sectorHeat.end() ? ita->second : 0.0);
            const std::int64_t kb = quantizeBudgetHeatScore(itb != sectorHeat.end() ? itb->second : 0.0);
            if ( ka != kb )
            {
                return ka < kb;
            }
            return a < b;
        });

        for ( const std::size_t secIdx : order )
        {
            const Sector& sec = level.sectors[secIdx];
            const auto it = sectorHeat.find(static_cast<std::int32_t>(secIdx));
            const double heat = it != sectorHeat.end() ? it->second : 0.0;
            const auto rgb = thermalColor(heat);

            bool drewFloor = false;
            std::vector<std::pair<double, double>> poly;
            for ( const Surface& surf : sec.surfaces )
            {
                if ( surf.vertices.size() < 3u || surf.normal.z <= 0.25 )
                {
                    continue;
                }
                poly.clear();
                bool ok = true;
                for ( const std::int32_t vi : surf.vertices )
                {
                    if ( vi < 0 || static_cast<std::size_t>(vi) >= sec.vertices.size() )
                    {
                        ok = false;
                        break;
                    }
                    const Vertex& v = sec.vertices[static_cast<std::size_t>(vi)];
                    poly.push_back(toScreen(v.x, v.y));
                }
                if ( ok )
                {
                    fillPolygonScanline(outImage.rgba, width, height, poly, rgb[0], rgb[1], rgb[2]);
                    drewFloor = true;
                }
            }
            if ( !drewFloor )
            {
                for ( const Surface& surf : sec.surfaces )
                {
                    if ( surf.vertices.size() < 3u )
                    {
                        continue;
                    }
                    poly.clear();
                    bool ok = true;
                    for ( const std::int32_t vi : surf.vertices )
                    {
                        if ( vi < 0 || static_cast<std::size_t>(vi) >= sec.vertices.size() )
                        {
                            ok = false;
                            break;
                        }
                        const Vertex& v = sec.vertices[static_cast<std::size_t>(vi)];
                        poly.push_back(toScreen(v.x, v.y));
                    }
                    if ( ok )
                    {
                        fillPolygonScanline(outImage.rgba, width, height, poly, rgb[0], rgb[1], rgb[2]);
                    }
                }
            }
        }

        // Pass 2: Draw portal edges (cyan) and solid boundary walls (light slate) + magenta over-limit borders.
        for ( std::size_t secIdx = 0; secIdx < level.sectors.size(); ++secIdx )
        {
            const Sector& sec = level.sectors[secIdx];
            const auto it = sectorHeat.find(static_cast<std::int32_t>(secIdx));
            const bool overLimit = it != sectorHeat.end() && it->second > 1.0 + 1e-9;

            for ( const Surface& surf : sec.surfaces )
            {
                if ( surf.vertices.size() < 2u )
                {
                    continue;
                }
                // Focus on vertical / wall / portal edges plus floor perimeter edges.
                const bool isPortal = surf.adjoin.has_value();
                const std::uint8_t er = overLimit ? 255u : (isPortal ? 56u : 200u);
                const std::uint8_t eg = overLimit ? 42u : (isPortal ? 189u : 208u);
                const std::uint8_t eb = overLimit ? 133u : (isPortal ? 248u : 220u);
                const std::size_t n = surf.vertices.size();
                for ( std::size_t i = 0; i < n; ++i )
                {
                    const std::int32_t ia = surf.vertices[i];
                    const std::int32_t ib = surf.vertices[(i + 1u) % n];
                    if ( ia < 0 || ib < 0
                        || static_cast<std::size_t>(ia) >= sec.vertices.size()
                        || static_cast<std::size_t>(ib) >= sec.vertices.size() )
                    {
                        continue;
                    }
                    const auto pa = toScreen(sec.vertices[static_cast<std::size_t>(ia)].x,
                        sec.vertices[static_cast<std::size_t>(ia)].y);
                    const auto pb = toScreen(sec.vertices[static_cast<std::size_t>(ib)].x,
                        sec.vertices[static_cast<std::size_t>(ib)].y);
                    drawLine(outImage.rgba, width, height,
                        static_cast<int>(std::lround(pa.first)), static_cast<int>(std::lround(pa.second)),
                        static_cast<int>(std::lround(pb.first)), static_cast<int>(std::lround(pb.second)),
                        er, eg, eb);
                }
            }
        }

        // Pass 3: Crosshair marker at hottest sampled viewpoint.
        if ( hottestView.has_value() && std::isfinite(hottestView->position.x) && std::isfinite(hottestView->position.y) )
        {
            const auto p = toScreen(hottestView->position.x, hottestView->position.y);
            const int cx = static_cast<int>(std::lround(p.first));
            const int cy = static_cast<int>(std::lround(p.second));
            const int arm = std::max(5, std::min(width, height) / 40);
            drawLine(outImage.rgba, width, height, cx - arm, cy, cx + arm, cy, 255u, 255u, 255u);
            drawLine(outImage.rgba, width, height, cx, cy - arm, cx, cy + arm, 255u, 255u, 255u);
            drawLine(outImage.rgba, width, height, cx - arm, cy - 1, cx + arm, cy - 1, 255u, 42u, 133u);
            drawLine(outImage.rgba, width, height, cx - 1, cy - arm, cx - 1, cy + arm, 255u, 42u, 133u);
        }
    }

    // Bottom thermal ramp legend bar (0% -> 100% + magenta over-cap swatch).
    const int barTop = height - margin - legendHeight;
    const int barBottom = height - margin;
    const int overSwatchW = std::max(10, plotW / 14);
    const int rampW = std::max(16, plotW - overSwatchW - 4);
    for ( int y = barTop; y < barBottom; ++y )
    {
        for ( int x = 0; x < rampW; ++x )
        {
            const double t = static_cast<double>(x) / static_cast<double>(std::max(1, rampW - 1));
            const auto rgb = thermalColor(t);
            setPixel(outImage.rgba, width, height, margin + x, y, rgb[0], rgb[1], rgb[2]);
        }
        for ( int x = 0; x < overSwatchW; ++x )
        {
            setPixel(outImage.rgba, width, height, margin + rampW + 4 + x, y, 255u, 42u, 133u);
        }
    }

    outPng = render::encodePngRgba8(width, height, outImage.rgba);
}

} // namespace

std::int64_t quantizeBudgetHeatScore(const double heatScore) noexcept
{
    const double finite = std::isfinite(heatScore) ? heatScore : 0.0;
    const double clamped = std::clamp(finite, 0.0, 1.0e9);
    return static_cast<std::int64_t>(std::llround(clamped * 1.0e6));
}

bool framePressureSampleSortsBefore(
    const FramePressureSample& a,
    const FramePressureSample& b) noexcept
{
    const std::int64_t ka = quantizeBudgetHeatScore(a.heatScore);
    const std::int64_t kb = quantizeBudgetHeatScore(b.heatScore);
    if ( ka != kb )
    {
        return ka > kb;
    }
    if ( a.visibleSectors != b.visibleSectors )
    {
        return a.visibleSectors > b.visibleSectors;
    }
    if ( a.worldTriangles != b.worldTriangles )
    {
        return a.worldTriangles > b.worldTriangles;
    }
    return a.sector < b.sector;
}

bool EngineBudgetAuditReport::hasErrors() const noexcept
{
    return errorCount > 0u;
}

bool EngineBudgetAuditReport::hasFinding(const std::string_view code) const noexcept
{
    for ( const auto& f : findings )
    {
        if ( f.code == code )
        {
            return true;
        }
    }
    return false;
}

EngineBudgetAuditReport auditEngineBudget(
    const Level& level,
    const EngineBudgetAuditOptions& options)
{
    const EngineProfileSpec& spec = engineProfileSpec(options.profile);

    EngineBudgetAuditReport report{};
    report.profile = options.profile;
    report.profileName = std::string(spec.name);
    report.sectorCount = level.sectors.size();
    report.thingCount = level.things.size();
    report.gpuTextureSlotLimit = spec.maxGpuTextureSlots;

    auto addFinding = [&](
        const BudgetFindingSeverity sev,
        std::string code,
        std::string category,
        std::string message,
        const double value,
        const double limit,
        std::string target = {})
    {
        if ( sev == BudgetFindingSeverity::Error )
        {
            ++report.errorCount;
        }
        else if ( sev == BudgetFindingSeverity::Warning )
        {
            ++report.warningCount;
        }
        else
        {
            ++report.advisoryCount;
        }
        report.findings.push_back(EngineBudgetFinding{
            .severity = sev,
            .code = std::move(code),
            .category = std::move(category),
            .message = std::move(message),
            .value = value,
            .limit = limit,
            .target = std::move(target),
        });
    };

    // 1. Collect world surface metrics, >24-vertex hard cap violations, and world MAT references.
    std::map<std::string, MatTextureBudgetEntry> matEntries;
    auto registerMat = [&](const std::string& rawName) -> MatTextureBudgetEntry*
    {
        const std::string trimmed = sed::text::trim(rawName);
        if ( trimmed.empty() || trimmed == "-" || sed::text::iequalsAscii(trimmed, "none") )
        {
            return nullptr;
        }
        const std::string key = sed::text::lowerAscii(trimmed);
        auto it = matEntries.find(key);
        if ( it == matEntries.end() )
        {
            MatTextureBudgetEntry entry{};
            entry.name = trimmed;
            it = matEntries.emplace(key, std::move(entry)).first;
        }
        return &it->second;
    };

    for ( const std::string& matName : level.materials )
    {
        if ( MatTextureBudgetEntry* entry = registerMat(matName) )
        {
            entry->usedByWorld = true;
        }
    }

    for ( const Sector& sec : level.sectors )
    {
        report.surfaceCount += sec.surfaces.size();
        for ( const Surface& surf : sec.surfaces )
        {
            if ( surf.vertices.size() > spec.maxVerticesPerSurface )
            {
                ++report.surfacesOver24Vertices;
            }
            if ( !surf.material.empty() )
            {
                if ( MatTextureBudgetEntry* entry = registerMat(surf.material) )
                {
                    entry->usedByWorld = true;
                    ++entry->surfaceUseCount;
                }
            }
        }
    }

    // 2. Collect 3DO model references & SPR sprite references from templates, placed Things, and COGs.
    std::set<std::string> modelNames;
    std::set<std::string> spriteNames;
    for ( const ThingTemplate& tpl : level.templates )
    {
        for ( const TplValue& val : tpl.values )
        {
            if ( sed::text::iequalsAscii(val.name, "model3d") || sed::text::iequalsAscii(val.name, "model3do") )
            {
                const std::string low = sed::text::lowerAscii(sed::text::trim(val.asString()));
                if ( !low.empty() && low != "-" && low != "none" )
                {
                    modelNames.insert(low);
                }
            }
            else if ( sed::text::iequalsAscii(val.name, "sprite") )
            {
                const std::string low = sed::text::lowerAscii(sed::text::trim(val.asString()));
                if ( !low.empty() && low != "-" && low != "none" )
                {
                    spriteNames.insert(low);
                }
            }
        }
    }
    for ( const Cog& cog : level.cogs )
    {
        for ( const CogValue& cv : cog.values )
        {
            const std::string low = sed::text::lowerAscii(sed::text::trim(cv.stringValue));
            if ( low.empty() || low == "-" || low == "none" )
            {
                continue;
            }
            if ( cv.cogType == CogType::model3do || low.ends_with(".3do") )
            {
                modelNames.insert(low);
            }
            else if ( cv.cogType == CogType::mat || low.ends_with(".mat") )
            {
                if ( MatTextureBudgetEntry* entry = registerMat(cv.stringValue) )
                {
                    entry->usedByWorld = true;
                }
            }
            else if ( low.ends_with(".spr") )
            {
                spriteNames.insert(low);
            }
        }
    }
    for ( const Thing& th : level.things )
    {
        const TplValue* modelVal = thingFindValue(level, options.catalogTemplates, th, "model3d");
        if ( !modelVal )
        {
            modelVal = thingFindValue(level, options.catalogTemplates, th, "model3do");
        }
        if ( modelVal )
        {
            const std::string low = sed::text::lowerAscii(sed::text::trim(modelVal->asString()));
            if ( !low.empty() && low != "-" && low != "none" )
            {
                modelNames.insert(low);
            }
        }
        if ( const TplValue* sprVal = thingFindValue(level, options.catalogTemplates, th, "sprite") )
        {
            const std::string low = sed::text::lowerAscii(sed::text::trim(sprVal->asString()));
            if ( !low.empty() && low != "-" && low != "none" )
            {
                spriteNames.insert(low);
            }
        }
    }

    // Inspect 3DOs and SPRs when resources are mounted.
    if ( options.resources != nullptr )
    {
        for ( const std::string& modelName : modelNames )
        {
            const auto raw = tryReadResourceWithPrefixes(*options.resources, modelName, { "3do/" });
            if ( !raw.has_value() )
            {
                continue;
            }
            report.totalResolvedAssetDiskBytes += raw->size();
            try
            {
                assets::Model3doLoadOptions loadOpts{};
                loadOpts.applyHierarchyTransforms = false;
                const assets::Model3do model = assets::loadFrom3DO(*raw, loadOpts);
                ++report.modelsInspected;
                const auto limitIssues = assets::model3doEngineLimitIssues(model);
                const bool overGeosets = model.geosetCount > spec.maxModel3doGeosets;
                if ( !limitIssues.empty() || overGeosets )
                {
                    ++report.modelsOverHardCaps;
                    addFinding(BudgetFindingSeverity::Error, "model_3do_over_hard_caps", "geometry",
                        "3DO model '" + modelName + "' exceeds universal engine per-mesh limits (512v/768uv/512f/4 geosets/24 corners).",
                        static_cast<double>(limitIssues.size() + (overGeosets ? 1u : 0u)),
                        0.0,
                        modelName);
                }
                for ( const std::string& matName : model.materials )
                {
                    if ( MatTextureBudgetEntry* entry = registerMat(matName) )
                    {
                        entry->usedByModel3do = true;
                    }
                }
            }
            catch ( const std::exception& )
            {
                // Unreadable 3DO is left out of slot count without throwing.
            }
        }

        for ( const std::string& sprName : spriteNames )
        {
            const auto raw = tryReadResourceWithPrefixes(*options.resources, sprName, { "misc/spr/", "spr/" });
            if ( !raw.has_value() )
            {
                continue;
            }
            report.totalResolvedAssetDiskBytes += raw->size();
            try
            {
                const std::string text(reinterpret_cast<const char*>(raw->data()), raw->size());
                std::istringstream in(text);
                const std::string matName = assets::matFromSPR(in);
                ++report.spritesInspected;
                if ( MatTextureBudgetEntry* entry = registerMat(matName) )
                {
                    entry->usedBySprite = true;
                }
            }
            catch ( const std::exception& )
            {
                // Ignore malformed SPR files in non-fatal profiler scan.
            }
        }
    }

    // 3. Profile every distinct MAT for exact STD3D_MAX_TEXTURES slots & VRAM.
    report.distinctMaterials = matEntries.size();
    std::vector<MatTextureBudgetEntry> allConsumers;
    allConsumers.reserve(matEntries.size());
    for ( auto& [key, entry] : matEntries )
    {
        (void)key;
        if ( options.resources != nullptr )
        {
            const auto raw = tryReadResourceWithPrefixes(*options.resources, entry.name, { "mat/", "3do/mat/" });
            if ( raw.has_value() )
            {
                entry.diskBytes = raw->size();
                report.totalResolvedAssetDiskBytes += raw->size();
                const MatSlotMeta meta = inspectMatSlotMetadata(*raw, spec);
                if ( meta.valid )
                {
                    entry.resolved = true;
                    entry.isColorMat = meta.isColorMat;
                    entry.width = meta.maxWidth;
                    entry.height = meta.maxHeight;
                    entry.bitsPerPixel = meta.bitsPerPixel;
                    entry.celCount = meta.celCount;
                    entry.storedMipCount = meta.storedMipCount;
                    entry.residentMipCount = meta.residentMipCount;
                    entry.gpuTextureSlots = meta.gpuTextureSlots;
                    entry.vramBytes = meta.vramBytes;
                    entry.oversizedMultiMipHazard =
                        (!entry.isColorMat && std::max(entry.width, entry.height) > 256 && entry.storedMipCount > 1u);

                    ++report.resolvedMaterials;
                    report.totalGpuTextureSlots += entry.gpuTextureSlots;
                    report.estimatedTextureVramBytes += entry.vramBytes;
                    if ( !entry.isColorMat && entry.celCount > spec.maxMatCels )
                    {
                        addFinding(BudgetFindingSeverity::Error, "mat_cels_over_hard_cap", "textures",
                            "MAT '" + entry.name + "' has " + std::to_string(entry.celCount)
                                + " cels, exceeding universal RDMATERIAL_MAX_TEXINFOS ("
                                + std::to_string(spec.maxMatCels) + "); extra cels are truncated at load.",
                            static_cast<double>(entry.celCount),
                            static_cast<double>(spec.maxMatCels),
                            entry.name);
                    }
                    if ( entry.oversizedMultiMipHazard )
                    {
                        ++report.oversizedMultiMipMaterials;
                        addFinding(BudgetFindingSeverity::Warning, "oversized_mat_extra_mips", "textures",
                            "MAT '" + entry.name + "' is " + std::to_string(entry.width) + "x"
                                + std::to_string(entry.height) + " (>256px) with "
                                + std::to_string(entry.storedMipCount)
                                + " mip levels; author oversized MATs with 1 mip and 256-UV domain to avoid UV shifts.",
                            static_cast<double>(entry.storedMipCount),
                            1.0,
                            entry.name);
                    }
                }
            }
        }
        if ( !entry.resolved )
        {
            ++report.unresolvedMaterials;
        }
        allConsumers.push_back(entry);
    }

    std::sort(allConsumers.begin(), allConsumers.end(),
        [](const MatTextureBudgetEntry& a, const MatTextureBudgetEntry& b)
        {
            if ( a.gpuTextureSlots != b.gpuTextureSlots )
            {
                return a.gpuTextureSlots > b.gpuTextureSlots;
            }
            if ( a.vramBytes != b.vramBytes )
            {
                return a.vramBytes > b.vramBytes;
            }
            return sed::text::lowerAscii(a.name) < sed::text::lowerAscii(b.name);
        });
    if ( allConsumers.size() > options.maxTopMaterialConsumers )
    {
        allConsumers.resize(options.maxTopMaterialConsumers);
    }
    report.topMaterialConsumers = std::move(allConsumers);

    report.gpuTextureSlotUtilization = spec.maxGpuTextureSlots > 0u
        ? static_cast<double>(report.totalGpuTextureSlots) / static_cast<double>(spec.maxGpuTextureSlots)
        : 0.0;

    if ( report.totalGpuTextureSlots > spec.maxGpuTextureSlots )
    {
        addFinding(BudgetFindingSeverity::Error, "gpu_texture_slots_exceed_cap", "textures",
            "Loaded GPU texture cache slots (" + std::to_string(report.totalGpuTextureSlots)
                + ") exceed " + std::string(spec.name) + " STD3D_MAX_TEXTURES cap ("
                + std::to_string(spec.maxGpuTextureSlots) + "); overflow silently drops texture uploads.",
            static_cast<double>(report.totalGpuTextureSlots),
            static_cast<double>(spec.maxGpuTextureSlots));
        report.recommendations.push_back(
            "Reduce resident MAT slots below " + std::to_string(spec.maxGpuTextureSlots)
            + " by trimming multi-cel animations or lowering mip counts on top consumers.");
    }
    else if ( report.totalGpuTextureSlots * 100u >= spec.maxGpuTextureSlots * 85u && report.totalGpuTextureSlots > 0u )
    {
        addFinding(BudgetFindingSeverity::Warning, "gpu_texture_slots_near_cap", "textures",
            "Loaded GPU texture cache slots (" + std::to_string(report.totalGpuTextureSlots)
                + " / " + std::to_string(spec.maxGpuTextureSlots) + ") exceed 85% of STD3D_MAX_TEXTURES.",
            static_cast<double>(report.totalGpuTextureSlots),
            static_cast<double>(spec.maxGpuTextureSlots));
    }

    // 4. VRAM and WASM RAM estimation.
    if ( options.profile == EngineProfileId::JkWeb )
    {
        // WebGL2 4-target MRT SSAO (color + emissive + RGBA16F pos + RGBA16F normal) + 4-stage bloom @ 1080p.
        report.estimatedFramebufferVramBytes = 64u * kMiB;
        report.estimatedWasmHeapAndMemfsBytes = spec.wasmInitialMemoryBytes + report.totalResolvedAssetDiskBytes;
        // Browser JS holds download/transfer buffers twice during SHA-256 verification.
        report.estimatedSha256DoubleBufferBytes = report.totalResolvedAssetDiskBytes * 2u;
        report.estimatedPeakWasmTabRamBytes =
            report.estimatedWasmHeapAndMemfsBytes
            + report.estimatedSha256DoubleBufferBytes
            + report.estimatedTextureVramBytes;
        if ( report.estimatedPeakWasmTabRamBytes > spec.wasmHardRamCeilingBytes )
        {
            addFinding(BudgetFindingSeverity::Error, "wasm_ram_exceeds_tab_ceiling", "memory",
                "Estimated peak JKWeb WASM/JS tab memory exceeds 2 GiB 32-bit browser tab ceiling.",
                static_cast<double>(report.estimatedPeakWasmTabRamBytes),
                static_cast<double>(spec.wasmHardRamCeilingBytes));
        }
        else if ( report.estimatedPeakWasmTabRamBytes > spec.wasmRecommendedRamWarningBytes )
        {
            addFinding(BudgetFindingSeverity::Warning, "wasm_ram_pressure", "memory",
                "Estimated peak JKWeb WASM/JS tab memory exceeds 1.5 GiB soft recommendation.",
                static_cast<double>(report.estimatedPeakWasmTabRamBytes),
                static_cast<double>(spec.wasmRecommendedRamWarningBytes));
        }
    }
    else if ( options.profile == EngineProfileId::OpenJkdf2MotsFixes )
    {
        // Modern Graphics HDR FBO + bloom + GTAO + shadow maps baseline estimate.
        report.estimatedFramebufferVramBytes = 96u * kMiB;
    }
    else
    {
        report.estimatedFramebufferVramBytes = 8u * kMiB;
    }
    report.estimatedTotalVramBytes = report.estimatedTextureVramBytes + report.estimatedFramebufferVramBytes;

    // 5. Hard cap & world Thing checks.
    if ( report.surfacesOver24Vertices > 0u )
    {
        addFinding(BudgetFindingSeverity::Error, "surface_over_24_corners", "geometry",
            std::to_string(report.surfacesOver24Vertices)
                + " world surface(s) exceed the universal 24-vertex hard limit (sithSurface.c:309).",
            static_cast<double>(report.surfacesOver24Vertices),
            static_cast<double>(spec.maxVerticesPerSurface));
    }
    if ( report.thingCount > spec.maxWorldThings )
    {
        addFinding(BudgetFindingSeverity::Error, "things_exceed_profile_cap", "entities",
            "Placed Things (" + std::to_string(report.thingCount) + ") exceed "
                + std::string(spec.name) + " limit (" + std::to_string(spec.maxWorldThings) + ").",
            static_cast<double>(report.thingCount),
            static_cast<double>(spec.maxWorldThings));
    }

    // 6. Worst-case visibility, 8,192-tri flush split, and unique-MAT drawcall sampling.
    std::vector<RenderViewpoint> viewpoints = sectorCentreViewpoints(level);
    if ( options.maxViewpoints > 0u && viewpoints.size() > options.maxViewpoints )
    {
        std::vector<RenderViewpoint> sampled;
        sampled.reserve(options.maxViewpoints);
        const std::size_t n = viewpoints.size();
        const std::size_t k = options.maxViewpoints;
        for ( std::size_t i = 0; i < k; ++i )
        {
            const std::size_t idx = (k == 1u) ? 0u : (i * (n - 1u)) / (k - 1u);
            sampled.push_back(viewpoints[idx]);
        }
        viewpoints = std::move(sampled);
    }

    RenderBudgetOptions rbOpts{};
    rbOpts.yawSteps = std::max<std::size_t>(1u, options.yawSteps);
    rbOpts.pitchDegrees = options.pitchDegrees.empty() ? std::vector<double>{ 0.0 } : options.pitchDegrees;
    rbOpts.workLimit = options.workLimit;
    rbOpts.frameWorkLimit = options.frameWorkLimit;
    rbOpts.capacity = renderFrameCapacityForProfile(options.profile);

    const RenderBudgetReport rb = auditRenderBudget(level, viewpoints, rbOpts);
    report.complete = rb.complete;
    report.viewpointsSampled = rb.viewpoints;
    report.framesSampled = rb.frames;
    report.viewpointsOverSectorLimit = rb.overSectorLimit;
    report.viewpointsOverAlphaLimit = rb.overAlphaLimit;
    report.viewpointsOverBatchTriangleLimit = rb.overBatchTriangleLimit;

    std::unordered_map<std::int32_t, double> sectorHeat;
    std::vector<FramePressureSample> samples;
    samples.reserve(rb.views.size());
    for ( const RenderBudgetView& v : rb.views )
    {
        const double visRatio = static_cast<double>(v.visibleSectors) / static_cast<double>(std::max<std::size_t>(1u, spec.maxVisibleSectors));
        const double alphaRatio = static_cast<double>(v.alphaSurfaces) / static_cast<double>(std::max<std::size_t>(1u, spec.maxAlphaSurfaces));
        const double triRatio = static_cast<double>(v.peakWorldTriangles) / static_cast<double>(std::max<std::size_t>(1u, spec.maxBatchTriangles));
        const double matRatio = (options.profile == EngineProfileId::JkWeb && options.jkWebUniqueMatWarningThreshold > 0u)
            ? static_cast<double>(v.peakUniqueMaterials) / static_cast<double>(options.jkWebUniqueMatWarningThreshold)
            : 0.0;
        const double heat = std::max({ visRatio, alphaRatio, triRatio, matRatio });

        sectorHeat[v.sector] = heat;
        report.worstVisibleSectors = std::max(report.worstVisibleSectors, v.visibleSectors);
        report.worstAlphaSurfaces = std::max(report.worstAlphaSurfaces, v.alphaSurfaces);
        report.worstWorldTriangles = std::max(report.worstWorldTriangles, v.peakWorldTriangles);
        report.worstUniqueMaterials = std::max(report.worstUniqueMaterials, v.peakUniqueMaterials);
        report.worstEstimatedFlushSplits = std::max(report.worstEstimatedFlushSplits, v.estimatedFlushSplits);

        samples.push_back(FramePressureSample{
            .sector = v.sector,
            .position = v.position,
            .yawDegrees = v.yawDegrees,
            .pitchDegrees = v.pitchDegrees,
            .visibleSectors = v.visibleSectors,
            .alphaSurfaces = v.alphaSurfaces,
            .worldTriangles = v.peakWorldTriangles,
            .uniqueMaterials = v.peakUniqueMaterials,
            .estimatedFlushSplits = v.estimatedFlushSplits,
            .heatScore = heat,
            .complete = v.complete,
        });
    }

    std::sort(samples.begin(), samples.end(), framePressureSampleSortsBefore);

    std::optional<FramePressureSample> hottestView;
    if ( !samples.empty() )
    {
        hottestView = samples.front();
    }
    if ( samples.size() > options.maxWorstViews )
    {
        samples.resize(options.maxWorstViews);
    }
    report.worstViews = std::move(samples);

    if ( report.viewpointsOverSectorLimit > 0u )
    {
        addFinding(BudgetFindingSeverity::Error, "visible_sectors_exceed_cap", "visibility",
            "Worst frame sees " + std::to_string(report.worstVisibleSectors)
                + " sectors (limit " + std::to_string(spec.maxVisibleSectors) + ").",
            static_cast<double>(report.worstVisibleSectors),
            static_cast<double>(spec.maxVisibleSectors));
        report.recommendations.push_back(
            "Break long sightlines with opaque portal corners/bends or merge unnecessary open sectors.");
    }
    if ( report.viewpointsOverAlphaLimit > 0u )
    {
        addFinding(BudgetFindingSeverity::Error, "alpha_surfaces_exceed_cap", "visibility",
            "Worst frame queues " + std::to_string(report.worstAlphaSurfaces)
                + " translucent faces (limit " + std::to_string(spec.maxAlphaSurfaces) + ").",
            static_cast<double>(report.worstAlphaSurfaces),
            static_cast<double>(spec.maxAlphaSurfaces));
    }
    if ( report.worstWorldTriangles > spec.maxBatchTriangles )
    {
        addFinding(BudgetFindingSeverity::Warning, "batch_triangles_flush_pressure", "drawcalls",
            "Worst frame submits " + std::to_string(report.worstWorldTriangles)
                + " world triangles (~" + std::to_string(report.worstEstimatedFlushSplits)
                + " GL flushes at " + std::to_string(spec.maxBatchTriangles) + " tris/flush).",
            static_cast<double>(report.worstWorldTriangles),
            static_cast<double>(spec.maxBatchTriangles));
    }
    if ( options.profile == EngineProfileId::JkWeb
        && options.jkWebUniqueMatWarningThreshold > 0u
        && report.worstUniqueMaterials > options.jkWebUniqueMatWarningThreshold )
    {
        addFinding(BudgetFindingSeverity::Warning, "unique_mat_drawcall_pressure", "drawcalls",
            "Worst WebGL2 frame switches across " + std::to_string(report.worstUniqueMaterials)
                + " unique MATs (threshold " + std::to_string(options.jkWebUniqueMatWarningThreshold) + ").",
            static_cast<double>(report.worstUniqueMaterials),
            static_cast<double>(options.jkWebUniqueMatWarningThreshold));
        report.recommendations.push_back(
            "Consolidate unique MAT switches in the hottest sector to reduce WebGL2 CPU drawcall overhead.");
    }

    // 7. Render deterministic 2D top-down diagnostic heatmap PNG when requested.
    if ( options.renderHeatmap )
    {
        renderDiagnosticHeatmap(
            level, sectorHeat, hottestView, options.heatmapWidth, options.heatmapHeight,
            report.heatmapImage, report.heatmapPng);
    }

    return report;
}

} // namespace sed::level
