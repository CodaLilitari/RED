#include "sed/level/cog_logical_bindings.hpp"

#include "cog_reference_utils.hpp"

#include <algorithm>
#include <set>
#include <unordered_map>
#include <unordered_set>

namespace sed::level
{
namespace
{

bool isValidSurface(const Level& level, const SurfaceRef ref) noexcept
{
    if ( ref.sector < 0 || static_cast<std::size_t>(ref.sector) >= level.sectors.size() )
    {
        return false;
    }
    const Sector& sector = level.sectors[static_cast<std::size_t>(ref.sector)];
    return ref.surface >= 0 && static_cast<std::size_t>(ref.surface) < sector.surfaces.size();
}

CogLogicalBinding* findBinding(
    Level& level,
    const std::int32_t cogId,
    const std::size_t parameterIndex) noexcept
{
    for ( CogLogicalBinding& binding : level.cogLogicalBindings )
    {
        if ( binding.cogId == cogId && binding.parameterIndex == parameterIndex )
        {
            return &binding;
        }
    }
    return nullptr;
}

const CogLogicalBinding* findBinding(
    const Level& level,
    const std::int32_t cogId,
    const std::size_t parameterIndex) noexcept
{
    for ( const CogLogicalBinding& binding : level.cogLogicalBindings )
    {
        if ( binding.cogId == cogId && binding.parameterIndex == parameterIndex )
        {
            return &binding;
        }
    }
    return nullptr;
}

std::uint64_t syncNextLogicalId(Level& level) noexcept
{
    std::uint64_t maxUsed = 0;
    for ( const Sector& sector : level.sectors )
    {
        maxUsed = std::max(maxUsed, sector.logicalId);
        for ( const Surface& surface : sector.surfaces )
        {
            maxUsed = std::max(maxUsed, surface.logicalId);
        }
    }
    for ( const CogLogicalBinding& binding : level.cogLogicalBindings )
    {
        maxUsed = std::max(maxUsed, binding.logicalId);
    }
    if ( level.nextLogicalId <= maxUsed )
    {
        level.nextLogicalId = maxUsed + 1u;
    }
    if ( level.nextLogicalId == 0u )
    {
        level.nextLogicalId = 1u;
    }
    return level.nextLogicalId;
}

std::uint64_t allocateNextLogicalId(Level& level) noexcept
{
    (void)syncNextLogicalId(level);
    return level.nextLogicalId++;
}

} // namespace

std::size_t levelEnsureCogLogicalBindings(Level& level)
{
    (void)syncNextLogicalId(level);
    std::size_t created = 0;

    for ( const Cog& cog : level.cogs )
    {
        for ( std::size_t valueIndex = 0; valueIndex < cog.values.size(); ++valueIndex )
        {
            const CogValue& value = cog.values[valueIndex];
            if ( value.type != ValueType::ptr )
            {
                continue;
            }
            if ( value.cogType == CogType::surface )
            {
                const std::optional<SurfaceRef> surfaceRef = detail::resolveCogSurfaceReference(level, value);
                if ( !surfaceRef || !isValidSurface(level, *surfaceRef) )
                {
                    continue;
                }
                Surface& surface = level.sectors[static_cast<std::size_t>(surfaceRef->sector)]
                                       .surfaces[static_cast<std::size_t>(surfaceRef->surface)];
                CogLogicalBinding* existing = findBinding(level, cog.id, valueIndex);
                if ( existing != nullptr && existing->targetType == CogType::surface && existing->logicalId != 0u )
                {
                    if ( surface.logicalId == 0u )
                    {
                        surface.logicalId = existing->logicalId;
                    }
                    else
                    {
                        existing->logicalId = surface.logicalId;
                    }
                    continue;
                }
                if ( surface.logicalId == 0u )
                {
                    surface.logicalId = allocateNextLogicalId(level);
                }
                if ( existing != nullptr )
                {
                    existing->targetType = CogType::surface;
                    existing->logicalId = surface.logicalId;
                }
                else
                {
                    level.cogLogicalBindings.push_back(CogLogicalBinding{
                        cog.id,
                        valueIndex,
                        CogType::surface,
                        surface.logicalId,
                        CogSplitPolicy::Auto,
                    });
                    ++created;
                }
            }
            else if ( value.cogType == CogType::sec )
            {
                if ( value.intValue < 0 || static_cast<std::size_t>(value.intValue) >= level.sectors.size() )
                {
                    continue;
                }
                Sector& sector = level.sectors[static_cast<std::size_t>(value.intValue)];
                CogLogicalBinding* existing = findBinding(level, cog.id, valueIndex);
                if ( existing != nullptr && existing->targetType == CogType::sec && existing->logicalId != 0u )
                {
                    if ( sector.logicalId == 0u )
                    {
                        sector.logicalId = existing->logicalId;
                    }
                    else
                    {
                        existing->logicalId = sector.logicalId;
                    }
                    continue;
                }
                if ( sector.logicalId == 0u )
                {
                    sector.logicalId = allocateNextLogicalId(level);
                }
                if ( existing != nullptr )
                {
                    existing->targetType = CogType::sec;
                    existing->logicalId = sector.logicalId;
                }
                else
                {
                    level.cogLogicalBindings.push_back(CogLogicalBinding{
                        cog.id,
                        valueIndex,
                        CogType::sec,
                        sector.logicalId,
                        CogSplitPolicy::Auto,
                    });
                    ++created;
                }
            }
        }
    }

    return created;
}

std::vector<SurfaceRef> levelSurfacesForLogicalId(const Level& level, const std::uint64_t logicalId)
{
    std::vector<SurfaceRef> out{};
    if ( logicalId == 0u )
    {
        return out;
    }
    for ( std::size_t sectorIndex = 0; sectorIndex < level.sectors.size(); ++sectorIndex )
    {
        const Sector& sector = level.sectors[sectorIndex];
        for ( std::size_t surfaceIndex = 0; surfaceIndex < sector.surfaces.size(); ++surfaceIndex )
        {
            if ( sector.surfaces[surfaceIndex].logicalId == logicalId )
            {
                out.push_back(SurfaceRef{
                    static_cast<std::int32_t>(sectorIndex),
                    static_cast<std::int32_t>(surfaceIndex),
                });
            }
        }
    }
    return out;
}

std::vector<std::int32_t> levelSectorsForLogicalId(const Level& level, const std::uint64_t logicalId)
{
    std::vector<std::int32_t> out{};
    if ( logicalId == 0u )
    {
        return out;
    }
    for ( std::size_t sectorIndex = 0; sectorIndex < level.sectors.size(); ++sectorIndex )
    {
        if ( level.sectors[sectorIndex].logicalId == logicalId )
        {
            out.push_back(static_cast<std::int32_t>(sectorIndex));
        }
    }
    return out;
}

std::vector<SurfaceRef> levelCollectCogBoundSurfaces(const Level& level)
{
    std::set<std::pair<std::int32_t, std::int32_t>> bound{};
    std::unordered_set<std::uint64_t> logicalIds{};

    for ( const Cog& cog : level.cogs )
    {
        for ( const CogValue& value : cog.values )
        {
            if ( value.type != ValueType::ptr || value.cogType != CogType::surface )
            {
                continue;
            }
            if ( const std::optional<SurfaceRef> ref = detail::resolveCogSurfaceReference(level, value) )
            {
                if ( isValidSurface(level, *ref) )
                {
                    bound.emplace(ref->sector, ref->surface);
                    const std::uint64_t lid = level.sectors[static_cast<std::size_t>(ref->sector)]
                                                  .surfaces[static_cast<std::size_t>(ref->surface)]
                                                  .logicalId;
                    if ( lid != 0u )
                    {
                        logicalIds.insert(lid);
                    }
                }
            }
        }
    }

    for ( const CogLogicalBinding& binding : level.cogLogicalBindings )
    {
        if ( binding.targetType == CogType::surface && binding.logicalId != 0u )
        {
            logicalIds.insert(binding.logicalId);
        }
    }

    if ( !logicalIds.empty() )
    {
        for ( std::size_t sectorIndex = 0; sectorIndex < level.sectors.size(); ++sectorIndex )
        {
            const Sector& sector = level.sectors[sectorIndex];
            for ( std::size_t surfaceIndex = 0; surfaceIndex < sector.surfaces.size(); ++surfaceIndex )
            {
                if ( logicalIds.contains(sector.surfaces[surfaceIndex].logicalId) )
                {
                    bound.emplace(
                        static_cast<std::int32_t>(sectorIndex),
                        static_cast<std::int32_t>(surfaceIndex));
                }
            }
        }
    }

    std::vector<SurfaceRef> out{};
    out.reserve(bound.size());
    for ( const auto& [sectorIndex, surfaceIndex] : bound )
    {
        out.push_back(SurfaceRef{ sectorIndex, surfaceIndex });
    }
    return out;
}

std::vector<std::int32_t> levelCollectCogBoundSectors(const Level& level)
{
    std::set<std::int32_t> bound{};
    std::unordered_set<std::uint64_t> logicalIds{};

    for ( const Cog& cog : level.cogs )
    {
        for ( const CogValue& value : cog.values )
        {
            if ( value.type != ValueType::ptr || value.cogType != CogType::sec )
            {
                continue;
            }
            if ( value.intValue >= 0 && static_cast<std::size_t>(value.intValue) < level.sectors.size() )
            {
                bound.insert(value.intValue);
                const std::uint64_t lid = level.sectors[static_cast<std::size_t>(value.intValue)].logicalId;
                if ( lid != 0u )
                {
                    logicalIds.insert(lid);
                }
            }
        }
    }

    for ( const CogLogicalBinding& binding : level.cogLogicalBindings )
    {
        if ( binding.targetType == CogType::sec && binding.logicalId != 0u )
        {
            logicalIds.insert(binding.logicalId);
        }
    }

    if ( !logicalIds.empty() )
    {
        for ( std::size_t sectorIndex = 0; sectorIndex < level.sectors.size(); ++sectorIndex )
        {
            if ( logicalIds.contains(level.sectors[sectorIndex].logicalId) )
            {
                bound.insert(static_cast<std::int32_t>(sectorIndex));
            }
        }
    }

    return std::vector<std::int32_t>(bound.begin(), bound.end());
}

std::vector<std::int32_t> levelCollectCogBoundThings(const Level& level)
{
    std::set<std::int32_t> bound{};
    for ( const Cog& cog : level.cogs )
    {
        for ( const CogValue& value : cog.values )
        {
            if ( value.type == ValueType::ptr && value.cogType == CogType::thing
                && value.intValue >= 0
                && static_cast<std::size_t>(value.intValue) < level.things.size() )
            {
                bound.insert(value.intValue);
            }
        }
    }
    return std::vector<std::int32_t>(bound.begin(), bound.end());
}

bool levelIsSurfaceCogProtected(
    const Level& level, const SurfaceRef surfaceRef, const bool anyCogBinding)
{
    if ( !isValidSurface(level, surfaceRef) )
    {
        return false;
    }
    const std::uint64_t lid = level.sectors[static_cast<std::size_t>(surfaceRef.sector)]
                                  .surfaces[static_cast<std::size_t>(surfaceRef.surface)]
                                  .logicalId;

    for ( const CogLogicalBinding& binding : level.cogLogicalBindings )
    {
        if ( binding.targetType == CogType::surface && lid != 0u && binding.logicalId == lid )
        {
            if ( anyCogBinding || binding.policy == CogSplitPolicy::Protect )
            {
                return true;
            }
        }
    }

    for ( const Cog& cog : level.cogs )
    {
        for ( std::size_t valueIndex = 0; valueIndex < cog.values.size(); ++valueIndex )
        {
            const CogValue& value = cog.values[valueIndex];
            if ( value.type != ValueType::ptr || value.cogType != CogType::surface )
            {
                continue;
            }
            const std::optional<SurfaceRef> resolved = detail::resolveCogSurfaceReference(level, value);
            if ( !resolved || *resolved != surfaceRef )
            {
                continue;
            }
            const CogLogicalBinding* binding = findBinding(level, cog.id, valueIndex);
            if ( anyCogBinding || (binding != nullptr && binding->policy == CogSplitPolicy::Protect) )
            {
                return true;
            }
        }
    }
    return false;
}

bool levelIsSectorCogProtected(
    const Level& level, const std::int32_t sectorIndex, const bool anyCogBinding)
{
    if ( sectorIndex < 0 || static_cast<std::size_t>(sectorIndex) >= level.sectors.size() )
    {
        return false;
    }
    const std::uint64_t lid = level.sectors[static_cast<std::size_t>(sectorIndex)].logicalId;

    for ( const CogLogicalBinding& binding : level.cogLogicalBindings )
    {
        if ( binding.targetType == CogType::sec && lid != 0u && binding.logicalId == lid )
        {
            if ( anyCogBinding || binding.policy == CogSplitPolicy::Protect )
            {
                return true;
            }
        }
    }

    for ( const Cog& cog : level.cogs )
    {
        for ( std::size_t valueIndex = 0; valueIndex < cog.values.size(); ++valueIndex )
        {
            const CogValue& value = cog.values[valueIndex];
            if ( value.type != ValueType::ptr || value.cogType != CogType::sec
                || value.intValue != sectorIndex )
            {
                continue;
            }
            const CogLogicalBinding* binding = findBinding(level, cog.id, valueIndex);
            if ( anyCogBinding || (binding != nullptr && binding->policy == CogSplitPolicy::Protect) )
            {
                return true;
            }
        }
    }
    return false;
}

bool levelSetCogSplitPolicy(
    Level& level,
    const std::int32_t cogIndex,
    const std::size_t parameterIndex,
    const CogSplitPolicy policy)
{
    if ( cogIndex < 0 || static_cast<std::size_t>(cogIndex) >= level.cogs.size() )
    {
        return false;
    }
    const Cog& cog = level.cogs[static_cast<std::size_t>(cogIndex)];
    if ( parameterIndex >= cog.values.size() )
    {
        return false;
    }
    const CogValue& value = cog.values[parameterIndex];
    if ( value.type != ValueType::ptr
        || (value.cogType != CogType::surface && value.cogType != CogType::sec) )
    {
        return false;
    }

    (void)levelEnsureCogLogicalBindings(level);
    CogLogicalBinding* binding = findBinding(level, cog.id, parameterIndex);
    if ( binding == nullptr )
    {
        return false;
    }
    binding->policy = policy;
    return true;
}

std::size_t levelPruneStaleCogLogicalBindings(Level& level)
{
    std::unordered_set<std::int32_t> activeCogs{};
    for ( const Cog& cog : level.cogs )
    {
        activeCogs.insert(cog.id);
    }

    std::unordered_set<std::uint64_t> activeSurfaceIds{};
    std::unordered_set<std::uint64_t> activeSectorIds{};
    for ( const Sector& sector : level.sectors )
    {
        if ( sector.logicalId != 0u )
        {
            activeSectorIds.insert(sector.logicalId);
        }
        for ( const Surface& surface : sector.surfaces )
        {
            if ( surface.logicalId != 0u )
            {
                activeSurfaceIds.insert(surface.logicalId);
            }
        }
    }

    const std::size_t before = level.cogLogicalBindings.size();
    level.cogLogicalBindings.erase(
        std::remove_if(
            level.cogLogicalBindings.begin(),
            level.cogLogicalBindings.end(),
            [&](const CogLogicalBinding& binding)
            {
                if ( !activeCogs.contains(binding.cogId) || binding.logicalId == 0u )
                {
                    return true;
                }
                if ( binding.targetType == CogType::surface )
                {
                    return !activeSurfaceIds.contains(binding.logicalId);
                }
                if ( binding.targetType == CogType::sec )
                {
                    return !activeSectorIds.contains(binding.logicalId);
                }
                return true;
            }),
        level.cogLogicalBindings.end());
    return before - level.cogLogicalBindings.size();
}

} // namespace sed::level
