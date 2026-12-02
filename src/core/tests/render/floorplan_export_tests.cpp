#include "sed/render/floorplan_export.hpp"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

#include "sed/assets/png.hpp"
#include "sed/level.hpp"
#include "sed/level/build.hpp"
#include "sed/level/cleave.hpp"
#include "sed/level/geometry.hpp"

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

std::uint32_t readU32BE(const std::uint8_t* p)
{
    return (static_cast<std::uint32_t>(p[0]) << 24)
        | (static_cast<std::uint32_t>(p[1]) << 16)
        | (static_cast<std::uint32_t>(p[2]) << 8)
        | static_cast<std::uint32_t>(p[3]);
}

// Inflates and extracts raw 16-bit big-endian grayscale pixels from a non-interlaced filter-0 PNG.
std::vector<std::uint16_t> decodeRawGray16BE(
    const std::vector<std::uint8_t>& pngBytes,
    int& outWidth,
    int& outHeight,
    int& outBitDepth,
    int& outColorType)
{
    check(pngBytes.size() > 33 && pngBytes[0] == 0x89 && pngBytes[1] == 'P'
        && pngBytes[2] == 'N' && pngBytes[3] == 'G', "valid PNG signature");

    std::vector<std::uint8_t> idatConcat;
    std::size_t pos = 8;
    while (pos + 12 <= pngBytes.size())
    {
        const std::uint32_t len = readU32BE(pngBytes.data() + pos);
        const std::string type(reinterpret_cast<const char*>(pngBytes.data() + pos + 4), 4);
        const std::uint8_t* payload = pngBytes.data() + pos + 8;
        if (pos + 12 + len > pngBytes.size())
        {
            break;
        }
        if (type == "IHDR" && len == 13)
        {
            outWidth = static_cast<int>(readU32BE(payload));
            outHeight = static_cast<int>(readU32BE(payload + 4));
            outBitDepth = payload[8];
            outColorType = payload[9];
        }
        else if (type == "IDAT")
        {
            idatConcat.insert(idatConcat.end(), payload, payload + len);
        }
        else if (type == "IEND")
        {
            break;
        }
        pos += 12u + len;
    }

    const std::size_t expectedRaw =
        static_cast<std::size_t>(outHeight) * (1u + static_cast<std::size_t>(outWidth) * 2u);
    const std::vector<std::uint8_t> raw = sed::assets::inflateZlib(idatConcat, expectedRaw);
    check(raw.size() == expectedRaw, "inflated 16-bit grayscale scanline byte size matches");

    std::vector<std::uint16_t> out(
        static_cast<std::size_t>(outWidth) * static_cast<std::size_t>(outHeight), 0u);
    for (int y = 0; y < outHeight; ++y)
    {
        const std::size_t rowOff =
            static_cast<std::size_t>(y) * (1u + static_cast<std::size_t>(outWidth) * 2u);
        check(raw[rowOff] == 0u, "row filter byte is 0");
        for (int x = 0; x < outWidth; ++x)
        {
            const std::uint8_t hi = raw[rowOff + 1u + static_cast<std::size_t>(x) * 2u + 0u];
            const std::uint8_t lo = raw[rowOff + 1u + static_cast<std::size_t>(x) * 2u + 1u];
            out[static_cast<std::size_t>(y) * static_cast<std::size_t>(outWidth) + static_cast<std::size_t>(x)] =
                static_cast<std::uint16_t>((static_cast<std::uint16_t>(hi) << 8) | lo);
        }
    }
    return out;
}

void testCoplanarAdjoinSuppressionThemesAndWater()
{
    sed::Level level{};
    level.kind = sed::ProjectType::JKDF2;
    const sed::Sector cube = sed::level::makeSectorPrimitiveShape(level.kind, sed::level::SectorPrimitive::Cube);

    // Build a hall [0,0,0]..[8,4,2] and cleave at x = 4 for lighting: both halves share floor z = 0.0!
    (void)sed::level::levelCreateSectorFromShapeBox(level, cube, { 0.0, 0.0, 0.0 }, { 8.0, 4.0, 2.0 });
    check(sed::level::levelCleaveSector(level, 0, { 1.0, 0.0, 0.0 }, 4.0, 0.0, 0.0),
        "cleaved hall into 2 coplanar same-altitude sectors");

    // Add a stepped raised annex [8,0,0.5]..[12,4,2.0] connected via portal to the [4..8] half: floor dz = 0.5 > 1e-3!
    const std::int32_t annexSec =
        sed::level::levelCreateSectorFromShapeBox(level, cube, { 8.0, 0.0, 0.5 }, { 12.0, 4.0, 2.0 });
    check(annexSec == 2, "created stepped annex sector");
    (void)sed::level::levelConnectSectorSurfaceCandidates(level, { 0, 1 }, { 2 });

    // Add an underwater pool sector [0,5,0]..[4,8,2] with SECF_Underwater (0x2)
    const std::int32_t waterSec =
        sed::level::levelCreateSectorFromShapeBox(level, cube, { 0.0, 5.0, 0.0 }, { 4.0, 8.0, 2.0 });
    level.sectors[static_cast<std::size_t>(waterSec)].flags |= sed::SECF_Underwater;

    // Add an automap-hidden secret sector [6,5,0]..[10,8,2] with 0x10 flag!
    const std::int32_t hiddenSec =
        sed::level::levelCreateSectorFromShapeBox(level, cube, { 6.0, 5.0, 0.0 }, { 10.0, 8.0, 2.0 });
    level.sectors[static_cast<std::size_t>(hiddenSec)].flags |= sed::render::kSectorHideOnAutomap;

    sed::render::FloorplanExportOptions opts{};
    opts.width = 256;
    opts.height = 256;
    opts.marginPx = 16.0;
    opts.theme = sed::render::FloorplanTheme::BlackOnWhite;
    opts.fillStyle = sed::render::FloorplanFillStyle::Flat;
    opts.worldBounds = sed::TBox2{ 0.0, 0.0, 12.0, 8.0 };

    const auto res = sed::render::renderCleanFloorplanPng(level, opts);
    check(res.renderedSectorCount == 4 && res.skippedSectorCount == 1,
        "4 visible sectors rendered and 1 automap-hidden sector skipped");
    check(res.skippedSectors.size() == 1 && res.skippedSectors[0].sectorIndex == hiddenSec
        && !res.diagnosticLog.empty(),
        "skipped-sector diagnostic log records automap-hidden sector");
    check(res.suppressedCoplanarAdjoinCount >= 1,
        "coplanar same-altitude x=4 adjoin between sectors 0 and 1 suppressed");
    check(res.interiorEdgeCount >= 1 && res.exteriorEdgeCount >= 8,
        "stepped x=8 portal produces interior edge while outer perimeter produces exterior edges");

    const std::span<const std::byte> pngSpan(
        reinterpret_cast<const std::byte*>(res.png.data()), res.png.size());
    const sed::assets::RgbaImage img = sed::assets::decodePng(pngSpan);
    check(img.width == 256 && img.height == 256, "decoded clean floorplan PNG 256x256");

    // Verify exact pixel at x=4, y=2 (the suppressed coplanar lighting-split seam!) has NO dark ink line!
    // World [0..12] x [0..8] mapped into 256x256 with margin 16 -> scale = min(224/12, 224/8) = 18.6667 px/JKU
    const double scale = 224.0 / 12.0;
    const auto pxOf = [&](const double wx, const double wy) -> std::size_t
    {
        const int px = static_cast<int>(std::lround(128.0 + (wx - 6.0) * scale));
        const int py = static_cast<int>(std::lround(128.0 - (wy - 4.0) * scale));
        return (static_cast<std::size_t>(py) * 256u + static_cast<std::size_t>(px)) * 4u;
    };

    const std::size_t seamOff = pxOf(4.0, 2.0);
    const std::size_t floorOff = pxOf(2.0, 2.0);
    check(img.rgba[seamOff] == img.rgba[floorOff] && img.rgba[seamOff] > 200,
        "suppressed coplanar adjoin seam has clean uninterrupted floor fill with zero ink noise");

    // Verify water sector (2.0, 6.5) has distinct blue tint (B > R + 25)!
    const std::size_t waterOff = pxOf(2.0, 6.5);
    check(img.rgba[waterOff + 2] > img.rgba[waterOff + 0] + 25,
        "underwater sector (SECF_Underwater 0x2) receives cartographic blue tint");

    // Verify WhiteOnBlack and TransparentInk + Dithered themes also decode cleanly!
    opts.theme = sed::render::FloorplanTheme::WhiteOnBlack;
    opts.fillStyle = sed::render::FloorplanFillStyle::Dithered;
    const auto darkRes = sed::render::renderCleanFloorplanPng(level, opts);
    const auto darkImg = sed::assets::decodePng(
        std::span<const std::byte>(reinterpret_cast<const std::byte*>(darkRes.png.data()), darkRes.png.size()));
    check(darkImg.rgba[0] < 30, "WhiteOnBlack background is dark obsidian");

    opts.theme = sed::render::FloorplanTheme::TransparentInk;
    const auto transRes = sed::render::renderCleanFloorplanPng(level, opts);
    const auto transImg = sed::assets::decodePng(
        std::span<const std::byte>(reinterpret_cast<const std::byte*>(transRes.png.data()), transRes.png.size()));
    check(transImg.rgba[3] == 0, "TransparentInk void pixel has alpha == 0");
}

void testHigherZOcclusionZSliceAndHeightmap16()
{
    sed::Level level{};
    const sed::Sector cube = sed::level::makeSectorPrimitiveShape(level.kind, sed::level::SectorPrimitive::Cube);

    // Lower corridor along X: [0, 3, 0.0]..[10, 7, 2.0] (floor Z = 0.0)
    (void)sed::level::levelCreateSectorFromShapeBox(level, cube, { 0.0, 3.0, 0.0 }, { 10.0, 7.0, 2.0 });
    // Upper bridge along Y crossing right over the corridor: [3, 0, 4.0]..[7, 10, 6.0] (floor Z = 4.0)
    (void)sed::level::levelCreateSectorFromShapeBox(level, cube, { 3.0, 0.0, 4.0 }, { 7.0, 10.0, 6.0 });

    sed::render::FloorplanExportOptions opts{};
    opts.width = 200;
    opts.height = 200;
    opts.marginPx = 20.0;
    opts.worldBounds = sed::TBox2{ 0.0, 0.0, 10.0, 10.0 }; // scale = 16 px/JKU, center = (5,5)->(100,100)

    // 1. Verify higher-Z bridge cleanly occludes lower corridor's walls at the overlap (x=5, y=3)!
    const auto fullPlan = sed::render::renderCleanFloorplanPng(level, opts);
    const auto fullImg = sed::assets::decodePng(
        std::span<const std::byte>(reinterpret_cast<const std::byte*>(fullPlan.png.data()), fullPlan.png.size()));

    // At (x=5.0, y=3.0), lower corridor has an exterior wall at Z=0, but bridge floor is overhead at Z=4!
    // Pixel: px = 100, py = 100 - (3 - 5)*16 = 132
    const std::size_t occludedWallOff = (132u * 200u + 100u) * 4u;
    check(fullImg.rgba[occludedWallOff] > 200,
        "lower corridor exterior wall at (5, 3, z=0) is cleanly occluded by overlapping upper bridge floor (z=4)");

    // Meanwhile bridge's own exterior wall at (x=3.0, y=5.0, z=4) -> px = 100 + (3-5)*16 = 68, py = 100 IS drawn!
    const std::size_t bridgeWallOff = (100u * 200u + 68u) * 4u;
    check(fullImg.rgba[bridgeWallOff] < 120,
        "upper bridge exterior wall at (3, 5, z=4) draws crisply over lower corridor");

    // 2. Verify Z-slice filtering [minZ = -0.5, maxZ = 2.0] excludes the upper bridge and logs it!
    sed::render::FloorplanExportOptions lowerSliceOpts = opts;
    lowerSliceOpts.minZ = -0.5;
    lowerSliceOpts.maxZ = 2.0;
    const auto lowerSlice = sed::render::renderCleanFloorplanPng(level, lowerSliceOpts);
    check(lowerSlice.renderedSectorCount == 1 && lowerSlice.skippedSectorCount == 1
        && lowerSlice.skippedSectors[0].sectorIndex == 1,
        "Z-slice [-0.5, 2.0] renders lower corridor only and logs skipped upper bridge");

    // 3. Verify 16-bit big-endian grayscale heightmap PNG across [minZ = 0.0, maxZ = 4.0]!
    sed::render::FloorplanExportOptions hmOpts = opts;
    hmOpts.minZ = 0.0;
    hmOpts.maxZ = 4.0;
    const auto hmRes = sed::render::renderFloorHeightmap16Png(level, hmOpts);

    // Must decode cleanly via sed::assets::decodePng AND match exact 16-bit big-endian spec!
    const auto hmPreview8 = sed::assets::decodePng(
        std::span<const std::byte>(reinterpret_cast<const std::byte*>(hmRes.png.data()), hmRes.png.size()));
    check(hmPreview8.width == 200 && hmPreview8.height == 200, "sed::assets::decodePng accepts 16-bit heightmap PNG");

    int hmW = 0, hmH = 0, bitDepth = 0, colorType = 0;
    const std::vector<std::uint16_t> samples16 =
        decodeRawGray16BE(hmRes.png, hmW, hmH, bitDepth, colorType);
    check(hmW == 200 && hmH == 200 && bitDepth == 16 && colorType == 0,
        "IHDR specifies exact 16-bit grayscale (bit_depth=16, color_type=0)");

    // Void corner (x=1, y=1 -> px=36, py=164) == 0
    const std::uint16_t voidSample = samples16[164u * 200u + 36u];
    // Lower corridor (x=1.5, y=5.0 -> px=44, py=100, z=0.0 == minZ) == 1
    const std::uint16_t lowFloorSample = samples16[100u * 200u + 44u];
    // Upper bridge overlap (x=5.0, y=5.0 -> px=100, py=100, z=4.0 == maxZ) == 65535
    const std::uint16_t highBridgeSample = samples16[100u * 200u + 100u];

    check(voidSample == 0u, "void outside sectors encodes to exact 0 in 16-bit heightmap");
    check(lowFloorSample == 1u, "minZ floor encodes to 1 (distinguishable from 0 void)");
    check(highBridgeSample == 65535u, "maxZ overlapping upper bridge encodes to 65535");
}

} // namespace

int main()
{
    testCoplanarAdjoinSuppressionThemesAndWater();
    testHigherZOcclusionZSliceAndHeightmap16();
    std::cout << "floorplan_export tests failures=" << g_failures << '\n';
    return g_failures == 0 ? 0 : 1;
}
