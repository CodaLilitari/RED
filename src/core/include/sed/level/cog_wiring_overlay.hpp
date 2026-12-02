#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "sed/geometry.hpp"
#include "sed/level.hpp"
#include "sed/level/cog_links.hpp"

namespace sed::level
{

/** One placed COG script hub in the 3D/2D visual wiring overlay (`COG-01`). */
struct CogWiringNode
{
    std::size_t cogIndex{};
    std::string scriptName{};
    /** Centroid of all resolved spatial target positions, or `(0, 0, 0)` when none exist. */
    TVector hubPosition{};
    bool hasSpatialTargets{ false };
    std::size_t invalidReferenceCount{};
    std::vector<std::string> messageNames{};
};

/** One spatial symbol tether connecting a placed COG hub to a `Thing`, `Sector`, or `Surface`. */
struct CogWiringTether
{
    std::size_t cogIndex{};
    std::size_t parameterIndex{};
    std::string symbolName{};
    CogReferenceKind targetKind{ CogReferenceKind::other };
    std::int32_t targetIndex{ -1 };
    std::optional<SurfaceRef> surfaceRef{};
    TVector startPos{};
    TVector endPos{};
    bool valid{ false };
    bool eventCandidate{ false };
    std::int32_t linkId{};
    std::uint32_t mask{};
};

/** Spatial 3D/2D visual wiring graph across all placed COG instances in a `Level`. */
struct CogWiringGraph
{
    std::vector<CogWiringNode> nodes{};
    std::vector<CogWiringTether> tethers{};
};

/** Options controlling spatial COG wiring graph construction. */
struct CogWiringOptions
{
    /** Emit unassigned `-1` null spatial symbol slots as invalid/unassigned tethers. */
    bool includeNullParameters{ false };
    /** Hydrate spatial tethers from pre-typed `Cog::values` when no script schema archive matches. */
    bool fallbackToTypedCogValues{ true };
};

/**
 * Builds the spatial `CogWiringGraph` for `level` via `inspectPlacedCogLinks`
 * (paging cleanly within its bounded audit window).
 */
[[nodiscard]] CogWiringGraph buildCogWiringGraph(
    const Level& level,
    const std::vector<assets::CogScriptArchive>& archives = {},
    const CogWiringOptions& options = {});

/**
 * Reverse lookup returning all spatial COG tethers wired to an entity identified
 * by `(entityKind, entityIndex)` (`CogReferenceKind::thing`, `sector`, or global `surface`).
 */
[[nodiscard]] std::vector<CogWiringTether> findCogTethersForEntity(
    const CogWiringGraph& graph,
    CogReferenceKind entityKind,
    std::int32_t entityIndex);

/** Reverse lookup returning all spatial COG tethers wired to `surfaceRef`. */
[[nodiscard]] std::vector<CogWiringTether> findCogTethersForEntity(
    const CogWiringGraph& graph,
    SurfaceRef surfaceRef);

/** Reverse lookup returning all spatial COG tethers wired to `thing` in `level`. */
[[nodiscard]] std::vector<CogWiringTether> findCogTethersForEntity(
    const Level& level,
    const CogWiringGraph& graph,
    const Thing& thing);

/** Reverse lookup returning all spatial COG tethers wired to `sector` in `level`. */
[[nodiscard]] std::vector<CogWiringTether> findCogTethersForEntity(
    const Level& level,
    const CogWiringGraph& graph,
    const Sector& sector);

} // namespace sed::level
