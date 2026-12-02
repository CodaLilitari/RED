#include "sed/level/cog_wiring_overlay.hpp"

#include <algorithm>
#include <cmath>
#include <variant>

#include "sed/level/geometry.hpp"

namespace sed::level
{

namespace
{

constexpr std::size_t kCogLinksPageLimit = 256;

bool isSpatialKind(const CogReferenceKind kind) noexcept
{
    return kind == CogReferenceKind::thing
        || kind == CogReferenceKind::sector
        || kind == CogReferenceKind::surface;
}

bool computeSectorBBoxCenter(const Sector& sector, TVector& outPos) noexcept
{
    if (sector.vertices.empty())
    {
        outPos = {};
        return false;
    }
    const TBox box = sectorCalcBBox(sector);
    if (!std::isfinite(box.x1) || !std::isfinite(box.x2)
        || !std::isfinite(box.y1) || !std::isfinite(box.y2)
        || !std::isfinite(box.z1) || !std::isfinite(box.z2))
    {
        outPos = {};
        return false;
    }
    outPos = {
        0.5 * (box.x1 + box.x2),
        0.5 * (box.y1 + box.y2),
        0.5 * (box.z1 + box.z2)
    };
    return true;
}

bool computeSurfacePolygonCentroid(const Sector& sector, const Surface& surface, TVector& outPos) noexcept
{
    if (surfaceCalcCenter(sector, surface, outPos))
    {
        return true;
    }
    if (surface.vertices.empty())
    {
        outPos = {};
        return false;
    }
    TVector sum{};
    std::size_t count = 0;
    for (const std::int32_t vi : surface.vertices)
    {
        if (vi < 0 || static_cast<std::size_t>(vi) >= sector.vertices.size())
        {
            outPos = {};
            return false;
        }
        const Vertex& v = sector.vertices[static_cast<std::size_t>(vi)];
        if (!std::isfinite(v.x) || !std::isfinite(v.y) || !std::isfinite(v.z))
        {
            outPos = {};
            return false;
        }
        sum.x += v.x;
        sum.y += v.y;
        sum.z += v.z;
        ++count;
    }
    if (count == 0)
    {
        outPos = {};
        return false;
    }
    const double inv = 1.0 / static_cast<double>(count);
    outPos = { sum.x * inv, sum.y * inv, sum.z * inv };
    return true;
}

bool resolveTargetWorldPosition(
    const Level& level,
    const CogBindingTarget& target,
    std::optional<SurfaceRef>& outSurfRef,
    TVector& outEndPos) noexcept
{
    outSurfRef.reset();
    outEndPos = {};
    if (target.status != CogBindingTargetStatus::level)
    {
        return false;
    }

    switch (target.kind)
    {
    case CogReferenceKind::thing:
    {
        if (!target.index.has_value())
        {
            return false;
        }
        const std::int32_t idx = *target.index;
        if (idx < 0 || static_cast<std::size_t>(idx) >= level.things.size())
        {
            return false;
        }
        const Thing& th = level.things[static_cast<std::size_t>(idx)];
        if (!std::isfinite(th.x) || !std::isfinite(th.y) || !std::isfinite(th.z))
        {
            return false;
        }
        outEndPos = { th.x, th.y, th.z };
        return true;
    }
    case CogReferenceKind::sector:
    {
        if (!target.index.has_value())
        {
            return false;
        }
        const std::int32_t idx = *target.index;
        if (idx < 0 || static_cast<std::size_t>(idx) >= level.sectors.size())
        {
            return false;
        }
        return computeSectorBBoxCenter(level.sectors[static_cast<std::size_t>(idx)], outEndPos);
    }
    case CogReferenceKind::surface:
    {
        std::optional<SurfaceRef> sref;
        if (target.sectorIndex.has_value() && target.surfaceIndex.has_value())
        {
            sref = SurfaceRef{ *target.sectorIndex, *target.surfaceIndex };
        }
        else if (target.index.has_value())
        {
            sref = level.tryGetSurfaceRefByGlobalSurfaceNumber(*target.index);
        }
        if (!sref.has_value()
            || sref->sector < 0 || static_cast<std::size_t>(sref->sector) >= level.sectors.size())
        {
            return false;
        }
        const Sector& sec = level.sectors[static_cast<std::size_t>(sref->sector)];
        if (sref->surface < 0 || static_cast<std::size_t>(sref->surface) >= sec.surfaces.size())
        {
            return false;
        }
        outSurfRef = sref;
        return computeSurfacePolygonCentroid(sec, sec.surfaces[static_cast<std::size_t>(sref->surface)], outEndPos);
    }
    default:
        return false;
    }
}

std::int32_t extractRawTargetIndex(const CogLinkParameter& param) noexcept
{
    if (param.target.index.has_value())
    {
        return *param.target.index;
    }
    std::int32_t parsed = -1;
    if (tryParseCogIndex(param.rawPrefix, parsed))
    {
        return parsed;
    }
    return -1;
}

void populateFallbackTypedValues(
    const Level& level,
    const std::size_t cogIndex,
    const CogWiringOptions& options,
    CogWiringNode& node,
    std::vector<CogWiringTether>& outTethers)
{
    const Cog& cog = level.cogs[cogIndex];
    for (std::size_t p = 0; p < cog.values.size(); ++p)
    {
        const CogValue& val = cog.values[p];
        CogReferenceKind kind = CogReferenceKind::other;
        switch (val.cogType)
        {
        case CogType::thing:
            kind = CogReferenceKind::thing;
            break;
        case CogType::sec:
            kind = CogReferenceKind::sector;
            break;
        case CogType::surface:
            kind = CogReferenceKind::surface;
            break;
        case CogType::cog:
            kind = CogReferenceKind::cog;
            break;
        default:
            continue;
        }

        std::int32_t idx = val.intValue;
        bool parseOk = true;
        if (!val.stringValue.empty())
        {
            std::int32_t parsedIdx = -1;
            if (tryParseCogIndex(val.stringValue, parsedIdx))
            {
                idx = parsedIdx;
            }
            else if (kind == CogReferenceKind::surface)
            {
                // JED two-number "sec surf" format fallback if present.
                CogValue probe = val;
                if (probe.parseJed(level, val.stringValue))
                {
                    idx = probe.intValue;
                }
                else
                {
                    parseOk = false;
                }
            }
            else
            {
                parseOk = false;
            }
        }

        if (parseOk && idx == -1)
        {
            if (options.includeNullParameters && isSpatialKind(kind))
            {
                CogWiringTether tether{};
                tether.cogIndex = cogIndex;
                tether.parameterIndex = p;
                tether.symbolName = val.name;
                tether.targetKind = kind;
                tether.targetIndex = -1;
                tether.valid = false;
                tether.eventCandidate = false;
                tether.linkId = val.effectiveLinkId();
                tether.mask = val.effectiveMask();
                outTethers.push_back(std::move(tether));
            }
            continue;
        }

        if (kind == CogReferenceKind::cog)
        {
            if (!parseOk || idx < 0 || static_cast<std::size_t>(idx) >= level.cogs.size())
            {
                ++node.invalidReferenceCount;
            }
            continue;
        }

        CogBindingTarget synthTarget{};
        synthTarget.kind = kind;
        synthTarget.index = parseOk ? std::optional<std::int32_t>{ idx } : std::nullopt;
        synthTarget.status = parseOk ? CogBindingTargetStatus::level : CogBindingTargetStatus::invalid;
        if (parseOk && kind == CogReferenceKind::surface)
        {
            if (idx >= 0 && static_cast<std::size_t>(idx) < level.importedJklSurfaceRefs.size())
            {
                const SurfaceRef ref = level.importedJklSurfaceRefs[static_cast<std::size_t>(idx)];
                synthTarget.sectorIndex = ref.sector;
                synthTarget.surfaceIndex = ref.surface;
            }
            else if (const auto ref = level.tryGetSurfaceRefByGlobalSurfaceNumber(idx))
            {
                synthTarget.sectorIndex = ref->sector;
                synthTarget.surfaceIndex = ref->surface;
            }
            else
            {
                synthTarget.status = CogBindingTargetStatus::invalid;
            }
        }

        std::optional<SurfaceRef> surfRef;
        TVector endPos{};
        const bool valid = resolveTargetWorldPosition(level, synthTarget, surfRef, endPos);
        if (!valid)
        {
            ++node.invalidReferenceCount;
        }

        CogWiringTether tether{};
        tether.cogIndex = cogIndex;
        tether.parameterIndex = p;
        tether.symbolName = val.name;
        tether.targetKind = kind;
        tether.targetIndex = parseOk ? idx : -1;
        tether.surfaceRef = surfRef;
        tether.endPos = endPos;
        tether.valid = valid;
        tether.eventCandidate = valid && !val.noLink && (val.effectiveMask() != 0u);
        tether.linkId = val.effectiveLinkId();
        tether.mask = val.effectiveMask();
        outTethers.push_back(std::move(tether));
    }
}

} // namespace

CogWiringGraph buildCogWiringGraph(
    const Level& level,
    const std::vector<assets::CogScriptArchive>& archives,
    const CogWiringOptions& options)
{
    CogWiringGraph graph{};
    if (level.cogs.empty())
    {
        return graph;
    }

    graph.nodes.resize(level.cogs.size());
    for (std::size_t i = 0; i < level.cogs.size(); ++i)
    {
        graph.nodes[i].cogIndex = i;
        graph.nodes[i].scriptName = level.cogs[i].name;
    }

    std::vector<bool> cogTypedByArchive(level.cogs.size(), false);
    std::size_t offset = 0;
    std::size_t totalRows = 1;
    while (offset < totalRows)
    {
        const PlacedCogLinks page = inspectPlacedCogLinks(level, archives, offset, kCogLinksPageLimit);
        totalRows = page.total;
        if (page.items.empty())
        {
            break;
        }

        for (const PlacedCogLinkRow& row : page.items)
        {
            if (row.cog >= graph.nodes.size())
            {
                continue;
            }
            CogWiringNode& node = graph.nodes[row.cog];

            if (const auto* inst = std::get_if<CogLinkInstance>(&row.value))
            {
                if (!inst->script.empty())
                {
                    node.scriptName = inst->script;
                }
                if (inst->status == "typed")
                {
                    cogTypedByArchive[row.cog] = true;
                }
            }
            else if (const auto* msg = std::get_if<CogLinkMessage>(&row.value))
            {
                node.messageNames.push_back(msg->name);
            }
            else if (const auto* param = std::get_if<CogLinkParameter>(&row.value))
            {
                const CogReferenceKind kind = param->target.kind;
                const CogBindingTargetStatus status = param->target.status;
                if (status == CogBindingTargetStatus::invalid
                    || status == CogBindingTargetStatus::missing
                    || status == CogBindingTargetStatus::unknown)
                {
                    ++node.invalidReferenceCount;
                }

                if (!isSpatialKind(kind))
                {
                    continue;
                }
                if (status == CogBindingTargetStatus::null && !options.includeNullParameters)
                {
                    continue;
                }

                std::optional<SurfaceRef> surfRef;
                TVector endPos{};
                const bool valid = resolveTargetWorldPosition(level, param->target, surfRef, endPos);

                CogWiringTether tether{};
                tether.cogIndex = row.cog;
                tether.parameterIndex = param->parameter;
                tether.symbolName = param->symbol;
                tether.targetKind = kind;
                tether.targetIndex = extractRawTargetIndex(*param);
                tether.surfaceRef = surfRef;
                tether.endPos = endPos;
                tether.valid = valid;
                tether.eventCandidate = param->eventCandidate;
                tether.linkId = param->linkId;
                tether.mask = param->mask;
                graph.tethers.push_back(std::move(tether));
            }
        }

        offset += page.items.size();
    }

    if (options.fallbackToTypedCogValues)
    {
        for (std::size_t i = 0; i < level.cogs.size(); ++i)
        {
            if (!cogTypedByArchive[i])
            {
                populateFallbackTypedValues(level, i, options, graph.nodes[i], graph.tethers);
            }
        }
    }

    // Keep tethers sorted deterministically by (cogIndex, parameterIndex).
    std::stable_sort(graph.tethers.begin(), graph.tethers.end(),
        [](const CogWiringTether& a, const CogWiringTether& b) noexcept
        {
            if (a.cogIndex != b.cogIndex)
            {
                return a.cogIndex < b.cogIndex;
            }
            return a.parameterIndex < b.parameterIndex;
        });

    // Compute hubPosition = centroid of all resolved spatial targets per COG (or (0,0,0) if none),
    // and assign tether.startPos = hubPosition.
    std::vector<TVector> posSums(graph.nodes.size());
    std::vector<std::size_t> posCounts(graph.nodes.size(), 0);
    for (const CogWiringTether& tether : graph.tethers)
    {
        if (tether.valid && tether.cogIndex < graph.nodes.size())
        {
            posSums[tether.cogIndex] = posSums[tether.cogIndex].Add(tether.endPos);
            ++posCounts[tether.cogIndex];
        }
    }

    for (std::size_t i = 0; i < graph.nodes.size(); ++i)
    {
        if (posCounts[i] > 0)
        {
            const double inv = 1.0 / static_cast<double>(posCounts[i]);
            graph.nodes[i].hubPosition = posSums[i].Scaled(inv);
            graph.nodes[i].hasSpatialTargets = true;
        }
        else
        {
            graph.nodes[i].hubPosition = { 0.0, 0.0, 0.0 };
            graph.nodes[i].hasSpatialTargets = false;
        }
    }

    for (CogWiringTether& tether : graph.tethers)
    {
        if (tether.cogIndex < graph.nodes.size())
        {
            tether.startPos = graph.nodes[tether.cogIndex].hubPosition;
        }
    }

    return graph;
}

std::vector<CogWiringTether> findCogTethersForEntity(
    const CogWiringGraph& graph,
    const CogReferenceKind entityKind,
    const std::int32_t entityIndex)
{
    std::vector<CogWiringTether> matches;
    if (entityIndex < 0 || !isSpatialKind(entityKind))
    {
        return matches;
    }
    for (const CogWiringTether& tether : graph.tethers)
    {
        if (tether.valid && tether.targetKind == entityKind && tether.targetIndex == entityIndex)
        {
            matches.push_back(tether);
        }
    }
    return matches;
}

std::vector<CogWiringTether> findCogTethersForEntity(
    const CogWiringGraph& graph,
    const SurfaceRef surfaceRef)
{
    std::vector<CogWiringTether> matches;
    if (surfaceRef.sector < 0 || surfaceRef.surface < 0)
    {
        return matches;
    }
    for (const CogWiringTether& tether : graph.tethers)
    {
        if (tether.valid
            && tether.targetKind == CogReferenceKind::surface
            && tether.surfaceRef.has_value()
            && *tether.surfaceRef == surfaceRef)
        {
            matches.push_back(tether);
        }
    }
    return matches;
}

std::vector<CogWiringTether> findCogTethersForEntity(
    const Level& level,
    const CogWiringGraph& graph,
    const Thing& thing)
{
    std::int32_t foundIndex = -1;
    if (!level.things.empty())
    {
        const Thing* begin = level.things.data();
        const Thing* end = begin + level.things.size();
        if (&thing >= begin && &thing < end)
        {
            foundIndex = static_cast<std::int32_t>(&thing - begin);
        }
    }
    if (foundIndex < 0 && thing.id != 0)
    {
        for (std::size_t i = 0; i < level.things.size(); ++i)
        {
            if (level.things[i].id == thing.id)
            {
                foundIndex = static_cast<std::int32_t>(i);
                break;
            }
        }
    }
    if (foundIndex < 0)
    {
        if (const auto byNum = level.tryGetThingIndexByNum(thing.num))
        {
            foundIndex = *byNum;
        }
    }
    return findCogTethersForEntity(graph, CogReferenceKind::thing, foundIndex);
}

std::vector<CogWiringTether> findCogTethersForEntity(
    const Level& level,
    const CogWiringGraph& graph,
    const Sector& sector)
{
    std::int32_t foundIndex = -1;
    if (!level.sectors.empty())
    {
        const Sector* begin = level.sectors.data();
        const Sector* end = begin + level.sectors.size();
        if (&sector >= begin && &sector < end)
        {
            foundIndex = static_cast<std::int32_t>(&sector - begin);
        }
    }
    if (foundIndex < 0 && sector.id != 0)
    {
        for (std::size_t i = 0; i < level.sectors.size(); ++i)
        {
            if (level.sectors[i].id == sector.id)
            {
                foundIndex = static_cast<std::int32_t>(i);
                break;
            }
        }
    }
    if (foundIndex < 0)
    {
        if (const auto byNum = level.tryGetSectorIndexByNum(sector.num))
        {
            foundIndex = *byNum;
        }
    }
    return findCogTethersForEntity(graph, CogReferenceKind::sector, foundIndex);
}

} // namespace sed::level
