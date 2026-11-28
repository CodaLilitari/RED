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
    std::string error{};
};

/**
 * Batch-converts 8-bit indexed MAT files from `sourcePalette` to `targetPalette`,
 * preserving cel count, dimensions, mipmaps, and color-key transparency.
 */
[[nodiscard]] std::vector<BatchCmpConvertItem> batchConvertMatsToColormap(
    std::span<const std::pair<std::string, std::vector<std::byte>>> inputs,
    const CmpPalette& sourcePalette,
    const CmpPalette& targetPalette,
    const IndexedMatOptions& options = {});

} // namespace sed::assets
