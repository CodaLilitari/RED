#include "sed/level/gameplay_sight_and_water_rays.hpp"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

#include "sed/assets/3do.hpp"
#include "sed/level/build.hpp"
#include "sed/level/geometry.hpp"
#include "sed/level/ray_lighting.hpp"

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

sed::Surface makeSurface(
    const std::vector<std::int32_t>& verts,
    const std::string& mat = "stone.mat",
    const std::int32_t geo = 4,
    const std::int32_t surfaceFlags = sed::SF_Collision)
{
    sed::Surface s{};
    s.geo = geo;
    s.light = 3;
    s.tex = 1;
    s.surfaceFlags = surfaceFlags;
    s.material = mat;
    s.vertices = verts;
    s.texVertices.assign(verts.size(), sed::TexVertex{ 0.0f, 0.0f, sed::ColorWhite });
    return s;
}

void addBoxSectorVerticesAndOuterFaces(
    sed::Sector& sec,
    const double x1,
    const double x2,
    const double y1,
    const double y2,
    const double z1,
    const double z2)
{
    sec.vertices = {
        { x1, y1, z1 }, // 0
        { x2, y1, z1 }, // 1
        { x2, y2, z1 }, // 2
        { x1, y2, z1 }, // 3
        { x1, y1, z2 }, // 4
        { x2, y1, z2 }, // 5
        { x2, y2, z2 }, // 6
        { x1, y2, z2 }, // 7
    };
    // 0: floor, 1: ceiling, 2: north (+Y), 3: south (-Y), 4: east (+X), 5: west (-X)
    sec.surfaces.push_back(makeSurface({ 0, 1, 2, 3 }, "floor.mat", 4, sed::SF_Floor | sed::SF_Collision));
    sec.surfaces.push_back(makeSurface({ 4, 7, 6, 5 }, "ceil.mat", 4, sed::SF_Collision));
    sec.surfaces.push_back(makeSurface({ 3, 2, 6, 7 }, "wall.mat", 4, sed::SF_Collision));
    sec.surfaces.push_back(makeSurface({ 1, 0, 4, 5 }, "wall.mat", 4, sed::SF_Collision));
    sec.surfaces.push_back(makeSurface({ 2, 1, 5, 6 }, "wall.mat", 4, sed::SF_Collision));
    sec.surfaces.push_back(makeSurface({ 0, 3, 7, 4 }, "wall.mat", 4, sed::SF_Collision));
}

void linkPortalPair(
    sed::Level& lvl,
    const std::int32_t secA,
    const std::int32_t surfA,
    const std::int32_t secB,
    const std::int32_t surfB,
    const std::int32_t adjoinFlags = sed::SAF_Visible | sed::SAF_Move | sed::SAF_AllowSoundPass)
{
    sed::Surface& a = lvl.sectors[static_cast<std::size_t>(secA)].surfaces[static_cast<std::size_t>(surfA)];
    sed::Surface& b = lvl.sectors[static_cast<std::size_t>(secB)].surfaces[static_cast<std::size_t>(surfB)];
    a.geo = 0;
    a.material.clear();
    a.adjoinFlags = adjoinFlags;
    a.adjoin = sed::SurfaceRef{ secB, surfB };
    b.geo = 0;
    b.material.clear();
    b.adjoinFlags = adjoinFlags;
    b.adjoin = sed::SurfaceRef{ secA, surfA };
}

void testAiSightFloorLipAndStealthMath()
{
    // Sector 0 (elevated shelf y in [-2, 0], z in [0.00, 1.50] with a 0.04 JKU curb lip up to z = 0.04 at y = 0):
    // AI stands in Sector 0 at (0, -0.5, 0.025) — origin z = 0.025 is BELOW the 0.04 JKU lip, while eye z = 0.085 is ABOVE!
    // Sector 1 (dark hall y in [0, 6], z in [0.04, 1.50], ambient = 0.10): portal at y = 0 spans z in [0.04, 1.50],
    // while Sector 0's north wall has a solid 0.04 JKU riser at z in [0.00, 0.04]!
    sed::Level lvl{};
    lvl.header.gravity = 4.0;

    sed::Sector& s0 = lvl.newSector();
    s0.ambient = { 0.8f, 0.8f, 0.8f, 1.0f };
    s0.vertices = {
        { -1.0, -2.0, 0.00 }, // 0
        { 1.0, -2.0, 0.00 },  // 1
        { 1.0, 0.0, 0.00 },   // 2
        { -1.0, 0.0, 0.00 },  // 3
        { -1.0, -2.0, 1.50 }, // 4
        { 1.0, -2.0, 1.50 },  // 5
        { 1.0, 0.0, 1.50 },   // 6
        { -1.0, 0.0, 1.50 },  // 7
        { -1.0, 0.0, 0.04 },  // 8 (lip top west)
        { 1.0, 0.0, 0.04 },   // 9 (lip top east)
    };
    s0.surfaces.push_back(makeSurface({ 0, 1, 2, 3 }, "floor.mat", 4, sed::SF_Floor));
    s0.surfaces.push_back(makeSurface({ 4, 7, 6, 5 }, "ceil.mat"));
    s0.surfaces.push_back(makeSurface({ 3, 2, 9, 8 }, "riser_lip.mat")); // surf 2: solid 0.04 JKU lip!
    s0.surfaces.push_back(makeSurface({ 8, 9, 6, 7 }, ""));              // surf 3: portal z in [0.04, 1.50]
    s0.surfaces.push_back(makeSurface({ 1, 0, 4, 5 }, "wall.mat"));
    s0.surfaces.push_back(makeSurface({ 2, 1, 5, 6 }, "wall.mat"));
    s0.surfaces.push_back(makeSurface({ 0, 3, 7, 4 }, "wall.mat"));

    sed::Sector& s1 = lvl.newSector();
    s1.ambient = { 0.1f, 0.1f, 0.1f, 1.0f }; // dark sector: (0.1 + 0.2) = 0.3x multiplier!
    addBoxSectorVerticesAndOuterFaces(s1, -1.0, 1.0, 0.0, 6.0, 0.04, 1.50);
    linkPortalPair(lvl, 0, 3, 1, 3);

    sed::Thing& ai = lvl.newThing();
    ai.sector = 0;
    ai.name = "stormtrooper";
    ai.templateName = "stormtrooper";
    ai.x = 0.0;
    ai.y = -0.5;
    ai.z = 0.025; // below 0.04 lip!
    ai.yaw = 0.0; // looking due +Y

    // Sample 0: target at (0, 0.5, 0.045) -> line from (0,-0.5,0.025) to (0,0.5,0.045) crosses y=0 at z=0.035 < 0.04 (hits lip!),
    // while eye ray from z=0.085 to z=0.105 crosses y=0 at z=0.095 > 0.04 (clear!).
    // Sample 1: target higher at (0, 3.5, 0.30) -> crosses y=0 at z = 0.025 + (0.5/4.0)*0.275 = 0.059 > 0.04 (clear!).
    // Sample 2: target behind AI at (0, -1.5, 0.10) -> rejected by FOV!
    const std::vector<sed::TVector> targets = {
        { 0.0, 0.5, 0.045 },
        { 0.0, 3.5, 0.30 },
        { 0.0, -1.5, 0.10 },
    };

    sed::level::AiSightOptions opts{};
    opts.defaultSightDist = 6.0;
    opts.defaultFovCos = 0.0; // 180 deg front hemisphere
    const auto report = sed::level::evaluateAiSightAlongSamples(lvl, nullptr, nullptr, 0, targets, opts);

    check(report.validAiThing && report.samples.size() == 3, "ai-sight: evaluated 3 samples");
    check(!report.samples[0].originLosClear && report.samples[0].eyeToEyeClear
            && report.samples[0].occludedByFloorLip && !report.samples[0].visible,
        "ai-sight: 0.04 JKU shelf lip blocks retail AI origin ray while eye-to-eye ray is clear");

    // Check Sample 1 exact sithAI_CanDetectSightThing score:
    // dist = sqrt(0 + 4.0^2 + 0.275^2) = 4.00944
    // base = 1 - (dist - 2.0) / (6.0 - 2.0); dark-sector mult = (0.1 + 0.2) = 0.3!
    const double d1 = report.samples[1].distance;
    const double expectedBase = 1.0 - (d1 - 2.0) / 4.0;
    const double expectedDark = expectedBase * 0.3;
    check(report.samples[1].visible && std::abs(report.samples[1].detectionScore - expectedDark) < 1e-4,
        "ai-sight: dark sector (ambient=0.1) multiplies linear falloff score by (0.1 + 0.2) = 0.3");
    check(!report.samples[2].inFov && !report.samples[2].visible,
        "ai-sight: behind-AI sample rejected by FOV gate");

    // Verify stationary + inactive 0.5x * 0.5x = 0.25x scaling.
    opts.targetStationary = true;
    opts.aiInactive = true;
    const auto quietReport = sed::level::evaluateAiSightAlongSamples(lvl, nullptr, nullptr, 0, targets, opts);
    check(std::abs(quietReport.samples[1].detectionScore - expectedDark * 0.25) < 1e-4,
        "ai-sight: stationary target and inactive AI each apply 0.5x factor");
}

void testBallisticJumpChasmLintelAndSteepSlope()
{
    // 3-sector chasm along +Y:
    // Sector 0 (launch ledge): y in [-1, 0], z in [0, 2.0]
    // Sector 1 (chasm pit):    y in [0, 1.0], z in [-2.0, 2.0] (portal to s0 at z in [0, 2.0], portal to s2 at z in [0, 2.0])
    // Sector 2 (far ledge):    y in [1.0, 3.0], z in [0, 2.0]
    sed::Level lvl{};
    lvl.header.gravity = 4.0;

    sed::Sector& s0 = lvl.newSector();
    addBoxSectorVerticesAndOuterFaces(s0, -1.0, 1.0, -1.0, 0.0, 0.0, 2.0);

    sed::Sector& s1 = lvl.newSector();
    s1.vertices = {
        { -1.0, 0.0, -2.0 }, // 0
        { 1.0, 0.0, -2.0 },  // 1
        { 1.0, 1.0, -2.0 },  // 2
        { -1.0, 1.0, -2.0 }, // 3
        { -1.0, 0.0, 2.0 },  // 4
        { 1.0, 0.0, 2.0 },   // 5
        { 1.0, 1.0, 2.0 },   // 6
        { -1.0, 1.0, 2.0 },  // 7
        { -1.0, 0.0, 0.0 },  // 8 (south chasm lip)
        { 1.0, 0.0, 0.0 },   // 9
        { -1.0, 1.0, 0.0 },  // 10 (north chasm lip)
        { 1.0, 1.0, 0.0 },   // 11
    };
    s1.surfaces.push_back(makeSurface({ 0, 1, 2, 3 }, "pit_floor.mat", 4, sed::SF_Floor));
    s1.surfaces.push_back(makeSurface({ 4, 7, 6, 5 }, "ceil.mat"));
    s1.surfaces.push_back(makeSurface({ 3, 2, 11, 10 }, "pit_north_wall.mat")); // surf 2: lower north wall
    s1.surfaces.push_back(makeSurface({ 10, 11, 6, 7 }, ""));                   // surf 3: upper north portal to s2
    s1.surfaces.push_back(makeSurface({ 1, 0, 8, 9 }, "pit_south_wall.mat"));   // surf 4: lower south wall
    s1.surfaces.push_back(makeSurface({ 9, 8, 4, 5 }, ""));                     // surf 5: upper south portal to s0
    s1.surfaces.push_back(makeSurface({ 2, 1, 5, 6 }, "wall.mat"));
    s1.surfaces.push_back(makeSurface({ 0, 3, 7, 4 }, "wall.mat"));

    sed::Sector& s2 = lvl.newSector();
    addBoxSectorVerticesAndOuterFaces(s2, -1.0, 1.0, 1.0, 3.0, 0.0, 2.0);

    linkPortalPair(lvl, 0, 2, 1, 5);
    linkPortalPair(lvl, 1, 3, 2, 3);

    sed::level::JumpArcRequest req{};
    req.startPos = { 0.0, -0.1, 0.065 };
    req.horizontalDir = { 0.0, 1.0, 0.0 };
    req.startSector = 0;
    req.preset = sed::level::JumpPreset::RunJump; // speedXY=2.0, velZ=1.5 -> flight ~0.75s -> range ~1.5 JKU -> lands at y ~1.4 in s2!

    const auto cleanJump = sed::level::traceBallisticJumpArc(lvl, req);
    check(cleanJump.landed && cleanJump.landingSector == 2 && cleanJump.walkableLanding && !cleanJump.clippedCeiling,
        "jump-arc: RunJump crosses 1.0 JKU chasm cleanly onto walkable far ledge");
    check(cleanJump.landingFallDamage == 0.0, "jump-arc: level RunJump incurs zero fall damage");

    // Now lower the portal lintel between s0 and s1 to z = 0.22 so the upward RunJump (apex ~0.346 + 0.065 = 0.411) clips it!
    sed::Level lintelLvl = lvl;
    // Lower ceiling of s0/s1 portal by setting s0 ceiling & portal top to z = 0.25:
    for (const int vi : { 4, 5, 6, 7 })
    {
        lintelLvl.sectors[0].vertices[static_cast<std::size_t>(vi)].z = 0.25;
        lintelLvl.sectors[1].vertices[static_cast<std::size_t>(vi)].z = 0.25;
    }
    const auto clippedJump = sed::level::traceBallisticJumpArc(lintelLvl, req);
    check(clippedJump.clippedCeiling, "jump-arc: low ceiling/lintel clips upward jump arc");

    // Steep landing slope test: tilt Sector 0's floor so inward normal has n_z = 0.65 (<= 0.80 -> slide-off!).
    // A plane z = a*y with unit normal (-0, -a, 1)/sqrt(1+a^2): choose a = sqrt(1/0.65^2 - 1) = 1.1699 -> n_z = 0.650!
    sed::Level slopeLvl{};
    slopeLvl.header.gravity = 4.0;
    sed::Sector& ramp = slopeLvl.newSector();
    const double slopeK = std::sqrt(1.0 / (0.65 * 0.65) - 1.0);
    ramp.vertices = {
        { -2.0, -2.0, -2.0 * slopeK },
        { 2.0, -2.0, -2.0 * slopeK },
        { 2.0, 2.0, 2.0 * slopeK },
        { -2.0, 2.0, 2.0 * slopeK },
        { -2.0, -2.0, 5.0 },
        { 2.0, -2.0, 5.0 },
        { 2.0, 2.0, 5.0 },
        { -2.0, 2.0, 5.0 },
    };
    ramp.surfaces.push_back(makeSurface({ 0, 1, 2, 3 }, "ramp.mat", 4, sed::SF_Floor));
    ramp.surfaces.push_back(makeSurface({ 4, 7, 6, 5 }, "ceil.mat"));
    ramp.surfaces.push_back(makeSurface({ 3, 2, 6, 7 }, "wall.mat"));
    ramp.surfaces.push_back(makeSurface({ 1, 0, 4, 5 }, "wall.mat"));
    ramp.surfaces.push_back(makeSurface({ 2, 1, 5, 6 }, "wall.mat"));
    ramp.surfaces.push_back(makeSurface({ 0, 3, 7, 4 }, "wall.mat"));

    sed::level::JumpArcRequest dropReq{};
    dropReq.startPos = { 0.0, 0.0, 2.5 };
    dropReq.startSector = 0;
    dropReq.preset = sed::level::JumpPreset::Custom;
    dropReq.customSpeedXY = 0.0;
    dropReq.customVelZ = 0.0;
    const auto steepDrop = sed::level::traceBallisticJumpArc(slopeLvl, dropReq);
    check(steepDrop.landed && std::abs(steepDrop.landingNormal.z - 0.65) < 0.02,
        "jump-arc: steep ramp landing normal n_z ~= 0.65");
    check(!steepDrop.walkableLanding && steepDrop.slideOffHazard,
        "jump-arc: steep slope (n_z = 0.65 <= 0.80) flagged as slide-off hazard");
    check(steepDrop.landingFallDamage > 1.0,
        "jump-arc: 2.5 JKU free-fall onto ramp reports positive Sith fall damage");
}

void testWaterRefractionTirAndPerBodyAbsorption()
{
    // Air sector 0: x in [0, 4], y in [-1, 1], z in [1.0, 3.0]
    // Water sector 1 (SECF_Underwater): x in [0, 4], y in [-1, 1], z in [0.0, 1.0] (1.0 JKU deep!)
    sed::Level poolLvl{};
    sed::Sector& air = poolLvl.newSector();
    addBoxSectorVerticesAndOuterFaces(air, 0.0, 4.0, -1.0, 1.0, 1.0, 3.0);

    sed::Sector& water = poolLvl.newSector();
    water.flags = sed::SECF_Underwater;
    water.tint = { 0.4f, 0.7f, 0.9f, 1.0f };
    addBoxSectorVerticesAndOuterFaces(water, 0.0, 4.0, -1.0, 1.0, 0.0, 1.0);
    // Air floor (surf 0) <-> Water ceiling (surf 1)
    linkPortalPair(poolLvl, 0, 0, 1, 1);

    // Cast 45-deg downward sky ray from (0.5, 0.0, 2.0) -> hits water surface z=1.0 at x=1.500:
    // - Straight ray (refractWater = false) hits pool floor z=0.0 at x = 2.500!
    // - Refracted ray (refractWater = true, eta = 1/1.333 -> 32.037 deg) hits pool floor z=0.0 at x = 2.126!
    const sed::TVector skyDir = sed::TVector{ 1.0, 0.0, -1.0 }.Normalized();
    const auto straightHit = sed::level::traceWaterOpticalRay(poolLvl, 0, { 0.5, 0.0, 2.0 }, skyDir, 10.0, false);
    const auto refractedHit = sed::level::traceWaterOpticalRay(poolLvl, 0, { 0.5, 0.0, 2.0 }, skyDir, 10.0, true);

    check(straightHit.hitSolid && std::abs(straightHit.hitPos.x - 2.500) < 1e-3,
        "water-ray: unrefracted 45-deg sky ray hits pool floor at x = 2.500");
    check(refractedHit.hitSolid && refractedHit.refracted && !refractedHit.totalInternalReflection
            && std::abs(refractedHit.hitPos.x - 2.126) < 2e-3,
        "water-ray: Snell-refracted 45-deg sky ray bends to 32.0 deg and hits pool floor at x = 2.126");

    // Cast 73-deg upward underwater ray (> 48.6-deg critical angle!) from (0.2, 0.0, 0.5):
    // Must undergo Total Internal Reflection at z=1.0 and hit the underwater pool floor/wall instead of escaping!
    const double rad73 = sed::DegToRad(73.0);
    const sed::TVector steepUpDir{ std::sin(rad73), 0.0, std::cos(rad73) };
    const auto tirHit = sed::level::traceWaterOpticalRay(poolLvl, 1, { 0.2, 0.0, 0.5 }, steepUpDir, 10.0, true);
    check(tirHit.totalInternalReflection && tirHit.finalSector == 1 && tirHit.hitPos.z < 0.99,
        "water-ray: 73-deg underwater upward ray reflects via Total Internal Reflection back into pool");

    // Per-body absorption invariance: 0.5 JKU in 1 underwater sector vs 5 split underwater sectors (5 x 0.1 JKU)!
    const sed::ColorF poolTint{ 0.36f, 0.64f, 0.81f, 1.0f };
    const std::vector<sed::level::WaterSegmentSpan> singleSpan = {
        { false, 1.2, sed::ColorWhite },
        { true, 0.5, poolTint },
    };
    const std::vector<sed::level::WaterSegmentSpan> splitFiveSpans = {
        { false, 1.2, sed::ColorWhite },
        { true, 0.1, poolTint },
        { true, 0.1, poolTint },
        { true, 0.1, poolTint },
        { true, 0.1, poolTint },
        { true, 0.1, poolTint },
    };
    const sed::ColorF att1 = sed::level::computePerBodyWaterAttenuation(singleSpan);
    const sed::ColorF att5 = sed::level::computePerBodyWaterAttenuation(splitFiveSpans);
    check(std::abs(att1.r - 0.60f) < 0.005f && std::abs(att1.g - 0.80f) < 0.005f && std::abs(att1.b - 0.90f) < 0.005f,
        "water-absorption: 0.5 JKU pool attenuates by tint^0.5");
    check(std::abs(att1.r - att5.r) < 0.005f && std::abs(att1.g - att5.g) < 0.005f && std::abs(att1.b - att5.b) < 0.005f,
        "water-absorption: 5-sector split underwater pool matches 1-sector pool within < 0.005");
}

void testStaticLevelGeo3doShadowCasters()
{
    sed::Level lvl{};
    lvl.kind = sed::ProjectType::MOTS;
    lvl.header.gravity = 4.0;
    sed::level::levelCreateSectorPrimitiveBox(lvl, sed::level::SectorPrimitive::Cube, { -2.0, -2.0, 0.0 }, { 2.0, 2.0, 2.0 });
    sed::Sector& room = lvl.sectors[0];
    room.ambient = { 0.0f, 0.0f, 0.0f, 1.0f };
    int floorFace = -1;
    int ceilFace = -1;
    for (std::size_t s = 0; s < room.surfaces.size(); ++s)
    {
        if (room.surfaces[s].normal.z > 0.9)
        {
            floorFace = static_cast<int>(s);
        }
        else if (room.surfaces[s].normal.z < -0.9)
        {
            ceilFace = static_cast<int>(s);
        }
    }
    check(floorFace >= 0 && ceilFace >= 0, "levelgeo-shadow: room floor and ceiling identified");
    // Make ceiling sky so sky gather rays illuminate floor unless occluded by a LEVELGEO 3DO!
    room.surfaces[static_cast<std::size_t>(ceilFace)].surfaceFlags |= sed::SF_SkyCeiling;
    room.surfaces[static_cast<std::size_t>(ceilFace)].light = 0;

    // Build a horizontal slab 3DO covering [-1.8, 1.8] x [-1.8, 1.8] at local z = 0.0.
    sed::assets::Model3do canopy{};
    canopy.version = 2.1;
    canopy.geosetCount = 1;
    canopy.hierarchyTransformsApplied = false;
    canopy.materials = { "pillar.mat" };
    sed::assets::Model3doMesh mesh{};
    mesh.name = "canopy";
    mesh.geo = 4;
    mesh.light = 3;
    mesh.tex = 1;
    mesh.vertices = {
        { -2.0, -2.0, 0.0, sed::ColorWhite },
        { 2.0, -2.0, 0.0, sed::ColorWhite },
        { 2.0, 2.0, 0.0, sed::ColorWhite },
        { -2.0, 2.0, 0.0, sed::ColorWhite },
    };
    mesh.texVertices = { { 0.0f, 0.0f }, { 1.0f, 0.0f }, { 1.0f, 1.0f }, { 0.0f, 1.0f } };
    sed::assets::Model3doFace face{};
    face.material = 0;
    face.geo = 4;
    face.light = 3;
    face.tex = 1;
    face.vertices = { 0, 1, 2, 3 };
    face.texVertices = { 0, 1, 2, 3 };
    mesh.faces.push_back(face);
    canopy.meshes.push_back(mesh);
    sed::assets::Model3doNode root{};
    root.id = 0;
    root.type = 1;
    root.mesh = 0;
    root.parent = -1;
    root.name = "k_root";
    canopy.nodes.push_back(root);
    const std::string canopyText = sed::assets::saveTo3DO(canopy);

    sed::assets::ResourceLocator locator;
    locator.setPrimaryResourceOverride("canopy.3do", [&]() {
        std::vector<std::byte> bytes(canopyText.size());
        for (std::size_t i = 0; i < canopyText.size(); ++i)
        {
            bytes[i] = static_cast<std::byte>(static_cast<unsigned char>(canopyText[i]));
        }
        return bytes;
    });

    sed::assets::Templates tpls;
    {
        sed::ThingTemplate archTpl{};
        archTpl.name = "arch_canopy";
        archTpl.parent = "_walkstruct";
        sed::TplValue mVal{};
        mVal.name = "model3d";
        mVal.type = sed::ValueType::str;
        mVal.stringValue = "canopy.3do";
        archTpl.values.push_back(mVal);
        sed::TplValue moveVal{};
        moveVal.name = "move";
        moveVal.type = sed::ValueType::str;
        moveVal.stringValue = "none";
        archTpl.values.push_back(moveVal);
        sed::TplValue tfVal{};
        tfVal.name = "thingflags";
        tfVal.type = sed::ValueType::flag;
        tfVal.intValue = 0x48; // LEVELGEO | ARCH
        tfVal.stringValue = "0x48";
        archTpl.values.push_back(tfVal);
        tpls.addOrUpdate(archTpl);

        sed::ThingTemplate pickupTpl{};
        pickupTpl.name = "healthpack";
        pickupTpl.parent = "_powerup";
        pickupTpl.values.push_back(mVal);
        sed::TplValue typeVal{};
        typeVal.name = "type";
        typeVal.type = sed::ValueType::str;
        typeVal.stringValue = "item";
        pickupTpl.values.push_back(typeVal);
        sed::TplValue pickupFlags{};
        pickupFlags.name = "thingflags";
        pickupFlags.type = sed::ValueType::flag;
        pickupFlags.intValue = 0x48; // even if flagged, item type must be excluded!
        pickupFlags.stringValue = "0x48";
        pickupTpl.values.push_back(pickupFlags);
        tpls.addOrUpdate(pickupTpl);
    }

    // Place ONLY healthpack first -> must produce ZERO blockers!
    {
        sed::Level pickupOnlyLvl = lvl;
        sed::Thing& hp = pickupOnlyLvl.newThing();
        hp.sector = 0;
        hp.name = "healthpack";
        hp.templateName = "healthpack";
        hp.z = 1.0;
        const auto hpBlockers = sed::level::collectStaticLevelGeoBlockers(pickupOnlyLvl, tpls, locator);
        check(hpBlockers.empty(), "levelgeo-shadow: healthpack pickup excluded from static world shadow blockers");
    }

    // Place static LEVELGEO canopy at z = 1.0 -> must extract opaque triangles and cast shadow onto floor!
    sed::Thing& arch = lvl.newThing();
    arch.sector = 0;
    arch.name = "arch_canopy";
    arch.templateName = "arch_canopy";
    arch.z = 1.0;
    const auto blockers = sed::level::collectStaticLevelGeoBlockers(lvl, tpls, locator);
    check(blockers.size() == 2, "levelgeo-shadow: static LEVELGEO canopy yields 2 blocker triangles");

    sed::level::RayLightingOptions rayOpts{};
    rayOpts.samples = 32;
    rayOpts.bounces = 0;
    rayOpts.skyIntensity = 1.0;
    const std::vector<std::int32_t> targets = { 0 };

    sed::Level unshadowed = lvl;
    const auto resOpen = sed::level::bakeRayLighting(unshadowed, targets, rayOpts, {}, {});
    sed::Level shadowed = lvl;
    const auto resBlocked = sed::level::bakeRayLighting(shadowed, targets, rayOpts, {}, blockers);
    check(resOpen.succeeded && resBlocked.succeeded, "levelgeo-shadow: bakeRayLighting succeeds with LEVELGEO blockers");

    const float unshadowedFloor =
        unshadowed.sectors[0].surfaces[static_cast<std::size_t>(floorFace)].texVertices[0].color.r;
    const float shadowedFloor =
        shadowed.sectors[0].surfaces[static_cast<std::size_t>(floorFace)].texVertices[0].color.r;
    check(unshadowedFloor > 0.05f && shadowedFloor < unshadowedFloor * 0.5f,
        "levelgeo-shadow: placed LEVELGEO 3DO casts sky shadow onto room floor");
}

} // namespace

int main()
{
    testAiSightFloorLipAndStealthMath();
    testBallisticJumpChasmLintelAndSteepSlope();
    testWaterRefractionTirAndPerBodyAbsorption();
    testStaticLevelGeo3doShadowCasters();

    if (g_failures != 0)
    {
        std::cerr << g_failures << " test failure(s) in sed_gameplay_sight_and_water_rays_tests\n";
        return 1;
    }
    return 0;
}
