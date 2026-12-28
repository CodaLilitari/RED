#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "sed/assets/cog_compiler.hpp"
#include "sed/assets/cog_preflight.hpp"
#include "sed/assets/cog_schema.hpp"
#include "sed/level.hpp"
#include "sed/level/cog_bindings.hpp"

namespace sed::ui::cog
{

/**
 * Wording for raw positional editing without a verified layout.
 * Read-only Indy inspection has its own banner and no typed edits.
 */
inline constexpr std::string_view kCogPositionalFallbackLabel =
    "editing values positionally without guessed types";

/** Only typed mode permits named rebinding. */
enum class PlacedCogRowMode
{
    typed,
    indyReadOnly,
    positionalFallback,
};

/** Typed rows require a complete schema with an exact parameter count. */
PlacedCogRowMode placedCogRowMode(
    const level::CogBindingDescription& description) noexcept;

/** Indy inspection names each slot by its zero-based ordinal as well as its symbol. */
std::string placedCogParameterLabel(const level::CogBindingRow& row, PlacedCogRowMode mode);

struct PlacedCogMapSlot
{
    std::string name;
    level::CogBindingTarget target;
};

/** Includes explicitly unbound map parameters. Never guesses from positional values. */
std::vector<PlacedCogMapSlot> placedCogMapSlots(const level::CogBindingDescription& description);

/** One display row for the placed-COG bindings view. */
struct PlacedCogRowView
{
    std::int32_t parameterIndex{};
    /** Symbol, ordinal and symbol, or raw value label according to display mode. */
    std::string label{};
    /** Declared kind spelling when available. */
    std::string typeName{};
    std::string rawValue{};
    /** Resolved target status plus detail; never a guessed reference. */
    std::string targetText{};
    /** `linkid`/`mask` wording; empty when the row has no symbol. */
    std::string linkText{};
    bool eventLinkCandidate{ false };
};

/** Builds display rows; reference and event-link fields stay separate. */
std::vector<PlacedCogRowView> buildPlacedCogRows(
    const level::CogBindingDescription& description);

/**
 * Read-only inspection notice or the reason for raw positional fallback.
 * Empty for typed editing.
 */
std::string placedCogFallbackNote(
    const level::CogBindingDescription& description);

/** Measured retail registry for one project kind. */
assets::CogPreflightTarget cogPreflightTargetForProject(
    ProjectType kind) noexcept;

/**
 * Display lines for one lexical preflight. The first line always carries
 * the not-a-compiler method qualifier; availability findings name their
 * source lines and whether the spelling exists in the other retail table.
 */
std::vector<std::string> formatCogPreflightLines(
    const assets::CogPreflightResult& result);

/**
 * Display lines for one compile: the engine's verdict (loads or refused),
 * the error and warning counts, then each finding as "line N: severity:
 * message". With `listing`, the compiled code follows.
 */
std::vector<std::string> formatCogCompileLines(
    const assets::CogCompileResult& result, bool listing = false);

/** Stable refusal text: the prepare code first, then its message. */
std::string formatCogMutationRefusal(
    const level::CogMutationFailure& failure);

/**
 * Keywords the COG lexer recognises but the grammar cannot execute
 * (`break`/`continue` have no statement production; `switch` is not a
 * captured keyword). Completion must never present them as working
 * statements (COG_SLICE_SPEC 3.9).
 */
bool cogCompletionWordIsNonWorkingStatement(
    std::string_view word) noexcept;

} // namespace sed::ui::cog
