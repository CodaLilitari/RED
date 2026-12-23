#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "sed/geometry.hpp"
#include "sed/level/render_budget.hpp"

namespace sed
{
struct Level;
}

namespace sed::assets
{
class Templates;
}

namespace sed::level
{
/** Lights of Things that the JK and MotS renderer keeps for one frame.
 *
 * `sithRender` puts the lights of Things in a list of 32. It fills the list
 * while it lists the sectors of a frame, in the order it reaches them, and
 * then from sectors out of view that lie within two units of a listed one.
 * A light that comes after the 32nd is not in the frame: it lights nothing.
 *
 * JK.EXE, OpenJKDF2, OpenJKDF2-MotS-Fixes and JKWeb all keep 32, also where
 * the visible sector and Thing limits were raised. The fork's modern renderer
 * takes its point lights from the same list. Read from OpenJKDF2-MotS-Fixes
 * 6bf0982 (`sithRender.c`, `SITHREND_NUM_LIGHTS`) and JKWeb 5e3aa80.
 */
inline constexpr std::size_t kThingLightSlots = 32;

/// Sectors out of view give their lights while the way to them is shorter than this.
inline constexpr double kThingLightNeighbourReach = 2.0;

/** A placed Thing that asks for a place in the list. */
struct ThingLightSource
{
    std::int32_t thing{ -1 };
    std::int32_t sector{ -1 };
    /// Its `light`, or 0 when only a headlight counts.
    double light{};
    /// An actor's `lightintensity` when its type flags turn the headlight on, else 0.
    double headlight{};
    /// An invisible Thing (flag 0x10): passed over while its sector is in view, taken when the sector is a
    /// neighbour.
    bool onlyFromNeighbours{};

    /// One for the Thing's own light and one for a headlight.
    [[nodiscard]] std::size_t slots() const noexcept
    {
        return (light > 0.0 ? 1u : 0u) + (headlight > 0.0 ? 1u : 0u);
    }
};

struct ThingLightSources
{
    /// In level order.
    std::vector<ThingLightSource> sources{};
    /// Things whose template, or one it is based on, is not in the level. Whether they give light is not known.
    std::vector<std::int32_t> unresolved{};
};

/** Finds the placed Things that give light when the level starts.
 *
 * The engine reads a template's parameters from left to right over its
 * parent's, and a Thing's own after its template's. `light` sets the
 * intensity and the emit flag (0x1); `thingflags` replaces all flags, so one
 * written after `light` without that bit turns the light off again. An actor
 * or player with type flag 0x4 and a `lightintensity` above 0 has a headlight
 * as well. Disabled (0x80000) and destroyed (0x2) Things give none, and
 * neither do Things the editor does not export.
 *
 * `templates` are looked up after the level's own, for parents the level
 * leaves to the game's static world.
 */
ThingLightSources collectThingLightSources(const Level& level, const assets::Templates* templates = nullptr);

/** What a level's light sources and adjoins look like to the walk; build once for many frames. */
struct ThingLightIndex
{
    /// Per sector, positions in `sources`, in the order the engine holds a sector's Things: last placed first.
    std::vector<std::vector<std::uint32_t>> bySector{};
    std::vector<ThingLightSource> sources{};
    /// Per sector and surface, the adjoin's distance as a JKL states it: from the sector's middle to the
    /// surface's plane, to two decimals. Zero for a surface without an adjoin.
    std::vector<std::vector<double>> adjoinDistance{};
};

ThingLightIndex buildThingLightIndex(const Level& level, std::span<const ThingLightSource> sources);

struct ThingLightFrame
{
    /// False when the walk of the frame's portals ended early; the counts are then a lower bound.
    bool complete{ true };
    std::size_t visibleSectors{};
    /// Places the placed Things ask for in this frame, had the list no end.
    std::size_t wanted{};
    /// Of those, the ones asked for from sectors out of view.
    std::size_t wantedByNeighbours{};
    /// Things that get a place, in the order of the list. An actor with a headlight is named once.
    std::vector<std::int32_t> lit{};
    /// Things the list has no place for, in the order the engine comes to them.
    std::vector<std::int32_t> unlit{};
    /// Portal tests of the frame's walk.
    std::size_t work{};
};

/** One frame's list of Thing lights, by the walk `traceRenderFrame` describes. */
ThingLightFrame traceThingLights(const Level& level, const ThingLightIndex& index, std::int32_t cameraSector,
    const TVector& eye, double yawDegrees, double pitchDegrees, const RenderCamera& camera = {},
    std::size_t workLimit = 4'000'000);

struct ThingLightBudgetOptions
{
    RenderCamera camera{};
    /// Headings tried at each viewpoint, evenly spaced from yaw 0.
    std::size_t yawSteps{ 16 };
    std::vector<double> pitchDegrees{ 0.0, -30.0, 30.0 };
    std::size_t workLimit{ 400'000'000 };
    std::size_t frameWorkLimit{ 4'000'000 };
    /// Places to keep free for what a level does not hold: sabers, shots, explosions, lights a COG turns on.
    std::size_t reserve{ 8 };
};

/** A viewpoint's frame with the most Thing lights. */
struct ThingLightBudgetView
{
    std::int32_t sector{ -1 };
    TVector position{};
    double yawDegrees{};
    double pitchDegrees{};
    std::size_t visibleSectors{};
    std::size_t wanted{};
    std::size_t wantedByNeighbours{};
    /// The first Things of that frame left without a place, at most eight.
    std::vector<std::int32_t> unlit{};
    std::size_t unlitCount{};
    bool complete{ true };
};

struct ThingLightBudgetReport
{
    std::size_t viewpoints{};
    std::size_t frames{};
    /// Viewpoints with a frame that asks for more than `kThingLightSlots`.
    std::size_t overLimit{};
    /// Viewpoints within the limit that leave fewer than `reserve` places free.
    std::size_t tight{};
    /// False when a frame or the audit ran out of work; later viewpoints were then not checked.
    bool complete{ true };
    /// One entry per checked viewpoint, the one that asks for most first (ties by sector index).
    std::vector<ThingLightBudgetView> views{};
};

/** Traces `yawSteps` headings at each pitch from every viewpoint and keeps each one's frame with most lights. */
ThingLightBudgetReport auditThingLightBudget(const Level& level, const ThingLightIndex& index,
    std::span<const RenderViewpoint> viewpoints, const ThingLightBudgetOptions& options = {});
}
