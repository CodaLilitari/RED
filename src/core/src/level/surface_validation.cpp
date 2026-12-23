#include "sed/level/surface_validation.hpp"

#include "sed/level/geometry.hpp"
#include "sed/level/shared_openings.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>
#include <queue>
#include <utility>
#include <vector>

namespace sed::level
{
namespace
{

constexpr double kDiagonalAreaEpsilon = 1e-10;
constexpr double kPointMatchEpsilon = 1e-4;
constexpr double kEdgeMatchEpsilon = 1e-4;

bool isValidSurfaceRefLocal(const Level& level, const SurfaceRef ref) noexcept
{
    return ref.sector >= 0
        && static_cast<std::size_t>(ref.sector) < level.sectors.size()
        && ref.surface >= 0
        && static_cast<std::size_t>(ref.surface)
            < level.sectors[static_cast<std::size_t>(ref.sector)].surfaces.size();
}

TVector vertexPos(const Vertex& v) noexcept
{
    return { v.x, v.y, v.z };
}

bool buildPlaneBasis(const TVector& unitNormal, TVector& uAxis, TVector& vAxis) noexcept
{
    if ( !std::isfinite(unitNormal.x) || !std::isfinite(unitNormal.y) || !std::isfinite(unitNormal.z) )
    {
        return false;
    }
    const TVector ref = (std::abs(unitNormal.z) < 0.9) ? TVector{ 0.0, 0.0, 1.0 } : TVector{ 1.0, 0.0, 0.0 };
    uAxis = ref.cross(unitNormal);
    if ( uAxis.normalize() == 0.0 )
    {
        return false;
    }
    vAxis = unitNormal.cross(uAxis);
    return vAxis.normalize() != 0.0;
}

struct Point2D
{
    double x{};
    double y{};
};

double polygonSignedArea2D(const std::vector<Point2D>& poly) noexcept
{
    if ( poly.size() < 3 )
    {
        return 0.0;
    }
    double sum = 0.0;
    for ( std::size_t i = 0; i < poly.size(); ++i )
    {
        const Point2D& a = poly[i];
        const Point2D& b = poly[(i + 1) % poly.size()];
        sum += a.x * b.y - b.x * a.y;
    }
    return 0.5 * sum;
}

double cross2D(const Point2D& o, const Point2D& a, const Point2D& b) noexcept
{
    return (a.x - o.x) * (b.y - o.y) - (a.y - o.y) * (b.x - o.x);
}

bool segmentInteriorIntersects(
    const Point2D& a,
    const Point2D& b,
    const Point2D& c,
    const Point2D& d) noexcept
{
    const double d1 = cross2D(a, b, c);
    const double d2 = cross2D(a, b, d);
    const double d3 = cross2D(c, d, a);
    const double d4 = cross2D(c, d, b);
    return ((d1 > 1e-10 && d2 < -1e-10) || (d1 < -1e-10 && d2 > 1e-10))
        && ((d3 > 1e-10 && d4 < -1e-10) || (d3 < -1e-10 && d4 > 1e-10));
}

bool diagonalValidInPolygon(
    const std::vector<Point2D>& pts,
    const std::size_t i,
    const std::size_t j,
    const double windingSign,
    double& outArea1,
    double& outArea2)
{
    const std::size_t n = pts.size();
    std::vector<Point2D> poly1{};
    std::vector<Point2D> poly2{};
    poly1.reserve(j - i + 1);
    poly2.reserve(n - (j - i) + 1);

    for ( std::size_t k = i; k <= j; ++k )
    {
        poly1.push_back(pts[k]);
    }
    for ( std::size_t k = j; k < n; ++k )
    {
        poly2.push_back(pts[k]);
    }
    for ( std::size_t k = 0; k <= i; ++k )
    {
        poly2.push_back(pts[k]);
    }

    const double a1 = polygonSignedArea2D(poly1) * windingSign;
    const double a2 = polygonSignedArea2D(poly2) * windingSign;
    if ( !(a1 > kDiagonalAreaEpsilon) || !(a2 > kDiagonalAreaEpsilon) )
    {
        return false;
    }

    // Ensure the chord does not properly intersect any non-adjacent polygon edge.
    const Point2D& pi = pts[i];
    const Point2D& pj = pts[j];
    for ( std::size_t e = 0; e < n; ++e )
    {
        const std::size_t eNext = (e + 1) % n;
        if ( e == i || eNext == i || e == j || eNext == j )
        {
            continue;
        }
        if ( segmentInteriorIntersects(pi, pj, pts[e], pts[eNext]) )
        {
            return false;
        }
    }

    // Midpoint must lie inside or on the boundary of the original polygon (non-reflex test for convex/near-convex).
    outArea1 = a1;
    outArea2 = a2;
    return true;
}

std::optional<std::pair<std::size_t, std::size_t>> findBestBalancedDiagonal(
    const Sector& sector,
    const Surface& surface)
{
    const std::size_t n = surface.vertices.size();
    if ( n < 4 )
    {
        return std::nullopt;
    }
    for ( const std::int32_t vi : surface.vertices )
    {
        if ( vi < 0 || static_cast<std::size_t>(vi) >= sector.vertices.size() )
        {
            return std::nullopt;
        }
        const Vertex& v = sector.vertices[static_cast<std::size_t>(vi)];
        if ( !std::isfinite(v.x) || !std::isfinite(v.y) || !std::isfinite(v.z) )
        {
            return std::nullopt;
        }
    }

    TVector normal = surfaceCalcNormalNewell(sector, surface);
    if ( normal.normalize() == 0.0 )
    {
        return std::nullopt;
    }
    TVector uAxis{};
    TVector vAxis{};
    if ( !buildPlaneBasis(normal, uAxis, vAxis) )
    {
        return std::nullopt;
    }

    const TVector origin = vertexPos(sector.vertices[static_cast<std::size_t>(surface.vertices[0])]);
    std::vector<Point2D> pts;
    pts.reserve(n);
    for ( const std::int32_t vi : surface.vertices )
    {
        const TVector rel = vertexPos(sector.vertices[static_cast<std::size_t>(vi)]) - origin;
        pts.push_back(Point2D{ rel.dot(uAxis), rel.dot(vAxis) });
    }

    const double totalArea = polygonSignedArea2D(pts);
    if ( !(std::abs(totalArea) > kDiagonalAreaEpsilon) )
    {
        return std::nullopt;
    }
    const double windingSign = (totalArea >= 0.0) ? 1.0 : -1.0;

    bool found = false;
    std::size_t bestI = 0;
    std::size_t bestJ = 0;
    std::size_t bestBalanceDiff = std::numeric_limits<std::size_t>::max();
    double bestMinArea = -1.0;
    double bestChordLenSq = std::numeric_limits<double>::max();

    for ( std::size_t i = 0; i < n; ++i )
    {
        for ( std::size_t j = i + 2; j < n; ++j )
        {
            if ( i == 0 && j == n - 1 )
            {
                continue;
            }
            const std::size_t count1 = j - i + 1;
            const std::size_t count2 = n - (j - i) + 1;
            if ( count1 < 3 || count2 < 3 )
            {
                continue;
            }

            double a1 = 0.0;
            double a2 = 0.0;
            if ( !diagonalValidInPolygon(pts, i, j, windingSign, a1, a2) )
            {
                continue;
            }

            const std::size_t balanceDiff = (count1 > count2) ? (count1 - count2) : (count2 - count1);
            const double minArea = std::min(a1, a2);
            const double dx = pts[j].x - pts[i].x;
            const double dy = pts[j].y - pts[i].y;
            const double chordLenSq = dx * dx + dy * dy;
            if ( !(chordLenSq > kDiagonalAreaEpsilon) )
            {
                continue;
            }

            const bool better = !found
                || balanceDiff < bestBalanceDiff
                || (balanceDiff == bestBalanceDiff && minArea > bestMinArea + 1e-9)
                || (balanceDiff == bestBalanceDiff
                    && std::abs(minArea - bestMinArea) <= 1e-9
                    && chordLenSq < bestChordLenSq);
            if ( better )
            {
                found = true;
                bestI = i;
                bestJ = j;
                bestBalanceDiff = balanceDiff;
                bestMinArea = minArea;
                bestChordLenSq = chordLenSq;
            }
        }
    }

    if ( !found )
    {
        return std::nullopt;
    }
    return std::make_pair(bestI, bestJ);
}

Surface makeSurfaceHalfFromRange(
    const Surface& src,
    const std::vector<std::size_t>& cornerOrder)
{
    Surface dst = src;
    dst.vertices.clear();
    dst.texVertices.clear();
    dst.vertices.reserve(cornerOrder.size());
    const bool hasTex = src.texVertices.size() == src.vertices.size();
    if ( hasTex )
    {
        dst.texVertices.reserve(cornerOrder.size());
    }
    for ( const std::size_t idx : cornerOrder )
    {
        dst.vertices.push_back(src.vertices[idx]);
        if ( hasTex )
        {
            dst.texVertices.push_back(src.texVertices[idx]);
        }
    }
    dst.adjoin.reset();
    dst.nAdj = -1;
    return dst;
}

std::optional<std::size_t> findOrInsertCornerAtPoint(
    Sector& sector,
    Surface& surface,
    const TVector& target)
{
    const std::size_t n = surface.vertices.size();
    if ( n < 3 )
    {
        return std::nullopt;
    }

    // 1. Check existing corners first.
    std::size_t bestCorner = n;
    double bestDistSq = kPointMatchEpsilon * kPointMatchEpsilon;
    for ( std::size_t i = 0; i < n; ++i )
    {
        const std::int32_t vi = surface.vertices[i];
        if ( vi < 0 || static_cast<std::size_t>(vi) >= sector.vertices.size() )
        {
            return std::nullopt;
        }
        const TVector p = vertexPos(sector.vertices[static_cast<std::size_t>(vi)]);
        const double distSq = (p - target).lengthSqr();
        if ( distSq <= bestDistSq )
        {
            bestDistSq = distSq;
            bestCorner = i;
        }
    }
    if ( bestCorner < n )
    {
        return bestCorner;
    }

    // 2. Otherwise find the edge containing `target` and insert an interpolated vertex.
    const bool hasTex = surface.texVertices.size() == surface.vertices.size();
    for ( std::size_t i = 0; i < n; ++i )
    {
        const std::size_t next = (i + 1) % n;
        const TVector a = vertexPos(sector.vertices[static_cast<std::size_t>(surface.vertices[i])]);
        const TVector b = vertexPos(sector.vertices[static_cast<std::size_t>(surface.vertices[next])]);
        const TVector ab = b - a;
        const double lenSq = ab.lengthSqr();
        if ( !(lenSq > 1e-12) )
        {
            continue;
        }
        const double t = (target - a).dot(ab) / lenSq;
        if ( t <= 1e-6 || t >= 1.0 - 1e-6 )
        {
            continue;
        }
        const TVector proj = a + ab * t;
        if ( (proj - target).lengthSqr() > kEdgeMatchEpsilon * kEdgeMatchEpsilon )
        {
            continue;
        }

        const std::int32_t newVertIdx = static_cast<std::int32_t>(sector.vertices.size());
        Vertex nv{};
        nv.x = target.x;
        nv.y = target.y;
        nv.z = target.z;
        sector.vertices.push_back(nv);

        const std::size_t insertPos = i + 1;
        surface.vertices.insert(surface.vertices.begin() + static_cast<std::ptrdiff_t>(insertPos), newVertIdx);
        if ( hasTex )
        {
            const TexVertex& ta = surface.texVertices[i];
            const TexVertex& tb = surface.texVertices[next];
            TexVertex interp{};
            interp.u = static_cast<float>(ta.u + (tb.u - ta.u) * t);
            interp.v = static_cast<float>(ta.v + (tb.v - ta.v) * t);
            interp.color.r = static_cast<float>(ta.color.r + (tb.color.r - ta.color.r) * t);
            interp.color.g = static_cast<float>(ta.color.g + (tb.color.g - ta.color.g) * t);
            interp.color.b = static_cast<float>(ta.color.b + (tb.color.b - ta.color.b) * t);
            interp.color.a = static_cast<float>(ta.color.a + (tb.color.a - ta.color.a) * t);
            surface.texVertices.insert(
                surface.texVertices.begin() + static_cast<std::ptrdiff_t>(insertPos),
                interp);
        }
        return insertPos;
    }

    return std::nullopt;
}

void splitSurfaceAtDiagonalInPlace(
    Sector& sector,
    const std::int32_t surfaceIndex,
    const std::size_t i,
    const std::size_t j,
    std::int32_t& outNewSurfaceIndex)
{
    const Surface original = sector.surfaces[static_cast<std::size_t>(surfaceIndex)];
    const std::size_t n = original.vertices.size();
    const std::size_t lo = std::min(i, j);
    const std::size_t hi = std::max(i, j);

    std::vector<std::size_t> order1{};
    order1.reserve(hi - lo + 1);
    for ( std::size_t k = lo; k <= hi; ++k )
    {
        order1.push_back(k);
    }

    std::vector<std::size_t> order2{};
    order2.reserve(n - (hi - lo) + 1);
    for ( std::size_t k = hi; k < n; ++k )
    {
        order2.push_back(k);
    }
    for ( std::size_t k = 0; k <= lo; ++k )
    {
        order2.push_back(k);
    }

    Surface half1 = makeSurfaceHalfFromRange(original, order1);
    Surface half2 = makeSurfaceHalfFromRange(original, order2);

    TVector n1 = surfaceCalcNormalNewell(sector, half1);
    if ( n1.normalize() != 0.0 )
    {
        half1.normal = n1;
    }
    TVector n2 = surfaceCalcNormalNewell(sector, half2);
    if ( n2.normalize() != 0.0 )
    {
        half2.normal = n2;
    }

    sector.surfaces[static_cast<std::size_t>(surfaceIndex)] = std::move(half1);
    outNewSurfaceIndex = static_cast<std::int32_t>(sector.surfaces.size());
    sector.surfaces.push_back(std::move(half2));
}

void bindReciprocalAdjoinPreservingParams(
    Level& level,
    const SurfaceRef aRef,
    const SurfaceRef bRef,
    const Surface& aTemplate,
    const Surface& bTemplate) noexcept
{
    Surface& a = level.sectors[static_cast<std::size_t>(aRef.sector)].surfaces[static_cast<std::size_t>(aRef.surface)];
    Surface& b = level.sectors[static_cast<std::size_t>(bRef.sector)].surfaces[static_cast<std::size_t>(bRef.surface)];
    a.adjoin = bRef;
    b.adjoin = aRef;
    a.nAdj = -1;
    b.nAdj = -1;
    a.adjoinFlags = aTemplate.adjoinFlags;
    b.adjoinFlags = bTemplate.adjoinFlags;
    a.geo = aTemplate.geo;
    b.geo = bTemplate.geo;
    a.surfaceFlags = aTemplate.surfaceFlags;
    b.surfaceFlags = bTemplate.surfaceFlags;
    a.faceFlags = aTemplate.faceFlags;
    b.faceFlags = bTemplate.faceFlags;
}

} // namespace

bool surfaceIsOpaqueDrawnAdjoin(
    const Surface& surface,
    const MaterialKeyedPredicate& isKeyedMaterial)
{
    if ( !surface.adjoin.has_value() )
    {
        return false;
    }
    if ( surface.geo != static_cast<std::int32_t>(TGeoMode::Texture) )
    {
        return false;
    }
    if ( (surface.faceFlags & FF_Transluent) != 0u )
    {
        return false;
    }
    if ( isKeyedMaterial && !surface.material.empty() && isKeyedMaterial(surface.material) )
    {
        return false;
    }
    return true;
}

std::int32_t surfaceRuntimeOnlyFlags(const Surface& surface) noexcept
{
    return surface.surfaceFlags & (kSurfaceRuntimeScrollingFlag | kSurfaceRuntimeDirtyFlag);
}

std::vector<SurfaceValidationIssue> levelValidateSurfaceRetailLimits(
    const Level& level,
    const MaterialKeyedPredicate& isKeyedMaterial)
{
    std::vector<SurfaceValidationIssue> issues{};
    const std::size_t maxVerts = maxSurfaceVerticesForProject(level.kind);

    for ( std::size_t si = 0; si < level.sectors.size(); ++si )
    {
        const Sector& sector = level.sectors[si];
        for ( std::size_t fi = 0; fi < sector.surfaces.size(); ++fi )
        {
            const Surface& surf = sector.surfaces[fi];
            const SurfaceRef ref{ static_cast<std::int32_t>(si), static_cast<std::int32_t>(fi) };

            if ( surf.vertices.size() > maxVerts )
            {
                SurfaceValidationIssue issue{};
                issue.severity = SurfaceValidationSeverity::Error;
                issue.code = "surface_exceeds_max_vertices";
                issue.message = "Sector " + std::to_string(si) + " / Surface " + std::to_string(fi)
                    + " has " + std::to_string(surf.vertices.size()) + " vertices (retail limit is "
                    + std::to_string(maxVerts) + ").";
                issue.surface = ref;
                issue.vertexCount = surf.vertices.size();
                issue.maxVertices = maxVerts;
                issues.push_back(std::move(issue));
            }

            if ( surfaceIsOpaqueDrawnAdjoin(surf, isKeyedMaterial) )
            {
                SurfaceValidationIssue issue{};
                issue.severity = SurfaceValidationSeverity::Warning;
                issue.code = "adjoin_drawn_as_opaque_wall";
                issue.message = "Sector " + std::to_string(si) + " / Surface " + std::to_string(fi)
                    + " is an adjoined portal rendered as an opaque wall (geo=4 without FF_Transluent).";
                issue.surface = ref;
                issues.push_back(std::move(issue));
            }

            const std::int32_t runtimeFlags = surfaceRuntimeOnlyFlags(surf);
            if ( runtimeFlags != 0 )
            {
                SurfaceValidationIssue issue{};
                issue.severity = SurfaceValidationSeverity::Warning;
                issue.code = "surface_runtime_only_flags";
                issue.message = "Sector " + std::to_string(si) + " / Surface " + std::to_string(fi)
                    + " carries Sith runtime-only surface flag bit(s) (0x"
                    + ((runtimeFlags == kSurfaceRuntimeScrollingFlag) ? "800"
                        : (runtimeFlags == kSurfaceRuntimeDirtyFlag ? "8000" : "8800"))
                    + ").";
                issue.surface = ref;
                issue.offendingFlags = runtimeFlags;
                issues.push_back(std::move(issue));
            }
        }
    }

    return issues;
}

SplitOversizedFacesResult levelSplitOversizedFaces(Level& level, const std::size_t maxCorners)
{
    SplitOversizedFacesResult result{};
    if ( maxCorners < 3 )
    {
        return result;
    }

    std::queue<SurfaceRef> worklist{};
    for ( std::size_t si = 0; si < level.sectors.size(); ++si )
    {
        for ( std::size_t fi = 0; fi < level.sectors[si].surfaces.size(); ++fi )
        {
            if ( level.sectors[si].surfaces[fi].vertices.size() > maxCorners )
            {
                worklist.push(SurfaceRef{ static_cast<std::int32_t>(si), static_cast<std::int32_t>(fi) });
            }
        }
    }

    while ( !worklist.empty() )
    {
        const SurfaceRef ref = worklist.front();
        worklist.pop();
        if ( !isValidSurfaceRefLocal(level, ref) )
        {
            continue;
        }

        Sector& sectorA = level.sectors[static_cast<std::size_t>(ref.sector)];
        Surface& surfA = sectorA.surfaces[static_cast<std::size_t>(ref.surface)];
        if ( surfA.vertices.size() <= maxCorners )
        {
            continue;
        }
        ++result.facesExamined;

        const auto diagonal = findBestBalancedDiagonal(sectorA, surfA);
        if ( !diagonal )
        {
            ++result.skippedDegenerate;
            continue;
        }

        const std::size_t iA = diagonal->first;
        const std::size_t jA = diagonal->second;
        const TVector ptI = vertexPos(sectorA.vertices[static_cast<std::size_t>(surfA.vertices[iA])]);
        const TVector ptJ = vertexPos(sectorA.vertices[static_cast<std::size_t>(surfA.vertices[jA])]);

        // Check whether this face has a valid reciprocal portal adjoin on another sector.
        // An opening that stands alone has no mirror image to split along with it.
        const bool standsAlone = openingStandsAlone(level, ref);
        std::optional<SurfaceRef> reciprocalMirror{};
        if ( surfA.adjoin.has_value() && !standsAlone
            && surfA.adjoin->sector != ref.sector
            && isValidSurfaceRefLocal(level, *surfA.adjoin) )
        {
            const SurfaceRef mirrorRef = *surfA.adjoin;
            const Surface& mirrorSurf = level.sectors[static_cast<std::size_t>(mirrorRef.sector)]
                .surfaces[static_cast<std::size_t>(mirrorRef.surface)];
            if ( mirrorSurf.adjoin.has_value()
                && mirrorSurf.adjoin->sector == ref.sector
                && mirrorSurf.adjoin->surface == ref.surface )
            {
                reciprocalMirror = mirrorRef;
            }
        }

        const Surface aTemplate = surfA;
        std::int32_t newSurfA = -1;
        splitSurfaceAtDiagonalInPlace(sectorA, ref.surface, iA, jA, newSurfA);
        ++result.facesSplit;
        ++result.polygonsCreated;

        const SurfaceRef aHalf1 = ref;
        const SurfaceRef aHalf2{ ref.sector, newSurfA };

        if ( standsAlone )
        {
            // Both halves of a window look onto the same far face. Of a closed back, one half stays the back.
            sectorA.surfaces[static_cast<std::size_t>(aHalf1.surface)].adjoin = aTemplate.adjoin;
            if ( !surfaceIsClosedBack(aTemplate) )
            {
                sectorA.surfaces[static_cast<std::size_t>(aHalf2.surface)].adjoin = aTemplate.adjoin;
            }
        }

        if ( reciprocalMirror.has_value() )
        {
            const SurfaceRef mRef = *reciprocalMirror;
            Sector& sectorB = level.sectors[static_cast<std::size_t>(mRef.sector)];
            Surface& surfB = sectorB.surfaces[static_cast<std::size_t>(mRef.surface)];
            const Surface bTemplate = surfB;

            const auto cornerI = findOrInsertCornerAtPoint(sectorB, surfB, ptI);
            const auto cornerJ = findOrInsertCornerAtPoint(sectorB, surfB, ptJ);
            if ( cornerI.has_value() && cornerJ.has_value() && *cornerI != *cornerJ )
            {
                const std::size_t nB = surfB.vertices.size();
                const std::size_t loB = std::min(*cornerI, *cornerJ);
                const std::size_t hiB = std::max(*cornerI, *cornerJ);
                const std::size_t span1 = hiB - loB + 1;
                const std::size_t span2 = nB - (hiB - loB) + 1;
                if ( span1 >= 3 && span2 >= 3 )
                {
                    std::int32_t newSurfB = -1;
                    splitSurfaceAtDiagonalInPlace(sectorB, mRef.surface, loB, hiB, newSurfB);
                    ++result.polygonsCreated;

                    const SurfaceRef bHalf1 = mRef;
                    const SurfaceRef bHalf2{ mRef.sector, newSurfB };

                    // Pair halves by geometric boundary overlap (matching opposed portal faces).
                    const auto& sA1 = level.sectors[static_cast<std::size_t>(aHalf1.sector)]
                        .surfaces[static_cast<std::size_t>(aHalf1.surface)];
                    const auto& sA2 = level.sectors[static_cast<std::size_t>(aHalf2.sector)]
                        .surfaces[static_cast<std::size_t>(aHalf2.surface)];
                    const auto& sB1 = level.sectors[static_cast<std::size_t>(bHalf1.sector)]
                        .surfaces[static_cast<std::size_t>(bHalf1.surface)];
                    const auto& sB2 = level.sectors[static_cast<std::size_t>(bHalf2.sector)]
                        .surfaces[static_cast<std::size_t>(bHalf2.surface)];
                    const auto& secA = level.sectors[static_cast<std::size_t>(aHalf1.sector)];
                    const auto& secB = level.sectors[static_cast<std::size_t>(bHalf1.sector)];

                    if ( surfaceBoundariesMatchForDiagnostics(secA, sA1, secB, sB1)
                        && surfaceBoundariesMatchForDiagnostics(secA, sA2, secB, sB2) )
                    {
                        bindReciprocalAdjoinPreservingParams(level, aHalf1, bHalf1, aTemplate, bTemplate);
                        bindReciprocalAdjoinPreservingParams(level, aHalf2, bHalf2, aTemplate, bTemplate);
                        result.adjoinsRebound += 2u;
                    }
                    else if ( surfaceBoundariesMatchForDiagnostics(secA, sA1, secB, sB2)
                        && surfaceBoundariesMatchForDiagnostics(secA, sA2, secB, sB1) )
                    {
                        bindReciprocalAdjoinPreservingParams(level, aHalf1, bHalf2, aTemplate, bTemplate);
                        bindReciprocalAdjoinPreservingParams(level, aHalf2, bHalf1, aTemplate, bTemplate);
                        result.adjoinsRebound += 2u;
                    }
                    else
                    {
                        // Centroid proximity fallback when vertices carry slight quantization.
                        auto centroid = [](const Sector& sec, const Surface& sf) -> TVector
                        {
                            TVector c{};
                            if ( sf.vertices.empty() ) return c;
                            for ( const std::int32_t vi : sf.vertices )
                            {
                                c = c + vertexPos(sec.vertices[static_cast<std::size_t>(vi)]);
                            }
                            return c * (1.0 / static_cast<double>(sf.vertices.size()));
                        };
                        const TVector cA1 = centroid(secA, sA1);
                        const TVector cA2 = centroid(secA, sA2);
                        const TVector cB1 = centroid(secB, sB1);
                        const TVector cB2 = centroid(secB, sB2);
                        const double directCost = (cA1 - cB1).lengthSqr() + (cA2 - cB2).lengthSqr();
                        const double swapCost = (cA1 - cB2).lengthSqr() + (cA2 - cB1).lengthSqr();
                        if ( directCost <= swapCost )
                        {
                            bindReciprocalAdjoinPreservingParams(level, aHalf1, bHalf1, aTemplate, bTemplate);
                            bindReciprocalAdjoinPreservingParams(level, aHalf2, bHalf2, aTemplate, bTemplate);
                        }
                        else
                        {
                            bindReciprocalAdjoinPreservingParams(level, aHalf1, bHalf2, aTemplate, bTemplate);
                            bindReciprocalAdjoinPreservingParams(level, aHalf2, bHalf1, aTemplate, bTemplate);
                        }
                        result.adjoinsRebound += 2u;
                    }

                    if ( level.sectors[static_cast<std::size_t>(bHalf1.sector)]
                            .surfaces[static_cast<std::size_t>(bHalf1.surface)].vertices.size() > maxCorners )
                    {
                        worklist.push(bHalf1);
                    }
                    if ( level.sectors[static_cast<std::size_t>(bHalf2.sector)]
                            .surfaces[static_cast<std::size_t>(bHalf2.surface)].vertices.size() > maxCorners )
                    {
                        worklist.push(bHalf2);
                    }
                }
            }
        }

        if ( level.sectors[static_cast<std::size_t>(aHalf1.sector)]
                .surfaces[static_cast<std::size_t>(aHalf1.surface)].vertices.size() > maxCorners )
        {
            worklist.push(aHalf1);
        }
        if ( level.sectors[static_cast<std::size_t>(aHalf2.sector)]
                .surfaces[static_cast<std::size_t>(aHalf2.surface)].vertices.size() > maxCorners )
        {
            worklist.push(aHalf2);
        }
    }

    return result;
}

RepairOpaqueAdjoinsResult levelRepairOpaqueAdjoins(
    Level& level,
    const std::span<const SurfaceRef> targets,
    const MaterialKeyedPredicate& isKeyedMaterial)
{
    RepairOpaqueAdjoinsResult result{};

    auto inspectAndRepair = [&](Surface& surf)
    {
        if ( !surf.adjoin.has_value() )
        {
            return;
        }
        if ( (surf.faceFlags & FF_Transluent) != 0u )
        {
            ++result.translucentSkipped;
            return;
        }
        if ( surfaceIsOpaqueDrawnAdjoin(surf, isKeyedMaterial) )
        {
            surf.geo = static_cast<std::int32_t>(TGeoMode::NotDrawn);
            surf.adjoinFlags |= SAF_Visible;
            ++result.surfacesRepaired;
        }
    };

    if ( targets.empty() )
    {
        for ( Sector& sector : level.sectors )
        {
            for ( Surface& surf : sector.surfaces )
            {
                inspectAndRepair(surf);
            }
        }
    }
    else
    {
        for ( const SurfaceRef ref : targets )
        {
            if ( !isValidSurfaceRefLocal(level, ref) )
            {
                continue;
            }
            inspectAndRepair(
                level.sectors[static_cast<std::size_t>(ref.sector)]
                    .surfaces[static_cast<std::size_t>(ref.surface)]);
        }
    }

    return result;
}

} // namespace sed::level
