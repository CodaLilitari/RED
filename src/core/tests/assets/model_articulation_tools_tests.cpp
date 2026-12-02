#include "sed/assets/model_articulation_tools.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include "sed/assets/cog_compiler.hpp"
#include "sed/assets/cog_runtime.hpp"
#include "sed/assets/model_hierarchy.hpp"
#include "sed/assets/tpl.hpp"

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

sed::assets::Model3doMesh makeBoxMesh(
    const std::string& name,
    const sed::TVector& minCorner,
    const sed::TVector& maxCorner,
    const std::int32_t materialIdx = 0)
{
    sed::assets::Model3doMesh m{};
    m.name = name;
    m.geo = 4;
    m.light = 3;
    m.tex = 1;
    m.vertices = {
        { minCorner.x, minCorner.y, minCorner.z, sed::ColorWhite },
        { maxCorner.x, minCorner.y, minCorner.z, sed::ColorWhite },
        { maxCorner.x, maxCorner.y, minCorner.z, sed::ColorWhite },
        { minCorner.x, maxCorner.y, minCorner.z, sed::ColorWhite },
        { minCorner.x, minCorner.y, maxCorner.z, sed::ColorWhite },
        { maxCorner.x, minCorner.y, maxCorner.z, sed::ColorWhite },
        { maxCorner.x, maxCorner.y, maxCorner.z, sed::ColorWhite },
        { minCorner.x, maxCorner.y, maxCorner.z, sed::ColorWhite },
    };
    m.texVertices = {
        { 0.0f, 0.0f },
        { 1.0f, 0.0f },
        { 1.0f, 1.0f },
        { 0.0f, 1.0f },
    };
    const std::vector<std::vector<std::int32_t>> quads = {
        { 0, 3, 2, 1 },
        { 4, 5, 6, 7 },
        { 0, 1, 5, 4 },
        { 1, 2, 6, 5 },
        { 2, 3, 7, 6 },
        { 3, 0, 4, 7 },
    };
    for (const auto& q : quads)
    {
        sed::assets::Model3doFace f{};
        f.material = materialIdx;
        f.geo = 4;
        f.light = 3;
        f.tex = 1;
        f.vertices = q;
        f.texVertices = { 0, 1, 2, 3 };
        m.faces.push_back(f);
    }
    return m;
}

sed::assets::Model3do makeHipThighActor()
{
    sed::assets::Model3do model{};
    model.version = 2.1;
    model.geosetCount = 1;
    model.hierarchyTransformsApplied = false;
    model.insertOffset = { 0.0, 0.0, 0.12 };
    model.materials = { "armor.mat" };

    // Pelvis: z in [0.0, 0.16], x/y in [-0.06, 0.06].
    model.meshes.push_back(makeBoxMesh("pelvis", { -0.06, -0.06, 0.0 }, { 0.06, 0.06, 0.16 }));
    // Thigh: local z in [-0.20, 0.015] (overlaps pelvis by 0.015 JKU at rest!).
    model.meshes.push_back(makeBoxMesh("rthigh", { -0.045, -0.045, -0.20 }, { 0.045, 0.045, 0.015 }));

    sed::assets::Model3doNode root{};
    root.id = 0;
    root.type = 1;
    root.mesh = 0;
    root.parent = -1;
    root.position = { 0.0, 0.0, 0.25 };
    root.name = "k_pelvis";
    model.nodes.push_back(root);

    sed::assets::Model3doNode thigh{};
    thigh.id = 1;
    thigh.type = 1;
    thigh.mesh = 1;
    thigh.parent = 0;
    thigh.position = { 0.0, 0.0, 0.0 };
    thigh.name = "k_rthigh";
    model.nodes.push_back(thigh);

    model.radius = sed::assets::computeModel3doVertexReach(model, 0);
    model.authoredModelRadius = model.radius;
    return model;
}

void testJointSeamToEndAndFillerPlug()
{
    sed::assets::Model3do model = makeHipThighActor();

    // Build a 10-frame walk cycle where frames 0..9 stay overlapping (z >= -0.012, overlap >= 0.003 JKU),
    // while the wrap segment [9 -> 10] pulls the thigh down to z = -0.045 at frame 10 (0.030 JKU daylight gap!).
    sed::assets::KeyFile walk = sed::assets::keyFromModel(model, 10, 20.0);
    // Track 1 is k_rthigh:
    sed::assets::KeyEntry e9{};
    e9.frame = 9.0;
    e9.position = { 0.0, 0.0, -0.012 };
    e9.dPosition = { 0.0, 0.0, -0.033 }; // reaches z = -0.045 at frame 10.0!
    e9.flags = 1u;
    walk.nodes[1].entries[0].dPosition = { 0.0, 0.0, -0.012 / 9.0 };
    walk.nodes[1].entries[0].flags = 1u;
    walk.nodes[1].entries.push_back(e9);

    const std::vector<sed::assets::NamedKeyFile> keys = { { "walk.key", walk } };

    sed::assets::JointSeamAuditOptions optNoEnd{};
    optNoEnd.toEnd = false;
    optNoEnd.minGapWidth = 0.005;
    const auto reportNoEnd = sed::assets::auditModelJointSeams(model, keys, optNoEnd);
    check(!reportNoEnd.hasGaps(), "seam-audit: toEnd=false stops at frame 9 before wrap pull-out gap");

    sed::assets::JointSeamAuditOptions optToEnd{};
    optToEnd.toEnd = true;
    optToEnd.minGapWidth = 0.005;
    const auto reportToEnd = sed::assets::auditModelJointSeams(model, keys, optToEnd);
    check(reportToEnd.hasGaps() && reportToEnd.findings.size() == 1,
        "seam-audit: toEnd=true detects hip/thigh daylight slit at wrap pose");
    if (!reportToEnd.findings.empty())
    {
        check(std::abs(reportToEnd.findings[0].worstFrame - 10.0) < 1e-6,
            "seam-audit: worst gap localized to wrap frame 10");
        check(std::abs(reportToEnd.findings[0].maxGapWidth - 0.030) < 2e-3,
            "seam-audit: analytical gap width matches 0.030 JKU separation");
        check(reportToEnd.findings[0].openAzimuthCount >= 8,
            "seam-audit: daylight gap open across multiple azimuths");
    }

    // Insert convex socket filler plug and verify gap is completely sealed.
    sed::assets::JointPlugOptions plugOpts{};
    plugOpts.sides = 8;
    plugOpts.radius = 0.05;
    plugOpts.halfDepth = 0.05;
    const auto plugRes = sed::assets::insertJointSeatFillerPlug(model, 0, 1, plugOpts);
    check(plugRes.ok(), "plug: insertJointSeatFillerPlug succeeds within 512v/512f limits");
    check(sed::assets::model3doEngineLimitIssues(model).empty(), "plug: model respects all retail 3DO limits");

    const auto reportAfterPlug = sed::assets::auditModelJointSeams(model, keys, optToEnd);
    check(!reportAfterPlug.hasGaps(), "plug: convex socket cap seals hip/thigh daylight slit");

    // Verify 512-vertex cap refusal leaves model completely untouched!
    sed::assets::Model3do nearCapModel = makeHipThighActor();
    while (nearCapModel.meshes[0].vertices.size() < 504)
    {
        nearCapModel.meshes[0].vertices.push_back({ 0.0, 0.0, 0.05, sed::ColorWhite });
    }
    const std::size_t vertsBefore = nearCapModel.meshes[0].vertices.size();
    const std::size_t facesBefore = nearCapModel.meshes[0].faces.size();
    const auto refused = sed::assets::insertJointSeatFillerPlug(nearCapModel, 0, 1, plugOpts); // 504 + 16 = 520 > 512
    check(!refused.ok(), "plug: refuses cleanly when parent mesh would exceed 512-vertex retail limit");
    check(nearCapModel.meshes[0].vertices.size() == vertsBefore
            && nearCapModel.meshes[0].faces.size() == facesBefore,
        "plug: refused 512-vertex cap leaves parent mesh untouched");
}

void testActorStanceFloorReanchorInvariance()
{
    sed::assets::Model3do model = makeHipThighActor();
    sed::assets::KeyFile anim = sed::assets::keyFromModel(model, 12, 20.0);
    // Author 3 distinct poses at frames 0, 5, 11 with root bobbing & limb swing.
    anim.nodes[0].entries[0].position = { 0.02, -0.01, 0.25 };
    anim.nodes[0].entries[0].rotation = { 5.0, 25.0, -3.0 };
    sed::assets::KeyEntry rootMid{};
    rootMid.frame = 5.0;
    rootMid.position = { -0.03, 0.04, 0.29 };
    rootMid.rotation = { -8.0, 40.0, 6.0 };
    anim.nodes[0].entries.push_back(rootMid);
    sed::assets::KeyEntry rootEnd{};
    rootEnd.frame = 11.0;
    rootEnd.position = { 0.01, 0.02, 0.23 };
    rootEnd.rotation = { 2.0, -15.0, 1.0 };
    anim.nodes[0].entries.push_back(rootEnd);

    sed::assets::KeyEntry thighMid{};
    thighMid.frame = 6.0;
    thighMid.position = { 0.0, 0.01, 0.0 };
    thighMid.rotation = { 35.0, 0.0, 5.0 };
    anim.nodes[1].entries.push_back(thighMid);
    (void)sed::assets::keyComputeDeltas(anim);

    constexpr double kFloorZ = 1.75;
    const std::vector<double> sampleFrames = { 0.0, 5.0, 9.5 };

    auto captureWorldVerts = [&](const sed::assets::Model3do& m, const sed::assets::KeyFile& k, const double frame) {
        const sed::TVector thingOrigin{ 3.0, -2.0, kFloorZ + m.insertOffset.z };
        const sed::TMatrix43 thingWorld = sed::TMatrix43::Create(thingOrigin, { 0.0, 37.0, 0.0 });
        const auto meshMats = sed::assets::evaluatePosedModelMeshMatrices(m, &k, frame, false);
        std::vector<sed::TVector> out;
        for (std::size_t n = 0; n < m.nodes.size(); ++n)
        {
            const std::int32_t mi = m.nodes[n].mesh;
            if (mi < 0)
            {
                continue;
            }
            for (const auto& v : m.meshes[static_cast<std::size_t>(mi)].vertices)
            {
                const sed::TVector localP = meshMats[n].TransformPoint({ v.x, v.y, v.z });
                out.push_back(thingWorld.TransformPoint(localP));
            }
        }
        return out;
    };

    std::vector<std::vector<sed::TVector>> beforePoses;
    for (const double f : sampleFrames)
    {
        beforePoses.push_back(captureWorldVerts(model, anim, f));
    }

    std::vector<sed::assets::KeyFile> keySpan = { anim };
    const auto stanceRes = sed::assets::reanchorActorOriginToFloor(model, keySpan, 0.265);
    check(stanceRes.ok(), "stance: reanchorActorOriginToFloor succeeds");
    check(std::abs(model.insertOffset.z - 0.265) < 1e-12, "stance: insertOffset.z updated to standHeight");

    for (std::size_t p = 0; p < sampleFrames.size(); ++p)
    {
        const auto afterVerts = captureWorldVerts(model, keySpan[0], sampleFrames[p]);
        check(afterVerts.size() == beforePoses[p].size(), "stance: vertex count preserved");
        double maxErr = 0.0;
        for (std::size_t i = 0; i < afterVerts.size(); ++i)
        {
            maxErr = std::max(maxErr, afterVerts[i].Distance(beforePoses[p][i]));
        }
        check(maxErr < 1e-6, "stance: world-space posed vertices invariant (< 1e-6 JKU) across pose " + std::to_string(p));
    }
}

void testCompanionSplit78NodesAndCogVerification()
{
    // Build a 78-node articulated droid rig (exceeding retail sithPuppet's 64-HNode limit!).
    sed::assets::Model3do droid{};
    droid.version = 2.1;
    droid.geosetCount = 1;
    droid.hierarchyTransformsApplied = false;
    droid.insertOffset = { 0.0, 0.0, 0.15 };
    droid.materials = { "droid_hull.mat", "droid_gun.mat" };

    constexpr int kNodeCount = 78;
    for (int i = 0; i < kNodeCount; ++i)
    {
        droid.meshes.push_back(makeBoxMesh(
            "part" + std::to_string(i),
            { -0.02, -0.02, -0.02 },
            { 0.02, 0.02, 0.02 },
            i % 2));

        sed::assets::Model3doNode node{};
        node.id = i;
        node.type = 1;
        node.mesh = i;
        if (i == 0)
        {
            node.parent = -1;
            node.position = { 0.0, 0.0, 0.30 };
        }
        else if (i <= 6)
        {
            // 6 main limb roots under torso (0).
            node.parent = 0;
            node.position = { 0.08 * static_cast<double>(i - 3), 0.05, 0.0 };
        }
        else
        {
            // Branching articulated chains of depth <= 13 under the 6 limbs.
            node.parent = i - 6;
            node.position = { 0.0, 0.04, -0.03 };
        }
        // Put leaf node 77 near +89 deg pitch to exercise 24-cube-turn gimbal stabilization!
        node.rotation = (i == 77)
            ? sed::TVector{ 89.0, 15.0, 0.0 }
            : sed::TVector{ static_cast<double>((i * 7) % 25), static_cast<double>((i * 13) % 40), 0.0 };
        node.pivot = { 0.005, -0.005, 0.01 };
        node.name = "n_" + std::to_string(i);
        droid.nodes.push_back(node);
    }
    droid.radius = sed::assets::computeModel3doVertexReach(droid, 0);
    droid.authoredModelRadius = droid.radius;

    // Verify hierarchy link auditor flags the >64-HNode limit!
    const auto linkIssues = sed::assets::auditModel3doHierarchyLinks(droid);
    bool flagged64 = false;
    for (const auto& iss : linkIssues)
    {
        if (iss.code == "exceeds_retail_puppet_64_nodes")
        {
            flagged64 = true;
        }
    }
    check(flagged64, "hierarchy-links: 78-node rig flagged as exceeding retail 64-HNode puppet limit");

    // Build an animated KEY with markers and multi-frame rotations across all 78 nodes.
    sed::assets::KeyFile anim = sed::assets::keyFromModel(droid, 16, 24.0);
    anim.markers.push_back({ 4.0, 1 });
    anim.markers.push_back({ 12.0, 2 });
    for (int i = 0; i < kNodeCount; ++i)
    {
        sed::assets::KeyEntry mid{};
        mid.frame = 8.0;
        mid.position = droid.nodes[static_cast<std::size_t>(i)].position + sed::TVector{ 0.0, 0.005, 0.002 };
        mid.rotation = (i == 77)
            ? sed::TVector{ 88.5, 35.0, 10.0 }
            : droid.nodes[static_cast<std::size_t>(i)].rotation + sed::TVector{ 12.0, -18.0, 6.0 };
        anim.nodes[static_cast<std::size_t>(i)].entries.push_back(mid);
    }
    (void)sed::assets::keyComputeDeltas(anim);

    sed::assets::PupFile pup{};
    pup.keys = { "droid_walk.key" };
    pup.bindings = { { "stand", "droid_walk.key" }, { "walk", "droid_walk.key" } };

    const std::vector<sed::assets::NamedKeyFile> namedKeys = { { "droid_walk.key", anim } };
    sed::assets::CompanionSplitOptions splitOpts{};
    splitOpts.baseName = "droideka";
    splitOpts.maxNodesPerPart = 64;
    splitOpts.stabilizeGimbalLock = false;

    const auto splitRes = sed::assets::splitCompanionModel3do(droid, &pup, namedKeys, splitOpts);
    check(splitRes.ok(), "companion-split: 78-node rig splits cleanly");
    if (!splitRes.ok())
    {
        return;
    }
    const sed::assets::CompanionModelBundle& bundle = splitRes.value();

    check(bundle.companions.size() == 1, "companion-split: 78 nodes partition into primary + 1 companion (2 parts)");
    check(bundle.primary.model.nodes.size() <= 64, "companion-split: primary has <= 64 HNodes");
    check(bundle.companions[0].model.nodes.size() <= 64, "companion-split: companion 0 has <= 64 HNodes");

    // Also verify optional 24-cube-turn Euler rest-frame search clears near-90-deg gimbal lock while preserving keyframe poses!
    {
        sed::assets::CompanionSplitOptions gimbalOpts = splitOpts;
        gimbalOpts.stabilizeGimbalLock = true;
        const auto gimbalRes = sed::assets::splitCompanionModel3do(droid, &pup, namedKeys, gimbalOpts);
        check(gimbalRes.ok() && gimbalRes->stabilizedNodes >= 1
                && gimbalRes->minPitchClearanceFromGimbalDeg > 5.0,
            "companion-split: 24-cube-turn search cleared gimbal lock by > 5 deg");
    }

    // Markers preserved on primary and omitted on companion.
    check(bundle.primary.keys.size() == 1 && bundle.primary.keys[0].key.markers.size() == 2,
        "companion-split: primary KEY retains animation markers");
    check(bundle.companions[0].keys.size() == 1 && bundle.companions[0].keys[0].key.markers.empty(),
        "companion-split: companion KEY omits duplicate markers");

    // Verify serialized 3DOs round-trip cleanly via loadFrom3DO!
    {
        std::istringstream pIn(bundle.primary.model3doText);
        const auto pReloaded = sed::assets::loadFrom3DO(pIn, { .applyHierarchyTransforms = false });
        check(pReloaded.nodes.size() == bundle.primary.model.nodes.size(), "companion-split: primary 3DO text round-trips");

        std::istringstream cIn(bundle.companions[0].model3doText);
        const auto cReloaded = sed::assets::loadFrom3DO(cIn, { .applyHierarchyTransforms = false });
        check(cReloaded.nodes.size() == bundle.companions[0].model.nodes.size(),
            "companion-split: companion 3DO text round-trips");
    }

    // Verify every single one of the 78 nodes' posed vertices matches the unsplit rig to < 1e-5 JKU!
    std::vector<int> ownerCount(kNodeCount, 0);
    for (const double frame : { 0.0, 4.0, 8.0, 11.5 })
    {
        const auto origMats = sed::assets::evaluatePosedModelMeshMatrices(droid, &anim, frame, false);
        const auto primMats = sed::assets::evaluatePosedModelMeshMatrices(
            bundle.primary.model, &bundle.primary.keys[0].key, frame, false);
        const auto compMats = sed::assets::evaluatePosedModelMeshMatrices(
            bundle.companions[0].model, &bundle.companions[0].keys[0].key, frame, false);

        double maxVertexDelta = 0.0;
        for (const std::int32_t origNode : bundle.primary.ownedOriginalNodes)
        {
            if (frame == 0.0)
            {
                ++ownerCount[static_cast<std::size_t>(origNode)];
            }
            const std::int32_t pNode = bundle.primary.originalToPartNode[static_cast<std::size_t>(origNode)];
            const auto& origMesh = droid.meshes[static_cast<std::size_t>(droid.nodes[static_cast<std::size_t>(origNode)].mesh)];
            const auto& partMesh = bundle.primary.model.meshes[static_cast<std::size_t>(
                bundle.primary.model.nodes[static_cast<std::size_t>(pNode)].mesh)];
            for (std::size_t v = 0; v < origMesh.vertices.size(); ++v)
            {
                const sed::TVector pOrig = origMats[static_cast<std::size_t>(origNode)].TransformPoint(
                    { origMesh.vertices[v].x, origMesh.vertices[v].y, origMesh.vertices[v].z });
                const sed::TVector pSplit = primMats[static_cast<std::size_t>(pNode)].TransformPoint(
                    { partMesh.vertices[v].x, partMesh.vertices[v].y, partMesh.vertices[v].z });
                maxVertexDelta = std::max(maxVertexDelta, pOrig.Distance(pSplit));
            }
        }
        for (const std::int32_t origNode : bundle.companions[0].ownedOriginalNodes)
        {
            if (frame == 0.0)
            {
                ++ownerCount[static_cast<std::size_t>(origNode)];
            }
            const std::int32_t cNode = bundle.companions[0].originalToPartNode[static_cast<std::size_t>(origNode)];
            const auto& origMesh = droid.meshes[static_cast<std::size_t>(droid.nodes[static_cast<std::size_t>(origNode)].mesh)];
            const auto& partMesh = bundle.companions[0].model.meshes[static_cast<std::size_t>(
                bundle.companions[0].model.nodes[static_cast<std::size_t>(cNode)].mesh)];
            for (std::size_t v = 0; v < origMesh.vertices.size(); ++v)
            {
                const sed::TVector pOrig = origMats[static_cast<std::size_t>(origNode)].TransformPoint(
                    { origMesh.vertices[v].x, origMesh.vertices[v].y, origMesh.vertices[v].z });
                const sed::TVector pSplit = compMats[static_cast<std::size_t>(cNode)].TransformPoint(
                    { partMesh.vertices[v].x, partMesh.vertices[v].y, partMesh.vertices[v].z });
                maxVertexDelta = std::max(maxVertexDelta, pOrig.Distance(pSplit));
            }
        }
        check(maxVertexDelta < 1e-5,
            "companion-split: posed world vertices match unsplit 78-node rig (< 1e-5 JKU) at frame " + std::to_string(frame));
    }

    bool partitionExact = true;
    for (const int c : ownerCount)
    {
        if (c != 1)
        {
            partitionExact = false;
        }
    }
    check(partitionExact, "companion-split: every original mesh node owned by exactly one split part");

    // Verify sync .cog compiles cleanly and runs startup + killed lifecycle in CogRuntime!
    const auto compiled = sed::assets::compileCog(
        bundle.syncCogName, bundle.syncCogText, sed::assets::CogPreflightTarget::jk);
    check(compiled.loads && compiled.count(sed::assets::CogDiagnosticSeverity::error) == 0
            && compiled.count(sed::assets::CogDiagnosticSeverity::warning) == 0,
        "companion-split: composite AttachThingToThingEx sync .cog compiles with 0 errors and 0 warnings");

    sed::assets::CogWorld world{};
    sed::assets::CogWorldThing primaryThing{};
    primaryThing.name = "droideka";
    primaryThing.templateName = "droideka";
    primaryThing.position = { 1.0, 2.0, 0.0 };
    primaryThing.sector = 0;
    world.things.push_back(primaryThing);
    world.sectors.push_back(sed::assets::CogWorldSector{});

    sed::assets::CogRuntime runtime(std::move(world), sed::assets::CogPreflightTarget::jk);
    std::string rtErr;
    const std::int32_t cogIdx = runtime.addCog(
        compiled,
        bundle.syncCogName,
        { { "primary", sed::assets::CogRuntimeValue::ofInt(0) } },
        rtErr);
    check(cogIdx >= 0 && rtErr.empty(), "companion-split: sync .cog loads into CogRuntime");
    runtime.startup();
    check(runtime.world().things.size() == 2, "companion-split: startup spawns companion Thing");
    runtime.damageThing(0, 200.0f);
    check(runtime.world().things[1].destroyed, "companion-split: killing primary destroys companion Thing");
}

} // namespace

int main()
{
    testJointSeamToEndAndFillerPlug();
    testActorStanceFloorReanchorInvariance();
    testCompanionSplit78NodesAndCogVerification();

    if (g_failures != 0)
    {
        std::cerr << g_failures << " test failure(s) in sed_model_articulation_tools_tests\n";
        return 1;
    }
    return 0;
}
