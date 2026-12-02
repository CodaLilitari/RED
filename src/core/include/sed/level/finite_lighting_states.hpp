#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "sed/assets/cog_compiler.hpp"
#include "sed/assets/cog_preflight.hpp"
#include "sed/assets/cog_runtime.hpp"
#include "sed/level.hpp"
#include "sed/level/dynamic_vertex_colors.hpp"

namespace sed::level
{

struct DynamicRgbPrepResult
{
    bool ok{ false };
    std::string errorCode{};
    std::string error{};

    std::size_t selectedCount{};
    std::size_t alreadyReadyCount{};
    std::size_t preparedCount{};
    std::size_t skippedModeCount{};
    DynamicVertexColorReport finalReport{};

    [[nodiscard]] explicit operator bool() const noexcept { return ok; }
};

/**
 * Opt-in MotS `4N` dynamic vertex-color storage readiness helper (`LIGHT-04`).
 * Operates ONLY on explicitly supplied `surfaces` (`geo != 0 && light != 0`),
 * evaluates serialized float32 readiness via `evaluateDynamicVertexColors`, and on
 * `NotReady` rows writes a reversible non-destructive `LightingAdjustmentEntry` on
 * corner 0 (`delta.g = ±greenDelta`, `< 1/255` visual delta, ensuring `float32(G_0) != float32(W_0)`),
 * re-verifying `VertexColorReadiness::Ready` without modifying unselected surfaces.
 */
[[nodiscard]] DynamicRgbPrepResult levelPrepareSurfacesForDynamicRgb(
    Level& level,
    std::span<const SurfaceRef> surfaces,
    float greenDelta = 1.0f / 4096.0f);

struct SurfaceCelOverride
{
    SurfaceRef surface{};
    std::int32_t cel{ 0 };
};

struct NamedLightingState
{
    std::string name{};
    const Level* level{ nullptr };
    std::vector<SurfaceCelOverride> wallCels{};
};

struct FiniteLightingCompileOptions
{
    /** Maximum total symbols per generated `.cog` (retail safe default: 200). */
    std::size_t maxSymbolsPerCog{ 200u };
    /** Default crossfade transition duration in seconds (`0` = instant snap). */
    double defaultTransitionSeconds{ 1.0 };
    /** `SetPulse` step interval during timed crossfades. */
    double pulseIntervalSeconds{ 0.05 };
    /** Base filename stem for generated master/worker `.cog` files. */
    std::string cogNamePrefix{ "red_lstate" };
    /** Optional switch surface (`activated` cycles to next state). */
    std::optional<SurfaceRef> triggerSwitchSurface{};
    /** Optional sector (`entered` cycles or triggers next state). */
    std::optional<std::int32_t> triggerSector{};
    /** Emit MotS per-corner `SetSurfaceVertexLightRGB` diffs when `ProjectType::MOTS`. */
    bool includeVertexColors{ true };
};

struct GeneratedLightingCog
{
    std::string fileName{};
    std::string sourceText{};
    bool isMaster{ false };
    std::size_t symbolCount{};
    Cog placedCog{};
    std::vector<assets::CogRuntimeBinding> runtimeBindings{};
    assets::CogCompileResult compileResult{};
};

struct FiniteLightingCompileResult
{
    bool ok{ false };
    std::string errorCode{};
    std::string error{};

    assets::CogPreflightTarget target{ assets::CogPreflightTarget::jk };
    std::size_t stateCount{};
    std::size_t sectorLightTargets{};
    std::size_t surfaceLightTargets{};
    std::size_t wallCelTargets{};
    std::size_t vertexColorTargets{};
    std::vector<GeneratedLightingCog> cogs{};
    std::vector<std::string> warnings{};

    [[nodiscard]] explicit operator bool() const noexcept { return ok; }
};

/**
 * Validates `S >= 2` topology-matched `Level` states, diffs per-sector light
 * (`SetSectorLight`), per-surface extra light (`SetSurfaceLight`), emissive wall cels
 * (`SetWallCel`), and dynamic corner colors (`SetSurfaceVertexLightRGB` / `SetSurfaceVertexLight`),
 * and emits symbol-budget-chunked (`<= maxSymbolsPerCog`) master + `SendMessageEx` worker
 * crossfade COGs verified with `compileCog` (`0` errors, `0` warnings).
 */
[[nodiscard]] FiniteLightingCompileResult compileFiniteLightingStates(
    std::span<const NamedLightingState> states,
    const FiniteLightingCompileOptions& options = {});

} // namespace sed::level
