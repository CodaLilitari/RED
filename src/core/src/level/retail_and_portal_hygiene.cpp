#include "sed/level/retail_and_portal_hygiene.hpp"

#include "sed/assets/cog_schema.hpp"
#include "sed/assets/mat.hpp"
#include "sed/level/cog_bindings.hpp"
#include "sed/level/cog_wiring_overlay.hpp"
#include "sed/level/shared_openings.hpp"
#include "sed/text.hpp"
#include "sed/values.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <limits>
#include <map>
#include <queue>
#include <set>
#include <sstream>
#include <unordered_map>
#include <unordered_set>

namespace sed::level
{
namespace
{

constexpr std::int32_t kSkyFlagsMask = SF_SkyHorizon | SF_SkyCeiling; // 0x600

bool isValidSurface(const Level& level, const SurfaceRef ref) noexcept
{
    return ref.sector >= 0
        && static_cast<std::size_t>(ref.sector) < level.sectors.size()
        && ref.surface >= 0
        && static_cast<std::size_t>(ref.surface) < level.sectors[static_cast<std::size_t>(ref.sector)].surfaces.size();
}

std::vector<SurfaceRef> buildGlobalToSurfaceRef(const Level& level)
{
    std::vector<SurfaceRef> out{};
    for ( std::size_t s = 0; s < level.sectors.size(); ++s )
    {
        for ( std::size_t f = 0; f < level.sectors[s].surfaces.size(); ++f )
        {
            out.push_back(SurfaceRef{ static_cast<std::int32_t>(s), static_cast<std::int32_t>(f) });
        }
    }
    return out;
}

std::vector<TVector> extractSurfacePolygon(const Sector& sec, const Surface& surf, const double zOffset = 0.0)
{
    std::vector<TVector> poly{};
    poly.reserve(surf.vertices.size());
    for ( const std::int32_t vi : surf.vertices )
    {
        if ( vi >= 0 && static_cast<std::size_t>(vi) < sec.vertices.size() )
        {
            const Vertex& v = sec.vertices[static_cast<std::size_t>(vi)];
            poly.push_back(TVector{ v.x, v.y, v.z + zOffset });
        }
    }
    return poly;
}

double pointToSegmentDistSqr(const TVector& p, const TVector& a, const TVector& b) noexcept
{
    const TVector ab = b - a;
    const double len2 = ab.LengthSqr();
    if ( len2 <= 1e-18 )
    {
        return p.DistanceSqr(a);
    }
    const double t = std::clamp((p - a).Dot(ab) / len2, 0.0, 1.0);
    const TVector closest = a + ab.Scaled(t);
    return p.DistanceSqr(closest);
}

double segmentToSegmentDistSqr(const TVector& p1, const TVector& q1, const TVector& p2, const TVector& q2) noexcept
{
    const TVector d1 = q1 - p1;
    const TVector d2 = q2 - p2;
    const TVector r = p1 - p2;
    const double a = d1.LengthSqr();
    const double e = d2.LengthSqr();
    const double f = d2.Dot(r);

    double s = 0.0;
    double t = 0.0;
    if ( a <= 1e-18 && e <= 1e-18 )
    {
        return r.LengthSqr();
    }
    if ( a <= 1e-18 )
    {
        t = std::clamp(f / e, 0.0, 1.0);
    }
    else
    {
        const double c = d1.Dot(r);
        if ( e <= 1e-18 )
        {
            s = std::clamp(-c / a, 0.0, 1.0);
        }
        else
        {
            const double b = d1.Dot(d2);
            const double denom = a * e - b * b;
            if ( denom > 1e-18 )
            {
                s = std::clamp((b * f - c * e) / denom, 0.0, 1.0);
            }
            t = (b * s + f) / e;
            if ( t < 0.0 )
            {
                t = 0.0;
                s = std::clamp(-c / a, 0.0, 1.0);
            }
            else if ( t > 1.0 )
            {
                t = 1.0;
                s = std::clamp((b - c) / a, 0.0, 1.0);
            }
        }
    }
    const TVector c1 = p1 + d1.Scaled(s);
    const TVector c2 = p2 + d2.Scaled(t);
    return c1.DistanceSqr(c2);
}

bool pointInsideConvexPolygon3D(const TVector& pt, const std::vector<TVector>& poly, const TVector& normal) noexcept
{
    if ( poly.size() < 3u )
    {
        return false;
    }
    int sign = 0;
    for ( std::size_t i = 0; i < poly.size(); ++i )
    {
        const TVector& a = poly[i];
        const TVector& b = poly[(i + 1u) % poly.size()];
        const double crossVal = (b - a).Cross(pt - a).Dot(normal);
        if ( std::abs(crossVal) <= 1e-9 )
        {
            continue;
        }
        const int curSign = crossVal > 0.0 ? 1 : -1;
        if ( sign == 0 )
        {
            sign = curSign;
        }
        else if ( sign != curSign )
        {
            return false;
        }
    }
    return true;
}

double pointToConvexPolygonDistSqr(const TVector& pt, const std::vector<TVector>& poly) noexcept
{
    if ( poly.empty() )
    {
        return std::numeric_limits<double>::infinity();
    }
    if ( poly.size() == 1u )
    {
        return pt.DistanceSqr(poly[0]);
    }
    if ( poly.size() == 2u )
    {
        return pointToSegmentDistSqr(pt, poly[0], poly[1]);
    }

    // Compute unit plane normal of convex polygon
    TVector n{};
    for ( std::size_t i = 0; i < poly.size(); ++i )
    {
        const TVector& cur = poly[i];
        const TVector& nxt = poly[(i + 1u) % poly.size()];
        n.x += (cur.y - nxt.y) * (cur.z + nxt.z);
        n.y += (cur.z - nxt.z) * (cur.x + nxt.x);
        n.z += (cur.x - nxt.x) * (cur.y + nxt.y);
    }
    const double nLen = n.Length();
    if ( nLen > 1e-12 )
    {
        n = n.Scaled(1.0 / nLen);
        const double signedDist = (pt - poly[0]).Dot(n);
        const TVector proj = pt - n.Scaled(signedDist);
        if ( pointInsideConvexPolygon3D(proj, poly, n) )
        {
            return signedDist * signedDist;
        }
    }

    double best = std::numeric_limits<double>::infinity();
    for ( std::size_t i = 0; i < poly.size(); ++i )
    {
        best = std::min(best, pointToSegmentDistSqr(pt, poly[i], poly[(i + 1u) % poly.size()]));
    }
    return best;
}

double convexPolygonDistance3D(const std::vector<TVector>& polyA, const std::vector<TVector>& polyB) noexcept
{
    double best2 = std::numeric_limits<double>::infinity();
    for ( const TVector& a : polyA )
    {
        best2 = std::min(best2, pointToConvexPolygonDistSqr(a, polyB));
    }
    for ( const TVector& b : polyB )
    {
        best2 = std::min(best2, pointToConvexPolygonDistSqr(b, polyA));
    }
    for ( std::size_t i = 0; i < polyA.size(); ++i )
    {
        const TVector& a0 = polyA[i];
        const TVector& a1 = polyA[(i + 1u) % polyA.size()];
        for ( std::size_t j = 0; j < polyB.size(); ++j )
        {
            const TVector& b0 = polyB[j];
            const TVector& b1 = polyB[(j + 1u) % polyB.size()];
            best2 = std::min(best2, segmentToSegmentDistSqr(a0, a1, b0, b1));
        }
    }
    return std::sqrt(std::max(0.0, best2));
}

bool isPlayableWalkFloor(const Surface& surf) noexcept
{
    if ( surf.adjoin.has_value() || surf.vertices.size() < 3u )
    {
        return false;
    }
    return surf.normal.z > 0.80 || ((surf.surfaceFlags & SF_Floor) != 0 && surf.normal.z > 0.50);
}

std::vector<bool> computeReachableSectors(const Level& level)
{
    const std::size_t nSec = level.sectors.size();
    std::vector<bool> reachable(nSec, false);
    std::queue<std::int32_t> q{};

    for ( const Thing& th : level.things )
    {
        if ( th.sector >= 0 && static_cast<std::size_t>(th.sector) < nSec )
        {
            const std::string low = sed::text::lowerAscii(th.templateName);
            if ( low.find("player") != std::string::npos )
            {
                if ( !reachable[static_cast<std::size_t>(th.sector)] )
                {
                    reachable[static_cast<std::size_t>(th.sector)] = true;
                    q.push(th.sector);
                }
            }
        }
    }

    // If no walkplayer is placed yet, treat all non-DoNotExport sectors as candidate playable rooms.
    if ( q.empty() )
    {
        for ( std::size_t s = 0; s < nSec; ++s )
        {
            if ( (level.sectors[s].editorFlags & EF_DoNotExport) == 0u )
            {
                reachable[s] = true;
            }
        }
        return reachable;
    }

    while ( !q.empty() )
    {
        const std::int32_t cur = q.front();
        q.pop();
        for ( const Surface& surf : level.sectors[static_cast<std::size_t>(cur)].surfaces )
        {
            if ( !surf.adjoin.has_value() )
            {
                continue;
            }
            if ( (surf.adjoinFlags & SAF_Move) == 0 || (surf.adjoinFlags & SAF_NoPlayerMove) != 0 )
            {
                continue;
            }
            const std::int32_t nxt = surf.adjoin->sector;
            if ( nxt >= 0 && static_cast<std::size_t>(nxt) < nSec && !reachable[static_cast<std::size_t>(nxt)] )
            {
                reachable[static_cast<std::size_t>(nxt)] = true;
                q.push(nxt);
            }
        }
    }
    return reachable;
}

bool isIdentStart(const char c) noexcept
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

bool isIdentChar(const char c) noexcept
{
    return isIdentStart(c) || (c >= '0' && c <= '9');
}

// Replaces comments and quoted literals with spaces while preserving line breaks.
std::string scrubCommentsAndStrings(const std::string_view src)
{
    std::string out(src);
    std::size_t i = 0;
    while ( i < src.size() )
    {
        const char ch = src[i];
        if ( ch == '"' || ch == '\'' )
        {
            std::size_t end = i + 1u;
            bool closed = false;
            while ( end < src.size() )
            {
                if ( src[end] == '\\' )
                {
                    end += 2u;
                    continue;
                }
                if ( src[end] == ch )
                {
                    closed = true;
                    break;
                }
                if ( src[end] == '\n' )
                {
                    break;
                }
                ++end;
            }
            if ( closed )
            {
                for ( std::size_t k = i; k <= end; ++k )
                {
                    if ( out[k] != '\n' ) out[k] = ' ';
                }
                i = end + 1u;
                continue;
            }
        }
        if ( ch == '#' || (ch == '/' && i + 1u < src.size() && src[i + 1u] == '/') )
        {
            std::size_t end = i;
            while ( end < src.size() && src[end] != '\n' )
            {
                out[end] = ' ';
                ++end;
            }
            i = end;
            continue;
        }
        ++i;
    }
    return out;
}

} // namespace

std::vector<UnreachableSurfaceIssue> lintUnreachableActivatedSurfaces(
    const Level& level,
    const double maxUseReach,
    const double eyeHeightAboveFloor,
    const assets::ResourceLocator* const resources)
{
    std::vector<UnreachableSurfaceIssue> issues{};
    if ( level.sectors.empty() || !(maxUseReach > 0.0) || !std::isfinite(maxUseReach) )
    {
        return issues;
    }

    const auto globalToRef = buildGlobalToSurfaceRef(level);
    const auto reachableSectors = computeReachableSectors(level);

    struct CandidateSwitch
    {
        SurfaceRef ref{};
        std::int32_t cogIndex{ -1 };
        std::string cogName{};
    };
    std::map<std::pair<std::int32_t, std::int32_t>, CandidateSwitch> candidates{};

    for ( std::size_t cIdx = 0; cIdx < level.cogs.size(); ++cIdx )
    {
        const Cog& cog = level.cogs[cIdx];
        const std::string lowCog = sed::text::lowerAscii(cog.name);
        const bool isStockSwitchOrDoor = (lowCog.find("switch") != std::string::npos
            || lowCog.find("button") != std::string::npos
            || lowCog == "00_door.cog"
            || lowCog == "00_doorswitch.cog"
            || lowCog == "00_elev_switch.cog");

        std::optional<assets::CogSchema> schemaOpt{};
        bool declaresActivated = isStockSwitchOrDoor;
        if ( resources != nullptr && !cog.name.empty() )
        {
            if ( const auto txt = resources->tryReadText(cog.name) )
            {
                schemaOpt = assets::parseCogSchema(cog.name, *txt);
                const std::string lowTxt = sed::text::lowerAscii(*txt);
                if ( lowTxt.find("message activated") != std::string::npos
                    || lowTxt.find("message\tactivated") != std::string::npos )
                {
                    declaresActivated = true;
                }
            }
        }

        std::vector<const assets::CogSymbol*> schemaParams{};
        if ( schemaOpt.has_value() && schemaOpt->isComplete() )
        {
            schemaParams = schemaOpt->levelValues();
        }

        for ( std::size_t pIdx = 0; pIdx < cog.values.size(); ++pIdx )
        {
            const CogValue& cv = cog.values[pIdx];
            CogType kind = cv.cogType;
            std::uint32_t mask = static_cast<std::uint32_t>(cv.mask);
            bool noLink = false;
            std::string paramName = cv.name;

            if ( pIdx < schemaParams.size() && schemaParams[pIdx] != nullptr )
            {
                if ( kind == CogType::unk ) kind = schemaParams[pIdx]->cogType();
                if ( paramName.empty() ) paramName = schemaParams[pIdx]->name;
                noLink = schemaParams[pIdx]->noLink;
                if ( schemaParams[pIdx]->explicitMask.has_value() )
                {
                    mask = *schemaParams[pIdx]->explicitMask;
                }
            }

            const std::string lowParam = sed::text::lowerAscii(paramName);
            const bool namedSwitchParam = (lowParam.find("switch") != std::string::npos
                || lowParam.find("button") != std::string::npos
                || lowParam.find("act_srf") != std::string::npos
                || lowParam.find("trig_surf") != std::string::npos);

            if ( kind != CogType::surface && !(kind == CogType::unk && (isStockSwitchOrDoor || namedSwitchParam)) )
            {
                continue;
            }
            if ( noLink )
            {
                continue;
            }

            const bool isActivatedMask = ((mask & 0x40u) != 0u) || declaresActivated || namedSwitchParam;
            if ( !isActivatedMask )
            {
                continue;
            }

            std::int32_t gSurf = -1;
            if ( cv.type == ValueType::ptr || cv.type == ValueType::integer )
            {
                gSurf = cv.intValue;
            }
            else
            {
                const std::string raw = sed::text::trim(cv.stringValue.empty() ? cv.asJedString(level) : cv.stringValue);
                (void)tryParseCogIndex(raw, gSurf);
            }
            if ( gSurf < 0 || static_cast<std::size_t>(gSurf) >= globalToRef.size() )
            {
                continue;
            }
            const SurfaceRef sref = globalToRef[static_cast<std::size_t>(gSurf)];
            const Surface& surf = level.sectors[static_cast<std::size_t>(sref.sector)].surfaces[static_cast<std::size_t>(sref.surface)];
            // Skip walk-through portal triggers (`crossed`); player `Use` activates solid/grate surfaces!
            if ( surf.adjoin.has_value() && (surf.adjoinFlags & SAF_Move) != 0 && surf.geo == 0 )
            {
                continue;
            }
            candidates.try_emplace(
                std::make_pair(sref.sector, sref.surface),
                CandidateSwitch{ sref, static_cast<std::int32_t>(cIdx), cog.name });
        }
    }

    for ( const auto& [key, cand] : candidates )
    {
        const Sector& hostSec = level.sectors[static_cast<std::size_t>(cand.ref.sector)];
        const Surface& targetSurf = hostSec.surfaces[static_cast<std::size_t>(cand.ref.surface)];
        const std::vector<TVector> switchPoly = extractSurfacePolygon(hostSec, targetSurf, 0.0);
        if ( switchPoly.size() < 3u )
        {
            continue;
        }

        // Gather candidate standing sectors: owning sector + passably adjoined (`SAF_Move`) neighbors that are reachable!
        std::set<std::int32_t> standSectors{};
        if ( reachableSectors[static_cast<std::size_t>(cand.ref.sector)] )
        {
            standSectors.insert(cand.ref.sector);
        }
        for ( const Surface& s : hostSec.surfaces )
        {
            if ( s.adjoin.has_value()
                && (s.adjoinFlags & SAF_Move) != 0
                && (s.adjoinFlags & SAF_NoPlayerMove) == 0 )
            {
                const std::int32_t nbr = s.adjoin->sector;
                if ( nbr >= 0 && static_cast<std::size_t>(nbr) < level.sectors.size()
                    && reachableSectors[static_cast<std::size_t>(nbr)] )
                {
                    standSectors.insert(nbr);
                }
            }
        }

        double minEyeDist = std::numeric_limits<double>::infinity();
        for ( const std::int32_t fSecIdx : standSectors )
        {
            const Sector& fSec = level.sectors[static_cast<std::size_t>(fSecIdx)];
            for ( const Surface& fSurf : fSec.surfaces )
            {
                if ( !isPlayableWalkFloor(fSurf) )
                {
                    continue;
                }
                const std::vector<TVector> eyePoly = extractSurfacePolygon(fSec, fSurf, eyeHeightAboveFloor);
                minEyeDist = std::min(minEyeDist, convexPolygonDistance3D(switchPoly, eyePoly));
            }
        }

        if ( !(minEyeDist <= maxUseReach + 1e-6) )
        {
            issues.push_back({
                .surface = cand.ref,
                .cogIndex = cand.cogIndex,
                .cogName = cand.cogName,
                .minEyeDistance = minEyeDist,
                .maxAllowedReach = maxUseReach,
                .message = "Activated surface (" + std::to_string(cand.ref.sector) + ", " + std::to_string(cand.ref.surface)
                    + ") in '" + cand.cogName + "' is "
                    + (std::isfinite(minEyeDist) ? std::to_string(minEyeDist) + " JKU" : "unreachable")
                    + " from any walkable floor eye-locus (> " + std::to_string(maxUseReach) + " JKU Use reach).",
            });
        }
    }

    return issues;
}

std::vector<CogBytecodePerfIssue> lintCogBytecodeAndPerfHazards(
    const std::string_view /*fileName*/,
    const std::string_view text,
    const assets::CogPreflightTarget target)
{
    std::vector<CogBytecodePerfIssue> issues{};
    const assets::CogPreflightTarget effTarget =
        target == assets::CogPreflightTarget::ijim ? assets::CogPreflightTarget::mots : target;

    std::unordered_set<std::string> globalMessageNames{};
    for ( const auto& g : assets::cogGlobalSymbols(effTarget) )
    {
        if ( g.kind == "message" )
        {
            globalMessageNames.insert(sed::text::lowerAscii(g.name));
        }
    }

    const std::string clean = scrubCommentsAndStrings(text);
    std::vector<std::string_view> lines{};
    {
        std::size_t start = 0;
        while ( start <= clean.size() )
        {
            const std::size_t nl = clean.find('\n', start);
            const std::size_t end = (nl == std::string::npos) ? clean.size() : nl;
            std::string_view sv(clean.data() + start, end - start);
            if ( !sv.empty() && sv.back() == '\r' ) sv.remove_suffix(1);
            lines.push_back(sv);
            if ( nl == std::string::npos ) break;
            start = nl + 1u;
        }
    }

    enum class Section { Before, Symbols, Code, Done };
    Section sec = Section::Before;
    std::unordered_set<std::string> declaredMessages{};

    struct Tok
    {
        std::string text{};
        std::int32_t line{};
        bool isIdent{ false };
        bool isNumber{ false };
        char punct{ 0 };
    };
    std::vector<Tok> codeTokens{};

    auto checkIntLiteralOverflow = [&](const std::string_view numTok, const std::int32_t lineNo, const bool afterMaskEq) {
        if ( afterMaskEq || numTok.empty() )
        {
            return;
        }
        // Skip floating-point tokens containing '.' or exponent ('e'/'E' on decimal numbers)
        const bool isHex = numTok.size() > 2u && numTok[0] == '0' && (numTok[1] == 'x' || numTok[1] == 'X');
        if ( !isHex && (numTok.find('.') != std::string_view::npos
            || numTok.find('e') != std::string_view::npos
            || numTok.find('E') != std::string_view::npos) )
        {
            return;
        }
        std::string s(numTok);
        char* endPtr = nullptr;
        errno = 0;
        const unsigned long long mag = std::strtoull(s.c_str(), &endPtr, isHex ? 16 : 10);
        if ( endPtr != s.c_str() + s.size() )
        {
            return;
        }
        if ( errno == ERANGE || mag > 2147483647ULL )
        {
            issues.push_back({
                .severity = assets::CogDiagnosticSeverity::warning,
                .code = "integer_literal_overflow",
                .line = lineNo,
                .symbolOrLabel = s,
                .message = "Integer literal '" + s + "' exceeds signed 32-bit retail COG range [-2147483647, 2147483647].",
            });
        }
    };

    for ( std::size_t li = 0; li < lines.size() && sec != Section::Done; ++li )
    {
        const std::int32_t lineNo = static_cast<std::int32_t>(li + 1u);
        const std::string_view sv = lines[li];
        const auto words = sed::text::splitWords(sv);

        if ( sec == Section::Before )
        {
            if ( !words.empty() && sed::text::iequalsAscii(words[0], "symbols") )
            {
                sec = Section::Symbols;
            }
            continue;
        }
        if ( sec == Section::Symbols )
        {
            if ( !words.empty() && sed::text::iequalsAscii(words[0], "end") )
            {
                sec = Section::Before; // wait for `code`
                // Mark transition to looking for `code`
                for ( std::size_t k = li + 1u; k < lines.size(); ++k )
                {
                    const auto cw = sed::text::splitWords(lines[k]);
                    if ( !cw.empty() && sed::text::iequalsAscii(cw[0], "code") )
                    {
                        sec = Section::Code;
                        li = k;
                        break;
                    }
                }
                if ( sec != Section::Code ) sec = Section::Done;
                continue;
            }
            if ( words.size() >= 2u && sed::text::iequalsAscii(words[0], "message") )
            {
                declaredMessages.insert(sed::text::lowerAscii(words[1]));
            }
            // Check numeric defaults in symbols (`int x=2147483648`)
            for ( const std::string_view w : words )
            {
                const auto eq = w.find('=');
                if ( eq != std::string_view::npos && eq + 1u < w.size() )
                {
                    const std::string_view lhs = w.substr(0, eq);
                    std::string_view rhs = w.substr(eq + 1u);
                    if ( !rhs.empty() && (rhs.front() == '-' || rhs.front() == '+') )
                    {
                        rhs.remove_prefix(1);
                    }
                    if ( !rhs.empty() && std::isdigit(static_cast<unsigned char>(rhs.front())) )
                    {
                        checkIntLiteralOverflow(rhs, lineNo, sed::text::iequalsAscii(lhs, "mask"));
                    }
                }
            }
            continue;
        }

        // Section::Code
        if ( words.size() == 1u && sed::text::iequalsAscii(words[0], "end") )
        {
            sec = Section::Done;
            break;
        }
        std::size_t p = 0;
        while ( p < sv.size() )
        {
            const unsigned char uch = static_cast<unsigned char>(sv[p]);
            if ( std::isspace(uch) )
            {
                ++p;
                continue;
            }
            if ( isIdentStart(sv[p]) )
            {
                const std::size_t s0 = p++;
                while ( p < sv.size() && isIdentChar(sv[p]) ) ++p;
                codeTokens.push_back({
                    .text = sed::text::lowerAscii(sv.substr(s0, p - s0)),
                    .line = lineNo,
                    .isIdent = true,
                });
                continue;
            }
            if ( std::isdigit(uch) )
            {
                const std::size_t s0 = p++;
                while ( p < sv.size() && (std::isalnum(static_cast<unsigned char>(sv[p])) || sv[p] == '.') )
                {
                    if ( (sv[p] == 'e' || sv[p] == 'E') && p + 1u < sv.size() && (sv[p + 1u] == '+' || sv[p + 1u] == '-') )
                    {
                        p += 2u;
                        continue;
                    }
                    ++p;
                }
                const std::string_view numSv = sv.substr(s0, p - s0);
                checkIntLiteralOverflow(numSv, lineNo, false);
                codeTokens.push_back({
                    .text = std::string(numSv),
                    .line = lineNo,
                    .isNumber = true,
                });
                continue;
            }
            codeTokens.push_back({
                .text = std::string(1u, sv[p]),
                .line = lineNo,
                .punct = sv[p],
            });
            ++p;
        }
    }

    // Analyze code tokens for:
    // (a) `label_shadows_message_slot`: label `<name>:` where `<name>` is a global message name AND either
    //     undeclared in `symbols` OR targeted by `call <name>` / `goto <name>`.
    // (c) `pulse_full_thing_scan`: `for` / `while` inside `pulse:` (or a subroutine called by `pulse:`) invoking `getthingcount()`.
    std::unordered_set<std::string> calledOrGotoLabels{};
    for ( std::size_t i = 0; i + 1u < codeTokens.size(); ++i )
    {
        if ( codeTokens[i].isIdent && (codeTokens[i].text == "call" || codeTokens[i].text == "goto")
            && codeTokens[i + 1u].isIdent )
        {
            calledOrGotoLabels.insert(codeTokens[i + 1u].text);
        }
    }

    std::unordered_map<std::string, std::unordered_set<std::string>> labelCalls{};
    std::unordered_map<std::string, std::int32_t> labelLoopThingScanLine{};
    std::string activeLabel{};
    int braceDepth = 0;
    int loopHeaderParenDepth = -1;
    std::vector<int> activeLoopBraceDepths{};
    bool pendingLoopBodyStmt = false;

    for ( std::size_t i = 0; i < codeTokens.size(); ++i )
    {
        const Tok& tk = codeTokens[i];
        if ( tk.isIdent && i + 1u < codeTokens.size() && codeTokens[i + 1u].punct == ':' )
        {
            activeLabel = tk.text;
            activeLoopBraceDepths.clear();
            pendingLoopBodyStmt = false;
            loopHeaderParenDepth = -1;

            if ( globalMessageNames.contains(tk.text) )
            {
                const bool declared = declaredMessages.contains(tk.text);
                const bool calledSubr = calledOrGotoLabels.contains(tk.text);
                if ( !declared || calledSubr )
                {
                    issues.push_back({
                        .severity = assets::CogDiagnosticSeverity::error,
                        .code = "label_shadows_message_slot",
                        .line = tk.line,
                        .symbolOrLabel = tk.text,
                        .message = "Code label '" + tk.text + ":' shares a retail COG message name ("
                            + (declared ? "and is invoked via call/goto" : "without a message declaration")
                            + "), overwriting the exported message dispatch table slot in sithCogParse.",
                    });
                }
            }
            ++i; // consume ':'
            continue;
        }

        if ( tk.isIdent && (tk.text == "for" || tk.text == "while") )
        {
            loopHeaderParenDepth = 0;
            continue;
        }

        if ( loopHeaderParenDepth >= 0 )
        {
            if ( tk.punct == '(' ) ++loopHeaderParenDepth;
            else if ( tk.punct == ')' )
            {
                --loopHeaderParenDepth;
                if ( loopHeaderParenDepth <= 0 )
                {
                    loopHeaderParenDepth = -1;
                    pendingLoopBodyStmt = true;
                }
            }
        }
        else if ( pendingLoopBodyStmt )
        {
            if ( tk.punct == '{' )
            {
                ++braceDepth;
                activeLoopBraceDepths.push_back(braceDepth);
                pendingLoopBodyStmt = false;
                continue;
            }
        }

        if ( tk.punct == '{' )
        {
            ++braceDepth;
        }
        else if ( tk.punct == '}' )
        {
            while ( !activeLoopBraceDepths.empty() && activeLoopBraceDepths.back() == braceDepth )
            {
                activeLoopBraceDepths.pop_back();
            }
            braceDepth = std::max(0, braceDepth - 1);
        }
        else if ( tk.punct == ';' && pendingLoopBodyStmt && loopHeaderParenDepth < 0 )
        {
            pendingLoopBodyStmt = false;
        }

        if ( !activeLabel.empty() )
        {
            if ( tk.isIdent && tk.text == "call" && i + 1u < codeTokens.size() && codeTokens[i + 1u].isIdent )
            {
                labelCalls[activeLabel].insert(codeTokens[i + 1u].text);
            }
            const bool insideLoop = (loopHeaderParenDepth >= 0) || !activeLoopBraceDepths.empty() || pendingLoopBodyStmt;
            if ( insideLoop && tk.isIdent && tk.text == "getthingcount"
                && i + 1u < codeTokens.size() && codeTokens[i + 1u].punct == '(' )
            {
                labelLoopThingScanLine.try_emplace(activeLabel, tk.line);
            }
        }
    }

    // BFS from `pulse` across `call` edges to detect direct or indirect `GetThingCount()` loops in `pulse:`!
    std::unordered_set<std::string> visitedFromPulse{};
    std::queue<std::string> q{};
    if ( labelCalls.contains("pulse") || labelLoopThingScanLine.contains("pulse") )
    {
        visitedFromPulse.insert("pulse");
        q.push("pulse");
    }
    while ( !q.empty() )
    {
        const std::string cur = q.front();
        q.pop();
        if ( const auto itLine = labelLoopThingScanLine.find(cur); itLine != labelLoopThingScanLine.end() )
        {
            issues.push_back({
                .severity = assets::CogDiagnosticSeverity::warning,
                .code = "pulse_full_thing_scan",
                .line = itLine->second,
                .symbolOrLabel = cur,
                .message = "Handler 'pulse:' loops over GetThingCount() (up to 640 Things every pulse tick); iterate GetNumPlayers() or FirstThingInSector() instead.",
            });
        }
        if ( const auto itCalls = labelCalls.find(cur); itCalls != labelCalls.end() )
        {
            for ( const std::string& callee : itCalls->second )
            {
                if ( visitedFromPulse.insert(callee).second )
                {
                    q.push(callee);
                }
            }
        }
    }

    return issues;
}

namespace
{

bool inspectSectorBakedCornerBounds(
    const Level& level,
    const Sector& sec,
    float& outMinCorner,
    float& outMinPositiveCorner,
    float& outMaxCorner) noexcept
{
    outMinCorner = std::numeric_limits<float>::infinity();
    outMinPositiveCorner = std::numeric_limits<float>::infinity();
    outMaxCorner = 0.0f;
    bool hasLitFace = false;

    for ( const Surface& surf : sec.surfaces )
    {
        if ( surf.geo == 0 || surf.light == 0 || (surf.surfaceFlags & kSkyFlagsMask) != 0 )
        {
            continue;
        }
        for ( const TexVertex& tv : surf.texVertices )
        {
            hasLitFace = true;
            const float val = (level.kind == ProjectType::MOTS)
                ? std::max({ tv.color.a, tv.color.r, tv.color.g, tv.color.b })
                : tv.color.intensity();
            if ( !std::isfinite(val) )
            {
                continue;
            }
            outMinCorner = std::min(outMinCorner, val);
            if ( val > 1e-4f )
            {
                outMinPositiveCorner = std::min(outMinPositiveCorner, val);
            }
            outMaxCorner = std::max(outMaxCorner, val);
        }
    }
    return hasLitFace && std::isfinite(outMinCorner);
}

} // namespace

std::vector<ZeroAmbientSectorIssue> lintZeroAmbientPlayableSectors(const Level& level)
{
    std::vector<ZeroAmbientSectorIssue> issues{};
    for ( std::size_t s = 0; s < level.sectors.size(); ++s )
    {
        const Sector& sec = level.sectors[s];
        if ( (sec.editorFlags & EF_DoNotExport) != 0u || (sec.flags & SECF_3DO) != 0 )
        {
            continue;
        }
        if ( sec.ambient.intensity() > 1e-5f )
        {
            continue;
        }
        float minC = 0.0f, minPosC = 0.0f, maxC = 0.0f;
        if ( !inspectSectorBakedCornerBounds(level, sec, minC, minPosC, maxC) )
        {
            continue;
        }
        if ( maxC > 1e-3f )
        {
            issues.push_back({
                .sectorIndex = static_cast<std::int32_t>(s),
                .minBakedCornerLight = std::max(0.0f, minC),
                .maxBakedCornerLight = maxC,
                .message = "Playable sector " + std::to_string(s)
                    + " has ambient == 0 while baked corner light reaches " + std::to_string(maxC)
                    + "; first-person weapons and actors render pitch-black.",
            });
        }
    }
    return issues;
}

std::size_t levelLiftZeroSectorAmbientsToCornerFloor(
    Level& level,
    const std::span<const std::int32_t> sectors)
{
    std::unordered_set<std::int32_t> filter(sectors.begin(), sectors.end());
    std::size_t lifted = 0;

    for ( std::size_t s = 0; s < level.sectors.size(); ++s )
    {
        const auto sIdx = static_cast<std::int32_t>(s);
        if ( !filter.empty() && !filter.contains(sIdx) )
        {
            continue;
        }
        Sector& sec = level.sectors[s];
        if ( (sec.editorFlags & EF_DoNotExport) != 0u || (sec.flags & SECF_3DO) != 0 )
        {
            continue;
        }
        if ( sec.ambient.intensity() > 1e-5f )
        {
            continue;
        }
        float minC = 0.0f, minPosC = 0.0f, maxC = 0.0f;
        if ( !inspectSectorBakedCornerBounds(level, sec, minC, minPosC, maxC) || !(maxC > 1e-3f) )
        {
            continue;
        }
        const float targetAmb = (minC > 1e-4f)
            ? std::clamp(minC, 0.0f, 1.0f)
            : (std::isfinite(minPosC) ? std::clamp(minPosC, 0.01f, 1.0f) : 0.02f);
        sec.ambient = ColorF{ targetAmb, targetAmb, targetAmb, targetAmb };
        ++lifted;
    }
    return lifted;
}

std::vector<MotsPaletteInJkIssue> lintMotsHighPaletteInJkMats(
    const Level& level,
    const assets::ResourceLocator& resources)
{
    std::vector<MotsPaletteInJkIssue> issues{};
    if ( level.kind != ProjectType::JKDF2 )
    {
        return issues;
    }

    std::vector<std::string> matNames{};
    std::unordered_set<std::string> seen{};
    auto pushMat = [&](const std::string& m) {
        if ( m.empty() ) return;
        const std::string low = sed::text::lowerAscii(m);
        if ( seen.insert(low).second )
        {
            matNames.push_back(m);
        }
    };
    for ( const std::string& m : level.materials ) pushMat(m);
    for ( const Sector& sec : level.sectors )
    {
        for ( const Surface& surf : sec.surfaces ) pushMat(surf.material);
    }

    for ( const std::string& matName : matNames )
    {
        const auto bytes = resources.tryReadBinary(matName);
        if ( !bytes.has_value() )
        {
            continue;
        }
        try
        {
            const auto used = assets::matPaletteIndices(*bytes);
            const auto hist = assets::matPaletteHistogram(*bytes);
            std::size_t entryCount = 0;
            std::size_t texelCount = 0;
            std::uint8_t firstIdx = 0;
            for ( int idx = 192; idx <= 254; ++idx )
            {
                if ( used[static_cast<std::size_t>(idx)] )
                {
                    if ( entryCount == 0u ) firstIdx = static_cast<std::uint8_t>(idx);
                    ++entryCount;
                    texelCount += hist[static_cast<std::size_t>(idx)];
                }
            }
            if ( entryCount > 0u )
            {
                issues.push_back({
                    .materialName = matName,
                    .highPaletteEntryCount = entryCount,
                    .affectedTexelCount = texelCount,
                    .firstHighIndex = firstIdx,
                    .message = "8-bit JK material '" + matName + "' uses " + std::to_string(entryCount)
                        + " MotS-divergent palette index(es) in 192..254 (starting at index "
                        + std::to_string(firstIdx) + ").",
                });
            }
        }
        catch ( const std::exception& )
        {
            continue;
        }
    }
    return issues;
}

bool PortalSkyHygieneReport::hasErrors() const noexcept
{
    for ( const auto& f : findings )
    {
        if ( f.severity == PortalHygieneSeverity::Error )
        {
            return true;
        }
    }
    return false;
}

bool PortalSkyHygieneReport::hasFinding(const std::string_view code) const noexcept
{
    for ( const auto& f : findings )
    {
        if ( f.code == code )
        {
            return true;
        }
    }
    return false;
}

PortalSkyHygieneReport auditPortalAndSkyHygiene(
    const Level& level,
    const PortalSkyHygieneOptions& options)
{
    PortalSkyHygieneReport report{};

    if ( options.checkFogRange && level.header.fog.enabled )
    {
        if ( !std::isfinite(level.header.fog.fogStart)
            || !std::isfinite(level.header.fog.fogEnd)
            || level.header.fog.fogStart < 0.0
            || !(level.header.fog.fogEnd > level.header.fog.fogStart) )
        {
            report.findings.push_back({
                .severity = PortalHygieneSeverity::Warning,
                .code = "invalid_fog_depth_range",
                .message = "Enabled level fog has invalid depth range (fogStart="
                    + std::to_string(level.header.fog.fogStart) + ", fogEnd="
                    + std::to_string(level.header.fog.fogEnd) + ").",
            });
        }
    }

    // Windows onto a far face elsewhere are no pair with it, and that face is a wall in its own room.
    const StandaloneOpenings standalone(level);
    std::set<std::pair<std::pair<std::int32_t, std::int32_t>, std::pair<std::int32_t, std::int32_t>>> checkedPairs{};

    for ( std::size_t s = 0; s < level.sectors.size(); ++s )
    {
        const Sector& sec = level.sectors[s];
        for ( std::size_t f = 0; f < sec.surfaces.size(); ++f )
        {
            const Surface& surf = sec.surfaces[f];
            const SurfaceRef ref{ static_cast<std::int32_t>(s), static_cast<std::int32_t>(f) };
            const std::int32_t skyBits = surf.surfaceFlags & kSkyFlagsMask;

            if ( options.checkSkySurfaces )
            {
                if ( skyBits == kSkyFlagsMask )
                {
                    report.findings.push_back({
                        .severity = PortalHygieneSeverity::Error,
                        .code = "conflicting_sky_flags",
                        .surface = ref,
                        .message = "Surface (" + std::to_string(ref.sector) + ", " + std::to_string(ref.surface)
                            + ") sets both SF_SkyHorizon (0x200) and SF_SkyCeiling (0x400).",
                    });
                }
                else if ( skyBits != 0 )
                {
                    const bool isWall = !surf.adjoin.has_value() || (surfaceIsClosedBack(surf) && standalone.contains(ref));
                    if ( !isWall || surf.geo == 0 || surf.light != 0 )
                    {
                        report.findings.push_back({
                            .severity = PortalHygieneSeverity::Warning,
                            .code = "sky_surface_adjoined_or_unlit",
                            .surface = ref,
                            .message = "Sky surface (" + std::to_string(ref.sector) + ", " + std::to_string(ref.surface)
                                + ") should be unadjoined with geo=4 and light=0 (FULLYLIT).",
                        });
                    }
                }
            }

            if ( options.checkHomPortals && !surf.adjoin.has_value() && surf.geo == 0 && skyBits == 0 )
            {
                report.findings.push_back({
                    .severity = PortalHygieneSeverity::Error,
                    .code = "unadjoined_not_drawn_hom",
                    .surface = ref,
                    .message = "Unadjoined non-sky surface (" + std::to_string(ref.sector) + ", "
                        + std::to_string(ref.surface) + ") has geo == 0 (guaranteed retail Hall-of-Mirrors void leak).",
                });
            }

            if ( options.checkAsymmetricPortals && surf.adjoin.has_value() && isValidSurface(level, *surf.adjoin)
                && !standalone.contains(ref) )
            {
                const SurfaceRef mirrorRef = *surf.adjoin;
                auto aKey = std::make_pair(ref.sector, ref.surface);
                auto bKey = std::make_pair(mirrorRef.sector, mirrorRef.surface);
                if ( bKey < aKey ) std::swap(aKey, bKey);
                if ( !checkedPairs.emplace(aKey, bKey).second )
                {
                    continue;
                }

                const Surface& mirror = level.sectors[static_cast<std::size_t>(mirrorRef.sector)]
                    .surfaces[static_cast<std::size_t>(mirrorRef.surface)];
                const bool aHidden = (surf.geo == 0);
                const bool bHidden = (mirror.geo == 0);
                const bool aOpaqueDrawn = (surf.geo == 4 && (surf.faceFlags & 0x2u) == 0u);
                const bool bOpaqueDrawn = (mirror.geo == 4 && (mirror.faceFlags & 0x2u) == 0u);

                if ( (aHidden && bOpaqueDrawn) || (bHidden && aOpaqueDrawn) )
                {
                    const SurfaceRef hiddenSide = aHidden ? ref : mirrorRef;
                    const SurfaceRef drawnSide = aHidden ? mirrorRef : ref;
                    const bool passableBoth = ((surf.adjoinFlags & SAF_Move) != 0) && ((mirror.adjoinFlags & SAF_Move) != 0);
                    if ( passableBoth )
                    {
                        report.findings.push_back({
                            .severity = PortalHygieneSeverity::Info,
                            .code = "one_way_secret_wall_candidate",
                            .surface = drawnSide,
                            .mirrorSurface = hiddenSide,
                            .message = "Passable portal pair shares geo=4 opaque face ("
                                + std::to_string(drawnSide.sector) + ", " + std::to_string(drawnSide.surface)
                                + ") with geo=0 mirror (intentional walk-through secret/illusion wall candidate).",
                        });
                    }
                    else
                    {
                        report.findings.push_back({
                            .severity = PortalHygieneSeverity::Warning,
                            .code = "broken_asymmetric_adjoin",
                            .surface = drawnSide,
                            .mirrorSurface = hiddenSide,
                            .message = "Impassable portal pair mixes geo=4 opaque face ("
                                + std::to_string(drawnSide.sector) + ", " + std::to_string(drawnSide.surface)
                                + ") with geo=0 mirror.",
                        });
                    }
                }
            }
        }
    }

    return report;
}

HiddenAdjoinMaterialPurgeResult levelPurgeHiddenAdjoinMaterials(
    Level& level,
    const bool preserveCogReferenced)
{
    HiddenAdjoinMaterialPurgeResult res{};
    res.materialsBefore = level.materials.size();

    std::set<std::pair<std::int32_t, std::int32_t>> cogSurfaces{};
    if ( preserveCogReferenced )
    {
        const auto globalToRef = buildGlobalToSurfaceRef(level);
        const CogWiringGraph wiring = buildCogWiringGraph(level);
        for ( const auto& tether : wiring.tethers )
        {
            if ( tether.targetKind == CogReferenceKind::surface
                && tether.surfaceRef.has_value()
                && isValidSurface(level, *tether.surfaceRef) )
            {
                cogSurfaces.emplace(tether.surfaceRef->sector, tether.surfaceRef->surface);
            }
        }
        for ( const Cog& cog : level.cogs )
        {
            for ( const CogValue& cv : cog.values )
            {
                if ( cv.cogType != CogType::surface ) continue;
                std::int32_t g = -1;
                if ( cv.type == ValueType::ptr || cv.type == ValueType::integer ) g = cv.intValue;
                else (void)tryParseCogIndex(cv.stringValue, g);
                if ( g >= 0 && static_cast<std::size_t>(g) < globalToRef.size() )
                {
                    const SurfaceRef sr = globalToRef[static_cast<std::size_t>(g)];
                    cogSurfaces.emplace(sr.sector, sr.surface);
                }
            }
        }
    }

    for ( std::size_t s = 0; s < level.sectors.size(); ++s )
    {
        for ( std::size_t f = 0; f < level.sectors[s].surfaces.size(); ++f )
        {
            Surface& surf = level.sectors[s].surfaces[f];
            if ( !surf.adjoin.has_value() || surf.geo != 0 )
            {
                continue;
            }
            if ( surf.material.empty() && surf.nMat < 0 )
            {
                continue;
            }
            if ( preserveCogReferenced
                && ((surf.surfaceFlags & SF_CogLinked) != 0
                    || cogSurfaces.contains({ static_cast<std::int32_t>(s), static_cast<std::int32_t>(f) })) )
            {
                ++res.preservedCogSurfaceCount;
                continue;
            }

            // Preserve or populate `preAdjoinMemory` so future Unadjoin restores the wall material!
            if ( !surf.preAdjoinMemory.has_value() && !surf.material.empty() )
            {
                PreAdjoinSurfaceMemory mem{};
                mem.material = surf.material;
                mem.surfaceFlags = surf.surfaceFlags != 0 ? surf.surfaceFlags : SF_Collision;
                mem.faceFlags = surf.faceFlags;
                mem.geo = 4;
                mem.light = surf.light;
                mem.tex = surf.tex;
                mem.extraLight = surf.extraLight;
                mem.uScale = surf.uScale;
                mem.vScale = surf.vScale;
                mem.texVertices = surf.texVertices;
                surf.preAdjoinMemory = std::move(mem);
            }

            surf.material.clear();
            surf.nMat = -1;
            ++res.purgedSurfaceCount;
        }
    }

    // Compact unreferenced entries from `level.materials` and re-index surviving surface `nMat` slots.
    std::unordered_set<std::string> referencedMats{};
    for ( const Sector& sec : level.sectors )
    {
        for ( const Surface& surf : sec.surfaces )
        {
            if ( !surf.material.empty() )
            {
                referencedMats.insert(sed::text::lowerAscii(surf.material));
            }
        }
    }
    for ( const Cog& cog : level.cogs )
    {
        for ( const CogValue& cv : cog.values )
        {
            if ( cv.cogType == CogType::mat && !cv.stringValue.empty() )
            {
                referencedMats.insert(sed::text::lowerAscii(cv.stringValue));
            }
        }
    }

    std::vector<std::string> compacted{};
    std::unordered_map<std::string, std::int32_t> matSlot{};
    for ( const std::string& m : level.materials )
    {
        const std::string low = sed::text::lowerAscii(m);
        if ( referencedMats.contains(low) && !matSlot.contains(low) )
        {
            matSlot.emplace(low, static_cast<std::int32_t>(compacted.size()));
            compacted.push_back(m);
        }
    }
    for ( Sector& sec : level.sectors )
    {
        for ( Surface& surf : sec.surfaces )
        {
            if ( surf.material.empty() )
            {
                surf.nMat = -1;
            }
            else
            {
                const std::string low = sed::text::lowerAscii(surf.material);
                if ( const auto it = matSlot.find(low); it != matSlot.end() )
                {
                    surf.nMat = it->second;
                }
                else
                {
                    const auto slot = static_cast<std::int32_t>(compacted.size());
                    matSlot.emplace(low, slot);
                    compacted.push_back(surf.material);
                    surf.nMat = slot;
                }
            }
        }
    }
    level.materials = std::move(compacted);
    res.materialsAfter = level.materials.size();
    return res;
}

std::size_t levelApplySkySurfaceProfile(
    Level& level,
    const std::span<const SurfaceRef> surfaces,
    const SkySurfaceKind kind)
{
    std::set<std::pair<std::int32_t, std::int32_t>> seen{};
    std::size_t updated = 0;

    for ( const SurfaceRef ref : surfaces )
    {
        if ( !isValidSurface(level, ref) || !seen.emplace(ref.sector, ref.surface).second )
        {
            continue;
        }
        Surface& surf = level.sectors[static_cast<std::size_t>(ref.sector)].surfaces[static_cast<std::size_t>(ref.surface)];
        surf.surfaceFlags &= ~kSkyFlagsMask;
        if ( kind == SkySurfaceKind::Horizon )
        {
            surf.surfaceFlags |= SF_SkyHorizon;
            surf.geo = 4;
            surf.light = 0;
        }
        else if ( kind == SkySurfaceKind::Ceiling )
        {
            surf.surfaceFlags |= SF_SkyCeiling;
            surf.geo = 4;
            surf.light = 0;
        }
        ++updated;
    }
    return updated;
}

} // namespace sed::level
