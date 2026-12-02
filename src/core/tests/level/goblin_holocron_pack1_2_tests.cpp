#include "sed/assets/3do.hpp"
#include "sed/assets/model_parsec_lint.hpp"
#include "sed/level.hpp"
#include "sed/level/build.hpp"
#include "sed/level/cleave.hpp"
#include "sed/level/geometry.hpp"
#include "sed/level/grid_alignment.hpp"
#include "sed/level/sector_carve_tools.hpp"
#include "sed/level/surface_material_edit.hpp"
#include "sed/level/surface_validation.hpp"
#include "sed/level/transform.hpp"
#include "sed/level/uv_edge_align.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <numbers>
#include <span>
#include <string>
#include <vector>

namespace
{

int gFailures = 0;

void check(const bool cond, const char* label)
{
    if ( !cond )
    {
        std::cerr << "FAIL: " << label << "\n";
        ++gFailures;
    }
}

bool near(const double a, const double b, const double eps = 1e-4) noexcept
{
    return std::abs(a - b) <= eps;
}

bool vecNear(const sed::TVector& a, const sed::TVector& b, const double eps = 1e-4) noexcept
{
    return near(a.x, b.x, eps) && near(a.y, b.y, eps) && near(a.z, b.z, eps);
}

sed::Sector makeRegularPrismSector(
    const int sides,
    const double radius,
    const double z0,
    const double z1,
    const std::string& mat = "wall.mat")
{
    sed::Sector sec{};
    sec.colormap = "dflt.cmp";
    sec.ambient = { 0.4f, 0.4f, 0.4f, 1.0f };

    // Bottom ring [0..sides-1], Top ring [sides..2*sides-1].
    for ( int i = 0; i < sides; ++i )
    {
        const double ang = (2.0 * std::numbers::pi * static_cast<double>(i)) / static_cast<double>(sides);
        sec.vertices.push_back(sed::Vertex{ radius * std::cos(ang), radius * std::sin(ang), z0, 0 });
    }
    for ( int i = 0; i < sides; ++i )
    {
        const double ang = (2.0 * std::numbers::pi * static_cast<double>(i)) / static_cast<double>(sides);
        sec.vertices.push_back(sed::Vertex{ radius * std::cos(ang), radius * std::sin(ang), z1, 0 });
    }

    auto makeFace = [&](std::vector<std::int32_t> verts, const sed::TVector& desiredNormal)
    {
        sed::Surface sf{};
        sf.material = mat;
        sf.nMat = 0;
        sf.geo = 4;
        sf.light = 3;
        sf.tex = 1;
        sf.surfaceFlags = sed::SF_Collision;
        sf.nAdj = -1;
        sf.vertices = std::move(verts);
        sed::TVector n = sed::level::surfaceCalcNormalNewell(sec, sf);
        if ( n.dot(desiredNormal) < 0.0 )
        {
            std::reverse(sf.vertices.begin(), sf.vertices.end());
            n = sed::level::surfaceCalcNormalNewell(sec, sf);
        }
        (void)n.normalize();
        sf.normal = n;
        sf.texVertices.resize(sf.vertices.size());
        for ( std::size_t k = 0; k < sf.vertices.size(); ++k )
        {
            sf.texVertices[k].u = static_cast<float>(k * 8.0);
            sf.texVertices[k].v = static_cast<float>(k * 4.0);
            sf.texVertices[k].color = { 0.25f + 0.01f * static_cast<float>(k % 10), 0.5f, 0.75f, 1.0f };
        }
        sec.surfaces.push_back(std::move(sf));
    };

    // Floor (normal +Z)
    std::vector<std::int32_t> bottomVerts{};
    for ( int i = 0; i < sides; ++i ) bottomVerts.push_back(i);
    makeFace(std::move(bottomVerts), { 0.0, 0.0, 1.0 });

    // Ceiling (normal -Z)
    std::vector<std::int32_t> topVerts{};
    for ( int i = 0; i < sides; ++i ) topVerts.push_back(sides + i);
    makeFace(std::move(topVerts), { 0.0, 0.0, -1.0 });

    // Side walls (inward normal toward origin)
    for ( int i = 0; i < sides; ++i )
    {
        const int next = (i + 1) % sides;
        const sed::TVector mid{
            0.5 * (sec.vertices[static_cast<std::size_t>(i)].x + sec.vertices[static_cast<std::size_t>(next)].x),
            0.5 * (sec.vertices[static_cast<std::size_t>(i)].y + sec.vertices[static_cast<std::size_t>(next)].y),
            0.0,
        };
        sed::TVector inward{ -mid.x, -mid.y, 0.0 };
        (void)inward.normalize();
        makeFace({ i, next, sides + next, sides + i }, inward);
    }
    return sec;
}

void testPack1Model3doRadiusReach()
{
    using namespace sed::assets;

    // 1. Articulated multi-node 3DO with parent translation + rotation + child pivot.
    Model3do model{};
    model.version = 2.1;
    model.materials = { "metal.mat" };
    model.radius = 1.0; // Undersized!
    model.authoredModelRadius = 1.0;
    model.hierarchyTransformsApplied = false;

    Model3doMesh mesh{};
    mesh.name = "arm_tip";
    mesh.radius = 0.5;
    mesh.vertices = {
        { 0.0, 0.0, 0.0 },
        { 1.0, 0.0, 0.0 },
        { 0.0, 0.5, 0.0 },
    };
    Model3doFace face{};
    face.material = 0;
    face.vertices = { 0, 1, 2 };
    mesh.faces.push_back(face);
    model.meshes.push_back(mesh);

    Model3doNode root{};
    root.id = 0;
    root.name = "root";
    root.mesh = -1;
    root.parent = -1;
    root.position = { 0.0, 0.0, 2.0 };
    root.rotation = { 0.0, 90.0, 0.0 };

    Model3doNode child{};
    child.id = 1;
    child.name = "tip";
    child.mesh = 0;
    child.parent = 0;
    child.pivot = { 0.5, 0.0, 0.0 }; // vertex (1,0,0) + pivot(0.5,0,0) = 1.5 in XY, + root z=2.0 -> reach = sqrt(1.5^2 + 2^2) = 2.5!
    model.nodes = { root, child };

    const double reach = computeModel3doVertexReach(model, 0);
    check(near(reach, 2.5, 1e-5), "pack1.1: articulated 3DO reach accounts for pivot, rotation, and parent offset");

    const ModelParsecReport before = auditModel3doParsec(model);
    const bool hasRadiusIssue = std::any_of(before.issues.begin(), before.issues.end(),
        [](const ModelParsecIssue& iss) { return iss.code == "radius_smaller_than_vertex_reach"; });
    check(hasRadiusIssue, "pack1.1: auditModel3doParsec emits radius_smaller_than_vertex_reach");

    const bool repaired = repairModel3doBoundingRadius(model, 1e-4);
    check(repaired, "pack1.1: repairModel3doBoundingRadius reports repair applied");
    check(model.radius >= 2.5 + 1e-4 - 1e-7, "pack1.1: model.radius enlarged to reach + margin");
    check(model.authoredModelRadius.has_value() && *model.authoredModelRadius >= 2.5 + 1e-4 - 1e-7,
        "pack1.1: authoredModelRadius updated on repair");

    const ModelParsecReport after = auditModel3doParsec(model);
    const bool stillHasRadiusIssue = std::any_of(after.issues.begin(), after.issues.end(),
        [](const ModelParsecIssue& iss) { return iss.code == "radius_smaller_than_vertex_reach"; });
    check(!stillHasRadiusIssue, "pack1.1: repaired 3DO clears radius_smaller_than_vertex_reach");

    // 2. Loaded .3do bytes round-trip with undersized header RADIUS.
    const std::string text3do =
        "SECTION: HEADER\n"
        "3DO 2.1\n"
        "SECTION: MODELRESOURCE\n"
        "MATERIALS 1\n"
        "0: metal.mat\n"
        "SECTION: GEOMETRYDEF\n"
        "RADIUS 0.500000\n"
        "INSERT OFFSET 0.0 0.0 0.0\n"
        "GEOSETS 1\n"
        "GEOSET 0\n"
        "MESHES 1\n"
        "MESH 0\n"
        "NAME blade\n"
        "RADIUS 0.500000\n"
        "GEOMETRYMODE 4\n"
        "LIGHTINGMODE 3\n"
        "TEXTUREMODE 1\n"
        "VERTICES 3\n"
        "0: 0.0 0.0 0.0 1.0\n"
        "1: 1.0 0.0 0.0 1.0\n"
        "2: 0.0 1.0 0.0 1.0\n"
        "TEXTURE VERTICES 3\n"
        "0: 0.0 0.0\n"
        "1: 1.0 0.0\n"
        "2: 0.0 1.0\n"
        "VERTEX NORMALS\n"
        "0: 0.0 0.0 1.0\n"
        "1: 0.0 0.0 1.0\n"
        "2: 0.0 0.0 1.0\n"
        "FACES 1\n"
        "0: 0 0x0 4 3 1 0.0 3 0, 0 1, 1 2, 2\n"
        "FACE NORMALS\n"
        "0: 0.0 0.0 1.0\n"
        "SECTION: HIERARCHYDEF\n"
        "HIERARCHY NODES 1\n"
        "0: 0x0 0x1 0 -1 -1 -1 0 0.0 0.0 2.0 0.0 0.0 0.0 0.0 0.0 0.0 blade\n";
    const auto loaded = loadFrom3DO(std::as_bytes(std::span<const char>(text3do.data(), text3do.size())));
    const double loadedReach = computeModel3doVertexReach(loaded, 0);
    check(near(loadedReach, std::sqrt(5.0), 1e-4), "pack1.1: loaded 3DO reach matches transformed hierarchy vertex");
    const auto loadedReport = auditModel3doParsec(loaded);
    check(std::any_of(loadedReport.issues.begin(), loadedReport.issues.end(),
              [](const ModelParsecIssue& iss) { return iss.code == "radius_smaller_than_vertex_reach"; }),
        "pack1.1: loaded 3DO catches undersized authored header RADIUS");

    // 3. Negative: cyclic hierarchy nodes terminate safely.
    Model3do cyclic = model;
    cyclic.hierarchyTransformsApplied = false;
    cyclic.nodes[0].parent = 1;
    cyclic.nodes[1].parent = 0;
    const double cyclicReach = computeModel3doVertexReach(cyclic, 0);
    check(std::isfinite(cyclicReach) && cyclicReach > 0.0, "pack1.1: cyclic hierarchy terminates safely");
}

void testPack1OversizedFaceSplitAndRetailGuards()
{
    using namespace sed;
    using namespace sed::level;

    // 1. Two stacked 28-sided prisms adjoined along their shared 28-corner horizontal portal!
    Level level{};
    level.kind = ProjectType::JKDF2;
    level.materials = { "wall.mat", "grate.mat", "stone.mat" };
    level.sectors.push_back(makeRegularPrismSector(28, 4.0, 0.0, 4.0));
    level.sectors.push_back(makeRegularPrismSector(28, 4.0, 4.0, 8.0));
    level.sectors[0].surfaces[0].logicalId = 0x11112222ULL;
    level.sectors[0].surfaces[1].logicalId = 0xCAFEBABEULL;
    level.sectors[1].surfaces[0].logicalId = 0xDEADBEEFULL;

    const bool joined = levelMakeAdjoin(level, SurfaceRef{ 0, 1 }, true);
    check(joined, "pack1.2: 28-corner portal between stacked rooms adjoins cleanly");

    const auto issuesBefore = levelValidateSurfaceRetailLimits(level);
    std::size_t oversizedCount = 0;
    for ( const auto& iss : issuesBefore )
    {
        if ( iss.code == "surface_exceeds_max_vertices" )
        {
            check(iss.severity == SurfaceValidationSeverity::Error, "pack1.2: >24 vertices reported as Error");
            check(iss.vertexCount == 28 && iss.maxVertices == 24, "pack1.2: reports exact vertex count and 24 limit");
            ++oversizedCount;
        }
    }
    check(oversizedCount == 4, "pack1.2: all four 28-corner faces (2 caps + 2 portal halves) flagged");

    const auto splitRes = levelSplitOversizedFaces(level, kMaxRetailSurfaceVertices);
    check(splitRes.facesSplit >= 3 && splitRes.polygonsCreated >= 4,
        "pack1.2: levelSplitOversizedFaces splits oversized solid and adjoined faces");
    check(splitRes.adjoinsRebound >= 2, "pack1.2: split portal adjoins are reciprocally rebound");

    const auto issuesAfter = levelValidateSurfaceRetailLimits(level);
    const bool anyOversizedAfter = std::any_of(issuesAfter.begin(), issuesAfter.end(),
        [](const SurfaceValidationIssue& iss) { return iss.code == "surface_exceeds_max_vertices"; });
    check(!anyOversizedAfter, "pack1.2: zero >24-vertex faces remain after auto-split");

    // Verify every face has <=24 vertices, logicalId preserved, and every adjoin is reciprocal & matching.
    std::size_t preservedLogicalCount = 0;
    std::size_t validAdjoinPairs = 0;
    for ( std::size_t si = 0; si < level.sectors.size(); ++si )
    {
        const Sector& sec = level.sectors[si];
        for ( std::size_t fi = 0; fi < sec.surfaces.size(); ++fi )
        {
            const Surface& sf = sec.surfaces[fi];
            check(sf.vertices.size() >= 3 && sf.vertices.size() <= kMaxRetailSurfaceVertices,
                "pack1.2: every split polygon has 3..24 vertices");
            check(sf.texVertices.size() == sf.vertices.size(),
                "pack1.2: texVertices count preserved across split");
            if ( sf.logicalId == 0xCAFEBABEULL ) ++preservedLogicalCount;
            if ( sf.adjoin.has_value() )
            {
                const SurfaceRef mRef = *sf.adjoin;
                const Sector& otherSec = level.sectors[static_cast<std::size_t>(mRef.sector)];
                const Surface& otherSurf = otherSec.surfaces[static_cast<std::size_t>(mRef.surface)];
                check(otherSurf.adjoin.has_value()
                        && otherSurf.adjoin->sector == static_cast<std::int32_t>(si)
                        && otherSurf.adjoin->surface == static_cast<std::int32_t>(fi),
                    "pack1.2: split portal adjoin back-link is exact");
                check(surfaceBoundariesMatchForDiagnostics(sec, sf, otherSec, otherSurf),
                    "pack1.2: split portal boundaries match geometrically");
                ++validAdjoinPairs;
            }
        }
    }
    check(preservedLogicalCount >= 2, "pack1.2: logicalId inherited by all split halves");
    check(validAdjoinPairs >= 4, "pack1.2: both split portal halves on both sides remain adjoined");

    // Negative test: maxCorners < 3 is a safe no-op.
    const auto noopSplit = levelSplitOversizedFaces(level, 2);
    check(noopSplit.facesSplit == 0, "pack1.2: maxCorners < 3 safely refused as no-op");

    // 2. Opaque adjoin wall validator + deterministic repair + texture-drop guard + runtime-only flags.
    Level adjoinLvl{};
    adjoinLvl.kind = ProjectType::JKDF2;
    adjoinLvl.materials = { "wall.mat", "grate.mat", "stone.mat" };
    (void)levelCreateSectorPrimitiveBox(adjoinLvl, SectorPrimitive::Cube, { 0, 0, 0 }, { 4, 4, 4 });
    (void)levelCreateSectorPrimitiveBox(adjoinLvl, SectorPrimitive::Cube, { 4, 0, 0 }, { 8, 4, 4 });
    check(levelAdjoinSectors(adjoinLvl, 0, 1, true), "pack1.3: two rooms adjoined cleanly");

    std::int32_t portal0 = -1;
    std::int32_t portal1 = -1;
    for ( std::size_t i = 0; i < adjoinLvl.sectors[0].surfaces.size(); ++i )
    {
        if ( adjoinLvl.sectors[0].surfaces[i].adjoin.has_value() )
        {
            portal0 = static_cast<std::int32_t>(i);
            portal1 = adjoinLvl.sectors[0].surfaces[i].adjoin->surface;
            break;
        }
    }
    check(portal0 >= 0 && portal1 >= 0, "pack1.3: located adjoined portal surfaces");

    // Texture-drop adjoin guard: applying material onto hidden adjoin (geo=0) must NOT flip geo to 4!
    SurfaceMaterialEdit dropEdit{ 0, portal0, 2, false, 4 };
    check(dropEdit.apply(adjoinLvl), "pack1.3: material slot updates on adjoin");
    check(adjoinLvl.sectors[0].surfaces[static_cast<std::size_t>(portal0)].geo == 0,
        "pack1.3: texture drop on geo=0 adjoin refuses silent flip to geo=4");

    // Explicit allowDrawAdjoin=true permits setting geo=4.
    SurfaceMaterialEdit explicitDraw{ 0, portal0, 2, true, 4 };
    check(explicitDraw.apply(adjoinLvl), "pack1.3: explicit allowDrawAdjoin allows geo=4");
    check(adjoinLvl.sectors[0].surfaces[static_cast<std::size_t>(portal0)].geo == 4,
        "pack1.3: portal0 now opaque-drawn (geo=4)");

    // Make portal1 a valid translucent grate (geo=4 + FF_Transluent).
    adjoinLvl.sectors[1].surfaces[static_cast<std::size_t>(portal1)].geo = 4;
    adjoinLvl.sectors[1].surfaces[static_cast<std::size_t>(portal1)].faceFlags |= FF_Transluent;
    adjoinLvl.sectors[1].surfaces[static_cast<std::size_t>(portal1)].material = "grate.mat";

    // Author runtime-only flags 0x800 and 0x8000 on two solid walls.
    adjoinLvl.sectors[0].surfaces[0].surfaceFlags |= kSurfaceRuntimeScrollingFlag;
    adjoinLvl.sectors[1].surfaces[0].surfaceFlags |= kSurfaceRuntimeDirtyFlag;

    const auto guardIssues = levelValidateSurfaceRetailLimits(adjoinLvl);
    std::size_t opaqueCount = 0;
    std::size_t runtimeFlagCount = 0;
    for ( const auto& iss : guardIssues )
    {
        if ( iss.code == "adjoin_drawn_as_opaque_wall" )
        {
            check(iss.surface.sector == 0 && iss.surface.surface == portal0,
                "pack1.3: only opaque portal0 flagged (translucent grate portal1 clean)");
            ++opaqueCount;
        }
        if ( iss.code == "surface_runtime_only_flags" )
        {
            ++runtimeFlagCount;
        }
    }
    check(opaqueCount == 1, "pack1.3: opaque adjoin wall detected");
    check(runtimeFlagCount == 2, "pack1.3: both 0x800 and 0x8000 runtime-only surface flags detected");

    // Repair opaque adjoins: portal0 -> geo=0, portal1 translucent grate untouched!
    const auto repRes = levelRepairOpaqueAdjoins(adjoinLvl);
    check(repRes.surfacesRepaired == 1 && repRes.translucentSkipped == 1,
        "pack1.3: repair restores opaque portal0 to geo=0 while preserving translucent grate");
    check(adjoinLvl.sectors[0].surfaces[static_cast<std::size_t>(portal0)].geo == 0,
        "pack1.3: repaired portal0 has geo=0");
    check((adjoinLvl.sectors[0].surfaces[static_cast<std::size_t>(portal0)].adjoinFlags & SAF_Visible) != 0,
        "pack1.3: repaired portal0 carries SAF_Visible");
    check(adjoinLvl.sectors[1].surfaces[static_cast<std::size_t>(portal1)].geo == 4,
        "pack1.3: translucent grate portal1 kept geo=4");

    // 3. Collinear T-junction tolerance (0.0002 JKU JED 4-decimal rounding).
    Sector sA{};
    sA.vertices = { { 0, 0, 0 }, { 3, 1, 0 }, { 3, 1, 2 }, { 0, 0, 2 } };
    Surface fA{};
    fA.vertices = { 0, 1, 2, 3 };
    fA.normal = surfaceCalcNormalNewell(sA, fA);
    (void)fA.normal.normalize();
    sA.surfaces.push_back(fA);

    Sector sB{};
    // Opposing face with JED 4-decimal quantized T-junction vertex (1.0, 0.3333, 0.0) on edge (0,0,0)-(3,1,0).
    // Exact line y at x=1.0 is 0.333333... -> perp distance ~0.0000316 <= 0.0002 JKU.
    sB.vertices = { { 0, 0, 2 }, { 3, 1, 2 }, { 3, 1, 0 }, { 1.0, 0.3333, 0.0 }, { 0, 0, 0 } };
    Surface fB{};
    fB.vertices = { 0, 1, 2, 3, 4 };
    fB.normal = surfaceCalcNormalNewell(sB, fB);
    (void)fB.normal.normalize();
    sB.surfaces.push_back(fB);

    check(surfaceBoundariesMatchForDiagnostics(sA, sA.surfaces[0], sB, sB.surfaces[0]),
        "pack1.3: JED 4-decimal quantized collinear T-junction (<=0.0002 JKU) accepted");

    // Perturb T-junction by 0.002 JKU (real notch > 0.0002) -> must be rejected!
    sB.vertices[3].y += 0.002;
    check(!surfaceBoundariesMatchForDiagnostics(sA, sA.surfaces[0], sB, sB.surfaces[0]),
        "pack1.3: genuine 0.002 JKU non-collinear notch still rejected");
}

void testPack2GridAlignment()
{
    using namespace sed;
    using namespace sed::level;

    // 1. 30-degree angled vertical wall.
    const double rad30 = 30.0 * std::numbers::pi / 180.0;
    const double c30 = std::cos(rad30);
    const double s30 = std::sin(rad30);

    Sector wallSec{};
    wallSec.vertices = {
        { 1.0, 2.0, 0.5 },
        { 1.0 + 4.0 * c30, 2.0 + 4.0 * s30, 0.5 },
        { 1.0 + 4.0 * c30, 2.0 + 4.0 * s30, 3.5 },
        { 1.0, 2.0, 3.5 },
    };
    Surface wall{};
    wall.vertices = { 0, 1, 2, 3 };
    wall.normal = surfaceCalcNormalNewell(wallSec, wall);
    (void)wall.normal.normalize();

    const GridFrameResult wallFrame = computeGridFrameFromWallEdge(wallSec, wall);
    check(wallFrame.valid, "pack2.1: computeGridFrameFromWallEdge succeeds on 30-deg wall");
    check(vecNear(wallFrame.normal, { 0.0, 0.0, 1.0 }, 1e-5), "pack2.1: wall grid stays horizontal (+Z normal)");
    check(near(std::abs(wallFrame.axisA.dot({ c30, s30, 0.0 })), 1.0, 1e-5),
        "pack2.1: wall grid X axis runs parallel to 30-deg wall");

    TVector rA{}, rB{}, rN{};
    check(gridAxesFromEulerDeg(wallFrame.yawDeg, wallFrame.pitchDeg, wallFrame.rollDeg, rA, rB, rN),
        "pack2.1: Euler reconstruction succeeds for wall grid");
    check(vecNear(rA, wallFrame.axisA, 1e-5) && vecNear(rB, wallFrame.axisB, 1e-5) && vecNear(rN, wallFrame.normal, 1e-5),
        "pack2.1: wall grid Euler round-trip matches axes");

    // 2. 35-degree sloped ramp surface plane.
    const double rad35 = 35.0 * std::numbers::pi / 180.0;
    Sector rampSec{};
    rampSec.vertices = {
        { 0.0, 0.0, 0.0 },
        { 2.0, 0.0, 0.0 },
        { 2.0, 3.0 * std::cos(rad35), 3.0 * std::sin(rad35) },
        { 0.0, 3.0 * std::cos(rad35), 3.0 * std::sin(rad35) },
    };
    Surface ramp{};
    ramp.vertices = { 0, 1, 2, 3 };
    ramp.normal = surfaceCalcNormalNewell(rampSec, ramp);
    (void)ramp.normal.normalize();

    const GridFrameResult surfFrame = computeGridFrameFromSurfacePlane(rampSec, ramp);
    check(surfFrame.valid, "pack2.1: computeGridFrameFromSurfacePlane succeeds on 35-deg ramp");
    check(vecNear(surfFrame.normal, ramp.normal, 1e-5), "pack2.1: surface grid normal matches ramp normal");
    check(near(surfFrame.axisA.dot(surfFrame.normal), 0.0, 1e-6), "pack2.1: surface grid axisA orthogonal to normal");
    check(gridAxesFromEulerDeg(surfFrame.yawDeg, surfFrame.pitchDeg, surfFrame.rollDeg, rA, rB, rN),
        "pack2.1: Euler reconstruction succeeds for sloped surface grid");
    check(vecNear(rA, surfFrame.axisA, 1e-5) && vecNear(rB, surfFrame.axisB, 1e-5) && vecNear(rN, surfFrame.normal, 1e-5),
        "pack2.1: sloped surface grid Euler round-trip matches axes");

    // 3. Vertex pair (sloped 3D beam AND vertical pole!).
    const GridFrameResult edgeFrame = computeGridFrameFromVertexPair({ 1.0, 2.0, 0.0 }, { 3.0, 4.0, 2.0 });
    check(edgeFrame.valid && vecNear(edgeFrame.origin, { 1.0, 2.0, 0.0 }),
        "pack2.1: vertex pair grid anchors origin at first vertex");
    check(gridAxesFromEulerDeg(edgeFrame.yawDeg, edgeFrame.pitchDeg, edgeFrame.rollDeg, rA, rB, rN)
            && vecNear(rA, edgeFrame.axisA, 1e-5) && vecNear(rB, edgeFrame.axisB, 1e-5),
        "pack2.1: sloped vertex pair Euler round-trip exact");

    const GridFrameResult vertFrame = computeGridFrameFromVertexPair({ 0.0, 0.0, 0.0 }, { 0.0, 0.0, 5.0 });
    check(vertFrame.valid && gridAxesFromEulerDeg(vertFrame.yawDeg, vertFrame.pitchDeg, vertFrame.rollDeg, rA, rB, rN)
            && vecNear(rA, vertFrame.axisA, 1e-5) && vecNear(rB, vertFrame.axisB, 1e-5),
        "pack2.1: vertical edge gimbal-pole Euler round-trip exact");

    // 4. Selection origin & world axes reset + negative degenerate cases.
    const std::vector<TVector> pts = { { 0, 0, 0 }, { 2, 4, 6 } };
    const auto origin = computeGridOriginFromSelection(pts);
    check(origin.has_value() && vecNear(*origin, { 1.0, 2.0, 3.0 }), "pack2.1: selection centroid computed cleanly");
    const GridFrameResult world = worldAxesGridFrame();
    check(world.valid && vecNear(world.axisA, { 1, 0, 0 }) && vecNear(world.normal, { 0, 0, 1 }),
        "pack2.1: worldAxesGridFrame returns canonical XY grid");

    check(!computeGridFrameFromVertexPair({ 1, 1, 1 }, { 1, 1, 1 }).valid,
        "pack2.1: coincident vertex pair rejected");
    check(!computeGridOriginFromSelection({}).has_value(), "pack2.1: empty selection origin returns nullopt");
}

void testPack2UvEdgeAlign()
{
    using namespace sed;
    using namespace sed::level;

    // 1. 45-degree sloped ramp: V=0 on bottom edge, 1:1 true 3D scale (no cos(45) squashing), light preserved.
    Level rampLvl{};
    rampLvl.uvCoordinateSpace = UvCoordinateSpace::TexturePixels;
    Sector sec{};
    sec.vertices = {
        { 0.0, 0.0, 0.0 },
        { 2.0, 0.0, 0.0 },
        { 2.0, 2.0, 2.0 },
        { 0.0, 2.0, 2.0 },
    };
    Surface ramp{};
    ramp.vertices = { 0, 1, 2, 3 };
    ramp.normal = surfaceCalcNormalNewell(sec, ramp);
    (void)ramp.normal.normalize();
    ramp.texVertices = {
        { 99.0f, 88.0f, { 0.1f, 0.2f, 0.3f, 1.0f } },
        { 77.0f, 66.0f, { 0.4f, 0.5f, 0.6f, 1.0f } },
        { 55.0f, 44.0f, { 0.7f, 0.8f, 0.9f, 1.0f } },
        { 33.0f, 22.0f, { 0.2f, 0.9f, 0.4f, 1.0f } },
    };
    sec.surfaces.push_back(ramp);
    rampLvl.sectors.push_back(sec);

    const std::vector<SurfaceRef> targets = { SurfaceRef{ 0, 0 } };
    const auto res = levelAlignUvToBottomEdge(rampLvl, targets, 64.0);
    check(res.valid && res.surfacesAligned == 1, "pack2.2: levelAlignUvToBottomEdge aligns sloped ramp");

    const auto& tvs = rampLvl.sectors[0].surfaces[0].texVertices;
    const double expectedSlopeV = 64.0 * std::sqrt(8.0); // true 3D slope length = 2*sqrt(2)
    check(near(tvs[0].u, 0.0, 1e-3) && near(tvs[0].v, 0.0, 1e-3),
        "pack2.2: bottom-edge start corner pinned to (0, 0)");
    check(near(tvs[1].u, 128.0, 1e-3) && near(tvs[1].v, 0.0, 1e-3),
        "pack2.2: bottom-edge end corner has U=128, V=0");
    check(near(tvs[2].u, 128.0, 1e-3) && near(tvs[2].v, expectedSlopeV, 1e-2),
        "pack2.2: top corner gets true 1:1 3D slope distance (no world-axis squashing)");
    check(near(tvs[3].u, 0.0, 1e-3) && near(tvs[3].v, expectedSlopeV, 1e-2),
        "pack2.2: second top corner matches 1:1 3D slope distance");
    check(near(tvs[0].color.r, 0.1, 1e-5) && near(tvs[2].color.g, 0.8, 1e-5) && near(tvs[3].color.b, 0.4, 1e-5),
        "pack2.2: baked per-corner light colors preserved");

    // Verify Normalized UV space with custom 128x64 texture dimensions.
    rampLvl.uvCoordinateSpace = UvCoordinateSpace::Normalized;
    const auto normRes = levelAlignUvToBottomEdge(
        rampLvl, targets, 64.0,
        [](const Surface&) -> std::optional<UvTextureDimensions> { return UvTextureDimensions{ 128.0, 64.0 }; });
    check(normRes.valid && near(rampLvl.sectors[0].surfaces[0].texVertices[1].u, 1.0, 1e-4)
            && near(rampLvl.sectors[0].surfaces[0].texVertices[2].v, std::sqrt(8.0), 1e-3),
        "pack2.2: Normalized UV coordinate space respects texture dimensions");

    // 2. Octagonal pipe: levelAlignUvToEdge seamlessly wraps adjacent facets sharing a longitudinal edge.
    Level pipeLvl{};
    pipeLvl.uvCoordinateSpace = UvCoordinateSpace::TexturePixels;
    pipeLvl.sectors.push_back(makeRegularPrismSector(8, 2.0, 0.0, 4.0));
    // Longitudinal edge between bottom corner 0 and top corner 8 (vertical run of length 4.0).
    const auto pipeRes = levelAlignUvToEdge(pipeLvl, 0, 0, 8, 64.0, true);
    check(pipeRes.valid && pipeRes.surfacesAligned == 2,
        "pack2.2: levelAlignUvToEdge aligns both adjacent facets sharing pipe edge");

    // Find the two side walls sharing vertices 0 and 8 and verify identical U and continuous +/- V wrap.
    std::vector<const Surface*> sharedFaces{};
    for ( const Surface& sf : pipeLvl.sectors[0].surfaces )
    {
        const bool has0 = std::find(sf.vertices.begin(), sf.vertices.end(), 0) != sf.vertices.end();
        const bool has8 = std::find(sf.vertices.begin(), sf.vertices.end(), 8) != sf.vertices.end();
        if ( has0 && has8 ) sharedFaces.push_back(&sf);
    }
    check(sharedFaces.size() == 2, "pack2.2: found both adjacent pipe walls");
    if ( sharedFaces.size() == 2 )
    {
        auto findCornerUv = [](const Surface& sf, const std::int32_t vi) -> TexVertex
        {
            for ( std::size_t i = 0; i < sf.vertices.size(); ++i )
            {
                if ( sf.vertices[i] == vi ) return sf.texVertices[i];
            }
            return {};
        };
        const TexVertex a0 = findCornerUv(*sharedFaces[0], 0);
        const TexVertex a8 = findCornerUv(*sharedFaces[0], 8);
        const TexVertex b0 = findCornerUv(*sharedFaces[1], 0);
        const TexVertex b8 = findCornerUv(*sharedFaces[1], 8);
        check(near(a0.u, 0.0, 1e-3) && near(b0.u, 0.0, 1e-3)
                && near(a8.u, 256.0, 1e-2) && near(b8.u, 256.0, 1e-2)
                && near(a0.v, 0.0, 1e-3) && near(b0.v, 0.0, 1e-3),
            "pack2.2: adjacent pipe walls match U and pin V=0 along shared edge");

        // Opposite corners must have opposite-sign V of identical magnitude (seamless continuous wrap!).
        double vSum0 = 0.0;
        double vSum1 = 0.0;
        for ( const TexVertex& tv : sharedFaces[0]->texVertices ) vSum0 += tv.v;
        for ( const TexVertex& tv : sharedFaces[1]->texVertices ) vSum1 += tv.v;
        check(vSum0 * vSum1 < -1.0 && near(std::abs(vSum0), std::abs(vSum1), 1e-2),
            "pack2.2: adjacent pipe walls wrap continuously with opposite-sign V (no mirroring)");
    }

    // Negative tests.
    check(!levelAlignUvToEdge(pipeLvl, 0, 3, 3, 64.0).valid, "pack2.2: identical vertices refused");
    check(!levelAlignUvToEdge(pipeLvl, 99, 0, 1, 64.0).valid, "pack2.2: out-of-range sector refused");
    check(!levelAlignUvToBottomEdge(rampLvl, targets, -10.0).valid, "pack2.2: negative texelsPerUnit refused");
}

void testPack2UnadjoinMemoryCarveAndHollow()
{
    using namespace sed;
    using namespace sed::level;

    // 1. Replaced-wall memory + decoupled sector separation.
    Level sepLvl{};
    sepLvl.kind = ProjectType::JKDF2;
    sepLvl.materials = { "dflt.mat", "temple_wall.mat" };
    (void)levelCreateSectorPrimitiveBox(sepLvl, SectorPrimitive::Cube, { 0, 0, 0 }, { 4, 4, 4 });
    (void)levelCreateSectorPrimitiveBox(sepLvl, SectorPrimitive::Cube, { 4, 0, 0 }, { 8, 4, 4 });

    // Locate touching faces at x == 4 and author rich solid-wall metadata BEFORE adjoining.
    std::int32_t s0Wall = -1;
    std::int32_t s1Wall = -1;
    for ( std::size_t i = 0; i < sepLvl.sectors[0].surfaces.size(); ++i )
    {
        if ( sepLvl.sectors[0].surfaces[i].normal.x < -0.9 ) s0Wall = static_cast<std::int32_t>(i);
    }
    for ( std::size_t i = 0; i < sepLvl.sectors[1].surfaces.size(); ++i )
    {
        if ( sepLvl.sectors[1].surfaces[i].normal.x > 0.9 ) s1Wall = static_cast<std::int32_t>(i);
    }
    check(s0Wall >= 0 && s1Wall >= 0, "pack2.3: located touching walls between cubes");

    auto& wallA = sepLvl.sectors[0].surfaces[static_cast<std::size_t>(s0Wall)];
    auto& wallB = sepLvl.sectors[1].surfaces[static_cast<std::size_t>(s1Wall)];
    wallA.material = "temple_wall.mat";
    wallA.nMat = 1;
    wallA.extraLight = { 0.3f, 0.3f, 0.3f, 1.0f };
    wallA.texVertices[0].u = 12.5f;
    wallA.texVertices[0].v = 34.25f;
    wallB.material = "temple_wall.mat";
    wallB.nMat = 1;
    wallB.extraLight = { 0.2f, 0.2f, 0.2f, 1.0f };

    check(levelMakeAdjoin(sepLvl, SurfaceRef{ 0, s0Wall }, true), "pack2.3: adjoined walls capturing memory");
    check(wallA.geo == 0 && wallA.preAdjoinMemory.has_value() && wallB.preAdjoinMemory.has_value(),
        "pack2.3: preAdjoinMemory captured on both sides of adjoined portal");

    // Mutate portal material while adjoined to prove restore brings back remembered wall metadata!
    wallA.material = "dflt.mat";
    wallA.extraLight = ColorBlack;

    const std::vector<std::int32_t> detachList = { 0 };
    const auto sepRes = levelSeparateAdjoinedSectors(sepLvl, detachList, true);
    check(sepRes.valid && sepRes.adjoinsSevered == 1 && sepRes.wallsRestoredFromMemory == 2
            && sepRes.boundaryVerticesIsolated >= 8,
        "pack2.3: levelSeparateAdjoinedSectors severed adjoin, isolated boundary vertices, restored memory");
    check(!wallA.adjoin.has_value() && !wallB.adjoin.has_value(), "pack2.3: both portal links cleared");
    check(wallA.material == "temple_wall.mat" && wallA.geo == 4
            && near(wallA.extraLight.r, 0.3, 1e-4)
            && near(wallA.texVertices[0].u, 12.5, 1e-4) && near(wallA.texVertices[0].v, 34.25, 1e-4),
        "pack2.3: replaced wall material, geo, UV, and extraLight restored from memory");
    check(wallB.material == "temple_wall.mat" && near(wallB.extraLight.r, 0.2, 1e-4),
        "pack2.3: mirror wall restored from memory");

    // Moving detached Sector 0 must NOT stretch or move Sector 1's vertices!
    const std::vector<Vertex> sec1VertsBefore = sepLvl.sectors[1].vertices;
    const std::vector<std::int32_t> moveSet = { 0 };
    levelTranslateSectors(sepLvl, moveSet, 10.0, 0.0, 0.0);
    bool sec1Unchanged = (sec1VertsBefore.size() == sepLvl.sectors[1].vertices.size());
    for ( std::size_t i = 0; sec1Unchanged && i < sec1VertsBefore.size(); ++i )
    {
        sec1Unchanged = near(sec1VertsBefore[i].x, sepLvl.sectors[1].vertices[i].x, 1e-7)
            && near(sec1VertsBefore[i].y, sepLvl.sectors[1].vertices[i].y, 1e-7)
            && near(sec1VertsBefore[i].z, sepLvl.sectors[1].vertices[i].z, 1e-7);
    }
    check(sec1Unchanged, "pack2.3: moving detached sector leaves former neighbor vertices untouched");

    // 2. Single-step Carve Polygon Block (6-sided hexagonal pillar carved across 2 adjoined rooms + Thing nudge!).
    Level carveLvl{};
    carveLvl.kind = ProjectType::JKDF2;
    carveLvl.materials = { "dflt.mat", "pillar_hex.mat" };
    (void)levelCreateSectorPrimitiveBox(carveLvl, SectorPrimitive::Cube, { 0, 0, 0 }, { 4, 6, 4 });
    (void)levelCreateSectorPrimitiveBox(carveLvl, SectorPrimitive::Cube, { 4, 0, 0 }, { 8, 6, 4 });
    check(levelAdjoinSectors(carveLvl, 0, 1, true), "pack2.3: 2-room hall prepared for hex carve");

    Thing& interiorThing = carveLvl.newThing();
    interiorThing.name = "walkplayer";
    interiorThing.templateName = "walkplayer";
    interiorThing.x = 4.0;
    interiorThing.y = 3.0;
    interiorThing.z = 1.0;
    interiorThing.sector = levelFindSectorForXYZ(carveLvl, interiorThing.x, interiorThing.y, interiorThing.z);

    CarvePolygonBlockOptions hexOpts{};
    hexOpts.footprint = makeRegularPolygonFootprint({ 4.0, 3.0 }, 1.0, 6, 15.0);
    hexOpts.zMin = 0.0;
    hexOpts.zMax = 4.0;
    hexOpts.wallMaterial = "pillar_hex.mat";
    hexOpts.nudgeInteriorThings = true;

    const auto carveRes = levelCarvePolygonBlock(carveLvl, hexOpts);
    check(carveRes.valid && carveRes.interiorPiecesDeleted >= 1 && carveRes.exposedSurfacesTextured >= 6,
        "pack2.3: 6-sided hexagonal pillar carved atomically across 2 adjoined rooms and textured");
    check(carveRes.thingsNudged == 1, "pack2.3: Thing inside carved solid was nudged outside");
    check(levelFindSectorForXYZ(carveLvl, 4.0, 3.0, 2.0) == -1,
        "pack2.3: center of carved hexagonal pillar is now solid void");
    const std::int32_t nudgedSec = levelFindSectorForXYZ(
        carveLvl, carveLvl.things[0].x, carveLvl.things[0].y, carveLvl.things[0].z);
    check(nudgedSec >= 0 && nudgedSec == carveLvl.things[0].sector,
        "pack2.3: nudged Thing sits cleanly inside a valid surviving sector");

    // Negative carve tests (must refuse cleanly without mutating level).
    const std::size_t sectorsBeforeNeg = carveLvl.sectors.size();
    CarvePolygonBlockOptions badConcave{};
    badConcave.footprint = { { 0, 0 }, { 2, 0 }, { 2, 1 }, { 1, 1 }, { 1, 2 }, { 0, 2 } }; // L-shape (non-convex!)
    badConcave.zMin = 0.0;
    badConcave.zMax = 4.0;
    check(!levelCarvePolygonBlock(carveLvl, badConcave).valid && carveLvl.sectors.size() == sectorsBeforeNeg,
        "pack2.3: non-convex carve footprint refused atomically");

    CarvePolygonBlockOptions badSides{};
    badSides.footprint = { { 0, 0 }, { 1, 0 } };
    badSides.zMin = 0.0;
    badSides.zMax = 4.0;
    check(!levelCarvePolygonBlock(carveLvl, badSides).valid, "pack2.3: <3-corner footprint refused");
    check(makeRegularPolygonFootprint({ 0, 0 }, 1.0, 25).empty(), "pack2.3: >24-side regular polygon refused");

    // 3. Single-step Hollow Enclosed Block (carve square pillar, then hollow the 4 walls back into a sector!).
    Level hollowLvl{};
    hollowLvl.kind = ProjectType::JKDF2;
    hollowLvl.materials = { "dflt.mat", "pillar_wall.mat", "hollow_floor.mat", "hollow_ceil.mat" };
    (void)levelCreateSectorPrimitiveBox(hollowLvl, SectorPrimitive::Cube, { 0, 0, 0 }, { 6, 6, 4 });

    CarvePolygonBlockOptions boxOpts{};
    boxOpts.footprint = { { 2.0, 2.0 }, { 4.0, 2.0 }, { 4.0, 4.0 }, { 2.0, 4.0 } };
    boxOpts.zMin = 0.0;
    boxOpts.zMax = 4.0;
    boxOpts.wallMaterial = "pillar_wall.mat";
    check(levelCarvePolygonBlock(hollowLvl, boxOpts).valid, "pack2.3: carved rectangular pillar for hollow test");
    check(levelFindSectorForXYZ(hollowLvl, 3.0, 3.0, 2.0) == -1, "pack2.3: pillar interior is solid void before hollow");

    std::vector<SurfaceRef> pillarWalls{};
    for ( std::size_t si = 0; si < hollowLvl.sectors.size(); ++si )
    {
        for ( std::size_t fi = 0; fi < hollowLvl.sectors[si].surfaces.size(); ++fi )
        {
            const Surface& sf = hollowLvl.sectors[si].surfaces[fi];
            if ( !sf.adjoin.has_value() && sf.material == "pillar_wall.mat" )
            {
                pillarWalls.push_back(SurfaceRef{ static_cast<std::int32_t>(si), static_cast<std::int32_t>(fi) });
            }
        }
    }
    check(pillarWalls.size() == 4, "pack2.3: found all 4 inward-facing pillar walls");

    // Negative hollow test: only 3 of the 4 walls (open U-shape) must refuse cleanly!
    HollowEnclosedBlockOptions openOpts{};
    openOpts.boundaryWalls = { pillarWalls[0], pillarWalls[1], pillarWalls[2] };
    const std::size_t secsBeforeOpen = hollowLvl.sectors.size();
    check(!levelHollowEnclosedBlock(hollowLvl, openOpts).valid && hollowLvl.sectors.size() == secsBeforeOpen,
        "pack2.3: open 3-wall U-shape cleanly refused by levelHollowEnclosedBlock");

    // Positive hollow test: all 4 walls -> closed convex interior sector with floor/ceiling caps & 4 adjoins!
    HollowEnclosedBlockOptions hollowOpts{};
    hollowOpts.boundaryWalls = pillarWalls;
    hollowOpts.floorMaterial = "hollow_floor.mat";
    hollowOpts.ceilingMaterial = "hollow_ceil.mat";
    const auto hollowRes = levelHollowEnclosedBlock(hollowLvl, hollowOpts);
    check(hollowRes.valid && hollowRes.newSectorIndex >= 0
            && hollowRes.adjoinsCreated == 4 && hollowRes.capsCreated == 2,
        "pack2.3: levelHollowEnclosedBlock creates interior sector with 2 caps and 4 adjoins");
    if ( hollowRes.valid && hollowRes.newSectorIndex >= 0 )
    {
        check(levelFindSectorForXYZ(hollowLvl, 3.0, 3.0, 2.0) == hollowRes.newSectorIndex,
            "pack2.3: hollowed center point now resolves to newly created interior sector");
        check(sectorIsConvexForDiagnostics(hollowLvl.sectors[static_cast<std::size_t>(hollowRes.newSectorIndex)]),
            "pack2.3: hollowed interior sector is convex");
        for ( const SurfaceRef ref : pillarWalls )
        {
            const Surface& sf = hollowLvl.sectors[static_cast<std::size_t>(ref.sector)]
                .surfaces[static_cast<std::size_t>(ref.surface)];
            check(sf.adjoin.has_value() && sf.adjoin->sector == hollowRes.newSectorIndex,
                "pack2.3: every selected pillar wall adjoins the new interior sector");
        }
    }
}

} // namespace

int main()
{
    testPack1Model3doRadiusReach();
    testPack1OversizedFaceSplitAndRetailGuards();
    testPack2GridAlignment();
    testPack2UvEdgeAlign();
    testPack2UnadjoinMemoryCarveAndHollow();

    if ( gFailures != 0 )
    {
        std::cerr << gFailures << " Pack 1/2 test assertion(s) failed.\n";
        return 1;
    }
    std::cout << "All Goblin/Holocron Pack 1 & Pack 2 core tests passed.\n";
    return 0;
}
