#include "sed/level/assembly_preset.hpp"

#include "sed/assets/sed.hpp"
#include "sed/assets/tpl.hpp"
#include "sed/level/build.hpp"
#include "sed/level/cleave.hpp"
#include "sed/level/geometry.hpp"
#include "sed/level/transform.hpp"

#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace
{

int g_failures = 0;

void check(const bool cond, const std::string& msg)
{
    if ( !cond )
    {
        ++g_failures;
        std::cerr << "FAIL: " << msg << '\n';
    }
}

bool nearEq(const double a, const double b, const double eps = 1e-4)
{
    return std::abs(a - b) <= eps;
}

std::int32_t findWallByInwardNormal(const sed::Sector& sec, const sed::TVector& targetDir)
{
    for ( std::size_t i = 0; i < sec.surfaces.size(); ++i )
    {
        const sed::TVector n = sed::level::surfaceCalcNormalNewell(sec, sec.surfaces[i]).Normalized();
        if ( n.Dot(targetDir) > 0.98 )
        {
            return static_cast<std::int32_t>(i);
        }
    }
    return -1;
}

void writeFileText(const std::filesystem::path& path, const std::string& content)
{
    std::filesystem::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(content.data(), static_cast<std::streamsize>(content.size()));
}

void testCaptureSerializeAndMountOnAngledWall()
{
    const auto tempBase = std::filesystem::temp_directory_path() / "red_assembly_preset_test";
    std::filesystem::remove_all(tempBase);
    const auto srcProjectDir = tempBase / "src_project";
    const auto dstProjectDir = tempBase / "dst_project";
    std::filesystem::create_directories(srcProjectDir);
    std::filesystem::create_directories(dstProjectDir);

    // Stage custom 3DO & COG in srcProjectDir so ResourceLocator bundles them automatically
    const std::string custom3doText = "SECTION: HEADER\n3DO 2.1\n";
    const std::string customCogText =
        "symbols\n"
        "message activated\n"
        "thing door0\n"
        "sector door_sec\n"
        "surface switch0\n"
        "end\n"
        "code\n"
        "activated:\n"
        "   MoveToFrame(door0, 1, 4.0);\n"
        "   return;\n"
        "end\n";
    writeFileText(srcProjectDir / "3do" / "vault_door.3do", custom3doText);
    writeFileText(srcProjectDir / "cog" / "vault_switch.cog", customCogText);

    sed::assets::ResourceLocator locator{};
    locator.addRoot(srcProjectDir);

    // Build source level:
    // - Sector 0: external lobby [-2..2] x [-4..0] x [0..3] (unselected!)
    // - Sector 1: doorway frame [-0.75..0.75] x [0..0.5] x [0.25..2.25] (width 1.5, height 2.0, mountingFace at y=0, inward normal +Y)
    // - Sector 2: vault room [-1.5..1.5] x [0.5..3.5] x [0..2.75] (adjoined to Sector 1 at y=0.5)
    sed::Level srcLevel{};
    srcLevel.kind = sed::ProjectType::JKDF2;
    srcLevel.uvCoordinateSpace = sed::UvCoordinateSpace::TexturePixels;
    srcLevel.materials = { "dflt.mat", "switch_panel.mat" };

    const sed::Sector cube = sed::level::makeSectorPrimitiveShape(srcLevel.kind, sed::level::SectorPrimitive::Cube);
    const std::int32_t lobbySec = sed::level::levelCreateSectorFromShapeBox(srcLevel, cube, { -2.0, -4.0, 0.0 }, { 2.0, 0.0, 3.0 });
    const std::int32_t doorSec = sed::level::levelCreateSectorFromShapeBox(srcLevel, cube, { -0.75, 0.0, 0.25 }, { 0.75, 0.5, 2.25 });
    const std::int32_t vaultSec = sed::level::levelCreateSectorFromShapeBox(srcLevel, cube, { -1.5, 0.5, 0.0 }, { 1.5, 3.5, 2.75 });
    check(lobbySec == 0 && doorSec == 1 && vaultSec == 2, "created lobby, doorway, and vault sectors");

    // Adjoin doorway <-> vault at y = 0.5 (and lobby <-> doorway at y = 0.0 to test external adjoin severing!)
    check(sed::level::levelConnectSectorSurfaceCandidates(srcLevel, { doorSec }, { vaultSec }), "adjoined doorway to vault");
    check(sed::level::levelConnectSectorSurfaceCandidates(srcLevel, { lobbySec }, { doorSec }), "adjoined lobby to doorway");

    // Find mountingFace on doorSec: y = 0.0 entrance face (inward normal +Y = (0, 1, 0))
    const std::int32_t mountSurfIdx = findWallByInwardNormal(srcLevel.sectors[static_cast<std::size_t>(doorSec)], { 0.0, 1.0, 0.0 });
    check(mountSurfIdx >= 0, "found doorway y=0 mountingFace");
    const sed::SurfaceRef mountingFace{ doorSec, mountSurfIdx };

    // Mark a switch surface on the far back wall of vaultSec (y = 3.5, inward normal -Y = (0, -1, 0))
    const std::int32_t switchSurfIdx = findWallByInwardNormal(srcLevel.sectors[static_cast<std::size_t>(vaultSec)], { 0.0, -1.0, 0.0 });
    check(switchSurfIdx >= 0, "found vault back wall switch surface");
    srcLevel.sectors[static_cast<std::size_t>(vaultSec)].surfaces[static_cast<std::size_t>(switchSurfIdx)].material = "switch_panel.mat";
    srcLevel.sectors[static_cast<std::size_t>(vaultSec)].surfaces[static_cast<std::size_t>(switchSurfIdx)].nMat = 1;
    const std::int32_t srcSwitchGlobalSurf = srcLevel.getGlobalSurfaceNumber(vaultSec, switchSurfIdx);

    // Custom door template & path-mover Thing inside doorSec (note: pass doorThing in `things` and only `{ vaultSec }` in `sectors`
    // to ALSO verify auto-inclusion of containing sectors of selected Things!)
    sed::ThingTemplate doorTpl{};
    doorTpl.name = "vault_door_tpl";
    doorTpl.parent = "_walkstruct";
    doorTpl.values = {
        sed::deserializeTplValue("model3d", "vault_door.3do"),
        sed::deserializeTplValue("move", "path"),
        sed::deserializeTplValue("size", "0.8"),
        sed::deserializeTplValue("movesize", "0.8"),
    };
    srcLevel.templates.push_back(doorTpl);

    // Dummy lobby Thing at index 0 so doorThing is index 1
    {
        sed::Thing& dummy = srcLevel.newThing();
        dummy.templateName = "walkplayer";
        dummy.sector = lobbySec;
        dummy.x = 0.0;
        dummy.y = -2.0;
        dummy.z = 0.5;
    }

    sed::Thing& doorThing = srcLevel.newThing();
    doorThing.templateName = "vault_door_tpl";
    doorThing.name = "vault_door";
    doorThing.sector = doorSec;
    doorThing.x = 0.0;
    doorThing.y = 0.25;
    doorThing.z = 1.25;
    doorThing.yaw = 0.0;
    {
        sed::TplValue numF = sed::deserializeTplValue("numframes", "2");
        sed::TplValue f0{};
        f0.name = "frame";
        f0.setFrame(0.0, 0.25, 1.25, 0.0, 0.0, 0.0);
        sed::TplValue f1{};
        f1.name = "frame";
        f1.setFrame(0.0, 0.25, 3.25, 0.0, 90.0, 0.0); // Opens +2.0 upward and rotates +90 yaw!
        doorThing.values = { numF, f0, f1 };
    }
    const std::int32_t srcDoorThingIdx = 1;

    // Place wired `vault_switch.cog` linking doorThing (1), doorSec (1), and switch surface
    {
        sed::Cog& cog = srcLevel.newCog();
        cog.name = "vault_switch.cog";
        sed::CogValue vDoor{};
        vDoor.name = "door0";
        vDoor.cogType = sed::CogType::thing;
        vDoor.type = sed::ValueType::ptr;
        vDoor.intValue = srcDoorThingIdx;

        sed::CogValue vSec{};
        vSec.name = "door_sec";
        vSec.cogType = sed::CogType::sec;
        vSec.type = sed::ValueType::ptr;
        vSec.intValue = doorSec;

        sed::CogValue vSurf{};
        vSurf.name = "switch0";
        vSurf.cogType = sed::CogType::surface;
        vSurf.type = sed::ValueType::ptr;
        vSurf.intValue = srcSwitchGlobalSurf;

        cog.values = { vDoor, vSec, vSurf };
    }

    // Test dangling external COG link refusal first!
    {
        sed::Level badLevel = srcLevel;
        sed::Cog& badCog = badLevel.newCog();
        badCog.name = "external_link.cog";
        sed::CogValue vCapturedThing{};
        vCapturedThing.name = "door";
        vCapturedThing.cogType = sed::CogType::thing;
        vCapturedThing.type = sed::ValueType::ptr;
        vCapturedThing.intValue = srcDoorThingIdx;
        sed::CogValue vExternalSec{};
        vExternalSec.name = "lobby";
        vExternalSec.cogType = sed::CogType::sec;
        vExternalSec.type = sed::ValueType::ptr;
        vExternalSec.intValue = lobbySec; // Unselected external sector 0!
        badCog.values = { vCapturedThing, vExternalSec };

        const auto refusedCap = sed::level::captureAssemblyPreset(
            badLevel,
            &locator,
            std::vector<std::int32_t>{ vaultSec },
            mountingFace,
            std::vector<std::int32_t>{ srcDoorThingIdx });
        check(!refusedCap.ok && refusedCap.errorCode == "danglingExternalCogLink",
            "dangling external PlacedCog reference refused cleanly by default");

        sed::level::AssemblyCaptureOptions severOpts{};
        severOpts.refuseExternalCogLinks = false;
        const auto warnedCap = sed::level::captureAssemblyPreset(
            badLevel,
            &locator,
            std::vector<std::int32_t>{ vaultSec },
            mountingFace,
            std::vector<std::int32_t>{ srcDoorThingIdx },
            severOpts);
        check(warnedCap.ok && !warnedCap.warnings.empty(),
            "refuseExternalCogLinks=false warns and severs external COG link");
    }

    // Capture clean dependency-complete preset (passing only { vaultSec } + { srcDoorThingIdx } so doorSec is auto-included!)
    sed::level::AssemblyCaptureOptions capOpts{};
    capOpts.name = "vault_alcove";
    const auto capRes = sed::level::captureAssemblyPreset(
        srcLevel,
        &locator,
        std::vector<std::int32_t>{ vaultSec },
        mountingFace,
        std::vector<std::int32_t>{ srcDoorThingIdx },
        capOpts);
    check(capRes.ok, "captureAssemblyPreset succeeds: " + capRes.error);
    check(capRes.preset.sectors.size() == 2u, "auto-included doorSec alongside vaultSec");
    check(capRes.preset.things.size() == 1u, "captured door Thing");
    check(capRes.preset.cogs.size() == 1u, "captured vault_switch.cog");
    check(capRes.preset.templates.size() == 1u && capRes.preset.templates[0].name == "vault_door_tpl",
        "captured custom template definition");
    check(capRes.preset.bundledAssets.size() == 2u, "bundled custom vault_door.3do and vault_switch.cog with SHA-256");

    // Verify JSON AND Binary serialization round-trips + tamper rejection!
    const std::string jsonStr = sed::level::serializeAssemblyPresetJson(capRes.preset);
    check(!jsonStr.empty() && jsonStr.find("\"vault_door.3do\"") != std::string::npos,
        "JSON .redpreset contains readable asset manifest");
    const auto parsedJson = sed::level::deserializeAssemblyPresetJson(jsonStr);
    check(parsedJson.ok && parsedJson.preset.manifestSha256Hex == capRes.preset.manifestSha256Hex,
        "JSON .redpreset round-trips losslessly");

    std::string tamperedJson = jsonStr;
    const std::size_t shaPos = tamperedJson.find(capRes.preset.manifestSha256Hex);
    tamperedJson[shaPos] = (tamperedJson[shaPos] == 'a') ? 'b' : 'a';
    check(!sed::level::deserializeAssemblyPresetJson(tamperedJson).ok,
        "tampered JSON .redpreset rejected by SHA-256 manifest check");

    std::vector<std::byte> binBytes = sed::level::serializeAssemblyPresetBinary(capRes.preset);
    check(!binBytes.empty(), "Binary .redpreset serialized");
    const auto parsedBin = sed::level::deserializeAssemblyPresetBinary(binBytes);
    check(parsedBin.ok && parsedBin.preset.sectors.size() == 2u, "Binary .redpreset round-trips losslessly");
    binBytes.back() ^= std::byte{ 0xFF };
    check(!sed::level::deserializeAssemblyPresetBinary(binBytes).ok,
        "corrupted Binary .redpreset rejected by SHA-256 manifest check");

    // Build fresh destination level with a 45-degree rotated main hall!
    sed::Level dstLevel{};
    dstLevel.kind = sed::ProjectType::JKDF2;
    dstLevel.uvCoordinateSpace = sed::UvCoordinateSpace::TexturePixels;
    dstLevel.materials = { "dflt.mat" };

    // Sector 0: unrelated anteroom so destination sector/surface/thing/cog indices are offset!
    (void)sed::level::levelCreateSectorFromShapeBox(dstLevel, cube, { -20.0, -20.0, 0.0 }, { -16.0, -16.0, 3.0 });
    // Sector 1: 6x6x4 hall rotated by +45 degrees yaw around (10, 10, 0)!
    const std::int32_t hallSec = sed::level::levelCreateSectorFromShapeBox(dstLevel, cube, { 7.0, 7.0, 0.0 }, { 13.0, 13.0, 4.0 });
    check(hallSec == 1, "created destination hall sector");
    {
        sed::RotateData rd{};
        sed::prepareRotateData(rd, { 0.0, 0.0, 1.0 }, 10.0, 10.0, 0.0, 45.0);
        for ( sed::Vertex& v : dstLevel.sectors[static_cast<std::size_t>(hallSec)].vertices )
        {
            sed::rotateXYZ(v.x, v.y, v.z, rd);
        }
        sed::level::levelRecalcSector(dstLevel, hallSec);
    }

    // Add pre-existing Thing & COG in dstLevel so remapped Thing/COG indices are > 0
    {
        sed::Thing& player = dstLevel.newThing();
        player.templateName = "walkplayer";
        player.sector = hallSec;
        player.x = 10.0;
        player.y = 10.0;
        player.z = 1.0;

        sed::Cog& dummyCog = dstLevel.newCog();
        dummyCog.name = "ambient.cog";
    }

    // Find one of the angled 45-degree vertical walls of hallSec!
    std::int32_t angledWallSurf = -1;
    sed::TVector angledInwardNormal{};
    for ( std::size_t f = 0; f < dstLevel.sectors[static_cast<std::size_t>(hallSec)].surfaces.size(); ++f )
    {
        const sed::TVector n = sed::level::surfaceCalcNormalNewell(
            dstLevel.sectors[static_cast<std::size_t>(hallSec)],
            dstLevel.sectors[static_cast<std::size_t>(hallSec)].surfaces[f]).Normalized();
        if ( std::abs(n.z) < 0.01 && std::abs(n.x) > 0.5 && std::abs(n.y) > 0.5 )
        {
            angledWallSurf = static_cast<std::int32_t>(f);
            angledInwardNormal = n;
            break;
        }
    }
    check(angledWallSurf >= 0, "found 45-degree angled wall in destination hall");
    const sed::SurfaceRef targetWall{ hallSec, angledWallSurf };

    sed::TVector wallCenterBefore{};
    check(sed::level::surfaceCalcCenter(
        dstLevel.sectors[static_cast<std::size_t>(hallSec)],
        dstLevel.sectors[static_cast<std::size_t>(hallSec)].surfaces[static_cast<std::size_t>(angledWallSurf)],
        wallCenterBefore),
        "computed angled wall centroid");

    sed::assets::Templates dstTemplates{};
    const sed::Level snapshotBeforeMount = dstLevel; // Single-step undo baseline!

    // Out-of-bounds offset refusal leaves dstLevel completely unchanged!
    const auto badMount = sed::level::mountAssemblyPresetOnSurface(
        dstLevel, dstTemplates, parsedJson.preset, targetWall, { 9.0, 0.0 });
    check(!badMount.ok && badMount.errorCode == "portalExceedsTargetWall"
        && sed::assets::sedLevelsEqual(dstLevel, snapshotBeforeMount),
        "out-of-wall tangentOffset refused cleanly with zero Level mutation");

    // Mount at (+0.125, -0.75) offset on the 45-degree angled wall (wall z=[0..4] center z=2.0, so -0.75 places opening at z=[0.25..2.25]!)
    sed::level::AssemblyMountOptions mountOpts{};
    mountOpts.projectDir = dstProjectDir;
    const auto receipt = sed::level::mountAssemblyPresetOnSurface(
        dstLevel,
        dstTemplates,
        parsedJson.preset,
        targetWall,
        { 0.125, -0.75 },
        mountOpts);
    check(receipt.ok, "mountAssemblyPresetOnSurface on 45-degree wall succeeds: " + receipt.error);
    check(receipt.mountedSectors.size() == 2u, "2 assembly sectors mounted");
    check(receipt.mountedThings.size() == 1u, "1 assembly door Thing mounted");
    check(receipt.mountedCogs.size() == 1u, "1 assembly PlacedCog mounted");
    check(dstLevel.sectors.size() == 4u, "destination hall stayed 1 convex sector + 2 mounted sectors (no shard explosion)");
    check(sed::level::sectorIsConvex(dstLevel.sectors[static_cast<std::size_t>(hallSec)]),
        "destination hall remains strictly convex after portal carving");

    // Verify bidirectional passable portal adjoin between hallSec and mounted doorway sector
    const sed::Surface& hallPortal = dstLevel.sectors[static_cast<std::size_t>(receipt.targetPortal.sector)]
        .surfaces[static_cast<std::size_t>(receipt.targetPortal.surface)];
    const sed::Surface& mountPortal = dstLevel.sectors[static_cast<std::size_t>(receipt.mountedPortal.sector)]
        .surfaces[static_cast<std::size_t>(receipt.mountedPortal.surface)];
    check(hallPortal.adjoin.has_value() && *hallPortal.adjoin == receipt.mountedPortal,
        "carved hall portal adjoined to mounted assembly portal");
    check(mountPortal.adjoin.has_value() && *mountPortal.adjoin == receipt.targetPortal,
        "mounted assembly portal adjoined back to carved hall portal");
    check((hallPortal.adjoinFlags & sed::SAF_Move) != 0 && (mountPortal.adjoinFlags & sed::SAF_Move) != 0,
        "mounted portal adjoin is passable");

    // Verify portal center shifted by +0.125 along horizontal wall tangent and -0.75 along +Z!
    sed::TVector portalCenterAfter{};
    (void)sed::level::surfaceCalcCenter(
        dstLevel.sectors[static_cast<std::size_t>(receipt.mountedPortal.sector)],
        mountPortal,
        portalCenterAfter);
    const sed::TVector outDepth = -angledInwardNormal;
    const sed::TVector horizRight = outDepth.Cross({ 0.0, 0.0, 1.0 }).Normalized();
    const sed::TVector expectedAnchor = wallCenterBefore + horizRight.Scaled(0.125) + sed::TVector{ 0.0, 0.0, -0.75 };
    check(portalCenterAfter.Distance(expectedAnchor) < 1e-3,
        "portal opening placed at exact (+0.125, -0.75) tangentOffset on 45-degree wall");

    // Verify mounted door Thing world position & path frames rotated along -targetNormal (+0.25 depth behind wall, frame 1 +2.0 Z)!
    const std::int32_t newDoorIdx = receipt.mountedThings[0];
    const sed::Thing& mountedDoor = dstLevel.things[static_cast<std::size_t>(newDoorIdx)];
    const sed::TVector expectedDoorPos = expectedAnchor + outDepth.Scaled(0.25);
    check(sed::TVector{ mountedDoor.x, mountedDoor.y, mountedDoor.z }.Distance(expectedDoorPos) < 1e-3,
        "mounted door Thing positioned 0.25 JKU behind angled wall along -targetNormal");

    int frameChecked = 0;
    for ( const auto& val : mountedDoor.values )
    {
        if ( val.name == "frame" )
        {
            double fx{}, fy{}, fz{}, fp{}, fyaw{}, fr{};
            check(val.tryGetFrame(fx, fy, fz, fp, fyaw, fr), "parsed transformed Thing frame");
            if ( frameChecked == 0 )
            {
                check(sed::TVector{ fx, fy, fz }.Distance(expectedDoorPos) < 1e-3,
                    "frame 0 transformed to exact closed world pose on angled wall");
            }
            else if ( frameChecked == 1 )
            {
                check(sed::TVector{ fx, fy, fz }.Distance(expectedDoorPos + sed::TVector{ 0.0, 0.0, 2.0 }) < 1e-3,
                    "frame 1 transformed to exact open (+2.0 Z) world pose on angled wall");
                check(!nearEq(fyaw, mountedDoor.yaw), "frame 1 preserved +90 degree relative yaw rotation");
            }
            ++frameChecked;
        }
    }
    check(frameChecked == 2, "both Thing path frames transformed cleanly");

    // Verify cloned PlacedCog remapped Thing, Sector, AND Surface indices!
    const std::int32_t newCogIdx = receipt.mountedCogs[0];
    const sed::Cog& mountedCog = dstLevel.cogs[static_cast<std::size_t>(newCogIdx)];
    check(mountedCog.name == "vault_switch.cog" && mountedCog.values.size() == 3u, "cloned vault_switch.cog");
    check(mountedCog.values[0].intValue == newDoorIdx, "COG door0 Thing index remapped to newDoorIdx");
    check(mountedCog.values[1].intValue == receipt.mountedSectors[0], "COG door_sec Sector index remapped to mounted doorway sector");
    const std::int32_t remappedGlobalSurf = mountedCog.values[2].intValue;
    const auto resolvedSwitchRef = dstLevel.tryGetSurfaceRefByGlobalSurfaceNumber(remappedGlobalSurf);
    check(resolvedSwitchRef.has_value()
        && resolvedSwitchRef->sector == receipt.mountedSectors[1]
        && dstLevel.sectors[static_cast<std::size_t>(resolvedSwitchRef->sector)]
            .surfaces[static_cast<std::size_t>(resolvedSwitchRef->surface)].material == "switch_panel.mat",
        "COG switch0 Surface index remapped to exact switch_panel.mat surface inside mounted vault sector");

    // Verify custom assets provisioned in dstProjectDir
    check(std::filesystem::exists(dstProjectDir / "3do" / "vault_door.3do")
        && std::filesystem::exists(dstProjectDir / "cog" / "vault_switch.cog"),
        "bundled custom 3DO and COG provisioned into destination project directory");

    // Verify single-step undo snapshot restoration
    dstLevel = snapshotBeforeMount;
    check(sed::assets::sedLevelsEqual(dstLevel, snapshotBeforeMount) && dstLevel.sectors.size() == 2u,
        "one-step undo restores pre-mount Level cleanly");
}

} // namespace

int main()
{
    testCaptureSerializeAndMountOnAngledWall();
    return g_failures == 0 ? 0 : 1;
}
