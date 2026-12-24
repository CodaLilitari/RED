#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace sed
{
struct Level;
}

namespace sed::level
{
/** Level fog profiles of the OpenJKDF2-MotS-Fixes engine.
 *
 * That engine draws distance fog in its accelerated SDL renderer when the
 * player has turned level fog on and a `fog.json` names the level's JKL file.
 * The file sits beside the level's other resources as `misc/fog.json`. Retail
 * Jedi Knight, Mysteries of the Sith and JKWeb do not read it.
 *
 * The engine reads the file leniently. A field of the wrong type, a sector
 * key it cannot read, a height zone without a bound and a material name
 * without its extension are all dropped without a message, and the level
 * then plays without that part of its fog. This module reads the file the
 * way the engine does, says what the engine keeps, and checks the result
 * against a level.
 *
 * The rules follow `src/General/sithFog.cpp` and
 * `resource/shaders/default_f.glsl` of CodaLilitari/OpenJKDF2-MotS-Fixes at
 * 6bf09821405ba0f30299050fa941e84c86d78669. Values are kept as `float`, as
 * the engine keeps them.
 */

enum class LevelFogMode : std::uint8_t
{
    Off = 0,
    Linear = 1,
    Exp2 = 2,
};

struct LevelFogColor
{
    float r{};
    float g{};
    float b{};

    constexpr bool operator==(const LevelFogColor&) const noexcept = default;
};

/** The fog fields one JSON object sets. An absent field leaves the value it overrides alone. */
struct LevelFogPatch
{
    std::optional<bool> enabled{};
    std::optional<LevelFogMode> mode{};
    std::optional<bool> radial{};
    /// Each component in 0..1, after the engine's choice between the 0..1 and 0..255 scales.
    std::optional<LevelFogColor> color{};
    std::optional<float> start{};
    std::optional<float> end{};
    std::optional<float> density{};
    std::optional<float> maxOpacity{};
    std::optional<float> skyFogFactor{};
    std::optional<float> emissiveAttenuation{};
    std::optional<float> transitionSec{};

    [[nodiscard]] bool empty() const noexcept;
    bool operator==(const LevelFogPatch&) const noexcept = default;
};

/** Fields applied while the camera's Z lies within the given bounds, both inclusive. */
struct LevelFogHeightZone
{
    std::optional<float> minZ{};
    std::optional<float> maxZ{};
    LevelFogPatch patch{};

    bool operator==(const LevelFogHeightZone&) const noexcept = default;
};

/** Fields applied while the camera is in one of the sectors `first..last`. */
struct LevelFogSectorOverride
{
    /// The key as written, such as "6" or "4-9".
    std::string key{};
    std::int32_t first{};
    std::int32_t last{};
    LevelFogPatch patch{};

    bool operator==(const LevelFogSectorOverride&) const noexcept = default;
};

/** One level's fog as the engine keeps it after reading the file. */
struct LevelFogEntry
{
    LevelFogPatch base{};
    std::optional<LevelFogPatch> underwater{};
    /// In file order, which is the order the engine applies them in.
    std::vector<LevelFogHeightZone> heightZones{};
    /// In the engine's order: by key, compared byte by byte ("10-20" comes before "4-9").
    std::vector<LevelFogSectorOverride> sectors{};
    /// Lower-case MAT file names, sorted, each once.
    std::vector<std::string> skyMaterials{};
    std::vector<std::string> excludeMaterials{};

    bool operator==(const LevelFogEntry&) const noexcept = default;
};

/** What the renderer is given for one camera state. */
struct LevelFogState
{
    bool enabled{};
    LevelFogMode mode{ LevelFogMode::Off };
    bool radial{ true };
    LevelFogColor color{};
    float start{};
    float end{};
    float density{};
    float maxOpacity{};
    float skyFogFactor{};
    float emissiveAttenuation{};
    /// Time the engine takes to blend most of the way to this state from the previous one.
    float transitionSec{};

    constexpr bool operator==(const LevelFogState&) const noexcept = default;
};

enum class LevelFogSeverity : std::uint8_t
{
    /// The engine drops this, or the whole file, and the fog differs from what is written.
    Error,
    /// The engine applies it, probably not as intended.
    Warning,
    Note,
};

struct LevelFogDiagnostic
{
    LevelFogSeverity severity{ LevelFogSeverity::Error };
    std::string code{};
    std::string message{};
    /// Where in the file, such as `levels/canyon.jkl/sectors/4-9/start`. Empty for the whole file.
    std::string path{};
    /// 1-based line in the file, or 0 when the finding has no place in it.
    std::size_t line{};
};

std::string_view levelFogSeverityName(LevelFogSeverity severity) noexcept;
std::string_view levelFogModeName(LevelFogMode mode) noexcept;

/// The engine ignores a larger file.
inline constexpr std::size_t kLevelFogMaxFileBytes = 4u * 1024u * 1024u;

struct LevelFogDocument
{
    /// True when the engine takes at least one level entry from the file.
    bool loads{};
    /// By the name the engine looks a level up under: the lower-case file name without folders.
    std::map<std::string, LevelFogEntry> levels{};
    std::vector<LevelFogDiagnostic> diagnostics{};

    [[nodiscard]] std::size_t count(LevelFogSeverity severity) const noexcept;
};

/** Reads a `fog.json` as the engine reads it. Never throws on the file's content. */
LevelFogDocument readLevelFogDocument(std::string_view text);

/** The name the engine looks a level up under: lower case, without folders. Empty for an unusable name. */
std::string levelFogLevelKey(std::string_view levelFileName);

/** Reads a `sectors` key as the engine does: "N" or "A-B", whole numbers from zero, A not after B. */
std::optional<std::pair<std::int32_t, std::int32_t>> parseLevelFogSectorKey(std::string_view key);

/** The fog the engine aims for with the camera in `sector` at height `cameraZ`.
 *
 * Height zones apply first in their order, then the sector ranges in theirs,
 * then the one exact sector entry, then `underwater` when the camera's sector
 * has the underwater flag. A negative `sector` skips the sector entries.
 */
LevelFogState evaluateLevelFog(const LevelFogEntry& entry, std::int32_t sector, bool underwater,
    float cameraZ) noexcept;

/** How much of a surface's colour the fog replaces at `distance` world units: 0 is none, 1 is all. */
float levelFogFactor(const LevelFogState& state, float distance) noexcept;

/** How the engine's classic renderer fogs a surface. */
enum class LevelFogSurface : std::uint8_t
{
    /// By its distance from the camera.
    Normal,
    /// By `skyFogFactor`, at any distance.
    Sky,
    /// Not at all.
    Exempt,
};

/** The kind of a surface that uses the MAT `material`. `skySurface` is true for the level's own sky surfaces.
 *
 * `excludeMaterials` wins over `skyMaterials` and over the surface's sky flag.
 */
LevelFogSurface levelFogSurface(const LevelFogEntry& entry, std::string_view material, bool skySurface);

/** `levelFogFactor` for a surface of the given kind. */
float levelFogFactor(const LevelFogState& state, float distance, LevelFogSurface surface) noexcept;

/** The nearest distance at which the fog reaches `factor`, or nothing when it never does. */
std::optional<float> levelFogDistanceForFactor(const LevelFogState& state, float factor) noexcept;

/** One sector's fog at the height of its middle. */
struct LevelFogSectorState
{
    std::int32_t sector{ -1 };
    bool underwater{};
    LevelFogState state{};
    /// A height zone's bound lies inside the sector and changes the fog there.
    bool variesWithHeight{};
};

/** Two sectors joined by a portal, with different fog on each side. */
struct LevelFogStep
{
    std::int32_t sector{ -1 };
    std::int32_t surface{ -1 };
    std::int32_t otherSector{ -1 };
    /// The player's camera can pass the portal, so the fog changes there in play. Otherwise the player only sees
    /// through it, and the far room is drawn with the fog of the room the camera is in.
    bool crossable{};
    LevelFogState from{};
    LevelFogState to{};
    /// Fog is on at one side and off at the other.
    bool toggles{};
    /// The largest difference of a colour component, 0..1.
    float colorChange{};
    /// The difference of the fog factors at `compareDistance`.
    float factorChange{};
};

struct LevelFogAuditOptions
{
    /// Steps kept in the report, largest first. The count stays complete.
    std::size_t maxSteps{ 32 };
    /// The distance at which the two sides of a portal are compared.
    float compareDistance{ 8.0f };
};

struct LevelFogAudit
{
    std::vector<LevelFogDiagnostic> diagnostics{};
    /// One per sector, in sector order.
    std::vector<LevelFogSectorState> sectors{};
    std::size_t foggedSectors{};
    std::size_t underwaterSectors{};
    std::size_t distinctStates{};
    std::size_t stepCount{};
    /// Of those, the ones the player's camera can pass.
    std::size_t crossableStepCount{};
    /// Portals a camera can pass first, then fog that switches on or off, then the largest change.
    std::vector<LevelFogStep> steps{};
    bool usesSkySurfaces{};

    [[nodiscard]] std::size_t count(LevelFogSeverity severity) const noexcept;
};

/** Checks one level's fog entry against the level it is for. Reads both, changes neither. */
LevelFogAudit auditLevelFog(const Level& level, const LevelFogEntry& entry, const LevelFogAuditOptions& options = {});

/** Sectors that share a set of fog fields. */
struct LevelFogSectorGroup
{
    std::vector<std::int32_t> sectors{};
    LevelFogPatch patch{};
};

/** A level's fog as a designer states it, with sectors by index instead of by key. */
struct LevelFogRequest
{
    LevelFogPatch base{};
    std::optional<LevelFogPatch> underwater{};
    std::vector<LevelFogHeightZone> heightZones{};
    std::vector<LevelFogSectorGroup> sectorGroups{};
    std::vector<std::string> skyMaterials{};
    std::vector<std::string> excludeMaterials{};
};

struct LevelFogBuild
{
    bool ok{};
    std::string errorCode{};
    std::string error{};
    LevelFogEntry entry{};
};

/** Turns a request into the entry the engine reads back unchanged.
 *
 * Refuses a value the engine would clamp, drop or read differently, sector
 * groups that share a sector or name one the level lacks, and a material name
 * that is not a MAT file name. Sector groups become the fewest keys that cover
 * them, each sector under one key, so the engine's key order cannot matter.
 */
LevelFogBuild buildLevelFogEntry(const Level& level, const LevelFogRequest& request);

struct LevelFogWrite
{
    bool ok{};
    std::string errorCode{};
    std::string error{};
    /// UTF-8 text ending in a line feed.
    std::string text{};
    /// The entry this one replaced, as the engine read it, when the file had one for the level.
    bool replaced{};
};

/** Writes `entry` for `levelKey` into a `fog.json`.
 *
 * With an empty `existingText` the result holds this one level. Otherwise the
 * other levels' entries and any members this module does not know are kept as
 * written, numbers included; only their layout is redone. Refuses an existing
 * file the engine would ignore, and one with two keys for this level.
 */
LevelFogWrite writeLevelFogDocument(std::string_view levelKey, const LevelFogEntry& entry,
    std::string_view existingText = {});

/** Writes a `fog.json` that holds exactly `levels`, such as the ones `readLevelFogDocument` keeps of a file.
 *
 * Refuses entries the engine would not read back unchanged.
 */
LevelFogWrite writeLevelFogDocument(const std::map<std::string, LevelFogEntry>& levels);

} // namespace sed::level
