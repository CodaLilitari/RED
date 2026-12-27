#include "sed/level/retail_and_portal_hygiene.hpp"

#include "sed/assets/cmp.hpp"
#include "sed/assets/jkl.hpp"
#include "sed/assets/mat_write.hpp"
#include "sed/assets/png.hpp"
#include "sed/assets/resource_locator.hpp"
#include "sed/level.hpp"
#include "sed/level/build.hpp"
#include "sed/level/cleave.hpp"
#include "sed/level/geometry.hpp"
#include "sed/level/sector_carve_tools.hpp"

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

sed::Level makePlayableRoomLevel(const sed::ProjectType kind = sed::ProjectType::JKDF2)
{
    sed::Level level{};
    level.kind = kind;
    level.header.version = 1;
    level.uvCoordinateSpace = sed::UvCoordinateSpace::TexturePixels;
    level.materials = { "dflt.mat", "wall.mat", "switch.mat" };
    const sed::Sector cube = sed::level::makeSectorPrimitiveShape(level.kind, sed::level::SectorPrimitive::Cube);
    (void)sed::level::levelCreateSectorFromShapeBox(
        level, cube, sed::TVector{ -2.0, -2.0, 0.0 }, sed::TVector{ 2.0, 2.0, 2.0 });
    for ( auto& surf : level.sectors[0].surfaces )
    {
        surf.geo = 4;
        surf.light = 3;
        surf.nMat = 1;
        surf.material = "wall.mat";
        if ( surf.normal.z > 0.9 )
        {
            surf.surfaceFlags |= sed::SF_Floor;
        }
    }
    return level;
}

std::int32_t globalSurfIndex(const sed::Level& level, const sed::SurfaceRef ref)
{
    std::int32_t g = 0;
    for ( std::int32_t s = 0; s < ref.sector; ++s )
    {
        g += static_cast<std::int32_t>(level.sectors[static_cast<std::size_t>(s)].surfaces.size());
    }
    return g + ref.surface;
}

void testUnreachableActivatedSurfaceLint()
{
    sed::Level level = makePlayableRoomLevel();

    // Find two distinct vertical walls (e.g. +X wall and -X wall) and cleave horizontal switch bands:
    // Wall A (+X): band z in [0.12, 0.28] -> 0.12 JKU above floor (within 0.165 JKU of z_eye = 0.102!)
    // Wall B (-X): band z in [0.45, 0.65] -> 0.45 JKU above floor (0.348 JKU from z_eye = 0.102 -> UNREACHABLE!)
    std::int32_t posXWall = -1;
    std::int32_t negXWall = -1;
    for ( std::size_t f = 0; f < level.sectors[0].surfaces.size(); ++f )
    {
        const auto& s = level.sectors[0].surfaces[f];
        if ( s.normal.x < -0.9 ) posXWall = static_cast<std::int32_t>(f); // inward normal -X -> wall at x = +2
        if ( s.normal.x > 0.9 ) negXWall = static_cast<std::int32_t>(f);  // inward normal +X -> wall at x = -2
    }
    check(posXWall >= 0 && negXWall >= 0, "reach: found +X and -X walls");

    (void)sed::level::levelCleaveSurface(level, { 0, posXWall }, sed::TVector{ 0.0, 0.0, 1.0 }, 0.0, 0.0, 0.12);
    // Find upper piece on x = +2 and cleave at z = 0.28
    for ( std::size_t f = 0; f < level.sectors[0].surfaces.size(); ++f )
    {
        const auto& s = level.sectors[0].surfaces[f];
        if ( s.normal.x < -0.9 )
        {
            double zMin = 100.0, zMax = -100.0;
            for ( const int vi : s.vertices )
            {
                zMin = std::min(zMin, level.sectors[0].vertices[static_cast<std::size_t>(vi)].z);
                zMax = std::max(zMax, level.sectors[0].vertices[static_cast<std::size_t>(vi)].z);
            }
            if ( zMin >= 0.11 && zMax > 1.0 )
            {
                (void)sed::level::levelCleaveSurface(level, { 0, static_cast<std::int32_t>(f) }, sed::TVector{ 0.0, 0.0, 1.0 }, 0.0, 0.0, 0.28);
                break;
            }
        }
    }

    // Cleave high switch on x = -2 at z in [0.45, 0.65]
    for ( std::size_t f = 0; f < level.sectors[0].surfaces.size(); ++f )
    {
        if ( level.sectors[0].surfaces[f].normal.x > 0.9 )
        {
            (void)sed::level::levelCleaveSurface(level, { 0, static_cast<std::int32_t>(f) }, sed::TVector{ 0.0, 0.0, 1.0 }, 0.0, 0.0, 0.45);
            break;
        }
    }
    for ( std::size_t f = 0; f < level.sectors[0].surfaces.size(); ++f )
    {
        const auto& s = level.sectors[0].surfaces[f];
        if ( s.normal.x > 0.9 )
        {
            double zMin = 100.0, zMax = -100.0;
            for ( const int vi : s.vertices )
            {
                zMin = std::min(zMin, level.sectors[0].vertices[static_cast<std::size_t>(vi)].z);
                zMax = std::max(zMax, level.sectors[0].vertices[static_cast<std::size_t>(vi)].z);
            }
            if ( zMin >= 0.44 && zMax > 1.0 )
            {
                (void)sed::level::levelCleaveSurface(level, { 0, static_cast<std::int32_t>(f) }, sed::TVector{ 0.0, 0.0, 1.0 }, 0.0, 0.0, 0.65);
                break;
            }
        }
    }

    sed::SurfaceRef lowSwitch{ -1, -1 };
    sed::SurfaceRef highSwitch{ -1, -1 };
    for ( std::size_t f = 0; f < level.sectors[0].surfaces.size(); ++f )
    {
        const auto& s = level.sectors[0].surfaces[f];
        double zMin = 100.0, zMax = -100.0;
        for ( const int vi : s.vertices )
        {
            zMin = std::min(zMin, level.sectors[0].vertices[static_cast<std::size_t>(vi)].z);
            zMax = std::max(zMax, level.sectors[0].vertices[static_cast<std::size_t>(vi)].z);
        }
        if ( s.normal.x < -0.9 && std::abs(zMin - 0.12) < 1e-3 && std::abs(zMax - 0.28) < 1e-3 )
        {
            lowSwitch = { 0, static_cast<std::int32_t>(f) };
        }
        if ( s.normal.x > 0.9 && std::abs(zMin - 0.45) < 1e-3 && std::abs(zMax - 0.65) < 1e-3 )
        {
            highSwitch = { 0, static_cast<std::int32_t>(f) };
        }
    }
    check(lowSwitch.surface >= 0 && highSwitch.surface >= 0, "reach: located cleaved low (0.12) and high (0.45) switches");

    auto makeSurfCog = [&](const char* name, const sed::SurfaceRef sref) {
        sed::Cog cog{};
        cog.name = name;
        sed::CogValue cv{};
        cv.name = "switch0";
        cv.cogType = sed::CogType::surface;
        cv.type = sed::ValueType::ptr;
        cv.mask = 0x448;
        cv.intValue = globalSurfIndex(level, sref);
        cv.stringValue = std::to_string(cv.intValue);
        cog.values.push_back(std::move(cv));
        level.cogs.push_back(std::move(cog));
    };
    makeSurfCog("00_doorswitch.cog", lowSwitch);
    makeSurfCog("00_doorswitch.cog", highSwitch);

    const auto issues = sed::level::lintUnreachableActivatedSurfaces(level);
    check(issues.size() == 1u, "reach: flags only the 0.45 JKU switch while passing the 0.12 JKU switch");
    if ( issues.size() == 1u )
    {
        check(issues[0].surface == highSwitch && std::abs(issues[0].minEyeDistance - (0.45 - 0.102)) < 1e-3,
            "reach: reports exact 0.348 JKU distance above floor eye-locus");
    }
}

void testCogBytecodeAndPerfHazards()
{
    const std::string badCog =
        "symbols\n"
        "message startup\n"
        "message pulse\n"
        "int bad_num=2147483648 local\n"
        "int i=0 local\n"
        "end\n"
        "code\n"
        "startup:\n"
        "   call fire;\n"
        "   return;\n"
        "fire:\n"
        "   return;\n"
        "pulse:\n"
        "   call scan_helper;\n"
        "   return;\n"
        "scan_helper:\n"
        "   for (i = 0; i < GetThingCount(); i = i + 1) {\n"
        "   }\n"
        "   return;\n"
        "end\n";

    const auto issues = sed::level::lintCogBytecodeAndPerfHazards("hazard.cog", badCog);
    const auto indy = sed::level::lintCogBytecodeAndPerfHazards("indy.cog",
        "symbols\nend\ncode\nstatechange: return;\nplayeraction: return;\nend\n",
        sed::assets::CogPreflightTarget::ijim);
    check(indy.size() == 1 && indy.front().symbolOrLabel == "statechange"
            && indy.front().code == "label_shadows_message_slot",
        "cog-lint: checks Indy message slots without MotS substitution");
    bool hasShadow = false;
    bool hasOverflow = false;
    bool hasPulseScan = false;
    for ( const auto& iss : issues )
    {
        if ( iss.code == "label_shadows_message_slot"
            && iss.severity == sed::assets::CogDiagnosticSeverity::error
            && iss.symbolOrLabel == "fire" )
        {
            hasShadow = true;
        }
        if ( iss.code == "integer_literal_overflow" ) hasOverflow = true;
        if ( iss.code == "pulse_full_thing_scan" ) hasPulseScan = true;
    }
    check(hasShadow, "cog-lint: flags fire: subroutine label overwriting exported message dispatch slot");
    check(hasOverflow, "cog-lint: flags 2147483648 int32 literal overflow");
    check(hasPulseScan, "cog-lint: flags pulse: calling GetThingCount() loop");

    const std::string cleanCog =
        "symbols\n"
        "message startup\n"
        "message pulse\n"
        "int i=0 local\n"
        "end\n"
        "code\n"
        "startup:\n"
        "   call my_init;\n"
        "   return;\n"
        "my_init:\n"
        "   return;\n"
        "pulse:\n"
        "   for (i = 0; i < GetNumPlayers(); i = i + 1) {\n"
        "   }\n"
        "   return;\n"
        "end\n";
    const auto cleanIssues = sed::level::lintCogBytecodeAndPerfHazards("clean.cog", cleanCog);
    check(cleanIssues.empty(), "cog-lint: clean COG with non-message subroutine and GetNumPlayers() passes with 0 issues");
}

void testZeroAmbientLiftAndMotsHighPaletteInJk()
{
    // 1. Zero-ambient playable sector detection + corner-preserving floor lift
    {
        sed::Level level{};
        level.kind = sed::ProjectType::JKDF2;
        level.header.version = 1;
        level.uvCoordinateSpace = sed::UvCoordinateSpace::TexturePixels;
        const sed::Sector cube = sed::level::makeSectorPrimitiveShape(level.kind, sed::level::SectorPrimitive::Cube);

        // Create 42 sectors (~1,008 corners!) with ambient = 0.0 and baked corner lights in [0.18, 0.88]
        for ( int r = 0; r < 42; ++r )
        {
            (void)sed::level::levelCreateSectorFromShapeBox(
                level, cube, sed::TVector{ r * 5.0, 0.0, 0.0 }, sed::TVector{ r * 5.0 + 4.0, 4.0, 3.0 });
            auto& sec = level.sectors.back();
            sec.ambient = { 0.0f, 0.0f, 0.0f, 0.0f };
            for ( std::size_t f = 0; f < sec.surfaces.size(); ++f )
            {
                sec.surfaces[f].geo = 4;
                sec.surfaces[f].light = 3;
                for ( std::size_t c = 0; c < sec.surfaces[f].texVertices.size(); ++c )
                {
                    const float l = 0.18f + 0.10f * static_cast<float>((f + c) % 7);
                    sec.surfaces[f].texVertices[c].color = { l, l, l, l };
                }
            }
        }

        const auto beforeIssues = sed::level::lintZeroAmbientPlayableSectors(level);
        check(beforeIssues.size() == 42u, "ambient: flags all 42 zero-ambient lit playable sectors");

        // Record effective world corner shading max(ambient, cornerLight) before lift
        std::vector<float> effectiveBefore{};
        for ( const auto& sec : level.sectors )
        {
            for ( const auto& surf : sec.surfaces )
            {
                for ( const auto& tv : surf.texVertices )
                {
                    effectiveBefore.push_back(std::max(sec.ambient.intensity(), tv.color.intensity()));
                }
            }
        }

        const std::size_t lifted = sed::level::levelLiftZeroSectorAmbientsToCornerFloor(level);
        check(lifted == 42u, "ambient: lifts all 42 zero-ambient sectors");
        check(sed::level::lintZeroAmbientPlayableSectors(level).empty(),
            "ambient: zero-ambient lint clean after lift");

        std::size_t unchangedCount = 0;
        std::size_t idx = 0;
        for ( const auto& sec : level.sectors )
        {
            check(std::abs(sec.ambient.intensity() - 0.18f) < 1e-5f, "ambient: lifted to min(bakedCornerLight) == 0.18");
            for ( const auto& surf : sec.surfaces )
            {
                for ( const auto& tv : surf.texVertices )
                {
                    const float afterEff = std::max(sec.ambient.intensity(), tv.color.intensity());
                    if ( std::abs(afterEff - effectiveBefore[idx++]) < 1e-6f )
                    {
                        ++unchangedCount;
                    }
                }
            }
        }
        const double unchangedFraction = static_cast<double>(unchangedCount) / static_cast<double>(effectiveBefore.size());
        check(unchangedFraction >= 0.999, "ambient: >= 99.9% (100%) of world corner lights remain unchanged");
    }

    // 2. MotS 192..254 high palette index lint in JK 8-bit MATs
    {
        const std::filesystem::path tmpDir = std::filesystem::temp_directory_path() / "sed_mots_pal_test";
        std::error_code ec{};
        std::filesystem::remove_all(tmpDir, ec);
        std::filesystem::create_directories(tmpDir / "mat");

        sed::assets::CmpPalette pal{};
        for ( std::size_t i = 0; i < 256u; ++i )
        {
            pal[i] = { 10, 10, 10 };
        }
        pal[42] = { 40, 180, 60 };
        pal[200] = { 250, 20, 240 };

        sed::assets::RgbaImage safeImg{};
        safeImg.width = 8;
        safeImg.height = 8;
        safeImg.rgba.resize(8 * 8 * 4, 0);
        sed::assets::RgbaImage hiImg = safeImg;
        for ( int p = 0; p < 64; ++p )
        {
            safeImg.rgba[static_cast<std::size_t>(p * 4 + 0)] = 40;
            safeImg.rgba[static_cast<std::size_t>(p * 4 + 1)] = 180;
            safeImg.rgba[static_cast<std::size_t>(p * 4 + 2)] = 60;
            safeImg.rgba[static_cast<std::size_t>(p * 4 + 3)] = 255;

            hiImg.rgba[static_cast<std::size_t>(p * 4 + 0)] = 250;
            hiImg.rgba[static_cast<std::size_t>(p * 4 + 1)] = 20;
            hiImg.rgba[static_cast<std::size_t>(p * 4 + 2)] = 240;
            hiImg.rgba[static_cast<std::size_t>(p * 4 + 3)] = 255;
        }
        sed::assets::IndexedMatOptions mOpts{};
        mOpts.dither = false;
        mOpts.mipmaps = 1;
        const auto safeMat = sed::assets::buildIndexedMat({ safeImg }, pal, mOpts);
        const auto hiMat = sed::assets::buildIndexedMat({ hiImg }, pal, mOpts);

        {
            std::ofstream f1(tmpDir / "mat" / "safe_jk.mat", std::ios::binary);
            f1.write(safeMat.bytes.data(), static_cast<std::streamsize>(safeMat.bytes.size()));
            std::ofstream f2(tmpDir / "mat" / "mots_hi.mat", std::ios::binary);
            f2.write(hiMat.bytes.data(), static_cast<std::streamsize>(hiMat.bytes.size()));
        }

        sed::assets::ResourceLocator locator{};
        locator.addRoot(tmpDir);

        sed::Level jkLevel = makePlayableRoomLevel(sed::ProjectType::JKDF2);
        jkLevel.materials = { "safe_jk.mat", "mots_hi.mat" };

        const auto palIssues = sed::level::lintMotsHighPaletteInJkMats(jkLevel, locator);
        check(palIssues.size() == 1u
            && palIssues[0].materialName == "mots_hi.mat"
            && palIssues[0].firstHighIndex == 200u,
            "mots-pal: flags 8-bit MAT using palette index 200 in JKDF2 while passing index 42 MAT");

        sed::Level motsLevel = jkLevel;
        motsLevel.kind = sed::ProjectType::MOTS;
        check(sed::level::lintMotsHighPaletteInJkMats(motsLevel, locator).empty(),
            "mots-pal: skips MotS high-palette warning on native MOTS levels");

        std::filesystem::remove_all(tmpDir, ec);
    }
}

void testPortalSkyHygieneAndHiddenPortalMatPurge()
{
    sed::Level level{};
    level.kind = sed::ProjectType::JKDF2;
    level.header.version = 1;
    level.uvCoordinateSpace = sed::UvCoordinateSpace::TexturePixels;
    level.materials = { "wall.mat", "portal_unused.mat", "cog_portal.mat" };
    level.header.fog.enabled = true;
    level.header.fog.fogStart = 12.0;
    level.header.fog.fogEnd = 6.0; // invalid: end <= start!

    const sed::Sector cube = sed::level::makeSectorPrimitiveShape(level.kind, sed::level::SectorPrimitive::Cube);
    // 3 rooms side-by-side along X: [-4..0], [0..4], [4..8]
    (void)sed::level::levelCreateSectorFromShapeBox(level, cube, sed::TVector{ -4.0, -2.0, 0.0 }, sed::TVector{ 0.0, 2.0, 3.0 });
    (void)sed::level::levelCreateSectorFromShapeBox(level, cube, sed::TVector{  0.0, -2.0, 0.0 }, sed::TVector{ 4.0, 2.0, 3.0 });
    (void)sed::level::levelCreateSectorFromShapeBox(level, cube, sed::TVector{  4.0, -2.0, 0.0 }, sed::TVector{ 8.0, 2.0, 3.0 });

    for ( auto& sec : level.sectors )
    {
        for ( auto& surf : sec.surfaces )
        {
            surf.geo = 4;
            surf.light = 3;
            surf.nMat = 0;
            surf.material = "wall.mat";
        }
    }

    // Find shared portals:
    // Portal (0 <-> 1) at x = 0: passable (`SAF_Move`) one-way secret wall (`geo=4` on 0, `geo=0` on 1 with `portal_unused.mat`)
    // Portal (1 <-> 2) at x = 4: impassable (`adjoinFlags = SAF_Visible`) asymmetric broken portal (`geo=0` with `cog_portal.mat` on 1, `geo=4` on 2)
    auto findWall = [&](int secIdx, double nxSign) -> std::int32_t {
        for ( std::size_t f = 0; f < level.sectors[static_cast<std::size_t>(secIdx)].surfaces.size(); ++f )
        {
            if ( level.sectors[static_cast<std::size_t>(secIdx)].surfaces[f].normal.x * nxSign > 0.9 )
            {
                return static_cast<std::int32_t>(f);
            }
        }
        return -1;
    };
    const std::int32_t s0East = findWall(0, -1.0); // x = 0
    const std::int32_t s1West = findWall(1,  1.0); // x = 0
    const std::int32_t s1East = findWall(1, -1.0); // x = 4
    const std::int32_t s2West = findWall(2,  1.0); // x = 4

    // Wire passable secret wall between Sector 0 and Sector 1
    level.sectors[0].surfaces[static_cast<std::size_t>(s0East)].adjoin = sed::SurfaceRef{ 1, s1West };
    level.sectors[0].surfaces[static_cast<std::size_t>(s0East)].adjoinFlags = sed::SAF_Visible | sed::SAF_Move;
    level.sectors[0].surfaces[static_cast<std::size_t>(s0East)].geo = 4; // opaque secret wall!

    level.sectors[1].surfaces[static_cast<std::size_t>(s1West)].adjoin = sed::SurfaceRef{ 0, s0East };
    level.sectors[1].surfaces[static_cast<std::size_t>(s1West)].adjoinFlags = sed::SAF_Visible | sed::SAF_Move;
    level.sectors[1].surfaces[static_cast<std::size_t>(s1West)].geo = 0;
    level.sectors[1].surfaces[static_cast<std::size_t>(s1West)].material = "portal_unused.mat";
    level.sectors[1].surfaces[static_cast<std::size_t>(s1West)].nMat = 1;

    // Wire impassable asymmetric adjoin between Sector 1 and Sector 2 (with SF_CogLinked on s1East)
    level.sectors[1].surfaces[static_cast<std::size_t>(s1East)].adjoin = sed::SurfaceRef{ 2, s2West };
    level.sectors[1].surfaces[static_cast<std::size_t>(s1East)].adjoinFlags = sed::SAF_Visible;
    level.sectors[1].surfaces[static_cast<std::size_t>(s1East)].geo = 0;
    level.sectors[1].surfaces[static_cast<std::size_t>(s1East)].surfaceFlags |= sed::SF_CogLinked;
    level.sectors[1].surfaces[static_cast<std::size_t>(s1East)].material = "cog_portal.mat";
    level.sectors[1].surfaces[static_cast<std::size_t>(s1East)].nMat = 2;

    level.sectors[2].surfaces[static_cast<std::size_t>(s2West)].adjoin = sed::SurfaceRef{ 1, s1East };
    level.sectors[2].surfaces[static_cast<std::size_t>(s2West)].adjoinFlags = sed::SAF_Visible;
    level.sectors[2].surfaces[static_cast<std::size_t>(s2West)].geo = 4;

    // Add unadjoined geo=0 HOM wall on Sector 0 West wall, and conflicting 0x200|0x400 sky ceiling on Sector 2!
    const std::int32_t s0West = findWall(0, 1.0);
    level.sectors[0].surfaces[static_cast<std::size_t>(s0West)].geo = 0;

    std::int32_t s2Ceil = -1;
    for ( std::size_t f = 0; f < level.sectors[2].surfaces.size(); ++f )
    {
        if ( level.sectors[2].surfaces[f].normal.z < -0.9 ) s2Ceil = static_cast<std::int32_t>(f);
    }
    level.sectors[2].surfaces[static_cast<std::size_t>(s2Ceil)].surfaceFlags =
        sed::SF_Collision | sed::SF_SkyHorizon | sed::SF_SkyCeiling;

    const auto rep = sed::level::auditPortalAndSkyHygiene(level);
    check(rep.hasErrors(), "hygiene: reports errors on HOM and conflicting sky flags");
    check(rep.hasFinding("unadjoined_not_drawn_hom"), "hygiene: flags unadjoined geo=0 HOM leak");
    check(rep.hasFinding("one_way_secret_wall_candidate"), "hygiene: preserves passable one-way wall as secret-wall candidate");
    check(rep.hasFinding("broken_asymmetric_adjoin"), "hygiene: flags impassable asymmetric portal as warning");
    check(rep.hasFinding("conflicting_sky_flags"), "hygiene: flags 0x200 | 0x400 conflicting sky flags");
    check(rep.hasFinding("invalid_fog_depth_range"), "hygiene: flags fogEnd <= fogStart");

    // Repair sky ceiling via levelApplySkySurfaceProfile -> clears 0x200, keeps SF_Collision + 0x400, sets geo=4, light=0!
    const std::vector<sed::SurfaceRef> skyTarget{ { 2, s2Ceil } };
    const std::size_t skyUpdated = sed::level::levelApplySkySurfaceProfile(
        level, skyTarget, sed::level::SkySurfaceKind::Ceiling);
    check(skyUpdated == 1u, "sky-profile: updated 1 sky ceiling surface");
    const auto& fixedSky = level.sectors[2].surfaces[static_cast<std::size_t>(s2Ceil)];
    check((fixedSky.surfaceFlags & sed::SF_SkyCeiling) != 0
        && (fixedSky.surfaceFlags & sed::SF_SkyHorizon) == 0
        && (fixedSky.surfaceFlags & sed::SF_Collision) != 0
        && fixedSky.geo == 4 && fixedSky.light == 0,
        "sky-profile: sets SF_SkyCeiling + geo=4 + light=0 while preserving SF_Collision");

    // Purge hidden adjoin materials: clears `portal_unused.mat` on (1, s1West), preserves `cog_portal.mat` on COG-linked (1, s1East),
    // shrinks exported JKL MATERIALS count from 3 to 2, AND preserves `preAdjoinMemory` for future Unadjoin!
    const auto jklBefore = sed::assets::inspectJklExportBuffers(level);
    const auto purge = sed::level::levelPurgeHiddenAdjoinMaterials(level, true);
    const auto jklAfter = sed::assets::inspectJklExportBuffers(level);

    check(purge.purgedSurfaceCount == 1u && purge.preservedCogSurfaceCount == 1u,
        "purge: purges unreferenced hidden portal MAT while preserving SF_CogLinked portal");
    check(purge.materialsBefore == 3u && purge.materialsAfter == 2u
        && jklAfter.materials.collected < jklBefore.materials.collected,
        "purge: shrinks level.materials and exported JKL MATERIALS count");
    check(level.sectors[1].surfaces[static_cast<std::size_t>(s1West)].material.empty()
        && level.sectors[1].surfaces[static_cast<std::size_t>(s1West)].preAdjoinMemory.has_value(),
        "purge: clears surface.material while retaining preAdjoinMemory");

    // Verify levelUnadjoinSurfaceRestoringMemory restores `portal_unused.mat` cleanly!
    const bool unadjoined = sed::level::levelUnadjoinSurfaceRestoringMemory(level, { 1, s1West }, true);
    check(unadjoined
        && level.sectors[1].surfaces[static_cast<std::size_t>(s1West)].material == "portal_unused.mat"
        && level.sectors[1].surfaces[static_cast<std::size_t>(s1West)].geo == 4,
        "purge+unadjoin: levelUnadjoinSurfaceRestoringMemory restores portal_unused.mat from preAdjoinMemory");
}

} // namespace

int main()
{
    testUnreachableActivatedSurfaceLint();
    testCogBytecodeAndPerfHazards();
    testZeroAmbientLiftAndMotsHighPaletteInJk();
    testPortalSkyHygieneAndHiddenPortalMatPurge();
    if ( g_failures == 0 )
    {
        std::cout << "All retail_and_portal_hygiene tests passed.\n";
        return 0;
    }
    return 1;
}
