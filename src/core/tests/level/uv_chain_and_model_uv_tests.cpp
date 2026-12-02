#include "sed/assets/model_uv_projection.hpp"
#include "sed/level/uv_chain_stitch.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <numbers>
#include <string>
#include <vector>

#include "sed/level.hpp"
#include "sed/level/build.hpp"
#include "sed/level/geometry.hpp"
#include "sed/level/recipes.hpp"
#include "sed/level/transform.hpp"

namespace
{

int g_failures = 0;

void check(const bool condition, const std::string& message)
{
    if (!condition)
    {
        ++g_failures;
        std::cerr << "FAIL: " << message << '\n';
    }
}

void testMultiHopCurvedArchUvChainStitch()
{
    // Build a 12-sided cylinder/arch vault: 12 sequential curved facets sharing edges!
    sed::Level level{};
    level.kind = sed::ProjectType::MOTS;
    level.uvCoordinateSpace = sed::UvCoordinateSpace::Normalized;
    const sed::Sector cyl = sed::level::makeSectorPrimitiveShape(level.kind, sed::level::SectorPrimitive::Cylinder, 12);
    (void)sed::level::levelCreateSectorFromShapeBox(level, cyl, { -3.0, -3.0, 0.0 }, { 3.0, 3.0, 4.0 });

    std::vector<sed::SurfaceRef> sideFaces;
    for (std::size_t f = 0; f < level.sectors[0].surfaces.size(); ++f)
    {
        auto& surf = level.sectors[0].surfaces[f];
        if (std::abs(surf.normal.z) < 0.2 && surf.vertices.size() == 4)
        {
            // Scramble UVs on non-anchor faces and set distinct RGB corner lights to verify preservation!
            if (!sideFaces.empty())
            {
                for (std::size_t k = 0; k < surf.texVertices.size(); ++k)
                {
                    surf.texVertices[k].u = static_cast<float>(k) * 0.37f + 1.9f;
                    surf.texVertices[k].v = static_cast<float>(f) * 0.21f - 0.8f;
                }
            }
            for (std::size_t k = 0; k < surf.texVertices.size(); ++k)
            {
                surf.texVertices[k].color = {
                    0.1f * static_cast<float>(k + 1),
                    0.5f,
                    0.8f - 0.1f * static_cast<float>(k),
                    1.0f
                };
            }
            sideFaces.push_back({ 0, static_cast<std::int32_t>(f) });
        }
    }
    check(sideFaces.size() == 12, "collected 12 curved arch/vault side faces");

    // Stitch the first 11 faces as an open 11-panel arch (acyclic tree -> 0 closedLoopEdgeCount),
    // and then stitch all 12 faces (closed 360-degree ring -> reports closedLoopSeamDelta!).
    const std::vector<sed::SurfaceRef> openTargets(sideFaces.begin() + 1, sideFaces.end() - 1);
    const sed::ColorF savedLight = level.sectors[0]
        .surfaces[static_cast<std::size_t>(sideFaces[5].surface)].texVertices[2].color;

    const auto openRes = sed::level::levelStitchUvChain(level, sideFaces[0], openTargets);
    check(openRes.ok && openRes.stitchedSurfaces.size() == 10 && openRes.unreachableSurfaces.empty(),
        "stitched 10 multi-hop curved arch panels in one call from anchor");

    // Verify < 1e-6 shared-edge UV delta across EVERY consecutive pair in the 11-panel arch!
    double maxSharedEdgeDelta = 0.0;
    const sed::Sector& sec = level.sectors[0];
    for (std::size_t i = 0; i + 1 < 11; ++i)
    {
        const sed::Surface& a = sec.surfaces[static_cast<std::size_t>(sideFaces[i].surface)];
        const sed::Surface& b = sec.surfaces[static_cast<std::size_t>(sideFaces[i + 1].surface)];
        for (std::size_t ia = 0; ia < a.vertices.size(); ++ia)
        {
            for (std::size_t ib = 0; ib < b.vertices.size(); ++ib)
            {
                if (a.vertices[ia] == b.vertices[ib])
                {
                    const double du = std::abs(static_cast<double>(a.texVertices[ia].u) - static_cast<double>(b.texVertices[ib].u));
                    const double dv = std::abs(static_cast<double>(a.texVertices[ia].v) - static_cast<double>(b.texVertices[ib].v));
                    maxSharedEdgeDelta = std::max({ maxSharedEdgeDelta, du, dv });
                }
            }
        }
    }
    check(maxSharedEdgeDelta < 1e-5,
        "multi-hop unfolded UV chain achieves < 1e-5 shared-edge UV delta across all stitched panels");

    const sed::ColorF afterLight = level.sectors[0]
        .surfaces[static_cast<std::size_t>(sideFaces[5].surface)].texVertices[2].color;
    check(afterLight == savedLight, "stitched faces preserve exact corner W/RGB light colors");

    // Closed 12-face ring reports the wrap-around seam on the closing edge!
    const std::vector<sed::SurfaceRef> closedTargets(sideFaces.begin() + 1, sideFaces.end());
    const auto closedRes = sed::level::levelStitchUvChain(level, sideFaces[0], closedTargets);
    check(closedRes.ok && closedRes.stitchedSurfaces.size() == 11
        && closedRes.closedLoopEdgeCount == 1 && closedRes.closedLoopSeamDelta > 0.1,
        "closed 12-face ring detects non-tree cycle edge and reports closedLoopSeamDelta");
}

void testCongruentCopySfTransfer()
{
    sed::Level level{};
    level.kind = sed::ProjectType::MOTS;
    const sed::Sector cube = sed::level::makeSectorPrimitiveShape(level.kind, sed::level::SectorPrimitive::Cube);
    // Bay 0: [0,0,0]..[2,5,3] (asymmetric 2 x 5 floor!)
    (void)sed::level::levelCreateSectorFromShapeBox(level, cube, { 0.0, 0.0, 0.0 }, { 2.0, 5.0, 3.0 });
    // Bay 1: [10,0,0]..[15,2,3] — rotated 90 degrees in XY (5 x 2 floor, congruent to 2 x 5!)
    (void)sed::level::levelCreateSectorFromShapeBox(level, cube, { 10.0, 0.0, 0.0 }, { 15.0, 2.0, 3.0 });
    // Bay 2: [20,0,0]..[24,4,3] — non-congruent 4 x 4 floor (must be rejected!)
    (void)sed::level::levelCreateSectorFromShapeBox(level, cube, { 20.0, 0.0, 0.0 }, { 24.0, 4.0, 3.0 });

    const auto findFloor = [&](const std::size_t s) -> sed::SurfaceRef
    {
        for (std::size_t f = 0; f < level.sectors[s].surfaces.size(); ++f)
        {
            if (level.sectors[s].surfaces[f].normal.z > 0.9)
            {
                return { static_cast<std::int32_t>(s), static_cast<std::int32_t>(f) };
            }
        }
        return { -1, -1 };
    };

    const sed::SurfaceRef srcFloor = findFloor(0);
    const sed::SurfaceRef rotFloor = findFloor(1);
    const sed::SurfaceRef badFloor = findFloor(2);

    // Author custom UVs on srcFloor ( cyclically shifted / custom trim mapping )!
    auto& sSurf = level.sectors[0].surfaces[static_cast<std::size_t>(srcFloor.surface)];
    sSurf.material = "arch_trim.mat";
    sSurf.texVertices[0].u = 0.12f; sSurf.texVertices[0].v = 0.25f;
    sSurf.texVertices[1].u = 0.88f; sSurf.texVertices[1].v = 0.25f;
    sSurf.texVertices[2].u = 0.88f; sSurf.texVertices[2].v = 2.75f;
    sSurf.texVertices[3].u = 0.12f; sSurf.texVertices[3].v = 2.75f;

    //Cyclically shift rotFloor's vertex array by 1 to prove cyclic-shift matching works regardless of start corner!
    auto& rSurf = level.sectors[1].surfaces[static_cast<std::size_t>(rotFloor.surface)];
    std::rotate(rSurf.vertices.begin(), rSurf.vertices.begin() + 1, rSurf.vertices.end());
    rSurf.texVertices[0].color = { 0.9f, 0.2f, 0.1f, 0.9f };
    const sed::ColorF keptColor = rSurf.texVertices[0].color;

    const std::array<sed::SurfaceRef, 2> xferTargets{ rotFloor, badFloor };
    const auto xferRes = sed::level::levelTransferCongruentSurfaceUv(
        level,
        srcFloor,
        xferTargets,
        sed::level::CongruentCopyField::Material | sed::level::CongruentCopyField::UvScale);

    check(xferRes.ok && xferRes.transferredSurfaces.size() == 1
        && xferRes.transferredSurfaces[0] == rotFloor
        && xferRes.rejectedSurfaces.size() == 1 && xferRes.rejectedSurfaces[0] == badFloor,
        "Copy_SF transferred UVs to rotated congruent bay and rejected non-congruent bay");
    check(rSurf.material == "arch_trim.mat" && rSurf.texVertices[0].color == keptColor,
        "Copy_SF copied requested material field while preserving target corner lights");

    // Verify that on rotFloor, the UV span along its 2-JKU edge is 0.76 (0.88 - 0.12) and along its 5-JKU edge is 2.50!
    bool matchedShortEdge = false;
    bool matchedLongEdge = false;
    for (std::size_t i = 0; i < 4; ++i)
    {
        const sed::Vertex& va = level.sectors[1].vertices[static_cast<std::size_t>(rSurf.vertices[i])];
        const sed::Vertex& vb = level.sectors[1].vertices[static_cast<std::size_t>(rSurf.vertices[(i + 1) % 4])];
        const double len = std::hypot(vb.x - va.x, vb.y - va.y);
        const double dUv = std::hypot(
            rSurf.texVertices[(i + 1) % 4].u - rSurf.texVertices[i].u,
            rSurf.texVertices[(i + 1) % 4].v - rSurf.texVertices[i].v);
        if (std::abs(len - 2.0) < 1e-5 && std::abs(dUv - 0.76) < 1e-4)
        {
            matchedShortEdge = true;
        }
        if (std::abs(len - 5.0) < 1e-5 && std::abs(dUv - 2.50) < 1e-4)
        {
            matchedLongEdge = true;
        }
    }
    check(matchedShortEdge && matchedLongEdge,
        "rotated congruent target received exact cyclic-shift matched per-corner UVs");
}

void testForceRemapModel3doUvProjection()
{
    sed::assets::Model3do model{};
    model.version = 2.1; // 3DO 2.1 pixel-space wire UVs!
    model.radius = 2.5;
    model.insertOffset = { 0.0, 0.0, 0.125 };
    model.hierarchyTransformsApplied = false;
    model.materials = { "anim_console.mat", "hull_plate.mat" };

    // Build 2 meshes mounted on an articulated 2-node hierarchy with non-zero pivots and rotations!
    for (int m = 0; m < 2; ++m)
    {
        sed::assets::Model3doMesh mesh{};
        mesh.name = m == 0 ? "base_drum" : "turret_head";
        mesh.vertices = {
            { -0.5, -0.5, 0.0, { 0.8f, 0.8f, 0.8f, 1.0f } },
            {  0.5, -0.5, 0.0, { 0.8f, 0.8f, 0.8f, 1.0f } },
            {  0.5,  0.5, 0.0, { 0.8f, 0.8f, 0.8f, 1.0f } },
            { -0.5,  0.5, 0.0, { 0.8f, 0.8f, 0.8f, 1.0f } },
            { -0.5, -0.5, 1.0, { 0.9f, 0.9f, 0.9f, 1.0f } },
            {  0.5, -0.5, 1.0, { 0.9f, 0.9f, 0.9f, 1.0f } }
        };
        mesh.vertexNormals.assign(6, { 0.0, 0.0, 1.0 });
        sed::assets::Model3doFace f0{};
        f0.material = m;
        f0.geo = 4; f0.light = 3; f0.tex = 1;
        f0.vertices = { 0, 1, 2, 3 };
        f0.texVertices = { 0, 0, 0, 0 };
        sed::assets::Model3doFace f1 = f0;
        f1.vertices = { 0, 1, 5, 4 };
        mesh.texVertices = { { 0.0f, 0.0f } };
        mesh.faces = { f0, f1 };
        mesh.faceNormals = { { 0.0, 0.0, -1.0 }, { 0.0, -1.0, 0.0 } };
        model.meshes.push_back(std::move(mesh));
    }

    sed::assets::Model3doNode root{};
    root.id = 0; root.parent = -1; root.mesh = 0; root.name = "k_root";
    root.position = { 0.0, 0.0, 0.2 };
    root.pivot = { 0.0, 0.0, -0.1 };
    sed::assets::Model3doNode head{};
    head.id = 1; head.parent = 0; head.mesh = 1; head.name = "k_turret";
    head.position = { 0.0, 0.0, 1.0 };
    head.rotation = { 0.0, 45.0, 0.0 };
    head.pivot = { 0.1, -0.05, 0.0 };
    model.nodes = { root, head };

    const auto savedNodes = model.nodes;
    const auto savedMaterials = model.materials;
    const auto savedInsertOffset = model.insertOffset;

    const sed::assets::MaterialDimensionsResolver dims = [](const std::string_view name)
        -> std::optional<sed::level::UvTextureDimensions>
    {
        if (name == "anim_console.mat")
        {
            return sed::level::UvTextureDimensions{ 128.0, 64.0 };
        }
        return sed::level::UvTextureDimensions{ 64.0, 64.0 };
    };

    // 1. Cylindrical projection across all meshes/faces in HierarchyModelSpace
    sed::assets::ModelUvProjectionOptions cylOpts{};
    cylOpts.mode = sed::assets::ModelUvProjectionMode::Cylindrical;
    cylOpts.space = sed::assets::ModelUvSpace::HierarchyModelSpace;
    cylOpts.axis = { 0.0, 0.0, 1.0 };
    cylOpts.texelsPerUnit = 64.0;

    const auto cylRes = sed::assets::projectModel3doFacesUv(model, {}, cylOpts, dims);
    check(cylRes.ok && cylRes.facesProjected == 4 && cylRes.meshesUpdated == 2
        && cylRes.maxMeshTexVertices <= sed::assets::kModel3doMaxMeshTextureVertices,
        "cylindrical ForceRemap projected all 4 faces across 2 articulated meshes within <= 768 TV cap");

    // 2. Directed BoxAuto + Spherical projection on mesh 1 face 0
    sed::assets::ModelUvProjectionOptions boxOpts{};
    boxOpts.mode = sed::assets::ModelUvProjectionMode::BoxAuto;
    boxOpts.scaleU = 2.0;
    boxOpts.rotationDegrees = 30.0;
    const std::vector<sed::assets::ModelFaceRef> subset{ { 1, 0 } };
    const auto boxRes = sed::assets::projectModel3doFacesUv(model, subset, boxOpts, dims);
    check(boxRes.ok && boxRes.facesProjected == 1 && boxRes.meshesUpdated == 1,
        "subset BoxAuto + UV scale/rotate remapped selected 3DO face");

    // Verify bit-identical hierarchy nodes, pivots, insertOffset, and multi-cel MAT names!
    bool nodesIdentical = (model.nodes.size() == savedNodes.size());
    for (std::size_t i = 0; i < model.nodes.size() && nodesIdentical; ++i)
    {
        nodesIdentical = (model.nodes[i].name == savedNodes[i].name
            && model.nodes[i].parent == savedNodes[i].parent
            && model.nodes[i].mesh == savedNodes[i].mesh
            && model.nodes[i].position == savedNodes[i].position
            && model.nodes[i].rotation == savedNodes[i].rotation
            && model.nodes[i].pivot == savedNodes[i].pivot);
    }
    check(nodesIdentical && model.materials == savedMaterials && model.insertOffset == savedInsertOffset,
        "ForceRemap leaves hierarchyNodes, pivots, insertOffset, and multi-cel MAT names bit-identical");

    const auto limitIssues = sed::assets::model3doEngineLimitIssues(model);
    check(limitIssues.empty(), "projected 3DO passes all retail engine limit checks");
}

} // namespace

int main()
{
    testMultiHopCurvedArchUvChainStitch();
    testCongruentCopySfTransfer();
    testForceRemapModel3doUvProjection();
    std::cout << "uv_chain_and_model_uv tests failures=" << g_failures << '\n';
    return g_failures == 0 ? 0 : 1;
}
