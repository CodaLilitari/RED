#include "sed/level/sector_bevel.hpp"

#include "sed/level/cleave.hpp"
#include "sed/level/geometry.hpp"
#include "sed/level/recipes.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <numbers>
#include <optional>
#include <set>
#include <utility>
#include <vector>

namespace sed::level
{
namespace
{

constexpr std::size_t kMaxRetailCorners = 24u;

TVector posOf(const Vertex& v) noexcept
{
    return { v.x, v.y, v.z };
}

struct CornerSample
{
    TVector pos{};
    TexVertex tv{};
};

CornerSample lerpCorner(const CornerSample& a, const CornerSample& b, const double t) noexcept
{
    CornerSample out{};
    const double ct = std::clamp(t, 0.0, 1.0);
    out.pos = a.pos + (b.pos - a.pos) * ct;
    out.tv.u = static_cast<float>(static_cast<double>(a.tv.u) + (static_cast<double>(b.tv.u) - a.tv.u) * ct);
    out.tv.v = static_cast<float>(static_cast<double>(a.tv.v) + (static_cast<double>(b.tv.v) - a.tv.v) * ct);
    out.tv.color = {
        static_cast<float>(a.tv.color.r + (b.tv.color.r - a.tv.color.r) * ct),
        static_cast<float>(a.tv.color.g + (b.tv.color.g - a.tv.color.g) * ct),
        static_cast<float>(a.tv.color.b + (b.tv.color.b - a.tv.color.b) * ct),
        static_cast<float>(a.tv.color.a + (b.tv.color.a - a.tv.color.a) * ct),
    };
    return out;
}

// Clips a 3D polygon against inward half-space (x - planePt) . inwardNormal >= 0
std::vector<CornerSample> clipPoly3D(
    const std::vector<CornerSample>& poly,
    const TVector& planePt,
    const TVector& inwardNormal)
{
    std::vector<CornerSample> out{};
    const std::size_t n = poly.size();
    if ( n < 3u )
    {
        return out;
    }
    out.reserve(n + 1u);
    constexpr double kClipTol = 1e-7;
    for ( std::size_t i = 0; i < n; ++i )
    {
        const CornerSample& a = poly[i];
        const CornerSample& b = poly[(i + 1u) % n];
        const double da = (a.pos - planePt).Dot(inwardNormal);
        const double db = (b.pos - planePt).Dot(inwardNormal);
        const bool aIn = (da >= -kClipTol);
        if ( aIn )
        {
            out.push_back(a);
        }
        if ( (da < -kClipTol && db > kClipTol) || (da > kClipTol && db < -kClipTol) )
        {
            const double t = da / (da - db);
            out.push_back(lerpCorner(a, b, t));
        }
    }

    std::vector<CornerSample> cleaned{};
    cleaned.reserve(out.size());
    for ( const CornerSample& c : out )
    {
        if ( cleaned.empty() || (c.pos - cleaned.back().pos).Length() > 1e-6 )
        {
            cleaned.push_back(c);
        }
    }
    if ( cleaned.size() >= 2u && (cleaned.front().pos - cleaned.back().pos).Length() <= 1e-6 )
    {
        cleaned.pop_back();
    }
    return cleaned;
}

double polyArea3D(const std::vector<CornerSample>& poly) noexcept
{
    if ( poly.size() < 3u )
    {
        return 0.0;
    }
    double area = 0.0;
    for ( std::size_t i = 1u; i + 1u < poly.size(); ++i )
    {
        area += 0.5 * (poly[i].pos - poly[0].pos).Cross(poly[i + 1u].pos - poly[0].pos).Length();
    }
    return area;
}

std::int32_t findOrAddSectorVertex(Sector& sec, const TVector& p, const double tol = 1e-6)
{
    for ( std::size_t i = 0; i < sec.vertices.size(); ++i )
    {
        if ( (posOf(sec.vertices[i]) - p).Length() <= tol )
        {
            return static_cast<std::int32_t>(i);
        }
    }
    return sec.addVertex(p.x, p.y, p.z);
}

bool validateSectorStrict(const Sector& sec) noexcept
{
    if ( sec.vertices.size() < 4u || sec.surfaces.size() < 4u || !sectorIsConvex(sec) )
    {
        return false;
    }
    for ( const Surface& s : sec.surfaces )
    {
        if ( s.vertices.size() < 3u || s.vertices.size() > kMaxRetailCorners
            || s.texVertices.size() != s.vertices.size()
            || !surfaceIsPlanar(sec, s) || !surfaceIsConvex(sec, s) )
        {
            return false;
        }
    }
    return true;
}

// 2D convex polygon helpers for portal wall ring offsetting & partitioning
double signedArea2D(const std::vector<TVector2>& poly) noexcept
{
    if ( poly.size() < 3u )
    {
        return 0.0;
    }
    double a = 0.0;
    for ( std::size_t i = 0; i < poly.size(); ++i )
    {
        const TVector2& p = poly[i];
        const TVector2& q = poly[(i + 1u) % poly.size()];
        a += 0.5 * (p.x * q.y - q.x * p.y);
    }
    return a;
}

// Clips 2D convex polygon against half-plane (p - linePt) . inwardNormal >= 0
std::vector<TVector2> clipConvex2D(
    const std::vector<TVector2>& poly,
    const TVector2& linePt,
    const TVector2& inwardNormal)
{
    std::vector<TVector2> out{};
    const std::size_t n = poly.size();
    if ( n < 3u )
    {
        return out;
    }
    constexpr double kTol = 1e-7;
    for ( std::size_t i = 0; i < n; ++i )
    {
        const TVector2& a = poly[i];
        const TVector2& b = poly[(i + 1u) % n];
        const double da = (a - linePt).Dot(inwardNormal);
        const double db = (b - linePt).Dot(inwardNormal);
        if ( da >= -kTol )
        {
            out.push_back(a);
        }
        if ( (da < -kTol && db > kTol) || (da > kTol && db < -kTol) )
        {
            const double t = std::clamp(da / (da - db), 0.0, 1.0);
            out.push_back(a + (b - a) * t);
        }
    }
    std::vector<TVector2> cleaned{};
    for ( const TVector2& p : out )
    {
        if ( cleaned.empty() || (p - cleaned.back()).Length() > 1e-6 )
        {
            cleaned.push_back(p);
        }
    }
    if ( cleaned.size() >= 2u && (cleaned.front() - cleaned.back()).Length() <= 1e-6 )
    {
        cleaned.pop_back();
    }
    return cleaned;
}

std::vector<TVector2> stripCollinear2D(const std::vector<TVector2>& poly)
{
    if ( poly.size() <= 3u )
    {
        return poly;
    }
    std::vector<TVector2> out{};
    const std::size_t n = poly.size();
    for ( std::size_t i = 0; i < n; ++i )
    {
        const TVector2& prev = poly[(i + n - 1u) % n];
        const TVector2& curr = poly[i];
        const TVector2& next = poly[(i + 1u) % n];
        TVector2 e1 = curr - prev;
        TVector2 e2 = next - curr;
        if ( e1.Normalize() <= 1e-7 || e2.Normalize() <= 1e-7 )
        {
            continue;
        }
        if ( std::abs(e1.Cross(e2)) <= 1e-5 && e1.Dot(e2) > 0.0 )
        {
            continue;
        }
        out.push_back(curr);
    }
    return out;
}

std::vector<TVector2> convexHull2D(std::vector<TVector2> pts)
{
    std::sort(pts.begin(), pts.end(), [](const TVector2& a, const TVector2& b) {
        return (std::abs(a.x - b.x) > 1e-7) ? (a.x < b.x) : (a.y < b.y);
    });
    pts.erase(std::unique(pts.begin(), pts.end(), [](const TVector2& a, const TVector2& b) {
        return (a - b).Length() <= 1e-6;
    }), pts.end());
    if ( pts.size() < 3u )
    {
        return pts;
    }

    std::vector<TVector2> lower{};
    for ( const TVector2& p : pts )
    {
        while ( lower.size() >= 2u )
        {
            const TVector2 e1 = lower.back() - lower[lower.size() - 2u];
            const TVector2 e2 = p - lower.back();
            if ( e1.Cross(e2) <= 1e-7 )
            {
                lower.pop_back();
            }
            else
            {
                break;
            }
        }
        lower.push_back(p);
    }
    std::vector<TVector2> upper{};
    for ( auto it = pts.rbegin(); it != pts.rend(); ++it )
    {
        const TVector2& p = *it;
        while ( upper.size() >= 2u )
        {
            const TVector2 e1 = upper.back() - upper[upper.size() - 2u];
            const TVector2 e2 = p - upper.back();
            if ( e1.Cross(e2) <= 1e-7 )
            {
                upper.pop_back();
            }
            else
            {
                break;
            }
        }
        upper.push_back(p);
    }
    lower.pop_back();
    upper.pop_back();
    lower.insert(lower.end(), upper.begin(), upper.end());
    return stripCollinear2D(lower);
}

// Inserts any sector vertices lying strictly on non-adjoined face edges so the
// sector boundary has zero T-junctions after wall polygon replacement.
bool synchronizeManifoldEdges(Sector& sec, const std::set<std::size_t>& skipFaces)
{
    for ( std::size_t f = 0; f < sec.surfaces.size(); ++f )
    {
        if ( skipFaces.contains(f) )
        {
            continue;
        }
        Surface& surf = sec.surfaces[f];
        if ( surf.adjoin.has_value() || surf.vertices.size() < 3u )
        {
            continue;
        }

        std::vector<std::int32_t> newVerts{};
        std::vector<TexVertex> newTvs{};
        const std::size_t m = surf.vertices.size();
        for ( std::size_t i = 0; i < m; ++i )
        {
            const std::int32_t vA = surf.vertices[i];
            const std::int32_t vB = surf.vertices[(i + 1u) % m];
            const TexVertex tvA = (i < surf.texVertices.size()) ? surf.texVertices[i] : TexVertex{};
            const TexVertex tvB = ((i + 1u) % m < surf.texVertices.size())
                ? surf.texVertices[(i + 1u) % m]
                : TexVertex{};

            newVerts.push_back(vA);
            newTvs.push_back(tvA);

            const TVector pA = posOf(sec.vertices[static_cast<std::size_t>(vA)]);
            const TVector pB = posOf(sec.vertices[static_cast<std::size_t>(vB)]);
            const TVector seg = pB - pA;
            const double segLenSqr = seg.LengthSqr();
            if ( segLenSqr <= 1e-12 )
            {
                continue;
            }

            struct SplitItem
            {
                double t{};
                std::int32_t vIdx{};
            };
            std::vector<SplitItem> splits{};
            for ( std::size_t cand = 0; cand < sec.vertices.size(); ++cand )
            {
                const std::int32_t cIdx = static_cast<std::int32_t>(cand);
                if ( cIdx == vA || cIdx == vB )
                {
                    continue;
                }
                if ( std::find(surf.vertices.begin(), surf.vertices.end(), cIdx) != surf.vertices.end() )
                {
                    continue;
                }
                const TVector pC = posOf(sec.vertices[cand]);
                const double t = (pC - pA).Dot(seg) / segLenSqr;
                if ( t <= 1e-4 || t >= 1.0 - 1e-4 )
                {
                    continue;
                }
                const TVector proj = pA + seg * t;
                if ( (pC - proj).Length() <= 1e-5 )
                {
                    splits.push_back({ t, cIdx });
                }
            }

            std::sort(splits.begin(), splits.end(), [](const SplitItem& x, const SplitItem& y) {
                return x.t < y.t;
            });
            for ( const SplitItem& sp : splits )
            {
                const CornerSample interp = lerpCorner({ pA, tvA }, { pB, tvB }, sp.t);
                newVerts.push_back(sp.vIdx);
                newTvs.push_back(interp.tv);
            }
        }

        if ( newVerts.size() > kMaxRetailCorners )
        {
            return false;
        }
        surf.vertices = std::move(newVerts);
        surf.texVertices = std::move(newTvs);
    }
    return true;
}

// Replaces coplanar solid wall faces on `(planeOrigin, inwardNormal)` of `sec`
// with clean convex wall patches surrounding `holeCCW` + one portal surface for `holeCCW`.
std::optional<std::int32_t> partitionWallAroundConvexHole(
    const Level& level,
    Sector& sec,
    const TVector& planeOrigin,
    const TVector& inwardNormal,
    const TVector& ex,
    const TVector& ey,
    const std::vector<TVector2>& holeCCW,
    const Surface& wallTemplate)
{
    std::vector<std::size_t> coplanarWallIndices{};
    std::vector<TVector2> wallPts2D{};
    for ( std::size_t f = 0; f < sec.surfaces.size(); ++f )
    {
        const Surface& s = sec.surfaces[f];
        if ( s.adjoin.has_value() || s.vertices.size() < 3u )
        {
            continue;
        }
        TVector n = surfaceCalcNormalNewell(sec, s);
        if ( n.Dot(inwardNormal) < 0.9999 )
        {
            continue;
        }
        const TVector p0 = posOf(sec.vertices[static_cast<std::size_t>(s.vertices.front())]);
        if ( std::abs((p0 - planeOrigin).Dot(inwardNormal)) > 1e-4 )
        {
            continue;
        }
        coplanarWallIndices.push_back(f);
        for ( const std::int32_t vi : s.vertices )
        {
            const TVector d = posOf(sec.vertices[static_cast<std::size_t>(vi)]) - planeOrigin;
            wallPts2D.push_back({ d.Dot(ex), d.Dot(ey) });
        }
    }

    if ( coplanarWallIndices.empty() )
    {
        return std::nullopt;
    }

    const std::vector<TVector2> outerWall = convexHull2D(std::move(wallPts2D));
    if ( outerWall.size() < 3u || signedArea2D(outerWall) <= 1e-8 )
    {
        return std::nullopt;
    }

    // Verify holeCCW lies inside outerWall
    for ( std::size_t e = 0; e < outerWall.size(); ++e )
    {
        const TVector2& a = outerWall[e];
        const TVector2& b = outerWall[(e + 1u) % outerWall.size()];
        TVector2 edge = b - a;
        if ( edge.Normalize() <= 1e-8 )
        {
            continue;
        }
        const TVector2 inNorm{ -edge.y, edge.x }; // CCW inward normal
        for ( const TVector2& hp : holeCCW )
        {
            if ( (hp - a).Dot(inNorm) < -1e-4 )
            {
                return std::nullopt;
            }
        }
    }

    // Peel convex wall patches outside each edge of holeCCW
    std::vector<std::vector<TVector2>> wallPatches{};
    std::vector<TVector2> rem = outerWall;
    for ( std::size_t k = 0; k < holeCCW.size(); ++k )
    {
        const TVector2& hA = holeCCW[k];
        const TVector2& hB = holeCCW[(k + 1u) % holeCCW.size()];
        TVector2 hEdge = hB - hA;
        if ( hEdge.Normalize() <= 1e-8 )
        {
            continue;
        }
        const TVector2 inHole{ -hEdge.y, hEdge.x };
        const std::vector<TVector2> outsidePiece = stripCollinear2D(clipConvex2D(rem, hA, -inHole));
        if ( outsidePiece.size() >= 3u && signedArea2D(outsidePiece) > 1e-7 )
        {
            if ( outsidePiece.size() > kMaxRetailCorners )
            {
                return std::nullopt;
            }
            wallPatches.push_back(outsidePiece);
        }
        rem = clipConvex2D(rem, hA, inHole);
    }

    // Remove old coplanar wall faces (back-to-front) — first check no surviving face has adjoins broken
    // Also strip degree-1 collinear split vertices left over from old doorway cuts on solid neighbor faces
    std::set<std::int32_t> removedFaceVerts{};
    for ( const std::size_t idx : coplanarWallIndices )
    {
        for ( const std::int32_t vi : sec.surfaces[idx].vertices )
        {
            removedFaceVerts.insert(vi);
        }
    }
    for ( auto it = coplanarWallIndices.rbegin(); it != coplanarWallIndices.rend(); ++it )
    {
        sec.surfaces.erase(sec.surfaces.begin() + static_cast<std::ptrdiff_t>(*it));
    }

    // Clean leftover strictly collinear mid-edge vertices from solid neighbor faces before inserting new portal corners
    for ( Surface& nb : sec.surfaces )
    {
        if ( nb.adjoin.has_value() || nb.vertices.size() <= 3u )
        {
            continue;
        }
        bool changed = true;
        while ( changed && nb.vertices.size() > 3u )
        {
            changed = false;
            const std::size_t m = nb.vertices.size();
            for ( std::size_t i = 0; i < m; ++i )
            {
                const std::int32_t vCurr = nb.vertices[i];
                if ( !removedFaceVerts.contains(vCurr) )
                {
                    continue;
                }
                // Only drop if no other surviving surface uses vCurr
                std::size_t usage = 0;
                for ( const Surface& other : sec.surfaces )
                {
                    if ( std::find(other.vertices.begin(), other.vertices.end(), vCurr) != other.vertices.end() )
                    {
                        ++usage;
                    }
                }
                if ( usage != 1u )
                {
                    continue;
                }
                const TVector pPrev = posOf(sec.vertices[static_cast<std::size_t>(nb.vertices[(i + m - 1u) % m])]);
                const TVector pCurr = posOf(sec.vertices[static_cast<std::size_t>(vCurr)]);
                const TVector pNext = posOf(sec.vertices[static_cast<std::size_t>(nb.vertices[(i + 1u) % m])]);
                TVector d1 = pCurr - pPrev;
                TVector d2 = pNext - pCurr;
                if ( d1.Normalize() > 1e-7 && d2.Normalize() > 1e-7
                    && d1.Cross(d2).Length() <= 1e-5 && d1.Dot(d2) > 0.0 )
                {
                    nb.vertices.erase(nb.vertices.begin() + static_cast<std::ptrdiff_t>(i));
                    if ( i < nb.texVertices.size() )
                    {
                        nb.texVertices.erase(nb.texVertices.begin() + static_cast<std::ptrdiff_t>(i));
                    }
                    changed = true;
                    break;
                }
            }
        }
    }

    const TVector secCenter = sectorCalcCenter(sec);
    const double ppu = levelPixelPerUnit(level);
    const auto makeFaceFrom2D = [&](const std::vector<TVector2>& poly2d) -> Surface
    {
        Surface s = wallTemplate;
        s.adjoin.reset();
        s.nAdj = -1;
        s.surfaceFlags = SF_Collision;
        s.vertices.clear();
        s.texVertices.assign(poly2d.size(), TexVertex{});
        for ( const TVector2& q : poly2d )
        {
            const TVector p3 = planeOrigin + ex * q.x + ey * q.y;
            s.vertices.push_back(findOrAddSectorVertex(sec, p3));
        }
        s.normal = surfaceCalcNormalNewell(sec, s);
        const TVector v0 = posOf(sec.vertices[static_cast<std::size_t>(s.vertices.front())]);
        if ( s.normal.Dot(secCenter - v0) < 0.0 )
        {
            std::reverse(s.vertices.begin(), s.vertices.end());
            s.normal = surfaceCalcNormalNewell(sec, s);
        }
        surfaceCheckIfFloor(s);
        (void)surfaceApplyNewFaceUv(ppu, sec, s);
        return s;
    };

    const std::size_t firstNewFace = sec.surfaces.size();
    for ( const auto& patch : wallPatches )
    {
        sec.addSurface(makeFaceFrom2D(patch));
    }
    const std::int32_t portalSurfIdx = sec.addSurface(makeFaceFrom2D(holeCCW));

    std::set<std::size_t> skipSync{};
    skipSync.insert(static_cast<std::size_t>(portalSurfIdx));
    if ( !synchronizeManifoldEdges(sec, skipSync) )
    {
        return std::nullopt;
    }

    // Also synchronize shared edges among newly created wall patches (excluding the portal opening itself)
    for ( std::size_t f = firstNewFace; f < static_cast<std::size_t>(portalSurfIdx); ++f )
    {
        (void)surfaceApplyNewFaceUv(ppu, sec, sec.surfaces[f]);
    }
    for ( std::size_t f = 0; f < sec.surfaces.size(); ++f )
    {
        sec.surfaces[f].num = static_cast<std::int32_t>(f);
    }

    return portalSurfIdx;
}

} // namespace

SectorBevelResult levelBevelSectorEdges(
    Level& level,
    const std::span<const EdgeRef> edges,
    const double width)
{
    SectorBevelResult out{};
    if ( edges.empty() || !std::isfinite(width) || !(width > 1e-5) || width > 100.0 )
    {
        out.error = "Invalid bevel edge selection or non-positive bevel width.";
        return out;
    }

    struct PhysicalEdge
    {
        std::int32_t sector{};
        std::int32_t v0{};
        std::int32_t v1{};
        TVector p0{};
        TVector p1{};
    };

    std::map<std::int32_t, std::vector<PhysicalEdge>> perSectorEdges{};
    for ( const EdgeRef& ref : edges )
    {
        if ( ref.sector < 0 || static_cast<std::size_t>(ref.sector) >= level.sectors.size() || ref.surface < 0 )
        {
            out.error = "EdgeRef sector or surface index is out of range.";
            return out;
        }
        const Sector& sec = level.sectors[static_cast<std::size_t>(ref.sector)];
        if ( static_cast<std::size_t>(ref.surface) >= sec.surfaces.size() )
        {
            out.error = "EdgeRef surface index is out of range.";
            return out;
        }
        const Surface& surf = sec.surfaces[static_cast<std::size_t>(ref.surface)];
        if ( ref.edge < 0 || static_cast<std::size_t>(ref.edge) >= surf.vertices.size() || surf.vertices.size() < 3u )
        {
            out.error = "EdgeRef edge index is out of range.";
            return out;
        }
        const std::int32_t a = surf.vertices[static_cast<std::size_t>(ref.edge)];
        const std::int32_t b = surf.vertices[(static_cast<std::size_t>(ref.edge) + 1u) % surf.vertices.size()];
        if ( a < 0 || b < 0
            || static_cast<std::size_t>(a) >= sec.vertices.size()
            || static_cast<std::size_t>(b) >= sec.vertices.size() )
        {
            out.error = "EdgeRef references invalid sector vertex.";
            return out;
        }
        const TVector pA = posOf(sec.vertices[static_cast<std::size_t>(a)]);
        const TVector pB = posOf(sec.vertices[static_cast<std::size_t>(b)]);
        if ( (pB - pA).Length() <= 1e-6 )
        {
            continue;
        }

        auto& vec = perSectorEdges[ref.sector];
        const std::int32_t lo = std::min(a, b);
        const std::int32_t hi = std::max(a, b);
        bool dup = false;
        for ( const PhysicalEdge& existing : vec )
        {
            if ( (existing.v0 == lo && existing.v1 == hi)
                || ((existing.p0 - pA).Length() <= 1e-6 && (existing.p1 - pB).Length() <= 1e-6)
                || ((existing.p0 - pB).Length() <= 1e-6 && (existing.p1 - pA).Length() <= 1e-6) )
            {
                dup = true;
                break;
            }
        }
        if ( !dup )
        {
            vec.push_back({ ref.sector, lo, hi, pA, pB });
        }
    }

    if ( perSectorEdges.empty() )
    {
        out.error = "No non-degenerate edges found in selection.";
        return out;
    }

    Level candidate = level;
    const double ppu = levelPixelPerUnit(candidate);

    for ( const auto& [secIdx, edgeList] : perSectorEdges )
    {
        Sector& sec = candidate.sectors[static_cast<std::size_t>(secIdx)];
        if ( !sectorIsConvex(sec) )
        {
            out.error = "Source sector is not convex.";
            return out;
        }
        const TVector secCenter = sectorCalcCenter(sec);
        const TBox bbox = sectorCalcBBox(sec);
        const double bigSpan = 4.0 * TVector{ bbox.x2 - bbox.x1, bbox.y2 - bbox.y1, bbox.z2 - bbox.z1 }.Length() + 16.0;

        struct ChamferPlaneSpec
        {
            TVector inwardNormal{};
            TVector anchor{};
            TVector edgeDir{};
            Surface donorSurface{};
        };

        std::vector<ChamferPlaneSpec> chamfers{};
        chamfers.reserve(edgeList.size());

        for ( const PhysicalEdge& pe : edgeList )
        {
            std::vector<std::size_t> incident{};
            for ( std::size_t f = 0; f < sec.surfaces.size(); ++f )
            {
                const Surface& s = sec.surfaces[f];
                const std::size_t m = s.vertices.size();
                for ( std::size_t c = 0; c < m; ++c )
                {
                    const std::int32_t u = s.vertices[c];
                    const std::int32_t v = s.vertices[(c + 1u) % m];
                    const TVector pU = posOf(sec.vertices[static_cast<std::size_t>(u)]);
                    const TVector pV = posOf(sec.vertices[static_cast<std::size_t>(v)]);
                    if ( (std::min(u, v) == pe.v0 && std::max(u, v) == pe.v1)
                        || ((pU - pe.p0).Length() <= 1e-6 && (pV - pe.p1).Length() <= 1e-6)
                        || ((pU - pe.p1).Length() <= 1e-6 && (pV - pe.p0).Length() <= 1e-6) )
                    {
                        incident.push_back(f);
                        break;
                    }
                }
            }

            if ( incident.size() != 2u )
            {
                out.error = "Selected edge does not belong to exactly two sector surfaces.";
                return out;
            }
            const Surface& f1 = sec.surfaces[incident[0]];
            const Surface& f2 = sec.surfaces[incident[1]];
            if ( f1.adjoin.has_value() || f2.adjoin.has_value() )
            {
                out.error = "Solid edge bevel refuses edges belonging to adjoined portals (use levelBevelAdjoinOpenings).";
                return out;
            }

            TVector n1 = surfaceCalcNormalNewell(sec, f1);
            TVector n2 = surfaceCalcNormalNewell(sec, f2);
            if ( n1.Dot(secCenter - pe.p0) < 0.0 ) n1 = -n1;
            if ( n2.Dot(secCenter - pe.p0) < 0.0 ) n2 = -n2;

            const double cosAngle = std::clamp(n1.Dot(n2), -1.0, 1.0);
            if ( cosAngle > 1.0 - 1e-4 || cosAngle < -1.0 + 1e-4 )
            {
                out.error = "Selected edge is coplanar or degenerate and cannot be beveled.";
                return out;
            }

            // theta = pi - acos(n1 . n2) => cos((pi - theta)/2) = sqrt((1 + n1.n2)/2) = ||n1 + n2|| / 2
            const TVector sumN = n1 + n2;
            const double twoCosHalf = sumN.Length();
            if ( twoCosHalf <= 1e-5 )
            {
                out.error = "Degenerate dihedral normal sum on edge.";
                return out;
            }
            const TVector mHat = sumN * (1.0 / twoCosHalf);
            const double setback = width / twoCosHalf; // d = w / (2 * cos((pi - theta) / 2))
            const TVector planeAnchor = pe.p0 + mHat * setback;

            TVector eDir = pe.p1 - pe.p0;
            (void)eDir.Normalize();

            chamfers.push_back({ mHat, planeAnchor, eDir, f1 });
        }

        // Capture original sector half-spaces
        struct HalfSpace
        {
            TVector inwardNormal{};
            TVector anchor{};
        };
        std::vector<HalfSpace> origPlanes{};
        origPlanes.reserve(sec.surfaces.size());
        for ( const Surface& s : sec.surfaces )
        {
            TVector n = surfaceCalcNormalNewell(sec, s);
            const TVector p0 = posOf(sec.vertices[static_cast<std::size_t>(s.vertices.front())]);
            if ( n.Dot(secCenter - p0) < 0.0 ) n = -n;
            origPlanes.push_back({ n, p0 });
        }

        // Ensure no adjoined portal on `sec` has any vertex cut away by a chamfer plane
        for ( const Surface& s : sec.surfaces )
        {
            if ( !s.adjoin.has_value() )
            {
                continue;
            }
            for ( const std::int32_t vi : s.vertices )
            {
                const TVector pv = posOf(sec.vertices[static_cast<std::size_t>(vi)]);
                for ( const ChamferPlaneSpec& ch : chamfers )
                {
                    if ( (pv - ch.anchor).Dot(ch.inwardNormal) < -1e-6 )
                    {
                        out.error = "Bevel width encroaches onto an existing portal surface.";
                        return out;
                    }
                }
            }
        }

        // Clip every original surface in its own plane (preserving exact planarity & UVs!)
        std::vector<std::vector<CornerSample>> clippedOrigFaces(sec.surfaces.size());
        for ( std::size_t f = 0; f < sec.surfaces.size(); ++f )
        {
            const Surface& s = sec.surfaces[f];
            std::vector<CornerSample> poly{};
            poly.reserve(s.vertices.size());
            for ( std::size_t c = 0; c < s.vertices.size(); ++c )
            {
                const TVector pv = posOf(sec.vertices[static_cast<std::size_t>(s.vertices[c])]);
                const TexVertex tv = (c < s.texVertices.size()) ? s.texVertices[c] : TexVertex{};
                poly.push_back({ pv, tv });
            }
            for ( const ChamferPlaneSpec& ch : chamfers )
            {
                poly = clipPoly3D(poly, ch.anchor, ch.inwardNormal);
                if ( poly.size() < 3u )
                {
                    break;
                }
            }
            if ( poly.size() < 3u || polyArea3D(poly) <= 1e-7 || poly.size() > kMaxRetailCorners )
            {
                out.error = "Bevel width collapses an adjacent sector surface or exceeds 24 corners.";
                return out;
            }
            clippedOrigFaces[f] = std::move(poly);
        }

        // Construct each chamfer face by clipping a bounding quad on its plane against all other half-spaces
        std::vector<std::vector<CornerSample>> chamferPolys(chamfers.size());
        for ( std::size_t k = 0; k < chamfers.size(); ++k )
        {
            const ChamferPlaneSpec& ch = chamfers[k];
            TVector uAxis = ch.edgeDir - ch.inwardNormal * ch.edgeDir.Dot(ch.inwardNormal);
            if ( uAxis.Normalize() <= 1e-8 )
            {
                const TVector ref = (std::abs(ch.inwardNormal.z) < 0.9) ? TVector{ 0.0, 0.0, 1.0 } : TVector{ 1.0, 0.0, 0.0 };
                uAxis = ref - ch.inwardNormal * ref.Dot(ch.inwardNormal);
                (void)uAxis.Normalize();
            }
            const TVector vAxis = ch.inwardNormal.Cross(uAxis); // uAxis x vAxis = inwardNormal

            std::vector<CornerSample> cap{
                { ch.anchor - uAxis * bigSpan - vAxis * bigSpan, {} },
                { ch.anchor + uAxis * bigSpan - vAxis * bigSpan, {} },
                { ch.anchor + uAxis * bigSpan + vAxis * bigSpan, {} },
                { ch.anchor - uAxis * bigSpan + vAxis * bigSpan, {} },
            };

            for ( const HalfSpace& hs : origPlanes )
            {
                cap = clipPoly3D(cap, hs.anchor, hs.inwardNormal);
                if ( cap.size() < 3u ) break;
            }
            for ( std::size_t j = 0; j < chamfers.size() && cap.size() >= 3u; ++j )
            {
                if ( j == k ) continue;
                cap = clipPoly3D(cap, chamfers[j].anchor, chamfers[j].inwardNormal);
            }

            if ( cap.size() < 3u || polyArea3D(cap) <= 1e-7 || cap.size() > kMaxRetailCorners )
            {
                out.error = "Chamfer plane produced a collapsed or >24-corner bevel face.";
                return out;
            }

            // Align UVs cleanly along the bevel edge direction
            const bool pixelSpace = (candidate.uvCoordinateSpace == UvCoordinateSpace::TexturePixels);
            const double uvScale = pixelSpace ? ppu : (ppu / 64.0);
            const TVector originPt = cap.front().pos;
            for ( CornerSample& cs : cap )
            {
                const TVector d = cs.pos - originPt;
                cs.tv.u = static_cast<float>(d.Dot(uAxis) * uvScale);
                cs.tv.v = static_cast<float>(d.Dot(vAxis) * uvScale);
                cs.tv.color = ColorWhite;
            }
            chamferPolys[k] = std::move(cap);
        }

        // Rebuild sector vertices & surfaces preserving original surface indices 0 .. S_orig-1
        const std::vector<Surface> origSurfaceTemplates = sec.surfaces;
        sec.vertices.clear();
        sec.surfaces.clear();

        for ( std::size_t f = 0; f < origSurfaceTemplates.size(); ++f )
        {
            Surface rebuilt = origSurfaceTemplates[f];
            rebuilt.vertices.clear();
            rebuilt.texVertices.clear();
            for ( const CornerSample& cs : clippedOrigFaces[f] )
            {
                rebuilt.vertices.push_back(findOrAddSectorVertex(sec, cs.pos));
                rebuilt.texVertices.push_back(cs.tv);
            }
            rebuilt.normal = origSurfaceTemplates[f].normal;
            if ( rebuilt.normal.LengthSqr() < 0.5 )
            {
                rebuilt.normal = surfaceCalcNormalNewell(sec, rebuilt);
            }
            sec.surfaces.push_back(std::move(rebuilt));
        }

        const TVector newCenter = sectorCalcCenter(sec);
        for ( std::size_t k = 0; k < chamfers.size(); ++k )
        {
            Surface bev = chamfers[k].donorSurface;
            bev.adjoin.reset();
            bev.nAdj = -1;
            bev.surfaceFlags = SF_Collision;
            bev.vertices.clear();
            bev.texVertices.clear();
            for ( const CornerSample& cs : chamferPolys[k] )
            {
                bev.vertices.push_back(findOrAddSectorVertex(sec, cs.pos));
                bev.texVertices.push_back(cs.tv);
            }
            bev.normal = surfaceCalcNormalNewell(sec, bev);
            const TVector v0 = posOf(sec.vertices[static_cast<std::size_t>(bev.vertices.front())]);
            if ( bev.normal.Dot(newCenter - v0) < 0.0 )
            {
                std::reverse(bev.vertices.begin(), bev.vertices.end());
                std::reverse(bev.texVertices.begin(), bev.texVertices.end());
                bev.normal = surfaceCalcNormalNewell(sec, bev);
            }
            surfaceCheckIfFloor(bev);
            const std::int32_t newSurfIdx = sec.addSurface(std::move(bev));
            out.createdBevelSurfaces.push_back({ secIdx, newSurfIdx });
            ++out.edgesBeveled;
        }

        for ( std::size_t f = 0; f < sec.surfaces.size(); ++f )
        {
            sec.surfaces[f].num = static_cast<std::int32_t>(f);
        }

        if ( !validateSectorStrict(sec) )
        {
            out.error = "Chamfered sector failed strict planarity, convexity, or <=24-corner check.";
            return out;
        }
        out.modifiedSectors.push_back(secIdx);
    }

    for ( Thing& t : candidate.things )
    {
        if ( t.sector >= 0 )
        {
            const std::int32_t found = levelFindSectorForThing(candidate, t);
            if ( found >= 0 )
            {
                t.sector = found;
            }
        }
    }

    level = std::move(candidate);
    out.ok = true;
    return out;
}

SectorBevelResult levelBevelAdjoinOpenings(
    Level& level,
    const std::span<const SurfaceRef> portals,
    const double width,
    const double collarDepth)
{
    SectorBevelResult out{};
    if ( portals.empty() || !std::isfinite(width) || !(width > 1e-5) || width > 100.0
        || !std::isfinite(collarDepth) || !(collarDepth > 1e-5) || collarDepth > 100.0 )
    {
        out.error = "Invalid portal selection, bevel width, or collar depth.";
        return out;
    }

    // Deduplicate duplicate & reciprocal portal selections, capturing stable geometric keys
    struct PortalJob
    {
        std::int32_t sourceSectorId{};
        std::int32_t neighborSectorId{};
        TVector center{};
        TVector sourceInwardNormal{};
    };

    std::vector<PortalJob> jobs{};
    std::set<std::pair<std::int32_t, std::int32_t>> seenPortalPairs{};

    for ( const SurfaceRef& ref : portals )
    {
        if ( ref.sector < 0 || static_cast<std::size_t>(ref.sector) >= level.sectors.size() || ref.surface < 0 )
        {
            out.error = "Portal SurfaceRef sector index is out of range.";
            return out;
        }
        const Sector& secA = level.sectors[static_cast<std::size_t>(ref.sector)];
        if ( static_cast<std::size_t>(ref.surface) >= secA.surfaces.size() )
        {
            out.error = "Portal SurfaceRef surface index is out of range.";
            return out;
        }
        const Surface& surfA = secA.surfaces[static_cast<std::size_t>(ref.surface)];
        if ( !surfA.adjoin.has_value() )
        {
            out.error = "Selected surface is not an adjoined portal.";
            return out;
        }
        const SurfaceRef recip = *surfA.adjoin;
        if ( recip.sector < 0 || static_cast<std::size_t>(recip.sector) >= level.sectors.size()
            || recip.sector == ref.sector )
        {
            out.error = "Portal has invalid reciprocal adjoin sector.";
            return out;
        }
        const std::int32_t gA = level.getGlobalSurfaceNumber(ref.sector, ref.surface);
        const std::int32_t gB = level.getGlobalSurfaceNumber(recip.sector, recip.surface);
        const auto canonPair = std::minmax(gA, gB);
        if ( !seenPortalPairs.insert(canonPair).second )
        {
            continue;
        }

        TVector ctr{};
        if ( !surfaceCalcCenter(secA, surfA, ctr) )
        {
            out.error = "Failed to compute portal center.";
            return out;
        }
        TVector nA = surfaceCalcNormalNewell(secA, surfA);
        if ( nA.Dot(sectorCalcCenter(secA) - ctr) < 0.0 )
        {
            nA = -nA;
        }
        jobs.push_back({
            secA.id,
            level.sectors[static_cast<std::size_t>(recip.sector)].id,
            ctr,
            nA,
        });
    }

    Level candidate = level;
    const double ppu = levelPixelPerUnit(candidate);

    for ( const PortalJob& job : jobs )
    {
        // Locate current source portal by sector id + geometric center/normal
        SurfaceRef portalA{ -1, -1 };
        for ( std::size_t s = 0; s < candidate.sectors.size(); ++s )
        {
            if ( candidate.sectors[s].id != job.sourceSectorId )
            {
                continue;
            }
            const Sector& sec = candidate.sectors[s];
            for ( std::size_t f = 0; f < sec.surfaces.size(); ++f )
            {
                const Surface& surf = sec.surfaces[f];
                if ( !surf.adjoin.has_value() )
                {
                    continue;
                }
                TVector c{};
                if ( surfaceCalcCenter(sec, surf, c) && (c - job.center).Length() <= 1e-3 )
                {
                    portalA = { static_cast<std::int32_t>(s), static_cast<std::int32_t>(f) };
                    break;
                }
            }
            break;
        }

        if ( portalA.sector < 0 )
        {
            out.error = "Could not relocate target portal during multi-portal bevel.";
            return out;
        }

        Sector& secAInit = candidate.sectors[static_cast<std::size_t>(portalA.sector)];
        const Surface surfACopy = secAInit.surfaces[static_cast<std::size_t>(portalA.surface)];
        const SurfaceRef portalBInit = *surfACopy.adjoin;
        const std::int32_t secBInitIdx = portalBInit.sector;
        if ( secBInitIdx < 0 || static_cast<std::size_t>(secBInitIdx) >= candidate.sectors.size() )
        {
            out.error = "Invalid neighbor sector on portal.";
            return out;
        }

        const TVector nA = job.sourceInwardNormal;
        const TVector uIntoB = -nA; // unit direction pointing from source sectorA into neighbor sectorB
        const TVector planeOrigin = job.center;

        // Orthonormal basis (ex, ey) on portal plane such that ex x ey = uIntoB
        const TVector upRef = (std::abs(uIntoB.z) < 0.99) ? TVector{ 0.0, 0.0, 1.0 } : TVector{ 0.0, 1.0, 0.0 };
        TVector ex = upRef.Cross(uIntoB);
        if ( ex.Normalize() <= 1e-8 )
        {
            ex = { 1.0, 0.0, 0.0 };
        }
        const TVector ey = uIntoB.Cross(ex);

        // Extract simplified CCW 2D polygon of narrow portal opening
        std::vector<TVector2> narrowRaw{};
        for ( const std::int32_t vi : surfACopy.vertices )
        {
            const TVector d = posOf(secAInit.vertices[static_cast<std::size_t>(vi)]) - planeOrigin;
            narrowRaw.push_back({ d.Dot(ex), d.Dot(ey) });
        }
        if ( signedArea2D(narrowRaw) < 0.0 )
        {
            std::reverse(narrowRaw.begin(), narrowRaw.end());
        }
        const std::vector<TVector2> narrowCCW = stripCollinear2D(narrowRaw);
        const std::size_t m = narrowCCW.size();
        if ( m < 3u || m > kMaxRetailCorners )
        {
            out.error = "Portal polygon has invalid or >24 corner count.";
            return out;
        }

        // Gather all non-portal boundary planes of sectorA (floor, ceiling, side walls) to detect flush edges!
        struct Plane3
        {
            TVector n{};
            TVector p{};
        };
        std::vector<Plane3> roomABoundaryPlanes{};
        const TVector centerA = sectorCalcCenter(secAInit);
        for ( const Surface& s : secAInit.surfaces )
        {
            if ( s.vertices.size() < 3u ) continue;
            TVector sn = surfaceCalcNormalNewell(secAInit, s);
            const TVector sp = posOf(secAInit.vertices[static_cast<std::size_t>(s.vertices.front())]);
            if ( sn.Dot(centerA - sp) < 0.0 ) sn = -sn;
            if ( std::abs(sn.Dot(nA)) > 0.9999 )
            {
                continue; // skip the portal wall plane itself
            }
            roomABoundaryPlanes.push_back({ sn, sp });
        }

        // Also check neighbor sectorB boundary planes (e.g., coplanar floor/ceiling shared across portal)
        const Sector& secBRef = candidate.sectors[static_cast<std::size_t>(secBInitIdx)];
        const TVector centerB = sectorCalcCenter(secBRef);
        std::vector<Plane3> roomBBoundaryPlanes{};
        for ( const Surface& s : secBRef.surfaces )
        {
            if ( s.vertices.size() < 3u ) continue;
            TVector sn = surfaceCalcNormalNewell(secBRef, s);
            const TVector sp = posOf(secBRef.vertices[static_cast<std::size_t>(s.vertices.front())]);
            if ( sn.Dot(centerB - sp) < 0.0 ) sn = -sn;
            if ( std::abs(sn.Dot(nA)) > 0.9999 )
            {
                continue;
            }
            roomBBoundaryPlanes.push_back({ sn, sp });
        }

        // Determine per-edge outward offset: 0 when flush/coplanar with source room's floor/ceiling/wall!
        std::vector<double> edgeOffsets(m, width);
        std::size_t widenedEdges = 0;
        for ( std::size_t k = 0; k < m; ++k )
        {
            const TVector2& qA = narrowCCW[k];
            const TVector2& qB = narrowCCW[(k + 1u) % m];
            const TVector p3A = planeOrigin + ex * qA.x + ey * qA.y;
            const TVector p3B = planeOrigin + ex * qB.x + ey * qB.y;

            bool flushWithRoomA = false;
            for ( const Plane3& bp : roomABoundaryPlanes )
            {
                if ( std::abs((p3A - bp.p).Dot(bp.n)) <= 1e-4
                    && std::abs((p3B - bp.p).Dot(bp.n)) <= 1e-4 )
                {
                    flushWithRoomA = true;
                    break;
                }
            }
            if ( flushWithRoomA )
            {
                edgeOffsets[k] = 0.0;
            }
            else
            {
                ++widenedEdges;
            }
        }

        if ( widenedEdges == 0u )
        {
            out.error = "All portal edges are already flush with room boundaries; no wall margin to bevel.";
            return out;
        }

        // Construct wideCCW by intersecting the offset edge lines in exact order (preserving parallel edges!)
        std::vector<TVector2> wideCCW(m);
        for ( std::size_t k = 0; k < m; ++k )
        {
            const std::size_t kPrev = (k + m - 1u) % m;
            const TVector2 ePrev = (narrowCCW[k] - narrowCCW[kPrev]).Normalized();
            const TVector2 eCurr = (narrowCCW[(k + 1u) % m] - narrowCCW[k]).Normalized();
            // Outward 2D normal for CCW polygon edge (dx, dy) is (dy, -dx)
            const TVector2 outPrev{ ePrev.y, -ePrev.x };
            const TVector2 outCurr{ eCurr.y, -eCurr.x };

            const TVector2 pPrev = narrowCCW[k] + outPrev * edgeOffsets[kPrev];
            const TVector2 pCurr = narrowCCW[k] + outCurr * edgeOffsets[k];

            const double denom = ePrev.Cross(eCurr);
            if ( std::abs(denom) <= 1e-8 )
            {
                return SectorBevelResult{ false, 0, 0, {}, {}, {}, "Degenerate collinear corner on portal loop." };
            }
            const double t = (pCurr - pPrev).Cross(eCurr) / denom;
            wideCCW[k] = pPrev + ePrev * t;
        }

        // Verify no edge inverted or collapsed in wideCCW
        for ( std::size_t k = 0; k < m; ++k )
        {
            const TVector2 origDir = (narrowCCW[(k + 1u) % m] - narrowCCW[k]);
            const TVector2 wideDir = (wideCCW[(k + 1u) % m] - wideCCW[k]);
            if ( wideDir.Length() <= 1e-5 || origDir.Dot(wideDir) <= 0.0 )
            {
                out.error = "Bevel width collapsed a portal edge.";
                return out;
            }
        }

        // Check strict wall margin in sectorA: every widened edge must leave positive solid wall margin (> 1e-4)!
        for ( std::size_t k = 0; k < m; ++k )
        {
            const TVector p3 = planeOrigin + ex * wideCCW[k].x + ey * wideCCW[k].y;
            for ( const Plane3& bp : roomABoundaryPlanes )
            {
                const double distInward = (p3 - bp.p).Dot(bp.n);
                if ( distInward < -1e-5 )
                {
                    out.error = "Bevel width exceeds adjacent wall width in source sector.";
                    return out;
                }
            }
        }
        // Also ensure widened edges didn't hit a boundary plane with zero margin when offset > 0
        for ( std::size_t k = 0; k < m; ++k )
        {
            if ( edgeOffsets[k] <= 0.0 ) continue;
            const TVector2 midW = (wideCCW[k] + wideCCW[(k + 1u) % m]) * 0.5;
            const TVector midP3 = planeOrigin + ex * midW.x + ey * midW.y;
            for ( const Plane3& bp : roomABoundaryPlanes )
            {
                // Only check boundary planes facing against this edge's outward offset direction
                const TVector2 eDir = (narrowCCW[(k + 1u) % m] - narrowCCW[k]).Normalized();
                const TVector2 out2{ eDir.y, -eDir.x };
                const TVector out3 = ex * out2.x + ey * out2.y;
                if ( bp.n.Dot(out3) < -0.1 && (midP3 - bp.p).Dot(bp.n) <= 1e-4 )
                {
                    out.error = "Bevel width reaches or exceeds adjacent wall width.";
                    return out;
                }
            }
        }

        // Unadjoin the original portal pair before slicing neighbor sectorB and partitioning walls
        if ( !levelUnadjoinSurface(candidate, portalA) )
        {
            out.error = "Failed to unadjoin portal before beveling.";
            return out;
        }

        // Slice neighbor sectorB at depth `collarDepth` along uIntoB
        const Sector& secBBefore = candidate.sectors[static_cast<std::size_t>(secBInitIdx)];
        double maxDepthB = 0.0;
        for ( const Vertex& v : secBBefore.vertices )
        {
            maxDepthB = std::max(maxDepthB, (posOf(v) - planeOrigin).Dot(uIntoB));
        }
        if ( maxDepthB <= collarDepth + 1e-4 )
        {
            out.error = "Collar depth exceeds neighbor sector depth.";
            return out;
        }

        const TVector farPlaneOrigin = planeOrigin + uIntoB * collarDepth;
        const std::size_t countBeforeCleave = candidate.sectors.size();
        if ( !levelCleaveSector(candidate, secBInitIdx, uIntoB, farPlaneOrigin.x, farPlaneOrigin.y, farPlaneOrigin.z)
            || candidate.sectors.size() != countBeforeCleave + 1u )
        {
            out.error = "Failed to cleave neighbor sector at collar depth.";
            return out;
        }

        const std::int32_t splitIdx0 = secBInitIdx;
        const std::int32_t splitIdx1 = static_cast<std::int32_t>(candidate.sectors.size() - 1u);
        const double d0 = (sectorCalcCenter(candidate.sectors[static_cast<std::size_t>(splitIdx0)]) - planeOrigin).Dot(uIntoB);
        const std::int32_t nearSliceIdx = (d0 < collarDepth) ? splitIdx0 : splitIdx1;
        std::int32_t farRoomBIdx = (d0 < collarDepth) ? splitIdx1 : splitIdx0;
        std::int32_t curSecAIdx = portalA.sector;

        // Verify nearSlice has no unrelated adjoins other than farRoomB
        for ( const Surface& s : candidate.sectors[static_cast<std::size_t>(nearSliceIdx)].surfaces )
        {
            if ( s.adjoin.has_value() && s.adjoin->sector != farRoomBIdx )
            {
                out.error = "Neighbor sector has an obstructing side adjoin within collarDepth.";
                return out;
            }
        }

        if ( !levelDeleteSector(candidate, nearSliceIdx) )
        {
            out.error = "Failed to remove near collar slice from neighbor sector.";
            return out;
        }
        if ( curSecAIdx > nearSliceIdx ) --curSecAIdx;
        if ( farRoomBIdx > nearSliceIdx ) --farRoomBIdx;

        // Determine wall template material from adjacent solid wall in sectorA (fallback to portal material)
        Surface wallTplA = surfACopy;
        for ( const Surface& s : candidate.sectors[static_cast<std::size_t>(curSecAIdx)].surfaces )
        {
            if ( !s.adjoin.has_value() && surfaceCalcNormalNewell(candidate.sectors[static_cast<std::size_t>(curSecAIdx)], s).Dot(nA) > 0.999 )
            {
                wallTplA = s;
                break;
            }
        }

        // Partition source sectorA's wall around wideCCW
        const auto newPortalASurfOpt = partitionWallAroundConvexHole(
            candidate,
            candidate.sectors[static_cast<std::size_t>(curSecAIdx)],
            planeOrigin,
            nA,
            ex,
            ey,
            wideCCW,
            wallTplA);
        if ( !newPortalASurfOpt.has_value() )
        {
            out.error = "Failed to rebuild source sector wall around beveled opening.";
            return out;
        }
        const SurfaceRef newPortalA{ curSecAIdx, *newPortalASurfOpt };

        // Partition farRoomB's cut wall around narrowCCW (in frame (ex, -ey) or directly in (ex, ey) with inwardNormal = uIntoB!)
        Surface wallTplB = wallTplA;
        for ( const Surface& s : candidate.sectors[static_cast<std::size_t>(farRoomBIdx)].surfaces )
        {
            if ( !s.adjoin.has_value() && surfaceCalcNormalNewell(candidate.sectors[static_cast<std::size_t>(farRoomBIdx)], s).Dot(uIntoB) > 0.999 )
            {
                wallTplB = s;
                break;
            }
        }
        const auto newPortalBSurfOpt = partitionWallAroundConvexHole(
            candidate,
            candidate.sectors[static_cast<std::size_t>(farRoomBIdx)],
            farPlaneOrigin,
            uIntoB,
            ex,
            ey,
            narrowCCW,
            wallTplB);
        if ( !newPortalBSurfOpt.has_value() )
        {
            out.error = "Failed to prepare neighbor sector portal at collar depth.";
            return out;
        }
        const SurfaceRef newPortalB{ farRoomBIdx, *newPortalBSurfOpt };

        // Build convex tapered frustum collar sector between planeOrigin (wideCCW) and farPlaneOrigin (narrowCCW)
        Sector& collar = candidate.newSector();
        const std::int32_t collarIdx = static_cast<std::int32_t>(candidate.sectors.size() - 1u);
        const Sector& srcSecA = candidate.sectors[static_cast<std::size_t>(curSecAIdx)];
        collar.ambient = srcSecA.ambient;
        collar.extraLight = srcSecA.extraLight;
        collar.tint = srcSecA.tint;
        collar.colormap = srcSecA.colormap;
        collar.colormapIndex = srcSecA.colormapIndex;
        collar.layer = srcSecA.layer;

        TVector collarCenter{};
        for ( std::size_t k = 0; k < m; ++k )
        {
            const TVector pw = planeOrigin + ex * wideCCW[k].x + ey * wideCCW[k].y;
            collar.addVertex(pw.x, pw.y, pw.z);
            collarCenter = collarCenter + pw;
        }
        for ( std::size_t k = 0; k < m; ++k )
        {
            const TVector pn = farPlaneOrigin + ex * narrowCCW[k].x + ey * narrowCCW[k].y;
            collar.addVertex(pn.x, pn.y, pn.z);
            collarCenter = collarCenter + pn;
        }
        collarCenter = collarCenter * (1.0 / static_cast<double>(2u * m));

        const auto makeCollarCap = [&](const std::size_t baseOffset) -> Surface
        {
            Surface cap = wallTplA;
            cap.adjoin.reset();
            cap.nAdj = -1;
            cap.surfaceFlags = SF_Collision;
            cap.vertices.resize(m);
            cap.texVertices.assign(m, TexVertex{});
            for ( std::size_t k = 0; k < m; ++k )
            {
                cap.vertices[k] = static_cast<std::int32_t>(baseOffset + k);
            }
            cap.normal = surfaceCalcNormalNewell(collar, cap);
            const TVector v0 = posOf(collar.vertices[static_cast<std::size_t>(cap.vertices.front())]);
            if ( cap.normal.Dot(collarCenter - v0) < 0.0 )
            {
                std::reverse(cap.vertices.begin(), cap.vertices.end());
                cap.normal = surfaceCalcNormalNewell(collar, cap);
            }
            surfaceCheckIfFloor(cap);
            (void)surfaceApplyNewFaceUv(ppu, collar, cap);
            return cap;
        };

        collar.addSurface(makeCollarCap(0u)); // face 0: wide portal meeting sectorA
        collar.addSurface(makeCollarCap(m));  // face 1: narrow portal meeting farRoomB

        const bool pixelSpace = (candidate.uvCoordinateSpace == UvCoordinateSpace::TexturePixels);
        const double uvScale = pixelSpace ? ppu : (ppu / 64.0);

        for ( std::size_t k = 0; k < m; ++k )
        {
            const std::size_t kNext = (k + 1u) % m;
            Surface side = wallTplA;
            side.adjoin.reset();
            side.nAdj = -1;
            side.surfaceFlags = SF_Collision;
            side.vertices = {
                static_cast<std::int32_t>(k),
                static_cast<std::int32_t>(kNext),
                static_cast<std::int32_t>(m + kNext),
                static_cast<std::int32_t>(m + k),
            };
            side.texVertices.assign(4u, TexVertex{});
            side.normal = surfaceCalcNormalNewell(collar, side);
            const TVector v0 = posOf(collar.vertices[static_cast<std::size_t>(side.vertices.front())]);
            if ( side.normal.Dot(collarCenter - v0) < 0.0 )
            {
                std::reverse(side.vertices.begin(), side.vertices.end());
                side.normal = surfaceCalcNormalNewell(collar, side);
            }
            surfaceCheckIfFloor(side);

            // Align UVs along the bevel edge tangent
            TVector edgeTan = posOf(collar.vertices[kNext]) - posOf(collar.vertices[k]);
            (void)edgeTan.Normalize();
            TVector slopeTan = side.normal.Cross(edgeTan);
            (void)slopeTan.Normalize();
            const TVector refPt = posOf(collar.vertices[static_cast<std::size_t>(side.vertices.front())]);
            for ( std::size_t c = 0; c < 4u; ++c )
            {
                const TVector d = posOf(collar.vertices[static_cast<std::size_t>(side.vertices[c])]) - refPt;
                side.texVertices[c].u = static_cast<float>(d.Dot(edgeTan) * uvScale);
                side.texVertices[c].v = static_cast<float>(d.Dot(slopeTan) * uvScale);
                side.texVertices[c].color = ColorWhite;
            }

            const std::int32_t sideIdx = collar.addSurface(std::move(side));
            out.createdBevelSurfaces.push_back({ collarIdx, sideIdx });
        }

        for ( std::size_t f = 0; f < collar.surfaces.size(); ++f )
        {
            collar.surfaces[f].num = static_cast<std::int32_t>(f);
        }

        if ( !levelConnectSurfaces(candidate, newPortalA, { collarIdx, 0 })
            || !levelConnectSurfaces(candidate, { collarIdx, 1 }, newPortalB) )
        {
            out.error = "Failed to adjoin tapered bevel collar portals.";
            return out;
        }

        if ( !validateSectorStrict(candidate.sectors[static_cast<std::size_t>(curSecAIdx)])
            || !validateSectorStrict(candidate.sectors[static_cast<std::size_t>(farRoomBIdx)])
            || !validateSectorStrict(candidate.sectors[static_cast<std::size_t>(collarIdx)]) )
        {
            out.error = "Beveled portal geometry violated strict planarity, convexity, or <=24-corner limit.";
            return out;
        }

        out.modifiedSectors.push_back(curSecAIdx);
        out.modifiedSectors.push_back(farRoomBIdx);
        out.createdCollarSectors.push_back(collarIdx);
        ++out.portalsBeveled;
    }

    for ( Thing& t : candidate.things )
    {
        if ( t.sector >= 0 )
        {
            const std::int32_t found = levelFindSectorForThing(candidate, t);
            if ( found >= 0 )
            {
                t.sector = found;
            }
        }
    }

    level = std::move(candidate);
    out.ok = true;
    return out;
}

SectorBevelResult levelBevelAdjoinOpenings(
    Level& level,
    const std::span<const EdgeRef> portalEdges,
    const double width,
    const double collarDepth)
{
    if ( portalEdges.empty() )
    {
        SectorBevelResult out{};
        out.error = "Empty portal edge selection.";
        return out;
    }

    std::vector<SurfaceRef> portals{};
    portals.reserve(portalEdges.size());
    for ( const EdgeRef& e : portalEdges )
    {
        if ( e.sector < 0 || static_cast<std::size_t>(e.sector) >= level.sectors.size() || e.surface < 0 )
        {
            SectorBevelResult out{};
            out.error = "Portal EdgeRef sector or surface index is out of range.";
            return out;
        }
        const Sector& sec = level.sectors[static_cast<std::size_t>(e.sector)];
        if ( static_cast<std::size_t>(e.surface) >= sec.surfaces.size() )
        {
            SectorBevelResult out{};
            out.error = "Portal EdgeRef surface index is out of range.";
            return out;
        }
        const Surface& surf = sec.surfaces[static_cast<std::size_t>(e.surface)];
        if ( e.edge < 0 || static_cast<std::size_t>(e.edge) >= surf.vertices.size() )
        {
            SectorBevelResult out{};
            out.error = "Portal EdgeRef edge index is out of range.";
            return out;
        }
        portals.push_back({ e.sector, e.surface });
    }
    return levelBevelAdjoinOpenings(level, std::span<const SurfaceRef>(portals), width, collarDepth);
}

} // namespace sed::level
