#include "sed/assets/mat_palette_check.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

#include "sed/assets/mat_write.hpp"

namespace
{

int g_failures = 0;

void check(const bool condition, const std::string& message)
{
    if (!condition)
    {
        ++g_failures;
        std::cerr << "FAIL: " << message << '\n';
    }
}

void putI32(std::vector<std::byte>& out, const std::int32_t v)
{
    const auto u = static_cast<std::uint32_t>(v);
    for (int s = 0; s < 32; s += 8)
    {
        out.push_back(static_cast<std::byte>((u >> s) & 0xFFu));
    }
}

// Build a synthetic 2-cel, 3-mipmap 8-bit indexed MAT directly from exact palette indices.
std::vector<std::byte> makeExactIndexedMat(
    const int width,
    const int height,
    const int mips,
    const bool colorKey,
    const std::vector<std::vector<std::uint8_t>>& celMip0Indices)
{
    std::vector<std::byte> out;
    out.push_back(static_cast<std::byte>('M'));
    out.push_back(static_cast<std::byte>('A'));
    out.push_back(static_cast<std::byte>('T'));
    out.push_back(static_cast<std::byte>(' '));
    putI32(out, 0x32);
    putI32(out, 2);
    putI32(out, static_cast<std::int32_t>(celMip0Indices.size()));
    putI32(out, static_cast<std::int32_t>(celMip0Indices.size()));
    putI32(out, 0); // Indexed
    putI32(out, 8); // 8 bpp
    for (int i = 0; i < 12; ++i)
    {
        putI32(out, 0);
    }
    for (std::size_t c = 0; c < celMip0Indices.size(); ++c)
    {
        putI32(out, 8);
        putI32(out, static_cast<std::int32_t>(celMip0Indices[c].empty() ? 0 : celMip0Indices[c][0]));
        for (int i = 0; i < 4; ++i)
        {
            putI32(out, 0x3F800000);
        }
        putI32(out, 0);
        putI32(out, 0);
        putI32(out, static_cast<std::int32_t>(0xBFF78482u));
        putI32(out, static_cast<std::int32_t>(c));
    }
    for (std::size_t c = 0; c < celMip0Indices.size(); ++c)
    {
        putI32(out, width);
        putI32(out, height);
        putI32(out, colorKey ? 1 : 0);
        putI32(out, 0);
        putI32(out, 0);
        putI32(out, mips);
        int mw = width;
        int mh = height;
        for (int m = 0; m < mips; ++m)
        {
            const std::size_t count = static_cast<std::size_t>(mw) * static_cast<std::size_t>(mh);
            for (std::size_t i = 0; i < count; ++i)
            {
                const std::uint8_t idx = (m == 0)
                    ? celMip0Indices[c][i]
                    : celMip0Indices[c][(i * (1u << m)) % celMip0Indices[c].size()];
                out.push_back(static_cast<std::byte>(idx));
            }
            mw = std::max(1, mw / 2);
            mh = std::max(1, mh / 2);
        }
    }
    return out;
}

sed::assets::CmpFile makeStockStyleCmp(const sed::assets::CmpColor customSlot200, const sed::assets::CmpColor customSlot201)
{
    sed::assets::CmpFile cmp{};
    for (std::size_t i = 0; i < 256; ++i)
    {
        const auto v = static_cast<std::uint8_t>((i * 3u) & 0xFFu);
        cmp.palette[i] = { v, v, v };
    }
    // Stock JK palettes share slots 0..191 and customize slots 192..254!
    cmp.palette[10] = { 96, 100, 104 }; // shared stone grey
    cmp.palette[200] = customSlot200;
    cmp.palette[201] = customSlot201;
    return cmp;
}

void testPaletteMismatchDetection()
{
    // Native CMP (e.g. 01nar.cmp): slot 200 is warm amber {248, 168, 16}, slot 201 is teal {24, 180, 196}
    // Level CMP (e.g. dflt.cmp / 06baron.cmp): slots 200..201 are hot magenta {255, 0, 255}!
    const sed::assets::CmpFile nativeCmp = makeStockStyleCmp({ 248, 168, 16 }, { 24, 180, 196 });
    const sed::assets::CmpFile levelCmp = makeStockStyleCmp({ 255, 0, 255 }, { 255, 0, 255 });

    // Texture A: uses ONLY shared slot 10 (64 pixels) -> zero palette mismatch!
    {
        const std::vector<std::uint8_t> sharedIndices(64u, 10u);
        const auto raw = makeExactIndexedMat(8, 8, 2, false, { sharedIndices });
        const sed::assets::MatFile mat = sed::assets::MatFile::parse(raw);

        const auto report = sed::assets::assessIndexedMatPaletteMismatch(mat, nativeCmp, levelCmp);
        check(report.isIndexed, "shared-slot MAT recognized as 8-bit indexed");
        check(report.usedIndexCount == 1, "usedIndexCount == 1 for single-index MAT");
        check(report.maxChannelDiff == 0 && report.meanRgbDistance == 0.0
            && report.mismatchedPixelFraction == 0.0 && !report.mismatchWarning,
            "MAT using only shared palette indices 0..191 triggers zero mismatch warning");
    }

    // Texture B: 56 pixels of shared slot 10 + 8 pixels (12.5% > 5%) of custom slot 200 -> visual shift!
    {
        std::vector<std::uint8_t> mixed(64u, 10u);
        for (std::size_t i = 0; i < 8; ++i)
        {
            mixed[i] = 200u;
        }
        const auto raw = makeExactIndexedMat(8, 8, 3, false, { mixed });
        // Test BOTH unbaked MatFile::parse(raw) AND native-decoded MatFile::parse(raw, &nativeCmp.palette)!
        const sed::assets::MatFile matUnbaked = sed::assets::MatFile::parse(raw);
        const sed::assets::MatFile matNativeDecoded = sed::assets::MatFile::parse(raw, &nativeCmp.palette);

        for (const sed::assets::MatFile* m : { &matUnbaked, &matNativeDecoded })
        {
            const auto report = sed::assets::assessIndexedMatPaletteMismatch(*m, nativeCmp, levelCmp);
            check(report.isIndexed && report.usedIndexCount == 2, "detected 2 distinct palette indices");
            check(std::abs(report.mismatchedPixelFraction - 0.125) < 1e-6,
                "mismatchedPixelFraction == 8/64 (0.125)");
            check(report.maxChannelDiff == 239, "maxChannelDiff == |16 - 255| == 239");
            check(report.meanRgbDistance > 35.0, "meanRgbDistance reflects severe magenta shift");
            check(report.mismatchWarning, "mismatchWarning == true on custom-CMP index collision");
        }
    }
}

void testRgb565AndTransparencyKeyConversion()
{
    const sed::assets::CmpFile nativeCmp = makeStockStyleCmp({ 248, 168, 16 }, { 24, 180, 196 });
    const sed::assets::CmpFile levelCmp = makeStockStyleCmp({ 40, 80, 220 }, { 200, 40, 40 });

    // 1. Multi-cel (2 animated cels) + 3 mip levels opaque 8-bit MAT converted in BOTH nativeCmp and levelCmp!
    std::vector<std::uint8_t> cel0(64u, 200u);
    std::vector<std::uint8_t> cel1(64u, 201u);
    const auto opaqueBytes = makeExactIndexedMat(8, 8, 3, false, { cel0, cel1 });
    const sed::assets::MatFile opaqueMat = sed::assets::MatFile::parse(opaqueBytes);

    const auto inNative = sed::assets::convertIndexedMatToRgb565(opaqueMat, nativeCmp, true);
    check(inNative.ok(), "convertIndexedMatToRgb565 succeeded in nativeCmp");
    check(inNative->isTrueColor() && inNative->bitsPerPixel() == 16u && !inNative->hasColorKey(),
        "opaque conversion produces 16-bit true-color RGB565 MAT");
    check(inNative->celCount() == 2 && inNative->storedMipLevels() == 3
        && inNative->cel(0).mipmaps.size() == 3 && inNative->cel(1).mipmaps.size() == 3,
        "all 2 animated cels and all 3 mip levels preserved");

    const sed::Rgba8Image cel0Native = inNative->decodeCelRgba8(0);
    const sed::Rgba8Image cel1Native = inNative->decodeCelRgba8(1);
    check(std::abs(static_cast<int>(cel0Native.rgba[0]) - 248) <= 4
        && std::abs(static_cast<int>(cel0Native.rgba[1]) - 168) <= 4
        && std::abs(static_cast<int>(cel0Native.rgba[2]) - 16) <= 4
        && cel0Native.rgba[3] == 255,
        "cel 0 promoted with nativeCmp amber RGB565 colors");
    check(std::abs(static_cast<int>(cel1Native.rgba[0]) - 24) <= 4
        && std::abs(static_cast<int>(cel1Native.rgba[1]) - 180) <= 4
        && std::abs(static_cast<int>(cel1Native.rgba[2]) - 196) <= 4,
        "cel 1 promoted with nativeCmp teal RGB565 colors");

    // Promote same MAT in levelCmp ("in current level palette") and verify distinct colors!
    const auto inLevel = sed::assets::convertIndexedMatToRgb565(opaqueMat, levelCmp, true);
    check(inLevel.ok(), "convertIndexedMatToRgb565 succeeded in levelCmp");
    const sed::Rgba8Image cel0Level = inLevel->decodeCelRgba8(0);
    check(std::abs(static_cast<int>(cel0Level.rgba[0]) - 40) <= 4
        && std::abs(static_cast<int>(cel0Level.rgba[2]) - 220) <= 4,
        "promoting in levelCmp bakes levelCmp palette colors");

    // Verify 16-bit true-color MAT no longer triggers 8-bit palette mismatch warning!
    const auto afterCheck = sed::assets::assessIndexedMatPaletteMismatch(*inNative, nativeCmp, levelCmp);
    check(!afterCheck.isIndexed && !afterCheck.mismatchWarning,
        "promoted 16-bit MAT is immune to level CMP mismatch");
    const auto rejectAlready16 = sed::assets::convertIndexedMatToRgb565(*inNative, nativeCmp);
    check(!rejectAlready16.ok(), "re-converting an already 16-bit true-color MAT returns clean error Result");

    // 2. Color-keyed grate MAT using transparent index 0 + opaque black slot 200 ({0,0,0}) + amber slot 201!
    sed::assets::CmpFile grateCmp = nativeCmp;
    grateCmp.palette[0] = { 255, 0, 255 }; // magenta key 0 in palette — must stay alpha=0!
    grateCmp.palette[200] = { 0, 0, 0 };   // opaque black metal bar — must stay alpha=255!
    grateCmp.palette[201] = { 248, 168, 16 };

    std::vector<std::uint8_t> gratePix(64u, 201u);
    gratePix[0] = 0u;   // transparent hole
    gratePix[1] = 200u; // opaque black bar!
    const auto keyedBytes = makeExactIndexedMat(8, 8, 2, true, { gratePix });
    const sed::assets::MatFile keyedMat = sed::assets::MatFile::parse(keyedBytes);

    const auto keyedPromoted = sed::assets::convertIndexedMatToRgb565(keyedMat, grateCmp, true);
    check(keyedPromoted.ok() && keyedPromoted->isTrueColor()
        && keyedPromoted->bitsPerPixel() == 16u && keyedPromoted->hasColorKey(),
        "color-keyed MAT with index 0 promotes to 16-bit ARGB1555 with color key");
    const sed::Rgba8Image grateDecoded = keyedPromoted->decodeCelRgba8(0);
    check(grateDecoded.rgba[3] == 0,
        "transparent key index 0 preserved as alpha == 0");
    check(grateDecoded.rgba[4] == 0 && grateDecoded.rgba[5] == 0
        && grateDecoded.rgba[6] == 0 && grateDecoded.rgba[7] == 255,
        "opaque black pixel (index 200) stays 100% opaque (alpha == 255) alongside transparent index 0");

    // When preserveTransparencyKey == false, promotes to opaque RGB565 instead.
    const auto forcedOpaque = sed::assets::convertIndexedMatToRgb565(keyedMat, grateCmp, false);
    check(forcedOpaque.ok() && !forcedOpaque->hasColorKey()
        && forcedOpaque->colorInfo().mode == sed::ColorMode::RGB,
        "preserveTransparencyKey=false forces opaque 16-bit RGB565");
}

} // namespace

int main()
{
    testPaletteMismatchDetection();
    testRgb565AndTransparencyKeyConversion();
    std::cout << "mat_palette_check tests failures=" << g_failures << '\n';
    return g_failures == 0 ? 0 : 1;
}
