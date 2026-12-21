#include "sed/level/workspace_sets.hpp"

#include "sed/level/cleave.hpp"
#include "sed/level/edit.hpp"
#include "sed/text.hpp"

#include <algorithm>
#include <queue>
#include <set>
#include <stdexcept>
#include <unordered_set>

namespace sed::level
{
namespace
{

template <typename T>
void sortUnique(std::vector<T>& items)
{
    std::sort(items.begin(), items.end());
    items.erase(std::unique(items.begin(), items.end()), items.end());
}

void sortUniqueSurfaces(std::vector<SurfaceRef>& items)
{
    std::sort(items.begin(), items.end(), [](const SurfaceRef a, const SurfaceRef b)
    {
        return a.sector != b.sector ? a.sector < b.sector : a.surface < b.surface;
    });
    items.erase(std::unique(items.begin(), items.end()), items.end());
}

SelectionSet normalizeSet(SelectionSet set)
{
    sortUnique(set.sectors);
    sortUniqueSurfaces(set.surfaces);
    sortUnique(set.things);
    sortUnique(set.lights);
    return set;
}

} // namespace

bool levelUpsertSelectionSet(Level& level, const SelectionSet& set)
{
    if ( set.name.empty() )
    {
        return false;
    }
    SelectionSet normalized = normalizeSet(set);
    const std::string key = sed::text::lowerAscii(normalized.name);
    for ( SelectionSet& existing : level.selectionSets )
    {
        if ( sed::text::lowerAscii(existing.name) == key )
        {
            existing = std::move(normalized);
            return true;
        }
    }
    level.selectionSets.push_back(std::move(normalized));
    return true;
}

bool levelRemoveSelectionSet(Level& level, const std::string_view name)
{
    const std::string key = sed::text::lowerAscii(name);
    const std::size_t before = level.selectionSets.size();
    level.selectionSets.erase(
        std::remove_if(
            level.selectionSets.begin(),
            level.selectionSets.end(),
            [&](const SelectionSet& set)
            {
                return sed::text::lowerAscii(set.name) == key;
            }),
        level.selectionSets.end());
    return level.selectionSets.size() != before;
}

const SelectionSet* levelFindSelectionSet(
    const Level& level, const std::string_view name) noexcept
{
    const std::string key = sed::text::lowerAscii(name);
    for ( const SelectionSet& set : level.selectionSets )
    {
        if ( sed::text::lowerAscii(set.name) == key )
        {
            return &set;
        }
    }
    return nullptr;
}

SelectionSet levelUnionSelectionSets(
    const SelectionSet& a, const SelectionSet& b, const std::string_view name)
{
    SelectionSet out{};
    out.name = std::string(name);
    out.sectors = a.sectors;
    out.sectors.insert(out.sectors.end(), b.sectors.begin(), b.sectors.end());
    out.surfaces = a.surfaces;
    out.surfaces.insert(out.surfaces.end(), b.surfaces.begin(), b.surfaces.end());
    out.things = a.things;
    out.things.insert(out.things.end(), b.things.begin(), b.things.end());
    out.lights = a.lights;
    out.lights.insert(out.lights.end(), b.lights.begin(), b.lights.end());
    return normalizeSet(std::move(out));
}

SelectionSet levelIntersectSelectionSets(
    const SelectionSet& a, const SelectionSet& b, const std::string_view name)
{
    SelectionSet na = normalizeSet(a);
    SelectionSet nb = normalizeSet(b);
    SelectionSet out{};
    out.name = std::string(name);
    std::set_intersection(
        na.sectors.begin(), na.sectors.end(),
        nb.sectors.begin(), nb.sectors.end(),
        std::back_inserter(out.sectors));
    std::set_intersection(
        na.surfaces.begin(), na.surfaces.end(),
        nb.surfaces.begin(), nb.surfaces.end(),
        std::back_inserter(out.surfaces),
        [](const SurfaceRef x, const SurfaceRef y)
        {
            return x.sector != y.sector ? x.sector < y.sector : x.surface < y.surface;
        });
    std::set_intersection(
        na.things.begin(), na.things.end(),
        nb.things.begin(), nb.things.end(),
        std::back_inserter(out.things));
    std::set_intersection(
        na.lights.begin(), na.lights.end(),
        nb.lights.begin(), nb.lights.end(),
        std::back_inserter(out.lights));
    return out;
}

bool levelSetSectorEditorFlags(
    Level& level,
    const std::span<const std::int32_t> sectors,
    const std::uint32_t setMask,
    const std::uint32_t clearMask)
{
    bool changed = false;
    for ( const std::int32_t secIdx : sectors )
    {
        if ( secIdx < 0 || static_cast<std::size_t>(secIdx) >= level.sectors.size() )
        {
            continue;
        }
        std::uint32_t& flags = level.sectors[static_cast<std::size_t>(secIdx)].editorFlags;
        const std::uint32_t next = (flags | setMask) & ~clearMask;
        if ( next != flags )
        {
            flags = next;
            changed = true;
        }
    }
    return changed;
}

bool levelSetThingEditorFlags(
    Level& level,
    const std::span<const std::int32_t> things,
    const std::uint32_t setMask,
    const std::uint32_t clearMask)
{
    bool changed = false;
    for ( const std::int32_t thingIdx : things )
    {
        if ( thingIdx < 0 || static_cast<std::size_t>(thingIdx) >= level.things.size() )
        {
            continue;
        }
        std::uint32_t& flags = level.things[static_cast<std::size_t>(thingIdx)].editorFlags;
        const std::uint32_t next = (flags | setMask) & ~clearMask;
        if ( next != flags )
        {
            flags = next;
            changed = true;
        }
    }
    return changed;
}

bool levelIsSectorPinned(const Level& level, const std::int32_t sectorIndex) noexcept
{
    if ( sectorIndex < 0 || static_cast<std::size_t>(sectorIndex) >= level.sectors.size() )
    {
        return false;
    }
    return (level.sectors[static_cast<std::size_t>(sectorIndex)].editorFlags & EF_Pinned) != 0u;
}

bool levelIsThingPinned(const Level& level, const std::int32_t thingIndex) noexcept
{
    if ( thingIndex < 0 || static_cast<std::size_t>(thingIndex) >= level.things.size() )
    {
        return false;
    }
    return (level.things[static_cast<std::size_t>(thingIndex)].editorFlags & EF_Pinned) != 0u;
}

bool levelHasDoNotExportEntities(const Level& level) noexcept
{
    const auto isGuide = [](const auto& entity)
    {
        return (entity.editorFlags & EF_DoNotExport) != 0u;
    };
    return std::any_of(level.things.begin(), level.things.end(), isGuide)
        || std::any_of(level.sectors.begin(), level.sectors.end(), isGuide);
}

Level levelStripDoNotExportEntities(const Level& level)
{
    if ( !levelHasDoNotExportEntities(level) )
    {
        return level;
    }
    if ( level.hasPendingJklCogValues() )
    {
        throw std::runtime_error(
            "Resolve imported COG parameters before removing guides from the export.");
    }
    for ( std::size_t i = 0; i < level.things.size(); ++i )
    {
        const Thing& thing = level.things[i];
        if ( (thing.editorFlags & EF_DoNotExport) == 0u && thing.sector >= 0
            && static_cast<std::size_t>(thing.sector) < level.sectors.size()
            && (level.sectors[static_cast<std::size_t>(thing.sector)].editorFlags & EF_DoNotExport) != 0u )
        {
            throw std::runtime_error("Thing " + std::to_string(i) + " is in guide sector "
                + std::to_string(thing.sector) + ". Move it or mark it as a guide before export.");
        }
    }
    Level out = level;
    for ( std::ptrdiff_t i = static_cast<std::ptrdiff_t>(out.things.size()) - 1; i >= 0; --i )
    {
        if ( (out.things[static_cast<std::size_t>(i)].editorFlags & EF_DoNotExport) != 0u )
        {
            if ( !levelDeleteThing(out, static_cast<std::int32_t>(i)) )
            {
                throw std::runtime_error("Could not remove a guide Thing from the export.");
            }
        }
    }
    for ( std::ptrdiff_t i = static_cast<std::ptrdiff_t>(out.sectors.size()) - 1; i >= 0; --i )
    {
        if ( (out.sectors[static_cast<std::size_t>(i)].editorFlags & EF_DoNotExport) != 0u )
        {
            if ( !levelDeleteSector(out, static_cast<std::int32_t>(i)) )
            {
                throw std::runtime_error("Could not remove a guide sector from the export.");
            }
            // The writer indexes these rows by current sector even when
            // topology changes invalidate the original geometry numbering.
            if ( static_cast<std::size_t>(i) < out.retainedJklSectorUnknownLines.size() )
            {
                out.retainedJklSectorUnknownLines.erase(out.retainedJklSectorUnknownLines.begin() + i);
            }
            if ( static_cast<std::size_t>(i) < out.importedGeoMaterialIndices.size() )
            {
                out.importedGeoMaterialIndices.erase(out.importedGeoMaterialIndices.begin() + i);
            }
        }
    }
    return out;
}

std::vector<std::int32_t> levelCollectAdjoinHopSectors(
    const Level& level,
    const std::span<const std::int32_t> seedSectors,
    const std::int32_t maxHops)
{
    if ( maxHops < 0 || level.sectors.empty() )
    {
        return {};
    }
    std::set<std::int32_t> visited{};
    std::queue<std::pair<std::int32_t, std::int32_t>> frontier{};
    for ( const std::int32_t s : seedSectors )
    {
        if ( s >= 0 && static_cast<std::size_t>(s) < level.sectors.size() && visited.insert(s).second )
        {
            frontier.emplace(s, 0);
        }
    }

    while ( !frontier.empty() )
    {
        const auto [current, depth] = frontier.front();
        frontier.pop();
        if ( depth >= maxHops )
        {
            continue;
        }
        const Sector& sec = level.sectors[static_cast<std::size_t>(current)];
        for ( const Surface& surf : sec.surfaces )
        {
            if ( !surf.adjoin )
            {
                continue;
            }
            const std::int32_t neighbor = surf.adjoin->sector;
            if ( neighbor >= 0 && static_cast<std::size_t>(neighbor) < level.sectors.size()
                && visited.insert(neighbor).second )
            {
                frontier.emplace(neighbor, depth + 1);
            }
        }
    }
    return std::vector<std::int32_t>(visited.begin(), visited.end());
}

} // namespace sed::level
