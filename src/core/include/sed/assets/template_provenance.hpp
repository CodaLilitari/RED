#pragma once

#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "sed/assets/tpl.hpp"
#include "sed/level.hpp"

namespace sed::assets
{

/** Per-field inheritance provenance entry for a template or placed `Thing` instance (`ASSET-01`). */
struct TemplateFieldProvenance
{
    std::string name{};
    std::string effectiveValue{};
    /** Defining template name in `chain`, or `"instance"` when overridden on a placed `Thing`. */
    std::string definingSource{};
    /** Previous effective value in the inheritance chain when overridden, or `std::nullopt` if first defined here. */
    std::optional<std::string> overriddenFrom{};

    bool operator==(const TemplateFieldProvenance&) const noexcept = default;
};

/** Full root-to-leaf inheritance provenance report for a template and optional placed `Thing`. */
struct TemplateProvenanceReport
{
    /** Ordered root-to-leaf ancestor template names (e.g. `{"_actor", "_humanactor", "reeyeesgun", "reeyeesbhgun"}`). */
    std::vector<std::string> chain{};
    /** Missing parent (or missing leaf template) name if the chain terminated early; empty when complete. */
    std::optional<std::string> missingParent{};
    /** True when a cycle in `ThingTemplate::parent` was detected and broken cleanly. */
    bool hasCycle{ false };
    /** Sorted effective parameters across the template chain plus any placed `Thing` overrides. */
    std::vector<TemplateFieldProvenance> fields{};
    /** Sorted parameters explicitly authored/overridden on `instance` (empty when `instance == nullptr`). */
    std::vector<TemplateFieldProvenance> instanceOverrides{};
};

/**
 * Resolves per-field inheritance provenance from root ancestor down to `templateName`
 * (plus optional placed `Thing* instance` overrides), cleanly detecting and breaking
 * any missing parent links or inheritance cycles.
 */
[[nodiscard]] TemplateProvenanceReport resolveTemplateProvenance(
    const Templates& templates,
    std::string_view templateName,
    const Thing* instance = nullptr);

/**
 * Overload combining base `Templates` (e.g. `master.tpl` / `mots.tpl`) with level-local
 * `ThingTemplate` definitions (where level-local templates shadow base templates of the same name).
 */
[[nodiscard]] TemplateProvenanceReport resolveTemplateProvenance(
    const Templates& baseTemplates,
    std::span<const ThingTemplate> levelTemplates,
    std::string_view templateName,
    const Thing* instance = nullptr);

} // namespace sed::assets
