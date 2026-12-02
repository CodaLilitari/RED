#include "sed/level/wall_patch_simplify.hpp"

#include "cog_reference_utils.hpp"
#include "sed/level/geometry.hpp"
#include "sed/level/recipes.hpp"

#include <algorithm>
#include <array>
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

TVector posOf(const Vertex& v) noexcept
{
    return { v.x, v.y, v.z };
}

std::size_t maxAllowedCorners(const Level& level) noexcept
{
    return (level.kind == ProjectType::IJIM) ? 64u : 24u;
}

double signedArea2D(const std::vector<TVector2>& poly) noexcept
{
    if ( poly.size() < 3u ) return 0.0;
    double a = 0.0;
    for ( std::size_t i = 0; i < poly.size(); ++i )
    {
        const TVector2& p = poly[i];
        const TVector2& q = poly[(i + 1u) % poly.size()];
        a += 0.5 * (p.x * q.y - q.x * p.y);
    }
    return a;
}

bool isStrictlyConvexCCW2D(const std::vector<TVector2>& poly) noexcept
{
    const std::size_t n = poly.size();
    if ( n < 3u || signedArea2D(poly) <= 1e-7 )
    {
        return false;
    }
    for ( std::size_t i = 0; i < n; ++i )
    {
        const TVector2 e1 = poly[(i + 1u) % n] - poly[i];
        const TVector2 e2 = poly[(i + 2u) % n] - poly[(i + 1u) % n];
        if ( e1.Length() <= 1e-6 || e2.Length() <= 1e-6 )
        {
            return false;
        }
        if ( e1.Cross(e2) <= 1e-7 )
        {
            return false;
        }
    }
    return true;
}

std::vector<TVector2> stripCollinear2D(const std::vector<TVector2>& poly)
{
    if ( poly.size() <= 3u ) return poly;
    std::vector<TVector2> out{};
    const std::size_t n = poly.size();
    for ( std::size_t i = 0; i < n; ++i )
    {
        const TVector2& prev = poly[(i + n - 1u) % n];
        const TVector2& curr = poly[i];
        const TVector2& next = poly[(i + 1u) % n];
        TVector2 e1 = curr - prev;
        TVector2 e2 = next - curr;
        if ( e1.Normalize() <= 1e-7 || e2.Normalize() <= 1e-7 ) continue;
        if ( std::abs(e1.Cross(e2)) <= 1e-5 && e1.Dot(e2) > 0.0 ) continue;
        out.push_back(curr);
    }
    return out;
}

std::vector<TVector2> clipConvex2D(
    const std::vector<TVector2>& poly,
    const TVector2& linePt,
    const TVector2& inwardNormal)
{
    std::vector<TVector2> out{};
    const std::size_t n = poly.size();
    if ( n < 3u ) return out;
    constexpr double kTol = 1e-7;
    for ( std::size_t i = 0; i < n; ++i )
    {
        const TVector2& a = poly[i];
        const TVector2& b = poly[(i + 1u) % n];
        const double da = (a - linePt).Dot(inwardNormal);
        const double db = (b - linePt).Dot(inwardNormal);
        if ( da >= -kTol ) out.push_back(a);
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

std::vector<TVector2> convexHull2D(std::vector<TVector2> pts)
{
    std::sort(pts.begin(), pts.end(), [](const TVector2& a, const TVector2& b) {
        return (std::abs(a.x - b.x) > 1e-7) ? (a.x < b.x) : (a.y < b.y);
    });
    pts.erase(std::unique(pts.begin(), pts.end(), [](const TVector2& a, const TVector2& b) {
        return (a - b).Length() <= 1e-6;
    }), pts.end());
    if ( pts.size() < 3u ) return pts;

    std::vector<TVector2> lower{};
    for ( const TVector2& p : pts )
    {
        while ( lower.size() >= 2u
            && (lower.back() - lower[lower.size() - 2u]).Cross(p - lower.back()) <= 1e-7 )
        {
            lower.pop_back();
        }
        lower.push_back(p);
    }
    std::vector<TVector2> upper{};
    for ( auto it = pts.rbegin(); it != pts.rend(); ++it )
    {
        while ( upper.size() >= 2u
            && (upper.back() - upper[upper.size() - 2u]).Cross(*it - upper.back()) <= 1e-7 )
        {
            upper.pop_back();
        }
        upper.push_back(*it);
    }
    lower.pop_back();
    upper.pop_back();
    lower.insert(lower.end(), upper.begin(), upper.end());
    return stripCollinear2D(lower);
}

// 2D -> UV affine map: u = ux*qx + uy*qy + u0, v = vx*qx + vy*qy + v0
struct AffineUvMap2D
{
    bool valid{ false };
    double ux{}, uy{}, u0{};
    double vx{}, vy{}, v0{};
    ColorF avgColor{ ColorWhite };

    [[nodiscard]] TexVertex eval(const TVector2& q) const noexcept
    {
        TexVertex tv{};
        tv.u = static_cast<float>(ux * q.x + uy * q.y + u0);
        tv.v = static_cast<float>(vx * q.x + vy * q.y + v0);
        tv.color = avgColor;
        return tv;
    }
};

AffineUvMap2D fitAffineUvMap(
    const Sector& sec,
    const Surface& surf,
    const TVector& planeOrigin,
    const TVector& ex,
    const TVector& ey) noexcept
{
    AffineUvMap2D out{};
    if ( surf.vertices.size() < 3u || surf.texVertices.size() != surf.vertices.size() )
    {
        return out;
    }

    // Pick 3 maximally non-collinear corners of `surf`
    const auto proj2 = [&](const std::size_t idx) -> TVector2
    {
        const TVector d = posOf(sec.vertices[static_cast<std::size_t>(surf.vertices[idx])]) - planeOrigin;
        return { d.Dot(ex), d.Dot(ey) };
    };

    const TVector2 p0 = proj2(0);
    double bestDet = 0.0;
    std::size_t bestI = 1;
    std::size_t bestJ = 2;
    for ( std::size_t i = 1; i < surf.vertices.size(); ++i )
    {
        const TVector2 d1 = proj2(i) - p0;
        for ( std::size_t j = i + 1; j < surf.vertices.size(); ++j )
        {
            const TVector2 d2 = proj2(j) - p0;
            const double det = std::abs(d1.Cross(d2));
            if ( det > bestDet )
            {
                bestDet = det;
                bestI = i;
                bestJ = j;
            }
        }
    }
    if ( bestDet <= 1e-9 )
    {
        return out;
    }

    const TVector2 p1 = proj2(bestI);
    const TVector2 p2 = proj2(bestJ);
    const double dx1 = p1.x - p0.x, dy1 = p1.y - p0.y;
    const double dx2 = p2.x - p0.x, dy2 = p2.y - p0.y;
    const double det = dx1 * dy2 - dy1 * dx2;

    const auto& tv0 = surf.texVertices[0];
    const auto& tv1 = surf.texVertices[bestI];
    const auto& tv2 = surf.texVertices[bestJ];

    const double du1 = static_cast<double>(tv1.u) - tv0.u;
    const double du2 = static_cast<double>(tv2.u) - tv0.u;
    out.ux = (du1 * dy2 - du2 * dy1) / det;
    out.uy = (dx1 * du2 - dx2 * du1) / det;
    out.u0 = static_cast<double>(tv0.u) - out.ux * p0.x - out.uy * p0.y;

    const double dv1 = static_cast<double>(tv1.v) - tv0.v;
    const double dv2 = static_cast<double>(tv2.v) - tv0.v;
    out.vx = (dv1 * dy2 - dv2 * dy1) / det;
    out.vy = (dx1 * dv2 - dx2 * dv1) / det;
    out.v0 = static_cast<double>(tv0.v) - out.vx * p0.x - out.vy * p0.y;

    float r = 0.0f, g = 0.0f, b = 0.0f, a = 0.0f;
    for ( const TexVertex& tv : surf.texVertices )
    {
        r += tv.color.r;
        g += tv.color.g;
        b += tv.color.b;
        a += tv.color.a;
    }
    const float inv = 1.0f / static_cast<float>(surf.texVertices.size());
    out.avgColor = { r * inv, g * inv, b * inv, a * inv };
    out.valid = true;
    return out;
}

bool surfaceMatchesAffineGroup(
    const Sector& sec,
    const Surface& refSurf,
    const AffineUvMap2D& refMap,
    const Surface& candSurf,
    const TVector& planeOrigin,
    const TVector& ex,
    const TVector& ey,
    const double uvTol) noexcept
{
    if ( refSurf.material != candSurf.material
        || refSurf.surfaceFlags != candSurf.surfaceFlags
        || refSurf.faceFlags != candSurf.faceFlags
        || refSurf.geo != candSurf.geo
        || refSurf.light != candSurf.light
        || refSurf.tex != candSurf.tex
        || std::abs(refSurf.uScale - candSurf.uScale) > 1e-5f
        || std::abs(refSurf.vScale - candSurf.vScale) > 1e-5f )
    {
        return false;
    }
    if ( !refMap.valid || candSurf.texVertices.size() != candSurf.vertices.size() )
    {
        return false;
    }

    for ( std::size_t i = 0; i < candSurf.vertices.size(); ++i )
    {
        const TVector d = posOf(sec.vertices[static_cast<std::size_t>(candSurf.vertices[i])]) - planeOrigin;
        const TexVertex pred = refMap.eval({ d.Dot(ex), d.Dot(ey) });
        const TexVertex& act = candSurf.texVertices[i];
        if ( std::abs(static_cast<double>(pred.u - act.u)) > uvTol
            || std::abs(static_cast<double>(pred.v - act.v)) > uvTol )
        {
            return false;
        }
    }
    return true;
}

std::int32_t findOrAddVertex(Sector& sec, const TVector& p, const double tol = 1e-6)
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

// Tries to build minimal 4-corner convex miter picture-frame quads between outer convex polygon W
// and single convex portal hole H (handling both interior doorway -> 4 quads and floor-flush doorway -> 3 quads!).
std::optional<std::vector<std::vector<TVector2>>> tryBuildMiterPictureFrameQuads(
    const std::vector<TVector2>& outerCCW,
    const std::vector<TVector2>& holeCCW)
{
    if ( outerCCW.size() != 4u || holeCCW.size() != 4u )
    {
        return std::nullopt;
    }

    // Match cyclic rotation of holeCCW to outerCCW minimizing total corner distance
    std::size_t bestShift = 0;
    double bestDist = std::numeric_limits<double>::infinity();
    for ( std::size_t shift = 0; shift < 4u; ++shift )
    {
        double sum = 0.0;
        for ( std::size_t k = 0; k < 4u; ++k )
        {
            sum += (outerCCW[k] - holeCCW[(k + shift) % 4u]).Length();
        }
        if ( sum < bestDist )
        {
            bestDist = sum;
            bestShift = shift;
        }
    }

    std::array<TVector2, 4> H{};
    for ( std::size_t k = 0; k < 4u; ++k )
    {
        H[k] = holeCCW[(k + bestShift) % 4u];
    }

    std::vector<std::vector<TVector2>> quads{};
    double sumArea = 0.0;
    for ( std::size_t k = 0; k < 4u; ++k )
    {
        const std::size_t kNext = (k + 1u) % 4u;
        const TVector2& wA = outerCCW[k];
        const TVector2& wB = outerCCW[kNext];
        const TVector2& hA = H[k];
        const TVector2& hB = H[kNext];

        // Check if hole edge hA->hB is collinearly flush on outer edge wA->wB
        const TVector2 outerEdge = wB - wA;
        const double outerLen = outerEdge.Length();
        if ( outerLen > 1e-6 )
        {
            const double dA = std::abs((hA - wA).Cross(outerEdge)) / outerLen;
            const double dB = std::abs((hB - wA).Cross(outerEdge)) / outerLen;
            if ( dA <= 1e-5 && dB <= 1e-5 )
            {
                continue; // Flush boundary edge (zero solid strip on this side!)
            }
        }

        std::vector<TVector2> quad{ wA, wB, hB, hA };
        if ( !isStrictlyConvexCCW2D(quad) )
        {
            return std::nullopt;
        }
        sumArea += signedArea2D(quad);
        quads.push_back(std::move(quad));
    }

    const double expectedArea = signedArea2D(outerCCW) - signedArea2D(holeCCW);
    if ( quads.empty() || std::abs(sumArea - expectedArea) > 1e-4 )
    {
        return std::nullopt;
    }
    return quads;
}

// Synchronizes shared non-portal edges on `sec` and removes orphaned vertices
bool finalizeSimplifiedSectorTopology(Sector& sec, const std::size_t maxCorners)
{
    // First drop degree-2 strictly collinear vertices that are ONLY used by 1 solid face
    // (left over along floor/ceiling edges when fragmented wall triangles were replaced by clean outer quads!)
    bool stripped = true;
    while ( stripped )
    {
        stripped = false;
        std::vector<std::size_t> usage(sec.vertices.size(), 0u);
        for ( const Surface& s : sec.surfaces )
        {
            for ( const std::int32_t vi : s.vertices )
            {
                if ( vi >= 0 && static_cast<std::size_t>(vi) < usage.size() )
                {
                    ++usage[static_cast<std::size_t>(vi)];
                }
            }
        }

        for ( Surface& s : sec.surfaces )
        {
            if ( s.adjoin.has_value() || s.vertices.size() <= 3u ) continue;
            const std::size_t m = s.vertices.size();
            for ( std::size_t i = 0; i < m; ++i )
            {
                const std::int32_t vCurr = s.vertices[i];
                if ( usage[static_cast<std::size_t>(vCurr)] != 1u ) continue;
                const TVector pPrev = posOf(sec.vertices[static_cast<std::size_t>(s.vertices[(i + m - 1u) % m])]);
                const TVector pCurr = posOf(sec.vertices[static_cast<std::size_t>(vCurr)]);
                const TVector pNext = posOf(sec.vertices[static_cast<std::size_t>(s.vertices[(i + 1u) % m])]);
                TVector d1 = pCurr - pPrev;
                TVector d2 = pNext - pCurr;
                if ( d1.Normalize() > 1e-7 && d2.Normalize() > 1e-7
                    && d1.Cross(d2).Length() <= 1e-5 && d1.Dot(d2) > 0.0 )
                {
                    s.vertices.erase(s.vertices.begin() + static_cast<std::ptrdiff_t>(i));
                    if ( i < s.texVertices.size() )
                    {
                        s.texVertices.erase(s.texVertices.begin() + static_cast<std::ptrdiff_t>(i));
                    }
                    stripped = true;
                    break;
                }
            }
            if ( stripped ) break;
        }
    }

    // Compact unreferenced sector vertices
    std::vector<std::int32_t> remap(sec.vertices.size(), -1);
    std::vector<Vertex> keptVerts{};
    for ( const Surface& s : sec.surfaces )
    {
        for ( const std::int32_t vi : s.vertices )
        {
            if ( vi < 0 || static_cast<std::size_t>(vi) >= sec.vertices.size() ) return false;
            if ( remap[static_cast<std::size_t>(vi)] < 0 )
            {
                remap[static_cast<std::size_t>(vi)] = static_cast<std::int32_t>(keptVerts.size());
                keptVerts.push_back(sec.vertices[static_cast<std::size_t>(vi)]);
            }
        }
    }
    sec.vertices = std::move(keptVerts);
    for ( Surface& s : sec.surfaces )
    {
        for ( std::int32_t& vi : s.vertices )
        {
            vi = remap[static_cast<std::size_t>(vi)];
        }
    }

    // Insert any shared active vertex lying strictly along a non-adjoined surface edge (excluding 4-quad miter edges)
    for ( Surface& s : sec.surfaces )
    {
        if ( s.adjoin.has_value() ) continue;
        std::vector<std::int32_t> nextV{};
        std::vector<TexVertex> nextTv{};
        const std::size_t m = s.vertices.size();
        for ( std::size_t i = 0; i < m; ++i )
        {
            const std::int32_t vA = s.vertices[i];
            const std::int32_t vB = s.vertices[(i + 1u) % m];
            const TexVertex tvA = (i < s.texVertices.size()) ? s.texVertices[i] : TexVertex{};
            const TexVertex tvB = ((i + 1u) % m < s.texVertices.size()) ? s.texVertices[(i + 1u) % m] : TexVertex{};
            nextV.push_back(vA);
            nextTv.push_back(tvA);

            const TVector pA = posOf(sec.vertices[static_cast<std::size_t>(vA)]);
            const TVector pB = posOf(sec.vertices[static_cast<std::size_t>(vB)]);
            const TVector seg = pB - pA;
            const double len2 = seg.LengthSqr();
            if ( len2 <= 1e-12 ) continue;

            struct MidSplit
            {
                double t{};
                std::int32_t vi{};
            };
            std::vector<MidSplit> mids{};
            for ( std::size_t cand = 0; cand < sec.vertices.size(); ++cand )
            {
                const std::int32_t cIdx = static_cast<std::int32_t>(cand);
                if ( cIdx == vA || cIdx == vB ) continue;
                if ( std::find(s.vertices.begin(), s.vertices.end(), cIdx) != s.vertices.end() ) continue;
                const TVector pC = posOf(sec.vertices[cand]);
                const double t = (pC - pA).Dot(seg) / len2;
                if ( t <= 1e-4 || t >= 1.0 - 1e-4 ) continue;
                if ( (pC - (pA + seg * t)).Length() <= 1e-5 )
                {
                    mids.push_back({ t, cIdx });
                }
            }
            std::sort(mids.begin(), mids.end(), [](const MidSplit& a, const MidSplit& b) { return a.t < b.t; });
            for ( const MidSplit& ms : mids )
            {
                nextV.push_back(ms.vi);
                TexVertex tvM{};
                tvM.u = static_cast<float>(tvA.u + (tvB.u - tvA.u) * ms.t);
                tvM.v = static_cast<float>(tvA.v + (tvB.v - tvA.v) * ms.t);
                tvM.color = tvA.color;
                nextTv.push_back(tvM);
            }
        }
        if ( nextV.size() > maxCorners )
        {
            return false;
        }
        s.vertices = std::move(nextV);
        s.texVertices = std::move(nextTv);
    }

    for ( std::size_t f = 0; f < sec.surfaces.size(); ++f )
    {
        sec.surfaces[f].num = static_cast<std::int32_t>(f);
        sec.surfaces[f].normal = surfaceCalcNormalNewell(sec, sec.surfaces[f]);
        if ( sec.surfaces[f].vertices.size() < 3u
            || sec.surfaces[f].vertices.size() > maxCorners
            || !surfaceIsPlanar(sec, sec.surfaces[f])
            || !surfaceIsConvex(sec, sec.surfaces[f]) )
        {
            return false;
        }
    }
    return sectorIsConvex(sec);
}

} // namespace

WallPatchSimplifyResult levelSimplifyCoplanarWallPatches(
    Level& level,
    const std::span<const std::int32_t> sectors,
    const WallPatchSimplifyOptions& options)
{
    WallPatchSimplifyResult out{};
    if ( !std::isfinite(options.normalAngleToleranceDeg) || options.normalAngleToleranceDeg < 0.0
        || options.normalAngleToleranceDeg >= 45.0
        || !std::isfinite(options.planeDistanceTolerance) || options.planeDistanceTolerance < 0.0
        || !std::isfinite(options.uvAffineTolerance) || options.uvAffineTolerance < 0.0 )
    {
        out.error = "Invalid coplanar wall simplification tolerances.";
        return out;
    }

    std::vector<std::int32_t> targetSectors{};
    if ( sectors.empty() )
    {
        targetSectors.resize(level.sectors.size());
        for ( std::size_t i = 0; i < level.sectors.size(); ++i )
        {
            targetSectors[i] = static_cast<std::int32_t>(i);
        }
    }
    else
    {
        std::set<std::int32_t> seen{};
        for ( const std::int32_t sIdx : sectors )
        {
            if ( sIdx < 0 || static_cast<std::size_t>(sIdx) >= level.sectors.size() )
            {
                out.error = "Target sector index is out of range.";
                return out;
            }
            if ( seen.insert(sIdx).second )
            {
                targetSectors.push_back(sIdx);
            }
        }
    }

    // Capture all PlacedCog sector & surface references with geometric fallback anchors BEFORE editing
    struct SemanticCogSurfaceBind
    {
        std::size_t cogIndex{};
        std::size_t valueIndex{};
        SurfaceRef origRef{};
        std::int32_t origGlobal{};
        TVector origCenter{};
        TVector origNormal{};
    };
    std::vector<SemanticCogSurfaceBind> capturedSurfBinds{};
    std::set<SurfaceRef, decltype([](const SurfaceRef& a, const SurfaceRef& b) {
        return (a.sector != b.sector) ? (a.sector < b.sector) : (a.surface < b.surface);
    })> cogBoundSurfaceSet{};

    for ( const detail::CapturedCogReference& ref : detail::captureCogReferences(level) )
    {
        if ( ref.type == CogType::surface )
        {
            const Sector& sec = level.sectors[static_cast<std::size_t>(ref.surface.sector)];
            const Surface& surf = sec.surfaces[static_cast<std::size_t>(ref.surface.surface)];
            TVector ctr{};
            (void)surfaceCalcCenter(sec, surf, ctr);
            const TVector nrm = surfaceCalcNormalNewell(sec, surf);
            capturedSurfBinds.push_back({
                ref.cogIndex,
                ref.valueIndex,
                ref.surface,
                level.getGlobalSurfaceNumber(ref.surface.sector, ref.surface.surface),
                ctr,
                nrm,
            });
            cogBoundSurfaceSet.insert(ref.surface);
        }
    }

    Level candidate = level;
    const double cosTol = std::cos(options.normalAngleToleranceDeg * std::numbers::pi / 180.0);
    const std::size_t maxCorners = maxAllowedCorners(candidate);

    // Map `(secIdx, oldSurfIdx) -> newSurfIdx` (-1 when merged into a rebuilt plane group)
    std::map<std::pair<std::int32_t, std::int32_t>, std::int32_t> directSurfaceRemap{};
    for ( std::size_t s = 0; s < candidate.sectors.size(); ++s )
    {
        for ( std::size_t f = 0; f < candidate.sectors[s].surfaces.size(); ++f )
        {
            directSurfaceRemap[{ static_cast<std::int32_t>(s), static_cast<std::int32_t>(f) }] =
                static_cast<std::int32_t>(f);
        }
    }

    for ( const std::int32_t secIdx : targetSectors )
    {
        Sector& sec = candidate.sectors[static_cast<std::size_t>(secIdx)];
        out.surfacesBefore += sec.surfaces.size();
        ++out.sectorsProcessed;

        const TVector secCenter = sectorCalcCenter(sec);

        // Group faces of `sec` by supporting plane `(inwardNormal, planeAnchor)`
        struct PlaneGroup
        {
            TVector inwardNormal{};
            TVector anchor{};
            std::vector<std::size_t> preservedFaces{};
            std::vector<std::size_t> simplifiableFaces{};
        };
        std::vector<PlaneGroup> groups{};

        for ( std::size_t f = 0; f < sec.surfaces.size(); ++f )
        {
            const Surface& surf = sec.surfaces[f];
            if ( surf.vertices.size() < 3u ) continue;
            TVector n = surfaceCalcNormalNewell(sec, surf);
            const TVector p0 = posOf(sec.vertices[static_cast<std::size_t>(surf.vertices.front())]);
            if ( n.Dot(secCenter - p0) < 0.0 ) n = -n;

            std::size_t gMatch = groups.size();
            for ( std::size_t g = 0; g < groups.size(); ++g )
            {
                if ( groups[g].inwardNormal.Dot(n) >= cosTol
                    && std::abs((p0 - groups[g].anchor).Dot(groups[g].inwardNormal)) <= options.planeDistanceTolerance )
                {
                    gMatch = g;
                    break;
                }
            }
            if ( gMatch == groups.size() )
            {
                groups.push_back({ n, p0, {}, {} });
            }

            const SurfaceRef sRef{ secIdx, static_cast<std::int32_t>(f) };
            const bool preserve = surf.adjoin.has_value()
                || (options.isolateCogBoundSolidSurfaces && cogBoundSurfaceSet.contains(sRef));
            if ( preserve )
            {
                groups[gMatch].preservedFaces.push_back(f);
            }
            else
            {
                groups[gMatch].simplifiableFaces.push_back(f);
            }
        }

        bool sectorChanged = false;
        std::vector<bool> oldFaceReplaced(sec.surfaces.size(), false);
        std::vector<Surface> appendedSimplifiedFaces{};

        for ( const PlaneGroup& pg : groups )
        {
            if ( pg.simplifiableFaces.size() <= 1u )
            {
                continue;
            }

            // Build 2D basis `(ex, ey)` on `pg` such that `ex x ey = pg.inwardNormal`
            const TVector upRef = (std::abs(pg.inwardNormal.z) < 0.99)
                ? TVector{ 0.0, 0.0, 1.0 }
                : TVector{ 0.0, 1.0, 0.0 };
            TVector ex = upRef.Cross(pg.inwardNormal);
            if ( ex.Normalize() <= 1e-8 )
            {
                ex = { 1.0, 0.0, 0.0 };
            }
            const TVector ey = pg.inwardNormal.Cross(ex);

            // Partition `pg.simplifiableFaces` into compatible `(material, flags, affineUV)` sub-classes
            const Surface& firstSolid = sec.surfaces[pg.simplifiableFaces.front()];
            const AffineUvMap2D refMap = fitAffineUvMap(sec, firstSolid, pg.anchor, ex, ey);
            bool singleUniformClass = refMap.valid;
            for ( std::size_t idx = 1u; singleUniformClass && idx < pg.simplifiableFaces.size(); ++idx )
            {
                if ( !surfaceMatchesAffineGroup(
                         sec, firstSolid, refMap, sec.surfaces[pg.simplifiableFaces[idx]],
                         pg.anchor, ex, ey, options.uvAffineTolerance) )
                {
                    singleUniformClass = false;
                }
            }

            // Fast exact decomposition when all solid shards share 1 material/UV mapping and <= 1 portal!
            if ( singleUniformClass && pg.preservedFaces.size() <= 1u )
            {
                std::vector<TVector2> allPts{};
                double totalOrigArea = 0.0;
                const auto projFaceCCW = [&](const Surface& s) -> std::vector<TVector2>
                {
                    std::vector<TVector2> pts{};
                    pts.reserve(s.vertices.size());
                    for ( const std::int32_t vi : s.vertices )
                    {
                        const TVector d = posOf(sec.vertices[static_cast<std::size_t>(vi)]) - pg.anchor;
                        pts.push_back({ d.Dot(ex), d.Dot(ey) });
                    }
                    if ( signedArea2D(pts) < 0.0 )
                    {
                        std::reverse(pts.begin(), pts.end());
                    }
                    return pts;
                };

                for ( const std::size_t fIdx : pg.simplifiableFaces )
                {
                    const auto pts = projFaceCCW(sec.surfaces[fIdx]);
                    totalOrigArea += signedArea2D(pts);
                    allPts.insert(allPts.end(), pts.begin(), pts.end());
                }
                std::vector<TVector2> holeCCW{};
                if ( pg.preservedFaces.size() == 1u )
                {
                    const auto hRaw = projFaceCCW(sec.surfaces[pg.preservedFaces.front()]);
                    totalOrigArea += signedArea2D(hRaw);
                    allPts.insert(allPts.end(), hRaw.begin(), hRaw.end());
                    holeCCW = stripCollinear2D(hRaw);
                }

                const std::vector<TVector2> outerWall = convexHull2D(std::move(allPts));
                if ( outerWall.size() >= 3u
                    && outerWall.size() <= maxCorners
                    && std::abs(signedArea2D(outerWall) - totalOrigArea) <= 1e-3 )
                {
                    std::vector<std::vector<TVector2>> newPolys2D{};
                    bool decomposed = false;

                    if ( pg.preservedFaces.empty() )
                    {
                        newPolys2D.push_back(outerWall);
                        decomposed = true;
                    }
                    else if ( holeCCW.size() >= 3u )
                    {
                        if ( auto miterOpt = tryBuildMiterPictureFrameQuads(outerWall, holeCCW) )
                        {
                            newPolys2D = std::move(*miterOpt);
                            decomposed = true;
                        }
                        else
                        {
                            // General convex-hole peeling around arbitrary M-gon doorway
                            std::vector<TVector2> rem = outerWall;
                            bool peelOk = true;
                            for ( std::size_t k = 0; k < holeCCW.size(); ++k )
                            {
                                const TVector2& hA = holeCCW[k];
                                const TVector2& hB = holeCCW[(k + 1u) % holeCCW.size()];
                                TVector2 hEdge = hB - hA;
                                if ( hEdge.Normalize() <= 1e-8 ) continue;
                                const TVector2 inHole{ -hEdge.y, hEdge.x };
                                const auto outPiece = stripCollinear2D(clipConvex2D(rem, hA, -inHole));
                                if ( outPiece.size() >= 3u && signedArea2D(outPiece) > 1e-7 )
                                {
                                    if ( outPiece.size() > maxCorners )
                                    {
                                        peelOk = false;
                                        break;
                                    }
                                    newPolys2D.push_back(outPiece);
                                }
                                rem = clipConvex2D(rem, hA, inHole);
                            }
                            decomposed = peelOk && !newPolys2D.empty();
                        }
                    }

                    if ( decomposed && newPolys2D.size() < pg.simplifiableFaces.size() )
                    {
                        for ( const std::size_t oldIdx : pg.simplifiableFaces )
                        {
                            oldFaceReplaced[oldIdx] = true;
                        }
                        for ( const auto& poly2d : newPolys2D )
                        {
                            Surface ns = firstSolid;
                            ns.adjoin.reset();
                            ns.nAdj = -1;
                            ns.vertices.clear();
                            ns.texVertices.clear();
                            for ( const TVector2& q : poly2d )
                            {
                                const TVector p3 = pg.anchor + ex * q.x + ey * q.y;
                                ns.vertices.push_back(findOrAddVertex(sec, p3));
                                ns.texVertices.push_back(refMap.eval(q));
                            }
                            ns.normal = surfaceCalcNormalNewell(sec, ns);
                            const TVector v0 = posOf(sec.vertices[static_cast<std::size_t>(ns.vertices.front())]);
                            if ( ns.normal.Dot(secCenter - v0) < 0.0 )
                            {
                                std::reverse(ns.vertices.begin(), ns.vertices.end());
                                std::reverse(ns.texVertices.begin(), ns.texVertices.end());
                                ns.normal = surfaceCalcNormalNewell(sec, ns);
                            }
                            appendedSimplifiedFaces.push_back(std::move(ns));
                        }
                        sectorChanged = true;
                        ++out.wallPlanesSimplified;
                        continue;
                    }
                }
            }

            // General multi-material / UV-seam / multi-portal pairwise fixed-point simplifier
            // Partition `pg.simplifiableFaces` into compatible affine-UV sub-buckets and merge convex pairs
            std::vector<Surface> working{};
            std::vector<AffineUvMap2D> workingMaps{};
            for ( const std::size_t fIdx : pg.simplifiableFaces )
            {
                working.push_back(sec.surfaces[fIdx]);
                workingMaps.push_back(fitAffineUvMap(sec, sec.surfaces[fIdx], pg.anchor, ex, ey));
            }

            // Insert shared collinear vertices across `working` so geometrically touching edges share exact vertex IDs
            for ( Surface& ws : working )
            {
                std::vector<std::int32_t> nv{};
                std::vector<TexVertex> ntv{};
                const std::size_t m = ws.vertices.size();
                for ( std::size_t c = 0; c < m; ++c )
                {
                    const std::int32_t vA = ws.vertices[c];
                    const std::int32_t vB = ws.vertices[(c + 1u) % m];
                    const TexVertex tvA = ws.texVertices[c];
                    const TexVertex tvB = ws.texVertices[(c + 1u) % m];
                    nv.push_back(vA);
                    ntv.push_back(tvA);

                    const TVector pA = posOf(sec.vertices[static_cast<std::size_t>(vA)]);
                    const TVector pB = posOf(sec.vertices[static_cast<std::size_t>(vB)]);
                    const TVector seg = pB - pA;
                    const double len2 = seg.LengthSqr();
                    if ( len2 <= 1e-12 ) continue;

                    struct SplitPt { double t{}; std::int32_t vi{}; };
                    std::vector<SplitPt> splits{};
                    for ( std::size_t cand = 0; cand < sec.vertices.size(); ++cand )
                    {
                        const std::int32_t ci = static_cast<std::int32_t>(cand);
                        if ( ci == vA || ci == vB ) continue;
                        if ( std::find(ws.vertices.begin(), ws.vertices.end(), ci) != ws.vertices.end() ) continue;
                        const TVector pC = posOf(sec.vertices[cand]);
                        const double t = (pC - pA).Dot(seg) / len2;
                        if ( t > 1e-4 && t < 1.0 - 1e-4 && (pC - (pA + seg * t)).Length() <= 1e-5 )
                        {
                            splits.push_back({ t, ci });
                        }
                    }
                    std::sort(splits.begin(), splits.end(), [](const SplitPt& a, const SplitPt& b) { return a.t < b.t; });
                    for ( const SplitPt& sp : splits )
                    {
                        nv.push_back(sp.vi);
                        TexVertex tvM{};
                        tvM.u = static_cast<float>(tvA.u + (tvB.u - tvA.u) * sp.t);
                        tvM.v = static_cast<float>(tvA.v + (tvB.v - tvA.v) * sp.t);
                        tvM.color = tvA.color;
                        ntv.push_back(tvM);
                    }
                }
                ws.vertices = std::move(nv);
                ws.texVertices = std::move(ntv);
            }

            bool mergedAny = false;
            bool stepMerged = true;
            while ( stepMerged )
            {
                stepMerged = false;
                for ( std::size_t a = 0; a < working.size() && !stepMerged; ++a )
                {
                    for ( std::size_t b = a + 1u; b < working.size() && !stepMerged; ++b )
                    {
                        if ( !surfaceMatchesAffineGroup(
                                 sec, working[a], workingMaps[a], working[b],
                                 pg.anchor, ex, ey, options.uvAffineTolerance) )
                        {
                            continue;
                        }
                        const auto& va = working[a].vertices;
                        const auto& vb = working[b].vertices;
                        // Find shared opposite directed edge (u -> v in A, v -> u in B)
                        std::optional<std::pair<std::size_t, std::size_t>> hit{};
                        for ( std::size_t ea = 0; ea < va.size() && !hit; ++ea )
                        {
                            const std::int32_t u = va[ea];
                            const std::int32_t v = va[(ea + 1u) % va.size()];
                            for ( std::size_t eb = 0; eb < vb.size(); ++eb )
                            {
                                if ( vb[eb] == v && vb[(eb + 1u) % vb.size()] == u )
                                {
                                    hit = { ea, eb };
                                    break;
                                }
                            }
                        }
                        if ( !hit.has_value() ) continue;

                        std::vector<std::int32_t> mv{};
                        for ( std::size_t k = 1u; k < va.size(); ++k )
                        {
                            mv.push_back(va[(hit->first + k) % va.size()]);
                        }
                        for ( std::size_t k = 1u; k < vb.size(); ++k )
                        {
                            mv.push_back(vb[(hit->second + k) % vb.size()]);
                        }

                        // Project to 2D, strip strictly collinear internal corner duplicates, and verify strict convexity
                        std::vector<TVector2> m2d{};
                        for ( const std::int32_t vi : mv )
                        {
                            const TVector d = posOf(sec.vertices[static_cast<std::size_t>(vi)]) - pg.anchor;
                            m2d.push_back({ d.Dot(ex), d.Dot(ey) });
                        }
                        if ( signedArea2D(m2d) < 0.0 )
                        {
                            std::reverse(m2d.begin(), m2d.end());
                        }
                        m2d = stripCollinear2D(m2d);
                        if ( m2d.size() < 3u || m2d.size() > maxCorners || !isStrictlyConvexCCW2D(m2d) )
                        {
                            continue;
                        }

                        Surface comb = working[a];
                        comb.vertices.clear();
                        comb.texVertices.clear();
                        for ( const TVector2& q : m2d )
                        {
                            const TVector p3 = pg.anchor + ex * q.x + ey * q.y;
                            comb.vertices.push_back(findOrAddVertex(sec, p3));
                            comb.texVertices.push_back(workingMaps[a].eval(q));
                        }
                        comb.normal = surfaceCalcNormalNewell(sec, comb);
                        const TVector v0 = posOf(sec.vertices[static_cast<std::size_t>(comb.vertices.front())]);
                        if ( comb.normal.Dot(secCenter - v0) < 0.0 )
                        {
                            std::reverse(comb.vertices.begin(), comb.vertices.end());
                            std::reverse(comb.texVertices.begin(), comb.texVertices.end());
                            comb.normal = surfaceCalcNormalNewell(sec, comb);
                        }

                        working[a] = std::move(comb);
                        working.erase(working.begin() + static_cast<std::ptrdiff_t>(b));
                        workingMaps.erase(workingMaps.begin() + static_cast<std::ptrdiff_t>(b));
                        stepMerged = true;
                        mergedAny = true;
                    }
                }
            }

            if ( mergedAny )
            {
                for ( const std::size_t oldIdx : pg.simplifiableFaces )
                {
                    oldFaceReplaced[oldIdx] = true;
                }
                for ( Surface& ws : working )
                {
                    appendedSimplifiedFaces.push_back(std::move(ws));
                }
                sectorChanged = true;
                ++out.wallPlanesSimplified;
            }
        }

        if ( sectorChanged )
        {
            std::vector<Surface> rebuiltSurfaces{};
            rebuiltSurfaces.reserve(sec.surfaces.size());
            for ( std::size_t f = 0; f < sec.surfaces.size(); ++f )
            {
                if ( oldFaceReplaced[f] )
                {
                    directSurfaceRemap[{ secIdx, static_cast<std::int32_t>(f) }] = -1;
                }
                else
                {
                    const std::int32_t newSurfIdx = static_cast<std::int32_t>(rebuiltSurfaces.size());
                    directSurfaceRemap[{ secIdx, static_cast<std::int32_t>(f) }] = newSurfIdx;
                    rebuiltSurfaces.push_back(std::move(sec.surfaces[f]));
                }
            }
            for ( Surface& app : appendedSimplifiedFaces )
            {
                rebuiltSurfaces.push_back(std::move(app));
            }
            sec.surfaces = std::move(rebuiltSurfaces);

            // Update reciprocal adjoin surface indices pointing INTO `secIdx`!
            for ( std::size_t f = 0; f < sec.surfaces.size(); ++f )
            {
                if ( sec.surfaces[f].adjoin.has_value() )
                {
                    const SurfaceRef partner = *sec.surfaces[f].adjoin;
                    if ( partner.sector >= 0
                        && static_cast<std::size_t>(partner.sector) < candidate.sectors.size()
                        && partner.surface >= 0
                        && static_cast<std::size_t>(partner.surface)
                            < candidate.sectors[static_cast<std::size_t>(partner.sector)].surfaces.size() )
                    {
                        candidate.sectors[static_cast<std::size_t>(partner.sector)]
                            .surfaces[static_cast<std::size_t>(partner.surface)]
                            .adjoin = SurfaceRef{ secIdx, static_cast<std::int32_t>(f) };
                    }
                }
            }

            if ( !finalizeSimplifiedSectorTopology(sec, maxCorners) )
            {
                out.error = "Simplified sector failed strict convexity, planarity, or <=24-corner validation.";
                return out;
            }
        }

        out.surfacesAfter += sec.surfaces.size();
    }

    // Remap all PlacedCog surface bindings cleanly!
    for ( const SemanticCogSurfaceBind& bind : capturedSurfBinds )
    {
        std::int32_t newSurfIdx = -1;
        const auto it = directSurfaceRemap.find({ bind.origRef.sector, bind.origRef.surface });
        if ( it != directSurfaceRemap.end() && it->second >= 0 )
        {
            newSurfIdx = it->second;
        }
        else
        {
            // Face was merged into a simplified wall polygon on `bind.origRef.sector`:
            // locate the unique simplified polygon on that plane containing `bind.origCenter`!
            const Sector& sec = candidate.sectors[static_cast<std::size_t>(bind.origRef.sector)];
            double bestDist = std::numeric_limits<double>::infinity();
            for ( std::size_t f = 0; f < sec.surfaces.size(); ++f )
            {
                const Surface& s = sec.surfaces[f];
                if ( s.adjoin.has_value() || s.normal.Dot(bind.origNormal) < cosTol ) continue;
                if ( surfaceIsPointOn(sec, s, bind.origCenter.x, bind.origCenter.y, bind.origCenter.z) )
                {
                    newSurfIdx = static_cast<std::int32_t>(f);
                    break;
                }
                TVector c{};
                if ( surfaceCalcCenter(sec, s, c) )
                {
                    const double d = (c - bind.origCenter).Length();
                    if ( d < bestDist )
                    {
                        bestDist = d;
                        newSurfIdx = static_cast<std::int32_t>(f);
                    }
                }
            }
        }

        if ( newSurfIdx < 0 )
        {
            out.error = "Failed to remap PlacedCog surface binding onto simplified wall geometry.";
            return out;
        }

        const std::int32_t newGlobal = candidate.getGlobalSurfaceNumber(bind.origRef.sector, newSurfIdx);
        CogValue& cv = candidate.cogs[bind.cogIndex].values[bind.valueIndex];
        if ( cv.intValue != newGlobal || newSurfIdx != bind.origRef.surface )
        {
            ++out.remappedCogBindings;
        }
        cv.intValue = newGlobal;
        cv.stringValue.clear();
    }

    level = std::move(candidate);
    out.ok = true;
    return out;
}

} // namespace sed::level
