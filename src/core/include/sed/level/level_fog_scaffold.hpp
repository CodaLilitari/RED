#pragma once

#include "sed/level/level_fog.hpp"

#include <cstdint>
#include <optional>
#include <string_view>

namespace sed::level
{
/** Starting points for a level's fog. They are RED's own; the engine knows only the fields they set. */
enum class LevelFogPreset : std::uint8_t
{
    /// Pale haze that closes in just before the level's far end.
    Mist,
    /// Blue-grey haze for wide outdoor levels, measured by depth so it does not curve on long walls.
    Canyon,
    /// Near-black exp2 fog that swallows a room.
    Horror,
    /// Murky green water everywhere.
    Underwater,
    /// The level's own fog switched off, for a level that has fog in some places only.
    Clear,
};

/** The preset called "mist", "canyon", "horror", "underwater" or "clear". */
std::optional<LevelFogPreset> levelFogPresetFromName(std::string_view name) noexcept;

struct LevelFogScaffoldOptions
{
    LevelFogPreset preset{ LevelFogPreset::Mist };
    /// Fields that replace the preset's.
    LevelFogPatch base{};
};

/** A first fog entry for a level, for its designer to adjust.
 *
 * The distance at which the fog closes follows the level's size. Textures it draws more often as sky than on ordinary
 * surfaces go on `skyMaterials`, so the same sky on a model is fogged alike. A level with underwater sectors gets
 * `underwater` fields. Fields the resulting mode does not read are left out unless `options.base` sets them.
 */
LevelFogEntry scaffoldLevelFog(const Level& level, const LevelFogScaffoldOptions& options = {});

} // namespace sed::level
