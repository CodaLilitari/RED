#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "sed/assets/3do.hpp"
#include "sed/assets/resource_locator.hpp"
#include "sed/assets/tpl.hpp"
#include "sed/geometry.hpp"
#include "sed/level.hpp"
#include "sed/level/engine_profile.hpp"

namespace sed::level
{

inline constexpr std::uint32_t kRetailMaxWorldThingSlots = 639u;

enum class HeadroomFindingSeverity : std::uint8_t
{
    Info = 0,
    Warning = 1,
    Error = 2,
};

struct RuntimeHeadroomFinding
{
    HeadroomFindingSeverity severity{ HeadroomFindingSeverity::Warning };
    std::string code{};
    std::string message{};
    std::string templateName{};
    std::string fieldName{};
};

struct RuntimeHeadroomOptions
{
    /** Enforce retail JK.EXE 1.01 / JKM.EXE 1.0 640-slot (`0..639`) sister-array ceiling. */
    bool retailProfile{ true };
    std::uint32_t maxRetailSlots{ kRetailMaxWorldThingSlots };
    /** Minimum recommended dynamic spawn slots above max active placed Things (ZED rule: 200). */
    std::size_t minDynamicHeadroom{ 200u };
    /** Optional locator to count static COG `CreateThing*` / `FireProjectile` spawner verbs. */
    const assets::ResourceLocator* resources{ nullptr };
    /** Optional target engine profile; unset retains legacy `retailProfile` / `maxRetailSlots` behavior. */
    std::optional<EngineProfileId> engineProfile{};
};

struct RuntimeHeadroomReport
{
    EngineProfileId effectiveEngineProfile{ EngineProfileId::RetailJk };
    std::size_t profileThingSlotLimit{ kRetailMaxWorldThingSlots };
    std::size_t placedThingCount{};
    std::size_t exportedWorldThingsHeader{};
    std::size_t activeEasy{};
    std::size_t activeMedium{};
    std::size_t activeHard{};
    std::size_t activeMultiplayer{};
    std::size_t maxActiveThings{};
    std::size_t effectiveDynamicHeadroom{};
    std::size_t cogDynamicSpawnerCalls{};
    std::vector<RuntimeHeadroomFinding> findings{};

    [[nodiscard]] bool hasErrors() const noexcept;
    [[nodiscard]] bool hasFinding(std::string_view code) const noexcept;
};

/**
 * Audits retail `640` (`0..639`) hard World-Things slot ceiling, per-difficulty &
 * multiplayer active Thing counts (`TF_NOEASY/MEDIUM/HARD/MULTI`, `TF_DISABLED`),
 * `< 200` dynamic spawn headroom, and embedded vs catalog template `cog`/`ai`/`pup`/`snd` drift.
 */
[[nodiscard]] RuntimeHeadroomReport auditRuntimeThingAndPoolHeadroom(
    const Level& level,
    const assets::Templates* catalogTemplates = nullptr,
    const RuntimeHeadroomOptions& options = {});

/**
 * Clamps `level.exportBufferExtras.things` so `level.things.size() + exportBufferExtras.things <= maxRetailSlots`.
 * Returns false without modifying `level` when `level.things.size() > maxRetailSlots`.
 */
bool levelClampRetailWorldThingsBuffer(
    Level& level,
    std::uint32_t maxRetailSlots = kRetailMaxWorldThingSlots) noexcept;

struct CogThingRenumberResult
{
    bool ok{ false };
    std::string errorCode{};
    std::string error{};
    std::size_t remappedSlotCount{};
    std::size_t unboundSlotCount{};

    [[nodiscard]] explicit operator bool() const noexcept { return ok; }
};

/**
 * Remaps `PlacedCog` Thing-reference slots across `oldToNewThingIndex`, resolving
 * `.cog` symbol types from `resources` whenever raw JKL `CogValue` rows are untyped.
 * Leaves `int`, `flex`, `sector`, `surface`, and `vector` arguments untouched.
 */
[[nodiscard]] CogThingRenumberResult renumberCogThingReferencesBySchema(
    Level& level,
    std::span<const std::int32_t> oldToNewThingIndex,
    const assets::ResourceLocator* resources = nullptr,
    bool forceUnbindDeleted = false);

struct StaticThingMergeCluster
{
    std::int32_t sector{ -1 };
    std::int32_t collide{ 0 };
    std::uint32_t thingFlags{ 0 };
    TVector origin{};
    double radius{};
    std::vector<std::int32_t> memberThingIndices{};
    std::string mergedModelFileName{};
    std::string mergedTemplateName{};
    assets::Model3do mergedModel{};
    std::string mergedModel3doText{};
    ThingTemplate mergedTemplate{};
};

struct StaticThingMergeOptions
{
    /** Optional explicit candidate subset; empty scans all eligible static Things in `level`. */
    std::vector<std::int32_t> explicitCandidateThings{};
    /** Maximum bounding radius (JKU) for a single merged cluster. */
    double maxClusterRadius{ 8.0 };
    /** Target maximum members per `collide=0` visual-only HNode cluster (must stay <= 63). */
    std::size_t maxVisualMembersPerCluster{ 32u };
    /** Filename/template prefix for merged outputs. */
    std::string namePrefix{ "mrg" };
    /** Clamp `exportBufferExtras.things` to retail 639 ceiling after merging when <= 639 Things remain. */
    bool clampRetailWorldThingsHeader{ true };
};

struct StaticThingMergePlan
{
    bool ok{ false };
    std::string errorCode{};
    std::string error{};

    std::size_t originalThingCount{};
    std::size_t projectedThingCount{};
    std::size_t mergedInputThingCount{};
    bool clampRetailWorldThingsHeader{ true };
    std::vector<StaticThingMergeCluster> clusters{};
    std::vector<std::string> warnings{};

    [[nodiscard]] explicit operator bool() const noexcept { return ok; }
};

struct StaticThingMergeReceipt
{
    bool ok{ false };
    std::string errorCode{};
    std::string error{};

    std::size_t beforeThingCount{};
    std::size_t afterThingCount{};
    std::size_t clustersCreated{};
    std::size_t cogThingSlotsRemapped{};
    std::vector<std::int32_t> oldToNewThingIndex{};
    std::vector<std::filesystem::path> writtenModelFiles{};

    [[nodiscard]] explicit operator bool() const noexcept { return ok; }
};

/**
 * Plans merging unscripted `move=none` static 3DO Things per `(sector, collide, thingflags)`:
 * - `collide == 3`: greedy surface-area-heuristic root-space mesh baking (`<= 512` verts &
 *   `<= 512` faces per mesh, cluster centroid inside sector).
 * - `collide == 0`: spatial k-means keeping local meshes under offset `HNode`s for frustum culling.
 */
[[nodiscard]] StaticThingMergePlan planStaticWorldThingMerge(
    const Level& level,
    const assets::Templates& templates,
    const assets::ResourceLocator& resources,
    const StaticThingMergeOptions& options = {});

/**
 * Stages merged `.3do` files (`create-only`) in `modelOutDir`, registers merged templates,
 * compacts merged Things, preserves script-spawned templates, and renumbers all `PlacedCog`
 * Thing references via `.cog` symbol types.
 */
[[nodiscard]] StaticThingMergeReceipt applyStaticWorldThingMerge(
    Level& level,
    assets::Templates& templates,
    const StaticThingMergePlan& plan,
    const std::filesystem::path& modelOutDir,
    const assets::ResourceLocator* resources = nullptr);

} // namespace sed::level
