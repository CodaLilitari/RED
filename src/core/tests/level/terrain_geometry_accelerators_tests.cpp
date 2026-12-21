#include "test_common.hpp"

#include "sed/assets/cog_compiler.hpp"
#include "sed/level/build.hpp"
#include "sed/level/cleave.hpp"
#include "sed/level/geometry.hpp"
#include "sed/level/geometry_accelerators.hpp"
#include "sed/level/terrain_water_tools.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

namespace sed::tests
{
namespace
{

using namespace sed::level;

} // namespace

void runTerrainGeometryAcceleratorsTests()
{
    // 1. Optimized heightmap terrain merges 6x6 flat/stepped cells into minimal convex sectors with adjoins
    {
        Level level{};
        TerrainParameters p{};
        p.columns = 6;
        p.rows = 6;
        p.cellSize = 2.0;
        p.headroom = 6.0;
        p.heights.assign(36, 0.0);
        // Left 3x6 = height 0.0, right 3x6 = height 1.0 -> merges from 36 cells down to 2 convex sectors!
        for ( int r = 0; r < 6; ++r )
        {
            for ( int c = 3; c < 6; ++c )
            {
                p.heights[static_cast<std::size_t>(r * 6 + c)] = 1.0;
            }
        }
        const OptimizedTerrainResult res = levelBuildOptimizedHeightmapTerrain(level, p, 1e-4);
        check(res.ok, "terrain-accel: optimized heightmap terrain build succeeded");
        check(res.rawCellCount == 36 && res.mergedSectorCount == 2,
            "terrain-accel: 36 cells merged into 2 convex plateau sectors");
        check(res.adjoinPairs >= 1, "terrain-accel: merged terrain sectors adjoined across step");
        for ( const std::int32_t secIdx : res.createdSectors )
        {
            check(sectorIsConvex(level.sectors[static_cast<std::size_t>(secIdx)]),
                "terrain-accel: optimized terrain sector is convex");
        }
    }

    // 2. Per-sector 3DO terrain tiles share seamless boundary heights + deterministic sculpt strokes
    {
        TerrainParameters p{};
        p.columns = 4;
        p.rows = 4;
        p.cellSize = 2.0;
        p.headroom = 6.0;
        p.heights.assign(16, 0.0);

        const std::size_t raised = terrainSculptHeights(p, 4.0, 4.0, 3.0, 2.0, TerrainSculptOp::Raise);
        check(raised > 0, "terrain-accel: radial raise stroke modified terrain cells");
        const double peakBeforeSmooth = *std::max_element(p.heights.begin(), p.heights.end());
        check(peakBeforeSmooth > 0.5, "terrain-accel: raise stroke elevated center cells");

        (void)terrainSculptHeights(p, 4.0, 4.0, 3.0, 0.5, TerrainSculptOp::Smooth);
        const double peakAfterSmooth = *std::max_element(p.heights.begin(), p.heights.end());
        check(peakAfterSmooth <= peakBeforeSmooth + 1e-9, "terrain-accel: smooth stroke reduced sharp peak");

        const auto tiles = levelBuildPerSectorTerrainModels(p, "ground.mat", 2);
        check(tiles.has_value() && tiles->size() == 4,
            "terrain-accel: 4x4 grid with 2x2 tiles yielded 4 per-sector 3DO terrain tiles");

        // Verify tile (0,0) right boundary world Z matches tile (0,2) left boundary world Z bit-for-bit!
        const auto& tileLeft = (*tiles)[0];
        const auto& tileRight = (*tiles)[1];
        const auto& mLeft = tileLeft.model.meshes[0];
        const auto& mRight = tileRight.model.meshes[0];
        // Each 2x2 tile has 3x3 vertices: right edge of left tile is lc=2 (indices 2, 5, 8); left edge of right tile is lc=0 (indices 0, 3, 6)
        for ( int lr = 0; lr < 3; ++lr )
        {
            const double zLeft = tileLeft.origin.z + mLeft.vertices[static_cast<std::size_t>(lr * 3 + 2)].z;
            const double zRight = tileRight.origin.z + mRight.vertices[static_cast<std::size_t>(lr * 3 + 0)].z;
            check(std::abs(zLeft - zRight) < 1e-9,
                "terrain-accel: adjacent per-sector 3DO terrain tiles share seamless boundary height");
        }
    }

    // 3. Flowing water channel (Milestone 1 continuous flow + Milestone 2 floodgate door-gated COG)
    {
        Level level{};
        level.kind = ProjectType::JKDF2;
        (void)levelCreateSectorPrimitiveBox(level, SectorPrimitive::Cube, { 0, 0, 0 }, { 4, 4, 4 });
        (void)levelCreateSectorPrimitiveBox(level, SectorPrimitive::Cube, { 4, 0, 0 }, { 8, 4, 4 });
        (void)levelCreateSectorPrimitiveBox(level, SectorPrimitive::Cube, { 0, 0, 4 }, { 4, 4, 8 }); // air above
        check(levelConnectSectors(level, 0, 1), "terrain-accel: adjoined water channel sectors");
        check(levelConnectSectors(level, 0, 2), "terrain-accel: adjoined water to air sector");

        FlowingWaterOptions opt1{};
        opt1.sectorChain = { 0, 1 };
        opt1.thrustSpeed = 2.0;
        opt1.surfaceScrollSpeed = 0.75;
        opt1.waterMaterial = "water01.mat";
        const FlowingWaterResult res1 = levelBuildFlowingWaterChannel(level, opt1);
        check(res1.ok && res1.sectorsConfigured == 2 && res1.placedCogIndex == 0,
            "terrain-accel: flowing water channel Milestone 1 configured sectors and placed COG");
        check(level.sectors[0].thrust.x > 1.5, "terrain-accel: water channel thrust points +X along chain");
        const assets::CogCompileResult compiled1 =
            assets::compileCog(res1.generatedScriptName, res1.generatedScriptText, assets::CogPreflightTarget::jk);
        check(compiled1.loads && compiled1.count(assets::CogDiagnosticSeverity::error) == 0,
            "terrain-accel: Milestone 1 flowing water COG compiles cleanly for retail JK");

        // Milestone 2: floodgate-gated flowing water
        Thing& door = level.newThing();
        door.name = "floodgate_door";
        door.sector = 0;
        FlowingWaterOptions opt2 = opt1;
        opt2.floodgateDoorThing = 0;
        const FlowingWaterResult res2 = levelBuildFlowingWaterChannel(level, opt2);
        check(res2.ok && res2.generatedScriptText.find("arrived:") != std::string::npos,
            "terrain-accel: Milestone 2 floodgate-gated flowing water COG generated");
        const assets::CogCompileResult compiled2 =
            assets::compileCog(res2.generatedScriptName, res2.generatedScriptText, assets::CogPreflightTarget::jk);
        check(compiled2.loads && compiled2.count(assets::CogDiagnosticSeverity::error) == 0,
            "terrain-accel: Milestone 2 floodgate flowing water COG compiles cleanly for retail JK");
        check(res2.waterSurfacesConfigured >= 1,
            "terrain-accel: re-running flowing water on already-underwater sectors still reports bound water surfaces");

        // Curved L-shaped 3-sector chain: per-sector tangent flow vectors must differ along the bend
        Level curved{};
        curved.kind = ProjectType::JKDF2;
        (void)levelCreateSectorPrimitiveBox(curved, SectorPrimitive::Cube, { 0, 0, 0 }, { 4, 4, 4 });
        (void)levelCreateSectorPrimitiveBox(curved, SectorPrimitive::Cube, { 4, 0, 0 }, { 8, 4, 4 });
        (void)levelCreateSectorPrimitiveBox(curved, SectorPrimitive::Cube, { 4, 4, 0 }, { 8, 8, 4 });
        (void)levelCreateSectorPrimitiveBox(curved, SectorPrimitive::Cube, { 0, 0, 4 }, { 4, 4, 8 });
        check(levelConnectSectors(curved, 0, 1) && levelConnectSectors(curved, 1, 2) && levelConnectSectors(curved, 0, 3),
            "terrain-accel: adjoined L-shaped water chain");
        FlowingWaterOptions optCurved{};
        optCurved.sectorChain = { 0, 1, 2 };
        optCurved.thrustSpeed = 2.0;
        optCurved.surfaceScrollSpeed = 0.5;
        const FlowingWaterResult resCurved = levelBuildFlowingWaterChannel(curved, optCurved);
        check(resCurved.ok && resCurved.sectorFlowDirections.size() == 3
                && resCurved.sectorFlowDirections[0].x > 0.9 && std::abs(resCurved.sectorFlowDirections[0].y) < 0.1
                && resCurved.sectorFlowDirections[2].y > 0.9 && std::abs(resCurved.sectorFlowDirections[2].x) < 0.1
                && resCurved.generatedScriptText.find("'1.0000 0.0000 0.0000'") != std::string::npos
                && resCurved.generatedScriptText.find("'0.0000 1.0000 0.0000'") != std::string::npos,
            "terrain-accel: curved flowing water emits distinct per-sector tangent flow vectors in sectors and COG");
    }

    // 3b. Selection order and sector numbering need not follow the physical channel.
    {
        Level level{};
        level.kind = ProjectType::JKDF2;
        (void)levelCreateSectorPrimitiveBox(level, SectorPrimitive::Cube, { 0, 0, 0 }, { 4, 4, 4 });
        (void)levelCreateSectorPrimitiveBox(level, SectorPrimitive::Cube, { 8, 0, 0 }, { 12, 4, 4 });
        (void)levelCreateSectorPrimitiveBox(level, SectorPrimitive::Cube, { 4, 0, 0 }, { 8, 4, 4 });
        (void)levelCreateSectorPrimitiveBox(level, SectorPrimitive::Cube, { 4, 4, 0 }, { 8, 8, 4 });
        (void)levelCreateSectorPrimitiveBox(level, SectorPrimitive::Cube, { 0, 4, 0 }, { 4, 8, 4 });
        check(levelConnectSectors(level, 0, 2) && levelConnectSectors(level, 2, 1)
                && levelConnectSectors(level, 2, 3) && levelConnectSectors(level, 3, 4)
                && levelConnectSectors(level, 4, 0),
            "terrain-accel: joined the 0-2-1 channel and side rooms");

        const auto order = [&](const std::vector<std::int32_t>& selected)
        {
            return levelOrderFlowingWaterChain(level, selected);
        };
        const auto channel = order({ 2, 1, 0 });
        check(channel.ok && channel.sectorChain == std::vector<std::int32_t>{ 0, 2, 1 }
                && order({ 0, 1, 2 }).sectorChain == channel.sectorChain,
            "terrain-accel: follow selected adjoins regardless of sector or selection order");
        check(order({ 4, 0, 1, 2 }).sectorChain == std::vector<std::int32_t>{ 1, 2, 0, 4 },
            "terrain-accel: the lower endpoint starts the chain even if an interior index is smaller");
        check(order({ 2 }).sectorChain == std::vector<std::int32_t>{ 2 },
            "terrain-accel: a single sector remains a valid channel");

        Level flowing = level;
        FlowingWaterOptions options{};
        options.sectorChain = channel.sectorChain;
        const auto flowsAlongX = [&](const double speed)
        {
            return levelBuildFlowingWaterChannel(flowing, options).ok
                && std::abs(flowing.sectors[0].thrust.x - speed) < kGeometryEpsilon
                && std::abs(flowing.sectors[2].thrust.x - speed) < kGeometryEpsilon
                && std::abs(flowing.sectors[1].thrust.x - speed) < kGeometryEpsilon;
        };
        check(flowsAlongX(options.thrustSpeed), "terrain-accel: all three sectors push downstream");
        std::reverse(options.sectorChain.begin(), options.sectorChain.end());
        check(flowsAlongX(-options.thrustSpeed), "terrain-accel: explicit reverse order reverses every thrust");

        const auto rejected = [&](const std::vector<std::int32_t>& selected)
        {
            const auto result = order(selected);
            return !result.ok && result.sectorChain.empty() && !result.error.empty();
        };
        check(rejected({ 0, 1 }), "terrain-accel: an unselected middle sector disconnects the channel");
        check(rejected({ 0, 1, 2, 3 }), "terrain-accel: a fork has no unique flow path");
        check(rejected({ 0, 2, 3, 4 }), "terrain-accel: a loop has no flow endpoints");
        check(rejected({}) && rejected({ 0, 0 }) && rejected({ -1 }) && rejected({ 5 }),
            "terrain-accel: reject empty, duplicate and invalid sector indices");

        const auto& faces = level.sectors[0].surfaces;
        const auto portal = std::find_if(faces.begin(), faces.end(), [](const Surface& face)
        {
            return face.adjoin && face.adjoin->sector == 2;
        });
        check(portal != faces.end(), "terrain-accel: found the first channel portal");
        if ( portal != faces.end() )
        {
            const SurfaceRef from{ 0, static_cast<std::int32_t>(portal - faces.begin()) };
            const auto peer = *portal->adjoin;
            auto& mirror = level.sectors[2].surfaces[static_cast<std::size_t>(peer.surface)].adjoin;
            mirror.reset();
            check(rejected({ 0, 2, 1 }), "terrain-accel: a one-way adjoin cannot connect a channel");
            mirror = SurfaceRef{ 0, from.surface + 1 };
            check(rejected({ 0, 2, 1 }), "terrain-accel: the mirror must return to the exact source face");
            mirror = from;
            check(levelCleaveSurface(level, from, { 0, 1, 0 }, 4.0, 2.0, 0.0)
                    && order({ 0, 1, 2 }).sectorChain == channel.sectorChain,
                "terrain-accel: two portals to the same sector count as one neighbor");
        }
    }

    // 3c. Exercise the chain length limit with just the reciprocal surface references.
    {
        Level level{};
        std::vector<std::int32_t> selected;
        for ( std::int32_t index = 0; index < 65; ++index )
        {
            selected.push_back(index);
            auto& faces = level.newSector().surfaces;
            faces.resize(2);
            if ( index > 0 )
            {
                faces[0].adjoin = SurfaceRef{ index - 1, 1 };
                level.sectors[static_cast<std::size_t>(index - 1)].surfaces[1].adjoin = SurfaceRef{ index, 0 };
            }
        }
        check(!levelOrderFlowingWaterChain(level, selected).ok, "terrain-accel: reject more than 64 sectors");
        selected.pop_back();
        check(levelOrderFlowingWaterChain(level, selected).sectorChain == selected,
            "terrain-accel: accept the full 64-sector channel");
        selected.erase(selected.begin() + 30);
        const auto split = levelOrderFlowingWaterChain(level, selected);
        check(!split.ok && split.sectorChain.empty() && !split.error.empty(),
            "terrain-accel: two separate paths cannot produce a partial channel");
    }

    // 4. Three-point sector cleave (valid diagonal plane cleaves; collinear triple refuses cleanly)
    {
        Level level{};
        (void)levelCreateSectorPrimitiveBox(level, SectorPrimitive::Cube, { 0, 0, 0 }, { 4, 4, 4 });
        const std::size_t beforeCount = level.sectors.size();

        // Find diagonal corners (0,0,0), (4,4,0), (0,0,4)
        auto findVert = [&](const double x, const double y, const double z) -> std::int32_t
        {
            const auto& vs = level.sectors[0].vertices;
            for ( std::size_t i = 0; i < vs.size(); ++i )
            {
                if ( std::abs(vs[i].x - x) < 1e-4 && std::abs(vs[i].y - y) < 1e-4 && std::abs(vs[i].z - z) < 1e-4 )
                {
                    return static_cast<std::int32_t>(i);
                }
            }
            return -1;
        };
        const std::int32_t v000 = findVert(0, 0, 0);
        const std::int32_t v440 = findVert(4, 4, 0);
        const std::int32_t v004 = findVert(0, 0, 4);
        check(v000 >= 0 && v440 >= 0 && v004 >= 0, "terrain-accel: located cube vertices for 3-point cleave");

        // Collinear/coincident refusal
        check(!levelCleaveSectorByThreeVertices(level, 0, { 0, v000 }, { 0, v000 }, { 0, v440 }),
            "terrain-accel: collinear/coincident 3-point cleave refused cleanly");
        check(level.sectors.size() == beforeCount, "terrain-accel: level unchanged after refused 3-point cleave");

        // Valid diagonal cleave splits cube into 2 convex triangular prisms
        check(levelCleaveSectorByThreeVertices(level, 0, { 0, v000 }, { 0, v440 }, { 0, v004 }),
            "terrain-accel: diagonal 3-point cleave succeeded");
        check(level.sectors.size() == 2 && sectorIsConvex(level.sectors[0]) && sectorIsConvex(level.sectors[1]),
            "terrain-accel: 3-point cleave produced two convex sectors");
    }

    // 5. Directional slanted & tapered extrusion (outward succeeds + adjoins; inward refuses)
    {
        Level level{};
        (void)levelCreateSectorPrimitiveBox(level, SectorPrimitive::Cube, { 0, 0, 0 }, { 4, 4, 4 });
        // Find the +X wall (inward normal is (-1, 0, 0))
        std::int32_t plusXFace = -1;
        for ( std::size_t f = 0; f < level.sectors[0].surfaces.size(); ++f )
        {
            if ( level.sectors[0].surfaces[f].normal.x < -0.9 )
            {
                plusXFace = static_cast<std::int32_t>(f);
                break;
            }
        }
        check(plusXFace >= 0, "terrain-accel: found +X wall for directional extrusion");

        // Inward offset (-2, 0, 0) must be refused
        check(!levelExtrudeSurfaceDirectional(level, { 0, plusXFace }, { -2.0, 0.0, 0.0 }, 1.0).has_value(),
            "terrain-accel: inward directional extrusion refused");

        // Slanted + tapered outward offset (+4, +2, +1), capScale = 0.75
        const auto extIdx = levelExtrudeSurfaceDirectional(level, { 0, plusXFace }, { 4.0, 2.0, 1.0 }, 0.75);
        check(extIdx.has_value() && *extIdx == 1, "terrain-accel: slanted tapered directional extrusion succeeded");
        check(sectorIsConvex(level.sectors[1]), "terrain-accel: extruded slanted sector is convex");
        check(level.sectors[0].surfaces[static_cast<std::size_t>(plusXFace)].adjoin.has_value(),
            "terrain-accel: directional extrusion adjoined source surface");
    }

    // 6. Deterministic seeded Thing scatter brush (slope, spacing, wall clearance, repeatability)
    {
        Level levelA{};
        (void)levelCreateSectorPrimitiveBox(levelA, SectorPrimitive::Cube, { 0, 0, 0 }, { 10, 10, 4 });
        std::vector<SurfaceRef> allFaces{};
        for ( std::size_t f = 0; f < levelA.sectors[0].surfaces.size(); ++f )
        {
            allFaces.push_back(SurfaceRef{ 0, static_cast<std::int32_t>(f) });
        }
        Level levelB = levelA;

        ThingScatterOptions opts{};
        opts.targetSurfaces = allFaces;
        opts.templates = { "crate01", "barrel01" };
        opts.seed = 1337ull;
        opts.count = 8;
        opts.minSpacing = 1.5;
        opts.maxSlopeDegrees = 25.0; // rejects walls and ceiling, keeps only floor
        opts.wallClearance = 0.5;

        const ThingScatterResult rA = levelScatterThings(levelA, opts);
        const ThingScatterResult rB = levelScatterThings(levelB, opts);
        check(rA.ok && rB.ok && rA.placedThings.size() == 8 && rB.placedThings.size() == 8,
            "terrain-accel: scatter placed 8 Things on floor");
        check(rA.rejectedSlope >= 5, "terrain-accel: scatter rejected walls and ceiling by slope");

        // Same seed produces bit-identical coordinates & spacing >= minSpacing & clearance >= wallClearance
        for ( std::size_t i = 0; i < rA.placedThings.size(); ++i )
        {
            const Thing& ta = levelA.things[static_cast<std::size_t>(rA.placedThings[i])];
            const Thing& tb = levelB.things[static_cast<std::size_t>(rB.placedThings[i])];
            check(ta.x == tb.x && ta.y == tb.y && ta.z == tb.z && ta.templateName == tb.templateName,
                "terrain-accel: scatter is deterministic for identical seed");
            check(ta.x >= 0.5 - 1e-6 && ta.x <= 9.5 + 1e-6 && ta.y >= 0.5 - 1e-6 && ta.y <= 9.5 + 1e-6,
                "terrain-accel: scatter respected wallClearance");
            for ( std::size_t j = i + 1; j < rA.placedThings.size(); ++j )
            {
                const Thing& tj = levelA.things[static_cast<std::size_t>(rA.placedThings[j])];
                const double dist = std::hypot(ta.x - tj.x, ta.y - tj.y);
                check(dist >= 1.5 - 1e-6, "terrain-accel: scatter respected minSpacing");
            }
        }
    }

    // 6b. A floor cut into strips: the seams between the strips are not walls, the room's real
    //     walls still are, and a narrow strip along a wall does not let a Thing stand against it.
    {
        Level level{};
        (void)levelCreateSectorPrimitiveBox(level, SectorPrimitive::Cube, { 0, 0, 0 }, { 10, 10, 4 });
        const auto floorFaces = [&level]()
        {
            std::vector<SurfaceRef> faces{};
            const Sector& sector = level.sectors[0];
            for ( std::size_t f = 0; f < sector.surfaces.size(); ++f )
            {
                if ( sector.surfaces[f].normal.z > 0.999 )
                {
                    faces.push_back(SurfaceRef{ 0, static_cast<std::int32_t>(f) });
                }
            }
            return faces;
        };
        // Strips 0.2 wide: under the old rule no point of a strip is 0.5 from that strip's own edges.
        bool cut = true;
        for ( int strip = 1; strip < 50 && cut; ++strip )
        {
            cut = false;
            for ( const SurfaceRef face : floorFaces() )
            {
                cut = levelCleaveSurface(level, face, { 1.0, 0.0, 0.0 }, 0.2 * strip, 0.0, 0.0) || cut;
            }
        }
        const std::vector<SurfaceRef> strips = floorFaces();
        check(strips.size() == 50, "terrain-accel: the floor is cut into fifty strips");

        ThingScatterOptions opts{};
        opts.targetSurfaces = strips;
        opts.templates = { "crate01" };
        opts.seed = 99ull;
        opts.count = 12;
        opts.minSpacing = 1.0;
        opts.wallClearance = 0.5;
        const ThingScatterResult result = levelScatterThings(level, opts);
        check(result.ok && result.placedThings.size() == 12,
            "terrain-accel: scatter places the whole count on a floor made of strips");
        check(result.rejectedClearance > 0, "terrain-accel: scatter still refuses points near the room's walls");
        for ( const std::int32_t index : result.placedThings )
        {
            const Thing& thing = level.things[static_cast<std::size_t>(index)];
            check(thing.x >= 0.5 - 1e-6 && thing.x <= 9.5 + 1e-6 && thing.y >= 0.5 - 1e-6 && thing.y <= 9.5 + 1e-6,
                "terrain-accel: scatter on strips keeps wallClearance from the room's walls");
        }
    }
}

} // namespace sed::tests
