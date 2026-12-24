#include "sed/level/coop_audit.hpp"

#include "sed/float_chars.hpp"
#include "sed/level/fall_damage.hpp"
#include "sed/level/geometry.hpp"
#include "sed/level/thing.hpp"
#include "sed/level/thing_frames.hpp"
#include "sed/text.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <queue>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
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

[[nodiscard]] bool containsAsciiCaseInsensitive(const std::string_view haystack, const std::string_view needle) noexcept
{
    if ( needle.empty() )
    {
        return true;
    }
    if ( haystack.size() < needle.size() )
    {
        return false;
    }
    for ( std::size_t i = 0; i + needle.size() <= haystack.size(); ++i )
    {
        bool match = true;
        for ( std::size_t j = 0; j < needle.size(); ++j )
        {
            const auto a = static_cast<unsigned char>(haystack[i + j]);
            const auto b = static_cast<unsigned char>(needle[j]);
            if ( std::tolower(a) != std::tolower(b) )
            {
                match = false;
                break;
            }
        }
        if ( match )
        {
            return true;
        }
    }
    return false;
}

[[nodiscard]] std::optional<std::int64_t> parseIntToken(std::string_view token) noexcept
{
    token = sed::text::trimView(token);
    if ( token.empty() )
    {
        return std::nullopt;
    }
    int base = 10;
    if ( token.size() > 2 && token[0] == '0' && (token[1] == 'x' || token[1] == 'X') )
    {
        base = 16;
        token.remove_prefix(2);
    }
    std::int64_t value = 0;
    const auto [ptr, ec] = std::from_chars(token.data(), token.data() + token.size(), value, base);
    if ( ec != std::errc{} || ptr != token.data() + token.size() )
    {
        return std::nullopt;
    }
    return value;
}

[[nodiscard]] std::optional<double> parseDoubleToken(std::string_view token) noexcept
{
    token = sed::text::trimView(token);
    if ( token.empty() )
    {
        return std::nullopt;
    }
    double value = 0.0;
    const auto [ptr, ec] = sed::text::fromChars(token.data(), token.data() + token.size(), value);
    if ( ec != std::errc{} || ptr != token.data() + token.size() || !std::isfinite(value) )
    {
        return std::nullopt;
    }
    return value;
}

[[nodiscard]] std::int32_t parseFlagValue(const TplValue* val) noexcept
{
    if ( !val )
    {
        return 0;
    }
    if ( val->type == ValueType::flag || val->type == ValueType::integer )
    {
        return val->intValue;
    }
    if ( const auto parsed = parseIntToken(val->stringValue) )
    {
        return static_cast<std::int32_t>(*parsed);
    }
    return 0;
}

[[nodiscard]] std::optional<double> parseNumericTplValue(const TplValue* val) noexcept
{
    if ( !val )
    {
        return std::nullopt;
    }
    if ( val->type == ValueType::floating )
    {
        return std::isfinite(val->floatValue) ? std::optional<double>(val->floatValue) : std::nullopt;
    }
    if ( val->type == ValueType::integer || val->type == ValueType::flag )
    {
        return static_cast<double>(val->intValue);
    }
    return parseDoubleToken(val->stringValue);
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

[[nodiscard]] bool isPlayerStartThing(
    const Level& level,
    const assets::Templates* templates,
    const Thing& thing)
{
    const std::string type = resolveThingType(level, templates, thing);
    if ( type == "player" )
    {
        return true;
    }
    const std::string name = effectiveThingName(thing);
    return sed::text::iequalsAscii(name, "walkplayer") || sed::text::istartsWithAscii(name, "walkplayer_");
}

[[nodiscard]] bool isActorThing(
    const Level& level,
    const assets::Templates* templates,
    const Thing& thing)
{
    const std::string type = resolveThingType(level, templates, thing);
    if ( type == "actor" )
    {
        return true;
    }
    if ( thingFindValue(level, templates, thing, "actorflags") != nullptr
        || thingFindValue(level, templates, thing, "aiclass") != nullptr )
    {
        return true;
    }
    return false;
}

[[nodiscard]] bool isQuestPickupThing(
    const Level& level,
    const assets::Templates* templates,
    const Thing& thing,
    std::int32_t& outBin)
{
    outBin = -1;
    if ( const TplValue* binVal = thingFindValue(level, templates, thing, "bin") )
    {
        const std::int32_t bin = parseFlagValue(binVal);
        if ( bin >= kCoopQuestBinMin && bin <= kCoopQuestBinMax )
        {
            outBin = bin;
            return true;
        }
    }
    const std::string type = resolveThingType(level, templates, thing);
    const std::string lower = sed::text::lowerAscii(effectiveThingName(thing));
    if ( type == "item" || type.empty() )
    {
        if ( containsAsciiCaseInsensitive(lower, "key")
            || containsAsciiCaseInsensitive(lower, "wrench")
            || containsAsciiCaseInsensitive(lower, "prybar")
            || containsAsciiCaseInsensitive(lower, "datatape")
            || containsAsciiCaseInsensitive(lower, "datadisk") )
        {
            outBin = kCoopQuestBinMin;
            return true;
        }
    }
    return false;
}

[[nodiscard]] double resolveMoveSize(
    const Level& level,
    const assets::Templates* templates,
    const Thing& thing) noexcept
{
    if ( const TplValue* val = thingFindValue(level, templates, thing, "movesize") )
    {
        if ( const auto parsed = parseNumericTplValue(val); parsed && *parsed > 0.01 && *parsed < 2.0 )
        {
            return *parsed;
        }
    }
    return kCoopDefaultMoveSize;
}

[[nodiscard]] std::int32_t resolveActorFlags(
    const Level& level,
    const assets::Templates* templates,
    const Thing& thing) noexcept
{
    return parseFlagValue(thingFindValue(level, templates, thing, "actorflags"));
}

[[nodiscard]] double resolveBaseHealth(
    const Level& level,
    const assets::Templates* templates,
    const Thing& thing) noexcept
{
    if ( const TplValue* val = thingFindValue(level, templates, thing, "maxhealth") )
    {
        if ( const auto parsed = parseNumericTplValue(val); parsed && *parsed > 0.0 )
        {
            return *parsed;
        }
    }
    if ( const TplValue* val = thingFindValue(level, templates, thing, "health") )
    {
        if ( const auto parsed = parseNumericTplValue(val); parsed && *parsed > 0.0 )
        {
            return *parsed;
        }
    }
    return 100.0;
}

[[nodiscard]] std::optional<double> parseAiAlignmentFromText(const std::string_view text) noexcept
{
    std::size_t pos = 0;
    while ( pos < text.size() )
    {
        const std::size_t end = text.find('\n', pos);
        std::string line(text.substr(pos, end == std::string_view::npos ? text.size() - pos : end - pos));
        pos = end == std::string_view::npos ? text.size() : end + 1;
        sed::text::stripLineComments(line);
        const auto words = sed::text::splitWords(line);
        if ( words.size() >= 2 && sed::text::iequalsAscii(words[0], "alignment") )
        {
            if ( const auto val = parseDoubleToken(words[1]) )
            {
                return val;
            }
        }
    }
    return std::nullopt;
}

[[nodiscard]] double resolveActorAlignment(
    const Level& level,
    const CoopAuditOptions& options,
    const Thing& thing,
    const std::int32_t actorFlags)
{
    const std::string tplName = effectiveThingName(thing);
    for ( const auto& [key, val] : options.aiAlignments )
    {
        if ( sed::text::iequalsAscii(key, tplName) )
        {
            return val;
        }
    }
    if ( const TplValue* alignVal = thingFindValue(level, options.templates, thing, "alignment") )
    {
        if ( const auto parsed = parseNumericTplValue(alignVal) )
        {
            return *parsed;
        }
    }
    if ( const TplValue* aiVal = thingFindValue(level, options.templates, thing, "aiclass") )
    {
        const std::string aiName = sed::text::trim(aiVal->stringValue);
        for ( const auto& [key, val] : options.aiAlignments )
        {
            if ( sed::text::iequalsAscii(key, aiName) )
            {
                return val;
            }
        }
        if ( options.resources && !aiName.empty() )
        {
            const std::array<std::string, 2> candidates{ "ai/" + aiName, aiName };
            for ( const std::string& candidate : candidates )
            {
                if ( auto bytes = options.resources->tryReadBinary(candidate, 4u << 20) )
                {
                    const std::string_view view(
                        reinterpret_cast<const char*>(bytes->data()), bytes->size());
                    if ( const auto parsed = parseAiAlignmentFromText(view) )
                    {
                        return *parsed;
                    }
                }
            }
        }
    }
    if ( (actorFlags & kSithActorNoTarget) != 0 )
    {
        return 1.0;
    }
    if ( (actorFlags & kSithActorBoss) != 0 )
    {
        return -1.0;
    }
    const std::string lower = sed::text::lowerAscii(tplName);
    if ( containsAsciiCaseInsensitive(lower, "civilian")
        || containsAsciiCaseInsensitive(lower, "friendly")
        || containsAsciiCaseInsensitive(lower, "rebel")
        || containsAsciiCaseInsensitive(lower, "r2")
        || containsAsciiCaseInsensitive(lower, "droid_civ") )
    {
        return 1.0;
    }
    return -1.0;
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
    if ( std::abs(denom) <= 1e-14 )
    {
        return false;
    }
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
    if ( surf.vertices.size() < 3 )
    {
        return false;
    }
    const TVector a = sectorVertexVec(sector, surf.vertices[0]);
    for ( std::size_t i = 1; i + 1 < surf.vertices.size(); ++i )
    {
        const TVector b = sectorVertexVec(sector, surf.vertices[i]);
        const TVector c = sectorVertexVec(sector, surf.vertices[i + 1]);
        if ( pointInTriangle3D(p, a, b, c, tol) )
        {
            return true;
        }
    }
    return false;
}

[[nodiscard]] bool sectorContainsPointRobust(const Sector& sector, const TVector& p) noexcept
{
    if ( sector.surfaces.empty() )
    {
        return false;
    }
    for ( const Surface& surf : sector.surfaces )
    {
        if ( surf.vertices.size() < 3 )
        {
            continue;
        }
        const TVector n = effectiveInwardNormal(sector, surf);
        if ( n.LengthSqr() <= 1e-12 )
        {
            continue;
        }
        const TVector v0 = sectorVertexVec(sector, surf.vertices[0]);
        if ( n.Dot(p - v0) < -kEps )
        {
            return false;
        }
    }
    return true;
}

[[nodiscard]] std::int32_t findSectorAtPoint(
    const Level& level,
    const TVector& pos,
    const std::int32_t preferredSector = -1) noexcept
{
    if ( preferredSector >= 0 && static_cast<std::size_t>(preferredSector) < level.sectors.size() )
    {
        if ( sectorContainsPointRobust(level.sectors[static_cast<std::size_t>(preferredSector)], pos) )
        {
            return preferredSector;
        }
    }
    for ( std::size_t i = 0; i < level.sectors.size(); ++i )
    {
        if ( sectorContainsPointRobust(level.sectors[i], pos) )
        {
            return static_cast<std::int32_t>(i);
        }
    }
    return -1;
}

[[nodiscard]] bool isPassableForPlayer(const Surface& surf) noexcept
{
    if ( !surf.adjoin.has_value() || surf.adjoin->sector < 0 )
    {
        return false;
    }
    if ( (surf.surfaceFlags & SF_Collision) != 0 )
    {
        return false;
    }
    if ( (surf.adjoinFlags & SAF_Move) == 0 )
    {
        return false;
    }
    if ( (surf.adjoinFlags & SAF_NoPlayerMove) != 0 )
    {
        return false;
    }
    return true;
}

struct PortalRayHit
{
    bool hitSolid{ false };
    double distance{ 0.0 };
    std::int32_t endSector{ -1 };
    TVector hitPoint{};
    TVector hitNormal{};
    std::optional<SurfaceRef> hitSurface{};
};

[[nodiscard]] PortalRayHit tracePortalMovementRay(
    const Level& level,
    const std::int32_t startSector,
    const TVector& origin,
    const TVector& unitDir,
    const double maxDist,
    const double wallPadding) noexcept
{
    PortalRayHit out{};
    out.endSector = startSector;
    out.hitPoint = origin + unitDir * maxDist;
    out.distance = maxDist;
    if ( startSector < 0 || static_cast<std::size_t>(startSector) >= level.sectors.size() || maxDist <= 0.0 )
    {
        out.hitSolid = true;
        out.distance = 0.0;
        out.hitPoint = origin;
        return out;
    }

    std::int32_t curSec = startSector;
    double traveled = 0.0;
    constexpr int kMaxSteps = 64;

    for ( int step = 0; step < kMaxSteps; ++step )
    {
        const Sector& sec = level.sectors[static_cast<std::size_t>(curSec)];
        double bestT = std::numeric_limits<double>::infinity();
        std::size_t bestSurfIdx = sec.surfaces.size();
        TVector bestNormal{};
        bool bestPassable = false;
        std::int32_t bestNextSec = -1;

        for ( std::size_t s = 0; s < sec.surfaces.size(); ++s )
        {
            const Surface& surf = sec.surfaces[s];
            if ( surf.vertices.size() < 3 )
            {
                continue;
            }
            const TVector n = effectiveInwardNormal(sec, surf);
            if ( n.LengthSqr() <= 1e-12 )
            {
                continue;
            }
            const double denom = n.Dot(unitDir);
            if ( denom >= -1e-9 )
            {
                continue; // Moving parallel or inward away from this boundary face.
            }
            const TVector v0 = sectorVertexVec(sec, surf.vertices[0]);
            const double signedDist = n.Dot(origin - v0);
            const bool passable = isPassableForPlayer(surf)
                && surf.adjoin->sector >= 0
                && static_cast<std::size_t>(surf.adjoin->sector) < level.sectors.size();
            const double pad = (!passable && std::abs(n.z) <= 0.7) ? wallPadding : 0.0;
            // Gate faces behind the ray using the unpadded plane intersection so an
            // anchor closer than wallPadding to a solid wall cannot phase through it.
            const double tPlane = -signedDist / denom;
            if ( tPlane < traveled - kEps )
            {
                continue;
            }
            const double t = -(signedDist - pad) / denom;
            const double clampedT = std::max(t, traveled);
            if ( clampedT > maxDist + kEps )
            {
                continue;
            }
            const TVector hitP = origin + unitDir * clampedT;
            const TVector planeP = origin + unitDir * tPlane;
            if ( !pointInSurfacePolygon3D(sec, surf, planeP, 2e-3)
                && !pointInSurfacePolygon3D(sec, surf, hitP, 2e-3) )
            {
                continue;
            }
            if ( clampedT < bestT )
            {
                bestT = clampedT;
                bestSurfIdx = s;
                bestNormal = n;
                bestPassable = passable;
                bestNextSec = passable ? surf.adjoin->sector : -1;
            }
        }

        if ( bestSurfIdx >= sec.surfaces.size() )
        {
            // No face hit within remaining distance: ray completes inside curSec.
            out.hitSolid = false;
            out.distance = maxDist;
            out.endSector = curSec;
            out.hitPoint = origin + unitDir * maxDist;
            return out;
        }

        if ( !bestPassable )
        {
            out.hitSolid = true;
            out.distance = std::clamp(bestT, 0.0, maxDist);
            out.endSector = curSec;
            out.hitPoint = origin + unitDir * out.distance;
            out.hitNormal = bestNormal;
            out.hitSurface = SurfaceRef{ curSec, static_cast<std::int32_t>(bestSurfIdx) };
            return out;
        }

        // Cross passable portal into neighbor sector.
        traveled = std::max(traveled + 1e-4, bestT + 1e-4);
        curSec = bestNextSec;
        if ( traveled >= maxDist )
        {
            out.hitSolid = false;
            out.distance = maxDist;
            out.endSector = curSec;
            out.hitPoint = origin + unitDir * maxDist;
            return out;
        }
    }

    out.hitSolid = false;
    out.distance = maxDist;
    out.endSector = curSec;
    out.hitPoint = origin + unitDir * maxDist;
    return out;
}

[[nodiscard]] bool hasWalkableFloorWithin(
    const Level& level,
    const std::int32_t sectorIdx,
    const TVector& pos,
    const double maxDepth) noexcept
{
    if ( sectorIdx < 0 || static_cast<std::size_t>(sectorIdx) >= level.sectors.size() )
    {
        return false;
    }
    const Sector& sec = level.sectors[static_cast<std::size_t>(sectorIdx)];
    if ( (sec.flags & SECF_Underwater) != 0 )
    {
        return true; // Skipped underwater in jkCoop_FindSafeRespawnSpot.
    }
    const PortalRayHit down = tracePortalMovementRay(
        level, sectorIdx, pos, TVector{ 0.0, 0.0, -1.0 }, maxDepth, 0.0);
    return down.hitSolid && down.hitNormal.z > 0.7;
}

[[nodiscard]] double computeMinWallClearanceInsideSector(
    const Sector& sector,
    const TVector& pos) noexcept
{
    double minDist = std::numeric_limits<double>::infinity();
    for ( const Surface& surf : sector.surfaces )
    {
        if ( surf.vertices.size() < 3 )
        {
            continue;
        }
        const TVector n = effectiveInwardNormal(sector, surf);
        if ( n.LengthSqr() <= 1e-12 || std::abs(n.z) > 0.7 )
        {
            continue;
        }
        if ( isPassableForPlayer(surf) )
        {
            continue;
        }
        const TVector v0 = sectorVertexVec(sector, surf.vertices[0]);
        const double d = n.Dot(pos - v0);
        minDist = std::min(minDist, d);
    }
    return std::isfinite(minDist) ? std::max(0.0, minDist) : 0.0;
}

[[nodiscard]] double computeWalkableLedgeClearance(
    const Level& level,
    const std::int32_t sectorIdx,
    const TVector& pos,
    const double moveSize) noexcept
{
    if ( sectorIdx < 0 || static_cast<std::size_t>(sectorIdx) >= level.sectors.size() )
    {
        return 0.0;
    }
    static constexpr std::array<std::array<double, 2>, 8> kDirs{ {
        {  1.0,  0.0 },
        { -1.0,  0.0 },
        {  0.0,  1.0 },
        {  0.0, -1.0 },
        {  0.7071067811865475,  0.7071067811865475 },
        { -0.7071067811865475,  0.7071067811865475 },
        {  0.7071067811865475, -0.7071067811865475 },
        { -0.7071067811865475, -0.7071067811865475 },
    } };
    constexpr double kMaxProbe = 2.0;
    constexpr double kStep = 0.04;
    double minClearance = kMaxProbe;

    for ( const auto& dir2 : kDirs )
    {
        const TVector dir{ dir2[0], dir2[1], 0.0 };
        const PortalRayHit wallHit = tracePortalMovementRay(level, sectorIdx, pos, dir, kMaxProbe, moveSize);
        double dirClearance = wallHit.hitSolid ? wallHit.distance : kMaxProbe;

        // Also march along dir to catch fall-death entry or walkable ledge drop-off (>0.20u below).
        const double checkMax = std::min(dirClearance, kMaxProbe);
        for ( double d = kStep; d <= checkMax + 1e-6; d += kStep )
        {
            const TVector sample = pos + dir * d;
            const PortalRayHit stepHit = tracePortalMovementRay(level, sectorIdx, pos, dir, d, 0.0);
            const std::int32_t sampleSec = stepHit.endSector >= 0
                ? stepHit.endSector
                : findSectorAtPoint(level, sample, sectorIdx);
            if ( sampleSec < 0 || static_cast<std::size_t>(sampleSec) >= level.sectors.size() )
            {
                dirClearance = std::min(dirClearance, std::max(0.0, d - kStep));
                break;
            }
            const Sector& s = level.sectors[static_cast<std::size_t>(sampleSec)];
            if ( (s.flags & kSithSectorFallDeath) != 0 )
            {
                dirClearance = std::min(dirClearance, std::max(0.0, d - kStep));
                break;
            }
            if ( !hasWalkableFloorWithin(level, sampleSec, sample, kCoopRespawnFloorRayDepth) )
            {
                dirClearance = std::min(dirClearance, std::max(0.0, d - kStep));
                break;
            }
        }
        minClearance = std::min(minClearance, dirClearance);
    }
    return std::max(0.0, minClearance);
}

// Reproduces sithThing_FindCoopStartRingSpot (openjkdf2-coop/src/World/sithThing.c:1566-1652).
[[nodiscard]] bool findCoopStartRingSpot(
    const Level& level,
    const std::int32_t start0Sector,
    const TVector& start0Pos,
    const double moveSize,
    const std::size_t slotIdx,
    TVector& outPos) noexcept
{
    static constexpr std::array<double, 8> kCos8{
        1.0, 0.70710678, 0.0, -0.70710678, -1.0, -0.70710678, 0.0, 0.70710678
    };
    static constexpr std::array<double, 8> kSin8{
        0.0, 0.70710678, 1.0, 0.70710678, 0.0, -0.70710678, -1.0, -0.70710678
    };

    outPos = start0Pos;
    if ( start0Sector < 0 || static_cast<std::size_t>(start0Sector) >= level.sectors.size() || slotIdx == 0 )
    {
        return false;
    }
    const Sector& sec = level.sectors[static_cast<std::size_t>(start0Sector)];
    if ( (sec.flags & kSithSectorFallDeath) != 0 )
    {
        return false;
    }
    const TBox bbox = sectorCalcBBox(sec);
    const std::size_t ringPref = ((slotIdx - 1) / 8) % 3;
    const std::size_t angleBase = (slotIdx - 1) & 7;

    for ( std::size_t rTry = 0; rTry < 3; ++rTry )
    {
        const double rad = kCoopStartRingRadii[(ringPref + rTry) % 3];
        for ( std::size_t aTry = 0; aTry < 8; ++aTry )
        {
            const std::size_t angIdx = (angleBase + aTry) & 7;
            const TVector cand{
                start0Pos.x + kCos8[angIdx] * rad,
                start0Pos.y + kSin8[angIdx] * rad,
                start0Pos.z,
            };
            if ( cand.x - moveSize < bbox.x1 || cand.x + moveSize > bbox.x2
                || cand.y - moveSize < bbox.y1 || cand.y + moveSize > bbox.y2
                || cand.z < bbox.z1 - kEps || cand.z > bbox.z2 + kEps )
            {
                continue;
            }
            bool blocked = false;
            for ( const Surface& surf : sec.surfaces )
            {
                if ( surf.vertices.size() < 3 )
                {
                    continue;
                }
                const TVector n = effectiveInwardNormal(sec, surf);
                if ( n.LengthSqr() <= 1e-12 )
                {
                    continue;
                }
                const TVector v0 = sectorVertexVec(sec, surf.vertices[0]);
                const double dist = n.Dot(cand - v0);
                const double minClear = (std::abs(n.z) > 0.7) ? 0.0 : moveSize;
                if ( dist < minClear - kEps )
                {
                    blocked = true;
                    break;
                }
            }
            if ( !blocked && sectorContainsPointRobust(sec, cand) )
            {
                outPos = cand;
                return true;
            }
        }
    }
    return false;
}

[[nodiscard]] CoopRespawnProbeSite probeSafeRespawnSpot(
    const Level& level,
    const CoopAuditOptions& options,
    std::string kind,
    const std::int32_t thingIdx,
    const std::int32_t sectorIdx,
    const std::int32_t frameIdx,
    const TVector& pos,
    const double moveSize)
{
    CoopRespawnProbeSite site{};
    site.kind = std::move(kind);
    site.thing = thingIdx;
    site.sector = sectorIdx;
    site.frameIndex = frameIdx;
    site.position = pos;

    if ( sectorIdx < 0 || static_cast<std::size_t>(sectorIdx) >= level.sectors.size() )
    {
        return site;
    }
    const Sector& baseSec = level.sectors[static_cast<std::size_t>(sectorIdx)];
    site.anchorInFallDeath = (baseSec.flags & kSithSectorFallDeath) != 0;
    site.underwater = (baseSec.flags & SECF_Underwater) != 0;
    site.minWalkableLedgeClearance = computeWalkableLedgeClearance(level, sectorIdx, pos, moveSize);
    site.ledgeClearanceLow = site.minWalkableLedgeClearance < options.minWalkableLedgeClearance;

    for ( const auto& off : kCoopRespawnRingOffsets )
    {
        const TVector delta{ off[0], off[1], 0.0 };
        const double dist = delta.Length();
        const TVector unitDir = delta * (1.0 / dist);
        const PortalRayHit sweep = tracePortalMovementRay(level, sectorIdx, pos, unitDir, dist, moveSize);
        if ( sweep.hitSolid )
        {
            ++site.wallBlockedOffsets;
            continue;
        }
        const TVector cand = pos + delta;
        bool occupied = false;
        for ( std::size_t ti = 0; ti < level.things.size(); ++ti )
        {
            if ( static_cast<std::int32_t>(ti) == thingIdx )
            {
                continue;
            }
            const Thing& other = level.things[ti];
            const std::int32_t tflags = thingFlags(level, options.templates, other);
            if ( (tflags & TF_DISABLED) != 0 )
            {
                continue;
            }
            if ( !isActorThing(level, options.templates, other) && !isPlayerStartThing(level, options.templates, other) )
            {
                continue;
            }
            const double otherRadius = resolveMoveSize(level, options.templates, other);
            const double dx = other.x - cand.x;
            const double dy = other.y - cand.y;
            const double dz = std::abs(other.z - cand.z);
            if ( dz < 0.25 && (dx * dx + dy * dy) < (moveSize + otherRadius) * (moveSize + otherRadius) )
            {
                occupied = true;
                break;
            }
        }
        if ( occupied )
        {
            ++site.occupancyBlockedOffsets;
            continue;
        }

        const std::int32_t candSecIdx = sweep.endSector >= 0
            ? sweep.endSector
            : findSectorAtPoint(level, cand, sectorIdx);
        if ( candSecIdx < 0 || static_cast<std::size_t>(candSecIdx) >= level.sectors.size() )
        {
            ++site.wallBlockedOffsets;
            continue;
        }
        const Sector& candSec = level.sectors[static_cast<std::size_t>(candSecIdx)];
        if ( (candSec.flags & kSithSectorFallDeath) != 0 )
        {
            ++site.fallDeathBlockedOffsets;
            continue;
        }
        if ( !hasWalkableFloorWithin(level, candSecIdx, cand, kCoopRespawnFloorRayDepth) )
        {
            ++site.missingFloorOffsets;
            continue;
        }
        ++site.safeRingOffsets;
    }

    site.safe = !site.anchorInFallDeath && site.safeRingOffsets > 0;
    return site;
}

[[nodiscard]] std::optional<std::string> resolveCogSourceText(
    const CoopAuditOptions& options,
    const std::string& scriptName)
{
    for ( const auto& [name, text] : options.cogSources )
    {
        if ( sed::text::iequalsAscii(name, scriptName) )
        {
            return text;
        }
        // Also match basename against path
        const std::size_t slash = name.find_last_of("/\\");
        if ( slash != std::string::npos && sed::text::iequalsAscii(name.substr(slash + 1), scriptName) )
        {
            return text;
        }
    }
    if ( options.resources && !scriptName.empty() )
    {
        const std::array<std::string, 2> candidates{ "cog/" + scriptName, scriptName };
        for ( const std::string& candidate : candidates )
        {
            if ( auto bytes = options.resources->tryReadBinary(candidate, 4u << 20) )
            {
                return std::string(reinterpret_cast<const char*>(bytes->data()), bytes->size());
            }
        }
    }
    return std::nullopt;
}

[[nodiscard]] std::unordered_map<std::string, std::int32_t> extractCogIntSymbols(const std::string_view src)
{
    std::unordered_map<std::string, std::int32_t> symbols;
    bool inSymbols = false;
    std::size_t pos = 0;
    while ( pos < src.size() )
    {
        const std::size_t end = src.find('\n', pos);
        std::string line(src.substr(pos, end == std::string_view::npos ? src.size() - pos : end - pos));
        pos = end == std::string_view::npos ? src.size() : end + 1;
        sed::text::stripLineComments(line);
        const std::string trimmed = sed::text::trim(line);
        if ( trimmed.empty() )
        {
            continue;
        }
        if ( sed::text::iequalsAscii(trimmed, "symbols") )
        {
            inSymbols = true;
            continue;
        }
        if ( sed::text::iequalsAscii(trimmed, "end") || sed::text::iequalsAscii(trimmed, "code") )
        {
            if ( inSymbols )
            {
                break;
            }
            continue;
        }
        if ( !inSymbols )
        {
            continue;
        }
        const auto words = sed::text::splitWords(trimmed);
        if ( words.size() >= 2 && sed::text::iequalsAscii(words[0], "int") )
        {
            std::string rest;
            for ( std::size_t i = 1; i < words.size(); ++i )
            {
                if ( i > 1 ) rest.push_back(' ');
                rest.append(words[i]);
            }
            const std::size_t eq = rest.find('=');
            if ( eq != std::string::npos )
            {
                const std::string_view restView(rest);
                const std::string symName = sed::text::lowerAscii(sed::text::trimView(restView.substr(0, eq)));
                std::string_view rhs = sed::text::trimView(restView.substr(eq + 1));
                const std::size_t sp = rhs.find_first_of(" \t;");
                if ( sp != std::string_view::npos )
                {
                    rhs = rhs.substr(0, sp);
                }
                if ( const auto parsed = parseIntToken(rhs) )
                {
                    symbols[symName] = static_cast<std::int32_t>(*parsed);
                }
            }
        }
    }
    return symbols;
}

[[nodiscard]] std::optional<std::int32_t> resolveCogArgInt(
    std::string_view expr,
    const std::unordered_map<std::string, std::int32_t>& intSymbols)
{
    expr = sed::text::trimView(expr);
    if ( const auto direct = parseIntToken(expr) )
    {
        return static_cast<std::int32_t>(*direct);
    }
    const std::string lower = sed::text::lowerAscii(expr);
    if ( const auto it = intSymbols.find(lower); it != intSymbols.end() )
    {
        return it->second;
    }
    return std::nullopt;
}

void scanCogScriptBinWrites(
    const std::int32_t cogIdx,
    const std::string& scriptName,
    const std::string_view src,
    const bool isMots,
    std::vector<CoopGoalBinWrite>& outWrites)
{
    const auto intSymbols = extractCogIntSymbols(src);
    std::size_t pos = 0;
    while ( pos < src.size() )
    {
        const std::size_t end = src.find('\n', pos);
        std::string line(src.substr(pos, end == std::string_view::npos ? src.size() - pos : end - pos));
        pos = end == std::string_view::npos ? src.size() : end + 1;
        sed::text::stripLineComments(line);
        const std::string lower = sed::text::lowerAscii(line);

        const auto scanCall = [&](const std::string_view fnName, const bool isGoalFn)
        {
            std::size_t search = 0;
            while ( (search = lower.find(fnName, search)) != std::string::npos )
            {
                const std::size_t afterName = search + fnName.size();
                if ( search > 0 && (std::isalnum(static_cast<unsigned char>(lower[search - 1])) || lower[search - 1] == '_') )
                {
                    search = afterName;
                    continue;
                }
                std::size_t lp = afterName;
                while ( lp < lower.size() && std::isspace(static_cast<unsigned char>(lower[lp])) )
                {
                    ++lp;
                }
                if ( lp >= lower.size() || lower[lp] != '(' )
                {
                    search = afterName;
                    continue;
                }
                const std::size_t rp = lower.find(')', lp + 1);
                if ( rp == std::string::npos )
                {
                    break;
                }
                const std::string_view argList(line.data() + lp + 1, rp - (lp + 1));
                std::vector<std::string_view> args;
                std::size_t start = 0;
                while ( start <= argList.size() )
                {
                    const std::size_t comma = argList.find(',', start);
                    if ( comma == std::string_view::npos )
                    {
                        args.push_back(sed::text::trimView(argList.substr(start)));
                        break;
                    }
                    args.push_back(sed::text::trimView(argList.substr(start, comma - start)));
                    start = comma + 1;
                }
                if ( args.size() >= 3 )
                {
                    if ( const auto arg1 = resolveCogArgInt(args[1], intSymbols) )
                    {
                        CoopGoalBinWrite write{};
                        write.cog = cogIdx;
                        write.scriptName = scriptName;
                        if ( isGoalFn )
                        {
                            write.binIndex = kCoopGoalBinMin + *arg1;
                            const auto flags = resolveCogArgInt(args[2], intSymbols).value_or(0);
                            write.isGoalComplete = (flags & kCoopGoalCompleteFlag) != 0;
                            write.motsWeaponCollision = isCoopMotsGoalWeaponCollision(write.binIndex, isMots);
                            outWrites.push_back(std::move(write));
                        }
                        else
                        {
                            const std::int32_t bin = *arg1;
                            if ( (bin >= kCoopQuestBinMin && bin <= kCoopQuestBinMax)
                                || (bin >= kCoopGoalBinMin && bin <= kCoopGoalBinMax) )
                            {
                                write.binIndex = bin;
                                write.isQuestBin = (bin >= kCoopQuestBinMin && bin <= kCoopQuestBinMax);
                                if ( bin >= kCoopGoalBinMin && bin <= kCoopGoalBinMax )
                                {
                                    const auto flags = resolveCogArgInt(args[2], intSymbols).value_or(0);
                                    write.isGoalComplete = (flags & kCoopGoalCompleteFlag) != 0;
                                    write.motsWeaponCollision = isCoopMotsGoalWeaponCollision(bin, isMots);
                                }
                                outWrites.push_back(std::move(write));
                            }
                        }
                    }
                }
                search = rp + 1;
            }
        };

        scanCall("setgoalflags", true);
        scanCall("setinv", false);
        scanCall("changeinv", false);
        scanCall("setinvavailable", false);
    }
}

[[nodiscard]] std::vector<TVector> extractThingFrames(const Thing& thing)
{
    std::vector<TVector> frames;
    for ( const TplValue& val : thing.values )
    {
        if ( sed::text::iequalsAscii(val.name, "frame") )
        {
            double x = 0.0;
            double y = 0.0;
            double z = 0.0;
            double p = 0.0;
            double yaw = 0.0;
            double r = 0.0;
            if ( val.tryGetFrame(x, y, z, p, yaw, r) )
            {
                frames.push_back(TVector{ x, y, z });
            }
        }
    }
    return frames;
}

[[nodiscard]] double sectorMinFloorZ(const Sector& sec) noexcept
{
    double best = std::numeric_limits<double>::infinity();
    for ( const Surface& surf : sec.surfaces )
    {
        if ( surf.vertices.size() < 3 )
        {
            continue;
        }
        const TVector n = effectiveInwardNormal(sec, surf);
        if ( n.z > 0.7 && !isPassableForPlayer(surf) )
        {
            for ( const std::int32_t vIdx : surf.vertices )
            {
                best = std::min(best, sectorVertexVec(sec, vIdx).z);
            }
        }
    }
    if ( std::isfinite(best) )
    {
        return best;
    }
    return sectorCalcBBox(sec).z1;
}

[[nodiscard]] double surfaceMinZ(const Sector& sec, const Surface& surf) noexcept
{
    double best = std::numeric_limits<double>::infinity();
    for ( const std::int32_t vIdx : surf.vertices )
    {
        best = std::min(best, sectorVertexVec(sec, vIdx).z);
    }
    return std::isfinite(best) ? best : sectorCalcBBox(sec).z1;
}

[[nodiscard]] bool sectorsWithinHops(
    const Level& level,
    const std::int32_t startSec,
    const std::int32_t targetSec,
    const int maxHops)
{
    if ( startSec < 0 || targetSec < 0 )
    {
        return false;
    }
    if ( startSec == targetSec )
    {
        return true;
    }
    std::vector<int> dist(level.sectors.size(), -1);
    std::queue<std::int32_t> q;
    dist[static_cast<std::size_t>(startSec)] = 0;
    q.push(startSec);
    while ( !q.empty() )
    {
        const std::int32_t cur = q.front();
        q.pop();
        const int curDist = dist[static_cast<std::size_t>(cur)];
        if ( curDist >= maxHops )
        {
            continue;
        }
        for ( const Surface& surf : level.sectors[static_cast<std::size_t>(cur)].surfaces )
        {
            if ( !isPassableForPlayer(surf) )
            {
                continue;
            }
            const std::int32_t next = surf.adjoin->sector;
            if ( next < 0 || static_cast<std::size_t>(next) >= level.sectors.size() )
            {
                continue;
            }
            if ( next == targetSec )
            {
                return true;
            }
            if ( dist[static_cast<std::size_t>(next)] < 0 )
            {
                dist[static_cast<std::size_t>(next)] = curDist + 1;
                q.push(next);
            }
        }
    }
    return false;
}

void pushIssue(
    CoopAuditReport& report,
    const CoopIssueSeverity severity,
    std::string code,
    std::string message,
    const std::int32_t sector = -1,
    const std::int32_t thing = -1,
    const std::int32_t cog = -1)
{
    report.issues.push_back(CoopIssue{ severity, std::move(code), std::move(message), sector, thing, cog });
}

} // namespace

double computeCoopEnemyHealthScale(int numPlayers, const bool isBoss) noexcept
{
    if ( numPlayers <= 1 )
    {
        return 1.0;
    }
    if ( numPlayers > static_cast<int>(kCoopMaxSharedStarts) )
    {
        numPlayers = static_cast<int>(kCoopMaxSharedStarts);
    }
    const double extra = static_cast<double>(numPlayers - 1);
    return isBoss ? (1.0 + 0.50 * extra) : (1.0 + 0.20 * extra);
}

bool isCoopSharedQuestBin(const std::int32_t binIndex, const bool isMots) noexcept
{
    if ( binIndex >= kCoopQuestBinMin && binIndex <= kCoopQuestBinMax )
    {
        return true;
    }
    if ( binIndex == 70 || binIndex == 71 || binIndex == 99 )
    {
        return true;
    }
    if ( binIndex >= kCoopGoalBinMin && binIndex <= kCoopGoalBinMax )
    {
        if ( isMots && binIndex >= kCoopMotsWeaponBinMin && binIndex <= kCoopMotsWeaponBinMax )
        {
            return false;
        }
        return true;
    }
    return false;
}

bool isCoopMotsGoalWeaponCollision(const std::int32_t binIndex, const bool isMots) noexcept
{
    return isMots && binIndex >= kCoopMotsWeaponBinMin && binIndex <= kCoopMotsWeaponBinMax;
}

CoopAuditReport auditCoopReadiness(const Level& level, const CoopAuditOptions& options)
{
    CoopAuditReport report{};
    const bool isMots = (level.kind == ProjectType::MOTS);
    const double gravity = (level.header.gravity > 0.0 && std::isfinite(level.header.gravity))
        ? level.header.gravity
        : 4.0;

    // 1. Episode TYPE 1 check (JK_EPISODE_SINGLEPLAYER)
    if ( options.episode.has_value() )
    {
        report.episodeChecked = true;
        report.episodeType = options.episode->type;
        report.episodeTypeValid = (options.episode->type == 1);
        if ( !report.episodeTypeValid )
        {
            pushIssue(
                report,
                CoopIssueSeverity::Error,
                "coopEpisodeNotSinglePlayer",
                "episode.jk TYPE is " + std::to_string(options.episode->type)
                    + "; OpenJKDF2 Online Co-op Host UI requires TYPE 1 (JK_EPISODE_SINGLEPLAYER).");
        }
    }

    // 2. Thing-flag hygiene + inventory of starts, actors, quest items, doors, elevators
    report.thingFlags.totalThings = level.things.size();
    std::vector<std::int32_t> playerStarts;
    std::vector<std::int32_t> doorThings;
    std::vector<std::int32_t> elevatorThings;
    std::unordered_set<std::int32_t> elevatorSectors;
    std::vector<std::pair<std::int32_t, double>> friendlyActors;
    std::vector<std::int32_t> hostileActors;

    for ( std::size_t i = 0; i < level.things.size(); ++i )
    {
        const Thing& thing = level.things[i];
        const std::int32_t idx = static_cast<std::int32_t>(i);
        const std::int32_t tflags = thingFlags(level, options.templates, thing);
        const bool noEasy = (tflags & TF_NOEASY) != 0;
        const bool noMed = (tflags & TF_NOMEDIUM) != 0;
        const bool noHard = (tflags & TF_NOHARD) != 0;
        const bool noMulti = (tflags & TF_NOMULTI) != 0;
        const bool disabled = (tflags & TF_DISABLED) != 0;

        if ( noEasy ) ++report.thingFlags.noEasyCount;
        if ( noMed ) ++report.thingFlags.noMediumCount;
        if ( noHard ) ++report.thingFlags.noHardCount;
        if ( noMulti ) ++report.thingFlags.noMultiCount;
        if ( disabled ) ++report.thingFlags.disabledCount;

        if ( noEasy && noMed && noHard )
        {
            report.thingFlags.alwaysFilteredThings.push_back(idx);
            pushIssue(
                report,
                CoopIssueSeverity::Warning,
                "coopThingFilteredAllDifficulties",
                "Thing #" + std::to_string(idx) + " sets NOEASY|NOMED|NOHARD and never spawns on any difficulty.",
                thing.sector,
                idx);
        }

        const bool isStart = isPlayerStartThing(level, options.templates, thing);
        std::int32_t questBin = -1;
        const bool isQuest = isQuestPickupThing(level, options.templates, thing, questBin);
        const bool isActor = isActorThing(level, options.templates, thing);
        const std::int32_t actorFlags = isActor ? resolveActorFlags(level, options.templates, thing) : 0;
        const bool isBoss = isActor && ((actorFlags & kSithActorBoss) != 0);

        if ( (noEasy || noMed || noHard) && (isStart || isQuest || isBoss) )
        {
            report.thingFlags.difficultyFilteredCriticalThings.push_back(idx);
            pushIssue(
                report,
                CoopIssueSeverity::Warning,
                "coopDifficultyFilteredCriticalThing",
                "Critical co-op Thing #" + std::to_string(idx) + " (" + effectiveThingName(thing)
                    + ") carries difficulty filter flags (requires JKCP pre-load difficulty sync).",
                thing.sector,
                idx);
        }

        if ( isStart )
        {
            playerStarts.push_back(idx);
            if ( disabled )
            {
                report.thingFlags.disabledPlayerStarts.push_back(idx);
            }
        }

        if ( isQuest )
        {
            report.checkpoints.questPickupThings.push_back(idx);
        }

        if ( isActor && !disabled )
        {
            const double baseHp = resolveBaseHealth(level, options.templates, thing);
            const double alignment = resolveActorAlignment(level, options, thing, actorFlags);
            const bool isFriendly = (alignment > 0.0) || ((actorFlags & kSithActorNoTarget) != 0);

            if ( isBoss )
            {
                CoopScaledHealthEntry entry{};
                entry.thing = idx;
                entry.templateName = effectiveThingName(thing);
                entry.isBoss = true;
                entry.baseHealth = baseHp;
                entry.hp2Players = baseHp * computeCoopEnemyHealthScale(2, true);
                entry.hp4Players = baseHp * computeCoopEnemyHealthScale(4, true);
                entry.hp8Players = baseHp * computeCoopEnemyHealthScale(8, true);
                entry.hp16Players = baseHp * computeCoopEnemyHealthScale(16, true);
                report.checkpoints.bossActors.push_back(std::move(entry));
                hostileActors.push_back(idx);
            }
            else if ( !isFriendly )
            {
                CoopScaledHealthEntry entry{};
                entry.thing = idx;
                entry.templateName = effectiveThingName(thing);
                entry.isBoss = false;
                entry.baseHealth = baseHp;
                entry.hp2Players = baseHp * computeCoopEnemyHealthScale(2, false);
                entry.hp4Players = baseHp * computeCoopEnemyHealthScale(4, false);
                entry.hp8Players = baseHp * computeCoopEnemyHealthScale(8, false);
                entry.hp16Players = baseHp * computeCoopEnemyHealthScale(16, false);
                report.checkpoints.hostileActors.push_back(std::move(entry));
                hostileActors.push_back(idx);
            }
            else
            {
                friendlyActors.emplace_back(idx, alignment);
            }
        }

        const auto frames = extractThingFrames(thing);
        const bool isPathMover = thingMovesOnPath(level, options.templates, thing) || frames.size() >= 2;
        if ( isPathMover && frames.size() >= 2 )
        {
            double minZ = frames[0].z;
            double maxZ = frames[0].z;
            double maxHoriz = 0.0;
            for ( const TVector& f : frames )
            {
                minZ = std::min(minZ, f.z);
                maxZ = std::max(maxZ, f.z);
                const double dx = f.x - frames[0].x;
                const double dy = f.y - frames[0].y;
                maxHoriz = std::max(maxHoriz, std::sqrt(dx * dx + dy * dy));
            }
            const std::string tplLower = sed::text::lowerAscii(effectiveThingName(thing));
            if ( (maxZ - minZ) > 0.15
                || containsAsciiCaseInsensitive(tplLower, "elev")
                || containsAsciiCaseInsensitive(tplLower, "lift") )
            {
                elevatorThings.push_back(idx);
                if ( thing.sector >= 0 )
                {
                    elevatorSectors.insert(thing.sector);
                }
                for ( const TVector& f : frames )
                {
                    const std::int32_t fSec = findSectorAtPoint(level, f, thing.sector);
                    if ( fSec >= 0 )
                    {
                        elevatorSectors.insert(fSec);
                    }
                }
            }
            else if ( maxHoriz > 0.05 || containsAsciiCaseInsensitive(tplLower, "door") )
            {
                doorThings.push_back(idx);
            }
        }
    }

    // 3. sithThing_AddSharedStarts 32-player ring simulation around Start 0
    report.sharedStarts.authoredPlayerStarts = playerStarts.size();
    if ( playerStarts.empty() )
    {
        pushIssue(
            report,
            CoopIssueSeverity::Error,
            "coopMissingPlayerStart",
            "Level has no walkplayer start Thing for sithThing_AddSharedStarts.");
    }
    else
    {
        std::int32_t primaryIdx = playerStarts.front();
        bool foundEnabled = false;
        for ( const std::int32_t startIdx : playerStarts )
        {
            const std::int32_t tflags = thingFlags(
                level, options.templates, level.things[static_cast<std::size_t>(startIdx)]);
            if ( (tflags & TF_DISABLED) == 0 )
            {
                primaryIdx = startIdx;
                foundEnabled = true;
                break;
            }
        }
        if ( !foundEnabled )
        {
            pushIssue(
                report,
                CoopIssueSeverity::Error,
                "coopAllPlayerStartsDisabled",
                "Every walkplayer start carries SITH_TF_DISABLED (0x80000); Start 0 has no enabled entrance.",
                level.things[static_cast<std::size_t>(primaryIdx)].sector,
                primaryIdx);
        }

        const Thing& start0 = level.things[static_cast<std::size_t>(primaryIdx)];
        const TVector start0Pos{ start0.x, start0.y, start0.z };
        const std::int32_t start0Sec = (start0.sector >= 0
                && static_cast<std::size_t>(start0.sector) < level.sectors.size())
            ? start0.sector
            : findSectorAtPoint(level, start0Pos);
        const double moveSize = resolveMoveSize(level, options.templates, start0);

        report.sharedStarts.start0Thing = primaryIdx;
        report.sharedStarts.start0Sector = start0Sec;
        report.sharedStarts.start0Position = start0Pos;
        report.sharedStarts.start0MoveSize = moveSize;

        if ( start0Sec >= 0 && static_cast<std::size_t>(start0Sec) < level.sectors.size() )
        {
            report.sharedStarts.start0MinWallClearance = computeMinWallClearanceInsideSector(
                level.sectors[static_cast<std::size_t>(start0Sec)], start0Pos);
            report.sharedStarts.start0WalkableLedgeClearance = computeWalkableLedgeClearance(
                level, start0Sec, start0Pos, moveSize);
        }

        // Slot 0 = Start 0 itself
        report.sharedStarts.slots.push_back(CoopSharedStartSlot{
            0, primaryIdx, start0Sec, start0Pos, false, false, false
        });

        std::size_t slotCounter = 1;
        for ( const std::int32_t startIdx : playerStarts )
        {
            if ( startIdx == primaryIdx )
            {
                continue;
            }
            if ( report.sharedStarts.slots.size() >= kCoopMaxSharedStarts )
            {
                break;
            }
            const Thing& other = level.things[static_cast<std::size_t>(startIdx)];
            const std::int32_t tflags = thingFlags(level, options.templates, other);
            const bool isDisabledDev = (tflags & TF_DISABLED) != 0
                || !sed::text::iequalsAscii(effectiveThingName(other), effectiveThingName(start0));
            if ( isDisabledDev )
            {
                ++report.sharedStarts.disabledDevStartsRelocated;
                TVector ringPos = start0Pos;
                const bool placed = findCoopStartRingSpot(level, start0Sec, start0Pos, moveSize, slotCounter, ringPos);
                if ( placed )
                {
                    ++report.sharedStarts.placedRingSlots;
                }
                else
                {
                    ++report.sharedStarts.collapsedSlots;
                }
                report.sharedStarts.slots.push_back(CoopSharedStartSlot{
                    slotCounter, startIdx, start0Sec, ringPos, placed, true, !placed
                });
                ++slotCounter;
            }
            else
            {
                report.sharedStarts.slots.push_back(CoopSharedStartSlot{
                    slotCounter, startIdx, other.sector, TVector{ other.x, other.y, other.z }, false, false, false
                });
                ++slotCounter;
            }
        }

        while ( report.sharedStarts.slots.size() < kCoopMaxSharedStarts )
        {
            const std::size_t sIdx = report.sharedStarts.slots.size();
            TVector ringPos = start0Pos;
            const bool placed = findCoopStartRingSpot(level, start0Sec, start0Pos, moveSize, sIdx, ringPos);
            if ( placed )
            {
                ++report.sharedStarts.placedRingSlots;
            }
            else
            {
                ++report.sharedStarts.collapsedSlots;
            }
            report.sharedStarts.slots.push_back(CoopSharedStartSlot{
                sIdx, primaryIdx, start0Sec, ringPos, placed, false, !placed
            });
        }

        if ( report.sharedStarts.disabledDevStartsRelocated > 0 )
        {
            pushIssue(
                report,
                CoopIssueSeverity::Info,
                "coopDisabledDevStartsRelocated",
                std::to_string(report.sharedStarts.disabledDevStartsRelocated)
                    + " SITH_TF_DISABLED/non-primary walkplayer start(s) will be relocated to Start 0's ring.",
                start0Sec,
                primaryIdx);
        }
        if ( report.sharedStarts.collapsedSlots > 0 )
        {
            pushIssue(
                report,
                CoopIssueSeverity::Warning,
                "coopStartRingCollapsed",
                std::to_string(report.sharedStarts.collapsedSlots)
                    + " of 31 companion shared-start slot(s) collapsed onto Start 0 due to tight Start 0 sector geometry.",
                start0Sec,
                primaryIdx);
        }
        if ( report.sharedStarts.start0WalkableLedgeClearance < options.minWalkableLedgeClearance )
        {
            pushIssue(
                report,
                CoopIssueSeverity::Warning,
                "coopLowLedgeClearance",
                "Start 0 walkable ledge/wall clearance ("
                    + std::to_string(report.sharedStarts.start0WalkableLedgeClearance)
                    + "u) is below the 0.30u co-op safe-respawn floor radius.",
                start0Sec,
                primaryIdx);
        }
    }

    // 4. jkCoop_FindSafeRespawnSpot probes at spawns, bosses, checkpoints, doors, and elevator landings
    for ( const std::int32_t startIdx : playerStarts )
    {
        const Thing& t = level.things[static_cast<std::size_t>(startIdx)];
        const std::int32_t tflags = thingFlags(level, options.templates, t);
        if ( (tflags & TF_DISABLED) != 0 && startIdx != report.sharedStarts.start0Thing )
        {
            continue;
        }
        const TVector p{ t.x, t.y, t.z };
        const std::int32_t sec = (t.sector >= 0 && static_cast<std::size_t>(t.sector) < level.sectors.size())
            ? t.sector
            : findSectorAtPoint(level, p);
        report.respawnProbes.push_back(probeSafeRespawnSpot(
            level, options, "spawn", startIdx, sec, -1, p, resolveMoveSize(level, options.templates, t)));
    }
    for ( const CoopScaledHealthEntry& boss : report.checkpoints.bossActors )
    {
        const Thing& t = level.things[static_cast<std::size_t>(boss.thing)];
        const TVector p{ t.x, t.y, t.z };
        const std::int32_t sec = (t.sector >= 0 && static_cast<std::size_t>(t.sector) < level.sectors.size())
            ? t.sector
            : findSectorAtPoint(level, p);
        report.respawnProbes.push_back(probeSafeRespawnSpot(
            level, options, "boss", boss.thing, sec, -1, p, kCoopDefaultMoveSize));
    }
    for ( const std::int32_t questIdx : report.checkpoints.questPickupThings )
    {
        const Thing& t = level.things[static_cast<std::size_t>(questIdx)];
        const TVector p{ t.x, t.y, t.z };
        const std::int32_t sec = (t.sector >= 0 && static_cast<std::size_t>(t.sector) < level.sectors.size())
            ? t.sector
            : findSectorAtPoint(level, p);
        report.respawnProbes.push_back(probeSafeRespawnSpot(
            level, options, "checkpoint", questIdx, sec, -1, p, kCoopDefaultMoveSize));
    }
    for ( const std::int32_t doorIdx : doorThings )
    {
        const Thing& t = level.things[static_cast<std::size_t>(doorIdx)];
        const TVector p{ t.x, t.y, t.z };
        const std::int32_t sec = (t.sector >= 0 && static_cast<std::size_t>(t.sector) < level.sectors.size())
            ? t.sector
            : findSectorAtPoint(level, p);
        report.respawnProbes.push_back(probeSafeRespawnSpot(
            level, options, "door", doorIdx, sec, -1, p, kCoopDefaultMoveSize));
    }
    for ( const std::int32_t elevIdx : elevatorThings )
    {
        const Thing& t = level.things[static_cast<std::size_t>(elevIdx)];
        const auto frames = extractThingFrames(t);
        for ( std::size_t fi = 0; fi < frames.size(); ++fi )
        {
            const std::int32_t sec = findSectorAtPoint(level, frames[fi], t.sector);
            report.respawnProbes.push_back(probeSafeRespawnSpot(
                level, options, "elevator", elevIdx, sec, static_cast<std::int32_t>(fi), frames[fi], kCoopDefaultMoveSize));
        }
    }

    for ( const CoopRespawnProbeSite& probe : report.respawnProbes )
    {
        if ( !probe.safe )
        {
            pushIssue(
                report,
                probe.kind == "spawn" ? CoopIssueSeverity::Error : CoopIssueSeverity::Warning,
                "coopUnsafeRespawnSite",
                "jkCoop_FindSafeRespawnSpot found 0 safe 0.22u ring spots at " + probe.kind + " Thing #"
                    + std::to_string(probe.thing) + " (wallBlocked=" + std::to_string(probe.wallBlockedOffsets)
                    + ", fallDeath=" + std::to_string(probe.fallDeathBlockedOffsets)
                    + ", missingFloor=" + std::to_string(probe.missingFloorOffsets) + ").",
                probe.sector,
                probe.thing);
        }
        else if ( probe.ledgeClearanceLow && probe.kind != "spawn" )
        {
            pushIssue(
                report,
                CoopIssueSeverity::Warning,
                "coopLowLedgeClearance",
                "Low walkable ledge clearance (" + std::to_string(probe.minWalkableLedgeClearance)
                    + "u < 0.30u) at " + probe.kind + " Thing #" + std::to_string(probe.thing) + ".",
                probe.sector,
                probe.thing);
        }
    }

    // 5. COG script audit: GOAL_COMPLETE / quest bin writes + MotS 120..140 collision + one-way doors + elevator switches
    std::unordered_map<std::int32_t, std::size_t> elevatorTriggerCounts;
    for ( const std::int32_t elevIdx : elevatorThings )
    {
        elevatorTriggerCounts[elevIdx] = 0;
    }

    for ( std::size_t ci = 0; ci < level.cogs.size(); ++ci )
    {
        const Cog& cog = level.cogs[ci];
        const std::int32_t cogIdx = static_cast<std::int32_t>(ci);
        const auto srcOpt = resolveCogSourceText(options, cog.name);
        if ( srcOpt.has_value() )
        {
            scanCogScriptBinWrites(cogIdx, cog.name, *srcOpt, isMots, report.checkpoints.binWrites);
        }

        // Count trigger surfaces/sectors/switch-things referenced by this COG
        std::size_t triggerBindings = 0;
        std::vector<std::int32_t> referencedThings;
        for ( const CogValue& val : cog.values )
        {
            if ( val.cogType == CogType::thing && val.intValue >= 0 )
            {
                referencedThings.push_back(val.intValue);
                if ( containsAsciiCaseInsensitive(val.name, "switch")
                    || containsAsciiCaseInsensitive(val.name, "button")
                    || containsAsciiCaseInsensitive(val.name, "call") )
                {
                    ++triggerBindings;
                }
            }
            else if ( val.cogType == CogType::surface || val.cogType == CogType::sec )
            {
                ++triggerBindings;
            }
        }

        const bool isDoorCog = containsAsciiCaseInsensitive(cog.name, "door");
        if ( isDoorCog && triggerBindings == 1 )
        {
            report.softlocks.oneWayDoorCogs.push_back(cogIdx);
            pushIssue(
                report,
                CoopIssueSeverity::Warning,
                "coopOneWayDoor",
                "Door COG #" + std::to_string(cogIdx) + " (" + cog.name
                    + ") binds only one trigger/switch surface and may strand co-op teammates on the far side.",
                -1,
                -1,
                cogIdx);
        }

        for ( const std::int32_t refThing : referencedThings )
        {
            if ( auto it = elevatorTriggerCounts.find(refThing); it != elevatorTriggerCounts.end() )
            {
                it->second += triggerBindings;
            }
        }
    }

    for ( const CoopGoalBinWrite& bw : report.checkpoints.binWrites )
    {
        if ( bw.motsWeaponCollision )
        {
            ++report.checkpoints.motsWeaponBinCollisions;
            pushIssue(
                report,
                CoopIssueSeverity::Error,
                "coopMotsGoalWeaponBinCollision",
                "COG #" + std::to_string(bw.cog) + " (" + bw.scriptName + ") writes goal bin "
                    + std::to_string(bw.binIndex) + " which collides with MotS weapon bins 120..140 and is NOT synced in Co-op.",
                -1,
                -1,
                bw.cog);
        }
    }

    for ( const std::int32_t elevIdx : elevatorThings )
    {
        if ( elevatorTriggerCounts[elevIdx] < 2 )
        {
            report.softlocks.elevatorsMissingCallSwitch.push_back(elevIdx);
            pushIssue(
                report,
                CoopIssueSeverity::Warning,
                "coopElevatorMissingCallSwitch",
                "Elevator Thing #" + std::to_string(elevIdx) + " (" + effectiveThingName(level.things[static_cast<std::size_t>(elevIdx)])
                    + ") has fewer than 2 call-switch/adjoin COG triggers and can strand respawning co-op teammates.",
                level.things[static_cast<std::size_t>(elevIdx)].sector,
                elevIdx);
        }
    }

    // 6. Deep lethal pits missing SITH_SECTOR_FALLDEATH (0x40)
    const FallParameters fallParams{ gravity, 0.5, 0.02 };
    for ( std::size_t si = 0; si < level.sectors.size(); ++si )
    {
        const Sector& sec = level.sectors[si];
        const std::int32_t secIdx = static_cast<std::int32_t>(si);
        if ( (sec.flags & SECF_Underwater) != 0 )
        {
            continue;
        }
        const double floorZ = sectorMinFloorZ(sec);
        double maxDrop = 0.0;
        bool hasWalkOutExit = (elevatorSectors.find(secIdx) != elevatorSectors.end());

        // Check incoming portals from other sectors to find the highest drop into this sector.
        for ( std::size_t ni = 0; ni < level.sectors.size(); ++ni )
        {
            if ( ni == si )
            {
                continue;
            }
            const Sector& neighbor = level.sectors[ni];
            const double neighborFloorZ = sectorMinFloorZ(neighbor);
            for ( const Surface& nSurf : neighbor.surfaces )
            {
                if ( !isPassableForPlayer(nSurf) || nSurf.adjoin->sector != secIdx )
                {
                    continue;
                }
                const double entryZ = std::max(neighborFloorZ, surfaceMinZ(neighbor, nSurf));
                if ( entryZ > floorZ )
                {
                    maxDrop = std::max(maxDrop, entryZ - floorZ);
                }
            }
        }

        // Check outgoing passable portals near this sector's floor (climbable walk-out exit).
        for ( const Surface& surf : sec.surfaces )
        {
            if ( !isPassableForPlayer(surf) )
            {
                continue;
            }
            const std::int32_t destIdx = surf.adjoin->sector;
            if ( destIdx < 0 || static_cast<std::size_t>(destIdx) >= level.sectors.size() )
            {
                continue;
            }
            const double portalBottomZ = surfaceMinZ(sec, surf);
            const double destFloorZ = sectorMinFloorZ(level.sectors[static_cast<std::size_t>(destIdx)]);
            if ( portalBottomZ <= floorZ + 0.35 && destFloorZ <= floorZ + 0.35 )
            {
                hasWalkOutExit = true;
            }
        }

        if ( maxDrop > 0.0 )
        {
            const double impactSpeed = fallImpactSpeed(maxDrop, fallParams);
            const double damage = fallDamageAtSpeed(impactSpeed);
            if ( damage >= options.lethalFallDamageThreshold )
            {
                const bool hasFlag = (sec.flags & kSithSectorFallDeath) != 0;
                if ( !hasFlag )
                {
                    report.softlocks.untaggedLethalPits.push_back(CoopLethalPit{
                        secIdx, maxDrop, impactSpeed, damage, false, hasWalkOutExit
                    });
                    pushIssue(
                        report,
                        CoopIssueSeverity::Warning,
                        "coopUntaggedLethalPit",
                        "Sector #" + std::to_string(secIdx) + " has a lethal " + std::to_string(maxDrop)
                            + "u drop (" + std::to_string(damage)
                            + " fall damage) without SITH_SECTOR_FALLDEATH (0x40); jkCoop checkpoints/respawns will not treat it as a kill pit.",
                        secIdx);
                }
            }
        }
    }

    // 7. Neutral/friendly actors (alignment > 0 or SITH_AF_NOTARGET) in combat areas (-1 kill penalty)
    for ( const auto& [fIdx, fAlign] : friendlyActors )
    {
        const Thing& fThing = level.things[static_cast<std::size_t>(fIdx)];
        const std::int32_t fFlags = resolveActorFlags(level, options.templates, fThing);
        double bestDist = std::numeric_limits<double>::infinity();
        std::int32_t bestHostile = -1;
        for ( const std::int32_t hIdx : hostileActors )
        {
            const Thing& hThing = level.things[static_cast<std::size_t>(hIdx)];
            const double dx = fThing.x - hThing.x;
            const double dy = fThing.y - hThing.y;
            const double dz = fThing.z - hThing.z;
            const double dist = std::sqrt(dx * dx + dy * dy + dz * dz);
            const bool sameOrAdjacent = (fThing.sector == hThing.sector)
                || (dist <= 5.0 && sectorsWithinHops(level, fThing.sector, hThing.sector, 1));
            if ( sameOrAdjacent && dist < bestDist )
            {
                bestDist = dist;
                bestHostile = hIdx;
            }
        }
        if ( bestHostile >= 0 )
        {
            report.softlocks.friendlyCombatHazards.push_back(CoopFriendlyCombatHazard{
                fIdx,
                effectiveThingName(fThing),
                fThing.sector,
                fAlign,
                (fFlags & kSithActorNoTarget) != 0,
                bestHostile,
                bestDist,
            });
            pushIssue(
                report,
                CoopIssueSeverity::Warning,
                "coopFriendlyInCombatArea",
                "Friendly/NOTARGET actor #" + std::to_string(fIdx) + " (" + effectiveThingName(fThing)
                    + ") is in combat proximity to hostile #" + std::to_string(bestHostile)
                    + " and triggers a -1 co-op kill penalty if caught in crossfire.",
                fThing.sector,
                fIdx);
        }
    }

    // Deterministic sort of issues by (severity desc, code, sector, thing, cog)
    std::sort(report.issues.begin(), report.issues.end(),
        [](const CoopIssue& a, const CoopIssue& b)
        {
            if ( a.severity != b.severity ) return static_cast<int>(a.severity) > static_cast<int>(b.severity);
            if ( a.code != b.code ) return a.code < b.code;
            if ( a.sector != b.sector ) return a.sector < b.sector;
            if ( a.thing != b.thing ) return a.thing < b.thing;
            if ( a.cog != b.cog ) return a.cog < b.cog;
            return a.message < b.message;
        });

    for ( const CoopIssue& issue : report.issues )
    {
        if ( issue.severity == CoopIssueSeverity::Error ) ++report.errorCount;
        else if ( issue.severity == CoopIssueSeverity::Warning ) ++report.warningCount;
        else ++report.infoCount;
    }
    report.ready = (report.errorCount == 0);
    return report;
}

CoopRepairReport repairCoopReadiness(Level& level, const CoopRepairOptions& options)
{
    CoopRepairReport repair{};
    CoopAuditOptions auditOpts{};
    auditOpts.templates = options.templates;
    auditOpts.resources = options.resources;
    auditOpts.minWalkableLedgeClearance = options.minWalkableLedgeClearance;
    auditOpts.lethalFallDamageThreshold = options.lethalFallDamageThreshold;

    const CoopAuditReport before = auditCoopReadiness(level, auditOpts);

    // 1. Non-destructively tag verified lethal deep pits without walk-out exits with SITH_SECTOR_FALLDEATH (0x40)
    if ( options.tagLethalPits )
    {
        for ( const CoopLethalPit& pit : before.softlocks.untaggedLethalPits )
        {
            if ( !pit.hasWalkOutExit && pit.fallDamage >= options.lethalFallDamageThreshold
                && pit.sector >= 0 && static_cast<std::size_t>(pit.sector) < level.sectors.size() )
            {
                Sector& sec = level.sectors[static_cast<std::size_t>(pit.sector)];
                if ( (sec.flags & kSithSectorFallDeath) == 0 )
                {
                    sec.flags |= kSithSectorFallDeath;
                    repair.taggedFallDeathSectors.push_back(pit.sector);
                    ++repair.totalChanges;
                }
            }
        }
    }

    // 2. Widen cramped Start 0 clearance strictly within its existing sector
    if ( options.widenStart0Clearance && before.sharedStarts.start0Thing >= 0
        && before.sharedStarts.start0Sector >= 0
        && static_cast<std::size_t>(before.sharedStarts.start0Sector) < level.sectors.size()
        && before.sharedStarts.start0WalkableLedgeClearance < options.minWalkableLedgeClearance )
    {
        const std::int32_t tIdx = before.sharedStarts.start0Thing;
        const std::int32_t sIdx = before.sharedStarts.start0Sector;
        Thing& start0 = level.things[static_cast<std::size_t>(tIdx)];
        const Sector& sec = level.sectors[static_cast<std::size_t>(sIdx)];
        const TBox bbox = sectorCalcBBox(sec);
        const TVector oldPos{ start0.x, start0.y, start0.z };
        const double moveSize = before.sharedStarts.start0MoveSize;
        const double oldClearance = before.sharedStarts.start0WalkableLedgeClearance;

        TVector bestPos = oldPos;
        double bestClearance = oldClearance;
        std::size_t bestSafeRing = 0;

        auto evaluateCandidate = [&](const TVector& cand)
        {
            if ( !sectorContainsPointRobust(sec, cand) )
            {
                return;
            }
            if ( !hasWalkableFloorWithin(level, sIdx, cand, kCoopRespawnFloorRayDepth) )
            {
                return;
            }
            const double clearance = computeWalkableLedgeClearance(level, sIdx, cand, moveSize);
            const auto probe = probeSafeRespawnSpot(level, auditOpts, "spawn", tIdx, sIdx, -1, cand, moveSize);
            if ( clearance > bestClearance + 1e-4
                || (std::abs(clearance - bestClearance) <= 1e-4 && probe.safeRingOffsets > bestSafeRing) )
            {
                bestClearance = clearance;
                bestSafeRing = probe.safeRingOffsets;
                bestPos = cand;
            }
        };

        // Evaluate sector XY center first, then a deterministic 9x9 interior grid.
        const TVector center = sectorCalcCenter(sec);
        evaluateCandidate(TVector{ center.x, center.y, oldPos.z });
        constexpr int kGrid = 9;
        for ( int gx = 1; gx < kGrid; ++gx )
        {
            const double fx = static_cast<double>(gx) / static_cast<double>(kGrid);
            const double cx = bbox.x1 + (bbox.x2 - bbox.x1) * fx;
            for ( int gy = 1; gy < kGrid; ++gy )
            {
                const double fy = static_cast<double>(gy) / static_cast<double>(kGrid);
                const double cy = bbox.y1 + (bbox.y2 - bbox.y1) * fy;
                evaluateCandidate(TVector{ cx, cy, oldPos.z });
            }
        }

        if ( bestClearance > oldClearance + 1e-4 )
        {
            repair.start0Repositioned = true;
            repair.start0Thing = tIdx;
            repair.start0Sector = sIdx;
            repair.oldStart0Position = oldPos;
            repair.newStart0Position = bestPos;
            repair.oldStart0Clearance = oldClearance;
            repair.newStart0Clearance = bestClearance;
            start0.x = bestPos.x;
            start0.y = bestPos.y;
            start0.z = bestPos.z;
            ++repair.totalChanges;
        }
    }

    repair.afterAudit = auditCoopReadiness(level, auditOpts);
    return repair;
}

} // namespace sed::level
