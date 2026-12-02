#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "sed/assets/3do.hpp"
#include "sed/assets/cog_compiler.hpp"
#include "sed/assets/cog_runtime.hpp"
#include "sed/geometry.hpp"
#include "sed/level.hpp"
#include "sed/level/gameplay_assistants.hpp"

namespace sed::level
{

inline constexpr std::string_view kDestructibleAssistantScript = "red_destructible.cog";
inline constexpr std::string_view kSlashGrateStockScript = "00_slashgrate.cog";
inline constexpr std::string_view kConveyorStockScript = "00_conveyor.cog";
inline constexpr std::string_view kWindTunnelAssistantScript = "red_wind.cog";
inline constexpr std::string_view kHazardSectorAssistantScript = "red_hazard.cog";
inline constexpr std::string_view kTeleporterAssistantScript = "red_teleport.cog";

enum class GeosithAssistantKind : std::uint8_t
{
    DestructibleWall = 0,
    SlashGrate = 1,
    Conveyor = 2,
    WindTunnel = 3,
    HazardSector = 4,
    Teleporter = 5,
};

struct GeneratedDebrisShard
{
    std::int32_t shardIndex{};
    std::string modelFileName{};
    std::string templateName{};
    TVector localOffset{};
    TVector impulseVelocity{};
    double radius{};
    assets::Model3do model{};
    std::string model3doText{};
};

struct DestructibleWallOptions
{
    /** Number of seeded 3D Voronoi fracture sites (must be in [8, 64]; default 12). */
    std::int32_t shardCount{ 12 };
    std::uint32_t randomSeed{ 0x5EED1234u };
    double hitPoints{ 10.0 };
    double shardLifetimeSec{ 4.0 };
    double shardOutwardSpeed{ 1.8 };
    /** DamageClass bitmask gate (default 0x4 explosion | 0x8 saber = 0xC). */
    std::int32_t damageClassMask{ 0x4 | 0x8 };
    std::string namePrefix{ "dwall" };
    std::string interiorShardMaterial{ "dflt.mat" };
    std::string breakSound{ "exp_rock.wav" };
};

struct DestructibleWallResult
{
    bool ok{ false };
    std::string error{};

    std::int32_t wallThingIndex{ -1 };
    std::int32_t placedCogIndex{ -1 };
    std::string intactModelFileName{};
    std::string intactTemplateName{};
    assets::Model3do intactModel{};
    std::string intactModel3doText{};

    std::vector<GeneratedDebrisShard> shards{};
    std::vector<ThingTemplate> registeredTemplates{};
    std::vector<SurfaceRef> openedPortals{};

    std::string generatedScriptName{};
    std::string generatedScriptText{};

    [[nodiscard]] explicit operator bool() const noexcept { return ok; }
};

struct SlashGrateOptions
{
    std::string grateMaterial{ "08tgrate.mat" };
    std::string slashSound{ "saberslash1.wav" };
    bool allowExplosion{ false };
};

struct ConveyorAssistantOptions
{
    TVector worldDirection{ 1.0, 0.0, 0.0 };
    double speed{ 1.5 };
};

struct WindTunnelOptions
{
    TVector direction{ 0.0, 0.0, 1.0 };
    /** Thrust magnitude in [0.25, 100.0]. */
    double speed{ 4.0 };
    std::string ambientSound{};
};

enum class HazardKind : std::uint8_t
{
    Lava = 0,
    Acid = 1,
    Electricity = 2,
};

struct HazardSectorOptions
{
    HazardKind kind{ HazardKind::Lava };
    double damagePerTick{ 10.0 };
    double tickIntervalSec{ 0.5 };
    std::string overrideFloorMaterial{};
    std::string sparkTemplate{ "+sparks" };
    std::string zapSound{ "forcefieldhit01.wav" };
};

struct TeleporterAssistantOptions
{
    /** Existing ghost Thing indices (>= 0), or -1 to spawn new ghost Things at posA / posB. */
    std::int32_t padAThing{ -1 };
    std::int32_t padBThing{ -1 };
    std::int32_t sectorA{ 0 };
    std::int32_t sectorB{ 0 };
    TVector positionA{};
    TVector positionB{ 1.0, 0.0, 0.0 };
    double yawA{ 0.0 };
    double yawB{ 180.0 };

    bool twoWay{ true };
    double triggerRadius{ 0.25 };
    /** Exit hysteresis radius (> triggerRadius); 0 auto-computes a safe hysteresis lock radius. */
    double exitHysteresisRadius{ 0.0 };
    std::string sparkTemplate{ "+telesparks" };
    std::string teleportSound{ "ForceThrow01.wav" };
};

struct GeosithAssistantResult
{
    bool ok{ false };
    std::string error{};
    std::int32_t placedCogIndex{ -1 };
    std::vector<std::int32_t> replacedCogIndices{};
    std::string generatedScriptName{};
    std::string generatedScriptText{};
    std::vector<TVector> projectedDirections{};
    std::int32_t padAThing{ -1 };
    std::int32_t padBThing{ -1 };

    [[nodiscard]] explicit operator bool() const noexcept { return ok; }
};

/**
 * 1. Exports intact `_walkstruct` 3DO, fractures sector polyhedra against 3D Voronoi
 *    bisector half-spaces around K >= 8 seeded interior sites into convex debris 3DO
 *    shards + throwable templates, and wires saber/explosion-gated `red_destructible.cog`.
 */
[[nodiscard]] DestructibleWallResult levelMakeDestructibleWall(
    Level& level,
    std::span<const std::int32_t> sectors,
    const DestructibleWallOptions& options = {});

/**
 * 2. Configures an impassable two-sided grate adjoin (`08tgrate.mat` on both sides)
 *    and wires `00_slashgrate.cog` saber-cuttable script.
 */
[[nodiscard]] GeosithAssistantResult levelSlashGrateAssistant(
    Level& level,
    SurfaceRef targetAdjoin,
    const SlashGrateOptions& options = {});

/**
 * 3. Projects world belt direction into each selected surface plane (`normalize(d - (d.n)n)`)
 *    and wires `00_conveyor.cog` / `SlideWall` idempotently (replacing prior belt bindings).
 */
[[nodiscard]] GeosithAssistantResult levelConveyorAssistant(
    Level& level,
    std::span<const SurfaceRef> surfaces,
    const ConveyorAssistantOptions& options);

/**
 * 4. Configures 3D `SectorThrust` (`0.25..100`) and startup-persistent `red_wind.cog`.
 */
[[nodiscard]] GeosithAssistantResult levelWindTunnelAssistant(
    Level& level,
    std::span<const std::int32_t> sectors,
    const WindTunnelOptions& options);

/**
 * 5. Configures `Lava` (dry, red tint), `Acid` (`SECF_Underwater`, yellow tint), or
 *    `Electricity` (spark/lightning FX + sound) with periodic `DamageThing` (`red_hazard.cog`).
 */
[[nodiscard]] GeosithAssistantResult levelHazardSectorAssistant(
    Level& level,
    std::span<const std::int32_t> sectors,
    const HazardSectorOptions& options);

/**
 * 6. Configures one-way or two-way ghost pair (>= 0.5 JKU apart) wired to `red_teleport.cog`
 *    with exit-radius hysteresis lock preventing two-way ping-pong.
 */
[[nodiscard]] GeosithAssistantResult levelTeleporterAssistant(
    Level& level,
    const TeleporterAssistantOptions& options);

/**
 * Compiles `scriptText` (`0` errors and `0` warnings required) and executes the
 * placed COG in `CogRuntime` against a tailored behavioral scenario for `kind`.
 */
[[nodiscard]] AssistantCheck verifyGeosithAssistantCog(
    const Level& level,
    GeosithAssistantKind kind,
    std::int32_t cogIndex,
    std::string_view scriptText,
    assets::CogPreflightTarget target = assets::CogPreflightTarget::jk);

} // namespace sed::level
