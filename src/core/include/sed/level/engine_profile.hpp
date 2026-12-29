#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

#include "sed/assets/mat_units.hpp"
#include "sed/level.hpp"

namespace sed::level
{

/**
 * Target Sith-family engine profile governing authoring audits, runtime headroom,
 * render budget capacities, sky validation, and episode/mod packaging rules.
 */
enum class EngineProfileId : std::uint8_t
{
    RetailJk = 0,
    RetailMots = 1,
    OpenJkdf2MotsFixes = 2,
    JkWeb = 3,
};

/**
 * Engine-verified limits and feature capabilities for one target profile.
 *
 * Hard format/loader ceilings (24 verts/surface, 512v/768uv/512f/4 geosets per
 * 3DO mesh, 16 cels / 4 resident mips per MAT, 8 KEY markers / 64 puppet nodes)
 * remain identical across retail, OpenJedaii, and JKWeb.
 */
struct EngineProfileSpec
{
    EngineProfileId id{ EngineProfileId::RetailJk };
    std::string_view name{};
    std::string_view displayName{};
    std::string_view description{};

    // Universal hard caps (shared across retail, OpenJedaii, and JKWeb).
    std::size_t maxVerticesPerSurface{ 24u };
    std::size_t maxModel3doVerticesPerMesh{ 512u };
    std::size_t maxModel3doTexVerticesPerMesh{ 768u };
    std::size_t maxModel3doFacesPerMesh{ 512u };
    std::size_t maxModel3doGeosets{ 4u };
    std::size_t maxMatCels{ 16u };
    std::size_t maxResidentMatMips{ 4u };
    std::size_t maxKeyMarkers{ 8u };
    std::size_t maxPuppetNodes{ 64u };
    std::size_t maxPuppetTracks{ 4u };
    std::size_t maxParticles{ 64u };
    std::size_t maxAiActors{ 256u };
    std::size_t maxDynamicSceneLights{ 32u };
    std::size_t maxCameraLights{ 64u };
    std::size_t maxGobEntryPathLength{ 127u };
    std::size_t maxMountedGobs{ 64u };

    // Profile-dependent runtime and renderer ceilings.
    std::size_t maxWorldThings{ 641u };
    std::uint32_t maxWorldThingSlots{ 639u };
    std::size_t maxSyncThings{ 16u };
    std::size_t maxVisibleSectors{ 128u };
    std::size_t maxPass2Sectors{ 160u };
    std::size_t maxAlphaSurfaces{ 32u };
    std::size_t maxSurfaceClipIters{ 25u };
    std::size_t maxBatchTriangles{ 1'024u };
    std::size_t maxBatchVertices{ 32'768u };
    std::size_t maxFlushVertices{ 1'024u };
    std::size_t maxGpuTextureSlots{ 512u };
    std::size_t maxWorldResourceIds{ 2'048u };
    std::size_t maxWorldModels{ 2'048u };
    std::size_t maxWorldSounds{ 2'048u };
    std::size_t maxPlayingSounds{ 32u };
    std::size_t maxCogSymbols{ 512u };
    std::size_t maxCogLinks{ 512u };
    std::size_t maxCogStack{ 64u };
    std::size_t maxCogAstDepth{ 512u };
    std::size_t maxJklLineBytes{ 1'024u };
    std::size_t maxJklLineArgs{ 128u };
    std::size_t maxEpisodes{ 64u };
    double cameraZNear{ 1.0 / 64.0 };
    double cameraZFar{ 64.0 };
    std::int32_t maxRecommendedSkyMatWidth{ 256 };
    std::int32_t maxDirectMatDiskMips{ 4 };

    // JKWeb WASM / browser P2P / IndexedDB caps (0 when not bounded by browser transport).
    std::uint64_t maxMapBytes{ 0u };
    std::uint64_t maxModBytes{ 0u };
    std::uint64_t maxPackBytes{ 0u };
    std::uint64_t maxIndexedDbBytes{ 0u };
    std::size_t maxModFiles{ 0u };
    std::size_t maxModDirectoryDepth{ 0u };
    std::uint64_t wasmInitialMemoryBytes{ 0u };
    std::uint64_t wasmRecommendedRamWarningBytes{ 0u };
    std::uint64_t wasmHardRamCeilingBytes{ 0u };
    std::uint64_t webRtcTransferBytesPerSec{ 0u };
    std::size_t deflateBlockBytes{ 0u };

    // Feature flags.
    bool isRetail{ true };
    bool isModern{ false };
    bool supportsJkdf2RgbLighting{ false };
    bool supportsJkdf2ArchLighting{ false };
    bool supportsMotsRgbAndArch{ false };
    bool supportsLevelFogJson{ false };
    bool supportsJkgmPbr{ false };
    bool supportsOnlineCoop{ false };
    bool supportsMusicPlayback{ true };
    bool hasWasmRamAndP2pCaps{ false };
    bool expands16BitMatToRgba8OnUpload{ false };
    bool supportsOversized1MipMats{ false };

    /** Size at which the engine draws a MAT over 256 pixels. */
    assets::MatUnitRule matUnitRule{ assets::MatUnitRule::perPixel };
};

/**
 * Whether MATs over 256 pixels differ in size between the engines that play `project`. They do for JK and MotS. IJIM
 * stores whole pictures. DroidWorks differs by mode instead, see `matUnitRuleFor`.
 */
[[nodiscard]] constexpr bool matUnitsDependOnEngine(const ProjectType project) noexcept
{
    return project == ProjectType::JKDF2 || project == ProjectType::MOTS;
}

/**
 * Size of MATs over 256 pixels in a level of `project`: the engine's `rule` where it matters, else every pixel.
 *
 * DroidWorks was drawn in software, which counts every pixel, and OpenJedaii draws its missions that way by default.
 * `droidWorksEnhanced` asks for OpenJedaii's enhanced mode instead: OpenGL, where a side covers at most 256 units.
 */
[[nodiscard]] constexpr assets::MatUnitRule matUnitRuleFor(
    const ProjectType project, const assets::MatUnitRule rule, const bool droidWorksEnhanced = false) noexcept
{
    if ( project == ProjectType::DroidWorks && droidWorksEnhanced )
    {
        return assets::MatUnitRule::atMost256;
    }
    return matUnitsDependOnEngine(project) ? rule : assets::MatUnitRule::perPixel;
}

/** Returns the canonical kebab-case name of `id`. */
[[nodiscard]] std::string_view engineProfileName(EngineProfileId id) noexcept;

/**
 * Parses a canonical profile name (`retail-jk`, `retail-mots`, `openjkdf2-mots-fixes`,
 * `jkweb`) or supported alias (`retail`, `jk`, `jkdf2`, `mots`, `openjedaii`, `openjkdf2`, `mots-fixes`).
 * The `retail` alias selects `RetailMots` when `defaultGame == ProjectType::MOTS`,
 * otherwise `RetailJk`. Returns std::nullopt for unknown values.
 */
[[nodiscard]] std::optional<EngineProfileId> parseEngineProfileId(
    std::string_view text,
    ProjectType defaultGame = ProjectType::JKDF2) noexcept;

/** Returns the default retail profile corresponding to `level.kind`. */
[[nodiscard]] EngineProfileId defaultRetailProfileForLevel(const Level& level) noexcept;

/** Returns the authoritative capability & limit table entry for `id`. */
[[nodiscard]] const EngineProfileSpec& engineProfileSpec(EngineProfileId id) noexcept;

/** Returns all four authoritative target engine profiles in canonical enum order. */
[[nodiscard]] std::span<const EngineProfileSpec> allEngineProfiles() noexcept;

} // namespace sed::level
