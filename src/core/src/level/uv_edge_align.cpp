#include "sed/level/uv_edge_align.hpp"

#include "sed/level/geometry.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>
#include <set>
#include <utility>

namespace sed::level
{
namespace
{

constexpr double kMinEdgeLenSq = 1e-12;
constexpr double kVertexPositionMatchEpsSq = 1e-4 * 1e-4;
constexpr double kDefaultTexturePixels = 64.0;

bool isFiniteVec(const TVector& v) noexcept
{
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

TVector toVec(const Vertex& v) noexcept
{
    return { v.x, v.y, v.z };
}

bool surfaceHasValidVertices(const Sector& sector, const Surface& surface) noexcept
{
    if ( surface.vertices.size() < 3 )
    {
        return false;
    }
    for ( const std::int32_t vi : surface.vertices )
    {
        if ( vi < 0 || static_cast<std::size_t>(vi) >= sector.vertices.size() )
        {
            return false;
        }
        const Vertex& v = sector.vertices[static_cast<std::size_t>(vi)];
        if ( !std::isfinite(v.x) || !std::isfinite(v.y) || !std::isfinite(v.z) )
        {
            return false;
        }
    }
    return true;
}

void computeUvScaleFactors(
    const Level& level,
    const Surface& surface,
    const double texelsPerUnit,
    const UvTextureDimensionsResolver& resolveTextureDimensions,
    double& outUFactor,
    double& outVFactor)
{
    const double uScale = (std::isfinite(surface.uScale) && std::abs(surface.uScale) > 1e-6f)
        ? static_cast<double>(surface.uScale)
        : 1.0;
    const double vScale = (std::isfinite(surface.vScale) && std::abs(surface.vScale) > 1e-6f)
        ? static_cast<double>(surface.vScale)
        : 1.0;

    if ( level.uvCoordinateSpace == UvCoordinateSpace::Normalized )
    {
        double width = kDefaultTexturePixels;
        double height = kDefaultTexturePixels;
        if ( resolveTextureDimensions )
        {
            if ( const auto dims = resolveTextureDimensions(surface) )
            {
                if ( std::isfinite(dims->width) && dims->width > 0.0 )
                {
                    width = dims->width;
                }
                if ( std::isfinite(dims->height) && dims->height > 0.0 )
                {
                    height = dims->height;
                }
            }
        }
        outUFactor = (texelsPerUnit / width) * uScale;
        outVFactor = (texelsPerUnit / height) * vScale;
    }
    else
    {
        outUFactor = texelsPerUnit * uScale;
        outVFactor = texelsPerUnit * vScale;
    }
}

bool projectSurfaceOntoEdgeFrame(
    const Level& level,
    const Sector& sector,
    Surface& surface,
    const TVector& origin,
    const TVector& uAxis,
    const TVector& vAxis,
    const double texelsPerUnit,
    const UvTextureDimensionsResolver& resolveTextureDimensions)
{
    double uFactor = 0.0;
    double vFactor = 0.0;
    computeUvScaleFactors(level, surface, texelsPerUnit, resolveTextureDimensions, uFactor, vFactor);
    if ( !std::isfinite(uFactor) || !std::isfinite(vFactor) )
    {
        return false;
    }

    if ( surface.texVertices.size() != surface.vertices.size() )
    {
        surface.texVertices.resize(surface.vertices.size());
    }

    for ( std::size_t i = 0; i < surface.vertices.size(); ++i )
    {
        const TVector pos = toVec(sector.vertices[static_cast<std::size_t>(surface.vertices[i])]);
        const TVector rel = pos - origin;
        const double u = rel.dot(uAxis) * uFactor;
        const double v = rel.dot(vAxis) * vFactor;
        if ( !std::isfinite(u) || !std::isfinite(v) )
        {
            return false;
        }
        surface.texVertices[i].u = static_cast<float>(u);
        surface.texVertices[i].v = static_cast<float>(v);
    }
    return true;
}

bool surfaceContainsPhysicalEdge(
    const Sector& sector,
    const Surface& surface,
    const TVector& pA,
    const TVector& pB) noexcept
{
    const std::size_t n = surface.vertices.size();
    for ( std::size_t i = 0; i < n; ++i )
    {
        const TVector v0 = toVec(sector.vertices[static_cast<std::size_t>(surface.vertices[i])]);
        const TVector v1 = toVec(sector.vertices[static_cast<std::size_t>(surface.vertices[(i + 1) % n])]);
        const bool forwardMatch = (v0 - pA).lengthSqr() <= kVertexPositionMatchEpsSq
            && (v1 - pB).lengthSqr() <= kVertexPositionMatchEpsSq;
        const bool reverseMatch = (v0 - pB).lengthSqr() <= kVertexPositionMatchEpsSq
            && (v1 - pA).lengthSqr() <= kVertexPositionMatchEpsSq;
        if ( forwardMatch || reverseMatch )
        {
            return true;
        }
    }
    return false;
}

} // namespace

UvEdgeAlignResult levelAlignUvToBottomEdge(
    Level& level,
    const std::span<const SurfaceRef> surfaces,
    const double texelsPerUnit,
    const UvTextureDimensionsResolver& resolveTextureDimensions)
{
    UvEdgeAlignResult result{};
    if ( !std::isfinite(texelsPerUnit) || !(texelsPerUnit > 0.0) )
    {
        result.error = "texelsPerUnit must be a finite positive number.";
        return result;
    }
    if ( surfaces.empty() )
    {
        result.error = "No surfaces provided.";
        return result;
    }

    std::set<std::pair<std::int32_t, std::int32_t>> visited{};
    for ( const SurfaceRef ref : surfaces )
    {
        if ( ref.sector < 0 || static_cast<std::size_t>(ref.sector) >= level.sectors.size() )
        {
            ++result.surfacesSkipped;
            continue;
        }
        Sector& sector = level.sectors[static_cast<std::size_t>(ref.sector)];
        if ( ref.surface < 0 || static_cast<std::size_t>(ref.surface) >= sector.surfaces.size() )
        {
            ++result.surfacesSkipped;
            continue;
        }
        if ( !visited.insert({ ref.sector, ref.surface }).second )
        {
            continue;
        }

        Surface& surf = sector.surfaces[static_cast<std::size_t>(ref.surface)];
        if ( !surfaceHasValidVertices(sector, surf) )
        {
            ++result.surfacesSkipped;
            continue;
        }

        TVector normal = surfaceCalcNormalNewell(sector, surf);
        if ( normal.normalize() == 0.0 )
        {
            normal = surf.normal;
            if ( !isFiniteVec(normal) || normal.normalize() == 0.0 )
            {
                ++result.surfacesSkipped;
                continue;
            }
        }

        // Find lowest world-Z edge (tie-break: lower max-Z, then longer edge).
        const std::size_t n = surf.vertices.size();
        bool foundEdge = false;
        double bestAvgZ = std::numeric_limits<double>::infinity();
        double bestMaxZ = std::numeric_limits<double>::infinity();
        double bestLenSq = -1.0;
        TVector bestA{};
        TVector bestB{};

        TVector centroid{};
        for ( std::size_t i = 0; i < n; ++i )
        {
            const TVector a = toVec(sector.vertices[static_cast<std::size_t>(surf.vertices[i])]);
            const TVector b = toVec(sector.vertices[static_cast<std::size_t>(surf.vertices[(i + 1) % n])]);
            centroid = centroid + a;
            const double lenSq = (b - a).lengthSqr();
            if ( !(lenSq > kMinEdgeLenSq) )
            {
                continue;
            }
            const double avgZ = 0.5 * (a.z + b.z);
            const double maxZ = std::max(a.z, b.z);
            const bool better = !foundEdge
                || avgZ < bestAvgZ - 1e-5
                || (std::abs(avgZ - bestAvgZ) <= 1e-5 && maxZ < bestMaxZ - 1e-5)
                || (std::abs(avgZ - bestAvgZ) <= 1e-5 && std::abs(maxZ - bestMaxZ) <= 1e-5 && lenSq > bestLenSq + 1e-7);
            if ( better )
            {
                foundEdge = true;
                bestAvgZ = avgZ;
                bestMaxZ = maxZ;
                bestLenSq = lenSq;
                bestA = a;
                bestB = b;
            }
        }
        if ( !foundEdge )
        {
            ++result.surfacesSkipped;
            continue;
        }
        centroid = centroid * (1.0 / static_cast<double>(n));

        TVector uAxis = bestB - bestA;
        uAxis = uAxis - normal * uAxis.dot(normal);
        if ( uAxis.lengthSqr() <= kMinEdgeLenSq || uAxis.normalize() == 0.0 )
        {
            ++result.surfacesSkipped;
            continue;
        }

        TVector vAxis = normal.cross(uAxis);
        if ( vAxis.lengthSqr() <= kMinEdgeLenSq || vAxis.normalize() == 0.0 )
        {
            ++result.surfacesSkipped;
            continue;
        }
        // Orient vAxis toward the interior of the face so V == 0 along the bottom edge
        // and V >= 0 across the polygon upward in its true 3D plane.
        if ( (centroid - bestA).dot(vAxis) < 0.0 )
        {
            vAxis = -vAxis;
        }

        if ( projectSurfaceOntoEdgeFrame(
                level, sector, surf, bestA, uAxis, vAxis, texelsPerUnit, resolveTextureDimensions) )
        {
            ++result.surfacesAligned;
        }
        else
        {
            ++result.surfacesSkipped;
        }
    }

    result.valid = result.surfacesAligned > 0;
    if ( !result.valid && result.error.empty() )
    {
        result.error = "No valid surfaces could be UV-aligned.";
    }
    return result;
}

UvEdgeAlignResult levelAlignUvToEdge(
    Level& level,
    const std::int32_t sectorIndex,
    const std::int32_t vertexA,
    const std::int32_t vertexB,
    const double texelsPerUnit,
    const bool acrossConnectedSectors,
    const UvTextureDimensionsResolver& resolveTextureDimensions)
{
    UvEdgeAlignResult result{};
    if ( !std::isfinite(texelsPerUnit) || !(texelsPerUnit > 0.0) )
    {
        result.error = "texelsPerUnit must be a finite positive number.";
        return result;
    }
    if ( sectorIndex < 0 || static_cast<std::size_t>(sectorIndex) >= level.sectors.size() )
    {
        result.error = "Invalid sector index.";
        return result;
    }
    const Sector& refSector = level.sectors[static_cast<std::size_t>(sectorIndex)];
    if ( vertexA < 0 || static_cast<std::size_t>(vertexA) >= refSector.vertices.size()
        || vertexB < 0 || static_cast<std::size_t>(vertexB) >= refSector.vertices.size()
        || vertexA == vertexB )
    {
        result.error = "Invalid edge vertex indices.";
        return result;
    }

    const TVector pA = toVec(refSector.vertices[static_cast<std::size_t>(vertexA)]);
    const TVector pB = toVec(refSector.vertices[static_cast<std::size_t>(vertexB)]);
    if ( !isFiniteVec(pA) || !isFiniteVec(pB) )
    {
        result.error = "Edge endpoints contain non-finite coordinates.";
        return result;
    }
    TVector edgeDir = pB - pA;
    if ( edgeDir.lengthSqr() <= kMinEdgeLenSq || edgeDir.normalize() == 0.0 )
    {
        result.error = "Edge endpoints are coincident.";
        return result;
    }

    const std::size_t startSector = acrossConnectedSectors ? 0u : static_cast<std::size_t>(sectorIndex);
    const std::size_t endSector = acrossConnectedSectors ? level.sectors.size() : static_cast<std::size_t>(sectorIndex) + 1u;

    for ( std::size_t si = startSector; si < endSector; ++si )
    {
        Sector& sector = level.sectors[si];
        for ( Surface& surf : sector.surfaces )
        {
            if ( !surfaceHasValidVertices(sector, surf) )
            {
                continue;
            }
            if ( !surfaceContainsPhysicalEdge(sector, surf, pA, pB) )
            {
                continue;
            }

            TVector normal = surfaceCalcNormalNewell(sector, surf);
            if ( normal.normalize() == 0.0 )
            {
                normal = surf.normal;
                if ( !isFiniteVec(normal) || normal.normalize() == 0.0 )
                {
                    ++result.surfacesSkipped;
                    continue;
                }
            }

            TVector uAxis = edgeDir - normal * edgeDir.dot(normal);
            if ( uAxis.lengthSqr() <= kMinEdgeLenSq || uAxis.normalize() == 0.0 )
            {
                ++result.surfacesSkipped;
                continue;
            }
            // Right-handed vAxis = normal x uAxis yields seamless continuous wrap
            // across adjacent faces sharing edge (pA -> pB) around pipes/beams/arches.
            TVector vAxis = normal.cross(uAxis);
            if ( vAxis.lengthSqr() <= kMinEdgeLenSq || vAxis.normalize() == 0.0 )
            {
                ++result.surfacesSkipped;
                continue;
            }

            if ( projectSurfaceOntoEdgeFrame(
                    level, sector, surf, pA, uAxis, vAxis, texelsPerUnit, resolveTextureDimensions) )
            {
                ++result.surfacesAligned;
            }
            else
            {
                ++result.surfacesSkipped;
            }
        }
    }

    result.valid = result.surfacesAligned > 0;
    if ( !result.valid && result.error.empty() )
    {
        result.error = "No surfaces share the specified edge.";
    }
    return result;
}

} // namespace sed::level
