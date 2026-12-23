#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "sed/level.hpp"

namespace sed::assets
{

inline constexpr std::int32_t kLevelFogSchemaVersion = 1;
inline constexpr std::size_t kLevelFogMaxJsonBytes = 4u * 1024u * 1024u;

/** Depth fog falloff mode matching OpenJKDF2-MotS-Fixes `sithFogMode_t`. */
enum class LevelFogMode : std::uint8_t
{
    Off = 0,
    Linear = 1,
    Exp2 = 2,
};

/** Surface fog classification matching `sithFogSurfaceClass_t`. */
enum class LevelFogSurfaceClass : std::uint8_t
{
    Normal = 0,
    Sky = 1,
    Exempt = 2,
};

/** Severity for fog schema and level-aware diagnostics. */
enum class LevelFogSeverity : std::uint8_t
{
    Info = 0,
    Warning = 1,
    Error = 2,
};

struct LevelFogDiagnostic
{
    LevelFogSeverity severity{ LevelFogSeverity::Error };
    std::string code{};
    std::string path{};
    std::string message{};
};

/** Resolved fog parameters matching `sithFog.cpp` (`FogProfile` / `std3DFogParams`). */
struct LevelFogProfile
{
    bool enabled{ false };
    LevelFogMode mode{ LevelFogMode::Linear };
    bool radial{ true };
    std::array<float, 3> color{ 0.0f, 0.0f, 0.0f };
    float start{ 2.0f };
    float end{ 24.0f };
    float density{ 0.05f };
    float maxOpacity{ 1.0f };
    float skyFogFactor{ 0.0f };
    float emissiveAttenuation{ 0.75f };
    float transitionSec{ 0.4f };

    constexpr bool operator==(const LevelFogProfile&) const noexcept = default;
};

/** Partial override patch applied on top of a `LevelFogProfile`. */
struct LevelFogPatch
{
    std::optional<bool> enabled{};
    std::optional<LevelFogMode> mode{};
    std::optional<bool> radial{};
    std::optional<std::array<float, 3>> color{};
    std::optional<float> start{};
    std::optional<float> end{};
    std::optional<float> density{};
    std::optional<float> maxOpacity{};
    std::optional<float> skyFogFactor{};
    std::optional<float> emissiveAttenuation{};
    std::optional<float> transitionSec{};

    [[nodiscard]] bool empty() const noexcept;
};

/** Inclusive camera-Z height zone override (`heightZones[]`). */
struct LevelFogHeightZone
{
    std::optional<float> minZ{};
    std::optional<float> maxZ{};
    LevelFogPatch patch{};
};

/** Single-sector or inclusive range override (`sectors{"4-9": ..., "6": ...}`). */
struct LevelFogSectorOverride
{
    std::int32_t minSector{ 0 };
    std::int32_t maxSector{ 0 };
    LevelFogPatch patch{};

    [[nodiscard]] bool isRange() const noexcept { return maxSector > minSector; }
};

/** Complete per-level fog configuration (`levels["<map>.jkl"]`). */
struct LevelFogEntry
{
    LevelFogProfile base{};
    std::optional<LevelFogPatch> underwater{};
    std::vector<LevelFogHeightZone> heightZones{};
    std::vector<LevelFogSectorOverride> sectorOverrides{};
    std::vector<std::string> skyMaterials{};
    std::vector<std::string> excludeMaterials{};
};

/** Root `misc/fog.json` (`schemaVersion: 1`) document. */
struct LevelFogDocument
{
    std::int32_t schemaVersion{ kLevelFogSchemaVersion };
    std::map<std::string, LevelFogEntry> levels{};
};

struct LevelFogParseResult
{
    bool ok{ false };
    LevelFogDocument document{};
    std::vector<LevelFogDiagnostic> diagnostics{};
};

struct LevelFogScaffoldOptions
{
    std::string preset{ "mist" };
    std::optional<LevelFogPatch> baseOverride{};
    bool autoDetectSkyMaterials{ true };
    bool autoDetectUnderwater{ true };
};

/** Normalizes a JKL or MAT path to a lowercase basename across `/` and `\\`. */
[[nodiscard]] std::string normalizeFogBasename(std::string_view name);

/**
 * Normalizes a level path or key (`.jkl`, `.sed`, `.jed`, `.ned`, or bare stem)
 * to its canonical lowercase `.jkl` key used by `misc/fog.json` (`sithFog.cpp`).
 * Returns an empty string when `levelFilename` has no basename.
 */
[[nodiscard]] std::string normalizeFogLevelKey(std::string_view levelFilename);

/** Returns canonical mode string (`"off"`, `"linear"`, `"exp2"`). */
[[nodiscard]] std::string_view levelFogModeName(LevelFogMode mode) noexcept;

/** Applies an override patch onto a profile without altering unspecified fields. */
void applyLevelFogPatch(LevelFogProfile& dst, const LevelFogPatch& patch) noexcept;

/**
 * Parses and validates an OpenJKDF2-MotS-Fixes `misc/fog.json` document
 * (`schemaVersion: 1`, `<= 4 MiB`, `levels["<map>.jkl"]`).
 */
[[nodiscard]] LevelFogParseResult parseLevelFogJson(std::string_view jsonText);

/** Deterministically serializes a `LevelFogDocument` into canonical `misc/fog.json`. */
[[nodiscard]] std::string serializeLevelFogJson(const LevelFogDocument& document);

/**
 * Evaluates effective fog parameters for a camera state in exact `sithFog.cpp`
 * precedence order: `base` -> `heightZones` (array order) -> `sectors` ranges ->
 * exact `sectors` ID -> `underwater`.
 */
[[nodiscard]] LevelFogProfile evaluateLevelFog(
    const LevelFogEntry& entry,
    std::int32_t sectorId,
    bool underwater,
    float cameraZ) noexcept;

/**
 * Classifies a surface/material as `Normal`, `Sky`, or `Exempt`.
 * `excludeMaterials` takes priority over `skyMaterials` and sky surface flags.
 */
[[nodiscard]] LevelFogSurfaceClass classifyLevelFogMaterial(
    const LevelFogEntry& entry,
    std::string_view materialName,
    bool surfaceIsSky) noexcept;

/**
 * Computes per-pixel fog blend factor in `[0, 1]` matching `default_f.glsl`.
 */
[[nodiscard]] float computeLevelFogFactor(
    const LevelFogProfile& profile,
    float fogDistance,
    LevelFogSurfaceClass surfaceClass) noexcept;

/**
 * Validates a `LevelFogEntry` against an authored `Level`:
 * checks sector IDs/ranges against `level.sectors.size()`, overlapping sector
 * ranges, `heightZones` against sector Z bounds, `SECF_Underwater` presence,
 * `skyMaterials`/`excludeMaterials` coverage, and linear/exp2 parameter sanity.
 */
[[nodiscard]] std::vector<LevelFogDiagnostic> validateLevelFogForLevel(
    const LevelFogEntry& entry,
    const Level& level,
    std::string_view levelKey = {});

/**
 * Auto-scaffolds a valid `LevelFogDocument` (`schemaVersion: 1`) for `level`,
 * detecting `skyMaterials` from `SF_SkyCeiling`/`SF_SkyHorizon` surfaces and
 * suggesting an `underwater` override when `SECF_Underwater` sectors exist.
 */
[[nodiscard]] LevelFogDocument scaffoldLevelFogForLevel(
    const Level& level,
    std::string_view levelFilename,
    const LevelFogScaffoldOptions& options = {});

} // namespace sed::assets
