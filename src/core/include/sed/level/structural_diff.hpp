#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "sed/level.hpp"

namespace sed::level
{

enum class StructuralDiffKind : std::uint8_t
{
    sectorAdded,
    sectorRemoved,
    sectorReshaped,
    portalLinked,
    portalUnlinked,
    surfaceMaterialChanged,
    lightingDelta,
    thingAdded,
    thingRemoved,
    thingMoved,
    thingRetemplated,
    cogAdded,
    cogRemoved,
    cogRewired,
};

[[nodiscard]] std::string_view structuralDiffKindName(StructuralDiffKind kind) noexcept;

struct StructuralDiffOptions
{
    /** Match sectors by persistent editor/logical ID when spatially compatible before IoU fallback. */
    bool preferPersistentEditorIds{ true };
    /** Minimum combined 3D AABB + vertex-set IoU required to match renumbered sectors. */
    double minSectorMatchIou{ 0.85 };
    /** Vertex/Thing position tolerance in JKU. */
    double geometryEpsilon{ 1e-4 };
    /** Ambient/extra/corner lighting tolerance. */
    double lightingEpsilon{ 2e-3 };
    /** Suppress redundant portalUnlinked notices when the neighbor sector itself was removed. */
    bool suppressCascadedPortalUnlinkOnRemovedSector{ true };
};

struct StructuralDiffRecord
{
    StructuralDiffKind kind{ StructuralDiffKind::sectorReshaped };
    std::int32_t beforeIndex{ -1 };
    std::int32_t afterIndex{ -1 };
    std::optional<SurfaceRef> beforeSurface{};
    std::optional<SurfaceRef> afterSurface{};
    std::string summary{};
};

struct StructuralLevelDiff
{
    std::vector<std::int32_t> beforeToAfterSector{};
    std::vector<std::int32_t> afterToBeforeSector{};
    std::size_t matchedSectorCount{};
    std::vector<StructuralDiffRecord> records{};

    [[nodiscard]] bool empty() const noexcept { return records.empty(); }
    [[nodiscard]] std::size_t count(StructuralDiffKind kind) const noexcept;
};

/**
 * Computes a mapper-legible structural diff between `before` and `after`, matching
 * sectors across index compactions by persistent editor/logical ID and 3D AABB +
 * vertex-set IoU (>= 0.85), and translating portal, Thing, and PlacedCog references
 * through the canonical match map so pure index shifts produce zero noise.
 */
[[nodiscard]] StructuralLevelDiff computeStructuralLevelDiff(
    const Level& before,
    const Level& after,
    const StructuralDiffOptions& options = {});

} // namespace sed::level
