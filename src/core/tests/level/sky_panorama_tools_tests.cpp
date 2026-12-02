#include "sed/level/sky_panorama_tools.hpp"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <string>
#include <unordered_map>
#include <vector>

#include "sed/assets/mat.hpp"
#include "sed/assets/mat_write.hpp"
#include "sed/assets/png.hpp"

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

sed::Surface makeQuadSurface(
    const std::vector<std::int32_t>& verts,
    const std::string& mat,
    const std::int32_t surfaceFlags = 0)
{
    sed::Surface s{};
    s.geo = 4;
    s.light = (surfaceFlags & (sed::SF_SkyHorizon | sed::SF_SkyCeiling)) != 0 ? 0 : 3;
    s.tex = 1;
    s.surfaceFlags = surfaceFlags;
    s.material = mat;
    s.vertices = verts;
    s.texVertices = {
        { 0.0f, 0.0f, sed::ColorWhite },
        { 1.0f, 0.0f, sed::ColorWhite },
        { 1.0f, 1.0f, sed::ColorWhite },
        { 0.0f, 1.0f, sed::ColorWhite },
    };
    return s;
}

sed::Level makeSkyCourtyardLevel()
{
    sed::Level lvl{};
    lvl.kind = sed::ProjectType::JKDF2;
    lvl.header.gravity = 4.0;
    lvl.header.horizonSky.distance = 100.0;
    lvl.header.horizonSky.pixelsPerRev = 256.0;
    lvl.header.horizonSky.offset = { 0.0, 64.0 };
    lvl.header.ceilingSky.height = 4.0;
    lvl.header.ceilingSky.offset = { 10.0, 20.0 };

    sed::Sector& sec = lvl.newSector();
    sec.ambient = { 0.4f, 0.4f, 0.4f, 1.0f };
    // Box [-2, 2] x [-2, 2] x [0, 2]
    sec.vertices = {
        { -2.0, -2.0, 0.0 },
        { 2.0, -2.0, 0.0 },
        { 2.0, 2.0, 0.0 },
        { -2.0, 2.0, 0.0 },
        { -2.0, -2.0, 2.0 },
        { 2.0, -2.0, 2.0 },
        { 2.0, 2.0, 2.0 },
        { -2.0, 2.0, 2.0 },
    };
    // Floor (0..3), Roof (0x400 ceiling sky), 4 Walls (0x200 horizon sky)
    sec.surfaces.push_back(makeQuadSurface({ 0, 1, 2, 3 }, "stone_floor.mat", sed::SF_Floor));
    sec.surfaces.push_back(makeQuadSurface({ 4, 7, 6, 5 }, "clouds_ceil.mat", sed::SF_SkyCeiling));
    sec.surfaces.push_back(makeQuadSurface({ 3, 2, 6, 7 }, "sunset_horz.mat", sed::SF_SkyHorizon));
    sec.surfaces.push_back(makeQuadSurface({ 1, 0, 4, 5 }, "sunset_horz.mat", sed::SF_SkyHorizon));
    sec.surfaces.push_back(makeQuadSurface({ 2, 1, 5, 6 }, "sunset_horz.mat", sed::SF_SkyHorizon));
    sec.surfaces.push_back(makeQuadSurface({ 0, 3, 7, 4 }, "sunset_horz.mat", sed::SF_SkyHorizon));
    return lvl;
}

void testSkyRayMathAndCourtyardRender()
{
    const sed::Level lvl = makeSkyCourtyardLevel();

    // Looking due north (+Y): atan2(0, 1) == 0 -> u == offset.x == 0, d.z == 0 -> v == offset.y == 64.
    const auto northUv = sed::level::evaluateSkySurfaceRay(
        lvl.header, sed::SF_SkyHorizon, { 0.0, 0.0, 0.5 }, { 0.0, 1.0, 0.0 }, 256.0, 256.0);
    check(northUv.has_value(), "sky-ray: due north horizon ray evaluates");
    if (northUv.has_value())
    {
        check(std::abs(northUv->x - 0.0) < 1e-6 && std::abs(northUv->y - 64.0) < 1e-6,
            "sky-ray: due north cylindrical UV matches (0, 64)");
    }

    // Looking due east (+X): atan2(1, 0) == pi/2 == 0.25 rev -> u == 64.0!
    const auto eastUv = sed::level::evaluateSkySurfaceRay(
        lvl.header, sed::SF_SkyHorizon, { 0.0, 0.0, 0.5 }, { 1.0, 0.0, 0.0 }, 256.0, 256.0);
    check(eastUv.has_value() && std::abs(eastUv->x - 64.0) < 1e-6,
        "sky-ray: 90-deg east yaw advances horizon U by pixelsPerRev / 4 (64px)");

    // Ceiling sky ray straight up from (1, 2, 0.5) to ceilingSky.height = 4.0 -> hit (1 + 10, 2 + 20) = (11, 22).
    const auto ceilUv = sed::level::evaluateSkySurfaceRay(
        lvl.header, sed::SF_SkyCeiling, { 1.0, 2.0, 0.5 }, { 0.0, 0.0, 1.0 }, 256.0, 256.0);
    check(ceilUv.has_value() && std::abs(ceilUv->x - 11.0) < 1e-6 && std::abs(ceilUv->y - 22.0) < 1e-6,
        "sky-ray: planar SF_SkyCeiling ray intersects ceilingSkyZ accurately");

    // Conflicting 0x200 | 0x400 returns nullopt.
    const auto badBoth = sed::level::evaluateSkySurfaceRay(
        lvl.header,
        static_cast<std::uint32_t>(sed::SF_SkyHorizon | sed::SF_SkyCeiling),
        { 0.0, 0.0, 0.5 },
        { 0.0, 1.0, 0.0 },
        256.0,
        256.0);
    check(!badBoth.has_value(), "sky-ray: conflicting 0x200|0x400 returns nullopt");

    // Render courtyard snapshot with distinct horizon (amber), ceiling (deep blue), and floor (grey) MATs!
    auto makeSolidMat = [](const int w, const int h, const std::uint8_t r, const std::uint8_t g, const std::uint8_t b) {
        sed::render::SnapshotMaterial sm{};
        sm.trueColor = true;
        sm.image.width = w;
        sm.image.height = h;
        sm.image.rgba.resize(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4u);
        for (std::size_t i = 0; i < sm.image.rgba.size(); i += 4)
        {
            sm.image.rgba[i] = r;
            sm.image.rgba[i + 1] = g;
            sm.image.rgba[i + 2] = b;
            sm.image.rgba[i + 3] = 255u;
        }
        return sm;
    };

    std::unordered_map<std::string, sed::render::SnapshotMaterial> matTable;
    matTable["stone_floor.mat"] = makeSolidMat(64, 64, 100, 100, 100);
    matTable["sunset_horz.mat"] = makeSolidMat(256, 256, 240, 140, 40);
    matTable["clouds_ceil.mat"] = makeSolidMat(256, 256, 30, 80, 220);

    sed::render::SoftwareSnapshotOptions snapOpts{};
    snapOpts.width = 64;
    snapOpts.height = 64;
    snapOpts.camera.position = { 0.0, -1.0, 0.6 };
    snapOpts.camera.target = { 0.0, 1.0, 1.3 }; // pitched upward to see floor, 0x200 wall, and 0x400 roof!
    snapOpts.camera.fieldOfViewDegrees = 95.0;

    const auto renderRes = sed::level::renderSkyPreviewImage(
        lvl,
        [&](const std::string_view name) -> const sed::render::SnapshotMaterial* {
            const auto it = matTable.find(std::string(name));
            return it == matTable.end() ? nullptr : &it->second;
        },
        snapOpts);

    check(renderRes.skySurfacesProjected >= 2 && renderRes.skyPixelsShaded > 200,
        "sky-render: courtyard projects both 0x200 horizon walls and 0x400 ceiling roof");

    const auto decodedPng = sed::assets::decodePng(
        std::as_bytes(std::span(renderRes.png.data(), renderRes.png.size())));
    check(decodedPng.width == 64 && decodedPng.height == 64, "sky-render: encoded PNG decodes cleanly at 64x64");

    // Top-center pixel looks at 0x400 ceiling sky (fullbright blue: 30, 80, 220),
    // middle pixel looks at 0x200 horizon wall (fullbright amber: 240, 140, 40),
    // bottom pixel looks at stone floor (ambient 0.4 * 100 = 40).
    const std::size_t topIdx = (4u * 64u + 32u) * 4u;
    const std::size_t bottomIdx = (60u * 64u + 32u) * 4u;
    check(decodedPng.rgba[topIdx + 2] == 220u && decodedPng.rgba[topIdx] == 30u,
        "sky-render: upper viewport shades fullbright 0x400 ceiling sky");
    check(decodedPng.rgba[bottomIdx] <= 50u,
        "sky-render: lower viewport shades ambient-lit courtyard floor");
}

void testSkyValidatorAndPanoramaResampler()
{
    sed::Level lvl = makeSkyCourtyardLevel();
    // Trigger ceilingSkyZ < sector ceiling (sector ceiling Z = 2.0, set ceilingSky.height = 1.0)
    lvl.header.ceilingSky.height = 1.0;

    // Build a 1024x256 RGB565 MAT for "sunset_horz.mat" to trigger the >256px retail stretch hazard!
    sed::assets::RgbaImage wideImg{};
    wideImg.width = 1024;
    wideImg.height = 256;
    wideImg.rgba.resize(static_cast<std::size_t>(1024 * 256 * 4), 200u);
    const auto wideMat = sed::assets::buildRgb565Mat({ wideImg });

    sed::assets::ResourceLocator locator;
    locator.setPrimaryResourceOverride("sunset_horz.mat", [&]() {
        std::vector<std::byte> bytes(wideMat.bytes.size());
        for (std::size_t i = 0; i < wideMat.bytes.size(); ++i)
        {
            bytes[i] = static_cast<std::byte>(static_cast<unsigned char>(wideMat.bytes[i]));
        }
        return bytes;
    });

    const auto issues = sed::level::levelValidateSkyConfiguration(lvl, &locator);
    bool sawStretch = false;
    bool sawLowCeiling = false;
    for (const auto& iss : issues)
    {
        if (iss.code == "horizon_sky_width_stretch_hazard")
        {
            sawStretch = true;
        }
        if (iss.code == "ceiling_sky_below_sector_ceiling")
        {
            sawLowCeiling = true;
        }
    }
    check(sawStretch, "sky-validate: 1024px MAT with horizonPixelsPerRev=256 flagged as retail stretch hazard");
    check(sawLowCeiling, "sky-validate: ceilingSkyZ below sector ceiling flagged");

    // Also verify horizonDistance <= 0 flagged as error.
    lvl.header.horizonSky.distance = 0.0;
    const auto badDistIssues = sed::level::levelValidateSkyConfiguration(lvl, nullptr);
    bool sawInvalidDist = false;
    for (const auto& iss : badDistIssues)
    {
        if (iss.code == "invalid_horizon_sky_parameters")
        {
            sawInvalidDist = true;
        }
    }
    check(sawInvalidDist, "sky-validate: horizonDistance <= 0 flagged as invalid_horizon_sky_parameters");

    // Test resampleHorizonSkyPanorama: 1024x512 gradient panorama -> 256x256 RGB565 + dithered 8-bit CMP MAT!
    sed::Rgba8Image pano{};
    pano.width = 1024;
    pano.height = 512;
    pano.rgba.resize(static_cast<std::size_t>(1024 * 512 * 4));
    for (int y = 0; y < pano.height; ++y)
    {
        for (int x = 0; x < pano.width; ++x)
        {
            const std::size_t off = (static_cast<std::size_t>(y) * 1024u + static_cast<std::size_t>(x)) * 4u;
            pano.rgba[off] = static_cast<std::uint8_t>((x * 255) / 1023);
            pano.rgba[off + 1] = static_cast<std::uint8_t>((y * 255) / 511);
            pano.rgba[off + 2] = 180u;
            pano.rgba[off + 3] = 255u;
        }
    }

    sed::assets::CmpFile cmp{};
    cmp.palette = sed::assets::makeGrayscalePalette();
    // Add warm/cool sky hues in slots 128..191.
    for (int i = 0; i < 64; ++i)
    {
        cmp.palette[static_cast<std::size_t>(128 + i)] = {
            static_cast<std::uint8_t>(i * 4),
            static_cast<std::uint8_t>(120 + i * 2),
            180u,
        };
    }

    const auto resampled = sed::level::resampleHorizonSkyPanorama(pano, 256, &cmp);
    check(resampled.ok(), "sky-resample: resampleHorizonSkyPanorama succeeds");
    if (resampled.ok())
    {
        check(resampled->resizedImage.width == 256 && resampled->resizedImage.height == 256,
            "sky-resample: output image box-filtered to 256x256");
        check(resampled->indexed8BitMatBytes.has_value(), "sky-resample: optional 8-bit CMP MAT produced");

        const auto parsed16 = sed::assets::MatFile::parse(resampled->rgb565MatBytes);
        check(parsed16.isTrueColor() && parsed16.celCount() == 1
                && parsed16.cel(0).width == 256 && parsed16.cel(0).height == 256
                && parsed16.storedMipLevels() <= sed::assets::kRetailMatMipLevels,
            "sky-resample: 256x256 RGB565 MAT parses cleanly within retail 4-mip cap");

        const auto parsed8 = sed::assets::MatFile::parse(*resampled->indexed8BitMatBytes, &cmp.palette);
        check(!parsed8.isTrueColor() && parsed8.celCount() == 1
                && parsed8.cel(0).width == 256 && parsed8.cel(0).height == 256
                && parsed8.storedMipLevels() <= sed::assets::kRetailMatMipLevels,
            "sky-resample: 256x256 Floyd-Steinberg dithered 8-bit MAT parses cleanly");
    }
}

} // namespace

int main()
{
    testSkyRayMathAndCourtyardRender();
    testSkyValidatorAndPanoramaResampler();

    if (g_failures != 0)
    {
        std::cerr << g_failures << " test failure(s) in sed_sky_panorama_tools_tests\n";
        return 1;
    }
    return 0;
}
