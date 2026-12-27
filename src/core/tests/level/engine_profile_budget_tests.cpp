#include "sed/assets/gob.hpp"
#include "sed/assets/mat_write.hpp"
#include "sed/assets/png.hpp"
#include "sed/level/build.hpp"
#include "sed/level/craft_audit.hpp"
#include "sed/level/engine_budget_audit.hpp"
#include "sed/level/engine_profile.hpp"
#include "sed/level/geometry.hpp"
#include "sed/level/render_budget.hpp"
#include "sed/level/sky_panorama_tools.hpp"
#include "sed/level/static_thing_and_headroom.hpp"

#include <algorithm>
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

int gFailures = 0;

void check(const bool condition, const std::string& message)
{
    if ( !condition )
    {
        ++gFailures;
        std::cerr << "FAIL: " << message << '\n';
    }
}

std::string makeRgb565MatBytes(const int width, const int height, const int cels, const int mips)
{
    sed::assets::RgbaImage img{};
    img.width = width;
    img.height = height;
    img.rgba.assign(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4u, 180u);
    std::vector<sed::assets::RgbaImage> celImages(static_cast<std::size_t>(cels), img);
    sed::assets::Rgb565MatOptions opts{};
    opts.mipmaps = mips;
    return sed::assets::buildRgb565Mat(celImages, opts).bytes;
}

std::string makeIndexed8MatBytes(const int width, const int height, const int cels, const int mips)
{
    sed::assets::RgbaImage img{};
    img.width = width;
    img.height = height;
    img.rgba.assign(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4u, 128u);
    std::vector<sed::assets::RgbaImage> celImages(static_cast<std::size_t>(cels), img);
    sed::assets::CmpPalette palette{};
    for ( std::size_t i = 0; i < 256u; ++i )
    {
        const auto v = static_cast<std::uint8_t>(i);
        palette[i] = sed::assets::CmpColor{ v, v, v };
    }
    sed::assets::IndexedMatOptions opts{};
    opts.mipmaps = mips;
    opts.dither = false;
    return sed::assets::buildIndexedMat(celImages, palette, opts).bytes;
}

// Builds a synthetic MAT binary with arbitrary celCount, mipCount, width, height, and bpp (8 or 16)
// so tests can exercise >4 disk mips and large cel*mip slot counts rapidly without allocating huge textures.
std::string makeSyntheticMatBinary(
    const std::int32_t width,
    const std::int32_t height,
    const std::int32_t cels,
    const std::int32_t mips,
    const std::uint32_t bpp)
{
    std::string out;
    auto pushI32 = [&](const std::int32_t v)
    {
        char buf[4];
        std::memcpy(buf, &v, 4);
        out.append(buf, 4);
    };
    auto pushU32 = [&](const std::uint32_t v)
    {
        char buf[4];
        std::memcpy(buf, &v, 4);
        out.append(buf, 4);
    };

    // 76-byte MAT header
    out.append("MAT ", 4);
    pushI32(0x32); // version
    pushI32(2);    // matType = texture
    pushI32(cels);
    pushI32(cels);
    // ColorInfo (14 x u32 = 56 bytes)
    pushU32(bpp == 16 ? 1u : 0u); // colorMode
    pushU32(bpp);
    pushU32(bpp == 16 ? 5u : 0u);
    pushU32(bpp == 16 ? 6u : 0u);
    pushU32(bpp == 16 ? 5u : 0u);
    pushU32(bpp == 16 ? 11u : 0u);
    pushU32(bpp == 16 ? 5u : 0u);
    pushU32(0u);
    pushU32(bpp == 16 ? 3u : 0u);
    pushU32(bpp == 16 ? 2u : 0u);
    pushU32(bpp == 16 ? 3u : 0u);
    pushU32(0u);
    pushU32(0u);
    pushU32(0u);

    // 40-byte MatTextureHeaderRaw per cel
    for ( std::int32_t c = 0; c < cels; ++c )
    {
        pushI32(8); // textype
        pushI32(0); // colornum
        for ( int pad = 0; pad < 7; ++pad )
        {
            pushI32(0);
        }
        pushI32(c); // texIdx
    }

    const std::size_t bytesPerPx = (bpp == 16u) ? 2u : 1u;
    for ( std::int32_t c = 0; c < cels; ++c )
    {
        pushI32(width);
        pushI32(height);
        pushI32(0); // alphaFlags
        pushI32(0);
        pushI32(0);
        pushI32(mips);
        std::int32_t mw = width;
        std::int32_t mh = height;
        for ( std::int32_t m = 0; m < mips; ++m )
        {
            const std::size_t sz = static_cast<std::size_t>(mw) * static_cast<std::size_t>(mh) * bytesPerPx;
            out.append(sz, '\x42');
            mw = std::max(1, mw / 2);
            mh = std::max(1, mh / 2);
        }
    }
    return out;
}

sed::assets::GobArchive gobFromPairs(const std::vector<std::pair<std::string, std::string>>& entries)
{
    const std::string raw = sed::assets::buildGobBytes(entries);
    std::vector<std::byte> bytes(raw.size());
    std::memcpy(bytes.data(), raw.data(), raw.size());
    return sed::assets::GobArchive::fromBytes(std::move(bytes), "test.gob");
}

std::int32_t faceToward(const sed::Sector& sector, const sed::TVector& inwardNormal)
{
    for ( std::size_t i = 0; i < sector.surfaces.size(); ++i )
    {
        if ( sector.surfaces[i].normal.dot(inwardNormal) > 0.999 )
        {
            return static_cast<std::int32_t>(i);
        }
    }
    return -1;
}

sed::Level buildCorridorLevel(const std::size_t rooms, const sed::ProjectType kind = sed::ProjectType::JKDF2)
{
    sed::Level level{};
    level.kind = kind;
    level.materials = { "wall.mat" };
    for ( std::size_t i = 0; i < rooms; ++i )
    {
        const double y = static_cast<double>(i);
        (void)sed::level::levelCreateSectorPrimitiveBox(
            level,
            sed::level::SectorPrimitive::Cube,
            sed::TVector::Create(0.0, y, 0.0),
            sed::TVector::Create(1.0, y + 1.0, 1.0));
        for ( auto& surf : level.sectors[i].surfaces )
        {
            surf.material = "wall.mat";
            surf.geo = 4;
        }
    }
    for ( std::size_t i = 0; i + 1 < rooms; ++i )
    {
        const auto near = static_cast<std::int32_t>(i);
        const std::int32_t out = faceToward(level.sectors[i], sed::TVector::Create(0, -1, 0));
        const std::int32_t in = faceToward(level.sectors[i + 1], sed::TVector::Create(0, 1, 0));
        (void)sed::level::levelSysAdjoinSurfaces(level, sed::SurfaceRef{ near, out }, sed::SurfaceRef{ near + 1, in }, true);
        for ( const sed::SurfaceRef ref : { sed::SurfaceRef{ near, out }, sed::SurfaceRef{ near + 1, in } } )
        {
            auto& s = level.sectors[static_cast<std::size_t>(ref.sector)].surfaces[static_cast<std::size_t>(ref.surface)];
            s.geo = 0;
            s.adjoinFlags = 7;
            s.faceFlags = 0;
        }
    }
    return level;
}

void testProfileTableAndAliases()
{
    using namespace sed::level;

    check(allEngineProfiles().size() == 4u, "allEngineProfiles returns all 4 authoritative profiles");
    check(engineProfileName(EngineProfileId::RetailJk) == "retail-jk", "retail-jk canonical name");
    check(engineProfileName(EngineProfileId::RetailMots) == "retail-mots", "retail-mots canonical name");
    check(engineProfileName(EngineProfileId::OpenJkdf2MotsFixes) == "openjkdf2-mots-fixes", "openjkdf2-mots-fixes canonical name");
    check(engineProfileName(EngineProfileId::JkWeb) == "jkweb", "jkweb canonical name");

    // Canonical names & aliases
    check(parseEngineProfileId("retail-jk") == EngineProfileId::RetailJk, "parse retail-jk");
    check(parseEngineProfileId("retail-mots") == EngineProfileId::RetailMots, "parse retail-mots");
    check(parseEngineProfileId("retail", sed::ProjectType::JKDF2) == EngineProfileId::RetailJk, "parse retail -> RetailJk");
    check(parseEngineProfileId("retail", sed::ProjectType::MOTS) == EngineProfileId::RetailMots, "parse retail -> RetailMots");
    check(parseEngineProfileId("openjkdf2-mots-fixes") == EngineProfileId::OpenJkdf2MotsFixes, "parse openjkdf2-mots-fixes");
    check(parseEngineProfileId(" OpenJedaii ") == EngineProfileId::OpenJkdf2MotsFixes,
        "parse the current desktop fork name, preserving the wire profile");
    check(engineProfileSpec(EngineProfileId::OpenJkdf2MotsFixes).displayName == std::string_view("OpenJedaii (Desktop)"),
        "desktop fork uses the current name in the editor");
    check(parseEngineProfileId("openjkdf2") == EngineProfileId::OpenJkdf2MotsFixes, "parse alias openjkdf2");
    check(parseEngineProfileId("MOTS-FIXES") == EngineProfileId::OpenJkdf2MotsFixes, "parse case-insensitive mots-fixes");
    check(parseEngineProfileId("  jkweb  ") == EngineProfileId::JkWeb, "parse trimmed jkweb");
    check(!parseEngineProfileId("invalid-engine").has_value(), "unknown engine profile returns nullopt");
    check(!parseEngineProfileId("").has_value(), "empty engine profile returns nullopt");

    // Shared universal hard caps across ALL 4 profiles
    for ( const auto& spec : allEngineProfiles() )
    {
        check(spec.maxVerticesPerSurface == 24u, "shared hard cap: 24 verts/surface");
        check(spec.maxModel3doVerticesPerMesh == 512u, "shared hard cap: 512 verts/3DO mesh");
        check(spec.maxModel3doTexVerticesPerMesh == 768u, "shared hard cap: 768 uvs/3DO mesh");
        check(spec.maxModel3doFacesPerMesh == 512u, "shared hard cap: 512 faces/3DO mesh");
        check(spec.maxModel3doGeosets == 4u, "shared hard cap: 4 geosets/3DO");
        check(spec.maxMatCels == 16u, "shared hard cap: 16 MAT cels");
        check(spec.maxResidentMatMips == 4u, "shared hard cap: 4 resident MAT mips");
        check(spec.maxKeyMarkers == 8u, "shared hard cap: 8 KEY markers");
        check(spec.maxPuppetNodes == 64u, "shared hard cap: 64 puppet nodes");
        check(spec.maxGobEntryPathLength == 127u, "shared hard cap: 127B GOB path");
    }

    const auto& rJk = engineProfileSpec(EngineProfileId::RetailJk);
    const auto& rMots = engineProfileSpec(EngineProfileId::RetailMots);
    const auto& mf = engineProfileSpec(EngineProfileId::OpenJkdf2MotsFixes);
    const auto& web = engineProfileSpec(EngineProfileId::JkWeb);

    // Retail ceilings
    check(rJk.maxWorldThings == 641u && rJk.maxWorldThingSlots == 639u, "retail JK thing caps");
    check(rJk.maxVisibleSectors == 128u && rJk.maxPass2Sectors == 160u && rJk.maxAlphaSurfaces == 32u, "retail JK vis caps");
    check(rJk.maxBatchTriangles == 1'024u && rJk.maxGpuTextureSlots == 512u && rJk.cameraZFar == 64.0 && rJk.maxPlayingSounds == 32u, "retail JK renderer/audio caps");
    check(!rJk.supportsJkdf2RgbLighting && !rJk.supportsLevelFogJson && !rJk.supportsJkgmPbr && !rJk.supportsOnlineCoop && rJk.supportsMusicPlayback, "retail JK flags");
    check(rMots.supportsMotsRgbAndArch && !rMots.supportsJkdf2RgbLighting && !rMots.supportsLevelFogJson, "retail MotS flags");

    // Modern ceilings (identical on MotS-Fixes and JKWeb)
    for ( const EngineProfileSpec* p : { &mf, &web } )
    {
        check(p->maxWorldThings == 32'000u, "modern 32,000 Things");
        check(p->maxVisibleSectors == 1'024u && p->maxPass2Sectors == 1'280u && p->maxAlphaSurfaces == 1'024u, "modern vis/pass2/alpha");
        check(p->maxBatchTriangles == 8'192u && p->maxFlushVertices == 8'192u, "modern 8,192 batch tris/verts per GL flush");
        check(p->maxGpuTextureSlots == 4'096u, "modern STD3D_MAX_TEXTURES = 4096");
        check(p->maxWorldResourceIds == 32'767u, "modern 32,767 world resource IDs");
        check(p->maxCogSymbols == 2'048u && p->maxCogLinks == 2'048u, "modern 2,048 COG symbols/links");
        check(p->cameraZFar == 128.0 && p->maxPlayingSounds == 256u, "modern ZFar 128.0 & 256 sounds");
        check(p->supportsJkdf2RgbLighting && p->supportsJkdf2ArchLighting, "modern JKDF2 RGB + ARCH");
    }

    // Exclusive feature flags
    check(mf.supportsLevelFogJson && mf.supportsJkgmPbr && mf.supportsOnlineCoop && mf.supportsMusicPlayback && !mf.hasWasmRamAndP2pCaps,
        "MotS-Fixes exclusive fog/PBR/co-op flags");
    check(!web.supportsLevelFogJson && !web.supportsJkgmPbr && !web.supportsOnlineCoop && !web.supportsMusicPlayback
            && web.hasWasmRamAndP2pCaps && web.expands16BitMatToRgba8OnUpload && web.maxEpisodes == 512u,
        "JKWeb exclusive WASM/P2P/RGBA8-expansion/no-music flags");
    check(web.maxMapBytes == 1024ull * 1024ull * 1024ull && web.maxIndexedDbBytes == 2048ull * 1024ull * 1024ull
            && web.maxModFiles == 50'000u && web.maxModDirectoryDepth == 8u,
        "JKWeb exact P2P/storage/file caps");
}

void testHeadroomCraftRenderSkyProfileWiring()
{
    using namespace sed::level;

    // 1. Headroom: 700 Things fails retail (639), passes modern (32,000)
    sed::Level bigThings = buildCorridorLevel(2);
    bigThings.things.resize(700u);
    bigThings.exportBufferExtras.things = 250u;
    for ( auto& th : bigThings.things )
    {
        th.templateName = "crate";
        th.sector = 0;
    }

    const auto retailHeadroom = auditRuntimeThingAndPoolHeadroom(bigThings);
    check(retailHeadroom.hasErrors() && retailHeadroom.hasFinding("placed_things_exceed_retail_639"),
        "default headroom stays retail-strict and errors at 700 Things");

    RuntimeHeadroomOptions modernHrOpts{};
    modernHrOpts.engineProfile = EngineProfileId::JkWeb;
    const auto jkwebHeadroom = auditRuntimeThingAndPoolHeadroom(bigThings, nullptr, modernHrOpts);
    check(!jkwebHeadroom.hasErrors() && jkwebHeadroom.effectiveDynamicHeadroom == 250u
            && jkwebHeadroom.profileThingSlotLimit == 32'000u,
        "jkweb headroom accepts 700 Things with 250 dynamic headroom");

    // Exceeding 32,000 Things still errors on modern profiles!
    sed::Level over32k = buildCorridorLevel(1);
    over32k.things.resize(32'001u);
    const auto over32kReport = auditRuntimeThingAndPoolHeadroom(over32k, nullptr, modernHrOpts);
    check(over32kReport.hasErrors() && over32kReport.hasFinding("placed_things_exceed_profile_limit"),
        "jkweb headroom errors when Things exceed 32,000");

    // 2. RenderBudget: OpenJKDF2-MotS-Fixes capacity + per-frame triangle & unique-MAT counters
    check(kOpenJkdf2MotsFixesFrameCapacity.visibleSectors == 1024u
            && kOpenJkdf2MotsFixesFrameCapacity.alphaSurfaces == 1024u
            && kOpenJkdf2MotsFixesFrameCapacity.batchTriangles == 8192u,
        "kOpenJkdf2MotsFixesFrameCapacity matches 1024/1024/8192");
    check(renderFrameCapacityForProfile(EngineProfileId::RetailJk).visibleSectors == 128u
            && renderFrameCapacityForProfile(EngineProfileId::JkWeb).batchTriangles == 8192u,
        "renderFrameCapacityForProfile maps retail and modern profiles");

    sed::Level corr = buildCorridorLevel(4);
    corr.sectors[0].surfaces[0].material = "floor_a.mat";
    corr.sectors[1].surfaces[0].material = "floor_b.mat";
    const auto frame = traceRenderFrame(corr, 0, sed::TVector::Create(0.5, 0.5, 0.5), 0.0, 0.0);
    check(frame.complete && frame.sectors.size() == 4u && frame.worldTriangles >= 36u && frame.uniqueMaterials >= 3u,
        "traceRenderFrame counts worldTriangles and uniqueMaterials accurately");

    // 3. CraftAudit: 25-corner polygon stays Error under modern profile, while >4 disk mips softens & >256px multi-mip warns
    sed::Level craftLvl = buildCorridorLevel(2);
    // Add a 25-vertex surface
    sed::Sector& s0 = craftLvl.sectors[0];
    sed::Surface poly25 = s0.surfaces[0];
    poly25.vertices.resize(25u, 0);
    s0.surfaces.push_back(poly25);
    s0.surfaces[1].material = "hi_multi.mat";

    const std::string hiMultiMat = makeSyntheticMatBinary(512, 512, 1, 5, 16);
    sed::assets::ResourceLocator loc;
    loc.mountGob(gobFromPairs({ { "mat/hi_multi.mat", hiMultiMat } }));

    CraftAuditOptions retailCraftOpts{};
    retailCraftOpts.resources = &loc;
    const auto craftRetail = levelRunCraftAudit(craftLvl, retailCraftOpts);
    bool retailHas24Err = false;
    bool retailHasMipErr = false;
    for ( const auto& f : craftRetail.findings )
    {
        if ( f.code == "geometry-over-24-corners" && f.severity == CraftFindingSeverity::Error ) retailHas24Err = true;
        if ( f.code == "mat-over-retail-mip-limit" && f.severity == CraftFindingSeverity::Error ) retailHasMipErr = true;
    }
    check(retailHas24Err && retailHasMipErr, "retail craft-audit errors on >24 corners and >4 disk mips");

    CraftAuditOptions modernCraftOpts{};
    modernCraftOpts.resources = &loc;
    modernCraftOpts.engineProfile = EngineProfileId::OpenJkdf2MotsFixes;
    const auto craftModern = levelRunCraftAudit(craftLvl, modernCraftOpts);
    bool modernHas24Err = false;
    bool modernHasOversizedMipWarn = false;
    bool modernHasRetailMipErr = false;
    for ( const auto& f : craftModern.findings )
    {
        if ( f.code == "geometry-over-24-corners" && f.severity == CraftFindingSeverity::Error ) modernHas24Err = true;
        if ( f.code == "oversized-mat-extra-mips" ) modernHasOversizedMipWarn = true;
        if ( f.code == "mat-over-retail-mip-limit" && f.severity == CraftFindingSeverity::Error ) modernHasRetailMipErr = true;
    }
    check(modernHas24Err && !modernHasRetailMipErr && modernHasOversizedMipWarn,
        "modern craft-audit keeps 24-corner hard cap Error, avoids retail 4-mip crash Error, and flags >256px multi-mip");

    // 4. Sky validation: 512x512 1-mip sky is allowed on modern profiles, 512x512 2-mip warns!
    sed::Level skyLvl = buildCorridorLevel(1);
    skyLvl.header.horizonSky.distance = 100.0;
    skyLvl.header.horizonSky.pixelsPerRev = 512.0;
    skyLvl.sectors[0].surfaces[0].surfaceFlags = sed::SF_SkyHorizon;
    skyLvl.sectors[0].surfaces[0].material = "sky512_1mip.mat";

    sed::assets::ResourceLocator skyLoc;
    skyLoc.mountGob(gobFromPairs({
        { "mat/sky512_1mip.mat", makeSyntheticMatBinary(512, 512, 1, 1, 16) },
        { "mat/sky512_2mip.mat", makeSyntheticMatBinary(512, 512, 1, 2, 16) },
    }));

    const auto skyRetail = levelValidateSkyConfiguration(skyLvl, &skyLoc);
    check(std::any_of(skyRetail.begin(), skyRetail.end(),
              [](const auto& i) { return i.code == "horizon_sky_width_stretch_hazard"; }),
        "retail sky validator warns on 512px horizon sky");

    const auto skyModernOk = levelValidateSkyConfiguration(skyLvl, &skyLoc, EngineProfileId::OpenJkdf2MotsFixes);
    check(std::none_of(skyModernOk.begin(), skyModernOk.end(),
              [](const auto& i) { return i.code == "horizon_sky_width_stretch_hazard"; }),
        "modern sky validator permits 512px 1-mip horizon sky");

    skyLvl.sectors[0].surfaces[0].material = "sky512_2mip.mat";
    const auto skyModernMipWarn = levelValidateSkyConfiguration(skyLvl, &skyLoc, EngineProfileId::JkWeb);
    check(std::any_of(skyModernMipWarn.begin(), skyModernMipWarn.end(),
              [](const auto& i) { return i.code == "horizon_sky_oversized_extra_mips"; }),
        "modern sky validator warns when >256px horizon sky has >1 mip");
}

void testTextureSlot4096AndVramAndHeatmap()
{
    using namespace sed::level;

    // Build a level referencing world MATs, a 3DO MAT, and a sprite MAT whose exact resident slot count
    // hits 4,096 first, then 4,097 (triggering STD3D_MAX_TEXTURES overflow Error!).
    // 64 MATs x (16 cels x min(4, 5 mips) = 64 slots) = 4,096 slots exact!
    sed::Level lvl = buildCorridorLevel(6);
    lvl.materials.clear();
    std::vector<std::pair<std::string, std::string>> gobEntries;
    const std::string mat64Slots = makeSyntheticMatBinary(16, 16, 16, 5, 16); // 16 cels * min(4,5) = 64 slots
    for ( int i = 0; i < 62; ++i )
    {
        const std::string name = "w" + std::to_string(i) + ".mat";
        lvl.materials.push_back(name);
        gobEntries.emplace_back("mat/" + name, mat64Slots);
    }
    // 63rd MAT via 3DO model (64 slots)
    const std::string modelText =
        "SECTION: HEADER\n3DO 2.1\n"
        "SECTION: MODELRESOURCE\nMATERIALS 1\n0: prop64.mat\n"
        "SECTION: GEOMETRYDEF\nRADIUS 1.0\nINSERT OFFSET 0.0 0.0 0.0\nGEOSETS 1\nGEOSET 0\nMESHES 1\nMESH 0\n"
        "NAME m\nRADIUS 1.0\nGEOMETRYMODE 4\nLIGHTINGMODE 3\nTEXTUREMODE 3\n"
        "VERTICES 3\n0: 0 0 0 0\n1: 1 0 0 0\n2: 0 1 0 0\n"
        "TEXTURE VERTICES 1\n0: 0 0\n"
        "VERTEX NORMALS\n0: 0 0 1\n1: 0 0 1\n2: 0 0 1\n"
        "FACES 1\n0: 0 0x0 4 3 3 0 3 0, 0 1, 0 2, 0\n"
        "FACE NORMALS\n0: 0 0 1\n"
        "SECTION: HIERARCHYDEF\nHIERARCHY NODES 1\n0: 0x0 0x1 0 -1 -1 -1 0 0 0 0 0 0 0 0 0 0 m\n";
    sed::ThingTemplate propTpl{};
    propTpl.name = "prop_item";
    propTpl.parent = "none";
    sed::TplValue propModelVal{};
    propModelVal.name = "model3d";
    propModelVal.stringValue = "prop.3do";
    propTpl.values.push_back(propModelVal);
    lvl.templates.push_back(propTpl);
    gobEntries.emplace_back("3do/prop.3do", modelText);
    gobEntries.emplace_back("mat/prop64.mat", mat64Slots);

    // 64th MAT via SPR sprite (64 slots)
    sed::ThingTemplate fxTpl{};
    fxTpl.name = "fx_item";
    fxTpl.parent = "none";
    sed::TplValue fxSprVal{};
    fxSprVal.name = "sprite";
    fxSprVal.stringValue = "fx.spr";
    fxTpl.values.push_back(fxSprVal);
    lvl.templates.push_back(fxTpl);
    gobEntries.emplace_back("misc/spr/fx.spr", "fx64.mat 0 1.0 1.0 4 3 3 0.0 0 0 0\n");
    gobEntries.emplace_back("mat/fx64.mat", mat64Slots);

    sed::assets::ResourceLocator locExact;
    locExact.mountGob(gobFromPairs(gobEntries));

    EngineBudgetAuditOptions opts{};
    opts.profile = EngineProfileId::JkWeb;
    opts.resources = &locExact;
    opts.renderHeatmap = true;
    opts.heatmapWidth = 256;
    opts.heatmapHeight = 256;

    const auto exactReport = auditEngineBudget(lvl, opts);
    check(exactReport.totalGpuTextureSlots == 4'096u,
        "exact STD3D_MAX_TEXTURES slot sum across world+3DO+sprite = 4096 (got "
        + std::to_string(exactReport.totalGpuTextureSlots) + ")");
    check(!exactReport.hasFinding("gpu_texture_slots_exceed_cap"),
        "4096 slots does not exceed 4096 cap (boundary exact)");
    check(exactReport.hasFinding("gpu_texture_slots_near_cap"),
        "4096/4096 triggers near-cap warning");

    // Verify RDMATERIAL_MAX_TEXINFOS = 16 hard-cap error and shared texIdx deduplication (rdMaterial.c parity)
    {
        sed::Level capLvl = buildCorridorLevel(1);
        capLvl.materials = { "over16.mat", "shared_tex.mat" };
        // 17-cel MAT
        const std::string over16Mat = makeSyntheticMatBinary(16, 16, 17, 1, 16);
        // 4-cel MAT whose 4 cels all alias texIdx=0 (1 texture data with 2 mips -> 2 slots, not 8)
        std::string sharedTexMat;
        auto pushI32 = [&](std::int32_t v)
        {
            const char* p = reinterpret_cast<const char*>(&v);
            sharedTexMat.append(p, 4u);
        };
        sharedTexMat.append("MAT ", 4u);
        pushI32(0x32);
        pushI32(2);
        pushI32(4); // 4 cels
        pushI32(1); // 1 shared rdTexture
        pushI32(0);
        pushI32(16);
        for ( int i = 0; i < 12; ++i )
        {
            pushI32(0);
        }
        for ( int c = 0; c < 4; ++c )
        {
            for ( int k = 0; k < 9; ++k )
            {
                pushI32(0);
            }
            pushI32(0); // all 4 cels point to texIdx 0
        }
        pushI32(16);
        pushI32(16);
        pushI32(0);
        pushI32(0);
        pushI32(0);
        pushI32(2); // 2 mips: 16x16 + 8x8
        sharedTexMat.append(static_cast<std::size_t>((16 * 16 + 8 * 8) * 2), '\0');

        sed::assets::ResourceLocator capLoc;
        capLoc.mountGob(gobFromPairs({
            { "mat/over16.mat", over16Mat },
            { "mat/shared_tex.mat", sharedTexMat },
        }));
        EngineBudgetAuditOptions capOpts{};
        capOpts.profile = EngineProfileId::OpenJkdf2MotsFixes;
        capOpts.resources = &capLoc;
        const auto capRep = auditEngineBudget(capLvl, capOpts);
        check(capRep.hasFinding("mat_cels_over_hard_cap") && capRep.hasErrors(),
            "17-cel MAT triggers mat_cels_over_hard_cap Error on modern profiles");
        // over16.mat contributes 16 resident slots (capped at 16 cels * 1 mip) + shared_tex.mat contributes 2 slots = 18
        check(capRep.totalGpuTextureSlots == 18u,
            "shared texIdx cels are deduplicated and >16 cels are capped at 16 resident cels (got "
            + std::to_string(capRep.totalGpuTextureSlots) + ")");
    }

    // Verify JKWeb 2x 16-bit -> RGBA8 VRAM expansion vs OpenJKDF2-MotS-Fixes
    EngineBudgetAuditOptions mfOpts = opts;
    mfOpts.profile = EngineProfileId::OpenJkdf2MotsFixes;
    mfOpts.renderHeatmap = false;
    const auto mfReport = auditEngineBudget(lvl, mfOpts);
    check(exactReport.estimatedTextureVramBytes == mfReport.estimatedTextureVramBytes * 2u,
        "JKWeb 16-bit texture VRAM is exact 2x expansion (GL_RGBA8) vs desktop 16-bit");
    check(exactReport.estimatedSha256DoubleBufferBytes == exactReport.totalResolvedAssetDiskBytes * 2u,
        "JKWeb WASM RAM accounts for double-buffered SHA-256 verification");

    // Verify deterministic 2D heatmap PNG output
    check(exactReport.heatmapImage.width == 256 && exactReport.heatmapImage.height == 256
            && !exactReport.heatmapPng.empty(),
        "heatmap PNG generated at requested dimensions");
    const auto decoded = sed::assets::decodePng(
        std::as_bytes(std::span(exactReport.heatmapPng.data(), exactReport.heatmapPng.size())));
    check(decoded.width == 256 && decoded.height == 256 && decoded.rgba == exactReport.heatmapImage.rgba,
        "heatmap PNG decodes cleanly back to exact RGBA8 buffer");
    const auto exactReport2 = auditEngineBudget(lvl, opts);
    check(exactReport.heatmapPng == exactReport2.heatmapPng,
        "heatmap PNG is byte-for-byte deterministic across runs");

    // Now add 1 more 1-cel 1-mip MAT (512x512, 2 mips -> 2 slots => 4098 > 4096 + oversized multi-mip hazard!)
    lvl.materials.push_back("overflow_big.mat");
    gobEntries.emplace_back("mat/overflow_big.mat", makeSyntheticMatBinary(512, 512, 1, 2, 16));
    sed::assets::ResourceLocator locOver;
    locOver.mountGob(gobFromPairs(gobEntries));
    opts.resources = &locOver;
    opts.renderHeatmap = false;

    const auto overReport = auditEngineBudget(lvl, opts);
    check(overReport.totalGpuTextureSlots == 4'098u, "overflow slot count = 4098");
    check(overReport.hasErrors() && overReport.hasFinding("gpu_texture_slots_exceed_cap"),
        "4098 > 4096 triggers STD3D_MAX_TEXTURES overflow Error");
    check(overReport.oversizedMultiMipMaterials == 1u && overReport.hasFinding("oversized_mat_extra_mips"),
        "512x512 MAT with 2 mips triggers oversized_mat_extra_mips warning");

    // Also verify real buildRgb565Mat and buildIndexedMat payloads decode identically
    sed::Level realMatLvl = buildCorridorLevel(2);
    realMatLvl.materials = { "real16.mat", "real8.mat" };
    realMatLvl.sectors[0].surfaces[0].material = "real16.mat";
    realMatLvl.sectors[1].surfaces[0].material = "real8.mat";
    sed::assets::ResourceLocator locReal;
    locReal.mountGob(gobFromPairs({
        { "mat/real16.mat", makeRgb565MatBytes(64, 64, 2, 4) },  // 2 * 4 = 8 slots
        { "mat/real8.mat", makeIndexed8MatBytes(32, 32, 1, 3) }, // 1 * 3 = 3 slots
    }));
    EngineBudgetAuditOptions realOpts{};
    realOpts.profile = EngineProfileId::JkWeb;
    realOpts.resources = &locReal;
    realOpts.renderHeatmap = false;
    const auto realReport = auditEngineBudget(realMatLvl, realOpts);
    check(realReport.resolvedMaterials == 2u && realReport.totalGpuTextureSlots == 11u,
        "real MAT writer payloads yield exact 8 + 3 = 11 GPU slots");
}

void testStrictWeakOrderingComparators()
{
    using namespace sed::level;

    // Exercise closely spaced heatScore values (1e-10, 6e-10, 1e-7, 1e-6 steps) plus non-finite edge values
    // to prove full strict-weak-ordering axioms (irreflexivity, asymmetry, transitivity, transitivity of equivalence).
    std::vector<FramePressureSample> samples;
    const std::vector<double> heats = {
        0.5000000000,
        0.5000000001,
        0.5000000006,
        0.5000000012,
        0.5000004999,
        0.5000005001,
        0.5000010000,
        0.5000020000,
        0.0,
        -1.0,
        std::numeric_limits<double>::quiet_NaN(),
        std::numeric_limits<double>::infinity(),
        -std::numeric_limits<double>::infinity(),
    };
    for ( std::size_t i = 0; i < heats.size(); ++i )
    {
        FramePressureSample s{};
        s.sector = static_cast<std::int32_t>(i + 1u);
        s.visibleSectors = (i % 3u) + 1u;
        s.worldTriangles = (i % 2u) * 100u;
        s.heatScore = heats[i];
        samples.push_back(s);
    }

    auto verifyAxioms = [&](const auto& cmp, const std::size_t n, const char* label)
    {
        bool ok = true;
        for ( std::size_t i = 0; i < n && ok; ++i )
        {
            if ( cmp(i, i) )
            {
                ok = false;
            }
            for ( std::size_t j = 0; j < n && ok; ++j )
            {
                const bool ij = cmp(i, j);
                const bool ji = cmp(j, i);
                if ( ij && ji )
                {
                    ok = false;
                }
                for ( std::size_t k = 0; k < n && ok; ++k )
                {
                    const bool jk = cmp(j, k);
                    const bool kj = cmp(k, j);
                    const bool ik = cmp(i, k);
                    const bool ki = cmp(k, i);
                    if ( ij && jk && !ik )
                    {
                        ok = false;
                    }
                    if ( !ij && !ji && !jk && !kj && (ik || ki) )
                    {
                        ok = false;
                    }
                }
            }
        }
        check(ok, std::string(label) + " satisfies all strict-weak-ordering axioms");
    };

    verifyAxioms(
        [&](const std::size_t a, const std::size_t b)
        {
            return framePressureSampleSortsBefore(samples[a], samples[b]);
        },
        samples.size(),
        "framePressureSampleSortsBefore");

    verifyAxioms(
        [&](const std::size_t a, const std::size_t b)
        {
            const std::int64_t ka = quantizeBudgetHeatScore(heats[a]);
            const std::int64_t kb = quantizeBudgetHeatScore(heats[b]);
            if ( ka != kb )
            {
                return ka < kb;
            }
            return a < b;
        },
        heats.size(),
        "heatmap sector draw-order comparator");

    std::sort(samples.begin(), samples.end(), framePressureSampleSortsBefore);
    check(std::is_sorted(samples.begin(), samples.end(), framePressureSampleSortsBefore),
        "std::sort with framePressureSampleSortsBefore produces valid sorted sequence");
}

} // namespace

int main()
{
    testProfileTableAndAliases();
    testHeadroomCraftRenderSkyProfileWiring();
    testTextureSlot4096AndVramAndHeatmap();
    testStrictWeakOrderingComparators();

    if ( gFailures != 0 )
    {
        std::cerr << gFailures << " engine profile/budget test(s) FAILED\n";
        return 1;
    }
    std::cout << "engine profile & budget tests passed\n";
    return 0;
}
