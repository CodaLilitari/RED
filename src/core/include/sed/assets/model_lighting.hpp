#pragma once

#include <cstddef>
#include <functional>
#include <span>
#include <string>
#include <vector>

#include "sed/color.hpp"
#include "sed/geometry.hpp"

namespace sed::assets
{

enum class ModelLightingProfile
{
    ClassicScalar,
    IjimRgb,
};

enum class ModelLightingBlend
{
    Replace,
    Add,
};

enum class ModelLightKind
{
    Point,
    Directional,
};

struct ModelLightingLight
{
    ModelLightKind kind{ ModelLightKind::Point };
    TVector position{};
    // From the sample toward the light, not the direction photons travel.
    TVector directionToLight{ 0.0, 0.0, 1.0 };
    ColorF color{ ColorWhite };
    double intensity{ 1.0 };
    double range{ 1.0 };
};

// Operational limits, not game-format limits. Callers may lower these values;
// raising any value above its default is refused before parsing or baking.
// Geometry totals cover all LODs. Work units charge source bytes for each scan
// and parser pass, hierarchy visits, polygon validation, sample/light pairs,
// potential shadow tests and output patches. Source and output share the byte
// ceiling; requesting a very low work budget can refuse even inspection.
struct ModelLightingLimits
{
    std::size_t sourceBytes{ 16u * 1024u * 1024u };
    std::size_t lines{ 262144u };
    std::size_t tokensPerLine{ 4096u };
    std::size_t geosets{ 32u };
    std::size_t meshes{ 4096u };
    std::size_t vertices{ 262144u };
    std::size_t triangles{ 524288u };
    std::size_t hierarchyNodes{ 4096u };
    std::size_t lights{ 256u };
    std::size_t workUnits{ 50000000u };
};

struct ModelLightingModeCount
{
    int mode{};
    std::size_t faces{};
};

struct ModelLightingMeshInspection
{
    std::size_t geoset{};
    std::size_t sourceMesh{};
    std::string name;
    std::size_t vertices{};
    std::size_t faces{};
    std::size_t renderInstances{};
    int meshLightMode{};
    std::vector<ModelLightingModeCount> effectiveLightModes;
    ColorF minimumVertexLight{};
    ColorF maximumVertexLight{};
    ColorF minimumFaceExtra{};
    ColorF maximumFaceExtra{};
    std::size_t missingNormals{};
    std::size_t zeroNormals{};
    std::size_t nonUnitNormals{};
    std::size_t saturatedVertices{};
};

struct ModelLightingInspection
{
    double version{};
    std::size_t geosets{};
    std::size_t sourceMeshes{};
    std::size_t renderMeshes{};
    std::size_t vertices{};
    std::size_t orphanMeshes{};
    std::size_t sharedMeshes{};
    std::vector<ModelLightingMeshInspection> meshes;
};

struct ModelLightingWorldTriangle
{
    TVector a{};
    TVector b{};
    TVector c{};
    /** Baked world surface radiance for single-bounce indirect fill. */
    ColorF radiance{ 0.0f, 0.0f, 0.0f, 1.0f };
    /** True when the triangle belongs to a sky surface (contributes sky bounce instead of occlusion). */
    bool isSky{ false };
};

struct ModelLightingWorldBakeOptions
{
    bool enabled{ false };
    /** World placement of the 3DO (Thing position and yaw in degrees around +Z). */
    TVector worldOrigin{};
    double worldYawDeg{ 0.0 };
    /** Owning sector's ambient light. Subtracted from total world-baked radiance when
     * `relativeToSectorAmbient` is true so retail JK's `sectorAmbient + v_intensity`
     * reproduces real contact shadows without over-brightening. */
    ColorF sectorAmbient{ 0.0f, 0.0f, 0.0f, 1.0f };
    bool relativeToSectorAmbient{ true };
    /** Cosine-weighted deterministic Fibonacci hemisphere sample count per vertex (0..128). */
    std::uint32_t aoSamples{ 32 };
    /** Contact-shadow AO occlusion distance in JKU. */
    double aoDistance{ 1.5 };
    /** How strongly hemisphere occlusion darkens room ambient/indirect baseline [0..1]. */
    double aoStrength{ 0.55 };
    /** Sky radiance contributed when a hemisphere ray hits a sky surface or escapes open space. */
    double skyBounceIntensity{ 0.0 };
    ColorF skyColor{ ColorWhite };
    /** Single-bounce diffuse wall/floor radiance transfer weight [0..1]. */
    double wallBounceStrength{ 0.35 };
    /** Opaque world triangles extracted from the level (walls, floors, ceilings, sky). */
    std::vector<ModelLightingWorldTriangle> worldOccluders{};
};

struct ModelLightingOptions
{
    ModelLightingProfile profile{ ModelLightingProfile::ClassicScalar };
    ModelLightingBlend blend{ ModelLightingBlend::Replace };
    ColorF ambient{ 0.0f, 0.0f, 0.0f, 1.0f };
    std::vector<ModelLightingLight> lights;
    bool selfOcclusion{ false };
    double shadowBias{ 1e-6 };
    ModelLightingLimits limits{};
    ModelLightingWorldBakeOptions worldBake{};
    // True cancels with an exception; no partial output is returned.
    std::function<bool()> cancelled;
};

struct ModelLightingBakeResult
{
    std::string text;
    ModelLightingInspection before;
    ModelLightingInspection after;
    std::size_t changedVertices{};
    std::size_t clampedVertices{};
    std::size_t occludedSamples{};
    std::size_t zeroNormalVertices{};
    double meanHemisphereVisibility{ 1.0 };
    std::size_t worldBounceHits{};
};

// Strict admission of 2.1 scalar/grey-RGBA and 2.3 RGBA files. Inspects every
// source mesh in every LOD. Counts report stored source vertices, not clones.
// Throws std::runtime_error with a "Model lighting: " diagnostic on refusal.
ModelLightingInspection inspectModelLighting(
    std::span<const std::byte> source,
    const ModelLightingLimits& limits = {});

// Offline bind-pose authoring recipe: ambient + ordered Lambert lights; point
// lights use (1-distance/range)^2 inside range. Only lighting numeric tokens
// change; alpha, geometry, hierarchy, comments and unknown sections retain
// their exact bytes. Orphans are retained unchanged. Multiple hierarchy
// instances of one source mesh are refused because one stored sample cannot
// represent their different placements. LODs are evaluated independently.
// Optional self-occlusion uses same-LOD drawn, opaque two-sided polygon fans
// after validating convex planar topology; it does not sample MAT cutouts.
// Evaluated vertex lighting is clamped to [0,1]; orphan data is preserved.
// This is not a retail runtime/baker simulation.
ModelLightingBakeResult bakeModelLighting(
    std::span<const std::byte> source,
    const ModelLightingOptions& options);

// Stores caller-supplied scalar vertex light in a classic 2.1 model:
// meshLights[j][v] is written to vertex v of source mesh j in every LOD, the
// way the engines address a MotS ARCHLIGHTING record. Refuses unless the model
// has one to four LODs, no LOD has more meshes than meshLights, and every slot
// holds at least its mesh's vertices. Values are written as given (finite,
// not clamped); orphan meshes are addressed like any other slot. Only the
// lighting tokens change. This is not a lighting simulation.
ModelLightingBakeResult bakeModelArchLight(
    std::span<const std::byte> source,
    std::span<const std::vector<float>> meshLights,
    const ModelLightingLimits& limits = {});

} // namespace sed::assets
