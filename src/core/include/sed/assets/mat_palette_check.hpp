#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "sed/assets/cmp.hpp"
#include "sed/assets/mat.hpp"

namespace sed::assets
{

/** Lightweight C++20 value-or-error result wrapper for asset conversions. */
template <typename T>
class Result
{
public:
    static Result success(T val)
    {
        return Result(std::move(val), {});
    }

    static Result failure(std::string err)
    {
        if (err.empty())
        {
            err = "operation failed";
        }
        return Result(std::nullopt, std::move(err));
    }

    [[nodiscard]] bool ok() const noexcept { return value_.has_value(); }
    [[nodiscard]] bool has_value() const noexcept { return value_.has_value(); }
    explicit operator bool() const noexcept { return value_.has_value(); }

    [[nodiscard]] T& value()
    {
        if (!value_.has_value())
        {
            throw std::logic_error(error_);
        }
        return *value_;
    }

    [[nodiscard]] const T& value() const
    {
        if (!value_.has_value())
        {
            throw std::logic_error(error_);
        }
        return *value_;
    }

    [[nodiscard]] T& operator*() { return value(); }
    [[nodiscard]] const T& operator*() const { return value(); }
    [[nodiscard]] T* operator->() { return &value(); }
    [[nodiscard]] const T* operator->() const { return &value(); }

    [[nodiscard]] const std::string& error() const noexcept { return error_; }

private:
    Result(std::optional<T> val, std::string err)
        : value_(std::move(val))
        , error_(std::move(err))
    {
    }

    std::optional<T> value_{};
    std::string error_{};
};

/** Diagnostic summary comparing an 8-bit indexed MAT under its native CMP vs. a level CMP (`ASSET-01`). */
struct MatPaletteMismatchReport
{
    bool isIndexed{ false };
    bool usesTransparencyKey{ false };
    std::size_t totalTexelCount{};
    std::size_t evaluatedTexelCount{};
    std::size_t usedIndexCount{};
    double mismatchedPixelFraction{};
    std::int32_t maxChannelDiff{};
    double meanRgbDistance{};
    bool mismatchWarning{ false };
};

/**
 * Inspects the palette indices referenced by `mat`'s mip-0 texels across all cels,
 * comparing each visible texel's RGB under `nativeCmp` against `levelCmp`.
 *
 * Sets `mismatchWarning = true` when `mat` is 8-bit indexed and visually shifts
 * under `levelCmp` (`meanRgbDistance > 8.0` or `mismatchedPixelFraction > 0.05`
 * with `maxChannelDiff > 24`).
 */
[[nodiscard]] MatPaletteMismatchReport assessIndexedMatPaletteMismatch(
    const MatFile& mat,
    const CmpFile& nativeCmp,
    const CmpFile& levelCmp);

/** Raw-bytes overload inspecting mip-0 indices directly from serialized `.mat` bytes. */
[[nodiscard]] MatPaletteMismatchReport assessIndexedMatPaletteMismatch(
    std::span<const std::byte> matBytes,
    const CmpFile& nativeCmp,
    const CmpFile& levelCmp);

/**
 * Per-channel multipliers applied to every palette colour before 16-bit packing.
 * Each channel must be finite and lie in [0, 1]; a product is rounded half away
 * from zero. A light's chroma (its colour divided by its brightest channel) as a
 * tint stores coloured light in a texture for engines that light with one
 * intensity, such as Jedi Knight drawing a MotS level.
 */
struct MatTint
{
    double r{ 1.0 };
    double g{ 1.0 };
    double b{ 1.0 };
};

/**
 * Share of mip-0 texels, over every cel, that use a colormap entry drawn at full
 * brightness whatever the light (`cmpFullbrightIndices`). An indexed lamp or panel
 * keeps that glow only while it stays indexed; a 16-bit copy is lit like any texel.
 * Returns -1 for a MAT that is not 8-bit indexed.
 */
[[nodiscard]] double indexedMatFullbrightShare(const MatFile& mat, const CmpFile& cmp);

/**
 * Promotes an 8-bit indexed `MatFile` (all cels and all stored mip levels) into a
 * 16-bit true-color `MAT` binary buffer using `chosenCmp` (`RGB565` when opaque or
 * `preserveTransparencyKey == false`, or `ARGB1555` when transparent key index 0 is
 * used and `preserveTransparencyKey == true`).
 */
[[nodiscard]] Result<std::vector<std::byte>> convertIndexedMatToRgb565Bytes(
    const MatFile& mat,
    const CmpFile& chosenCmp,
    bool preserveTransparencyKey = true);

/** As above, with every palette colour multiplied by `tint` first. Refuses an invalid tint. */
[[nodiscard]] Result<std::vector<std::byte>> convertIndexedMatToRgb565Bytes(
    const MatFile& mat,
    const CmpFile& chosenCmp,
    bool preserveTransparencyKey,
    const MatTint& tint);

/**
 * Losslessly promotes an 8-bit indexed `MatFile` (all cels and mip levels) into a
 * 16-bit true-color `MatFile` (`RGB565`, or `ARGB1555` when transparent key index 0
 * is used and `preserveTransparencyKey` is true) using `chosenCmp`.
 */
[[nodiscard]] Result<MatFile> convertIndexedMatToRgb565(
    const MatFile& mat,
    const CmpFile& chosenCmp,
    bool preserveTransparencyKey = true);

} // namespace sed::assets
