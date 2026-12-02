#pragma once

#include "sed/assets/3do.hpp"
#include "sed/assets/model_parsec_lint.hpp"
#include "sed/assets/model_topology_tools.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace sed::assets
{

enum class PrimitiveMesh3doKind : std::uint8_t
{
    Box = 0,
    Cylinder = 1,
    Sphere = 2,
    Pyramid = 3,
};

enum class MirrorAxis3do : std::uint8_t
{
    X = 0,
    Y = 1,
    Z = 2,
};

struct PrimitiveMesh3doOptions
{
    PrimitiveMesh3doKind kind{ PrimitiveMesh3doKind::Box };
    std::string meshName{ "primitive" };
    std::string materialName{ "stone.mat" };
    TVector center{};
    /** Full bounding extents (width X, depth Y, height Z) in JKU. */
    TVector extents{ 1.0, 1.0, 1.0 };
    /** Radial subdivisions for Cylinder/Sphere (3..24 so caps stay <= 24 corners). */
    std::int32_t radialSegments{ 12 };
    /** Latitude rings for Sphere (3..16). */
    std::int32_t latitudeRings{ 8 };
    /** Number of LOD geoset tiers to generate (1..3). */
    std::int32_t lodCount{ 1 };
};

struct PrimitiveMesh3doResult
{
    bool ok{ false };
    std::int32_t appendedMeshIndex{ -1 };
    std::int32_t appendedNodeIndex{ -1 };
    /** Generated progressive LOD models (size == lodCount, nearest to farthest). */
    std::vector<Model3do> lodModels{};
    /** Serialized multi-geoset (or single-geoset) 3DO text. */
    std::string serialized3doText{};
    std::string error{};
};

struct ModelDissolveTarget
{
    /** When `secondVertex >= 0`, dissolves undirected edge `{firstVertex, secondVertex}`;
     *  when `secondVertex < 0`, dissolves `firstVertex` (collinear edge vertex or interior fan). */
    std::int32_t firstVertex{ -1 };
    std::int32_t secondVertex{ -1 };
    double planarityTolerance{ 1e-4 };
    double collinearTolerance{ 1e-4 };
};

struct ModelBuilderOpResult
{
    bool ok{ false };
    std::size_t facesBefore{};
    std::size_t facesAfter{};
    std::size_t verticesAdded{};
    std::vector<std::int32_t> affectedFaces{};
    std::string error{};
};

/**
 * Appends an outward-wound Box, Cylinder, Sphere, or Pyramid mesh (with valid
 * hierarchy node, vertex/face normals, UVs, and up to 3 progressive LOD geoset
 * tiers) onto `model`. Initializes `model` as 3DO 2.3 when empty.
 */
[[nodiscard]] PrimitiveMesh3doResult appendPrimitiveMesh3do(
    Model3do& model,
    const PrimitiveMesh3doOptions& options = {});

/**
 * Cleaves the selected faces of `model.meshes[meshIndex]` (or all faces of the
 * mesh when `faceIndices` is empty) by the plane `(x - planePoint) . planeNormal = 0`.
 *
 * Inserts ONE shared split vertex per cut undirected edge and propagates that
 * exact split vertex into any unselected adjacent face sharing the cut edge so
 * zero T-junction cracks open across the 3DO mesh. Failure-atomic on >24 corners.
 */
[[nodiscard]] ModelBuilderOpResult cleaveModel3doFacesByPlane(
    Model3do& model,
    std::int32_t meshIndex,
    std::span<const std::int32_t> faceIndices,
    const TVector& planeNormal,
    const TVector& planePoint);

/**
 * Extrudes the selected faces of `model.meshes[meshIndex]` along their outward
 * normal by `distance` (with optional inward `inset` in [0, 0.95)), generating
 * outward-wound side quads along all boundary edges of the extruded region and
 * preserving closed manifold topology. Failure-atomic.
 */
[[nodiscard]] ModelBuilderOpResult extrudeModel3doFaces(
    Model3do& model,
    std::int32_t meshIndex,
    std::span<const std::int32_t> faceIndices,
    double distance,
    double inset = 0.0);

/**
 * Dissolves a shared coplanar edge (`secondVertex >= 0`) or a redundant collinear /
 * coplanar-fan vertex (`secondVertex < 0`) in `model.meshes[meshIndex]`, enforcing
 * strict planarity, strict convexity, and retail `<= 24` corners per face, and
 * compacting any orphaned vertices and texture vertices. Failure-atomic.
 */
[[nodiscard]] ModelBuilderOpResult dissolveModel3doEdgeOrVertex(
    Model3do& model,
    std::int32_t meshIndex,
    const ModelDissolveTarget& target);

/**
 * Mirrors selected meshes (or all meshes when `meshIndices` is empty) across
 * their AABB center along `axis`, reversing polygon winding and updating vertex
 * and face normals so all faces remain strictly outward-wound. Failure-atomic.
 */
[[nodiscard]] ModelBuilderOpResult mirrorModel3doMeshes(
    Model3do& model,
    MirrorAxis3do axis,
    std::span<const std::int32_t> meshIndices = {});

} // namespace sed::assets
