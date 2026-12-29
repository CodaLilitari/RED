#pragma once

#include <algorithm>
#include <cstdint>

namespace sed::assets
{

/** Largest side, in pixels, that every JK and MotS engine measures alike. */
inline constexpr std::int32_t kStd3DValidDimensionClamp = 256;

/**
 * How an engine places stored texture coordinates on a MAT.
 *
 * Levels and classic 3DOs store coordinates in texture units. Up to 256 pixels a unit is a pixel in
 * every engine. Above that the engines differ, and so does the size of the picture in the game.
 */
enum class MatUnitRule : std::uint8_t
{
    /** Original JK and MotS: one unit per pixel, so a 512-pixel side covers 512 units. */
    perPixel,
    /** OpenJKDF2, OpenJedaii and JKWeb: a side covers at most 256 units and then repeats. */
    atMost256,
};

/** Texture units that one copy of the picture covers along a side of `pixels`. */
[[nodiscard]] constexpr std::int32_t matUnits(const std::int32_t pixels, const MatUnitRule rule) noexcept
{
    return rule == MatUnitRule::atMost256 ? std::min(pixels, kStd3DValidDimensionClamp) : pixels;
}

/**
 * Pixels behind one texture unit. RED's normalized UVs divide by the full side, so this is also the
 * number of copies along one whole UV: 1 unless the engine covers the side with fewer units.
 */
[[nodiscard]] constexpr double matPixelsPerUnit(const std::int32_t pixels, const MatUnitRule rule) noexcept
{
    const std::int32_t units = matUnits(pixels, rule);
    return units > 0 ? static_cast<double>(pixels) / static_cast<double>(units) : 1.0;
}

} // namespace sed::assets
