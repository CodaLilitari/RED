#pragma once

#include "sed/level.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace sed::level
{

/** Retail JK / MotS / DW maximum vertices per level surface polygon. */
inline constexpr std::size_t kMaxRetailSurfaceVertices = 24u;
/** IJIM maximum vertices per level surface polygon. */
inline constexpr std::size_t kMaxIjimSurfaceVertices = 64u;
/** Sith engine runtime-only surface flag: active texture-scrolling state. */
inline constexpr std::int32_t kSurfaceRuntimeScrollingFlag = 0x800;
/** Sith engine runtime-only surface flag: runtime lighting/geometry dirty bit. */
inline constexpr std::int32_t kSurfaceRuntimeDirtyFlag = 0x8000;
/** Tolerance (JKU) for JED 4-decimal quantized collinear T-junction vertices on portal edges. */
inline constexpr double kJedCollinearTJunctionTolerance = 0.0002;

[[nodiscard]] constexpr std::size_t maxSurfaceVerticesForProject(const ProjectType kind) noexcept
{
    return (kind == ProjectType::IJIM) ? kMaxIjimSurfaceVertices : kMaxRetailSurfaceVertices;
}

enum class SurfaceValidationSeverity : std::uint8_t
{
    Error,
    Warning,
};

struct SurfaceValidationIssue
{
    SurfaceValidationSeverity severity{ SurfaceValidationSeverity::Warning };
    std::string code{};
    std::string message{};
    SurfaceRef surface{};
    std::size_t vertexCount{};
    std::size_t maxVertices{};
    std::int32_t offendingFlags{};
};

/** Optional predicate returning true when a material uses color-key / alpha masking (e.g., grate). */
using MaterialKeyedPredicate = std::function<bool(std::string_view materialName)>;

/**
 * Returns true when an adjoined portal is authored as an opaque solid wall
 * (`geo == 4` without `FF_Transluent` and without a color-keyed/transparent material).
 * In Sith retail engines this draws a blocking opaque wall across the doorway.
 */
[[nodiscard]] bool surfaceIsOpaqueDrawnAdjoin(
    const Surface& surface,
    const MaterialKeyedPredicate& isKeyedMaterial = {});

/**
 * Returns the masked runtime-only surface flag bits (`0x800` scrolling state and/or
 * `0x8000` runtime dirty bit) present on `surface`, or `0` if clean.
 */
[[nodiscard]] std::int32_t surfaceRuntimeOnlyFlags(const Surface& surface) noexcept;

/**
 * Validates all surfaces in `level` against retail Sith limits and safety rules:
 * - `surface_exceeds_max_vertices` (Error): vertex count exceeds 24 (or 64 for IJIM).
 * - `adjoin_drawn_as_opaque_wall` (Warning): adjoin has `geo == 4` without translucency/keying.
 * - `surface_runtime_only_flags` (Warning): static surface carries runtime-only bits (`0x800`/`0x8000`).
 */
[[nodiscard]] std::vector<SurfaceValidationIssue> levelValidateSurfaceRetailLimits(
    const Level& level,
    const MaterialKeyedPredicate& isKeyedMaterial = {});

struct SplitOversizedFacesResult
{
    std::size_t facesExamined{};
    std::size_t facesSplit{};
    std::size_t polygonsCreated{};
    std::size_t adjoinsRebound{};
    std::size_t skippedDegenerate{};
};

/**
 * Splits any surface with more than `maxCorners` vertices (default 24) along its
 * most balanced valid convex diagonal(s) until every resulting polygon has at most
 * `maxCorners` vertices. Preserves exact UV coordinates, per-corner baked light
 * colors, surface/face flags, material, extraLight, `logicalId`, and paired reciprocal
 * portal adjoins (splitting the opposing portal along the matching chord).
 */
SplitOversizedFacesResult levelSplitOversizedFaces(
    Level& level,
    std::size_t maxCorners = kMaxRetailSurfaceVertices);

struct RepairOpaqueAdjoinsResult
{
    std::size_t surfacesRepaired{};
    std::size_t translucentSkipped{};
};

/**
 * Deterministically repairs adjoined portals accidentally drawn as opaque walls
 * by restoring `geo = 0` (`NotDrawn`) and ensuring `SAF_Visible` is set, while
 * leaving translucent grates (`FF_Transluent`) and keyed materials untouched.
 * When `targets` is empty, inspects every surface in `level`.
 */
RepairOpaqueAdjoinsResult levelRepairOpaqueAdjoins(
    Level& level,
    std::span<const SurfaceRef> targets = {},
    const MaterialKeyedPredicate& isKeyedMaterial = {});

} // namespace sed::level
