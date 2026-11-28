#include "sed/level/linked_prefabs.hpp"

#include "sed/level/cleave.hpp"
#include "sed/level/transform.hpp"
#include "sed/text.hpp"

#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <unordered_set>

namespace sed::level
{
namespace
{

LinkedPrefabDefinition* findDefinition(Level& level, const std::string_view definitionId) noexcept
{
    for ( LinkedPrefabDefinition& def : level.linkedPrefabDefinitions )
    {
        if ( def.id == definitionId )
        {
            return &def;
        }
    }
    return nullptr;
}

void applyMaterialOverridesToSectors(
    Level& level,
    const std::span<const std::int32_t> sectorIndices,
    const std::span<const std::pair<std::string, std::string>> overrides)
{
    if ( overrides.empty() )
    {
        return;
    }
    std::unordered_map<std::string, std::string> map{};
    for ( const auto& [fromMat, toMat] : overrides )
    {
        if ( !fromMat.empty() && !toMat.empty() )
        {
            map[sed::text::lowerAscii(fromMat)] = toMat;
        }
    }
    if ( map.empty() )
    {
        return;
    }
    for ( const std::int32_t secIdx : sectorIndices )
    {
        if ( secIdx < 0 || static_cast<std::size_t>(secIdx) >= level.sectors.size() )
        {
            continue;
        }
        for ( Surface& surf : level.sectors[static_cast<std::size_t>(secIdx)].surfaces )
        {
            const auto it = map.find(sed::text::lowerAscii(surf.material));
            if ( it != map.end() )
            {
                surf.material = it->second;
            }
        }
    }
}

bool applyInstanceRotation(
    Level& level,
    const std::span<const std::int32_t> sectorIndices,
    const TVector& origin,
    const TVector& rotation)
{
    if ( std::abs(rotation.z) > 1e-9 )
    {
        if ( !levelRotateSectorsChecked(level, sectorIndices, TVector{ 0.0, 0.0, 1.0 }, origin.x, origin.y, origin.z, rotation.z) )
        {
            return false;
        }
    }
    if ( std::abs(rotation.y) > 1e-9 )
    {
        if ( !levelRotateSectorsChecked(level, sectorIndices, TVector{ 0.0, 1.0, 0.0 }, origin.x, origin.y, origin.z, rotation.y) )
        {
            return false;
        }
    }
    if ( std::abs(rotation.x) > 1e-9 )
    {
        if ( !levelRotateSectorsChecked(level, sectorIndices, TVector{ 1.0, 0.0, 0.0 }, origin.x, origin.y, origin.z, rotation.x) )
        {
            return false;
        }
    }
    return true;
}

std::string nextInstanceId(const Level& level)
{
    std::size_t n = level.linkedPrefabInstances.size() + 1;
    for ( ;; ++n )
    {
        const std::string candidate = "inst_" + std::to_string(n);
        const bool exists = std::any_of(
            level.linkedPrefabInstances.begin(),
            level.linkedPrefabInstances.end(),
            [&](const LinkedPrefabInstance& inst) { return inst.instanceId == candidate; });
        if ( !exists )
        {
            return candidate;
        }
    }
}

} // namespace

std::optional<std::string> levelRegisterLinkedPrefab(
    Level& level,
    const std::string_view name,
    const std::span<const std::int32_t> sourceSectors,
    const std::int32_t primarySector)
{
    if ( name.empty() )
    {
        return std::nullopt;
    }
    const std::optional<Prefab> prefab = makePrefab(level, sourceSectors, primarySector);
    if ( !prefab )
    {
        return std::nullopt;
    }
    const std::optional<std::string> serialized = savePrefabText(*prefab);
    if ( !serialized )
    {
        return std::nullopt;
    }

    const std::string lowerName = sed::text::lowerAscii(name);
    for ( LinkedPrefabDefinition& existing : level.linkedPrefabDefinitions )
    {
        if ( sed::text::lowerAscii(existing.name) == lowerName )
        {
            existing.serializedPrefabText = *serialized;
            existing.contentSha256Hex = prefab->contentSha256Hex;
            return existing.id;
        }
    }

    const std::string id = "prefab_" + prefab->contentSha256Hex.substr(0, 12) + "_"
        + std::to_string(level.linkedPrefabDefinitions.size() + 1);
    level.linkedPrefabDefinitions.push_back(LinkedPrefabDefinition{
        id,
        std::string(name),
        *serialized,
        prefab->contentSha256Hex,
    });
    return id;
}

LinkedPrefabPlaceResult levelPlaceLinkedPrefabInstance(
    Level& level,
    const std::string_view definitionId,
    const TVector& origin,
    const TVector& rotation,
    const std::span<const std::pair<std::string, std::string>> materialOverrides)
{
    LinkedPrefabPlaceResult out{};
    const LinkedPrefabDefinition* def = findDefinition(level, definitionId);
    if ( def == nullptr )
    {
        out.error = "Unknown linked prefab definition.";
        return out;
    }
    const std::optional<Prefab> prefab = loadPrefabFromText(def->serializedPrefabText);
    if ( !prefab )
    {
        out.error = "Stored linked prefab payload is invalid or tampered.";
        return out;
    }

    Level candidate = level;
    const std::optional<EntityPasteResult> pasted = insertPrefab(candidate, *prefab, origin);
    if ( !pasted || pasted->indices.empty() )
    {
        out.error = "Failed to instantiate linked prefab.";
        return out;
    }

    if ( !applyInstanceRotation(candidate, pasted->indices, origin, rotation) )
    {
        out.error = "Failed to rotate linked prefab instance.";
        return out;
    }
    applyMaterialOverridesToSectors(candidate, pasted->indices, materialOverrides);

    LinkedPrefabInstance instance{};
    instance.instanceId = nextInstanceId(candidate);
    instance.definitionId = def->id;
    instance.origin = origin;
    instance.rotation = rotation;
    for ( const std::int32_t secIdx : pasted->indices )
    {
        instance.sectorIds.push_back(candidate.sectors[static_cast<std::size_t>(secIdx)].id);
    }
    instance.materialOverrides.assign(materialOverrides.begin(), materialOverrides.end());

    out.instanceId = instance.instanceId;
    out.sectorIndices = pasted->indices;
    candidate.linkedPrefabInstances.push_back(std::move(instance));
    level = std::move(candidate);
    out.ok = true;
    return out;
}

LinkedPrefabPropagateResult levelUpdateLinkedPrefabDefinition(
    Level& level,
    const std::string_view definitionId,
    const Prefab& updatedPrefab)
{
    LinkedPrefabPropagateResult out{};
    if ( !prefabHasValidHash(updatedPrefab) )
    {
        out.error = "Updated prefab failed hash validation.";
        return out;
    }
    const std::optional<std::string> serialized = savePrefabText(updatedPrefab);
    if ( !serialized )
    {
        out.error = "Updated prefab could not be serialized.";
        return out;
    }

    Level candidate = level;
    LinkedPrefabDefinition* def = findDefinition(candidate, definitionId);
    if ( def == nullptr )
    {
        out.error = "Unknown linked prefab definition.";
        return out;
    }

    def->serializedPrefabText = *serialized;
    def->contentSha256Hex = updatedPrefab.contentSha256Hex;

    for ( LinkedPrefabInstance& inst : candidate.linkedPrefabInstances )
    {
        if ( inst.definitionId != definitionId )
        {
            continue;
        }
        // Locate current sector indices belonging to this instance by stable Sector::id
        std::unordered_set<std::int32_t> ownedIds(inst.sectorIds.begin(), inst.sectorIds.end());
        std::vector<std::int32_t> indicesToDelete{};
        for ( std::size_t i = 0; i < candidate.sectors.size(); ++i )
        {
            if ( ownedIds.contains(candidate.sectors[i].id) )
            {
                indicesToDelete.push_back(static_cast<std::int32_t>(i));
            }
        }
        // Delete highest index first so lower indices remain valid
        std::sort(indicesToDelete.rbegin(), indicesToDelete.rend());
        for ( const std::int32_t secIdx : indicesToDelete )
        {
            if ( !levelDeleteSector(candidate, secIdx) )
            {
                out.error = "Failed to remove previous linked prefab sector during propagation.";
                return out;
            }
            ++out.sectorsRemoved;
        }

        const std::optional<EntityPasteResult> pasted = insertPrefab(candidate, updatedPrefab, inst.origin);
        if ( !pasted || pasted->indices.empty() )
        {
            out.error = "Failed to re-instantiate linked prefab during propagation.";
            return out;
        }
        if ( !applyInstanceRotation(candidate, pasted->indices, inst.origin, inst.rotation) )
        {
            out.error = "Failed to apply instance rotation during propagation.";
            return out;
        }
        applyMaterialOverridesToSectors(candidate, pasted->indices, inst.materialOverrides);

        inst.sectorIds.clear();
        for ( const std::int32_t secIdx : pasted->indices )
        {
            inst.sectorIds.push_back(candidate.sectors[static_cast<std::size_t>(secIdx)].id);
            ++out.sectorsCreated;
        }
        ++out.instancesUpdated;
    }

    level = std::move(candidate);
    out.ok = true;
    return out;
}

bool levelDetachLinkedPrefabInstance(Level& level, const std::string_view instanceId)
{
    const std::size_t before = level.linkedPrefabInstances.size();
    level.linkedPrefabInstances.erase(
        std::remove_if(
            level.linkedPrefabInstances.begin(),
            level.linkedPrefabInstances.end(),
            [&](const LinkedPrefabInstance& inst)
            {
                return inst.instanceId == instanceId;
            }),
        level.linkedPrefabInstances.end());
    return level.linkedPrefabInstances.size() != before;
}

} // namespace sed::level
