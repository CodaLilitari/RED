#include "sed/assets/mat_palette_check.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

namespace sed::assets
{

namespace
{

constexpr int kChannelMismatchThreshold = 2;

bool isIndexed8BitMat(const MatFile& mat) noexcept
{
    if (mat.isTrueColor() || mat.bitsPerPixel() != 8u || mat.celCount() <= 0)
    {
        return false;
    }
    const sed::ColorMode mode = mat.colorInfo().mode;
    return mode == sed::ColorMode::Indexed || mode == sed::ColorMode::IndexedCols;
}

bool wasDecodedWithGrayscaleIdentity(const MatFile& mat) noexcept
{
    for (const MatFile::Cel& cel : mat.cels())
    {
        if (cel.solidColor.r != cel.solidColorIndex
            || cel.solidColor.g != cel.solidColorIndex
            || cel.solidColor.b != cel.solidColorIndex)
        {
            return false;
        }
        for (const MatFile::MipMap& mip : cel.mipmaps)
        {
            const std::size_t bpp = mip.bytesPerPixel();
            const std::size_t n = mip.pixels.size() / bpp;
            for (std::size_t i = 0; i < n; ++i)
            {
                const std::uint8_t r = mip.pixels[i * bpp + 0];
                const std::uint8_t g = mip.pixels[i * bpp + 1];
                const std::uint8_t b = mip.pixels[i * bpp + 2];
                if (r != g || g != b)
                {
                    return false;
                }
            }
        }
    }
    return true;
}

bool solidColorsMatchPalette(const MatFile& mat, const CmpPalette& pal) noexcept
{
    for (const MatFile::Cel& cel : mat.cels())
    {
        const CmpColor expected = pal[cel.solidColorIndex];
        if (cel.solidColor.r != expected.r
            || cel.solidColor.g != expected.g
            || cel.solidColor.b != expected.b)
        {
            return false;
        }
    }
    return true;
}

std::uint8_t recoverIndexFromDecodedPixel(
    const CmpPalette& decodePal,
    const std::uint8_t r,
    const std::uint8_t g,
    const std::uint8_t b,
    const bool keyed,
    const std::uint8_t alpha) noexcept
{
    if (keyed && alpha == 0u)
    {
        return 0u;
    }
    const std::size_t startIdx = keyed ? 1u : 0u;
    for (std::size_t idx = startIdx; idx < 256u; ++idx)
    {
        const CmpColor c = decodePal[idx];
        if (c.r == r && c.g == g && c.b == b)
        {
            return static_cast<std::uint8_t>(idx);
        }
    }
    if (!keyed && decodePal[0].r == r && decodePal[0].g == g && decodePal[0].b == b)
    {
        return 0u;
    }
    return nearestCmpColor(decodePal, static_cast<double>(r), static_cast<double>(g), static_cast<double>(b));
}

struct RecoveredMip
{
    std::int32_t width{};
    std::int32_t height{};
    std::vector<std::uint8_t> indices{};
};

struct RecoveredCel
{
    std::int32_t width{};
    std::int32_t height{};
    std::uint8_t solidColorIndex{};
    std::vector<RecoveredMip> mips{};
};

bool recoverAllIndexedCels(
    const MatFile& mat,
    const CmpPalette* preferredDecodePalette,
    const CmpPalette* secondaryDecodePalette,
    std::vector<RecoveredCel>& outCels,
    bool& outKeyed)
{
    outCels.clear();
    outKeyed = !mat.isColor() && (mat.hasColorKey() || mat.colorInfo().alphaBPP != 0u);

    if (mat.isColor())
    {
        outCels.reserve(mat.cels().size());
        for (const MatFile::Cel& cel : mat.cels())
        {
            RecoveredCel rc{};
            rc.width = cel.width > 0 ? cel.width : 8;
            rc.height = cel.height > 0 ? cel.height : 8;
            rc.solidColorIndex = cel.solidColorIndex;
            RecoveredMip rm{};
            rm.width = rc.width;
            rm.height = rc.height;
            rm.indices.assign(
                static_cast<std::size_t>(rm.width) * static_cast<std::size_t>(rm.height),
                cel.solidColorIndex);
            rc.mips.push_back(std::move(rm));
            outCels.push_back(std::move(rc));
        }
        return true;
    }

    const bool grayscaleIdentity = wasDecodedWithGrayscaleIdentity(mat);
    const CmpPalette* activeDecodePal = nullptr;
    if (!grayscaleIdentity)
    {
        if (preferredDecodePalette != nullptr && solidColorsMatchPalette(mat, *preferredDecodePalette))
        {
            activeDecodePal = preferredDecodePalette;
        }
        else if (secondaryDecodePalette != nullptr && solidColorsMatchPalette(mat, *secondaryDecodePalette))
        {
            activeDecodePal = secondaryDecodePalette;
        }
        else if (preferredDecodePalette != nullptr)
        {
            activeDecodePal = preferredDecodePalette;
        }
    }

    outCels.reserve(mat.cels().size());
    for (const MatFile::Cel& cel : mat.cels())
    {
        if (cel.mipmaps.empty())
        {
            return false;
        }
        RecoveredCel rc{};
        rc.width = cel.width;
        rc.height = cel.height;
        rc.solidColorIndex = cel.solidColorIndex;
        rc.mips.reserve(cel.mipmaps.size());

        for (const MatFile::MipMap& mip : cel.mipmaps)
        {
            if (mip.width <= 0 || mip.height <= 0)
            {
                return false;
            }
            const std::size_t bpp = mip.bytesPerPixel();
            const std::size_t pixelCount =
                static_cast<std::size_t>(mip.width) * static_cast<std::size_t>(mip.height);
            if (mip.pixels.size() < pixelCount * bpp)
            {
                return false;
            }

            RecoveredMip rm{};
            rm.width = mip.width;
            rm.height = mip.height;
            rm.indices.resize(pixelCount);

            for (std::size_t p = 0; p < pixelCount; ++p)
            {
                const std::uint8_t r = mip.pixels[p * bpp + 0];
                const std::uint8_t g = mip.pixels[p * bpp + 1];
                const std::uint8_t b = mip.pixels[p * bpp + 2];
                const std::uint8_t a = (bpp == 4u) ? mip.pixels[p * bpp + 3] : 255u;

                if (grayscaleIdentity)
                {
                    rm.indices[p] = (outKeyed && bpp == 4u && a == 0u) ? 0u : r;
                }
                else if (activeDecodePal != nullptr)
                {
                    rm.indices[p] = recoverIndexFromDecodedPixel(*activeDecodePal, r, g, b, outKeyed, a);
                }
                else
                {
                    rm.indices[p] = r;
                }
            }
            rc.mips.push_back(std::move(rm));
        }
        outCels.push_back(std::move(rc));
    }
    return true;
}

MatPaletteMismatchReport computeMismatchFromMip0Indices(
    const std::span<const std::vector<std::uint8_t>> celMip0Indices,
    const bool keyed,
    const CmpFile& nativeCmp,
    const CmpFile& levelCmp) noexcept
{
    MatPaletteMismatchReport report{};
    report.isIndexed = true;

    std::array<bool, 256> used{};
    std::size_t mismatchedPixels = 0;
    double rgbDistSum = 0.0;

    for (const auto& indices : celMip0Indices)
    {
        for (const std::uint8_t idx : indices)
        {
            ++report.totalTexelCount;
            used[idx] = true;
            if (keyed && idx == 0u)
            {
                report.usesTransparencyKey = true;
                continue; // Pre-colormap transparent key 0 is discarded identically under both CMPs.
            }

            ++report.evaluatedTexelCount;
            const CmpColor cn = nativeCmp.palette[idx];
            const CmpColor cl = levelCmp.palette[idx];
            const int dr = std::abs(static_cast<int>(cn.r) - static_cast<int>(cl.r));
            const int dg = std::abs(static_cast<int>(cn.g) - static_cast<int>(cl.g));
            const int db = std::abs(static_cast<int>(cn.b) - static_cast<int>(cl.b));
            const int maxDiff = std::max({ dr, dg, db });

            if (maxDiff > report.maxChannelDiff)
            {
                report.maxChannelDiff = maxDiff;
            }
            if (maxDiff > kChannelMismatchThreshold)
            {
                ++mismatchedPixels;
            }
            rgbDistSum += std::sqrt(static_cast<double>(dr * dr + dg * dg + db * db));
        }
    }

    report.usedIndexCount = static_cast<std::size_t>(std::count(used.begin(), used.end(), true));
    if (report.evaluatedTexelCount > 0)
    {
        report.mismatchedPixelFraction =
            static_cast<double>(mismatchedPixels) / static_cast<double>(report.evaluatedTexelCount);
        report.meanRgbDistance =
            rgbDistSum / static_cast<double>(report.evaluatedTexelCount);
    }

    report.mismatchWarning =
        (report.meanRgbDistance > 8.0)
        || (report.mismatchedPixelFraction > 0.05 && report.maxChannelDiff > 24);
    return report;
}

void writeI32LE(std::vector<std::byte>& out, std::size_t& cursor, const std::int32_t v) noexcept
{
    const auto u = static_cast<std::uint32_t>(v);
    out[cursor + 0] = static_cast<std::byte>(u & 0xFFu);
    out[cursor + 1] = static_cast<std::byte>((u >> 8) & 0xFFu);
    out[cursor + 2] = static_cast<std::byte>((u >> 16) & 0xFFu);
    out[cursor + 3] = static_cast<std::byte>((u >> 24) & 0xFFu);
    cursor += 4u;
}

void writeU16LE(std::vector<std::byte>& out, std::size_t& cursor, const std::uint16_t v) noexcept
{
    out[cursor + 0] = static_cast<std::byte>(v & 0xFFu);
    out[cursor + 1] = static_cast<std::byte>((v >> 8) & 0xFFu);
    cursor += 2u;
}

unsigned quantizeBits(const std::uint8_t v8, const unsigned maxVal) noexcept
{
    return static_cast<unsigned>(
        std::clamp(std::lround(static_cast<double>(v8) * static_cast<double>(maxVal) / 255.0),
            0L, static_cast<long>(maxVal)));
}

std::uint16_t packRgb565NeutralAware(const CmpColor c) noexcept
{
    const unsigned r5 = quantizeBits(c.r, 31u);
    unsigned g6 = quantizeBits(c.g, 63u);
    const unsigned b5 = quantizeBits(c.b, 31u);
    if (c.r == c.g && c.g == c.b && r5 == b5)
    {
        const auto dec5 = [](const unsigned v) { return static_cast<int>((v * 255u + 15u) / 31u); };
        const auto dec6 = [](const unsigned v) { return static_cast<int>((v * 255u + 31u) / 63u); };
        const unsigned lo = std::min(2u * r5, 63u);
        const unsigned hi = std::min(2u * r5 + 1u, 63u);
        const int target = dec5(r5);
        g6 = (std::abs(dec6(hi) - target) < std::abs(dec6(lo) - target)) ? hi : lo;
    }
    return static_cast<std::uint16_t>((r5 << 11u) | (g6 << 5u) | b5);
}

std::uint16_t packArgb1555(const CmpColor c, const bool opaque) noexcept
{
    if (!opaque)
    {
        return 0x0000u;
    }
    const unsigned r5 = quantizeBits(c.r, 31u);
    const unsigned g5 = quantizeBits(c.g, 31u);
    const unsigned b5 = quantizeBits(c.b, 31u);
    return static_cast<std::uint16_t>(0x8000u | (r5 << 10u) | (g5 << 5u) | b5);
}

} // namespace

MatPaletteMismatchReport assessIndexedMatPaletteMismatch(
    const MatFile& mat,
    const CmpFile& nativeCmp,
    const CmpFile& levelCmp)
{
    if (!isIndexed8BitMat(mat))
    {
        return {};
    }

    std::vector<RecoveredCel> cels;
    bool keyed = false;
    if (!recoverAllIndexedCels(mat, &nativeCmp.palette, &levelCmp.palette, cels, keyed) || cels.empty())
    {
        return {};
    }

    std::vector<std::vector<std::uint8_t>> mip0List;
    mip0List.reserve(cels.size());
    for (const RecoveredCel& cel : cels)
    {
        if (!cel.mips.empty())
        {
            if (mat.isColor())
            {
                mip0List.push_back({ cel.solidColorIndex });
            }
            else
            {
                mip0List.push_back(cel.mips.front().indices);
            }
        }
    }
    return computeMismatchFromMip0Indices(mip0List, keyed, nativeCmp, levelCmp);
}

MatPaletteMismatchReport assessIndexedMatPaletteMismatch(
    const std::span<const std::byte> matBytes,
    const CmpFile& nativeCmp,
    const CmpFile& levelCmp)
{
    try
    {
        const MatFile parsed = MatFile::parse(std::vector<std::byte>(matBytes.begin(), matBytes.end()), nullptr);
        if (!isIndexed8BitMat(parsed))
        {
            return {};
        }
        if (parsed.isColor())
        {
            return assessIndexedMatPaletteMismatch(parsed, nativeCmp, levelCmp);
        }
        const auto mip0 = matCelMip0Indices(matBytes);
        const bool keyed = parsed.hasColorKey() || parsed.colorInfo().alphaBPP != 0u;
        return computeMismatchFromMip0Indices(mip0, keyed, nativeCmp, levelCmp);
    }
    catch (...)
    {
        return {};
    }
}

double indexedMatFullbrightShare(const MatFile& mat, const CmpFile& cmp)
{
    if (!isIndexed8BitMat(mat))
    {
        return -1.0;
    }
    std::vector<RecoveredCel> cels;
    bool keyed = false;
    if (!recoverAllIndexedCels(mat, &cmp.palette, nullptr, cels, keyed) || cels.empty())
    {
        return -1.0;
    }
    const std::array<bool, 256> bright = cmpFullbrightIndices(cmp);
    std::size_t total = 0;
    std::size_t lit = 0;
    for (const RecoveredCel& cel : cels)
    {
        if (cel.mips.empty())
        {
            continue;
        }
        for (const std::uint8_t idx : cel.mips.front().indices)
        {
            ++total;
            lit += bright[idx] ? 1u : 0u;
        }
    }
    return total == 0 ? -1.0 : static_cast<double>(lit) / static_cast<double>(total);
}

Result<std::vector<std::byte>> convertIndexedMatToRgb565Bytes(
    const MatFile& mat,
    const CmpFile& chosenCmp,
    const bool preserveTransparencyKey)
{
    return convertIndexedMatToRgb565Bytes(mat, chosenCmp, preserveTransparencyKey, MatTint{});
}

Result<std::vector<std::byte>> convertIndexedMatToRgb565Bytes(
    const MatFile& mat,
    const CmpFile& chosenCmp,
    const bool preserveTransparencyKey,
    const MatTint& tint)
{
    for (const double channel : { tint.r, tint.g, tint.b })
    {
        if (!std::isfinite(channel) || channel < 0.0 || channel > 1.0)
        {
            return Result<std::vector<std::byte>>::failure("tint channels must be finite and lie in [0, 1]");
        }
    }
    const auto scale = [](const std::uint8_t value, const double factor)
    {
        return static_cast<std::uint8_t>(std::min(255L, std::lround(static_cast<double>(value) * factor)));
    };
    CmpPalette palette = chosenCmp.palette;
    for (CmpColor& colour : palette)
    {
        colour = { scale(colour.r, tint.r), scale(colour.g, tint.g), scale(colour.b, tint.b) };
    }

    if (!isIndexed8BitMat(mat))
    {
        return Result<std::vector<std::byte>>::failure(
            "convertIndexedMatToRgb565 requires an 8-bit indexed MatFile");
    }

    std::vector<RecoveredCel> cels;
    bool keyed = false;
    if (!recoverAllIndexedCels(mat, &chosenCmp.palette, nullptr, cels, keyed) || cels.empty())
    {
        return Result<std::vector<std::byte>>::failure(
            "failed to extract indexed cel/mipmap data from MatFile");
    }

    // The engine keys index 0 of an indexed texture from that texture's own flag
    // (rdMaterial's alpha_en); the ColorInfo alpha width of an indexed MAT is a stale
    // header word in shipped MotS assets and does not make the texture transparent.
    const bool engineKeyed = mat.hasColorKey();
    bool anyKeyZeroUsed = false;
    if (engineKeyed && preserveTransparencyKey)
    {
        for (const RecoveredCel& cel : cels)
        {
            for (const RecoveredMip& mip : cel.mips)
            {
                if (std::find(mip.indices.begin(), mip.indices.end(), std::uint8_t{ 0 }) != mip.indices.end())
                {
                    anyKeyZeroUsed = true;
                    break;
                }
            }
            if (anyKeyZeroUsed)
            {
                break;
            }
        }
    }

    const bool useArgb1555 = preserveTransparencyKey && engineKeyed && anyKeyZeroUsed;

    std::size_t totalPixels = 0;
    for (const RecoveredCel& cel : cels)
    {
        for (const RecoveredMip& mip : cel.mips)
        {
            totalPixels += mip.indices.size();
        }
    }

    const std::size_t exactBytes = 76u + cels.size() * (40u + 24u) + totalPixels * 2u;
    std::vector<std::byte> out(exactBytes);
    std::size_t cursor = 0;

    // 76-byte MAT v0x32 header
    out[cursor++] = static_cast<std::byte>('M');
    out[cursor++] = static_cast<std::byte>('A');
    out[cursor++] = static_cast<std::byte>('T');
    out[cursor++] = static_cast<std::byte>(' ');
    writeI32LE(out, cursor, 0x32);
    writeI32LE(out, cursor, 2); // texture MAT
    writeI32LE(out, cursor, static_cast<std::int32_t>(cels.size()));
    writeI32LE(out, cursor, static_cast<std::int32_t>(cels.size()));

    if (useArgb1555)
    {
        // ColorInfo: RGBA (2), 16 bpp, R5 G5 B5 A1 (shifts 10, 5, 0, 15; shr 3, 3, 3, 7)
        for (const std::int32_t w : { 2, 16, 5, 5, 5, 10, 5, 0, 3, 3, 3, 1, 15, 7 })
        {
            writeI32LE(out, cursor, w);
        }
    }
    else
    {
        // ColorInfo: RGB (1), 16 bpp, R5 G6 B5 (shifts 11, 5, 0; shr 3, 2, 3; no alpha), matching mat_write.hpp
        for (const std::int32_t w : { 1, 16, 5, 6, 5, 11, 5, 0, 3, 2, 3, 0, 0, 0 })
        {
            writeI32LE(out, cursor, w);
        }
    }

    // 40-byte MatTextureHeaderRaw per cel
    for (std::size_t c = 0; c < cels.size(); ++c)
    {
        writeI32LE(out, cursor, 8);
        writeI32LE(out, cursor, 0);
        for (int i = 0; i < 4; ++i)
        {
            writeI32LE(out, cursor, 0x3F800000);
        }
        writeI32LE(out, cursor, 0);
        writeI32LE(out, cursor, 0);
        writeI32LE(out, cursor, static_cast<std::int32_t>(0xBFF78482u));
        writeI32LE(out, cursor, static_cast<std::int32_t>(c));
    }

    // 24-byte MatTextureDataRaw + 16-bit LE pixel words for every cel and mip level
    for (const RecoveredCel& cel : cels)
    {
        writeI32LE(out, cursor, cel.width);
        writeI32LE(out, cursor, cel.height);
        writeI32LE(out, cursor, useArgb1555 ? 1 : 0);
        writeI32LE(out, cursor, 0);
        writeI32LE(out, cursor, 0);
        writeI32LE(out, cursor, static_cast<std::int32_t>(cel.mips.size()));

        for (const RecoveredMip& mip : cel.mips)
        {
            for (const std::uint8_t idx : mip.indices)
            {
                const CmpColor color = palette[idx];
                const std::uint16_t packed = useArgb1555
                    ? packArgb1555(color, idx != 0u)
                    : packRgb565NeutralAware(color);
                writeU16LE(out, cursor, packed);
            }
        }
    }

    return Result<std::vector<std::byte>>::success(std::move(out));
}

Result<MatFile> convertIndexedMatToRgb565(
    const MatFile& mat,
    const CmpFile& chosenCmp,
    const bool preserveTransparencyKey)
{
    auto bytesResult = convertIndexedMatToRgb565Bytes(mat, chosenCmp, preserveTransparencyKey);
    if (!bytesResult)
    {
        return Result<MatFile>::failure(bytesResult.error());
    }
    try
    {
        MatFile converted = MatFile::parse(std::move(*bytesResult), nullptr);
        return Result<MatFile>::success(std::move(converted));
    }
    catch (const std::exception& ex)
    {
        return Result<MatFile>::failure(ex.what());
    }
}

} // namespace sed::assets
