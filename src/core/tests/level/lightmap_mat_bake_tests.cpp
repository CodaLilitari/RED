#include "sed/level/lightmap_mat_bake.hpp"

#include "sed/assets/mat.hpp"
#include "sed/assets/mat_write.hpp"
#include "sed/level/build.hpp"
#include "sed/level/geometry.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <string>
#include <utility>
#include <vector>

namespace
{

using namespace sed;
using namespace sed::level;

int g_failures = 0;

void check(const bool condition, const std::string& message)
{
    if ( !condition )
    {
        ++g_failures;
        std::cerr << "FAIL: " << message << '\n';
    }
}

bool nearF(const float a, const float b, const float eps = 1e-3f)
{
    return std::abs(a - b) <= eps;
}

assets::RgbaImage makeSolidImage(
    const int w, const int h,
    const std::uint8_t r, const std::uint8_t g, const std::uint8_t b,
    const std::uint8_t a = 255u)
{
    assets::RgbaImage img{};
    img.width = w;
    img.height = h;
    img.rgba.resize(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4u);
    for ( std::size_t i = 0; i < static_cast<std::size_t>(w) * static_cast<std::size_t>(h); ++i )
    {
        img.rgba[i * 4u]      = r;
        img.rgba[i * 4u + 1u] = g;
        img.rgba[i * 4u + 2u] = b;
        img.rgba[i * 4u + 3u] = a;
    }
    return img;
}

int findFloorSurface(const Sector& sector)
{
    for ( std::size_t i = 0; i < sector.surfaces.size(); ++i )
    {
        if ( sector.surfaces[i].normal.z > 0.99 )
        {
            return static_cast<int>(i);
        }
    }
    return -1;
}

int findCeilingSurface(const Sector& sector)
{
    for ( std::size_t i = 0; i < sector.surfaces.size(); ++i )
    {
        if ( sector.surfaces[i].normal.z < -0.99 )
        {
            return static_cast<int>(i);
        }
    }
    return -1;
}

Level makeTestRoom(const double size = 4.0)
{
    Level level{};
    level.kind = ProjectType::JKDF2;
    level.header.version = 1;
    level.extendedRgbLightingForJk = true;
    level.uvCoordinateSpace = UvCoordinateSpace::TexturePixels;
    level.materials = { "floor_tile.mat" };
    level.colormaps = { "dflt.cmp" };
    level.masterCMP = "dflt.cmp";

    levelCreateSectorPrimitiveBox(level, SectorPrimitive::Cube, { 0.0, 0.0, 0.0 }, { size, size, size });
    for ( Surface& surf : level.sectors[0].surfaces )
    {
        surf.material = "floor_tile.mat";
        surf.nMat = 0;
        surf.light = 3;
        surf.uScale = 1.0f;
        surf.vScale = 1.0f;
        surf.texVertices.resize(surf.vertices.size());
        for ( std::size_t k = 0; k < surf.vertices.size(); ++k )
        {
            const Vertex& v = level.sectors[0].vertices[static_cast<std::size_t>(surf.vertices[k])];
            // Clean planar pixel UVs matching 64 px/JKU on a 64x64 base tile (4x4 tiles).
            if ( std::abs(surf.normal.z) > 0.9 )
            {
                surf.texVertices[k].u = static_cast<float>(v.x * 64.0);
                surf.texVertices[k].v = static_cast<float>(v.y * 64.0);
            }
            else if ( std::abs(surf.normal.y) > 0.9 )
            {
                surf.texVertices[k].u = static_cast<float>(v.x * 64.0);
                surf.texVertices[k].v = static_cast<float>(v.z * 64.0);
            }
            else
            {
                surf.texVertices[k].u = static_cast<float>(v.y * 64.0);
                surf.texVertices[k].v = static_cast<float>(v.z * 64.0);
            }
            surf.texVertices[k].color = ColorF{ 0.3f, 0.4f, 0.5f, 0.6f };
        }
    }
    return level;
}

std::vector<RayLightingBlocker> makeBoxBlockers(
    const std::int32_t sector,
    const float x0, const float y0, const float z0,
    const float x1, const float y1, const float z1)
{
    const auto quad = [&](RayLightVec a, RayLightVec b, RayLightVec c, RayLightVec d,
                          std::vector<RayLightingBlocker>& out)
    {
        out.push_back(RayLightingBlocker{ sector, RayLightTriangle{ a, b, c } });
        out.push_back(RayLightingBlocker{ sector, RayLightTriangle{ a, c, d } });
    };
    std::vector<RayLightingBlocker> out{};
    quad({ x0, y0, z0 }, { x1, y0, z0 }, { x1, y0, z1 }, { x0, y0, z1 }, out); // -Y
    quad({ x1, y1, z0 }, { x0, y1, z0 }, { x0, y1, z1 }, { x1, y1, z1 }, out); // +Y
    quad({ x0, y1, z0 }, { x0, y0, z0 }, { x0, y0, z1 }, { x0, y1, z1 }, out); // -X
    quad({ x1, y0, z0 }, { x1, y1, z0 }, { x1, y1, z1 }, { x1, y0, z1 }, out); // +X
    quad({ x0, y0, z1 }, { x1, y0, z1 }, { x1, y1, z1 }, { x0, y1, z1 }, out); // +Z
    return out;
}

std::array<std::uint8_t, 3> samplePixel(const assets::RgbaImage& img, const double normU, const double normV)
{
    const int x = std::clamp(static_cast<int>(std::floor(normU * static_cast<double>(img.width))), 0, img.width - 1);
    const int y = std::clamp(static_cast<int>(std::floor(normV * static_cast<double>(img.height))), 0, img.height - 1);
    const std::size_t off = (static_cast<std::size_t>(y) * static_cast<std::size_t>(img.width) + static_cast<std::size_t>(x)) * 4u;
    return { img.rgba[off], img.rgba[off + 1u], img.rgba[off + 2u] };
}

void testSingleQuad3doColumnShadowAndRestore()
{
    Level level = makeTestRoom(4.0);
    const int floorIdx = findFloorSurface(level.sectors[0]);
    check(floorIdx >= 0, "found 4-vertex floor surface");
    const SurfaceRef floorRef{ 0, floorIdx };

    // Light on the west side at (0.6, 2.0, 2.0); 3DO column in center [1.6..2.4] x [1.6..2.4] x [0..4].
    SedLight lamp{};
    lamp.position = { 0.6, 2.0, 2.0 };
    lamp.range = 6.0;
    lamp.intensity = 2.0;
    lamp.color = { 1.0f, 1.0f, 1.0f, 1.0f };
    level.lights.push_back(lamp);

    const auto columnBlockers = makeBoxBlockers(0, 1.6f, 1.6f, 0.0f, 2.4f, 2.4f, 4.0f);
    const assets::RgbaImage whiteBase = makeSolidImage(64, 64, 220u, 220u, 220u);
    const MaterialImageResolver resolver = [&](std::string_view) -> std::optional<assets::RgbaImage>
    {
        return whiteBase;
    };

    const Surface originalFloor = level.sectors[0].surfaces[static_cast<std::size_t>(floorIdx)];

    LightmapMatBakeOptions opts{};
    opts.targets = { floorRef };
    opts.overrideWidth = 64;
    opts.overrideHeight = 64;
    opts.mipmaps = 4;
    opts.supersample = 2;
    opts.edgeDilationPixels = 2;
    opts.rayOptions.samples = 8;
    opts.rayOptions.bounces = 0;
    opts.rayOptions.skyIntensity = 0.0;
    opts.rayOptions.cast3doDirectShadows = true;
    opts.emitPngSidecar = true;

    // 1. Plan-only mode must leave level 100% untouched.
    LightmapMatBakeOptions planOpts = opts;
    planOpts.planOnly = true;
    const auto planned = bakeSurfaceLightmapsToMat(level, planOpts, resolver, {}, columnBlockers);
    check(planned.ok && planned.materials.size() == 1 && planned.surfaces.size() == 1,
        "planOnly bake succeeds and produces full report");
    const auto& postPlanFloor = level.sectors[0].surfaces[static_cast<std::size_t>(floorIdx)];
    bool uvsUnchanged = postPlanFloor.texVertices.size() == originalFloor.texVertices.size();
    for ( std::size_t k = 0; uvsUnchanged && k < originalFloor.texVertices.size(); ++k )
    {
        uvsUnchanged = nearF(postPlanFloor.texVertices[k].u, originalFloor.texVertices[k].u)
            && nearF(postPlanFloor.texVertices[k].v, originalFloor.texVertices[k].v)
            && nearF(postPlanFloor.texVertices[k].color.r, originalFloor.texVertices[k].color.r);
    }
    check(postPlanFloor.material == originalFloor.material && uvsUnchanged,
        "planOnly bake must not mutate the level");

    // 2. Apply bake.
    const auto res = bakeSurfaceLightmapsToMat(level, opts, resolver, {}, columnBlockers);
    check(res.ok && res.materials.size() == 1 && res.surfaces.size() == 1,
        "apply lightmap bake succeeds");
    if ( !res.ok || res.materials.empty() || res.surfaces.empty() )
    {
        return;
    }

    const LightmapBakedMaterial& mat = res.materials[0];
    const LightmapSurfaceReport& rep = res.surfaces[0];
    check(mat.width == 64 && mat.height == 64 && mat.mipmaps == 4 && !mat.oversizedSingleMipEnforced,
        "64x64 baked MAT retains 4 mips without oversized override");
    check(rep.shadowedTexelFraction > 0.05 && rep.shadowedTexelFraction < 0.85,
        "3DO column casts a partial shadow across the 4-vertex floor");

    // Verify lit side (x=0.6 -> normU=0.15, y=2.0 -> normV=0.5) is bright and shadow behind column (x=3.2 -> normU=0.80, y=2.0 -> normV=0.5) is dark!
    const auto litPx = samplePixel(mat.compositeImage, 0.15, 0.50);
    const auto shadowPx = samplePixel(mat.compositeImage, 0.80, 0.50);
    check(litPx[0] > 150u && shadowPx[0] < 10u,
        "single 4-vertex lightmap MAT shows bright unshadowed side ("
        + std::to_string(litPx[0]) + ") and crisp dark 3DO-cast shadow behind column ("
        + std::to_string(shadowPx[0]) + ")");

    // Verify MAT binary parses cleanly as 16-bit RGB565.
    const auto parsedMat = assets::MatFile::parse(mat.matBytes);
    check(parsedMat.isTrueColor() && parsedMat.celCount() == 1
            && parsedMat.cel(0).width == 64 && parsedMat.cel(0).height == 64
            && parsedMat.cel(0).mipmaps.size() == 4u,
        "baked RGB565 MAT parses cleanly with expected dimensions and mipmaps");

    // Verify optional RGBA8 PNG sidecar decodes cleanly and matches composite image.
    check(!mat.pngBytes.empty(), "emitPngSidecar produces non-empty PNG bytes");
    const auto decodedPng = assets::decodePng(std::as_bytes(std::span(mat.pngBytes.data(), mat.pngBytes.size())));
    check(decodedPng.width == 64 && decodedPng.height == 64 && decodedPng.rgba == mat.compositeImage.rgba,
        "emitted RGBA8 PNG sidecar matches composite image identically");

    // Verify surface state: still 4 vertices, Gouraud light=3, unit-white corners, baked MAT assigned.
    const Surface& bakedFloor = level.sectors[0].surfaces[static_cast<std::size_t>(floorIdx)];
    check(bakedFloor.vertices.size() == 4u && bakedFloor.light == 3 && bakedFloor.material == mat.materialName,
        "baked 4-vertex floor retains 4 vertices, Gouraud mode, and baked MAT");
    for ( const TexVertex& tv : bakedFloor.texVertices )
    {
        check(nearF(tv.color.r, 1.0f) && nearF(tv.color.g, 1.0f) && nearF(tv.color.b, 1.0f) && nearF(tv.color.a, 1.0f),
            "baked floor corners are set to unit white");
    }

    // 3. Exact lossless restore via sbak optional section round-trip!
    check(res.sedMetadataSection.has_value(), "bake emits sbak optional section");
    const std::array<assets::SedOptionalSection, 1> sections{ *res.sedMetadataSection };
    const auto roundTrippedBackups = readSedSurfaceBakeBackups(sections);
    check(roundTrippedBackups.size() == 1u, "sbak round-trip recovers UV backup");

    const auto restored = restoreLightmapBakedSurfaces(level, roundTrippedBackups);
    check(restored.ok && restored.restoredSurfaces.size() == 1u && restored.restoredSurfaces[0] == floorRef,
        "restoreLightmapBakedSurfaces succeeds");
    const Surface& restoredFloor = level.sectors[0].surfaces[static_cast<std::size_t>(floorIdx)];
    check(restoredFloor.material == originalFloor.material
            && restoredFloor.nMat == originalFloor.nMat
            && restoredFloor.light == originalFloor.light
            && nearF(restoredFloor.uScale, originalFloor.uScale)
            && nearF(restoredFloor.vScale, originalFloor.vScale)
            && restoredFloor.texVertices.size() == originalFloor.texVertices.size(),
        "restored floor matches original material, scales, and light mode");
    for ( std::size_t k = 0; k < originalFloor.texVertices.size(); ++k )
    {
        check(nearF(restoredFloor.texVertices[k].u, originalFloor.texVertices[k].u)
                && nearF(restoredFloor.texVertices[k].v, originalFloor.texVertices[k].v)
                && nearF(restoredFloor.texVertices[k].color.r, originalFloor.texVertices[k].color.r)
                && nearF(restoredFloor.texVertices[k].color.g, originalFloor.texVertices[k].color.g)
                && nearF(restoredFloor.texVertices[k].color.b, originalFloor.texVertices[k].color.b)
                && nearF(restoredFloor.texVertices[k].color.a, originalFloor.texVertices[k].color.a),
            "restored floor restores original tiled UVs and pre-bake corner colors bit-accurately");
    }
}

void testColoredLightsSkyEmissiveAndToneMap()
{
    Level level = makeTestRoom(4.0);
    const int floorIdx = findFloorSurface(level.sectors[0]);
    const int ceilIdx = findCeilingSurface(level.sectors[0]);
    const SurfaceRef floorRef{ 0, floorIdx };

    SedLight crimson{};
    crimson.position = { 0.4, 2.0, 1.0 };
    crimson.range = 3.0;
    crimson.intensity = 2.0;
    crimson.color = { 1.0f, 0.05f, 0.05f, 1.0f };
    level.lights.push_back(crimson);

    SedLight cyan{};
    cyan.position = { 3.6, 2.0, 1.0 };
    cyan.range = 3.0;
    cyan.intensity = 2.0;
    cyan.color = { 0.05f, 0.85f, 1.0f, 1.0f };
    level.lights.push_back(cyan);

    const assets::RgbaImage whiteBase = makeSolidImage(32, 32, 240u, 240u, 240u);
    const MaterialImageResolver resolver = [&](std::string_view) -> std::optional<assets::RgbaImage>
    {
        return whiteBase;
    };

    LightmapMatBakeOptions opts{};
    opts.targets = { floorRef };
    opts.overrideWidth = 32;
    opts.overrideHeight = 32;
    opts.supersample = 1;
    opts.rayOptions.samples = 8;
    opts.rayOptions.bounces = 1;
    opts.rayOptions.skyIntensity = 0.0;
    opts.setFullyLit = true;

    const auto res = bakeSurfaceLightmapsToMat(level, opts, resolver);
    check(res.ok && res.materials.size() == 1, "colored crimson/cyan lightmap bake succeeds");
    if ( res.ok && !res.materials.empty() )
    {
        const auto westPx = samplePixel(res.materials[0].compositeImage, 0.12, 0.50);
        const auto eastPx = samplePixel(res.materials[0].compositeImage, 0.88, 0.50);
        check(westPx[0] > 140u && westPx[0] > westPx[2] * 2u,
            "west side of lightmap MAT is saturated crimson");
        check(eastPx[2] > 140u && eastPx[2] > eastPx[0] * 2u,
            "east side of lightmap MAT is saturated cyan");
        check(level.sectors[0].surfaces[static_cast<std::size_t>(floorIdx)].light == 0,
            "setFullyLit=true sets baked surface light mode to 0 (FULLYLIT)");
    }

    // Sky-only + Reinhard vs Clamp tone-mapping check.
    Level skyRoom = makeTestRoom(4.0);
    skyRoom.sectors[0].surfaces[static_cast<std::size_t>(ceilIdx)].surfaceFlags |= SF_SkyCeiling;
    LightmapMatBakeOptions skyOpts{};
    skyOpts.targets = { floorRef };
    skyOpts.overrideWidth = 16;
    skyOpts.overrideHeight = 16;
    skyOpts.supersample = 1;
    skyOpts.rayOptions.samples = 16;
    skyOpts.rayOptions.bounces = 0;
    skyOpts.rayOptions.skyColor = { 0.1f, 0.4f, 1.0f, 1.0f };
    skyOpts.rayOptions.skyIntensity = 6.0;
    skyOpts.toneMap = LightmapToneMap::Clamp;
    skyOpts.planOnly = true;

    const auto clampedRes = bakeSurfaceLightmapsToMat(skyRoom, skyOpts, resolver);
    skyOpts.toneMap = LightmapToneMap::Reinhard;
    const auto reinhardRes = bakeSurfaceLightmapsToMat(skyRoom, skyOpts, resolver);
    check(clampedRes.ok && reinhardRes.ok, "sky bake succeeds under both Clamp and Reinhard");
    if ( clampedRes.ok && reinhardRes.ok )
    {
        const auto cPx = samplePixel(clampedRes.materials[0].compositeImage, 0.5, 0.5);
        const auto rPx = samplePixel(reinhardRes.materials[0].compositeImage, 0.5, 0.5);
        check(cPx[2] > cPx[0] * 2u && cPx[2] >= 220u, "sky Clamp saturates blue channel");
        check(rPx[2] > rPx[0] * 2u && rPx[2] < cPx[2], "Reinhard compresses bright sky below hard clamp");
    }
}

void testOversizedMatSingleMip256UvDomainAndSlotBudget()
{
    Level level = makeTestRoom(4.0);
    const int floorIdx = findFloorSurface(level.sectors[0]);
    const SurfaceRef floorRef{ 0, floorIdx };

    SedLight lamp{};
    lamp.position = { 2.0, 2.0, 2.0 };
    lamp.range = 6.0;
    lamp.intensity = 1.0;
    lamp.color = ColorWhite;
    level.lights.push_back(lamp);

    const assets::RgbaImage base = makeSolidImage(64, 64, 200u, 200u, 200u);
    const MaterialImageResolver resolver = [&](std::string_view) -> std::optional<assets::RgbaImage>
    {
        return base;
    };

    LightmapMatBakeOptions opts{};
    opts.targets = { floorRef };
    opts.maxResolution = 512;
    opts.overrideWidth = 512;
    opts.overrideHeight = 512;
    opts.mipmaps = 4; // Must be clamped to 1 for >256px MATs!
    opts.supersample = 1;
    opts.edgeDilationPixels = 0;
    opts.rayOptions.samples = 4;
    opts.rayOptions.bounces = 0;
    opts.rayOptions.skyIntensity = 0.0;
    opts.existingTextureSlotCount = kStd3dMaxTextures - 1;

    const auto res = bakeSurfaceLightmapsToMat(level, opts, resolver);
    check(res.ok && res.materials.size() == 1 && res.surfaces.size() == 1,
        "512x512 lightmap bake succeeds");
    if ( res.ok && !res.materials.empty() )
    {
        const auto& mat = res.materials[0];
        check(mat.width == 512 && mat.height == 512 && mat.mipmaps == 1
                && mat.oversizedSingleMipEnforced,
            ">256px lightmap MAT enforces 1 stored mip");
        check(mat.uvDomainWidth == kOversizedMatUvDomain && mat.uvDomainHeight == kOversizedMatUvDomain,
            ">256px lightmap MAT reports 256-UV normalization domain");
        check(!res.warnings.empty(), ">256px lightmap MAT emits single-mip advisory warning");
        check(res.addedTextureSlots == 1
                && res.projectedTotalTextureSlots == kStd3dMaxTextures
                && !res.exceedsStd3dMaxTextures,
            "512x512 1-mip MAT adds exactly 1 slot and fits at 4096 boundary");

        float maxU = 0.0f;
        float maxV = 0.0f;
        for ( const TexVertex& tv : level.sectors[0].surfaces[static_cast<std::size_t>(floorIdx)].texVertices )
        {
            maxU = std::max(maxU, tv.u);
            maxV = std::max(maxV, tv.v);
        }
        check(nearF(maxU, 256.0f, 1.0f) && nearF(maxV, 256.0f, 1.0f),
            "512x512 TexturePixels UVs span [0..256] matching std3D_GetValidDimension");
    }

    // Overflow budget check (existing == 4096 -> projected 4100 > 4096 with 64x64 4-mip MAT).
    Level overflowLvl = makeTestRoom(4.0);
    overflowLvl.lights.push_back(lamp);
    opts.existingTextureSlotCount = kStd3dMaxTextures;
    opts.overrideWidth = 64;
    opts.overrideHeight = 64;
    opts.mipmaps = 4;
    opts.planOnly = true;
    const auto overRes = bakeSurfaceLightmapsToMat(overflowLvl, opts, resolver);
    check(overRes.ok && overRes.addedTextureSlots == 4
            && overRes.projectedTotalTextureSlots == kStd3dMaxTextures + 4
            && overRes.exceedsStd3dMaxTextures,
        "STD3D_MAX_TEXTURES overflow is accurately detected and reported");
}

void testTriangleEdgeDilationDeduplicationAndRefusals()
{
    // 1. Triangle face with edge dilation has no black gutter pixels near hypotenuse.
    Level level = makeTestRoom(4.0);
    const int floorIdx = findFloorSurface(level.sectors[0]);
    Surface& triFloor = level.sectors[0].surfaces[static_cast<std::size_t>(floorIdx)];
    triFloor.vertices.pop_back();
    triFloor.texVertices.pop_back();

    SedLight lamp{};
    lamp.position = { 2.0, 2.0, 2.0 };
    lamp.range = 6.0;
    lamp.intensity = 1.0;
    lamp.color = ColorWhite;
    level.lights.push_back(lamp);

    const assets::RgbaImage base = makeSolidImage(32, 32, 200u, 180u, 160u);
    const MaterialImageResolver resolver = [&](std::string_view) -> std::optional<assets::RgbaImage>
    {
        return base;
    };

    LightmapMatBakeOptions opts{};
    opts.targets = { SurfaceRef{ 0, floorIdx } };
    opts.overrideWidth = 32;
    opts.overrideHeight = 32;
    opts.supersample = 1;
    opts.edgeDilationPixels = 4;
    opts.rayOptions.samples = 4;
    opts.rayOptions.bounces = 0;
    opts.rayOptions.skyIntensity = 0.0;

    const auto countNonBlack = [](const assets::RgbaImage& img) -> std::size_t
    {
        std::size_t nonBlack = 0;
        for ( std::size_t i = 0; i < img.rgba.size(); i += 4u )
        {
            if ( img.rgba[i] > 10u || img.rgba[i + 1u] > 10u || img.rgba[i + 2u] > 10u )
            {
                ++nonBlack;
            }
        }
        return nonBlack;
    };

    // Bounded O(W*H) BFS dilation: edgeDilationPixels=4 fills a 4-pixel collar around the
    // triangle hypotenuse (more non-black pixels than edgeDilationPixels=0) without flooding
    // exterior pixels beyond 4 pixels from the triangle boundary.
    opts.edgeDilationPixels = 0;
    Level levelNoDilate = level;
    const auto triRes0 = bakeSurfaceLightmapsToMat(levelNoDilate, opts, resolver);
    check(triRes0.ok && !triRes0.materials.empty(), "triangular face bake with edgeDilationPixels=0 succeeds");

    opts.edgeDilationPixels = 4;
    const auto triRes = bakeSurfaceLightmapsToMat(level, opts, resolver);
    check(triRes.ok && !triRes.materials.empty(), "triangular face lightmap bake with edgeDilationPixels=4 succeeds");
    if ( triRes0.ok && triRes.ok && !triRes0.materials.empty() && !triRes.materials.empty() )
    {
        const std::size_t nonBlack0 = countNonBlack(triRes0.materials[0].compositeImage);
        const std::size_t nonBlack4 = countNonBlack(triRes.materials[0].compositeImage);
        check(nonBlack4 > nonBlack0 + 40u,
            "edgeDilationPixels=4 dilates a collar around the triangle boundary to prevent seam bleed");
        check(nonBlack4 < static_cast<std::size_t>(32 * 32),
            "edgeDilationPixels=4 stops at 4 rings instead of flooding far exterior corners");
    }

    // 2. Failure-atomic refusals: sky surface, invalid index, missing material.
    Level badLvl = makeTestRoom(4.0);
    const int ceilIdx = findCeilingSurface(badLvl.sectors[0]);
    badLvl.sectors[0].surfaces[static_cast<std::size_t>(ceilIdx)].surfaceFlags |= SF_SkyCeiling;
    opts.targets = { SurfaceRef{ 0, ceilIdx } };
    check(!bakeSurfaceLightmapsToMat(badLvl, opts, resolver).ok,
        "baking a sky surface must refuse");

    opts.targets = { SurfaceRef{ 99, 0 } };
    check(!bakeSurfaceLightmapsToMat(badLvl, opts, resolver).ok,
        "baking an out-of-range sector must refuse");

    opts.targets = { SurfaceRef{ 0, floorIdx } };
    const MaterialImageResolver missingResolver = [](std::string_view) -> std::optional<assets::RgbaImage>
    {
        return std::nullopt;
    };
    check(!bakeSurfaceLightmapsToMat(badLvl, opts, missingResolver).ok,
        "missing base MAT image must refuse atomically");
}

void testDeduplicationEmissiveAndRebakeWithPriorBackups()
{
    // 1. Content-addressed deduplication across two identical rooms.
    Level twoRooms = makeTestRoom(4.0);
    const std::int32_t sec1 = levelCreateSectorPrimitiveBox(twoRooms, SectorPrimitive::Cube, { 10.0, 0.0, 0.0 }, { 14.0, 4.0, 4.0 });
    check(sec1 == 1, "created second identical room");
    for ( Surface& surf : twoRooms.sectors[1].surfaces )
    {
        surf.material = "floor_tile.mat";
        surf.nMat = 0;
        surf.light = 3;
        surf.texVertices.resize(surf.vertices.size());
        for ( std::size_t k = 0; k < surf.vertices.size(); ++k )
        {
            const Vertex& v = twoRooms.sectors[1].vertices[static_cast<std::size_t>(surf.vertices[k])];
            surf.texVertices[k].u = static_cast<float>((v.x - 10.0) * 64.0);
            surf.texVertices[k].v = static_cast<float>(v.y * 64.0);
            surf.texVertices[k].color = ColorWhite;
        }
    }
    SedLight l0{};
    l0.position = { 2.0, 2.0, 2.0 };
    l0.range = 6.0;
    l0.intensity = 1.5;
    l0.color = ColorWhite;
    twoRooms.lights.push_back(l0);

    SedLight l1 = l0;
    l1.position = { 12.0, 2.0, 2.0 };
    twoRooms.lights.push_back(l1);

    const int floor0 = findFloorSurface(twoRooms.sectors[0]);
    const int floor1 = findFloorSurface(twoRooms.sectors[1]);
    const assets::RgbaImage base = makeSolidImage(32, 32, 200u, 200u, 200u);
    const MaterialImageResolver resolver = [&](std::string_view) -> std::optional<assets::RgbaImage>
    {
        return base;
    };

    LightmapMatBakeOptions dupOpts{};
    dupOpts.targets = { SurfaceRef{ 0, floor0 }, SurfaceRef{ 1, floor1 } };
    dupOpts.overrideWidth = 32;
    dupOpts.overrideHeight = 32;
    dupOpts.mipmaps = 3;
    dupOpts.supersample = 1;
    dupOpts.rayOptions.samples = 4;
    dupOpts.rayOptions.bounces = 0;
    dupOpts.rayOptions.skyIntensity = 0.0;

    const auto dupRes = bakeSurfaceLightmapsToMat(twoRooms, dupOpts, resolver);
    check(dupRes.ok && dupRes.materials.size() == 1u && dupRes.surfaces.size() == 2u
            && !dupRes.surfaces[0].deduplicated && dupRes.surfaces[1].deduplicated
            && dupRes.surfaces[0].bakedMaterialName == dupRes.surfaces[1].bakedMaterialName
            && dupRes.addedTextureSlots == 3,
        "identical lightmap bakes deduplicate to 1 MAT and charge texture slots once");

    // 2. Emissive surface illumination (zero editor lights!).
    Level emisRoom = makeTestRoom(4.0);
    const int eFloor = findFloorSurface(emisRoom.sectors[0]);
    int eWall = -1;
    for ( std::size_t i = 0; i < emisRoom.sectors[0].surfaces.size(); ++i )
    {
        if ( emisRoom.sectors[0].surfaces[i].normal.x > 0.99 )
        {
            eWall = static_cast<int>(i);
            break;
        }
    }
    check(eWall >= 0, "found emissive west wall");
    std::vector<RayLightingMaterial> rayMats{
        RayLightingMaterial{ 0, eWall, ColorWhite, false, ColorF{ 2.0f, 1.2f, 0.1f, 1.0f } }
    };
    LightmapMatBakeOptions emisOpts{};
    emisOpts.targets = { SurfaceRef{ 0, eFloor } };
    emisOpts.overrideWidth = 16;
    emisOpts.overrideHeight = 16;
    emisOpts.supersample = 1;
    emisOpts.rayOptions.samples = 16;
    emisOpts.rayOptions.bounces = 1;
    emisOpts.rayOptions.skyIntensity = 0.0;
    const auto emisRes = bakeSurfaceLightmapsToMat(emisRoom, emisOpts, resolver, rayMats);
    check(emisRes.ok && emisRes.surfaces.size() == 1u
            && emisRes.surfaces[0].meanIrradianceR > 0.1
            && emisRes.surfaces[0].meanIrradianceR > emisRes.surfaces[0].meanIrradianceB * 3.0,
        "emissive wall illuminates lightmap MAT with warm golden radiance");

    // 3. Re-baking with priorBackups samples pristine base MAT rather than previously baked MAT.
    Level rebakeLvl = makeTestRoom(4.0);
    const int rFloor = findFloorSurface(rebakeLvl.sectors[0]);
    SedLight dimLight{};
    dimLight.position = { 2.0, 2.0, 2.0 };
    dimLight.range = 6.0;
    dimLight.intensity = 0.2;
    dimLight.color = ColorWhite;
    rebakeLvl.lights.push_back(dimLight);

    LightmapMatBakeOptions rbOpts{};
    rbOpts.targets = { SurfaceRef{ 0, rFloor } };
    rbOpts.overrideWidth = 16;
    rbOpts.overrideHeight = 16;
    rbOpts.supersample = 1;
    rbOpts.rayOptions.samples = 4;
    rbOpts.rayOptions.bounces = 0;
    rbOpts.rayOptions.skyIntensity = 0.0;

    const auto pass1 = bakeSurfaceLightmapsToMat(rebakeLvl, rbOpts, resolver);
    check(pass1.ok, "rebake pass 1 succeeds");
    // Now brighten light to full and re-bake using pass1.uvBackups (resolver ONLY knows "floor_tile.mat"!).
    rebakeLvl.lights[0].intensity = 2.0;
    rbOpts.priorBackups = pass1.uvBackups;
    const MaterialImageResolver strictBaseResolver = [&](std::string_view name) -> std::optional<assets::RgbaImage>
    {
        if ( name == "floor_tile.mat" )
        {
            return base;
        }
        return std::nullopt;
    };
    const auto pass2 = bakeSurfaceLightmapsToMat(rebakeLvl, rbOpts, strictBaseResolver);
    check(pass2.ok && pass2.surfaces[0].originalMaterial == "floor_tile.mat"
            && pass2.surfaces[0].meanIrradianceR > pass1.surfaces[0].meanIrradianceR * 4.0,
        "rebake with priorBackups samples original base MAT and keeps pristine sbak provenance");
}

void testJkExtendedRgbAffectArchFlagAndRgbIntensityLightmap()
{
    Level level = makeTestRoom(4.0);
    level.kind = ProjectType::JKDF2;
    level.extendedRgbLightingForJk = true;
    const int floorIdx = findFloorSurface(level.sectors[0]);
    check(floorIdx >= 0, "found floor surface for lightmap LF_AffectArchThings regression");

    SedLight archRgbLight{};
    archRgbLight.position = { 2.0, 2.0, 2.0 };
    archRgbLight.range = 6.0;
    archRgbLight.intensity = 0.0;
    archRgbLight.rgbIntensity = 2.0;
    archRgbLight.flags = LF_AffectArchThings; // 0x20: must NOT be treated as LF_Multiply on JK extended RGB!
    archRgbLight.color = { 1.0f, 0.15f, 0.1f, 1.0f };
    level.lights.push_back(archRgbLight);

    const assets::RgbaImage base = makeSolidImage(32, 32, 200u, 200u, 200u);
    const MaterialImageResolver resolver = [&](std::string_view) -> std::optional<assets::RgbaImage>
    {
        return base;
    };

    LightmapMatBakeOptions opts{};
    opts.targets = { SurfaceRef{ 0, floorIdx } };
    opts.overrideWidth = 16;
    opts.overrideHeight = 16;
    opts.supersample = 1;
    opts.rayOptions.samples = 4;
    opts.rayOptions.bounces = 0;
    opts.rayOptions.skyIntensity = 0.0;

    const auto res = bakeSurfaceLightmapsToMat(level, opts, resolver);
    check(res.ok && res.surfaces.size() == 1u
            && res.surfaces[0].meanIrradianceR > 0.25
            && res.surfaces[0].meanIrradianceR > res.surfaces[0].meanIrradianceB * 3.0,
        "lightmap bake on JKDF2 extended-RGB honors LF_AffectArchThings (0x20) and rgbIntensity");
}

/** Four plain quarters: red and green over blue and white. */
assets::RgbaImage makeQuarters(const int side)
{
    assets::RgbaImage img = makeSolidImage(side, side, 0u, 0u, 0u);
    for ( int y = 0; y < side; ++y )
    {
        for ( int x = 0; x < side; ++x )
        {
            const bool right = x >= side / 2;
            const bool low = y >= side / 2;
            auto* texel = &img.rgba[(static_cast<std::size_t>(y) * static_cast<std::size_t>(side)
                + static_cast<std::size_t>(x)) * 4u];
            texel[0] = right == low ? 220u : 0u;
            texel[1] = right ? 220u : 0u;
            texel[2] = low ? 220u : 0u;
        }
    }
    return img;
}

/** Bakes a floor that shows one copy of a quartered MAT, then one whose result is over 256 pixels wide. */
void checkLargeMatFloor(const ProjectType kind, const UvCoordinateSpace space, const int side)
{
    const bool normalized = space == UvCoordinateSpace::Normalized;
    // OpenJKDF2 and its relatives cover a side with at most 256 units. IJIM stores whole pictures, and OpenJedaii
    // draws DroidWorks with its software renderer, which counts every pixel.
    const bool atMost256 = kind == ProjectType::JKDF2 || kind == ProjectType::MOTS;
    const auto units = [&](const int pixels) { return atMost256 ? std::min(pixels, 256) : pixels; };
    const std::string where = " (game " + std::to_string(static_cast<int>(kind))
        + (normalized ? ", normalized level)" : ", pixel level)");

    SedLight lamp{};
    lamp.position = { 2.0, 2.0, 2.0 };
    lamp.range = 40.0;
    lamp.intensity = 4.0;
    lamp.color = ColorWhite;

    LightmapMatBakeOptions opts{};
    opts.supersample = 1;
    opts.edgeDilationPixels = 0;
    opts.rayOptions.samples = 4;
    opts.rayOptions.bounces = 0;
    opts.rayOptions.skyIntensity = 0.0;
    opts.overrideWidth = 64;
    opts.overrideHeight = 64;

    // The test room's floor runs from 0 to 256 units each way.
    const auto roomWithFloor = [&](const double divide)
    {
        Level level = makeTestRoom(4.0);
        level.kind = kind;
        level.uvCoordinateSpace = space;
        level.lights.push_back(lamp);
        const int floorIdx = findFloorSurface(level.sectors[0]);
        opts.targets = { SurfaceRef{ 0, floorIdx } };
        for ( TexVertex& corner : level.sectors[0].surfaces[static_cast<std::size_t>(floorIdx)].texVertices )
        {
            corner.u = static_cast<float>(corner.u / divide);
            corner.v = static_cast<float>(corner.v / divide);
        }
        return level;
    };

    Level level = roomWithFloor(256.0 / units(side) * (normalized ? side : 1));
    const assets::RgbaImage quarters = makeQuarters(side);
    const auto res = bakeSurfaceLightmapsToMat(level, opts,
        [&](std::string_view) -> std::optional<assets::RgbaImage> { return quarters; });
    check(res.ok && res.materials.size() == 1, "quartered floor bakes" + where + ": " + res.error);
    if ( res.ok && !res.materials.empty() )
    {
        std::string seen;
        for ( const auto& [u, v] : { std::pair{ .25, .25 }, { .75, .25 }, { .25, .75 }, { .75, .75 } } )
        {
            const auto px = samplePixel(res.materials[0].compositeImage, u, v);
            seen += px[0] > 60 && px[1] > 60 ? 'W' : px[0] > 60 ? 'R' : px[1] > 60 ? 'G' : px[2] > 60 ? 'B' : '.';
        }
        check(seen == "RGBW", "a " + std::to_string(side) + " base MAT is baked once over "
            + std::to_string(units(side)) + " units" + where + ", quarters " + seen);
    }

    Level wide = roomWithFloor(1.0);
    const assets::RgbaImage grey = makeSolidImage(64, 64, 200u, 200u, 200u);
    opts.overrideWidth = 1024;
    opts.overrideHeight = 128;
    const auto wideRes = bakeSurfaceLightmapsToMat(wide, opts,
        [&](std::string_view) -> std::optional<assets::RgbaImage> { return grey; });
    check(wideRes.ok, "wide lightmap bakes" + where + ": " + wideRes.error);
    // The units that JKL export writes: normalized values are multiplied by the MAT's full side.
    float maxU = 0.0f;
    float maxV = 0.0f;
    for ( const TexVertex& corner :
        wide.sectors[0].surfaces[static_cast<std::size_t>(opts.targets[0].surface)].texVertices )
    {
        maxU = std::max(maxU, corner.u * (normalized ? 1024.0f : 1.0f));
        maxV = std::max(maxV, corner.v * (normalized ? 128.0f : 1.0f));
    }
    check(nearF(maxU, static_cast<float>(units(1024)), 0.01f) && nearF(maxV, 128.0f, 0.01f),
        "a 1024x128 lightmap covers " + std::to_string(units(1024)) + "x128 exported units" + where + ", got "
            + std::to_string(maxU) + "x" + std::to_string(maxV));
    check(wideRes.materials.size() == 1 && wideRes.materials[0].uvDomainWidth == units(1024)
            && wideRes.materials[0].uvDomainHeight == 128,
        "the bake reports the units that its result covers" + where);
}

void testLargeMatsKeepTheSizeTheEngineShows()
{
    for ( const int side : { 256, 512 } )
    {
        checkLargeMatFloor(ProjectType::JKDF2, UvCoordinateSpace::TexturePixels, side);
        checkLargeMatFloor(ProjectType::JKDF2, UvCoordinateSpace::Normalized, side);
        checkLargeMatFloor(ProjectType::MOTS, UvCoordinateSpace::Normalized, side);
        checkLargeMatFloor(ProjectType::IJIM, UvCoordinateSpace::Normalized, side);
        checkLargeMatFloor(ProjectType::DroidWorks, UvCoordinateSpace::Normalized, side);
        checkLargeMatFloor(ProjectType::DroidWorks, UvCoordinateSpace::TexturePixels, side);
    }
}

} // namespace

int main()
{
    testSingleQuad3doColumnShadowAndRestore();
    testColoredLightsSkyEmissiveAndToneMap();
    testOversizedMatSingleMip256UvDomainAndSlotBudget();
    testTriangleEdgeDilationDeduplicationAndRefusals();
    testDeduplicationEmissiveAndRebakeWithPriorBackups();
    testJkExtendedRgbAffectArchFlagAndRgbIntensityLightmap();
    testLargeMatsKeepTheSizeTheEngineShows();

    std::cout << "lightmap_mat_bake_tests failures=" << g_failures << '\n';
    return g_failures == 0 ? 0 : 1;
}
