#include "sed/level/surface_texture_bake.hpp"

#include "sed/level/build.hpp"
#include "sed/level/geometry.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <string>
#include <vector>

namespace
{

int g_failures = 0;

void check(const bool cond, const std::string& msg)
{
    if ( !cond )
    {
        ++g_failures;
        std::cerr << "FAIL: " << msg << '\n';
    }
}

bool nearEq(const double a, const double b, const double eps = 1e-4)
{
    return std::abs(a - b) <= eps;
}

sed::assets::RgbaImage makeSolidImage(const int w, const int h, const std::uint8_t r, const std::uint8_t g, const std::uint8_t b, const std::uint8_t a = 255u)
{
    sed::assets::RgbaImage img{};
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

sed::assets::RgbaImage makeCheckerBaseImage(const int w, const int h)
{
    sed::assets::RgbaImage img{};
    img.width = w;
    img.height = h;
    img.rgba.resize(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4u);
    for ( int y = 0; y < h; ++y )
    {
        for ( int x = 0; x < w; ++x )
        {
            const bool dark = ((x / 8) + (y / 8)) % 2 == 0;
            const std::size_t off = (static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x)) * 4u;
            img.rgba[off]      = dark ? 40u : 120u;
            img.rgba[off + 1u] = dark ? 50u : 130u;
            img.rgba[off + 2u] = dark ? 60u : 140u;
            img.rgba[off + 3u] = 255u;
        }
    }
    return img;
}

void testStampDecalBrushAndRestoreTiledUv()
{
    sed::Level level{};
    level.kind = sed::ProjectType::JKDF2;
    level.uvCoordinateSpace = sed::UvCoordinateSpace::TexturePixels;
    level.materials = { "wall_tile.mat", "moss_tile.mat" };

    const sed::Sector cubeShape = sed::level::makeSectorPrimitiveShape(level.kind, sed::level::SectorPrimitive::Cube);
    const std::int32_t secIdx = sed::level::levelCreateSectorFromShapeBox(level, cubeShape, { 0.0, 0.0, 0.0 }, { 2.0, 2.0, 2.0 });
    check(secIdx == 0, "created 2x2x2 room sector");

    // Pick a vertical wall face and set explicit 2x2 tiled UVs [0..128] x [0..128] on a 64x64 base MAT.
    std::int32_t wallSurfIdx = -1;
    for ( std::size_t i = 0; i < level.sectors[0].surfaces.size(); ++i )
    {
        const sed::TVector n = sed::level::surfaceCalcNormalNewell(level.sectors[0], level.sectors[0].surfaces[i]);
        if ( std::abs(n.y) > 0.9 && n.y > 0.0 ) // y=0 wall with inward normal +Y
        {
            wallSurfIdx = static_cast<std::int32_t>(i);
            break;
        }
    }
    check(wallSurfIdx >= 0, "found y=0 wall surface");
    const sed::SurfaceRef target{ 0, wallSurfIdx };

    {
        sed::Surface& surf = level.sectors[0].surfaces[static_cast<std::size_t>(wallSurfIdx)];
        surf.material = "wall_tile.mat";
        surf.nMat = 0;
        surf.uScale = 1.5f;
        surf.vScale = 1.25f;
        surf.texVertices.resize(surf.vertices.size());
        for ( std::size_t k = 0; k < surf.vertices.size(); ++k )
        {
            const sed::Vertex& v = level.sectors[0].vertices[static_cast<std::size_t>(surf.vertices[k])];
            surf.texVertices[k].u = static_cast<float>(v.x * 64.0); // 0..128 (2 tiles)
            surf.texVertices[k].v = static_cast<float>(v.z * 64.0); // 0..128 (2 tiles)
            surf.texVertices[k].color = { 0.8f, 0.75f, 0.7f, 1.0f };
        }
    }

    const std::vector<sed::TexVertex> originalTiledUvs =
        level.sectors[0].surfaces[static_cast<std::size_t>(wallSurfIdx)].texVertices;

    const sed::assets::RgbaImage baseWall = makeCheckerBaseImage(64, 64);
    const sed::assets::RgbaImage mossImg = makeSolidImage(32, 32, 30, 180, 40, 255);

    // Alpha-keyed blast mark decal: transparent outer border (alpha=0), solid bright orange core (alpha=255)
    sed::assets::RgbaImage blastDecal = makeSolidImage(16, 16, 0, 0, 0, 0);
    for ( int y = 4; y < 12; ++y )
    {
        for ( int x = 4; x < 12; ++x )
        {
            const std::size_t off = (static_cast<std::size_t>(y) * 16u + static_cast<std::size_t>(x)) * 4u;
            blastDecal.rgba[off]      = 248u;
            blastDecal.rgba[off + 1u] = 120u;
            blastDecal.rgba[off + 2u] = 16u;
            blastDecal.rgba[off + 3u] = 255u;
        }
    }

    const sed::level::MaterialImageResolver resolver = [&](const std::string_view name) -> std::optional<sed::assets::RgbaImage>
    {
        if ( name == "wall_tile.mat" ) return baseWall;
        if ( name == "moss_tile.mat" ) return mossImg;
        return std::nullopt;
    };

    sed::level::DecalStampOptions stampOpts{};
    stampOpts.overrideWidth = 128;
    stampOpts.overrideHeight = 128;
    stampOpts.mipmaps = 4;

    sed::level::ProjectedSurfaceDecal decal{};
    decal.image = blastDecal;
    decal.worldCenter = { 1.0, 0.25, 1.0 }; // 0.25 JKU off wall -> projects orthogonally onto (1.0, 0.0, 1.0)!
    decal.widthJku = 0.5;
    decal.heightJku = 0.5;
    decal.opacity = 1.0;
    stampOpts.decals.push_back(decal);

    // Also paint a soft radial moss stroke in the bottom-left corner (0.25, 0.0, 0.25)
    sed::level::RadialBrushStroke stroke{};
    stroke.worldCenter = { 0.25, 0.0, 0.25 };
    stroke.radiusJku = 0.2;
    stroke.brushMaterial = "moss_tile.mat";
    stroke.strength = 1.0;
    stampOpts.strokes.push_back(stroke);

    const std::size_t sectorCountBefore = level.sectors.size();
    const std::size_t surfCountBefore = level.sectors[0].surfaces.size();

    const auto res = sed::level::levelStampSurfaceDecal(level, target, stampOpts, resolver);
    check(res.ok, "levelStampSurfaceDecal succeeds: " + res.error);
    check(level.sectors.size() == sectorCountBefore && level.sectors[0].surfaces.size() == surfCountBefore,
        "zero coplanar geometry added (zero retail z-fighting)");

    // Verify valid 16-bit RGB565 MAT with 4 mipmaps
    check(res.parsedMat.isTrueColor() && res.parsedMat.bitsPerPixel() == 16u, "baked MAT is 16-bit RGB565 truecolor");
    check(res.parsedMat.storedMipLevels() == 4 && res.parsedMat.mipLimitNote().empty(), "baked MAT stores 4 retail-safe mipmaps");
    check(res.width == 128 && res.height == 128, "baked MAT resolution is 128x128");

    // Verify center pixel (64, 64 -> world (1.0, 0, 1.0)) has solid orange blast decal
    {
        const std::size_t centerOff = (64u * 128u + 64u) * 4u;
        check(res.compositeImage.rgba[centerOff] == 248u
            && res.compositeImage.rgba[centerOff + 1u] == 120u
            && res.compositeImage.rgba[centerOff + 2u] == 16u,
            "solid decal core composites cleanly at projected world center");
    }

    // Verify transparent decal border (pixel (52, 52): inside 0.5 JKU box [48..80] but in alpha=0 ring) preserves checker base MAT!
    {
        const std::size_t ringOff = (52u * 128u + 52u) * 4u;
        const bool dark = ((52 / 8) + (52 / 8)) % 2 == 0;
        check(res.compositeImage.rgba[ringOff] == (dark ? 40u : 120u)
            && res.compositeImage.rgba[ringOff + 1u] == (dark ? 50u : 130u)
            && res.compositeImage.rgba[ringOff + 2u] == (dark ? 60u : 140u),
            "transparent decal pixels preserve underlying tiled base MAT exactly");
    }

    // Verify radial brush stroke center (16, 16 -> world (0.25, 0, 0.25)) blended secondary moss MAT
    {
        const std::size_t strokeOff = (16u * 128u + 16u) * 4u;
        check(res.compositeImage.rgba[strokeOff + 1u] > 165u, "radial soft-brush stroke painted secondary moss MAT");
    }

    // Verify face UVs remapped to [0..128] x [0..128] texels
    {
        const sed::Surface& surf = level.sectors[0].surfaces[static_cast<std::size_t>(wallSurfIdx)];
        check(surf.material == res.bakedMaterialName, "surface material assigned to baked MAT");
        float minU = 1e9f, maxU = -1e9f, minV = 1e9f, maxV = -1e9f;
        for ( const auto& tv : surf.texVertices )
        {
            minU = std::min(minU, tv.u);
            maxU = std::max(maxU, tv.u);
            minV = std::min(minV, tv.v);
            maxV = std::max(maxV, tv.v);
        }
        check(nearEq(minU, 0.0) && nearEq(maxU, 128.0) && nearEq(minV, 0.0) && nearEq(maxV, 128.0),
            "remapped face UVs span [0..W]x[0..H] texels");
    }

    // Verify .sed optional section ('sbak') round-trip & non-destructive restore to original tiled UVs
    const auto decodedBackups = sed::level::readSedSurfaceBakeBackups(
        std::span<const sed::assets::SedOptionalSection>(&res.sedMetadataSection, 1u));
    check(decodedBackups.size() == 1, "sbak optional .sed metadata section round-trips");

    check(sed::level::levelRestoreTiledSurfaceUv(level, target, decodedBackups),
        "levelRestoreTiledSurfaceUv restores from decoded .sed backup");
    {
        const sed::Surface& surf = level.sectors[0].surfaces[static_cast<std::size_t>(wallSurfIdx)];
        check(surf.material == "wall_tile.mat" && surf.nMat == 0, "restored original tiled material");
        check(nearEq(surf.uScale, 1.5) && nearEq(surf.vScale, 1.25), "restored original uScale/vScale");
        for ( std::size_t k = 0; k < originalTiledUvs.size(); ++k )
        {
            check(nearEq(surf.texVertices[k].u, originalTiledUvs[k].u)
                && nearEq(surf.texVertices[k].v, originalTiledUvs[k].v),
                "restored original tiled UV corner " + std::to_string(k));
        }
    }
}

void testThreeLayerTerrainAtlasBakeUpTo2048()
{
    sed::level::TerrainParameters terrain{};
    terrain.columns = 2;
    terrain.rows = 2;
    terrain.cellSize = 1.0;
    terrain.headroom = 2.0;
    terrain.heights = { 0.0, 0.2, 0.1, 0.4 };

    // 3x3 = 9 vertex weights for 3 distinct RGB layers: Red (layer 0), Green (layer 1), Blue (layer 2)
    sed::level::TerrainPaintLayer redLayer{};
    redLayer.name = "red_dirt";
    redLayer.texture = makeSolidImage(16, 16, 248, 0, 0);
    redLayer.tilesPerCell = 2.0;
    redLayer.vertexWeights = {
        1.0, 0.0, 0.0,
        0.0, 0.0, 0.0,
        0.0, 0.0, 0.0,
    };

    sed::level::TerrainPaintLayer greenLayer{};
    greenLayer.name = "green_grass";
    greenLayer.texture = makeSolidImage(16, 16, 0, 252, 0);
    greenLayer.tilesPerCell = 2.0;
    greenLayer.vertexWeights = {
        0.0, 0.0, 1.0,
        0.0, 1.0, 0.0,
        0.0, 0.0, 0.0,
    };

    sed::level::TerrainPaintLayer blueLayer{};
    blueLayer.name = "blue_slate";
    blueLayer.texture = makeSolidImage(16, 16, 0, 0, 248);
    blueLayer.tilesPerCell = 2.0;
    blueLayer.vertexWeights = {
        0.0, 1.0, 0.0,
        1.0, 0.0, 1.0,
        1.0, 1.0, 1.0,
    };

    const std::vector<sed::level::TerrainPaintLayer> layers{ redLayer, greenLayer, blueLayer };

    // 1. Test 256x256 3-layer splat
    const auto res256 = sed::level::bakeMultiLayerTerrainAtlas(terrain, layers, 256);
    check(res256.ok, "256x256 3-layer terrain atlas bake succeeds: " + res256.error);
    check(res256.mat.isTrueColor() && res256.mat.bitsPerPixel() == 16u && res256.mat.storedMipLevels() == 4,
        "256x256 terrain MAT is 16-bit RGB565 with 4 mipmaps");

    // Near vertex (0,0) -> pixel (0,0): dominated by Red layer 0
    check(res256.compositeImage.rgba[0] > 230u && res256.compositeImage.rgba[1] < 20u && res256.compositeImage.rgba[2] < 20u,
        "corner (0,0) interpolates Red layer");
    // Near center vertex (1,1) -> pixel (128, 128): dominated by Green layer 1
    {
        const std::size_t midOff = (128u * 256u + 128u) * 4u;
        check(res256.compositeImage.rgba[midOff + 1u] > 230u && res256.compositeImage.rgba[midOff] < 20u,
            "center vertex (1,1) interpolates Green layer");
    }
    // Near top-right vertex (2,2) -> pixel (255, 255): ~127/128 Blue + 1/128 Green from (1,1); and pixel (0, 255) in all-Blue triangle is exact 248!
    {
        const std::size_t trOff = (255u * 256u + 255u) * 4u;
        check(res256.compositeImage.rgba[trOff + 2u] >= 245u
            && res256.compositeImage.rgba[trOff] == 0u
            && res256.compositeImage.rgba[trOff + 1u] <= 4u,
            "top-right vertex (2,2) interpolates Blue layer");
        const std::size_t tlOff = (255u * 256u + 0u) * 4u;
        check(res256.compositeImage.rgba[tlOff + 2u] == 248u
            && res256.compositeImage.rgba[tlOff] == 0u
            && res256.compositeImage.rgba[tlOff + 1u] == 0u,
            "all-Blue triangle vertex (0,2) is exact pure Blue (248)");
    }
    // Midpoint along cell (0,0) diagonal between (0,0) Red and (1,1) Green -> pixel (64, 64): ~50% Red + ~50% Green, 0% Blue!
    {
        const std::size_t diagOff = (64u * 256u + 64u) * 4u;
        check(res256.compositeImage.rgba[diagOff] > 110u
            && res256.compositeImage.rgba[diagOff + 1u] > 110u
            && res256.compositeImage.rgba[diagOff + 2u] == 0u,
            "cell diagonal barycentrically interpolates Red+Green without Blue bleed");
    }

    // 2. Test max 2048x2048 RGB565 terrain atlas bake + decode
    const auto res2048 = sed::level::bakeMultiLayerTerrainAtlas(terrain, layers, 2048);
    check(res2048.ok, "2048x2048 terrain atlas bake succeeds: " + res2048.error);
    check(res2048.width == 2048 && res2048.height == 2048 && res2048.mipmaps == 4,
        "2048x2048 terrain atlas has 4 mipmaps");
    check(res2048.mat.isTrueColor() && res2048.mat.cel(0).width == 2048 && res2048.mat.cel(0).height == 2048,
        "MatFile::parse decodes 2048x2048 RGB565 MAT cleanly");

    // 3. Refusal above 2048 or non-power-of-two
    check(!sed::level::bakeMultiLayerTerrainAtlas(terrain, layers, 4096).ok, "4096 resolution refused cleanly");
    check(!sed::level::bakeMultiLayerTerrainAtlas(terrain, layers, 300).ok, "non-power-of-two resolution refused cleanly");
}

} // namespace

int main()
{
    testStampDecalBrushAndRestoreTiledUv();
    testThreeLayerTerrainAtlasBakeUpTo2048();
    return g_failures == 0 ? 0 : 1;
}
