#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "sed/assets/cmp.hpp"
#include "sed/assets/mat_palette_check.hpp"
#include "sed/assets/mat_write.hpp"
#include "sed/assets/resource_locator.hpp"
#include "sed/geometry.hpp"
#include "sed/image.hpp"
#include "sed/level.hpp"
#include "sed/level/engine_profile.hpp"
#include "sed/render/software_snapshot.hpp"

namespace sed::level
{

template <typename T>
using Result = sed::assets::Result<T>;

enum class SkyIssueSeverity : std::uint8_t
{
    Error,
    Warning,
    Info,
};

struct SkyValidationIssue
{
    SkyIssueSeverity severity{ SkyIssueSeverity::Warning };
    std::string code{};
    std::string message{};
    SurfaceRef surface{};
    std::string material{};
};

struct SkyPanoramaPair
{
    Rgba8Image resizedImage{};
    std::vector<std::byte> rgb565MatBytes{};
    assets::IndexedMatReport rgb565Report{};
    std::optional<std::vector<std::byte>> indexed8BitMatBytes{};
    std::optional<assets::IndexedMatReport> indexed8BitReport{};
};

struct SkyPreviewRenderResult
{
    Rgba8Image image{};
    std::vector<std::uint8_t> png{};
    int surfacesDrawn{};
    int skySurfacesProjected{};
    std::size_t skyPixelsShaded{};
};

/**
 * Evaluates exact Sith Engine sky texture coordinates (in texel space [0, texWidth) x [0, texHeight))
 * for `SF_SkyHorizon (0x200)` cylindrical atan2 projection and `SF_SkyCeiling (0x400)` planar
 * ceilingSkyZ intersection. Returns std::nullopt when neither or both flags are set, or when
 * required header sky parameters / dimensions are non-positive or non-finite.
 */
[[nodiscard]] std::optional<TVector2> evaluateSkySurfaceRay(
    const LevelHeader& header,
    std::uint32_t surfaceFlags,
    TVector cameraPos,
    TVector worldRayDir,
    double texWidth,
    double texHeight) noexcept;

/**
 * Renders a software preview image of `level` where `SF_SkyHorizon (0x200)` and `SF_SkyCeiling (0x400)`
 * surfaces project per-pixel world rays via `evaluateSkySurfaceRay` at fullbright (L = 1), while
 * standard world surfaces render with perspective-correct UVs and ambient/baked shading.
 */
[[nodiscard]] SkyPreviewRenderResult renderSkyPreviewImage(
    const Level& level,
    const render::SnapshotMaterialResolver& materials,
    const render::SoftwareSnapshotOptions& options);

/**
 * Audits level sky surfaces and LevelHeader sky settings:
 * - `horizonDistance <= 0` or `horizonPixelsPerRev <= 0` when `SF_SkyHorizon` is used,
 * - MAT width > 256px retail Direct3D/software stretch hazard & pixelsPerRev width mismatch,
 * - `ceilingSkyZ` below sky-sector ceiling vertex Z,
 * - conflicting `0x200 | 0x400` flags and vertical-gradient horizon MATs on `SF_SkyCeiling`.
 */
[[nodiscard]] std::vector<SkyValidationIssue> levelValidateSkyConfiguration(
    const Level& level,
    const assets::ResourceLocator* resources = nullptr,
    std::optional<EngineProfileId> engineProfile = std::nullopt);

/**
 * Box-filters a source panorama RGBA8 image to `targetSize x targetSize` (e.g. 256x256) and
 * encodes a 4-mip 16-bit RGB565 MAT plus an optional Floyd-Steinberg dithered 8-bit CMP MAT.
 */
[[nodiscard]] Result<SkyPanoramaPair> resampleHorizonSkyPanorama(
    const Rgba8Image& src,
    std::int32_t targetSize = 256,
    const assets::CmpFile* optional8BitCmp = nullptr);

} // namespace sed::level
