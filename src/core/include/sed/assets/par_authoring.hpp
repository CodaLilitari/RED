#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "sed/assets/mat_palette_check.hpp"
#include "sed/geometry.hpp"
#include "sed/level.hpp"

namespace sed::assets
{

inline constexpr std::size_t kMaxParCloudVertices = 4096;

struct ParVertex
{
    double x{};
    double y{};
    double z{};
    std::uint8_t paletteIndex{ 255 };
    std::int32_t cel{ 0 };

    constexpr bool operator==(const ParVertex&) const noexcept = default;
};

struct ParFile
{
    double version{ 1.0 };
    std::string material{ "dflt.mat" };
    double radius{ 0.1 };
    TVector insertOffset{ 0.0, 0.0, 0.0 };
    double size{ 0.01 };
    std::vector<ParVertex> vertices{};
};

enum class ParCloudShape : std::uint8_t
{
    VertexSet,
    Sphere,
    Ring,
    Cone,
};

struct ParCloudBuildOptions
{
    std::string assetStem{ "starcloud" };
    std::string material{ "dflt.mat" };
    double particleSize{ 0.01 };
    TVector insertOffset{ 0.0, 0.0, 0.0 };
    std::optional<TVector> customPivot{};
    ParCloudShape shape{ ParCloudShape::VertexSet };
    /** Used when `shape != VertexSet` and `worldPoints` is empty (1..4096). */
    std::size_t generatedCount{ 64 };
    double shapeRadius{ 0.5 };
    double coneHeight{ 1.0 };
    std::uint64_t seed{ 0x5EED1234ULL };
    std::uint8_t defaultPaletteIndex{ 255 };
    std::vector<std::uint8_t> paletteCycle{};
    std::int32_t celCount{ 1 };
};

struct ParCloudAssetBundle
{
    std::string parFileName{};
    ParFile par{};
    std::string parText{};
    TVector pivotWorldPos{};
    ThingTemplate particleTemplate{};
    std::string templateText{};
};

/** Parses a Sith ASCII `.par` particle cloud definition (`PAR 1.0` / `VERSION 1.0`). */
[[nodiscard]] Result<ParFile> parseParFile(std::string_view text);

/** Serializes a `ParFile` to canonical Sith ASCII `.par` text (compatible with `matFromPAR`). */
[[nodiscard]] std::string writeParFile(const ParFile& par);

/**
 * Centers `worldPoints` (or deterministically generates a `Sphere` / `Ring` / `Cone`
 * cloud of `1..4096` particles), computes exact bounding `RADIUS = max_i ||p_i - p_0|| + 0.5 * size`,
 * emits `.par` text, and builds a `+particle` `ThingTemplate` (`type=particle`, `par=<name>.par`).
 */
[[nodiscard]] Result<ParCloudAssetBundle> buildParticleCloudFromPoints(
    std::span<const TVector> worldPoints,
    const ParCloudBuildOptions& options = {});

} // namespace sed::assets
