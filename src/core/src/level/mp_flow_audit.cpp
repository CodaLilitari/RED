#include "sed/level/mp_flow_audit.hpp"

#include "sed/level/geometry.hpp"
#include "sed/level/thing.hpp"
#include "sed/text.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <queue>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace sed::level
{
namespace
{

constexpr double kEps = 1e-4;

[[nodiscard]] bool isFiniteVec(const TVector& v) noexcept
{
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

[[nodiscard]] bool containsAsciiCI(const std::string_view haystack, const std::string_view needle) noexcept
{
    if ( needle.empty() ) return true;
    if ( haystack.size() < needle.size() ) return false;
    for ( std::size_t i = 0; i + needle.size() <= haystack.size(); ++i )
    {
        bool ok = true;
        for ( std::size_t j = 0; j < needle.size(); ++j )
        {
            if ( std::tolower(static_cast<unsigned char>(haystack[i + j]))
                != std::tolower(static_cast<unsigned char>(needle[j])) )
            {
                ok = false;
                break;
            }
        }
        if ( ok ) return true;
    }
    return false;
}

[[nodiscard]] std::string effectiveThingName(const Thing& thing)
{
    return thing.templateName.empty() ? thing.name : thing.templateName;
}

[[nodiscard]] std::string resolveThingType(
    const Level& level,
    const assets::Templates* templates,
    const Thing& thing)
{
    if ( const TplValue* typeVal = thingFindValue(level, templates, thing, "type") )
    {
        if ( !typeVal->stringValue.empty() )
        {
            return sed::text::lowerAscii(sed::text::trimView(typeVal->stringValue));
        }
    }
    const std::string lower = sed::text::lowerAscii(effectiveThingName(thing));
    if ( lower == "walkplayer" || sed::text::istartsWithAscii(lower, "walkplayer") )
    {
        return "player";
    }
    return {};
}

[[nodiscard]] bool isActiveSpawn(
    const Level& level,
    const assets::Templates* templates,
    const Thing& thing)
{
    // In sithThing_ReadStaticThingsListText + sithThing_AddSharedStarts, MP
    // strips only SITH_TF_NOMULTI (0x8000). Retail JK/MotS MP player starts
    // (1..N) routinely carry thingflags=0x20080501 (which includes
    // SITH_TF_DISABLED = 0x80000) so they stay dormant in SP while still
    // serving as active MP spawn slots.
    if ( (thingFlags(level, templates, thing) & TF_NOMULTI) != 0 )
    {
        return false;
    }
    const std::string type = resolveThingType(level, templates, thing);
    if ( type == "player" )
    {
        return true;
    }
    const std::string lower = sed::text::lowerAscii(effectiveThingName(thing));
    return lower == "walkplayer" || sed::text::istartsWithAscii(lower, "walkplayer");
}

[[nodiscard]] int classifyTeam(const Thing& thing)
{
    const std::string combined = sed::text::lowerAscii(thing.templateName + " " + thing.name);
    if ( containsAsciiCI(combined, "red") || containsAsciiCI(combined, "gold") || containsAsciiCI(combined, "team1") )
    {
        return 1;
    }
    if ( containsAsciiCI(combined, "blue") || containsAsciiCI(combined, "team2") )
    {
        return 2;
    }
    return 0;
}

[[nodiscard]] int classifyCtfFlagTeam(const Thing& thing)
{
    const std::string combined = sed::text::lowerAscii(thing.templateName + " " + thing.name);
    if ( !containsAsciiCI(combined, "flag") && !containsAsciiCI(combined, "ctf") )
    {
        return 0;
    }
    if ( containsAsciiCI(combined, "red") || containsAsciiCI(combined, "gold") || containsAsciiCI(combined, "team1") )
    {
        return 1;
    }
    if ( containsAsciiCI(combined, "blue") || containsAsciiCI(combined, "team2") )
    {
        return 2;
    }
    return 0;
}

[[nodiscard]] std::optional<MpPickupCategory> classifyPickup(
    const Level& level,
    const assets::Templates* templates,
    const Thing& thing)
{
    if ( isActiveSpawn(level, templates, thing) || classifyCtfFlagTeam(thing) != 0 )
    {
        return std::nullopt;
    }
    const std::string lower = sed::text::lowerAscii(effectiveThingName(thing));
    const std::string type = resolveThingType(level, templates, thing);

    for ( const char* kw : { "strifle", "crossbow", "repeater", "railgun", "conc", "bryar", "detonator",
              "seqchrg", "thermdet", "carbo", "flashbomb", "eweb", "bowcaster", "rifle", "gun", "weapon" } )
    {
        if ( containsAsciiCI(lower, kw) ) return MpPickupCategory::Weapon;
    }
    for ( const char* kw : { "health", "bacta", "medpack", "medkit" } )
    {
        if ( containsAsciiCI(lower, kw) ) return MpPickupCategory::Health;
    }
    for ( const char* kw : { "shield", "armor", "armour" } )
    {
        if ( containsAsciiCI(lower, kw) ) return MpPickupCategory::Shield;
    }
    for ( const char* kw : { "energycell", "powercell", "railcharge", "ammo", "battery", "pellet" } )
    {
        if ( containsAsciiCI(lower, kw) ) return MpPickupCategory::Ammo;
    }
    for ( const char* kw : { "revive", "surge", "invis", "super", "powerup", "mana", "force", "backpack" } )
    {
        if ( containsAsciiCI(lower, kw) ) return MpPickupCategory::Powerup;
    }
    if ( type == "item" )
    {
        return MpPickupCategory::Powerup;
    }
    return std::nullopt;
}

[[nodiscard]] TVector sectorVertexVec(const Sector& sector, const std::int32_t vIdx) noexcept
{
    if ( vIdx < 0 || static_cast<std::size_t>(vIdx) >= sector.vertices.size() )
    {
        return TVector::zero;
    }
    const Vertex& v = sector.vertices[static_cast<std::size_t>(vIdx)];
    return TVector{ v.x, v.y, v.z };
}

[[nodiscard]] TVector effectiveInwardNormal(const Sector& sector, const Surface& surf) noexcept
{
    if ( surf.normal.LengthSqr() > 1e-12 && isFiniteVec(surf.normal) )
    {
        return surf.normal.Normalized();
    }
    if ( surf.vertices.size() < 3 )
    {
        return TVector::zero;
    }
    TVector n = surfaceCalcNormalNewell(sector, surf);
    if ( n.LengthSqr() <= 1e-12 )
    {
        return TVector::zero;
    }
    n = n.Normalized();
    const TVector v0 = sectorVertexVec(sector, surf.vertices[0]);
    const TVector center = sectorCalcCenter(sector);
    if ( n.Dot(center - v0) < 0.0 )
    {
        n = -n;
    }
    return n;
}

[[nodiscard]] bool pointInTriangle3D(
    const TVector& p,
    const TVector& a,
    const TVector& b,
    const TVector& c,
    const double tol = 2e-4) noexcept
{
    const TVector v0 = c - a;
    const TVector v1 = b - a;
    const TVector v2 = p - a;
    const double dot00 = v0.Dot(v0);
    const double dot01 = v0.Dot(v1);
    const double dot02 = v0.Dot(v2);
    const double dot11 = v1.Dot(v1);
    const double dot12 = v1.Dot(v2);
    const double denom = dot00 * dot11 - dot01 * dot01;
    if ( std::abs(denom) <= 1e-14 ) return false;
    const double invDenom = 1.0 / denom;
    const double u = (dot11 * dot02 - dot01 * dot12) * invDenom;
    const double v = (dot00 * dot12 - dot01 * dot02) * invDenom;
    return (u >= -tol) && (v >= -tol) && (u + v <= 1.0 + 2.0 * tol);
}

[[nodiscard]] bool pointInSurfacePolygon3D(
    const Sector& sector,
    const Surface& surf,
    const TVector& p,
    const double tol = 3e-4) noexcept
{
    if ( surf.vertices.size() < 3 ) return false;
    const TVector a = sectorVertexVec(sector, surf.vertices[0]);
    for ( std::size_t i = 1; i + 1 < surf.vertices.size(); ++i )
    {
        const TVector b = sectorVertexVec(sector, surf.vertices[i]);
        const TVector c = sectorVertexVec(sector, surf.vertices[i + 1]);
        if ( pointInTriangle3D(p, a, b, c, tol) ) return true;
    }
    return false;
}

[[nodiscard]] bool sectorContainsPointRobust(const Sector& sector, const TVector& p) noexcept
{
    if ( sector.surfaces.empty() ) return false;
    for ( const Surface& surf : sector.surfaces )
    {
        if ( surf.vertices.size() < 3 ) continue;
        const TVector n = effectiveInwardNormal(sector, surf);
        if ( n.LengthSqr() <= 1e-12 ) continue;
        const TVector v0 = sectorVertexVec(sector, surf.vertices[0]);
        if ( n.Dot(p - v0) < -kEps ) return false;
    }
    return true;
}

[[nodiscard]] std::int32_t resolveThingSector(const Level& level, const Thing& thing) noexcept
{
    if ( thing.sector >= 0 && static_cast<std::size_t>(thing.sector) < level.sectors.size() )
    {
        return thing.sector;
    }
    const TVector p{ thing.x, thing.y, thing.z };
    for ( std::size_t i = 0; i < level.sectors.size(); ++i )
    {
        if ( sectorContainsPointRobust(level.sectors[i], p) )
        {
            return static_cast<std::int32_t>(i);
        }
    }
    return -1;
}

[[nodiscard]] bool isPortalLosTransparent(const Surface& surf) noexcept
{
    if ( !surf.adjoin.has_value() || surf.adjoin->sector < 0 )
    {
        return false;
    }
    if ( (surf.adjoinFlags & SAF_Visible) == 0 )
    {
        return false;
    }
    if ( surf.geo >= 3 && (surf.faceFlags & FF_Transluent) == 0u && !surf.material.empty() )
    {
        return false;
    }
    return true;
}

[[nodiscard]] bool isPortalPlayerPassable(const Surface& surf) noexcept
{
    if ( !surf.adjoin.has_value() || surf.adjoin->sector < 0 ) return false;
    if ( (surf.adjoinFlags & SAF_Move) == 0 ) return false;
    if ( (surf.adjoinFlags & SAF_NoPlayerMove) != 0 ) return false;
    return true;
}

struct LosTraceResult
{
    bool clear{ false };
    std::optional<SurfaceRef> blocker{};
};

[[nodiscard]] LosTraceResult tracePortalLos(
    const Level& level,
    const std::int32_t startSector,
    const TVector& origin,
    const std::int32_t targetSector,
    const TVector& target) noexcept
{
    LosTraceResult out{};
    if ( startSector < 0 || static_cast<std::size_t>(startSector) >= level.sectors.size()
        || targetSector < 0 || static_cast<std::size_t>(targetSector) >= level.sectors.size() )
    {
        return out;
    }
    const TVector delta = target - origin;
    const double maxDist = delta.Length();
    if ( maxDist <= 1e-6 )
    {
        out.clear = (startSector == targetSector);
        return out;
    }
    const TVector unitDir = delta * (1.0 / maxDist);
    std::int32_t curSec = startSector;
    double traveled = 0.0;
    constexpr int kMaxPortalSteps = 128;

    for ( int step = 0; step < kMaxPortalSteps; ++step )
    {
        const Sector& sec = level.sectors[static_cast<std::size_t>(curSec)];
        double bestT = std::numeric_limits<double>::infinity();
        std::size_t bestSurfIdx = sec.surfaces.size();
        bool bestSeeThrough = false;
        std::int32_t bestNextSec = -1;

        for ( std::size_t s = 0; s < sec.surfaces.size(); ++s )
        {
            const Surface& surf = sec.surfaces[s];
            if ( surf.vertices.size() < 3 ) continue;
            const TVector n = effectiveInwardNormal(sec, surf);
            if ( n.LengthSqr() <= 1e-12 ) continue;
            const double denom = n.Dot(unitDir);
            if ( denom >= -1e-9 ) continue;
            const TVector v0 = sectorVertexVec(sec, surf.vertices[0]);
            const double t = -(n.Dot(origin - v0)) / denom;
            if ( t < traveled - kEps || t > maxDist - kEps ) continue;
            const TVector hitP = origin + unitDir * t;
            if ( !pointInSurfacePolygon3D(sec, surf, hitP, 2e-3) ) continue;
            if ( t < bestT )
            {
                bestT = t;
                bestSurfIdx = s;
                const bool transparent = isPortalLosTransparent(surf)
                    && surf.adjoin->sector >= 0
                    && static_cast<std::size_t>(surf.adjoin->sector) < level.sectors.size();
                bestSeeThrough = transparent;
                bestNextSec = transparent ? surf.adjoin->sector : -1;
            }
        }

        if ( bestSurfIdx >= sec.surfaces.size() )
        {
            out.clear = (curSec == targetSector) || sectorContainsPointRobust(sec, target);
            return out;
        }
        if ( !bestSeeThrough )
        {
            out.clear = false;
            out.blocker = SurfaceRef{ curSec, static_cast<std::int32_t>(bestSurfIdx) };
            return out;
        }
        traveled = std::max(traveled + 1e-4, bestT + 1e-4);
        curSec = bestNextSec;
        if ( traveled >= maxDist - kEps )
        {
            out.clear = (curSec == targetSector);
            return out;
        }
    }
    return out;
}

[[nodiscard]] std::vector<std::int32_t> bfsSectorHops(
    const Level& level,
    const std::int32_t startSector)
{
    std::vector<std::int32_t> dist(level.sectors.size(), -1);
    if ( startSector < 0 || static_cast<std::size_t>(startSector) >= level.sectors.size() )
    {
        return dist;
    }
    std::queue<std::int32_t> q;
    dist[static_cast<std::size_t>(startSector)] = 0;
    q.push(startSector);
    while ( !q.empty() )
    {
        const std::int32_t cur = q.front();
        q.pop();
        const std::int32_t curD = dist[static_cast<std::size_t>(cur)];
        for ( const Surface& surf : level.sectors[static_cast<std::size_t>(cur)].surfaces )
        {
            if ( !isPortalPlayerPassable(surf) ) continue;
            const std::int32_t next = surf.adjoin->sector;
            if ( next < 0 || static_cast<std::size_t>(next) >= level.sectors.size() ) continue;
            if ( dist[static_cast<std::size_t>(next)] < 0 )
            {
                dist[static_cast<std::size_t>(next)] = curD + 1;
                q.push(next);
            }
        }
    }
    return dist;
}

[[nodiscard]] std::size_t countPassableNeighbors(const Level& level, const std::int32_t sectorIdx)
{
    if ( sectorIdx < 0 || static_cast<std::size_t>(sectorIdx) >= level.sectors.size() )
    {
        return 0;
    }
    std::set<std::int32_t> neighbors;
    for ( const Surface& surf : level.sectors[static_cast<std::size_t>(sectorIdx)].surfaces )
    {
        if ( isPortalPlayerPassable(surf) && surf.adjoin->sector != sectorIdx )
        {
            neighbors.insert(surf.adjoin->sector);
        }
    }
    return neighbors.size();
}

void pushIssue(
    MpFlowAuditReport& report,
    const MpIssueSeverity severity,
    std::string code,
    std::string message,
    const std::int32_t sector = -1,
    const std::int32_t thing = -1,
    const std::int32_t otherThing = -1)
{
    report.issues.push_back(MpFlowIssue{ severity, std::move(code), std::move(message), sector, thing, otherThing });
}

[[nodiscard]] std::string categoryName(const MpPickupCategory cat)
{
    switch ( cat )
    {
        case MpPickupCategory::Weapon: return "weapon";
        case MpPickupCategory::Health: return "health";
        case MpPickupCategory::Shield: return "shield";
        case MpPickupCategory::Ammo: return "ammo";
        case MpPickupCategory::Powerup: return "powerup";
    }
    return "powerup";
}

} // namespace

MpFlowAuditReport auditMpFlow(const Level& level, const MpFlowAuditOptions& options)
{
    MpFlowAuditReport report{};

    // 1. Gather distinct active walkplayer spawns
    for ( std::size_t i = 0; i < level.things.size(); ++i )
    {
        const Thing& t = level.things[i];
        if ( !isActiveSpawn(level, options.templates, t) )
        {
            continue;
        }
        const std::int32_t sec = resolveThingSector(level, t);
        MpSpawnInfo info{};
        info.spawnIndex = report.spawns.size();
        info.thingIndex = static_cast<std::int32_t>(i);
        info.sector = sec;
        info.templateName = effectiveThingName(t);
        info.position = TVector{ t.x, t.y, t.z };
        info.yaw = t.yaw;
        info.team = classifyTeam(t);
        info.passableSectorDegree = countPassableNeighbors(level, sec);
        info.deadEndSector = (level.sectors.size() > 1 && info.passableSectorDegree <= 1);
        report.spawns.push_back(std::move(info));
    }

    const std::size_t nSpawns = report.spawns.size();
    report.distinctSpawnCount = nSpawns;
    report.ringClusteringRisk = (nSpawns < options.minRecommendedSpawns);

    if ( nSpawns == 0 )
    {
        pushIssue(
            report,
            MpIssueSeverity::Error,
            "mpNoSpawns",
            "Level has zero active walkplayer spawns.");
    }
    else if ( report.ringClusteringRisk )
    {
        pushIssue(
            report,
            MpIssueSeverity::Warning,
            "mpLowSpawnCount",
            "Only " + std::to_string(nSpawns) + " distinct walkplayer start(s) authored (< "
                + std::to_string(options.minRecommendedSpawns)
                + "); 16-32 player JKWeb lobbies will cluster shared starts via sithThing_AddSharedStarts.");
    }

    // 2. Pairwise separation, exact N x N spawn-to-spawn raycast LOS matrix, and N x N portal-hop matrix
    report.losMatrix.resize(nSpawns * nSpawns);
    report.portalHopMatrix.assign(nSpawns * nSpawns, -1);

    std::vector<std::vector<std::int32_t>> spawnSectorHops(nSpawns);
    for ( std::size_t i = 0; i < nSpawns; ++i )
    {
        spawnSectorHops[i] = bfsSectorHops(level, report.spawns[i].sector);
    }

    double minSep = std::numeric_limits<double>::infinity();
    for ( std::size_t i = 0; i < nSpawns; ++i )
    {
        report.losMatrix[i * nSpawns + i] = MpSpawnLosCell{ i, i, false, 0.0, std::nullopt };
        report.portalHopMatrix[i * nSpawns + i] = 0;

        for ( std::size_t j = i + 1; j < nSpawns; ++j )
        {
            const MpSpawnInfo& a = report.spawns[i];
            const MpSpawnInfo& b = report.spawns[j];
            const double dist = (b.position - a.position).Length();
            minSep = std::min(minSep, dist);
            if ( dist < options.minSpawnSeparation )
            {
                pushIssue(
                    report,
                    MpIssueSeverity::Warning,
                    "mpCrampedSpawns",
                    "Spawn #" + std::to_string(i) + " (Thing #" + std::to_string(a.thingIndex)
                        + ") and Spawn #" + std::to_string(j) + " (Thing #" + std::to_string(b.thingIndex)
                        + ") are separated by only " + std::to_string(dist) + "u.",
                    a.sector,
                    a.thingIndex,
                    b.thingIndex);
            }

            const TVector eyeA{ a.position.x, a.position.y, a.position.z + options.eyeHeight };
            const TVector eyeB{ b.position.x, b.position.y, b.position.z + options.eyeHeight };
            const LosTraceResult ab = tracePortalLos(level, a.sector, eyeA, b.sector, eyeB);
            const LosTraceResult ba = tracePortalLos(level, b.sector, eyeB, a.sector, eyeA);
            const bool clear = ab.clear && ba.clear;

            report.losMatrix[i * nSpawns + j] = MpSpawnLosCell{ i, j, clear, dist, ab.blocker };
            report.losMatrix[j * nSpawns + i] = MpSpawnLosCell{ j, i, clear, dist, ba.blocker };
            if ( clear )
            {
                ++report.spawns[i].directLosCount;
                ++report.spawns[j].directLosCount;
                report.spawnKillSightlines.push_back(MpSpawnSightline{
                    i, j, a.thingIndex, b.thingIndex, dist
                });
            }

            const std::int32_t hopsAB = (b.sector >= 0 && static_cast<std::size_t>(b.sector) < spawnSectorHops[i].size())
                ? spawnSectorHops[i][static_cast<std::size_t>(b.sector)]
                : -1;
            const std::int32_t hopsBA = (a.sector >= 0 && static_cast<std::size_t>(a.sector) < spawnSectorHops[j].size())
                ? spawnSectorHops[j][static_cast<std::size_t>(a.sector)]
                : -1;
            report.portalHopMatrix[i * nSpawns + j] = hopsAB;
            report.portalHopMatrix[j * nSpawns + i] = hopsBA;
        }
    }
    report.minPairwiseSeparation = std::isfinite(minSep) ? minSep : 0.0;

    std::sort(report.spawnKillSightlines.begin(), report.spawnKillSightlines.end(),
        [](const MpSpawnSightline& a, const MpSpawnSightline& b)
        {
            const auto qa = std::llround(std::clamp(std::isfinite(a.distance) ? a.distance : 0.0, 0.0, 1e11) * 1e6);
            const auto qb = std::llround(std::clamp(std::isfinite(b.distance) ? b.distance : 0.0, 0.0, 1e11) * 1e6);
            if ( qa != qb ) return qa < qb;
            if ( a.firstSpawn != b.firstSpawn ) return a.firstSpawn < b.firstSpawn;
            return a.secondSpawn < b.secondSpawn;
        });

    for ( const MpSpawnSightline& sl : report.spawnKillSightlines )
    {
        pushIssue(
            report,
            MpIssueSeverity::Warning,
            "mpDirectSpawnKillLos",
            "Direct spawn-kill line of sight between Spawn #" + std::to_string(sl.firstSpawn)
                + " and Spawn #" + std::to_string(sl.secondSpawn) + " (" + std::to_string(sl.distance) + "u).",
            report.spawns[sl.firstSpawn].sector,
            sl.firstThing,
            sl.secondThing);
    }

    // 3. Connected components, isolated spawns, and dead-end spawns
    if ( nSpawns > 0 )
    {
        std::vector<int> comp(nSpawns, -1);
        int compId = 0;
        std::vector<std::size_t> compSizes;
        for ( std::size_t i = 0; i < nSpawns; ++i )
        {
            if ( comp[i] >= 0 ) continue;
            std::queue<std::size_t> q;
            comp[i] = compId;
            q.push(i);
            std::size_t sz = 0;
            while ( !q.empty() )
            {
                const std::size_t cur = q.front();
                q.pop();
                ++sz;
                for ( std::size_t j = 0; j < nSpawns; ++j )
                {
                    if ( comp[j] < 0
                        && (report.portalHopMatrix[cur * nSpawns + j] >= 0
                            || report.portalHopMatrix[j * nSpawns + cur] >= 0) )
                    {
                        comp[j] = compId;
                        q.push(j);
                    }
                }
            }
            compSizes.push_back(sz);
            ++compId;
        }
        report.connectedComponentCount = static_cast<std::size_t>(compId);
        int mainComp = 0;
        for ( int c = 1; c < compId; ++c )
        {
            if ( compSizes[static_cast<std::size_t>(c)] > compSizes[static_cast<std::size_t>(mainComp)] )
            {
                mainComp = c;
            }
        }
        for ( std::size_t i = 0; i < nSpawns; ++i )
        {
            if ( report.connectedComponentCount > 1 && comp[i] != mainComp )
            {
                report.spawns[i].isolated = true;
                report.isolatedSpawns.push_back(i);
                pushIssue(
                    report,
                    MpIssueSeverity::Error,
                    "mpIsolatedSpawn",
                    "Spawn #" + std::to_string(i) + " (Thing #" + std::to_string(report.spawns[i].thingIndex)
                        + ") is disconnected from the main arena portal graph.",
                    report.spawns[i].sector,
                    report.spawns[i].thingIndex);
            }
            if ( report.spawns[i].deadEndSector )
            {
                report.deadEndSpawns.push_back(i);
                pushIssue(
                    report,
                    MpIssueSeverity::Info,
                    "mpDeadEndSpawn",
                    "Spawn #" + std::to_string(i) + " lies in a dead-end sector (passable degree <= 1).",
                    report.spawns[i].sector,
                    report.spawns[i].thingIndex);
            }
        }
    }

    // 4. Pickup reachability & spatial parity across spawns
    for ( std::size_t i = 0; i < level.things.size(); ++i )
    {
        const Thing& t = level.things[i];
        if ( (thingFlags(level, options.templates, t) & (TF_DISABLED | TF_NOMULTI)) != 0 ) continue;
        const auto cat = classifyPickup(level, options.templates, t);
        if ( !cat.has_value() ) continue;

        MpPickupInfo pinfo{};
        pinfo.thingIndex = static_cast<std::int32_t>(i);
        pinfo.sector = resolveThingSector(level, t);
        pinfo.templateName = effectiveThingName(t);
        pinfo.category = *cat;
        pinfo.position = TVector{ t.x, t.y, t.z };

        std::size_t bestHops = std::numeric_limits<std::size_t>::max();
        double bestDist = std::numeric_limits<double>::infinity();
        for ( std::size_t s = 0; s < nSpawns; ++s )
        {
            if ( pinfo.sector >= 0 && static_cast<std::size_t>(pinfo.sector) < spawnSectorHops[s].size() )
            {
                const std::int32_t h = spawnSectorHops[s][static_cast<std::size_t>(pinfo.sector)];
                if ( h >= 0 )
                {
                    pinfo.reachableFromAnySpawn = true;
                    bestHops = std::min(bestHops, static_cast<std::size_t>(h));
                    bestDist = std::min(bestDist, (pinfo.position - report.spawns[s].position).Length());
                }
            }
        }
        if ( pinfo.reachableFromAnySpawn )
        {
            pinfo.nearestSpawnHops = bestHops;
            pinfo.nearestSpawnDistance = bestDist;
        }
        else
        {
            report.unreachablePickups.push_back(pinfo.thingIndex);
            pushIssue(
                report,
                MpIssueSeverity::Warning,
                "mpUnreachablePickup",
                "Pickup Thing #" + std::to_string(pinfo.thingIndex) + " (" + pinfo.templateName
                    + ") is unreachable from every walkplayer spawn.",
                pinfo.sector,
                pinfo.thingIndex);
        }
        report.pickups.push_back(std::move(pinfo));
    }

    constexpr std::array<MpPickupCategory, 5> kCategories{
        MpPickupCategory::Weapon,
        MpPickupCategory::Health,
        MpPickupCategory::Shield,
        MpPickupCategory::Ammo,
        MpPickupCategory::Powerup,
    };
    for ( const MpPickupCategory cat : kCategories )
    {
        MpPickupParitySummary summary{};
        summary.category = cat;
        for ( const MpPickupInfo& p : report.pickups )
        {
            if ( p.category == cat )
            {
                ++summary.totalCount;
                if ( p.reachableFromAnySpawn ) ++summary.reachableCount;
            }
        }
        if ( summary.totalCount == 0 ) continue;

        for ( std::size_t s = 0; s < nSpawns; ++s )
        {
            MpSpawnCategoryAccess acc{};
            acc.spawnIndex = s;
            for ( const MpPickupInfo& p : report.pickups )
            {
                if ( p.category != cat || p.sector < 0
                    || static_cast<std::size_t>(p.sector) >= spawnSectorHops[s].size() )
                {
                    continue;
                }
                const std::int32_t h = spawnSectorHops[s][static_cast<std::size_t>(p.sector)];
                if ( h < 0 ) continue;
                const std::size_t hu = static_cast<std::size_t>(h);
                const double d = (p.position - report.spawns[s].position).Length();
                if ( !acc.minHops || hu < *acc.minHops ) acc.minHops = hu;
                if ( !acc.minDistance || d < *acc.minDistance ) acc.minDistance = d;
            }
            if ( acc.minHops )
            {
                if ( !summary.minSpawnHops || *acc.minHops < *summary.minSpawnHops ) summary.minSpawnHops = *acc.minHops;
                if ( !summary.maxSpawnHops || *acc.minHops > *summary.maxSpawnHops ) summary.maxSpawnHops = *acc.minHops;
            }
            if ( acc.minDistance )
            {
                if ( !summary.minSpawnDistance || *acc.minDistance < *summary.minSpawnDistance ) summary.minSpawnDistance = *acc.minDistance;
                if ( !summary.maxSpawnDistance || *acc.minDistance > *summary.maxSpawnDistance ) summary.maxSpawnDistance = *acc.minDistance;
            }
            summary.perSpawn.push_back(acc);
        }

        if ( summary.minSpawnDistance && summary.maxSpawnDistance )
        {
            const double denom = std::max(0.25, *summary.minSpawnDistance);
            summary.distanceParityRatio = *summary.maxSpawnDistance / denom;
        }
        const std::size_t hopSpread = (summary.minSpawnHops && summary.maxSpawnHops)
            ? (*summary.maxSpawnHops - *summary.minSpawnHops)
            : 0;
        summary.imbalanced = (nSpawns >= 2)
            && (summary.distanceParityRatio > options.maxPickupParityRatio || hopSpread > options.maxPickupHopSpread);
        if ( summary.imbalanced )
        {
            pushIssue(
                report,
                MpIssueSeverity::Warning,
                "mpPickupParityImbalance",
                "Spatial parity imbalance for " + categoryName(cat) + " pickups across spawns (distance ratio "
                    + std::to_string(summary.distanceParityRatio) + ", hop spread " + std::to_string(hopSpread) + ").");
        }
        report.pickupParity.push_back(std::move(summary));
    }

    // 5. CTF team-flag route symmetry
    for ( std::size_t i = 0; i < level.things.size(); ++i )
    {
        if ( (thingFlags(level, options.templates, level.things[i]) & TF_NOMULTI) != 0 ) continue;
        const int flagTeam = classifyCtfFlagTeam(level.things[i]);
        if ( flagTeam == 1 ) report.ctf.redFlagThings.push_back(static_cast<std::int32_t>(i));
        else if ( flagTeam == 2 ) report.ctf.blueFlagThings.push_back(static_cast<std::int32_t>(i));
    }
    for ( const MpSpawnInfo& sp : report.spawns )
    {
        if ( sp.team == 1 ) ++report.ctf.redSpawnCount;
        else if ( sp.team == 2 ) ++report.ctf.blueSpawnCount;
    }

    if ( !report.ctf.redFlagThings.empty() && !report.ctf.blueFlagThings.empty() )
    {
        report.ctf.detected = true;
        auto minRoute = [&](const int fromTeam, const std::vector<std::int32_t>& targetFlags,
                            std::optional<std::size_t>& outHops, std::optional<double>& outDist)
        {
            for ( std::size_t s = 0; s < nSpawns; ++s )
            {
                if ( report.spawns[s].team != fromTeam ) continue;
                for ( const std::int32_t fThing : targetFlags )
                {
                    const Thing& ft = level.things[static_cast<std::size_t>(fThing)];
                    const std::int32_t fSec = resolveThingSector(level, ft);
                    if ( fSec < 0 || static_cast<std::size_t>(fSec) >= spawnSectorHops[s].size() ) continue;
                    const std::int32_t h = spawnSectorHops[s][static_cast<std::size_t>(fSec)];
                    if ( h < 0 ) continue;
                    const std::size_t hu = static_cast<std::size_t>(h);
                    const double d = (TVector{ ft.x, ft.y, ft.z } - report.spawns[s].position).Length();
                    if ( !outHops || hu < *outHops ) outHops = hu;
                    if ( !outDist || d < *outDist ) outDist = d;
                }
            }
        };

        std::optional<double> unusedHomeDist;
        minRoute(1, report.ctf.blueFlagThings, report.ctf.redToBlueFlagMinHops, report.ctf.redToBlueFlagMinDistance);
        minRoute(2, report.ctf.redFlagThings, report.ctf.blueToRedFlagMinHops, report.ctf.blueToRedFlagMinDistance);
        minRoute(1, report.ctf.redFlagThings, report.ctf.redHomeDefenseHops, unusedHomeDist);
        minRoute(2, report.ctf.blueFlagThings, report.ctf.blueHomeDefenseHops, unusedHomeDist);

        if ( report.ctf.redToBlueFlagMinHops && report.ctf.blueToRedFlagMinHops )
        {
            const std::size_t a = *report.ctf.redToBlueFlagMinHops;
            const std::size_t b = *report.ctf.blueToRedFlagMinHops;
            report.ctf.hopAsymmetry = a > b ? (a - b) : (b - a);
        }
        if ( report.ctf.redToBlueFlagMinDistance && report.ctf.blueToRedFlagMinDistance )
        {
            const double lo = std::max(0.25, std::min(*report.ctf.redToBlueFlagMinDistance, *report.ctf.blueToRedFlagMinDistance));
            const double hi = std::max(*report.ctf.redToBlueFlagMinDistance, *report.ctf.blueToRedFlagMinDistance);
            report.ctf.distanceRatio = hi / lo;
        }
        report.ctf.asymmetric = (report.ctf.hopAsymmetry > options.maxCtfHopAsymmetry)
            || (report.ctf.distanceRatio > 1.35)
            || (report.ctf.redSpawnCount == 0 || report.ctf.blueSpawnCount == 0);
        if ( report.ctf.asymmetric )
        {
            pushIssue(
                report,
                MpIssueSeverity::Warning,
                "mpCtfRouteAsymmetry",
                "CTF team flag routes are asymmetric (hop delta=" + std::to_string(report.ctf.hopAsymmetry)
                    + ", distance ratio=" + std::to_string(report.ctf.distanceRatio) + ").");
        }
    }

    // 6. episode.jk HOST_TYPES & misc/cogstrings.uni check
    if ( options.episode.has_value() )
    {
        report.episodeCheck.episodeChecked = true;
        report.episodeCheck.episodeType = options.episode->type;
        const std::int32_t mask = (level.kind == ProjectType::MOTS)
            ? kJkWebHostTypesMotsMask
            : kJkWebHostTypesJkMask;
        report.episodeCheck.hostTypeValid = (options.episode->type & mask) != 0;
        if ( !report.episodeCheck.hostTypeValid )
        {
            pushIssue(
                report,
                MpIssueSeverity::Error,
                "mpEpisodeInvalidHostType",
                "episode.jk TYPE " + std::to_string(options.episode->type)
                    + " does not match JKWeb HOST_TYPES ("
                    + (level.kind == ProjectType::MOTS ? "2|4|8|0x10" : "2|4|8")
                    + ") and will not appear on the MP Host screen.");
        }

        if ( options.cogStrings.has_value() )
        {
            report.episodeCheck.cogStringsChecked = true;
            for ( const assets::EpisodeSequence& seq : options.episode->sequences )
            {
                if ( !sed::text::iequalsAscii(seq.type, "LEVEL") || seq.fileName.empty() )
                {
                    continue;
                }
                const std::string jklLower = sed::text::lowerAscii(seq.fileName);
                const std::size_t dot = jklLower.rfind('.');
                const std::string stem = (dot == std::string::npos) ? jklLower : jklLower.substr(0, dot);
                const std::string levelKey = "LEVEL_" + std::to_string(seq.levelNumber);

                bool found = false;
                for ( const assets::CogStringEntry& entry : options.cogStrings->entries )
                {
                    if ( sed::text::iequalsAscii(entry.key, jklLower)
                        || sed::text::iequalsAscii(entry.key, stem)
                        || sed::text::iequalsAscii(entry.key, levelKey)
                        || containsAsciiCI(entry.key, stem) )
                    {
                        found = true;
                        break;
                    }
                }
                if ( !found )
                {
                    ++report.episodeCheck.missingLevelNameEntries;
                    report.episodeCheck.missingLevelNames.push_back(seq.fileName);
                    pushIssue(
                        report,
                        MpIssueSeverity::Warning,
                        "mpMissingCogStringLevelName",
                        "misc/cogstrings.uni has no level-name entry matching sequence '" + seq.fileName + "'.");
                }
            }
        }
    }

    std::sort(report.issues.begin(), report.issues.end(),
        [](const MpFlowIssue& a, const MpFlowIssue& b)
        {
            if ( a.severity != b.severity ) return static_cast<int>(a.severity) > static_cast<int>(b.severity);
            if ( a.code != b.code ) return a.code < b.code;
            if ( a.sector != b.sector ) return a.sector < b.sector;
            if ( a.thing != b.thing ) return a.thing < b.thing;
            if ( a.otherThing != b.otherThing ) return a.otherThing < b.otherThing;
            return a.message < b.message;
        });

    for ( const MpFlowIssue& issue : report.issues )
    {
        if ( issue.severity == MpIssueSeverity::Error ) ++report.errorCount;
        else if ( issue.severity == MpIssueSeverity::Warning ) ++report.warningCount;
        else ++report.infoCount;
    }
    report.ready = (report.errorCount == 0);
    return report;
}

} // namespace sed::level
