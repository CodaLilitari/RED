#pragma once

#include "sed/assets/cmp.hpp"
#include "sed/assets/png.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <span>
#include <vector>

namespace sed::assets
{

inline constexpr std::int32_t kMaxMatDimension = 2048;
inline constexpr std::int32_t kStd3DValidDimensionClamp = 256;

struct MatGuardEdges
{
    bool left{}, right{}, top{}, bottom{};
    bool any() const noexcept { return left || right || top || bottom; }
};

struct IndexedMatOptions
{
    // Mipmap levels to store, each half the size of the last (JK uses 4).
    // Clamped to what the smaller dimension allows.
    std::int32_t mipmaps{ 4 };
    // Floyd-Steinberg error diffusion while mapping to the palette.
    bool dither{ true };
    // Palette indices the mapping may use. JK's 8-bit renderer reserves
    // none for opaque textures, but a caller can keep, e.g., index 0 free.
    std::array<bool, 256> allowed{ allTrue() };
    // Use palette index zero for transparent texels. Each selected edge
    // also gets a single transparent texel along every stored mip.
    bool colorKey{};
    MatGuardEdges guardEdges{};
    // OpenJKDF2 std3D_GetValidDimension clamps 3DO UV normalization to
    // min(dim, 256) >> mip. Oversized MATs (max(w, h) > 256) default to 1
    // stored mip unless allowOversizedMipChain is explicitly set.
    bool allowOversizedMipChain{ false };

    static constexpr std::array<bool, 256> allTrue() noexcept
    {
        std::array<bool, 256> a{};
        a.fill(true);
        return a;
    }
};

struct IndexedMatReport
{
    std::int32_t width{};
    std::int32_t height{};
    std::int32_t mipmaps{};
    std::int32_t cels{};
    std::int32_t coloursUsed{};
    // Mean per-channel absolute difference (0..255) between the source
    // pixels and their decoded output colours at full size, over all cels.
    double meanError{};
    // RGB565 only: how many distinct neutral source greys (R = G = B) the
    // output stores with a tint, because green's sixth bit rounds apart from
    // red and blue (grey 87 is stored as (90, 85, 90)). Zero with neutralGreys.
    std::int32_t tintedGreys{};
    // The first such grey, its value in the source and its decoded output.
    std::int32_t tintedGreyExample{ -1 };
    std::array<std::int32_t, 3> tintedGreyOutput{};
    // Nonzero for 1-bit alpha-cutout formats (argb1555 / keyed indexed8).
    std::size_t transparentTexels{};
    // True when max(width, height) > kStd3DValidDimensionClamp (256).
    bool oversizedDimension{};
    // Effective 3DO UV normalization domain under std3D_GetValidDimension.
    std::int32_t uvDomainWidth{};
    std::int32_t uvDomainHeight{};
    // Advisory describing the >256px 1-mip + 256-unit UV domain contract.
    std::string uvDomainAdvisory{};
};

struct IndexedMatResult
{
    std::string bytes;
    IndexedMatReport report;
};

/**
 * Builds an 8-bit indexed texture MAT (version 0x32, 1 to 16 cels of the
 * same size, the engine's texinfo limit) from RGBA images mapped to `palette`. Every cel's width and
 * height must be a power of two from 8 to 1024 and all cels must share them.
 * Opaque by default. With colorKey, coverage below 128 becomes index zero
 * and RGB is alpha-weighted when filtering the mips. Throws std::invalid_argument for
 * anything else; the bytes always load with the MAT reader.
 */
IndexedMatResult buildIndexedMat(const std::vector<RgbaImage>& cels, const CmpPalette& palette,
    const IndexedMatOptions& options = {});

/**
 * Like buildIndexedMat, but keeps lit and fullbright texels separated according
 * to `targetFullbright` (from cmpFullbrightIndices) and per-cel fullbright pixel
 * masks (`celFullbrightMasks[c][y*w+x] != 0`). Lit pixels never quantize onto
 * glowing fullbright palette entries, and dithering never diffuses error across
 * the lit/fullbright boundary.
 */
IndexedMatResult buildIndexedMatSplitFullbright(
    const std::vector<RgbaImage>& cels,
    const CmpPalette& palette,
    const std::array<bool, 256>& targetFullbright,
    std::span<const std::vector<std::uint8_t>> celFullbrightMasks,
    const IndexedMatOptions& options = {});

struct Rgb565MatOptions
{
    // Same 1..4 level/dimension clamping as indexed MAT creation.
    std::int32_t mipmaps{ 4 };
    // Store every neutral source grey (R = G = B) as the nearest RGB565 value
    // that decodes neutral: red and blue share one 5-bit value and green takes
    // whichever of its two matching 6-bit values decodes closest to them.
    // Off by default, so existing outputs keep their bytes.
    bool neutralGreys{ false };
    // Oversized MATs (> 256px) default to 1 stored mip for std3D_GetValidDimension
    // UV stability unless explicitly opted into multi-mip output.
    bool allowOversizedMipChain{ false };
};

// Both encodings report stored colour count and decoded-channel error.
using Rgb565MatResult = IndexedMatResult;

/**
 * Builds an opaque 16-bit RGB565 texture MAT with explicit 5:6:5 channel
 * widths and little-endian pixels. No palette is read or written. Cel limits
 * match buildIndexedMat; dimensions allow powers of two from 8 to 2048.
 * Alpha is ignored. Each channel is rounded to its nearest 5/6-bit value,
 * with half values rounded up, except that neutralGreys keeps a grey source
 * pixel grey (see the option). Mips box-filter the unquantized source before
 * independent quantization. Oversized MATs (max(w, h) > 256) default to 1
 * stored mip and report the std3D_GetValidDimension 256-unit UV domain rule.
 */
Rgb565MatResult buildRgb565Mat(const std::vector<RgbaImage>& cels, const Rgb565MatOptions& options = {});

struct Argb1555MatOptions
{
    // Same 1..4 level/dimension clamping as indexed/RGB565 MAT creation.
    std::int32_t mipmaps{ 4 };
    // Source alpha strictly below alphaThreshold becomes transparent (alpha bit 0).
    std::uint8_t alphaThreshold{ 128 };
    // Clear one transparent texel along each chosen outer edge of every stored mip.
    MatGuardEdges guardEdges{};
    // Oversized MATs (> 256px) default to 1 stored mip for std3D_GetValidDimension
    // UV stability unless explicitly opted into multi-mip output.
    bool allowOversizedMipChain{ false };
};

using Argb1555MatResult = IndexedMatResult;

/**
 * Builds a 16-bit ARGB1555 1-bit alpha-cutout texture MAT (`is16bit` true,
 * `alpha_en & 1` set, R5 G5 B5 A1 little-endian pixels). No palette is read
 * or written. Dimensions allow powers of two from 8 to 2048. Mip levels use
 * alpha-weighted RGB area filtering so transparent texels never bleed halos
 * into visible edges. Oversized MATs (> 256px) default to 1 stored mip and
 * report the std3D_GetValidDimension 256-unit UV domain advisory.
 */
Argb1555MatResult buildArgb1555Mat(const std::vector<RgbaImage>& cels, const Argb1555MatOptions& options = {});

/**
 * Returns a human-readable std3D_GetValidDimension UV-domain advisory when
 * max(width, height) > 256, or an empty string otherwise.
 */
[[nodiscard]] std::string matOversizedDimensionAdvisory(
    std::int32_t width,
    std::int32_t height,
    std::int32_t storedMipmaps,
    bool clampedToSingleMip);

inline constexpr std::int32_t kMaxResizeDimension = 8192;

/**
 * Scales an RGBA image to width x height with an area (box) filter: each
 * output pixel is the mean of the source area it covers, a source pixel that
 * is only partly covered counting by the part it contributes. Shrinking by a
 * whole factor averages whole blocks; growing repeats pixels. Channels are
 * averaged as stored (no gamma) and rounded to nearest. Throws
 * std::invalid_argument for an empty or inconsistent source or a size
 * outside 1..kMaxResizeDimension each way.
 */
RgbaImage resizeRgbaArea(const RgbaImage& image, std::int32_t width, std::int32_t height);
RgbaImage resizeRgbaArea(const RgbaImage& image, std::int32_t width, std::int32_t height, bool alphaWeighted);

/** A soft additive glow, in texels of the image it is painted into. */
struct GlowSpot
{
    double centerU{};
    double centerV{};
    double radiusU{ 1.0 };
    double radiusV{ 1.0 };
    std::array<std::uint8_t, 3> rgb{ 255, 171, 0 };
    /** Peak blend at the centre, 0..1. */
    double strength{ 0.6 };
};

/** A solid rectangle (a lamp lens), texels [minU, maxU) x [minV, maxV). */
struct FillRect
{
    double minU{};
    double minV{};
    double maxU{};
    double maxV{};
    std::array<std::uint8_t, 3> rgb{ 255, 171, 0 };
};

/**
 * Paints lamp glows into a texture, the way the Moonwell amber indicators
 * were made: each glow screens its colour over the texels within its ellipse,
 * weighted strength * (1 - d^2)^2 (d the elliptical distance, 0 at the
 * centre, 1 at the edge), the strongest glow winning where they overlap; then
 * each fill sets its texels to its colour. Outside every glow and fill the
 * texels are unchanged. With wrap, glows and fills continue across the
 * image's edges, as the texture repeats. Alpha is kept. Throws
 * std::invalid_argument for an inconsistent image, a non-finite value, a
 * radius that is not positive or a strength outside 0..1.
 */
void paintGlows(RgbaImage& image, std::span<const GlowSpot> glows, std::span<const FillRect> fills, bool wrap);

} // namespace sed::assets
