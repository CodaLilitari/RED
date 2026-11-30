#include "sed/level/csg_sectors.hpp"

#include "sed/level/build.hpp"
#include "sed/level/cleave.hpp"
#include "sed/level/geometry.hpp"
#include "sed/level/uv.hpp"

#include <algorithm>
#include <cmath>
#include <unordered_set>

namespace sed::level
{
namespace
{

bool validBox(const TVector& lo, const TVector& hi) noexcept
{
    return std::isfinite(lo.x) && std::isfinite(lo.y) && std::isfinite(lo.z)
        && std::isfinite(hi.x) && std::isfinite(hi.y) && std::isfinite(hi.z)
        && (hi.x - lo.x) > 1e-4 && (hi.y - lo.y) > 1e-4 && (hi.z - lo.z) > 1e-4;
}

bool boxesOverlap(const TBox& a, const TBox& b, const double eps = 1e-5) noexcept
{
    return a.x1 < b.x2 - eps && a.x2 > b.x1 + eps
        && a.y1 < b.y2 - eps && a.y2 > b.y1 + eps
        && a.z1 < b.z2 - eps && a.z2 > b.z1 + eps;
}

std::size_t countTotalAdjoins(const Level& level) noexcept
{
    std::size_t count = 0;
    for ( const Sector& sec : level.sectors )
    {
        for ( const Surface& surf : sec.surfaces )
        {
            if ( surf.adjoin.has_value() )
            {
                ++count;
            }
        }
    }
    return count;
}

// Cuts the sectors named in `pieces` along the six planes of `box` and deletes every piece that
// lies inside it. New pieces are added to `pieces`; deleted ones are removed from it.
void carveBox(Level& candidate, std::vector<std::int32_t>& pieces, const TBox& box)
{
    const auto indexOf = [&candidate](const std::int32_t id) -> std::int32_t
    {
        for ( std::size_t i = 0; i < candidate.sectors.size(); ++i )
        {
            if ( candidate.sectors[i].id == id )
            {
                return static_cast<std::int32_t>(i);
            }
        }
        return -1;
    };
    const std::pair<TVector, TVector> planes[6] = {
        { TVector{ 1.0, 0.0, 0.0 }, TVector{ box.x1, 0.0, 0.0 } },
        { TVector{ 1.0, 0.0, 0.0 }, TVector{ box.x2, 0.0, 0.0 } },
        { TVector{ 0.0, 1.0, 0.0 }, TVector{ 0.0, box.y1, 0.0 } },
        { TVector{ 0.0, 1.0, 0.0 }, TVector{ 0.0, box.y2, 0.0 } },
        { TVector{ 0.0, 0.0, 1.0 }, TVector{ 0.0, 0.0, box.z1 } },
        { TVector{ 0.0, 0.0, 1.0 }, TVector{ 0.0, 0.0, box.z2 } },
    };
    for ( const auto& [normal, point] : planes )
    {
        const std::vector<std::int32_t> targets = pieces;
        for ( const std::int32_t targetId : targets )
        {
            const std::int32_t targetIdx = indexOf(targetId);
            if ( targetIdx < 0 || !boxesOverlap(sectorCalcBBox(candidate.sectors[static_cast<std::size_t>(targetIdx)]), box) )
            {
                continue;
            }
            const std::size_t beforeCount = candidate.sectors.size();
            if ( levelCleaveSector(candidate, targetIdx, normal, point.x, point.y, point.z)
                && candidate.sectors.size() > beforeCount )
            {
                for ( std::size_t k = beforeCount; k < candidate.sectors.size(); ++k )
                {
                    const std::int32_t newId = candidate.sectors[k].id;
                    if ( std::find(pieces.begin(), pieces.end(), newId) == pieces.end() )
                    {
                        pieces.push_back(newId);
                    }
                }
            }
        }
    }
    constexpr double eps = 1e-5;
    for ( auto it = pieces.begin(); it != pieces.end(); )
    {
        const std::int32_t idx = indexOf(*it);
        if ( idx < 0 )
        {
            it = pieces.erase(it);
            continue;
        }
        const TBox b = sectorCalcBBox(candidate.sectors[static_cast<std::size_t>(idx)]);
        const TVector mid{ 0.5 * (b.x1 + b.x2), 0.5 * (b.y1 + b.y2), 0.5 * (b.z1 + b.z2) };
        if ( mid.x > box.x1 + eps && mid.x < box.x2 - eps
            && mid.y > box.y1 + eps && mid.y < box.y2 - eps
            && mid.z > box.z1 + eps && mid.z < box.z2 - eps )
        {
            (void)levelDeleteSector(candidate, idx);
            it = pieces.erase(it);
        }
        else
        {
            ++it;
        }
    }
}

} // namespace

CsgCompileResult levelCompileCsgBrushes(
    Level& level,
    const std::span<const CsgBrushBox> brushes,
    const bool autoAdjoin)
{
    CsgCompileResult out{};
    if ( brushes.empty() )
    {
        out.error = "No CSG brushes provided.";
        return out;
    }

    Level candidate = level;
    const std::size_t initialAdjoins = countTotalAdjoins(candidate);
    std::vector<std::int32_t> createdIds{};

    // Pass 1: additive room volumes. Two rooms cannot share space, so a brush that overlaps an
    // earlier additive brush is cut along that brush's planes and loses the part inside it: what is
    // left touches the earlier room face to face and the auto-adjoin pass joins them. Left whole,
    // the two boxes would be overlapping sectors with no portal between them.
    std::vector<TBox> addedBoxes{};
    for ( const CsgBrushBox& brush : brushes )
    {
        if ( !validBox(brush.minCorner, brush.maxCorner) )
        {
            out.error = "CSG brush has degenerate or non-finite bounds.";
            return out;
        }
        if ( brush.op != CsgBrushOp::Add )
        {
            continue;
        }
        const std::int32_t secIdx = levelCreateSectorPrimitiveBox(
            candidate, SectorPrimitive::Cube, brush.minCorner, brush.maxCorner);
        if ( secIdx < 0 )
        {
            out.error = "Failed to construct additive CSG brush sector.";
            return out;
        }
        Sector& sec = candidate.sectors[static_cast<std::size_t>(secIdx)];
        sec.logicalId = brush.logicalSectorId;
        for ( Surface& surf : sec.surfaces )
        {
            if ( !brush.material.empty() )
            {
                surf.material = brush.material;
            }
            surf.logicalId = brush.logicalFaceId;
        }
        std::vector<std::int32_t> pieces{ sec.id };
        const TBox box{
            brush.minCorner.x, brush.minCorner.y, brush.minCorner.z,
            brush.maxCorner.x, brush.maxCorner.y, brush.maxCorner.z,
        };
        for ( const TBox& earlier : addedBoxes )
        {
            if ( boxesOverlap(box, earlier) )
            {
                carveBox(candidate, pieces, earlier);
            }
        }
        addedBoxes.push_back(box);
        createdIds.insert(createdIds.end(), pieces.begin(), pieces.end());
    }

    if ( addedBoxes.empty() )
    {
        out.error = "CSG brush list must contain at least one additive brush.";
        return out;
    }

    // Pass 2: carve subtractive brushes out of the additive sectors they overlap.
    for ( const CsgBrushBox& brush : brushes )
    {
        if ( brush.op != CsgBrushOp::Subtract )
        {
            continue;
        }
        carveBox(candidate, createdIds, TBox{
            brush.minCorner.x, brush.minCorner.y, brush.minCorner.z,
            brush.maxCorner.x, brush.maxCorner.y, brush.maxCorner.z,
        });
    }

    // Collect final indices of all surviving CSG sectors
    std::unordered_set<std::int32_t> idSet(createdIds.begin(), createdIds.end());
    std::vector<std::int32_t> finalSectors{};
    for ( std::size_t i = 0; i < candidate.sectors.size(); ++i )
    {
        if ( idSet.contains(candidate.sectors[i].id) )
        {
            finalSectors.push_back(static_cast<std::int32_t>(i));
        }
    }

    // Pass 3: auto-adjoin touching convex sectors
    if ( autoAdjoin && finalSectors.size() >= 2 )
    {
        (void)levelConnectSectorSurfaceCandidates(candidate, finalSectors, finalSectors);
        for ( std::size_t i = 0; i < finalSectors.size(); ++i )
        {
            for ( std::size_t j = i + 1; j < finalSectors.size(); ++j )
            {
                (void)levelConnectSectors(candidate, finalSectors[i], finalSectors[j]);
            }
        }
    }

    const std::size_t finalAdjoins = countTotalAdjoins(candidate);
    out.adjoinsCreated = finalAdjoins >= initialAdjoins ? (finalAdjoins - initialAdjoins) / 2u : 0u;
    out.createdSectors = std::move(finalSectors);
    level = std::move(candidate);
    out.ok = true;
    return out;
}

ConvexMeshSectorResult levelBuildSectorFromConvexMesh(
    Level& level,
    const assets::Model3doMesh& mesh,
    const std::string_view defaultMaterial,
    const bool autoAdjoinWithExisting)
{
    ConvexMeshSectorResult out{};
    if ( mesh.vertices.size() < 4 || mesh.faces.size() < 4 )
    {
        out.error = "Convex mesh must have at least 4 vertices and 4 faces.";
        return out;
    }

    Level candidate = level;
    const std::size_t existingCount = candidate.sectors.size();
    const std::size_t initialAdjoins = countTotalAdjoins(candidate);
    Sector& sector = candidate.newSector();
    sector.colormap = candidate.getMasterCMP();
    if ( sector.colormap.empty() )
    {
        sector.colormap = "dflt.cmp";
    }

    TVector centroid{};
    for ( const assets::Model3doVertex& v : mesh.vertices )
    {
        if ( !std::isfinite(v.x) || !std::isfinite(v.y) || !std::isfinite(v.z) )
        {
            out.error = "Mesh contains non-finite vertex coordinates.";
            return out;
        }
        sector.vertices.push_back(Vertex{ v.x, v.y, v.z, 0 });
        centroid.x += v.x;
        centroid.y += v.y;
        centroid.z += v.z;
    }
    centroid.x /= static_cast<double>(mesh.vertices.size());
    centroid.y /= static_cast<double>(mesh.vertices.size());
    centroid.z /= static_cast<double>(mesh.vertices.size());

    const std::string matName = defaultMaterial.empty() ? "dflt.mat" : std::string(defaultMaterial);
    for ( const assets::Model3doFace& mf : mesh.faces )
    {
        if ( mf.vertices.size() < 3 )
        {
            out.error = "Mesh contains a face with fewer than 3 vertices.";
            return out;
        }
        Surface surf{};
        surf.num = static_cast<std::int32_t>(sector.surfaces.size());
        surf.geo = 4;
        surf.light = 3;
        surf.tex = 1;
        surf.surfaceFlags = SF_Collision;
        surf.material = matName;
        surf.vertices = mf.vertices;
        surf.texVertices.resize(mf.vertices.size());
        for ( std::size_t c = 0; c < mf.vertices.size(); ++c )
        {
            const std::int32_t vi = mf.vertices[c];
            if ( vi < 0 || static_cast<std::size_t>(vi) >= sector.vertices.size() )
            {
                out.error = "Mesh face vertex index out of range.";
                return out;
            }
            if ( c < mf.texVertices.size() && mf.texVertices[c] >= 0
                && static_cast<std::size_t>(mf.texVertices[c]) < mesh.texVertices.size() )
            {
                const auto& tv = mesh.texVertices[static_cast<std::size_t>(mf.texVertices[c])];
                surf.texVertices[c].u = tv.u;
                surf.texVertices[c].v = tv.v;
            }
        }
        surf.normal = surfaceCalcNormalNewell(sector, surf);
        // Sith negative-space sectors require inward-pointing face normals toward the room interior.
        const Vertex& v0 = sector.vertices[static_cast<std::size_t>(surf.vertices[0])];
        const TVector toCenter{ centroid.x - v0.x, centroid.y - v0.y, centroid.z - v0.z };
        if ( surf.normal.Dot(toCenter) < 0.0 )
        {
            std::reverse(surf.vertices.begin(), surf.vertices.end());
            std::reverse(surf.texVertices.begin(), surf.texVertices.end());
            surf.normal = surfaceCalcNormalNewell(sector, surf);
        }
        surfaceCheckIfFloor(surf);
        sector.surfaces.push_back(std::move(surf));
    }

    const std::int32_t newSectorIndex = static_cast<std::int32_t>(candidate.sectors.size() - 1);
    if ( !sectorIsConvex(candidate.sectors[static_cast<std::size_t>(newSectorIndex)]) )
    {
        out.error = "Converted mesh is not a valid convex negative-space sector.";
        return out;
    }

    if ( autoAdjoinWithExisting )
    {
        for ( std::size_t i = 0; i < existingCount; ++i )
        {
            (void)levelConnectSectors(candidate, static_cast<std::int32_t>(i), newSectorIndex);
        }
    }

    const std::size_t finalAdjoins = countTotalAdjoins(candidate);
    out.sectorIndex = newSectorIndex;
    out.adjoinsCreated = finalAdjoins >= initialAdjoins ? (finalAdjoins - initialAdjoins) / 2u : 0u;
    level = std::move(candidate);
    out.ok = true;
    return out;
}

} // namespace sed::level
