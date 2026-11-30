#include "test_common.hpp"

#include "sed/assets/3do.hpp"
#include "sed/assets/jkl.hpp"
#include "sed/assets/sed.hpp"
#include "sed/assets/sed_extensions.hpp"
#include "sed/level/build.hpp"
#include "sed/level/cleave.hpp"
#include "sed/level/csg_sectors.hpp"
#include "sed/level/geometry.hpp"
#include "sed/level/linked_prefabs.hpp"
#include "sed/level/workspace_sets.hpp"

#include <algorithm>
#include <cmath>
#include <sstream>
#include <vector>

namespace sed::tests
{
namespace
{

using namespace sed::level;

assets::Model3doMesh makeOutwardCubeMesh(const TVector& lo, const TVector& hi)
{
    assets::Model3doMesh mesh{};
    mesh.name = "room_hull";
    mesh.vertices = {
        { lo.x, lo.y, lo.z }, // 0
        { hi.x, lo.y, lo.z }, // 1
        { hi.x, hi.y, lo.z }, // 2
        { lo.x, hi.y, lo.z }, // 3
        { lo.x, lo.y, hi.z }, // 4
        { hi.x, lo.y, hi.z }, // 5
        { hi.x, hi.y, hi.z }, // 6
        { lo.x, hi.y, hi.z }, // 7
    };
    // Outward-facing windings (typical Blender/3DO mesh) -> builder must flip inward
    const std::vector<std::vector<std::int32_t>> faces{
        { 0, 3, 2, 1 }, // -Z
        { 4, 5, 6, 7 }, // +Z
        { 0, 1, 5, 4 }, // -Y
        { 2, 3, 7, 6 }, // +Y
        { 0, 4, 7, 3 }, // -X
        { 1, 2, 6, 5 }, // +X
    };
    for ( const auto& f : faces )
    {
        assets::Model3doFace mf{};
        mf.vertices = f;
        mesh.faces.push_back(std::move(mf));
    }
    return mesh;
}

} // namespace

void runPrefabCsgWorkspaceTests()
{
    // 1. Linked / instanced prefabs: register, place with rotation + material override, propagate edit, detach, .sed round-trip
    {
        Level level{};
        (void)levelCreateSectorPrimitiveBox(level, SectorPrimitive::Cube, { 0, 0, 0 }, { 2, 2, 2 });
        for ( Surface& surf : level.sectors[0].surfaces )
        {
            surf.material = "base_wall.mat";
        }
        const std::vector<std::int32_t> source{ 0 };
        const std::optional<std::string> defId = levelRegisterLinkedPrefab(level, "PillarModule", source, 0);
        check(defId.has_value() && !defId->empty(), "prefab-csg: registered linked prefab definition");

        const std::vector<std::pair<std::string, std::string>> overrideB{ { "base_wall.mat", "rust_wall.mat" } };
        const LinkedPrefabPlaceResult instA = levelPlaceLinkedPrefabInstance(
            level, *defId, TVector{ 10, 0, 0 }, TVector{ 0, 0, 0 });
        const LinkedPrefabPlaceResult instB = levelPlaceLinkedPrefabInstance(
            level, *defId, TVector{ 20, 0, 0 }, TVector{ 0, 0, 90.0 }, overrideB);
        check(instA.ok && instB.ok, "prefab-csg: placed two linked prefab instances");
        check(level.sectors.size() == 3, "prefab-csg: level now has source + 2 instances");
        check(level.sectors[static_cast<std::size_t>(instB.sectorIndices[0])].surfaces[0].material == "rust_wall.mat",
            "prefab-csg: instance B received per-instance material override");

        // Build an updated taller master prefab (2x2x5) and propagate across all linked instances
        Level masterScratch{};
        (void)levelCreateSectorPrimitiveBox(masterScratch, SectorPrimitive::Cube, { 0, 0, 0 }, { 2, 2, 5 });
        for ( Surface& surf : masterScratch.sectors[0].surfaces )
        {
            surf.material = "base_wall.mat";
        }
        const std::optional<Prefab> updated = makePrefab(masterScratch, std::vector<std::int32_t>{ 0 }, 0);
        check(updated.has_value(), "prefab-csg: created updated master prefab");

        const LinkedPrefabPropagateResult prop = levelUpdateLinkedPrefabDefinition(level, *defId, *updated);
        check(prop.ok && prop.instancesUpdated == 2 && prop.sectorsRemoved == 2 && prop.sectorsCreated == 2,
            "prefab-csg: propagating master updated both linked instances");

        // Verify both instances grew to height 5 AND instance B retained its rust_wall.mat override!
        int foundHeight5 = 0;
        bool keptOverride = false;
        for ( const LinkedPrefabInstance& inst : level.linkedPrefabInstances )
        {
            for ( const Sector& sec : level.sectors )
            {
                if ( sec.id == inst.sectorIds[0] )
                {
                    const TBox box = sectorCalcBBox(sec);
                    if ( std::abs((box.z2 - box.z1) - 5.0) < 1e-3 )
                    {
                        ++foundHeight5;
                    }
                    if ( inst.instanceId == instB.instanceId
                        && sec.surfaces[0].material == "rust_wall.mat" )
                    {
                        keptOverride = true;
                    }
                }
            }
        }
        check(foundHeight5 == 2, "prefab-csg: both propagated instances have updated height 5");
        check(keptOverride, "prefab-csg: propagated instance B preserved material override");

        // Round-trip via .sed wmet extension
        std::vector<assets::SedOptionalSection> sections{};
        assets::appendSedExtendedSections(level, sections);
        const std::vector<std::byte> bytes = assets::saveToSedBytes(level, sections);
        assets::SedFile loaded = assets::loadSedFileBytes(bytes);
        assets::applySedExtendedSections(loaded.level, loaded.optionalSections);
        check(loaded.level.linkedPrefabDefinitions.size() == 1
                && loaded.level.linkedPrefabInstances.size() == 2,
            "prefab-csg: linked prefabs and instances round-tripped in .sed wmet");

        // Detaching instA leaves its sectors intact while removing link tracking
        check(levelDetachLinkedPrefabInstance(level, instA.instanceId),
            "prefab-csg: detached instance A");
        check(level.linkedPrefabInstances.size() == 1,
            "prefab-csg: one linked instance remains after detach");
    }

    // 2. CSG brushes (Add + Add touching doorway + Subtract interior pillar) preserving logical IDs & convexity
    {
        Level level{};
        const std::vector<CsgBrushBox> brushes{
            CsgBrushBox{ CsgBrushOp::Add, { 0, 0, 0 }, { 8, 8, 4 }, "room.mat", 401, 501 },
            CsgBrushBox{ CsgBrushOp::Add, { 8, 2, 0 }, { 12, 6, 3 }, "hall.mat", 402, 502 },
            CsgBrushBox{ CsgBrushOp::Subtract, { 3, 3, 0 }, { 5, 5, 4 }, "pillar.mat", 0, 0 },
        };
        const CsgCompileResult res = levelCompileCsgBrushes(level, brushes, true);
        check(res.ok, "prefab-csg: CSG brush compile succeeded");
        // Subtracting a central pillar from room 1 splits it into 4 convex pieces + 1 hall = 5 sectors
        check(res.createdSectors.size() == 5, "prefab-csg: central pillar subtraction yielded 4 room pieces + 1 hall");
        check(res.adjoinsCreated >= 4, "prefab-csg: CSG auto-adjoined convex pieces and hall doorway");

        int piecesWithLogical401 = 0;
        for ( const std::int32_t idx : res.createdSectors )
        {
            const Sector& sec = level.sectors[static_cast<std::size_t>(idx)];
            check(sectorIsConvex(sec), "prefab-csg: every CSG output sector is convex");
            if ( sec.logicalId == 401 )
            {
                ++piecesWithLogical401;
            }
        }
        check(piecesWithLogical401 == 4, "prefab-csg: all 4 carved room sectors inherited logicalId 401");
    }

    // 2b. Additive brushes that overlap: the later brush keeps only the part outside the earlier one,
    //     so no two rooms share volume and they meet at a portal.
    {
        Level level{};
        const std::vector<CsgBrushBox> brushes{
            CsgBrushBox{ CsgBrushOp::Add, { 4, 0, 0 }, { 8, 4, 2 }, "room.mat", 0, 0 },
            CsgBrushBox{ CsgBrushOp::Add, { 7, 1, 0 }, { 10, 3, 2 }, "hall.mat", 0, 0 },
            CsgBrushBox{ CsgBrushOp::Add, { 6, 2, 0 }, { 9, 6, 2 }, "wing.mat", 0, 0 },
        };
        const CsgCompileResult res = levelCompileCsgBrushes(level, brushes, true);
        check(res.ok && res.createdSectors.size() >= 3, "prefab-csg: overlapping additive brushes compiled");
        check(res.adjoinsCreated >= 2, "prefab-csg: overlapping additive brushes are joined by portals");

        struct Bounds
        {
            TVector lo{};
            TVector hi{};
        };
        std::vector<Bounds> bounds{};
        double volume = 0.0;
        for ( const std::int32_t idx : res.createdSectors )
        {
            const Sector& sec = level.sectors[static_cast<std::size_t>(idx)];
            check(sectorIsConvex(sec), "prefab-csg: every piece of an overlapping brush is convex");
            Bounds b{ { 1e9, 1e9, 1e9 }, { -1e9, -1e9, -1e9 } };
            for ( const Vertex& v : sec.vertices )
            {
                b.lo = { std::min(b.lo.x, v.x), std::min(b.lo.y, v.y), std::min(b.lo.z, v.z) };
                b.hi = { std::max(b.hi.x, v.x), std::max(b.hi.y, v.y), std::max(b.hi.z, v.z) };
            }
            volume += (b.hi.x - b.lo.x) * (b.hi.y - b.lo.y) * (b.hi.z - b.lo.z);
            bounds.push_back(b);
        }
        bool shareVolume = false;
        for ( std::size_t i = 0; i < bounds.size(); ++i )
        {
            for ( std::size_t j = i + 1; j < bounds.size(); ++j )
            {
                const double dx = std::min(bounds[i].hi.x, bounds[j].hi.x) - std::max(bounds[i].lo.x, bounds[j].lo.x);
                const double dy = std::min(bounds[i].hi.y, bounds[j].hi.y) - std::max(bounds[i].lo.y, bounds[j].lo.y);
                const double dz = std::min(bounds[i].hi.z, bounds[j].hi.z) - std::max(bounds[i].lo.z, bounds[j].lo.z);
                shareVolume = shareVolume || (dx > 1e-6 && dy > 1e-6 && dz > 1e-6);
            }
        }
        check(!shareVolume, "prefab-csg: no two rooms from overlapping additive brushes share volume");
        // Union of the three boxes: 32 + (2 x 2 x 2) + (3 x 4 x 2 - the 2 x 2 x 2 inside the first - the 1 x 1 x 2 inside the second)
        check(std::abs(volume - (32.0 + 8.0 + (24.0 - 8.0 - 2.0))) < 1e-6,
            "prefab-csg: the rooms fill exactly the union of the additive brushes");
    }

    // 3. Convex 3DO mesh -> negative-space sector (auto-flips outward normals + auto-adjoins)
    {
        Level level{};
        (void)levelCreateSectorPrimitiveBox(level, SectorPrimitive::Cube, { 0, 0, 0 }, { 4, 4, 4 });
        const assets::Model3doMesh hull = makeOutwardCubeMesh({ 4, 0, 0 }, { 8, 4, 4 });
        const ConvexMeshSectorResult res = levelBuildSectorFromConvexMesh(level, hull, "mesh_wall.mat", true);
        check(res.ok && res.sectorIndex == 1, "prefab-csg: convex 3DO mesh converted to valid sector");
        check(res.adjoinsCreated >= 1, "prefab-csg: converted convex mesh auto-adjoined touching sector");
        check(sectorIsConvex(level.sectors[1]), "prefab-csg: converted mesh sector is convex");
    }

    // 4. Overlapping selection sets, Pin/Ghost/DoNotExport flags, JKL export stripping, and Adjoin-Hop BFS
    {
        Level level{};
        level.kind = ProjectType::JKDF2;
        level.header.version = 1;
        level.uvCoordinateSpace = UvCoordinateSpace::TexturePixels;
        // Chain of 4 adjoined rooms: 0 <-> 1 <-> 2 <-> 3
        for ( int i = 0; i < 4; ++i )
        {
            const double x0 = static_cast<double>(i) * 4.0;
            (void)levelCreateSectorPrimitiveBox(level, SectorPrimitive::Cube, { x0, 0, 0 }, { x0 + 4.0, 4, 4 });
            for ( Surface& surf : level.sectors.back().surfaces )
            {
                surf.material.clear();
                surf.geo = 3;
                for ( TexVertex& tv : surf.texVertices )
                {
                    tv.u = 0.0f;
                    tv.v = 0.0f;
                }
            }
        }
        for ( int i = 0; i < 3; ++i )
        {
            check(levelConnectSectors(level, i, i + 1), "prefab-csg: connected room chain");
        }

        // Overlapping selection sets
        SelectionSet setA{ "Corridor", { 0, 1, 2 }, {}, {}, {} };
        SelectionSet setB{ "GoalWing", { 2, 3 }, {}, {}, {} };
        check(levelUpsertSelectionSet(level, setA) && levelUpsertSelectionSet(level, setB),
            "prefab-csg: upserted two overlapping selection sets");
        const SelectionSet both = levelUnionSelectionSets(setA, setB, "All");
        const SelectionSet overlap = levelIntersectSelectionSets(setA, setB, "Bridge");
        check(both.sectors == std::vector<std::int32_t>({ 0, 1, 2, 3 }),
            "prefab-csg: selection set union");
        check(overlap.sectors == std::vector<std::int32_t>({ 2 }),
            "prefab-csg: selection set intersection");

        // Adjoin-hop BFS from sector 0
        const std::vector<std::int32_t> hop0 = levelCollectAdjoinHopSectors(level, std::vector<std::int32_t>{ 0 }, 0);
        const std::vector<std::int32_t> hop1 = levelCollectAdjoinHopSectors(level, std::vector<std::int32_t>{ 0 }, 1);
        const std::vector<std::int32_t> hop2 = levelCollectAdjoinHopSectors(level, std::vector<std::int32_t>{ 0 }, 2);
        check(hop0 == std::vector<std::int32_t>({ 0 }), "prefab-csg: 0-hop isolation");
        check(hop1 == std::vector<std::int32_t>({ 0, 1 }), "prefab-csg: 1-hop isolation");
        check(hop2 == std::vector<std::int32_t>({ 0, 1, 2 }), "prefab-csg: 2-hop isolation");

        // Pin + DoNotExport flags & JKL export stripping
        Thing& guide = level.newThing();
        guide.name = "scale_guide";
        guide.sector = 0;
        guide.x = 2.0;
        guide.y = 2.0;
        guide.z = 2.0;
        guide.editorFlags = EF_Ghost | EF_DoNotExport | EF_Pinned;

        Thing& realThing = level.newThing();
        realThing.name = "walkplayer";
        realThing.sector = 0;
        realThing.x = 1.0;
        realThing.y = 2.0;
        realThing.z = 1.0;

        check(levelIsThingPinned(level, 0) && !levelIsThingPinned(level, 1),
            "prefab-csg: pin flag query accurate");

        check(levelSetSectorEditorFlags(level, std::vector<std::int32_t>{ 3 }, EF_DoNotExport, 0u),
            "prefab-csg: marked guide sector 3 as EF_DoNotExport");

        // Strip for JKL export: authored level keeps 4 sectors + 2 things; exported JKL has 3 sectors + 1 thing!
        std::ostringstream jklOut{};
        assets::JklSaveOptions opts{};
        opts.stripDoNotExport = true;
        assets::saveToJKL(level, jklOut, opts);
        const std::string jklText = jklOut.str();
        check(jklText.find("scale_guide") == std::string::npos,
            "prefab-csg: EF_DoNotExport guide Thing stripped from JKL export");
        check(jklText.find("walkplayer") != std::string::npos,
            "prefab-csg: normal Thing preserved in JKL export");
        check(level.sectors.size() == 4 && level.things.size() == 2,
            "prefab-csg: authored Level remained untouched after stripped JKL export");

        // Round-trip flags & selection sets in .sed wmet
        std::vector<assets::SedOptionalSection> sections{};
        assets::appendSedExtendedSections(level, sections);
        const std::vector<std::byte> bytes = assets::saveToSedBytes(level, sections);
        assets::SedFile loaded = assets::loadSedFileBytes(bytes);
        assets::applySedExtendedSections(loaded.level, loaded.optionalSections);
        check(loaded.level.selectionSets.size() == 2
                && (loaded.level.things[0].editorFlags & EF_DoNotExport) != 0u
                && (loaded.level.sectors[3].editorFlags & EF_DoNotExport) != 0u,
            "prefab-csg: selection sets and editor flags round-tripped in .sed wmet");
    }
}

} // namespace sed::tests
