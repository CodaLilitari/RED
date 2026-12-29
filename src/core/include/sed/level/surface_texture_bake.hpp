#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "sed/assets/mat.hpp"
#include "sed/assets/mat_write.hpp"
#include "sed/assets/sed.hpp"
#include "sed/geometry.hpp"
#include "sed/level.hpp"
#include "sed/level/recipes.hpp"

namespace sed::level
{

/** Resolves a material name to its RGBA8 cel-0 image. */
using MaterialImageResolver = std::function<std::optional<assets::RgbaImage>(std::string_view materialName)>;

/** Optional .sed metadata section tag ('sbak') for non-destructive surface UV backups. */
inline constexpr std::array<char, 4> SedSurfaceBakeSectionType{ 's', 'b', 'a', 'k' };

struct ProjectedSurfaceDecal
{
    /** RGBA8 decal image (alpha=0 preserves base MAT, alpha=255 replaces, intermediate blends). */
    assets::RgbaImage image{};
    /** World-space anchor projected orthogonally onto the target surface plane. */
    TVector worldCenter{};
    /** Projected decal footprint width & height in JKU on the surface plane. */
    double widthJku{ 0.5 };
    double heightJku{ 0.5 };
    /** In-plane counter-clockwise rotation in degrees. */
    double rotationDeg{ 0.0 };
    /** Overall opacity multiplier in [0, 1]. */
    double opacity{ 1.0 };
    /** When true, pure black RGB (0, 0, 0) texels are treated as transparent (alpha = 0). */
    bool colorKeyBlack{ false };
};

struct RadialBrushStroke
{
    /** World-space stroke center projected orthogonally onto the target surface plane. */
    TVector worldCenter{};
    /** World-space brush radius in JKU (> 0). */
    double radiusJku{ 0.25 };
    /** Brush solid color when `brushMaterial` is empty. */
    std::array<std::uint8_t, 3> rgb{ 255, 255, 255 };
    /** Optional secondary tiled MAT name resolved through MaterialImageResolver. */
    std::string brushMaterial{};
    /** Tiling density when sampling `brushMaterial` (texels per JKU). */
    double brushPixelsPerJku{ 320.0 };
    /** Peak blend strength at the stroke center in [0, 1], with smooth quartic radial falloff. */
    double strength{ 1.0 };
};

/** Non-destructive snapshot of a surface's pre-bake tiled material and UV coordinates. */
struct SurfaceTiledUvBackup
{
    SurfaceRef target{};
    std::uint64_t logicalId{};
    std::string originalMaterial{};
    std::int32_t originalNMat{ -1 };
    float originalUScale{ 1.0f };
    float originalVScale{ 1.0f };
    UvCoordinateSpace uvCoordinateSpace{ UvCoordinateSpace::Normalized };
    std::vector<TexVertex> originalTexVertices{};
};

struct DecalStampOptions
{
    std::vector<ProjectedSurfaceDecal> decals{};
    std::vector<RadialBrushStroke> strokes{};
    /** Upper bound for auto-selected power-of-two dimensions in [8, 1024]. */
    std::int32_t maxResolution{ 512 };
    /** Optional explicit power-of-two width/height override in [8, 1024] (0 = auto from UV span). */
    std::int32_t overrideWidth{ 0 };
    std::int32_t overrideHeight{ 0 };
    /** Stored mipmap count in [1, 4] (retail JK hardware-safe). */
    std::int32_t mipmaps{ 4 };
    /** Preserve neutral greys in RGB565 quantization. */
    bool neutralGreys{ false };
    /** Prefix for content-addressed output material name (`<prefix><sha12>.mat`). */
    std::string outputMaterialPrefix{ "rbk_" };
    /** Optional prior backup from an earlier stamp pass so multi-pass stamps keep original tiled UVs. */
    std::optional<SurfaceTiledUvBackup> priorBackup{};
};

struct SurfaceTextureBakeResult
{
    bool ok{ false };
    std::string error{};

    std::string bakedMaterialName{};
    std::vector<std::byte> matBytes{};
    assets::MatFile parsedMat{};
    assets::RgbaImage compositeImage{};

    std::int32_t width{};
    std::int32_t height{};
    std::int32_t mipmaps{};

    /** Texture-unit UVs for each corner of the target face: [0..min(W, 256)] x [0..min(H, 256)]. */
    std::vector<TexVertex> remappedTexelUvs{};
    /** Non-destructive backup to revert to original tiled UVs via levelRestoreTiledSurfaceUv. */
    SurfaceTiledUvBackup uvBackup{};
    /** Optional .sed section encoding `uvBackup` for project persistence. */
    assets::SedOptionalSection sedMetadataSection{};

    [[nodiscard]] explicit operator bool() const noexcept { return ok; }
};

/**
 * Samples the target face's tiled base MAT across its planar 3D UV bounds,
 * alpha-blends projected decals and soft radial brush strokes onto the composite
 * buffer, encodes a deduplicated 16-bit RGB565 `.mat` with mipmaps (zero retail
 * z-fighting), remaps face UVs to one copy of the result (`[0..min(W, 256)]x[0..min(H, 256)]`
 * texture units, converted to the Level's UV coordinate space), and returns a non-destructive
 * backup for tiled UV restoration.
 */
[[nodiscard]] SurfaceTextureBakeResult levelStampSurfaceDecal(
    Level& level,
    SurfaceRef target,
    const DecalStampOptions& options,
    const MaterialImageResolver& resolver);

/**
 * Non-destructively restores a baked surface back to its original tiled UVs
 * (and original or replacement material), preserving corner vertex counts and light.
 */
bool levelRestoreTiledSurfaceUv(
    Level& level,
    SurfaceRef target,
    const SurfaceTiledUvBackup& backup,
    std::string_view replacementMaterial = {});

/** Restores `target` by matching `SurfaceRef` or `logicalId` in a list of backups. */
bool levelRestoreTiledSurfaceUv(
    Level& level,
    SurfaceRef target,
    std::span<const SurfaceTiledUvBackup> backups,
    std::string_view replacementMaterial = {});

/** Serializes surface UV backups into a `.sed` optional section (`sbak`). */
[[nodiscard]] std::optional<assets::SedOptionalSection> makeSedSurfaceBakeSection(
    std::span<const SurfaceTiledUvBackup> backups);

/** Decodes surface UV backups from `.sed` optional sections (`sbak`). */
[[nodiscard]] std::vector<SurfaceTiledUvBackup> readSedSurfaceBakeBackups(
    std::span<const assets::SedOptionalSection> sections);

struct TerrainPaintLayer
{
    std::string name{};
    assets::RgbaImage texture{};
    /** Texture repeats per terrain grid cell (> 0). */
    double tilesPerCell{ 1.0 };
    /** Per-vertex non-negative weights of length `(columns + 1) * (rows + 1)` in row-major order. */
    std::vector<double> vertexWeights{};
};

struct TerrainAtlasBakeResult
{
    bool ok{ false };
    std::string error{};
    assets::MatFile mat{};
    std::vector<std::byte> matBytes{};
    assets::RgbaImage compositeImage{};
    std::int32_t width{};
    std::int32_t height{};
    std::int32_t mipmaps{};

    [[nodiscard]] explicit operator bool() const noexcept { return ok; }
    [[nodiscard]] const assets::MatFile& value() const { return mat; }
};

/**
 * Barycentrically interpolates per-vertex K-layer terrain splat weights across the
 * terrain grid cells into a `<= 2048x2048` 16-bit RGB565 `.mat` with mipmaps.
 */
[[nodiscard]] TerrainAtlasBakeResult bakeMultiLayerTerrainAtlas(
    const TerrainParameters& parameters,
    std::span<const TerrainPaintLayer> layers,
    std::int32_t resolution = 1024);

} // namespace sed::level
