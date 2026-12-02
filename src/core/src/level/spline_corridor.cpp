#include "sed/level/spline_corridor.hpp"

#include "sed/assets/cog_compiler.hpp"
#include "sed/level/cleave.hpp"
#include "sed/level/geometry.hpp"
#include "sed/update/updater.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <iomanip>
#include <limits>
#include <numbers>
#include <numeric>
#include <set>
#include <sstream>
#include <unordered_map>
#include <utility>

namespace sed::level
{
namespace
{

constexpr double kPi = std::numbers::pi;
constexpr std::int32_t kMaxRetailCorners = 24;
constexpr std::int32_t kDenseSubstepsPerSpan = 128;

bool isFiniteVec(const TVector& v) noexcept
{
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z)
        && std::abs(v.x) <= 1.0e6 && std::abs(v.y) <= 1.0e6 && std::abs(v.z) <= 1.0e6;
}

struct CubicBezierSpan
{
    TVector p0{};
    TVector p1{};
    TVector p2{};
    TVector p3{};
    double bank0Rad{};
    double bank1Rad{};
};

TVector evalBezier(const CubicBezierSpan& s, const double u) noexcept
{
    const double om = 1.0 - u;
    const double b0 = om * om * om;
    const double b1 = 3.0 * om * om * u;
    const double b2 = 3.0 * om * u * u;
    const double b3 = u * u * u;
    return {
        b0 * s.p0.x + b1 * s.p1.x + b2 * s.p2.x + b3 * s.p3.x,
        b0 * s.p0.y + b1 * s.p1.y + b2 * s.p2.y + b3 * s.p3.y,
        b0 * s.p0.z + b1 * s.p1.z + b2 * s.p2.z + b3 * s.p3.z,
    };
}

TVector evalBezierDeriv1(const CubicBezierSpan& s, const double u) noexcept
{
    const double om = 1.0 - u;
    const TVector d0 = s.p1 - s.p0;
    const TVector d1 = s.p2 - s.p1;
    const TVector d2 = s.p3 - s.p2;
    const double c0 = 3.0 * om * om;
    const double c1 = 6.0 * om * u;
    const double c2 = 3.0 * u * u;
    return {
        c0 * d0.x + c1 * d1.x + c2 * d2.x,
        c0 * d0.y + c1 * d1.y + c2 * d2.y,
        c0 * d0.z + c1 * d1.z + c2 * d2.z,
    };
}

TVector evalBezierDeriv2(const CubicBezierSpan& s, const double u) noexcept
{
    const double om = 1.0 - u;
    const TVector a0 = s.p2 - s.p1 * 2.0 + s.p0;
    const TVector a1 = s.p3 - s.p2 * 2.0 + s.p1;
    return a0 * (6.0 * om) + a1 * (6.0 * u);
}

TVector safeUnitTangent(const CubicBezierSpan& s, const double u) noexcept
{
    TVector d1 = evalBezierDeriv1(s, u);
    if ( d1.Normalize() > 1e-10 )
    {
        return d1;
    }
    // Secant fallback when endpoint handle has zero length
    const double uLo = std::max(0.0, u - 1e-4);
    const double uHi = std::min(1.0, u + 1e-4);
    TVector sec = evalBezier(s, uHi) - evalBezier(s, uLo);
    if ( sec.Normalize() > 1e-12 )
    {
        return sec;
    }
    TVector chord = s.p3 - s.p0;
    if ( chord.Normalize() > 1e-12 )
    {
        return chord;
    }
    return { 0.0, 1.0, 0.0 };
}

double evalCurvature(const CubicBezierSpan& s, const double u) noexcept
{
    const TVector d1 = evalBezierDeriv1(s, u);
    const double speed = d1.Length();
    if ( speed <= 1e-10 )
    {
        return 0.0;
    }
    const TVector d2 = evalBezierDeriv2(s, u);
    const double crossLen = d1.Cross(d2).Length();
    return crossLen / (speed * speed * speed);
}

// 5-point Gauss-Legendre quadrature on [u0, u1]
double spanSubstepArcLength(const CubicBezierSpan& s, const double u0, const double u1) noexcept
{
    static constexpr std::array<double, 5> kNodes{
        -0.9061798459386640,
        -0.5384693101056831,
        0.0,
        0.5384693101056831,
        0.9061798459386640,
    };
    static constexpr std::array<double, 5> kWeights{
        0.2369268850561891,
        0.4786286704993665,
        0.5688888888888889,
        0.4786286704993665,
        0.2369268850561891,
    };
    const double half = 0.5 * (u1 - u0);
    const double mid = 0.5 * (u0 + u1);
    double sum = 0.0;
    for ( std::size_t i = 0; i < 5; ++i )
    {
        const double u = mid + half * kNodes[i];
        sum += kWeights[i] * evalBezierDeriv1(s, u).Length();
    }
    return half * sum;
}

std::optional<std::vector<CubicBezierSpan>> buildBezierSpans(
    const SplineCurve3D& curve,
    std::string* outError)
{
    const std::size_t n = curve.knots.size();
    if ( curve.closedLoop ? (n < 3) : (n < 2) )
    {
        if ( outError )
        {
            *outError = curve.closedLoop
                ? "Closed spline loop requires at least 3 knots."
                : "Spline curve requires at least 2 knots.";
        }
        return std::nullopt;
    }

    for ( const SplineKnot3D& k : curve.knots )
    {
        if ( !isFiniteVec(k.position) || !std::isfinite(k.bankDegrees)
            || (k.handleIn.has_value() && !isFiniteVec(*k.handleIn))
            || (k.handleOut.has_value() && !isFiniteVec(*k.handleOut)) )
        {
            if ( outError )
            {
                *outError = "Spline knot contains non-finite or out-of-bounds coordinates.";
            }
            return std::nullopt;
        }
    }

    const auto autoTangent = [&](const std::size_t i) -> TVector
    {
        if ( curve.closedLoop )
        {
            const std::size_t prev = (i + n - 1) % n;
            const std::size_t next = (i + 1) % n;
            return (curve.knots[next].position - curve.knots[prev].position) * 0.5;
        }
        if ( i == 0 )
        {
            return curve.knots[1].position - curve.knots[0].position;
        }
        if ( i + 1 == n )
        {
            return curve.knots[n - 1].position - curve.knots[n - 2].position;
        }
        return (curve.knots[i + 1].position - curve.knots[i - 1].position) * 0.5;
    };

    const std::size_t spanCount = curve.closedLoop ? n : (n - 1);
    std::vector<CubicBezierSpan> spans{};
    spans.reserve(spanCount);

    for ( std::size_t i = 0; i < spanCount; ++i )
    {
        const std::size_t j = (i + 1) % n;
        const SplineKnot3D& a = curve.knots[i];
        const SplineKnot3D& b = curve.knots[j];
        const TVector hOut = a.handleOut.value_or(autoTangent(i) * (1.0 / 3.0));
        const TVector hIn = b.handleIn.value_or(autoTangent(j) * (-1.0 / 3.0));

        CubicBezierSpan span{};
        span.p0 = a.position;
        span.p1 = a.position + hOut;
        span.p2 = b.position + hIn;
        span.p3 = b.position;
        span.bank0Rad = DegToRad(a.bankDegrees);
        span.bank1Rad = DegToRad(b.bankDegrees);

        const double approxLen = (span.p1 - span.p0).Length()
            + (span.p2 - span.p1).Length()
            + (span.p3 - span.p2).Length();
        if ( approxLen <= 1e-6 )
        {
            if ( outError )
            {
                *outError = "Spline contains a zero-length or coincident knot span.";
            }
            return std::nullopt;
        }
        spans.push_back(span);
    }

    return spans;
}

// Double-reflection Rotation-Minimizing Frame step (Wang et al. 2008)
void stepBishopFrame(
    const TVector& pPrev,
    const TVector& tPrev,
    const TVector& bPrev,
    const TVector& pNext,
    const TVector& tNext,
    TVector& nNextOut,
    TVector& bNextOut) noexcept
{
    TVector bCand = bPrev;
    const TVector v1 = pNext - pPrev;
    const double c1 = v1.LengthSqr();
    if ( c1 > 1e-20 )
    {
        const TVector bL = bPrev - v1 * (2.0 * v1.Dot(bPrev) / c1);
        const TVector tL = tPrev - v1 * (2.0 * v1.Dot(tPrev) / c1);
        const TVector v2 = tNext - tL;
        const double c2 = v2.LengthSqr();
        bCand = (c2 > 1e-20) ? (bL - v2 * (2.0 * v2.Dot(bL) / c2)) : bL;
    }

    // Re-project perpendicular to tNext to keep exact unit orthogonality
    bCand = bCand - tNext * bCand.Dot(tNext);
    if ( bCand.Normalize() <= 1e-12 )
    {
        const TVector fallback = (std::abs(tNext.z) < 0.9) ? TVector{ 0.0, 0.0, 1.0 } : TVector{ 0.0, 1.0, 0.0 };
        bCand = fallback - tNext * fallback.Dot(tNext);
        (void)bCand.Normalize();
    }
    bNextOut = bCand;
    nNextOut = tNext.Cross(bNextOut);
    (void)nNextOut.Normalize();
}

void rotateFrameAroundTangent(
    const TVector& tangent,
    TVector& normal,
    TVector& binormal,
    const double angleRad) noexcept
{
    if ( std::abs(angleRad) <= 1e-15 )
    {
        return;
    }
    const double c = std::cos(angleRad);
    const double s = std::sin(angleRad);
    TVector bRot = binormal * c + normal * s;
    bRot = bRot - tangent * bRot.Dot(tangent);
    (void)bRot.Normalize();
    TVector nRot = tangent.Cross(bRot);
    (void)nRot.Normalize();
    binormal = bRot;
    normal = nRot;
}

struct DenseSample
{
    double arc{};
    TVector pos{};
    TVector tan{};
    TVector norm{};
    TVector binorm{};
    double curvature{};
    double bankRad{};
};

struct CrossSectionProfile
{
    std::vector<TVector2> points{};
    std::vector<double> cumulativeFraction{};
    double perimeter{};
};

CrossSectionProfile buildCrossSectionProfile(
    const std::int32_t sides,
    const double width,
    const double height,
    const double phaseDegrees)
{
    CrossSectionProfile out{};
    const double phaseRad = DegToRad(phaseDegrees);
    std::vector<TVector2> unitPts(static_cast<std::size_t>(sides));
    double minX = std::numeric_limits<double>::infinity();
    double maxX = -std::numeric_limits<double>::infinity();
    double minY = std::numeric_limits<double>::infinity();
    double maxY = -std::numeric_limits<double>::infinity();

    // Base phase places edge (M-1 -> 0) horizontally at the bottom so M=4 is an
    // exact axis-aligned rectangle and M>=3 always has a flat walkable floor facet.
    const double baseAngle = -0.5 * kPi + (kPi / static_cast<double>(sides)) + phaseRad;
    for ( std::int32_t m = 0; m < sides; ++m )
    {
        const double theta = baseAngle + (2.0 * kPi * static_cast<double>(m)) / static_cast<double>(sides);
        const double cx = std::cos(theta);
        const double sy = std::sin(theta);
        unitPts[static_cast<std::size_t>(m)] = { cx, sy };
        minX = std::min(minX, cx);
        maxX = std::max(maxX, cx);
        minY = std::min(minY, sy);
        maxY = std::max(maxY, sy);
    }

    const double spanX = std::max(maxX - minX, 1e-9);
    const double spanY = std::max(maxY - minY, 1e-9);
    const double midX = 0.5 * (minX + maxX);
    const double midY = 0.5 * (minY + maxY);

    out.points.resize(static_cast<std::size_t>(sides));
    for ( std::int32_t m = 0; m < sides; ++m )
    {
        const auto& p = unitPts[static_cast<std::size_t>(m)];
        out.points[static_cast<std::size_t>(m)] = {
            ((p.x - midX) / spanX) * width,
            ((p.y - midY) / spanY) * height,
        };
    }

    out.cumulativeFraction.assign(static_cast<std::size_t>(sides) + 1u, 0.0);
    double accum = 0.0;
    for ( std::int32_t m = 0; m < sides; ++m )
    {
        const TVector2& a = out.points[static_cast<std::size_t>(m)];
        const TVector2& b = out.points[static_cast<std::size_t>((m + 1) % sides)];
        accum += (b - a).Length();
        out.cumulativeFraction[static_cast<std::size_t>(m) + 1u] = accum;
    }
    out.perimeter = std::max(accum, 1e-9);
    for ( double& f : out.cumulativeFraction )
    {
        f /= out.perimeter;
    }
    out.cumulativeFraction.back() = 1.0;
    return out;
}

std::int32_t ensureMaterialIndex(Level& level, const std::string& matName)
{
    const std::string resolved = matName.empty() ? "dflt.mat" : matName;
    for ( std::size_t i = 0; i < level.materials.size(); ++i )
    {
        if ( level.materials[i] == resolved )
        {
            return static_cast<std::int32_t>(i);
        }
    }
    level.materials.push_back(resolved);
    return static_cast<std::int32_t>(level.materials.size() - 1);
}

Surface makeConfiguredSurface(
    const Level& level,
    const Sector& sector,
    std::vector<std::int32_t> verts,
    std::vector<TexVertex> tvs,
    const TVector& interiorPoint,
    const std::string& wallMat,
    const std::string& floorMat,
    const std::int32_t wallMatIdx,
    const std::int32_t floorMatIdx)
{
    Surface surf{};
    surf.adjoinFlags = SAF_Visible | SAF_Move;
    if ( level.kind != ProjectType::IJIM )
    {
        surf.adjoinFlags |= SAF_AllowSoundPass;
    }
    surf.surfaceFlags = SF_Collision;
    surf.faceFlags = 0;
    surf.geo = static_cast<std::int32_t>(TGeoMode::Texture);
    surf.light = static_cast<std::int32_t>(TLightMode::Gouraud);
    surf.tex = (level.kind == ProjectType::IJIM) ? 3 : 1;
    surf.extraLight = ColorBlack;
    surf.uScale = 1.0f;
    surf.vScale = 1.0f;
    surf.nAdj = -1;
    surf.vertices = std::move(verts);
    surf.texVertices = std::move(tvs);

    TVector n = surfaceCalcNormalNewell(sector, surf);
    const Vertex& v0 = sector.vertices[static_cast<std::size_t>(surf.vertices.front())];
    const TVector toInterior{ interiorPoint.x - v0.x, interiorPoint.y - v0.y, interiorPoint.z - v0.z };
    if ( n.Dot(toInterior) < 0.0 )
    {
        std::reverse(surf.vertices.begin(), surf.vertices.end());
        std::reverse(surf.texVertices.begin(), surf.texVertices.end());
        n = surfaceCalcNormalNewell(sector, surf);
    }
    surf.normal = n;
    surfaceCheckIfFloor(surf);
    if ( (surf.surfaceFlags & SF_Floor) != 0 && !floorMat.empty() )
    {
        surf.material = floorMat;
        surf.nMat = floorMatIdx;
    }
    else
    {
        surf.material = wallMat.empty() ? "dflt.mat" : wallMat;
        surf.nMat = wallMatIdx;
    }
    return surf;
}

double minSignedDistanceToSectorVertices(const Sector& sector, const Surface& surf) noexcept
{
    if ( surf.vertices.empty() )
    {
        return -1.0;
    }
    const Vertex& v0 = sector.vertices[static_cast<std::size_t>(surf.vertices.front())];
    double worst = std::numeric_limits<double>::infinity();
    for ( const Vertex& v : sector.vertices )
    {
        const double d = surf.normal.Dot(v.x - v0.x, v.y - v0.y, v.z - v0.z);
        worst = std::min(worst, d);
    }
    return worst;
}

// Convexity-preserving 3D convex hull builder for small vertex sets (<= 64 vertices)
// used as fallback when extreme twist or bent prefabs warp multi-edge polygons.
struct HullFace
{
    std::vector<std::int32_t> vertices{};
    TVector outwardNormal{};
};

std::vector<HullFace> computeCleanConvexHullFaces(const std::vector<TVector>& pts)
{
    std::vector<HullFace> result{};
    const std::int32_t n = static_cast<std::int32_t>(pts.size());
    if ( n < 4 )
    {
        return result;
    }

    TVector centroid{};
    for ( const TVector& p : pts )
    {
        centroid = centroid + p;
    }
    centroid = centroid * (1.0 / static_cast<double>(n));

    // Find all supporting planes from triples (small N <= 48 in sector editing)
    struct CandidatePlane
    {
        TVector normal{};
        double offset{};
    };
    std::vector<CandidatePlane> planes{};
    constexpr double kPlaneHullEps = 1e-6;

    for ( std::int32_t i = 0; i < n; ++i )
    {
        for ( std::int32_t j = i + 1; j < n; ++j )
        {
            for ( std::int32_t k = j + 1; k < n; ++k )
            {
                TVector nrm = (pts[static_cast<std::size_t>(j)] - pts[static_cast<std::size_t>(i)])
                                  .Cross(pts[static_cast<std::size_t>(k)] - pts[static_cast<std::size_t>(i)]);
                if ( nrm.Normalize() <= 1e-10 )
                {
                    continue;
                }
                // Orient outward (away from centroid)
                if ( nrm.Dot(pts[static_cast<std::size_t>(i)] - centroid) < 0.0 )
                {
                    nrm = -nrm;
                }
                const double off = nrm.Dot(pts[static_cast<std::size_t>(i)]);
                bool validSupport = true;
                for ( std::int32_t m = 0; m < n; ++m )
                {
                    if ( nrm.Dot(pts[static_cast<std::size_t>(m)]) - off > kPlaneHullEps )
                    {
                        validSupport = false;
                        break;
                    }
                }
                if ( !validSupport )
                {
                    continue;
                }

                bool duplicate = false;
                for ( const CandidatePlane& cp : planes )
                {
                    if ( cp.normal.Dot(nrm) > 1.0 - 1e-6 && std::abs(cp.offset - off) <= 1e-5 )
                    {
                        duplicate = true;
                        break;
                    }
                }
                if ( !duplicate )
                {
                    planes.push_back({ nrm, off });
                }
            }
        }
    }

    for ( const CandidatePlane& cp : planes )
    {
        std::vector<std::int32_t> onPlane{};
        for ( std::int32_t m = 0; m < n; ++m )
        {
            if ( std::abs(cp.normal.Dot(pts[static_cast<std::size_t>(m)]) - cp.offset) <= 2.0e-5 )
            {
                onPlane.push_back(m);
            }
        }
        if ( onPlane.size() < 3 )
        {
            continue;
        }

        // Order coplanar vertices CCW around outwardNormal
        TVector fCenter{};
        for ( const std::int32_t idx : onPlane )
        {
            fCenter = fCenter + pts[static_cast<std::size_t>(idx)];
        }
        fCenter = fCenter * (1.0 / static_cast<double>(onPlane.size()));

        const TVector ref = (std::abs(cp.normal.z) < 0.9) ? TVector{ 0.0, 0.0, 1.0 } : TVector{ 1.0, 0.0, 0.0 };
        TVector uAxis = ref - cp.normal * ref.Dot(cp.normal);
        (void)uAxis.Normalize();
        const TVector vAxis = cp.normal.Cross(uAxis);

        std::sort(onPlane.begin(), onPlane.end(), [&](const std::int32_t a, const std::int32_t b) {
            const TVector da = pts[static_cast<std::size_t>(a)] - fCenter;
            const TVector db = pts[static_cast<std::size_t>(b)] - fCenter;
            return std::atan2(da.Dot(vAxis), da.Dot(uAxis)) < std::atan2(db.Dot(vAxis), db.Dot(uAxis));
        });

        // Deduplicate angularly coincident points and run 2D Graham/Andrew hull filter
        std::vector<std::int32_t> filtered{};
        for ( const std::int32_t idx : onPlane )
        {
            if ( filtered.empty()
                || (pts[static_cast<std::size_t>(idx)] - pts[static_cast<std::size_t>(filtered.back())]).Length() > 1e-6 )
            {
                filtered.push_back(idx);
            }
        }
        if ( filtered.size() >= 3 && filtered.size() <= static_cast<std::size_t>(kMaxRetailCorners) )
        {
            result.push_back({ std::move(filtered), cp.normal });
        }
    }
    return result;
}

} // namespace

std::optional<std::vector<SplineStationFrame>> sampleSplineBishopFrames(
    const SplineCurve3D& curve,
    const std::int32_t segments,
    double* outTotalArcLength,
    double* outMinRadiusOfCurvature,
    std::string* outError)
{
    if ( segments < (curve.closedLoop ? 3 : 2) || segments > 4096 )
    {
        if ( outError )
        {
            *outError = "Spline segment count is out of valid range.";
        }
        return std::nullopt;
    }

    const auto spansOpt = buildBezierSpans(curve, outError);
    if ( !spansOpt.has_value() )
    {
        return std::nullopt;
    }
    const std::vector<CubicBezierSpan>& spans = *spansOpt;

    const std::size_t totalSteps = spans.size() * static_cast<std::size_t>(kDenseSubstepsPerSpan);
    std::vector<DenseSample> dense{};
    dense.reserve(totalSteps + 1u);

    // Seed initial Bishop frame at u = 0 from +Z (falling back to +Y if vertical)
    const TVector p0 = evalBezier(spans.front(), 0.0);
    const TVector t0 = safeUnitTangent(spans.front(), 0.0);
    const TVector seedUp = (std::abs(t0.z) < 0.999) ? TVector{ 0.0, 0.0, 1.0 } : TVector{ 0.0, 1.0, 0.0 };
    TVector b0 = seedUp - t0 * seedUp.Dot(t0);
    (void)b0.Normalize();
    TVector n0 = t0.Cross(b0);
    (void)n0.Normalize();

    double maxCurvature = evalCurvature(spans.front(), 0.0);
    dense.push_back({ 0.0, p0, t0, n0, b0, maxCurvature, spans.front().bank0Rad });

    double accumArc = 0.0;
    for ( std::size_t sIdx = 0; sIdx < spans.size(); ++sIdx )
    {
        const CubicBezierSpan& span = spans[sIdx];
        for ( std::int32_t sub = 1; sub <= kDenseSubstepsPerSpan; ++sub )
        {
            const double uPrev = static_cast<double>(sub - 1) / static_cast<double>(kDenseSubstepsPerSpan);
            const double uCurr = static_cast<double>(sub) / static_cast<double>(kDenseSubstepsPerSpan);
            accumArc += spanSubstepArcLength(span, uPrev, uCurr);

            const TVector pCurr = evalBezier(span, uCurr);
            const TVector tCurr = safeUnitTangent(span, uCurr);
            const double kap = evalCurvature(span, uCurr);
            maxCurvature = std::max(maxCurvature, kap);

            TVector nCurr{};
            TVector bCurr{};
            stepBishopFrame(dense.back().pos, dense.back().tan, dense.back().binorm, pCurr, tCurr, nCurr, bCurr);

            // Smooth Hermite interpolation of knot bank angle across span
            const double smoothU = uCurr * uCurr * (3.0 - 2.0 * uCurr);
            const double bankRad = span.bank0Rad + (span.bank1Rad - span.bank0Rad) * smoothU;
            dense.push_back({ accumArc, pCurr, tCurr, nCurr, bCurr, kap, bankRad });
        }
    }

    if ( accumArc <= 1e-5 )
    {
        if ( outError )
        {
            *outError = "Spline total arc length is too small.";
        }
        return std::nullopt;
    }

    // Closed-loop tangent check & holonomy twist closure
    double holonomyCorrectionRad = 0.0;
    if ( curve.closedLoop )
    {
        if ( dense.front().tan.Dot(dense.back().tan) < 0.25 )
        {
            if ( outError )
            {
                *outError = "Closed spline loop has a sharp cusp at the seam knot.";
            }
            return std::nullopt;
        }
        // Align end frame tangent to start tangent before measuring holonomy angle
        TVector nEnd{};
        TVector bEnd{};
        stepBishopFrame(dense.back().pos, dense.back().tan, dense.back().binorm, p0, t0, nEnd, bEnd);
        const double phi = std::atan2(bEnd.Dot(n0), bEnd.Dot(b0));
        holonomyCorrectionRad = -phi;
    }

    std::vector<SplineStationFrame> stations{};
    stations.reserve(static_cast<std::size_t>(segments) + 1u);

    std::size_t cursor = 0;
    for ( std::int32_t k = 0; k <= segments; ++k )
    {
        const double frac = static_cast<double>(k) / static_cast<double>(segments);
        const double targetArc = frac * accumArc;
        while ( cursor + 1u < dense.size() && dense[cursor + 1u].arc < targetArc )
        {
            ++cursor;
        }

        const DenseSample& sA = dense[cursor];
        const DenseSample& sB = dense[std::min(cursor + 1u, dense.size() - 1u)];
        const double segLen = sB.arc - sA.arc;
        const double alpha = (segLen > 1e-12) ? std::clamp((targetArc - sA.arc) / segLen, 0.0, 1.0) : 0.0;

        TVector pos = sA.pos + (sB.pos - sA.pos) * alpha;
        TVector tan = sA.tan + (sB.tan - sA.tan) * alpha;
        if ( tan.Normalize() <= 1e-12 )
        {
            tan = sA.tan;
        }
        TVector norm{};
        TVector binorm{};
        stepBishopFrame(sA.pos, sA.tan, sA.binorm, pos, tan, norm, binorm);

        const double bank = sA.bankRad + (sB.bankRad - sA.bankRad) * alpha;
        const double twist = bank + holonomyCorrectionRad * frac;
        rotateFrameAroundTangent(tan, norm, binorm, twist);

        SplineStationFrame frame{};
        frame.arcLength = targetArc;
        frame.normalizedArc = frac;
        frame.position = pos;
        frame.tangent = tan;
        frame.normal = norm;
        frame.binormal = binorm;
        frame.curvature = sA.curvature + (sB.curvature - sA.curvature) * alpha;
        stations.push_back(frame);
    }

    if ( curve.closedLoop && stations.size() >= 2u )
    {
        stations.back().position = stations.front().position;
        stations.back().tangent = stations.front().tangent;
        stations.back().normal = stations.front().normal;
        stations.back().binormal = stations.front().binormal;
    }

    if ( outTotalArcLength )
    {
        *outTotalArcLength = accumArc;
    }
    if ( outMinRadiusOfCurvature )
    {
        *outMinRadiusOfCurvature = (maxCurvature > 1e-12)
            ? (1.0 / maxCurvature)
            : std::numeric_limits<double>::infinity();
    }
    return stations;
}

SplineCorridorResult levelBuildSplineCorridor(
    Level& level,
    const SplineCorridorOptions& options)
{
    SplineCorridorResult out{};
    if ( options.crossSectionSides < 3 || options.crossSectionSides > kMaxRetailCorners )
    {
        out.error = "Cross-section sides M must be within [3, 24].";
        return out;
    }
    if ( !std::isfinite(options.width) || !std::isfinite(options.height)
        || options.width < 0.01 || options.width > 500.0
        || options.height < 0.01 || options.height > 500.0
        || !std::isfinite(options.crossSectionPhaseDegrees)
        || !std::isfinite(options.windThrustSpeed)
        || !(options.textureDimensions.width > 0.0) || !std::isfinite(options.textureDimensions.width)
        || !(options.textureDimensions.height > 0.0) || !std::isfinite(options.textureDimensions.height) )
    {
        out.error = "Invalid spline corridor dimensions or texture settings.";
        return out;
    }

    double totalArc = 0.0;
    double minRadius = std::numeric_limits<double>::infinity();
    const auto stationsOpt = sampleSplineBishopFrames(
        options.curve, options.segments, &totalArc, &minRadius, &out.error);
    if ( !stationsOpt.has_value() )
    {
        return out;
    }
    const std::vector<SplineStationFrame>& stations = *stationsOpt;
    out.totalArcLength = totalArc;
    out.minRadiusOfCurvature = minRadius;

    // Self-intersection guard: R_curve <= width / 2 refuses cleanly!
    if ( minRadius <= options.width * 0.5 + 1e-6 )
    {
        out.error = "Spline inner radius of curvature (<= width / 2) causes self-intersection.";
        return out;
    }

    const CrossSectionProfile profile = buildCrossSectionProfile(
        options.crossSectionSides, options.width, options.height, options.crossSectionPhaseDegrees);

    const double ppu = levelPixelPerUnit(level);
    const std::int32_t uRepeats = std::max<std::int32_t>(
        1, static_cast<std::int32_t>(std::lround((profile.perimeter * ppu) / options.textureDimensions.width)));
    out.perimeterUvRepeats = uRepeats;

    // Precompute world cross-section rings for all stations
    const std::int32_t M = options.crossSectionSides;
    std::vector<std::vector<TVector>> rings(stations.size(), std::vector<TVector>(static_cast<std::size_t>(M)));
    for ( std::size_t s = 0; s < stations.size(); ++s )
    {
        const SplineStationFrame& st = stations[s];
        for ( std::int32_t m = 0; m < M; ++m )
        {
            const TVector2& c = profile.points[static_cast<std::size_t>(m)];
            rings[s][static_cast<std::size_t>(m)] = st.position + st.normal * c.x + st.binormal * c.y;
        }
    }
    if ( options.curve.closedLoop && rings.size() >= 2u )
    {
        rings.back() = rings.front();
    }

    // Discrete inner-wall folding check across every segment (handles vertical height bends too)
    for ( std::int32_t seg = 0; seg < options.segments; ++seg )
    {
        const std::size_t s0 = static_cast<std::size_t>(seg);
        const std::size_t s1 = s0 + 1u;
        TVector avgTan = stations[s0].tangent + stations[s1].tangent;
        if ( avgTan.Normalize() <= 1e-9 )
        {
            out.error = "Spline reverses direction within a single segment.";
            return out;
        }
        for ( std::int32_t m = 0; m < M; ++m )
        {
            const TVector stepVec = rings[s1][static_cast<std::size_t>(m)] - rings[s0][static_cast<std::size_t>(m)];
            if ( stepVec.Dot(avgTan) <= 1e-5 )
            {
                out.error = "Spline curvature folds cross-section ring inward; increase radius or reduce width/height.";
                return out;
            }
        }
    }

    Level candidate = level;
    const std::int32_t wallMatIdx = ensureMaterialIndex(candidate, options.wallMaterial);
    const std::int32_t floorMatIdx = options.floorMaterial.empty()
        ? wallMatIdx
        : ensureMaterialIndex(candidate, options.floorMaterial);

    const bool pixelSpace = (candidate.uvCoordinateSpace == UvCoordinateSpace::TexturePixels);
    const auto computePerimeterU = [&](const std::size_t idx) -> float
    {
        const double normU = profile.cumulativeFraction[idx] * static_cast<double>(uRepeats);
        return static_cast<float>(pixelSpace ? (normU * options.textureDimensions.width) : normU);
    };
    const auto computeArcV = [&](const double arcLen) -> float
    {
        const double pixV = arcLen * ppu;
        return static_cast<float>(pixelSpace ? pixV : (pixV / options.textureDimensions.height));
    };

    std::vector<std::int32_t> created{};
    created.reserve(static_cast<std::size_t>(options.segments));
    std::vector<TVector> segmentTangents{};
    segmentTangents.reserve(static_cast<std::size_t>(options.segments));

    for ( std::int32_t seg = 0; seg < options.segments; ++seg )
    {
        const std::size_t s0 = static_cast<std::size_t>(seg);
        const std::size_t s1 = s0 + 1u;

        Sector& sec = candidate.newSector();
        const std::int32_t secIdx = static_cast<std::int32_t>(candidate.sectors.size() - 1u);
        sec.vertices.reserve(static_cast<std::size_t>(2 * M));

        TVector secCenter{};
        for ( std::int32_t m = 0; m < M; ++m )
        {
            const TVector& p = rings[s0][static_cast<std::size_t>(m)];
            sec.addVertex(p.x, p.y, p.z);
            secCenter = secCenter + p;
        }
        for ( std::int32_t m = 0; m < M; ++m )
        {
            const TVector& p = rings[s1][static_cast<std::size_t>(m)];
            sec.addVertex(p.x, p.y, p.z);
            secCenter = secCenter + p;
        }
        secCenter = secCenter * (1.0 / static_cast<double>(2 * M));

        // Near cap (surface 0) and far cap (surface 1)
        {
            std::vector<std::int32_t> nearVerts(static_cast<std::size_t>(M));
            std::vector<TexVertex> nearTvs(static_cast<std::size_t>(M));
            for ( std::int32_t m = 0; m < M; ++m )
            {
                nearVerts[static_cast<std::size_t>(m)] = m;
                const TVector2& c = profile.points[static_cast<std::size_t>(m)];
                const double uPix = c.x * ppu;
                const double vPix = c.y * ppu;
                nearTvs[static_cast<std::size_t>(m)].u = static_cast<float>(
                    pixelSpace ? uPix : (uPix / options.textureDimensions.width));
                nearTvs[static_cast<std::size_t>(m)].v = static_cast<float>(
                    pixelSpace ? vPix : (vPix / options.textureDimensions.height));
            }
            sec.addSurface(makeConfiguredSurface(
                candidate, sec, std::move(nearVerts), std::move(nearTvs),
                secCenter, options.wallMaterial, options.floorMaterial, wallMatIdx, floorMatIdx));
        }
        {
            std::vector<std::int32_t> farVerts(static_cast<std::size_t>(M));
            std::vector<TexVertex> farTvs(static_cast<std::size_t>(M));
            for ( std::int32_t m = 0; m < M; ++m )
            {
                farVerts[static_cast<std::size_t>(m)] = M + m;
                const TVector2& c = profile.points[static_cast<std::size_t>(m)];
                const double uPix = c.x * ppu;
                const double vPix = c.y * ppu;
                farTvs[static_cast<std::size_t>(m)].u = static_cast<float>(
                    pixelSpace ? uPix : (uPix / options.textureDimensions.width));
                farTvs[static_cast<std::size_t>(m)].v = static_cast<float>(
                    pixelSpace ? vPix : (vPix / options.textureDimensions.height));
            }
            sec.addSurface(makeConfiguredSurface(
                candidate, sec, std::move(farVerts), std::move(farTvs),
                secCenter, options.wallMaterial, options.floorMaterial, wallMatIdx, floorMatIdx));
        }

        const float v0Uv = computeArcV(stations[s0].arcLength);
        const float v1Uv = computeArcV(stations[s1].arcLength);

        for ( std::int32_t m = 0; m < M; ++m )
        {
            const std::int32_t mNext = (m + 1) % M;
            const std::int32_t idxA = m;
            const std::int32_t idxB = mNext;
            const std::int32_t idxC = M + mNext;
            const std::int32_t idxD = M + m;

            TexVertex tvA{};
            tvA.u = computePerimeterU(static_cast<std::size_t>(m));
            tvA.v = v0Uv;
            TexVertex tvB{};
            tvB.u = computePerimeterU(static_cast<std::size_t>(m) + 1u);
            tvB.v = v0Uv;
            TexVertex tvC{};
            tvC.u = computePerimeterU(static_cast<std::size_t>(m) + 1u);
            tvC.v = v1Uv;
            TexVertex tvD{};
            tvD.u = computePerimeterU(static_cast<std::size_t>(m));
            tvD.v = v1Uv;

            Surface quad = makeConfiguredSurface(
                candidate, sec, { idxA, idxB, idxC, idxD }, { tvA, tvB, tvC, tvD },
                secCenter, options.wallMaterial, options.floorMaterial, wallMatIdx, floorMatIdx);

            if ( surfaceIsPlanar(sec, quad) && surfaceIsConvex(sec, quad)
                && minSignedDistanceToSectorVertices(sec, quad) >= -1e-6 )
            {
                sec.addSurface(std::move(quad));
                continue;
            }

            // Deterministically split non-planar side quad along the convexity-preserving diagonal!
            const Surface ac1 = makeConfiguredSurface(
                candidate, sec, { idxA, idxB, idxC }, { tvA, tvB, tvC },
                secCenter, options.wallMaterial, options.floorMaterial, wallMatIdx, floorMatIdx);
            const Surface ac2 = makeConfiguredSurface(
                candidate, sec, { idxA, idxC, idxD }, { tvA, tvC, tvD },
                secCenter, options.wallMaterial, options.floorMaterial, wallMatIdx, floorMatIdx);
            const double scoreAC = std::min(
                minSignedDistanceToSectorVertices(sec, ac1),
                minSignedDistanceToSectorVertices(sec, ac2));

            const Surface bd1 = makeConfiguredSurface(
                candidate, sec, { idxA, idxB, idxD }, { tvA, tvB, tvD },
                secCenter, options.wallMaterial, options.floorMaterial, wallMatIdx, floorMatIdx);
            const Surface bd2 = makeConfiguredSurface(
                candidate, sec, { idxB, idxC, idxD }, { tvB, tvC, tvD },
                secCenter, options.wallMaterial, options.floorMaterial, wallMatIdx, floorMatIdx);
            const double scoreBD = std::min(
                minSignedDistanceToSectorVertices(sec, bd1),
                minSignedDistanceToSectorVertices(sec, bd2));

            if ( scoreAC >= scoreBD )
            {
                sec.addSurface(ac1);
                sec.addSurface(ac2);
            }
            else
            {
                sec.addSurface(bd1);
                sec.addSurface(bd2);
            }
            ++out.triangulatedSideQuads;
        }

        for ( std::size_t f = 0; f < sec.surfaces.size(); ++f )
        {
            sec.surfaces[f].num = static_cast<std::int32_t>(f);
        }

        // Validate strict planarity, face convexity, <= 24 corners, and sector convexity
        bool sectorOk = sectorIsConvex(sec);
        for ( const Surface& surf : sec.surfaces )
        {
            if ( surf.vertices.size() < 3
                || surf.vertices.size() > static_cast<std::size_t>(kMaxRetailCorners)
                || !surfaceIsPlanar(sec, surf)
                || !surfaceIsConvex(sec, surf) )
            {
                sectorOk = false;
                break;
            }
        }
        if ( !sectorOk )
        {
            out.error = "Generated spline segment violated strict sector convexity; increase segment count.";
            return out;
        }

        TVector segTan = stations[s1].position - stations[s0].position;
        if ( segTan.Normalize() <= 1e-9 )
        {
            segTan = stations[s0].tangent;
        }
        segmentTangents.push_back(segTan);
        created.push_back(secIdx);
    }

    // Adjoin consecutive segments via their exact matching station caps (and loop closure if closed)
    for ( std::size_t i = 0; i + 1u < created.size(); ++i )
    {
        if ( !levelConnectSurfaces(candidate, { created[i], 1 }, { created[i + 1u], 0 })
            && !levelConnectSectors(candidate, created[i], created[i + 1u]) )
        {
            out.error = "Failed to adjoin consecutive spline corridor segments.";
            return out;
        }
        ++out.adjoinCount;
    }
    if ( options.curve.closedLoop && created.size() >= 3u )
    {
        if ( !levelConnectSurfaces(candidate, { created.back(), 1 }, { created.front(), 0 })
            && !levelConnectSectors(candidate, created.back(), created.front()) )
        {
            out.error = "Failed to close adjoin at spline torus loop seam.";
            return out;
        }
        ++out.adjoinCount;
    }

    // Optional tangent wind SectorThrust + retail COG
    if ( std::abs(options.windThrustSpeed) > 1e-6 )
    {
        for ( std::size_t i = 0; i < created.size(); ++i )
        {
            Sector& sec = candidate.sectors[static_cast<std::size_t>(created[i])];
            sec.thrust = segmentTangents[i] * options.windThrustSpeed;
            if ( candidate.kind == ProjectType::IJIM )
            {
                sec.flags |= SECF_IJIM_UseThrust;
            }
        }

        if ( created.size() <= 128u )
        {
            std::ostringstream cogSrc;
            cogSrc << "# Generated by RED Spline Corridor Wind Builder\n";
            cogSrc << "symbols\n";
            cogSrc << "message startup\n";
            for ( std::size_t i = 0; i < created.size(); ++i )
            {
                cogSrc << "sector windsec_" << i << " nolink\n";
            }
            cogSrc << std::fixed << std::setprecision(4);
            cogSrc << "flex windspeed=" << std::abs(options.windThrustSpeed) << "\n";
            cogSrc << "vector winddir local\n";
            cogSrc << "end\n";
            cogSrc << "code\n";
            cogSrc << "startup:\n";
            const double dirSign = (options.windThrustSpeed >= 0.0) ? 1.0 : -1.0;
            for ( std::size_t i = 0; i < created.size(); ++i )
            {
                const TVector d = segmentTangents[i] * dirSign;
                cogSrc << "   winddir = '" << d.x << " " << d.y << " " << d.z << "';\n";
                cogSrc << "   SectorThrust(windsec_" << i << ", winddir, windspeed);\n";
            }
            cogSrc << "   return;\n";
            cogSrc << "end\n";

            const std::string scriptText = cogSrc.str();
            const std::string sha = sed::update::sha256Hex(scriptText);
            const std::string scriptName = "red_spw_" + sha.substr(0, 12) + ".cog";

            if ( candidate.kind == ProjectType::JKDF2 || candidate.kind == ProjectType::MOTS )
            {
                const assets::CogPreflightTarget target =
                    (candidate.kind == ProjectType::MOTS) ? assets::CogPreflightTarget::mots : assets::CogPreflightTarget::jk;
                const assets::CogCompileResult compiled = assets::compileCog(scriptName, scriptText, target);
                if ( !compiled.loads || compiled.count(assets::CogDiagnosticSeverity::error) > 0 )
                {
                    out.error = "Generated spline wind COG failed retail compiler check.";
                    return out;
                }
            }

            Cog& cog = candidate.newCog();
            cog.name = scriptName;
            for ( std::size_t i = 0; i < created.size(); ++i )
            {
                CogValue secVal{};
                secVal.name = "windsec_" + std::to_string(i);
                secVal.cogType = CogType::sec;
                secVal.type = ValueType::ptr;
                secVal.intValue = created[i];
                cog.values.push_back(std::move(secVal));
            }
            CogValue spdVal{};
            spdVal.name = "windspeed";
            spdVal.cogType = CogType::float_;
            spdVal.type = ValueType::floating;
            spdVal.floatValue = std::abs(options.windThrustSpeed);
            cog.values.push_back(std::move(spdVal));

            out.windCogIndex = static_cast<std::int32_t>(candidate.cogs.size() - 1u);
            out.windScriptName = scriptName;
            out.windScriptText = scriptText;
        }
    }

    out.createdSectors = std::move(created);
    out.stations = stations;
    level = std::move(candidate);
    out.ok = true;
    return out;
}

SplineCorridorResult levelBendPrefabAlongSpline(
    Level& level,
    const Prefab& prefab,
    const SplineCurve3D& curve,
    const SplinePrefabBendOptions& options)
{
    SplineCorridorResult out{};
    if ( options.forwardAxis < 0 || options.forwardAxis > 2
        || options.tileCount < 1 || options.tileCount > 256 )
    {
        out.error = "Invalid prefab bend options.";
        return out;
    }

    // Materialize the prefab into a scratch level to inspect its sectors cleanly
    Level scratch{};
    scratch.kind = level.kind;
    scratch.uvCoordinateSpace = level.uvCoordinateSpace;
    scratch.ppunit = level.ppunit;
    const auto pasteRes = insertPrefab(scratch, prefab);
    if ( !pasteRes.has_value() || scratch.sectors.empty() )
    {
        out.error = "Failed to decode prefab sectors for spline deformation.";
        return out;
    }

    double totalArc = 0.0;
    double minRadius = std::numeric_limits<double>::infinity();
    const std::int32_t sampleCount = std::max<std::int32_t>(64, options.tileCount * 32);
    const auto stationsOpt = sampleSplineBishopFrames(
        curve, sampleCount, &totalArc, &minRadius, &out.error);
    if ( !stationsOpt.has_value() )
    {
        return out;
    }
    const std::vector<SplineStationFrame>& stations = *stationsOpt;
    out.totalArcLength = totalArc;
    out.minRadiusOfCurvature = minRadius;
    out.stations = stations;

    // Local prefab axes -> (forward, lateral, up)
    const auto extractLocal = [&](const Vertex& v) -> std::array<double, 3>
    {
        if ( options.forwardAxis == 0 )
        {
            return { v.x, -v.y, v.z };
        }
        if ( options.forwardAxis == 1 )
        {
            return { v.y, v.x, v.z };
        }
        return { v.z, v.x, v.y };
    };

    double minFwd = std::numeric_limits<double>::infinity();
    double maxFwd = -std::numeric_limits<double>::infinity();
    double minLat = std::numeric_limits<double>::infinity();
    double maxLat = -std::numeric_limits<double>::infinity();
    double minUp = std::numeric_limits<double>::infinity();
    double maxUp = -std::numeric_limits<double>::infinity();

    for ( const Sector& sec : scratch.sectors )
    {
        for ( const Vertex& v : sec.vertices )
        {
            const auto loc = extractLocal(v);
            minFwd = std::min(minFwd, loc[0]);
            maxFwd = std::max(maxFwd, loc[0]);
            minLat = std::min(minLat, loc[1]);
            maxLat = std::max(maxLat, loc[1]);
            minUp = std::min(minUp, loc[2]);
            maxUp = std::max(maxUp, loc[2]);
        }
    }

    const double prefabSpanFwd = maxFwd - minFwd;
    const double prefabWidth = maxLat - minLat;
    const double midLat = 0.5 * (minLat + maxLat);
    const double midUp = 0.5 * (minUp + maxUp);
    if ( !(prefabSpanFwd > 1e-5) )
    {
        out.error = "Prefab has zero extent along the chosen forward axis.";
        return out;
    }
    if ( minRadius <= prefabWidth * 0.5 + 1e-6 )
    {
        out.error = "Spline inner radius of curvature (<= prefab width / 2) causes self-intersection.";
        return out;
    }

    const auto evalFrameAtArc = [&](const double s) -> SplineStationFrame
    {
        const double clamped = std::clamp(s, 0.0, totalArc);
        const double fIdx = (clamped / totalArc) * static_cast<double>(stations.size() - 1u);
        const std::size_t idx0 = std::min(static_cast<std::size_t>(std::floor(fIdx)), stations.size() - 1u);
        const std::size_t idx1 = std::min(idx0 + 1u, stations.size() - 1u);
        const double t = fIdx - static_cast<double>(idx0);
        if ( idx0 == idx1 || t <= 1e-12 )
        {
            return stations[idx0];
        }
        SplineStationFrame interp = stations[idx0];
        interp.arcLength = clamped;
        interp.position = stations[idx0].position + (stations[idx1].position - stations[idx0].position) * t;
        interp.tangent = stations[idx0].tangent + (stations[idx1].tangent - stations[idx0].tangent) * t;
        if ( interp.tangent.Normalize() <= 1e-12 )
        {
            interp.tangent = stations[idx0].tangent;
        }
        stepBishopFrame(
            stations[idx0].position, stations[idx0].tangent, stations[idx0].binormal,
            interp.position, interp.tangent, interp.normal, interp.binormal);
        return interp;
    };

    Level candidate = level;
    const double ppu = levelPixelPerUnit(candidate);
    std::vector<std::int32_t> allCreated{};

    const double totalTiledRawLength = prefabSpanFwd * static_cast<double>(options.tileCount);
    const double arcScale = options.stretchToSplineLength ? (totalArc / totalTiledRawLength) : 1.0;

    for ( std::int32_t tile = 0; tile < options.tileCount; ++tile )
    {
        for ( const Sector& srcSec : scratch.sectors )
        {
            std::vector<TVector> deformedPts{};
            deformedPts.reserve(srcSec.vertices.size());
            for ( const Vertex& v : srcSec.vertices )
            {
                const auto loc = extractLocal(v);
                const double rawOffset = static_cast<double>(tile) * prefabSpanFwd + (loc[0] - minFwd);
                const double s = std::clamp(rawOffset * arcScale, 0.0, totalArc);
                const SplineStationFrame fr = evalFrameAtArc(s);
                const double xLat = loc[1] - midLat;
                const double zUp = loc[2] - midUp;
                deformedPts.push_back(fr.position + fr.normal * xLat + fr.binormal * zUp);
            }

            // Build strictly convex, strictly planar deformed sector from deformedPts
            // while preserving source materials/flags by matching face normals.
            Sector& dst = candidate.newSector();
            const std::int32_t dstIdx = static_cast<std::int32_t>(candidate.sectors.size() - 1u);
            dst.flags = srcSec.flags;
            dst.ambient = srcSec.ambient;
            dst.extraLight = srcSec.extraLight;
            dst.tint = srcSec.tint;
            dst.sound = srcSec.sound;
            dst.soundVolume = srcSec.soundVolume;

            TVector secCenter{};
            for ( const TVector& p : deformedPts )
            {
                dst.addVertex(p.x, p.y, p.z);
                secCenter = secCenter + p;
            }
            secCenter = secCenter * (1.0 / static_cast<double>(std::max<std::size_t>(1u, deformedPts.size())));

            // First try direct topology transfer (triangulating any warped >= 4-gon faces)
            for ( const Surface& srcSurf : srcSec.surfaces )
            {
                if ( srcSurf.vertices.size() < 3 )
                {
                    continue;
                }
                const std::string matName = srcSurf.material.empty() ? "dflt.mat" : srcSurf.material;
                const std::int32_t matIdx = ensureMaterialIndex(candidate, matName);

                Surface direct = srcSurf;
                direct.adjoin.reset();
                direct.nAdj = -1;
                direct.material = matName;
                direct.nMat = matIdx;
                direct.normal = surfaceCalcNormalNewell(dst, direct);
                const Vertex& v0 = dst.vertices[static_cast<std::size_t>(direct.vertices.front())];
                if ( direct.normal.Dot(secCenter.x - v0.x, secCenter.y - v0.y, secCenter.z - v0.z) < 0.0 )
                {
                    std::reverse(direct.vertices.begin(), direct.vertices.end());
                    std::reverse(direct.texVertices.begin(), direct.texVertices.end());
                    direct.normal = surfaceCalcNormalNewell(dst, direct);
                }
                surfaceCheckIfFloor(direct);

                if ( direct.vertices.size() == 3
                    || (direct.vertices.size() <= static_cast<std::size_t>(kMaxRetailCorners)
                        && surfaceIsPlanar(dst, direct)
                        && surfaceIsConvex(dst, direct)
                        && minSignedDistanceToSectorVertices(dst, direct) >= -1e-6) )
                {
                    (void)surfaceApplyNewFaceUv(ppu, dst, direct);
                    dst.addSurface(std::move(direct));
                }
                else if ( direct.vertices.size() == 4 )
                {
                    const auto vA = direct.vertices[0];
                    const auto vB = direct.vertices[1];
                    const auto vC = direct.vertices[2];
                    const auto vD = direct.vertices[3];
                    const Surface ac1 = makeConfiguredSurface(
                        candidate, dst, { vA, vB, vC }, std::vector<TexVertex>(3), secCenter, matName, {}, matIdx, matIdx);
                    const Surface ac2 = makeConfiguredSurface(
                        candidate, dst, { vA, vC, vD }, std::vector<TexVertex>(3), secCenter, matName, {}, matIdx, matIdx);
                    const double scoreAC = std::min(
                        minSignedDistanceToSectorVertices(dst, ac1), minSignedDistanceToSectorVertices(dst, ac2));

                    const Surface bd1 = makeConfiguredSurface(
                        candidate, dst, { vA, vB, vD }, std::vector<TexVertex>(3), secCenter, matName, {}, matIdx, matIdx);
                    const Surface bd2 = makeConfiguredSurface(
                        candidate, dst, { vB, vC, vD }, std::vector<TexVertex>(3), secCenter, matName, {}, matIdx, matIdx);
                    const double scoreBD = std::min(
                        minSignedDistanceToSectorVertices(dst, bd1), minSignedDistanceToSectorVertices(dst, bd2));

                    Surface t1 = (scoreAC >= scoreBD) ? ac1 : bd1;
                    Surface t2 = (scoreAC >= scoreBD) ? ac2 : bd2;
                    (void)surfaceApplyNewFaceUv(ppu, dst, t1);
                    (void)surfaceApplyNewFaceUv(ppu, dst, t2);
                    dst.addSurface(std::move(t1));
                    dst.addSurface(std::move(t2));
                    ++out.triangulatedSideQuads;
                }
                else
                {
                    // Fan-triangulate >4 warped polygon
                    for ( std::size_t c = 1; c + 1u < direct.vertices.size(); ++c )
                    {
                        Surface tri = makeConfiguredSurface(
                            candidate, dst,
                            { direct.vertices[0], direct.vertices[c], direct.vertices[c + 1u] },
                            std::vector<TexVertex>(3), secCenter, matName, {}, matIdx, matIdx);
                        (void)surfaceApplyNewFaceUv(ppu, dst, tri);
                        dst.addSurface(std::move(tri));
                    }
                    ++out.triangulatedSideQuads;
                }
            }

            // If nonlinear curvature caused any face to become slightly non-supporting, rebuild from 3D convex hull
            bool valid = sectorIsConvex(dst);
            for ( const Surface& s : dst.surfaces )
            {
                if ( s.vertices.size() > static_cast<std::size_t>(kMaxRetailCorners)
                    || !surfaceIsPlanar(dst, s) || !surfaceIsConvex(dst, s) )
                {
                    valid = false;
                    break;
                }
            }
            if ( !valid )
            {
                const std::vector<HullFace> hull = computeCleanConvexHullFaces(deformedPts);
                if ( hull.size() < 4u )
                {
                    out.error = "Deformed prefab sector collapsed under spline curvature.";
                    return out;
                }
                dst.surfaces.clear();
                const std::string fallbackMat = srcSec.surfaces.empty() || srcSec.surfaces.front().material.empty()
                    ? "dflt.mat"
                    : srcSec.surfaces.front().material;
                const std::int32_t fallbackMatIdx = ensureMaterialIndex(candidate, fallbackMat);
                for ( const HullFace& hf : hull )
                {
                    Surface hs = makeConfiguredSurface(
                        candidate, dst, hf.vertices, std::vector<TexVertex>(hf.vertices.size()),
                        secCenter, fallbackMat, {}, fallbackMatIdx, fallbackMatIdx);
                    (void)surfaceApplyNewFaceUv(ppu, dst, hs);
                    dst.addSurface(std::move(hs));
                }
                if ( !sectorIsConvex(dst) )
                {
                    out.error = "Deformed prefab convex hull failed strict sector validation.";
                    return out;
                }
            }

            for ( std::size_t f = 0; f < dst.surfaces.size(); ++f )
            {
                dst.surfaces[f].num = static_cast<std::int32_t>(f);
            }
            allCreated.push_back(dstIdx);
        }
    }

    // Adjoin matching portals among all newly created bent sectors
    if ( allCreated.size() >= 2u )
    {
        (void)levelConnectSectorSurfaceCandidates(candidate, allCreated, allCreated);
        for ( const std::int32_t secIdx : allCreated )
        {
            for ( const Surface& s : candidate.sectors[static_cast<std::size_t>(secIdx)].surfaces )
            {
                if ( s.adjoin.has_value() && s.adjoin->sector > secIdx )
                {
                    ++out.adjoinCount;
                }
            }
        }
    }

    out.createdSectors = std::move(allCreated);
    level = std::move(candidate);
    out.ok = true;
    return out;
}

SplineCorridorResult levelBendPrefabAlongSpline(
    Level& level,
    const std::span<const std::int32_t> sourceSectors,
    const SplineCurve3D& curve,
    const SplinePrefabBendOptions& options)
{
    SplineCorridorResult out{};
    std::vector<std::int32_t> sorted(sourceSectors.begin(), sourceSectors.end());
    std::sort(sorted.begin(), sorted.end());
    sorted.erase(std::unique(sorted.begin(), sorted.end()), sorted.end());
    const auto prefabOpt = makePrefab(level, sorted);
    if ( !prefabOpt.has_value() )
    {
        out.error = "Failed to capture source sectors as a valid Prefab.";
        return out;
    }
    return levelBendPrefabAlongSpline(level, *prefabOpt, curve, options);
}

ModelSectorClipResult levelBuildSplineWalkstructTube(
    Level& level,
    const SplineCorridorOptions& options)
{
    ModelSectorClipResult fail{};
    if ( options.crossSectionSides < 3 || options.crossSectionSides > kMaxRetailCorners
        || !(options.width > 0.01) || !(options.height > 0.01)
        || !(options.textureDimensions.width > 0.0) || !(options.textureDimensions.height > 0.0) )
    {
        fail.error = "Invalid spline walkstruct tube dimensions.";
        return fail;
    }

    double totalArc = 0.0;
    double minRadius = std::numeric_limits<double>::infinity();
    const auto stationsOpt = sampleSplineBishopFrames(
        options.curve, options.segments, &totalArc, &minRadius, &fail.error);
    if ( !stationsOpt.has_value() )
    {
        return fail;
    }
    if ( minRadius <= options.width * 0.5 + 1e-6 )
    {
        fail.error = "Spline inner radius of curvature (<= width / 2) causes tube self-intersection.";
        return fail;
    }

    const std::vector<SplineStationFrame>& stations = *stationsOpt;
    const std::int32_t M = options.crossSectionSides;
    const CrossSectionProfile outerProfile = buildCrossSectionProfile(
        M, options.width, options.height, options.crossSectionPhaseDegrees);

    const double ppu = levelPixelPerUnit(level);
    const std::int32_t uRepeats = std::max<std::int32_t>(
        1, static_cast<std::int32_t>(std::lround((outerProfile.perimeter * ppu) / options.textureDimensions.width)));

    assets::Model3do pipe{};
    pipe.version = 2.3;
    pipe.hierarchyTransformsApplied = false;
    pipe.geosetCount = 1;
    const std::string mat = options.wallMaterial.empty() ? "dflt.mat" : options.wallMaterial;
    pipe.materials = { mat };

    assets::Model3doMesh mesh{};
    mesh.name = "spline_tube";
    mesh.geo = 4;
    mesh.light = 3;
    mesh.tex = 1;

    // Emit (segments + 1) rings of (M + 1) UV-seam vertices so U wraps cleanly 0 -> uRepeats
    const std::int32_t ringStride = M + 1;
    for ( std::size_t s = 0; s < stations.size(); ++s )
    {
        const SplineStationFrame& st = stations[s];
        const float vCoord = static_cast<float>((st.arcLength * ppu) / options.textureDimensions.height);
        for ( std::int32_t m = 0; m <= M; ++m )
        {
            const TVector2& c = outerProfile.points[static_cast<std::size_t>(m % M)];
            const TVector p = (options.curve.closedLoop && s + 1u == stations.size())
                ? (stations.front().position + stations.front().normal * c.x + stations.front().binormal * c.y)
                : (st.position + st.normal * c.x + st.binormal * c.y);

            assets::Model3doVertex mv{};
            mv.x = p.x;
            mv.y = p.y;
            mv.z = p.z;
            mv.color = ColorWhite;
            mesh.vertices.push_back(mv);

            TVector outNorm = p - st.position;
            if ( outNorm.Normalize() <= 1e-12 )
            {
                outNorm = st.binormal;
            }
            mesh.vertexNormals.push_back(outNorm);

            assets::Model3doTexVertex tv{};
            tv.u = static_cast<float>(outerProfile.cumulativeFraction[static_cast<std::size_t>(m)]
                * static_cast<double>(uRepeats));
            tv.v = vCoord;
            mesh.texVertices.push_back(tv);
        }
    }

    auto addOutwardTri = [&](const std::int32_t i0, const std::int32_t i1, const std::int32_t i2, const TVector& axisCenter)
    {
        assets::Model3doFace f{};
        f.material = 0;
        f.geo = 4;
        f.light = 3;
        f.tex = 1;
        f.extraLight = { 0.0f, 0.0f, 0.0f, 1.0f };
        f.vertices = { i0, i1, i2 };
        f.texVertices = { i0, i1, i2 };

        const auto& a = mesh.vertices[static_cast<std::size_t>(i0)];
        const auto& b = mesh.vertices[static_cast<std::size_t>(i1)];
        const auto& c = mesh.vertices[static_cast<std::size_t>(i2)];
        TVector n = TVector::Create(b.x - a.x, b.y - a.y, b.z - a.z)
                        .Cross(TVector::Create(c.x - a.x, c.y - a.y, c.z - a.z));
        if ( n.Normalize() <= 1e-12 )
        {
            return;
        }
        const TVector fromAxis{ a.x - axisCenter.x, a.y - axisCenter.y, a.z - axisCenter.z };
        if ( n.Dot(fromAxis) < 0.0 )
        {
            std::swap(f.vertices[1], f.vertices[2]);
            std::swap(f.texVertices[1], f.texVertices[2]);
            n = -n;
        }
        mesh.faces.push_back(std::move(f));
        mesh.faceNormals.push_back(n);
    };

    for ( std::int32_t seg = 0; seg < options.segments; ++seg )
    {
        const TVector midCenter = (stations[static_cast<std::size_t>(seg)].position
            + stations[static_cast<std::size_t>(seg + 1)].position) * 0.5;
        const std::int32_t base0 = seg * ringStride;
        const std::int32_t base1 = (seg + 1) * ringStride;
        for ( std::int32_t m = 0; m < M; ++m )
        {
            const std::int32_t a = base0 + m;
            const std::int32_t b = base0 + m + 1;
            const std::int32_t c = base1 + m + 1;
            const std::int32_t d = base1 + m;
            addOutwardTri(a, b, c, midCenter);
            addOutwardTri(a, c, d, midCenter);
        }
    }

    // Cap open tube ends outward so solid walkstruct pipe has closed exterior shell
    if ( !options.curve.closedLoop )
    {
        const TVector startInside = stations.front().position + stations.front().tangent * 0.1;
        for ( std::int32_t m = 1; m + 1 < M; ++m )
        {
            addOutwardTri(0, m, m + 1, startInside);
        }
        const std::int32_t lastBase = options.segments * ringStride;
        const TVector endInside = stations.back().position - stations.back().tangent * 0.1;
        for ( std::int32_t m = 1; m + 1 < M; ++m )
        {
            addOutwardTri(lastBase, lastBase + m, lastBase + m + 1, endInside);
        }
    }

    double maxRad = 0.0;
    for ( const auto& v : mesh.vertices )
    {
        maxRad = std::max(maxRad, std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z));
    }
    mesh.radius = maxRad;
    mesh.authoredRadius = maxRad;
    pipe.radius = maxRad;
    pipe.authoredModelRadius = maxRad;
    pipe.meshes.push_back(std::move(mesh));

    assets::Model3doNode root{};
    root.id = 0;
    root.type = 1;
    root.mesh = 0;
    root.parent = -1;
    root.name = "root";
    pipe.nodes.push_back(std::move(root));

    ModelSectorClipOptions clipOpts{};
    clipOpts.sectors = options.clipSectors;
    clipOpts.maxVerticesPerMesh = 500;
    clipOpts.maxTexVerticesPerMesh = 700;
    clipOpts.maxFacesPerMesh = 500;
    clipOpts.sortWalkableFacesFirst = true;
    clipOpts.namePrefix = options.walkstructNamePrefix.empty() ? "spline_tube" : options.walkstructNamePrefix;
    clipOpts.placeThings = options.placeWalkstructThings;
    clipOpts.templateParent = "_walkstruct";
    clipOpts.collide = 3;

    return clipModelToSectorPlanes(level, pipe, clipOpts);
}

} // namespace sed::level
