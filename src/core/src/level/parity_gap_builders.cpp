#include "sed/level/parity_gap_builders.hpp"

#include "geometry_precision.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <numbers>
#include <optional>
#include <queue>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "sed/level/cleave.hpp"
#include "sed/level/edit.hpp"
#include "sed/level/geometry.hpp"
#include "sed/level/merge.hpp"
#include "sed/level/surface_validation.hpp"
#include "sed/level/transform.hpp"

namespace sed::level
{

namespace
{

using sed::assets::Result;

[[nodiscard]] bool isFiniteVec(const TVector& v) noexcept
{
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

[[nodiscard]] TVector vertexVec(const Vertex& v) noexcept
{
    return TVector{ v.x, v.y, v.z };
}

[[nodiscard]] bool isValidSector(const Level& level, const std::int32_t sectorIdx) noexcept
{
    return sectorIdx >= 0 && static_cast<std::size_t>(sectorIdx) < level.sectors.size();
}

[[nodiscard]] bool isValidSurface(const Level& level, const SurfaceRef ref) noexcept
{
    if (!isValidSector(level, ref.sector) || ref.surface < 0)
    {
        return false;
    }
    const Sector& sec = level.sectors[static_cast<std::size_t>(ref.sector)];
    return static_cast<std::size_t>(ref.surface) < sec.surfaces.size();
}

void buildOrthonormalAxisFrame(
    const TVector& axisDir,
    TVector& outAxisUnit,
    TVector& outE1,
    TVector& outE2) noexcept
{
    outAxisUnit = axisDir.Normalized();
    const TVector ref = (std::abs(outAxisUnit.z) < 0.85)
        ? TVector{ 0.0, 0.0, 1.0 }
        : TVector{ 1.0, 0.0, 0.0 };
    outE1 = ref.Cross(outAxisUnit).Normalized();
    if (outE1.LengthSqr() < 0.5)
    {
        outE1 = TVector{ 0.0, 1.0, 0.0 }.Cross(outAxisUnit).Normalized();
    }
    outE2 = outAxisUnit.Cross(outE1).Normalized();
}

void initDefaultGeneratedSurface(
    const ProjectType projectType,
    const std::string& material,
    Surface& surface)
{
    surface.adjoinFlags = SAF_Visible | SAF_Move;
    if (projectType != ProjectType::IJIM)
    {
        surface.adjoinFlags |= SAF_AllowSoundPass;
    }
    surface.material = material.empty() ? "dflt.mat" : material;
    surface.surfaceFlags = SF_Collision;
    surface.faceFlags = 0u;
    surface.geo = static_cast<std::int32_t>(TGeoMode::Texture);
    surface.light = static_cast<std::int32_t>(TLightMode::Gouraud);
    surface.tex = (projectType == ProjectType::IJIM) ? 3 : 1;
    surface.extraLight = ColorBlack;
    surface.uScale = 1.0f;
    surface.vScale = 1.0f;
    surface.adjoin.reset();
    surface.nAdj = -1;
    surface.nMat = -1;
}

/** Ensures `surf` is wound so its Newell normal points inward toward `interiorPoint`, then computes UVs/flags. */
bool orientSurfaceInwardAndMapUv(
    const Level& level,
    const Sector& sector,
    const TVector& interiorPoint,
    Surface& surf) noexcept
{
    if (surf.vertices.size() < 3)
    {
        return false;
    }
    surf.texVertices.resize(surf.vertices.size());
    TVector n = surfaceCalcNormalNewell(sector, surf);
    if (n.LengthSqr() <= 1e-18)
    {
        return false;
    }
    const TVector v0 = vertexVec(sector.vertices[static_cast<std::size_t>(surf.vertices[0])]);
    if (n.Dot(interiorPoint - v0) < 0.0)
    {
        std::reverse(surf.vertices.begin() + 1, surf.vertices.end());
        std::reverse(surf.texVertices.begin() + 1, surf.texVertices.end());
    }
    const double ppu = levelPixelPerUnit(level);
    if (!surfaceApplyNewFaceUv(ppu, sector, surf))
    {
        return false;
    }
    return true;
}

[[nodiscard]] std::uint64_t packDirectedEdge(const std::int32_t u, const std::int32_t v) noexcept
{
    return (static_cast<std::uint64_t>(static_cast<std::uint32_t>(u)) << 32u)
        | static_cast<std::uint64_t>(static_cast<std::uint32_t>(v));
}

/** Verifies closed orientable 2-manifold edge pairing + strict planar convex surfaces + convex sector. */
[[nodiscard]] bool verifyClosedConvexSector(
    const Sector& sec,
    const std::size_t maxCorners)
{
    if (sec.vertices.size() < 4 || sec.surfaces.size() < 4)
    {
        return false;
    }
    std::unordered_map<std::uint64_t, std::uint32_t> edgeCounts{};
    edgeCounts.reserve(sec.surfaces.size() * 4u);

    for (const Surface& surf : sec.surfaces)
    {
        const std::size_t m = surf.vertices.size();
        if (m < 3 || m > maxCorners || surf.texVertices.size() != m)
        {
            return false;
        }
        if (!surfaceIsPlanar(sec, surf)
            || !surfaceIsConvex(sec, surf)
            || !surfaceHasSimpleBoundary(sec, surf))
        {
            return false;
        }
        for (std::size_t i = 0; i < m; ++i)
        {
            const std::int32_t u = surf.vertices[i];
            const std::int32_t v = surf.vertices[(i + 1u) % m];
            if (u == v)
            {
                return false;
            }
            const std::uint64_t key = packDirectedEdge(u, v);
            if (++edgeCounts[key] > 1u)
            {
                return false;
            }
        }
    }

    for (const auto& [key, count] : edgeCounts)
    {
        if (count != 1u)
        {
            return false;
        }
        const auto u = static_cast<std::int32_t>(key >> 32u);
        const auto v = static_cast<std::int32_t>(key & 0xFFFFFFFFu);
        if (edgeCounts.find(packDirectedEdge(v, u)) == edgeCounts.end())
        {
            return false;
        }
    }

    return sectorIsConvex(sec);
}

std::int32_t publishGeneratedSector(Level& level, Sector&& prepared, const std::int32_t layer)
{
    prepared.id = level.newId();
    prepared.logicalId = level.allocateLogicalId();
    prepared.num = static_cast<std::int32_t>(level.sectors.size());
    prepared.layer = layer;
    if (level.kind != ProjectType::IJIM && prepared.colormap.empty())
    {
        prepared.colormap = level.getMasterCMP();
    }
    for (std::size_t i = 0; i < prepared.surfaces.size(); ++i)
    {
        prepared.surfaces[i].num = static_cast<std::int32_t>(i);
        if (prepared.surfaces[i].logicalId == 0u)
        {
            prepared.surfaces[i].logicalId = level.allocateLogicalId();
        }
    }
    const auto newIdx = static_cast<std::int32_t>(level.sectors.size());
    level.sectors.push_back(std::move(prepared));
    levelRecalcSector(level, newIdx);
    return newIdx;
}

// ============================================================================
// 3D Quickhull + Coplanar Facet Merger
// ============================================================================

struct HullMeshResult
{
    std::vector<TVector> vertices{};
    /** Outward-wound convex polygon vertex loops (`(v1-v0)x(v2-v0)` points outward from `interiorPoint`). */
    std::vector<std::vector<std::int32_t>> outwardPolygons{};
    TVector interiorPoint{};
};

struct QuickhullTri
{
    std::int32_t a{};
    std::int32_t b{};
    std::int32_t c{};
    TVector outwardNormal{};
    double planeOffset{};
    bool alive{ true };
    std::vector<std::int32_t> outsidePts{};
};

[[nodiscard]] bool makeOutwardHullTri(
    const std::vector<TVector>& pts,
    const TVector& interiorPoint,
    std::int32_t a,
    std::int32_t b,
    std::int32_t c,
    QuickhullTri& outTri) noexcept
{
    TVector cr = (pts[static_cast<std::size_t>(b)] - pts[static_cast<std::size_t>(a)])
        .Cross(pts[static_cast<std::size_t>(c)] - pts[static_cast<std::size_t>(a)]);
    const double len = cr.Length();
    if (!std::isfinite(len) || len <= 1e-14)
    {
        return false;
    }
    TVector n = cr.Scaled(1.0 / len);
    if (n.Dot(pts[static_cast<std::size_t>(a)] - interiorPoint) < 0.0)
    {
        std::swap(b, c);
        n = -n;
    }
    if (n.Dot(pts[static_cast<std::size_t>(a)] - interiorPoint) <= 1e-12)
    {
        return false;
    }
    outTri.a = a;
    outTri.b = b;
    outTri.c = c;
    outTri.outwardNormal = n;
    outTri.planeOffset = n.Dot(pts[static_cast<std::size_t>(a)]);
    outTri.alive = true;
    outTri.outsidePts.clear();
    return true;
}

[[nodiscard]] double signedOutwardDist(const QuickhullTri& tri, const TVector& p) noexcept
{
    return tri.outwardNormal.Dot(p) - tri.planeOffset;
}

Result<HullMeshResult> computeConvexHull3D(
    const std::span<const TVector> rawPoints,
    const double coplanarMergeTol,
    const std::size_t maxCorners)
{
    if (rawPoints.size() < 4)
    {
        return Result<HullMeshResult>::failure(
            "At least 4 non-coplanar points are required to form a 3D convex sector");
    }

    // 1. Validate finiteness & deduplicate points.
    std::vector<TVector> pts{};
    pts.reserve(rawPoints.size());
    constexpr double kDupEpsSqr = 1e-12;
    for (const TVector& p : rawPoints)
    {
        if (!isFiniteVec(p))
        {
            return Result<HullMeshResult>::failure("Point cloud contains non-finite coordinates");
        }
        bool dup = false;
        for (const TVector& q : pts)
        {
            if (p.DistanceSqr(q) <= kDupEpsSqr)
            {
                dup = true;
                break;
            }
        }
        if (!dup)
        {
            pts.push_back(p);
        }
    }

    if (pts.size() < 4)
    {
        return Result<HullMeshResult>::failure(
            "Fewer than 4 unique points remain after deduplication");
    }

    // 2. Find non-coplanar initial simplex (i0, i1, i2, i3).
    std::array<std::size_t, 6> axisExtremes{ 0, 0, 0, 0, 0, 0 };
    for (std::size_t i = 1; i < pts.size(); ++i)
    {
        if (pts[i].x < pts[axisExtremes[0]].x) axisExtremes[0] = i;
        if (pts[i].x > pts[axisExtremes[1]].x) axisExtremes[1] = i;
        if (pts[i].y < pts[axisExtremes[2]].y) axisExtremes[2] = i;
        if (pts[i].y > pts[axisExtremes[3]].y) axisExtremes[3] = i;
        if (pts[i].z < pts[axisExtremes[4]].z) axisExtremes[4] = i;
        if (pts[i].z > pts[axisExtremes[5]].z) axisExtremes[5] = i;
    }

    std::size_t i0 = 0;
    std::size_t i1 = 1;
    double maxDistSqr = -1.0;
    for (std::size_t a = 0; a < axisExtremes.size(); ++a)
    {
        for (std::size_t b = a + 1; b < axisExtremes.size(); ++b)
        {
            const double d2 = pts[axisExtremes[a]].DistanceSqr(pts[axisExtremes[b]]);
            if (d2 > maxDistSqr)
            {
                maxDistSqr = d2;
                i0 = axisExtremes[a];
                i1 = axisExtremes[b];
            }
        }
    }
    const double scale = std::sqrt(std::max(0.0, maxDistSqr));
    if (scale <= 1e-5)
    {
        return Result<HullMeshResult>::failure("Point cloud is degenerate (zero span)");
    }

    const TVector lineDir = (pts[i1] - pts[i0]).Normalized();
    std::size_t i2 = 0;
    double maxLineDist = -1.0;
    for (std::size_t i = 0; i < pts.size(); ++i)
    {
        if (i == i0 || i == i1)
        {
            continue;
        }
        const TVector rel = pts[i] - pts[i0];
        const TVector perp = rel - lineDir.Scaled(rel.Dot(lineDir));
        const double d = perp.Length();
        if (d > maxLineDist)
        {
            maxLineDist = d;
            i2 = i;
        }
    }
    if (maxLineDist <= 1e-5 * std::max(1.0, scale))
    {
        return Result<HullMeshResult>::failure("Point cloud is collinear (1D)");
    }

    const TVector baseNormal = (pts[i1] - pts[i0]).Cross(pts[i2] - pts[i0]).Normalized();
    std::size_t i3 = 0;
    double maxPlaneDist = -1.0;
    for (std::size_t i = 0; i < pts.size(); ++i)
    {
        if (i == i0 || i == i1 || i == i2)
        {
            continue;
        }
        const double d = std::abs((pts[i] - pts[i0]).Dot(baseNormal));
        if (d > maxPlaneDist)
        {
            maxPlaneDist = d;
            i3 = i;
        }
    }
    if (maxPlaneDist <= 1e-5 * std::max(1.0, scale))
    {
        return Result<HullMeshResult>::failure(
            "Point cloud is coplanar (2D); cannot construct a closed 3D sector");
    }

    const TVector interiorPoint = (pts[i0] + pts[i1] + pts[i2] + pts[i3]).Scaled(0.25);
    const double epsHull = 1e-6 * std::max(1.0, scale);

    // 3. Initialize 4-face simplex & conflict lists.
    std::vector<QuickhullTri> tris{};
    tris.reserve(pts.size() * 4u);
    std::unordered_map<std::uint64_t, std::size_t> edgeOwner{};

    const auto registerTriEdges = [&](const std::size_t idx)
    {
        const QuickhullTri& t = tris[idx];
        edgeOwner[packDirectedEdge(t.a, t.b)] = idx;
        edgeOwner[packDirectedEdge(t.b, t.c)] = idx;
        edgeOwner[packDirectedEdge(t.c, t.a)] = idx;
    };
    const auto unregisterTriEdges = [&](const std::size_t idx)
    {
        const QuickhullTri& t = tris[idx];
        edgeOwner.erase(packDirectedEdge(t.a, t.b));
        edgeOwner.erase(packDirectedEdge(t.b, t.c));
        edgeOwner.erase(packDirectedEdge(t.c, t.a));
    };

    const std::array<std::array<std::int32_t, 3>, 4> initFaces{{
        { static_cast<std::int32_t>(i0), static_cast<std::int32_t>(i1), static_cast<std::int32_t>(i2) },
        { static_cast<std::int32_t>(i0), static_cast<std::int32_t>(i1), static_cast<std::int32_t>(i3) },
        { static_cast<std::int32_t>(i1), static_cast<std::int32_t>(i2), static_cast<std::int32_t>(i3) },
        { static_cast<std::int32_t>(i2), static_cast<std::int32_t>(i0), static_cast<std::int32_t>(i3) },
    }};

    for (const auto& f : initFaces)
    {
        QuickhullTri t{};
        if (!makeOutwardHullTri(pts, interiorPoint, f[0], f[1], f[2], t))
        {
            return Result<HullMeshResult>::failure("Failed to orient initial 3D simplex");
        }
        const std::size_t idx = tris.size();
        tris.push_back(std::move(t));
        registerTriEdges(idx);
    }

    std::vector<bool> onHull(pts.size(), false);
    onHull[i0] = true;
    onHull[i1] = true;
    onHull[i2] = true;
    onHull[i3] = true;

    const auto assignPointToConflictList = [&](const std::int32_t pIdx, const std::span<const std::size_t> candidateTris)
    {
        if (onHull[static_cast<std::size_t>(pIdx)])
        {
            return;
        }
        double bestDist = epsHull;
        std::optional<std::size_t> bestTri{};
        for (const std::size_t ti : candidateTris)
        {
            if (!tris[ti].alive)
            {
                continue;
            }
            const double d = signedOutwardDist(tris[ti], pts[static_cast<std::size_t>(pIdx)]);
            if (d > bestDist)
            {
                bestDist = d;
                bestTri = ti;
            }
        }
        if (bestTri.has_value())
        {
            tris[*bestTri].outsidePts.push_back(pIdx);
        }
    };

    {
        const std::array<std::size_t, 4> initIdx{ 0u, 1u, 2u, 3u };
        for (std::size_t p = 0; p < pts.size(); ++p)
        {
            if (!onHull[p])
            {
                assignPointToConflictList(static_cast<std::int32_t>(p), initIdx);
            }
        }
    }

    // 4. Iterative Quickhull horizon expansion.
    const std::size_t maxIterations = pts.size() * 4u + 16u;
    for (std::size_t iter = 0; iter < maxIterations; ++iter)
    {
        std::optional<std::size_t> seedTri{};
        std::int32_t eyeIdx = -1;
        double furthestDist = epsHull;

        for (std::size_t ti = 0; ti < tris.size(); ++ti)
        {
            const QuickhullTri& t = tris[ti];
            if (!t.alive || t.outsidePts.empty())
            {
                continue;
            }
            for (const std::int32_t pIdx : t.outsidePts)
            {
                if (onHull[static_cast<std::size_t>(pIdx)])
                {
                    continue;
                }
                const double d = signedOutwardDist(t, pts[static_cast<std::size_t>(pIdx)]);
                if (d > furthestDist)
                {
                    furthestDist = d;
                    seedTri = ti;
                    eyeIdx = pIdx;
                }
            }
        }

        if (!seedTri.has_value() || eyeIdx < 0)
        {
            break;
        }

        const TVector eyePos = pts[static_cast<std::size_t>(eyeIdx)];
        const double visEps = 1e-11 * std::max(1.0, scale);

        // BFS visible region from `seedTri`.
        std::unordered_set<std::size_t> visible{};
        std::queue<std::size_t> bfs{};
        visible.insert(*seedTri);
        bfs.push(*seedTri);

        const auto triEdges = [&](const QuickhullTri& t) -> std::array<std::pair<std::int32_t, std::int32_t>, 3>
        {
            return {{ { t.a, t.b }, { t.b, t.c }, { t.c, t.a } }};
        };

        while (!bfs.empty())
        {
            const std::size_t cur = bfs.front();
            bfs.pop();
            for (const auto& [u, v] : triEdges(tris[cur]))
            {
                const auto twinIt = edgeOwner.find(packDirectedEdge(v, u));
                if (twinIt == edgeOwner.end())
                {
                    continue;
                }
                const std::size_t nb = twinIt->second;
                if (!tris[nb].alive || visible.contains(nb))
                {
                    continue;
                }
                if (signedOutwardDist(tris[nb], eyePos) > visEps)
                {
                    visible.insert(nb);
                    bfs.push(nb);
                }
            }
        }

        // Topological disk regularization: absorb pockets with >= 2 edges already in `visible`
        // if near-coplanar, ensuring the horizon is a single simple closed cycle.
        bool absorbed = true;
        while (absorbed)
        {
            absorbed = false;
            for (std::size_t ti = 0; ti < tris.size(); ++ti)
            {
                if (!tris[ti].alive || visible.contains(ti))
                {
                    continue;
                }
                int sharedWithVisible = 0;
                for (const auto& [u, v] : triEdges(tris[ti]))
                {
                    const auto twinIt = edgeOwner.find(packDirectedEdge(v, u));
                    if (twinIt != edgeOwner.end() && visible.contains(twinIt->second))
                    {
                        ++sharedWithVisible;
                    }
                }
                if (sharedWithVisible == 3
                    || (sharedWithVisible == 2 && signedOutwardDist(tris[ti], eyePos) > -epsHull))
                {
                    visible.insert(ti);
                    absorbed = true;
                }
            }
        }

        // Extract directed horizon edges `(u -> v)` belonging to `visible` whose opposite `(v -> u)` is outside `visible`.
        std::vector<std::pair<std::int32_t, std::int32_t>> horizonEdges{};
        for (const std::size_t ti : visible)
        {
            for (const auto& [u, v] : triEdges(tris[ti]))
            {
                const auto twinIt = edgeOwner.find(packDirectedEdge(v, u));
                if (twinIt == edgeOwner.end() || !visible.contains(twinIt->second))
                {
                    horizonEdges.emplace_back(u, v);
                }
            }
        }

        // Order horizon into a single simple cycle & validate new cone triangles before mutating.
        bool validHorizon = (horizonEdges.size() >= 3);
        std::unordered_map<std::int32_t, std::int32_t> nextOnHorizon{};
        if (validHorizon)
        {
            for (const auto& [u, v] : horizonEdges)
            {
                if (u == eyeIdx || v == eyeIdx || nextOnHorizon.contains(u))
                {
                    validHorizon = false;
                    break;
                }
                nextOnHorizon[u] = v;
            }
        }

        std::vector<std::pair<std::int32_t, std::int32_t>> orderedHorizon{};
        std::vector<QuickhullTri> stagedNewTris{};
        if (validHorizon)
        {
            orderedHorizon.reserve(horizonEdges.size());
            stagedNewTris.reserve(horizonEdges.size());
            const std::int32_t startVert = horizonEdges[0].first;
            std::int32_t curVert = startVert;
            for (std::size_t step = 0; step < horizonEdges.size(); ++step)
            {
                const auto it = nextOnHorizon.find(curVert);
                if (it == nextOnHorizon.end())
                {
                    validHorizon = false;
                    break;
                }
                const std::int32_t nxtVert = it->second;
                orderedHorizon.emplace_back(curVert, nxtVert);
                QuickhullTri newTri{};
                if (!makeOutwardHullTri(pts, interiorPoint, curVert, nxtVert, eyeIdx, newTri))
                {
                    validHorizon = false;
                    break;
                }
                stagedNewTris.push_back(std::move(newTri));
                curVert = nxtVert;
            }
            if (curVert != startVert || orderedHorizon.size() != horizonEdges.size())
            {
                validHorizon = false;
            }
        }

        if (!validHorizon)
        {
            // Mark `eyeIdx` consumed so numerical grazes never stall the loop.
            onHull[static_cast<std::size_t>(eyeIdx)] = true;
            continue;
        }

        onHull[static_cast<std::size_t>(eyeIdx)] = true;

        std::vector<std::int32_t> orphans{};
        for (const std::size_t ti : visible)
        {
            for (const std::int32_t pIdx : tris[ti].outsidePts)
            {
                if (pIdx != eyeIdx && !onHull[static_cast<std::size_t>(pIdx)])
                {
                    orphans.push_back(pIdx);
                }
            }
            unregisterTriEdges(ti);
            tris[ti].alive = false;
            tris[ti].outsidePts.clear();
        }

        std::vector<std::size_t> newTriIndices{};
        newTriIndices.reserve(stagedNewTris.size());
        for (QuickhullTri& nt : stagedNewTris)
        {
            const std::size_t newIdx = tris.size();
            tris.push_back(std::move(nt));
            registerTriEdges(newIdx);
            newTriIndices.push_back(newIdx);
        }

        for (const std::int32_t orphan : orphans)
        {
            assignPointToConflictList(orphan, newTriIndices);
        }
    }

    // 5. The tolerances above can leave a side whose corners almost share a plane folded inward by a hair.
    //    Its other diagonal folds it outward. Each swap adds volume, so none is ever undone.
    const auto thirdCorner = [](const QuickhullTri& tri, const std::int32_t u, const std::int32_t v)
    {
        return tri.a != u && tri.a != v ? tri.a : (tri.b != u && tri.b != v ? tri.b : tri.c);
    };
    const auto unfoldOneEdge = [&]() -> bool
    {
        for (std::size_t ti = 0; ti < tris.size(); ++ti)
        {
            if (!tris[ti].alive)
            {
                continue;
            }
            const std::array<std::array<std::int32_t, 2>, 3> edges{{
                { tris[ti].a, tris[ti].b }, { tris[ti].b, tris[ti].c }, { tris[ti].c, tris[ti].a } }};
            for (const auto& [u, v] : edges)
            {
                const auto twinIt = edgeOwner.find(packDirectedEdge(v, u));
                if (twinIt == edgeOwner.end())
                {
                    continue;
                }
                const std::size_t twin = twinIt->second;
                const std::int32_t mine = thirdCorner(tris[ti], u, v);
                const std::int32_t other = thirdCorner(tris[twin], u, v);
                const TVector& otherPos = pts[static_cast<std::size_t>(other)];
                const TVector& onPlane = pts[static_cast<std::size_t>(u)];
                const TVector& normal = tris[ti].outwardNormal;
                if (normal.Dot(otherPos - onPlane) <= precision::planeError(normal, otherPos, onPlane))
                {
                    continue;
                }
                QuickhullTri first{};
                QuickhullTri second{};
                if (edgeOwner.contains(packDirectedEdge(mine, other)) || edgeOwner.contains(packDirectedEdge(other, mine))
                    || !makeOutwardHullTri(pts, interiorPoint, mine, u, other, first) || first.b != u
                    || !makeOutwardHullTri(pts, interiorPoint, other, v, mine, second) || second.b != v)
                {
                    continue;
                }
                unregisterTriEdges(ti);
                unregisterTriEdges(twin);
                tris[ti] = std::move(first);
                tris[twin] = std::move(second);
                registerTriEdges(ti);
                registerTriEdges(twin);
                return true;
            }
        }
        return false;
    };
    for (std::size_t swaps = 0; swaps < tris.size() * 4u && unfoldOneEdge(); ++swaps)
    {
    }

    // 6. Build initial convex polygon list from alive hull triangles and merge coplanar neighbors.
    struct PolyFacet
    {
        std::vector<std::int32_t> loop{}; // Outward CCW loop
        TVector outwardNormal{};
        bool alive{ true };
    };

    std::vector<PolyFacet> facets{};
    for (const QuickhullTri& t : tris)
    {
        if (t.alive)
        {
            facets.push_back(PolyFacet{
                .loop = { t.a, t.b, t.c },
                .outwardNormal = t.outwardNormal,
                .alive = true,
            });
        }
    }
    if (facets.size() < 4)
    {
        return Result<HullMeshResult>::failure("Hull failed to produce at least 4 faces");
    }

    // Build a temporary Sector vertex buffer so `surfaceIsPlanar` & `surfaceIsConvex` certify every merge.
    Sector testSec{};
    testSec.vertices.reserve(pts.size());
    for (const TVector& p : pts)
    {
        testSec.vertices.push_back(Vertex{ .x = p.x, .y = p.y, .z = p.z, .mark = 0 });
    }

    const double effectiveTol = std::max(0.0, coplanarMergeTol);
    bool mergedAny = true;
    while (mergedAny)
    {
        mergedAny = false;
        for (std::size_t i = 0; i < facets.size() && !mergedAny; ++i)
        {
            if (!facets[i].alive)
            {
                continue;
            }
            for (std::size_t j = i + 1; j < facets.size(); ++j)
            {
                if (!facets[j].alive)
                {
                    continue;
                }
                if ((facets[i].outwardNormal - facets[j].outwardNormal).Length() > std::max(1e-9, effectiveTol))
                {
                    continue;
                }

                // Check if facets[i] and facets[j] share a contiguous reversed boundary chain.
                const auto& loopA = facets[i].loop;
                const auto& loopB = facets[j].loop;
                const std::size_t nA = loopA.size();
                const std::size_t nB = loopB.size();

                std::unordered_set<std::uint64_t> bRevEdges{};
                for (std::size_t eb = 0; eb < nB; ++eb)
                {
                    bRevEdges.insert(packDirectedEdge(loopB[(eb + 1u) % nB], loopB[eb]));
                }

                std::size_t sharedCount = 0;
                for (std::size_t ea = 0; ea < nA; ++ea)
                {
                    if (bRevEdges.contains(packDirectedEdge(loopA[ea], loopA[(ea + 1u) % nA])))
                    {
                        ++sharedCount;
                    }
                }
                if (sharedCount == 0 || sharedCount >= nA || sharedCount >= nB)
                {
                    continue;
                }

                // Find start of shared run in loopA (an edge NOT shared followed by a shared edge).
                std::optional<std::size_t> runStartA{};
                for (std::size_t ea = 0; ea < nA; ++ea)
                {
                    const bool prevShared = bRevEdges.contains(
                        packDirectedEdge(loopA[(ea + nA - 1u) % nA], loopA[ea]));
                    const bool curShared = bRevEdges.contains(
                        packDirectedEdge(loopA[ea], loopA[(ea + 1u) % nA]));
                    if (!prevShared && curShared)
                    {
                        runStartA = ea;
                        break;
                    }
                }
                if (!runStartA.has_value())
                {
                    continue;
                }

                // Verify all `sharedCount` shared edges form a single contiguous chain in loopA.
                bool contiguousA = true;
                for (std::size_t step = 0; step < sharedCount; ++step)
                {
                    const std::size_t ea = (*runStartA + step) % nA;
                    if (!bRevEdges.contains(packDirectedEdge(loopA[ea], loopA[(ea + 1u) % nA])))
                    {
                        contiguousA = false;
                        break;
                    }
                }
                if (!contiguousA)
                {
                    continue;
                }

                const std::size_t runEndVertA = (*runStartA + sharedCount) % nA;
                const std::int32_t uStart = loopA[*runStartA];
                const std::int32_t vEnd = loopA[runEndVertA];

                // Locate `vEnd` and `uStart` in `loopB` (in `loopB`, the shared chain runs `vEnd -> ... -> uStart`).
                const auto itBStart = std::find(loopB.begin(), loopB.end(), uStart);
                const auto itBEnd = std::find(loopB.begin(), loopB.end(), vEnd);
                if (itBStart == loopB.end() || itBEnd == loopB.end())
                {
                    continue;
                }
                const auto idxBStart = static_cast<std::size_t>(std::distance(loopB.begin(), itBStart));

                // Splice: walk loopA from `runEndVertA` to `*runStartA`, then loopB from `idxBStart` to `itBEnd`.
                std::vector<std::int32_t> merged{};
                merged.reserve(nA + nB - 2u * sharedCount);
                for (std::size_t k = 0; k < nA - sharedCount; ++k)
                {
                    merged.push_back(loopA[(runEndVertA + k) % nA]);
                }
                for (std::size_t k = 0; k < nB - sharedCount; ++k)
                {
                    merged.push_back(loopB[(idxBStart + k) % nB]);
                }

                // Eliminate strictly collinear vertices that belong ONLY to facets `i` and `j` (no third facet!).
                if (merged.size() > 3)
                {
                    std::unordered_set<std::int32_t> usedByOtherFacets{};
                    for (std::size_t fIdx = 0; fIdx < facets.size(); ++fIdx)
                    {
                        if (!facets[fIdx].alive || fIdx == i || fIdx == j)
                        {
                            continue;
                        }
                        for (const std::int32_t vi : facets[fIdx].loop)
                        {
                            usedByOtherFacets.insert(vi);
                        }
                    }

                    bool simplified = true;
                    while (simplified && merged.size() > 3)
                    {
                        simplified = false;
                        for (std::size_t k = 0; k < merged.size(); ++k)
                        {
                            const std::int32_t curV = merged[k];
                            if (usedByOtherFacets.contains(curV))
                            {
                                continue;
                            }
                            const TVector prevP = pts[static_cast<std::size_t>(merged[(k + merged.size() - 1u) % merged.size()])];
                            const TVector curP = pts[static_cast<std::size_t>(curV)];
                            const TVector nextP = pts[static_cast<std::size_t>(merged[(k + 1u) % merged.size()])];
                            const TVector seg = nextP - prevP;
                            const double segLen2 = seg.LengthSqr();
                            if (segLen2 <= 1e-16)
                            {
                                continue;
                            }
                            const double t = (curP - prevP).Dot(seg) / segLen2;
                            const TVector res = curP - (prevP + seg.Scaled(t));
                            if (t > 1e-6 && t < 1.0 - 1e-6 && res.LengthSqr() <= 1e-12 * std::max(1.0, segLen2))
                            {
                                merged.erase(merged.begin() + static_cast<std::ptrdiff_t>(k));
                                simplified = true;
                                break;
                            }
                        }
                    }
                }

                if (merged.size() < 3 || merged.size() > maxCorners)
                {
                    continue;
                }

                // Check for duplicate vertices in `merged`.
                bool uniqueLoop = true;
                for (std::size_t a = 0; a < merged.size() && uniqueLoop; ++a)
                {
                    for (std::size_t b = a + 1; b < merged.size(); ++b)
                    {
                        if (merged[a] == merged[b])
                        {
                            uniqueLoop = false;
                            break;
                        }
                    }
                }
                if (!uniqueLoop)
                {
                    continue;
                }

                // Certify strict `sed_core` planarity & convexity on inward-wound `Surface`.
                Surface testSurf{};
                testSurf.vertices = merged;
                std::reverse(testSurf.vertices.begin() + 1, testSurf.vertices.end());
                testSurf.texVertices.resize(testSurf.vertices.size());
                const TVector newellInward = surfaceCalcNormalNewell(testSec, testSurf);
                const double nLen = newellInward.Length();
                if (!std::isfinite(nLen) || nLen <= 1e-12)
                {
                    continue;
                }
                testSurf.normal = newellInward.Scaled(1.0 / nLen);
                const TVector p0 = pts[static_cast<std::size_t>(testSurf.vertices[0])];
                if (testSurf.normal.Dot(interiorPoint - p0) <= 1e-10)
                {
                    continue;
                }
                if (!surfaceIsPlanar(testSec, testSurf)
                    || !surfaceIsConvex(testSec, testSurf)
                    || !surfaceHasSimpleBoundary(testSec, testSurf))
                {
                    continue;
                }

                facets[i].loop = std::move(merged);
                facets[i].outwardNormal = -testSurf.normal;
                facets[j].alive = false;
                mergedAny = true;
                break;
            }
        }
    }

    // 7. Compact to referenced vertices only.
    std::vector<std::int32_t> remap(pts.size(), -1);
    std::vector<TVector> compactVerts{};
    std::vector<std::vector<std::int32_t>> compactPolys{};

    for (const PolyFacet& f : facets)
    {
        if (!f.alive)
        {
            continue;
        }
        std::vector<std::int32_t> poly{};
        poly.reserve(f.loop.size());
        for (const std::int32_t oldIdx : f.loop)
        {
            std::int32_t& mapped = remap[static_cast<std::size_t>(oldIdx)];
            if (mapped < 0)
            {
                mapped = static_cast<std::int32_t>(compactVerts.size());
                compactVerts.push_back(pts[static_cast<std::size_t>(oldIdx)]);
            }
            poly.push_back(mapped);
        }
        compactPolys.push_back(std::move(poly));
    }

    if (compactVerts.size() < 4 || compactPolys.size() < 4)
    {
        return Result<HullMeshResult>::failure("Compacted hull has fewer than 4 vertices or 4 faces");
    }

    return Result<HullMeshResult>::success(HullMeshResult{
        .vertices = std::move(compactVerts),
        .outwardPolygons = std::move(compactPolys),
        .interiorPoint = interiorPoint,
    });
}

// ============================================================================
// COG Reference Helpers
// ============================================================================

struct TrackedCogSurfaceSlot
{
    std::size_t cogIndex{};
    std::size_t valueIndex{};
    SurfaceRef before{};
};

[[nodiscard]] std::vector<TrackedCogSurfaceSlot> collectCogSurfaceSlots(const Level& level)
{
    std::vector<TrackedCogSurfaceSlot> out{};
    for (std::size_t ci = 0; ci < level.cogs.size(); ++ci)
    {
        const Cog& cog = level.cogs[ci];
        for (std::size_t vi = 0; vi < cog.values.size(); ++vi)
        {
            const CogValue& val = cog.values[vi];
            if (val.type != ValueType::ptr || val.cogType != CogType::surface)
            {
                continue;
            }
            if (const std::optional<SurfaceRef> ref =
                    level.tryGetSurfaceRefByGlobalSurfaceNumber(val.intValue))
            {
                out.push_back(TrackedCogSurfaceSlot{
                    .cogIndex = ci,
                    .valueIndex = vi,
                    .before = *ref,
                });
            }
        }
    }
    return out;
}

[[nodiscard]] bool surfaceHasActiveCogReference(
    const Level& level,
    const SurfaceRef ref,
    const std::span<const TrackedCogSurfaceSlot> tracked) noexcept
{
    if (!isValidSurface(level, ref))
    {
        return false;
    }
    const Surface& s = level.sectors[static_cast<std::size_t>(ref.sector)]
        .surfaces[static_cast<std::size_t>(ref.surface)];
    if ((s.surfaceFlags & SF_CogLinked) != 0)
    {
        return true;
    }
    for (const TrackedCogSurfaceSlot& slot : tracked)
    {
        if (slot.before == ref)
        {
            return true;
        }
    }
    return false;
}

void applyRemappedSectorSurfacesToCogs(
    Level& level,
    const std::int32_t targetSector,
    const std::span<const TrackedCogSurfaceSlot> tracked,
    const std::span<const std::int32_t> oldToNewSurfaceInTargetSector) noexcept
{
    for (const TrackedCogSurfaceSlot& slot : tracked)
    {
        SurfaceRef dest = slot.before;
        if (dest.sector == targetSector)
        {
            if (dest.surface >= 0
                && static_cast<std::size_t>(dest.surface) < oldToNewSurfaceInTargetSector.size())
            {
                const std::int32_t mappedSurf =
                    oldToNewSurfaceInTargetSector[static_cast<std::size_t>(dest.surface)];
                dest = (mappedSurf >= 0) ? SurfaceRef{ targetSector, mappedSurf } : SurfaceRef{ -1, -1 };
            }
            else
            {
                dest = SurfaceRef{ -1, -1 };
            }
        }

        CogValue& val = level.cogs[slot.cogIndex].values[slot.valueIndex];
        const std::int32_t newGlobal = (dest.sector >= 0 && dest.surface >= 0)
            ? level.getGlobalSurfaceNumber(dest.sector, dest.surface)
            : -1;
        if (val.intValue != newGlobal)
        {
            val.intValue = newGlobal;
            val.stringValue.clear();
        }
    }
}

[[nodiscard]] bool solve3x3Linear(
    const TVector& n0, const double d0,
    const TVector& n1, const double d1,
    const TVector& n2, const double d2,
    TVector& outPoint) noexcept
{
    const TVector c12 = n1.Cross(n2);
    const double det = n0.Dot(c12);
    if (!std::isfinite(det) || std::abs(det) <= 1e-10)
    {
        return false;
    }
    const TVector c20 = n2.Cross(n0);
    const TVector c01 = n0.Cross(n1);
    outPoint = (c12.Scaled(d0) + c20.Scaled(d1) + c01.Scaled(d2)).Scaled(1.0 / det);
    return isFiniteVec(outPoint);
}

} // namespace

// ============================================================================
// 1. levelBuildConeSector
// ============================================================================

sed::assets::Result<std::int32_t> levelBuildConeSector(
    Level& level,
    const ConeSectorOptions& options)
{
    if (!isFiniteVec(options.baseCenter) || !isFiniteVec(options.axisDir))
    {
        return Result<std::int32_t>::failure("Cone baseCenter and axisDir must be finite");
    }
    const double axisLen = options.axisDir.Length();
    if (!std::isfinite(axisLen) || axisLen <= 1e-6)
    {
        return Result<std::int32_t>::failure("Cone axisDir must be non-zero");
    }
    if (!std::isfinite(options.baseRadius) || options.baseRadius <= 1e-4)
    {
        return Result<std::int32_t>::failure("Cone baseRadius must be > 1e-4");
    }
    if (!std::isfinite(options.topRadius) || options.topRadius < 0.0)
    {
        return Result<std::int32_t>::failure("Cone topRadius must be >= 0");
    }
    if (!std::isfinite(options.height) || options.height <= 1e-4)
    {
        return Result<std::int32_t>::failure("Cone height must be > 1e-4");
    }
    const std::size_t maxCorners = maxSurfaceVerticesForProject(level.kind);
    const auto maxSides = static_cast<std::int32_t>(std::min<std::size_t>(kMaxRetailSurfaceVertices, maxCorners));
    if (options.sides < 3 || options.sides > maxSides)
    {
        return Result<std::int32_t>::failure(
            "Cone sides must be in [3, 24] to satisfy retail surface vertex limits");
    }

    TVector axisUnit{};
    TVector e1{};
    TVector e2{};
    buildOrthonormalAxisFrame(options.axisDir, axisUnit, e1, e2);

    const auto n = static_cast<std::size_t>(options.sides);
    const bool isFrustum = (options.topRadius > 1e-6);

    // Precompute radial unit vectors so top & bottom chords share identical directions to machine precision.
    std::vector<TVector> radialDirs(n);
    for (std::size_t k = 0; k < n; ++k)
    {
        const double theta = (2.0 * std::numbers::pi * static_cast<double>(k)) / static_cast<double>(n);
        radialDirs[k] = e1.Scaled(std::cos(theta)) + e2.Scaled(std::sin(theta));
    }

    Sector sec{};
    sec.vertices.reserve(isFrustum ? (2u * n) : (n + 1u));

    for (std::size_t k = 0; k < n; ++k)
    {
        const TVector p = options.baseCenter + radialDirs[k].Scaled(options.baseRadius);
        sec.vertices.push_back(Vertex{ .x = p.x, .y = p.y, .z = p.z, .mark = 0 });
    }

    const TVector topCenter = options.baseCenter + axisUnit.Scaled(options.height);
    if (isFrustum)
    {
        for (std::size_t k = 0; k < n; ++k)
        {
            const TVector p = topCenter + radialDirs[k].Scaled(options.topRadius);
            sec.vertices.push_back(Vertex{ .x = p.x, .y = p.y, .z = p.z, .mark = 0 });
        }
    }
    else
    {
        sec.vertices.push_back(Vertex{ .x = topCenter.x, .y = topCenter.y, .z = topCenter.z, .mark = 0 });
    }

    const TVector interiorPoint = options.baseCenter
        + axisUnit.Scaled(isFrustum ? (0.5 * options.height) : (0.25 * options.height));

    const auto addFace = [&](std::vector<std::int32_t> loop) -> bool
    {
        Surface s{};
        initDefaultGeneratedSurface(level.kind, options.material, s);
        s.vertices = std::move(loop);
        if (!orientSurfaceInwardAndMapUv(level, sec, interiorPoint, s))
        {
            return false;
        }
        sec.surfaces.push_back(std::move(s));
        return true;
    };

    // Base cap N-gon.
    {
        std::vector<std::int32_t> baseLoop(n);
        for (std::size_t k = 0; k < n; ++k)
        {
            baseLoop[k] = static_cast<std::int32_t>(k);
        }
        if (!addFace(std::move(baseLoop)))
        {
            return Result<std::int32_t>::failure("Failed to orient cone base surface");
        }
    }

    if (isFrustum)
    {
        // Top cap N-gon.
        std::vector<std::int32_t> topLoop(n);
        for (std::size_t k = 0; k < n; ++k)
        {
            topLoop[k] = static_cast<std::int32_t>(n + k);
        }
        if (!addFace(std::move(topLoop)))
        {
            return Result<std::int32_t>::failure("Failed to orient frustum top surface");
        }

        // N lateral planar trapezoid quads (with automatic diagonal split fallback if axis tilt induces ULP drift).
        for (std::size_t k = 0; k < n; ++k)
        {
            const auto b0 = static_cast<std::int32_t>(k);
            const auto b1 = static_cast<std::int32_t>((k + 1u) % n);
            const auto t0 = static_cast<std::int32_t>(n + k);
            const auto t1 = static_cast<std::int32_t>(n + ((k + 1u) % n));

            Surface quad{};
            initDefaultGeneratedSurface(level.kind, options.material, quad);
            quad.vertices = { b0, b1, t1, t0 };
            if (orientSurfaceInwardAndMapUv(level, sec, interiorPoint, quad)
                && surfaceIsPlanar(sec, quad)
                && surfaceIsConvex(sec, quad))
            {
                sec.surfaces.push_back(std::move(quad));
            }
            else
            {
                if (!addFace({ b0, b1, t1 }) || !addFace({ b0, t1, t0 }))
                {
                    return Result<std::int32_t>::failure("Failed to build frustum lateral surfaces");
                }
            }
        }
    }
    else
    {
        const auto apexIdx = static_cast<std::int32_t>(n);
        for (std::size_t k = 0; k < n; ++k)
        {
            const auto b0 = static_cast<std::int32_t>(k);
            const auto b1 = static_cast<std::int32_t>((k + 1u) % n);
            if (!addFace({ b0, b1, apexIdx }))
            {
                return Result<std::int32_t>::failure("Failed to build cone lateral triangle");
            }
        }
    }

    if (!verifyClosedConvexSector(sec, kMaxRetailSurfaceVertices))
    {
        return Result<std::int32_t>::failure("Generated cone/frustum failed convex sector verification");
    }

    return Result<std::int32_t>::success(publishGeneratedSector(level, std::move(sec), options.layer));
}

// ============================================================================
// 2. levelBuildSphereSector
// ============================================================================

sed::assets::Result<std::int32_t> levelBuildSphereSector(
    Level& level,
    const SphereSectorOptions& options)
{
    if (!isFiniteVec(options.center) || !isFiniteVec(options.axisDir))
    {
        return Result<std::int32_t>::failure("Sphere center and axisDir must be finite");
    }
    const double axisLen = options.axisDir.Length();
    if (!std::isfinite(axisLen) || axisLen <= 1e-6)
    {
        return Result<std::int32_t>::failure("Sphere axisDir must be non-zero");
    }
    if (!std::isfinite(options.radius) || options.radius <= 1e-4)
    {
        return Result<std::int32_t>::failure("Sphere radius must be > 1e-4");
    }
    if (options.slices < 3 || options.slices > 24)
    {
        return Result<std::int32_t>::failure("Sphere slices must be in [3, 24]");
    }
    if (options.stacks < 2 || options.stacks > 24)
    {
        return Result<std::int32_t>::failure("Sphere stacks must be in [2, 24]");
    }

    TVector axisUnit{};
    TVector e1{};
    TVector e2{};
    buildOrthonormalAxisFrame(options.axisDir, axisUnit, e1, e2);

    const auto nSlices = static_cast<std::size_t>(options.slices);
    const auto nStacks = static_cast<std::size_t>(options.stacks);

    std::vector<TVector> radialDirs(nSlices);
    for (std::size_t k = 0; k < nSlices; ++k)
    {
        const double theta = (2.0 * std::numbers::pi * static_cast<double>(k)) / static_cast<double>(nSlices);
        radialDirs[k] = e1.Scaled(std::cos(theta)) + e2.Scaled(std::sin(theta));
    }

    Sector sec{};
    sec.vertices.reserve(2u + (nStacks - 1u) * nSlices);

    // Vertex 0: south pole, Vertex 1: north pole.
    const TVector southPole = options.center - axisUnit.Scaled(options.radius);
    const TVector northPole = options.center + axisUnit.Scaled(options.radius);
    sec.vertices.push_back(Vertex{ .x = southPole.x, .y = southPole.y, .z = southPole.z, .mark = 0 });
    sec.vertices.push_back(Vertex{ .x = northPole.x, .y = northPole.y, .z = northPole.z, .mark = 0 });

    const auto ringVert = [&](const std::size_t stackIdx, const std::size_t sliceIdx) -> std::int32_t
    {
        return static_cast<std::int32_t>(2u + (stackIdx - 1u) * nSlices + (sliceIdx % nSlices));
    };

    for (std::size_t s = 1; s < nStacks; ++s)
    {
        const double phi = -0.5 * std::numbers::pi
            + (std::numbers::pi * static_cast<double>(s)) / static_cast<double>(nStacks);
        const double zOff = options.radius * std::sin(phi);
        const double rRing = options.radius * std::cos(phi);
        const TVector ringCenter = options.center + axisUnit.Scaled(zOff);
        for (std::size_t k = 0; k < nSlices; ++k)
        {
            const TVector p = ringCenter + radialDirs[k].Scaled(rRing);
            sec.vertices.push_back(Vertex{ .x = p.x, .y = p.y, .z = p.z, .mark = 0 });
        }
    }

    const auto addFace = [&](std::vector<std::int32_t> loop) -> bool
    {
        Surface surf{};
        initDefaultGeneratedSurface(level.kind, options.material, surf);
        surf.vertices = std::move(loop);
        if (!orientSurfaceInwardAndMapUv(level, sec, options.center, surf))
        {
            return false;
        }
        sec.surfaces.push_back(std::move(surf));
        return true;
    };

    // South polar triangle fan (stack 0 -> ring 1).
    for (std::size_t k = 0; k < nSlices; ++k)
    {
        if (!addFace({ 0, ringVert(1u, k), ringVert(1u, k + 1u) }))
        {
            return Result<std::int32_t>::failure("Failed to build sphere south polar cap");
        }
    }

    // Mid-latitude trapezoid quads (rings 1 .. nStacks - 1).
    for (std::size_t s = 1; s + 1u < nStacks; ++s)
    {
        for (std::size_t k = 0; k < nSlices; ++k)
        {
            const std::int32_t v00 = ringVert(s, k);
            const std::int32_t v10 = ringVert(s, k + 1u);
            const std::int32_t v11 = ringVert(s + 1u, k + 1u);
            const std::int32_t v01 = ringVert(s + 1u, k);

            Surface quad{};
            initDefaultGeneratedSurface(level.kind, options.material, quad);
            quad.vertices = { v00, v10, v11, v01 };
            if (orientSurfaceInwardAndMapUv(level, sec, options.center, quad)
                && surfaceIsPlanar(sec, quad)
                && surfaceIsConvex(sec, quad))
            {
                sec.surfaces.push_back(std::move(quad));
            }
            else
            {
                if (!addFace({ v00, v10, v11 }) || !addFace({ v00, v11, v01 }))
                {
                    return Result<std::int32_t>::failure("Failed to build sphere latitude band");
                }
            }
        }
    }

    // North polar triangle fan (ring nStacks - 1 -> vertex 1).
    for (std::size_t k = 0; k < nSlices; ++k)
    {
        if (!addFace({ 1, ringVert(nStacks - 1u, k + 1u), ringVert(nStacks - 1u, k) }))
        {
            return Result<std::int32_t>::failure("Failed to build sphere north polar cap");
        }
    }

    if (!verifyClosedConvexSector(sec, kMaxRetailSurfaceVertices))
    {
        return Result<std::int32_t>::failure("Generated UV-sphere failed convex sector verification");
    }

    return Result<std::int32_t>::success(publishGeneratedSector(level, std::move(sec), options.layer));
}

// ============================================================================
// 3. levelBuildSectorFromPointCloud
// ============================================================================

sed::assets::Result<std::int32_t> levelBuildSectorFromPointCloud(
    Level& level,
    const std::span<const TVector> points,
    const double coplanarMergeTol)
{
    const std::size_t maxCorners = std::min<std::size_t>(
        kMaxRetailSurfaceVertices,
        maxSurfaceVerticesForProject(level.kind));

    Result<HullMeshResult> hullRes = computeConvexHull3D(points, coplanarMergeTol, maxCorners);
    if (!hullRes.ok())
    {
        return Result<std::int32_t>::failure(hullRes.error());
    }

    const HullMeshResult& hull = *hullRes;
    Sector sec{};
    sec.vertices.reserve(hull.vertices.size());
    for (const TVector& p : hull.vertices)
    {
        sec.vertices.push_back(Vertex{ .x = p.x, .y = p.y, .z = p.z, .mark = 0 });
    }

    sec.surfaces.reserve(hull.outwardPolygons.size());
    for (const std::vector<std::int32_t>& outwardLoop : hull.outwardPolygons)
    {
        Surface surf{};
        initDefaultGeneratedSurface(level.kind, "dflt.mat", surf);
        surf.vertices = outwardLoop;
        if (!orientSurfaceInwardAndMapUv(level, sec, hull.interiorPoint, surf))
        {
            return Result<std::int32_t>::failure("Failed to orient convex-hull facet inward");
        }
        sec.surfaces.push_back(std::move(surf));
    }

    if (!verifyClosedConvexSector(sec, maxCorners))
    {
        return Result<std::int32_t>::failure("Convex hull sector failed closed-convexity verification");
    }

    return Result<std::int32_t>::success(publishGeneratedSector(level, std::move(sec), 0));
}

// ============================================================================
// 4. levelDeleteSectorVertex / levelDissolveSectorVertex
// ============================================================================

sed::assets::Result<VertexDeleteReceipt> levelDeleteSectorVertex(
    Level& level,
    const VertexRef target,
    const bool force)
{
    return levelDeleteSectorVertex(
        level,
        target.sector,
        target.vertex,
        VertexDeleteOptions{ .force = force });
}

sed::assets::Result<VertexDeleteReceipt> levelDissolveSectorVertex(
    Level& level,
    const std::int32_t sector,
    const std::int32_t vertex,
    const bool force)
{
    return levelDeleteSectorVertex(
        level,
        sector,
        vertex,
        VertexDeleteOptions{ .force = force });
}

sed::assets::Result<VertexDeleteReceipt> levelDeleteSectorVertex(
    Level& level,
    const std::int32_t sectorIndex,
    const std::int32_t vertexIndex,
    const VertexDeleteOptions& options)
{
    if (!isValidSector(level, sectorIndex))
    {
        return Result<VertexDeleteReceipt>::failure("Invalid sector index");
    }
    if (level.hasAmbiguousPendingJklCogSurfaceReferences())
    {
        return Result<VertexDeleteReceipt>::failure(
            "Level has unhydrated JKL COG surface references");
    }

    const Sector& origSec = level.sectors[static_cast<std::size_t>(sectorIndex)];
    if (vertexIndex < 0 || static_cast<std::size_t>(vertexIndex) >= origSec.vertices.size())
    {
        return Result<VertexDeleteReceipt>::failure("Invalid vertex index");
    }
    if (!options.force && (origSec.editorFlags & EF_Pinned) != 0u)
    {
        return Result<VertexDeleteReceipt>::failure(
            "Sector is pinned (EF_Pinned); pass force=true to modify");
    }

    // Check incident surfaces for adjoins & count incident faces.
    std::vector<std::int32_t> incidentSurfaces{};
    for (std::size_t si = 0; si < origSec.surfaces.size(); ++si)
    {
        const Surface& s = origSec.surfaces[si];
        if (std::find(s.vertices.begin(), s.vertices.end(), vertexIndex) != s.vertices.end())
        {
            incidentSurfaces.push_back(static_cast<std::int32_t>(si));
            if (s.adjoin.has_value() && !options.force)
            {
                return Result<VertexDeleteReceipt>::failure(
                    "Vertex belongs to an adjoined portal surface; pass force=true to unadjoin and dissolve");
            }
        }
    }

    // Work on a candidate Level so failure leaves `level` 100% untouched.
    Level candidate = level;
    if (options.force)
    {
        for (const std::int32_t si : incidentSurfaces)
        {
            const SurfaceRef sref{ sectorIndex, si };
            if (isValidSurface(candidate, sref)
                && candidate.sectors[static_cast<std::size_t>(sectorIndex)]
                    .surfaces[static_cast<std::size_t>(si)].adjoin.has_value())
            {
                (void)levelUnadjoinSurface(candidate, sref);
            }
        }
    }

    // Fast path 1: If `vertexIndex` is a redundant collinear edge midpoint (or unreferenced vertex),
    // delegate to `edit.hpp`'s `levelDeleteSectorVertex(Level&, int32_t, int32_t, bool)` and verify convexity.
    {
        Level collinearTrial = candidate;
        if (::sed::level::levelDeleteSectorVertex(collinearTrial, sectorIndex, vertexIndex, true))
        {
            const Sector& trialSec = collinearTrial.sectors[static_cast<std::size_t>(sectorIndex)];
            if (sectorIsConvexAsStored(trialSec))
            {
                level = std::move(collinearTrial);
                levelRecalcSector(level, sectorIndex);
                const Sector& finalSec = level.sectors[static_cast<std::size_t>(sectorIndex)];
                return Result<VertexDeleteReceipt>::success(VertexDeleteReceipt{
                    .sectorIndex = sectorIndex,
                    .deletedVertex = vertexIndex,
                    .verticesRemaining = finalSec.vertices.size(),
                    .surfacesRemaining = finalSec.surfaces.size(),
                    .updatedSurfaces = incidentSurfaces.size(),
                    .rebuiltCapSurfaces = 0u,
                    .wasRedundantCollinear = true,
                });
            }
        }
    }

    // Path 2: Convexity-preserving 3D corner truncation / hull rebuild over the remaining `V - 1` vertices.
    const Sector& candSec = candidate.sectors[static_cast<std::size_t>(sectorIndex)];
    if (candSec.vertices.size() <= 4u)
    {
        return Result<VertexDeleteReceipt>::failure(
            "Cannot delete vertex: a closed 3D convex sector requires at least 4 non-coplanar vertices");
    }

    const std::vector<TrackedCogSurfaceSlot> trackedCogSlots = collectCogSurfaceSlots(candidate);

    // Collect remaining `V - 1` vertices.
    std::vector<TVector> remainingPts{};
    remainingPts.reserve(candSec.vertices.size() - 1u);
    for (std::size_t vi = 0; vi < candSec.vertices.size(); ++vi)
    {
        if (static_cast<std::int32_t>(vi) != vertexIndex)
        {
            remainingPts.push_back(vertexVec(candSec.vertices[vi]));
        }
    }

    const std::size_t maxCorners = std::min<std::size_t>(
        kMaxRetailSurfaceVertices,
        maxSurfaceVerticesForProject(candidate.kind));

    Result<HullMeshResult> hullRes = computeConvexHull3D(
        remainingPts,
        options.coplanarMergeTol,
        maxCorners);
    if (!hullRes.ok())
    {
        return Result<VertexDeleteReceipt>::failure(
            "Deleting vertex would collapse sector convexity/volume: " + hullRes.error());
    }

    const HullMeshResult& hull = *hullRes;

    // Map surviving old vertex indices `vi != vertexIndex` to hull vertex indices (`-1` if dropped inside hull).
    std::vector<std::int32_t> oldVertToHullVert(candSec.vertices.size(), -1);
    for (std::size_t oldVi = 0; oldVi < candSec.vertices.size(); ++oldVi)
    {
        if (static_cast<std::int32_t>(oldVi) == vertexIndex)
        {
            continue;
        }
        const TVector p = vertexVec(candSec.vertices[oldVi]);
        for (std::size_t hVi = 0; hVi < hull.vertices.size(); ++hVi)
        {
            if (p.DistanceSqr(hull.vertices[hVi]) <= 1e-12)
            {
                oldVertToHullVert[oldVi] = static_cast<std::int32_t>(hVi);
                break;
            }
        }
    }

    // Verify no unaffected adjoined portal lost a vertex.
    for (std::size_t si = 0; si < candSec.surfaces.size(); ++si)
    {
        const Surface& s = candSec.surfaces[si];
        if (!s.adjoin.has_value())
        {
            continue;
        }
        for (const std::int32_t vi : s.vertices)
        {
            if (vi < 0 || oldVertToHullVert[static_cast<std::size_t>(vi)] < 0)
            {
                return Result<VertexDeleteReceipt>::failure(
                    "Deleting vertex would invalidate an adjoined surface");
            }
        }
    }

    // Determine template surface & average corner light from faces incident to `vertexIndex` for cap face(s).
    Surface capTemplate{};
    initDefaultGeneratedSurface(candidate.kind, "dflt.mat", capTemplate);
    ColorF avgLight{ 0.0f, 0.0f, 0.0f, 0.0f };
    std::size_t lightSamples = 0u;
    bool tookTemplate = false;

    for (const std::int32_t si : incidentSurfaces)
    {
        const Surface& inc = candSec.surfaces[static_cast<std::size_t>(si)];
        if (!tookTemplate)
        {
            capTemplate.material = inc.material.empty() ? "dflt.mat" : inc.material;
            capTemplate.surfaceFlags = inc.surfaceFlags & ~(SF_Floor | SF_CogLinked);
            capTemplate.faceFlags = inc.faceFlags & ~FF_SF_FLIP;
            capTemplate.geo = inc.geo;
            capTemplate.light = inc.light;
            capTemplate.tex = inc.tex;
            capTemplate.extraLight = inc.extraLight;
            capTemplate.adjoinFlags = inc.adjoinFlags;
            capTemplate.uScale = inc.uScale;
            capTemplate.vScale = inc.vScale;
            capTemplate.nMat = inc.nMat;
            tookTemplate = true;
        }
        for (const TexVertex& tv : inc.texVertices)
        {
            avgLight.r += tv.color.r;
            avgLight.g += tv.color.g;
            avgLight.b += tv.color.b;
            avgLight.a += tv.color.a;
            ++lightSamples;
        }
    }
    if (lightSamples > 0u)
    {
        const float inv = 1.0f / static_cast<float>(lightSamples);
        avgLight.r *= inv;
        avgLight.g *= inv;
        avgLight.b *= inv;
        avgLight.a *= inv;
    }
    else
    {
        avgLight = ColorWhite;
    }

    // Build rebuilt sector:
    // 1. Keep every original surface that still has >= 3 hull vertices and matches a hull facet's vertex set
    //    (preserving 100% of authored UVs, lights, materials, adjoins, and `logicalId`s!).
    // 2. Add any remaining hull facets as newly capped corner-cut surface(s).
    Sector nextSec = candSec;
    nextSec.vertices.clear();
    nextSec.vertices.reserve(hull.vertices.size());
    for (const TVector& p : hull.vertices)
    {
        nextSec.vertices.push_back(Vertex{ .x = p.x, .y = p.y, .z = p.z, .mark = 0 });
    }
    nextSec.surfaces.clear();

    std::vector<bool> hullFacetCovered(hull.outwardPolygons.size(), false);
    std::vector<std::int32_t> oldToNewSurf(candSec.surfaces.size(), -1);
    std::size_t updatedSurfacesCount = 0u;

    const auto sortedVertSet = [](const std::vector<std::int32_t>& loop)
    {
        std::vector<std::int32_t> s = loop;
        std::sort(s.begin(), s.end());
        return s;
    };

    std::vector<std::vector<std::int32_t>> hullSortedSets(hull.outwardPolygons.size());
    for (std::size_t hi = 0; hi < hull.outwardPolygons.size(); ++hi)
    {
        hullSortedSets[hi] = sortedVertSet(hull.outwardPolygons[hi]);
    }

    for (std::size_t si = 0; si < candSec.surfaces.size(); ++si)
    {
        const Surface& origSurf = candSec.surfaces[si];
        const bool touchedDeleted = (std::find(
            origSurf.vertices.begin(), origSurf.vertices.end(), vertexIndex) != origSurf.vertices.end());

        std::vector<std::int32_t> keptVerts{};
        std::vector<TexVertex> keptTvs{};
        keptVerts.reserve(origSurf.vertices.size());
        keptTvs.reserve(origSurf.texVertices.size());

        for (std::size_t k = 0; k < origSurf.vertices.size(); ++k)
        {
            const std::int32_t oldVi = origSurf.vertices[k];
            if (oldVi == vertexIndex)
            {
                continue;
            }
            const std::int32_t mappedVi = oldVertToHullVert[static_cast<std::size_t>(oldVi)];
            if (mappedVi >= 0)
            {
                keptVerts.push_back(mappedVi);
                keptTvs.push_back(
                    (k < origSurf.texVertices.size()) ? origSurf.texVertices[k] : TexVertex{});
            }
        }

        if (keptVerts.size() < 3u)
        {
            // Original triangle face collapsed to an edge when `vertexIndex` was removed.
            if (!options.force
                && surfaceHasActiveCogReference(
                    candidate, SurfaceRef{ sectorIndex, static_cast<std::int32_t>(si) }, trackedCogSlots))
            {
                return Result<VertexDeleteReceipt>::failure(
                    "Deleting vertex would collapse a COG-referenced triangle surface; pass force=true to override");
            }
            ++updatedSurfacesCount;
            continue;
        }

        const std::vector<std::int32_t> keptSet = sortedVertSet(keptVerts);
        std::optional<std::size_t> matchedHullIdx{};
        for (std::size_t hi = 0; hi < hull.outwardPolygons.size(); ++hi)
        {
            if (!hullFacetCovered[hi] && hullSortedSets[hi] == keptSet)
            {
                matchedHullIdx = hi;
                break;
            }
        }

        if (!matchedHullIdx.has_value())
        {
            if (!options.force
                && surfaceHasActiveCogReference(
                    candidate, SurfaceRef{ sectorIndex, static_cast<std::int32_t>(si) }, trackedCogSlots))
            {
                return Result<VertexDeleteReceipt>::failure(
                    "Deleting vertex reshapes a COG-referenced surface; pass force=true to override");
            }
            ++updatedSurfacesCount;
            continue;
        }

        hullFacetCovered[*matchedHullIdx] = true;
        Surface preserved = origSurf;
        preserved.vertices = std::move(keptVerts);
        preserved.texVertices = std::move(keptTvs);
        const TVector n = surfaceCalcNormalNewell(nextSec, preserved);
        if (n.LengthSqr() > 1e-18)
        {
            preserved.normal = n.Normalized();
        }
        surfaceCheckIfFloor(preserved);

        const auto newSurfIdx = static_cast<std::int32_t>(nextSec.surfaces.size());
        oldToNewSurf[si] = newSurfIdx;
        preserved.num = newSurfIdx;
        nextSec.surfaces.push_back(std::move(preserved));

        if (touchedDeleted)
        {
            ++updatedSurfacesCount;
        }
    }

    // Add cap surface(s) for all uncovered hull facets (the corner-cut bevel plane(s)!).
    std::size_t capSurfacesAdded = 0u;
    for (std::size_t hi = 0; hi < hull.outwardPolygons.size(); ++hi)
    {
        if (hullFacetCovered[hi])
        {
            continue;
        }
        Surface cap = capTemplate;
        cap.logicalId = candidate.allocateLogicalId();
        cap.vertices = hull.outwardPolygons[hi];
        if (!orientSurfaceInwardAndMapUv(candidate, nextSec, hull.interiorPoint, cap))
        {
            return Result<VertexDeleteReceipt>::failure("Failed to compute UVs on corner-cut cap surface");
        }
        for (TexVertex& tv : cap.texVertices)
        {
            tv.color = avgLight;
        }
        cap.num = static_cast<std::int32_t>(nextSec.surfaces.size());
        nextSec.surfaces.push_back(std::move(cap));
        ++capSurfacesAdded;
    }

    if (!verifyClosedConvexSector(nextSec, maxCorners))
    {
        return Result<VertexDeleteReceipt>::failure(
            "Resulting truncated sector failed closed-convexity verification");
    }

    // Update reciprocal mirror adjoins in neighboring sectors whose target surface index shifted inside `sectorIndex`.
    for (std::size_t oldSi = 0; oldSi < candSec.surfaces.size(); ++oldSi)
    {
        const Surface& origSurf = candSec.surfaces[oldSi];
        if (!origSurf.adjoin.has_value())
        {
            continue;
        }
        const std::int32_t newSi = oldToNewSurf[oldSi];
        const SurfaceRef mirror = *origSurf.adjoin;
        if (isValidSurface(candidate, mirror) && newSi >= 0)
        {
            Surface& mirrorSurf = candidate.sectors[static_cast<std::size_t>(mirror.sector)]
                .surfaces[static_cast<std::size_t>(mirror.surface)];
            if (mirrorSurf.adjoin == SurfaceRef{ sectorIndex, static_cast<std::int32_t>(oldSi) })
            {
                mirrorSurf.adjoin = SurfaceRef{ sectorIndex, newSi };
            }
        }
    }

    candidate.sectors[static_cast<std::size_t>(sectorIndex)] = std::move(nextSec);
    applyRemappedSectorSurfacesToCogs(candidate, sectorIndex, trackedCogSlots, oldToNewSurf);
    levelRecalcSector(candidate, sectorIndex);

    level = std::move(candidate);
    const Sector& finalSec = level.sectors[static_cast<std::size_t>(sectorIndex)];
    return Result<VertexDeleteReceipt>::success(VertexDeleteReceipt{
        .sectorIndex = sectorIndex,
        .deletedVertex = vertexIndex,
        .verticesRemaining = finalSec.vertices.size(),
        .surfacesRemaining = finalSec.surfaces.size(),
        .updatedSurfaces = updatedSurfacesCount,
        .rebuiltCapSurfaces = capSurfacesAdded,
        .wasRedundantCollinear = false,
    });
}

// ============================================================================
// 5. levelDeleteSurfaceAndMerge
// ============================================================================

sed::assets::Result<SurfaceDeleteReceipt> levelDeleteSurfaceAndMerge(
    Level& level,
    const SurfaceRef target,
    const bool force)
{
    if (!isValidSurface(level, target))
    {
        return Result<SurfaceDeleteReceipt>::failure("Invalid target SurfaceRef");
    }
    if (level.hasAmbiguousPendingJklCogSurfaceReferences())
    {
        return Result<SurfaceDeleteReceipt>::failure(
            "Level has unhydrated JKL COG surface references");
    }

    const Sector& origSec = level.sectors[static_cast<std::size_t>(target.sector)];
    const Surface& origSurf = origSec.surfaces[static_cast<std::size_t>(target.surface)];
    if (!force && (origSec.editorFlags & EF_Pinned) != 0u)
    {
        return Result<SurfaceDeleteReceipt>::failure(
            "Owning sector is pinned (EF_Pinned); pass force=true to override");
    }

    const std::vector<TrackedCogSurfaceSlot> trackedCogSlots = collectCogSurfaceSlots(level);
    if (!force && surfaceHasActiveCogReference(level, target, trackedCogSlots))
    {
        return Result<SurfaceDeleteReceipt>::failure(
            "Target surface is referenced by a placed COG; pass force=true to override");
    }

    // Case 1: Target is an adjoined portal -> dissolve portal by merging the two adjoined sectors!
    if (origSurf.adjoin.has_value())
    {
        const SurfaceRef mirror = *origSurf.adjoin;
        if (isValidSurface(level, mirror) && mirror.sector != target.sector)
        {
            const Sector& otherSec = level.sectors[static_cast<std::size_t>(mirror.sector)];
            if (!force && (otherSec.editorFlags & EF_Pinned) != 0u)
            {
                return Result<SurfaceDeleteReceipt>::failure(
                    "Adjoined neighbor sector is pinned (EF_Pinned); pass force=true to override");
            }
            if (!force && surfaceHasActiveCogReference(level, mirror, trackedCogSlots))
            {
                return Result<SurfaceDeleteReceipt>::failure(
                    "Mirror portal surface is referenced by a placed COG; pass force=true to override");
            }

            Level candidate = level;
            if (const std::optional<std::int32_t> mergedSec =
                    levelMergeSectors(candidate, target.sector, mirror.sector))
            {
                level = std::move(candidate);
                const Sector& surviving = level.sectors[static_cast<std::size_t>(*mergedSec)];
                return Result<SurfaceDeleteReceipt>::success(SurfaceDeleteReceipt{
                    .survivingSector = *mergedSec,
                    .mergedAdjoinedSector = true,
                    .mergedCoplanarNeighbor = false,
                    .dissolvedBoundingPlane = false,
                    .deletedRawSurface = false,
                    .surfacesRemaining = surviving.surfaces.size(),
                });
            }

            if (!force)
            {
                return Result<SurfaceDeleteReceipt>::failure(
                    "Deleting portal surface would produce a non-convex merged sector; pass force=true to delete raw surface");
            }
        }
    }

    // Case 2: Target shares a reversed edge with a coplanar same-sector neighbor -> merge surfaces cleanly!
    const std::size_t maxCorners = std::min<std::size_t>(
        kMaxRetailSurfaceVertices,
        maxSurfaceVerticesForProject(level.kind));

    for (std::size_t nbIdx = 0; nbIdx < origSec.surfaces.size(); ++nbIdx)
    {
        if (static_cast<std::int32_t>(nbIdx) == target.surface)
        {
            continue;
        }
        Level candidate = level;
        const SurfaceRef neighborRef{ target.sector, static_cast<std::int32_t>(nbIdx) };
        if (const std::optional<SurfaceRef> survivor = levelMergeSurfaces(candidate, neighborRef, target))
        {
            const Sector& candSec = candidate.sectors[static_cast<std::size_t>(survivor->sector)];
            const Surface& survSurf = candSec.surfaces[static_cast<std::size_t>(survivor->surface)];
            if (survSurf.vertices.size() <= maxCorners && sectorIsConvexAsStored(candSec))
            {
                level = std::move(candidate);
                const Sector& finalSec = level.sectors[static_cast<std::size_t>(survivor->sector)];
                return Result<SurfaceDeleteReceipt>::success(SurfaceDeleteReceipt{
                    .survivingSector = survivor->sector,
                    .mergedAdjoinedSector = false,
                    .mergedCoplanarNeighbor = true,
                    .dissolvedBoundingPlane = false,
                    .deletedRawSurface = false,
                    .surfacesRemaining = finalSec.surfaces.size(),
                });
            }
        }
    }

    // Case 3: Chamfer/bevel bounding-plane dissolve — check if the remaining `M >= 4` planes of `origSec`
    // still bound a finite closed 3D convex polyhedron (with zero adjoin breakage).
    if (!origSurf.adjoin.has_value()
        && origSec.surfaces.size() >= 5u
        && origSec.surfaces.size() <= 48u)
    {
        bool anyNeighborAdjoinAffected = false;
        std::unordered_set<std::int32_t> targetVerts(origSurf.vertices.begin(), origSurf.vertices.end());
        for (std::size_t si = 0; si < origSec.surfaces.size(); ++si)
        {
            if (static_cast<std::int32_t>(si) == target.surface)
            {
                continue;
            }
            const Surface& s = origSec.surfaces[si];
            if (!s.adjoin.has_value())
            {
                continue;
            }
            for (const std::int32_t vi : s.vertices)
            {
                if (targetVerts.contains(vi))
                {
                    anyNeighborAdjoinAffected = true;
                    break;
                }
            }
            if (anyNeighborAdjoinAffected)
            {
                break;
            }
        }

        if (!anyNeighborAdjoinAffected)
        {
            struct HalfSpace
            {
                std::size_t origSurfIdx{};
                TVector inwardNormal{}; // n . x >= offset
                double offset{};
            };

            std::vector<HalfSpace> planes{};
            planes.reserve(origSec.surfaces.size() - 1u);
            bool validPlanes = true;
            for (std::size_t si = 0; si < origSec.surfaces.size(); ++si)
            {
                if (static_cast<std::int32_t>(si) == target.surface)
                {
                    continue;
                }
                const Surface& s = origSec.surfaces[si];
                if (s.vertices.size() < 3u)
                {
                    validPlanes = false;
                    break;
                }
                TVector n = surfaceCalcNormalNewell(origSec, s);
                if (n.LengthSqr() <= 1e-18)
                {
                    validPlanes = false;
                    break;
                }
                n = n.Normalized();
                const TVector p0 = vertexVec(origSec.vertices[static_cast<std::size_t>(s.vertices[0])]);
                planes.push_back(HalfSpace{
                    .origSurfIdx = si,
                    .inwardNormal = n,
                    .offset = n.Dot(p0),
                });
            }

            if (validPlanes && planes.size() >= 4u)
            {
                const TBox bbox = sectorCalcBBox(origSec);
                const TVector center = sectorCalcCenter(origSec);
                const double diag = TVector{
                    bbox.x2 - bbox.x1,
                    bbox.y2 - bbox.y1,
                    bbox.z2 - bbox.z1 }.Length();
                const double maxBoundRadius = std::max(1.0, 8.0 * diag);
                const double planeEps = 1e-6 * std::max(1.0, diag);

                std::vector<TVector> candidateCorners{};
                for (std::size_t a = 0; a < planes.size(); ++a)
                {
                    for (std::size_t b = a + 1u; b < planes.size(); ++b)
                    {
                        for (std::size_t c = b + 1u; c < planes.size(); ++c)
                        {
                            TVector pt{};
                            if (!solve3x3Linear(
                                    planes[a].inwardNormal, planes[a].offset,
                                    planes[b].inwardNormal, planes[b].offset,
                                    planes[c].inwardNormal, planes[c].offset,
                                    pt))
                            {
                                continue;
                            }
                            if (pt.Distance(center) > maxBoundRadius)
                            {
                                continue;
                            }
                            bool insideAll = true;
                            for (const HalfSpace& hs : planes)
                            {
                                if (hs.inwardNormal.Dot(pt) - hs.offset < -planeEps)
                                {
                                    insideAll = false;
                                    break;
                                }
                            }
                            if (insideAll)
                            {
                                candidateCorners.push_back(pt);
                            }
                        }
                    }
                }

                // Also verify boundedness: test rays along `-origSurf.normal` and `±axes` do not satisfy all `n_i . d >= 0`.
                bool recedesToInfinity = false;
                const TVector outwardTarget = -surfaceCalcNormalNewell(origSec, origSurf).Normalized();
                const std::array<TVector, 7> testDirs{{
                    outwardTarget,
                    { 1.0, 0.0, 0.0 }, { -1.0, 0.0, 0.0 },
                    { 0.0, 1.0, 0.0 }, { 0.0, -1.0, 0.0 },
                    { 0.0, 0.0, 1.0 }, { 0.0, 0.0, -1.0 },
                }};
                for (const TVector& dir : testDirs)
                {
                    if (dir.LengthSqr() < 0.5)
                    {
                        continue;
                    }
                    bool allNonNegative = true;
                    for (const HalfSpace& hs : planes)
                    {
                        if (hs.inwardNormal.Dot(dir) < -1e-7)
                        {
                            allNonNegative = false;
                            break;
                        }
                    }
                    if (allNonNegative)
                    {
                        recedesToInfinity = true;
                        break;
                    }
                }

                if (!recedesToInfinity && candidateCorners.size() >= 4u)
                {
                    Result<HullMeshResult> hullRes =
                        computeConvexHull3D(candidateCorners, 1e-5, maxCorners);
                    if (hullRes.ok() && hullRes->outwardPolygons.size() == planes.size())
                    {
                        Level candidate = level;
                        Sector rebuilt = origSec;
                        rebuilt.vertices.clear();
                        for (const TVector& p : hullRes->vertices)
                        {
                            rebuilt.vertices.push_back(Vertex{ .x = p.x, .y = p.y, .z = p.z, .mark = 0 });
                        }
                        rebuilt.surfaces.clear();
                        std::vector<std::int32_t> oldToNewSurf(origSec.surfaces.size(), -1);
                        bool allMatched = true;

                        for (const std::vector<std::int32_t>& outLoop : hullRes->outwardPolygons)
                        {
                            Surface temp{};
                            temp.vertices = outLoop;
                            std::reverse(temp.vertices.begin() + 1, temp.vertices.end());
                            const TVector nIn = surfaceCalcNormalNewell(rebuilt, temp).Normalized();

                            std::optional<std::size_t> bestPlane{};
                            double bestDot = 0.999;
                            for (std::size_t pi = 0; pi < planes.size(); ++pi)
                            {
                                const double d = planes[pi].inwardNormal.Dot(nIn);
                                if (d > bestDot && oldToNewSurf[planes[pi].origSurfIdx] < 0)
                                {
                                    bestDot = d;
                                    bestPlane = pi;
                                }
                            }
                            if (!bestPlane.has_value())
                            {
                                allMatched = false;
                                break;
                            }

                            const std::size_t origSi = planes[*bestPlane].origSurfIdx;
                            Surface preserved = origSec.surfaces[origSi];
                            preserved.vertices = std::move(temp.vertices);
                            if (!orientSurfaceInwardAndMapUv(candidate, rebuilt, hullRes->interiorPoint, preserved))
                            {
                                allMatched = false;
                                break;
                            }
                            const auto newSi = static_cast<std::int32_t>(rebuilt.surfaces.size());
                            oldToNewSurf[origSi] = newSi;
                            preserved.num = newSi;
                            rebuilt.surfaces.push_back(std::move(preserved));
                        }

                        if (allMatched && verifyClosedConvexSector(rebuilt, maxCorners))
                        {
                            // Remap mirror adjoins in neighbors.
                            for (std::size_t oldSi = 0; oldSi < origSec.surfaces.size(); ++oldSi)
                            {
                                const Surface& s = origSec.surfaces[oldSi];
                                if (s.adjoin.has_value() && oldToNewSurf[oldSi] >= 0
                                    && isValidSurface(candidate, *s.adjoin))
                                {
                                    Surface& mirrorSurf = candidate.sectors[static_cast<std::size_t>(s.adjoin->sector)]
                                        .surfaces[static_cast<std::size_t>(s.adjoin->surface)];
                                    if (mirrorSurf.adjoin == SurfaceRef{ target.sector, static_cast<std::int32_t>(oldSi) })
                                    {
                                        mirrorSurf.adjoin = SurfaceRef{ target.sector, oldToNewSurf[oldSi] };
                                    }
                                }
                            }
                            candidate.sectors[static_cast<std::size_t>(target.sector)] = std::move(rebuilt);
                            applyRemappedSectorSurfacesToCogs(
                                candidate, target.sector, trackedCogSlots, oldToNewSurf);
                            levelRecalcSector(candidate, target.sector);
                            level = std::move(candidate);
                            return Result<SurfaceDeleteReceipt>::success(SurfaceDeleteReceipt{
                                .survivingSector = target.sector,
                                .mergedAdjoinedSector = false,
                                .mergedCoplanarNeighbor = false,
                                .dissolvedBoundingPlane = true,
                                .deletedRawSurface = false,
                                .surfacesRemaining = level.sectors[static_cast<std::size_t>(target.sector)].surfaces.size(),
                            });
                        }
                    }
                }
            }
        }
    }

    // Case 4: Unmergeable boundary surface — refuse when `!force`, or delete raw surface when `force == true`.
    if (!force)
    {
        return Result<SurfaceDeleteReceipt>::failure(
            "Cannot dissolve surface without breaking closed 3D sector convexity; pass force=true to delete raw surface");
    }

    if (!levelDeleteSurface(level, target))
    {
        return Result<SurfaceDeleteReceipt>::failure("Failed to delete target surface");
    }

    const std::size_t remaining = isValidSector(level, target.sector)
        ? level.sectors[static_cast<std::size_t>(target.sector)].surfaces.size()
        : 0u;
    return Result<SurfaceDeleteReceipt>::success(SurfaceDeleteReceipt{
        .survivingSector = target.sector,
        .mergedAdjoinedSector = false,
        .mergedCoplanarNeighbor = false,
        .dissolvedBoundingPlane = false,
        .deletedRawSurface = true,
        .surfacesRemaining = remaining,
    });
}

} // namespace sed::level
