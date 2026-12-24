#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "sed/assets/resource_locator.hpp"
#include "sed/assets/tpl.hpp"
#include "sed/image.hpp"
#include "sed/level.hpp"
#include "sed/level/engine_profile.hpp"
#include "sed/level/render_budget.hpp"

namespace sed::level
{

enum class BudgetFindingSeverity : std::uint8_t
{
    Advisory = 0,
    Warning = 1,
    Error = 2,
};

struct EngineBudgetFinding
{
    BudgetFindingSeverity severity{ BudgetFindingSeverity::Warning };
    std::string code{};
    std::string category{};
    std::string message{};
    double value{};
    double limit{};
    std::string target{};
};

struct MatTextureBudgetEntry
{
    std::string name{};
    bool usedByWorld{ false };
    bool usedByModel3do{ false };
    bool usedBySprite{ false };
    bool resolved{ false };
    bool isColorMat{ false };
    std::int32_t width{};
    std::int32_t height{};
    std::uint32_t bitsPerPixel{};
    std::size_t celCount{};
    std::size_t storedMipCount{};
    std::size_t residentMipCount{};
    /** Exact GPU texture cache slot count: sum_cels(min(4, mipCount)) for texture MATs, 0 for color MATs. */
    std::size_t gpuTextureSlots{};
    std::size_t diskBytes{};
    /** Estimated resident GPU VRAM bytes for this MAT under the selected profile. */
    std::uint64_t vramBytes{};
    /** True when max(width, height) > 256 and storedMipCount > 1 (`std3D_GetValidDimension` UV shift trap). */
    bool oversizedMultiMipHazard{ false };
    std::size_t surfaceUseCount{};
};

struct FramePressureSample
{
    std::int32_t sector{ -1 };
    TVector position{};
    double yawDegrees{};
    double pitchDegrees{};
    std::size_t visibleSectors{};
    std::size_t alphaSurfaces{};
    std::size_t worldTriangles{};
    std::size_t uniqueMaterials{};
    std::size_t estimatedFlushSplits{};
    /** Combined normalized pressure in [0.0, 1.0+] across sector, alpha, triangle, and MAT axes. */
    double heatScore{};
    bool complete{ true };
};

struct EngineBudgetAuditOptions
{
    EngineProfileId profile{ EngineProfileId::JkWeb };
    const assets::ResourceLocator* resources{ nullptr };
    const assets::Templates* catalogTemplates{ nullptr };
    std::size_t yawSteps{ 8u };
    std::vector<double> pitchDegrees{ 0.0 };
    std::size_t maxViewpoints{ 256u };
    std::size_t workLimit{ 40'000'000u };
    std::size_t frameWorkLimit{ 4'000'000u };
    bool renderHeatmap{ true };
    int heatmapWidth{ 512 };
    int heatmapHeight{ 512 };
    std::size_t maxTopMaterialConsumers{ 16u };
    std::size_t maxWorstViews{ 16u };
    /** Unique MAT threshold per frame above which WebGL2 drawcall pressure warns on JKWeb. */
    std::size_t jkWebUniqueMatWarningThreshold{ 96u };
};

struct EngineBudgetAuditReport
{
    EngineProfileId profile{ EngineProfileId::JkWeb };
    std::string profileName{};
    bool complete{ true };
    std::size_t errorCount{};
    std::size_t warningCount{};
    std::size_t advisoryCount{};

    // World & entity counts vs profile caps.
    std::size_t sectorCount{};
    std::size_t surfaceCount{};
    std::size_t thingCount{};
    std::size_t surfacesOver24Vertices{};
    std::size_t modelsInspected{};
    std::size_t modelsOverHardCaps{};
    std::size_t spritesInspected{};

    // Exact STD3D_MAX_TEXTURES = 4096 texture slot profiler.
    std::size_t distinctMaterials{};
    std::size_t resolvedMaterials{};
    std::size_t unresolvedMaterials{};
    std::size_t totalGpuTextureSlots{};
    std::size_t gpuTextureSlotLimit{};
    double gpuTextureSlotUtilization{};
    std::size_t oversizedMultiMipMaterials{};
    std::vector<MatTextureBudgetEntry> topMaterialConsumers{};

    // VRAM & WASM RAM model (explicitly models JKWeb 2x 16-bit -> RGBA8 + double-buffered SHA-256).
    std::uint64_t estimatedTextureVramBytes{};
    std::uint64_t estimatedFramebufferVramBytes{};
    std::uint64_t estimatedTotalVramBytes{};
    std::uint64_t totalResolvedAssetDiskBytes{};
    std::uint64_t estimatedWasmHeapAndMemfsBytes{};
    std::uint64_t estimatedSha256DoubleBufferBytes{};
    std::uint64_t estimatedPeakWasmTabRamBytes{};

    // Worst-case frame visibility, flush split (`RDCACHE_MAX_TRIS = 8192`), and MAT drawcall pressure.
    std::size_t viewpointsSampled{};
    std::size_t framesSampled{};
    std::size_t worstVisibleSectors{};
    std::size_t worstAlphaSurfaces{};
    std::size_t worstWorldTriangles{};
    std::size_t worstUniqueMaterials{};
    std::size_t worstEstimatedFlushSplits{};
    std::size_t viewpointsOverSectorLimit{};
    std::size_t viewpointsOverAlphaLimit{};
    std::size_t viewpointsOverBatchTriangleLimit{};
    std::vector<FramePressureSample> worstViews{};

    // Deterministic top-down 2D diagnostic heatmap (populated when options.renderHeatmap == true).
    Rgba8Image heatmapImage{};
    std::vector<std::uint8_t> heatmapPng{};

    std::vector<EngineBudgetFinding> findings{};
    std::vector<std::string> recommendations{};

    [[nodiscard]] bool hasErrors() const noexcept;
    [[nodiscard]] bool hasFinding(std::string_view code) const noexcept;
};

/** Quantizes a heat score into a finite, deterministic integer key for strict-weak-ordering sorts. */
[[nodiscard]] std::int64_t quantizeBudgetHeatScore(double heatScore) noexcept;

/** Strict-weak-ordering comparator for descending frame-pressure ranking (highest heat first). */
[[nodiscard]] bool framePressureSampleSortsBefore(
    const FramePressureSample& a,
    const FramePressureSample& b) noexcept;

/**
 * Audits a level against the chosen target engine profile:
 * - Counts exact resident GPU texture cache slots (`sum(min(4, mipCount) * celCount)`)
 *   across level, 3DO, and sprite MATs against `STD3D_MAX_TEXTURES` (4,096 modern / 512 retail),
 * - Flags top slot/VRAM consumers and `>256px` MATs with `>1` mip,
 * - Models WebGL2/WASM VRAM + RAM (including JKWeb 2x 16-bit -> `GL_RGBA8` expansion
 *   and JS double-buffered SHA-256 verification),
 * - Samples worst-case frames for visible sectors, alpha faces, `8,192`-tri GL flush splits,
 *   and unique-MAT drawcall pressure,
 * - Optionally renders a deterministic top-down 2D diagnostic heatmap PNG.
 */
[[nodiscard]] EngineBudgetAuditReport auditEngineBudget(
    const Level& level,
    const EngineBudgetAuditOptions& options = {});

} // namespace sed::level
