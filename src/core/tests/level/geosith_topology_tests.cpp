#include "sed/assets/model_builder_ops.hpp"
#include "sed/level/wall_patch_simplify.hpp"

#include "sed/assets/3do.hpp"
#include "sed/assets/model_parsec_lint.hpp"
#include "sed/level/build.hpp"
#include "sed/level/cleave.hpp"
#include "sed/level/geometry.hpp"
#include "sed/level/recipes.hpp"

#include <cmath>
#include <cstddef>
#include <iostream>
#include <span>
#include <string>
#include <vector>

namespace
{

int g_failures = 0;

void check(const bool condition, const std::string& message)
{
    if ( !condition )
    {
        ++g_failures;
        std::cerr << "FAIL: " << message << '\n';
    }
}

double meshSignedVolume(const sed::assets::Model3doMesh& mesh)
{
    double vol6 = 0.0;
    for ( const auto& f : mesh.faces )
    {
        if ( f.vertices.size() < 3u ) continue;
        const auto& v0 = mesh.vertices[static_cast<std::size_t>(f.vertices[0])];
        const sed::TVector p0{ v0.x, v0.y, v0.z };
        for ( std::size_t i = 1u; i + 1u < f.vertices.size(); ++i )
        {
            const auto& v1 = mesh.vertices[static_cast<std::size_t>(f.vertices[i])];
            const auto& v2 = mesh.vertices[static_cast<std::size_t>(f.vertices[i + 1u])];
            const sed::TVector p1{ v1.x, v1.y, v1.z };
            const sed::TVector p2{ v2.x, v2.y, v2.z };
            vol6 += p0.Dot(p1.Cross(p2));
        }
    }
    return vol6 / 6.0;
}

bool meshIsClosedManifold(const sed::assets::Model3doMesh& mesh)
{
    std::vector<std::pair<std::int32_t, std::int32_t>> halfEdges{};
    for ( const auto& f : mesh.faces )
    {
        const std::size_t m = f.vertices.size();
        for ( std::size_t i = 0; i < m; ++i )
        {
            halfEdges.push_back({ f.vertices[i], f.vertices[(i + 1u) % m] });
        }
    }
    for ( const auto& [u, v] : halfEdges )
    {
        int revCount = 0;
        for ( const auto& [a, b] : halfEdges )
        {
            if ( a == v && b == u ) ++revCount;
        }
        if ( revCount != 1 ) return false;
    }
    return !halfEdges.empty();
}

void test3doPrimitivesWithThreeLods()
{
    for ( const auto kind : {
              sed::assets::PrimitiveMesh3doKind::Box,
              sed::assets::PrimitiveMesh3doKind::Cylinder,
              sed::assets::PrimitiveMesh3doKind::Sphere,
              sed::assets::PrimitiveMesh3doKind::Pyramid } )
    {
        sed::assets::Model3do model{};
        sed::assets::PrimitiveMesh3doOptions opts{};
        opts.kind = kind;
        opts.meshName = "prim";
        opts.materialName = "stone.mat";
        opts.extents = { 1.2, 1.0, 1.6 };
        opts.radialSegments = 12;
        opts.latitudeRings = 6;
        opts.lodCount = 3;

        const auto res = sed::assets::appendPrimitiveMesh3do(model, opts);
        check(res.ok, "appendPrimitiveMesh3do succeeded: " + res.error);
        check(res.lodModels.size() == 3u, "generated 3 LOD geoset tiers");
        check(!res.serialized3doText.empty(), "serialized 3-LOD 3DO text");

        const auto report = sed::assets::auditModel3doParsec(model);
        check(report.passed && report.errorCount == 0u && report.warningCount == 0u,
            "primitive passed auditModel3doParsec with 0 errors and 0 warnings");
        check(meshSignedVolume(model.meshes[0]) > 0.1, "primitive mesh has positive outward-wound volume");
        check(meshIsClosedManifold(model.meshes[0]), "primitive mesh is a closed watertight manifold");

        // Verify loading LOD 0 and LOD 2 back from assembled multi-geoset 3DO text
        const auto bytes = std::as_bytes(std::span(res.serialized3doText.data(), res.serialized3doText.size()));
        const auto lod0 = sed::assets::loadFrom3DO(bytes, { .lod = 0, .applyHierarchyTransforms = false });
        const auto lod2 = sed::assets::loadFrom3DO(bytes, { .lod = 2, .applyHierarchyTransforms = false });
        check(lod0.geosetCount == 3u && !lod2.meshes.empty(), "parsed 3 geosets from assembled 3DO");
        if ( kind == sed::assets::PrimitiveMesh3doKind::Cylinder || kind == sed::assets::PrimitiveMesh3doKind::Sphere )
        {
            check(lod2.meshes[0].faces.size() < lod0.meshes[0].faces.size(),
                "farther LOD2 has fewer faces than LOD0");
        }
    }
}

void test3doCleaveExtrudeDissolveAndMirrorUnderParsec()
{
    sed::assets::Model3do model{};
    sed::assets::PrimitiveMesh3doOptions boxOpts{};
    boxOpts.kind = sed::assets::PrimitiveMesh3doKind::Box;
    boxOpts.meshName = "crate";
    boxOpts.materialName = "crate.mat";
    boxOpts.extents = { 2.0, 2.0, 1.0 };
    const auto initRes = sed::assets::appendPrimitiveMesh3do(model, boxOpts);
    check(initRes.ok, "built initial crate box");

    // Locate the +Z top face
    std::int32_t topFace = -1;
    for ( std::size_t i = 0; i < model.meshes[0].faceNormals.size(); ++i )
    {
        if ( model.meshes[0].faceNormals[i].z > 0.99 )
        {
            topFace = static_cast<std::int32_t>(i);
            break;
        }
    }
    check(topFace >= 0, "found top +Z face on crate");

    // 1. Cleave ONLY the top face along x = 0 -> must insert shared split vertices into front & back side walls!
    const auto cleaveRes = sed::assets::cleaveModel3doFacesByPlane(
        model, 0, std::span{ &topFace, 1u }, { 1.0, 0.0, 0.0 }, { 0.0, 0.0, 0.0 });
    check(cleaveRes.ok, "cleaved top face of 3DO: " + cleaveRes.error);
    check(cleaveRes.facesAfter == 7u && cleaveRes.verticesAdded == 2u,
        "top face split into 2 quads and inserted 2 shared vertices");
    check(meshIsClosedManifold(model.meshes[0]),
        "shared split vertices inserted into adjacent side faces so zero cracks open");

    const auto afterCleaveAudit = sed::assets::auditModel3doParsec(model);
    check(afterCleaveAudit.passed && afterCleaveAudit.errorCount == 0u && afterCleaveAudit.warningCount == 0u,
        "cleaved 3DO passed auditModel3doParsec with 0 errors and 0 warnings");

    // 2. Dissolve the cleaved interior edge back to a single top quad -> round-trip back to 6 faces, 8 vertices!
    // Find the two newly added vertices at x = 0, z = +0.5
    std::vector<std::int32_t> splitVerts{};
    for ( std::size_t vi = 0; vi < model.meshes[0].vertices.size(); ++vi )
    {
        const auto& v = model.meshes[0].vertices[vi];
        if ( std::abs(v.x) < 1e-6 && std::abs(v.z - 0.5) < 1e-6 )
        {
            splitVerts.push_back(static_cast<std::int32_t>(vi));
        }
    }
    check(splitVerts.size() == 2u, "found the 2 shared cleave split vertices");

    sed::assets::ModelDissolveTarget dissolveEdge{};
    dissolveEdge.firstVertex = splitVerts[0];
    dissolveEdge.secondVertex = splitVerts[1];
    const auto disRes = sed::assets::dissolveModel3doEdgeOrVertex(model, 0, dissolveEdge);
    check(disRes.ok, "dissolved cleaved edge cleanly: " + disRes.error);
    check(model.meshes[0].faces.size() == 6u && model.meshes[0].vertices.size() == 8u,
        "edge dissolve + collinear cleanup restored exact 6-face, 8-vertex box");

    // Verify non-coplanar corner edge dissolve is refused cleanly!
    sed::assets::ModelDissolveTarget nonCoplanar{};
    nonCoplanar.firstVertex = model.meshes[0].faces[0].vertices[0];
    nonCoplanar.secondVertex = model.meshes[0].faces[0].vertices[1];
    const auto refusedDis = sed::assets::dissolveModel3doEdgeOrVertex(model, 0, nonCoplanar);
    check(!refusedDis.ok, "non-coplanar 90-degree edge dissolve refused cleanly");

    // 3. Re-cleave top face and extrude one half upward by 0.8 JKU into an asymmetric L-block
    topFace = -1;
    for ( std::size_t i = 0; i < model.meshes[0].faceNormals.size(); ++i )
    {
        if ( model.meshes[0].faceNormals[i].z > 0.99 )
        {
            topFace = static_cast<std::int32_t>(i);
            break;
        }
    }
    const auto cleave2 = sed::assets::cleaveModel3doFacesByPlane(
        model, 0, std::span{ &topFace, 1u }, { 1.0, 0.0, 0.0 }, { 0.2, 0.0, 0.0 });
    check(cleave2.ok && !cleave2.affectedFaces.empty(), "re-cleaved top face off-center");

    const std::int32_t halfFace = cleave2.affectedFaces.front();
    const auto extRes = sed::assets::extrudeModel3doFaces(model, 0, std::span{ &halfFace, 1u }, 0.8, 0.05);
    check(extRes.ok, "extruded half-top face upward with inset: " + extRes.error);
    check(meshIsClosedManifold(model.meshes[0]), "extruded L-block remains a closed manifold");

    const double volBeforeMirror = meshSignedVolume(model.meshes[0]);
    check(volBeforeMirror > 4.0, "extruded L-block has positive outward volume");

    const auto postExtrudeAudit = sed::assets::auditModel3doParsec(model);
    check(postExtrudeAudit.passed && postExtrudeAudit.errorCount == 0u && postExtrudeAudit.warningCount == 0u,
        "extruded 3DO passed auditModel3doParsec cleanly");

    // 4. Mirror across X: winding must reverse so signed outward volume stays identically positive!
    const auto mirRes = sed::assets::mirrorModel3doMeshes(model, sed::assets::MirrorAxis3do::X);
    check(mirRes.ok, "mirrorModel3doMeshes succeeded: " + mirRes.error);
    const double volAfterMirror = meshSignedVolume(model.meshes[0]);
    check(std::abs(volAfterMirror - volBeforeMirror) < 1e-5 && volAfterMirror > 4.0,
        "mirrored 3DO reversed face winding so outward normals and positive volume are preserved");

    const auto postMirrorAudit = sed::assets::auditModel3doParsec(model);
    check(postMirrorAudit.passed && postMirrorAudit.errorCount == 0u && postMirrorAudit.warningCount == 0u,
        "mirrored 3DO passed auditModel3doParsec with 0 errors and 0 warnings");
}

void testFragmentedDoorwayWallSimplifiedToFourQuadsPreservingPortalAndCogs()
{
    sed::Level level{};
    level.kind = sed::ProjectType::JKDF2;
    level.uvCoordinateSpace = sed::UvCoordinateSpace::Normalized;
    level.materials = { "dflt.mat", "stone.mat", "trim.mat" };

    // Room 0: x in [0, 4], y in [-3, 3], z in [0, 3]
    // Raised doorway window/passage Sector 1: x in [4, 7], y in [-0.75, 0.75], z in [0.6, 2.2]
    // (Interior rectangular doorway inside the 6x3 wall at x = 4 -> surrounded on all 4 sides!)
    const std::int32_t room = sed::level::levelCreateSectorPrimitiveBox(
        level, sed::level::SectorPrimitive::Cube, { 0.0, -3.0, 0.0 }, { 4.0, 3.0, 3.0 });
    const std::int32_t hall = sed::level::levelCreateSectorPrimitiveBox(
        level, sed::level::SectorPrimitive::Cube, { 4.0, -0.75, 0.6 }, { 7.0, 0.75, 2.2 });
    check(room == 0 && hall == 1, "created room and raised doorway hall");

    // Apply uniform stone.mat & clean world UVs on room walls before connecting & fragmenting
    const double ppu = sed::level::levelPixelPerUnit(level);
    for ( sed::Surface& s : level.sectors[0].surfaces )
    {
        s.material = "stone.mat";
        s.nMat = 1;
        (void)sed::level::surfaceApplyNewFaceUv(ppu, level.sectors[0], s);
    }

    check(sed::level::levelConnectSectors(level, room, hall), "connected room to doorway hall at x = 4");

    // Heavily fragment all solid wall patches on the x = 4 wall (normal = (-1, 0, 0)) into triangles!
    std::vector<sed::SurfaceRef> toSubdivide{};
    for ( std::size_t f = 0; f < level.sectors[0].surfaces.size(); ++f )
    {
        const sed::Surface& s = level.sectors[0].surfaces[f];
        if ( !s.adjoin.has_value() && s.normal.x < -0.99 )
        {
            toSubdivide.push_back({ 0, static_cast<std::int32_t>(f) });
        }
    }
    const std::size_t subdivCount = sed::level::levelSubdivideSurfaces(level, toSubdivide);
    check(subdivCount >= 4u, "shattered doorway wall patches into >= 16 triangles");

    std::size_t solidWallFacesBefore = 0;
    std::int32_t portalSurfBefore = -1;
    std::int32_t oneTriangleBefore = -1;
    for ( std::size_t f = 0; f < level.sectors[0].surfaces.size(); ++f )
    {
        const sed::Surface& s = level.sectors[0].surfaces[f];
        if ( s.normal.x < -0.99 )
        {
            if ( s.adjoin.has_value() )
            {
                portalSurfBefore = static_cast<std::int32_t>(f);
            }
            else
            {
                ++solidWallFacesBefore;
                if ( oneTriangleBefore < 0 ) oneTriangleBefore = static_cast<std::int32_t>(f);
            }
        }
    }
    check(solidWallFacesBefore >= 12u && portalSurfBefore >= 0 && oneTriangleBefore >= 0,
        "x=4 wall has >= 12 fragmented triangles around rectangular doorway portal");

    sed::TVector shardProbePoint{};
    (void)sed::level::surfaceCalcCenter(
        level.sectors[0], level.sectors[0].surfaces[static_cast<std::size_t>(oneTriangleBefore)], shardProbePoint);
    sed::TVector hallSurfProbePoint{};
    (void)sed::level::surfaceCalcCenter(level.sectors[1], level.sectors[1].surfaces[0], hallSurfProbePoint);

    // Place a COG binding: (0) doorway portal, (1) fragmented wall shard, (2) hall sector 1 surface 0
    sed::Cog& cog = level.newCog();
    cog.name = "00_doorwire.cog";
    auto addSurfParam = [&](const std::string& name, const std::int32_t secIdx, const std::int32_t surfIdx)
    {
        sed::CogValue cv{};
        cv.name = name;
        cv.cogType = sed::CogType::surface;
        cv.type = sed::ValueType::ptr;
        cv.intValue = level.getGlobalSurfaceNumber(secIdx, surfIdx);
        cog.values.push_back(std::move(cv));
    };
    addSurfParam("portal_surf", 0, portalSurfBefore);
    addSurfParam("wall_surf", 0, oneTriangleBefore);
    addSurfParam("hall_surf", 1, 0);

    // Run coplanar wall patch simplifier!
    const auto simpRes = sed::level::levelSimplifyCoplanarWallPatches(level);
    check(simpRes.ok, "levelSimplifyCoplanarWallPatches succeeded: " + simpRes.error);
    check(simpRes.surfacesAfter < simpRes.surfacesBefore, "reduced total surface count significantly");

    // Count solid faces & portal on the x = 4 wall after simplification
    std::size_t solidWallQuadsAfter = 0;
    std::int32_t portalSurfAfter = -1;
    for ( std::size_t f = 0; f < level.sectors[0].surfaces.size(); ++f )
    {
        const sed::Surface& s = level.sectors[0].surfaces[f];
        check(sed::level::surfaceIsPlanar(level.sectors[0], s)
                && sed::level::surfaceIsConvex(level.sectors[0], s)
                && s.vertices.size() <= 24u,
            "simplified room surface is planar, convex, and <= 24 corners");
        if ( s.normal.x < -0.99 )
        {
            if ( s.adjoin.has_value() )
            {
                portalSurfAfter = static_cast<std::int32_t>(f);
            }
            else
            {
                ++solidWallQuadsAfter;
                check(s.vertices.size() == 4u, "each simplified doorway wall patch is a clean 4-corner quad");
            }
        }
    }
    check(solidWallQuadsAfter == 4u,
        "fragmented wall with rectangular doorway simplified to 4 clean convex quads (got "
        + std::to_string(solidWallQuadsAfter) + ")");
    check(portalSurfAfter >= 0
            && level.sectors[0].surfaces[static_cast<std::size_t>(portalSurfAfter)].adjoin->sector == 1,
        "preserved doorway portal adjoin to hall sector 1");

    // Verify all 3 PlacedCog surface bindings were accurately preserved/remapped!
    const auto ref0 = level.tryGetSurfaceRefByGlobalSurfaceNumber(level.cogs[0].values[0].intValue);
    const auto ref1 = level.tryGetSurfaceRefByGlobalSurfaceNumber(level.cogs[0].values[1].intValue);
    const auto ref2 = level.tryGetSurfaceRefByGlobalSurfaceNumber(level.cogs[0].values[2].intValue);
    check(ref0.has_value() && ref0->sector == 0 && ref0->surface == portalSurfAfter,
        "COG binding 0 still points to preserved doorway portal");
    check(ref1.has_value() && ref1->sector == 0
            && sed::level::surfaceIsPointOn(
                level.sectors[0], level.sectors[0].surfaces[static_cast<std::size_t>(ref1->surface)],
                shardProbePoint.x, shardProbePoint.y, shardProbePoint.z),
        "COG binding 1 remapped from triangle shard onto its containing simplified quad");
    check(ref2.has_value() && ref2->sector == 1
            && sed::level::surfaceIsPointOn(
                level.sectors[1], level.sectors[1].surfaces[static_cast<std::size_t>(ref2->surface)],
                hallSurfProbePoint.x, hallSurfProbePoint.y, hallSurfProbePoint.z),
        "COG binding 2 remapped global surface index cleanly for sector 1");
}

} // namespace

int main()
{
    test3doPrimitivesWithThreeLods();
    test3doCleaveExtrudeDissolveAndMirrorUnderParsec();
    testFragmentedDoorwayWallSimplifiedToFourQuadsPreservingPortalAndCogs();

    if ( g_failures != 0 )
    {
        std::cerr << g_failures << " geosith_topology test(s) failed.\n";
        return 1;
    }
    std::cout << "All geosith_topology tests passed.\n";
    return 0;
}
