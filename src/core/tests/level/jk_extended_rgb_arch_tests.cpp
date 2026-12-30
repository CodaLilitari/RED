#include "sed/assets/jkl.hpp"
#include "sed/assets/mat_write.hpp"
#include "sed/assets/sed.hpp"
#include "sed/assets/sed_extensions.hpp"
#include "sed/level/arch_authoring.hpp"
#include "sed/level/arch_lighting.hpp"
#include "sed/level/build.hpp"
#include "sed/level/geometry.hpp"
#include "sed/level/lighting.hpp"
#include "sed/level/light_limits.hpp"
#include "sed/level/ray_lighting.hpp"
#include "sed/render/software_snapshot.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace
{

using namespace sed;
using namespace sed::level;

int g_failures = 0;

void check(const bool condition, const std::string& message)
{
    if ( !condition )
    {
        ++g_failures;
        std::cerr << "FAIL: " << message << '\n';
    }
}

bool nearF(const float a, const float b, const float eps = 1e-3f)
{
    return std::abs(a - b) <= eps;
}

int findFaceByNormal(const Sector& sector, const TVector& dir)
{
    for ( std::size_t i = 0; i < sector.surfaces.size(); ++i )
    {
        if ( sector.surfaces[i].normal.Dot(dir) > 0.99 )
        {
            return static_cast<int>(i);
        }
    }
    return -1;
}

Level makeJkRgbRoomLevel(const bool extendedRgb)
{
    Level level{};
    level.kind = ProjectType::JKDF2;
    level.header.version = 1;
    level.extendedRgbLightingForJk = extendedRgb;
    level.uvCoordinateSpace = UvCoordinateSpace::TexturePixels;
    level.materials = { "dflt.mat" };
    level.colormaps = { "dflt.cmp" };
    level.masterCMP = "dflt.cmp";

    levelCreateSectorPrimitiveBox(level, SectorPrimitive::Cube, { 0.0, 0.0, 0.0 }, { 4.0, 4.0, 4.0 });
    level.sectors[0].colormap = "dflt.cmp";
    level.sectors[0].colormapIndex = 0;
    for ( Surface& surf : level.sectors[0].surfaces )
    {
        surf.material = "dflt.mat";
        surf.nMat = 0;
        surf.light = 3;
        for ( TexVertex& tv : surf.texVertices )
        {
            tv.color = ColorF{ 0.2f, 0.2f, 0.2f, 0.5f };
        }
    }
    return level;
}

Thing& addArchThing(Level& level, const std::string& name, const TVector& pos)
{
    Thing& thing = level.newThing();
    thing.templateName = "arch_col";
    thing.name = name;
    thing.x = pos.x;
    thing.y = pos.y;
    thing.z = pos.z;
    thing.sector = 0;
    thing.archLightingIndex = -1;

    TplValue flags{};
    flags.name = "thingflags";
    flags.type = ValueType::integer;
    flags.intValue = 0x8;
    thing.values.push_back(flags);

    TplValue model{};
    model.name = "model3d";
    model.type = ValueType::str;
    model.stringValue = "col.3do";
    thing.values.push_back(model);
    return thing;
}

void testSupportsArchLightingPredicate()
{
    Level level{};
    level.kind = ProjectType::JKDF2;
    level.extendedRgbLightingForJk = false;
    check(!supportsArchLighting(level), "plain JKDF2 must not support ARCHLIGHTING");

    level.extendedRgbLightingForJk = true;
    check(supportsArchLighting(level), "JKDF2 with extendedRgbLightingForJk must support ARCHLIGHTING");

    level.kind = ProjectType::MOTS;
    level.extendedRgbLightingForJk = false;
    check(supportsArchLighting(level), "MOTS must always support ARCHLIGHTING");

    level.kind = ProjectType::IJIM;
    level.extendedRgbLightingForJk = true;
    check(!supportsArchLighting(level), "IJIM must never support ARCHLIGHTING");

    level.kind = ProjectType::DroidWorks;
    level.extendedRgbLightingForJk = true;
    check(!supportsArchLighting(level), "DroidWorks must never support ARCHLIGHTING");
}

void testJkExtendedRgbJklExportImportAndMotsAutoDetect()
{
    // 1. JKDF2 extended RGB exports 4-channel RGB rows and round-trips as JKDF2 + extendedRgbLightingForJk.
    Level level = makeJkRgbRoomLevel(true);
    level.sectors[0].surfaces[0].texVertices[0].color = ColorF{ 0.95f, 0.10f, 0.15f, 0.40f };
    level.sectors[0].surfaces[0].texVertices[1].color = ColorF{ 0.10f, 0.85f, 0.95f, 0.60f };

    // Add an 0x8 Arch Thing with explicit colored ARCHLIGHTING record.
    Thing& col = addArchThing(level, "col_0", { 2.0, 2.0, 1.0 });
    MotsArchLightObject archObj{};
    archObj.wireIndex = 0;
    MotsArchLightMesh mesh{};
    mesh.wireIndex = 0;
    mesh.vertices = {
        MotsArchLightVertex{ 0.50f, 0.90f, 0.10f, 0.15f },
        MotsArchLightVertex{ 0.60f, 0.10f, 0.80f, 0.95f }
    };
    archObj.meshes.push_back(mesh);
    level.motsArchLighting.push_back(archObj);
    col.archLightingIndex = 0;

    std::ostringstream out;
    assets::saveToJKL(level, out);
    const std::string jklText = out.str();

    check(jklText.find("Section: ARCHLIGHTING") != std::string::npos,
        "JKDF2 extended RGB JKL export must emit Section: ARCHLIGHTING when ARCH records exist");
    check(jklText.find("0.95") != std::string::npos && jklText.find("0.85") != std::string::npos,
        "JKDF2 extended RGB JKL export must emit 4-channel RGB values instead of dropping them");

    std::istringstream in(jklText);
    const Level reloaded = assets::loadFromJKL(in);
    check(reloaded.kind == ProjectType::JKDF2,
        "reloading exported JKDF2 extended RGB JKL must preserve ProjectType::JKDF2");
    check(reloaded.extendedRgbLightingForJk,
        "reloading exported JKDF2 extended RGB JKL must set extendedRgbLightingForJk");
    check(reloaded.sectors.size() == 1 && !reloaded.sectors[0].surfaces.empty(),
        "reloaded JKDF2 extended RGB JKL must retain geometry");
    if ( !reloaded.sectors.empty() && !reloaded.sectors[0].surfaces.empty() )
    {
        const ColorF c0 = reloaded.sectors[0].surfaces[0].texVertices[0].color;
        const ColorF c1 = reloaded.sectors[0].surfaces[0].texVertices[1].color;
        check(nearF(c0.r, 0.95f) && nearF(c0.g, 0.10f) && nearF(c0.b, 0.15f) && nearF(c0.a, 0.40f),
            "reloaded JKDF2 extended RGB surface corner 0 must retain mono+RGB");
        check(nearF(c1.r, 0.10f) && nearF(c1.g, 0.85f) && nearF(c1.b, 0.95f) && nearF(c1.a, 0.60f),
            "reloaded JKDF2 extended RGB surface corner 1 must retain mono+RGB");
    }
    check(reloaded.things.size() == 1 && reloaded.things[0].archLightingIndex == 0
            && reloaded.motsArchLighting.size() == 1
            && reloaded.motsArchLighting[0].meshes.size() == 1
            && reloaded.motsArchLighting[0].meshes[0].vertices.size() == 2
            && nearF(reloaded.motsArchLighting[0].meshes[0].vertices[0].red, 0.90f)
            && nearF(reloaded.motsArchLighting[0].meshes[0].vertices[1].blue, 0.95f),
        "reloaded JKDF2 extended RGB JKL must preserve Thing archLightingIndex and ARCHLIGHTING RGB");

    // 2. VERSION 1 JKL with 4-channel surface rows, but neither RED's marker nor ARCHLIGHTING. A MotS level without Arch
    //    lighting looks exactly like this, so the file is a MotS level unless the caller says otherwise.
    Level noArchLevel = makeJkRgbRoomLevel(true);
    noArchLevel.sectors[0].surfaces[0].texVertices[0].color = ColorF{ 0.90f, 0.05f, 0.20f, 0.50f };
    std::ostringstream noArchOut;
    assets::saveToJKL(noArchLevel, noArchOut);
    const std::string markedJkl = noArchOut.str();
    std::string unmarkedJkl = markedJkl;
    const auto markerPos = unmarkedJkl.find("# SED_JK_EXTENDED_RGB");
    check(markerPos != std::string::npos, "JKDF2 extended RGB JKL export must carry the marker");
    if ( markerPos != std::string::npos )
    {
        const auto lineEnd = unmarkedJkl.find('\n', markerPos);
        unmarkedJkl.erase(markerPos, lineEnd == std::string::npos ? std::string::npos : (lineEnd - markerPos + 1u));
    }
    check(unmarkedJkl.find("ARCHLIGHTING") == std::string::npos,
        "JKDF2 extended RGB JKL without ARCH things should not emit an empty ARCHLIGHTING section");
    const auto hasTheColors = [](const Level& loaded)
    {
        const ColorF c0 = loaded.sectors[0].surfaces[0].texVertices[0].color;
        return nearF(c0.r, 0.90f) && nearF(c0.g, 0.05f) && nearF(c0.b, 0.20f) && nearF(c0.a, 0.50f);
    };
    {
        std::istringstream unmarkedIn(unmarkedJkl);
        const Level loaded = assets::loadFromJKL(unmarkedIn);
        check(loaded.kind == ProjectType::MOTS && !loaded.extendedRgbLightingForJk,
            "an unmarked 4-channel JKL without ARCHLIGHTING must stay a MotS level");
        check(hasTheColors(loaded), "an unmarked 4-channel JKL must decode its RGB corner channels");
    }
    {
        assets::JklLoadOptions options{};
        options.preserveJkExtendedRgb = true;
        std::istringstream unmarkedIn(unmarkedJkl);
        const Level loaded = assets::loadFromJKL(unmarkedIn, options);
        check(loaded.kind == ProjectType::JKDF2 && loaded.extendedRgbLightingForJk && hasTheColors(loaded),
            "an unmarked 4-channel JKL must become JKDF2 extended RGB when the caller asks for it");
    }
    {
        std::istringstream markedIn(markedJkl);
        const Level loaded = assets::loadFromJKL(markedIn);
        check(loaded.kind == ProjectType::JKDF2 && loaded.extendedRgbLightingForJk && hasTheColors(loaded),
            "the marker alone, without ARCHLIGHTING, must preserve JKDF2 extended RGB");
    }

    // 3. Genuine MotS JKL (with Section: ARCHLIGHTING and NO JK marker) MUST STILL auto-detect MOTS!
    Level motsLevel = makeJkRgbRoomLevel(false);
    motsLevel.kind = ProjectType::MOTS;
    motsLevel.sectors[0].surfaces[0].texVertices[0].color = ColorF{ 0.80f, 0.20f, 0.40f, 0.50f };
    std::ostringstream motsOut;
    assets::saveToJKL(motsLevel, motsOut);
    {
        std::istringstream motsIn(motsOut.str());
        const Level motsLoaded = assets::loadFromJKL(motsIn);
        check(motsLoaded.kind == ProjectType::MOTS && !motsLoaded.extendedRgbLightingForJk,
            "genuine MotS JKL must still auto-detect ProjectType::MOTS");
    }

    // 4. Plain retail JKDF2 (extendedRgbLightingForJk = false) must still emit 1-channel mono rows.
    Level plainJk = makeJkRgbRoomLevel(false);
    plainJk.sectors[0].surfaces[0].texVertices[0].color = ColorF{ 0.95f, 0.10f, 0.15f, 0.40f };
    std::ostringstream plainOut;
    assets::saveToJKL(plainJk, plainOut);
    check(plainOut.str().find("0.95") == std::string::npos,
        "plain retail JKDF2 JKL export must remain 1-channel scalar mono");
}

void testJkExtendedRgbArchEditingAndSedRoundTrip()
{
    Level jk = makeJkRgbRoomLevel(true);
    addArchThing(jk, "pillar", { 2.0, 2.0, 1.0 });

    check(isMotsArchThing(jk, jk.things[0]), "isMotsArchThing must be true for 0x8 Thing on JKDF2 extended RGB");

    MotsArchLightingTopology topo{};
    topo.geosets = { { 2 } };
    const std::array<std::int32_t, 1> thingIndices{ 0 };
    const std::array<MotsArchLightingTopology, 1> topos{ topo };

    MotsArchLightingEdit initEdit{};
    initEdit.kind = MotsArchLightingEditKind::Initialize;
    const auto initRes = applyMotsArchLightingEdit(jk, thingIndices, topos, initEdit);
    check(initRes.status == MotsArchLightingEditStatus::Applied,
        "applyMotsArchLightingEdit(Initialize) must succeed on JKDF2 extended RGB");

    MotsArchLightingEdit setEdit{};
    setEdit.kind = MotsArchLightingEditKind::SetVertex;
    setEdit.meshIndex = 0;
    setEdit.vertexIndex = 0;
    setEdit.vertexValue = MotsArchLightVertex{ 0.5f, 0.9f, 0.2f, 0.1f };
    const auto setRes = applyMotsArchLightingEdit(jk, thingIndices, topos, setEdit);
    check(setRes.status == MotsArchLightingEditStatus::Applied,
        "applyMotsArchLightingEdit(SetVertex) must succeed on JKDF2 extended RGB");

    // Authoring bake via prepareBakeArchSamples must also succeed on JKDF2 extended RGB.
    SedLight redLight{};
    redLight.position = { 1.0, 2.0, 1.0 };
    redLight.range = 4.0;
    redLight.intensity = 1.0;
    redLight.color = { 1.0f, 0.0f, 0.0f, 1.0f };
    const std::vector<std::vector<TVector>> verts{ { { 2.0, 2.0, 1.0 }, { 2.0, 2.0, 2.0 } } };
    const std::array<SedLight, 1> lights{ redLight };
    const auto prepared = prepareBakeArchSamples(
        jk, 0, topo, verts, lights, ArchBakeProfile::SourcePointsV1, {},
        "col.3do", std::string(64, 'a'));
    check(prepared.ok() && prepared.apply(jk),
        "prepareBakeArchSamples must succeed on JKDF2 extended RGB");
    check(jk.motsArchLighting.back().meshes[0].vertices[0].red > 0.3f
            && jk.motsArchLighting.back().meshes[0].vertices[0].green == 0.0f,
        "prepareBakeArchSamples on JKDF2 extended RGB must bake red light into ARCHLIGHTING");

    // Plain JKDF2 (extendedRgbLightingForJk = false) must still reject ARCH editing.
    Level plainJk = makeJkRgbRoomLevel(false);
    addArchThing(plainJk, "pillar", { 2.0, 2.0, 1.0 });
    check(!isMotsArchThing(plainJk, plainJk.things[0]),
        "isMotsArchThing must remain false on plain retail JKDF2");
    check(applyMotsArchLightingEdit(plainJk, thingIndices, topos, initEdit).status == MotsArchLightingEditStatus::Rejected,
        "applyMotsArchLightingEdit must reject plain retail JKDF2");

    // .sed round-trip with lmet + ARCHLIGHTING on JKDF2 extended RGB.
    std::vector<assets::SedOptionalSection> sections{};
    if ( auto lmet = assets::makeSedLightingMetaSection(jk) )
    {
        sections.push_back(std::move(*lmet));
    }
    if ( auto archMeta = assets::makeSedArchAuthoringSection(jk) )
    {
        sections.push_back(std::move(*archMeta));
    }
    try
    {
        const auto sedBytes = assets::saveToSedBytes(jk, sections);
        auto sedLoaded = assets::loadSedFileBytes(sedBytes);
        assets::applySedExtendedSections(sedLoaded.level, sedLoaded.optionalSections);
        (void)assets::applySedArchAuthoringSection(sedLoaded.level, sedLoaded.optionalSections);
        check(sedLoaded.level.kind == ProjectType::JKDF2 && sedLoaded.level.extendedRgbLightingForJk
                && sedLoaded.level.things[0].archLightingIndex >= 0
                && !sedLoaded.level.motsArchLighting.empty(),
            "binary .sed round-trip must preserve JKDF2 extended RGB and ARCHLIGHTING records");
    }
    catch ( const std::exception& ex )
    {
        check(false, std::string("binary .sed round-trip threw: ") + ex.what());
    }
}

void testRayLightingJkExtendedRgbAnd3doDirectShadows()
{
    // 1. Ray GI honors extendedRgbLightingForJk (outputs saturated RGB instead of greyscale).
    Level level = makeJkRgbRoomLevel(true);
    const int floorIdx = findFaceByNormal(level.sectors[0], { 0.0, 0.0, 1.0 });
    check(floorIdx >= 0, "found floor surface");

    SedLight crimson{};
    crimson.position = { 0.5, 2.0, 2.0 };
    crimson.range = 6.0;
    crimson.intensity = 1.0;
    crimson.color = { 1.0f, 0.05f, 0.05f, 1.0f };
    level.lights.push_back(crimson);

    const std::array<std::int32_t, 1> targets{ 0 };
    RayLightingOptions opts{};
    opts.samples = 16;
    opts.bounces = 1;
    opts.skyIntensity = 0.0;

    const auto rgbRes = bakeRayLighting(level, targets, opts);
    check(rgbRes.succeeded, "bakeRayLighting must succeed on JKDF2 extended RGB");
    if ( floorIdx >= 0 )
    {
        const ColorF c = level.sectors[0].surfaces[static_cast<std::size_t>(floorIdx)].texVertices[0].color;
        check(c.r > 0.2f && c.r > c.g * 3.0f && c.r > c.b * 3.0f,
            "bakeRayLighting on JKDF2 extended RGB must preserve saturated red channel");
    }

    // Plain JKDF2 must still collapse ray GI to greyscale.
    Level plainJk = level;
    plainJk.extendedRgbLightingForJk = false;
    const auto monoRes = bakeRayLighting(plainJk, targets, opts);
    check(monoRes.succeeded, "bakeRayLighting must succeed on plain JKDF2");
    if ( floorIdx >= 0 )
    {
        const ColorF c = plainJk.sectors[0].surfaces[static_cast<std::size_t>(floorIdx)].texVertices[0].color;
        check(nearF(c.r, c.g) && nearF(c.g, c.b) && nearF(c.b, c.a),
            "bakeRayLighting on plain JKDF2 must remain scalar greyscale");
    }

    // 2. Optional cast3doDirectShadows casts shadows from 3DO blocker triangles on direct lights!
    Level shadowLevel = makeJkRgbRoomLevel(true);
    SedLight topLight{};
    topLight.position = { 2.0, 2.0, 3.5 };
    topLight.range = 8.0;
    topLight.intensity = 1.0;
    topLight.color = { 1.0f, 1.0f, 1.0f, 1.0f };
    shadowLevel.lights.push_back(topLight);

    // Place a huge horizontal opaque 3DO canopy at z = 2.0 covering the entire room (x,y in [0..4]),
    // blocking direct light from z=3.5 to the floor at z=0.0!
    std::vector<RayLightingBlocker> blockers{
        RayLightingBlocker{ 0, RayLightTriangle{ { -0.5f, -0.5f, 2.0f }, { 4.5f, -0.5f, 2.0f }, { 4.5f, 4.5f, 2.0f } } },
        RayLightingBlocker{ 0, RayLightTriangle{ { -0.5f, -0.5f, 2.0f }, { 4.5f, 4.5f, 2.0f }, { -0.5f, 4.5f, 2.0f } } }
    };

    RayLightingOptions noShadowOpts{};
    noShadowOpts.samples = 8;
    noShadowOpts.bounces = 0;
    noShadowOpts.skyIntensity = 0.0;
    noShadowOpts.cast3doDirectShadows = false;

    Level unshadowed = shadowLevel;
    check(bakeRayLighting(unshadowed, targets, noShadowOpts, {}, blockers).succeeded,
        "bakeRayLighting without cast3doDirectShadows succeeds");
    const float litFloor = unshadowed.sectors[0].surfaces[static_cast<std::size_t>(floorIdx)].texVertices[0].color.r;

    RayLightingOptions shadowOpts = noShadowOpts;
    shadowOpts.cast3doDirectShadows = true;
    Level shadowed = shadowLevel;
    check(bakeRayLighting(shadowed, targets, shadowOpts, {}, blockers).succeeded,
        "bakeRayLighting with cast3doDirectShadows succeeds");
    const float darkFloor = shadowed.sectors[0].surfaces[static_cast<std::size_t>(floorIdx)].texVertices[0].color.r;
    check(litFloor > 0.15f && darkFloor < 0.001f,
        "cast3doDirectShadows=true must block direct light behind a 3DO occluder while false leaves it lit");

    // Per-light selectivity: adding a second cyan light BELOW the 3DO canopy must still light the floor in cyan
    // while the red/white light above the canopy remains blocked!
    SedLight lowCyan{};
    lowCyan.position = { 2.0, 2.0, 0.8 };
    lowCyan.range = 8.0;
    lowCyan.intensity = 1.0;
    lowCyan.color = { 0.0f, 0.5f, 1.0f, 1.0f };
    Level twoLight = shadowLevel;
    twoLight.lights[0].color = { 1.0f, 0.0f, 0.0f, 1.0f };
    twoLight.lights.push_back(lowCyan);
    check(bakeRayLighting(twoLight, targets, shadowOpts, {}, blockers).succeeded,
        "bakeRayLighting with mixed blocked/unblocked lights succeeds");
    const ColorF mixedFloor = twoLight.sectors[0].surfaces[static_cast<std::size_t>(floorIdx)].texVertices[0].color;
    check(mixedFloor.r < 0.001f && mixedFloor.b > 0.25f,
        "cast3doDirectShadows must block only the occluded red light while keeping the unoccluded cyan light");
}

void testSoftwareSnapshotJkExtendedRgb()
{
    Level level = makeJkRgbRoomLevel(true);
    for ( Surface& surf : level.sectors[0].surfaces )
    {
        for ( TexVertex& tv : surf.texVertices )
        {
            tv.color = ColorF{ 1.0f, 0.0f, 0.0f, 0.5f };
        }
    }

    render::SoftwareSnapshotOptions opts{};
    opts.width = 32;
    opts.height = 32;
    opts.camera.position = { 2.0, 2.0, 2.0 };
    opts.camera.target = { 2.0, 3.0, 2.0 };
    opts.lighting = render::SnapshotLighting::baked;

    const auto decodeSnap = [](const render::SoftwareSnapshotResult& res)
    {
        const auto bytes = std::as_bytes(std::span<const std::uint8_t>(res.png.data(), res.png.size()));
        return assets::decodePng(bytes);
    };

    const auto rgbSnap = decodeSnap(render::renderSoftwareSnapshot(level, {}, opts));
    std::uint64_t sumR = 0, sumG = 0, sumB = 0;
    for ( std::size_t i = 0; i < rgbSnap.rgba.size(); i += 4u )
    {
        sumR += rgbSnap.rgba[i];
        sumG += rgbSnap.rgba[i + 1u];
        sumB += rgbSnap.rgba[i + 2u];
    }
    check(sumR > 10000u && sumR > sumG * 4u && sumR > sumB * 4u,
        "software_snapshot must render RGB corner colors on JKDF2 with extendedRgbLightingForJk=true");

    level.extendedRgbLightingForJk = false;
    const auto monoSnap = decodeSnap(render::renderSoftwareSnapshot(level, {}, opts));
    std::uint64_t mR = 0, mG = 0, mB = 0;
    for ( std::size_t i = 0; i < monoSnap.rgba.size(); i += 4u )
    {
        mR += monoSnap.rgba[i];
        mG += monoSnap.rgba[i + 1u];
        mB += monoSnap.rgba[i + 2u];
    }
    check(mR > 1000u && mR == mG && mG == mB,
        "software_snapshot must remain monochrome on plain JKDF2");
}

void testBakeRayArchLighting()
{
    Level level = makeJkRgbRoomLevel(true);
    addArchThing(level, "hero_col", { 2.0, 2.0, 1.0 });

    // Crimson light on west side (x = 0.5), cyan light on east side (x = 3.5).
    SedLight crimson{};
    crimson.position = { 0.5, 2.0, 1.5 };
    crimson.range = 3.5;
    crimson.intensity = 1.0;
    crimson.color = { 1.0f, 0.05f, 0.05f, 1.0f };
    level.lights.push_back(crimson);

    SedLight cyan{};
    cyan.position = { 3.5, 2.0, 1.5 };
    cyan.range = 3.5;
    cyan.intensity = 1.0;
    cyan.color = { 0.05f, 0.9f, 1.0f, 1.0f };
    level.lights.push_back(cyan);

    RayArchLightingTarget target{};
    target.thingIndex = 0;
    target.topology.geosets = { { 2 } };
    RayArchLightingMesh mesh{};
    // Vertex 0 faces west (-X) toward crimson light; vertex 1 faces east (+X) toward cyan light.
    mesh.worldVertices = { TVector{ 1.7, 2.0, 1.5 }, TVector{ 2.3, 2.0, 1.5 } };
    mesh.worldNormals = { TVector{ -1.0, 0.0, 0.0 }, TVector{ 1.0, 0.0, 0.0 } };
    target.meshes.push_back(mesh);
    target.modelName = "col.3do";
    target.modelEntrySha256Hex = std::string(64, 'b');

    RayLightingOptions opts{};
    opts.samples = 16;
    opts.bounces = 1;
    opts.skyIntensity = 0.0;
    opts.direct.angleShading = true;

    const std::array<RayArchLightingTarget, 1> targets{ target };
    const auto res = bakeRayArchLighting(level, targets, opts);
    check(res.succeeded && res.changedThingIndices.size() == 1 && res.changedThingIndices[0] == 0,
        "bakeRayArchLighting must succeed on JKDF2 extended RGB 0x8 Arch Thing");
    check(level.things[0].archLightingIndex >= 0
            && static_cast<std::size_t>(level.things[0].archLightingIndex) < level.motsArchLighting.size(),
        "bakeRayArchLighting must bind a new ARCHLIGHTING record");
    if ( level.things[0].archLightingIndex >= 0 )
    {
        const auto& verts = level.motsArchLighting[static_cast<std::size_t>(level.things[0].archLightingIndex)]
            .meshes[0].vertices;
        check(verts[0].red > verts[0].blue * 2.0f && verts[0].red > 0.2f,
            "west-facing ARCH vertex must receive dominant crimson light");
        check(verts[1].blue > verts[1].red * 2.0f && verts[1].blue > 0.2f,
            "east-facing ARCH vertex must receive dominant cyan light");
        check(level.motsArchAuthoring.size() == 1
                && level.motsArchAuthoring[0].origin == MotsArchSampleOrigin::BakedRayGiV1
                && level.motsArchAuthoring[0].bakeProfile == "ray-gi-v1",
            "bakeRayArchLighting must record BakedRayGiV1 provenance");
    }

    // Plain JKDF2 must be rejected atomically.
    Level plainJk = makeJkRgbRoomLevel(false);
    addArchThing(plainJk, "hero_col", { 2.0, 2.0, 1.0 });
    const auto rejected = bakeRayArchLighting(plainJk, targets, opts);
    check(!rejected.succeeded && plainJk.motsArchLighting.empty() && plainJk.things[0].archLightingIndex == -1,
        "bakeRayArchLighting must reject plain retail JKDF2 without mutating level");
}

void testJkExtendedRgbAffectArchFlagAndRgbIntensity()
{
    // Regression: JKDF2 extended-RGB lights with MotS flag 0x20 (LF_AffectArchThings,
    // which shares bit 0x20 with JK LF_Multiply) and intensity == 0.0 / rgbIntensity > 0
    // must illuminate world ray GI (both cast3doDirectShadows=false and true) AND arch-bake.
    Level level = makeJkRgbRoomLevel(true);
    addArchThing(level, "arch_post", { 2.0, 2.0, 1.0 });
    const int floorIdx = findFaceByNormal(level.sectors[0], { 0.0, 0.0, 1.0 });
    check(floorIdx >= 0, "found floor surface for LF_AffectArchThings regression");

    SedLight archRgbLight{};
    archRgbLight.position = { 1.0, 2.0, 2.0 };
    archRgbLight.range = 6.0;
    archRgbLight.intensity = 0.0;
    archRgbLight.rgbIntensity = 2.0;
    archRgbLight.flags = LF_AffectArchThings; // 0x20: must NOT be misclassified as LF_Multiply!
    archRgbLight.color = { 1.0f, 0.15f, 0.1f, 1.0f };
    level.lights.push_back(archRgbLight);

    const std::array<std::int32_t, 1> sectorTargets{ 0 };
    RayLightingOptions opts{};
    opts.samples = 8;
    opts.bounces = 0;
    opts.skyIntensity = 0.0;

    // 1. World ray GI without 3DO blockers.
    Level worldNo3do = level;
    opts.cast3doDirectShadows = false;
    check(bakeRayLighting(worldNo3do, sectorTargets, opts).succeeded,
        "bakeRayLighting(cast3doDirectShadows=false) succeeds for LF_AffectArchThings + rgbIntensity");
    if ( floorIdx >= 0 )
    {
        const ColorF c = worldNo3do.sectors[0].surfaces[static_cast<std::size_t>(floorIdx)].texVertices[0].color;
        check(c.r > 0.25f && c.r > c.b * 3.0f,
            "JKDF2 extended-RGB world ray GI honors LF_AffectArchThings (0x20) and rgbIntensity without 3DO blockers");
    }

    // 2. World ray GI WITH 3DO blockers (exercises computeDirectSeedWith3doBlockers).
    // Place a dummy non-blocking 3DO triangle outside the room so the 3DO-blocker path runs.
    std::vector<RayLightingBlocker> farBlocker{
        RayLightingBlocker{ 0, RayLightTriangle{ { 20.0f, 20.0f, 20.0f }, { 21.0f, 20.0f, 20.0f }, { 20.0f, 21.0f, 20.0f } } }
    };
    Level worldWith3do = level;
    opts.cast3doDirectShadows = true;
    check(bakeRayLighting(worldWith3do, sectorTargets, opts, {}, farBlocker).succeeded,
        "bakeRayLighting(cast3doDirectShadows=true) succeeds for LF_AffectArchThings + rgbIntensity");
    if ( floorIdx >= 0 )
    {
        const ColorF c = worldWith3do.sectors[0].surfaces[static_cast<std::size_t>(floorIdx)].texVertices[0].color;
        check(c.r > 0.25f && c.r > c.b * 3.0f,
            "JKDF2 extended-RGB world ray GI honors LF_AffectArchThings (0x20) and rgbIntensity with 3DO blockers");

        // Agent bakeLighting applies the optional floor/cap after tracing. Keep
        // the independent white slot and limit each extended channel separately.
        check(applyLightLimits(worldWith3do, { 0.125, 0.75 }) == LightLimitsStatus::Ok,
            "JKDF2 extended RGB accepts post-bake limits");
        const auto& lit = worldWith3do.sectors[0].surfaces[static_cast<std::size_t>(floorIdx)].texVertices[0].color;
        check(nearF(lit.r, std::min(0.75f, c.r + 0.125f)) && nearF(lit.g, std::min(0.75f, c.g + 0.125f))
                && nearF(lit.b, std::min(0.75f, c.b + 0.125f)) && lit.a == c.a && lit.r > lit.b,
            "JKDF2 extended-RGB post-bake limits preserve ray color and the authored mono channel");
    }

    // 3. bakeRayArchLighting on an 0x8 Arch Thing.
    RayArchLightingTarget target{};
    target.thingIndex = 0;
    target.topology.geosets = { { 1 } };
    RayArchLightingMesh mesh{};
    mesh.worldVertices = { TVector{ 1.8, 2.0, 1.5 } };
    mesh.worldNormals = { TVector{ -1.0, 0.0, 0.0 } };
    target.meshes.push_back(mesh);
    target.modelName = "col.3do";
    target.modelEntrySha256Hex = std::string(64, 'c');

    Level archLvl = level;
    const std::array<RayArchLightingTarget, 1> archTargets{ target };
    const auto archRes = bakeRayArchLighting(archLvl, archTargets, opts);
    check(archRes.succeeded && archLvl.things[0].archLightingIndex >= 0,
        "bakeRayArchLighting succeeds for LF_AffectArchThings + rgbIntensity");
    if ( archLvl.things[0].archLightingIndex >= 0 )
    {
        const auto& v = archLvl.motsArchLighting[static_cast<std::size_t>(archLvl.things[0].archLightingIndex)]
            .meshes[0].vertices[0];
        check(v.red > 0.25f && v.red > v.blue * 3.0f,
            "JKDF2 extended-RGB arch-bake honors LF_AffectArchThings (0x20) and rgbIntensity");
    }
}

} // namespace

int main()
{
    testSupportsArchLightingPredicate();
    testJkExtendedRgbJklExportImportAndMotsAutoDetect();
    testJkExtendedRgbArchEditingAndSedRoundTrip();
    testRayLightingJkExtendedRgbAnd3doDirectShadows();
    testSoftwareSnapshotJkExtendedRgb();
    testBakeRayArchLighting();
    testJkExtendedRgbAffectArchFlagAndRgbIntensity();

    std::cout << "jk_extended_rgb_arch_tests failures=" << g_failures << '\n';
    return g_failures == 0 ? 0 : 1;
}
