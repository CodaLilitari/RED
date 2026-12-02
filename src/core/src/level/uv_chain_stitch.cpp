#include "sed/level/uv_chain_stitch.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <queue>
#include <set>
#include <utility>

#include "sed/level/geometry.hpp"
#include "sed/level/surface_validation.hpp"

namespace sed::level
{

namespace
{

struct FaceAffineUvMap
{
    TVector origin{};
    TVector unitNormal{};
    float u0{};
    float v0{};
    TVector gradU{};
    TVector gradV{};
    bool valid{ false };

    [[nodiscard]] std::pair<float, float> evaluate(const TVector& pt) const noexcept
    {
        const TVector rel = pt.Sub(origin);
        return {
            static_cast<float>(static_cast<double>(u0) + gradU.Dot(rel)),
            static_cast<float>(static_cast<double>(v0) + gradV.Dot(rel))
        };
    }
};

bool extractFacePointsAndNormal(
    const Level& level,
    const SurfaceRef ref,
    std::vector<TVector>& outPts,
    TVector& outUnitNormal) noexcept
{
    outPts.clear();
    if (ref.sector < 0 || static_cast<std::size_t>(ref.sector) >= level.sectors.size())
    {
        return false;
    }
    const Sector& sec = level.sectors[static_cast<std::size_t>(ref.sector)];
    if (ref.surface < 0 || static_cast<std::size_t>(ref.surface) >= sec.surfaces.size())
    {
        return false;
    }
    const Surface& surf = sec.surfaces[static_cast<std::size_t>(ref.surface)];
    if (surf.vertices.size() < 3 || surf.texVertices.size() != surf.vertices.size())
    {
        return false;
    }
    outPts.reserve(surf.vertices.size());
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
        outPts.push_back({ v.x, v.y, v.z });
    }
    for (const TexVertex& tv : surf.texVertices)
    {
        if (!std::isfinite(tv.u) || !std::isfinite(tv.v))
        {
            return false;
        }
    }

    TVector n = surf.normal;
    double nLen = n.Length();
    if (!std::isfinite(nLen) || nLen < 1e-6)
    {
        n = surfaceCalcNormalNewell(sec, surf);
        nLen = n.Length();
        if (!std::isfinite(nLen) || nLen < 1e-6)
        {
            return false;
        }
    }
    outUnitNormal = n.Scaled(1.0 / nLen);
    return true;
}

FaceAffineUvMap fitFaceAffineUvMap(
    const std::vector<TVector>& pts,
    const TVector& unitNormal,
    const std::vector<TexVertex>& tvs) noexcept
{
    FaceAffineUvMap map{};
    if (pts.size() < 3 || tvs.size() != pts.size())
    {
        return map;
    }

    const TVector refAxis = (std::abs(unitNormal.z) < 0.85)
        ? TVector{ 0.0, 0.0, 1.0 }
        : TVector{ 1.0, 0.0, 0.0 };
    TVector e1 = refAxis.Cross(unitNormal).Normalized();
    if (e1.LengthSqr() < 0.5)
    {
        e1 = TVector{ 0.0, 1.0, 0.0 }.Cross(unitNormal).Normalized();
    }
    const TVector e2 = unitNormal.Cross(e1).Normalized();

    map.origin = pts[0];
    map.unitNormal = unitNormal;
    map.u0 = tvs[0].u;
    map.v0 = tvs[0].v;

    // Linear least squares over all vertices relative to pts[0] in 2D basis (e1, e2):
    // [s11 s12] [gu1] = [bu1]
    double s11 = 0.0, s12 = 0.0, s22 = 0.0;
    double bu1 = 0.0, bu2 = 0.0, bv1 = 0.0, bv2 = 0.0;
    for (std::size_t i = 1; i < pts.size(); ++i)
    {
        const TVector d = pts[i].Sub(pts[0]);
        const double x1 = d.Dot(e1);
        const double x2 = d.Dot(e2);
        const double du = static_cast<double>(tvs[i].u) - static_cast<double>(tvs[0].u);
        const double dv = static_cast<double>(tvs[i].v) - static_cast<double>(tvs[0].v);
        s11 += x1 * x1;
        s12 += x1 * x2;
        s22 += x2 * x2;
        bu1 += x1 * du;
        bu2 += x2 * du;
        bv1 += x1 * dv;
        bv2 += x2 * dv;
    }

    const double det = s11 * s22 - s12 * s12;
    if (std::abs(det) <= 1e-14)
    {
        return map;
    }
    const double gu1 = (s22 * bu1 - s12 * bu2) / det;
    const double gu2 = (-s12 * bu1 + s11 * bu2) / det;
    const double gv1 = (s22 * bv1 - s12 * bv2) / det;
    const double gv2 = (-s12 * bv1 + s11 * bv2) / det;

    map.gradU = e1.Scaled(gu1).Add(e2.Scaled(gu2));
    map.gradV = e1.Scaled(gv1).Add(e2.Scaled(gv2));
    map.valid = true;
    return map;
}

struct SharedEdgeMatch
{
    std::size_t parentEdge{};
    std::size_t childEdge{};
    TVector p0{};
    TVector p1{};
    bool reversed{ true };
    bool found{ false };
};

SharedEdgeMatch findBestSharedEdge(
    const std::vector<TVector>& parentPts,
    const std::vector<TVector>& childPts,
    const double tol) noexcept
{
    SharedEdgeMatch best{};
    double bestLen = 0.0;
    const std::size_t np = parentPts.size();
    const std::size_t nc = childPts.size();
    for (std::size_t i = 0; i < np; ++i)
    {
        const TVector& a0 = parentPts[i];
        const TVector& a1 = parentPts[(i + 1) % np];
        const double edgeLen = a0.Distance(a1);
        if (edgeLen <= tol * 2.0)
        {
            continue;
        }
        for (std::size_t j = 0; j < nc; ++j)
        {
            const TVector& b0 = childPts[j];
            const TVector& b1 = childPts[(j + 1) % nc];
            if (a0.Distance(b1) <= tol && a1.Distance(b0) <= tol && edgeLen > bestLen)
            {
                best = { i, j, a0, a1, true, true };
                bestLen = edgeLen;
            }
            else if (a0.Distance(b0) <= tol && a1.Distance(b1) <= tol && edgeLen > bestLen)
            {
                best = { i, j, a0, a1, false, true };
                bestLen = edgeLen;
            }
        }
    }
    return best;
}

TVector polygonCentroid3D(const std::vector<TVector>& pts) noexcept
{
    TVector c{};
    if (pts.empty())
    {
        return c;
    }
    for (const TVector& p : pts)
    {
        c = c.Add(p);
    }
    return c.Scaled(1.0 / static_cast<double>(pts.size()));
}

bool buildPolygonIntrinsicSignature(
    const std::vector<TVector>& pts,
    const TVector& unitNormal,
    std::vector<double>& outLengths,
    std::vector<double>& outTurnAngles) noexcept
{
    const std::size_t n = pts.size();
    if (n < 3)
    {
        return false;
    }
    outLengths.resize(n);
    outTurnAngles.resize(n);
    std::vector<TVector> edgeDirs(n);
    for (std::size_t i = 0; i < n; ++i)
    {
        const TVector e = pts[(i + 1) % n].Sub(pts[i]);
        const double len = e.Length();
        if (len <= 1e-7)
        {
            return false;
        }
        outLengths[i] = len;
        edgeDirs[i] = e.Scaled(1.0 / len);
    }
    for (std::size_t i = 0; i < n; ++i)
    {
        const TVector& prevDir = edgeDirs[(i + n - 1) % n];
        const TVector& currDir = edgeDirs[i];
        const double sinTurn = unitNormal.Dot(prevDir.Cross(currDir));
        const double cosTurn = std::clamp(prevDir.Dot(currDir), -1.0, 1.0);
        outTurnAngles[i] = std::atan2(sinTurn, cosTurn);
    }
    return true;
}

} // namespace

UvStitchChainResult levelStitchUvChain(
    Level& level,
    const SurfaceRef anchor,
    const std::span<const SurfaceRef> targets,
    const UvStitchChainOptions& options)
{
    UvStitchChainResult result{};
    const double tol = (std::isfinite(options.edgeMatchTolerance) && options.edgeMatchTolerance > 0.0)
        ? options.edgeMatchTolerance
        : 2e-4;

    struct NodeData
    {
        SurfaceRef ref{};
        std::vector<TVector> pts{};
        TVector normal{};
    };

    NodeData anchorNode{};
    anchorNode.ref = anchor;
    if (!extractFacePointsAndNormal(level, anchor, anchorNode.pts, anchorNode.normal))
    {
        result.error = "anchor surface is invalid or lacks complete UVs";
        return result;
    }

    const Surface& anchorSurf = level.sectors[static_cast<std::size_t>(anchor.sector)]
        .surfaces[static_cast<std::size_t>(anchor.surface)];
    if (!fitFaceAffineUvMap(anchorNode.pts, anchorNode.normal, anchorSurf.texVertices).valid)
    {
        result.error = "anchor surface UV mapping is degenerate";
        return result;
    }

    // Build indexed node list: node 0 is `anchor`, nodes 1..K are distinct valid `targets`.
    std::vector<NodeData> nodes;
    nodes.push_back(std::move(anchorNode));
    std::set<std::pair<std::int32_t, std::int32_t>> seen{ { anchor.sector, anchor.surface } };

    for (const SurfaceRef ref : targets)
    {
        if (!seen.emplace(ref.sector, ref.surface).second)
        {
            continue;
        }
        NodeData nd{};
        nd.ref = ref;
        if (!extractFacePointsAndNormal(level, ref, nd.pts, nd.normal))
        {
            result.unreachableSurfaces.push_back(ref);
            continue;
        }
        nodes.push_back(std::move(nd));
    }

    const std::size_t numNodes = nodes.size();
    std::vector<std::vector<std::pair<std::size_t, SharedEdgeMatch>>> adj(numNodes);
    for (std::size_t i = 0; i < numNodes; ++i)
    {
        for (std::size_t j = i + 1; j < numNodes; ++j)
        {
            const SharedEdgeMatch mIJ = findBestSharedEdge(nodes[i].pts, nodes[j].pts, tol);
            if (mIJ.found)
            {
                const SharedEdgeMatch mJI = findBestSharedEdge(nodes[j].pts, nodes[i].pts, tol);
                adj[i].push_back({ j, mIJ });
                adj[j].push_back({ i, mJI });
            }
        }
    }

    // BFS shortest-path spanning tree from node 0 (anchor).
    std::vector<bool> visited(numNodes, false);
    std::vector<std::size_t> treeParent(numNodes, numNodes);
    std::queue<std::size_t> bfsQueue;
    visited[0] = true;
    bfsQueue.push(0);

    std::vector<std::vector<TexVertex>> stagedTvs(numNodes);
    stagedTvs[0] = anchorSurf.texVertices;

    while (!bfsQueue.empty())
    {
        const std::size_t pIdx = bfsQueue.front();
        bfsQueue.pop();

        const NodeData& parentNode = nodes[pIdx];
        const FaceAffineUvMap parentMap = fitFaceAffineUvMap(
            parentNode.pts, parentNode.normal, stagedTvs[pIdx]);
        if (!parentMap.valid)
        {
            continue;
        }
        const TVector parentCenter = polygonCentroid3D(parentNode.pts);

        for (const auto& [cIdx, match] : adj[pIdx])
        {
            if (visited[cIdx])
            {
                continue;
            }

            const NodeData& childNode = nodes[cIdx];
            const TVector hingeVec = match.p1.Sub(match.p0);
            const double hingeLen = hingeVec.Length();
            if (hingeLen <= 1e-8)
            {
                continue;
            }
            const TVector hHat = hingeVec.Scaled(1.0 / hingeLen);

            // Parent in-plane perpendicular pointing into parent interior:
            TVector tp = parentNode.normal.Cross(hHat).Normalized();
            if (parentCenter.Sub(match.p0).Dot(tp) < 0.0)
            {
                tp = tp.Scaled(-1.0);
            }

            // Child in-plane perpendicular pointing into child interior:
            const TVector childCenter = polygonCentroid3D(childNode.pts);
            TVector tc = childNode.normal.Cross(hHat).Normalized();
            if (childCenter.Sub(match.p0).Dot(tc) < 0.0)
            {
                tc = tc.Scaled(-1.0);
            }

            // Unfold child rigidly around hinge into parent's plane: x_unfold = p0 + s * hHat - w * tp.
            const Surface& origChildSurf = level.sectors[static_cast<std::size_t>(childNode.ref.sector)]
                .surfaces[static_cast<std::size_t>(childNode.ref.surface)];
            std::vector<TexVertex> nextChildTvs = origChildSurf.texVertices;

            bool finiteAll = true;
            for (std::size_t vi = 0; vi < childNode.pts.size(); ++vi)
            {
                const TVector rel = childNode.pts[vi].Sub(match.p0);
                const double s = rel.Dot(hHat);
                const double w = rel.Dot(tc);
                const TVector unfolded = match.p0.Add(hHat.Scaled(s)).Sub(tp.Scaled(w));
                const auto [uVal, vVal] = parentMap.evaluate(unfolded);
                if (!std::isfinite(uVal) || !std::isfinite(vVal))
                {
                    finiteAll = false;
                    break;
                }
                nextChildTvs[vi].u = uVal;
                nextChildTvs[vi].v = vVal;
                // nextChildTvs[vi].color is preserved intact!
            }
            if (!finiteAll)
            {
                continue;
            }

            visited[cIdx] = true;
            treeParent[cIdx] = pIdx;
            stagedTvs[cIdx] = std::move(nextChildTvs);
            result.stitchedSurfaces.push_back(childNode.ref);
            bfsQueue.push(cIdx);
        }
    }

    // Record unreachable target faces and measure closed-loop seam delta across non-tree shared edges.
    for (std::size_t i = 1; i < numNodes; ++i)
    {
        if (!visited[i])
        {
            result.unreachableSurfaces.push_back(nodes[i].ref);
        }
    }

    for (std::size_t i = 0; i < numNodes; ++i)
    {
        if (!visited[i])
        {
            continue;
        }
        for (const auto& [j, match] : adj[i])
        {
            if (j <= i || !visited[j])
            {
                continue;
            }
            if (treeParent[i] == j || treeParent[j] == i)
            {
                continue; // Tree edge has 0 seam error by construction!
            }
            ++result.closedLoopEdgeCount;
            const std::size_t i0 = match.parentEdge;
            const std::size_t i1 = (match.parentEdge + 1) % nodes[i].pts.size();
            const std::size_t j0 = match.reversed
                ? (match.childEdge + 1) % nodes[j].pts.size()
                : match.childEdge;
            const std::size_t j1 = match.reversed
                ? match.childEdge
                : (match.childEdge + 1) % nodes[j].pts.size();

            const double du0 = std::abs(static_cast<double>(stagedTvs[i][i0].u) - static_cast<double>(stagedTvs[j][j0].u));
            const double dv0 = std::abs(static_cast<double>(stagedTvs[i][i0].v) - static_cast<double>(stagedTvs[j][j0].v));
            const double du1 = std::abs(static_cast<double>(stagedTvs[i][i1].u) - static_cast<double>(stagedTvs[j][j1].u));
            const double dv1 = std::abs(static_cast<double>(stagedTvs[i][i1].v) - static_cast<double>(stagedTvs[j][j1].v));
            result.closedLoopSeamDelta = std::max({ result.closedLoopSeamDelta, du0, dv0, du1, dv1 });
        }
    }

    // Publish all staged UVs atomically.
    const Surface anchorCopy = anchorSurf;
    for (std::size_t i = 1; i < numNodes; ++i)
    {
        if (!visited[i])
        {
            continue;
        }
        Surface& dst = level.sectors[static_cast<std::size_t>(nodes[i].ref.sector)]
            .surfaces[static_cast<std::size_t>(nodes[i].ref.surface)];
        dst.texVertices = std::move(stagedTvs[i]);
        if (options.propagateUvScale)
        {
            dst.uScale = anchorCopy.uScale;
            dst.vScale = anchorCopy.vScale;
        }
        if (options.copyMaterial)
        {
            dst.material = anchorCopy.material;
            dst.nMat = anchorCopy.nMat;
        }
    }

    result.ok = true;
    return result;
}

CongruentUvTransferResult levelTransferCongruentSurfaceUv(
    Level& level,
    const SurfaceRef source,
    const std::span<const SurfaceRef> targets,
    const std::uint32_t copyFieldsMask,
    const double congruenceTolerance)
{
    CongruentUvTransferResult result{};
    const double tol = (std::isfinite(congruenceTolerance) && congruenceTolerance > 0.0)
        ? congruenceTolerance
        : 1e-3;

    std::vector<TVector> srcPts;
    TVector srcNormal{};
    if (!extractFacePointsAndNormal(level, source, srcPts, srcNormal))
    {
        result.error = "source surface is invalid or lacks complete UVs";
        return result;
    }

    std::vector<double> srcLens;
    std::vector<double> srcAngles;
    if (!buildPolygonIntrinsicSignature(srcPts, srcNormal, srcLens, srcAngles))
    {
        result.error = "source surface has degenerate edges";
        return result;
    }

    const Surface srcSnapshot = level.sectors[static_cast<std::size_t>(source.sector)]
        .surfaces[static_cast<std::size_t>(source.surface)];
    const std::size_t n = srcPts.size();

    for (const SurfaceRef tgtRef : targets)
    {
        if (tgtRef == source)
        {
            continue;
        }
        std::vector<TVector> tgtPts;
        TVector tgtNormal{};
        if (!extractFacePointsAndNormal(level, tgtRef, tgtPts, tgtNormal) || tgtPts.size() != n)
        {
            result.rejectedSurfaces.push_back(tgtRef);
            continue;
        }

        std::vector<double> tgtLens;
        std::vector<double> tgtAngles;
        if (!buildPolygonIntrinsicSignature(tgtPts, tgtNormal, tgtLens, tgtAngles))
        {
            result.rejectedSurfaces.push_back(tgtRef);
            continue;
        }

        double bestScore = std::numeric_limits<double>::infinity();
        double bestMaxResidual = std::numeric_limits<double>::infinity();
        std::size_t bestShift = 0;
        bool bestReflected = false;

        for (int refl = 0; refl < 2; ++refl)
        {
            const bool isReflected = (refl == 1);
            for (std::size_t shift = 0; shift < n; ++shift)
            {
                double sumSq = 0.0;
                double maxRes = 0.0;
                for (std::size_t k = 0; k < n; ++k)
                {
                    const std::size_t tgtCorner = isReflected
                        ? (shift + n - (k % n)) % n
                        : (shift + k) % n;
                    const std::size_t tgtEdge = isReflected
                        ? (shift + 2u * n - k - 1u) % n
                        : (shift + k) % n;

                    const double dLen = std::abs(srcLens[k] - tgtLens[tgtEdge]);
                    // Under reflection of corner traversal, interior turn angle magnitude stays identical!
                    double dAng = std::abs(std::abs(srcAngles[k]) - std::abs(tgtAngles[tgtCorner]));
                    if (!isReflected)
                    {
                        dAng = std::abs(srcAngles[k] - tgtAngles[tgtCorner]);
                    }
                    if (dAng > std::numbers::pi_v<double>)
                    {
                        dAng = 2.0 * std::numbers::pi_v<double> - dAng;
                    }
                    maxRes = std::max({ maxRes, dLen, dAng });
                    sumSq += dLen * dLen + dAng * dAng;
                }
                // Slight bias (+1e-9) against reflection so symmetric shapes keep upright unreflected UVs.
                const double penalized = sumSq + (isReflected ? 1e-9 : 0.0);
                if (penalized < bestScore)
                {
                    bestScore = penalized;
                    bestMaxResidual = maxRes;
                    bestShift = shift;
                    bestReflected = isReflected;
                }
            }
        }

        if (bestMaxResidual > tol)
        {
            result.rejectedSurfaces.push_back(tgtRef);
            continue;
        }

        result.maxResidual = std::max(result.maxResidual, bestMaxResidual);
        Surface& dst = level.sectors[static_cast<std::size_t>(tgtRef.sector)]
            .surfaces[static_cast<std::size_t>(tgtRef.surface)];

        for (std::size_t k = 0; k < n; ++k)
        {
            const std::size_t tgtCorner = bestReflected
                ? (bestShift + n - (k % n)) % n
                : (bestShift + k) % n;
            dst.texVertices[tgtCorner].u = srcSnapshot.texVertices[k].u;
            dst.texVertices[tgtCorner].v = srcSnapshot.texVertices[k].v;
            // dst.texVertices[tgtCorner].color preserved!
        }

        if ((copyFieldsMask & CongruentCopyField::Material) != 0u)
        {
            dst.material = srcSnapshot.material;
            dst.nMat = srcSnapshot.nMat;
        }
        if ((copyFieldsMask & CongruentCopyField::SurfaceFlags) != 0u)
        {
            dst.surfaceFlags = srcSnapshot.surfaceFlags;
        }
        if ((copyFieldsMask & CongruentCopyField::FaceFlags) != 0u)
        {
            dst.faceFlags = srcSnapshot.faceFlags;
        }
        if ((copyFieldsMask & CongruentCopyField::ExtraLight) != 0u)
        {
            dst.extraLight = srcSnapshot.extraLight;
        }
        if ((copyFieldsMask & CongruentCopyField::GeoLightTex) != 0u)
        {
            dst.geo = srcSnapshot.geo;
            dst.light = srcSnapshot.light;
            dst.tex = srcSnapshot.tex;
        }
        if ((copyFieldsMask & CongruentCopyField::UvScale) != 0u)
        {
            dst.uScale = srcSnapshot.uScale;
            dst.vScale = srcSnapshot.vScale;
        }

        result.transferredSurfaces.push_back(tgtRef);
    }

    result.ok = true;
    return result;
}

} // namespace sed::level
