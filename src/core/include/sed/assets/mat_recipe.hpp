#pragma once

#include "sed/assets/cmp.hpp"
#include "sed/assets/mat_write.hpp"
#include "sed/assets/png.hpp"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace sed::assets
{

enum class MatRecipeFormat : std::uint8_t
{
    Indexed8 = 0,
    Rgb565 = 1,
};

/** Reversible material recipe (`.redmat.json`) capturing source inputs and MAT build settings. */
struct MatMaterialRecipe
{
    std::uint32_t schemaVersion{ 1 };
    std::string name{};
    std::vector<std::string> sourceImages{};
    MatRecipeFormat format{ MatRecipeFormat::Indexed8 };
    std::string colormap{};
    std::int32_t mipmaps{ 4 };
    bool dither{ true };
    bool colorKey{ false };
    bool neutralGreys{ false };
    std::int32_t resizeWidth{ 0 };
    std::int32_t resizeHeight{ 0 };
    MatGuardEdges guardEdges{};

    bool operator==(const MatMaterialRecipe& o) const noexcept
    {
        return schemaVersion == o.schemaVersion
            && name == o.name
            && sourceImages == o.sourceImages
            && format == o.format
            && colormap == o.colormap
            && mipmaps == o.mipmaps
            && dither == o.dither
            && colorKey == o.colorKey
            && neutralGreys == o.neutralGreys
            && resizeWidth == o.resizeWidth
            && resizeHeight == o.resizeHeight
            && guardEdges.left == o.guardEdges.left
            && guardEdges.right == o.guardEdges.right
            && guardEdges.top == o.guardEdges.top
            && guardEdges.bottom == o.guardEdges.bottom;
    }
};

[[nodiscard]] std::string serializeMatRecipeJson(const MatMaterialRecipe& recipe);
[[nodiscard]] std::optional<MatMaterialRecipe> parseMatRecipeJson(std::string_view jsonText);

struct MatRecipeCompileResult
{
    bool ok{ false };
    IndexedMatResult mat{};
    std::string outputSha256Hex{};
    std::string error{};
};

/** Compiles one reversible MAT recipe from decoded RGBA cel images and optional target palette. */
[[nodiscard]] MatRecipeCompileResult compileMatRecipe(
    const MatMaterialRecipe& recipe,
    std::span<const RgbaImage> celImages,
    const CmpPalette* palette = nullptr);

struct BatchCmpConvertItem
{
    std::string name{};
    bool ok{ false };
    std::string matBytes{};
    double meanError{};
    std::size_t fullbrightTexelsBefore{};
    std::size_t fullbrightTexelsAfter{};
    std::string error{};
};

struct MatColormapRemapResult
{
    bool ok{ false };
    std::string matBytes{};
    /** Texels in the full-size image of every cel. */
    std::size_t texels{};
    /** How many of them were given a different palette index. */
    std::size_t changedTexels{};
    /** Texels on a fullbright entry of the source colormap, and of the target after the move. */
    std::size_t fullbrightTexelsBefore{};
    std::size_t fullbrightTexelsAfter{};
    /** Mean per-channel absolute difference (0..255) between a texel's colour under the source and under the target. */
    double meanError{};
    std::string error{};
};

/**
 * Moves an 8-bit MAT from one colormap to another by index table
 * (cmpIndexTable): each palette index is replaced by one index, the same in
 * every cel and mip, so the file keeps its sizes, its stored mips and its
 * layout byte for byte apart from the texels. A lit texel stays on a lit
 * entry and a fullbright texel on a fullbright one; index 0 stays 0 in a
 * colour-keyed MAT. Nothing is dithered. Refuses a 16/32-bit MAT, which draws
 * no palette entry.
 */
[[nodiscard]] MatColormapRemapResult remapMatToColormap(
    std::span<const std::byte> mat,
    const CmpFile& source,
    const CmpFile& target);

/**
 * Batch-converts 8-bit indexed MAT files from `sourcePalette` to `targetPalette`,
 * preserving cel count, dimensions, mipmaps, and color-key transparency.
 */
[[nodiscard]] std::vector<BatchCmpConvertItem> batchConvertMatsToColormap(
    std::span<const std::pair<std::string, std::vector<std::byte>>> inputs,
    const CmpPalette& sourcePalette,
    const CmpPalette& targetPalette,
    const IndexedMatOptions& options = {});

/**
 * Light-table-aware overload: distinguishes lit vs fullbright entries via
 * cmpFullbrightIndices(sourceCmp) and cmpFullbrightIndices(targetCmp) so
 * requantized lit texels never land on glowing fullbright entries.
 */
[[nodiscard]] std::vector<BatchCmpConvertItem> batchConvertMatsToColormap(
    std::span<const std::pair<std::string, std::vector<std::byte>>> inputs,
    const CmpFile& sourceCmp,
    const CmpFile& targetCmp,
    const IndexedMatOptions& options = {});

} // namespace sed::assets
