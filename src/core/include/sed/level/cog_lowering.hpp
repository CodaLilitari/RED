#pragma once

#include "sed/assets/cog_compiler.hpp"
#include "sed/level.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace sed::level
{

/** Resolves a COG script filename to its UTF-8/ASCII source text. */
using CogSourceResolver = std::function<std::optional<std::string>(std::string_view scriptName)>;

struct CogLoweringDiagnostic
{
    assets::CogDiagnosticSeverity severity{ assets::CogDiagnosticSeverity::error };
    std::string code{};
    std::int32_t cogIndex{ -1 };
    std::string scriptName{};
    std::string symbolName{};
    std::int32_t line{};
    std::string message{};
};

struct GeneratedCogScript
{
    std::string fileName{};
    std::string sourceText{};
    std::string sourceSha256Hex{};
    std::int32_t sourceCogIndex{ -1 };
    std::string originalScriptName{};
    std::string strategy{}; // "fanOut" or "routerProxy"
};

struct CogLoweringOptions
{
    assets::CogPreflightTarget target{ assets::CogPreflightTarget::jk };
    /** Default policy when a logical binding has `CogSplitPolicy::Auto`. */
    bool allowRouterProxyFallback{ true };
    /** Prefix used for deterministic generated script filenames (must remain <= 31 chars total). */
    std::string generatedPrefix{ "red_sp_" };
};

struct CogLoweringResult
{
    bool ok{ false };
    /** Lowered level ready for retail JKL export when `ok` is true. */
    Level loweredLevel{};
    /** Retail-valid generated `.cog` scripts to stage alongside the exported JKL. */
    std::vector<GeneratedCogScript> generatedScripts{};
    /** Structured diagnostics (errors cause `ok == false`; warnings/notes stay informational). */
    std::vector<CogLoweringDiagnostic> diagnostics{};
    std::size_t bindingsInspected{};
    std::size_t bindingsExpanded{};
    std::size_t bindingsRouted{};
    std::size_t bindingsPrimaryOnly{};
};

/**
 * Lowers a Level's split logical COG bindings (`CogLogicalBinding` entries whose
 * `logicalId` now resolves to multiple physical surfaces or sectors) into
 * retail-valid JK/MotS placed COGs and companion `.cog` scripts.
 *
 * - Bindings with <= 1 physical fragment remain untouched (byte-compatible with
 *   stock scripts and placed rows).
 * - `FanOut` expands the target symbol into contiguous `sym_0..sym_{k-1}`
 *   symbols sharing `linkid` and rewrites provably fan-out-safe surface/sector
 *   verb calls into bounded loops using Sith's native `base[index]` symbol-table
 *   indexing, plus internal split-portal transition guards for `entered`/`exited`
 *   sector handlers.
 * - `RouterProxy` leaves the primary COG untouched on fragment 0 and adds a
 *   companion router COG for fragments 1..k-1 forwarding events via `SendMessage`.
 * - Unsafe uses (`GetSurfaceCenter`, `GetSurfaceNormal`, already-indexed arrays,
 *   direct assignments to the bound symbol, retail symbol/link table overflow)
 *   refuse cleanly (`ok == false`) with exact diagnostics.
 * - Every generated script is verified through `assets::compileCog` before
 *   publication so only retail-loadable scripts are emitted.
 */
[[nodiscard]] CogLoweringResult lowerSplitCogBindings(
    const Level& level,
    const CogSourceResolver& resolveSource,
    const CogLoweringOptions& options = {});

} // namespace sed::level
