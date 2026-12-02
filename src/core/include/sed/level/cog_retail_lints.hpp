#pragma once

#include "sed/assets/cog_compiler.hpp"
#include "sed/level.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace sed::assets
{
class Templates;
} // namespace sed::assets

namespace sed::level
{

struct CogDifficultyRecyclingIssue
{
    std::int32_t cogIndex{ -1 };
    std::size_t parameterIndex{};
    std::string cogName{};
    std::string parameterName{};
    std::int32_t thingIndex{ -1 };
    std::string thingName{};
    std::uint32_t omittedDifficultyFlags{};
    std::string message{};
};

/**
 * Flags every placed COG Thing reference whose effective Thing flags include
 * TF_NOEASY (0x1000), TF_NOMEDIUM (0x2000), TF_NOHARD (0x4000), or TF_NOMULTI
 * (0x8000). When retail JK/MotS omits a Thing on a difficulty level, its slot
 * is recycled at runtime and the COG silently acts on a later spawned entity.
 */
[[nodiscard]] std::vector<CogDifficultyRecyclingIssue> lintCogDifficultySlotRecycling(
    const Level& level,
    const assets::Templates* templates = nullptr);

/**
 * Scans raw COG bytes for retail authoring hazards:
 * - embedded NUL (`0x00`) bytes (`embeddedNulByte`)
 * - non-ASCII / invalid UTF-8 high bytes (`nonAsciiSourceBytes`)
 * - undeclared implicit identifiers in code (`undeclaredImplicitSymbol`)
 * - sequential label fallthrough between consecutive message handlers missing
 *   `return`/`stop` (`messageHandlerFallthrough`)
 */
[[nodiscard]] std::vector<assets::CogDiagnostic> lintCogSourceHazards(
    std::string_view fileName,
    std::string_view rawBytes,
    assets::CogPreflightTarget target = assets::CogPreflightTarget::jk);

[[nodiscard]] std::vector<assets::CogDiagnostic> lintCogSourceHazards(
    std::string_view fileName,
    std::string_view rawBytes,
    assets::CogPreflightTarget target,
    const assets::CogCompileOptions& compileOptions);

} // namespace sed::level
