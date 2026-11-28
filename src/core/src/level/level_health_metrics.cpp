#include "sed/level/level_health_metrics.hpp"

#include "sed/text.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <queue>
#include <set>
#include <unordered_map>
#include <unordered_set>

namespace sed::level
{
namespace
{

double polygonArea(const Sector& sector, const Surface& surface) noexcept
{
    if ( surface.vertices.size() < 3 )
    {
        return 0.0;
    }
    const std::int32_t i0 = surface.vertices[0];
    if ( i0 < 0 || static_cast<std::size_t>(i0) >= sector.vertices.size() )
    {
        return 0.0;
    }
    const Vertex& v0 = sector.vertices[static_cast<std::size_t>(i0)];
    const TVector p0{ v0.x, v0.y, v0.z };
    double area = 0.0;
    for ( std::size_t k = 1; k + 1 < surface.vertices.size(); ++k )
    {
        const std::int32_t i1 = surface.vertices[k];
        const std::int32_t i2 = surface.vertices[k + 1];
        if ( i1 < 0 || i2 < 0
            || static_cast<std::size_t>(i1) >= sector.vertices.size()
            || static_cast<std::size_t>(i2) >= sector.vertices.size() )
        {
            return 0.0;
        }
        const Vertex& v1 = sector.vertices[static_cast<std::size_t>(i1)];
        const Vertex& v2 = sector.vertices[static_cast<std::size_t>(i2)];
        const TVector e1{ v1.x - p0.x, v1.y - p0.y, v1.z - p0.z };
        const TVector e2{ v2.x - p0.x, v2.y - p0.y, v2.z - p0.z };
        area += 0.5 * e1.Cross(e2).Length();
    }
    return area;
}

double quantile(std::vector<double>& values, const double q)
{
    if ( values.empty() )
    {
        return 0.0;
    }
    std::sort(values.begin(), values.end());
    const double pos = std::clamp(q, 0.0, 1.0) * static_cast<double>(values.size() - 1);
    const std::size_t lo = static_cast<std::size_t>(std::floor(pos));
    const std::size_t hi = std::min(values.size() - 1, lo + 1);
    const double frac = pos - static_cast<double>(lo);
    return values[lo] * (1.0 - frac) + values[hi] * frac;
}

bool isWeaponTemplateName(const std::string& lowerName)
{
    static const std::unordered_set<std::string> weapons{
        "strifle", "bryarpistol", "repeater", "raildet", "crossbow",
        "concussion", "thermdet", "seqcharge", "lightsaber", "carbine",
        "es_rifle", "m_strifle", "m_repeater", "m_raildet", "m_crossbow",
        "m_concussion", "m_eweb", "m_carbonite",
    };
    return weapons.contains(lowerName);
}

} // namespace

LevelHealthMetrics levelComputeHealthMetrics(const Level& level)
{
    LevelHealthMetrics m{};
    m.sectors = level.sectors.size();
    m.cogInstances = level.cogs.size();

    std::unordered_map<std::string, std::size_t> matCounts{};
    std::set<std::int64_t> quantizedFloorHeights{};
    std::vector<double> cornerLights{};
    double falloffSum = 0.0;
    std::size_t falloffCount = 0;
    std::size_t visibleSurfaces = 0;
    std::size_t shadowSurfaces = 0;
    std::size_t ambientSectors = 0;

    std::set<std::pair<std::int32_t, std::int32_t>> undirectedAdjoinEdges{};
    std::vector<std::unordered_set<std::int32_t>> adjacency(level.sectors.size());

    for ( std::size_t s = 0; s < level.sectors.size(); ++s )
    {
        const Sector& sec = level.sectors[s];
        if ( !sec.sound.empty() && sec.sound != "-" )
        {
            ++ambientSectors;
        }
        for ( const Surface& surf : sec.surfaces )
        {
            ++m.surfaces;
            if ( surf.adjoin )
            {
                const std::int32_t nb = surf.adjoin->sector;
                if ( nb >= 0 && static_cast<std::size_t>(nb) < level.sectors.size()
                    && static_cast<std::size_t>(nb) != s )
                {
                    const std::int32_t a = std::min(static_cast<std::int32_t>(s), nb);
                    const std::int32_t b = std::max(static_cast<std::int32_t>(s), nb);
                    undirectedAdjoinEdges.emplace(a, b);
                    adjacency[s].insert(nb);
                    adjacency[static_cast<std::size_t>(nb)].insert(static_cast<std::int32_t>(s));
                }
            }
            if ( !surf.adjoin && surf.geo != 0 )
            {
                ++visibleSurfaces;
                if ( !surf.material.empty() && surf.material != "-" )
                {
                    ++matCounts[sed::text::lowerAscii(surf.material)];
                }
            }
            // Floor detection: upward-facing surface normal (z > 0.7)
            if ( !surf.adjoin && surf.normal.z > 0.7 && !surf.vertices.empty() )
            {
                m.floorAreaJku2 += polygonArea(sec, surf);
                double zSum = 0.0;
                for ( const std::int32_t vi : surf.vertices )
                {
                    if ( vi >= 0 && static_cast<std::size_t>(vi) < sec.vertices.size() )
                    {
                        zSum += sec.vertices[static_cast<std::size_t>(vi)].z;
                    }
                }
                const double meanZ = zSum / static_cast<double>(surf.vertices.size());
                quantizedFloorHeights.insert(static_cast<std::int64_t>(std::llround(meanZ * 100.0)));
            }

            if ( !surf.texVertices.empty() && !surf.adjoin )
            {
                double minL = std::numeric_limits<double>::infinity();
                double maxL = -std::numeric_limits<double>::infinity();
                double sumL = 0.0;
                for ( const TexVertex& tv : surf.texVertices )
                {
                    const double l = static_cast<double>(tv.color.intensity());
                    cornerLights.push_back(l);
                    minL = std::min(minL, l);
                    maxL = std::max(maxL, l);
                    sumL += l;
                }
                const double meanL = sumL / static_cast<double>(surf.texVertices.size());
                if ( meanL < 0.35 )
                {
                    ++shadowSurfaces;
                }
                if ( maxL >= minL )
                {
                    falloffSum += (maxL - minL);
                    ++falloffCount;
                }
            }
        }
    }

    if ( m.floorAreaJku2 > 1e-6 )
    {
        m.visibleSurfacesPer100Jku2 = static_cast<double>(visibleSurfaces) * 100.0 / m.floorAreaJku2;
    }
    m.distinctMaterials = matCounts.size();
    std::size_t totalMatSurfaces = 0;
    std::size_t topMatCount = 0;
    for ( const auto& [mat, cnt] : matCounts )
    {
        totalMatSurfaces += cnt;
        topMatCount = std::max(topMatCount, cnt);
    }
    if ( totalMatSurfaces > 0 )
    {
        m.topMaterialShare = static_cast<double>(topMatCount) / static_cast<double>(totalMatSurfaces);
    }
    m.distinctFloorHeights = quantizedFloorHeights.size();

    if ( visibleSurfaces > 0 )
    {
        m.shadowSurfaceShare = static_cast<double>(shadowSurfaces) / static_cast<double>(visibleSurfaces);
    }
    if ( !cornerLights.empty() )
    {
        m.medianCornerLight = quantile(cornerLights, 0.50);
        const double p90 = quantile(cornerLights, 0.90);
        const double p10 = quantile(cornerLights, 0.10);
        m.lightContrastP90MinusP10 = p90 - p10;
    }
    if ( falloffCount > 0 )
    {
        m.meanWithinSurfaceLightFalloff = falloffSum / static_cast<double>(falloffCount);
    }
    if ( m.sectors > 0 )
    {
        m.ambientSoundSectorShare = static_cast<double>(ambientSectors) / static_cast<double>(m.sectors);
    }

    // Cycle rank (E - V + C) and dead-end count of the sector adjoin graph
    std::vector<std::uint8_t> visited(level.sectors.size(), 0u);
    std::size_t components = 0;
    for ( std::size_t i = 0; i < level.sectors.size(); ++i )
    {
        if ( adjacency[i].size() <= 1 )
        {
            ++m.deadEndSectors;
        }
        if ( visited[i] != 0u )
        {
            continue;
        }
        ++components;
        std::queue<std::size_t> q{};
        q.push(i);
        visited[i] = 1u;
        while ( !q.empty() )
        {
            const std::size_t cur = q.front();
            q.pop();
            for ( const std::int32_t nb : adjacency[cur] )
            {
                const std::size_t u = static_cast<std::size_t>(nb);
                if ( visited[u] == 0u )
                {
                    visited[u] = 1u;
                    q.push(u);
                }
            }
        }
    }
    const std::size_t edges = undirectedAdjoinEdges.size();
    if ( edges + components > m.sectors )
    {
        m.sectorLoopCount = edges + components - m.sectors;
    }
    if ( m.sectors > 0 )
    {
        m.sectorLoopsPer100Sectors = static_cast<double>(m.sectorLoopCount) * 100.0 / static_cast<double>(m.sectors);
    }

    // Thing metrics: spawns, distinct prop templates/models, weapons
    std::vector<TVector> starts{};
    std::vector<TVector> weapons{};
    std::unordered_set<std::string> weaponKinds{};
    std::unordered_set<std::string> propTemplates{};

    for ( const Thing& t : level.things )
    {
        const std::string tpl = sed::text::lowerAscii(t.templateName.empty() ? t.name : t.templateName);
        if ( tpl == "walkplayer" || tpl == "shirtplayer" )
        {
            starts.push_back({ t.x, t.y, t.z });
        }
        else if ( isWeaponTemplateName(tpl) )
        {
            weapons.push_back({ t.x, t.y, t.z });
            weaponKinds.insert(tpl);
        }
        else if ( !tpl.empty() && tpl != "ghost" )
        {
            propTemplates.insert(tpl);
        }
    }

    m.distinctPropModels = propTemplates.size();
    m.playerStarts = starts.size();
    m.weaponPickups = weapons.size();
    m.distinctWeaponKinds = weaponKinds.size();
    if ( m.playerStarts > 0 )
    {
        m.floorAreaPerStart = m.floorAreaJku2 / static_cast<double>(m.playerStarts);
    }
    if ( m.floorAreaJku2 > 1e-6 )
    {
        m.weaponsPer100Jku2 = static_cast<double>(m.weaponPickups) * 100.0 / m.floorAreaJku2;
    }

    if ( starts.size() >= 2 )
    {
        std::vector<double> nearestStart{};
        nearestStart.reserve(starts.size());
        for ( std::size_t i = 0; i < starts.size(); ++i )
        {
            double best = std::numeric_limits<double>::infinity();
            for ( std::size_t j = 0; j < starts.size(); ++j )
            {
                if ( i == j ) continue;
                best = std::min(best, starts[i].Distance(starts[j].x, starts[j].y, starts[j].z));
            }
            if ( std::isfinite(best) )
            {
                nearestStart.push_back(best);
            }
        }
        m.medianStartSpacing = quantile(nearestStart, 0.50);
    }

    if ( !starts.empty() && !weapons.empty() )
    {
        std::vector<double> nearestWep{};
        nearestWep.reserve(starts.size());
        for ( const TVector& s : starts )
        {
            double best = std::numeric_limits<double>::infinity();
            for ( const TVector& w : weapons )
            {
                best = std::min(best, s.Distance(w.x, w.y, w.z));
            }
            if ( std::isfinite(best) )
            {
                nearestWep.push_back(best);
            }
        }
        m.medianStartToWeaponDistance = quantile(nearestWep, 0.50);
    }

    return m;
}

} // namespace sed::level
