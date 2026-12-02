#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "sed/assets/resource_locator.hpp"
#include "sed/assets/tpl.hpp"
#include "sed/color.hpp"
#include "sed/geometry.hpp"
#include "sed/level.hpp"
#include "sed/level/ray_lighting.hpp"

namespace sed::level
{

struct AiSightOptions
{
    double defaultSightDist{ 5.0 };
    double defaultFovCos{ 0.0 };
    std::optional<double> overrideSightDist{};
    std::optional<double> overrideFovCos{};
    std::optional<double> overrideFovDegrees{};
    bool targetStationary{ false };
    bool aiInactive{ false };
    /** Auxiliary eye offset used only to diagnose floor-lip occlusion vs eye-to-eye sightlines. */
    TVector aiEyeOffset{ 0.0, 0.0, 0.06 };
    double targetEyeHeight{ 0.06 };
};

struct AiSightSample
{
    TVector targetPos{};
    std::int32_t targetSector{ -1 };
    double distance{};
    double forwardDot{};
    bool inRange{ false };
    bool inFov{ false };
    bool originLosClear{ false };
    bool eyeToEyeClear{ false };
    bool occludedByFloorLip{ false };
    bool visible{ false };
    double detectionScore{ 0.0 };
    std::optional<SurfaceRef> blockingSurface{};
};

struct AiSightReport
{
    bool validAiThing{ false };
    std::int32_t aiThingIndex{ -1 };
    std::int32_t aiSector{ -1 };
    TVector aiOrigin{};
    TVector aiForward{};
    double effectiveSightDist{};
    double effectiveFovCos{};
    std::size_t visibleSampleCount{};
    std::size_t floorLipOccludedCount{};
    std::vector<AiSightSample> samples{};
};

enum class JumpPreset : std::uint8_t
{
    WalkJump,
    RunJump,
    ForceJump1,
    ForceJump2,
    ForceJump3,
    ForceJump4,
    KellLeap,
    Custom,
};

struct JumpArcRequest
{
    TVector startPos{};
    TVector horizontalDir{ 0.0, 1.0, 0.0 };
    std::int32_t startSector{ -1 };
    JumpPreset preset{ JumpPreset::RunJump };
    double customSpeedXY{ 2.0 };
    double customVelZ{ 1.5 };
    double actorRadius{ 0.065 };
    std::optional<double> gravityOverride{};
    double airDrag{ 0.0 };
    double timeStep{ 0.005 };
    double maxDuration{ 5.0 };
};

struct JumpArcResult
{
    bool landed{ false };
    bool clippedCeiling{ false };
    bool walkableLanding{ false };
    bool slideOffHazard{ false };
    TVector launchVelocity{};
    TVector apexPos{};
    double apexTime{};
    TVector landingPos{};
    TVector landingNormal{};
    std::int32_t landingSector{ -1 };
    std::optional<SurfaceRef> landingSurface{};
    std::optional<SurfaceRef> ceilingClipSurface{};
    TVector ceilingClipPos{};
    double flightTime{};
    double impactSpeed{};
    double landingFallDamage{};
    std::vector<TVector> trajectory{};
};

struct WaterSegmentSpan
{
    bool underwater{ false };
    double length{};
    ColorF tint{ ColorWhite };
};

struct WaterRayTraceResult
{
    bool hitSolid{ false };
    bool refracted{ false };
    bool totalInternalReflection{ false };
    std::int32_t finalSector{ -1 };
    std::optional<SurfaceRef> hitSurface{};
    TVector hitPos{};
    TVector finalDirection{};
    double totalDistance{};
    double underwaterDistance{};
    ColorF attenuation{ ColorWhite };
};

/**
 * Reproduces retail `sithAI_CanDetectSightThing` along `targetPath`:
 * casts a portal-traversing LOS ray from AI Thing origin (NOT eyeoffset),
 * gates by FOV cosine and sightdist, applies linear falloff past 2.0 JKU,
 * multiplies by `(ambient + 0.2)` in dark sectors (`ambient < 0.5`), and
 * applies `0.5x` stationary-target / `0.5x` inactive-AI multipliers.
 */
[[nodiscard]] AiSightReport evaluateAiSightAlongSamples(
    const Level& level,
    const assets::Templates* templates,
    const assets::ResourceLocator* resources,
    std::int32_t aiThingIndex,
    std::span<const TVector> targetPath,
    const AiSightOptions& options = {});

/**
 * Traces a portal-traversing sphere-swept ballistic jump or Force-leap parabola
 * (`WalkJump`, `RunJump`, `ForceJump1..4`, `KellLeap`, or `Custom`), reporting
 * apex, ceiling/lintel clips, landing `SurfaceRef`, walkable normal check (`n_z > 0.80`),
 * and exact Sith landing fall-damage cost.
 */
[[nodiscard]] JumpArcResult traceBallisticJumpArc(
    const Level& level,
    const JumpArcRequest& request);

/**
 * Evaluates Snell's law refraction (`eta = n1 / n2`, e.g. `1 / 1.333` air->water
 * or `1.333` water->air) at a water portal interface. When `k < 0` (`theta > 48.6 deg`
 * underwater-to-air), sets `totalInternalReflection = true` and returns the reflected
 * unit direction back into the underwater sector instead of dropping the ray.
 */
[[nodiscard]] TVector refractOrReflectWaterPortalRay(
    TVector incidentDir,
    TVector interfaceNormal,
    double eta,
    bool& totalInternalReflection) noexcept;

/**
 * Computes contiguous per-water-body RGB absorption (`tint^clamp(D_body, 0, 1)`),
 * ignoring dry air travel and resetting `D_body = 0` on re-entering dry sectors,
 * so a single underwater sector and a multi-sector split pool absorb identically.
 */
[[nodiscard]] ColorF computePerBodyWaterAttenuation(
    std::span<const WaterSegmentSpan> segments,
    double absorptionUnitDepth = 1.0) noexcept;

/**
 * Portal-traversing optical ray evaluator across dry and `SECF_Underwater (0x2)` sectors,
 * optionally applying Snell refraction + Total Internal Reflection at dry<->wet portals
 * while accumulating contiguous per-body water tint absorption.
 */
[[nodiscard]] WaterRayTraceResult traceWaterOpticalRay(
    const Level& level,
    std::int32_t startSector,
    TVector origin,
    TVector direction,
    double maxDistance = 100.0,
    bool refractWater = true) noexcept;

/**
 * Extracts `geoset 0` opaque triangles of placed static `LEVELGEO` Things
 * (`thingflags & 0x48` or `0x40`, `move=none`, zero path frames, excluding
 * pickups/actors/movers), transformed into world space and assigned to overlapped
 * sectors as `RayLightingBlocker` records.
 */
[[nodiscard]] std::vector<RayLightingBlocker> collectStaticLevelGeoBlockers(
    const Level& level,
    const assets::Templates& templates,
    const assets::ResourceLocator& resources);

} // namespace sed::level
