#include "sed/assets/jkgm_pbr.hpp"
#include "sed/assets/mat_write.hpp"
#include "sed/assets/png.hpp"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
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

bool near(const double a, const double b, const double eps = 1e-4)
{
    return std::fabs(a - b) <= eps;
}

std::vector<std::byte> bytesOf(const std::string_view s)
{
    std::vector<std::byte> out(s.size());
    if ( !s.empty() )
    {
        std::memcpy(out.data(), s.data(), s.size());
    }
    return out;
}

void testMd5AndJkgmSignatures()
{
    using namespace sed::assets;

    // RFC 1321 golden test vectors
    check(md5Hex(bytesOf("")) == "d41d8cd98f00b204e9800998ecf8427e", "RFC 1321 MD5 empty string");
    check(md5Hex(bytesOf("abc")) == "900150983cd24fb0d6963f7d28e17f72", "RFC 1321 MD5 'abc'");
    check(md5Hex(bytesOf("message digest")) == "f96b697d7cb7938d525a2f31aaf161d0", "RFC 1321 MD5 'message digest'");

    // Golden 16-bit 2x2 vector verified against jkgm_get_tex_hash
    const std::array<std::uint16_t, 4> pix16{ 0xF800u, 0x07E0u, 0x001Fu, 0xFFFFu };
    check(computeJkgmSignatureMd5From16Bit(2u, 2u, pix16) == "5c704567db2cb1883f223e860a687863",
          "16-bit jkgm_get_tex_hash golden MD5 vector");

    // Golden 8-bit indexed 2x2 vectors verified against jkgm_get_tex_hash (both isAlphaTex=false & true)
    CmpPalette pal{};
    pal[0] = { 0, 0, 0 };
    pal[1] = { 255, 0, 0 };
    pal[2] = { 0, 255, 0 };
    pal[3] = { 0, 0, 255 };
    const std::array<std::uint8_t, 4> idx8{ 0u, 1u, 2u, 3u };
    check(computeJkgmSignatureMd5FromIndexed(2u, 2u, idx8, pal, false) == "7565a2c9cf3e2363853bf227dd9e0d6b",
          "8-bit indexed jkgm_get_tex_hash golden MD5 (isAlphaTex=false / ARGB1555 branch)");
    check(computeJkgmSignatureMd5FromIndexed(2u, 2u, idx8, pal, true) == "cd118eb34486a2b44b16132a9bcf8852",
          "8-bit indexed jkgm_get_tex_hash golden MD5 (isAlphaTex=true / RGB565 branch)");

    // Build a real 8x8 RGB565 MAT and verify computeJkgmMatCelSignatures matches direct pixel hash
    RgbaImage img{ 8, 8, std::vector<std::uint8_t>(8u * 8u * 4u, 0u) };
    for ( std::size_t i = 0; i < 64u; ++i )
    {
        img.rgba[i * 4u + 0u] = static_cast<std::uint8_t>((i * 4u) & 255u);
        img.rgba[i * 4u + 1u] = static_cast<std::uint8_t>(255u - ((i * 3u) & 255u));
        img.rgba[i * 4u + 2u] = 128u;
        img.rgba[i * 4u + 3u] = 255u;
    }
    const auto rgbMat = buildRgb565Mat({ img }, { 1 });
    const auto sigs = computeJkgmMatCelSignatures(bytesOf(rgbMat.bytes));
    check(sigs.size() == 1u && sigs[0].width == 8u && sigs[0].height == 8u && sigs[0].is16Bit
              && sigs[0].md5Hex.size() == 32u,
          "computeJkgmMatCelSignatures extracts 16-bit cel signature");

    // Extract raw 64 uint16 words at offset 76 + 40 + 24 = 140 and confirm exact match
    std::vector<std::uint16_t> rawWords(64u);
    std::memcpy(rawWords.data(), rgbMat.bytes.data() + 140u, 128u);
    check(sigs[0].md5Hex == computeJkgmSignatureMd5From16Bit(8u, 8u, rawWords),
          "computeJkgmMatCelSignatures matches raw pixel buffer MD5 byte-for-byte");
}

void testMetadataParseValidateSerialize()
{
    using namespace sed::assets;

    const std::string json = R"JSON({
        "materials": [
            {
                "albedo_map": "textures/imp_hull_albedo.png",
                "emissive_map": "textures/imp_hull_emissive.png",
                "normal_map": "textures/imp_hull_normal.png",
                "roughness_map": "textures/imp_hull_roughness.png",
                "metallic_map": "textures/imp_hull_metallic.png",
                "displacement_map": "textures/imp_hull_height.png",
                "albedo_factor": [1.0, 0.95, 0.9, 1.0],
                "emissive_factor": [4.5, 2.25, 0.5],
                "roughness_factor": 0.32,
                "metallic_factor": 0.88,
                "displacement_factor": 0.02,
                "replaces": [{"name": "mat/imp_hull.mat", "cel": 0}],
                "replaces_signatures": ["5c704567db2cb1883f223e860a687863"]
            },
            {
                "emissive_map": "textures/lamp_glow.png",
                "albedo_factor": [0.2, 0.2, 0.2, 1.0],
                "emissive_factor": [6.0, 4.0, 1.0],
                "replaces": [{"name": "mat/lamp01.mat", "cel": 0}]
            }
        ]
    })JSON";

    const auto parsed = parseJkgmMetadataJson(json);
    check(parsed.ok && parsed.document.materials.size() == 2u, "valid metadata.json parses 2 materials");
    if ( !parsed.ok || parsed.document.materials.size() != 2u ) return;

    const auto& m0 = parsed.document.materials[0];
    check(!m0.constantAlbedo && m0.albedoMap == "textures/imp_hull_albedo.png", "entry 0 albedo_map parsed");
    check(m0.emissiveFactor.has_value() && near((*m0.emissiveFactor)[0], 4.5), "unclamped HDR emissive_factor > 1.0 preserved");
    check(m0.roughnessFactor.has_value() && near(*m0.roughnessFactor, 0.32), "roughness_factor parsed");
    check(m0.metallicFactor.has_value() && near(*m0.metallicFactor, 0.88), "metallic_factor parsed");
    check(m0.replaces.size() == 1u && m0.replaces[0].name == "mat/imp_hull.mat" && m0.replaces[0].cel == 0,
          "replaces entry parsed");
    check(m0.replacesSignatures.size() == 1u && m0.replacesSignatures[0] == "5c704567db2cb1883f223e860a687863",
          "replaces_signatures parsed");

    const auto& m1 = parsed.document.materials[1];
    check(m1.constantAlbedo, "entry without albedo_map + with emissive_map sets constantAlbedo=true");

    // Round-trip serialization
    const std::string out = serializeJkgmMetadataJson(parsed.document);
    const auto reparsed = parseJkgmMetadataJson(out);
    check(reparsed.ok && reparsed.document.materials.size() == 2u
              && reparsed.document.materials[0].emissiveFactor.has_value()
              && near((*reparsed.document.materials[0].emissiveFactor)[0], 4.5),
          "metadata.json serializes and round-trips HDR factors cleanly");

    // Validation catches bad signature, duplicate signature, path traversal, and roughness < 0.04
    const std::string badJson = R"JSON({
        "materials": [
            {
                "albedo_map": "../escape.png",
                "roughness_factor": 0.01,
                "replaces_signatures": ["5c704567db2cb1883f223e860a687863", "not-a-valid-md5"]
            },
            {
                "albedo_map": "ok.png",
                "replaces_signatures": ["5c704567db2cb1883f223e860a687863"]
            }
        ]
    })JSON";
    const auto bad = parseJkgmMetadataJson(badJson);
    bool sawTraversal = false;
    bool sawBadSig = false;
    bool sawDupSig = false;
    bool sawRoughnessClamp = false;
    for ( const auto& d : bad.diagnostics )
    {
        if ( d.code == "jkgmPathTraversal" ) sawTraversal = true;
        if ( d.code == "jkgmInvalidSignature" ) sawBadSig = true;
        if ( d.code == "jkgmDuplicateSignature" ) sawDupSig = true;
        if ( d.code == "jkgmRoughnessOutOfRange" ) sawRoughnessClamp = true;
    }
    check(sawTraversal, "rejects '..' path traversal in map path");
    check(sawBadSig, "flags invalid non-32-hex MD5 signature");
    check(sawDupSig, "warns on duplicate replaces_signatures (first-wins policy)");
    check(sawRoughnessClamp, "flags roughness_factor below 0.04");

    // Uppercase MD5 fails because jkgm.cpp matches replaces_signatures case-sensitively in lowercase.
    const auto upperRes = parseJkgmMetadataJson(R"({
        "materials": [
            {
                "albedo_map": "textures/a.png",
                "replaces_signatures": ["5E482BAE680DE877885BD818A497CB76"]
            }
        ]
    })");
    bool sawUpperError = false;
    for ( const auto& d : upperRes.diagnostics )
    {
        if ( d.code == "jkgmUppercaseSignature" && d.severity == JkgmSeverity::Error ) sawUpperError = true;
    }
    check(!upperRes.ok && sawUpperError, "rejects uppercase MD5 in replaces_signatures as Error");

    // Path safety helpers reject absolute roots, drive letters, and traversal
    check(isUnsafeJkgmRelativePath("/tmp/abs_out") && isUnsafeJkgmRelativePath("\\root")
              && isUnsafeJkgmRelativePath("C:\\escape") && isUnsafeJkgmRelativePath("a/../b"),
          "isUnsafeJkgmRelativePath rejects absolute, drive-prefixed, and traversal paths");
    check(!isSafeJkgmFilenameStem("../../../escaped") && !isSafeJkgmFilenameStem("sub/name")
              && !isSafeJkgmFilenameStem("..") && !isSafeJkgmFilenameStem("a:b")
              && isSafeJkgmFilenameStem("panel_01"),
          "isSafeJkgmFilenameStem permits only single safe filename components");
}

void testNormalMapOpenGlPlusYCheck()
{
    using namespace sed::assets;

    // Build a synthetic raised bright square in the center of a 16x16 albedo image
    RgbaImage albedo{ 16, 16, std::vector<std::uint8_t>(16u * 16u * 4u, 255u) };
    for ( int y = 0; y < 16; ++y )
    {
        for ( int x = 0; x < 16; ++x )
        {
            const bool raised = x >= 4 && x < 12 && y >= 4 && y < 12;
            const std::uint8_t v = raised ? 220u : 40u;
            const std::size_t p = (static_cast<std::size_t>(y) * 16u + static_cast<std::size_t>(x)) * 4u;
            albedo.rgba[p + 0u] = v;
            albedo.rgba[p + 1u] = v;
            albedo.rgba[p + 2u] = v;
            albedo.rgba[p + 3u] = 255u;
        }
    }

    // Build an OpenGL +Y normal map and a DirectX -Y (inverted green) normal map from the bump
    RgbaImage glNormal{ 16, 16, std::vector<std::uint8_t>(16u * 16u * 4u, 255u) };
    RgbaImage dxNormal{ 16, 16, std::vector<std::uint8_t>(16u * 16u * 4u, 255u) };
    auto lum = [&](int x, int y) -> double
    {
        x = (x + 16) % 16;
        y = (y + 16) % 16;
        return static_cast<double>(albedo.rgba[(static_cast<std::size_t>(y) * 16u + static_cast<std::size_t>(x)) * 4u]) / 255.0;
    };
    for ( int y = 0; y < 16; ++y )
    {
        for ( int x = 0; x < 16; ++x )
        {
            const double gx = (lum(x + 1, y) - lum(x - 1, y)) * 2.0;
            const double gy = (lum(x, y + 1) - lum(x, y - 1)) * 2.0;
            const double nx = -gx;
            const double nyGl = gy;
            const double nyDx = -gy;
            const double nz = 1.0;
            const double inv = 1.0 / std::sqrt(nx * nx + nyGl * nyGl + nz * nz);
            const std::size_t p = (static_cast<std::size_t>(y) * 16u + static_cast<std::size_t>(x)) * 4u;
            glNormal.rgba[p + 0u] = static_cast<std::uint8_t>(std::lround((nx * inv * 0.5 + 0.5) * 255.0));
            glNormal.rgba[p + 1u] = static_cast<std::uint8_t>(std::lround((nyGl * inv * 0.5 + 0.5) * 255.0));
            glNormal.rgba[p + 2u] = static_cast<std::uint8_t>(std::lround((nz * inv * 0.5 + 0.5) * 255.0));
            dxNormal.rgba[p + 0u] = glNormal.rgba[p + 0u];
            dxNormal.rgba[p + 1u] = static_cast<std::uint8_t>(std::lround((nyDx * inv * 0.5 + 0.5) * 255.0));
            dxNormal.rgba[p + 2u] = glNormal.rgba[p + 2u];
        }
    }

    const auto glAudit = inspectTangentNormalMap(glNormal, &albedo);
    check(glAudit.valid && !glAudit.likelyDirectXMinusY
              && glAudit.openGlPlusYCorrelation.has_value() && *glAudit.openGlPlusYCorrelation > 0.5,
          "OpenGL +Y normal map passes tangent-space +Y audit");

    const auto dxAudit = inspectTangentNormalMap(dxNormal, &albedo);
    check(dxAudit.likelyDirectXMinusY
              && dxAudit.openGlPlusYCorrelation.has_value() && *dxAudit.openGlPlusYCorrelation < -0.5,
          "DirectX -Y normal map flagged as inverted green channel");

    // Non-unit tangent normal map (128,128,180) fails with Error severity (never warning-only!)
    RgbaImage nonUnit{ 8, 8, std::vector<std::uint8_t>(8u * 8u * 4u, 255u) };
    for ( std::size_t i = 0u; i < 64u; ++i )
    {
        nonUnit.rgba[i * 4u + 0u] = 128u;
        nonUnit.rgba[i * 4u + 1u] = 128u;
        nonUnit.rgba[i * 4u + 2u] = 180u;
    }
    const auto nonUnitAudit = inspectTangentNormalMap(nonUnit, nullptr);
    bool sawNonUnitError = false;
    for ( const auto& d : nonUnitAudit.diagnostics )
    {
        if ( d.code == "jkgmNormalNonUnit" && d.severity == JkgmSeverity::Error ) sawNonUnitError = true;
    }
    check(!nonUnitAudit.valid && sawNonUnitError,
          "non-unit tangent normal map emits jkgmNormalNonUnit with Error severity");
}

void testStockPbrHeuristicAndLevelAudit()
{
    using namespace sed::assets;

    // Exact std3D_sceneInferPbrDefaults buckets
    const auto wat = inferStockPbrDefaults("nar_water01.mat");
    check(near(wat.roughness, 0.08) && near(wat.metallic, 0.0) && near(wat.displacement, 0.015),
          "water heuristic matches std3D_sceneInferPbrDefaults");
    const auto chrome = inferStockPbrDefaults("hilt_chrome.mat");
    check(near(chrome.roughness, 0.18) && near(chrome.metallic, 0.90), "chrome heuristic matches");
    const auto glass = inferStockPbrDefaults("tower_glass.mat");
    check(near(glass.roughness, 0.12) && near(glass.metallic, 0.06), "glass heuristic matches");
    const auto metal = inferStockPbrDefaults("imp_hull02.mat");
    check(near(metal.roughness, 0.58) && near(metal.metallic, 0.28), "industrial metal heuristic matches");
    const auto stone = inferStockPbrDefaults("ruin_stone01.mat");
    check(near(stone.roughness, 0.82) && near(stone.metallic, 0.0) && near(stone.displacement, 0.025),
          "stone heuristic matches");
    const auto fallback = inferStockPbrDefaults("zzz_custom01.mat");
    check(fallback.fallbackDefault && near(fallback.roughness, 0.65) && near(fallback.metallic, 0.08),
          "fallback default matches std3D_sceneInferPbrDefaults");

    // Level audit: misleading names, outdoor sky-sun gating, light caps, Vulkan 1024 atlas tile cap!
    sed::Level lvl{};
    lvl.kind = sed::ProjectType::MOTS;

    // Sector 0: outdoor sky sector with misleading stone names ("twin_stone.mat" hits "win" -> glass 0.12!, "common_rock.mat" hits "mon" -> glass 0.12!)
    sed::Sector s0{};
    s0.id = 0;
    s0.vertices = { { 0, 0, 0 }, { 10, 0, 0 }, { 10, 10, 0 }, { 0, 10, 0 } };
    auto pushSurf = [&](sed::Sector& sec, const std::string& mat, const std::int32_t flags, const std::optional<sed::SurfaceRef>& adj = std::nullopt)
    {
        sed::Surface sf{};
        sf.geo = 4;
        sf.material = mat;
        sf.surfaceFlags = flags;
        sf.adjoin = adj;
        sf.vertices = { 0, 1, 2, 3 };
        sec.surfaces.push_back(std::move(sf));
    };
    pushSurf(s0, "sky_day.mat", sed::SF_SkyCeiling);
    pushSurf(s0, "twin_stone.mat", 0);    // contains "win" + "stone" -> misleading!
    pushSurf(s0, "common_rock.mat", 0);   // contains "mon" + "rock" -> misleading!
    pushSurf(s0, "ruin_stone01.mat", 0);  // clean stone
    pushSurf(s0, "plain_surface.mat", 0x10000); // SITH_SURFACE_METAL -> metal_flag!
    pushSurf(s0, "plain_puddle.mat", 0x40000);  // SITH_SURFACE_PUDDLE -> water!
    pushSurf(s0, "plain_deep.mat", 0x100000);   // SITH_SURFACE_VERYDEEPWATER -> water!
    pushSurf(s0, "", 0, sed::SurfaceRef{ 1, 0 }); // adjoin to indoor sector 1

    sed::Sector s1{};
    s1.id = 1;
    s1.vertices = { { 10, 0, 0 }, { 20, 0, 0 }, { 20, 10, 0 }, { 10, 10, 0 } };
    pushSurf(s1, "", 0, sed::SurfaceRef{ 0, 7 });
    pushSurf(s1, "ruin_stone01.mat", 0);

    lvl.sectors.push_back(s0);
    lvl.sectors.push_back(s1);

    // Add 20 lights in sector 0 -> exceeds 16 RT shadow cap (but under 64 GL cap)
    for ( int i = 0; i < 20; ++i )
    {
        sed::SedLight lt{};
        lt.position = { 1.0 + i * 0.2, 5.0, 2.0 };
        lt.intensity = 1.0;
        lt.range = 8.0;
        lvl.lights.push_back(lt);
    }

    const auto report = auditLevelModernGraphics(lvl);
    check(report.outdoorSkySectors == 1u && report.indoorSectorsAdjacentToSky == 1u && report.outdoorSunActiveInAnySector,
          "outdoor sky-sun gating detects sky sector and adjacent indoor sector");
    check(report.exceedsRtShadowCap && !report.exceedsGlPointCap && report.totalLevelLights == 20u,
          "light budget detects >16 RT shadow cap while under 64 GL point cap");
    check(!report.exceedsVulkanAtlasCap && report.uniqueMaterialCount == 7u,
          "unique material count matches 7 world MATs");
    bool sawMetalForward = false;
    bool sawPuddleForward = false;
    bool sawDeepForward = false;
    for ( const auto& m : report.materials )
    {
        if ( m.material == "plain_surface.mat" && m.hasMetalFlag
             && m.stockPbr.matchedClass == "metal_flag" && m.stockPbr.matchedToken == "STD3D_SURF_FLAG_METAL" )
            sawMetalForward = true;
        if ( m.material == "plain_puddle.mat" && m.hasWaterFlag
             && m.stockPbr.matchedClass == "water" && m.stockPbr.matchedToken == "STD3D_SURF_FLAG_WATER" )
            sawPuddleForward = true;
        if ( m.material == "plain_deep.mat" && m.hasWaterFlag
             && m.stockPbr.matchedClass == "water" && m.stockPbr.matchedToken == "STD3D_SURF_FLAG_WATER" )
            sawDeepForward = true;
    }
    check(sawMetalForward && sawPuddleForward && sawDeepForward,
          "forwards SITH_SURFACE_METAL (0x10000), PUDDLE (0x40000), and VERYDEEPWATER (0x100000) to std3D_sceneInferPbrDefaults");

    bool flaggedTwinStone = false;
    bool flaggedCommonRock = false;
    bool flaggedCleanStone = false;
    for ( const auto& m : report.materials )
    {
        if ( m.material == "twin_stone.mat" && m.misleadingName ) flaggedTwinStone = true;
        if ( m.material == "common_rock.mat" && m.misleadingName ) flaggedCommonRock = true;
        if ( m.material == "ruin_stone01.mat" && m.misleadingName ) flaggedCleanStone = true;
    }
    check(flaggedTwinStone && flaggedCommonRock && !flaggedCleanStone,
          "misleading MAT name auditor catches false glass substrings ('win', 'mon') on stone MATs without false positives");

    // Verify VK_RT_ATLAS_MAX_TILES = 1024 cap trigger
    sed::Level hugeMatLvl{};
    sed::Sector bigSec{};
    bigSec.id = 0;
    bigSec.vertices = { { 0, 0, 0 }, { 1, 0, 0 }, { 1, 1, 0 } };
    for ( int i = 0; i < 1025; ++i )
    {
        sed::Surface sf{};
        sf.geo = 4;
        sf.material = "tile_" + std::to_string(i) + ".mat";
        sf.vertices = { 0, 1, 2 };
        bigSec.surfaces.push_back(std::move(sf));
    }
    hugeMatLvl.sectors.push_back(std::move(bigSec));
    const auto atlasReport = auditLevelModernGraphics(hugeMatLvl);
    check(atlasReport.exceedsVulkanAtlasCap && atlasReport.uniqueMaterialCount == 1025u,
          "Vulkan Phase 3 atlas audit flags >1024 unique MATs");
}

void testIndexedMatToPbrScaffolder()
{
    using namespace sed::assets;

    // Build a synthetic CMP where palette index 10 is lit stone grey and index 20 is fullbright amber (row 0 maps 20 -> 20)!
    CmpFile cmp{};
    for ( std::size_t i = 0; i < 256u; ++i )
    {
        cmp.palette[i] = { static_cast<std::uint8_t>(i), static_cast<std::uint8_t>(i), static_cast<std::uint8_t>(i) };
        for ( std::size_t row = 0; row < 64u; ++row )
        {
            cmp.lightLevels[row][i] = static_cast<std::uint8_t>((i * row) / 63u);
        }
    }
    cmp.palette[10] = { 90, 95, 100 };
    cmp.palette[20] = { 255, 180, 32 };
    for ( std::size_t row = 0; row < 64u; ++row )
    {
        cmp.lightLevels[row][20] = 20u; // fullbright!
    }

    // Build an 8x8 indexed8 MAT with 4 glowing pixels (index 20) in the center and stone (index 10) around them
    RgbaImage src{ 8, 8, std::vector<std::uint8_t>(8u * 8u * 4u, 255u) };
    for ( int y = 0; y < 8; ++y )
    {
        for ( int x = 0; x < 8; ++x )
        {
            const bool glow = (x >= 3 && x <= 4 && y >= 3 && y <= 4);
            const CmpColor c = glow ? cmp.palette[20] : cmp.palette[10];
            const std::size_t p = (static_cast<std::size_t>(y) * 8u + static_cast<std::size_t>(x)) * 4u;
            src.rgba[p + 0u] = c.r;
            src.rgba[p + 1u] = c.g;
            src.rgba[p + 2u] = c.b;
            src.rgba[p + 3u] = 255u;
        }
    }
    IndexedMatOptions mopts{};
    mopts.mipmaps = 1;
    mopts.dither = false;
    mopts.allowed.fill(false);
    mopts.allowed[10] = true;
    mopts.allowed[20] = true;
    const auto built = buildIndexedMat({ src }, cmp.palette, mopts);

    JkgmScaffoldOptions scOpts{};
    scOpts.replaceName = "mat/lamp_stone.mat";
    scOpts.stem = "lamp_stone";
    scOpts.generateNormal = true;
    scOpts.generateRoughness = true;
    scOpts.emissiveFactor = { 3.0f, 2.5f, 1.5f };

    const auto res = scaffoldJkgmPbrFromMat(bytesOf(built.bytes), &cmp, scOpts);
    check(res.ok && res.width == 8u && res.height == 8u, "8-bit MAT+CMP PBR scaffold succeeds");
    check(res.fullbrightTexelCount == 4u && near(res.fullbrightTexelShare, 4.0 / 64.0) && res.hasEmissiveMap,
          "scaffolder extracts exact 4 row-0 fullbright emissive texels");
    check(res.md5Signature.size() == 32u && !res.entry.replacesSignatures.empty()
              && res.entry.replacesSignatures[0] == res.md5Signature,
          "scaffolder populates exact replaces_signatures MD5");
    check(!res.albedoPng.empty() && !res.emissivePng.empty() && !res.normalPng.empty() && !res.roughnessPng.empty(),
          "scaffolder emits albedo, emissive, normal, and roughness PNGs");

    // Verify decoded emissive PNG has amber glow at (3,3) and black at (0,0)
    const auto emImg = decodePng(std::as_bytes(std::span(res.emissivePng)));
    const std::size_t cornerIdx = 0u;
    const std::size_t glowIdx = (3u * 8u + 3u) * 4u;
    check(emImg.rgba[cornerIdx + 0u] == 0u && emImg.rgba[cornerIdx + 1u] == 0u && emImg.rgba[cornerIdx + 2u] == 0u,
          "non-fullbright texel is black in emissive_map");
    check(emImg.rgba[glowIdx + 0u] == 255u && emImg.rgba[glowIdx + 1u] == 180u && emImg.rgba[glowIdx + 2u] == 32u,
          "row-0 fullbright texel preserves exact amber glow in emissive_map");

    // Verify generated Sobel normal map passes OpenGL +Y tangent-space audit!
    check(res.normalAudit.valid && !res.normalAudit.likelyDirectXMinusY,
          "generated Sobel normal_map passes OpenGL +Y tangent-space audit");

    // Verify generated metadata.json parses cleanly back with HDR emissive_factor!
    const auto metaCheck = parseJkgmMetadataJson(serializeJkgmMetadataJson(res.metadata));
    check(metaCheck.ok && metaCheck.document.materials.size() == 1u
              && metaCheck.document.materials[0].emissiveFactor.has_value()
              && near((*metaCheck.document.materials[0].emissiveFactor)[0], 3.0),
          "scaffolded metadata.json round-trips with HDR emissive_factor");
}

} // namespace

int main()
{
    testMd5AndJkgmSignatures();
    testMetadataParseValidateSerialize();
    testNormalMapOpenGlPlusYCheck();
    testStockPbrHeuristicAndLevelAudit();
    testIndexedMatToPbrScaffolder();
    if ( g_failures > 0 )
    {
        std::cerr << g_failures << " check(s) failed\n";
        return 1;
    }
    return 0;
}
