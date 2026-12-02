#pragma once

#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <vector>

#include "sed/geometry.hpp"
#include "sed/level.hpp"

namespace sed::render
{

/** Sith Engine sector flag hiding a sector from the automap (`0x10`). */
inline constexpr std::int32_t kSectorHideOnAutomap = 0x10;

/** Visual China-ink palette theme for 2D clean floorplan export. */
enum class FloorplanTheme : std::uint8_t
{
    BlackOnWhite = 0,
    WhiteOnBlack = 1,
    TransparentInk = 2,
};

/** Interior floor shading style for 2D floorplan export. */
enum class FloorplanFillStyle : std::uint8_t
{
    Flat = 0,
    Dithered = 1,
    None = 2,
};

/** Diagnostic record for a sector excluded during floorplan/heightmap generation. */
struct FloorplanSkippedSector
{
    std::int32_t sectorIndex{ -1 };
    std::string reason{};
};

/** Options controlling clean 2D floorplan and 16-bit floor heightmap PNG export. */
struct FloorplanExportOptions
{
    std::int32_t width{ 512 };
    std::int32_t height{ 512 };
    double marginPx{ 24.0 };

    /** Optional vertical Z-slice bounds (inclusive); defaults include all elevations. */
    double minZ{ -std::numeric_limits<double>::infinity() };
    double maxZ{ std::numeric_limits<double>::infinity() };

    FloorplanTheme theme{ FloorplanTheme::BlackOnWhite };
    FloorplanFillStyle fillStyle{ FloorplanFillStyle::Flat };

    /** Suppress interior adjoin lines when adjacent floor elevations match within this tolerance (JKU). */
    bool suppressCoplanarAdjoins{ true };
    double coplanarFloorTolerance{ 1e-3 };

    /** Honor automap-hidden sector (`0x10`) and hidden surface/adjoin flags. */
    bool respectAutomapFlags{ true };

    /** Apply cartographic water tint on underwater sectors (`SECF_Underwater = 0x2`). */
    bool tintWaterSectors{ true };

    /** Base stroke widths (in pixels before `lineScale`) for anti-aliased linework. */
    double exteriorWallWidthPx{ 2.4 };
    double interiorStepWidthPx{ 1.2 };
    double lineScale{ 1.0 };

    /** Optional explicit world XY framing box; auto-fit to rendered geometry when empty. */
    std::optional<TBox2> worldBounds{};
};

/** Encoded PNG output and structural/diagnostic metrics for floorplan or heightmap export. */
struct FloorplanExportResult
{
    std::vector<std::uint8_t> png{};
    std::int32_t width{};
    std::int32_t height{};
    std::size_t renderedSectorCount{};
    std::size_t skippedSectorCount{};
    std::size_t suppressedCoplanarAdjoinCount{};
    std::size_t exteriorEdgeCount{};
    std::size_t interiorEdgeCount{};
    double minElevation{};
    double maxElevation{};
    TBox2 worldBounds{};
    std::vector<FloorplanSkippedSector> skippedSectors{};
    std::vector<std::string> diagnosticLog{};
};

/**
 * Renders a clean cartographic 2D top-down RGBA8 floorplan PNG with Z-slice
 * filtering, China-ink themes, coplanar same-altitude adjoin suppression,
 * automap-hidden sector/surface filtering, optional underwater tint, higher-Z
 * floor occlusion, anti-aliased exterior/interior linework, and diagnostic logs.
 */
[[nodiscard]] FloorplanExportResult renderCleanFloorplanPng(
    const Level& level,
    const FloorplanExportOptions& options = {});

/**
 * Rasterizes floor elevation across `[minZ, maxZ]` into a valid big-endian
 * 16-bit grayscale PNG (`bit_depth = 16`, `color_type = 0`, `0` = void/outside
 * sectors, `1..65535` = normalized floor Z across the height range).
 */
[[nodiscard]] FloorplanExportResult renderFloorHeightmap16Png(
    const Level& level,
    const FloorplanExportOptions& options = {});

} // namespace sed::render
