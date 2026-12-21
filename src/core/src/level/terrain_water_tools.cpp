#include "sed/level/terrain_water_tools.hpp"

#include "portal_graph.hpp"
#include "sed/assets/cog_compiler.hpp"
#include "sed/level/build.hpp"
#include "sed/level/cleave.hpp"
#include "sed/level/geometry.hpp"
#include "sed/text.hpp"
#include "sed/update/updater.hpp"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <map>
#include <set>
#include <sstream>
#include <unordered_set>
#include <utility>

namespace sed::level
{
namespace
{

constexpr std::size_t kMaxFlowingWaterSectors = 64;

bool validTerrainParams(const TerrainParameters& p) noexcept
{
    if ( p.columns < 1 || p.rows < 1 || p.columns > 256 || p.rows > 256 )
    {
        return false;
    }
    if ( !std::isfinite(p.cellSize) || !(p.cellSize >= 0.001 && p.cellSize <= 100.0)
        || !std::isfinite(p.headroom) || !(p.headroom >= 0.001 && p.headroom <= 100.0)
        || !std::isfinite(p.origin.x) || !std::isfinite(p.origin.y) || !std::isfinite(p.origin.z) )
    {
        return false;
    }
    const std::size_t expected = static_cast<std::size_t>(p.columns) * static_cast<std::size_t>(p.rows);
    if ( p.heights.size() != expected )
    {
        return false;
    }
    for ( const double h : p.heights )
    {
        if ( !std::isfinite(h) )
        {
            return false;
        }
    }
    return true;
}

std::size_t countAdjoinPairs(const Level& level) noexcept
{
    std::size_t count = 0;
    for ( const Sector& s : level.sectors )
    {
        for ( const Surface& f : s.surfaces )
        {
            if ( f.adjoin.has_value() )
            {
                ++count;
            }
        }
    }
    return count / 2u;
}

} // namespace

OptimizedTerrainResult levelBuildOptimizedHeightmapTerrain(
    Level& level,
    const TerrainParameters& parameters,
    const double heightTolerance)
{
    OptimizedTerrainResult out{};
    if ( !validTerrainParams(parameters) || !std::isfinite(heightTolerance) || heightTolerance < 0.0 )
    {
        out.error = "Invalid terrain parameters or heightTolerance.";
        return out;
    }

    const std::int32_t cols = parameters.columns;
    const std::int32_t rows = parameters.rows;
    out.rawCellCount = static_cast<std::size_t>(cols) * static_cast<std::size_t>(rows);

    auto heightAt = [&](const std::int32_t r, const std::int32_t c) -> double
    {
        return parameters.heights[static_cast<std::size_t>(r) * static_cast<std::size_t>(cols)
            + static_cast<std::size_t>(c)];
    };

    std::vector<std::uint8_t> visited(out.rawCellCount, 0u);
    auto isVisited = [&](const std::int32_t r, const std::int32_t c) -> std::uint8_t&
    {
        return visited[static_cast<std::size_t>(r) * static_cast<std::size_t>(cols)
            + static_cast<std::size_t>(c)];
    };

    struct Rect
    {
        std::int32_t r0{}, c0{}, r1{}, c1{};
        double height{};
    };
    std::vector<Rect> rects{};

    // Greedy maximal coplanar rectangle packing
    for ( std::int32_t r = 0; r < rows; ++r )
    {
        for ( std::int32_t c = 0; c < cols; ++c )
        {
            if ( isVisited(r, c) != 0u )
            {
                continue;
            }
            const double seedH = heightAt(r, c);
            std::int32_t maxC = c + 1;
            while ( maxC < cols && isVisited(r, maxC) == 0u
                && std::abs(heightAt(r, maxC) - seedH) <= heightTolerance )
            {
                ++maxC;
            }
            std::int32_t maxR = r + 1;
            while ( maxR < rows )
            {
                bool rowOk = true;
                for ( std::int32_t cc = c; cc < maxC; ++cc )
                {
                    if ( isVisited(maxR, cc) != 0u
                        || std::abs(heightAt(maxR, cc) - seedH) > heightTolerance )
                    {
                        rowOk = false;
                        break;
                    }
                }
                if ( !rowOk )
                {
                    break;
                }
                ++maxR;
            }
            double sum = 0.0;
            std::size_t count = 0;
            for ( std::int32_t rr = r; rr < maxR; ++rr )
            {
                for ( std::int32_t cc = c; cc < maxC; ++cc )
                {
                    isVisited(rr, cc) = 1u;
                    sum += heightAt(rr, cc);
                    ++count;
                }
            }
            rects.push_back(Rect{ r, c, maxR, maxC, sum / static_cast<double>(count) });
        }
    }

    Level candidate = level;
    const std::size_t initialAdjoins = countAdjoinPairs(candidate);
    std::vector<std::int32_t> created{};
    created.reserve(rects.size());

    for ( const Rect& rect : rects )
    {
        const double floorZ = parameters.origin.z + rect.height;
        const TVector lo{
            parameters.origin.x + parameters.cellSize * static_cast<double>(rect.c0),
            parameters.origin.y + parameters.cellSize * static_cast<double>(rect.r0),
            floorZ,
        };
        const TVector hi{
            parameters.origin.x + parameters.cellSize * static_cast<double>(rect.c1),
            parameters.origin.y + parameters.cellSize * static_cast<double>(rect.r1),
            floorZ + parameters.headroom,
        };
        const std::int32_t sec = levelCreateSectorPrimitiveBox(candidate, SectorPrimitive::Cube, lo, hi);
        if ( sec < 0 )
        {
            out.error = "Failed to construct optimized terrain sector.";
            return out;
        }
        created.push_back(sec);
    }

    // Adjoin touching neighbor rectangles
    for ( std::size_t i = 0; i < rects.size(); ++i )
    {
        for ( std::size_t j = i + 1; j < rects.size(); ++j )
        {
            const bool touchesX = (rects[i].c1 == rects[j].c0 || rects[j].c1 == rects[i].c0)
                && (rects[i].r0 < rects[j].r1 && rects[j].r0 < rects[i].r1);
            const bool touchesY = (rects[i].r1 == rects[j].r0 || rects[j].r1 == rects[i].r0)
                && (rects[i].c0 < rects[j].c1 && rects[j].c0 < rects[i].c1);
            if ( touchesX || touchesY )
            {
                (void)levelConnectSectors(candidate, created[i], created[j]);
            }
        }
    }

    const std::size_t finalAdjoins = countAdjoinPairs(candidate);
    out.createdSectors = std::move(created);
    out.mergedSectorCount = out.createdSectors.size();
    out.adjoinPairs = finalAdjoins >= initialAdjoins ? (finalAdjoins - initialAdjoins) : 0u;
    level = std::move(candidate);
    out.ok = true;
    return out;
}

std::optional<std::vector<SectorTerrainTile>> levelBuildPerSectorTerrainModels(
    const TerrainParameters& parameters,
    const std::string_view materialName,
    const std::int32_t tileCells)
{
    if ( !validTerrainParams(parameters) || tileCells < 1 )
    {
        return std::nullopt;
    }
    const std::string material = materialName.empty() ? "dflt.mat" : std::string(materialName);
    if ( material.find_first_of(" \t\r\n") != std::string::npos )
    {
        return std::nullopt;
    }

    const std::int32_t cols = parameters.columns;
    const std::int32_t rows = parameters.rows;
    const std::int32_t nodeCols = cols + 1;

    // Shared global boundary heights so adjacent per-sector 3DO tiles meet without cracks
    std::vector<double> nodeHeights(static_cast<std::size_t>(nodeCols) * static_cast<std::size_t>(rows + 1), 0.0);
    for ( std::int32_t r = 0; r <= rows; ++r )
    {
        for ( std::int32_t c = 0; c <= cols; ++c )
        {
            double sum = 0.0;
            int count = 0;
            for ( const std::int32_t cr : { r - 1, r } )
            {
                for ( const std::int32_t cc : { c - 1, c } )
                {
                    if ( cr >= 0 && cr < rows && cc >= 0 && cc < cols )
                    {
                        sum += parameters.heights[static_cast<std::size_t>(cr) * static_cast<std::size_t>(cols)
                            + static_cast<std::size_t>(cc)];
                        ++count;
                    }
                }
            }
            nodeHeights[static_cast<std::size_t>(r) * static_cast<std::size_t>(nodeCols) + static_cast<std::size_t>(c)] =
                parameters.origin.z + (count > 0 ? sum / static_cast<double>(count) : 0.0);
        }
    }

    auto nodeZ = [&](const std::int32_t r, const std::int32_t c) -> double
    {
        return nodeHeights[static_cast<std::size_t>(r) * static_cast<std::size_t>(nodeCols)
            + static_cast<std::size_t>(c)];
    };

    std::vector<SectorTerrainTile> tiles{};
    for ( std::int32_t r0 = 0; r0 < rows; r0 += tileCells )
    {
        const std::int32_t r1 = std::min(rows, r0 + tileCells);
        for ( std::int32_t c0 = 0; c0 < cols; c0 += tileCells )
        {
            const std::int32_t c1 = std::min(cols, c0 + tileCells);
            const std::int32_t localCols = c1 - c0;
            const std::int32_t localRows = r1 - r0;
            const TVector tileOrigin{
                parameters.origin.x + parameters.cellSize * static_cast<double>(c0 + c1) * 0.5,
                parameters.origin.y + parameters.cellSize * static_cast<double>(r0 + r1) * 0.5,
                parameters.origin.z,
            };

            assets::Model3do model{};
            model.version = 2.3;
            model.hierarchyTransformsApplied = false;
            model.geosetCount = 1;
            model.materials = { material };

            assets::Model3doMesh mesh{};
            mesh.name = "terrain_" + std::to_string(r0) + "_" + std::to_string(c0);
            const std::int32_t localNodeCols = localCols + 1;
            for ( std::int32_t lr = 0; lr <= localRows; ++lr )
            {
                for ( std::int32_t lc = 0; lc <= localCols; ++lc )
                {
                    const std::int32_t gr = r0 + lr;
                    const std::int32_t gc = c0 + lc;
                    assets::Model3doVertex v{};
                    v.x = parameters.origin.x + parameters.cellSize * static_cast<double>(gc) - tileOrigin.x;
                    v.y = parameters.origin.y + parameters.cellSize * static_cast<double>(gr) - tileOrigin.y;
                    v.z = nodeZ(gr, gc) - tileOrigin.z;
                    mesh.vertices.push_back(v);

                    assets::Model3doTexVertex tv{};
                    tv.u = static_cast<float>(gc) / static_cast<float>(cols);
                    tv.v = static_cast<float>(gr) / static_cast<float>(rows);
                    mesh.texVertices.push_back(tv);
                }
            }

            auto idx = [localNodeCols](const std::int32_t lc, const std::int32_t lr) -> std::int32_t
            {
                return lr * localNodeCols + lc;
            };
            auto addTri = [&](const std::int32_t a, const std::int32_t b, const std::int32_t c)
            {
                assets::Model3doFace face{};
                face.material = 0;
                face.geo = 4;
                face.light = 3;
                face.tex = 1;
                face.vertices = { a, b, c };
                face.texVertices = { a, b, c };
                const auto& va = mesh.vertices[static_cast<std::size_t>(a)];
                const auto& vb = mesh.vertices[static_cast<std::size_t>(b)];
                const auto& vc = mesh.vertices[static_cast<std::size_t>(c)];
                TVector n = TVector::Create(vb.x - va.x, vb.y - va.y, vb.z - va.z)
                                .Cross(TVector::Create(vc.x - va.x, vc.y - va.y, vc.z - va.z));
                const double len = n.Length();
                if ( len > 1e-12 )
                {
                    n.x /= len;
                    n.y /= len;
                    n.z /= len;
                }
                mesh.faces.push_back(std::move(face));
                mesh.faceNormals.push_back(n);
            };

            for ( std::int32_t lr = 0; lr < localRows; ++lr )
            {
                for ( std::int32_t lc = 0; lc < localCols; ++lc )
                {
                    const std::int32_t bl = idx(lc, lr);
                    const std::int32_t br = idx(lc + 1, lr);
                    const std::int32_t tl = idx(lc, lr + 1);
                    const std::int32_t tr = idx(lc + 1, lr + 1);
                    addTri(bl, br, tr);
                    addTri(bl, tr, tl);
                }
            }

            model.meshes.push_back(std::move(mesh));
            assets::Model3doNode root{};
            root.name = "$$dummy";
            root.mesh = 0;
            root.parent = -1;
            model.nodes.push_back(std::move(root));

            tiles.push_back(SectorTerrainTile{ r0, c0, tileOrigin, std::move(model) });
        }
    }
    return tiles;
}

std::size_t terrainSculptHeights(
    TerrainParameters& parameters,
    const double centerX,
    const double centerY,
    const double radius,
    const double strength,
    const TerrainSculptOp op,
    const double flattenHeight)
{
    if ( !validTerrainParams(parameters) || !(radius > 0.0) || !std::isfinite(radius)
        || !std::isfinite(strength) || !std::isfinite(centerX) || !std::isfinite(centerY)
        || !std::isfinite(flattenHeight) )
    {
        return 0;
    }

    const std::vector<double> original = parameters.heights;
    std::size_t modified = 0;
    const std::int32_t cols = parameters.columns;
    const std::int32_t rows = parameters.rows;

    for ( std::int32_t r = 0; r < rows; ++r )
    {
        for ( std::int32_t c = 0; c < cols; ++c )
        {
            const double cx = parameters.origin.x + (static_cast<double>(c) + 0.5) * parameters.cellSize;
            const double cy = parameters.origin.y + (static_cast<double>(r) + 0.5) * parameters.cellSize;
            const double d = std::hypot(cx - centerX, cy - centerY);
            if ( d >= radius )
            {
                continue;
            }
            const double u = d / radius;
            const double w = (1.0 - u * u) * (1.0 - u * u);
            const std::size_t idx = static_cast<std::size_t>(r) * static_cast<std::size_t>(cols)
                + static_cast<std::size_t>(c);
            double next = original[idx];
            switch ( op )
            {
                case TerrainSculptOp::Raise:
                    next += strength * w;
                    break;
                case TerrainSculptOp::Lower:
                    next -= strength * w;
                    break;
                case TerrainSculptOp::Smooth:
                {
                    double sum = original[idx];
                    int count = 1;
                    if ( r > 0 ) { sum += original[idx - static_cast<std::size_t>(cols)]; ++count; }
                    if ( r + 1 < rows ) { sum += original[idx + static_cast<std::size_t>(cols)]; ++count; }
                    if ( c > 0 ) { sum += original[idx - 1u]; ++count; }
                    if ( c + 1 < cols ) { sum += original[idx + 1u]; ++count; }
                    const double avg = sum / static_cast<double>(count);
                    const double alpha = std::clamp(std::abs(strength) * w, 0.0, 1.0);
                    next = original[idx] * (1.0 - alpha) + avg * alpha;
                    break;
                }
                case TerrainSculptOp::Flatten:
                {
                    const double alpha = std::clamp(std::abs(strength) * w, 0.0, 1.0);
                    next = original[idx] * (1.0 - alpha) + flattenHeight * alpha;
                    break;
                }
            }
            parameters.heights[idx] = next;
            ++modified;
        }
    }
    return modified;
}

FlowingWaterChainResult levelOrderFlowingWaterChain(
    const Level& level,
    const std::span<const std::int32_t> selectedSectors)
{
    if ( selectedSectors.empty() || selectedSectors.size() > kMaxFlowingWaterSectors )
    {
        return { false, {}, "Select between 1 and 64 sectors for the water channel." };
    }

    // A split portal can have several faces leading to the same neighbor.
    std::map<std::int32_t, std::set<std::int32_t>> neighbors;
    for ( const std::int32_t index : selectedSectors )
    {
        if ( !portal_detail::inRange(index, level.sectors.size()) || !neighbors.try_emplace(index).second )
        {
            return { false, {}, "The water channel contains a missing or duplicate sector." };
        }
    }
    if ( neighbors.size() == 1 )
    {
        return { true, { selectedSectors.front() }, {} };
    }

    std::int32_t start = -1;
    for ( auto& [index, adjacent] : neighbors )
    {
        const auto& faces = level.sectors[static_cast<std::size_t>(index)].surfaces;
        for ( std::size_t f = 0; f < faces.size(); ++f )
        {
            const auto& peer = faces[f].adjoin;
            if ( !peer || !neighbors.contains(peer->sector) )
            {
                continue;
            }
            const SurfaceRef from{ index, static_cast<std::int32_t>(f) };
            if ( peer->sector == index || !portal_detail::referenceProblem(level, from, *peer).empty() )
            {
                return { false, {}, "Repair the broken adjoin between selected water sectors." };
            }
            adjacent.insert(peer->sector);
            if ( adjacent.size() > 2 )
            {
                return { false, {}, "The water channel branches. Select one path through the junction." };
            }
        }
        if ( adjacent.empty() )
        {
            return { false, {}, "The water channel is disconnected. Select adjoining sectors." };
        }
        if ( adjacent.size() == 1 && start < 0 )
        {
            start = index;
        }
    }
    if ( start < 0 )
    {
        return { false, {}, "The water channel forms a loop. Select a path with two ends." };
    }

    // Starting at an endpoint of a reciprocal, non-branching path leaves
    // only one possible next sector at every step.
    std::vector<std::int32_t> chain;
    std::int32_t previous = -1;
    std::int32_t current = start;
    while ( current >= 0 )
    {
        chain.push_back(current);
        const auto& adjacent = neighbors.at(current);
        const auto next = std::find_if(adjacent.begin(), adjacent.end(),
            [previous](const std::int32_t index) { return index != previous; });
        previous = current;
        current = next == adjacent.end() ? -1 : *next;
    }
    if ( chain.size() != neighbors.size() )
    {
        return { false, {}, "The water channel is disconnected. Select one continuous path." };
    }
    return { true, std::move(chain), {} };
}

FlowingWaterResult levelBuildFlowingWaterChannel(
    Level& level,
    const FlowingWaterOptions& options)
{
    FlowingWaterResult out{};
    if ( options.sectorChain.empty() || !std::isfinite(options.thrustSpeed)
        || !std::isfinite(options.surfaceScrollSpeed) || options.sectorChain.size() > kMaxFlowingWaterSectors )
    {
        out.error = "Invalid flowing water sector chain or speed.";
        return out;
    }

    std::unordered_set<std::int32_t> seen{};
    for ( const std::int32_t secIdx : options.sectorChain )
    {
        if ( secIdx < 0 || static_cast<std::size_t>(secIdx) >= level.sectors.size()
            || !seen.insert(secIdx).second )
        {
            out.error = "Sector chain contains invalid or duplicate sector indices.";
            return out;
        }
    }
    if ( options.floodgateDoorThing.has_value() )
    {
        const std::int32_t doorIdx = *options.floodgateDoorThing;
        if ( doorIdx < 0 || static_cast<std::size_t>(doorIdx) >= level.things.size() )
        {
            out.error = "Floodgate door Thing index is out of range.";
            return out;
        }
    }

    Level candidate = level;
    UnderwaterSettings uw{};
    uw.tint = options.tint;
    uw.configureWaterSurfaces = true;
    uw.waterSurfaceMaterial = options.waterMaterial;
    const UnderwaterResult uwRes = levelMakeUnderwaterSectors(candidate, options.sectorChain, uw);

    // Compute sector centers and per-sector tangent flow directions along the ordered chain
    std::vector<TVector> centers{};
    centers.reserve(options.sectorChain.size());
    for ( const std::int32_t secIdx : options.sectorChain )
    {
        centers.push_back(sectorCalcCenter(candidate.sectors[static_cast<std::size_t>(secIdx)]));
    }

    TVector meanDir{ 1.0, 0.0, 0.0 };
    if ( centers.size() >= 2 )
    {
        TVector d = centers.back().Sub(centers.front());
        const double len = d.Length();
        if ( len > 1e-6 )
        {
            meanDir = { d.x / len, d.y / len, d.z / len };
        }
    }

    struct WaterSurfaceFlow
    {
        std::int32_t globalSurface{};
        TVector direction{};
    };
    std::vector<TVector> sectorDirs{};
    sectorDirs.reserve(options.sectorChain.size());
    std::vector<WaterSurfaceFlow> waterSurfaceFlows{};
    for ( std::size_t i = 0; i < options.sectorChain.size(); ++i )
    {
        const std::int32_t secIdx = options.sectorChain[i];
        TVector dir = meanDir;
        if ( centers.size() >= 2 )
        {
            const TVector from = (i > 0) ? centers[i - 1] : centers[i];
            const TVector to = (i + 1 < centers.size()) ? centers[i + 1] : centers[i];
            const TVector seg = to.Sub(from);
            const double len = seg.Length();
            if ( len > 1e-6 )
            {
                dir = { seg.x / len, seg.y / len, seg.z / len };
            }
        }
        sectorDirs.push_back(dir);
        Sector& sec = candidate.sectors[static_cast<std::size_t>(secIdx)];
        sec.thrust = dir.Scaled(options.thrustSpeed);
        if ( candidate.kind == ProjectType::IJIM )
        {
            sec.flags |= SECF_IJIM_UseThrust;
        }
        for ( std::size_t f = 0; f < sec.surfaces.size(); ++f )
        {
            const Surface& surf = sec.surfaces[f];
            if ( surf.adjoin && !seen.contains(surf.adjoin->sector) )
            {
                const std::int32_t g = candidate.getGlobalSurfaceNumber(secIdx, static_cast<std::int32_t>(f));
                if ( g >= 0 && waterSurfaceFlows.size() < 64 )
                {
                    waterSurfaceFlows.push_back({ g, dir });
                }
            }
        }
    }

    out.sectorsConfigured = std::max(uwRes.sectors, options.sectorChain.size());
    out.waterSurfacesConfigured = std::max(uwRes.boundarySurfaces, waterSurfaceFlows.size());
    out.sectorFlowDirections = sectorDirs;

    // Generate retail-valid SectorThrust + SlideWall COG with per-sector tangent flow vectors
    std::ostringstream cogSrc;
    cogSrc << "# Generated by RED Flowing Water Channel builder\n";
    cogSrc << "symbols\n";
    cogSrc << "message startup\n";
    if ( options.floodgateDoorThing.has_value() )
    {
        cogSrc << "message arrived\n";
        cogSrc << "thing floodgate linkid=1\n";
    }
    for ( std::size_t i = 0; i < options.sectorChain.size(); ++i )
    {
        cogSrc << "sector flowsec_" << i << " nolink\n";
    }
    for ( std::size_t i = 0; i < waterSurfaceFlows.size(); ++i )
    {
        cogSrc << "surface watersurf_" << i << " nolink\n";
    }
    cogSrc << std::fixed << std::setprecision(4);
    cogSrc << "flex thrustspeed=" << options.thrustSpeed << "\n";
    cogSrc << "flex scrollspeed=" << options.surfaceScrollSpeed << "\n";
    cogSrc << "vector flowdir local\n";
    cogSrc << "end\n";
    cogSrc << "code\n";
    cogSrc << "startup:\n";
    if ( !options.floodgateDoorThing.has_value() )
    {
        cogSrc << "   call apply_flow;\n";
    }
    else
    {
        cogSrc << "   if (GetCurFrame(floodgate) > 0) call apply_flow;\n";
    }
    cogSrc << "   return;\n";
    if ( options.floodgateDoorThing.has_value() )
    {
        cogSrc << "arrived:\n";
        cogSrc << "   if (GetSenderId() != 1) return;\n";
        cogSrc << "   if (GetCurFrame(floodgate) > 0) call apply_flow;\n";
        cogSrc << "   else call stop_flow;\n";
        cogSrc << "   return;\n";
    }
    cogSrc << "apply_flow:\n";
    for ( std::size_t i = 0; i < options.sectorChain.size(); ++i )
    {
        const TVector& d = sectorDirs[i];
        cogSrc << "   flowdir = '" << d.x << " " << d.y << " " << d.z << "';\n";
        cogSrc << "   SectorThrust(flowsec_" << i << ", flowdir, thrustspeed);\n";
    }
    for ( std::size_t i = 0; i < waterSurfaceFlows.size(); ++i )
    {
        const TVector& d = waterSurfaceFlows[i].direction;
        cogSrc << "   flowdir = '" << d.x << " " << d.y << " " << d.z << "';\n";
        cogSrc << "   SlideWall(watersurf_" << i << ", flowdir, scrollspeed);\n";
    }
    cogSrc << "   return;\n";
    if ( options.floodgateDoorThing.has_value() )
    {
        cogSrc << "stop_flow:\n";
        for ( std::size_t i = 0; i < options.sectorChain.size(); ++i )
        {
            const TVector& d = sectorDirs[i];
            cogSrc << "   flowdir = '" << d.x << " " << d.y << " " << d.z << "';\n";
            cogSrc << "   SectorThrust(flowsec_" << i << ", flowdir, 0.0);\n";
        }
        for ( std::size_t i = 0; i < waterSurfaceFlows.size(); ++i )
        {
            const TVector& d = waterSurfaceFlows[i].direction;
            cogSrc << "   flowdir = '" << d.x << " " << d.y << " " << d.z << "';\n";
            cogSrc << "   SlideWall(watersurf_" << i << ", flowdir, 0.0);\n";
        }
        cogSrc << "   return;\n";
    }
    cogSrc << "end\n";

    const std::string scriptText = cogSrc.str();
    const std::string sha = sed::update::sha256Hex(scriptText);
    const std::string scriptName = "red_wf_" + sha.substr(0, 12) + ".cog";

    const assets::CogPreflightTarget target =
        candidate.kind == ProjectType::MOTS ? assets::CogPreflightTarget::mots : assets::CogPreflightTarget::jk;
    if ( candidate.kind == ProjectType::JKDF2 || candidate.kind == ProjectType::MOTS )
    {
        const assets::CogCompileResult compiled = assets::compileCog(scriptName, scriptText, target);
        if ( !compiled.loads || compiled.count(assets::CogDiagnosticSeverity::error) > 0 )
        {
            out.error = "Generated flowing-water COG failed retail compiler check.";
            return out;
        }
    }

    Cog& cog = candidate.newCog();
    cog.name = scriptName;
    if ( options.floodgateDoorThing.has_value() )
    {
        CogValue doorVal{};
        doorVal.name = "floodgate";
        doorVal.cogType = CogType::thing;
        doorVal.type = ValueType::ptr;
        doorVal.intValue = *options.floodgateDoorThing;
        cog.values.push_back(std::move(doorVal));
    }
    for ( std::size_t i = 0; i < options.sectorChain.size(); ++i )
    {
        CogValue secVal{};
        secVal.name = "flowsec_" + std::to_string(i);
        secVal.cogType = CogType::sec;
        secVal.type = ValueType::ptr;
        secVal.intValue = options.sectorChain[i];
        cog.values.push_back(std::move(secVal));
    }
    for ( std::size_t i = 0; i < waterSurfaceFlows.size(); ++i )
    {
        CogValue surfVal{};
        surfVal.name = "watersurf_" + std::to_string(i);
        surfVal.cogType = CogType::surface;
        surfVal.type = ValueType::ptr;
        surfVal.intValue = waterSurfaceFlows[i].globalSurface;
        cog.values.push_back(std::move(surfVal));
    }
    {
        CogValue ts{};
        ts.name = "thrustspeed";
        ts.cogType = CogType::float_;
        ts.type = ValueType::floating;
        ts.floatValue = options.thrustSpeed;
        cog.values.push_back(std::move(ts));
    }
    {
        CogValue ss{};
        ss.name = "scrollspeed";
        ss.cogType = CogType::float_;
        ss.type = ValueType::floating;
        ss.floatValue = options.surfaceScrollSpeed;
        cog.values.push_back(std::move(ss));
    }

    out.placedCogIndex = static_cast<std::int32_t>(candidate.cogs.size() - 1);
    out.generatedScriptName = scriptName;
    out.generatedScriptText = scriptText;
    level = std::move(candidate);
    out.ok = true;
    return out;
}

} // namespace sed::level
