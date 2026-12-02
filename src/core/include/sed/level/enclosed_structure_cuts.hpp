#pragma once

#include "sed/level.hpp"
#include "sed/level/recipes.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace sed::level
{

struct EnclosedBeamResult
{
    bool ok{ false };
    /** Kept hollow beam/duct sector index when `removeSolidInterior == false`; -1 when removed as solid pillar. */
    std::int32_t beamSector{ -1 };
    /** Sectors outside the Oriented Bounding Prism (at most 4 lateral prism cuts + original host piece). */
    std::vector<std::int32_t> outerRoomSectors{};
    /** Sectors inside the Oriented Bounding Prism surrounding the beam hull. */
    std::vector<std::int32_t> enclosureSectors{};
    std::size_t lateralPrismCutsApplied{};
    std::size_t hullCutsApplied{};
    std::string error{};
};

struct SmoothStairCutOptions
{
    /** Optional explicit bottom Z override; defaults to `sector` floor height at `lowWall`. */
    std::optional<double> bottomZ{};
    /** Optional explicit top landing Z override; defaults to inferred ledge/portal height or safe headroom slope. */
    std::optional<double> topZ{};
    /** Optional tread material override (empty inherits sector floor material). */
    std::string treadMaterial{};
    /** Optional riser material override (empty inherits highWall material). */
    std::string riserMaterial{};
};

struct SmoothStairCutResult
{
    bool ok{ false };
    /** Walkable upper sector(s) bounded below by the invisible SF_Floor | SF_Collision ramp plane. */
    std::vector<std::int32_t> upperWalkableSectors{};
    /** Visual triangular step air-pocket sectors visible through the non-passable ramp adjoin. */
    std::vector<std::int32_t> stepWedgeSectors{};
    /** Ramp portal surfaces on `upperWalkableSectors` carrying SF_Floor | SF_Collision without SAF_Move. */
    std::vector<SurfaceRef> rampSurfaces{};
    TVector rampNormal{};
    std::size_t removedUnderStepSectors{};
    std::string error{};
};

/** Extended spiral stair options (supporting floating riser gaps, solid center post, and smooth ramp adjoins). */
struct EnclosedSpiralStairOptions
{
    TVector center{};
    double innerRadius{ 0.5 };
    double outerRadius{ 2.0 };
    double startAngleDegrees{ 0.0 };
    double stepAngleDegrees{ 22.5 };
    double rise{ 0.15 };
    double headroom{ 1.5 };
    std::int32_t steps{ 8 };
    /** Optional vertical open gap beneath each floating tread (0 = solid step riser). */
    double riserGap{ 0.0 };
    /** When true and innerRadius > 0, leaves the central cylinder void as a solid center post. */
    bool solidCenterPost{ true };
    /** When true, adds an upper smooth-walk diagonal ramp collar without SAF_Move over the treads. */
    bool smoothRampAdjoins{ false };
};

struct EnclosedSpiralStairResult
{
    bool ok{ false };
    std::vector<std::int32_t> stepSectors{};
    std::vector<std::int32_t> centerPostCapSectors{};
    std::string error{};
};

/**
 * Builds an Oriented Bounding Prism tightly enclosing `faceA` U `faceB` along
 * axis u = normalize(center(faceB) - center(faceA)), clips the host sector
 * against up to 4 lateral prism planes first (shielding the outer room from
 * shard explosion!), then cleaves the 3D convex hull of `faceA` U `faceB`
 * inside the enclosure (triangulating skew/diamond side quads automatically).
 *
 * When `removeSolidInterior == true`, deletes the interior hull sector so the
 * beam becomes a solid pillar/brace; when `false`, retains it as an adjoined
 * hollow duct/volume sector. Failure-atomic.
 */
[[nodiscard]] EnclosedBeamResult levelCleaveEnclosedBeam(
    Level& level,
    SurfaceRef faceA,
    SurfaceRef faceB,
    bool removeSolidInterior = false);

/**
 * Cuts one diagonal `SF_Floor | SF_Collision` ramp plane (`SAF_Visible | SAF_AllowSoundPass`
 * WITHOUT `SAF_Move`) from bottom-riser to top-tread inside `sector`, slices `steps`
 * visual step risers and treads beneath it, retains the upper triangular air wedges,
 * and deletes all solid under-step wedges (zero extra outer-room portals and zero
 * player/bot riser snagging). Refuses non-walkable slopes (`rampNormal.z <= 0.80`).
 */
[[nodiscard]] SmoothStairCutResult levelCutSmoothRampStairsInSector(
    Level& level,
    std::int32_t sector,
    SurfaceRef highWall,
    SurfaceRef lowWall,
    std::int32_t steps,
    const SmoothStairCutOptions& options = {});

/**
 * Builds spiral stairs with optional floating riser gaps, solid center post,
 * and smooth-ramp adjoin configuration.
 */
[[nodiscard]] EnclosedSpiralStairResult levelBuildEnclosedSpiralStairs(
    Level& level,
    const EnclosedSpiralStairOptions& options);

} // namespace sed::level
