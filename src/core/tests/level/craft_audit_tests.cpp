#include "sed/assets/cmp.hpp"
#include "sed/assets/mat_write.hpp"
#include "sed/assets/resource_locator.hpp"
#include "sed/level.hpp"
#include "sed/level/build.hpp"
#include "sed/level/cleave.hpp"
#include "sed/level/craft_audit.hpp"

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

bool hasFinding(const sed::level::CraftAuditReport& report, const std::string& code)
{
    for ( const auto& f : report.findings )
    {
        if ( f.code == code ) return true;
    }
    return false;
}

sed::Level makeBoxLevel(const sed::TVector& lo, const sed::TVector& hi)
{
    sed::Level level{};
    level.kind = sed::ProjectType::JKDF2;
    level.uvCoordinateSpace = sed::UvCoordinateSpace::TexturePixels;
    level.materials = { "dflt.mat", "stone.mat", "trim.mat", "floor.mat", "sky.mat", "redbrick.mat" };
    level.colormaps = { "dflt.cmp", "blue.cmp" };
    const sed::Sector cube = sed::level::makeSectorPrimitiveShape(level.kind, sed::level::SectorPrimitive::Cube);
    (void)sed::level::levelCreateSectorFromShapeBox(level, cube, lo, hi);
    return level;
}

void testAmateur1997Traps()
{
    sed::Level level = makeBoxLevel({ 0.0, 0.0, 0.0 }, { 8.0, 4.0, 4.0 });
    check(sed::level::levelCleaveSector(level, 0, { 1.0, 0.0, 0.0 }, 4.0, 0.0, 0.0), "cleaved into 2 sectors");

    // 1. Flat-bright dflt.mat + low ambient in sector 0 + ambient seam with sector 1 + double tint
    level.sectors[0].ambient = { 0.15f, 0.15f, 0.15f, 1.0f }; // below 0.25!
    level.sectors[1].ambient = { 0.45f, 0.45f, 0.45f, 1.0f }; // 0.30 jump across portal!
    level.sectors[1].colormapIndex = 1;
    level.sectors[1].tint = { 0.1f, 0.2f, 0.9f, 1.0f };

    for ( auto& sec : level.sectors )
    {
        for ( auto& surf : sec.surfaces )
        {
            if ( !surf.adjoin )
            {
                surf.nMat = 0;
                surf.material = "dflt.mat";
                for ( auto& tv : surf.texVertices )
                {
                    tv.color = { 1.0f, 1.0f, 1.0f, 1.0f };
                }
            }
        }
    }

    // 2. Place a bright close point light right over the center of sector 0's big floor to trigger interpolation loss.
    sed::SedLight centerLamp{};
    centerLamp.position = { 2.0, 2.0, 0.35 };
    centerLamp.intensity = 1.0;
    centerLamp.range = 1.6;
    centerLamp.color = sed::ColorWhite;
    level.lights.push_back(centerLamp);

    // 3. Place a 3DO Thing near the x=4 portal between ambient 0.15 and 0.45.
    sed::ThingTemplate pillarTpl{};
    pillarTpl.name = "pillar3do";
    pillarTpl.parent = "_decor";
    sed::TplValue mv{}; mv.name = "model3d"; mv.type = sed::ValueType::str; mv.stringValue = "pillar.3do";
    sed::TplValue sv{}; sv.name = "size"; sv.type = sed::ValueType::floating; sv.floatValue = 0.6;
    pillarTpl.values = { mv, sv };
    level.templates.push_back(pillarTpl);

    sed::Thing& pillar = level.newThing();
    pillar.name = "pillar3do";
    pillar.templateName = "pillar3do";
    pillar.sector = 0;
    pillar.x = 3.8; pillar.y = 2.0; pillar.z = 1.0;

    // 4. Two player starts -> auto MP mode, spareMaterialSlots = 8 (< 32!), episodeType = 1 (not TYPE 2!).
    for ( int i = 0; i < 2; ++i )
    {
        sed::Thing& start = level.newThing();
        start.name = "walkplayer";
        start.templateName = "walkplayer";
        start.sector = i;
        start.x = 1.5 + i * 4.0; start.y = 2.0; start.z = 0.2;
    }
    level.exportBufferExtras.materials = 8;

    // 5. Add a steep ramp normal (normal.z = 0.78 <= 0.82) on one solid floor and a sky surface with 2 mips.
    for ( auto& surf : level.sectors[1].surfaces )
    {
        if ( !surf.adjoin && surf.normal.z > 0.9 )
        {
            surf.normal = { 0.625, 0.0, 0.78 };
            break;
        }
    }
    for ( auto& surf : level.sectors[1].surfaces )
    {
        if ( !surf.adjoin && surf.normal.z < -0.9 )
        {
            surf.surfaceFlags |= sed::SF_SkyCeiling;
            surf.nMat = 4;
            surf.material = "sky.mat";
            break;
        }
    }

    // Mount in-memory sky.mat with 3 mipmaps (> 1) to verify sky-mat-extra-mips detection!
    sed::assets::RgbaImage skyImg{};
    skyImg.width = 16; skyImg.height = 16;
    skyImg.rgba.assign(16u * 16u * 4u, 200u);
    sed::assets::CmpPalette pal{};
    for ( std::size_t i = 0; i < 256; ++i )
    {
        const auto v = static_cast<std::uint8_t>(i);
        pal[i] = { v, v, v };
    }
    sed::assets::IndexedMatOptions matOpts{};
    matOpts.mipmaps = 3; // invalid for sky!
    const auto skyMatRes = sed::assets::buildIndexedMat({ skyImg }, pal, matOpts);
    const std::vector<std::byte> skyMat(
        reinterpret_cast<const std::byte*>(skyMatRes.bytes.data()),
        reinterpret_cast<const std::byte*>(skyMatRes.bytes.data() + skyMatRes.bytes.size()));

    sed::assets::ResourceLocator locator{};
    locator.setPrimaryResourceOverride("sky.mat", [&]() -> std::optional<std::vector<std::byte>> {
        return skyMat;
    });

    sed::level::CraftAuditOptions auditOpts{};
    auditOpts.resources = &locator;
    auditOpts.episodeType = 1; // SP-only on an MP map -> error!
    const auto report = sed::level::levelRunCraftAudit(level, auditOpts);

    check(report.multiplayer, "auto-detected multiplayer mode from 2 player starts");
    check(report.grade == "amateur-1997", "trapped level graded amateur-1997");
    check(report.craftScore < 55, "trapped level receives low craftScore");
    check(hasFinding(report, "material-visible-dflt"), "flagged visible dflt.mat error");
    check(hasFinding(report, "lighting-flat-bright"), "flagged flat-bright median corner light");
    check(hasFinding(report, "lighting-low-shadow-share"), "flagged low shadow surface share");
    check(hasFinding(report, "lighting-low-contrast"), "flagged low p90-p10 contrast");
    check(hasFinding(report, "lighting-interpolation-loss") && !report.lightSubdivisionTargets.empty(),
        "ranked unsubdivided floor under close point light in lightSubdivisionTargets");
    check(hasFinding(report, "ambient-below-025"), "flagged playable sector ambient < 0.25");
    check(hasFinding(report, "3do-cross-sector-ambient-seam"), "flagged cross-sector 3DO ambient seam");
    check(hasFinding(report, "material-dominant-share"), "flagged >40% dominant material share");
    check(hasFinding(report, "sky-mat-extra-mips"), "flagged sky MAT with >1 mip level");
    check(hasFinding(report, "traversal-steep-ramp"), "flagged walkable ramp with normal.z <= 0.82");
    check(hasFinding(report, "mp-spare-material-slots"), "flagged <32 spare material slots in MP");
    check(hasFinding(report, "mp-episode-not-type-2"), "flagged episode.jk missing TYPE 2 MP flag");
    check(hasFinding(report, "material-double-tint"), "flagged double-tint sector");
}

void testLumenGradeCleanLevel()
{
    sed::Level level = makeBoxLevel({ 0.0, 0.0, 0.0 }, { 4.0, 4.0, 3.0 });
    level.sectors[0].ambient = { 0.32f, 0.32f, 0.32f, 1.0f };
    level.exportBufferExtras.materials = 48;

    // Assign 4 varied non-dflt materials (max share <= 34%) and rich lighting contrast + gradient.
    const std::array<const char*, 6> mats{ "stone.mat", "trim.mat", "floor.mat", "redbrick.mat", "stone.mat", "trim.mat" };
    const std::array<float, 6> loLights{ 0.15f, 0.20f, 0.28f, 0.42f, 0.55f, 0.72f };
    const std::array<float, 6> hiLights{ 0.30f, 0.34f, 0.52f, 0.70f, 0.82f, 0.92f };
    for ( std::size_t f = 0; f < level.sectors[0].surfaces.size(); ++f )
    {
        auto& surf = level.sectors[0].surfaces[f];
        surf.material = mats[f % mats.size()];
        surf.nMat = static_cast<std::int32_t>((f % 4) + 1);
        for ( std::size_t c = 0; c < surf.texVertices.size(); ++c )
        {
            const float v = (c % 2 == 0) ? loLights[f % 6] : hiLights[f % 6];
            surf.texVertices[c].color = { v, v, v, v };
        }
    }

    sed::level::CraftAuditOptions opts{};
    opts.mode = sed::level::CraftAuditMode::SinglePlayer;
    const auto report = sed::level::levelRunCraftAudit(level, opts);
    check(report.errorCount == 0, "clean level has zero errors");
    check(report.craftScore >= 85 && report.grade == "lumen",
        "well-lit, multi-material, safe-ambient level earns 'lumen' grade");
}

} // namespace

int main()
{
    testAmateur1997Traps();
    testLumenGradeCleanLevel();
    std::cout << "craft audit tests failures=" << g_failures << '\n';
    return g_failures == 0 ? 0 : 1;
}
