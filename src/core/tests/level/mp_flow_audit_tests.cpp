#include "sed/level/mp_flow_audit.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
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

std::int32_t addBoxSector(
    sed::Level& level,
    const double x0,
    const double y0,
    const double z0,
    const double x1,
    const double y1,
    const double z1)
{
    const std::int32_t secIdx = static_cast<std::int32_t>(level.sectors.size());
    sed::Sector& sec = level.newSector();
    sec.num = secIdx;
    sec.ambient = sed::ColorF{ 0.5f, 0.5f, 0.5f, 1.0f };
    sec.vertices = {
        { x0, y0, z0, 0 },
        { x1, y0, z0, 0 },
        { x1, y1, z0, 0 },
        { x0, y1, z0, 0 },
        { x0, y0, z1, 0 },
        { x1, y0, z1, 0 },
        { x1, y1, z1, 0 },
        { x0, y1, z1, 0 },
    };

    struct FaceDef
    {
        std::array<std::int32_t, 4> verts;
        sed::TVector inwardNormal;
        std::int32_t flags;
    };

    const std::array<FaceDef, 6> faces{ {
        { { 0, 1, 2, 3 }, {  0.0,  0.0,  1.0 }, sed::SF_Floor | sed::SF_Collision }, // 0 bottom
        { { 4, 7, 6, 5 }, {  0.0,  0.0, -1.0 }, sed::SF_Collision },                 // 1 top
        { { 0, 4, 5, 1 }, {  0.0,  1.0,  0.0 }, sed::SF_Collision },                 // 2 south (-Y)
        { { 2, 6, 7, 3 }, {  0.0, -1.0,  0.0 }, sed::SF_Collision },                 // 3 north (+Y)
        { { 0, 3, 7, 4 }, {  1.0,  0.0,  0.0 }, sed::SF_Collision },                 // 4 west (-X)
        { { 1, 5, 6, 2 }, { -1.0,  0.0,  0.0 }, sed::SF_Collision },                 // 5 east (+X)
    } };

    for ( std::size_t i = 0; i < faces.size(); ++i )
    {
        sed::Surface surf{};
        surf.num = static_cast<std::int32_t>(i);
        surf.geo = 4;
        surf.light = 3;
        surf.tex = 1;
        surf.surfaceFlags = faces[i].flags;
        surf.material = "dflt.mat";
        surf.normal = faces[i].inwardNormal;
        surf.vertices.assign(faces[i].verts.begin(), faces[i].verts.end());
        surf.texVertices = { { 0.0f, 0.0f }, { 1.0f, 0.0f }, { 1.0f, 1.0f }, { 0.0f, 1.0f } };
        sec.addSurface(std::move(surf));
    }
    return secIdx;
}

void adjoinSurfaces(
    sed::Level& level,
    const std::int32_t secA,
    const std::int32_t surfA,
    const std::int32_t secB,
    const std::int32_t surfB)
{
    auto& a = level.sectors[static_cast<std::size_t>(secA)].surfaces[static_cast<std::size_t>(surfA)];
    auto& b = level.sectors[static_cast<std::size_t>(secB)].surfaces[static_cast<std::size_t>(surfB)];
    a.adjoin = sed::SurfaceRef{ secB, surfB };
    b.adjoin = sed::SurfaceRef{ secA, surfA };
    a.adjoinFlags = sed::SAF_Visible | sed::SAF_Move | sed::SAF_AllowSoundPass;
    b.adjoinFlags = sed::SAF_Visible | sed::SAF_Move | sed::SAF_AllowSoundPass;
    a.geo = 0;
    b.geo = 0;
    a.surfaceFlags &= ~sed::SF_Collision;
    b.surfaceFlags &= ~sed::SF_Collision;
}

sed::Thing& addThing(
    sed::Level& level,
    const std::string& tpl,
    const std::int32_t sector,
    const double x,
    const double y,
    const double z)
{
    sed::Thing& t = level.newThing();
    t.num = static_cast<std::int32_t>(level.things.size() - 1);
    t.templateName = tpl;
    t.name = tpl;
    t.sector = sector;
    t.x = x;
    t.y = y;
    t.z = z;
    return t;
}

bool hasIssueCode(const sed::level::MpFlowAuditReport& report, const std::string& code)
{
    return std::any_of(report.issues.begin(), report.issues.end(),
        [&](const sed::level::MpFlowIssue& issue) { return issue.code == code; });
}

void testSpawnLosMatrixAndRingClustering()
{
    // L-shaped 3-sector corridor + 1 isolated room:
    // s0 [0..2, 0..2] --east/west--> s1 [2..4, 0..2] --north/south--> s2 [2..4, 2..4]
    // s3 [10..12, 0..2] (disconnected isolated sector!)
    // Spawn 0 in s0 (1,1) and Spawn 1 in s1 (3,1) have DIRECT spawn-kill LOS across portal s0<->s1!
    // Spawn 2 in s2 (3,3) is hidden around the corner from Spawn 0, but sees Spawn 1!
    // Spawn 3 in s3 (11,1) is isolated.
    sed::Level level{};
    level.kind = sed::ProjectType::JKDF2;
    const auto s0 = addBoxSector(level, 0.0, 0.0, 0.0, 2.0, 2.0, 2.0);
    const auto s1 = addBoxSector(level, 2.0, 0.0, 0.0, 4.0, 2.0, 2.0);
    const auto s2 = addBoxSector(level, 2.0, 2.0, 0.0, 4.0, 4.0, 2.0);
    const auto s3 = addBoxSector(level, 10.0, 0.0, 0.0, 12.0, 2.0, 2.0);
    adjoinSurfaces(level, s0, 5, s1, 4);
    adjoinSurfaces(level, s1, 3, s2, 2);

    addThing(level, "walkplayer", s0, 1.0, 1.0, 0.12);
    addThing(level, "walkplayer", s1, 3.0, 1.0, 0.12);
    addThing(level, "walkplayer", s2, 3.0, 3.0, 0.12);
    addThing(level, "walkplayer", s3, 11.0, 1.0, 0.12);

    const auto report = sed::level::auditMpFlow(level);
    check(report.distinctSpawnCount == 4 && report.ringClusteringRisk,
        "<8 distinct spawns triggers JKWeb 16-32p ring clustering warning");
    check(hasIssueCode(report, "mpLowSpawnCount"), "mpLowSpawnCount emitted");
    check(report.losMatrix.size() == 16 && report.portalHopMatrix.size() == 16,
        "4x4 LOS and portal-hop matrices populated");
    if ( report.losMatrix.size() != 16 || report.portalHopMatrix.size() != 16 )
    {
        return;
    }

    // Verify exact N x N LOS cells: (0,1) clear, (1,2) clear, (0,2) occluded by corner wall, (0,3) occluded.
    check(report.losMatrix[0 * 4 + 1].clearLos && report.losMatrix[1 * 4 + 0].clearLos,
        "Spawn 0 <-> Spawn 1 direct spawn-kill sightline detected");
    check(report.losMatrix[1 * 4 + 2].clearLos && report.losMatrix[2 * 4 + 1].clearLos,
        "Spawn 1 <-> Spawn 2 direct spawn-kill sightline detected");
    check(!report.losMatrix[0 * 4 + 2].clearLos,
        "Spawn 0 <-> Spawn 2 blocked around L-corridor corner");
    check(!report.losMatrix[0 * 4 + 3].clearLos,
        "Spawn 0 <-> isolated Spawn 3 blocked");
    check(report.spawnKillSightlines.size() == 2,
        "exactly 2 unordered direct spawn-kill sightlines reported");

    // Verify portal-hop connectivity matrix
    check(report.portalHopMatrix[0 * 4 + 1] == 1 && report.portalHopMatrix[0 * 4 + 2] == 2
            && report.portalHopMatrix[0 * 4 + 3] == -1,
        "portal-hop distances exact (1, 2, -1)");
    check(report.connectedComponentCount == 2 && !report.isolatedSpawns.empty(),
        "isolated spawn component detected");
    check(!report.deadEndSpawns.empty(), "dead-end spawn sectors detected");
}

void testPickupReachabilityParityAndCtfSymmetry()
{
    // Asymmetric CTF map: Red base (s0) -> Mid (s1) -> Hall (s2) -> Hall (s3) -> Blue base (s4)
    // Red flag is in s1 (1 hop from Red, 3 hops from Blue); Blue flag is in s4 (4 hops from Red, 0 hops from Blue).
    // Also place unreachable weapon in isolated sector s5.
    sed::Level level{};
    level.kind = sed::ProjectType::JKDF2;
    const auto s0 = addBoxSector(level, 0.0, 0.0, 0.0, 2.0, 2.0, 2.0);
    const auto s1 = addBoxSector(level, 2.0, 0.0, 0.0, 4.0, 2.0, 2.0);
    const auto s2 = addBoxSector(level, 4.0, 0.0, 0.0, 6.0, 2.0, 2.0);
    const auto s3 = addBoxSector(level, 6.0, 0.0, 0.0, 8.0, 2.0, 2.0);
    const auto s4 = addBoxSector(level, 8.0, 0.0, 0.0, 10.0, 2.0, 2.0);
    const auto s5 = addBoxSector(level, 20.0, 0.0, 0.0, 22.0, 2.0, 2.0); // isolated

    adjoinSurfaces(level, s0, 5, s1, 4);
    adjoinSurfaces(level, s1, 5, s2, 4);
    adjoinSurfaces(level, s2, 5, s3, 4);
    adjoinSurfaces(level, s3, 5, s4, 4);

    addThing(level, "walkplayer_red", s0, 1.0, 1.0, 0.12);
    addThing(level, "walkplayer_blue", s4, 9.0, 1.0, 0.12);
    addThing(level, "redflag", s0, 0.5, 1.0, 0.12);
    addThing(level, "blueflag", s3, 7.0, 1.0, 0.12); // asymmetric: Red->Blue=3 hops, Blue->Red=4 hops? Let's make it clearly asymmetric: blueflag in s1 (Red->Blue=1 hop, Blue->Red=4 hops!)
    level.things.back().sector = s1;
    level.things.back().x = 3.0;

    // Pickups: strifle & healthpack right next to Red spawn, nothing near Blue; unreachable railgun in s5.
    addThing(level, "strifle", s0, 1.5, 1.0, 0.12);
    addThing(level, "healthpack", s0, 1.2, 1.5, 0.12);
    addThing(level, "shieldrecharge", s0, 1.2, 0.5, 0.12);
    addThing(level, "railgun", s5, 21.0, 1.0, 0.12);

    sed::assets::EpisodeFile spEp{};
    spEp.name = "SP Episode";
    spEp.type = 1; // Invalid HOST_TYPES for JKWeb MP!
    sed::assets::EpisodeSequence seq{};
    seq.fileName = "arena.jkl";
    spEp.sequences.push_back(seq);

    sed::assets::CogStringsFile strings{};
    // Intentionally omit arena.jkl level name!

    sed::level::MpFlowAuditOptions opts{};
    opts.episode = spEp;
    opts.cogStrings = strings;
    opts.maxCtfHopAsymmetry = 1;

    const auto report = sed::level::auditMpFlow(level, opts);
    check(report.unreachablePickups.size() == 1, "unreachable pickup in isolated sector flagged");
    check(hasIssueCode(report, "mpUnreachablePickup"), "mpUnreachablePickup emitted");
    check(std::any_of(report.pickupParity.begin(), report.pickupParity.end(),
              [](const sed::level::MpPickupParitySummary& p) { return p.imbalanced; }),
        "pickup spatial parity imbalance across spawns detected");
    check(report.ctf.detected && report.ctf.asymmetric && report.ctf.hopAsymmetry == 3,
        "CTF asymmetric route detected (Red->Blue 1 hop vs Blue->Red 4 hops -> delta 3)");
    check(hasIssueCode(report, "mpCtfRouteAsymmetry"), "mpCtfRouteAsymmetry emitted");
    check(report.episodeCheck.episodeChecked && !report.episodeCheck.hostTypeValid,
        "episode TYPE 1 rejected by JKWeb HOST_TYPES check");
    check(report.episodeCheck.cogStringsChecked && report.episodeCheck.missingLevelNameEntries == 1,
        "missing misc/cogstrings.uni level name entry flagged");
}

void testOpaqueAdjoinSymmetricCtfAndHealthy8SpawnArena()
{
    // Empty level with zero spawns must not crash and must emit mpNoSpawns
    sed::Level empty{};
    empty.kind = sed::ProjectType::JKDF2;
    const auto emptyRes = sed::level::auditMpFlow(empty);
    check(emptyRes.distinctSpawnCount == 0 && !emptyRes.ready && hasIssueCode(emptyRes, "mpNoSpawns"),
        "zero-spawn level emits mpNoSpawns error safely");

    // Opaque adjoin blocks spawn-kill LOS even between adjacent sectors
    sed::Level opaque{};
    opaque.kind = sed::ProjectType::JKDF2;
    const auto sa = addBoxSector(opaque, 0.0, 0.0, 0.0, 2.0, 2.0, 2.0);
    const auto sb = addBoxSector(opaque, 2.0, 0.0, 0.0, 4.0, 2.0, 2.0);
    adjoinSurfaces(opaque, sa, 5, sb, 4);
    opaque.sectors[0].surfaces[5].geo = 4; // opaque textured adjoin!
    opaque.sectors[1].surfaces[4].geo = 4;
    addThing(opaque, "walkplayer", sa, 1.0, 1.0, 0.12);
    addThing(opaque, "walkplayer", sb, 3.0, 1.0, 0.12);
    const auto opRes = sed::level::auditMpFlow(opaque);
    check(opRes.spawnKillSightlines.empty(), "opaque textured adjoin blocks direct spawn-kill LOS");

    // Symmetric CTF + 8 distinct spawns + valid MotS HOST_TYPES (0x10) + matching cogstrings.uni
    sed::Level sym{};
    sym.kind = sed::ProjectType::MOTS;
    const auto sRed = addBoxSector(sym, 0.0, 0.0, 0.0, 4.0, 4.0, 2.0);
    const auto sMid = addBoxSector(sym, 4.0, 0.0, 0.0, 8.0, 4.0, 2.0);
    const auto sBlue = addBoxSector(sym, 8.0, 0.0, 0.0, 12.0, 4.0, 2.0);
    adjoinSurfaces(sym, sRed, 5, sMid, 4);
    adjoinSurfaces(sym, sMid, 5, sBlue, 4);

    for ( int i = 0; i < 4; ++i )
    {
        addThing(sym, "walkplayer_red", sRed, 1.0, 0.5 + i * 0.9, 0.12);
        addThing(sym, "walkplayer_blue", sBlue, 11.0, 0.5 + i * 0.9, 0.12);
    }
    addThing(sym, "redflag", sRed, 0.5, 2.0, 0.12);
    addThing(sym, "blueflag", sBlue, 11.5, 2.0, 0.12);
    addThing(sym, "strifle", sRed, 2.0, 2.0, 0.12);
    addThing(sym, "strifle", sBlue, 10.0, 2.0, 0.12);

    sed::assets::EpisodeFile mpEp{};
    mpEp.type = 0x10; // MotS MP host type
    sed::assets::EpisodeSequence seq{};
    seq.levelNumber = 1;
    seq.fileName = "sym_ctf.jkl";
    mpEp.sequences.push_back(seq);
    sed::assets::CogStringsFile strings{};
    strings.set("sym_ctf.jkl", "Symmetric CTF Arena");

    sed::level::MpFlowAuditOptions opts{};
    opts.episode = mpEp;
    opts.cogStrings = strings;
    const auto symRes = sed::level::auditMpFlow(sym, opts);
    check(symRes.distinctSpawnCount == 8 && !symRes.ringClusteringRisk,
        "8 distinct spawns clears JKWeb ring clustering risk");
    check(symRes.ctf.detected && !symRes.ctf.asymmetric && symRes.ctf.hopAsymmetry == 0,
        "symmetric CTF arena reports 0 hop asymmetry");
    check(symRes.episodeCheck.hostTypeValid && symRes.episodeCheck.missingLevelNameEntries == 0 && symRes.ready,
        "valid MotS HOST_TYPES and cogstrings.uni entry pass cleanly");
}

void testRetailMpDisabledStartsIncludedAndNoMultiExcluded()
{
    // Retail JK/MotS MP arenas (e.g. m2.jkl) author secondary walkplayer starts
    // with thingflags=0x20080501 (which includes TF_DISABLED = 0x80000).
    // Only TF_NOMULTI (0x8000) excludes a Thing from multiplayer.
    sed::Level level{};
    level.kind = sed::ProjectType::JKDF2;
    const auto s0 = addBoxSector(level, 0.0, 0.0, 0.0, 6.0, 6.0, 2.0);

    addThing(level, "walkplayer", s0, 1.0, 1.0, 0.12); // Start 0 (no TF_DISABLED)
    for ( int i = 1; i < 8; ++i )
    {
        auto& sp = addThing(level, "walkplayer", s0, 1.0 + 0.6 * i, 4.5, 0.12);
        sp.values.push_back(sed::deserializeTplValue("thingflags", "0x20080501")); // retail MP start flags
    }
    auto& spOnly = addThing(level, "walkplayer", s0, 5.0, 1.0, 0.12);
    spOnly.values.push_back(sed::deserializeTplValue("thingflags", "0x8000")); // TF_NOMULTI -> excluded!

    auto& spPickup = addThing(level, "railgun", s0, 3.0, 3.0, 0.12);
    spPickup.values.push_back(sed::deserializeTplValue("thingflags", "0x8000")); // TF_NOMULTI -> excluded!
    addThing(level, "strifle", s0, 2.5, 2.5, 0.12);

    const auto report = sed::level::auditMpFlow(level);
    check(report.distinctSpawnCount == 8 && !report.ringClusteringRisk,
        "retail thingflags=0x20080501 MP starts are counted while TF_NOMULTI (0x8000) is excluded");
    check(report.pickups.size() == 1 && report.pickups[0].templateName == "strifle",
        "TF_NOMULTI pickup is excluded from MP pickup audit");
}

} // namespace

int main()
{
    testSpawnLosMatrixAndRingClustering();
    testPickupReachabilityParityAndCtfSymmetry();
    testOpaqueAdjoinSymmetricCtfAndHealthy8SpawnArena();
    testRetailMpDisabledStartsIncludedAndNoMultiExcluded();

    if ( g_failures != 0 )
    {
        std::cerr << g_failures << " mp_flow_audit test(s) failed\n";
        return 1;
    }
    std::cout << "mp_flow_audit tests passed\n";
    return 0;
}
