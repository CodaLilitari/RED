#pragma once

#include "sed/level.hpp"

#include <cstdint>
#include <optional>
#include <string_view>

namespace sed::level
{

/**
 * Applies a material assignment to `face` while enforcing the adjoin safety guard:
 * assigning a material onto a non-drawn adjoined portal (`adjoin` set and `geo == 0`)
 * never silently flips `geo` to `4` (Texture) unless `allowDrawAdjoin` is explicitly true.
 * Returns true if any field on `face` changed.
 */
inline bool surfaceApplyMaterialGuarded(
    Surface& face,
    const std::string_view materialName,
    const std::int32_t materialIndex,
    const bool allowDrawAdjoin = false,
    const std::optional<std::int32_t> targetGeo = std::nullopt)
{
    bool changed = false;
    if ( face.nMat != materialIndex || face.material != materialName )
    {
        face.material.assign(materialName.data(), materialName.size());
        face.nMat = materialIndex;
        changed = true;
    }

    if ( targetGeo.has_value() )
    {
        const bool isHiddenAdjoin = face.adjoin.has_value()
            && face.geo == static_cast<std::int32_t>(TGeoMode::NotDrawn);
        const bool wouldDrawAdjoin = *targetGeo != static_cast<std::int32_t>(TGeoMode::NotDrawn);
        if ( !(isHiddenAdjoin && wouldDrawAdjoin && !allowDrawAdjoin) )
        {
            if ( face.geo != *targetGeo )
            {
                face.geo = *targetGeo;
                changed = true;
            }
        }
    }
    return changed;
}

/** A storage-slot edit against the specific Level used to review the operation. */
struct SurfaceMaterialEdit
{
    int sector{};
    int surface{};
    int materialIndex{};
    bool allowDrawAdjoin{ false };
    std::optional<std::int32_t> targetGeo{};

    bool operator==(const SurfaceMaterialEdit&) const = default;

    bool validFor(const Level& level) const noexcept
    {
        return sector >= 0 && static_cast<std::size_t>(sector) < level.sectors.size()
            && surface >= 0 && static_cast<std::size_t>(surface) < level.sectors[sector].surfaces.size()
            && materialIndex >= 0 && static_cast<std::size_t>(materialIndex) < level.materials.size();
    }

    /**
     * Returns false for a refused or unchanged edit.
     * On an adjoined portal with `geo == 0`, `geo` is never flipped to drawn (`4`)
     * unless `allowDrawAdjoin` is explicitly true.
     */
    bool apply(Level& level) const
    {
        if ( !validFor(level) )
        {
            return false;
        }
        auto& face = level.sectors[sector].surfaces[surface];
        const auto& name = level.materials[materialIndex];
        return surfaceApplyMaterialGuarded(face, name, materialIndex, allowDrawAdjoin, targetGeo);
    }
};

} // namespace sed::level
