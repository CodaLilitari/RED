#include "sed/level/surface_shell_tools.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <map>
#include <numbers>
#include <set>
#include <utility>

#include "sed/level/cleave.hpp"
#include "sed/level/geometry.hpp"
#include "sed/level/surface_validation.hpp"
#include "sed/level/transform.hpp"

namespace sed::level
{

namespace
{

struct Vec2
{
    double x{};
    double y{};
};

double cross2D(const Vec2& a, const Vec2& b) noexcept
{
    return a.x * b.y - a.y * b.x;
}

double polygonSignedArea2D(const std::vector<Vec2>& poly) noexcept
{
    if (poly.size() < 3)
    {
        return 0.0;
    }
    double sum = 0.0;
    for (std::size_t i = 0; i < poly.size(); ++i)
    {
        sum += cross2D(poly[i], poly[(i + 1) % poly.size()]);
    }
    return 0.5 * sum;
}

bool buildFacePlaneBasis(
    const Sector& sec,
    const Surface& surf,
    std::vector<TVector>& outVerts3D,
    TVector& outInwardNormal,
    TVector& outOrigin,
    TVector& outU,
    TVector& outV,
    std::vector<Vec2>& outVerts2D) noexcept
{
    outVerts3D.clear();
    outVerts2D.clear();
    const std::size_t n = surf.vertices.size();
    if (n < 3 || n > kMaxRetailSurfaceVertices)
    {
        return false;
    }
    outVerts3D.reserve(n);
    for (const std::int32_t vi : surf.vertices)
    {
        if (vi < 0 || static_cast<std::size_t>(vi) >= sec.vertices.size())
        {
            return false;
        }
        const Vertex& v = sec.vertices[static_cast<std::size_t>(vi)];
        if (!std::isfinite(v.x) || !std::isfinite(v.y) || !std::isfinite(v.z))
        {
            return false;
        }
        outVerts3D.push_back({ v.x, v.y, v.z });
    }

    TVector normal = surf.normal;
    double nLen = normal.Length();
    if (!std::isfinite(nLen) || nLen < 1e-6)
    {
        normal = surfaceCalcNormalNewell(sec, surf);
        nLen = normal.Length();
        if (!std::isfinite(nLen) || nLen < 1e-6)
        {
            return false;
        }
    }
    outInwardNormal = normal.Scaled(1.0 / nLen);

    // Choose tangent basis (outU, outV) with outU x outV == outInwardNormal so 2D winding matches 3D Newell winding.
    const TVector refAxis = (std::abs(outInwardNormal.z) < 0.85)
        ? TVector{ 0.0, 0.0, 1.0 }
        : TVector{ 1.0, 0.0, 0.0 };
    outU = refAxis.Cross(outInwardNormal).Normalized();
    if (outU.LengthSqr() < 0.5)
    {
        outU = TVector{ 0.0, 1.0, 0.0 }.Cross(outInwardNormal).Normalized();
    }
    outV = outInwardNormal.Cross(outU).Normalized();
    outOrigin = outVerts3D[0];

    outVerts2D.resize(n);
    for (std::size_t i = 0; i < n; ++i)
    {
        const TVector rel = outVerts3D[i].Sub(outOrigin);
        outVerts2D[i] = { rel.Dot(outU), rel.Dot(outV) };
    }
    return true;
}

bool isConvex2D(const std::vector<Vec2>& poly, const double areaSign) noexcept
{
    const std::size_t n = poly.size();
    if (n < 3)
    {
        return false;
    }
    for (std::size_t i = 0; i < n; ++i)
    {
        const Vec2& a = poly[i];
        const Vec2& b = poly[(i + 1) % n];
        const Vec2& c = poly[(i + 2) % n];
        const Vec2 e1{ b.x - a.x, b.y - a.y };
        const Vec2 e2{ c.x - b.x, c.y - b.y };
        const double l1 = std::hypot(e1.x, e1.y);
        const double l2 = std::hypot(e2.x, e2.y);
        if (l1 <= 1e-7 || l2 <= 1e-7)
        {
            return false;
        }
        const double turn = cross2D(e1, e2) * areaSign;
        if (turn < -1e-7 * l1 * l2)
        {
            return false;
        }
    }
    return true;
}

// Evaluates affine UV + triangle-fan barycentric RGBA color at an interior 2D point `q` of `poly2d`.
TexVertex interpolateSurfaceTexVertex2D(
    const std::vector<Vec2>& poly2d,
    const std::vector<TexVertex>& srcTv,
    const Vec2& q) noexcept
{
    TexVertex out{};
    if (poly2d.size() < 3 || srcTv.size() != poly2d.size())
    {
        return out;
    }

    // 1. Fit exact affine map (u, v) = A * (x, y) + b from a well-conditioned triangle (0, bestK, bestM).
    std::size_t bestK = 1;
    std::size_t bestM = 2;
    double bestDet = 0.0;
    const Vec2 p0 = poly2d[0];
    for (std::size_t k = 1; k + 1 < poly2d.size(); ++k)
    {
        for (std::size_t m = k + 1; m < poly2d.size(); ++m)
        {
            const Vec2 ek{ poly2d[k].x - p0.x, poly2d[k].y - p0.y };
            const Vec2 em{ poly2d[m].x - p0.x, poly2d[m].y - p0.y };
            const double det = std::abs(cross2D(ek, em));
            if (det > bestDet)
            {
                bestDet = det;
                bestK = k;
                bestM = m;
            }
        }
    }

    if (bestDet > 1e-12)
    {
        const Vec2 ek{ poly2d[bestK].x - p0.x, poly2d[bestK].y - p0.y };
        const Vec2 em{ poly2d[bestM].x - p0.x, poly2d[bestM].y - p0.y };
        const double rawDet = cross2D(ek, em);
        const Vec2 dq{ q.x - p0.x, q.y - p0.y };
        const double alpha = (dq.x * em.y - dq.y * em.x) / rawDet;
        const double beta = (ek.x * dq.y - ek.y * dq.x) / rawDet;
        out.u = static_cast<float>(
            srcTv[0].u + alpha * (srcTv[bestK].u - srcTv[0].u) + beta * (srcTv[bestM].u - srcTv[0].u));
        out.v = static_cast<float>(
            srcTv[0].v + alpha * (srcTv[bestK].v - srcTv[0].v) + beta * (srcTv[bestM].v - srcTv[0].v));
    }
    else
    {
        out.u = srcTv[0].u;
        out.v = srcTv[0].v;
    }

    // 2. Interpolate all 4 channels (r, g, b, a) across the polygon's triangle fan (0, k, k+1)
    // so both scalar W (stored in alpha) and MotS RGB corner lights stay continuous.
    bool matchedTri = false;
    for (std::size_t k = 1; k + 1 < poly2d.size(); ++k)
    {
        const Vec2& a = poly2d[0];
        const Vec2& b = poly2d[k];
        const Vec2& c = poly2d[k + 1];
        const double denom = (b.y - c.y) * (a.x - c.x) + (c.x - b.x) * (a.y - c.y);
        if (std::abs(denom) <= 1e-12)
        {
            continue;
        }
        const double w0 = ((b.y - c.y) * (q.x - c.x) + (c.x - b.x) * (q.y - c.y)) / denom;
        const double wk = ((c.y - a.y) * (q.x - c.x) + (a.x - c.x) * (q.y - c.y)) / denom;
        const double wk1 = 1.0 - w0 - wk;
        if (w0 >= -1e-4 && wk >= -1e-4 && wk1 >= -1e-4)
        {
            out.color.r = static_cast<float>(w0 * srcTv[0].color.r + wk * srcTv[k].color.r + wk1 * srcTv[k + 1].color.r);
            out.color.g = static_cast<float>(w0 * srcTv[0].color.g + wk * srcTv[k].color.g + wk1 * srcTv[k + 1].color.g);
            out.color.b = static_cast<float>(w0 * srcTv[0].color.b + wk * srcTv[k].color.b + wk1 * srcTv[k + 1].color.b);
            out.color.a = static_cast<float>(w0 * srcTv[0].color.a + wk * srcTv[k].color.a + wk1 * srcTv[k + 1].color.a);
            matchedTri = true;
            break;
        }
    }
    if (!matchedTri)
    {
        out.color = srcTv[0].color;
    }
    return out;
}

bool computeInsetPolygon2D(
    const std::vector<Vec2>& outer2d,
    const InPlaneInsetOptions& options,
    std::vector<Vec2>& outInner2d,
    std::string& outError)
{
    const std::size_t n = outer2d.size();
    const double signedArea = polygonSignedArea2D(outer2d);
    if (std::abs(signedArea) <= 1e-9)
    {
        outError = "target surface has degenerate area";
        return false;
    }
    const double orient = signedArea > 0.0 ? 1.0 : -1.0;
    if (!isConvex2D(outer2d, orient))
    {
        outError = "target surface is not strictly convex";
        return false;
    }

    outInner2d.resize(n);
    if (options.mode == InPlaneInsetMode::CentroidScale)
    {
        if (!std::isfinite(options.scaleFactor) || options.scaleFactor <= 1e-4 || options.scaleFactor >= 1.0 - 1e-4)
        {
            outError = "scaleFactor must lie strictly inside (0, 1)";
            return false;
        }
        Vec2 center{};
        for (const Vec2& p : outer2d)
        {
            center.x += p.x;
            center.y += p.y;
        }
        center.x /= static_cast<double>(n);
        center.y /= static_cast<double>(n);
        for (std::size_t i = 0; i < n; ++i)
        {
            outInner2d[i] = {
                center.x + (outer2d[i].x - center.x) * options.scaleFactor,
                center.y + (outer2d[i].y - center.y) * options.scaleFactor
            };
        }
    }
    else
    {
        const double d = options.setback;
        if (!std::isfinite(d) || d <= 1e-5)
        {
            outError = "setback must be finite and positive";
            return false;
        }

        std::vector<Vec2> inwardEdgeNormals(n);
        std::vector<Vec2> edgeDirs(n);
        std::vector<double> edgeLengths(n);
        for (std::size_t i = 0; i < n; ++i)
        {
            const Vec2& a = outer2d[i];
            const Vec2& b = outer2d[(i + 1) % n];
            const double dx = b.x - a.x;
            const double dy = b.y - a.y;
            const double len = std::hypot(dx, dy);
            if (len <= 1e-7)
            {
                outError = "degenerate outer polygon edge";
                return false;
            }
            edgeLengths[i] = len;
            edgeDirs[i] = { dx / len, dy / len };
            // For CCW (orient > 0), inward normal is (-ey, ex); for CW (orient < 0), (ey, -ex).
            inwardEdgeNormals[i] = { -orient * edgeDirs[i].y, orient * edgeDirs[i].x };
        }

        for (std::size_t i = 0; i < n; ++i)
        {
            const Vec2& nPrev = inwardEdgeNormals[(i + n - 1) % n];
            const Vec2& nCurr = inwardEdgeNormals[i];
            const double denom = 1.0 + (nPrev.x * nCurr.x + nPrev.y * nCurr.y);
            if (denom <= 1e-6)
            {
                outError = "polygon has degenerate 180-degree spike";
                return false;
            }
            outInner2d[i] = {
                outer2d[i].x + (nPrev.x + nCurr.x) * (d / denom),
                outer2d[i].y + (nPrev.y + nCurr.y) * (d / denom)
            };
        }

        // Refuse at or past the first straight-skeleton edge-collapse event!
        for (std::size_t i = 0; i < n; ++i)
        {
            const Vec2 innerEdge{
                outInner2d[(i + 1) % n].x - outInner2d[i].x,
                outInner2d[(i + 1) % n].y - outInner2d[i].y
            };
            const double projLen = innerEdge.x * edgeDirs[i].x + innerEdge.y * edgeDirs[i].y;
            if (projLen <= 1e-3)
            {
                outError = "setback exceeds first edge-collapse limit";
                return false;
            }
            // Every inner vertex must satisfy every shifted half-plane (q - p_j) . n_j >= d - eps.
            for (std::size_t j = 0; j < n; ++j)
            {
                const double distIn = (outInner2d[i].x - outer2d[j].x) * inwardEdgeNormals[j].x
                    + (outInner2d[i].y - outer2d[j].y) * inwardEdgeNormals[j].y;
                if (distIn < d - 1e-5)
                {
                    outError = "setback causes non-adjacent edge self-intersection";
                    return false;
                }
            }
        }
    }

    if (std::abs(polygonSignedArea2D(outInner2d)) <= 1e-8 || !isConvex2D(outInner2d, orient))
    {
        outError = "resulting inner polygon is degenerate or non-convex";
        return false;
    }
    return true;
}

void ensureSurfaceOrientedToward(
    const Sector& sec,
    Surface& surf,
    const TVector& interiorPoint) noexcept
{
    if (surf.vertices.size() < 3)
    {
        return;
    }
    TVector n = surfaceCalcNormalNewell(sec, surf);
    if (n.LengthSqr() <= 1e-16)
    {
        return;
    }
    const Vertex& v0 = sec.vertices[static_cast<std::size_t>(surf.vertices[0])];
    const TVector toInterior{ interiorPoint.x - v0.x, interiorPoint.y - v0.y, interiorPoint.z - v0.z };
    if (n.Dot(toInterior) < 0.0)
    {
        std::reverse(surf.vertices.begin() + 1, surf.vertices.end());
        if (surf.texVertices.size() == surf.vertices.size())
        {
            std::reverse(surf.texVertices.begin() + 1, surf.texVertices.end());
        }
        n = n.Scaled(-1.0);
    }
    surf.normal = n.Normalized();
    surfaceCheckIfFloor(surf);
}

Surface makeSolidSurfaceForSector(
    const Level& level,
    const Sector& sec,
    std::vector<std::int32_t> verts,
    const TVector& interiorPoint,
    const std::string& materialName)
{
    Surface surf{};
    surf.surfaceFlags = SF_Collision;
    surf.faceFlags = 0;
    surf.geo = 4;
    surf.light = 3;
    surf.tex = 1;
    surf.material = materialName.empty() ? "dflt.mat" : materialName;
    surf.uScale = 1.0f;
    surf.vScale = 1.0f;
    surf.vertices = std::move(verts);
    surf.texVertices.assign(surf.vertices.size(), TexVertex{});
    ensureSurfaceOrientedToward(sec, surf, interiorPoint);
    (void)surfaceApplyNewFaceUv(levelPixelPerUnit(level), sec, surf);
    return surf;
}

void renumberSectorSurfaces(Sector& sec) noexcept
{
    for (std::size_t i = 0; i < sec.surfaces.size(); ++i)
    {
        sec.surfaces[i].num = static_cast<std::int32_t>(i);
    }
}

// Exact 3x3 symmetric Jacobi eigensolver for SVD/normal-equations miter solves: A = Q * diag(d) * Q^T.
void jacobiEigenSymmetric3x3(
    std::array<std::array<double, 3>, 3> a,
    std::array<double, 3>& evals,
    std::array<std::array<double, 3>, 3>& evecs) noexcept
{
    evecs = { {
        { 1.0, 0.0, 0.0 },
        { 0.0, 1.0, 0.0 },
        { 0.0, 0.0, 1.0 }
    } };

    for (int iter = 0; iter < 32; ++iter)
    {
        int p = 0;
        int q = 1;
        double maxOff = std::abs(a[0][1]);
        if (std::abs(a[0][2]) > maxOff)
        {
            maxOff = std::abs(a[0][2]);
            p = 0;
            q = 2;
        }
        if (std::abs(a[1][2]) > maxOff)
        {
            maxOff = std::abs(a[1][2]);
            p = 1;
            q = 2;
        }
        if (maxOff <= 1e-15)
        {
            break;
        }

        const double app = a[static_cast<std::size_t>(p)][static_cast<std::size_t>(p)];
        const double aqq = a[static_cast<std::size_t>(q)][static_cast<std::size_t>(q)];
        const double apq = a[static_cast<std::size_t>(p)][static_cast<std::size_t>(q)];
        const double tau = (aqq - app) / (2.0 * apq);
        const double t = (tau >= 0.0)
            ? 1.0 / (tau + std::sqrt(1.0 + tau * tau))
            : -1.0 / (-tau + std::sqrt(1.0 + tau * tau));
        const double c = 1.0 / std::sqrt(1.0 + t * t);
        const double s = t * c;

        for (std::size_t r = 0; r < 3; ++r)
        {
            if (static_cast<int>(r) == p || static_cast<int>(r) == q)
            {
                continue;
            }
            const double arp = a[r][static_cast<std::size_t>(p)];
            const double arq = a[r][static_cast<std::size_t>(q)];
            a[r][static_cast<std::size_t>(p)] = a[static_cast<std::size_t>(p)][r] = c * arp - s * arq;
            a[r][static_cast<std::size_t>(q)] = a[static_cast<std::size_t>(q)][r] = s * arp + c * arq;
        }
        a[static_cast<std::size_t>(p)][static_cast<std::size_t>(p)] = app - t * apq;
        a[static_cast<std::size_t>(q)][static_cast<std::size_t>(q)] = aqq + t * apq;
        a[static_cast<std::size_t>(p)][static_cast<std::size_t>(q)] = 0.0;
        a[static_cast<std::size_t>(q)][static_cast<std::size_t>(p)] = 0.0;

        for (std::size_t r = 0; r < 3; ++r)
        {
            const double vrp = evecs[r][static_cast<std::size_t>(p)];
            const double vrq = evecs[r][static_cast<std::size_t>(q)];
            evecs[r][static_cast<std::size_t>(p)] = c * vrp - s * vrq;
            evecs[r][static_cast<std::size_t>(q)] = s * vrp + c * vrq;
        }
    }
    evals = { a[0][0], a[1][1], a[2][2] };
}

TVector solveLeastSquaresMiterOffset(
    const std::vector<TVector>& unitOutwardNormals,
    const double thickness,
    const double maxMiterMultiple) noexcept
{
    if (unitOutwardNormals.empty())
    {
        return {};
    }

    // Deduplicate nearly identical face normals at the vertex so face fan tessellation never biases weights.
    std::vector<TVector> uniqueNormals;
    for (const TVector& n : unitOutwardNormals)
    {
        bool dup = false;
        for (const TVector& u : uniqueNormals)
        {
            if (n.Dot(u) > 1.0 - 1e-6)
            {
                dup = true;
                break;
            }
        }
        if (!dup)
        {
            uniqueNormals.push_back(n);
        }
    }

    std::array<std::array<double, 3>, 3> ata{};
    std::array<double, 3> atb{ 0.0, 0.0, 0.0 };
    for (const TVector& n : uniqueNormals)
    {
        const std::array<double, 3> v{ n.x, n.y, n.z };
        for (std::size_t i = 0; i < 3; ++i)
        {
            atb[i] += v[i] * thickness;
            for (std::size_t j = 0; j < 3; ++j)
            {
                ata[i][j] += v[i] * v[j];
            }
        }
    }

    std::array<double, 3> evals{};
    std::array<std::array<double, 3>, 3> evecs{};
    jacobiEigenSymmetric3x3(ata, evals, evecs);

    const double maxLambda = std::max({ evals[0], evals[1], evals[2], 0.0 });
    if (maxLambda <= 1e-12)
    {
        return uniqueNormals.front().Scaled(thickness);
    }

    std::array<double, 3> sol{ 0.0, 0.0, 0.0 };
    const double cutoff = 1e-5 * maxLambda;
    for (std::size_t k = 0; k < 3; ++k)
    {
        if (evals[k] <= cutoff)
        {
            continue;
        }
        const double qDotB = evecs[0][k] * atb[0] + evecs[1][k] * atb[1] + evecs[2][k] * atb[2];
        const double coeff = qDotB / evals[k];
        sol[0] += coeff * evecs[0][k];
        sol[1] += coeff * evecs[1][k];
        sol[2] += coeff * evecs[2][k];
    }

    TVector d{ sol[0], sol[1], sol[2] };
    const double maxLen = std::max(1.0, maxMiterMultiple) * std::abs(thickness);
    const double len = d.Length();
    if (len > maxLen && len > 1e-12)
    {
        d = d.Scaled(maxLen / len);
    }
    return d;
}

} // namespace

InPlaneInsetResult levelInsetSurfaceInPlane(
    Level& level,
    const SurfaceRef target,
    const InPlaneInsetOptions& options)
{
    InPlaneInsetResult result{};
    if (target.sector < 0 || static_cast<std::size_t>(target.sector) >= level.sectors.size())
    {
        result.error = "target sector out of range";
        return result;
    }
    Sector& checkSec = level.sectors[static_cast<std::size_t>(target.sector)];
    if (target.surface < 0 || static_cast<std::size_t>(target.surface) >= checkSec.surfaces.size())
    {
        result.error = "target surface out of range";
        return result;
    }
    const Surface& origTarget = checkSec.surfaces[static_cast<std::size_t>(target.surface)];
    if (origTarget.vertices.size() < 3 || origTarget.vertices.size() > kMaxRetailSurfaceVertices
        || origTarget.texVertices.size() != origTarget.vertices.size())
    {
        result.error = "target surface must have 3..24 paired vertices and texVertices";
        return result;
    }
    if (!surfaceIsPlanarAsStored(checkSec, origTarget) || !surfaceIsConvexAsStored(checkSec, origTarget))
    {
        result.error = "target surface must be planar and convex";
        return result;
    }

    if (origTarget.adjoin.has_value() && !options.insetAdjoinPair)
    {
        result.error = "target surface is adjoined; enable insetAdjoinPair to frame both sides safely";
        return result;
    }

    std::vector<TVector> outer3d;
    TVector inwardN{}, origin{}, uAxis{}, vAxis{};
    std::vector<Vec2> outer2d;
    if (!buildFacePlaneBasis(checkSec, origTarget, outer3d, inwardN, origin, uAxis, vAxis, outer2d))
    {
        result.error = "failed to build plane basis for target surface";
        return result;
    }

    std::vector<Vec2> inner2d;
    if (!computeInsetPolygon2D(outer2d, options, inner2d, result.error))
    {
        return result;
    }

    const std::size_t n = outer2d.size();
    std::vector<TVector> inner3d(n);
    std::vector<TexVertex> innerTv(n);
    for (std::size_t i = 0; i < n; ++i)
    {
        inner3d[i] = origin.Add(uAxis.Scaled(inner2d[i].x)).Add(vAxis.Scaled(inner2d[i].y));
        innerTv[i] = interpolateSurfaceTexVertex2D(outer2d, origTarget.texVertices, inner2d[i]);
    }

    // Validate optional paired portal BEFORE mutating anything.
    std::optional<SurfaceRef> mirrorRef;
    std::vector<std::size_t> mirrorToTargetCorner;
    std::vector<TexVertex> mirrorInnerTv;
    if (origTarget.adjoin.has_value())
    {
        mirrorRef = *origTarget.adjoin;
        if (mirrorRef->sector < 0 || static_cast<std::size_t>(mirrorRef->sector) >= level.sectors.size()
            || mirrorRef->sector == target.sector)
        {
            result.error = "adjoined partner sector is invalid";
            return result;
        }
        const Sector& mSec = level.sectors[static_cast<std::size_t>(mirrorRef->sector)];
        if (mirrorRef->surface < 0 || static_cast<std::size_t>(mirrorRef->surface) >= mSec.surfaces.size())
        {
            result.error = "adjoined partner surface is out of range";
            return result;
        }
        const Surface& mSurf = mSec.surfaces[static_cast<std::size_t>(mirrorRef->surface)];
        if (mSurf.vertices.size() != n || mSurf.texVertices.size() != n
            || !mSurf.adjoin.has_value() || *mSurf.adjoin != target)
        {
            result.error = "adjoined partner surface does not reciprocate target";
            return result;
        }

        mirrorToTargetCorner.assign(n, n);
        for (std::size_t mi = 0; mi < n; ++mi)
        {
            const Vertex& mv = mSec.vertices[static_cast<std::size_t>(mSurf.vertices[mi])];
            for (std::size_t ti = 0; ti < n; ++ti)
            {
                if (outer3d[ti].Distance(mv.x, mv.y, mv.z) <= 1e-3)
                {
                    mirrorToTargetCorner[mi] = ti;
                    break;
                }
            }
            if (mirrorToTargetCorner[mi] == n)
            {
                result.error = "adjoined partner vertices do not match target boundary";
                return result;
            }
        }

        std::vector<TVector> mOuter3d;
        TVector mInwardN{}, mOrigin{}, mU{}, mV{};
        std::vector<Vec2> mOuter2d;
        if (!buildFacePlaneBasis(mSec, mSurf, mOuter3d, mInwardN, mOrigin, mU, mV, mOuter2d))
        {
            result.error = "failed to build plane basis for partner portal";
            return result;
        }
        mirrorInnerTv.resize(n);
        for (std::size_t mi = 0; mi < n; ++mi)
        {
            const TVector& q3 = inner3d[mirrorToTargetCorner[mi]];
            const TVector rel = q3.Sub(mOrigin);
            const Vec2 q2{ rel.Dot(mU), rel.Dot(mV) };
            mirrorInnerTv[mi] = interpolateSurfaceTexVertex2D(mOuter2d, mSurf.texVertices, q2);
        }
    }

    // Apply atomically to `target`'s sector!
    const auto applySingleSectorInset = [&](
        Sector& sec,
        const std::int32_t secIdx,
        const std::int32_t surfIdx,
        const std::vector<TVector>& innerPts,
        const std::vector<TexVertex>& innerTvs,
        const bool isPortalSide)
    {
        const Surface templateSurf = sec.surfaces[static_cast<std::size_t>(surfIdx)];
        const std::vector<std::int32_t> outerVertIndices = templateSurf.vertices;
        const std::vector<TexVertex> outerTvs = templateSurf.texVertices;

        std::vector<std::int32_t> innerVertIndices(n);
        for (std::size_t i = 0; i < n; ++i)
        {
            innerVertIndices[i] = sec.addVertex(innerPts[i].x, innerPts[i].y, innerPts[i].z);
        }

        // Replace `surfIdx` in-place with the inner N-gon.
        Surface& innerSurf = sec.surfaces[static_cast<std::size_t>(surfIdx)];
        innerSurf.vertices = innerVertIndices;
        innerSurf.texVertices = innerTvs;

        // Append N surrounding convex border quads [v_i, v_{i+1}, q_{i+1}, q_i].
        for (std::size_t i = 0; i < n; ++i)
        {
            const std::size_t next = (i + 1) % n;
            Surface quad = templateSurf;
            quad.vertices = {
                outerVertIndices[i],
                outerVertIndices[next],
                innerVertIndices[next],
                innerVertIndices[i]
            };
            quad.texVertices = {
                outerTvs[i],
                outerTvs[next],
                innerTvs[next],
                innerTvs[i]
            };

            if (isPortalSide)
            {
                quad.adjoin.reset();
                quad.nAdj = -1;
                quad.adjoinFlags = 0;
                surfaceClearAdjoinParams(quad);
                quad.light = 3;
                if (!options.frameMaterial.empty())
                {
                    quad.material = options.frameMaterial;
                }
                else if (templateSurf.preAdjoinMemory.has_value()
                    && !templateSurf.preAdjoinMemory->material.empty())
                {
                    quad.material = templateSurf.preAdjoinMemory->material;
                }
                else if (quad.material.empty())
                {
                    quad.material = "dflt.mat";
                }
                (void)surfaceApplyNewFaceUv(levelPixelPerUnit(level), sec, quad);
                // Preserve interpolated corner light colors even when generating wall frame UVs!
                quad.texVertices[0].color = outerTvs[i].color;
                quad.texVertices[1].color = outerTvs[next].color;
                quad.texVertices[2].color = innerTvs[next].color;
                quad.texVertices[3].color = innerTvs[i].color;
            }
            else if (!options.frameMaterial.empty())
            {
                quad.material = options.frameMaterial;
            }

            const std::int32_t newSurfIdx = sec.addSurface(std::move(quad));
            result.borderQuads.push_back({ secIdx, newSurfIdx });
        }
        renumberSectorSurfaces(sec);
    };

    const bool portalMode = mirrorRef.has_value();
    applySingleSectorInset(
        level.sectors[static_cast<std::size_t>(target.sector)],
        target.sector,
        target.surface,
        inner3d,
        innerTv,
        portalMode);

    if (portalMode)
    {
        std::vector<TVector> mInnerPts(n);
        for (std::size_t mi = 0; mi < n; ++mi)
        {
            mInnerPts[mi] = inner3d[mirrorToTargetCorner[mi]];
        }
        applySingleSectorInset(
            level.sectors[static_cast<std::size_t>(mirrorRef->sector)],
            mirrorRef->sector,
            mirrorRef->surface,
            mInnerPts,
            mirrorInnerTv,
            true);

        // Keep both inner N-gons mutually adjoined!
        level.sectors[static_cast<std::size_t>(target.sector)]
            .surfaces[static_cast<std::size_t>(target.surface)].adjoin = *mirrorRef;
        level.sectors[static_cast<std::size_t>(mirrorRef->sector)]
            .surfaces[static_cast<std::size_t>(mirrorRef->surface)].adjoin = target;
        result.pairedInnerSurface = *mirrorRef;
    }

    result.ok = true;
    result.innerSurface = target;
    return result;
}

PointExtrudeResult levelExtrudeSurfaceToPoint(
    Level& level,
    const SurfaceRef source,
    const PointExtrudeOptions& options)
{
    PointExtrudeResult result{};
    if (source.sector < 0 || static_cast<std::size_t>(source.sector) >= level.sectors.size())
    {
        result.error = "source sector out of range";
        return result;
    }
    const Sector& srcSec = level.sectors[static_cast<std::size_t>(source.sector)];
    if (source.surface < 0 || static_cast<std::size_t>(source.surface) >= srcSec.surfaces.size())
    {
        result.error = "source surface out of range";
        return result;
    }
    const Surface& srcSurf = srcSec.surfaces[static_cast<std::size_t>(source.surface)];
    if (srcSurf.adjoin.has_value())
    {
        result.error = "source surface is already adjoined";
        return result;
    }

    std::vector<TVector> basePts;
    TVector inwardN{}, origin{}, uAxis{}, vAxis{};
    std::vector<Vec2> base2d;
    if (!buildFacePlaneBasis(srcSec, srcSurf, basePts, inwardN, origin, uAxis, vAxis, base2d))
    {
        result.error = "source surface must have 3..24 finite vertices";
        return result;
    }
    if (!surfaceIsPlanarAsStored(srcSec, srcSurf) || !surfaceIsConvexAsStored(srcSec, srcSurf))
    {
        result.error = "source surface must be planar and convex";
        return result;
    }

    const TVector outwardN = inwardN.Scaled(-1.0);
    TVector centroid{};
    for (const TVector& p : basePts)
    {
        centroid = centroid.Add(p);
    }
    centroid = centroid.Scaled(1.0 / static_cast<double>(basePts.size()));

    TVector apex{};
    if (options.explicitApex.has_value())
    {
        apex = *options.explicitApex;
    }
    else
    {
        if (!std::isfinite(options.length) || options.length <= 1e-4)
        {
            result.error = "point extrusion length must be > 1e-4";
            return result;
        }
        apex = centroid.Add(outwardN.Scaled(options.length)).Add(options.tangentOffset);
    }

    if (!std::isfinite(apex.x) || !std::isfinite(apex.y) || !std::isfinite(apex.z))
    {
        result.error = "apex coordinates are non-finite";
        return result;
    }
    if (apex.Sub(basePts[0]).Dot(outwardN) <= 1e-4)
    {
        result.error = "apex must lie strictly on the outward side of the source plane";
        return result;
    }

    const std::string mat = !options.sideMaterial.empty()
        ? options.sideMaterial
        : (srcSurf.material.empty() ? "dflt.mat" : srcSurf.material);

    const std::int32_t srcFlags = srcSec.flags;
    const ColorF srcAmbient = srcSec.ambient;
    const ColorF srcExtraLight = srcSec.extraLight;
    const std::string srcColormap = srcSec.colormap;
    const std::int32_t srcColormapIndex = srcSec.colormapIndex;
    const ColorF srcTint = srcSec.tint;
    const std::int32_t srcLayer = srcSec.layer;

    const TVector pyramidInterior = centroid.Scaled(0.75).Add(apex.Scaled(0.25));
    const std::size_t n = basePts.size();

    Sector& pyrSec = level.newSector();
    pyrSec.num = static_cast<std::int32_t>(level.sectors.size() - 1);
    pyrSec.flags = srcFlags;
    pyrSec.ambient = srcAmbient;
    pyrSec.extraLight = srcExtraLight;
    pyrSec.colormap = srcColormap;
    pyrSec.colormapIndex = srcColormapIndex;
    pyrSec.tint = srcTint;
    pyrSec.layer = srcLayer;

    std::vector<std::int32_t> baseVertIdx(n);
    for (std::size_t i = 0; i < n; ++i)
    {
        baseVertIdx[i] = pyrSec.newVertex(basePts[i].x, basePts[i].y, basePts[i].z);
    }
    const std::int32_t apexIdx = pyrSec.newVertex(apex.x, apex.y, apex.z);

    // 1. Base portal surface (index 0)
    const std::int32_t baseSurfIdx = pyrSec.addSurface(
        makeSolidSurfaceForSector(level, pyrSec, baseVertIdx, pyramidInterior, mat));

    // 2. N triangular side surfaces
    const auto newSecIdx = static_cast<std::int32_t>(level.sectors.size() - 1);
    for (std::size_t i = 0; i < n; ++i)
    {
        const std::size_t next = (i + 1) % n;
        const std::int32_t sideIdx = pyrSec.addSurface(
            makeSolidSurfaceForSector(
                level,
                pyrSec,
                { baseVertIdx[i], baseVertIdx[next], apexIdx },
                pyramidInterior,
                mat));
        result.sideSurfaces.push_back({ newSecIdx, sideIdx });
    }
    renumberSectorSurfaces(pyrSec);
    levelRecalcSector(level, newSecIdx);

    const SurfaceRef basePortalRef{ newSecIdx, baseSurfIdx };
    if (!levelSysAdjoinSurfaces(level, source, basePortalRef, true))
    {
        (void)levelDeleteSector(level, newSecIdx);
        result.sideSurfaces.clear();
        result.error = "failed to adjoin pyramid base portal";
        return result;
    }

    result.ok = true;
    result.createdSector = newSecIdx;
    result.basePortal = basePortalRef;
    return result;
}

TranssectoralShellResult levelBuildTranssectoralShell(
    Level& level,
    const std::span<const std::int32_t> sectors,
    const TranssectoralShellOptions& options)
{
    TranssectoralShellResult result{};
    if (!std::isfinite(options.thickness) || options.thickness <= 1e-4
        || !std::isfinite(options.maxMiterMultiple) || options.maxMiterMultiple < 1.0)
    {
        result.error = "thickness must be > 1e-4 and maxMiterMultiple >= 1.0";
        return result;
    }

    struct SourceFaceRecord
    {
        SurfaceRef ref{};
        std::vector<TVector> innerPts{};
        std::vector<std::size_t> clusterIds{};
        TVector outwardNormal{};
        std::string material{};
        std::int32_t layer{};
        ColorF ambient{ ColorWhite };
    };

    std::vector<SourceFaceRecord> sourceFaces;
    std::set<std::pair<std::int32_t, std::int32_t>> seenRefs;

    const auto admitFace = [&](const SurfaceRef ref)
    {
        if (!seenRefs.emplace(ref.sector, ref.surface).second)
        {
            return;
        }
        if (ref.sector < 0 || static_cast<std::size_t>(ref.sector) >= level.sectors.size())
        {
            return;
        }
        const Sector& sec = level.sectors[static_cast<std::size_t>(ref.sector)];
        if (ref.surface < 0 || static_cast<std::size_t>(ref.surface) >= sec.surfaces.size())
        {
            return;
        }
        const Surface& surf = sec.surfaces[static_cast<std::size_t>(ref.surface)];
        if (surf.adjoin.has_value())
        {
            return;
        }
        std::vector<TVector> pts;
        TVector inwardN{}, orig{}, uA{}, vA{};
        std::vector<Vec2> p2;
        if (!buildFacePlaneBasis(sec, surf, pts, inwardN, orig, uA, vA, p2))
        {
            return;
        }
        SourceFaceRecord rec{};
        rec.ref = ref;
        rec.innerPts = std::move(pts);
        rec.outwardNormal = inwardN.Scaled(-1.0);
        rec.material = !options.shellMaterial.empty()
            ? options.shellMaterial
            : (surf.material.empty() ? "dflt.mat" : surf.material);
        rec.layer = sec.layer;
        rec.ambient = sec.ambient;
        sourceFaces.push_back(std::move(rec));
    };

    if (!options.explicitSurfaces.empty())
    {
        for (const SurfaceRef ref : options.explicitSurfaces)
        {
            admitFace(ref);
        }
    }
    else
    {
        for (const std::int32_t secIdx : sectors)
        {
            if (secIdx < 0 || static_cast<std::size_t>(secIdx) >= level.sectors.size())
            {
                continue;
            }
            const Sector& sec = level.sectors[static_cast<std::size_t>(secIdx)];
            for (std::size_t f = 0; f < sec.surfaces.size(); ++f)
            {
                admitFace({ secIdx, static_cast<std::int32_t>(f) });
            }
        }
    }

    if (sourceFaces.empty())
    {
        result.error = "no eligible unadjoined exterior faces found";
        return result;
    }

    // 1. Cluster exterior vertices within 1e-4 JKU and accumulate incident face outward normals.
    struct VertexCluster
    {
        TVector pos{};
        std::vector<TVector> outwardNormals{};
        TVector outerPos{};
    };
    std::vector<VertexCluster> clusters;
    const auto findOrAddCluster = [&](const TVector& pt) -> std::size_t
    {
        for (std::size_t i = 0; i < clusters.size(); ++i)
        {
            if (clusters[i].pos.Distance(pt) <= 2e-4)
            {
                return i;
            }
        }
        clusters.push_back(VertexCluster{ pt, {}, pt });
        return clusters.size() - 1;
    };

    for (SourceFaceRecord& face : sourceFaces)
    {
        face.clusterIds.resize(face.innerPts.size());
        for (std::size_t i = 0; i < face.innerPts.size(); ++i)
        {
            const std::size_t cid = findOrAddCluster(face.innerPts[i]);
            face.clusterIds[i] = cid;
            clusters[cid].outwardNormals.push_back(face.outwardNormal);
        }
    }

    for (VertexCluster& cl : clusters)
    {
        const TVector miter = solveLeastSquaresMiterOffset(
            cl.outwardNormals, options.thickness, options.maxMiterMultiple);
        cl.outerPos = cl.pos.Add(miter);
    }

    // 2. Build one shell sector per exterior face, splitting any warped lateral or outer face along a canonical diagonal.
    Level candidate = level;
    struct LateralFaceEntry
    {
        SurfaceRef ref{};
        std::size_t cA{};
        std::size_t cB{};
        int subPart{}; // 0 = full planar quad, 1 = tri1, 2 = tri2
    };
    std::vector<LateralFaceEntry> lateralRegistry;

    for (const SourceFaceRecord& face : sourceFaces)
    {
        const std::size_t m = face.innerPts.size();
        std::vector<TVector> outerPts(m);
        TVector interiorCenter{};
        for (std::size_t i = 0; i < m; ++i)
        {
            outerPts[i] = clusters[face.clusterIds[i]].outerPos;
            // Verify strict positive thickness along the face's outward normal!
            if (outerPts[i].Sub(face.innerPts[i]).Dot(face.outwardNormal) <= 1e-4)
            {
                result.error = "miter offset inverted shell thickness at sharp concave corner";
                return result;
            }
            interiorCenter = interiorCenter.Add(face.innerPts[i]).Add(outerPts[i]);
        }
        interiorCenter = interiorCenter.Scaled(1.0 / static_cast<double>(2u * m));

        Sector& shellSec = candidate.newSector();
        const auto shellSecIdx = static_cast<std::int32_t>(candidate.sectors.size() - 1);
        shellSec.num = shellSecIdx;
        shellSec.layer = face.layer;
        shellSec.ambient = face.ambient;

        std::vector<std::int32_t> inIdx(m);
        std::vector<std::int32_t> outIdx(m);
        for (std::size_t i = 0; i < m; ++i)
        {
            inIdx[i] = shellSec.newVertex(face.innerPts[i].x, face.innerPts[i].y, face.innerPts[i].z);
        }
        for (std::size_t i = 0; i < m; ++i)
        {
            outIdx[i] = shellSec.newVertex(outerPts[i].x, outerPts[i].y, outerPts[i].z);
        }

        // Inner cap (adjoins back to `face.ref`)
        const std::int32_t innerCapSurfIdx = shellSec.addSurface(
            makeSolidSurfaceForSector(candidate, shellSec, inIdx, interiorCenter, face.material));

        // Outer cap: check planarity; if warped (e.g. overdetermined >3-valence dome corner), fan-triangulate!
        Surface outerCapProbe = makeSolidSurfaceForSector(
            candidate, shellSec, outIdx, interiorCenter, face.material);
        if (m == 3 || surfaceIsPlanarAsStored(shellSec, outerCapProbe))
        {
            if (options.translucentCanopy)
            {
                outerCapProbe.faceFlags |= FF_Transluent;
            }
            (void)shellSec.addSurface(std::move(outerCapProbe));
        }
        else
        {
            for (std::size_t k = 1; k + 1 < m; ++k)
            {
                Surface tri = makeSolidSurfaceForSector(
                    candidate, shellSec, { outIdx[0], outIdx[k], outIdx[k + 1] }, interiorCenter, face.material);
                if (options.translucentCanopy)
                {
                    tri.faceFlags |= FF_Transluent;
                }
                (void)shellSec.addSurface(std::move(tri));
                ++result.warpedQuadsSplit;
            }
        }

        // Lateral faces around perimeter edges (i -> next)
        for (std::size_t i = 0; i < m; ++i)
        {
            const std::size_t next = (i + 1) % m;
            const std::size_t c0 = face.clusterIds[i];
            const std::size_t c1 = face.clusterIds[next];
            const std::size_t loC = std::min(c0, c1);
            const std::size_t hiC = std::max(c0, c1);

            Surface quadProbe = makeSolidSurfaceForSector(
                candidate,
                shellSec,
                { inIdx[i], inIdx[next], outIdx[next], outIdx[i] },
                interiorCenter,
                face.material);

            if (surfaceIsPlanarAsStored(shellSec, quadProbe) && surfaceIsConvexAsStored(shellSec, quadProbe))
            {
                const std::int32_t latIdx = shellSec.addSurface(std::move(quadProbe));
                lateralRegistry.push_back({ { shellSecIdx, latIdx }, loC, hiC, 0 });
            }
            else
            {
                // Canonical diagonal connecting the lower cluster index's inner vertex to the higher cluster's outer vertex
                // so both neighboring shell sectors split along the identical 3D chord!
                const bool iIsLo = (c0 == loC);
                const std::int32_t inLo = iIsLo ? inIdx[i] : inIdx[next];
                const std::int32_t inHi = iIsLo ? inIdx[next] : inIdx[i];
                const std::int32_t outLo = iIsLo ? outIdx[i] : outIdx[next];
                const std::int32_t outHi = iIsLo ? outIdx[next] : outIdx[i];

                const std::int32_t t1 = shellSec.addSurface(
                    makeSolidSurfaceForSector(candidate, shellSec, { inLo, inHi, outHi }, interiorCenter, face.material));
                const std::int32_t t2 = shellSec.addSurface(
                    makeSolidSurfaceForSector(candidate, shellSec, { inLo, outHi, outLo }, interiorCenter, face.material));
                lateralRegistry.push_back({ { shellSecIdx, t1 }, loC, hiC, 1 });
                lateralRegistry.push_back({ { shellSecIdx, t2 }, loC, hiC, 2 });
                ++result.warpedQuadsSplit;
            }
        }

        renumberSectorSurfaces(shellSec);
        levelRecalcSector(candidate, shellSecIdx);

        // If an overdetermined dome vertex warped a triangulated cap/side slightly reflex, split along the reflex crease.
        if (!sectorIsConvexForDiagnostics(candidate.sectors[static_cast<std::size_t>(shellSecIdx)]))
        {
            result.error = "generated shell sector failed convexity check";
            return result;
        }

        // Adjoin inward to source face!
        const SurfaceRef innerPortal{ shellSecIdx, innerCapSurfIdx };
        if (levelSysAdjoinSurfaces(candidate, face.ref, innerPortal, true))
        {
            ++result.inwardAdjoinsCreated;
            if (options.translucentCanopy)
            {
                Surface& sA = candidate.sectors[static_cast<std::size_t>(face.ref.sector)]
                    .surfaces[static_cast<std::size_t>(face.ref.surface)];
                Surface& sB = candidate.sectors[static_cast<std::size_t>(innerPortal.sector)]
                    .surfaces[static_cast<std::size_t>(innerPortal.surface)];
                sA.geo = 4;
                sA.faceFlags |= FF_Transluent;
                sA.material = face.material;
                sB.geo = 4;
                sB.faceFlags |= FF_Transluent;
                sB.material = face.material;
            }
        }

        result.shellSectors.push_back(shellSecIdx);
    }

    // 3. Adjoin matching lateral faces between neighboring shell sectors!
    for (std::size_t i = 0; i < lateralRegistry.size(); ++i)
    {
        const LateralFaceEntry& a = lateralRegistry[i];
        const Surface& surfA = candidate.sectors[static_cast<std::size_t>(a.ref.sector)]
            .surfaces[static_cast<std::size_t>(a.ref.surface)];
        if (surfA.adjoin.has_value())
        {
            continue;
        }
        for (std::size_t j = i + 1; j < lateralRegistry.size(); ++j)
        {
            const LateralFaceEntry& b = lateralRegistry[j];
            if (b.ref.sector == a.ref.sector || b.cA != a.cA || b.cB != a.cB || b.subPart != a.subPart)
            {
                continue;
            }
            const Surface& surfB = candidate.sectors[static_cast<std::size_t>(b.ref.sector)]
                .surfaces[static_cast<std::size_t>(b.ref.surface)];
            if (surfB.adjoin.has_value())
            {
                continue;
            }
            if (levelSysAdjoinSurfaces(candidate, a.ref, b.ref, true))
            {
                ++result.lateralAdjoinsCreated;
                break;
            }
        }
    }

    level = std::move(candidate);
    result.ok = true;
    return result;
}

ProfileRevolveResult levelRevolveProfile(
    Level& level,
    const ProfileRevolveOptions& options)
{
    ProfileRevolveResult result{};
    const std::size_t m = options.profile.size();
    if (m < 3 || m > kMaxRetailSurfaceVertices)
    {
        result.error = "profile must contain 3..24 (r, z) vertices";
        return result;
    }
    if (!std::isfinite(options.sweepDegrees) || std::abs(options.sweepDegrees) <= 1e-3
        || std::abs(options.sweepDegrees) > 360.0 + 1e-6)
    {
        result.error = "sweepDegrees must be in (0, 360]";
        return result;
    }

    const bool fullCircle = std::abs(std::abs(options.sweepDegrees) - 360.0) <= 1e-4;
    if (options.segments < (fullCircle ? 3 : 1) || options.segments > 128)
    {
        result.error = fullCircle
            ? "360-degree revolution requires 3..128 segments for convex wedges"
            : "segments must be in 1..128";
        return result;
    }
    const double stepDeg = std::abs(options.sweepDegrees) / static_cast<double>(options.segments);
    if (stepDeg >= 179.5)
    {
        result.error = "each revolved wedge must span strictly less than 180 degrees";
        return result;
    }

    TVector axisZ = options.axisDir;
    const double axisLen = axisZ.Length();
    if (!std::isfinite(axisLen) || axisLen <= 1e-8)
    {
        result.error = "axisDir must be finite and non-zero";
        return result;
    }
    axisZ = axisZ.Scaled(1.0 / axisLen);

    std::vector<Vec2> prof2d(m);
    double rMax = 0.0;
    for (std::size_t k = 0; k < m; ++k)
    {
        const double r = options.profile[k].radius;
        const double z = options.profile[k].z;
        if (!std::isfinite(r) || !std::isfinite(z) || r < -1e-6)
        {
            result.error = "profile radii must be >= 0 and finite";
            return result;
        }
        const double clampedR = (r <= 1e-6) ? 0.0 : r;
        prof2d[k] = { clampedR, z };
        rMax = std::max(rMax, clampedR);
    }
    if (rMax <= 1e-5)
    {
        result.error = "profile must extend off the revolution axis (max radius > 0)";
        return result;
    }

    const double profArea = polygonSignedArea2D(prof2d);
    if (std::abs(profArea) <= 1e-8)
    {
        result.error = "profile polygon has zero area";
        return result;
    }
    const double profOrient = profArea > 0.0 ? 1.0 : -1.0;
    if (!isConvex2D(prof2d, profOrient))
    {
        result.error = "profile polygon must be convex";
        return result;
    }

    const TVector refUp = (std::abs(axisZ.z) < 0.85)
        ? TVector{ 0.0, 0.0, 1.0 }
        : TVector{ 0.0, 1.0, 0.0 };
    const TVector axisR0 = refUp.Cross(axisZ).Normalized();
    const TVector axisR90 = axisZ.Cross(axisR0).Normalized();

    const std::string mat = options.material.empty() ? "dflt.mat" : options.material;
    const double totalRad = DegToRad(options.sweepDegrees);

    Vec2 profCenter{};
    for (const Vec2& p : prof2d)
    {
        profCenter.x += p.x;
        profCenter.y += p.y;
    }
    profCenter.x /= static_cast<double>(m);
    profCenter.y /= static_cast<double>(m);

    Level candidate = level;
    std::vector<SurfaceRef> startCaps(static_cast<std::size_t>(options.segments));
    std::vector<SurfaceRef> endCaps(static_cast<std::size_t>(options.segments));

    for (std::int32_t seg = 0; seg < options.segments; ++seg)
    {
        const double theta0 = totalRad * (static_cast<double>(seg) / static_cast<double>(options.segments));
        const double theta1 = fullCircle && (seg + 1 == options.segments)
            ? 0.0
            : totalRad * (static_cast<double>(seg + 1) / static_cast<double>(options.segments));
        const double thetaMid = totalRad * ((static_cast<double>(seg) + 0.5) / static_cast<double>(options.segments));

        const TVector u0 = axisR0.Scaled(std::cos(theta0)).Add(axisR90.Scaled(std::sin(theta0)));
        const TVector u1 = axisR0.Scaled(std::cos(theta1)).Add(axisR90.Scaled(std::sin(theta1)));
        const TVector uMid = axisR0.Scaled(std::cos(thetaMid)).Add(axisR90.Scaled(std::sin(thetaMid)));

        // Strictly interior point inside this convex wedge!
        const double chordCos = std::cos(0.5 * (theta1 - theta0));
        const TVector wedgeInterior = options.axisOrigin
            .Add(axisZ.Scaled(profCenter.y))
            .Add(uMid.Scaled(profCenter.x * std::max(0.5, chordCos * 0.85)));

        Sector& wedgeSec = candidate.newSector();
        const auto wedgeSecIdx = static_cast<std::int32_t>(candidate.sectors.size() - 1);
        wedgeSec.num = wedgeSecIdx;
        wedgeSec.layer = options.layer;

        std::vector<std::int32_t> vStart(m, -1);
        std::vector<std::int32_t> vEnd(m, -1);
        for (std::size_t k = 0; k < m; ++k)
        {
            if (prof2d[k].x <= 1e-6)
            {
                // Axis-contact pole vertex: weld start and end into ONE vertex!
                const TVector pole = options.axisOrigin.Add(axisZ.Scaled(prof2d[k].y));
                const std::int32_t vPole = wedgeSec.addVertex(pole.x, pole.y, pole.z);
                vStart[k] = vPole;
                vEnd[k] = vPole;
                ++result.weldedPoleVertices;
            }
            else
            {
                const TVector p0 = options.axisOrigin
                    .Add(axisZ.Scaled(prof2d[k].y))
                    .Add(u0.Scaled(prof2d[k].x));
                const TVector p1 = options.axisOrigin
                    .Add(axisZ.Scaled(prof2d[k].y))
                    .Add(u1.Scaled(prof2d[k].x));
                vStart[k] = wedgeSec.addVertex(p0.x, p0.y, p0.z);
                vEnd[k] = wedgeSec.addVertex(p1.x, p1.y, p1.z);
            }
        }

        const auto dedupLoop = [](const std::vector<std::int32_t>& raw)
        {
            std::vector<std::int32_t> out;
            for (const std::int32_t idx : raw)
            {
                if (out.empty() || out.back() != idx)
                {
                    out.push_back(idx);
                }
            }
            if (out.size() >= 2 && out.front() == out.back())
            {
                out.pop_back();
            }
            return out;
        };

        const std::vector<std::int32_t> cap0Verts = dedupLoop(vStart);
        const std::vector<std::int32_t> cap1Verts = dedupLoop(vEnd);
        if (cap0Verts.size() < 3 || cap1Verts.size() < 3)
        {
            result.error = "profile collapsed to fewer than 3 unique meridian vertices";
            return result;
        }

        const std::int32_t sCapIdx = wedgeSec.addSurface(
            makeSolidSurfaceForSector(candidate, wedgeSec, cap0Verts, wedgeInterior, mat));
        const std::int32_t eCapIdx = wedgeSec.addSurface(
            makeSolidSurfaceForSector(candidate, wedgeSec, cap1Verts, wedgeInterior, mat));
        startCaps[static_cast<std::size_t>(seg)] = { wedgeSecIdx, sCapIdx };
        endCaps[static_cast<std::size_t>(seg)] = { wedgeSecIdx, eCapIdx };

        // Side faces revolved from each profile edge (k -> k+1)
        for (std::size_t k = 0; k < m; ++k)
        {
            const std::size_t next = (k + 1) % m;
            const bool kOnAxis = (prof2d[k].x <= 1e-6);
            const bool nextOnAxis = (prof2d[next].x <= 1e-6);
            if (kOnAxis && nextOnAxis)
            {
                continue; // Edge lies directly on the rotation axis: zero surface area.
            }
            std::vector<std::int32_t> loop;
            if (kOnAxis)
            {
                loop = { vStart[k], vStart[next], vEnd[next] };
            }
            else if (nextOnAxis)
            {
                loop = { vStart[k], vEnd[next], vEnd[k] };
            }
            else
            {
                loop = { vStart[k], vStart[next], vEnd[next], vEnd[k] };
            }
            loop = dedupLoop(loop);
            if (loop.size() >= 3)
            {
                (void)wedgeSec.addSurface(
                    makeSolidSurfaceForSector(candidate, wedgeSec, std::move(loop), wedgeInterior, mat));
            }
        }

        renumberSectorSurfaces(wedgeSec);
        levelRecalcSector(candidate, wedgeSecIdx);
        if (!sectorIsConvexAsStored(candidate.sectors[static_cast<std::size_t>(wedgeSecIdx)]))
        {
            result.error = "revolved wedge failed convexity validation";
            return result;
        }
        result.createdSectors.push_back(wedgeSecIdx);
    }

    // Adjoin consecutive meridian caps (and 360-degree wrap cap!).
    for (std::int32_t seg = 0; seg + 1 < options.segments; ++seg)
    {
        if (levelSysAdjoinSurfaces(
                candidate,
                endCaps[static_cast<std::size_t>(seg)],
                startCaps[static_cast<std::size_t>(seg + 1)],
                true))
        {
            ++result.adjoinsCreated;
        }
    }
    if (fullCircle && options.segments >= 3)
    {
        if (levelSysAdjoinSurfaces(
                candidate,
                endCaps[static_cast<std::size_t>(options.segments - 1)],
                startCaps[0],
                true))
        {
            ++result.adjoinsCreated;
        }
    }

    level = std::move(candidate);
    result.ok = true;
    return result;
}

} // namespace sed::level
