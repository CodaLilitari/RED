#include "sed/level/water_fill_solver.hpp"

#include "sed/assets/cog_compiler.hpp"
#include "sed/level/cleave.hpp"
#include "sed/level/geometry.hpp"
#include "sed/update/updater.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <iomanip>
#include <limits>
#include <map>
#include <queue>
#include <set>
#include <sstream>
#include <unordered_map>
#include <unordered_set>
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
    const std::string name = mat.empty() ? "dflt.mat" : mat;
    for ( std::size_t i = 0; i < level.materials.size(); ++i )
    {
        if ( level.materials[i] == name )
        {
            return static_cast<std::int32_t>(i);
        }
    }
    level.materials.push_back(name);
    return static_cast<std::int32_t>(level.materials.size() - 1u);
}

struct ColumnSample
{
    double x{};
    double y{};
    double zFloor{};
    double zCeil{};
    double areaWeight{};
};

struct PortalLink
{
    std::int32_t toSector{};
    double sillZ{};
    double lintelZ{};
    TVector center{};
    /** Horizontal unit normal of the portal pointing INTO this sector (`fromSector`). */
    TVector inwardXY{};
    bool isVerticalPortal{ true };
};

struct SectorHydroData
{
    std::int32_t sectorIndex{ -1 };
    std::int32_t sectorId{ -1 };
    bool hasSolidFloor{ false };
    bool isWaterfallAirShaft{ false };
    double floorMinZ{ std::numeric_limits<double>::infinity() };
    double floorMaxZ{ -std::numeric_limits<double>::infinity() };
    double ceilMaxZ{ -std::numeric_limits<double>::infinity() };
    double floorSlopeX{};
    double floorSlopeY{};
    double floorInterceptZ{};
    double floorGradient{};
    std::vector<ColumnSample> columns{};
    std::vector<PortalLink> portals{};
};

SectorHydroData analyzeSectorColumns(
    const Level& level,
    const std::int32_t secIdx,
    const double baseGridStep)
{
    SectorHydroData info{};
    info.sectorIndex = secIdx;
    const Sector& sec = level.sectors[static_cast<std::size_t>(secIdx)];
    info.sectorId = sec.id;

    const TBox bbox = sectorCalcBBox(sec);
    info.ceilMaxZ = bbox.z2;

    const TVector secCenter = sectorCalcCenter(sec);
    struct FaceHalfSpace
    {
        TVector n{};
        TVector p{};
        bool adjoinedPassable{};
    };
    std::vector<FaceHalfSpace> faces{};
    faces.reserve(sec.surfaces.size());
    for ( const Surface& s : sec.surfaces )
    {
        if ( s.vertices.size() < 3u ) continue;
        TVector n = surfaceCalcNormalNewell(sec, s);
        const TVector p = posOf(sec.vertices[static_cast<std::size_t>(s.vertices.front())]);
        if ( n.Dot(secCenter - p) < 0.0 ) n = -n;
        const bool passable = s.adjoin.has_value() && ((s.adjoinFlags & SAF_Move) != 0);
        faces.push_back({ n, p, passable });

        if ( passable && s.adjoin->sector >= 0 && s.adjoin->sector != secIdx )
        {
            const TBox pBox = surfaceCalcBBox(sec, s);
            TVector pCtr{};
            (void)surfaceCalcCenter(sec, s, pCtr);
            TVector nXY{ n.x, n.y, 0.0 };
            const bool vert = (nXY.Normalize() > 0.25);
            info.portals.push_back({ s.adjoin->sector, pBox.z1, pBox.z2, pCtr, nXY, vert });
        }
    }

    const double spanX = std::max(0.0, bbox.x2 - bbox.x1);
    const double spanY = std::max(0.0, bbox.y2 - bbox.y1);
    double step = std::max(0.01, baseGridStep);
    while ( (spanX / step) * (spanY / step) > 4096.0 )
    {
        step *= 2.0;
    }

    const std::int32_t nx = std::max<std::int32_t>(1, static_cast<std::int32_t>(std::ceil(spanX / step)));
    const std::int32_t ny = std::max<std::int32_t>(1, static_cast<std::int32_t>(std::ceil(spanY / step)));
    const double dx = (nx > 0 && spanX > 0.0) ? (spanX / static_cast<double>(nx)) : step;
    const double dy = (ny > 0 && spanY > 0.0) ? (spanY / static_cast<double>(ny)) : step;
    const double cellArea = dx * dy;

    std::size_t openBottomColumns = 0;
    for ( std::int32_t iy = 0; iy < ny; ++iy )
    {
        const double y = bbox.y1 + (static_cast<double>(iy) + 0.5) * dy;
        for ( std::int32_t ix = 0; ix < nx; ++ix )
        {
            const double x = bbox.x1 + (static_cast<double>(ix) + 0.5) * dx;
            double zBot = -std::numeric_limits<double>::infinity();
            double zTop = std::numeric_limits<double>::infinity();
            bool botPassable = false;
            bool insideXY = true;

            for ( const FaceHalfSpace& fh : faces )
            {
                const double xyTerm = fh.n.x * (x - fh.p.x) + fh.n.y * (y - fh.p.y);
                if ( std::abs(fh.n.z) <= 1e-4 )
                {
                    if ( xyTerm < -1e-5 )
                    {
                        insideXY = false;
                        break;
                    }
                }
                else if ( fh.n.z > 0.0 )
                {
                    const double zPlane = fh.p.z - xyTerm / fh.n.z;
                    if ( zPlane > zBot + 1e-6 )
                    {
                        zBot = zPlane;
                        botPassable = fh.adjoinedPassable;
                    }
                    else if ( std::abs(zPlane - zBot) <= 1e-6 )
                    {
                        botPassable = botPassable || fh.adjoinedPassable;
                    }
                }
                else
                {
                    const double zPlane = fh.p.z - xyTerm / fh.n.z;
                    zTop = std::min(zTop, zPlane);
                }
            }

            if ( !insideXY || !(zTop > zBot + 1e-4) || !std::isfinite(zBot) || !std::isfinite(zTop) )
            {
                continue;
            }
            if ( botPassable )
            {
                ++openBottomColumns;
                continue; // Free-falling waterfall column!
            }
            info.hasSolidFloor = true;
            info.floorMinZ = std::min(info.floorMinZ, zBot);
            info.floorMaxZ = std::max(info.floorMaxZ, zBot);
            info.columns.push_back({ x, y, zBot, zTop, cellArea });
        }
    }

    if ( !info.hasSolidFloor && openBottomColumns > 0u )
    {
        info.isWaterfallAirShaft = true;
    }

    // Fit least-squares plane z = a*x + b*y + c over supported floor columns
    if ( info.columns.size() >= 3u )
    {
        double mx = 0.0, my = 0.0, mz = 0.0;
        const double invN = 1.0 / static_cast<double>(info.columns.size());
        for ( const ColumnSample& c : info.columns )
        {
            mx += c.x;
            my += c.y;
            mz += c.zFloor;
        }
        mx *= invN;
        my *= invN;
        mz *= invN;

        double sxx = 0.0, sxy = 0.0, syy = 0.0, sxz = 0.0, syz = 0.0;
        for ( const ColumnSample& c : info.columns )
        {
            const double ux = c.x - mx;
            const double uy = c.y - my;
            const double uz = c.zFloor - mz;
            sxx += ux * ux;
            sxy += ux * uy;
            syy += uy * uy;
            sxz += ux * uz;
            syz += uy * uz;
        }
        const double det = sxx * syy - sxy * sxy;
        if ( std::abs(det) > 1e-10 )
        {
            info.floorSlopeX = (syy * sxz - sxy * syz) / det;
            info.floorSlopeY = (sxx * syz - sxy * sxz) / det;
        }
        else if ( sxx > 1e-10 )
        {
            info.floorSlopeX = sxz / sxx;
        }
        else if ( syy > 1e-10 )
        {
            info.floorSlopeY = syz / syy;
        }
        info.floorInterceptZ = mz - info.floorSlopeX * mx - info.floorSlopeY * my;
        info.floorGradient = std::hypot(info.floorSlopeX, info.floorSlopeY);
    }
    else if ( !info.columns.empty() )
    {
        info.floorInterceptZ = info.columns.front().zFloor;
    }

    return info;
}

WaterFillPlane buildPlaneFromCoeffs(
    const std::int32_t secIdx,
    const double a,
    const double b,
    const double c,
    const TVector& refXY,
    const bool sloped) noexcept
{
    WaterFillPlane p{};
    p.originalSector = secIdx;
    p.slopeX = a;
    p.slopeY = b;
    p.interceptZ = c;
    p.isSlopedSpillway = sloped;
    TVector n{ -a, -b, 1.0 };
    (void)n.Normalize();
    p.upwardNormal = n;
    p.anchorPoint = { refXY.x, refXY.y, p.evalZ(refXY.x, refXY.y) };
    return p;
}

double computeSectorWaterVolume(const SectorHydroData& sec, const WaterFillPlane& plane) noexcept
{
    double vol = 0.0;
    for ( const ColumnSample& col : sec.columns )
    {
        const double zSurf = std::min(col.zCeil, plane.evalZ(col.x, col.y));
        if ( zSurf > col.zFloor )
        {
            vol += (zSurf - col.zFloor) * col.areaWeight;
        }
    }
    return vol;
}

} // namespace

WaterFillSolveResult levelSolveAndBakeWaterFill(
    Level& level,
    const WaterFillSolveOptions& options)
{
    WaterFillSolveResult out{};
    if ( options.sourceSector < 0 || static_cast<std::size_t>(options.sourceSector) >= level.sectors.size() )
    {
        out.error = "sourceSector is out of range.";
        return out;
    }
    if ( !std::isfinite(options.targetSurfaceZ)
        || !std::isfinite(options.columnGridStep) || !(options.columnGridStep > 0.0)
        || !std::isfinite(options.spillwaySheetDepth) || !(options.spillwaySheetDepth > 0.0)
        || !std::isfinite(options.standingDepthThreshold) || !(options.standingDepthThreshold > 0.0)
        || !std::isfinite(options.thrustSpeed) || !std::isfinite(options.surfaceScrollSpeed)
        || (options.maxVolumeBudget.has_value()
            && (!std::isfinite(*options.maxVolumeBudget) || !(*options.maxVolumeBudget > 0.0))) )
    {
        out.error = "Invalid water-fill solver numeric options.";
        return out;
    }

    // Step 1: Traverse passable adjoins (SAF_Move) from sourceSector
    std::unordered_map<std::int32_t, SectorHydroData> hydroMap{};
    const auto getHydro = [&](const std::int32_t sIdx) -> const SectorHydroData&
    {
        auto it = hydroMap.find(sIdx);
        if ( it == hydroMap.end() )
        {
            it = hydroMap.emplace(sIdx, analyzeSectorColumns(level, sIdx, options.columnGridStep)).first;
        }
        return it->second;
    };

    const SectorHydroData& srcHydro = getHydro(options.sourceSector);
    if ( !srcHydro.hasSolidFloor && !srcHydro.isWaterfallAirShaft )
    {
        out.error = "sourceSector has no valid floor or column volume.";
        return out;
    }
    if ( srcHydro.hasSolidFloor
        && options.targetSurfaceZ <= srcHydro.floorMinZ + 1e-4
        && !options.maxVolumeBudget.has_value() )
    {
        // Note: allow elevated sourceSector above targetSurfaceZ ONLY if it can spill downhill into a lower sector!
        bool hasDownhillNeighbor = false;
        for ( const PortalLink& pl : srcHydro.portals )
        {
            const SectorHydroData& nb = getHydro(pl.toSector);
            if ( nb.isWaterfallAirShaft || (nb.hasSolidFloor && nb.floorMinZ < srcHydro.floorMinZ - 1e-3) )
            {
                hasDownhillNeighbor = true;
                break;
            }
        }
        if ( !hasDownhillNeighbor )
        {
            out.error = "targetSurfaceZ is at or below sourceSector floor with no downhill outlet.";
            return out;
        }
    }

    std::vector<std::int32_t> visitedOrder{};
    std::unordered_set<std::int32_t> visited{};
    std::queue<std::int32_t> bfs{};
    visited.insert(options.sourceSector);
    bfs.push(options.sourceSector);

    const double maxReachableSillZ = std::max(
        options.targetSurfaceZ,
        srcHydro.hasSolidFloor ? (srcHydro.floorMinZ + options.spillwaySheetDepth) : options.targetSurfaceZ);

    while ( !bfs.empty() )
    {
        const std::int32_t cur = bfs.front();
        bfs.pop();
        visitedOrder.push_back(cur);

        const SectorHydroData& curH = getHydro(cur);
        const double curHighWater = curH.isWaterfallAirShaft
            ? maxReachableSillZ
            : std::max(options.targetSurfaceZ, curH.floorMaxZ + options.spillwaySheetDepth);

        for ( const PortalLink& pl : curH.portals )
        {
            if ( visited.contains(pl.toSector) )
            {
                continue;
            }
            const SectorHydroData& nbH = getHydro(pl.toSector);
            const bool downhillDrop = nbH.isWaterfallAirShaft
                || (curH.isWaterfallAirShaft && nbH.hasSolidFloor && pl.sillZ <= curHighWater + 1e-3)
                || (curH.hasSolidFloor && nbH.hasSolidFloor && nbH.floorMinZ <= curH.floorMaxZ + 1e-3
                    && pl.sillZ <= curHighWater + 1e-3);
            const bool poolFlood = (pl.sillZ < options.targetSurfaceZ - 1e-4);

            if ( downhillDrop || poolFlood )
            {
                visited.insert(pl.toSector);
                bfs.push(pl.toSector);
            }
        }
    }

    // Collect supported wet-candidate sectors (ignoring free-falling waterfall air shafts!)
    std::vector<std::int32_t> supportedSectors{};
    for ( const std::int32_t sIdx : visitedOrder )
    {
        if ( getHydro(sIdx).hasSolidFloor )
        {
            supportedSectors.push_back(sIdx);
        }
    }
    if ( supportedSectors.empty() )
    {
        out.error = "No floor-supported sectors reached by water fill.";
        return out;
    }

    // Step 2: Solve initial hydrostatic basin levels & sloped spillway planes
    // Identify sloped spillways vs flat basins
    std::unordered_map<std::int32_t, bool> isSloped{};
    std::vector<std::int32_t> flatSectors{};
    double lowestBasinFloor = std::numeric_limits<double>::infinity();
    for ( const std::int32_t sIdx : supportedSectors )
    {
        const SectorHydroData& h = getHydro(sIdx);
        const bool sloped = (h.floorGradient > options.slopedFloorGradientThreshold);
        isSloped[sIdx] = sloped;
        if ( !sloped )
        {
            flatSectors.push_back(sIdx);
            lowestBasinFloor = std::min(lowestBasinFloor, h.floorMinZ);
        }
    }

    const double effectiveSheetDepth = (srcHydro.hasSolidFloor && options.targetSurfaceZ > srcHydro.floorMaxZ)
        ? std::min(options.spillwaySheetDepth, options.targetSurfaceZ - srcHydro.floorMaxZ)
        : options.spillwaySheetDepth;
    const double sheetH = std::max(0.02, effectiveSheetDepth);

    // Compute basin hydrostatic surface Z (honoring optional maxVolumeBudget and decoupling upper cliff shelves!)
    double solvedBasinZ = options.targetSurfaceZ;
    if ( options.maxVolumeBudget.has_value() && !flatSectors.empty() )
    {
        // Reserve sheet volume on sloped spillways above lowestBasinFloor first
        double spillwayVol = 0.0;
        for ( const std::int32_t sIdx : supportedSectors )
        {
            if ( !isSloped[sIdx] ) continue;
            const SectorHydroData& h = getHydro(sIdx);
            const TVector c = sectorCalcCenter(level.sectors[static_cast<std::size_t>(sIdx)]);
            const WaterFillPlane sp = buildPlaneFromCoeffs(
                sIdx, h.floorSlopeX, h.floorSlopeY, h.floorInterceptZ + sheetH, c, true);
            spillwayVol += computeSectorWaterVolume(h, sp);
        }

        const double targetPoolBudget = std::max(0.01, *options.maxVolumeBudget - spillwayVol);
        double loZ = lowestBasinFloor;
        double hiZ = options.targetSurfaceZ;
        if ( hiZ <= loZ )
        {
            hiZ = loZ + 10.0;
        }

        const auto evalPoolVolumeAtZ = [&](const double candZ) -> double
        {
            double v = 0.0;
            for ( const std::int32_t sIdx : flatSectors )
            {
                const SectorHydroData& h = getHydro(sIdx);
                // An upper shelf whose floor sits strictly above candZ stays an elevated shelf
                // (carrying sheetH if it is on the upstream path from sourceSector, decoupled from lower pool!)
                if ( h.floorMinZ > candZ + 1e-4 )
                {
                    if ( sIdx == options.sourceSector )
                    {
                        const TVector ctr = sectorCalcCenter(level.sectors[static_cast<std::size_t>(sIdx)]);
                        const WaterFillPlane shelf = buildPlaneFromCoeffs(
                            sIdx, 0.0, 0.0, h.floorMinZ + sheetH, ctr, false);
                        v += computeSectorWaterVolume(h, shelf);
                    }
                    continue;
                }
                const TVector ctr = sectorCalcCenter(level.sectors[static_cast<std::size_t>(sIdx)]);
                const WaterFillPlane p = buildPlaneFromCoeffs(sIdx, 0.0, 0.0, candZ, ctr, false);
                v += computeSectorWaterVolume(h, p);
            }
            return v;
        };

        if ( evalPoolVolumeAtZ(hiZ) > targetPoolBudget )
        {
            for ( int iter = 0; iter < 60; ++iter )
            {
                const double mid = 0.5 * (loZ + hiZ);
                if ( evalPoolVolumeAtZ(mid) < targetPoolBudget )
                {
                    loZ = mid;
                }
                else
                {
                    hiZ = mid;
                }
            }
            solvedBasinZ = 0.5 * (loZ + hiZ);
        }
        else
        {
            solvedBasinZ = hiZ;
        }
    }

    // Assign initial planes to flat sectors (decoupling upper waterfall shelves whose floor > solvedBasinZ!)
    std::unordered_map<std::int32_t, WaterFillPlane> planeMap{};
    for ( const std::int32_t sIdx : flatSectors )
    {
        const SectorHydroData& h = getHydro(sIdx);
        const TVector ctr = sectorCalcCenter(level.sectors[static_cast<std::size_t>(sIdx)]);
        if ( h.floorMinZ <= solvedBasinZ - 1e-4 )
        {
            planeMap[sIdx] = buildPlaneFromCoeffs(sIdx, 0.0, 0.0, solvedBasinZ, ctr, false);
        }
        else if ( sIdx == options.sourceSector || h.floorMaxZ <= srcHydro.floorMaxZ + 1e-4 )
        {
            // Upper shelf feeding a waterfall drop! Keeps its own shallow weir sheet above its floor
            // without pulling the lower plunge pool up or flattening to the lower plunge pool!
            const double shelfZ = (sIdx == options.sourceSector && options.targetSurfaceZ > h.floorMinZ
                                      && options.maxVolumeBudget.has_value())
                ? std::min(options.targetSurfaceZ, h.floorMinZ + sheetH)
                : (h.floorMinZ + sheetH);
            planeMap[sIdx] = buildPlaneFromCoeffs(sIdx, 0.0, 0.0, shelfZ, ctr, false);
        }
    }

    // Solve sloped spillways with least-squares tangent planes + exact portal waterline matching
    // against non-waterfall basin/channel neighbors!
    for ( const std::int32_t sIdx : supportedSectors )
    {
        if ( !isSloped[sIdx] )
        {
            continue;
        }
        const SectorHydroData& h = getHydro(sIdx);
        const TVector ctr = sectorCalcCenter(level.sectors[static_cast<std::size_t>(sIdx)]);

        // If the entire sloped sector is completely drowned far below solvedBasinZ, treat as hydrostatic basin
        if ( !options.maxVolumeBudget.has_value()
            && solvedBasinZ >= h.floorMaxZ + sheetH + 1e-3 )
        {
            planeMap[sIdx] = buildPlaneFromCoeffs(sIdx, 0.0, 0.0, solvedBasinZ, ctr, false);
            continue;
        }

        // Check if this sloped spillway shares a non-waterfall passable portal with a solved flat basin!
        // A portal is a WATERFALL drop (decoupled!) when the neighbor's water level is strictly below `pl.sillZ - 1e-3`.
        struct PortalConstraint
        {
            TVector portalPt{};
            TVector inwardXY{};
            WaterFillPlane neighborPlane{};
        };
        std::vector<PortalConstraint> constraints{};
        for ( const PortalLink& pl : h.portals )
        {
            if ( !pl.isVerticalPortal ) continue;
            const auto nbIt = planeMap.find(pl.toSector);
            if ( nbIt == planeMap.end() ) continue;
            const double nbWaterAtPortal = nbIt->second.evalZ(pl.center.x, pl.center.y);
            // Waterfall decoupling criterion: if lower pool surface is below the portal floor sill,
            // water free-falls over the lip — do NOT couple their planes!
            if ( nbWaterAtPortal < pl.sillZ - 1e-3 )
            {
                continue;
            }
            constraints.push_back({ pl.center, pl.inwardXY, nbIt->second });
        }

        if ( !constraints.empty() )
        {
            // Constrain plane to match the primary downstream/upstream basin portal waterline segment identically:
            // z_S(x, y) = z_B(x, y) + lambda * ((x - x_p)*nx + (y - y_p)*ny)
            const PortalConstraint& pc = constraints.front();
            double num = 0.0;
            double den = 0.0;
            for ( const ColumnSample& col : h.columns )
            {
                const double distInward = (col.x - pc.portalPt.x) * pc.inwardXY.x
                    + (col.y - pc.portalPt.y) * pc.inwardXY.y;
                const double zBase = pc.neighborPlane.evalZ(col.x, col.y);
                const double zDesired = std::max(zBase, col.zFloor + sheetH);
                num += distInward * (zDesired - zBase);
                den += distInward * distInward;
            }
            const double lambda = (den > 1e-8) ? (num / den) : 0.0;
            const double a = pc.neighborPlane.slopeX + lambda * pc.inwardXY.x;
            const double b = pc.neighborPlane.slopeY + lambda * pc.inwardXY.y;
            const double c = pc.neighborPlane.interceptZ
                - lambda * (pc.portalPt.x * pc.inwardXY.x + pc.portalPt.y * pc.inwardXY.y);
            planeMap[sIdx] = buildPlaneFromCoeffs(sIdx, a, b, c, pc.portalPt, true);
        }
        else
        {
            // Unconstrained least-squares sloped sheet plane over supported wet columns
            double mx = 0.0, my = 0.0, mz = 0.0;
            const double invN = 1.0 / static_cast<double>(h.columns.size());
            for ( const ColumnSample& col : h.columns )
            {
                mx += col.x;
                my += col.y;
                mz += (col.zFloor + sheetH);
            }
            mx *= invN;
            my *= invN;
            mz *= invN;

            double sxx = 0.0, sxy = 0.0, syy = 0.0, sxz = 0.0, syz = 0.0;
            for ( const ColumnSample& col : h.columns )
            {
                const double ux = col.x - mx;
                const double uy = col.y - my;
                const double uz = (col.zFloor + sheetH) - mz;
                sxx += ux * ux;
                sxy += ux * uy;
                syy += uy * uy;
                sxz += ux * uz;
                syz += uy * uz;
            }
            double a = h.floorSlopeX;
            double b = h.floorSlopeY;
            const double det = sxx * syy - sxy * sxy;
            if ( std::abs(det) > 1e-10 )
            {
                a = (syy * sxz - sxy * syz) / det;
                b = (sxx * syz - sxy * sxz) / det;
            }
            const double c = mz - a * mx - b * my;
            planeMap[sIdx] = buildPlaneFromCoeffs(sIdx, a, b, c, ctr, true);
        }
    }

    // Second pass: if two adjacent sloped spillways meet across a non-waterfall portal, blend/hinge their shared portal line
    for ( const std::int32_t sIdx : supportedSectors )
    {
        if ( !isSloped[sIdx] || !planeMap.contains(sIdx) ) continue;
        const SectorHydroData& h = getHydro(sIdx);
        for ( const PortalLink& pl : h.portals )
        {
            if ( pl.toSector <= sIdx || !isSloped[pl.toSector] || !planeMap.contains(pl.toSector) || !pl.isVerticalPortal )
            {
                continue;
            }
            WaterFillPlane& pA = planeMap[sIdx];
            WaterFillPlane& pB = planeMap[pl.toSector];
            const double zA = pA.evalZ(pl.center.x, pl.center.y);
            const double zB = pB.evalZ(pl.center.x, pl.center.y);
            if ( zA < pl.sillZ - 1e-3 || zB < pl.sillZ - 1e-3 )
            {
                continue; // waterfall drop stays decoupled!
            }
            const double midZ = 0.5 * (zA + zB);
            pA.interceptZ += (midZ - zA);
            pA.anchorPoint.z = pA.evalZ(pA.anchorPoint.x, pA.anchorPoint.y);
            pB.interceptZ += (midZ - zB);
            pB.anchorPoint.z = pB.evalZ(pB.anchorPoint.x, pB.anchorPoint.y);
        }
    }

    // Compute total solved volume and ordered plane list
    double totalVol = 0.0;
    std::vector<std::pair<std::int32_t, WaterFillPlane>> activeSectorPlanes{};
    for ( const std::int32_t sIdx : supportedSectors )
    {
        const auto it = planeMap.find(sIdx);
        if ( it == planeMap.end() ) continue;
        const double v = computeSectorWaterVolume(getHydro(sIdx), it->second);
        if ( v > 1e-6 )
        {
            totalVol += v;
            out.solvedPlanes.push_back(it->second);
            activeSectorPlanes.push_back({ level.sectors[static_cast<std::size_t>(sIdx)].id, it->second });
        }
    }
    if ( activeSectorPlanes.empty() )
    {
        out.error = "Water-fill solver produced zero wet sector volume.";
        return out;
    }
    out.solvedTotalVolume = totalVol;

    // Step 3: Bake into candidate Level — cleaving each partially submerged sector AT MOST ONCE!
    Level candidate = level;
    std::set<std::int32_t> wetTargetIds{};
    for ( const auto& [secId, _] : activeSectorPlanes )
    {
        wetTargetIds.insert(secId);
    }

    // Temporarily unadjoin portals between wet-candidate sectors so each sector cleaves cleanly once
    // without pre-splitting a neighbor's portal along the exact waterline before its own cleave!
    for ( std::size_t s = 0; s < candidate.sectors.size(); ++s )
    {
        if ( !wetTargetIds.contains(candidate.sectors[s].id) ) continue;
        for ( std::size_t f = 0; f < candidate.sectors[s].surfaces.size(); ++f )
        {
            const auto adj = candidate.sectors[s].surfaces[f].adjoin;
            if ( adj.has_value()
                && wetTargetIds.contains(candidate.sectors[static_cast<std::size_t>(adj->sector)].id) )
            {
                (void)levelUnadjoinSurface(candidate, { static_cast<std::int32_t>(s), static_cast<std::int32_t>(f) });
            }
        }
    }

    struct SubmergedEntry
    {
        std::int32_t submergedSectorId{};
        WaterFillPlane plane{};
        double volume{};
    };
    std::vector<SubmergedEntry> submergedEntries{};
    std::vector<std::int32_t> allSplitOrTouchedIds{};

    for ( const auto& [origId, plane] : activeSectorPlanes )
    {
        const auto curIdxOpt = findSectorById(candidate, origId);
        if ( !curIdxOpt.has_value() )
        {
            out.error = "Failed to locate wet sector by ID.";
            return out;
        }
        const std::int32_t curIdx = *curIdxOpt;
        const Sector& sec = candidate.sectors[static_cast<std::size_t>(curIdx)];

        double minD = std::numeric_limits<double>::infinity();
        double maxD = -std::numeric_limits<double>::infinity();
        for ( const Vertex& v : sec.vertices )
        {
            const double d = (posOf(v) - plane.anchorPoint).Dot(plane.upwardNormal);
            minD = std::min(minD, d);
            maxD = std::max(maxD, d);
        }

        const double vol = computeSectorWaterVolume(getHydro(plane.originalSector), plane);
        if ( minD >= -1e-4 )
        {
            continue; // Strictly above water plane -> dry!
        }
        if ( maxD <= 1e-4 )
        {
            // Entire sector is below water plane -> 0 cleaves needed!
            submergedEntries.push_back({ origId, plane, vol });
            allSplitOrTouchedIds.push_back(origId);
            continue;
        }

        // Partially submerged: cleave AT MOST ONCE along `plane`!
        const std::size_t beforeCount = candidate.sectors.size();
        if ( !levelCleaveSector(
                 candidate, curIdx, plane.upwardNormal,
                 plane.anchorPoint.x, plane.anchorPoint.y, plane.anchorPoint.z)
            || candidate.sectors.size() != beforeCount + 1u )
        {
            out.error = "Failed to cleave partially submerged sector along water surface plane.";
            return out;
        }
        ++out.sectorsCleaved;
        out.maxCleavesOnSingleSector = std::max<std::size_t>(out.maxCleavesOnSingleSector, 1u);

        const std::int32_t appIdx = static_cast<std::int32_t>(candidate.sectors.size() - 1u);
        const double dCur = (sectorCalcCenter(candidate.sectors[static_cast<std::size_t>(curIdx)]) - plane.anchorPoint)
                                .Dot(plane.upwardNormal);
        const std::int32_t wetIdx = (dCur < 0.0) ? curIdx : appIdx;
        const std::int32_t dryIdx = (dCur < 0.0) ? appIdx : curIdx;

        submergedEntries.push_back({ candidate.sectors[static_cast<std::size_t>(wetIdx)].id, plane, vol });
        allSplitOrTouchedIds.push_back(candidate.sectors[static_cast<std::size_t>(wetIdx)].id);
        allSplitOrTouchedIds.push_back(candidate.sectors[static_cast<std::size_t>(dryIdx)].id);
    }

    // Reconnect all matching portal boundaries across split wet & dry sectors
    std::vector<std::int32_t> touchedIndices{};
    for ( const std::int32_t id : allSplitOrTouchedIds )
    {
        if ( const auto idx = findSectorById(candidate, id) )
        {
            touchedIndices.push_back(*idx);
        }
    }
    if ( touchedIndices.size() >= 2u )
    {
        (void)levelConnectSectorSurfaceCandidates(candidate, touchedIndices, touchedIndices);
    }

    std::unordered_set<std::int32_t> submergedIndexSet{};
    for ( const SubmergedEntry& se : submergedEntries )
    {
        if ( const auto idx = findSectorById(candidate, se.submergedSectorId) )
        {
            submergedIndexSet.insert(*idx);
            out.submergedSectors.push_back(*idx);
        }
    }

    const std::int32_t waterMatIdx = ensureMaterialSlot(candidate, options.waterSurfaceMaterial);
    const std::int32_t waterAdjoinFlags = (candidate.kind == ProjectType::IJIM)
        ? (SAF_Visible | SAF_Move)
        : (SAF_Visible | SAF_Move | SAF_AllowSoundPass);

    struct WaterSurfFlowEntry
    {
        std::int32_t globalSurface{};
        TVector dir{};
    };
    std::vector<WaterSurfFlowEntry> waterSurfaceFlows{};
    std::vector<TVector> sectorFlowDirs{};
    std::vector<double> sectorFlowSpeeds{};

    for ( const SubmergedEntry& se : submergedEntries )
    {
        const auto idxOpt = findSectorById(candidate, se.submergedSectorId);
        if ( !idxOpt.has_value() ) continue;
        const std::int32_t secIdx = *idxOpt;
        Sector& sec = candidate.sectors[static_cast<std::size_t>(secIdx)];

        // Underwater sector flags, tint, and ambient sound
        sec.flags |= SECF_Underwater;
        sec.tint = options.tint;
        if ( !options.underwaterSound.empty() )
        {
            sec.sound = options.underwaterSound;
            sec.soundVolume = std::clamp(options.underwaterSoundVolume, 0.0, 1.0);
        }

        // Compute volume-weighted / slope-driven flow direction for this submerged sector
        TVector flowDir{ 1.0, 0.0, 0.0 };
        double speedScale = 0.35;
        if ( se.plane.isSlopedSpillway )
        {
            // Downhill tangent vector in the sloped spillway plane
            const double gx = se.plane.slopeX;
            const double gy = se.plane.slopeY;
            TVector downhill{ -gx, -gy, -(gx * gx + gy * gy) };
            if ( downhill.Normalize() > 1e-8 )
            {
                flowDir = downhill;
            }
            speedScale = 1.0;
        }
        else
        {
            // Hydrostatic basin: orient gentle current from higher-elevation wet neighbor toward lower/farther portals
            TVector netDir{};
            const TVector myCtr = sectorCalcCenter(sec);
            for ( const Surface& s : sec.surfaces )
            {
                if ( !s.adjoin.has_value() || !submergedIndexSet.contains(s.adjoin->sector) ) continue;
                const TVector nbCtr = sectorCalcCenter(candidate.sectors[static_cast<std::size_t>(s.adjoin->sector)]);
                TVector step = nbCtr - myCtr;
                step.z = 0.0;
                if ( step.Normalize() > 1e-6 )
                {
                    // Flow away from sourceSector / steeper upstream chutes
                    const double sign = (s.adjoin->sector == options.sourceSector) ? -1.0 : 0.5;
                    netDir = netDir + step * sign;
                }
            }
            if ( netDir.Normalize() > 1e-6 )
            {
                flowDir = netDir;
                const double volWeight = std::clamp(se.volume / std::max(totalVol, 1e-6), 0.15, 1.0);
                speedScale = 0.5 * volWeight;
            }
            else
            {
                speedScale = 0.25;
            }
        }

        const double secSpeed = options.thrustSpeed * speedScale;
        sec.thrust = flowDir * secSpeed;
        if ( candidate.kind == ProjectType::IJIM && std::abs(secSpeed) > 1e-6 )
        {
            sec.flags |= SECF_IJIM_UseThrust;
        }
        sectorFlowDirs.push_back(flowDir);
        sectorFlowSpeeds.push_back(secSpeed);

        // Configure two-sided translucent water adjoins AND 3-band shallow floor footsteps
        for ( std::size_t f = 0; f < sec.surfaces.size(); ++f )
        {
            Surface& surf = sec.surfaces[f];
            if ( surf.adjoin.has_value() )
            {
                if ( !submergedIndexSet.contains(surf.adjoin->sector) )
                {
                    // Boundary between submerged sector and dry air sector -> two-sided translucent water surface!
                    surf.adjoinFlags = waterAdjoinFlags;
                    surf.surfaceFlags = (surf.surfaceFlags & ~SF_Collision) | SF_Water;
                    surf.faceFlags |= (FF_DoubleSided | FF_Transluent);
                    surf.geo = static_cast<std::int32_t>(TGeoMode::Texture);
                    if ( !options.waterSurfaceMaterial.empty() )
                    {
                        surf.material = options.waterSurfaceMaterial;
                        surf.nMat = waterMatIdx;
                    }
                    out.waterSurfaces.push_back({ secIdx, static_cast<std::int32_t>(f) });

                    const SurfaceRef recip = *surf.adjoin;
                    Surface& drySurf = candidate.sectors[static_cast<std::size_t>(recip.sector)]
                                           .surfaces[static_cast<std::size_t>(recip.surface)];
                    drySurf.adjoinFlags = waterAdjoinFlags;
                    drySurf.surfaceFlags = (drySurf.surfaceFlags & ~SF_Collision) | SF_Water;
                    drySurf.faceFlags |= (FF_DoubleSided | FF_Transluent);
                    drySurf.geo = static_cast<std::int32_t>(TGeoMode::Texture);
                    if ( !options.waterSurfaceMaterial.empty() )
                    {
                        drySurf.material = options.waterSurfaceMaterial;
                        drySurf.nMat = waterMatIdx;
                    }
                    out.waterSurfaces.push_back(recip);

                    // Project flowDir onto water surface plane for SlideWall UV scrolling
                    TVector surfFlow = flowDir - surf.normal * flowDir.Dot(surf.normal);
                    if ( surfFlow.Normalize() <= 1e-6 )
                    {
                        surfFlow = { 1.0, 0.0, 0.0 };
                    }
                    const std::int32_t gSub = candidate.getGlobalSurfaceNumber(secIdx, static_cast<std::int32_t>(f));
                    const std::int32_t gDry = candidate.getGlobalSurfaceNumber(recip.sector, recip.surface);
                    if ( gSub >= 0 && waterSurfaceFlows.size() < 60u )
                    {
                        waterSurfaceFlows.push_back({ gSub, surfFlow });
                    }
                    if ( gDry >= 0 && waterSurfaceFlows.size() < 60u )
                    {
                        waterSurfaceFlows.push_back({ gDry, surfFlow });
                    }
                }
                continue;
            }

            // Solid walkable submerged floor -> classify by deepest corner into 3 equal depth bands!
            if ( (surf.surfaceFlags & SF_Floor) != 0 || surf.normal.z > 0.80 )
            {
                surf.surfaceFlags |= SF_Floor;
                // Always clear conflicting dry footstep flags SF_Metal (0x10000) | SF_Earth (0x80000)
                surf.surfaceFlags &= ~(SF_Metal | SF_Earth | SF_Puddle | SF_Water | SF_VeryDeepWater);

                double deepestCorner = 0.0;
                for ( const std::int32_t vi : surf.vertices )
                {
                    const TVector pv = posOf(sec.vertices[static_cast<std::size_t>(vi)]);
                    const double depth = se.plane.evalZ(pv.x, pv.y) - pv.z;
                    deepestCorner = std::max(deepestCorner, depth);
                }

                if ( deepestCorner > 1e-5 && deepestCorner < options.standingDepthThreshold )
                {
                    const double ratio = deepestCorner / options.standingDepthThreshold;
                    if ( ratio <= (1.0 / 3.0) )
                    {
                        surf.surfaceFlags |= SF_Puddle;
                        ++out.puddleFloors;
                    }
                    else if ( ratio <= (2.0 / 3.0) )
                    {
                        surf.surfaceFlags |= SF_Water;
                        ++out.shallowWaterFloors;
                    }
                    else
                    {
                        surf.surfaceFlags |= SF_VeryDeepWater;
                        ++out.deepWadeFloors;
                    }
                }
            }
        }
    }

    // Step 4: Generate retail-valid SectorThrust + SlideWall startup COG and verify with compileCog!
    const std::size_t maxCogSecCount = std::min<std::size_t>(out.submergedSectors.size(), 64u);
    std::ostringstream cogSrc;
    cogSrc << "# Generated by RED Water-Fill Solver\n";
    cogSrc << "symbols\n";
    cogSrc << "message startup\n";
    for ( std::size_t i = 0; i < maxCogSecCount; ++i )
    {
        cogSrc << "sector watersec_" << i << " nolink\n";
    }
    for ( std::size_t i = 0; i < waterSurfaceFlows.size(); ++i )
    {
        cogSrc << "surface watersurf_" << i << " nolink\n";
    }
    cogSrc << std::fixed << std::setprecision(4);
    cogSrc << "flex scrollspeed=" << options.surfaceScrollSpeed << "\n";
    cogSrc << "vector flowdir local\n";
    cogSrc << "end\n";
    cogSrc << "code\n";
    cogSrc << "startup:\n";
    for ( std::size_t i = 0; i < maxCogSecCount; ++i )
    {
        const TVector& d = sectorFlowDirs[i];
        cogSrc << "   flowdir = '" << d.x << " " << d.y << " " << d.z << "';\n";
        cogSrc << "   SectorThrust(watersec_" << i << ", flowdir, " << sectorFlowSpeeds[i] << ");\n";
    }
    for ( std::size_t i = 0; i < waterSurfaceFlows.size(); ++i )
    {
        const TVector& d = waterSurfaceFlows[i].dir;
        cogSrc << "   flowdir = '" << d.x << " " << d.y << " " << d.z << "';\n";
        cogSrc << "   SlideWall(watersurf_" << i << ", flowdir, scrollspeed);\n";
    }
    cogSrc << "   return;\n";
    cogSrc << "end\n";

    const std::string scriptText = cogSrc.str();
    const std::string sha = sed::update::sha256Hex(scriptText);
    const std::string scriptName = "red_wfs_" + sha.substr(0, 12) + ".cog";

    if ( candidate.kind == ProjectType::JKDF2 || candidate.kind == ProjectType::MOTS )
    {
        const assets::CogPreflightTarget target =
            (candidate.kind == ProjectType::MOTS) ? assets::CogPreflightTarget::mots : assets::CogPreflightTarget::jk;
        const assets::CogCompileResult compiled = assets::compileCog(scriptName, scriptText, target);
        if ( !compiled.loads || compiled.count(assets::CogDiagnosticSeverity::error) > 0 )
        {
            out.error = "Generated water-fill startup COG failed retail compiler check.";
            return out;
        }
    }

    Cog& cog = candidate.newCog();
    cog.name = scriptName;
    for ( std::size_t i = 0; i < maxCogSecCount; ++i )
    {
        CogValue sv{};
        sv.name = "watersec_" + std::to_string(i);
        sv.cogType = CogType::sec;
        sv.type = ValueType::ptr;
        sv.intValue = out.submergedSectors[i];
        cog.values.push_back(std::move(sv));
    }
    for ( std::size_t i = 0; i < waterSurfaceFlows.size(); ++i )
    {
        CogValue wv{};
        wv.name = "watersurf_" + std::to_string(i);
        wv.cogType = CogType::surface;
        wv.type = ValueType::ptr;
        wv.intValue = waterSurfaceFlows[i].globalSurface;
        cog.values.push_back(std::move(wv));
    }
    {
        CogValue sc{};
        sc.name = "scrollspeed";
        sc.cogType = CogType::float_;
        sc.type = ValueType::floating;
        sc.floatValue = options.surfaceScrollSpeed;
        cog.values.push_back(std::move(sc));
    }

    for ( Thing& t : candidate.things )
    {
        if ( t.sector >= 0 )
        {
            const std::int32_t found = levelFindSectorForThing(candidate, t);
            if ( found >= 0 ) t.sector = found;
        }
    }

    out.placedCogIndex = static_cast<std::int32_t>(candidate.cogs.size() - 1u);
    out.generatedScriptName = scriptName;
    out.generatedScriptText = scriptText;
    level = std::move(candidate);
    out.ok = true;
    return out;
}

} // namespace sed::level
