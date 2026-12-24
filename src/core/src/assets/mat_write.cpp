#include "sed/assets/mat_write.hpp"

#include <algorithm>
#include <bit>
#include <bitset>
#include <cmath>
#include <cstring>
#include <stdexcept>

namespace sed::assets
{
namespace
{

void putI32(std::string& out, const std::int32_t value)
{
    const auto u = static_cast<std::uint32_t>(value);
    for (int shift = 0; shift < 32; shift += 8) out += static_cast<char>((u >> shift) & 0xFFu);
}

struct Rgbf
{
    float r{};
    float g{};
    float b{};
};

// Nearest allowed palette entry by weighted RGB distance (a cheap
// approximation of perceived difference).
class PaletteMap
{
public:
    PaletteMap(const CmpPalette& palette, const std::array<bool, 256>& allowed) : palette_(palette)
    {
        for (int i = 0; i < 256; ++i)
            if (allowed[static_cast<std::size_t>(i)]) indices_.push_back(i);
        if (indices_.empty()) throw std::invalid_argument("MAT: no palette index is allowed");
    }

    int nearest(const Rgbf& c) const noexcept
    {
        int best = indices_.front();
        float bestDistance = 1e30f;
        for (const int i : indices_)
        {
            const CmpColor& p = palette_[static_cast<std::size_t>(i)];
            const float dr = c.r - p.r;
            const float dg = c.g - p.g;
            const float db = c.b - p.b;
            const float rm = (c.r + p.r) * 0.5f;
            const float d = (2.0f + rm / 256.0f) * dr * dr + 4.0f * dg * dg + (2.0f + (255.0f - rm) / 256.0f) * db * db;
            if (d < bestDistance)
            {
                bestDistance = d;
                best = i;
            }
        }
        return best;
    }

    const CmpColor& colour(const int index) const noexcept { return palette_[static_cast<std::size_t>(index)]; }

private:
    const CmpPalette& palette_;
    std::vector<int> indices_;
};

std::vector<Rgbf> toFloat(const RgbaImage& image)
{
    std::vector<Rgbf> out(static_cast<std::size_t>(image.width) * static_cast<std::size_t>(image.height));
    for (std::size_t i = 0; i < out.size(); ++i)
        out[i] = { static_cast<float>(image.rgba[i * 4]), static_cast<float>(image.rgba[i * 4 + 1]),
                   static_cast<float>(image.rgba[i * 4 + 2]) };
    return out;
}

std::vector<Rgbf> halve(const std::vector<Rgbf>& src, const int w, const int h)
{
    const int nw = w / 2;
    const int nh = h / 2;
    std::vector<Rgbf> out(static_cast<std::size_t>(nw) * static_cast<std::size_t>(nh));
    for (int y = 0; y < nh; ++y)
        for (int x = 0; x < nw; ++x)
        {
            Rgbf s{};
            for (int dy = 0; dy < 2; ++dy)
                for (int dx = 0; dx < 2; ++dx)
                {
                    const Rgbf& p = src[static_cast<std::size_t>((y * 2 + dy) * w + x * 2 + dx)];
                    s.r += p.r;
                    s.g += p.g;
                    s.b += p.b;
                }
            out[static_cast<std::size_t>(y * nw + x)] = { s.r / 4.0f, s.g / 4.0f, s.b / 4.0f };
        }
    return out;
}

std::vector<std::uint8_t> mapToPalette(std::vector<Rgbf> pixels, const int w, const int h, const PaletteMap& map,
    const bool dither, double* errorSum, const std::span<const std::uint8_t> visible)
{
    std::vector<std::uint8_t> out(pixels.size());
    const std::vector<Rgbf> original = pixels;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
        {
            const std::size_t i = static_cast<std::size_t>(y * w + x);
            if ( !visible.empty() && !visible[i] ) continue; // Index zero; no error diffusion from hidden RGB.
            Rgbf c = pixels[i];
            c.r = std::clamp(c.r, 0.0f, 255.0f);
            c.g = std::clamp(c.g, 0.0f, 255.0f);
            c.b = std::clamp(c.b, 0.0f, 255.0f);
            const int index = map.nearest(c);
            out[i] = static_cast<std::uint8_t>(index);
            const CmpColor& p = map.colour(index);
            if (errorSum)
                *errorSum += (std::abs(original[i].r - p.r) + std::abs(original[i].g - p.g)
                    + std::abs(original[i].b - p.b)) / 3.0;
            if (!dither) continue;
            const Rgbf e{ c.r - p.r, c.g - p.g, c.b - p.b };
            const auto spread = [&](const int dx, const int dy, const float f)
            {
                const int nx = x + dx;
                const int ny = y + dy;
                if (nx < 0 || nx >= w || ny >= h) return;
                Rgbf& q = pixels[static_cast<std::size_t>(ny * w + nx)];
                q.r += e.r * f;
                q.g += e.g * f;
                q.b += e.b * f;
            };
            spread(1, 0, 7.0f / 16.0f);
            spread(-1, 1, 3.0f / 16.0f);
            spread(0, 1, 5.0f / 16.0f);
            spread(1, 1, 1.0f / 16.0f);
        }
    return out;
}

struct MatDimensions
{
    int width{};
    int height{};
    int mipmaps{};
    bool oversized{};
    bool clampedOversizedMip{};
};

MatDimensions matDimensions(
    const std::vector<RgbaImage>& cels,
    const std::int32_t requestedMipmaps,
    const bool allowOversizedMipChain)
{
    // The engine keeps 16 texinfos per material (retail overflows its
    // arrays beyond that; OpenJKDF2 drops the material).
    if ( cels.empty() || cels.size() > 16 )
    {
        throw std::invalid_argument("MAT: give 1 to 16 cel images");
    }
    const int w = cels.front().width;
    const int h = cels.front().height;
    const auto pow2 = [](const int v)
    {
        return v >= 8 && v <= kMaxMatDimension && std::has_single_bit(static_cast<unsigned>(v));
    };
    if ( !pow2(w) || !pow2(h) )
    {
        throw std::invalid_argument("MAT: width and height must be powers of two from 8 to 2048 (got "
            + std::to_string(w) + "x" + std::to_string(h) + ")");
    }
    for ( const RgbaImage& cel : cels )
    {
        if ( cel.width != w || cel.height != h )
        {
            throw std::invalid_argument("MAT: every cel must have the same size");
        }
        if ( cel.rgba.size() != static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4u )
        {
            throw std::invalid_argument("MAT: cel pixel data does not match its size");
        }
    }
    const int maxMips = std::bit_width(static_cast<unsigned>(std::min(w, h))) - 3; // smallest level 8 px
    int clampedMips = std::clamp(requestedMipmaps, 1, std::max(1, std::min(maxMips, 4)));
    const bool oversized = std::max(w, h) > kStd3DValidDimensionClamp;
    bool clampedOversized = false;
    if ( oversized && !allowOversizedMipChain && clampedMips > 1 )
    {
        clampedMips = 1;
        clampedOversized = true;
    }
    return { w, h, clampedMips, oversized, clampedOversized };
}

void fillUvDomainMetadata(IndexedMatReport& report, const MatDimensions& dims)
{
    report.oversizedDimension = dims.oversized;
    report.uvDomainWidth = std::min(dims.width, kStd3DValidDimensionClamp);
    report.uvDomainHeight = std::min(dims.height, kStd3DValidDimensionClamp);
    report.uvDomainAdvisory = matOversizedDimensionAdvisory(
        dims.width, dims.height, dims.mipmaps, dims.clampedOversizedMip);
}

std::vector<std::uint8_t> mapToPaletteSplit(
    std::vector<Rgbf> pixels, const int w, const int h,
    const PaletteMap& litMap, const PaletteMap& fbMap,
    const bool dither, double* errorSum,
    const std::span<const std::uint8_t> visible,
    const std::span<const std::uint8_t> fullbrightMask)
{
    std::vector<std::uint8_t> out(pixels.size());
    const std::vector<Rgbf> original = pixels;
    const auto isFb = [&](const std::size_t idx) noexcept
    {
        return !fullbrightMask.empty() && fullbrightMask[idx] != 0u;
    };
    for ( int y = 0; y < h; ++y )
    {
        for ( int x = 0; x < w; ++x )
        {
            const std::size_t i = static_cast<std::size_t>(y * w + x);
            if ( !visible.empty() && !visible[i] ) continue;
            Rgbf c = pixels[i];
            c.r = std::clamp(c.r, 0.0f, 255.0f);
            c.g = std::clamp(c.g, 0.0f, 255.0f);
            c.b = std::clamp(c.b, 0.0f, 255.0f);
            const bool fb = isFb(i);
            const PaletteMap& map = fb ? fbMap : litMap;
            const int index = map.nearest(c);
            out[i] = static_cast<std::uint8_t>(index);
            const CmpColor& p = map.colour(index);
            if ( errorSum )
            {
                *errorSum += (std::abs(original[i].r - p.r) + std::abs(original[i].g - p.g)
                    + std::abs(original[i].b - p.b)) / 3.0;
            }
            if ( !dither ) continue;
            const Rgbf e{ c.r - p.r, c.g - p.g, c.b - p.b };
            const auto spread = [&](const int dx, const int dy, const float f)
            {
                const int nx = x + dx;
                const int ny = y + dy;
                if ( nx < 0 || nx >= w || ny >= h ) return;
                const std::size_t ni = static_cast<std::size_t>(ny * w + nx);
                if ( isFb(ni) != fb ) return; // Never diffuse error across lit/fullbright boundary.
                Rgbf& q = pixels[ni];
                q.r += e.r * f;
                q.g += e.g * f;
                q.b += e.b * f;
            };
            spread(1, 0, 7.0f / 16.0f);
            spread(-1, 1, 3.0f / 16.0f);
            spread(0, 1, 5.0f / 16.0f);
            spread(1, 1, 1.0f / 16.0f);
        }
    }
    return out;
}

std::vector<std::uint8_t> halveFullbrightMask(const std::vector<std::uint8_t>& src, const int w, const int h)
{
    const int nw = w / 2;
    const int nh = h / 2;
    std::vector<std::uint8_t> out(static_cast<std::size_t>(nw) * static_cast<std::size_t>(nh), 0u);
    for ( int y = 0; y < nh; ++y )
    {
        for ( int x = 0; x < nw; ++x )
        {
            int fbCount = 0;
            for ( int dy = 0; dy < 2; ++dy )
            {
                for ( int dx = 0; dx < 2; ++dx )
                {
                    if ( src[static_cast<std::size_t>((y * 2 + dy) * w + x * 2 + dx)] != 0u )
                    {
                        ++fbCount;
                    }
                }
            }
            out[static_cast<std::size_t>(y * nw + x)] = fbCount >= 3 ? 1u : 0u;
        }
    }
    return out;
}

IndexedMatResult buildIndexedMatImpl(
    const std::vector<RgbaImage>& cels,
    const CmpPalette& palette,
    const PaletteMap& litMap,
    const PaletteMap& fbMap,
    const std::span<const std::vector<std::uint8_t>> celFullbrightMasks,
    const IndexedMatOptions& options)
{
    (void)palette;
    const MatDimensions dims = matDimensions(cels, options.mipmaps, options.allowOversizedMipChain);
    const int w = dims.width;
    const int h = dims.height;
    const int mips = dims.mipmaps;
    if ( !options.colorKey && options.guardEdges.any() )
    {
        throw std::invalid_argument("MAT: transparent guard edges require color keying");
    }

    IndexedMatResult result;
    std::string& out = result.bytes;
    // Header: "MAT ", version 0x32, texture type 2, cel and texture counts,
    // then the 56-byte colour info of an 8-bit indexed MAT (mode 0, bpp 8).
    out += "MAT ";
    putI32(out, 0x32);
    putI32(out, 2);
    putI32(out, static_cast<std::int32_t>(cels.size()));
    putI32(out, static_cast<std::int32_t>(cels.size()));
    putI32(out, 0);
    putI32(out, 8);
    for ( int i = 0; i < 12; ++i ) putI32(out, 0);

    std::vector<std::vector<std::uint8_t>> celData;
    std::array<bool, 256> used{};
    double errorSum = 0.0;
    std::size_t errorCount = 0;
    std::size_t transparentCount = 0;
    std::vector<int> solid;
    for ( std::size_t ci = 0; ci < cels.size(); ++ci )
    {
        const RgbaImage& cel = cels[ci];
        std::vector<Rgbf> level = toFloat(cel);
        std::vector<std::uint8_t> fbMask;
        if ( ci < celFullbrightMasks.size() && celFullbrightMasks[ci].size() == level.size() )
        {
            fbMask = celFullbrightMasks[ci];
        }
        std::vector<std::uint8_t> bytes;
        int lw = w;
        int lh = h;
        for ( int m = 0; m < mips; ++m )
        {
            std::vector<std::uint8_t> visible;
            if ( options.colorKey )
            {
                const RgbaImage smaller = m == 0 ? RgbaImage{} : resizeRgbaArea(cel, lw, lh, true);
                const auto& image = m == 0 ? cel : smaller;
                if ( m != 0 ) level = toFloat(image);
                visible.resize(level.size());
                const auto& edge = options.guardEdges;
                for ( int y = 0; y < lh; ++y )
                {
                    for ( int x = 0; x < lw; ++x )
                    {
                        const auto i = static_cast<std::size_t>(y * lw + x);
                        const bool guard = (edge.left && x == 0) || (edge.right && x == lw - 1) ||
                            (edge.top && y == 0) || (edge.bottom && y == lh - 1);
                        visible[i] = !guard && image.rgba[4 * i + 3] >= 128;
                    }
                }
            }
            if ( m == 0 )
            {
                Rgbf mean{};
                std::size_t count = 0;
                std::size_t fbCount = 0;
                for ( std::size_t i = 0; i < level.size(); ++i )
                {
                    if ( !visible.empty() && !visible[i] )
                    {
                        ++transparentCount;
                        continue;
                    }
                    mean.r += level[i].r;
                    mean.g += level[i].g;
                    mean.b += level[i].b;
                    if ( !fbMask.empty() && fbMask[i] != 0u ) ++fbCount;
                    ++count;
                }
                const auto n = static_cast<float>(count);
                const PaletteMap& solidMap = (count != 0 && fbCount == count) ? fbMap : litMap;
                solid.push_back(count ? solidMap.nearest({ mean.r / n, mean.g / n, mean.b / n }) : 0);
                errorCount += count;
            }
            const auto mapped = fbMask.empty()
                ? mapToPalette(level, lw, lh, litMap, options.dither, m == 0 ? &errorSum : nullptr, visible)
                : mapToPaletteSplit(level, lw, lh, litMap, fbMap, options.dither,
                    m == 0 ? &errorSum : nullptr, visible, fbMask);
            for ( const std::uint8_t index : mapped ) used[index] = true;
            bytes.insert(bytes.end(), mapped.begin(), mapped.end());
            if ( m + 1 < mips )
            {
                if ( !options.colorKey ) level = halve(level, lw, lh);
                if ( !fbMask.empty() ) fbMask = halveFullbrightMask(fbMask, lw, lh);
                lw /= 2;
                lh /= 2;
            }
        }
        celData.push_back(std::move(bytes));
    }
    for ( std::size_t c = 0; c < cels.size(); ++c )
    {
        putI32(out, 8);
        putI32(out, solid[c]);
        for ( int i = 0; i < 4; ++i ) putI32(out, 0x3F800000);
        putI32(out, 0);
        putI32(out, 0);
        putI32(out, static_cast<std::int32_t>(0xBFF78482u));
        putI32(out, static_cast<std::int32_t>(c));
    }
    for ( std::size_t c = 0; c < cels.size(); ++c )
    {
        putI32(out, w);
        putI32(out, h);
        putI32(out, options.colorKey ? 1 : 0);
        putI32(out, 0);
        putI32(out, 0);
        putI32(out, mips);
        out.append(reinterpret_cast<const char*>(celData[c].data()), celData[c].size());
    }
    result.report.width = w;
    result.report.height = h;
    result.report.mipmaps = mips;
    result.report.cels = static_cast<std::int32_t>(cels.size());
    result.report.coloursUsed = static_cast<std::int32_t>(std::count(used.begin(), used.end(), true));
    result.report.meanError = errorCount ? errorSum / static_cast<double>(errorCount) : 0.0;
    result.report.transparentTexels = transparentCount;
    fillUvDomainMetadata(result.report, dims);
    return result;
}

} // namespace

IndexedMatResult buildIndexedMat(const std::vector<RgbaImage>& cels, const CmpPalette& palette,
    const IndexedMatOptions& options)
{
    auto allowed = options.allowed;
    if ( options.colorKey ) allowed[0] = false;
    const PaletteMap map(palette, allowed);
    return buildIndexedMatImpl(cels, palette, map, map, {}, options);
}

IndexedMatResult buildIndexedMatSplitFullbright(
    const std::vector<RgbaImage>& cels,
    const CmpPalette& palette,
    const std::array<bool, 256>& targetFullbright,
    const std::span<const std::vector<std::uint8_t>> celFullbrightMasks,
    const IndexedMatOptions& options)
{
    auto baseAllowed = options.allowed;
    if ( options.colorKey ) baseAllowed[0] = false;
    std::array<bool, 256> litAllowed{};
    std::array<bool, 256> fbAllowed{};
    bool anyLit = false;
    bool anyFb = false;
    for ( std::size_t i = 0; i < 256; ++i )
    {
        if ( !baseAllowed[i] ) continue;
        if ( targetFullbright[i] )
        {
            fbAllowed[i] = true;
            anyFb = true;
        }
        else
        {
            litAllowed[i] = true;
            anyLit = true;
        }
    }
    const PaletteMap litMap(palette, anyLit ? litAllowed : baseAllowed);
    const PaletteMap fbMap(palette, anyFb ? fbAllowed : (anyLit ? litAllowed : baseAllowed));
    return buildIndexedMatImpl(cels, palette, litMap, fbMap, celFullbrightMasks, options);
}

Rgb565MatResult buildRgb565Mat(const std::vector<RgbaImage>& cels, const Rgb565MatOptions& options)
{
    const MatDimensions dims = matDimensions(cels, options.mipmaps, options.allowOversizedMipChain);
    const int width = dims.width;
    const int height = dims.height;
    const int mipmaps = dims.mipmaps;
    Rgb565MatResult result;
    std::string& out = result.bytes;
    std::size_t pixelsPerCel{};
    for ( int mip = 0; mip < mipmaps; ++mip )
    {
        pixelsPerCel += static_cast<std::size_t>(width >> mip) * static_cast<std::size_t>(height >> mip);
    }
    out.reserve(76u + cels.size() * (40u + 24u + 2u * pixelsPerCel));
    out += "MAT ";
    putI32(out, 0x32);
    putI32(out, 2);
    putI32(out, static_cast<std::int32_t>(cels.size()));
    putI32(out, static_cast<std::int32_t>(cels.size()));
    // ColorInfo: RGB, bpp, RGB widths, left shifts, right shifts, no alpha.
    for ( const std::int32_t word : { 1, 16, 5, 6, 5, 11, 5, 0, 3, 2, 3, 0, 0, 0 } )
    {
        putI32(out, word);
    }
    for ( std::size_t cel = 0; cel < cels.size(); ++cel )
    {
        putI32(out, 8); // texture, not a palette solid-colour cel
        putI32(out, 0); // no palette-derived solid-colour fallback
        for ( int i = 0; i < 4; ++i )
        {
            putI32(out, 0x3F800000);
        }
        putI32(out, 0);
        putI32(out, 0);
        putI32(out, static_cast<std::int32_t>(0xBFF78482u));
        putI32(out, static_cast<std::int32_t>(cel));
    }
    std::bitset<65536> used;
    double errorSum{};
    // Same full-range integer expansion used by the MAT decoder.
    const auto decode5 = [](const unsigned value) { return static_cast<int>((value * 255u + 15u) / 31u); };
    const auto decode6 = [](const unsigned value) { return static_cast<int>((value * 255u + 31u) / 63u); };
    const auto quantize = [](const float value, const unsigned maximum)
    {
        return static_cast<unsigned>(std::clamp(std::lround(value * maximum / 255.0f),
            0L, static_cast<long>(maximum)));
    };
    // A neutral grey stored with independent rounding can come out tinted: green has six bits to
    // red and blue's five, so grey 87 is stored (90, 85, 90). With neutralGreys, red and blue keep
    // their shared 5-bit value and green takes whichever of 2k and 2k + 1 decodes nearer to them.
    const auto neutralGreen = [&](const unsigned redBlue)
    {
        const unsigned low = std::min(2u * redBlue, 63u), high = std::min(2u * redBlue + 1u, 63u);
        const int target = decode5(redBlue);
        return std::abs(decode6(high) - target) < std::abs(decode6(low) - target) ? high : low;
    };
    std::bitset<256> tintedSeen;
    for ( const RgbaImage& cel : cels )
    {
        putI32(out, width);
        putI32(out, height);
        putI32(out, 0); // opaque
        putI32(out, 0);
        putI32(out, 0);
        putI32(out, mipmaps);
        std::vector<Rgbf> level = toFloat(cel);
        int levelWidth = width;
        int levelHeight = height;
        for ( int mip = 0; mip < mipmaps; ++mip )
        {
            for ( const Rgbf& pixel : level )
            {
                const unsigned red = quantize(pixel.r, 31);
                unsigned green = quantize(pixel.g, 63);
                const unsigned blue = quantize(pixel.b, 31);
                const bool grey = pixel.r == pixel.g && pixel.g == pixel.b;
                if ( grey && red == blue )
                {
                    const unsigned neutral = neutralGreen(red);
                    if ( options.neutralGreys )
                    {
                        green = neutral;
                    }
                    else if ( mip == 0 && green != neutral && std::abs(decode6(green) - decode5(red)) > 2 )
                    {
                        // Count each source grey once, by its 8-bit value when it has one.
                        const long value = std::lround(pixel.r);
                        if ( value >= 0 && value <= 255 && !tintedSeen.test(static_cast<std::size_t>(value)) )
                        {
                            tintedSeen.set(static_cast<std::size_t>(value));
                            if ( result.report.tintedGreyExample < 0 )
                            {
                                result.report.tintedGreyExample = static_cast<std::int32_t>(value);
                                result.report.tintedGreyOutput = { decode5(red), decode6(green), decode5(blue) };
                            }
                        }
                    }
                }
                const unsigned packed = (red << 11u) | (green << 5u) | blue;
                out.push_back(static_cast<char>(packed & 255u));
                out.push_back(static_cast<char>(packed >> 8u));
                used.set(packed);
                if ( mip == 0 )
                {
                    errorSum += (std::abs(pixel.r - static_cast<float>(decode5(red)))
                        + std::abs(pixel.g - static_cast<float>(decode6(green)))
                        + std::abs(pixel.b - static_cast<float>(decode5(blue)))) / 3.0;
                }
            }
            if ( mip + 1 < mipmaps )
            {
                level = halve(level, levelWidth, levelHeight);
                levelWidth /= 2;
                levelHeight /= 2;
            }
        }
    }
    result.report.width = width;
    result.report.height = height;
    result.report.mipmaps = mipmaps;
    result.report.cels = static_cast<std::int32_t>(cels.size());
    result.report.coloursUsed = static_cast<std::int32_t>(used.count());
    result.report.meanError = errorSum / static_cast<double>(cels.size()
        * static_cast<std::size_t>(width) * static_cast<std::size_t>(height));
    result.report.tintedGreys = static_cast<std::int32_t>(tintedSeen.count());
    fillUvDomainMetadata(result.report, dims);
    return result;
}

Argb1555MatResult buildArgb1555Mat(const std::vector<RgbaImage>& cels, const Argb1555MatOptions& options)
{
    const MatDimensions dims = matDimensions(cels, options.mipmaps, options.allowOversizedMipChain);
    const int width = dims.width;
    const int height = dims.height;
    const int mipmaps = dims.mipmaps;

    Argb1555MatResult result{};
    std::string& out = result.bytes;
    std::size_t pixelsPerCel{};
    for ( int mip = 0; mip < mipmaps; ++mip )
    {
        pixelsPerCel += static_cast<std::size_t>(width >> mip) * static_cast<std::size_t>(height >> mip);
    }
    out.reserve(76u + cels.size() * (40u + 24u + 2u * pixelsPerCel));
    out += "MAT ";
    putI32(out, 0x32);
    putI32(out, 2);
    putI32(out, static_cast<std::int32_t>(cels.size()));
    putI32(out, static_cast<std::int32_t>(cels.size()));
    // ColorInfo: RGBA (mode=2, non-zero is16bit), 16 bpp, R5 G5 B5 A1 (shifts 10, 5, 0, 15; shr 3, 3, 3, 7).
    for ( const std::int32_t word : { 2, 16, 5, 5, 5, 10, 5, 0, 3, 3, 3, 1, 15, 7 } )
    {
        putI32(out, word);
    }
    for ( std::size_t cel = 0u; cel < cels.size(); ++cel )
    {
        putI32(out, 8);
        putI32(out, 0);
        for ( int i = 0; i < 4; ++i )
        {
            putI32(out, 0x3F800000);
        }
        putI32(out, 0);
        putI32(out, 0);
        putI32(out, static_cast<std::int32_t>(0xBFF78482u));
        putI32(out, static_cast<std::int32_t>(cel));
    }

    std::bitset<65536> used{};
    double errorSum = 0.0;
    std::size_t visibleCount = 0u;
    std::size_t transparentCount = 0u;
    const auto decode5 = [](const unsigned value) noexcept
    {
        return static_cast<int>((value * 255u + 15u) / 31u);
    };
    const auto quantize5 = [](const std::uint8_t value) noexcept
    {
        return static_cast<unsigned>(std::clamp(std::lround(static_cast<float>(value) * 31.0f / 255.0f), 0L, 31L));
    };

    for ( const RgbaImage& cel : cels )
    {
        putI32(out, width);
        putI32(out, height);
        putI32(out, 1); // alpha_en & 1 -> ARGB1555 1-bit alpha cutout in OpenJKDF2
        putI32(out, 0);
        putI32(out, 0);
        putI32(out, mipmaps);

        int levelWidth = width;
        int levelHeight = height;
        for ( int mip = 0; mip < mipmaps; ++mip )
        {
            const RgbaImage scaled = (mip == 0)
                ? RgbaImage{}
                : resizeRgbaArea(cel, levelWidth, levelHeight, true);
            const RgbaImage& src = (mip == 0) ? cel : scaled;
            const auto& edge = options.guardEdges;

            for ( int y = 0; y < levelHeight; ++y )
            {
                for ( int x = 0; x < levelWidth; ++x )
                {
                    const std::size_t p = (static_cast<std::size_t>(y) * static_cast<std::size_t>(levelWidth)
                        + static_cast<std::size_t>(x)) * 4u;
                    const bool guard = (edge.left && x == 0) || (edge.right && x == levelWidth - 1)
                        || (edge.top && y == 0) || (edge.bottom && y == levelHeight - 1);
                    const bool opaque = !guard && src.rgba[p + 3u] >= options.alphaThreshold;
                    std::uint16_t packed = 0x0000u;
                    if ( opaque )
                    {
                        const unsigned r5 = quantize5(src.rgba[p + 0u]);
                        const unsigned g5 = quantize5(src.rgba[p + 1u]);
                        const unsigned b5 = quantize5(src.rgba[p + 2u]);
                        packed = static_cast<std::uint16_t>(0x8000u | (r5 << 10u) | (g5 << 5u) | b5);
                        if ( mip == 0 )
                        {
                            errorSum += (std::abs(static_cast<double>(src.rgba[p + 0u]) - static_cast<double>(decode5(r5)))
                                + std::abs(static_cast<double>(src.rgba[p + 1u]) - static_cast<double>(decode5(g5)))
                                + std::abs(static_cast<double>(src.rgba[p + 2u]) - static_cast<double>(decode5(b5)))) / 3.0;
                            ++visibleCount;
                        }
                    }
                    else if ( mip == 0 )
                    {
                        ++transparentCount;
                    }
                    out.push_back(static_cast<char>(packed & 0xFFu));
                    out.push_back(static_cast<char>((packed >> 8u) & 0xFFu));
                    used.set(packed);
                }
            }
            if ( mip + 1 < mipmaps )
            {
                levelWidth /= 2;
                levelHeight /= 2;
            }
        }
    }

    result.report.width = width;
    result.report.height = height;
    result.report.mipmaps = mipmaps;
    result.report.cels = static_cast<std::int32_t>(cels.size());
    result.report.coloursUsed = static_cast<std::int32_t>(used.count());
    result.report.meanError = visibleCount > 0u ? (errorSum / static_cast<double>(visibleCount)) : 0.0;
    result.report.transparentTexels = transparentCount;
    fillUvDomainMetadata(result.report, dims);
    return result;
}

std::string matOversizedDimensionAdvisory(
    const std::int32_t width,
    const std::int32_t height,
    const std::int32_t storedMipmaps,
    const bool clampedToSingleMip)
{
    if ( std::max(width, height) <= kStd3DValidDimensionClamp )
    {
        return {};
    }
    const std::string dimsStr = std::to_string(width) + "x" + std::to_string(height);
    if ( clampedToSingleMip || storedMipmaps <= 1 )
    {
        return "Oversized MAT (" + dimsStr + "): OpenJKDF2 std3D_GetValidDimension clamps 3DO UV normalization to "
            "256 units; stored 1 mip level so UV scaling stays stable across distance transitions (author UVs in a "
            "256-unit domain).";
    }
    return "Oversized MAT (" + dimsStr + ") with " + std::to_string(storedMipmaps)
        + " stored mip levels: OpenJKDF2 std3D_GetValidDimension clamps 3DO UV normalization to min(dim, 256) >> mip, "
          "which shifts UV mapping across mip switches. Prefer 1 stored mip and a 256-unit UV domain.";
}

namespace
{

struct AreaTap
{
    std::size_t source{};
    double weight{};
};

// For each of `to` output pixels, the source pixels its span
// [i * from / to, (i + 1) * from / to) covers and their share of it.
std::vector<std::vector<AreaTap>> areaTaps(const std::int32_t from, const std::int32_t to)
{
    std::vector<std::vector<AreaTap>> taps(static_cast<std::size_t>(to));
    const double step = static_cast<double>(from) / static_cast<double>(to);
    for ( std::int32_t i = 0; i < to; ++i )
    {
        const double start = static_cast<double>(i) * step;
        const double end = i + 1 == to ? static_cast<double>(from) : static_cast<double>(i + 1) * step;
        const auto first = static_cast<std::int32_t>(std::floor(start));
        const auto last = std::min(from, static_cast<std::int32_t>(std::ceil(end)));
        for ( std::int32_t s = first; s < last; ++s )
        {
            const double covered = std::min(end, s + 1.0) - std::max(start, static_cast<double>(s));
            if ( covered > 0.0 )
            {
                taps[static_cast<std::size_t>(i)].push_back({ static_cast<std::size_t>(s), covered / (end - start) });
            }
        }
    }
    return taps;
}

} // namespace

RgbaImage resizeRgbaArea(const RgbaImage& image, const std::int32_t width, const std::int32_t height)
{
    return resizeRgbaArea(image, width, height, false);
}

RgbaImage resizeRgbaArea(const RgbaImage& image, const std::int32_t width, const std::int32_t height,
    const bool alphaWeighted)
{
    if ( image.width < 1 || image.height < 1
        || image.rgba.size() != static_cast<std::size_t>(image.width) * static_cast<std::size_t>(image.height) * 4u )
    {
        throw std::invalid_argument("resize: the source image is empty or its pixel data does not match its size");
    }
    if ( width < 1 || height < 1 || width > kMaxResizeDimension || height > kMaxResizeDimension )
    {
        throw std::invalid_argument("resize: the size must be 1 to " + std::to_string(kMaxResizeDimension)
            + " pixels each way");
    }
    const auto across = areaTaps(image.width, width);
    const auto down = areaTaps(image.height, height);
    const std::size_t sourceWidth = static_cast<std::size_t>(image.width);
    const std::size_t outWidth = static_cast<std::size_t>(width);
    // Columns first, for every source row; then rows.
    std::vector<double> narrow(static_cast<std::size_t>(image.height) * outWidth * 4u, 0.0);
    for ( std::size_t y = 0; y < static_cast<std::size_t>(image.height); ++y )
    {
        const std::uint8_t* row = image.rgba.data() + y * sourceWidth * 4u;
        double* out = narrow.data() + y * outWidth * 4u;
        for ( std::size_t x = 0; x < outWidth; ++x )
        {
            for ( const AreaTap& tap : across[x] )
            {
                for ( std::size_t c = 0; c < 4; ++c )
                {
                    const auto weight = alphaWeighted && c < 3 ? tap.weight * row[tap.source * 4u + 3] : tap.weight;
                    out[x * 4u + c] += weight * row[tap.source * 4u + c];
                }
            }
        }
    }
    RgbaImage result{};
    result.width = width;
    result.height = height;
    result.rgba.resize(outWidth * static_cast<std::size_t>(height) * 4u);
    std::vector<double> sum(outWidth * 4u);
    for ( std::size_t y = 0; y < static_cast<std::size_t>(height); ++y )
    {
        std::fill(sum.begin(), sum.end(), 0.0);
        for ( const AreaTap& tap : down[y] )
        {
            const double* row = narrow.data() + tap.source * outWidth * 4u;
            for ( std::size_t i = 0; i < sum.size(); ++i )
            {
                sum[i] += tap.weight * row[i];
            }
        }
        std::uint8_t* out = result.rgba.data() + y * outWidth * 4u;
        for ( std::size_t i = 0; i < sum.size(); ++i )
        {
            const double alpha = sum[(i / 4u) * 4u + 3u];
            const double value = alphaWeighted && i % 4u != 3 && alpha > 0.0 ? sum[i] / alpha : sum[i];
            out[i] = static_cast<std::uint8_t>(std::clamp(std::lround(value), 0L, 255L));
        }
    }
    return result;
}

void paintGlows(RgbaImage& image, const std::span<const GlowSpot> glows, const std::span<const FillRect> fills, const bool wrap)
{
    if ( image.width <= 0 || image.height <= 0
        || image.rgba.size() != static_cast<std::size_t>(image.width) * static_cast<std::size_t>(image.height) * 4u )
    {
        throw std::invalid_argument("paintGlows needs a consistent RGBA image");
    }
    for ( const auto& g : glows )
    {
        if ( !std::isfinite(g.centerU) || !std::isfinite(g.centerV) || !std::isfinite(g.radiusU) || !std::isfinite(g.radiusV)
            || !(g.radiusU > 0.0) || !(g.radiusV > 0.0) || !std::isfinite(g.strength) || g.strength < 0.0 || g.strength > 1.0 )
        {
            throw std::invalid_argument("a glow needs finite values, positive radii and a strength from 0 to 1");
        }
    }
    for ( const auto& f : fills )
    {
        if ( !std::isfinite(f.minU) || !std::isfinite(f.minV) || !std::isfinite(f.maxU) || !std::isfinite(f.maxV) )
        {
            throw std::invalid_argument("a fill needs finite values");
        }
    }
    const int w = image.width;
    const int h = image.height;
    const int shifts = wrap ? 1 : 0;
    for ( int y = 0; y < h; ++y )
    {
        for ( int x = 0; x < w; ++x )
        {
            const double px = x + 0.5;
            const double py = y + 0.5;
            std::uint8_t* texel = image.rgba.data() + (static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x)) * 4u;
            double best = 0.0;
            const GlowSpot* winner = nullptr;
            for ( const auto& g : glows )
            {
                for ( int sy = -shifts; sy <= shifts; ++sy )
                {
                    for ( int sx = -shifts; sx <= shifts; ++sx )
                    {
                        const double du = (px - g.centerU - sx * w) / g.radiusU;
                        const double dv = (py - g.centerV - sy * h) / g.radiusV;
                        const double d2 = du * du + dv * dv;
                        if ( d2 >= 1.0 )
                        {
                            continue;
                        }
                        const double k = g.strength * (1.0 - d2) * (1.0 - d2);
                        if ( k > best )
                        {
                            best = k;
                            winner = &g;
                        }
                    }
                }
            }
            if ( winner )
            {
                for ( int c = 0; c < 3; ++c )
                {
                    const double base = texel[c] / 255.0;
                    const double add = best * winner->rgb[static_cast<std::size_t>(c)] / 255.0;
                    texel[c] = static_cast<std::uint8_t>(std::lround(std::clamp(1.0 - (1.0 - base) * (1.0 - add), 0.0, 1.0) * 255.0));
                }
            }
            for ( const auto& f : fills )
            {
                bool inside = false;
                for ( int sy = -shifts; sy <= shifts && !inside; ++sy )
                {
                    for ( int sx = -shifts; sx <= shifts && !inside; ++sx )
                    {
                        const double u = px - sx * w;
                        const double v = py - sy * h;
                        inside = u >= f.minU && u < f.maxU && v >= f.minV && v < f.maxV;
                    }
                }
                if ( inside )
                {
                    texel[0] = f.rgb[0];
                    texel[1] = f.rgb[1];
                    texel[2] = f.rgb[2];
                }
            }
        }
    }
}

} // namespace sed::assets
