#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "sed/assets/3do.hpp"
#include "sed/geometry.hpp"
#include "sed/level/uv.hpp"

namespace sed::assets
{

/** Identifies one polygon face inside a `Model3do` mesh. */
struct ModelFaceRef
{
    std::int32_t meshIndex{ -1 };
    std::int32_t faceIndex{ -1 };

    constexpr bool operator==(const ModelFaceRef&) const noexcept = default;
};

/** `ForceRemap`-compatible 3DO UV projection mode (`MESH-08`). */
enum class ModelUvProjectionMode : std::uint8_t
{
    PlusX = 0,
    MinusX = 1,
    PlusY = 2,
    MinusY = 3,
    PlusZ = 4,
    MinusZ = 5,
    BoxAuto = 6,
    Cylindrical = 7,
    Spherical = 8,
};

/** Coordinate space in which 3DO vertices are sampled during UV projection. */
enum class ModelUvSpace : std::uint8_t
{
    /** Authored per-mesh local coordinates. */
    MeshLocal = 0,
    /** Articulated rest-pose model space (`hierarchyNodes` + `pivot` chain). */
    HierarchyModelSpace = 1,
};

/** Resolves a `.mat` name to pixel `(width, height)` for 3DO 2.1 pixel-space scaling. */
using MaterialDimensionsResolver =
    std::function<std::optional<level::UvTextureDimensions>(std::string_view materialName)>;

/** Parameters for `projectModel3doFacesUv` (`ForceRemap` suite). */
struct ModelUvProjectionOptions
{
    ModelUvProjectionMode mode{ ModelUvProjectionMode::BoxAuto };
    ModelUvSpace space{ ModelUvSpace::HierarchyModelSpace };

    /** World/model-space projection origin and axis (used by Cylindrical & Spherical modes). */
    TVector origin{};
    TVector axis{ 0.0, 0.0, 1.0 };

    /** Texels-per-JKU density for planar/box modes (`320` or `64` typical in JK/MotS). */
    double texelsPerUnit{ 64.0 };

    /** Post-projection 2D UV transform around `(pivotU, pivotV)` in normalized tile units. */
    double scaleU{ 1.0 };
    double scaleV{ 1.0 };
    double rotationDegrees{ 0.0 };
    double pivotU{ 0.0 };
    double pivotV{ 0.0 };
    double offsetU{ 0.0 };
    double offsetV{ 0.0 };
};

/** Outcome of `projectModel3doFacesUv`. */
struct ModelUvProjectionResult
{
    bool ok{ false };
    std::string error{};
    std::size_t facesProjected{};
    std::size_t meshesUpdated{};
    std::size_t maxMeshTexVertices{};
};

/**
 * Projects UVs onto `faces` of `model` (or every face of `model` when `faces` is empty)
 * using 6-way directed orthographic (`±X/±Y/±Z`), `BoxAuto`, `Cylindrical`, or `Spherical`
 * projection in mesh-local or hierarchy-transformed model space.
 *
 * Compacts per-mesh `Model3doTexVertex` pools and strictly enforces
 * `kModel3doMaxMeshTextureVertices = 768` (`3do.hpp`) atomically before mutating `model`,
 * while leaving `nodes`, `pivot`s, `insertOffset`, vertex normals/colors, and multi-cel
 * MAT names untouched.
 */
ModelUvProjectionResult projectModel3doFacesUv(
    Model3do& model,
    std::span<const ModelFaceRef> faces,
    const ModelUvProjectionOptions& options = {},
    const MaterialDimensionsResolver& resolveDimensions = {});

} // namespace sed::assets
