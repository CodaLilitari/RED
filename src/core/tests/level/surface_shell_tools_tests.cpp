#include "sed/level/surface_shell_tools.hpp"

#include <cmath>
#include <iostream>
#include <numbers>
#include <string>
#include <vector>

#include "sed/level.hpp"
#include "sed/level/build.hpp"
#include "sed/level/cleave.hpp"
#include "sed/level/geometry.hpp"
#include "sed/level/recipes.hpp"
#include "sed/level/surface_validation.hpp"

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

void testInPlaneInsetAndPairedDoorwayFrame()
{
    // 1. Rectangular & hexagonal in-plane inset preserving neighbor wall normals, UVs, and RGB/W lights!
    sed::Level level{};
    level.kind = sed::ProjectType::MOTS;
    const sed::Sector hexPrism = sed::level::makeSectorPrimitiveShape(level.kind, sed::level::SectorPrimitive::Cylinder, 6);
    const std::int32_t hexSec = sed::level::levelCreateSectorFromShapeBox(
        level, hexPrism, { 0.0, 0.0, 0.0 }, { 4.0, 4.0, 2.0 });
    check(hexSec == 0, "created hexagonal room");

    // Pick top ceiling or bottom floor (6-gon) and assign a smooth color gradient across corners.
    std::int32_t hexFloor = -1;
    for (std::size_t i = 0; i < level.sectors[0].surfaces.size(); ++i)
    {
        if (level.sectors[0].surfaces[i].vertices.size() == 6 && level.sectors[0].surfaces[i].normal.z > 0.9)
        {
            hexFloor = static_cast<std::int32_t>(i);
            break;
        }
    }
    check(hexFloor >= 0, "found 6-gon floor");

    auto& floorSurf = level.sectors[0].surfaces[static_cast<std::size_t>(hexFloor)];
    for (std::size_t i = 0; i < 6; ++i)
    {
        const float c = 0.2f + 0.1f * static_cast<float>(i);
        floorSurf.texVertices[i].color = { c, 1.0f - c * 0.5f, 0.4f, c };
    }

    sed::level::InPlaneInsetOptions insetOpts{};
    insetOpts.mode = sed::level::InPlaneInsetMode::EdgeSetback;
    insetOpts.setback = 0.35;

    const auto hexRes = sed::level::levelInsetSurfaceInPlane(level, { 0, hexFloor }, insetOpts);
    check(hexRes.ok && hexRes.borderQuads.size() == 6,
        "hexagonal in-plane inset created 1 inner 6-gon + 6 border quads");
    check(sed::level::sectorIsConvexAsStored(level.sectors[0]),
        "sector remains strictly convex with untitled neighboring walls after in-plane inset");

    const auto& innerHex = level.sectors[0].surfaces[static_cast<std::size_t>(hexRes.innerSurface.surface)];
    check(innerHex.vertices.size() == 6
        && sed::level::surfaceIsPlanarAsStored(level.sectors[0], innerHex)
        && sed::level::surfaceIsConvexAsStored(level.sectors[0], innerHex),
        "inner 6-gon is coplanar and convex");
    for (const sed::SurfaceRef qRef : hexRes.borderQuads)
    {
        const auto& q = level.sectors[0].surfaces[static_cast<std::size_t>(qRef.surface)];
        check(q.vertices.size() == 4
            && sed::level::surfaceIsPlanarAsStored(level.sectors[0], q)
            && sed::level::surfaceIsConvexAsStored(level.sectors[0], q),
            "border quad is coplanar and convex");
    }

    // Refuse excessive setback past collapse limit without mutating level!
    const std::size_t surfCountBeforeReject = level.sectors[0].surfaces.size();
    insetOpts.setback = 5.0;
    const auto rejectRes = sed::level::levelInsetSurfaceInPlane(level, hexRes.innerSurface, insetOpts);
    check(!rejectRes.ok && level.sectors[0].surfaces.size() == surfCountBeforeReject,
        "excessive setback past edge-collapse limit refuses cleanly without mutation");

    // 2. Paired doorway framing across an adjoin between two cleaved rectangular rooms!
    sed::Level twoRooms{};
    const sed::Sector cube = sed::level::makeSectorPrimitiveShape(twoRooms.kind, sed::level::SectorPrimitive::Cube);
    (void)sed::level::levelCreateSectorFromShapeBox(twoRooms, cube, { 0.0, 0.0, 0.0 }, { 6.0, 4.0, 3.0 });
    check(sed::level::levelCleaveSector(twoRooms, 0, { 1.0, 0.0, 0.0 }, 3.0, 0.0, 0.0), "cleaved 2 rooms");

    sed::SurfaceRef portalRef{ -1, -1 };
    for (std::size_t f = 0; f < twoRooms.sectors[0].surfaces.size(); ++f)
    {
        if (twoRooms.sectors[0].surfaces[f].adjoin.has_value())
        {
            portalRef = { 0, static_cast<std::int32_t>(f) };
            break;
        }
    }
    check(portalRef.surface >= 0, "found portal between rooms");

    sed::level::InPlaneInsetOptions portalOpts{};
    portalOpts.mode = sed::level::InPlaneInsetMode::EdgeSetback;
    portalOpts.setback = 0.4;
    portalOpts.insetAdjoinPair = true;
    portalOpts.frameMaterial = "trim_door.mat";

    const auto doorFrameRes = sed::level::levelInsetSurfaceInPlane(twoRooms, portalRef, portalOpts);
    check(doorFrameRes.ok && doorFrameRes.pairedInnerSurface.has_value()
        && doorFrameRes.borderQuads.size() == 8,
        "insetAdjoinPair framed both sides of doorway into inner portal + 8 solid trim quads");
    const auto& innerA = twoRooms.sectors[0].surfaces[static_cast<std::size_t>(doorFrameRes.innerSurface.surface)];
    const auto& innerB = twoRooms.sectors[static_cast<std::size_t>(doorFrameRes.pairedInnerSurface->sector)]
        .surfaces[static_cast<std::size_t>(doorFrameRes.pairedInnerSurface->surface)];
    check(innerA.adjoin == doorFrameRes.pairedInnerSurface && innerB.adjoin == doorFrameRes.innerSurface,
        "framed inner doorway portals remain reciprocally adjoined");
    check(twoRooms.sectors[static_cast<std::size_t>(doorFrameRes.borderQuads[0].sector)]
            .surfaces[static_cast<std::size_t>(doorFrameRes.borderQuads[0].surface)].material == "trim_door.mat"
        && !twoRooms.sectors[static_cast<std::size_t>(doorFrameRes.borderQuads[0].sector)]
            .surfaces[static_cast<std::size_t>(doorFrameRes.borderQuads[0].surface)].adjoin.has_value(),
        "doorway border quads are solid non-adjoin wall frames with requested trim material");
}

void testOctagonalPointExtrudeAndTranssectoralShell()
{
    // 1. Octagonal spire point-extrude convexity & base adjoin
    sed::Level spireLevel{};
    const sed::Sector oct = sed::level::makeSectorPrimitiveShape(spireLevel.kind, sed::level::SectorPrimitive::Cylinder, 8);
    (void)sed::level::levelCreateSectorFromShapeBox(spireLevel, oct, { -2.0, -2.0, 0.0 }, { 2.0, 2.0, 3.0 });

    std::int32_t roofIdx = -1;
    for (std::size_t i = 0; i < spireLevel.sectors[0].surfaces.size(); ++i)
    {
        if (spireLevel.sectors[0].surfaces[i].vertices.size() == 8
            && spireLevel.sectors[0].surfaces[i].normal.z < -0.9)
        {
            roofIdx = static_cast<std::int32_t>(i);
            break;
        }
    }
    check(roofIdx >= 0, "found octagonal ceiling face");

    sed::level::PointExtrudeOptions ptOpts{};
    ptOpts.length = 2.5;
    ptOpts.tangentOffset = { 0.25, -0.15, 0.0 };
    ptOpts.sideMaterial = "spire_roof.mat";

    const auto ptRes = sed::level::levelExtrudeSurfaceToPoint(spireLevel, { 0, roofIdx }, ptOpts);
    check(ptRes.ok && ptRes.createdSector == 1 && ptRes.sideSurfaces.size() == 8,
        "octagonal roof extruded to 9-face convex spire sector");
    check(spireLevel.sectors[1].surfaces.size() == 9
        && sed::level::sectorIsConvexAsStored(spireLevel.sectors[1]),
        "extruded octagonal spire sector is strictly convex");
    check(spireLevel.sectors[0].surfaces[static_cast<std::size_t>(roofIdx)].adjoin == ptRes.basePortal,
        "spire base portal adjoined to source ceiling");

    // 2. Hemisphere dome wrapped with levelBuildTranssectoralShell!
    sed::Level domeLevel{};
    sed::level::DomeParameters domeParams{};
    domeParams.center = { 0.0, 0.0, 0.0 };
    domeParams.radius = 2.0;
    domeParams.headroom = 1.2;
    domeParams.segments = 8;
    domeParams.rings = 3;
    const auto domeSectors = sed::level::levelBuildDome(domeLevel, domeParams);
    check(domeSectors.has_value() && !domeSectors->empty(), "built hemisphere dome sectors");

    // Wrap an 8-sided spherical dome sector (from ProfileRevolve) in a translucent Transsectoral canopy shell!
    sed::Level canopyLevel{};
    sed::level::ProfileRevolveOptions canopyDomeOpts{};
    canopyDomeOpts.profile = {
        { 0.0, 0.0 },
        { 3.0, 0.0 },
        { 2.6, 1.5 },
        { 1.5, 2.6 },
        { 0.0, 3.0 },
    };
    canopyDomeOpts.axisOrigin = { 0.0, 0.0, 0.0 };
    canopyDomeOpts.axisDir = { 0.0, 0.0, 1.0 };
    canopyDomeOpts.sweepDegrees = 360.0;
    canopyDomeOpts.segments = 8;
    const auto revDome = sed::level::levelRevolveProfile(canopyLevel, canopyDomeOpts);
    check(revDome.ok && revDome.createdSectors.size() == 8, "revolved 8-wedge convex hemisphere dome");

    sed::level::TranssectoralShellOptions shellOpts{};
    shellOpts.thickness = 0.25;
    shellOpts.translucentCanopy = true;
    shellOpts.shellMaterial = "canopy_glass.mat";
    for (const std::int32_t secIdx : revDome.createdSectors)
    {
        const auto& dSec = canopyLevel.sectors[static_cast<std::size_t>(secIdx)];
        for (std::size_t f = 0; f < dSec.surfaces.size(); ++f)
        {
            if (!dSec.surfaces[f].adjoin.has_value() && dSec.surfaces[f].normal.z < -0.1)
            {
                shellOpts.explicitSurfaces.push_back(sed::SurfaceRef{ secIdx, static_cast<std::int32_t>(f) });
            }
        }
    }

    const auto shellRes = sed::level::levelBuildTranssectoralShell(canopyLevel, revDome.createdSectors, shellOpts);
    check(shellRes.ok && shellRes.shellSectors.size() == shellOpts.explicitSurfaces.size(),
        "Transsectoral shell built one thick canopy sector per dome face");
    check(shellRes.inwardAdjoinsCreated == shellOpts.explicitSurfaces.size()
        && shellRes.lateralAdjoinsCreated >= shellOpts.explicitSurfaces.size(),
        "all inward and lateral canopy shell adjoins connected cleanly");

    const auto retailIssues = sed::level::levelValidateSurfaceRetailLimits(canopyLevel);
    std::size_t cornerErrors = 0;
    for (const auto& iss : retailIssues)
    {
        if (iss.code == "surface_exceeds_max_vertices")
        {
            ++cornerErrors;
        }
    }
    bool allShellConvex = true;
    for (const std::int32_t sIdx : shellRes.shellSectors)
    {
        if (!sed::level::sectorIsConvexForDiagnostics(canopyLevel.sectors[static_cast<std::size_t>(sIdx)]))
        {
            allShellConvex = false;
        }
    }
    check(cornerErrors == 0 && allShellConvex,
        "every dome shell sector is convex and <= 24 vertices per face");
}

void testClosed360ProfileLatheWithPoles()
{
    sed::Level latheLevel{};
    sed::level::ProfileRevolveOptions revOpts{};
    // Convex 4-vertex diamond/urn profile touching r = 0 at BOTH bottom (z=0) and top (z=3) poles!
    revOpts.profile = {
        { 0.0, 0.0 },
        { 1.8, 1.0 },
        { 1.4, 2.2 },
        { 0.0, 3.0 }
    };
    revOpts.axisOrigin = { 0.0, 0.0, 0.0 };
    revOpts.axisDir = { 0.0, 0.0, 1.0 };
    revOpts.sweepDegrees = 360.0;
    revOpts.segments = 8;
    revOpts.material = "vault_stone.mat";

    const auto revRes = sed::level::levelRevolveProfile(latheLevel, revOpts);
    check(revRes.ok && revRes.createdSectors.size() == 8,
        "360-degree lathe created 8 revolved wedge sectors");
    check(revRes.adjoinsCreated == 8,
        "all 8 meridian portals adjoined including 360-degree ring closure");
    check(revRes.weldedPoleVertices == 16,
        "top and bottom r=0 axis-contact vertices welded into single pole vertices on all 8 wedges");

    for (const std::int32_t sIdx : revRes.createdSectors)
    {
        const sed::Sector& sec = latheLevel.sectors[static_cast<std::size_t>(sIdx)];
        // 2 outer non-axis vertices * 2 angles + 2 welded pole vertices = 6 unique vertices!
        check(sec.vertices.size() == 6 && sed::level::sectorIsConvexAsStored(sec),
            "revolved pole-welded wedge has exact 6 vertices (zero degenerate edges) and is strictly convex");
    }
}

} // namespace

int main()
{
    testInPlaneInsetAndPairedDoorwayFrame();
    testOctagonalPointExtrudeAndTranssectoralShell();
    testClosed360ProfileLatheWithPoles();
    std::cout << "surface_shell_tools tests failures=" << g_failures << '\n';
    return g_failures == 0 ? 0 : 1;
}
