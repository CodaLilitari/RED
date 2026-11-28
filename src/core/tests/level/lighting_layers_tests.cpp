#include "test_common.hpp"

#include "sed/assets/sed.hpp"
#include "sed/assets/sed_extensions.hpp"
#include "sed/level/build.hpp"
#include "sed/level/emissive_resolution.hpp"
#include "sed/level/lighting.hpp"
#include "sed/level/lighting_layers.hpp"
#include "sed/level/ray_lighting.hpp"

#include <cmath>
#include <vector>

namespace sed::tests
{
namespace
{

using namespace sed::level;

Level makeLitBox(const ProjectType kind = ProjectType::MOTS)
{
    Level level{};
    level.kind = kind;
    (void)levelCreateSectorPrimitiveBox(level, SectorPrimitive::Cube, { 0, 0, 0 }, { 4, 4, 4 });
    for ( Surface& surf : level.sectors[0].surfaces )
    {
        surf.material = "wall.mat";
        surf.light = 3;
    }
    return level;
}

} // namespace

void runLightingLayersTests()
{
    // 1. Directional spotlight cone attenuation: inside inner cone vs penumbra vs outside outer cone
    {
        SedLight spot{};
        spot.position = { 2.0, 2.0, 3.0 };
        spot.spotDirection = TVector{ 0.0, 0.0, -1.0 }; // pointing straight down
        spot.spotInnerConeDeg = 20.0;
        spot.spotOuterConeDeg = 45.0;

        const double straightDown = evaluateSpotlightAttenuation(spot, { 0.0, 0.0, -3.0 });
        const double at30Deg = evaluateSpotlightAttenuation(spot, { std::tan(30.0 * 3.14159265358979 / 180.0), 0.0, -1.0 });
        const double straightUp = evaluateSpotlightAttenuation(spot, { 0.0, 0.0, 2.0 });
        check(std::abs(straightDown - 1.0) < 1e-6, "lighting-layers: spotlight inner cone gives full intensity");
        check(at30Deg > 0.1 && at30Deg < 0.9, "lighting-layers: spotlight penumbra attenuates smoothly");
        check(straightUp == 0.0, "lighting-layers: spotlight outside outer cone gives zero");

        // Bake a room with a downward spotlight: floor gets lit, ceiling directly above stays dark
        Level level = makeLitBox(ProjectType::MOTS);
        spot.spotInnerConeDeg = 35.0;
        spot.spotOuterConeDeg = 60.0;
        spot.range = 10.0;
        spot.intensity = 1.5;
        spot.color = ColorWhite;
        level.lights.push_back(spot);
        const std::vector<std::int32_t> all{ 0 };
        levelCalcLightingNew(level, all);

        float floorMax = 0.0f;
        float ceilingMax = 0.0f;
        for ( const Surface& surf : level.sectors[0].surfaces )
        {
            if ( surf.normal.z > 0.5 )
            {
                for ( const TexVertex& tv : surf.texVertices ) floorMax = std::max(floorMax, tv.color.r);
            }
            else if ( surf.normal.z < -0.5 )
            {
                for ( const TexVertex& tv : surf.texVertices ) ceilingMax = std::max(ceilingMax, tv.color.r);
            }
        }
        check(floorMax > 0.1f, "lighting-layers: downward spotlight illuminates floor");
        check(ceilingMax < 1e-4f, "lighting-layers: downward spotlight leaves ceiling dark");
    }

    // 2. Non-destructive lighting adjustment layer survives repeated rebakes WITHOUT double-applying
    {
        Level level = makeLitBox(ProjectType::MOTS);
        SedLight light{};
        light.position = { 2.0, 2.0, 2.0 };
        light.range = 8.0;
        light.intensity = 0.5;
        light.color = ColorWhite;
        level.lights.push_back(light);

        const std::vector<std::int32_t> all{ 0 };
        levelCalcLightingNew(level, all);
        const Level cleanBaseline = level;
        const float bakedR = level.sectors[0].surfaces[0].texVertices[0].color.r;

        // Artist boosts corner 0 of surface 0 by +0.25 red, captures adjustment layer
        level.sectors[0].surfaces[0].texVertices[0].color.r = std::min(1.0f, bakedR + 0.25f);
        const std::size_t captured = levelCaptureLightingAdjustmentsFromBaseline(level, cleanBaseline);
        check(captured == 1, "lighting-layers: captured exact hand-painted delta");

        // Rebake twice: must stay bakedR + 0.25 (NOT bakedR + 0.50!)
        levelCalcLightingNew(level, all);
        const float afterFirst = level.sectors[0].surfaces[0].texVertices[0].color.r;
        levelCalcLightingNew(level, all);
        const float afterSecond = level.sectors[0].surfaces[0].texVertices[0].color.r;
        check(std::abs(afterFirst - std::min(1.0f, bakedR + 0.25f)) < 1e-3f,
            "lighting-layers: adjustment delta preserved after first rebake");
        check(std::abs(afterSecond - afterFirst) < 1e-5f,
            "lighting-layers: adjustment delta does not double-apply on repeated rebakes");

        // Override mode locks exact color across rebakes
        check(levelSetLightingAdjustment(level, { 0, 1 }, 0, ColorF{ 0.1f, 0.8f, 0.2f, 1.0f }, true),
            "lighting-layers: override adjustment set");
        levelCalcLightingNew(level, all);
        check(std::abs(level.sectors[0].surfaces[1].texVertices[0].color.g - 0.8f) < 1e-4f,
            "lighting-layers: override adjustment pinned exact green channel across rebake");

        // .sed lmet extension round-trip preserves spotlights, adjustments, overrides, and extendedRgbLightingForJk
        level.lights[0].spotDirection = TVector{ 0.0, 1.0, 0.0 };
        level.extendedRgbLightingForJk = true;
        check(levelSetEmissiveMaterialOverride(level, EmissiveMaterialOverride{ "01wblk2f.mat", false, ColorBlack, 0.0, 0.0 }),
            "lighting-layers: emissive suppression override added");
        std::vector<assets::SedOptionalSection> sections{};
        assets::appendSedExtendedSections(level, sections);
        const std::vector<std::byte> bytes = assets::saveToSedBytes(level, sections);
        assets::SedFile loaded = assets::loadSedFileBytes(bytes);
        assets::applySedExtendedSections(loaded.level, loaded.optionalSections);
        check(loaded.level.lights[0].spotDirection.has_value()
                && std::abs(loaded.level.lights[0].spotDirection->y - 1.0) < 1e-6,
            "lighting-layers: spotlight direction round-tripped in .sed lmet");
        check(loaded.level.lightingAdjustments.size() == 2
                && loaded.level.emissiveMaterialOverrides.size() == 1
                && loaded.level.extendedRgbLightingForJk,
            "lighting-layers: adjustments, emissive overrides, and JK RGB flag round-tripped");
    }

    // 3. Per-selection surface relight & layer-scoped relight preserve untouched geometry
    {
        Level level = makeLitBox(ProjectType::MOTS);
        (void)levelCreateSectorPrimitiveBox(level, SectorPrimitive::Cube, { 6, 0, 0 }, { 10, 4, 4 });
        level.sectors[0].layer = 0;
        level.sectors[1].layer = 1;
        for ( Surface& s : level.sectors[0].surfaces )
        {
            for ( TexVertex& tv : s.texVertices ) tv.color = ColorF{ 0.42f, 0.42f, 0.42f, 1.0f };
        }
        for ( Surface& s : level.sectors[1].surfaces )
        {
            for ( TexVertex& tv : s.texVertices ) tv.color = ColorF{ 0.77f, 0.77f, 0.77f, 1.0f };
        }
        SedLight light{};
        light.position = { 2.0, 2.0, 2.0 };
        light.range = 8.0;
        light.intensity = 1.0;
        level.lights.push_back(light);

        const std::vector<SurfaceRef> oneFace{ { 0, 0 } };
        check(levelBakeLightingSelectedSurfaces(level, oneFace) == 1,
            "lighting-layers: selected surface bake reported 1 updated surface");
        check(std::abs(level.sectors[0].surfaces[1].texVertices[0].color.r - 0.42f) < 1e-5f,
            "lighting-layers: unselected surface in same sector kept original lighting");

        const std::vector<std::int32_t> onlyLayer0{ 0 };
        check(levelBakeLightingLayers(level, onlyLayer0) == 1,
            "lighting-layers: layer-scoped bake updated only layer 0");
        check(std::abs(level.sectors[1].surfaces[0].texVertices[0].color.r - 0.77f) < 1e-5f,
            "lighting-layers: layer 1 sector kept untouched lighting");
    }

    // 4. Explicit emissive material overrides suppress false FULLYLIT emitters and enable custom ones
    {
        Level level = makeLitBox(ProjectType::MOTS);
        level.sectors[0].surfaces[0].material = "01wblk2f.mat";
        level.sectors[0].surfaces[0].light = 0; // FULLYLIT but dark stone, should NOT emit!
        level.sectors[0].surfaces[1].material = "glow_panel.mat";
        level.sectors[0].surfaces[1].light = 3; // Gouraud, explicitly forced to emit!

        check(levelSetEmissiveMaterialOverride(level, EmissiveMaterialOverride{ "01wblk2f.mat", false, ColorBlack, 0.0, 0.0 }),
            "lighting-layers: suppress 01wblk2f.mat emission");
        check(levelSetEmissiveMaterialOverride(level, EmissiveMaterialOverride{ "glow_panel.mat", true, ColorF{ 0.0f, 1.0f, 0.5f, 1.0f }, 1.5, 12.0 }),
            "lighting-layers: force glow_panel.mat emission");

        const EmissiveResolution resolved = resolveEmissiveSurfaces(
            level,
            [](std::string_view, std::string_view) -> std::optional<std::vector<std::byte>>
            {
                return std::nullopt;
            });
        check(resolved.surfaces.size() == 1
                && resolved.surfaces[0].sectorIndex == 0
                && resolved.surfaces[0].surfaceIndex == 1
                && std::abs(resolved.surfaces[0].emission.g - 1.0f) < 1e-5f,
            "lighting-layers: emissive overrides suppressed FULLYLIT 01wblk2f.mat and emitted glow_panel.mat");
    }

    // 5. JK-with-MotS-RGB profile bakes distinct RGB channels on ProjectType::JKDF2
    {
        Level level = makeLitBox(ProjectType::JKDF2);
        level.extendedRgbLightingForJk = true;
        SedLight redLight{};
        redLight.position = { 2.0, 2.0, 2.0 };
        redLight.range = 8.0;
        redLight.intensity = 1.0;
        redLight.color = ColorF{ 1.0f, 0.0f, 0.0f, 1.0f };
        level.lights.push_back(redLight);

        const std::vector<std::int32_t> all{ 0 };
        levelCalcLightingNew(level, all);
        const ColorF c = level.sectors[0].surfaces[0].texVertices[0].color;
        check(c.r > 0.1f && c.g < 1e-4f && c.b < 1e-4f,
            "lighting-layers: extendedRgbLightingForJk preserves RGB channels on JKDF2 project");
    }
}

} // namespace sed::tests
