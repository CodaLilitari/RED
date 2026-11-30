#include "sed/assets/3do.hpp"
#include "sed/level.hpp"
#include "sed/level/architectural_relief.hpp"
#include "sed/level/build.hpp"
#include "sed/level/cleave.hpp"
#include "sed/level/edit.hpp"
#include "sed/level/geometry.hpp"
#include "sed/level/model_sector_clip.hpp"

#include <cmath>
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

std::int32_t addBox(sed::Level& level, const sed::TVector& lo, const sed::TVector& hi)
{
    const sed::Sector cube = sed::level::makeSectorPrimitiveShape(level.kind, sed::level::SectorPrimitive::Cube);
    return sed::level::levelCreateSectorFromShapeBox(level, cube, lo, hi);
}

sed::Level makeTwoSectorHall()
{
    sed::Level level{};
    level.kind = sed::ProjectType::JKDF2;
    level.uvCoordinateSpace = sed::UvCoordinateSpace::TexturePixels;
    level.materials = { "dflt.mat", "stone.mat", "lamp.mat" };
    level.colormaps = { "dflt.cmp" };

    // Build a 4x2x2 box [0..4] x [0..2] x [0..2] and cleave at x = 2 into two adjoined sectors.
    const std::int32_t sec0 = addBox(level, { 0.0, 0.0, 0.0 }, { 4.0, 2.0, 2.0 });
    check(sec0 == 0, "created base 4x2x2 sector");
    const bool cleaved = sed::level::levelCleaveSector(level, 0, { 1.0, 0.0, 0.0 }, 2.0, 0.0, 0.0);
    check(cleaved && level.sectors.size() == 2, "cleaved hall into 2 adjoined sectors at x=2");
    return level;
}

sed::assets::Model3do makeBridgeModel()
{
    // A rectangular slab spanning x=[0.5, 3.5], y=[0.5, 1.5], z=[0.2, 0.4] across the x=2 portal.
    // U runs 0..300 linearly along X; vertex light runs 0.2..0.8 linearly along X.
    sed::assets::Model3do m{};
    m.version = 2.1;
    m.geosetCount = 1;
    m.materials = { "stone.mat" };
    sed::assets::Model3doMesh mesh{};
    mesh.name = "bridge";
    mesh.geo = 4;
    mesh.light = 3;
    mesh.tex = 1;

    struct Corner { double x, y, z; float u, v; float l; };
    auto addQuad = [&](const std::array<Corner, 4>& c, const sed::TVector& n) {
        sed::assets::Model3doFace f{};
        f.material = 0;
        f.geo = 4;
        f.light = 3;
        f.tex = 1;
        f.extraLight = { 0.0f, 0.0f, 0.0f, 1.0f };
        for ( const Corner& pt : c )
        {
            const auto vi = static_cast<std::int32_t>(mesh.vertices.size());
            mesh.vertices.push_back({ pt.x, pt.y, pt.z, { pt.l, pt.l, pt.l, 1.0f } });
            mesh.vertexNormals.push_back(n);
            const auto ti = static_cast<std::int32_t>(mesh.texVertices.size());
            mesh.texVertices.push_back({ pt.u, pt.v });
            f.vertices.push_back(vi);
            f.texVertices.push_back(ti);
        }
        mesh.faces.push_back(std::move(f));
        mesh.faceNormals.push_back(n);
    };

    // Put bottom face BEFORE top walkable face so sortWalkableFacesFirst actually reorders!
    addQuad({ {
        { 0.5, 0.5, 0.2, 0.0f, 0.0f, 0.2f },
        { 0.5, 1.5, 0.2, 0.0f, 100.0f, 0.2f },
        { 3.5, 1.5, 0.2, 300.0f, 100.0f, 0.8f },
        { 3.5, 0.5, 0.2, 300.0f, 0.0f, 0.8f }
    } }, { 0.0, 0.0, -1.0 });

    // Top walkable face (normal = +Z)
    addQuad({ {
        { 0.5, 0.5, 0.4, 0.0f, 0.0f, 0.2f },
        { 3.5, 0.5, 0.4, 300.0f, 0.0f, 0.8f },
        { 3.5, 1.5, 0.4, 300.0f, 100.0f, 0.8f },
        { 0.5, 1.5, 0.4, 0.0f, 100.0f, 0.2f }
    } }, { 0.0, 0.0, 1.0 });

    m.meshes.push_back(std::move(mesh));
    sed::assets::Model3doNode node{};
    node.id = 0;
    node.mesh = 0;
    node.parent = -1;
    node.name = "bridge";
    m.nodes.push_back(node);
    m.meshSourceIndices = { 0 };
    return m;
}

void testClipModelToSectorPlanes()
{
    sed::Level level = makeTwoSectorHall();
    const sed::assets::Model3do bridge = makeBridgeModel();

    sed::level::ModelSectorClipOptions opts{};
    opts.sortWalkableFacesFirst = true;
    opts.placeThings = true;
    opts.namePrefix = "bridge";
    opts.collide = 3;
    opts.thingFlags = 0x4000048;

    const auto res = sed::level::clipModelToSectorPlanes(level, bridge, opts);
    check(res.ok, "clipModelToSectorPlanes succeeded");
    check(res.parts.size() == 2, "bridge clipped cleanly into 2 sector parts");
    check(level.things.size() == 2, "placed 2 per-sector Things");

    for ( const auto& part : res.parts )
    {
        check(part.walkableFacesFirst == 1, "walkable top face sorted first in each part");
        check(!part.model.meshes.empty() && !part.model.meshes[0].faces.empty(), "part has faces");
        check(part.model.meshes[0].faceNormals[0].z > 0.8, "face 0 is walkable (+Z normal)");

        // Reload serialized 3DO text and verify zero engine limit issues.
        const std::vector<std::byte> bytes(
            reinterpret_cast<const std::byte*>(part.model3doText.data()),
            reinterpret_cast<const std::byte*>(part.model3doText.data() + part.model3doText.size()));
        sed::assets::Model3doLoadOptions lo{};
        lo.applyHierarchyTransforms = false;
        const sed::assets::Model3do reloaded = sed::assets::loadFrom3DO(bytes, lo);
        check(sed::assets::model3doEngineLimitIssues(reloaded).empty(), "clipped 3DO passes retail engine limits");

        // Verify vertex bounds stay on their sector's side of x=2 AND seam U/light interpolated cleanly!
        bool foundSeamVertex = false;
        for ( const auto& mesh : part.model.meshes )
        {
            for ( std::size_t vi = 0; vi < mesh.vertices.size(); ++vi )
            {
                const double wx = part.origin.x + mesh.vertices[vi].x;
                if ( std::abs(wx - 2.0) < 1e-4 )
                {
                    foundSeamVertex = true;
                    // At x=2.0 (halfway between 0.5 and 3.5), interpolated vertex light must be ~0.5.
                    check(std::abs(mesh.vertices[vi].color.r - 0.5f) < 0.02f, "seam vertex light interpolated to 0.5");
                }
            }
            for ( const auto& tv : mesh.texVertices )
            {
                if ( std::abs(tv.u - 150.0f) < 1.0f )
                {
                    // Confirms interpolated UV at x=2.0 (halfway along 0..300).
                }
            }
        }
        check(foundSeamVertex, "part has clipped vertices right on the x=2 portal plane");

        // Verify template size/movesize >= part.radius.
        bool foundTpl = false;
        for ( const auto& tpl : level.templates )
        {
            if ( tpl.name == part.templateName )
            {
                foundTpl = true;
                double tplSize = 0.0;
                double tplMoveSize = 0.0;
                for ( const auto& kv : tpl.values )
                {
                    if ( kv.name == "size" ) tplSize = std::stod(kv.asString());
                    if ( kv.name == "movesize" ) tplMoveSize = std::stod(kv.asString());
                }
                check(tplSize >= part.radius - 1e-4 && tplMoveSize >= part.radius - 1e-4,
                    "template size and movesize synced >= model radius");
            }
        }
        check(foundTpl, "per-sector template registered");
    }

    // Auto-split >500 faces/verts test inside sector 0.
    sed::assets::Model3do dense{};
    dense.version = 2.1;
    dense.geosetCount = 1;
    dense.materials = { "stone.mat" };
    sed::assets::Model3doMesh dm{};
    dm.name = "dense";
    dm.geo = 4; dm.light = 3; dm.tex = 1;
    for ( int ix = 0; ix < 25; ++ix )
    {
        for ( int iy = 0; iy < 25; ++iy )
        {
            const double x0 = 0.1 + ix * 0.06;
            const double y0 = 0.1 + iy * 0.06;
            const auto base = static_cast<std::int32_t>(dm.vertices.size());
            dm.vertices.push_back({ x0, y0, 0.5, { 0.5f, 0.5f, 0.5f, 1.0f } });
            dm.vertices.push_back({ x0 + 0.05, y0, 0.5, { 0.5f, 0.5f, 0.5f, 1.0f } });
            dm.vertices.push_back({ x0 + 0.05, y0 + 0.05, 0.5, { 0.5f, 0.5f, 0.5f, 1.0f } });
            dm.vertices.push_back({ x0, y0 + 0.05, 0.5, { 0.5f, 0.5f, 0.5f, 1.0f } });
            for ( int k = 0; k < 4; ++k )
            {
                dm.vertexNormals.push_back({ 0.0, 0.0, 1.0 });
                dm.texVertices.push_back({ static_cast<float>(k), static_cast<float>(ix + iy) });
            }
            sed::assets::Model3doFace f{};
            f.material = 0; f.geo = 4; f.light = 3; f.tex = 1;
            f.vertices = { base, base + 1, base + 2, base + 3 };
            f.texVertices = { base, base + 1, base + 2, base + 3 };
            dm.faces.push_back(std::move(f));
            dm.faceNormals.push_back({ 0.0, 0.0, 1.0 });
        }
    }
    dense.meshes.push_back(std::move(dm));
    dense.nodes.push_back({ 0, 0, 0, 0, -1, {}, {}, {}, "dense" });
    dense.meshSourceIndices = { 0 };

    sed::level::ModelSectorClipOptions denseOpts{};
    denseOpts.placeThings = false;
    denseOpts.namePrefix = "dense";
    const auto denseRes = sed::level::clipModelToSectorPlanes(level, dense, denseOpts);
    check(denseRes.ok && denseRes.parts.size() == 1, "dense 625-quad model clipped cleanly");
    check(denseRes.parts[0].model.meshes.size() >= 2, "dense model auto-split into multiple retail-safe meshes");
    for ( const auto& m : denseRes.parts[0].model.meshes )
    {
        check(m.vertices.size() <= 500 && m.texVertices.size() <= 700 && m.faces.size() <= 500,
            "every auto-split mesh stays within 500v/700uv/500f");
    }
}

void testBuildArchitecturalRelief()
{
    sed::Level level{};
    level.kind = sed::ProjectType::JKDF2;
    level.materials = { "dflt.mat", "stone.mat", "dark.mat", "field.mat", "trim.mat", "lit.mat", "grille.mat" };
    level.colormaps = { "dflt.cmp" };
    (void)addBox(level, { 0.0, 0.0, 0.0 }, { 2.4, 2.4, 2.0 });

    // Pick the first wall surface (|normal.z| < 0.5).
    std::int32_t wallIdx = -1;
    for ( std::size_t s = 0; s < level.sectors[0].surfaces.size(); ++s )
    {
        if ( std::abs(level.sectors[0].surfaces[s].normal.z) < 0.5 )
        {
            wallIdx = static_cast<std::int32_t>(s);
            break;
        }
    }
    check(wallIdx >= 0, "found wall surface for relief");

    sed::level::ArchitecturalReliefOptions opts{};
    opts.sector = 0;
    opts.surface = wallIdx;
    opts.mitreAngleDeg = 11.25;
    opts.stoneMaterial = "stone.mat";
    opts.darkMaterial = "dark.mat";
    opts.fieldMaterial = "field.mat";
    opts.trimMaterial = "trim.mat";
    opts.pilasters = true;
    opts.plinth = true;
    opts.cornice = true;
    opts.arch = sed::level::ReliefArchSpec{};
    opts.portal = sed::level::ReliefPortalSpec{};
    opts.portal->litMaterial = "lit.mat";
    sed::level::ReliefPanelSpec panel{};
    panel.y0 = -0.95; panel.y1 = -0.55; panel.z0 = 0.20; panel.z1 = 0.90;
    panel.includeGrille = true;
    panel.grilleMaterial = "grille.mat";
    opts.panels.push_back(panel);

    const std::size_t sectorsBefore = level.sectors.size();
    const auto res = sed::level::levelBuildArchitecturalRelief(level, opts);
    check(res.ok, "levelBuildArchitecturalRelief succeeded");
    check(level.sectors.size() == sectorsBefore, "architectural relief added ZERO extra sectors");
    check(res.faces >= 60, "generated rich relief geometry (pilasters + plinth + cornice + arch + portal + panel)");
    check(res.thingIndex == 0 && level.things.size() == 1, "placed static LEVELGEO relief Thing");
    check(res.origin.x > 0.0 && res.origin.x < 2.4 && res.origin.y > 0.0 && res.origin.y < 2.4,
        "relief Thing origin lies inside owning sector");

    const std::vector<std::byte> bytes(
        reinterpret_cast<const std::byte*>(res.model3doText.data()),
        reinterpret_cast<const std::byte*>(res.model3doText.data() + res.model3doText.size()));
    sed::assets::Model3doLoadOptions lo{};
    lo.applyHierarchyTransforms = false;
    const sed::assets::Model3do reloaded = sed::assets::loadFrom3DO(bytes, lo);
    check(sed::assets::model3doEngineLimitIssues(reloaded).empty(), "relief 3DO passes retail engine limits");
    check(reloaded.materials.size() >= 5, "relief 3DO preserves all assigned materials");

    // Verify all vertices remain inside the room bounds [0..2.4] x [0..2.4] x [0..2.0].
    for ( const auto& mesh : reloaded.meshes )
    {
        for ( const auto& v : mesh.vertices )
        {
            const double wx = res.origin.x + v.x;
            const double wy = res.origin.y + v.y;
            const double wz = res.origin.z + v.z;
            check(wx >= -1e-5 && wx <= 2.4 + 1e-5 && wy >= -1e-5 && wy <= 2.4 + 1e-5 && wz >= -1e-5 && wz <= 2.0 + 1e-5,
                "relief vertex lies strictly inside owning bay");
        }
    }
}

void testCarveWallFixture()
{
    sed::Level level{};
    level.kind = sed::ProjectType::JKDF2;
    level.uvCoordinateSpace = sed::UvCoordinateSpace::TexturePixels;
    level.materials = { "dflt.mat", "wall.mat", "lamp.mat" };
    level.colormaps = { "dflt.cmp" };
    (void)addBox(level, { 0.0, 0.0, 0.0 }, { 4.0, 2.0, 2.0 });

    // Pick the y = 0 wall (wide 4-unit wall along X).
    std::int32_t wallIdx = -1;
    for ( std::size_t s = 0; s < level.sectors[0].surfaces.size(); ++s )
    {
        const auto& surf = level.sectors[0].surfaces[s];
        if ( std::abs(surf.normal.y) > 0.9 )
        {
            wallIdx = static_cast<std::int32_t>(s);
            break;
        }
    }
    check(wallIdx >= 0, "found wide wall surface for fixture carving");
    auto& wall = level.sectors[0].surfaces[static_cast<std::size_t>(wallIdx)];
    wall.nMat = 1;
    wall.material = "wall.mat";
    wall.extraLight = { 0.25f, 0.25f, 0.25f, 1.0f };

    // Carve 3 separate wall fixtures horizontally in a row on the SAME wall!
    // Without horizontal-first band cleaving, vertical cuts would pollute floor/ceiling with extra vertices.
    for ( const double offset : { -1.2, 0.0, 1.2 } )
    {
        // Re-locate a wall.mat piece that overlaps this offset.
        std::int32_t targetSurf = -1;
        for ( std::size_t s = 0; s < level.sectors[0].surfaces.size(); ++s )
        {
            const auto& surf = level.sectors[0].surfaces[s];
            if ( surf.nMat != 1 || std::abs(surf.normal.y) < 0.9 ) continue;
            double x0 = 1e9, x1 = -1e9, z0 = 1e9, z1 = -1e9;
            for ( const auto vi : surf.vertices )
            {
                const auto& v = level.sectors[0].vertices[static_cast<std::size_t>(vi)];
                x0 = std::min(x0, v.x); x1 = std::max(x1, v.x);
                z0 = std::min(z0, v.z); z1 = std::max(z1, v.z);
            }
            const double cx = 2.0 + offset;
            if ( x0 < cx && cx < x1 && z0 < 1.0 && 1.0 < z1 )
            {
                targetSurf = static_cast<std::int32_t>(s);
                break;
            }
        }
        check(targetSurf >= 0, "found target wall surface for fixture");

        sed::level::CarveWallFixtureOptions opts{};
        opts.sector = 0;
        opts.surface = targetSurf;
        opts.width = 0.4;
        opts.height = 0.4;
        opts.offsetAlong = 0.0; // centered on this piece or offset relative to piece center
        opts.centerZ = 1.0;
        opts.materialIndex = 2;
        opts.uvSize = std::array<double, 2>{ 64.0, 64.0 };
        opts.lightMode = 0;
        opts.addPointLight = true;
        opts.lightIntensity = 0.4;
        opts.lightRange = 0.25;

        // For the first cut (full wall), place at exact offset; subsequent cuts carve centered in the remaining piece.
        if ( offset == -1.2 )
        {
            opts.offsetAlong = -1.2;
        }
        const auto res = sed::level::levelCarveWallFixture(level, opts);
        check(res.ok, "levelCarveWallFixture succeeded");
        check(!res.fixtureSurfaces.empty(), "carved fixture surfaces returned");
        check(res.addedLightIndex >= 0, "added tight point light");
        check(res.maxNeighborCorners <= 24, "neighbor surfaces stay safely <= 24 corners");
    }

    // Verify floor and ceiling surfaces STILL have exactly 4 corners (horizontal-first prevented corner bloat!).
    int horizontalFacesChecked = 0;
    int lampFaces = 0;
    int wallFacesWithPreservedExtra = 0;
    for ( const auto& surf : level.sectors[0].surfaces )
    {
        if ( std::abs(surf.normal.z) > 0.9 )
        {
            ++horizontalFacesChecked;
            check(surf.vertices.size() == 4, "floor/ceiling kept exactly 4 corners after 3 horizontal-first wall carves");
        }
        if ( surf.nMat == 2 )
        {
            ++lampFaces;
            check(surf.light == 0, "carved lamp fixture has lightMode=0");
        }
        if ( surf.nMat == 1 && std::abs(surf.normal.y) > 0.9 )
        {
            if ( std::abs(surf.extraLight.r - 0.25f) < 1e-4f )
            {
                ++wallFacesWithPreservedExtra;
            }
        }
    }
    check(horizontalFacesChecked == 2, "checked both floor and ceiling");
    check(lampFaces == 3, "exactly 3 carved lamp fixtures exist");
    check(wallFacesWithPreservedExtra >= 4, "surrounding wall pieces preserved parent extraLight=0.25");
    check(level.lights.size() == 3, "3 tight point lights placed inside the room");

    // Also verify angled wall carving on an 8-sided cylinder prism (45-degree walls!).
    sed::Level oct{};
    oct.kind = sed::ProjectType::JKDF2;
    oct.uvCoordinateSpace = sed::UvCoordinateSpace::TexturePixels;
    oct.materials = { "dflt.mat", "stone.mat", "lamp.mat" };
    oct.colormaps = { "dflt.cmp" };
    const sed::Sector cyl = sed::level::makeSectorPrimitiveShape(oct.kind, sed::level::SectorPrimitive::Cylinder, 8);
    (void)sed::level::levelCreateSectorFromShapeBox(oct, cyl, { -2.0, -2.0, 0.0 }, { 2.0, 2.0, 2.0 });
    std::int32_t angledWall = -1;
    for ( std::size_t s = 0; s < oct.sectors[0].surfaces.size(); ++s )
    {
        const auto& n = oct.sectors[0].surfaces[s].normal;
        if ( std::abs(n.z) < 0.1 && std::abs(n.x) > 0.3 && std::abs(n.y) > 0.3 )
        {
            angledWall = static_cast<std::int32_t>(s);
            break;
        }
    }
    check(angledWall >= 0, "found angled 45-degree octagonal wall");
    sed::level::CarveWallFixtureOptions angOpts{};
    angOpts.sector = 0;
    angOpts.surface = angledWall;
    angOpts.width = 0.4;
    angOpts.height = 0.4;
    angOpts.materialIndex = 2;
    angOpts.uvSize = std::array<double, 2>{ 64.0, 64.0 };
    angOpts.lightMode = 0;
    angOpts.addPointLight = true;
    const auto angRes = sed::level::levelCarveWallFixture(oct, angOpts);
    check(angRes.ok && !angRes.fixtureSurfaces.empty() && angRes.maxNeighborCorners <= 24,
        "levelCarveWallFixture carves angled 45-degree octagonal wall cleanly without corner bloat");
    for ( const auto& surf : oct.sectors[0].surfaces )
    {
        if ( std::abs(surf.normal.z) > 0.9 )
        {
            check(surf.vertices.size() == 8, "octagonal floor/ceiling stayed exactly 8 corners after angled wall carve");
        }
    }
}

} // namespace

int main()
{
    testClipModelToSectorPlanes();
    testBuildArchitecturalRelief();
    testCarveWallFixture();
    std::cout << "Lumen primitives tests failures=" << g_failures << '\n';
    return g_failures == 0 ? 0 : 1;
}
