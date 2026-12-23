#include "sed/assets/mat.hpp"
#include "sed/assets/mat_write.hpp"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace
{

int g_failures = 0;

void check(const bool condition, const std::string& message)
{
    if ( !condition )
    {
        ++g_failures;
        std::cerr << "FAIL: " << message << '\n';
    }
}

std::vector<std::byte> toBytes(const std::string& s)
{
    std::vector<std::byte> out(s.size());
    std::memcpy(out.data(), s.data(), s.size());
    return out;
}

std::uint16_t readU16LE(const std::string& s, const std::size_t offset)
{
    return static_cast<std::uint16_t>(
        static_cast<unsigned char>(s[offset])
        | (static_cast<unsigned char>(s[offset + 1u]) << 8u));
}

void testArgb1555BinaryLayoutAndCutout()
{
    using namespace sed::assets;

    // 16x16 grate: left half transparent magenta (255,0,255,0), right half opaque bars:
    // top-right pure red (255,0,0,255), bottom-right opaque black (0,0,0,255)!
    RgbaImage grate{ 16, 16, std::vector<std::uint8_t>(16u * 16u * 4u, 0u) };
    for ( int y = 0; y < 16; ++y )
    {
        for ( int x = 0; x < 16; ++x )
        {
            const std::size_t p = (static_cast<std::size_t>(y) * 16u + static_cast<std::size_t>(x)) * 4u;
            if ( x < 8 )
            {
                // Transparent hole with bright magenta hidden RGB (must NOT bleed into mips!)
                grate.rgba[p + 0u] = 255u;
                grate.rgba[p + 1u] = 0u;
                grate.rgba[p + 2u] = 255u;
                grate.rgba[p + 3u] = 0u;
            }
            else if ( y < 8 )
            {
                grate.rgba[p + 0u] = 255u;
                grate.rgba[p + 1u] = 0u;
                grate.rgba[p + 2u] = 0u;
                grate.rgba[p + 3u] = 255u;
            }
            else
            {
                // Opaque black metal bar must remain opaque (alpha=255, packed=0x8000)!
                grate.rgba[p + 0u] = 0u;
                grate.rgba[p + 1u] = 0u;
                grate.rgba[p + 2u] = 0u;
                grate.rgba[p + 3u] = 255u;
            }
        }
    }

    Argb1555MatOptions opts{};
    opts.mipmaps = 2;
    const auto built = buildArgb1555Mat({ grate }, opts);

    // Exact byte count: 76 header + 40 texHeader + 24 texData + (16*16 + 8*8)*2 = 140 + 640 = 780
    check(built.bytes.size() == 780u, "ARGB1555 16x16 2-mip exact byte count");
    check(built.report.width == 16 && built.report.height == 16 && built.report.mipmaps == 2 && built.report.cels == 1,
          "ARGB1555 report dimensions and mip count");
    check(built.report.transparentTexels == 128u, "ARGB1555 reports exact mip-0 transparent texel count");
    check(!built.report.oversizedDimension && built.report.uvDomainAdvisory.empty(),
          "16x16 ARGB1555 has no oversized UV advisory");

    // Check literal ColorInfo words: RGBA(2), 16bpp, R5G5B5(10,5,0; shr 3,3,3), A1(15; shr 7)
    // and alpha_en = 1 at offset 76 + 40 + 8 = 124
    check(static_cast<unsigned char>(built.bytes[20]) == 2u && static_cast<unsigned char>(built.bytes[24]) == 16u,
          "ARGB1555 ColorInfo mode=RGBA(2), bpp=16");
    check(static_cast<unsigned char>(built.bytes[124]) == 1u,
          "ARGB1555 sets texture alpha_en & 1");

    // Verify literal pixel words at mip 0 (offset 140):
    // (0,0) transparent -> 0x0000
    // (8,0) opaque red -> 0x8000 | (31 << 10) = 0xFC00
    // (8,8) opaque black -> 0x8000
    check(readU16LE(built.bytes, 140u) == 0x0000u, "transparent texel packs as 0x0000");
    check(readU16LE(built.bytes, 140u + 8u * 2u) == 0xFC00u, "opaque red packs as 0xFC00 (A=1, R=31, G=0, B=0)");
    check(readU16LE(built.bytes, 140u + (8u * 16u + 8u) * 2u) == 0x8000u, "opaque black packs as 0x8000");

    // Independent readback through MatFile::parse
    const auto parsed = MatFile::parse(toBytes(built.bytes));
    check(parsed.isTrueColor() && parsed.bitsPerPixel() == 16u && parsed.hasColorKey()
              && parsed.colorInfo().alphaBPP == 1u && parsed.celCount() == 1,
          "ARGB1555 reads back as 16-bit true-color with color key and 1-bit alpha");
    const auto decoded = parsed.decodeCelRgba8(0);
    check(decoded.rgba[3u] == 0u, "decoded transparent hole has alpha=0");
    check(decoded.rgba[8u * 4u + 0u] == 255u && decoded.rgba[8u * 4u + 3u] == 255u,
          "decoded opaque red has RGB=(255,0,0), A=255");
    check(decoded.rgba[(8u * 16u + 8u) * 4u + 0u] == 0u && decoded.rgba[(8u * 16u + 8u) * 4u + 3u] == 255u,
          "decoded opaque black preserves A=255");

    // Alpha-weighted mip filtering check: border texel in mip 1 must NOT pick up blue from transparent magenta!
    RgbaImage border{ 16, 16, std::vector<std::uint8_t>(16u * 16u * 4u, 0u) };
    for ( int y = 0; y < 16; ++y )
    {
        for ( int x = 0; x < 16; ++x )
        {
            const std::size_t p = (static_cast<std::size_t>(y) * 16u + static_cast<std::size_t>(x)) * 4u;
            if ( (x & 1) == 0 )
            {
                // Transparent blue
                border.rgba[p + 2u] = 255u;
                border.rgba[p + 3u] = 0u;
            }
            else
            {
                // Opaque green
                border.rgba[p + 1u] = 255u;
                border.rgba[p + 3u] = 255u;
            }
        }
    }
    const auto borderMat = buildArgb1555Mat({ border }, { 2, 128 });
    const auto borderParsed = MatFile::parse(toBytes(borderMat.bytes));
    check(borderParsed.cel(0).mipmaps.size() == 2u, "border ARGB1555 has 2 mips");
    const auto& mip1 = borderParsed.cel(0).mipmaps[1];
    check(mip1.pixels[1u] == 255u && mip1.pixels[2u] == 0u && mip1.pixels[3u] == 255u,
          "alpha-weighted ARGB1555 mip filter prevents transparent blue from bleeding into opaque green");

    // Guard edges clear outer border at EVERY stored mip!
    RgbaImage solid{ 16, 16, std::vector<std::uint8_t>(16u * 16u * 4u, 255u) };
    Argb1555MatOptions guardOpts{};
    guardOpts.mipmaps = 2;
    guardOpts.guardEdges.right = true;
    guardOpts.guardEdges.bottom = true;
    const auto guarded = buildArgb1555Mat({ solid }, guardOpts);
    const auto guardedParsed = MatFile::parse(toBytes(guarded.bytes));
    const auto& gMip0 = guardedParsed.cel(0).mipmaps[0];
    const auto& gMip1 = guardedParsed.cel(0).mipmaps[1];
    check(gMip0.pixels[15u * 4u + 3u] == 0u && gMip0.pixels[(15u * 16u + 0u) * 4u + 3u] == 0u
              && gMip0.pixels[0u * 4u + 3u] == 255u,
          "guardEdges clears right and bottom border at mip 0");
    check(gMip1.pixels[7u * 4u + 3u] == 0u && gMip1.pixels[(7u * 8u + 0u) * 4u + 3u] == 0u
              && gMip1.pixels[0u * 4u + 3u] == 255u,
          "guardEdges clears right and bottom border at mip 1");
}

void testHiRes2048AndStd3DValidDimensionRule()
{
    using namespace sed::assets;

    // 512x512 RGB565 defaults to 1 stored mip + 256-unit UV domain advisory!
    RgbaImage img512{ 512, 512, std::vector<std::uint8_t>(512u * 512u * 4u, 200u) };
    const auto default512 = buildRgb565Mat({ img512 });
    check(default512.report.width == 512 && default512.report.height == 512 && default512.report.mipmaps == 1,
          "512x512 RGB565 defaults to 1 stored mip under std3D_GetValidDimension rule");
    check(default512.report.oversizedDimension && default512.report.uvDomainWidth == 256
              && default512.report.uvDomainHeight == 256 && !default512.report.uvDomainAdvisory.empty(),
          "512x512 RGB565 reports 256-unit UV domain advisory");

    // Explicit opt-in allowOversizedMipChain allows 4 mips while still emitting the UV shift advisory!
    Rgb565MatOptions multiOpt{};
    multiOpt.mipmaps = 4;
    multiOpt.allowOversizedMipChain = true;
    const auto multi512 = buildRgb565Mat({ img512 }, multiOpt);
    check(multi512.report.mipmaps == 4 && multi512.report.oversizedDimension
              && !multi512.report.uvDomainAdvisory.empty(),
          "allowOversizedMipChain=true permits multi-mip >256px MAT while preserving UV shift warning");

    // 2048x2048 ARGB1555 builds cleanly with 1 stored mip and reads back via MatFile::parse!
    RgbaImage img2048{ 2048, 2048, std::vector<std::uint8_t>(2048u * 2048u * 4u, 255u) };
    img2048.rgba[3u] = 0u; // one transparent cutout pixel at (0,0)
    const auto built2048 = buildArgb1555Mat({ img2048 });
    check(built2048.report.width == 2048 && built2048.report.height == 2048 && built2048.report.mipmaps == 1
              && built2048.report.oversizedDimension && built2048.report.uvDomainWidth == 256
              && built2048.report.transparentTexels == 1u,
          "2048x2048 ARGB1555 builds with 1 stored mip and 256-unit UV domain");
    const auto parsed2048 = MatFile::parse(toBytes(built2048.bytes));
    check(parsed2048.isTrueColor() && parsed2048.hasColorKey()
              && parsed2048.cel(0).width == 2048 && parsed2048.cel(0).height == 2048
              && parsed2048.cel(0).mipmaps.size() == 1u,
          "2048x2048 ARGB1555 reads back through MatFile::parse");

    // 2048x256 indexed8 also works and enforces 1 stored mip by default!
    RgbaImage img2048x256{ 2048, 256, std::vector<std::uint8_t>(2048u * 256u * 4u, 128u) };
    const auto idx2048 = buildIndexedMat({ img2048x256 }, makeGrayscalePalette());
    check(idx2048.report.width == 2048 && idx2048.report.height == 256 && idx2048.report.mipmaps == 1
              && idx2048.report.oversizedDimension && idx2048.report.uvDomainWidth == 256
              && idx2048.report.uvDomainHeight == 256,
          "2048x256 indexed8 enforces 1 stored mip and reports 256-unit UV domain");

    // 4096x8 is refused (> 2048 ceiling)
    bool refused4096 = false;
    try
    {
        RgbaImage tooBig{ 4096, 8, std::vector<std::uint8_t>(4096u * 8u * 4u, 255u) };
        (void)buildArgb1555Mat({ tooBig });
    }
    catch ( const std::invalid_argument& )
    {
        refused4096 = true;
    }
    check(refused4096, "4096px dimension exceeds 2048 MAT ceiling and is refused");
}

} // namespace

int main()
{
    testArgb1555BinaryLayoutAndCutout();
    testHiRes2048AndStd3DValidDimensionRule();
    if ( g_failures > 0 )
    {
        std::cerr << g_failures << " check(s) failed\n";
        return 1;
    }
    return 0;
}
