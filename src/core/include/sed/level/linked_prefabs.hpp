#pragma once

#include "sed/level.hpp"
#include "sed/level/prefab.hpp"

#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace sed::level
{

struct LinkedPrefabPlaceResult
{
    bool ok{ false };
    std::string instanceId{};
    std::vector<std::int32_t> sectorIndices{};
    std::string error{};
};

struct LinkedPrefabPropagateResult
{
    bool ok{ false };
    std::size_t instancesUpdated{};
    std::size_t sectorsCreated{};
    std::size_t sectorsRemoved{};
    std::string error{};
};

/** Captures `sourceSectors` into a hash-bound `LinkedPrefabDefinition` stored on `level`. */
[[nodiscard]] std::optional<std::string> levelRegisterLinkedPrefab(
    Level& level,
    std::string_view name,
    std::span<const std::int32_t> sourceSectors,
    std::int32_t primarySector = -1);

/** Places a new linked instance of `definitionId` at `origin` with optional yaw/pitch/roll and material overrides. */
[[nodiscard]] LinkedPrefabPlaceResult levelPlaceLinkedPrefabInstance(
    Level& level,
    std::string_view definitionId,
    const TVector& origin,
    const TVector& rotation = {},
    std::span<const std::pair<std::string, std::string>> materialOverrides = {});

/**
 * Replaces the master geometry of `definitionId` with `updatedPrefab` and
 * regenerates every linked instance in-place while preserving each instance's
 * placement transform and material overrides. Failure-atomic on error.
 */
[[nodiscard]] LinkedPrefabPropagateResult levelUpdateLinkedPrefabDefinition(
    Level& level,
    std::string_view definitionId,
    const Prefab& updatedPrefab);

/** Detaches one linked prefab instance into ordinary independent editable sectors. */
bool levelDetachLinkedPrefabInstance(Level& level, std::string_view instanceId);

} // namespace sed::level
