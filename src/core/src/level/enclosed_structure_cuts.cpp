#include "sed/level/enclosed_structure_cuts.hpp"

#include "sed/level/build.hpp"
#include "sed/level/cleave.hpp"
#include "sed/level/geometry.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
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

std::optional<std::int32_t> findSectorById(const Level& level, const std::int32_t id) noexcept
{
    for ( std::size_t i = 0; i < level.sectors.size(); ++i )
    {
        if ( level.sectors[i].id == id )
        {
            return static_cast<std::int32_t>(i);
        }
    }
    return std::nullopt;
}

std::int32_t ensureMaterialSlot(Level& level, const std::string& mat)
{
    if ( mat.empty() )
    {
        return 0;
    }
    for ( std::size_t i = 0; i < level.materials.size(); ++i )
    {
        if ( level.materials[i] == mat )
        {
            return static_cast<std::int32_t>(i);
        }
    }
    level.materials.push_back(mat);
    return static_cast<std::int32_t>(level.materials.size() - 1u);
}

struct HalfSpacePlane
{
    TVector inwardNormal{};
    TVector anchor{};
};

// Computes unique inward-pointing supporting planes of the 3D convex hull of `pts`
std::vector<HalfSpacePlane> computeHullInwardPlanes(const std::vector<TVector>& pts)
{
    std::vector<HalfSpacePlane> planes{};
    const std::size_t n = pts.size();
    if ( n < 4u )
    {
        return planes;
    }

    TVector centroid{};
    for ( const TVector& p : pts )
    {
        centroid = centroid + p;
    }
    centroid = centroid * (1.0 / static_cast<double>(n));

    for ( std::size_t i = 0; i < n; ++i )
    {
        for ( std::size_t j = i + 1u; j < n; ++j )
        {
            for ( std::size_t k = j + 1u; k < n; ++k )
            {
                TVector nrm = (pts[j] - pts[i]).Cross(pts[k] - pts[i]);
                if ( nrm.Normalize() <= 1e-9 )
                {
                    continue;
                }
                // Orient inward toward hull centroid
                if ( nrm.Dot(centroid - pts[i]) < 0.0 )
                {
                    nrm = -nrm;
                }

                // Verify all points of `pts` lie on the inward side >= -2e-5
                bool isSupporting = true;
                double maxInterior = 0.0;
                for ( std::size_t m = 0; m < n; ++m )
                {
                    const double d = (pts[m] - pts[i]).Dot(nrm);
                    if ( d < -2e-5 )
                    {
                        isSupporting = false;
                        break;
                    }
                    maxInterior = std::max(maxInterior, d);
                }
                if ( !isSupporting || maxInterior <= 1e-4 )
                {
                    continue;
                }

                const double off = nrm.Dot(pts[i]);
                bool dup = false;
                for ( const HalfSpacePlane& existing : planes )
                {
                    if ( existing.inwardNormal.Dot(nrm) > 1.0 - 1e-5
                        && std::abs(existing.inwardNormal.Dot(existing.anchor) - off) <= 1e-4 )
                    {
                        dup = true;
                        break;
                    }
                }
                if ( !dup )
                {
                    planes.push_back({ nrm, pts[i] });
                }
            }
        }
    }
    return planes;
}

bool sectorCrossedByPlane(
    const Sector& sec,
    const TVector& normal,
    const TVector& anchor,
    const double eps = 1e-4) noexcept
{
    double minD = std::numeric_limits<double>::infinity();
    double maxD = -std::numeric_limits<double>::infinity();
    for ( const Vertex& v : sec.vertices )
    {
        const double d = (posOf(v) - anchor).Dot(normal);
        minD = std::min(minD, d);
        maxD = std::max(maxD, d);
    }
    return minD < -eps && maxD > eps;
}

bool validateAllLevelSectors(const Level& level) noexcept
{
    for ( const Sector& sec : level.sectors )
    {
        if ( sec.vertices.size() < 4u || sec.surfaces.size() < 4u || !sectorIsConvex(sec) )
        {
            return false;
        }
        for ( const Surface& s : sec.surfaces )
        {
            if ( s.vertices.size() < 3u || s.vertices.size() > kMaxRetailCorners
                || !surfaceIsPlanar(sec, s) || !surfaceIsConvex(sec, s) )
            {
                return false;
            }
        }
    }
    return true;
}

} // namespace

EnclosedBeamResult levelCleaveEnclosedBeam(
    Level& level,
    const SurfaceRef faceA,
    const SurfaceRef faceB,
    const bool removeSolidInterior)
{
    EnclosedBeamResult out{};
    if ( faceA.sector < 0 || faceA.sector != faceB.sector || faceA.surface == faceB.surface
        || static_cast<std::size_t>(faceA.sector) >= level.sectors.size() )
    {
        out.error = "faceA and faceB must be distinct surfaces inside the same convex host sector.";
        return out;
    }

    const Sector& host = level.sectors[static_cast<std::size_t>(faceA.sector)];
    if ( faceA.surface < 0 || faceB.surface < 0
        || static_cast<std::size_t>(faceA.surface) >= host.surfaces.size()
        || static_cast<std::size_t>(faceB.surface) >= host.surfaces.size() )
    {
        out.error = "faceA or faceB surface index is out of range.";
        return out;
    }

    const Surface& sA = host.surfaces[static_cast<std::size_t>(faceA.surface)];
    const Surface& sB = host.surfaces[static_cast<std::size_t>(faceB.surface)];
    if ( sA.vertices.size() < 3u || sB.vertices.size() < 3u )
    {
        out.error = "faceA or faceB has fewer than 3 vertices.";
        return out;
    }
    if ( removeSolidInterior && (sA.adjoin.has_value() || sB.adjoin.has_value()) )
    {
        out.error = "Solid beam pillar cannot cap directly onto an adjoined portal face.";
        return out;
    }

    TVector cA{};
    TVector cB{};
    if ( !surfaceCalcCenter(host, sA, cA) || !surfaceCalcCenter(host, sB, cB) )
    {
        out.error = "Failed to compute faceA or faceB centroid.";
        return out;
    }

    TVector axisU = cB - cA;
    if ( axisU.Normalize() <= 1e-5 )
    {
        out.error = "faceA and faceB centroids coincide; cannot form beam axis.";
        return out;
    }

    // Collect deduplicated 3D hull vertices of faceA U faceB
    std::vector<TVector> hullPts{};
    for ( const std::int32_t vi : sA.vertices )
    {
        const TVector p = posOf(host.vertices[static_cast<std::size_t>(vi)]);
        if ( std::none_of(hullPts.begin(), hullPts.end(), [&](const TVector& q) { return (p - q).Length() <= 1e-6; }) )
        {
            hullPts.push_back(p);
        }
    }
    for ( const std::int32_t vi : sB.vertices )
    {
        const TVector p = posOf(host.vertices[static_cast<std::size_t>(vi)]);
        if ( std::none_of(hullPts.begin(), hullPts.end(), [&](const TVector& q) { return (p - q).Length() <= 1e-6; }) )
        {
            hullPts.push_back(p);
        }
    }

    const std::vector<HalfSpacePlane> hullPlanes = computeHullInwardPlanes(hullPts);
    if ( hullPlanes.size() < 4u )
    {
        out.error = "faceA U faceB is coplanar or degenerate (zero 3D beam volume).";
        return out;
    }

    // Oriented Bounding Prism (u, v, w) tightly enclosing faceA U faceB
    const TVector refUp = (std::abs(axisU.z) < 0.95) ? TVector{ 0.0, 0.0, 1.0 } : TVector{ 1.0, 0.0, 0.0 };
    TVector axisV = refUp.Cross(axisU);
    (void)axisV.Normalize();
    const TVector axisW = axisU.Cross(axisV);

    double vMin = std::numeric_limits<double>::infinity();
    double vMax = -std::numeric_limits<double>::infinity();
    double wMin = std::numeric_limits<double>::infinity();
    double wMax = -std::numeric_limits<double>::infinity();
    TVector beamCentroid{};
    for ( const TVector& p : hullPts )
    {
        const TVector rel = p - cA;
        vMin = std::min(vMin, rel.Dot(axisV));
        vMax = std::max(vMax, rel.Dot(axisV));
        wMin = std::min(wMin, rel.Dot(axisW));
        wMax = std::max(wMax, rel.Dot(axisW));
        beamCentroid = beamCentroid + p;
    }
    beamCentroid = beamCentroid * (1.0 / static_cast<double>(hullPts.size()));

    if ( (vMax - vMin) <= 1e-4 || (wMax - wMin) <= 1e-4 )
    {
        out.error = "Beam cross-section has zero lateral width or height.";
        return out;
    }

    const std::vector<HalfSpacePlane> lateralPrismPlanes{
        { axisV, cA + axisV * vMin },
        { -axisV, cA + axisV * vMax },
        { axisW, cA + axisW * wMin },
        { -axisW, cA + axisW * wMax },
    };

    Level candidate = level;
    std::int32_t currentId = candidate.sectors[static_cast<std::size_t>(faceA.sector)].id;
    std::vector<std::int32_t> outerIds{};
    std::vector<std::int32_t> enclosureIds{};

    // Step 1: Clip host sector against up to 4 lateral prism planes (shielding outer room!)
    for ( const HalfSpacePlane& lp : lateralPrismPlanes )
    {
        const auto curIdxOpt = findSectorById(candidate, currentId);
        if ( !curIdxOpt.has_value() )
        {
            out.error = "Lost enclosure sector during lateral prism cut.";
            return out;
        }
        const std::int32_t curIdx = *curIdxOpt;
        if ( !sectorCrossedByPlane(candidate.sectors[static_cast<std::size_t>(curIdx)], lp.inwardNormal, lp.anchor) )
        {
            continue;
        }
        const std::size_t beforeCount = candidate.sectors.size();
        if ( !levelCleaveSector(candidate, curIdx, lp.inwardNormal, lp.anchor.x, lp.anchor.y, lp.anchor.z)
            || candidate.sectors.size() != beforeCount + 1u )
        {
            out.error = "Failed lateral prism cleave on host sector.";
            return out;
        }
        const std::int32_t newIdx = static_cast<std::int32_t>(candidate.sectors.size() - 1u);
        const double dCur = (sectorCalcCenter(candidate.sectors[static_cast<std::size_t>(curIdx)]) - lp.anchor).Dot(lp.inwardNormal);
        if ( dCur >= 0.0 )
        {
            outerIds.push_back(candidate.sectors[static_cast<std::size_t>(newIdx)].id);
            currentId = candidate.sectors[static_cast<std::size_t>(curIdx)].id;
        }
        else
        {
            outerIds.push_back(candidate.sectors[static_cast<std::size_t>(curIdx)].id);
            currentId = candidate.sectors[static_cast<std::size_t>(newIdx)].id;
        }
        ++out.lateralPrismCutsApplied;
    }

    // Step 2: Cleave convex hull of faceA U faceB inside the enclosing prism only
    for ( const HalfSpacePlane& hp : hullPlanes )
    {
        const auto curIdxOpt = findSectorById(candidate, currentId);
        if ( !curIdxOpt.has_value() )
        {
            out.error = "Lost beam sector during convex hull cleave.";
            return out;
        }
        const std::int32_t curIdx = *curIdxOpt;
        if ( !sectorCrossedByPlane(candidate.sectors[static_cast<std::size_t>(curIdx)], hp.inwardNormal, hp.anchor) )
        {
            continue;
        }
        const std::size_t beforeCount = candidate.sectors.size();
        if ( !levelCleaveSector(candidate, curIdx, hp.inwardNormal, hp.anchor.x, hp.anchor.y, hp.anchor.z)
            || candidate.sectors.size() != beforeCount + 1u )
        {
            out.error = "Failed convex hull facet cleave inside beam prism.";
            return out;
        }
        const std::int32_t newIdx = static_cast<std::int32_t>(candidate.sectors.size() - 1u);
        const double dCur = (sectorCalcCenter(candidate.sectors[static_cast<std::size_t>(curIdx)]) - hp.anchor).Dot(hp.inwardNormal);
        if ( dCur >= 0.0 )
        {
            enclosureIds.push_back(candidate.sectors[static_cast<std::size_t>(newIdx)].id);
            currentId = candidate.sectors[static_cast<std::size_t>(curIdx)].id;
        }
        else
        {
            enclosureIds.push_back(candidate.sectors[static_cast<std::size_t>(curIdx)].id);
            currentId = candidate.sectors[static_cast<std::size_t>(newIdx)].id;
        }
        ++out.hullCutsApplied;
    }

    const auto finalBeamOpt = findSectorById(candidate, currentId);
    if ( !finalBeamOpt.has_value() )
    {
        out.error = "Failed to locate cleaved interior beam sector.";
        return out;
    }

    if ( removeSolidInterior )
    {
        if ( !levelDeleteSector(candidate, *finalBeamOpt) )
        {
            out.error = "Failed to remove solid interior beam sector.";
            return out;
        }
        out.beamSector = -1;
    }
    else
    {
        out.beamSector = *finalBeamOpt;
    }

    for ( const std::int32_t id : outerIds )
    {
        if ( const auto idx = findSectorById(candidate, id) )
        {
            out.outerRoomSectors.push_back(*idx);
        }
    }
    for ( const std::int32_t id : enclosureIds )
    {
        if ( const auto idx = findSectorById(candidate, id) )
        {
            out.enclosureSectors.push_back(*idx);
        }
    }

    if ( !validateAllLevelSectors(candidate) )
    {
        out.error = "Resulting enclosed beam sectors violated strict convexity or <=24-corner limit.";
        return out;
    }

    level = std::move(candidate);
    out.ok = true;
    return out;
}

SmoothStairCutResult levelCutSmoothRampStairsInSector(
    Level& level,
    const std::int32_t sector,
    const SurfaceRef highWall,
    const SurfaceRef lowWall,
    const std::int32_t steps,
    const SmoothStairCutOptions& options)
{
    SmoothStairCutResult out{};
    if ( sector < 0 || static_cast<std::size_t>(sector) >= level.sectors.size()
        || highWall.sector != sector || lowWall.sector != sector
        || highWall.surface == lowWall.surface
        || steps < 1 || steps > kMaximumStairSteps )
    {
        out.error = "Invalid sector, highWall/lowWall references, or step count.";
        return out;
    }

    const Sector& srcSec = level.sectors[static_cast<std::size_t>(sector)];
    if ( highWall.surface < 0 || lowWall.surface < 0
        || static_cast<std::size_t>(highWall.surface) >= srcSec.surfaces.size()
        || static_cast<std::size_t>(lowWall.surface) >= srcSec.surfaces.size() )
    {
        out.error = "highWall or lowWall surface index is out of range.";
        return out;
    }

    const Surface& sHigh = srcSec.surfaces[static_cast<std::size_t>(highWall.surface)];
    const Surface& sLow = srcSec.surfaces[static_cast<std::size_t>(lowWall.surface)];
    TVector cHigh{};
    TVector cLow{};
    if ( !surfaceCalcCenter(srcSec, sHigh, cHigh) || !surfaceCalcCenter(srcSec, sLow, cLow) )
    {
        out.error = "Failed to compute highWall or lowWall center.";
        return out;
    }

    // Horizontal climb direction from lowWall toward highWall
    TVector climbDir{ cHigh.x - cLow.x, cHigh.y - cLow.y, 0.0 };
    if ( climbDir.Normalize() <= 1e-5 )
    {
        out.error = "highWall and lowWall have zero horizontal separation.";
        return out;
    }

    double sMin = std::numeric_limits<double>::infinity();
    double sMax = -std::numeric_limits<double>::infinity();
    double secMinZ = std::numeric_limits<double>::infinity();
    double secMaxZ = -std::numeric_limits<double>::infinity();
    for ( const Vertex& v : srcSec.vertices )
    {
        const double s = posOf(v).Dot(climbDir);
        sMin = std::min(sMin, s);
        sMax = std::max(sMax, s);
        secMinZ = std::min(secMinZ, v.z);
        secMaxZ = std::max(secMaxZ, v.z);
    }

    const double totalRun = sMax - sMin;
    if ( totalRun <= 0.05 )
    {
        out.error = "Sector horizontal stair run is too short.";
        return out;
    }

    const TBox highBox = surfaceCalcBBox(srcSec, sHigh);
    const TBox lowBox = surfaceCalcBBox(srcSec, sLow);

    const double bottomZ = options.bottomZ.value_or(std::max(secMinZ, lowBox.z1));
    double topZ = 0.0;
    if ( options.topZ.has_value() )
    {
        topZ = *options.topZ;
    }
    else if ( highBox.z1 > bottomZ + 0.05 && highBox.z1 < secMaxZ - 0.1 )
    {
        // highWall is an upper portal/doorway -> climb to its threshold!
        topZ = highBox.z1;
    }
    else if ( highBox.z2 > bottomZ + 0.05 && highBox.z2 < secMaxZ - 0.1 )
    {
        // highWall is a lower riser wall beneath an upper portal -> climb to its top ledge!
        topZ = highBox.z2;
    }
    else
    {
        // Plain room box -> climb safely while preserving >= 50% headroom and walkable slope (n_z > 0.80)
        const double maxHeadroomClimb = 0.5 * (secMaxZ - bottomZ);
        const double maxWalkableClimb = 0.65 * totalRun;
        topZ = bottomZ + std::min(maxHeadroomClimb, maxWalkableClimb);
    }

    const double totalRise = topZ - bottomZ;
    if ( !(totalRise > 1e-3) || topZ >= secMaxZ - 1e-3 )
    {
        out.error = "Computed stair climb has non-positive rise or zero upper ceiling headroom.";
        return out;
    }

    // Upward ramp normal: (-rise * climbDir + run * +Z) / hypot(run, rise)
    const double hypotLen = std::hypot(totalRun, totalRise);
    const TVector rampNorm{
        (-totalRise * climbDir.x) / hypotLen,
        (-totalRise * climbDir.y) / hypotLen,
        totalRun / hypotLen,
    };
    if ( rampNorm.z <= kRampRetailSlideNormalZ )
    {
        out.error = "Stair slope exceeds retail walkable limit (rampNormal.z <= 0.80).";
        return out;
    }
    out.rampNormal = rampNorm;

    // Anchor point at (sMin, bottomZ)
    TVector lowAnchor = cLow + climbDir * (sMin - cLow.Dot(climbDir));
    lowAnchor.z = bottomZ;

    // Determine inherited floor & riser materials before mutating
    std::string treadMat = options.treadMaterial;
    if ( treadMat.empty() )
    {
        for ( const Surface& s : srcSec.surfaces )
        {
            if ( !s.adjoin.has_value() && s.normal.z > 0.8 && !s.material.empty() )
            {
                treadMat = s.material;
                break;
            }
        }
        if ( treadMat.empty() ) treadMat = "dflt.mat";
    }
    const std::string riserMat = !options.riserMaterial.empty()
        ? options.riserMaterial
        : (sHigh.material.empty() ? treadMat : sHigh.material);

    Level candidate = level;
    const std::int32_t treadMatIdx = ensureMaterialSlot(candidate, treadMat);
    const std::int32_t riserMatIdx = ensureMaterialSlot(candidate, riserMat);

    // Step 1: Cleave `sector` along the diagonal ramp plane
    const std::size_t count0 = candidate.sectors.size();
    if ( !levelCleaveSector(candidate, sector, rampNorm, lowAnchor.x, lowAnchor.y, lowAnchor.z)
        || candidate.sectors.size() != count0 + 1u )
    {
        out.error = "Failed to cleave diagonal smooth-ramp plane inside sector.";
        return out;
    }

    const std::int32_t idxA = sector;
    const std::int32_t idxB = static_cast<std::int32_t>(candidate.sectors.size() - 1u);
    const double dA = (sectorCalcCenter(candidate.sectors[static_cast<std::size_t>(idxA)]) - lowAnchor).Dot(rampNorm);
    const std::int32_t upperOrigIdx = (dA >= 0.0) ? idxA : idxB;
    const std::int32_t underOrigIdx = (dA >= 0.0) ? idxB : idxA;

    // Ensure under-ramp region has no unrelated portals to outside sectors (other than upperOrigIdx)
    for ( const Surface& s : candidate.sectors[static_cast<std::size_t>(underOrigIdx)].surfaces )
    {
        if ( s.adjoin.has_value() && s.adjoin->sector != upperOrigIdx )
        {
            out.error = "Under-stair solid volume overlaps an existing lower portal; move portal above stairs.";
            return out;
        }
    }

    const std::int32_t upperRootId = candidate.sectors[static_cast<std::size_t>(upperOrigIdx)].id;
    std::int32_t remUnderId = candidate.sectors[static_cast<std::size_t>(underOrigIdx)].id;

    // Unadjoin ramp portal temporarily while slicing step wedges underneath
    (void)levelUnadjoinSectors(candidate, upperOrigIdx, underOrigIdx);

    const double stepRun = totalRun / static_cast<double>(steps);
    const double stepRise = totalRise / static_cast<double>(steps);

    // Step 2: Slice under-ramp region vertically at each step riser s_k = sMin + k * stepRun (k = 1 .. steps-1)
    std::vector<std::int32_t> columnIds{};
    columnIds.reserve(static_cast<std::size_t>(steps));
    for ( std::int32_t k = 1; k < steps; ++k )
    {
        const auto remIdxOpt = findSectorById(candidate, remUnderId);
        if ( !remIdxOpt.has_value() )
        {
            out.error = "Lost under-ramp sector while slicing vertical risers.";
            return out;
        }
        const std::int32_t remIdx = *remIdxOpt;
        const TVector cutPt = lowAnchor + climbDir * (static_cast<double>(k) * stepRun);
        const std::size_t before = candidate.sectors.size();
        if ( !levelCleaveSector(candidate, remIdx, climbDir, cutPt.x, cutPt.y, cutPt.z)
            || candidate.sectors.size() != before + 1u )
        {
            out.error = "Failed vertical riser cut inside under-ramp volume.";
            return out;
        }
        const std::int32_t appendedIdx = static_cast<std::int32_t>(candidate.sectors.size() - 1u);
        (void)levelUnadjoinSectors(candidate, remIdx, appendedIdx);

        const double dRem = (sectorCalcCenter(candidate.sectors[static_cast<std::size_t>(remIdx)]) - cutPt).Dot(climbDir);
        if ( dRem < 0.0 )
        {
            columnIds.push_back(candidate.sectors[static_cast<std::size_t>(remIdx)].id);
            remUnderId = candidate.sectors[static_cast<std::size_t>(appendedIdx)].id;
        }
        else
        {
            columnIds.push_back(candidate.sectors[static_cast<std::size_t>(appendedIdx)].id);
            remUnderId = candidate.sectors[static_cast<std::size_t>(remIdx)].id;
        }
    }
    columnIds.push_back(remUnderId);

    // Step 3: For k >= 1, slice horizontally at tread height z_k = bottomZ + k * stepRise,
    // retaining the upper triangular air wedge and deleting the lower solid under-step block!
    std::vector<std::int32_t> wedgeIds{};
    wedgeIds.reserve(static_cast<std::size_t>(steps));
    for ( std::int32_t k = 0; k < steps; ++k )
    {
        const std::int32_t colId = columnIds[static_cast<std::size_t>(k)];
        const auto colIdxOpt = findSectorById(candidate, colId);
        if ( !colIdxOpt.has_value() )
        {
            out.error = "Missing step column sector.";
            return out;
        }
        const std::int32_t colIdx = *colIdxOpt;
        const double treadZ = bottomZ + static_cast<double>(k) * stepRise;

        // Check if column extends strictly below treadZ (true whenever k >= 1 or floor sloped below bottomZ)
        double minColZ = std::numeric_limits<double>::infinity();
        for ( const Vertex& v : candidate.sectors[static_cast<std::size_t>(colIdx)].vertices )
        {
            minColZ = std::min(minColZ, v.z);
        }
        if ( treadZ > minColZ + 1e-4 )
        {
            const std::size_t before = candidate.sectors.size();
            if ( !levelCleaveSector(candidate, colIdx, { 0.0, 0.0, 1.0 }, lowAnchor.x, lowAnchor.y, treadZ)
                || candidate.sectors.size() != before + 1u )
            {
                out.error = "Failed horizontal tread cut on step column.";
                return out;
            }
            const std::int32_t appIdx = static_cast<std::int32_t>(candidate.sectors.size() - 1u);
            (void)levelUnadjoinSectors(candidate, colIdx, appIdx);

            const double zCol = sectorCalcCenter(candidate.sectors[static_cast<std::size_t>(colIdx)]).z;
            const std::int32_t airIdx = (zCol >= treadZ) ? colIdx : appIdx;
            const std::int32_t solidUnderIdx = (zCol >= treadZ) ? appIdx : colIdx;
            const std::int32_t airId = candidate.sectors[static_cast<std::size_t>(airIdx)].id;

            if ( !levelDeleteSector(candidate, solidUnderIdx) )
            {
                out.error = "Failed to delete solid under-step sector.";
                return out;
            }
            ++out.removedUnderStepSectors;
            wedgeIds.push_back(airId);
        }
        else
        {
            wedgeIds.push_back(colId);
        }
    }

    // Step 4: If steps > 20, chunk upper walkable sector every 20 steps so side wall corners stay <= 24
    std::vector<std::int32_t> upperIds{ upperRootId };
    constexpr std::int32_t kMaxStepsPerUpperChunk = 20;
    for ( std::int32_t boundaryStep = kMaxStepsPerUpperChunk; boundaryStep < steps; boundaryStep += kMaxStepsPerUpperChunk )
    {
        const auto curUpperOpt = findSectorById(candidate, upperIds.back());
        if ( !curUpperOpt.has_value() )
        {
            out.error = "Lost upper walkable sector while chunking long staircase.";
            return out;
        }
        const std::int32_t curUpper = *curUpperOpt;
        const TVector cutPt = lowAnchor + climbDir * (static_cast<double>(boundaryStep) * stepRun);
        const std::size_t before = candidate.sectors.size();
        if ( !levelCleaveSector(candidate, curUpper, climbDir, cutPt.x, cutPt.y, cutPt.z)
            || candidate.sectors.size() != before + 1u )
        {
            out.error = "Failed to chunk upper walkable stair sector.";
            return out;
        }
        const std::int32_t appIdx = static_cast<std::int32_t>(candidate.sectors.size() - 1u);
        const double dCur = (sectorCalcCenter(candidate.sectors[static_cast<std::size_t>(curUpper)]) - cutPt).Dot(climbDir);
        if ( dCur < 0.0 )
        {
            upperIds.back() = candidate.sectors[static_cast<std::size_t>(curUpper)].id;
            upperIds.push_back(candidate.sectors[static_cast<std::size_t>(appIdx)].id);
        }
        else
        {
            upperIds.back() = candidate.sectors[static_cast<std::size_t>(appIdx)].id;
            upperIds.push_back(candidate.sectors[static_cast<std::size_t>(curUpper)].id);
        }
    }

    // Slice each upper walkable sector's diagonal ramp face at the internal step riser planes
    for ( std::size_t chunkIdx = 0; chunkIdx < upperIds.size(); ++chunkIdx )
    {
        const auto uSecOpt = findSectorById(candidate, upperIds[chunkIdx]);
        if ( !uSecOpt.has_value() )
        {
            out.error = "Missing upper walkable sector chunk.";
            return out;
        }
        const std::int32_t uSecIdx = *uSecOpt;
        const std::int32_t kStart = static_cast<std::int32_t>(chunkIdx) * kMaxStepsPerUpperChunk + 1;
        const std::int32_t kEnd = std::min(steps, static_cast<std::int32_t>(chunkIdx + 1u) * kMaxStepsPerUpperChunk);

        for ( std::int32_t k = kStart; k < kEnd; ++k )
        {
            const TVector cutPt = lowAnchor + climbDir * (static_cast<double>(k) * stepRun);
            const Sector& uSec = candidate.sectors[static_cast<std::size_t>(uSecIdx)];
            std::int32_t targetSurf = -1;
            for ( std::size_t f = 0; f < uSec.surfaces.size(); ++f )
            {
                const Surface& s = uSec.surfaces[f];
                if ( s.adjoin.has_value() || s.normal.Dot(rampNorm) < 0.999 )
                {
                    continue;
                }
                double minD = std::numeric_limits<double>::infinity();
                double maxD = -std::numeric_limits<double>::infinity();
                for ( const std::int32_t vi : s.vertices )
                {
                    const double d = (posOf(uSec.vertices[static_cast<std::size_t>(vi)]) - cutPt).Dot(climbDir);
                    minD = std::min(minD, d);
                    maxD = std::max(maxD, d);
                }
                if ( minD < -1e-4 && maxD > 1e-4 )
                {
                    targetSurf = static_cast<std::int32_t>(f);
                    break;
                }
            }
            if ( targetSurf < 0
                || !levelCleaveSurface(candidate, { uSecIdx, targetSurf }, climbDir, cutPt.x, cutPt.y, cutPt.z) )
            {
                out.error = "Failed to slice upper diagonal ramp surface at step boundary.";
                return out;
            }
        }
    }

    // Step 5: Connect each triangular air wedge's diagonal ceiling to the matching upper ramp strip
    // and configure invisible walkable ramp flags (SF_Floor | SF_Collision, SAF_Visible | SAF_AllowSoundPass WITHOUT SAF_Move!)
    for ( const std::int32_t uId : upperIds )
    {
        if ( const auto idx = findSectorById(candidate, uId) )
        {
            out.upperWalkableSectors.push_back(*idx);
        }
    }
    for ( const std::int32_t wId : wedgeIds )
    {
        if ( const auto idx = findSectorById(candidate, wId) )
        {
            out.stepWedgeSectors.push_back(*idx);
        }
    }

    if ( out.stepWedgeSectors.size() != static_cast<std::size_t>(steps) )
    {
        out.error = "Unexpected step wedge sector count.";
        return out;
    }

    const double ppu = levelPixelPerUnit(candidate);
    for ( const std::int32_t wSecIdx : out.stepWedgeSectors )
    {
        Sector& wSec = candidate.sectors[static_cast<std::size_t>(wSecIdx)];
        std::int32_t wHypSurf = -1;
        TVector wHypCenter{};

        for ( std::size_t f = 0; f < wSec.surfaces.size(); ++f )
        {
            Surface& s = wSec.surfaces[f];
            if ( s.normal.Dot(-rampNorm) > 0.999 )
            {
                wHypSurf = static_cast<std::int32_t>(f);
                (void)surfaceCalcCenter(wSec, s, wHypCenter);
            }
            else if ( s.normal.z > 0.95 )
            {
                // Visual horizontal tread
                s.material = treadMat;
                s.nMat = treadMatIdx;
                s.geo = static_cast<std::int32_t>(TGeoMode::Texture);
                s.surfaceFlags |= (SF_Floor | SF_Collision);
                (void)surfaceApplyNewFaceUv(ppu, wSec, s);
            }
            else if ( std::abs(s.normal.Dot(climbDir)) > 0.95 )
            {
                // Visual vertical riser
                s.material = riserMat;
                s.nMat = riserMatIdx;
                s.geo = static_cast<std::int32_t>(TGeoMode::Texture);
                s.surfaceFlags = (s.surfaceFlags & ~SF_Floor) | SF_Collision;
                (void)surfaceApplyNewFaceUv(ppu, wSec, s);
            }
        }

        if ( wHypSurf < 0 )
        {
            out.error = "Step air wedge is missing its diagonal ramp ceiling.";
            return out;
        }

        // Find matching ramp strip on upperWalkableSectors
        SurfaceRef matchedUpper{ -1, -1 };
        for ( const std::int32_t uSecIdx : out.upperWalkableSectors )
        {
            const Sector& uSec = candidate.sectors[static_cast<std::size_t>(uSecIdx)];
            for ( std::size_t f = 0; f < uSec.surfaces.size(); ++f )
            {
                const Surface& us = uSec.surfaces[f];
                if ( us.adjoin.has_value() || us.normal.Dot(rampNorm) < 0.999 )
                {
                    continue;
                }
                TVector uCenter{};
                if ( surfaceCalcCenter(uSec, us, uCenter) && (uCenter - wHypCenter).Length() <= 1e-3 )
                {
                    matchedUpper = { uSecIdx, static_cast<std::int32_t>(f) };
                    break;
                }
            }
            if ( matchedUpper.sector >= 0 ) break;
        }

        if ( matchedUpper.sector < 0
            || !levelConnectSurfaces(candidate, matchedUpper, { wSecIdx, wHypSurf }) )
        {
            out.error = "Failed to adjoin upper smooth ramp strip to step air wedge.";
            return out;
        }

        const std::int32_t nonPassableVisibleFlags =
            (candidate.kind == ProjectType::IJIM)
                ? SAF_Visible
                : (SAF_Visible | SAF_AllowSoundPass);

        Surface& upperRampSurf = candidate.sectors[static_cast<std::size_t>(matchedUpper.sector)]
                                     .surfaces[static_cast<std::size_t>(matchedUpper.surface)];
        upperRampSurf.surfaceFlags |= (SF_Floor | SF_Collision);
        upperRampSurf.geo = static_cast<std::int32_t>(TGeoMode::NotDrawn);
        upperRampSurf.adjoinFlags = nonPassableVisibleFlags; // Strictly NO SAF_Move!

        Surface& wedgeRampSurf = candidate.sectors[static_cast<std::size_t>(wSecIdx)]
                                     .surfaces[static_cast<std::size_t>(wHypSurf)];
        wedgeRampSurf.surfaceFlags &= ~SF_Collision;
        wedgeRampSurf.geo = static_cast<std::int32_t>(TGeoMode::NotDrawn);
        wedgeRampSurf.adjoinFlags = nonPassableVisibleFlags; // Strictly NO SAF_Move!

        out.rampSurfaces.push_back(matchedUpper);
    }

    if ( !validateAllLevelSectors(candidate) )
    {
        out.error = "Smooth-ramp stair cut violated strict planarity, convexity, or <=24-corner limit.";
        return out;
    }

    for ( Thing& t : candidate.things )
    {
        if ( t.sector >= 0 )
        {
            const std::int32_t found = levelFindSectorForThing(candidate, t);
            if ( found >= 0 ) t.sector = found;
        }
    }

    level = std::move(candidate);
    out.ok = true;
    return out;
}

EnclosedSpiralStairResult levelBuildEnclosedSpiralStairs(
    Level& level,
    const EnclosedSpiralStairOptions& options)
{
    EnclosedSpiralStairResult out{};
    if ( options.steps < 1 || options.steps > kMaximumStairSteps
        || !std::isfinite(options.innerRadius) || !std::isfinite(options.outerRadius)
        || !(options.innerRadius >= 0.01) || !(options.outerRadius > options.innerRadius + 0.05)
        || !std::isfinite(options.stepAngleDegrees) || std::abs(options.stepAngleDegrees) < 1.0
        || std::abs(options.stepAngleDegrees) > 90.0
        || !std::isfinite(options.rise) || !(options.rise > 0.0)
        || !std::isfinite(options.headroom) || !(options.headroom > options.rise + 0.05)
        || !std::isfinite(options.riserGap) || options.riserGap < 0.0 || options.riserGap >= options.rise )
    {
        out.error = "Invalid spiral stair parameters.";
        return out;
    }

    Level candidate = level;
    const double degToRad = std::numbers::pi / 180.0;
    const double ppu = levelPixelPerUnit(candidate);

    for ( std::int32_t i = 0; i < options.steps; ++i )
    {
        const double a0 = (options.startAngleDegrees + options.stepAngleDegrees * static_cast<double>(i)) * degToRad;
        const double a1 = (options.startAngleDegrees + options.stepAngleDegrees * static_cast<double>(i + 1)) * degToRad;
        const double loAng = std::min(a0, a1);
        const double hiAng = std::max(a0, a1);

        // When riserGap > 0, each step's air floor sits at z_step + riserGap on its approach side,
        // or the step tread sits cleanly above a floating riser gap!
        const double zFloor = options.center.z + options.rise * static_cast<double>(i) + options.riserGap;
        const double zCeil = options.center.z + options.rise * static_cast<double>(i) + options.headroom;

        const std::int32_t secIdx = levelCreateSectorPrimitiveBox(
            candidate, SectorPrimitive::Cube, { 0.0, 0.0, zFloor }, { 1.0, 1.0, zCeil });
        if ( secIdx < 0 )
        {
            out.error = "Failed to allocate spiral step sector.";
            return out;
        }

        Sector& wedge = candidate.sectors[static_cast<std::size_t>(secIdx)];
        const TVector2 inLo{ options.center.x + options.innerRadius * std::cos(loAng),
            options.center.y + options.innerRadius * std::sin(loAng) };
        const TVector2 inHi{ options.center.x + options.innerRadius * std::cos(hiAng),
            options.center.y + options.innerRadius * std::sin(hiAng) };
        const TVector2 outLo{ options.center.x + options.outerRadius * std::cos(loAng),
            options.center.y + options.outerRadius * std::sin(loAng) };
        const TVector2 outHi{ options.center.x + options.outerRadius * std::cos(hiAng),
            options.center.y + options.outerRadius * std::sin(hiAng) };

        for ( Vertex& v : wedge.vertices )
        {
            const TVector2 fp = (v.x < 0.5)
                ? (v.y < 0.5 ? inLo : inHi)
                : (v.y < 0.5 ? outLo : outHi);
            v.x = fp.x;
            v.y = fp.y;
            if ( options.smoothRampAdjoins && v.z < 0.5 * (zFloor + zCeil) )
            {
                // Slope floor smoothly from step i to step i+1 along hiAng when smoothRampAdjoins is requested
                const bool onFarEdge = (options.stepAngleDegrees > 0.0) ? ( (std::abs(v.x - inHi.x) < 1e-6 && std::abs(v.y - inHi.y) < 1e-6)
                                                                            || (std::abs(v.x - outHi.x) < 1e-6 && std::abs(v.y - outHi.y) < 1e-6) )
                                                                        : ( (std::abs(v.x - inLo.x) < 1e-6 && std::abs(v.y - inLo.y) < 1e-6)
                                                                            || (std::abs(v.x - outLo.x) < 1e-6 && std::abs(v.y - outLo.y) < 1e-6) );
                if ( onFarEdge )
                {
                    v.z += (options.rise - options.riserGap);
                }
            }
        }

        // Note: if smoothRampAdjoins warped the bottom quad of the spiral wedge, triangulate it convexly!
        if ( options.smoothRampAdjoins )
        {
            const TVector centerW = sectorCalcCenter(wedge);
            std::vector<Surface> nextSurfaces{};
            for ( Surface& s : wedge.surfaces )
            {
                s.normal = surfaceCalcNormalNewell(wedge, s);
                if ( surfaceIsPlanar(wedge, s) && surfaceIsConvex(wedge, s) )
                {
                    (void)surfaceApplyNewFaceUv(ppu, wedge, s);
                    nextSurfaces.push_back(std::move(s));
                }
                else if ( s.vertices.size() == 4u )
                {
                    auto makeTri = [&](std::int32_t a, std::int32_t b, std::int32_t c) -> Surface
                    {
                        Surface t = s;
                        t.vertices = { a, b, c };
                        t.texVertices.assign(3u, TexVertex{});
                        t.normal = surfaceCalcNormalNewell(wedge, t);
                        const TVector p0 = posOf(wedge.vertices[static_cast<std::size_t>(a)]);
                        if ( t.normal.Dot(centerW - p0) < 0.0 )
                        {
                            std::swap(t.vertices[1], t.vertices[2]);
                            t.normal = surfaceCalcNormalNewell(wedge, t);
                        }
                        surfaceCheckIfFloor(t);
                        (void)surfaceApplyNewFaceUv(ppu, wedge, t);
                        return t;
                    };
                    Surface ac1 = makeTri(s.vertices[0], s.vertices[1], s.vertices[2]);
                    Surface ac2 = makeTri(s.vertices[0], s.vertices[2], s.vertices[3]);
                    // Pick convex diagonal
                    const TVector vD = posOf(wedge.vertices[static_cast<std::size_t>(s.vertices[3])]);
                    const TVector vA = posOf(wedge.vertices[static_cast<std::size_t>(s.vertices[0])]);
                    if ( (vD - vA).Dot(ac1.normal) >= -1e-6 )
                    {
                        nextSurfaces.push_back(std::move(ac1));
                        nextSurfaces.push_back(std::move(ac2));
                    }
                    else
                    {
                        nextSurfaces.push_back(makeTri(s.vertices[0], s.vertices[1], s.vertices[3]));
                        nextSurfaces.push_back(makeTri(s.vertices[1], s.vertices[2], s.vertices[3]));
                    }
                }
            }
            wedge.surfaces = std::move(nextSurfaces);
            for ( std::size_t f = 0; f < wedge.surfaces.size(); ++f )
            {
                wedge.surfaces[f].num = static_cast<std::int32_t>(f);
            }
        }
        else
        {
            for ( Surface& s : wedge.surfaces )
            {
                s.normal = surfaceCalcNormalNewell(wedge, s);
                surfaceCheckIfFloor(s);
                (void)surfaceApplyNewFaceUv(ppu, wedge, s);
            }
        }

        if ( !sectorIsConvex(wedge) )
        {
            out.error = "Generated spiral stair wedge is not convex.";
            return out;
        }
        if ( !out.stepSectors.empty() )
        {
            (void)levelConnectSectors(candidate, out.stepSectors.back(), secIdx);
        }
        out.stepSectors.push_back(secIdx);
    }

    // When solidCenterPost == false, create a central shaft air sector adjoined to all inner walls!
    // When solidCenterPost == true (default), the central cylinder remains solid negative-space post!
    if ( !options.solidCenterPost )
    {
        const double zBottom = options.center.z;
        const double zTop = options.center.z + options.rise * static_cast<double>(options.steps - 1) + options.headroom;
        const std::int32_t postSides = std::clamp<std::int32_t>(
            static_cast<std::int32_t>(std::lround(360.0 / std::abs(options.stepAngleDegrees))), 6, 24);
        const std::int32_t shaftIdx = levelCreateSectorPrimitiveBox(
            candidate,
            SectorPrimitive::Cylinder,
            { options.center.x - options.innerRadius, options.center.y - options.innerRadius, zBottom },
            { options.center.x + options.innerRadius, options.center.y + options.innerRadius, zTop },
            postSides);
        if ( shaftIdx >= 0 )
        {
            out.centerPostCapSectors.push_back(shaftIdx);
            (void)levelConnectSectorSurfaceCandidates(candidate, { shaftIdx }, out.stepSectors);
        }
    }

    level = std::move(candidate);
    out.ok = true;
    return out;
}

} // namespace sed::level
