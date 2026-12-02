#include "sed/level/structural_diff.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <limits>
#include <sstream>
#include <unordered_map>
#include <utility>

#include "sed/level/geometry.hpp"
#include "sed/text.hpp"

namespace sed::level
{
namespace
{

[[nodiscard]] double boxVolumeWithThicknessFloor(const TBox& b) noexcept
{
    const double dx = std::max(1e-3, b.x2 - b.x1);
    const double dy = std::max(1e-3, b.y2 - b.y1);
    const double dz = std::max(1e-3, b.z2 - b.z1);
    return dx * dy * dz;
}

[[nodiscard]] double computeBox3dIou(const TBox& a, const TBox& b) noexcept
{
    const double ix1 = std::max(a.x1, b.x1);
    const double iy1 = std::max(a.y1, b.y1);
    const double iz1 = std::max(a.z1, b.z1);
    const double ix2 = std::min(a.x2, b.x2);
    const double iy2 = std::min(a.y2, b.y2);
    const double iz2 = std::min(a.z2, b.z2);
    if (ix2 < ix1 - 1e-4 || iy2 < iy1 - 1e-4 || iz2 < iz1 - 1e-4)
    {
        return 0.0;
    }
    const double interVol =
        std::max(1e-3, ix2 - ix1) * std::max(1e-3, iy2 - iy1) * std::max(1e-3, iz2 - iz1);
    const double va = boxVolumeWithThicknessFloor(a);
    const double vb = boxVolumeWithThicknessFloor(b);
    const double uni = va + vb - interVol;
    return uni > 1e-12 ? std::clamp(interVol / uni, 0.0, 1.0) : 0.0;
}

[[nodiscard]] double computeVertexSetIou(
    const Sector& a,
    const Sector& b,
    const double tol) noexcept
{
    if (a.vertices.empty() && b.vertices.empty())
    {
        return 1.0;
    }
    if (a.vertices.empty() || b.vertices.empty())
    {
        return 0.0;
    }
    const double tol2 = tol * tol;
    std::vector<bool> usedB(b.vertices.size(), false);
    std::size_t matched = 0;
    for (const Vertex& va : a.vertices)
    {
        for (std::size_t j = 0; j < b.vertices.size(); ++j)
        {
            if (usedB[j])
            {
                continue;
            }
            const Vertex& vb = b.vertices[j];
            const double d2 = (va.x - vb.x) * (va.x - vb.x)
                + (va.y - vb.y) * (va.y - vb.y)
                + (va.z - vb.z) * (va.z - vb.z);
            if (d2 <= tol2)
            {
                usedB[j] = true;
                ++matched;
                break;
            }
        }
    }
    const std::size_t uni = a.vertices.size() + b.vertices.size() - matched;
    return uni > 0 ? static_cast<double>(matched) / static_cast<double>(uni) : 1.0;
}

[[nodiscard]] double combinedSectorSimilarity(const Sector& a, const TBox& boxA, const Sector& b, const TBox& boxB) noexcept
{
    const double boxIou = computeBox3dIou(boxA, boxB);
    if (boxIou <= 0.0)
    {
        return 0.0;
    }
    const double vertIou = computeVertexSetIou(a, b, 2e-3);
    return 0.5 * (boxIou + vertIou);
}

[[nodiscard]] TVector surfaceCentroid(const Sector& sector, const Surface& surf) noexcept
{
    if (surf.vertices.empty())
    {
        return TVector::zero;
    }
    TVector sum{};
    std::size_t valid = 0;
    for (const std::int32_t vi : surf.vertices)
    {
        if (vi >= 0 && static_cast<std::size_t>(vi) < sector.vertices.size())
        {
            const Vertex& v = sector.vertices[static_cast<std::size_t>(vi)];
            sum = sum + TVector{ v.x, v.y, v.z };
            ++valid;
        }
    }
    return valid > 0 ? sum * (1.0 / static_cast<double>(valid)) : TVector::zero;
}

[[nodiscard]] TVector surfaceInwardNormal(const Sector& sector, const Surface& surf) noexcept
{
    if (surf.normal.LengthSqr() > 1e-12)
    {
        return surf.normal.Normalized();
    }
    TVector n = surfaceCalcNormalNewell(sector, surf);
    if (n.LengthSqr() <= 1e-12 || surf.vertices.empty())
    {
        return TVector::zero;
    }
    n = n.Normalized();
    const std::int32_t v0i = surf.vertices[0];
    if (v0i >= 0 && static_cast<std::size_t>(v0i) < sector.vertices.size())
    {
        const Vertex& v0 = sector.vertices[static_cast<std::size_t>(v0i)];
        if (n.Dot(sectorCalcCenter(sector) - TVector{ v0.x, v0.y, v0.z }) < 0.0)
        {
            n = -n;
        }
    }
    return n;
}

[[nodiscard]] bool colorNear(const ColorF& a, const ColorF& b, const double eps) noexcept
{
    return std::abs(static_cast<double>(a.r) - static_cast<double>(b.r)) <= eps
        && std::abs(static_cast<double>(a.g) - static_cast<double>(b.g)) <= eps
        && std::abs(static_cast<double>(a.b) - static_cast<double>(b.b)) <= eps
        && std::abs(static_cast<double>(a.a) - static_cast<double>(b.a)) <= eps;
}

[[nodiscard]] std::vector<std::int32_t> matchSectorSurfaces(
    const Sector& secBefore,
    const Sector& secAfter,
    const double tol)
{
    std::vector<std::int32_t> bToA(secBefore.surfaces.size(), -1);
    std::vector<bool> usedA(secAfter.surfaces.size(), false);

    // Match by logicalId first when non-zero and unique.
    for (std::size_t i = 0; i < secBefore.surfaces.size(); ++i)
    {
        const std::uint64_t lid = secBefore.surfaces[i].logicalId;
        if (lid == 0)
        {
            continue;
        }
        std::int32_t match = -1;
        for (std::size_t j = 0; j < secAfter.surfaces.size(); ++j)
        {
            if (!usedA[j] && secAfter.surfaces[j].logicalId == lid)
            {
                match = (match == -1) ? static_cast<std::int32_t>(j) : -2;
            }
        }
        if (match >= 0)
        {
            bToA[i] = match;
            usedA[static_cast<std::size_t>(match)] = true;
        }
    }

    // Match remaining surfaces by polygon centroid + inward normal.
    for (std::size_t i = 0; i < secBefore.surfaces.size(); ++i)
    {
        if (bToA[i] >= 0)
        {
            continue;
        }
        const TVector cb = surfaceCentroid(secBefore, secBefore.surfaces[i]);
        const TVector nb = surfaceInwardNormal(secBefore, secBefore.surfaces[i]);
        double bestDist = std::max(0.05, tol * 10.0);
        std::int32_t bestJ = -1;
        for (std::size_t j = 0; j < secAfter.surfaces.size(); ++j)
        {
            if (usedA[j] || secAfter.surfaces[j].vertices.size() != secBefore.surfaces[i].vertices.size())
            {
                continue;
            }
            const TVector na = surfaceInwardNormal(secAfter, secAfter.surfaces[j]);
            if (nb.LengthSqr() > 1e-12 && na.LengthSqr() > 1e-12 && nb.Dot(na) < 0.95)
            {
                continue;
            }
            const double dist = cb.Distance(surfaceCentroid(secAfter, secAfter.surfaces[j]));
            if (dist <= bestDist)
            {
                bestDist = dist;
                bestJ = static_cast<std::int32_t>(j);
            }
        }
        if (bestJ >= 0)
        {
            bToA[i] = bestJ;
            usedA[static_cast<std::size_t>(bestJ)] = true;
        }
    }

    return bToA;
}

[[nodiscard]] std::string canonicalizeCogArg(
    const CogValue& v,
    const bool isBefore,
    const Level& owningLevel,
    const std::vector<std::int32_t>& beforeToAfterSector,
    const std::vector<std::int32_t>& beforeToAfterThing,
    const std::vector<std::vector<std::int32_t>>& beforeToAfterSurface)
{
    if (v.cogType == CogType::sec)
    {
        const std::int32_t s = v.intValue;
        if (s < 0)
        {
            return "sec:-1";
        }
        const std::int32_t mapped = isBefore
            ? ((static_cast<std::size_t>(s) < beforeToAfterSector.size()) ? beforeToAfterSector[static_cast<std::size_t>(s)] : -2)
            : s;
        return "sec:" + std::to_string(mapped);
    }
    if (v.cogType == CogType::thing)
    {
        const std::int32_t t = v.intValue;
        if (t < 0)
        {
            return "thing:-1";
        }
        const std::int32_t mapped = isBefore
            ? ((static_cast<std::size_t>(t) < beforeToAfterThing.size()) ? beforeToAfterThing[static_cast<std::size_t>(t)] : -2)
            : t;
        return "thing:" + std::to_string(mapped);
    }
    if (v.cogType == CogType::surface)
    {
        if (v.intValue < 0)
        {
            return "surf:-1";
        }
        const auto ref = owningLevel.tryGetSurfaceRefByGlobalSurfaceNumber(v.intValue);
        if (!ref.has_value())
        {
            return "surf:raw:" + std::to_string(v.intValue);
        }
        if (!isBefore)
        {
            return "surf:" + std::to_string(ref->sector) + ":" + std::to_string(ref->surface);
        }
        if (ref->sector >= 0 && static_cast<std::size_t>(ref->sector) < beforeToAfterSector.size())
        {
            const std::int32_t aSec = beforeToAfterSector[static_cast<std::size_t>(ref->sector)];
            const auto& surfMap = beforeToAfterSurface[static_cast<std::size_t>(ref->sector)];
            const std::int32_t aSurf =
                (ref->surface >= 0 && static_cast<std::size_t>(ref->surface) < surfMap.size())
                ? surfMap[static_cast<std::size_t>(ref->surface)]
                : -2;
            return "surf:" + std::to_string(aSec) + ":" + std::to_string(aSurf);
        }
        return "surf:-2:-2";
    }
    if (v.type == ValueType::floating || v.cogType == CogType::float_)
    {
        std::ostringstream oss;
        oss << std::round(v.floatValue * 1e5) / 1e5;
        return "flt:" + oss.str();
    }
    if (v.type == ValueType::integer || v.cogType == CogType::int_)
    {
        return "int:" + std::to_string(v.intValue);
    }
    std::string low = v.stringValue.empty() ? v.asString() : v.stringValue;
    std::transform(low.begin(), low.end(), low.begin(), [](const unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
    });
    return "str:" + low;
}

} // namespace

std::string_view structuralDiffKindName(const StructuralDiffKind kind) noexcept
{
    switch (kind)
    {
    case StructuralDiffKind::sectorAdded:
        return "sectorAdded";
    case StructuralDiffKind::sectorRemoved:
        return "sectorRemoved";
    case StructuralDiffKind::sectorReshaped:
        return "sectorReshaped";
    case StructuralDiffKind::portalLinked:
        return "portalLinked";
    case StructuralDiffKind::portalUnlinked:
        return "portalUnlinked";
    case StructuralDiffKind::surfaceMaterialChanged:
        return "surfaceMaterialChanged";
    case StructuralDiffKind::lightingDelta:
        return "lightingDelta";
    case StructuralDiffKind::thingAdded:
        return "thingAdded";
    case StructuralDiffKind::thingRemoved:
        return "thingRemoved";
    case StructuralDiffKind::thingMoved:
        return "thingMoved";
    case StructuralDiffKind::thingRetemplated:
        return "thingRetemplated";
    case StructuralDiffKind::cogAdded:
        return "cogAdded";
    case StructuralDiffKind::cogRemoved:
        return "cogRemoved";
    case StructuralDiffKind::cogRewired:
        return "cogRewired";
    }
    return "unknown";
}

std::size_t StructuralLevelDiff::count(const StructuralDiffKind kind) const noexcept
{
    return static_cast<std::size_t>(std::count_if(
        records.begin(),
        records.end(),
        [kind](const StructuralDiffRecord& r) { return r.kind == kind; }));
}

StructuralLevelDiff computeStructuralLevelDiff(
    const Level& before,
    const Level& after,
    const StructuralDiffOptions& options)
{
    StructuralLevelDiff diff{};
    diff.beforeToAfterSector.assign(before.sectors.size(), -1);
    diff.afterToBeforeSector.assign(after.sectors.size(), -1);

    std::vector<TBox> boxesBefore(before.sectors.size());
    for (std::size_t i = 0; i < before.sectors.size(); ++i)
    {
        boxesBefore[i] = sectorCalcBBox(before.sectors[i]);
    }
    std::vector<TBox> boxesAfter(after.sectors.size());
    for (std::size_t j = 0; j < after.sectors.size(); ++j)
    {
        boxesAfter[j] = sectorCalcBBox(after.sectors[j]);
    }

    auto bindSectors = [&](const std::size_t bIdx, const std::size_t aIdx) {
        diff.beforeToAfterSector[bIdx] = static_cast<std::int32_t>(aIdx);
        diff.afterToBeforeSector[aIdx] = static_cast<std::int32_t>(bIdx);
        ++diff.matchedSectorCount;
    };

    // Pass 1a: Unique non-zero logicalId match.
    if (options.preferPersistentEditorIds)
    {
        std::unordered_map<std::uint64_t, std::int32_t> beforeLogical;
        for (std::size_t i = 0; i < before.sectors.size(); ++i)
        {
            const std::uint64_t lid = before.sectors[i].logicalId;
            if (lid != 0)
            {
                auto [it, ins] = beforeLogical.emplace(lid, static_cast<std::int32_t>(i));
                if (!ins)
                {
                    it->second = -2;
                }
            }
        }
        std::unordered_map<std::uint64_t, std::int32_t> afterLogical;
        for (std::size_t j = 0; j < after.sectors.size(); ++j)
        {
            const std::uint64_t lid = after.sectors[j].logicalId;
            if (lid != 0)
            {
                auto [it, ins] = afterLogical.emplace(lid, static_cast<std::int32_t>(j));
                if (!ins)
                {
                    it->second = -2;
                }
            }
        }
        for (const auto& [lid, bIdx] : beforeLogical)
        {
            if (bIdx < 0)
            {
                continue;
            }
            const auto it = afterLogical.find(lid);
            if (it != afterLogical.end() && it->second >= 0)
            {
                bindSectors(static_cast<std::size_t>(bIdx), static_cast<std::size_t>(it->second));
            }
        }

        // Pass 1b: Unique positive sector.id when spatially overlapping (guards against re-imported 1..N ID resets!).
        std::unordered_map<std::int32_t, std::int32_t> beforeIds;
        for (std::size_t i = 0; i < before.sectors.size(); ++i)
        {
            if (diff.beforeToAfterSector[i] >= 0 || before.sectors[i].id <= 0)
            {
                continue;
            }
            auto [it, ins] = beforeIds.emplace(before.sectors[i].id, static_cast<std::int32_t>(i));
            if (!ins)
            {
                it->second = -2;
            }
        }
        std::unordered_map<std::int32_t, std::int32_t> afterIds;
        for (std::size_t j = 0; j < after.sectors.size(); ++j)
        {
            if (diff.afterToBeforeSector[j] >= 0 || after.sectors[j].id <= 0)
            {
                continue;
            }
            auto [it, ins] = afterIds.emplace(after.sectors[j].id, static_cast<std::int32_t>(j));
            if (!ins)
            {
                it->second = -2;
            }
        }
        for (const auto& [id, bIdx] : beforeIds)
        {
            if (bIdx < 0)
            {
                continue;
            }
            const auto it = afterIds.find(id);
            if (it == afterIds.end() || it->second < 0)
            {
                continue;
            }
            const auto bU = static_cast<std::size_t>(bIdx);
            const auto aU = static_cast<std::size_t>(it->second);
            if (combinedSectorSimilarity(before.sectors[bU], boxesBefore[bU], after.sectors[aU], boxesAfter[aU]) >= 0.25)
            {
                bindSectors(bU, aU);
            }
        }
    }

    // Pass 2: Greedy descending 3D AABB + vertex-set IoU (>= minSectorMatchIou).
    struct CandidatePair
    {
        std::size_t bIdx{};
        std::size_t aIdx{};
        double score{};
    };
    std::vector<CandidatePair> candidates;
    for (std::size_t i = 0; i < before.sectors.size(); ++i)
    {
        if (diff.beforeToAfterSector[i] >= 0)
        {
            continue;
        }
        for (std::size_t j = 0; j < after.sectors.size(); ++j)
        {
            if (diff.afterToBeforeSector[j] >= 0)
            {
                continue;
            }
            const double score =
                combinedSectorSimilarity(before.sectors[i], boxesBefore[i], after.sectors[j], boxesAfter[j]);
            if (score >= options.minSectorMatchIou)
            {
                candidates.push_back(CandidatePair{ i, j, score });
            }
        }
    }
    std::sort(candidates.begin(), candidates.end(), [](const CandidatePair& x, const CandidatePair& y) {
        if (std::abs(x.score - y.score) > 1e-9)
        {
            return x.score > y.score;
        }
        return x.bIdx != y.bIdx ? (x.bIdx < y.bIdx) : (x.aIdx < y.aIdx);
    });
    for (const CandidatePair& cand : candidates)
    {
        if (diff.beforeToAfterSector[cand.bIdx] < 0 && diff.afterToBeforeSector[cand.aIdx] < 0)
        {
            bindSectors(cand.bIdx, cand.aIdx);
        }
    }

    // Emit sectorRemoved / sectorAdded records.
    for (std::size_t i = 0; i < before.sectors.size(); ++i)
    {
        if (diff.beforeToAfterSector[i] < 0)
        {
            diff.records.push_back(StructuralDiffRecord{
                .kind = StructuralDiffKind::sectorRemoved,
                .beforeIndex = static_cast<std::int32_t>(i),
                .afterIndex = -1,
                .summary = "Sector " + std::to_string(i) + " was removed.",
            });
        }
    }
    for (std::size_t j = 0; j < after.sectors.size(); ++j)
    {
        if (diff.afterToBeforeSector[j] < 0)
        {
            diff.records.push_back(StructuralDiffRecord{
                .kind = StructuralDiffKind::sectorAdded,
                .beforeIndex = -1,
                .afterIndex = static_cast<std::int32_t>(j),
                .summary = "Sector " + std::to_string(j) + " was added.",
            });
        }
    }

    // Surface maps for every matched sector, plus reshape / portal / material / lighting checks.
    std::vector<std::vector<std::int32_t>> beforeToAfterSurface(before.sectors.size());
    for (std::size_t bSec = 0; bSec < before.sectors.size(); ++bSec)
    {
        const std::int32_t aSecInt = diff.beforeToAfterSector[bSec];
        if (aSecInt < 0)
        {
            continue;
        }
        const auto aSec = static_cast<std::size_t>(aSecInt);
        const Sector& sb = before.sectors[bSec];
        const Sector& sa = after.sectors[aSec];

        beforeToAfterSurface[bSec] = matchSectorSurfaces(sb, sa, options.geometryEpsilon);

        const double vIou = computeVertexSetIou(sb, sa, options.geometryEpsilon);
        const bool reshaped = (sb.vertices.size() != sa.vertices.size())
            || (sb.surfaces.size() != sa.surfaces.size())
            || (vIou < 1.0 - 1e-6);
        if (reshaped)
        {
            diff.records.push_back(StructuralDiffRecord{
                .kind = StructuralDiffKind::sectorReshaped,
                .beforeIndex = static_cast<std::int32_t>(bSec),
                .afterIndex = aSecInt,
                .summary = "Sector " + std::to_string(bSec) + " (now " + std::to_string(aSecInt)
                    + ") geometry was reshaped.",
            });
        }

        bool sectorLightingChanged = !colorNear(sb.ambient, sa.ambient, options.lightingEpsilon)
            || !colorNear(sb.extraLight, sa.extraLight, options.lightingEpsilon)
            || !sed::text::iequalsAscii(sb.colormap, sa.colormap);

        for (std::size_t bf = 0; bf < sb.surfaces.size(); ++bf)
        {
            const std::int32_t afInt = beforeToAfterSurface[bSec][bf];
            if (afInt < 0)
            {
                continue;
            }
            const auto af = static_cast<std::size_t>(afInt);
            const Surface& surfB = sb.surfaces[bf];
            const Surface& surfA = sa.surfaces[af];
            const SurfaceRef refB{ static_cast<std::int32_t>(bSec), static_cast<std::int32_t>(bf) };
            const SurfaceRef refA{ aSecInt, afInt };

            // Portal link/unlink comparison in canonical matched sector space!
            const bool hadAdjoin = surfB.adjoin.has_value() && surfB.adjoin->sector >= 0
                && static_cast<std::size_t>(surfB.adjoin->sector) < before.sectors.size();
            const bool hasAdjoin = surfA.adjoin.has_value() && surfA.adjoin->sector >= 0
                && static_cast<std::size_t>(surfA.adjoin->sector) < after.sectors.size();

            if (!hadAdjoin && hasAdjoin)
            {
                diff.records.push_back(StructuralDiffRecord{
                    .kind = StructuralDiffKind::portalLinked,
                    .beforeIndex = static_cast<std::int32_t>(bSec),
                    .afterIndex = aSecInt,
                    .beforeSurface = refB,
                    .afterSurface = refA,
                    .summary = "Sector " + std::to_string(aSecInt) + " surface " + std::to_string(afInt)
                        + " linked portal to sector " + std::to_string(surfA.adjoin->sector) + ".",
                });
            }
            else if (hadAdjoin && !hasAdjoin)
            {
                const std::int32_t oldPartnerMapped =
                    diff.beforeToAfterSector[static_cast<std::size_t>(surfB.adjoin->sector)];
                if (!(options.suppressCascadedPortalUnlinkOnRemovedSector && oldPartnerMapped < 0))
                {
                    diff.records.push_back(StructuralDiffRecord{
                        .kind = StructuralDiffKind::portalUnlinked,
                        .beforeIndex = static_cast<std::int32_t>(bSec),
                        .afterIndex = aSecInt,
                        .beforeSurface = refB,
                        .afterSurface = refA,
                        .summary = "Sector " + std::to_string(aSecInt) + " surface " + std::to_string(afInt)
                            + " unlinked portal.",
                    });
                }
            }
            else if (hadAdjoin && hasAdjoin)
            {
                const std::int32_t expectedAfterTarget =
                    diff.beforeToAfterSector[static_cast<std::size_t>(surfB.adjoin->sector)];
                if (expectedAfterTarget != surfA.adjoin->sector)
                {
                    diff.records.push_back(StructuralDiffRecord{
                        .kind = StructuralDiffKind::portalLinked,
                        .beforeIndex = static_cast<std::int32_t>(bSec),
                        .afterIndex = aSecInt,
                        .beforeSurface = refB,
                        .afterSurface = refA,
                        .summary = "Sector " + std::to_string(aSecInt) + " surface " + std::to_string(afInt)
                            + " retargeted portal to sector " + std::to_string(surfA.adjoin->sector) + ".",
                    });
                }
            }

            if (!sed::text::iequalsAscii(surfB.material, surfA.material))
            {
                diff.records.push_back(StructuralDiffRecord{
                    .kind = StructuralDiffKind::surfaceMaterialChanged,
                    .beforeIndex = static_cast<std::int32_t>(bSec),
                    .afterIndex = aSecInt,
                    .beforeSurface = refB,
                    .afterSurface = refA,
                    .summary = "Sector " + std::to_string(aSecInt) + " surface " + std::to_string(afInt)
                        + " changed material '" + surfB.material + "' -> '" + surfA.material + "'.",
                });
            }

            if (!sectorLightingChanged)
            {
                if (!colorNear(surfB.extraLight, surfA.extraLight, options.lightingEpsilon)
                    || surfB.light != surfA.light
                    || surfB.texVertices.size() != surfA.texVertices.size())
                {
                    sectorLightingChanged = true;
                }
                else
                {
                    for (std::size_t tv = 0; tv < surfB.texVertices.size(); ++tv)
                    {
                        if (!colorNear(surfB.texVertices[tv].color, surfA.texVertices[tv].color, options.lightingEpsilon))
                        {
                            sectorLightingChanged = true;
                            break;
                        }
                    }
                }
            }
        }

        if (sectorLightingChanged)
        {
            diff.records.push_back(StructuralDiffRecord{
                .kind = StructuralDiffKind::lightingDelta,
                .beforeIndex = static_cast<std::int32_t>(bSec),
                .afterIndex = aSecInt,
                .summary = "Sector " + std::to_string(aSecInt) + " lighting changed.",
            });
        }
    }

    // Match Things across index shifts.
    std::vector<std::int32_t> beforeToAfterThing(before.things.size(), -1);
    std::vector<bool> usedAfterThing(after.things.size(), false);

    // 1. Exact position + template match first (immune to renumbered IDs on JKL reload).
    for (std::size_t i = 0; i < before.things.size(); ++i)
    {
        const Thing& tb = before.things[i];
        const TVector pb{ tb.x, tb.y, tb.z };
        for (std::size_t j = 0; j < after.things.size(); ++j)
        {
            if (usedAfterThing[j])
            {
                continue;
            }
            const Thing& ta = after.things[j];
            if (sed::text::iequalsAscii(tb.templateName, ta.templateName)
                && pb.Distance(TVector{ ta.x, ta.y, ta.z }) <= options.geometryEpsilon
                && std::abs(tb.pch - ta.pch) <= 1e-3
                && std::abs(tb.yaw - ta.yaw) <= 1e-3
                && std::abs(tb.rol - ta.rol) <= 1e-3)
            {
                beforeToAfterThing[i] = static_cast<std::int32_t>(j);
                usedAfterThing[j] = true;
                break;
            }
        }
    }
    // 2. Match remaining Things by persistent positive Thing::id when unique.
    if (options.preferPersistentEditorIds)
    {
        for (std::size_t i = 0; i < before.things.size(); ++i)
        {
            if (beforeToAfterThing[i] >= 0 || before.things[i].id <= 0)
            {
                continue;
            }
            std::int32_t match = -1;
            for (std::size_t j = 0; j < after.things.size(); ++j)
            {
                if (!usedAfterThing[j] && after.things[j].id == before.things[i].id)
                {
                    match = (match == -1) ? static_cast<std::int32_t>(j) : -2;
                }
            }
            if (match >= 0)
            {
                beforeToAfterThing[i] = match;
                usedAfterThing[static_cast<std::size_t>(match)] = true;
            }
        }
    }

    for (std::size_t i = 0; i < before.things.size(); ++i)
    {
        const std::int32_t aIdx = beforeToAfterThing[i];
        const Thing& tb = before.things[i];
        if (aIdx < 0)
        {
            diff.records.push_back(StructuralDiffRecord{
                .kind = StructuralDiffKind::thingRemoved,
                .beforeIndex = static_cast<std::int32_t>(i),
                .afterIndex = -1,
                .summary = "Thing " + std::to_string(i) + " (" + tb.templateName + ") was removed.",
            });
            continue;
        }
        const Thing& ta = after.things[static_cast<std::size_t>(aIdx)];
        if (!sed::text::iequalsAscii(tb.templateName, ta.templateName))
        {
            diff.records.push_back(StructuralDiffRecord{
                .kind = StructuralDiffKind::thingRetemplated,
                .beforeIndex = static_cast<std::int32_t>(i),
                .afterIndex = aIdx,
                .summary = "Thing " + std::to_string(aIdx) + " retemplated '" + tb.templateName
                    + "' -> '" + ta.templateName + "'.",
            });
        }
        const double posDist = TVector{ tb.x, tb.y, tb.z }.Distance(TVector{ ta.x, ta.y, ta.z });
        const double rotDiff =
            std::abs(tb.pch - ta.pch) + std::abs(tb.yaw - ta.yaw) + std::abs(tb.rol - ta.rol);
        if (posDist > options.geometryEpsilon || rotDiff > 1e-3)
        {
            diff.records.push_back(StructuralDiffRecord{
                .kind = StructuralDiffKind::thingMoved,
                .beforeIndex = static_cast<std::int32_t>(i),
                .afterIndex = aIdx,
                .summary = "Thing " + std::to_string(aIdx) + " (" + ta.templateName + ") moved.",
            });
        }
    }
    for (std::size_t j = 0; j < after.things.size(); ++j)
    {
        if (!usedAfterThing[j])
        {
            diff.records.push_back(StructuralDiffRecord{
                .kind = StructuralDiffKind::thingAdded,
                .beforeIndex = -1,
                .afterIndex = static_cast<std::int32_t>(j),
                .summary = "Thing " + std::to_string(j) + " (" + after.things[j].templateName + ") was added.",
            });
        }
    }

    // Match PlacedCogs across index compactions.
    auto cogSignature = [&](const Cog& cog, const bool isBefore, const Level& lvl) {
        std::string sig;
        for (const CogValue& v : cog.values)
        {
            sig += canonicalizeCogArg(v, isBefore, lvl, diff.beforeToAfterSector, beforeToAfterThing, beforeToAfterSurface);
            sig.push_back('|');
        }
        return sig;
    };

    std::vector<std::string> beforeCogSigs(before.cogs.size());
    for (std::size_t i = 0; i < before.cogs.size(); ++i)
    {
        beforeCogSigs[i] = cogSignature(before.cogs[i], true, before);
    }
    std::vector<std::string> afterCogSigs(after.cogs.size());
    for (std::size_t j = 0; j < after.cogs.size(); ++j)
    {
        afterCogSigs[j] = cogSignature(after.cogs[j], false, after);
    }

    std::vector<std::int32_t> beforeToAfterCog(before.cogs.size(), -1);
    std::vector<bool> usedAfterCog(after.cogs.size(), false);

    // 1. Exact script name + canonicalized-argument match (compaction-immune!).
    for (std::size_t i = 0; i < before.cogs.size(); ++i)
    {
        for (std::size_t j = 0; j < after.cogs.size(); ++j)
        {
            if (!usedAfterCog[j]
                && sed::text::iequalsAscii(before.cogs[i].name, after.cogs[j].name)
                && beforeCogSigs[i] == afterCogSigs[j])
            {
                beforeToAfterCog[i] = static_cast<std::int32_t>(j);
                usedAfterCog[j] = true;
                break;
            }
        }
    }
    // 2. Match remaining same-script COGs by persistent id or ordinal for cogRewired classification.
    for (std::size_t i = 0; i < before.cogs.size(); ++i)
    {
        if (beforeToAfterCog[i] >= 0)
        {
            continue;
        }
        for (std::size_t j = 0; j < after.cogs.size(); ++j)
        {
            if (!usedAfterCog[j] && sed::text::iequalsAscii(before.cogs[i].name, after.cogs[j].name)
                && (before.cogs[i].id > 0 && before.cogs[i].id == after.cogs[j].id))
            {
                beforeToAfterCog[i] = static_cast<std::int32_t>(j);
                usedAfterCog[j] = true;
                break;
            }
        }
        if (beforeToAfterCog[i] < 0)
        {
            for (std::size_t j = 0; j < after.cogs.size(); ++j)
            {
                if (!usedAfterCog[j] && sed::text::iequalsAscii(before.cogs[i].name, after.cogs[j].name))
                {
                    beforeToAfterCog[i] = static_cast<std::int32_t>(j);
                    usedAfterCog[j] = true;
                    break;
                }
            }
        }
    }

    for (std::size_t i = 0; i < before.cogs.size(); ++i)
    {
        const std::int32_t aCog = beforeToAfterCog[i];
        if (aCog < 0)
        {
            diff.records.push_back(StructuralDiffRecord{
                .kind = StructuralDiffKind::cogRemoved,
                .beforeIndex = static_cast<std::int32_t>(i),
                .afterIndex = -1,
                .summary = "COG " + std::to_string(i) + " (" + before.cogs[i].name + ") was removed.",
            });
        }
        else if (beforeCogSigs[i] != afterCogSigs[static_cast<std::size_t>(aCog)])
        {
            diff.records.push_back(StructuralDiffRecord{
                .kind = StructuralDiffKind::cogRewired,
                .beforeIndex = static_cast<std::int32_t>(i),
                .afterIndex = aCog,
                .summary = "COG " + std::to_string(aCog) + " (" + after.cogs[static_cast<std::size_t>(aCog)].name
                    + ") arguments were rewired.",
            });
        }
    }
    for (std::size_t j = 0; j < after.cogs.size(); ++j)
    {
        if (!usedAfterCog[j])
        {
            diff.records.push_back(StructuralDiffRecord{
                .kind = StructuralDiffKind::cogAdded,
                .beforeIndex = -1,
                .afterIndex = static_cast<std::int32_t>(j),
                .summary = "COG " + std::to_string(j) + " (" + after.cogs[j].name + ") was added.",
            });
        }
    }

    return diff;
}

} // namespace sed::level
