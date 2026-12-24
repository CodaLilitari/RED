#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "sed/assets/mat.hpp"
#include "sed/assets/sed.hpp"
#include "sed/level.hpp"
#include "sed/level/ray_lighting.hpp"
#include "sed/level/surface_texture_bake.hpp"

namespace sed::level
{

/** Hard GPU texture cache ceiling in OpenJKDF2-MotS-Fixes and JKWeb (`STD3D_MAX_TEXTURES`). */
inline constexpr std::int32_t kStd3dMaxTextures = 4096;

/** Maximum UV normalization domain in `rdCache.c` / `std3D_GetValidDimension`.
 * MATs exceeding 256 px on either axis must store 1 mip and map UVs into `[0..min(dim, 256)]`. */
inline constexpr std::int32_t kOversizedMatUvDomain = 256;

/** Irradiance tone-mapping curve before multiplying with base MAT albedo. */
enum class LightmapToneMap : std::uint8_t
{
    /** Hardware-authentic `[0, 1]` per-channel clamp matching `rdCache.c:739-760`. */
    Clamp,
    /** Soft HDR Reinhard compression `x / (1 + x)` preserving highlights above 1.0. */
    Reinhard,
};

struct LightmapMatBakeOptions
{
    /** Surfaces to bake into per-surface lightmapped MATs. */
    std::vector<SurfaceRef> targets{};
    /** Upper bound for auto-selected power-of-two resolution in `[16, 2048]`. */
    std::int32_t maxResolution{ 256 };
    /** Explicit power-of-two width/height override in `[16, 2048]` (`0` = auto). */
    std::int32_t overrideWidth{ 0 };
    std::int32_t overrideHeight{ 0 };
    /** Target lightmap texel density when dimensions are auto-selected (texels per JKU). */
    double texelsPerJku{ 64.0 };
    /** Requested stored mipmap count in `[1, 4]`. Automatically clamped to `1` when `max(w, h) > 256`. */
    std::int32_t mipmaps{ 4 };
    /** Per-texel stratified supersampling grid dimension in `[1, 4]` (`2` = 2x2). */
    std::int32_t supersample{ 2 };
    /** Morphological gutter dilation radius in texels (`[0, 8]`) to eliminate UV seam bleeding. */
    std::int32_t edgeDilationPixels{ 2 };
    /** Ray-GI options shared with world lighting; defaults to 3DO blocker direct shadows enabled. */
    RayLightingOptions rayOptions = []()
    {
        RayLightingOptions opts{};
        opts.samples = 32;
        opts.bounces = 2;
        opts.skyIntensity = 0.0;
        opts.reflectivity = 0.65;
        opts.cast3doDirectShadows = true;
        return opts;
    }();
    /** Linear exposure multiplier applied to computed irradiance (> 0). */
    double exposure{ 1.0 };
    /** Optional per-channel ambient irradiance floor in `[0, 1]`. */
    double ambientFloor{ 0.0 };
    /** Irradiance tone-mapping mode before albedo multiplication. */
    LightmapToneMap toneMap{ LightmapToneMap::Clamp };
    /** When false (default), sets baked face to Gouraud (`light = 3`) with unit-white corners so
     * dynamic saber/projectile lights still illuminate the face. When true, sets `light = 0` (`FULLYLIT`). */
    bool setFullyLit{ false };
    /** Emit companion RGBA8 PNG bytes alongside each baked 16-bit RGB565 `.mat` (e.g. for JKGM). */
    bool emitPngSidecar{ false };
    /** Preserve neutral greys during RGB565 quantization. */
    bool neutralGreys{ true };
    /** Prefix for content-addressed baked material names (`<prefix><sha12>.mat`). */
    std::string outputMaterialPrefix{ "lm_" };
    /** Prior `sbak` backups so re-baking already-baked faces samples their original tiled MATs. */
    std::vector<SurfaceTiledUvBackup> priorBackups{};
    /** Existing loaded GPU texture mip slots in the level for `STD3D_MAX_TEXTURES = 4096` headroom accounting. */
    std::int32_t existingTextureSlotCount{ 0 };
    /** When true, compute all MATs, diagnostics, and slot counts without mutating `level`. */
    bool planOnly{ false };
};

struct LightmapBakedMaterial
{
    std::string materialName{};
    std::string sha256Hex{};
    std::int32_t width{};
    std::int32_t height{};
    std::int32_t mipmaps{};
    std::int32_t uvDomainWidth{};
    std::int32_t uvDomainHeight{};
    bool oversizedSingleMipEnforced{ false };
    std::vector<std::byte> matBytes{};
    assets::RgbaImage compositeImage{};
    std::vector<std::uint8_t> pngBytes{};
};

struct LightmapSurfaceReport
{
    SurfaceRef target{};
    std::string originalMaterial{};
    std::string bakedMaterialName{};
    std::int32_t width{};
    std::int32_t height{};
    std::int32_t mipmaps{};
    std::int32_t uvDomainWidth{};
    std::int32_t uvDomainHeight{};
    bool oversizedSingleMipEnforced{ false };
    bool deduplicated{ false };
    std::int32_t originalLightMode{ 3 };
    std::int32_t bakedLightMode{ 3 };
    double meanIrradianceR{};
    double meanIrradianceG{};
    double meanIrradianceB{};
    double minIrradiance{};
    double maxIrradiance{};
    double shadowedTexelFraction{};
    std::vector<TexVertex> remappedTexelUvs{};
    SurfaceTiledUvBackup uvBackup{};
};

struct LightmapMatBakeResult
{
    bool ok{ false };
    std::string error{};
    std::vector<std::string> warnings{};
    std::vector<LightmapBakedMaterial> materials{};
    std::vector<LightmapSurfaceReport> surfaces{};
    std::vector<SurfaceTiledUvBackup> uvBackups{};
    std::optional<assets::SedOptionalSection> sedMetadataSection{};
    std::int32_t existingTextureSlots{};
    std::int32_t addedTextureSlots{};
    std::int32_t projectedTotalTextureSlots{};
    bool exceedsStd3dMaxTextures{ false };
    std::uint64_t totalRays{};

    [[nodiscard]] explicit operator bool() const noexcept { return ok; }
};

/**
 * Per-surface ray-traced lightmap-to-MAT baker (`LIGHT-03`).
 *
 * Samples each target face's tiled base MAT albedo at per-texel resolution,
 * evaluates direct lights (with optional 3DO blocker shadows), sky visibility,
 * emissive surfaces, and multi-bounce diffuse GI using supersampling and edge
 * dilation, multiplies albedo x irradiance, encodes deduplicated 16-bit RGB565
 * `.mat` assets (enforcing 1 stored mip and the 256-UV domain rule above 256 px),
 * updates surface UVs and corner light to unit white (or `FULLYLIT`), and emits
 * lossless `sbak` UV/MAT backups for restoration. Failure-atomic.
 */
[[nodiscard]] LightmapMatBakeResult bakeSurfaceLightmapsToMat(
    Level& level,
    const LightmapMatBakeOptions& options,
    const MaterialImageResolver& resolver,
    std::span<const RayLightingMaterial> rayMaterials = {},
    std::span<const RayLightingBlocker> blockers = {},
    const LightingProgressCallback& progress = {});

struct LightmapRestoreResult
{
    bool ok{ false };
    std::string error{};
    std::vector<SurfaceRef> restoredSurfaces{};
    std::vector<SurfaceRef> skippedSurfaces{};

    [[nodiscard]] explicit operator bool() const noexcept { return ok; }
};

/**
 * Losslessly restores lightmap-baked surfaces back to their pre-bake tiled MAT,
 * UVs, UV scales, corner light colors, and Gouraud light mode using `sbak` backups.
 * If `targets` is empty, restores every surface matching a backup entry.
 */
[[nodiscard]] LightmapRestoreResult restoreLightmapBakedSurfaces(
    Level& level,
    std::span<const SurfaceTiledUvBackup> backups,
    std::span<const SurfaceRef> targets = {},
    std::int32_t restoredLightMode = 3);

} // namespace sed::level
