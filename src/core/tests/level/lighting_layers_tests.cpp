#include "test_common.hpp"

#include "sed/assets/jkl.hpp"
#include "sed/assets/sed.hpp"
#include "sed/assets/sed_extensions.hpp"
#include "sed/level/arch_authoring.hpp"
#include "sed/level/arch_lighting.hpp"
#include "sed/level/build.hpp"
#include "sed/level/clipboard.hpp"
#include "sed/level/emissive_resolution.hpp"
#include "sed/level/light_limits.hpp"
#include "sed/level/lighting.hpp"
#include "sed/level/lighting_layers.hpp"
#include "sed/level/ray_lighting.hpp"

#include <bit>
#include <cmath>
#include <limits>
#include <sstream>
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
    level.header.version = (kind == ProjectType::IJIM) ? 3 : 1;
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

    // 6. Retail JKDF2 (extendedRgbLightingForJk == false) keeps scalar JKL export and rejects ARCHLIGHTING
    {
        Level retail = makeLitBox(ProjectType::JKDF2);
        retail.uvCoordinateSpace = UvCoordinateSpace::TexturePixels;
        retail.masterCMP = "dflt.cmp";
        retail.sectors[0].colormap = "dflt.cmp";
        Thing& archThing = retail.newThing();
        archThing.templateName = "pillar";
        archThing.name = "pillar";
        archThing.sector = 0;
        archThing.values.push_back(deserializeTplValue("thingflags", "0x8"));
        check(!isMotsArchThing(retail, archThing),
            "lighting-layers: plain JKDF2 0x8 thing is not an ARCHLIGHTING owner");

        std::ostringstream out;
        assets::saveToJKL(retail, out);
        const std::string text = out.str();
        check(text.find("Section: ARCHLIGHTING") == std::string::npos
                && text.find("Section: SED_JK_EXTENDED_LIGHTING") == std::string::npos,
            "lighting-layers: plain JKDF2 export omits ARCHLIGHTING and SED_JK_EXTENDED_LIGHTING");
    }

    // 7. JKWeb / OpenJKDF2-enhanced JKDF2 (extendedRgbLightingForJk == true):
    //    4-channel RGB surface JKL export, ARCHLIGHTING bake/authoring/JKL/.sed round-trip,
    //    ray RGB bake, light limits RGB preservation, and 0x20 Affect Arch Things behavior.
    {
        Level level = makeLitBox(ProjectType::JKDF2);
        level.uvCoordinateSpace = UvCoordinateSpace::TexturePixels;
        level.extendedRgbLightingForJk = true;
        level.masterCMP = "dflt.cmp";
        level.sectors[0].colormap = "dflt.cmp";

        ThingTemplate tpl{};
        tpl.name = "pillar";
        tpl.parent = "none";
        tpl.values.push_back(deserializeTplValue("thingflags", "0x8"));
        tpl.values.push_back(deserializeTplValue("model3d", "pillar.3do"));
        level.templates.push_back(tpl);

        Thing& archThing = level.newThing();
        archThing.templateName = "pillar";
        archThing.name = "pillar";
        archThing.x = 2.0;
        archThing.y = 2.0;
        archThing.z = 1.0;
        archThing.sector = 0;

        check(isMotsArchThing(level, archThing),
            "lighting-layers: JKDF2 + extendedRgbLightingForJk enables ARCHLIGHTING ownership");

        // Colored light with 0x20 (Affect Arch Things, NOT Multiply) and explicit rgbIntensity
        SedLight light{};
        light.id = level.newId();
        light.position = { 2.0, 2.0, 2.0 };
        light.range = 8.0;
        light.intensity = 2.0;
        light.rgbIntensity = 1.0;
        light.color = ColorF{ 1.0f, 0.25f, 0.0f, 1.0f };
        light.flags = LF_AffectArchThings;
        level.lights.push_back(light);

        const std::vector<std::int32_t> all{ 0 };
        levelCalcLightingNew(level, all);
        const ColorF bakedCorner = level.sectors[0].surfaces[0].texVertices[0].color;
        check(bakedCorner.r > bakedCorner.g * 2.5f && bakedCorner.g > 0.01f && bakedCorner.b < 1e-4f,
            "lighting-layers: JKDF2 extended RGB treats 0x20 as additive Affect Arch Things, not Multiply");

        // applyLightLimits preserves distinct RGB channels rather than collapsing to mono
        check(applyLightLimits(level, LightLimits{ 0.05, 0.95 }) == LightLimitsStatus::Ok,
            "lighting-layers: applyLightLimits succeeds on JKDF2 extended RGB");
        const ColorF limitedCorner = level.sectors[0].surfaces[0].texVertices[0].color;
        check(limitedCorner.r > limitedCorner.g + 0.05f && std::abs(limitedCorner.b - 0.05f) < 1e-4f,
            "lighting-layers: applyLightLimits preserves RGB channels on JKDF2 extended RGB");

        // Ray lighting also preserves RGB channels when extendedRgbLightingForJk is set
        {
            Level rayLevel = level;
            RayLightingOptions rayOpts{};
            rayOpts.samples = 4;
            rayOpts.bounces = 0;
            const RayLightingResult rayRes = bakeRayLighting(rayLevel, all, rayOpts);
            const ColorF rayCorner = rayLevel.sectors[0].surfaces[0].texVertices[0].color;
            check(rayRes.succeeded && rayCorner.r > rayCorner.g * 2.0f && rayCorner.b < 1e-4f,
                "lighting-layers: bakeRayLighting preserves RGB channels on JKDF2 extended RGB");
        }

        // Core ARCHLIGHTING bake (0x20 Affect Arch Things) succeeds on JKDF2 extended RGB
        MotsArchLightingTopology topology{};
        topology.geosets = { { 2 } };
        {
            Level archBakeLevel = level;
            MotsArchLightingBakeTarget target{};
            target.thingIndex = 0;
            target.thingId = archBakeLevel.things[0].id;
            target.sectorIndex = 0;
            target.thingName = "pillar";
            target.modelName = "pillar.3do";
            target.topology = topology;
            target.lods = { MotsArchLightingBakeGeoset{ { MotsArchLightingBakeMesh{
                0, { TVector{ 2.0, 2.0, 1.0 }, TVector{ 2.0, 2.0, 3.0 } } } } } };
            const std::vector<MotsArchLightingBakeTarget> targets{ target };
            const MotsArchLightingBakeResult archRes = levelCalcMotsArchLighting(archBakeLevel, targets);
            check(archRes.status == MotsArchLightingBakeStatus::Applied
                    && archBakeLevel.things[0].archLightingIndex == 0
                    && archBakeLevel.motsArchLighting.size() == 1
                    && archBakeLevel.motsArchLighting[0].meshes[0].vertices[0].red
                        > archBakeLevel.motsArchLighting[0].meshes[0].vertices[0].green * 2.5f
                    && archBakeLevel.motsArchLighting[0].meshes[0].vertices[0].blue < 1e-5f,
                "lighting-layers: levelCalcMotsArchLighting bakes colored ARCHLIGHTING on JKDF2 extended RGB");

            // .sed binary round-trip with JKDF2 + extendedRgbLightingForJk + ARCHLIGHTING + baselines
            std::vector<assets::SedOptionalSection> sedSections{};
            assets::appendSedExtendedSections(archBakeLevel, sedSections);
            const std::vector<std::byte> sedBytes = assets::saveToSedBytes(archBakeLevel, sedSections);
            assets::SedFile sedLoaded = assets::loadSedFileBytes(sedBytes);
            assets::applySedExtendedSections(sedLoaded.level, sedLoaded.optionalSections);
            check(sedLoaded.level.kind == ProjectType::JKDF2
                    && sedLoaded.level.extendedRgbLightingForJk
                    && sedLoaded.level.things[0].archLightingIndex == 0
                    && sedLoaded.level.motsArchLighting.size() == 1
                    && !sedLoaded.level.motsArchLightingBakeBaselines.empty(),
                "lighting-layers: .sed binary round-trip preserves JKDF2 extended RGB + ARCHLIGHTING + baselines");
        }

        // Authoring API (prepareBakeArchSamples) + JKL export & round-trip without caller hint
        const std::vector<std::vector<TVector>> meshVerts = { { TVector{ 2.0, 2.0, 1.0 }, TVector{ 2.0, 2.0, 3.0 } } };
        const PreparedArchAuthoring prepared = prepareBakeArchSamples(
            level, 0, topology, meshVerts, level.lights, ArchBakeProfile::SourcePointsV1, {}, "pillar.3do", "");
        check(prepared.ok() && prepared.apply(level),
            "lighting-layers: prepareBakeArchSamples succeeds on JKDF2 extended RGB");

        std::ostringstream jklOut;
        assets::saveToJKL(level, jklOut);
        const std::string jklText = jklOut.str();
        check(jklText.find("Section: ARCHLIGHTING\n") != std::string::npos
                && jklText.find("Num ArchObjects 1\n") != std::string::npos
                && jklText.find("Section: SED_ARCH_AUTHORING\n") != std::string::npos
                && jklText.find("Section: SED_JK_EXTENDED_LIGHTING\n") != std::string::npos,
            "lighting-layers: JKDF2 extended RGB JKL export writes ARCHLIGHTING, authoring, and extended-lighting marker");

        std::istringstream jklIn(jklText);
        const Level reloaded = assets::loadFromJKL(jklIn);
        const ColorF reloadedCorner = reloaded.sectors[0].surfaces[0].texVertices[0].color;
        check(reloaded.kind == ProjectType::JKDF2 && reloaded.extendedRgbLightingForJk,
            "lighting-layers: JKL round-trip keeps ProjectType::JKDF2 and extendedRgbLightingForJk");
        check(std::abs(reloadedCorner.r - limitedCorner.r) < 1e-3f
                && std::abs(reloadedCorner.g - limitedCorner.g) < 1e-3f
                && std::abs(reloadedCorner.b - limitedCorner.b) < 1e-3f,
            "lighting-layers: JKL round-trip preserves 4-channel RGB surface colors on JKDF2");
        check(reloaded.things.size() == 1
                && reloaded.things[0].archLightingIndex == 0
                && reloaded.motsArchLighting.size() == 1
                && reloaded.motsArchAuthoring.size() == 1
                && reloaded.motsArchLighting[0].meshes[0].vertices[0].red
                    > reloaded.motsArchLighting[0].meshes[0].vertices[0].green * 2.5f,
            "lighting-layers: JKL round-trip preserves Thing archLightingIndex, ARCHLIGHTING, and provenance on JKDF2");

        // 8. Compact JKL export & round-trip on JKDF2 extended RGB + ARCHLIGHTING
        {
            std::ostringstream compactOut;
            assets::JklSaveOptions compactOpts{};
            compactOpts.compact = true;
            assets::saveToJKL(level, compactOut, compactOpts);
            std::istringstream compactIn(compactOut.str());
            const Level compactReloaded = assets::loadFromJKL(compactIn);
            check(compactReloaded.kind == ProjectType::JKDF2
                    && compactReloaded.extendedRgbLightingForJk
                    && compactReloaded.things.size() == 1
                    && compactReloaded.things[0].archLightingIndex == 0
                    && compactReloaded.motsArchLighting.size() == 1,
                "lighting-layers: compact JKL export round-trips JKDF2 extended RGB + ARCHLIGHTING");

            // Sub-1.0 ARCHLIGHTING floats requiring 9 significant digits must round-trip bit-exact for ARCH_SHA256
            Level subOne = level;
            subOne.lights[0].intensity = 0.2435;
            subOne.lights[0].rgbIntensity = 0.2435;
            subOne.lights[0].color = ColorF{ 0.9137f, 0.4321f, 0.00731f, 1.0f };
            const PreparedArchAuthoring subPrepared = prepareBakeArchSamples(
                subOne, 0, topology, meshVerts, subOne.lights, ArchBakeProfile::SourcePointsV1, {}, "pillar.3do", "");
            check(subPrepared.ok() && subPrepared.apply(subOne),
                "lighting-layers: sub-1.0 ARCHLIGHTING bake succeeds");
            std::ostringstream subOut;
            assets::saveToJKL(subOne, subOut);
            std::istringstream subIn(subOut.str());
            const Level subReloaded = assets::loadFromJKL(subIn);
            const MotsArchLightObject& subExpected =
                subOne.motsArchLighting[static_cast<std::size_t>(subOne.things[0].archLightingIndex)];
            const MotsArchLightObject& subActual =
                subReloaded.motsArchLighting[static_cast<std::size_t>(subReloaded.things[0].archLightingIndex)];
            check(subReloaded.motsArchAuthoring.size() == 1
                    && subActual.meshes[0].vertices[0].red
                        == subExpected.meshes[0].vertices[0].red
                    && subActual.meshes[0].vertices[0].blue
                        == subExpected.meshes[0].vertices[0].blue,
                "lighting-layers: sub-1.0 ARCHLIGHTING floats round-trip bit-exact through JKL with SED_ARCH_AUTHORING");

            // Edge floats (-0.0f, denorm_min, 1e-18f, FLT_MAX) + compact sub-1.0 ARCHLIGHTING round-trip bit-exact
            Level edgeArch = subOne;
            const std::size_t edgeIdx = static_cast<std::size_t>(edgeArch.things[0].archLightingIndex);
            auto& ev0 = edgeArch.motsArchLighting[edgeIdx].meshes[0].vertices[0];
            ev0.mono = -0.0f;
            ev0.red = std::numeric_limits<float>::denorm_min();
            ev0.green = 1.2345679e-18f;
            ev0.blue = std::numeric_limits<float>::max();
            edgeArch.motsArchAuthoring[0].sampleSha256Hex = archSampleDigestHex(edgeArch.motsArchLighting[edgeIdx]);
            for ( const bool compactMode : { false, true } )
            {
                std::ostringstream edgeOut;
                assets::JklSaveOptions edgeOpts{};
                edgeOpts.compact = compactMode;
                assets::saveToJKL(edgeArch, edgeOut, edgeOpts);
                std::istringstream edgeIn(edgeOut.str());
                const Level edgeReloaded = assets::loadFromJKL(edgeIn);
                const auto& rv0 = edgeReloaded.motsArchLighting[
                    static_cast<std::size_t>(edgeReloaded.things[0].archLightingIndex)].meshes[0].vertices[0];
                check(std::bit_cast<std::uint32_t>(rv0.mono) == std::bit_cast<std::uint32_t>(ev0.mono)
                        && std::bit_cast<std::uint32_t>(rv0.red) == std::bit_cast<std::uint32_t>(ev0.red)
                        && std::bit_cast<std::uint32_t>(rv0.green) == std::bit_cast<std::uint32_t>(ev0.green)
                        && std::bit_cast<std::uint32_t>(rv0.blue) == std::bit_cast<std::uint32_t>(ev0.blue),
                    compactMode
                        ? "lighting-layers: compact ARCHLIGHTING edge floats round-trip bit-exact"
                        : "lighting-layers: full ARCHLIGHTING edge floats round-trip bit-exact");
            }
        }

        // 9. Negative parser tests for Section: SED_JK_EXTENDED_LIGHTING
        {
            const auto expectReject = [&](const std::string& modified, const char* label)
            {
                bool threw = false;
                try
                {
                    std::istringstream badIn(modified);
                    (void)assets::loadFromJKL(badIn);
                }
                catch ( const std::exception& )
                {
                    threw = true;
                }
                check(threw, label);
            };
            // Duplicate section
            expectReject(jklText + "\nSection: SED_JK_EXTENDED_LIGHTING\nVERSION 1\n",
                "lighting-layers: duplicate SED_JK_EXTENDED_LIGHTING rejected");
            // Unsupported version
            {
                std::string badVer = jklText;
                const std::size_t pos = badVer.find("Section: SED_JK_EXTENDED_LIGHTING\nVERSION 1");
                if ( pos != std::string::npos )
                {
                    badVer.replace(pos, std::string("Section: SED_JK_EXTENDED_LIGHTING\nVERSION 1").size(),
                        "Section: SED_JK_EXTENDED_LIGHTING\nVERSION 2");
                }
                expectReject(badVer, "lighting-layers: SED_JK_EXTENDED_LIGHTING VERSION 2 rejected");
            }
            // Extra unexpected line inside section
            {
                std::string badBody = jklText;
                const std::size_t pos = badBody.find("Section: SED_JK_EXTENDED_LIGHTING\nVERSION 1");
                if ( pos != std::string::npos )
                {
                    badBody.insert(pos + std::string("Section: SED_JK_EXTENDED_LIGHTING\nVERSION 1").size(),
                        "\nEXTRA_GARBAGE 1");
                }
                expectReject(badBody, "lighting-layers: extra line in SED_JK_EXTENDED_LIGHTING rejected");
            }
            // DroidWorks copyright combined with SED_JK_EXTENDED_LIGHTING must reject
            {
                std::string badDw = jklText;
                const std::size_t cPos = badDw.find("SECTION: COPYRIGHT\n");
                check(cPos != std::string::npos, "lighting-layers: test JKL contains SECTION: COPYRIGHT");
                if ( cPos != std::string::npos )
                {
                    badDw.insert(cPos + std::string("SECTION: COPYRIGHT\n").size(),
                        "Lucas Learning Limited\n");
                }
                expectReject(badDw, "lighting-layers: DroidWorks JKL with SED_JK_EXTENDED_LIGHTING rejected");
            }
            // IJIM (VERSION 3) combined with SED_JK_EXTENDED_LIGHTING must reject
            {
                Level ijim = makeLitBox(ProjectType::IJIM);
                ijim.uvCoordinateSpace = UvCoordinateSpace::Normalized;
                std::ostringstream ijimOut;
                assets::saveToJKL(ijim, ijimOut);
                expectReject(ijimOut.str() + "\nSection: SED_JK_EXTENDED_LIGHTING\nVERSION 1\n",
                    "lighting-layers: IJIM JKL with SED_JK_EXTENDED_LIGHTING rejected");
            }
        }

        // 10. Tampered plain JKDF2 .sed with malformed 2-byte lmet + ARCHLIGHTING must throw
        {
            std::vector<assets::SedOptionalSection> tamperedSections{};
            tamperedSections.push_back(assets::SedOptionalSection{
                assets::SedLightingMetaSectionType,
                { std::byte{ 0x01 }, std::byte{ 0x01 } } });
            const std::vector<std::byte> tamperedBytes =
                assets::saveToSedBytes(level, tamperedSections);
            bool threw = false;
            try
            {
                (void)assets::loadSedFileBytes(tamperedBytes);
            }
            catch ( const std::exception& )
            {
                threw = true;
            }
            check(threw,
                "lighting-layers: tampered 2-byte lmet cannot bypass JKDF2 ARCHLIGHTING validation");
        }

        // 11. HistoryNested + SedNestedHistoryDecoder round-trip on JKDF2 extended RGB + ARCHLIGHTING
        {
            Level priorLevel = level;
            priorLevel.lights[0].intensity = 1.0;
            const std::vector<std::byte> priorBytes = assets::saveToSedBytes(
                priorLevel, {}, assets::SedSerializationProfile::HistoryNested, 0);
            assets::SedNestedHistoryDecoder decoder(level);
            decoder.advance(priorBytes);
            check(decoder.currentLevel().kind == ProjectType::JKDF2
                    && decoder.currentLevel().extendedRgbLightingForJk
                    && decoder.currentLevel().things[0].archLightingIndex == 0
                    && decoder.currentLevel().motsArchLighting.size() == 1
                    && decoder.previousLevel().extendedRgbLightingForJk,
                "lighting-layers: HistoryNested + SedNestedHistoryDecoder preserves JKDF2 extended RGB + ARCHLIGHTING");
        }

        // 12. System entity clipboard round-trip for JKDF2 extended RGB Arch Thing
        {
            const std::vector<std::int32_t> indices{ 0 };
            const auto copied = copyThingsToClipboard(level, indices, 0);
            check(copied.has_value(), "lighting-layers: copyThingsToClipboard succeeds on JKDF2 extended RGB");
            if ( copied )
            {
                std::string encErr{};
                const auto encoded = encodeEntityClipboard(*copied, &encErr);
                check(encoded.has_value(), "lighting-layers: encodeEntityClipboard succeeds on JKDF2 extended RGB");
                if ( encoded )
                {
                    std::string decErr{};
                    const auto decoded = decodeEntityClipboard(*encoded, &decErr);
                    check(decoded.has_value(), "lighting-layers: decodeEntityClipboard succeeds on JKDF2 extended RGB");
                    if ( decoded )
                    {
                        Level pasteDest = level;
                        const auto pasted = pasteEntityClipboard(pasteDest, *decoded, TVector{ 1.0, 1.0, 1.0 });
                        check(pasted.has_value()
                                && pasteDest.things.size() == 2
                                && pasteDest.things[1].archLightingIndex >= 0
                                && pasteDest.motsArchLighting.size() == 2,
                            "lighting-layers: clipboard encode/decode/paste preserves JKDF2 extended RGB Arch Thing");
                    }
                }
            }
        }
    }
}

} // namespace sed::tests
