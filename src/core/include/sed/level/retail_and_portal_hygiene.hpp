#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "sed/assets/cog_compiler.hpp"
#include "sed/assets/cog_preflight.hpp"
#include "sed/assets/resource_locator.hpp"
#include "sed/level.hpp"

namespace sed::level
{

struct UnreachableSurfaceIssue
{
    SurfaceRef surface{};
    std::int32_t cogIndex{ -1 };
    std::string cogName{};
    double minEyeDistance{};
    double maxAllowedReach{};
    std::string message{};
};

/**
 * Verifies that player-activated COG surfaces (`mask & 0x40`, `activated` surface links,
 * or switch/door surface bindings) lie within `maxUseReach` (retail `sithPlayer_Activate`:
 * `0.165` JKU) of the eye-locus polygon `{ x + (0,0,eyeHeightAboveFloor) : x in F_walk }`
 * of at least one reachable walkable floor (`normal.z > 0.80`) in the owning or passably
 * adjoined (`SAF_Move`) neighbor sector.
 */
[[nodiscard]] std::vector<UnreachableSurfaceIssue> lintUnreachableActivatedSurfaces(
    const Level& level,
    double maxUseReach = 0.165,
    double eyeHeightAboveFloor = 0.102,
    const assets::ResourceLocator* resources = nullptr);

struct CogBytecodePerfIssue
{
    assets::CogDiagnosticSeverity severity{ assets::CogDiagnosticSeverity::warning };
    std::string code{};
    std::int32_t line{ 0 };
    std::string symbolOrLabel{};
    std::string message{};
};

/**
 * Audits COG source text for three retail bytecode & runtime performance hazards:
 * - `label_shadows_message_slot` (`error`): non-handler code label or `call`/`goto` target
 *   sharing a global COG message name (`fire:`, `trigger:`, etc.) that overwrites the
 *   exported message dispatch slot in `sithCogParse`.
 * - `integer_literal_overflow` (`warning`): integer literal outside `[-2147483647, 2147483647]`.
 * - `pulse_full_thing_scan` (`warning`): `pulse:` handler (or subroutine called by `pulse:`)
 *   looping over `GetThingCount()`.
 */
[[nodiscard]] std::vector<CogBytecodePerfIssue> lintCogBytecodeAndPerfHazards(
    std::string_view fileName,
    std::string_view text,
    assets::CogPreflightTarget target = assets::CogPreflightTarget::jk);

struct ZeroAmbientSectorIssue
{
    std::int32_t sectorIndex{ -1 };
    float minBakedCornerLight{};
    float maxBakedCornerLight{};
    std::string message{};
};

/**
 * Flags playable sectors where `sector.ambient == 0` while baked world corner light `> 0`,
 * which causes retail JK/MotS to render first-person weapons and actors pitch-black.
 */
[[nodiscard]] std::vector<ZeroAmbientSectorIssue> lintZeroAmbientPlayableSectors(
    const Level& level);

/**
 * Lifts `sector.ambient` in zero-ambient playable sectors (all flagged sectors when `sectors`
 * is empty, or only within `sectors`) to `min(bakedCornerLight)` so actor/weapon shading
 * becomes visible while world corner shading stays unchanged.
 */
std::size_t levelLiftZeroSectorAmbientsToCornerFloor(
    Level& level,
    std::span<const std::int32_t> sectors = {});

struct MotsPaletteInJkIssue
{
    std::string materialName{};
    std::size_t highPaletteEntryCount{};
    std::size_t affectedTexelCount{};
    std::uint8_t firstHighIndex{};
    std::string message{};
};

/**
 * In `ProjectType::JKDF2`, inspects 8-bit indexed `.mat` files referenced by `level`
 * and flags materials using palette indices `192..254` where MotS `dflt.cmp` diverges
 * from JK `dflt.cmp`.
 */
[[nodiscard]] std::vector<MotsPaletteInJkIssue> lintMotsHighPaletteInJkMats(
    const Level& level,
    const assets::ResourceLocator& resources);

enum class PortalHygieneSeverity : std::uint8_t
{
    Info = 0,
    Warning = 1,
    Error = 2,
};

struct PortalSkyHygieneFinding
{
    PortalHygieneSeverity severity{ PortalHygieneSeverity::Warning };
    std::string code{};
    SurfaceRef surface{ -1, -1 };
    SurfaceRef mirrorSurface{ -1, -1 };
    std::string message{};
};

struct PortalSkyHygieneOptions
{
    bool checkHomPortals{ true };
    bool checkAsymmetricPortals{ true };
    bool checkSkySurfaces{ true };
    bool checkFogRange{ true };
};

struct PortalSkyHygieneReport
{
    std::vector<PortalSkyHygieneFinding> findings{};

    [[nodiscard]] bool hasErrors() const noexcept;
    [[nodiscard]] bool hasFinding(std::string_view code) const noexcept;
};

/**
 * `EWOK` / `Sky Flagger` portal, secret-wall, HOM, sky, and fog auditor:
 * - `unadjoined_not_drawn_hom` (`Error`): `!adjoin && geo == 0 && !(surfaceFlags & 0x600)`.
 * - `one_way_secret_wall_candidate` (`Info`) vs `broken_asymmetric_adjoin` (`Warning`)
 *   when one portal side is `geo == 0` and its mirror is opaque `geo == 4`.
 * - `conflicting_sky_flags` (`Error`): `(surfaceFlags & 0x600) == 0x600`.
 * - `sky_surface_adjoined_or_unlit` (`Warning`): sky face with `adjoin`, `geo == 0`, or `light != 0`.
 * - `invalid_fog_depth_range` (`Warning`): `fog.enabled && (fogEnd <= fogStart || fogStart < 0)`.
 */
[[nodiscard]] PortalSkyHygieneReport auditPortalAndSkyHygiene(
    const Level& level,
    const PortalSkyHygieneOptions& options = {});

struct HiddenAdjoinMaterialPurgeResult
{
    std::size_t purgedSurfaceCount{};
    std::size_t preservedCogSurfaceCount{};
    std::size_t materialsBefore{};
    std::size_t materialsAfter{};
};

/**
 * Clears leftover `surface.material` (`nMat = -1`) on hidden `adjoin && geo == 0` portals
 * not referenced by any `PlacedCog`, capturing/preserving `Surface::preAdjoinMemory` so
 * `levelUnadjoinSurfaceRestoringMemory` still restores the original wall material while
 * compacting unused slots from `level.materials`.
 */
HiddenAdjoinMaterialPurgeResult levelPurgeHiddenAdjoinMaterials(
    Level& level,
    bool preserveCogReferenced = true);

enum class SkySurfaceKind : std::uint8_t
{
    ClearSky = 0,
    Horizon = 1,
    Ceiling = 2,
};

/**
 * Applies `SF_SkyHorizon (0x200)`, `SF_SkyCeiling (0x400)`, or `ClearSky` to `surfaces`,
 * enforcing `geo = 4` and `light = 0` (`FULLYLIT`) on sky surfaces while preserving
 * unrelated `surfaceFlags` bits.
 */
std::size_t levelApplySkySurfaceProfile(
    Level& level,
    std::span<const SurfaceRef> surfaces,
    SkySurfaceKind kind);

} // namespace sed::level
