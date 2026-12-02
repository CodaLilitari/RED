#pragma once

#include "sed/assets/3do.hpp"
#include "sed/level.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace sed::level
{

struct ModelSectorClipOptions
{
    /** World placement of the input 3DO before clipping (default: already in world space). */
    TVector origin{};
    double yawDeg{ 0.0 };
    /** Explicit sector subset to clip against; empty clips against all overlapping sectors. */
    std::vector<std::int32_t> sectors{};
    /** Retail-safe auto-split ceilings per mesh (strictly below 512v / 768uv / 512f). */
    std::size_t maxVerticesPerMesh{ 500 };
    std::size_t maxTexVerticesPerMesh{ 700 };
    std::size_t maxFacesPerMesh{ 500 };
    /** Sort walkable upward faces (normal.z > 0.8) first in each mesh for retail collide=3. */
    bool sortWalkableFacesFirst{ false };
    /** Prefix for per-sector output filenames (`<prefix>_s<sector>.3do`) and template names. */
    std::string namePrefix{ "clipped" };
    /** When true, register a template (size/movesize >= radius) and place one Thing per non-empty sector. */
    bool placeThings{ true };
    /** Parent template for generated templates (default: _walkstruct if collide==3, else _decor). */
    std::string templateParent{};
    /** Optional collide mode override (0=none, 1=sphere, 3=face). Negative uses parent default. */
    std::int32_t collide{ -1 };
    /** Optional thingflags hex value (e.g. 0x4000048 for LEVELGEO static geometry). Zero omits override. */
    std::uint32_t thingFlags{ 0 };
};

struct ClippedSectorModelPart
{
    std::int32_t sector{ -1 };
    TVector origin{};
    std::string modelFileName{};
    std::string templateName{};
    std::int32_t thingIndex{ -1 };
    assets::Model3do model{};
    std::string model3doText{};
    double radius{};
    std::size_t totalVertices{};
    std::size_t totalTexVertices{};
    std::size_t totalFaces{};
    std::size_t walkableFacesFirst{};
};

struct ModelSectorClipResult
{
    bool ok{ false };
    std::vector<ClippedSectorModelPart> parts{};
    std::size_t sectorsTested{};
    std::size_t totalFaces{};
    std::size_t totalMeshes{};
    std::string error{};
};

/**
 * Clips a world-space 3DO cleanly against convex sector boundary planes
 * (Sutherland-Hodgman half-space clipping with interpolated UVs, vertex light,
 * and vertex normals), auto-splits each sector's geometry into meshes staying
 * within `maxVerticesPerMesh / maxTexVerticesPerMesh / maxFacesPerMesh`,
 * optionally sorts walkable (normal.z > 0.8) faces first for retail collide=3,
 * and optionally registers per-sector templates with `size`/`movesize >= model.radius`
 * and places Things in their owning sectors.
 */
[[nodiscard]] ModelSectorClipResult clipModelToSectorPlanes(
    Level& level,
    const assets::Model3do& sourceModel,
    const ModelSectorClipOptions& options = {});

} // namespace sed::level
