#include "sed/level/sector_carve_tools.hpp"

#include "sed/level/cleave.hpp"
#include "sed/level/geometry.hpp"
#include "sed/text.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <optional>
#include <set>
#include <unordered_set>
#include <utility>
#include <vector>

namespace sed::level
{
namespace
{

constexpr double kMinExtent = 1e-4;
constexpr double kPlaneMatchEps = 1e-3;
constexpr double kClipEps = 1e-6;
constexpr double kVertexWeldEps = 1e-5;
constexpr double kBoundarySnapEps = 1e-3;
constexpr double kSentinelMargin = 2.0;

bool isValidSurfaceRefLocal(const Level& level, const SurfaceRef ref) noexcept
{
    return ref.sector >= 0
        && static_cast<std::size_t>(ref.sector) < level.sectors.size()
        && ref.surface >= 0
        && static_cast<std::size_t>(ref.surface)
            < level.sectors[static_cast<std::size_t>(ref.sector)].surfaces.size();
}

TVector toVec(const Vertex& v) noexcept
{
    return { v.x, v.y, v.z };
}

std::int32_t ensureMaterialSlot(Level& level, const std::string_view materialName)
{
    if ( materialName.empty() )
    {
        return -1;
    }
    for ( std::size_t i = 0; i < level.materials.size(); ++i )
    {
        if ( sed::text::iequalsAscii(level.materials[i], materialName) )
        {
            return static_cast<std::int32_t>(i);
        }
    }
    const std::int32_t slot = static_cast<std::int32_t>(level.materials.size());
    level.materials.emplace_back(materialName);
    return slot;
}

bool restorePreAdjoinMemoryToSurface(
    Level& level,
    Surface& surf,
    const PreAdjoinSurfaceMemory& mem) noexcept
{
    try
    {
        if ( !mem.material.empty() )
        {
            surf.material = mem.material;
            surf.nMat = ensureMaterialSlot(level, mem.material);
        }
        surf.surfaceFlags = (mem.surfaceFlags != 0) ? mem.surfaceFlags : SF_Collision;
        surf.faceFlags = mem.faceFlags;
        surf.geo = (mem.geo > 0) ? mem.geo : static_cast<std::int32_t>(TGeoMode::Texture);
        surf.light = mem.light;
        surf.tex = mem.tex;
        surf.extraLight = mem.extraLight;
        surf.uScale = mem.uScale;
        surf.vScale = mem.vScale;
        if ( mem.texVertices.size() == surf.vertices.size() )
        {
            surf.texVertices = mem.texVertices;
        }
        surf.preAdjoinMemory.reset();
        surfaceCheckIfFloor(surf);
        return true;
    }
    catch (...)
    {
        return false;
    }
}

struct HalfSpacePlane
{
    TVector point{};
    TVector inwardNormal{};
    bool isCap{ false };
};

bool validateAndNormalizeConvexFootprint(
    const std::vector<TPoint2>& input,
    std::vector<TPoint2>& outCcw,
    std::string& outError)
{
    if ( input.size() < 3 || input.size() > 24 )
    {
        outError = "Polygon footprint must have between 3 and 24 corners.";
        return false;
    }
    for ( const TPoint2& p : input )
    {
        if ( !std::isfinite(p.x) || !std::isfinite(p.y) )
        {
            outError = "Polygon footprint contains non-finite coordinates.";
            return false;
        }
    }

    // Compute signed area to determine winding order.
    double signedArea2 = 0.0;
    const std::size_t n = input.size();
    for ( std::size_t i = 0; i < n; ++i )
    {
        const TPoint2& a = input[i];
        const TPoint2& b = input[(i + 1) % n];
        const double edgeLenSq = (b.x - a.x) * (b.x - a.x) + (b.y - a.y) * (b.y - a.y);
        if ( !(edgeLenSq > kMinExtent * kMinExtent) )
        {
            outError = "Polygon footprint has degenerate or duplicate adjacent corners.";
            return false;
        }
        signedArea2 += a.x * b.y - b.x * a.y;
    }
    if ( !(std::abs(signedArea2) > 1e-7) )
    {
        outError = "Polygon footprint has near-zero area.";
        return false;
    }

    outCcw = input;
    if ( signedArea2 < 0.0 )
    {
        std::reverse(outCcw.begin(), outCcw.end());
    }

    // Verify strict convexity (every CCW interior turn > 0) and total turning angle == 2*pi.
    double turnAngleSum = 0.0;
    for ( std::size_t i = 0; i < n; ++i )
    {
        const TPoint2& prev = outCcw[(i + n - 1) % n];
        const TPoint2& curr = outCcw[i];
        const TPoint2& next = outCcw[(i + 1) % n];
        const double ux = curr.x - prev.x;
        const double uy = curr.y - prev.y;
        const double vx = next.x - curr.x;
        const double vy = next.y - curr.y;
        const double cross = ux * vy - uy * vx;
        const double dot = ux * vx + uy * vy;
        if ( !(cross > 1e-8) )
        {
            outError = "Polygon footprint must be strictly convex.";
            return false;
        }
        turnAngleSum += std::atan2(cross, dot);
    }
    if ( std::abs(turnAngleSum - 2.0 * std::numbers::pi) > 1e-3 )
    {
        outError = "Polygon footprint is self-intersecting or non-simple.";
        return false;
    }
    return true;
}

bool boxesOverlap(const TBox& a, const TBox& b, const double eps = 1e-5) noexcept
{
    return a.x1 < b.x2 - eps && a.x2 > b.x1 + eps
        && a.y1 < b.y2 - eps && a.y2 > b.y1 + eps
        && a.z1 < b.z2 - eps && a.z2 > b.z1 + eps;
}

bool pointStrictlyInsidePlanes(
    const TVector& p,
    const std::vector<HalfSpacePlane>& planes,
    const double eps = 1e-5) noexcept
{
    for ( const HalfSpacePlane& pl : planes )
    {
        if ( (p - pl.point).dot(pl.inwardNormal) <= eps )
        {
            return false;
        }
    }
    return true;
}

TVector sectorCentroid(const Sector& sec) noexcept
{
    if ( sec.vertices.empty() )
    {
        return {};
    }
    TVector sum{};
    for ( const Vertex& v : sec.vertices )
    {
        sum = sum + toVec(v);
    }
    return sum * (1.0 / static_cast<double>(sec.vertices.size()));
}

bool surfaceLiesOnCarvedPrismPlane(
    const Sector& sec,
    const Surface& surf,
    const HalfSpacePlane& pl,
    const TBox& prismBox) noexcept
{
    if ( surf.vertices.size() < 3 )
    {
        return false;
    }
    TVector n = surfaceCalcNormalNewell(sec, surf);
    if ( n.normalize() == 0.0 )
    {
        return false;
    }
    // Exposed face of a carved solid has normal strictly OPPOSITE the prism's
    // inward normal (pointing outward from the carved solid into the surrounding room).
    if ( n.dot(pl.inwardNormal) > -0.995 )
    {
        return false;
    }
    TVector centroid{};
    for ( const std::int32_t vi : surf.vertices )
    {
        if ( vi < 0 || static_cast<std::size_t>(vi) >= sec.vertices.size() )
        {
            return false;
        }
        const TVector p = toVec(sec.vertices[static_cast<std::size_t>(vi)]);
        const double dist = std::abs((p - pl.point).dot(pl.inwardNormal));
        if ( dist > kPlaneMatchEps )
        {
            return false;
        }
        centroid = centroid + p;
    }
    centroid = centroid * (1.0 / static_cast<double>(surf.vertices.size()));
    return centroid.x >= prismBox.x1 - kPlaneMatchEps && centroid.x <= prismBox.x2 + kPlaneMatchEps
        && centroid.y >= prismBox.y1 - kPlaneMatchEps && centroid.y <= prismBox.y2 + kPlaneMatchEps
        && centroid.z >= prismBox.z1 - kPlaneMatchEps && centroid.z <= prismBox.z2 + kPlaneMatchEps;
}

// 3D convex polyhedron representation for exact half-space intersection.
struct PolyFace
{
    std::vector<TVector> verts{};
    std::int32_t sourcePlane{ -1 };
};

std::vector<PolyFace> makeAxisAlignedBoxPolyhedron(const TBox& b)
{
    const TVector p000{ b.x1, b.y1, b.z1 };
    const TVector p100{ b.x2, b.y1, b.z1 };
    const TVector p110{ b.x2, b.y2, b.z1 };
    const TVector p010{ b.x1, b.y2, b.z1 };
    const TVector p001{ b.x1, b.y1, b.z2 };
    const TVector p101{ b.x2, b.y1, b.z2 };
    const TVector p111{ b.x2, b.y2, b.z2 };
    const TVector p011{ b.x1, b.y2, b.z2 };

    // Outward-into-box (inward) normals matching Sith sector convention.
    return {
        PolyFace{ { p000, p100, p110, p010 }, -1 }, // bottom (z1, normal +Z)
        PolyFace{ { p001, p011, p111, p101 }, -1 }, // top (z2, normal -Z)
        PolyFace{ { p000, p010, p011, p001 }, -1 }, // x1 (normal +X)
        PolyFace{ { p100, p101, p111, p110 }, -1 }, // x2 (normal -X)
        PolyFace{ { p000, p001, p101, p100 }, -1 }, // y1 (normal +Y)
        PolyFace{ { p010, p110, p111, p011 }, -1 }, // y2 (normal -Y)
    };
}

void clipPolyhedronByHalfSpace(
    std::vector<PolyFace>& faces,
    const HalfSpacePlane& plane,
    const std::int32_t planeTag)
{
    std::vector<PolyFace> nextFaces{};
    nextFaces.reserve(faces.size() + 1);
    std::vector<TVector> capPoints{};
    bool hadCut = false;
    bool alreadyHasCoplanarFace = false;

    auto addCapPoint = [&](const TVector& pt)
    {
        for ( const TVector& existing : capPoints )
        {
            if ( (existing - pt).lengthSqr() <= kVertexWeldEps * kVertexWeldEps )
            {
                return;
            }
        }
        capPoints.push_back(pt);
    };

    for ( const PolyFace& face : faces )
    {
        const std::size_t n = face.verts.size();
        if ( n < 3 )
        {
            continue;
        }
        std::vector<double> dists(n);
        std::size_t posCount = 0;
        std::size_t negCount = 0;
        for ( std::size_t i = 0; i < n; ++i )
        {
            dists[i] = (face.verts[i] - plane.point).dot(plane.inwardNormal);
            if ( dists[i] > kClipEps )
            {
                ++posCount;
            }
            else if ( dists[i] < -kClipEps )
            {
                ++negCount;
            }
            else
            {
                addCapPoint(face.verts[i]);
            }
        }

        if ( negCount == 0 )
        {
            if ( posCount == 0 )
            {
                alreadyHasCoplanarFace = true;
            }
            nextFaces.push_back(face);
            continue;
        }
        hadCut = true;
        if ( posCount == 0 )
        {
            continue;
        }

        PolyFace clipped{};
        clipped.sourcePlane = face.sourcePlane;
        for ( std::size_t i = 0; i < n; ++i )
        {
            const std::size_t j = (i + 1) % n;
            const TVector& a = face.verts[i];
            const TVector& b = face.verts[j];
            const double da = dists[i];
            const double db = dists[j];
            const bool inA = da >= -kClipEps;

            if ( inA )
            {
                if ( clipped.verts.empty() || (clipped.verts.back() - a).lengthSqr() > kVertexWeldEps * kVertexWeldEps )
                {
                    clipped.verts.push_back(a);
                }
            }
            if ( (da > kClipEps && db < -kClipEps) || (da < -kClipEps && db > kClipEps) )
            {
                const double t = da / (da - db);
                const TVector inter = a + (b - a) * t;
                if ( clipped.verts.empty() || (clipped.verts.back() - inter).lengthSqr() > kVertexWeldEps * kVertexWeldEps )
                {
                    clipped.verts.push_back(inter);
                }
                addCapPoint(inter);
            }
        }
        if ( clipped.verts.size() >= 2
            && (clipped.verts.front() - clipped.verts.back()).lengthSqr() <= kVertexWeldEps * kVertexWeldEps )
        {
            clipped.verts.pop_back();
        }
        if ( clipped.verts.size() >= 3 )
        {
            nextFaces.push_back(std::move(clipped));
        }
    }

    if ( capPoints.size() >= 3 && (hadCut || !alreadyHasCoplanarFace) )
    {
        TVector centroid{};
        for ( const TVector& p : capPoints )
        {
            centroid = centroid + p;
        }
        centroid = centroid * (1.0 / static_cast<double>(capPoints.size()));

        const TVector ref = (std::abs(plane.inwardNormal.z) < 0.9)
            ? TVector{ 0.0, 0.0, 1.0 }
            : TVector{ 1.0, 0.0, 0.0 };
        TVector uAxis = ref.cross(plane.inwardNormal);
        if ( uAxis.normalize() != 0.0 )
        {
            TVector vAxis = plane.inwardNormal.cross(uAxis);
            if ( vAxis.normalize() != 0.0 )
            {
                std::sort(capPoints.begin(), capPoints.end(), [&](const TVector& a, const TVector& b)
                {
                    const TVector da = a - centroid;
                    const TVector db = b - centroid;
                    return std::atan2(da.dot(vAxis), da.dot(uAxis))
                        < std::atan2(db.dot(vAxis), db.dot(uAxis));
                });
                PolyFace cap{};
                cap.verts = std::move(capPoints);
                cap.sourcePlane = planeTag;
                nextFaces.push_back(std::move(cap));
            }
        }
    }

    faces = std::move(nextFaces);
}

} // namespace

bool levelUnadjoinSurfaceRestoringMemory(
    Level& level,
    const SurfaceRef surface,
    const bool restoreWallMemory) noexcept
{
    if ( !isValidSurfaceRefLocal(level, surface) )
    {
        return false;
    }

    const Surface& src = level.sectors[static_cast<std::size_t>(surface.sector)]
        .surfaces[static_cast<std::size_t>(surface.surface)];
    if ( !src.adjoin.has_value() )
    {
        return false;
    }

    std::optional<SurfaceRef> reciprocalMirror{};
    const SurfaceRef otherRef = *src.adjoin;
    if ( isValidSurfaceRefLocal(level, otherRef) )
    {
        const Surface& other = level.sectors[static_cast<std::size_t>(otherRef.sector)]
            .surfaces[static_cast<std::size_t>(otherRef.surface)];
        if ( other.adjoin.has_value()
            && other.adjoin->sector == surface.sector
            && other.adjoin->surface == surface.surface )
        {
            reciprocalMirror = otherRef;
        }
    }

    const std::optional<PreAdjoinSurfaceMemory> memA = src.preAdjoinMemory;
    std::optional<PreAdjoinSurfaceMemory> memB{};
    if ( reciprocalMirror.has_value() )
    {
        memB = level.sectors[static_cast<std::size_t>(reciprocalMirror->sector)]
            .surfaces[static_cast<std::size_t>(reciprocalMirror->surface)].preAdjoinMemory;
    }

    if ( !levelUnadjoinSurface(level, surface) )
    {
        return false;
    }

    if ( restoreWallMemory )
    {
        if ( memA.has_value() )
        {
            (void)restorePreAdjoinMemoryToSurface(
                level,
                level.sectors[static_cast<std::size_t>(surface.sector)]
                    .surfaces[static_cast<std::size_t>(surface.surface)],
                *memA);
        }
        if ( reciprocalMirror.has_value() && memB.has_value() )
        {
            (void)restorePreAdjoinMemoryToSurface(
                level,
                level.sectors[static_cast<std::size_t>(reciprocalMirror->sector)]
                    .surfaces[static_cast<std::size_t>(reciprocalMirror->surface)],
                *memB);
        }
    }
    return true;
}

SeparateAdjoinedSectorsResult levelSeparateAdjoinedSectors(
    Level& level,
    const std::span<const std::int32_t> sectors,
    const bool restoreWallMemory,
    const bool severInternalAdjoins)
{
    SeparateAdjoinedSectorsResult result{};
    std::unordered_set<std::int32_t> targetSet{};
    for ( const std::int32_t si : sectors )
    {
        if ( si >= 0 && static_cast<std::size_t>(si) < level.sectors.size() )
        {
            targetSet.insert(si);
        }
    }
    if ( targetSet.empty() )
    {
        result.error = "No valid sectors specified.";
        return result;
    }

    std::vector<SurfaceRef> portalsToSever{};
    std::set<std::pair<std::int32_t, std::int32_t>> seenPortals{};
    std::set<std::pair<std::int32_t, std::int32_t>> isolatedVerts{};

    for ( const std::int32_t si : targetSet )
    {
        const Sector& sec = level.sectors[static_cast<std::size_t>(si)];
        for ( std::size_t fi = 0; fi < sec.surfaces.size(); ++fi )
        {
            const Surface& surf = sec.surfaces[fi];
            if ( !surf.adjoin.has_value() )
            {
                continue;
            }
            const std::int32_t otherSec = surf.adjoin->sector;
            if ( otherSec == si )
            {
                continue;
            }
            const bool otherInSet = targetSet.contains(otherSec);
            if ( otherInSet && !severInternalAdjoins )
            {
                continue;
            }
            if ( !seenPortals.insert({ si, static_cast<std::int32_t>(fi) }).second )
            {
                continue;
            }
            if ( isValidSurfaceRefLocal(level, *surf.adjoin) )
            {
                seenPortals.insert({ surf.adjoin->sector, surf.adjoin->surface });
            }
            portalsToSever.push_back(SurfaceRef{ si, static_cast<std::int32_t>(fi) });
        }
    }

    for ( const SurfaceRef ref : portalsToSever )
    {
        const Surface& sRef = level.sectors[static_cast<std::size_t>(ref.sector)]
            .surfaces[static_cast<std::size_t>(ref.surface)];
        const bool hadMemA = sRef.preAdjoinMemory.has_value();
        std::optional<SurfaceRef> otherRef = sRef.adjoin;
        bool hadMemB = false;
        if ( otherRef.has_value() && isValidSurfaceRefLocal(level, *otherRef) )
        {
            hadMemB = level.sectors[static_cast<std::size_t>(otherRef->sector)]
                .surfaces[static_cast<std::size_t>(otherRef->surface)].preAdjoinMemory.has_value();
        }

        if ( levelUnadjoinSurfaceRestoringMemory(level, ref, restoreWallMemory) )
        {
            ++result.adjoinsSevered;
            if ( restoreWallMemory )
            {
                if ( hadMemA ) ++result.wallsRestoredFromMemory;
                if ( hadMemB ) ++result.wallsRestoredFromMemory;
            }
            for ( const std::int32_t vi : level.sectors[static_cast<std::size_t>(ref.sector)]
                      .surfaces[static_cast<std::size_t>(ref.surface)].vertices )
            {
                isolatedVerts.insert({ ref.sector, vi });
            }
            if ( otherRef.has_value() && isValidSurfaceRefLocal(level, *otherRef) )
            {
                for ( const std::int32_t vi : level.sectors[static_cast<std::size_t>(otherRef->sector)]
                          .surfaces[static_cast<std::size_t>(otherRef->surface)].vertices )
                {
                    isolatedVerts.insert({ otherRef->sector, vi });
                }
            }
        }
    }

    result.boundaryVerticesIsolated = isolatedVerts.size();
    result.valid = true;
    return result;
}

std::vector<TPoint2> makeRegularPolygonFootprint(
    const TPoint2 center,
    const double radius,
    const int sides,
    const double rotationDeg)
{
    if ( sides < 3 || sides > 24
        || !std::isfinite(center.x) || !std::isfinite(center.y)
        || !std::isfinite(radius) || !(radius > kMinExtent)
        || !std::isfinite(rotationDeg) )
    {
        return {};
    }

    std::vector<TPoint2> pts{};
    pts.reserve(static_cast<std::size_t>(sides));
    const double baseRad = rotationDeg * (std::numbers::pi / 180.0);
    const double step = (2.0 * std::numbers::pi) / static_cast<double>(sides);
    for ( int i = 0; i < sides; ++i )
    {
        const double angle = baseRad + static_cast<double>(i) * step;
        pts.push_back(TPoint2{
            center.x + radius * std::cos(angle),
            center.y + radius * std::sin(angle),
        });
    }
    return pts;
}

CarvePolygonBlockResult levelCarvePolygonBlock(
    Level& level,
    const CarvePolygonBlockOptions& options)
{
    CarvePolygonBlockResult result{};
    if ( !std::isfinite(options.zMin) || !std::isfinite(options.zMax)
        || !(options.zMax > options.zMin + kMinExtent) )
    {
        result.error = "Invalid vertical span (zMax must exceed zMin).";
        return result;
    }

    std::vector<TPoint2> poly{};
    if ( !validateAndNormalizeConvexFootprint(options.footprint, poly, result.error) )
    {
        return result;
    }
    if ( level.sectors.empty() )
    {
        result.error = "Level has no sectors to carve.";
        return result;
    }

    // Build prism AABB and inward-facing half-space planes.
    TBox prismBox{};
    prismBox.x1 = prismBox.x2 = poly[0].x;
    prismBox.y1 = prismBox.y2 = poly[0].y;
    prismBox.z1 = options.zMin;
    prismBox.z2 = options.zMax;
    for ( const TPoint2& p : poly )
    {
        prismBox.x1 = std::min(prismBox.x1, p.x);
        prismBox.x2 = std::max(prismBox.x2, p.x);
        prismBox.y1 = std::min(prismBox.y1, p.y);
        prismBox.y2 = std::max(prismBox.y2, p.y);
    }

    std::vector<HalfSpacePlane> planes{};
    planes.reserve(poly.size() + 2);
    const std::size_t n = poly.size();
    for ( std::size_t i = 0; i < n; ++i )
    {
        const TPoint2& a = poly[i];
        const TPoint2& b = poly[(i + 1) % n];
        TVector inward{ -(b.y - a.y), (b.x - a.x), 0.0 };
        if ( inward.normalize() == 0.0 )
        {
            result.error = "Degenerate polygon edge encountered.";
            return result;
        }
        planes.push_back(HalfSpacePlane{ TVector{ a.x, a.y, options.zMin }, inward, false });
    }
    planes.push_back(HalfSpacePlane{ TVector{ 0.0, 0.0, options.zMin }, TVector{ 0.0, 0.0, 1.0 }, true });
    planes.push_back(HalfSpacePlane{ TVector{ 0.0, 0.0, options.zMax }, TVector{ 0.0, 0.0, -1.0 }, true });

    Level candidate = level;

    // Ensure every sector carries a distinct id so we can track pieces across cleaves/deletions.
    std::int32_t nextId = 1;
    for ( const Sector& sec : candidate.sectors )
    {
        nextId = std::max(nextId, sec.id + 1);
    }
    std::unordered_set<std::int32_t> usedIds{};
    for ( Sector& sec : candidate.sectors )
    {
        if ( sec.id <= 0 || !usedIds.insert(sec.id).second )
        {
            sec.id = nextId++;
            usedIds.insert(sec.id);
        }
    }

    auto indexOfId = [&candidate](const std::int32_t id) -> std::int32_t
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

    std::vector<std::int32_t> pieces{};
    for ( const Sector& sec : candidate.sectors )
    {
        if ( boxesOverlap(sectorCalcBBox(sec), prismBox) )
        {
            pieces.push_back(sec.id);
        }
    }
    if ( pieces.empty() )
    {
        result.error = "Carve polygon block does not overlap any sector.";
        return result;
    }

    // Cleave every overlapping piece along every prism half-space plane.
    for ( const HalfSpacePlane& pl : planes )
    {
        const std::vector<std::int32_t> snapshot = pieces;
        for ( const std::int32_t pieceId : snapshot )
        {
            const std::int32_t idx = indexOfId(pieceId);
            if ( idx < 0 || !boxesOverlap(sectorCalcBBox(candidate.sectors[static_cast<std::size_t>(idx)]), prismBox) )
            {
                continue;
            }
            const std::size_t beforeCount = candidate.sectors.size();
            if ( levelCleaveSector(candidate, idx, pl.inwardNormal, pl.point.x, pl.point.y, pl.point.z)
                && candidate.sectors.size() > beforeCount )
            {
                ++result.sectorsCleaved;
                for ( std::size_t k = beforeCount; k < candidate.sectors.size(); ++k )
                {
                    if ( candidate.sectors[k].id <= 0 || !usedIds.insert(candidate.sectors[k].id).second )
                    {
                        candidate.sectors[k].id = nextId++;
                        usedIds.insert(candidate.sectors[k].id);
                    }
                    pieces.push_back(candidate.sectors[k].id);
                }
            }
        }
    }

    // Delete every piece whose centroid lies strictly inside the carved prism.
    for ( auto it = pieces.begin(); it != pieces.end(); )
    {
        const std::int32_t idx = indexOfId(*it);
        if ( idx < 0 )
        {
            it = pieces.erase(it);
            continue;
        }
        const TVector c = sectorCentroid(candidate.sectors[static_cast<std::size_t>(idx)]);
        if ( pointStrictlyInsidePlanes(c, planes, 1e-5) )
        {
            if ( levelDeleteSector(candidate, idx) )
            {
                ++result.interiorPiecesDeleted;
            }
            it = pieces.erase(it);
        }
        else
        {
            ++it;
        }
    }

    if ( result.interiorPiecesDeleted == 0 )
    {
        result.error = "Carve polygon block did not remove any interior sector volume.";
        return result;
    }

    // Texture newly exposed solid faces on surviving pieces lying along the prism walls/caps.
    const std::string& capMat = options.capMaterial.empty() ? options.wallMaterial : options.capMaterial;
    const std::int32_t wallSlot = ensureMaterialSlot(candidate, options.wallMaterial);
    const std::int32_t capSlot = ensureMaterialSlot(candidate, capMat);
    const double ppu = levelPixelPerUnit(candidate);

    for ( const std::int32_t pieceId : pieces )
    {
        const std::int32_t idx = indexOfId(pieceId);
        if ( idx < 0 )
        {
            continue;
        }
        Sector& sec = candidate.sectors[static_cast<std::size_t>(idx)];
        for ( Surface& surf : sec.surfaces )
        {
            if ( surf.adjoin.has_value() )
            {
                continue;
            }
            for ( const HalfSpacePlane& pl : planes )
            {
                if ( !surfaceLiesOnCarvedPrismPlane(sec, surf, pl, prismBox) )
                {
                    continue;
                }
                const std::string& matName = pl.isCap ? capMat : options.wallMaterial;
                const std::int32_t matSlot = pl.isCap ? capSlot : wallSlot;
                if ( !matName.empty() && matSlot >= 0 )
                {
                    surf.material = matName;
                    surf.nMat = matSlot;
                    surf.geo = static_cast<std::int32_t>(TGeoMode::Texture);
                    surf.surfaceFlags |= SF_Collision;
                    (void)surfaceAutoAlignUV(ppu, sec, surf);
                    ++result.exposedSurfacesTextured;
                }
                break;
            }
        }
    }

    // Re-home / nudge any Thing that was inside the carved prism or lost its sector.
    if ( options.nudgeInteriorThings )
    {
        for ( Thing& thing : candidate.things )
        {
            const TVector pos{ thing.x, thing.y, thing.z };
            const bool insidePrism = pointStrictlyInsidePlanes(pos, planes, -1e-4);
            const std::int32_t currentSec = levelFindSectorForXYZ(candidate, thing.x, thing.y, thing.z);
            if ( !insidePrism && currentSec >= 0 )
            {
                thing.sector = currentSec;
                continue;
            }

            // Try pushing outward across the nearest side plane first (preserving Z), then caps.
            bool nudged = false;
            std::vector<std::pair<double, std::size_t>> planeOrder{};
            planeOrder.reserve(planes.size());
            for ( std::size_t pi = 0; pi < planes.size(); ++pi )
            {
                const double signedInward = (pos - planes[pi].point).dot(planes[pi].inwardNormal);
                planeOrder.emplace_back(std::max(0.0, signedInward), pi);
            }
            std::sort(planeOrder.begin(), planeOrder.end());

            constexpr double kClearanceSteps[] = { 0.08, 0.2, 0.4, 0.8 };
            for ( const auto& [distInward, pi] : planeOrder )
            {
                const HalfSpacePlane& pl = planes[pi];
                for ( const double clearance : kClearanceSteps )
                {
                    const TVector pushed = pos - pl.inwardNormal * (distInward + clearance);
                    const std::int32_t destSec = levelFindSectorForXYZ(candidate, pushed.x, pushed.y, pushed.z);
                    if ( destSec >= 0 && !pointStrictlyInsidePlanes(pushed, planes, -1e-4) )
                    {
                        thing.x = pushed.x;
                        thing.y = pushed.y;
                        thing.z = pushed.z;
                        thing.sector = destSec;
                        nudged = true;
                        ++result.thingsNudged;
                        break;
                    }
                }
                if ( nudged )
                {
                    break;
                }
            }

            if ( !nudged && !candidate.sectors.empty() )
            {
                // Fallback: move to centroid of nearest surviving sector.
                double bestDistSq = std::numeric_limits<double>::infinity();
                std::int32_t bestSec = -1;
                TVector bestPt{};
                for ( std::size_t si = 0; si < candidate.sectors.size(); ++si )
                {
                    const TVector c = sectorCentroid(candidate.sectors[si]);
                    const double d2 = (c - pos).lengthSqr();
                    if ( d2 < bestDistSq )
                    {
                        bestDistSq = d2;
                        bestSec = static_cast<std::int32_t>(si);
                        bestPt = c;
                    }
                }
                if ( bestSec >= 0 )
                {
                    thing.x = bestPt.x;
                    thing.y = bestPt.y;
                    thing.z = bestPt.z;
                    thing.sector = bestSec;
                    ++result.thingsNudged;
                }
            }
        }
    }

    level = std::move(candidate);
    result.valid = true;
    return result;
}

HollowEnclosedBlockResult levelHollowEnclosedBlock(
    Level& level,
    const HollowEnclosedBlockOptions& options)
{
    HollowEnclosedBlockResult result{};
    if ( options.boundaryWalls.size() < 3 )
    {
        result.error = "At least 3 surrounding boundary walls are required to hollow an enclosed block.";
        return result;
    }

    std::set<std::pair<std::int32_t, std::int32_t>> uniqueRefs{};
    std::vector<HalfSpacePlane> halfSpaces{};
    std::vector<SurfaceRef> planeSourceWall{};
    std::vector<TVector> wallVertices{};

    TBox wallBBox{};
    bool bboxInit = false;
    bool hasFloorPlane = false;
    bool hasCeilingPlane = false;

    for ( const SurfaceRef ref : options.boundaryWalls )
    {
        if ( !isValidSurfaceRefLocal(level, ref) )
        {
            result.error = "Invalid boundary wall surface reference.";
            return result;
        }
        if ( !uniqueRefs.insert({ ref.sector, ref.surface }).second )
        {
            result.error = "Duplicate boundary wall surface reference.";
            return result;
        }
        const Sector& sec = level.sectors[static_cast<std::size_t>(ref.sector)];
        const Surface& surf = sec.surfaces[static_cast<std::size_t>(ref.surface)];
        if ( surf.adjoin.has_value() )
        {
            result.error = "Boundary wall is already adjoined.";
            return result;
        }
        if ( surf.vertices.size() < 3 )
        {
            result.error = "Boundary wall has fewer than 3 vertices.";
            return result;
        }

        TVector wallNormal = surfaceCalcNormalNewell(sec, surf);
        if ( wallNormal.normalize() == 0.0 )
        {
            result.error = "Boundary wall has degenerate normal.";
            return result;
        }

        // The void sits behind the surrounding room's solid wall, so the new interior
        // sector's inward normal on this face is `-wallNormal`.
        const TVector inwardNormal = -wallNormal;
        if ( inwardNormal.z > 0.99 )
        {
            hasFloorPlane = true;
        }
        if ( inwardNormal.z < -0.99 )
        {
            hasCeilingPlane = true;
        }

        const TVector firstPt = toVec(sec.vertices[static_cast<std::size_t>(surf.vertices.front())]);
        bool duplicatePlane = false;
        for ( const HalfSpacePlane& existing : halfSpaces )
        {
            if ( existing.inwardNormal.dot(inwardNormal) > 0.999
                && std::abs((firstPt - existing.point).dot(existing.inwardNormal)) <= kPlaneMatchEps )
            {
                duplicatePlane = true;
                break;
            }
        }
        if ( !duplicatePlane )
        {
            halfSpaces.push_back(HalfSpacePlane{ firstPt, inwardNormal, false });
            planeSourceWall.push_back(ref);
        }

        for ( const std::int32_t vi : surf.vertices )
        {
            if ( vi < 0 || static_cast<std::size_t>(vi) >= sec.vertices.size() )
            {
                result.error = "Boundary wall references out-of-range vertex.";
                return result;
            }
            const TVector p = toVec(sec.vertices[static_cast<std::size_t>(vi)]);
            wallVertices.push_back(p);
            if ( !bboxInit )
            {
                wallBBox.x1 = wallBBox.x2 = p.x;
                wallBBox.y1 = wallBBox.y2 = p.y;
                wallBBox.z1 = wallBBox.z2 = p.z;
                bboxInit = true;
            }
            else
            {
                wallBBox.x1 = std::min(wallBBox.x1, p.x);
                wallBBox.x2 = std::max(wallBBox.x2, p.x);
                wallBBox.y1 = std::min(wallBBox.y1, p.y);
                wallBBox.y2 = std::max(wallBBox.y2, p.y);
                wallBBox.z1 = std::min(wallBBox.z1, p.z);
                wallBBox.z2 = std::max(wallBBox.z2, p.z);
            }
        }
    }

    const double capFloorZ = options.floorZ.value_or(wallBBox.z1);
    const double capCeilingZ = options.ceilingZ.value_or(wallBBox.z2);
    if ( !std::isfinite(capFloorZ) || !std::isfinite(capCeilingZ) || !(capCeilingZ > capFloorZ + kMinExtent) )
    {
        result.error = "Boundary walls do not span a valid positive height.";
        return result;
    }

    std::int32_t floorPlaneTag = -1;
    std::int32_t ceilingPlaneTag = -1;
    if ( !hasFloorPlane )
    {
        floorPlaneTag = static_cast<std::int32_t>(halfSpaces.size());
        halfSpaces.push_back(HalfSpacePlane{ TVector{ 0.0, 0.0, capFloorZ }, TVector{ 0.0, 0.0, 1.0 }, true });
    }
    if ( !hasCeilingPlane )
    {
        ceilingPlaneTag = static_cast<std::int32_t>(halfSpaces.size());
        halfSpaces.push_back(HalfSpacePlane{ TVector{ 0.0, 0.0, capCeilingZ }, TVector{ 0.0, 0.0, -1.0 }, true });
    }

    // Start from an expanded sentinel box and clip against every half-space.
    const TBox sentinelBox{
        wallBBox.x1 - kSentinelMargin,
        wallBBox.y1 - kSentinelMargin,
        std::min(wallBBox.z1, capFloorZ) - kSentinelMargin,
        wallBBox.x2 + kSentinelMargin,
        wallBBox.y2 + kSentinelMargin,
        std::max(wallBBox.z2, capCeilingZ) + kSentinelMargin,
    };

    std::vector<PolyFace> poly = makeAxisAlignedBoxPolyhedron(sentinelBox);
    for ( std::size_t pi = 0; pi < halfSpaces.size(); ++pi )
    {
        clipPolyhedronByHalfSpace(poly, halfSpaces[pi], static_cast<std::int32_t>(pi));
        if ( poly.empty() )
        {
            result.error = "Selected walls enclose an empty or contradictory half-space intersection.";
            return result;
        }
    }

    if ( poly.size() < 4 )
    {
        result.error = "Selected walls do not bound a closed 3D convex volume.";
        return result;
    }

    // Verify boundedness: NO surviving face/vertex may still touch the expanded sentinel box!
    constexpr double kBoundCheckMargin = 0.5 * kSentinelMargin;
    for ( const PolyFace& f : poly )
    {
        if ( f.sourcePlane < 0 )
        {
            result.error = "Selected walls do not bound a closed convex void (open side detected).";
            return result;
        }
        for ( const TVector& v : f.verts )
        {
            if ( v.x <= sentinelBox.x1 + kBoundCheckMargin || v.x >= sentinelBox.x2 - kBoundCheckMargin
                || v.y <= sentinelBox.y1 + kBoundCheckMargin || v.y >= sentinelBox.y2 - kBoundCheckMargin
                || v.z <= sentinelBox.z1 + kBoundCheckMargin || v.z >= sentinelBox.z2 - kBoundCheckMargin )
            {
                result.error = "Selected walls do not bound a closed convex void.";
                return result;
            }
        }
    }

    // Build candidate level with the new interior sector.
    Level candidate = level;
    const Sector& refSec = candidate.sectors[static_cast<std::size_t>(options.boundaryWalls.front().sector)];
    Sector newSector{};
    newSector.id = static_cast<std::int32_t>(candidate.sectors.size()) + 1;
    for ( const Sector& s : candidate.sectors )
    {
        newSector.id = std::max(newSector.id, s.id + 1);
    }
    newSector.colormap = !options.colormap.empty() ? options.colormap : refSec.colormap;
    newSector.ambient = refSec.ambient;
    newSector.extraLight = refSec.extraLight;
    newSector.tint = refSec.tint;
    newSector.flags = refSec.flags;

    auto findOrAddSectorVertex = [&](TVector pt) -> std::int32_t
    {
        // Snap closely matching points to exact coordinates of boundary wall vertices for exact adjoin parity.
        for ( const TVector& wv : wallVertices )
        {
            if ( (wv - pt).lengthSqr() <= kBoundarySnapEps * kBoundarySnapEps )
            {
                pt = wv;
                break;
            }
        }
        for ( std::size_t i = 0; i < newSector.vertices.size(); ++i )
        {
            const TVector existing = toVec(newSector.vertices[i]);
            if ( (existing - pt).lengthSqr() <= kVertexWeldEps * kVertexWeldEps )
            {
                return static_cast<std::int32_t>(i);
            }
        }
        const std::int32_t idx = static_cast<std::int32_t>(newSector.vertices.size());
        Vertex v{};
        v.x = pt.x;
        v.y = pt.y;
        v.z = pt.z;
        newSector.vertices.push_back(v);
        return idx;
    };

    const std::string defaultMat = !candidate.materials.empty() ? candidate.materials.front() : std::string("dflt.mat");
    const std::string floorMat = !options.floorMaterial.empty() ? options.floorMaterial : defaultMat;
    const std::string ceilMat = !options.ceilingMaterial.empty() ? options.ceilingMaterial : floorMat;
    const std::int32_t floorMatSlot = ensureMaterialSlot(candidate, floorMat);
    const std::int32_t ceilMatSlot = ensureMaterialSlot(candidate, ceilMat);
    const double ppu = levelPixelPerUnit(candidate);

    for ( const PolyFace& f : poly )
    {
        if ( f.verts.size() < 3 || f.sourcePlane < 0 || static_cast<std::size_t>(f.sourcePlane) >= halfSpaces.size() )
        {
            continue;
        }
        Surface surf{};
        surf.geo = static_cast<std::int32_t>(TGeoMode::Texture);
        surf.light = 3;
        surf.tex = 1;
        surf.surfaceFlags = SF_Collision;
        surf.nAdj = -1;
        surf.uScale = 1.0f;
        surf.vScale = 1.0f;

        if ( f.sourcePlane == floorPlaneTag )
        {
            surf.material = floorMat;
            surf.nMat = floorMatSlot;
            ++result.capsCreated;
        }
        else if ( f.sourcePlane == ceilingPlaneTag )
        {
            surf.material = ceilMat;
            surf.nMat = ceilMatSlot;
            ++result.capsCreated;
        }
        else if ( static_cast<std::size_t>(f.sourcePlane) < planeSourceWall.size() )
        {
            const SurfaceRef wallRef = planeSourceWall[static_cast<std::size_t>(f.sourcePlane)];
            const Surface& srcWall = candidate.sectors[static_cast<std::size_t>(wallRef.sector)]
                .surfaces[static_cast<std::size_t>(wallRef.surface)];
            surf.material = !srcWall.material.empty() ? srcWall.material : defaultMat;
            surf.nMat = ensureMaterialSlot(candidate, surf.material);
        }

        for ( const TVector& pt : f.verts )
        {
            const std::int32_t vi = findOrAddSectorVertex(pt);
            if ( surf.vertices.empty() || surf.vertices.back() != vi )
            {
                surf.vertices.push_back(vi);
            }
        }
        if ( surf.vertices.size() >= 2 && surf.vertices.front() == surf.vertices.back() )
        {
            surf.vertices.pop_back();
        }
        if ( surf.vertices.size() < 3 )
        {
            continue;
        }

        // Orient polygon winding so surfaceCalcNormalNewell points INWARD along halfSpaces[sourcePlane].inwardNormal.
        const TVector expectedNormal = halfSpaces[static_cast<std::size_t>(f.sourcePlane)].inwardNormal;
        TVector computed = surfaceCalcNormalNewell(newSector, surf);
        if ( computed.dot(expectedNormal) < 0.0 )
        {
            std::reverse(surf.vertices.begin(), surf.vertices.end());
            computed = surfaceCalcNormalNewell(newSector, surf);
        }
        if ( computed.normalize() == 0.0 )
        {
            continue;
        }
        surf.normal = computed;
        surf.texVertices.resize(surf.vertices.size());
        (void)surfaceApplyNewFaceUv(ppu, newSector, surf);
        newSector.surfaces.push_back(std::move(surf));
    }

    if ( newSector.surfaces.size() < 4 || newSector.vertices.size() < 4 || !sectorIsConvexForDiagnostics(newSector) )
    {
        result.error = "Constructed hollow interior sector is degenerate or non-convex.";
        return result;
    }

    const std::int32_t newSecIdx = static_cast<std::int32_t>(candidate.sectors.size());
    candidate.sectors.push_back(std::move(newSector));

    // Adjoin every selected boundary wall to the new interior sector.
    std::size_t adjoins = 0;
    for ( const SurfaceRef wallRef : options.boundaryWalls )
    {
        if ( levelMakeAdjoinFromSector(candidate, wallRef, newSecIdx, true) )
        {
            ++adjoins;
        }
    }

    if ( adjoins != options.boundaryWalls.size() )
    {
        result.error = "Failed to adjoin all selected boundary walls to the hollowed interior sector ("
            + std::to_string(adjoins) + "/" + std::to_string(options.boundaryWalls.size()) + " adjoined).";
        return result;
    }

    level = std::move(candidate);
    result.valid = true;
    result.newSectorIndex = newSecIdx;
    result.adjoinsCreated = adjoins;
    return result;
}

} // namespace sed::level
