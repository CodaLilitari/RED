#include "sed/level/static_thing_and_headroom.hpp"

#include "sed/assets/3do.hpp"
#include "sed/assets/resource_locator.hpp"
#include "sed/assets/tpl.hpp"
#include "sed/level.hpp"
#include "sed/level/build.hpp"
#include "sed/level/geometry.hpp"
#include "sed/level/thing.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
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

sed::Level makeLargeHallLevel()
{
    sed::Level level{};
    level.kind = sed::ProjectType::JKDF2;
    level.materials = { "dflt.mat", "stone.mat", "trim.mat" };
    const sed::Sector cube = sed::level::makeSectorPrimitiveShape(level.kind, sed::level::SectorPrimitive::Cube);
    (void)sed::level::levelCreateSectorFromShapeBox(level, cube, sed::TVector{ -20.0, -20.0, 0.0 }, sed::TVector{ 20.0, 20.0, 6.0 });
    return level;
}

sed::assets::Model3do makeQuadBlock3do(const std::string& matName, const double halfExtent)
{
    sed::assets::Model3do m{};
    m.version = 2.1;
    m.geosetCount = 1;
    m.hierarchyTransformsApplied = false;
    m.materials = { matName };
    sed::assets::Model3doMesh mesh{};
    mesh.name = "block";
    mesh.geo = 4;
    mesh.light = 3;
    mesh.tex = 1;
    // 8 vertices of a small box
    const double h = halfExtent;
    mesh.vertices = {
        { -h, -h, -h, { 0.8f, 0.8f, 0.8f, 1.0f } },
        {  h, -h, -h, { 0.8f, 0.8f, 0.8f, 1.0f } },
        {  h,  h, -h, { 0.8f, 0.8f, 0.8f, 1.0f } },
        { -h,  h, -h, { 0.8f, 0.8f, 0.8f, 1.0f } },
        { -h, -h,  h, { 1.0f, 1.0f, 1.0f, 1.0f } },
        {  h, -h,  h, { 1.0f, 1.0f, 1.0f, 1.0f } },
        {  h,  h,  h, { 1.0f, 1.0f, 1.0f, 1.0f } },
        { -h,  h,  h, { 1.0f, 1.0f, 1.0f, 1.0f } },
    };
    mesh.vertexNormals = {
        { 0.0, 0.0, -1.0 }, { 0.0, 0.0, -1.0 }, { 0.0, 0.0, -1.0 }, { 0.0, 0.0, -1.0 },
        { 0.0, 0.0,  1.0 }, { 0.0, 0.0,  1.0 }, { 0.0, 0.0,  1.0 }, { 0.0, 0.0,  1.0 },
    };
    mesh.texVertices = {
        { 0.0, 0.0 }, { 1.0, 0.0 }, { 1.0, 1.0 }, { 0.0, 1.0 },
    };
    auto addFace = [&](int a, int b, int c, int d, sed::TVector n) {
        sed::assets::Model3doFace f{};
        f.material = 0;
        f.geo = 4;
        f.light = 3;
        f.tex = 1;
        f.vertices = { a, b, c, d };
        f.texVertices = { 0, 1, 2, 3 };
        mesh.faces.push_back(std::move(f));
        mesh.faceNormals.push_back(n);
    };
    addFace(4, 5, 6, 7, { 0.0, 0.0, 1.0 });
    addFace(0, 3, 2, 1, { 0.0, 0.0, -1.0 });
    addFace(0, 1, 5, 4, { 0.0, -1.0, 0.0 });
    addFace(1, 2, 6, 5, { 1.0, 0.0, 0.0 });
    addFace(2, 3, 7, 6, { 0.0, 1.0, 0.0 });
    addFace(3, 0, 4, 7, { -1.0, 0.0, 0.0 });

    const double r = std::sqrt(3.0 * h * h);
    mesh.radius = r;
    mesh.authoredRadius = r;
    m.meshes.push_back(std::move(mesh));

    sed::assets::Model3doNode root{};
    root.id = 0;
    root.type = 1;
    root.mesh = 0;
    root.parent = -1;
    root.name = "block";
    m.nodes.push_back(std::move(root));
    m.radius = r;
    m.authoredModelRadius = r;
    return m;
}

void writeTextFile(const std::filesystem::path& p, const std::string& content)
{
    std::filesystem::create_directories(p.parent_path());
    std::ofstream out(p, std::ios::binary | std::ios::trunc);
    out << content;
}

void testRuntimeHeadroomAndTemplateDrift()
{
    const std::filesystem::path tmpDir = std::filesystem::temp_directory_path() / "sed_headroom_test";
    std::error_code ec{};
    std::filesystem::remove_all(tmpDir, ec);
    std::filesystem::create_directories(tmpDir / "cog");

    writeTextFile(tmpDir / "cog" / "spawner.cog",
        "symbols\nmessage startup\ntemplate proj=+laserbolt local\nthing ghost local\nend\ncode\nstartup:\n"
        "   dummy = CreateThing(proj, ghost);\n"
        "   dummy = FireProjectile(ghost, proj, -1, 0, '0 0 0', '0 0 0', 1.0, 0, 0.0, 0.0);\n"
        "   return;\nend\n");

    sed::assets::ResourceLocator locator{};
    locator.addRoot(tmpDir);

    sed::assets::Templates catalog{};
    {
        sed::ThingTemplate decor{};
        decor.name = "_decor";
        decor.values = { sed::deserializeTplValue("type", "cog"), sed::deserializeTplValue("move", "none") };
        catalog.addOrUpdate(decor, true);

        sed::ThingTemplate raillight{};
        raillight.name = "raillight";
        raillight.parent = "_decor";
        raillight.values = {
            sed::deserializeTplValue("model3d", "rail.3do"),
            sed::deserializeTplValue("cog", "00_raillight.cog"),
        };
        catalog.addOrUpdate(raillight, true);
    }

    // Case 1: 408 placed + 256 extra = 664 header -> triggers retail 639 error, clean on OpenJKDF2, repairs to 639!
    {
        sed::Level level = makeLargeHallLevel();
        level.exportBufferExtras.things = 256u;
        for ( int i = 0; i < 408; ++i )
        {
            sed::Thing th{};
            th.sector = 0;
            th.templateName = "_decor";
            level.things.push_back(std::move(th));
        }
        sed::Cog cog{};
        cog.name = "spawner.cog";
        level.cogs.push_back(std::move(cog));

        // Embedded template dropping `cog=00_raillight.cog`
        sed::ThingTemplate embeddedRail{};
        embeddedRail.name = "raillight";
        embeddedRail.parent = "_decor";
        embeddedRail.values = { sed::deserializeTplValue("model3d", "rail.3do") };
        level.templates.push_back(std::move(embeddedRail));

        sed::level::RuntimeHeadroomOptions retailOpts{};
        retailOpts.retailProfile = true;
        retailOpts.resources = &locator;
        const auto retailRep = sed::level::auditRuntimeThingAndPoolHeadroom(level, &catalog, retailOpts);
        check(retailRep.exportedWorldThingsHeader == 664u, "headroom: exported header is 408 + 256 = 664");
        check(retailRep.hasErrors(), "headroom: 664 World things triggers retail error");
        check(retailRep.hasFinding("world_things_header_exceeds_retail_639"), "headroom: flags world_things_header_exceeds_retail_639");
        check(retailRep.hasFinding("embedded_template_script_or_ai_drift"), "headroom: flags raillight cog= drift");
        check(retailRep.cogDynamicSpawnerCalls == 2u, "headroom: counts CreateThing + FireProjectile spawner calls");

        sed::level::RuntimeHeadroomOptions portOpts = retailOpts;
        portOpts.retailProfile = false;
        const auto portRep = sed::level::auditRuntimeThingAndPoolHeadroom(level, &catalog, portOpts);
        check(!portRep.hasErrors(), "headroom: OpenJKDF2 profile permits >639 World things without error");

        const bool clamped = sed::level::levelClampRetailWorldThingsBuffer(level);
        check(clamped && level.exportBufferExtras.things == 231u, "headroom: clamps exportBufferExtras.things to 231 (639 total)");
        const auto fixedRep = sed::level::auditRuntimeThingAndPoolHeadroom(level, &catalog, retailOpts);
        check(!fixedRep.hasErrors() && fixedRep.exportedWorldThingsHeader == 639u, "headroom: repaired header passes retail 639 audit");
    }

    // Case 2: 500 Hard-mode things (200 flagged TF_NOEASY = 0x1000) -> Easy=300, Hard=500 -> low_dynamic_spawn_headroom (< 200)
    {
        sed::Level level = makeLargeHallLevel();
        level.exportBufferExtras.things = 139u; // 639 total
        for ( int i = 0; i < 500; ++i )
        {
            sed::Thing th{};
            th.sector = 0;
            th.templateName = "_decor";
            if ( i >= 300 )
            {
                th.values.push_back(sed::deserializeTplValue("thingflags", "0x1000")); // TF_NOEASY
            }
            level.things.push_back(std::move(th));
        }
        const auto rep = sed::level::auditRuntimeThingAndPoolHeadroom(level, &catalog);
        check(rep.activeEasy == 300u && rep.activeHard == 500u, "headroom: per-difficulty Easy=300 and Hard=500 counts exact");
        check(rep.effectiveDynamicHeadroom == 139u, "headroom: effective dynamic headroom is 639 - 500 = 139");
        check(rep.hasFinding("low_dynamic_spawn_headroom"), "headroom: < 200 dynamic headroom triggers warning");
    }

    std::filesystem::remove_all(tmpDir, ec);
}

void testStaticThingMerger850AndCogSchemaRenumber()
{
    const std::filesystem::path tmpDir = std::filesystem::temp_directory_path() / "sed_static_merge_test";
    std::error_code ec{};
    std::filesystem::remove_all(tmpDir, ec);
    std::filesystem::create_directories(tmpDir / "3do");
    std::filesystem::create_directories(tmpDir / "cog");

    const sed::assets::Model3do colModel = makeQuadBlock3do("stone.mat", 0.15);
    const sed::assets::Model3do visModel = makeQuadBlock3do("trim.mat", 0.10);
    writeTextFile(tmpDir / "3do" / "pillar_seg.3do", sed::assets::saveTo3DO(colModel));
    writeTextFile(tmpDir / "3do" / "trim_seg.3do", sed::assets::saveTo3DO(visModel));
    writeTextFile(tmpDir / "cog" / "door_watch.cog",
        "symbols\n"
        "message startup\n"
        "int magic_num=851\n"
        "surface door_surf\n"
        "sector hall_sec\n"
        "thing guard_a\n"
        "thing guard_b\n"
        "flex speed=4.0\n"
        "end\n"
        "code\n"
        "startup:\n"
        "   return;\n"
        "end\n");

    sed::assets::ResourceLocator locator{};
    locator.addRoot(tmpDir);

    sed::assets::Templates templates{};
    {
        sed::ThingTemplate walk{};
        walk.name = "_walkstruct";
        walk.values = {
            sed::deserializeTplValue("type", "cog"),
            sed::deserializeTplValue("move", "none"),
            sed::deserializeTplValue("collide", "3"),
        };
        templates.addOrUpdate(walk, true);

        sed::ThingTemplate gdecor{};
        gdecor.name = "_ghostdecor";
        gdecor.values = {
            sed::deserializeTplValue("type", "cog"),
            sed::deserializeTplValue("move", "none"),
            sed::deserializeTplValue("collide", "0"),
        };
        templates.addOrUpdate(gdecor, true);

        sed::ThingTemplate pillar{};
        pillar.name = "pillar_seg";
        pillar.parent = "_walkstruct";
        pillar.values = {
            sed::deserializeTplValue("model3d", "pillar_seg.3do"),
            sed::deserializeTplValue("thingflags", "0x48"),
        };
        templates.addOrUpdate(pillar, true);

        sed::ThingTemplate trim{};
        trim.name = "trim_seg";
        trim.parent = "_ghostdecor";
        trim.values = {
            sed::deserializeTplValue("model3d", "trim_seg.3do"),
            sed::deserializeTplValue("thingflags", "0x0"),
        };
        templates.addOrUpdate(trim, true);

        sed::ThingTemplate guard{};
        guard.name = "stormtrooper";
        guard.values = {
            sed::deserializeTplValue("type", "actor"),
            sed::deserializeTplValue("move", "physics"),
            sed::deserializeTplValue("collide", "1"),
        };
        templates.addOrUpdate(guard, true);
    }

    sed::Level level = makeLargeHallLevel();
    level.exportBufferExtras.things = 256u;

    // Preserve a script-spawned projectile template in level.templates even though 0 Things use it directly!
    {
        sed::ThingTemplate bolt{};
        bolt.name = "+laserbolt";
        bolt.values = { sed::deserializeTplValue("type", "weapon") };
        level.templates.push_back(std::move(bolt));
    }

    // Thing 0: scripted actor
    {
        sed::Thing g0{};
        g0.sector = 0;
        g0.templateName = "stormtrooper";
        g0.x = -15.0;
        g0.y = -15.0;
        g0.z = 1.0;
        level.things.push_back(std::move(g0));
    }

    // Capture reference world-space vertices + UVs + normals + colors of all 850 static Things before merge!
    struct WorldVertSample
    {
        sed::TVector pos{};
        sed::TVector normal{};
        sed::ColorF color{};
    };
    std::vector<WorldVertSample> expectedColVerts{};
    std::vector<WorldVertSample> expectedVisVerts{};

    for ( int i = 0; i < 850; ++i )
    {
        sed::Thing st{};
        st.sector = 0;
        const bool isCol = (i < 425);
        st.templateName = isCol ? "pillar_seg" : "trim_seg";
        const int gx = i % 25;
        const int gy = i / 25;
        st.x = -12.0 + 1.0 * static_cast<double>(gx);
        st.y = -16.0 + 0.9 * static_cast<double>(gy);
        st.z = isCol ? 1.0 : 4.5;
        st.yaw = static_cast<double>((i * 15) % 360);
        st.pch = static_cast<double>((i % 3) * 5);

        sed::VecRotData rot{};
        sed::calcRotVecData(rot, st.pch, st.yaw, st.rol);
        const auto& srcMesh = (isCol ? colModel : visModel).meshes[0];
        for ( std::size_t vi = 0; vi < srcMesh.vertices.size(); ++vi )
        {
            sed::TVector p{ srcMesh.vertices[vi].x, srcMesh.vertices[vi].y, srcMesh.vertices[vi].z };
            sed::rotVecByData(p, rot);
            p = p + sed::TVector{ st.x, st.y, st.z };
            sed::TVector n = srcMesh.vertexNormals[vi];
            sed::rotVecByData(n, rot);
            (isCol ? expectedColVerts : expectedVisVerts).push_back({ p, n, srcMesh.vertices[vi].color });
        }

        level.things.push_back(std::move(st));
    }

    // Thing 851: second scripted actor at the tail so its index shifts dramatically after compacting 850 static Things!
    {
        sed::Thing g1{};
        g1.sector = 0;
        g1.templateName = "stormtrooper";
        g1.x = 15.0;
        g1.y = 15.0;
        g1.z = 1.0;
        level.things.push_back(std::move(g1));
    }
    check(level.things.size() == 852u, "merge: starts with 852 Things (850 static + 2 scripted)");

    // Add a PlacedCog with UNTYPED raw JKL CogValues (`CogType::unk`) where `magic_num` is ALSO 851 (an `int`!)
    // and `guard_b` is 851 (a `thing`!). `magic_num` MUST remain 851 while `guard_b` MUST renumber to 1!
    {
        auto untypedVal = [](const std::string& s) {
            sed::CogValue cv{};
            cv.cogType = sed::CogType::unk;
            cv.type = sed::ValueType::str;
            cv.stringValue = s;
            return cv;
        };
        sed::Cog cog{};
        cog.name = "door_watch.cog";
        cog.values = {
            untypedVal("851"), // magic_num (int) -> MUST stay 851!
            untypedVal("2"),   // door_surf (surface) -> MUST stay 2!
            untypedVal("0"),   // hall_sec (sector) -> MUST stay 0!
            untypedVal("0"),   // guard_a (thing 0) -> stays 0
            untypedVal("851"), // guard_b (thing 851) -> MUST become 1!
            untypedVal("4.0"), // speed (flex) -> stays 4.0
        };
        level.cogs.push_back(std::move(cog));
    }

    // Explicit candidate refusal check when a COG-bound Thing (851) is requested
    {
        sed::level::StaticThingMergeOptions badOpts{};
        badOpts.explicitCandidateThings = { 1, 851 };
        const auto badPlan = sed::level::planStaticWorldThingMerge(level, templates, locator, badOpts);
        check(!badPlan.ok && badPlan.errorCode == "candidateThingCogBound",
            "merge: refuses explicit candidate Thing bound to a PlacedCog");
    }

    // Plan and apply full automatic static merge!
    sed::level::StaticThingMergeOptions opts{};
    opts.maxClusterRadius = 8.0;
    opts.maxVisualMembersPerCluster = 32u;
    const auto plan = sed::level::planStaticWorldThingMerge(level, templates, locator, opts);
    check(plan.ok, "merge: planStaticWorldThingMerge succeeds on 850 static Things");
    check(plan.mergedInputThingCount == 850u, "merge: all 850 static Things clustered while skipping 2 actors");
    check(plan.projectedThingCount <= 420u, "merge: 850 static Things merged well below <= 420 target");

    for ( const auto& cl : plan.clusters )
    {
        check(sed::level::sectorContainsPoint(level.sectors[0], cl.origin.x, cl.origin.y, cl.origin.z),
            "merge: every cluster origin stays strictly inside sector bounds");
        for ( const auto& mesh : cl.mergedModel.meshes )
        {
            check(mesh.vertices.size() <= sed::assets::kModel3doMaxMeshVertices
                && mesh.texVertices.size() <= sed::assets::kModel3doMaxMeshTextureVertices
                && mesh.faces.size() <= sed::assets::kModel3doMaxMeshFaces,
                "merge: every merged mesh honors <= 512 vertices, <= 768 TVs, <= 512 faces");
        }
    }

    const std::filesystem::path out3doDir = tmpDir / "merged_out";
    const auto receipt = sed::level::applyStaticWorldThingMerge(level, templates, plan, out3doDir, &locator);
    check(receipt.ok, "merge: applyStaticWorldThingMerge succeeds");
    check(level.things.size() == plan.projectedThingCount && level.things.size() <= 420u,
        "merge: compacted level Thing count matches plan and is <= 420");
    check(level.things.size() + level.exportBufferExtras.things <= 639u,
        "merge: exported World things header clamped <= 639");

    // Verify untyped PlacedCog Thing-slot renumbering vs int/surface/sector preservation!
    check(level.cogs[0].values[0].stringValue == "851", "merge: int parameter 851 left untouched");
    check(level.cogs[0].values[1].stringValue == "2", "merge: surface parameter left untouched");
    check(level.cogs[0].values[2].stringValue == "0", "merge: sector parameter left untouched");
    check(level.cogs[0].values[3].intValue == 0, "merge: guard_a Thing 0 preserved");
    check(level.cogs[0].values[4].intValue == 1 && level.cogs[0].values[4].stringValue == "1",
        "merge: guard_b Thing 851 renumbered to Thing 1 via .cog symbol schema");

    // Verify script-spawned `+laserbolt` template survived untouched!
    const bool hasLaserBolt = std::any_of(level.templates.begin(), level.templates.end(),
        [](const sed::ThingTemplate& t) { return t.name == "+laserbolt"; });
    check(hasLaserBolt, "merge: preserves unplaced script-spawned +laserbolt template");

    // Verify exact world-space vertex positions, normals, UVs, and vertex colors across all merged 3DO files (< 1e-6 JKU)!
    std::vector<WorldVertSample> actualColVerts{};
    std::vector<WorldVertSample> actualVisVerts{};
    for ( std::size_t ti = 2u; ti < level.things.size(); ++ti )
    {
        const sed::Thing& mth = level.things[ti];
        const sed::ThingTemplate* mtpl = templates.find(mth.templateName);
        check(mtpl != nullptr, "merge: merged template registered in Templates");
        if ( !mtpl )
        {
            continue;
        }
        std::string modelFile{};
        std::int32_t colMode = -1;
        for ( const auto& v : mtpl->values )
        {
            if ( v.name == "model3d" ) modelFile = v.stringValue;
            if ( v.name == "collide" ) colMode = static_cast<std::int32_t>(std::strtol(v.stringValue.c_str(), nullptr, 10));
        }
        sed::assets::Model3doLoadOptions loadOpts{};
        loadOpts.lod = 0;
        // For collide=3, retail sithCollide tests root-space mesh vertices directly (no HNode transform);
        // for collide=0, retail renderer applies HNode offsets!
        loadOpts.applyHierarchyTransforms = (colMode == 0);
        const sed::assets::Model3do diskModel = sed::assets::loadFrom3DO(out3doDir / modelFile, loadOpts);
        for ( const auto& mesh : diskModel.meshes )
        {
            check(mesh.texVertices.size() >= 4u
                && std::abs(mesh.texVertices[2].u - 1.0) < 1e-6
                && std::abs(mesh.texVertices[2].v - 1.0) < 1e-6,
                "merge: UVs preserved on round-tripped merged 3DO");
            for ( std::size_t vi = 0; vi < mesh.vertices.size(); ++vi )
            {
                const sed::TVector wp{
                    mesh.vertices[vi].x + mth.x,
                    mesh.vertices[vi].y + mth.y,
                    mesh.vertices[vi].z + mth.z,
                };
                (colMode == 3 ? actualColVerts : actualVisVerts).push_back({
                    wp,
                    mesh.vertexNormals[vi],
                    mesh.vertices[vi].color,
                });
            }
        }
    }

    auto sortVerts = [](std::vector<WorldVertSample>& v) {
        std::sort(v.begin(), v.end(), [](const WorldVertSample& a, const WorldVertSample& b) {
            if ( std::abs(a.pos.x - b.pos.x) > 1e-5 ) return a.pos.x < b.pos.x;
            if ( std::abs(a.pos.y - b.pos.y) > 1e-5 ) return a.pos.y < b.pos.y;
            return a.pos.z < b.pos.z;
        });
    };
    sortVerts(expectedColVerts);
    sortVerts(actualColVerts);
    sortVerts(expectedVisVerts);
    sortVerts(actualVisVerts);

    check(actualColVerts.size() == expectedColVerts.size(), "merge: collide=3 total vertex count preserved");
    check(actualVisVerts.size() == expectedVisVerts.size(), "merge: collide=0 total vertex count preserved");

    double maxPosErr = 0.0;
    double maxNormErr = 0.0;
    float maxLightErr = 0.0f;
    for ( std::size_t i = 0; i < std::min(expectedColVerts.size(), actualColVerts.size()); ++i )
    {
        maxPosErr = std::max(maxPosErr, expectedColVerts[i].pos.Distance(actualColVerts[i].pos));
        maxNormErr = std::max(maxNormErr, expectedColVerts[i].normal.Distance(actualColVerts[i].normal));
        maxLightErr = std::max(maxLightErr, std::abs(expectedColVerts[i].color.r - actualColVerts[i].color.r));
    }
    for ( std::size_t i = 0; i < std::min(expectedVisVerts.size(), actualVisVerts.size()); ++i )
    {
        maxPosErr = std::max(maxPosErr, expectedVisVerts[i].pos.Distance(actualVisVerts[i].pos));
        maxNormErr = std::max(maxNormErr, expectedVisVerts[i].normal.Distance(actualVisVerts[i].normal));
        maxLightErr = std::max(maxLightErr, std::abs(expectedVisVerts[i].color.r - actualVisVerts[i].color.r));
    }
    check(maxPosErr < 2e-5 && maxNormErr < 2e-5 && maxLightErr < 1e-5f,
        "merge: world-space vertex positions, normals, and lights preserved within 3DO ASCII precision");

    // Verify deleteThings-style refusal when deleting Thing 1 (referenced by guard_b) without forceUnbindDeleted!
    {
        std::vector<std::int32_t> deleteGuardB(level.things.size(), 0);
        for ( std::size_t i = 0; i < deleteGuardB.size(); ++i )
        {
            deleteGuardB[i] = (i == 1u) ? -1 : static_cast<std::int32_t>(i > 1u ? i - 1u : i);
        }
        const auto refusedDel = sed::level::renumberCogThingReferencesBySchema(level, deleteGuardB, &locator, false);
        check(!refusedDel.ok && refusedDel.errorCode == "referencedThingDeleted",
            "renumber: refuses deleting COG-referenced Thing when forceUnbindDeleted=false");
        const auto forcedDel = sed::level::renumberCogThingReferencesBySchema(level, deleteGuardB, &locator, true);
        check(forcedDel.ok && forcedDel.unboundSlotCount == 1u && level.cogs[0].values[4].intValue == -1,
            "renumber: unbinds deleted Thing to -1 when forceUnbindDeleted=true");
    }

    std::filesystem::remove_all(tmpDir, ec);
}

} // namespace

int main()
{
    testRuntimeHeadroomAndTemplateDrift();
    testStaticThingMerger850AndCogSchemaRenumber();
    if ( g_failures == 0 )
    {
        std::cout << "All static_thing_and_headroom tests passed.\n";
        return 0;
    }
    return 1;
}
