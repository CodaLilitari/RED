#pragma once

#include <optional>
#include <span>

#include "sed/assets/sed.hpp"
#include "sed/level.hpp"

namespace sed::assets
{

/** Optional SED section carrying per-light RGB fields that the
 * binary Lights section does not model (`rgbIntensity`,
 * `legacyRgbRange`). Presence is exact: a light with both fields
 * absent produces no section at all, so files written for levels
 * without RGB data stay byte-identical to older builds. Values are
 * stored as IEEE-754 bit patterns (signed zero survives). */
inline constexpr std::array<char, 4> SedLightRgbSectionType{ 'l', 'r', 'g', 'b' };

/** Optional SED section carrying ARCH authoring provenance
 * (`Level::motsArchAuthoring`). Imported entries keep
 * ImportedUnknown; no state is upgraded by persistence. */
inline constexpr std::array<char, 4> SedArchAuthoringSectionType{ 'a', 'r', 'c', 'a' };

/** Optional SED section carrying persistent logical surface/sector IDs and
 * `Level::cogLogicalBindings` for split-safe COG authoring. Omitted when empty. */
inline constexpr std::array<char, 4> SedLogicalCogSectionType{ 'l', 'c', 'o', 'g' };

/** Optional SED section carrying spotlight geometry, non-destructive lighting
 * adjustments, emissive material overrides, and extended JK RGB lighting flag. */
inline constexpr std::array<char, 4> SedLightingMetaSectionType{ 'l', 'm', 'e', 't' };

/** Optional SED section carrying entity protection flags (pinned/ghost/do-not-export),
 * overlapping named selection sets, and linked/instanced sector prefabs. */
inline constexpr std::array<char, 4> SedWorkspaceMetaSectionType{ 'w', 'm', 'e', 't' };

/** Builds the light-RGB section, or nullopt when no light carries
 * either field. Throws std::invalid_argument on non-finite values. */
[[nodiscard]] std::optional<SedOptionalSection> makeSedLightRgbSection(
    const Level& level);

/** Applies the light-RGB section to a loaded level.
 * Returns false when no such section is present (fields stay
 * absent). Throws std::invalid_argument on a malformed payload,
 * a duplicate section, or a count mismatch - mismatched data is
 * rejected, never partially applied. */
bool applySedLightRgbSection(
    Level& level, std::span<const SedOptionalSection> sections);

/** Builds the ARCH-authoring section, or nullopt when the level
 * has no authoring entries. */
[[nodiscard]] std::optional<SedOptionalSection> makeSedArchAuthoringSection(
    const Level& level);

/** Applies the ARCH-authoring section. Same contract as
 * applySedLightRgbSection: false when absent, throw on malformed
 * or duplicate data. */
bool applySedArchAuthoringSection(
    Level& level, std::span<const SedOptionalSection> sections);

/** Builds the logical-COG extension section, or nullopt when empty. */
[[nodiscard]] std::optional<SedOptionalSection> makeSedLogicalCogSection(
    const Level& level);
bool applySedLogicalCogSection(
    Level& level, std::span<const SedOptionalSection> sections);

/** Builds the lighting-metadata extension section, or nullopt when empty. */
[[nodiscard]] std::optional<SedOptionalSection> makeSedLightingMetaSection(
    const Level& level);
bool applySedLightingMetaSection(
    Level& level, std::span<const SedOptionalSection> sections);

/** Builds the workspace-metadata extension section, or nullopt when empty. */
[[nodiscard]] std::optional<SedOptionalSection> makeSedWorkspaceMetaSection(
    const Level& level);
bool applySedWorkspaceMetaSection(
    Level& level, std::span<const SedOptionalSection> sections);

/** Original DroidWorks or Indy level text for export of data that has no native
 * Level counterpart. Does not replace editable fields or pending COG state. */
inline constexpr std::array<char, 4> SedDroidWorksImportSectionType{ 'd', 'w', 'j', 'k' };
inline constexpr std::array<char, 4> SedIjimImportSectionType{ 'i', 'j', 'n', 'y' };
[[nodiscard]] std::optional<SedOptionalSection> makeSedLevelImportSection(
    const Level& level);
bool applySedLevelImportSection(
    Level& level, std::span<const SedOptionalSection> sections);

/** Appends all present optional core RED extension sections (`lcog`, `lmet`, `wmet`, `dwjk`, `ijny`). */
void appendSedExtendedSections(
    const Level& level, std::vector<SedOptionalSection>& out);

/** Applies all present optional core RED extension sections (`lcog`, `lmet`, `wmet`, `dwjk`, `ijny`). */
void applySedExtendedSections(
    Level& level, std::span<const SedOptionalSection> sections);

} // namespace sed::assets
