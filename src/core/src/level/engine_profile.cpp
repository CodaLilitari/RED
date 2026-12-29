#include "sed/level/engine_profile.hpp"

#include "sed/text.hpp"

#include <array>

namespace sed::level
{
namespace
{

constexpr std::uint64_t kMiB = 1024ull * 1024ull;
constexpr std::uint64_t kGiB = 1024ull * 1024ull * 1024ull;

constexpr std::array<EngineProfileSpec, 4> kProfiles = { {
    // RetailJk: LucasArts Jedi Knight: Dark Forces II (JK.EXE 1.01)
    EngineProfileSpec{
        .id = EngineProfileId::RetailJk,
        .name = "retail-jk",
        .displayName = "Retail JKDF2 (JK.EXE 1.01)",
        .description = "Original 1997 Jedi Knight retail limits (641 Things / 639 header slots, 128 vis sectors, 32 alpha faces, 4-mip MAT ceiling).",
        .maxVerticesPerSurface = 24u,
        .maxModel3doVerticesPerMesh = 512u,
        .maxModel3doTexVerticesPerMesh = 768u,
        .maxModel3doFacesPerMesh = 512u,
        .maxModel3doGeosets = 4u,
        .maxMatCels = 16u,
        .maxResidentMatMips = 4u,
        .maxKeyMarkers = 8u,
        .maxPuppetNodes = 64u,
        .maxPuppetTracks = 4u,
        .maxParticles = 64u,
        .maxAiActors = 256u,
        .maxDynamicSceneLights = 32u,
        .maxCameraLights = 64u,
        .maxGobEntryPathLength = 127u,
        .maxMountedGobs = 64u,
        .maxWorldThings = 641u,
        .maxWorldThingSlots = 639u,
        .maxSyncThings = 16u,
        .maxVisibleSectors = 128u,
        .maxPass2Sectors = 160u,
        .maxAlphaSurfaces = 32u,
        .maxSurfaceClipIters = 25u,
        .maxBatchTriangles = 1'024u,
        .maxBatchVertices = 32'768u,
        .maxFlushVertices = 1'024u,
        .maxGpuTextureSlots = 512u,
        .maxWorldResourceIds = 2'048u,
        .maxWorldModels = 2'048u,
        .maxWorldSounds = 2'048u,
        .maxPlayingSounds = 32u,
        .maxCogSymbols = 512u,
        .maxCogLinks = 512u,
        .maxCogStack = 64u,
        .maxCogAstDepth = 512u,
        .maxJklLineBytes = 1'024u,
        .maxJklLineArgs = 128u,
        .maxEpisodes = 64u,
        .cameraZNear = 1.0 / 64.0,
        .cameraZFar = 64.0,
        .maxRecommendedSkyMatWidth = 256,
        .maxDirectMatDiskMips = 4,
        .maxMapBytes = 0u,
        .maxModBytes = 0u,
        .maxPackBytes = 0u,
        .maxIndexedDbBytes = 0u,
        .maxModFiles = 0u,
        .maxModDirectoryDepth = 0u,
        .wasmInitialMemoryBytes = 0u,
        .wasmRecommendedRamWarningBytes = 0u,
        .wasmHardRamCeilingBytes = 0u,
        .webRtcTransferBytesPerSec = 0u,
        .deflateBlockBytes = 0u,
        .isRetail = true,
        .isModern = false,
        .supportsJkdf2RgbLighting = false,
        .supportsJkdf2ArchLighting = false,
        .supportsMotsRgbAndArch = false,
        .supportsLevelFogJson = false,
        .supportsJkgmPbr = false,
        .supportsOnlineCoop = false,
        .supportsMusicPlayback = true,
        .hasWasmRamAndP2pCaps = false,
        .expands16BitMatToRgba8OnUpload = false,
        .supportsOversized1MipMats = false,
        .matUnitRule = assets::MatUnitRule::perPixel,
    },
    // RetailMots: LucasArts Mysteries of the Sith (JKM.EXE 1.0)
    EngineProfileSpec{
        .id = EngineProfileId::RetailMots,
        .name = "retail-mots",
        .displayName = "Retail MotS (JKM.EXE 1.0)",
        .description = "Original 1998 Mysteries of the Sith retail limits with 4-channel RGB lighting and ARCHLIGHTING.",
        .maxVerticesPerSurface = 24u,
        .maxModel3doVerticesPerMesh = 512u,
        .maxModel3doTexVerticesPerMesh = 768u,
        .maxModel3doFacesPerMesh = 512u,
        .maxModel3doGeosets = 4u,
        .maxMatCels = 16u,
        .maxResidentMatMips = 4u,
        .maxKeyMarkers = 8u,
        .maxPuppetNodes = 64u,
        .maxPuppetTracks = 4u,
        .maxParticles = 64u,
        .maxAiActors = 256u,
        .maxDynamicSceneLights = 32u,
        .maxCameraLights = 64u,
        .maxGobEntryPathLength = 127u,
        .maxMountedGobs = 64u,
        .maxWorldThings = 641u,
        .maxWorldThingSlots = 639u,
        .maxSyncThings = 16u,
        .maxVisibleSectors = 128u,
        .maxPass2Sectors = 160u,
        .maxAlphaSurfaces = 32u,
        .maxSurfaceClipIters = 25u,
        .maxBatchTriangles = 1'024u,
        .maxBatchVertices = 32'768u,
        .maxFlushVertices = 1'024u,
        .maxGpuTextureSlots = 512u,
        .maxWorldResourceIds = 2'048u,
        .maxWorldModels = 2'048u,
        .maxWorldSounds = 2'048u,
        .maxPlayingSounds = 32u,
        .maxCogSymbols = 1'024u,
        .maxCogLinks = 512u,
        .maxCogStack = 64u,
        .maxCogAstDepth = 1'024u,
        .maxJklLineBytes = 1'024u,
        .maxJklLineArgs = 128u,
        .maxEpisodes = 64u,
        .cameraZNear = 1.0 / 64.0,
        .cameraZFar = 64.0,
        .maxRecommendedSkyMatWidth = 256,
        .maxDirectMatDiskMips = 4,
        .maxMapBytes = 0u,
        .maxModBytes = 0u,
        .maxPackBytes = 0u,
        .maxIndexedDbBytes = 0u,
        .maxModFiles = 0u,
        .maxModDirectoryDepth = 0u,
        .wasmInitialMemoryBytes = 0u,
        .wasmRecommendedRamWarningBytes = 0u,
        .wasmHardRamCeilingBytes = 0u,
        .webRtcTransferBytesPerSec = 0u,
        .deflateBlockBytes = 0u,
        .isRetail = true,
        .isModern = false,
        .supportsJkdf2RgbLighting = false,
        .supportsJkdf2ArchLighting = false,
        .supportsMotsRgbAndArch = true,
        .supportsLevelFogJson = false,
        .supportsJkgmPbr = false,
        .supportsOnlineCoop = false,
        .supportsMusicPlayback = true,
        .hasWasmRamAndP2pCaps = false,
        .expands16BitMatToRgba8OnUpload = false,
        .supportsOversized1MipMats = false,
        .matUnitRule = assets::MatUnitRule::perPixel,
    },
    // OpenJkdf2MotsFixes: Desktop OpenJedaii (QOL + Modern Graphics Phases 1-3 + Fog + Co-op)
    EngineProfileSpec{
        .id = EngineProfileId::OpenJkdf2MotsFixes,
        .name = "openjkdf2-mots-fixes",
        .displayName = "OpenJedaii (Desktop)",
        .description = "OpenJedaii for JK and MotS (32k Things, 1024 vis sectors, 4096 GPU texture slots, JKDF2 RGB+ARCH, misc/fog.json, jkgm PBR, Online Co-op).",
        .maxVerticesPerSurface = 24u,
        .maxModel3doVerticesPerMesh = 512u,
        .maxModel3doTexVerticesPerMesh = 768u,
        .maxModel3doFacesPerMesh = 512u,
        .maxModel3doGeosets = 4u,
        .maxMatCels = 16u,
        .maxResidentMatMips = 4u,
        .maxKeyMarkers = 8u,
        .maxPuppetNodes = 64u,
        .maxPuppetTracks = 4u,
        .maxParticles = 64u,
        .maxAiActors = 256u,
        .maxDynamicSceneLights = 32u,
        .maxCameraLights = 64u,
        .maxGobEntryPathLength = 127u,
        .maxMountedGobs = 64u,
        .maxWorldThings = 32'000u,
        .maxWorldThingSlots = 32'000u,
        .maxSyncThings = 128u,
        .maxVisibleSectors = 1'024u,
        .maxPass2Sectors = 1'280u,
        .maxAlphaSurfaces = 1'024u,
        .maxSurfaceClipIters = 50u,
        .maxBatchTriangles = 8'192u,
        .maxBatchVertices = 32'768u,
        .maxFlushVertices = 8'192u,
        .maxGpuTextureSlots = 4'096u,
        .maxWorldResourceIds = 32'767u,
        .maxWorldModels = 32'768u,
        .maxWorldSounds = 32'767u,
        .maxPlayingSounds = 256u,
        .maxCogSymbols = 2'048u,
        .maxCogLinks = 2'048u,
        .maxCogStack = 65'536u,
        .maxCogAstDepth = 2'048u,
        .maxJklLineBytes = 2'048u,
        .maxJklLineArgs = 256u,
        .maxEpisodes = 64u,
        .cameraZNear = 1.0 / 64.0,
        .cameraZFar = 128.0,
        .maxRecommendedSkyMatWidth = 2'048,
        .maxDirectMatDiskMips = 12,
        .maxMapBytes = 0u,
        .maxModBytes = 0u,
        .maxPackBytes = 0u,
        .maxIndexedDbBytes = 0u,
        .maxModFiles = 0u,
        .maxModDirectoryDepth = 0u,
        .wasmInitialMemoryBytes = 0u,
        .wasmRecommendedRamWarningBytes = 0u,
        .wasmHardRamCeilingBytes = 0u,
        .webRtcTransferBytesPerSec = 0u,
        .deflateBlockBytes = 0u,
        .isRetail = false,
        .isModern = true,
        .supportsJkdf2RgbLighting = true,
        .supportsJkdf2ArchLighting = true,
        .supportsMotsRgbAndArch = true,
        .supportsLevelFogJson = true,
        .supportsJkgmPbr = true,
        .supportsOnlineCoop = true,
        .supportsMusicPlayback = true,
        .hasWasmRamAndP2pCaps = false,
        .expands16BitMatToRgba8OnUpload = false,
        .supportsOversized1MipMats = true,
        .matUnitRule = assets::MatUnitRule::atMost256,
    },
    // JkWeb: Browser WebAssembly / WebGL2 OpenJKDF2 (web-mp)
    EngineProfileSpec{
        .id = EngineProfileId::JkWeb,
        .name = "jkweb",
        .displayName = "JKWeb / JKZone (WASM WebGL2)",
        .description = "Browser WebGL2/WASM OpenJKDF2 (32k Things, 1024 vis sectors, 4096 GPU texture slots, JKDF2 RGB+ARCH, 2x RGBA8 MAT expansion, P2P/IndexedDB caps, no fog.json/PBR/music).",
        .maxVerticesPerSurface = 24u,
        .maxModel3doVerticesPerMesh = 512u,
        .maxModel3doTexVerticesPerMesh = 768u,
        .maxModel3doFacesPerMesh = 512u,
        .maxModel3doGeosets = 4u,
        .maxMatCels = 16u,
        .maxResidentMatMips = 4u,
        .maxKeyMarkers = 8u,
        .maxPuppetNodes = 64u,
        .maxPuppetTracks = 4u,
        .maxParticles = 64u,
        .maxAiActors = 256u,
        .maxDynamicSceneLights = 32u,
        .maxCameraLights = 64u,
        .maxGobEntryPathLength = 127u,
        .maxMountedGobs = 64u,
        .maxWorldThings = 32'000u,
        .maxWorldThingSlots = 32'000u,
        .maxSyncThings = 128u,
        .maxVisibleSectors = 1'024u,
        .maxPass2Sectors = 1'280u,
        .maxAlphaSurfaces = 1'024u,
        .maxSurfaceClipIters = 50u,
        .maxBatchTriangles = 8'192u,
        .maxBatchVertices = 32'768u,
        .maxFlushVertices = 8'192u,
        .maxGpuTextureSlots = 4'096u,
        .maxWorldResourceIds = 32'767u,
        .maxWorldModels = 32'768u,
        .maxWorldSounds = 32'767u,
        .maxPlayingSounds = 256u,
        .maxCogSymbols = 2'048u,
        .maxCogLinks = 2'048u,
        .maxCogStack = 65'536u,
        .maxCogAstDepth = 2'048u,
        .maxJklLineBytes = 2'048u,
        .maxJklLineArgs = 256u,
        .maxEpisodes = 512u,
        .cameraZNear = 1.0 / 64.0,
        .cameraZFar = 128.0,
        .maxRecommendedSkyMatWidth = 2'048,
        .maxDirectMatDiskMips = 12,
        .maxMapBytes = 1u * kGiB,
        .maxModBytes = 1u * kGiB,
        .maxPackBytes = 2047u * kMiB,
        .maxIndexedDbBytes = 2u * kGiB,
        .maxModFiles = 50'000u,
        .maxModDirectoryDepth = 8u,
        .wasmInitialMemoryBytes = 200u * kMiB,
        .wasmRecommendedRamWarningBytes = 1536u * kMiB,
        .wasmHardRamCeilingBytes = 2u * kGiB,
        .webRtcTransferBytesPerSec = 2'000'000u,
        .deflateBlockBytes = static_cast<std::size_t>(kMiB),
        .isRetail = false,
        .isModern = true,
        .supportsJkdf2RgbLighting = true,
        .supportsJkdf2ArchLighting = true,
        .supportsMotsRgbAndArch = true,
        .supportsLevelFogJson = false,
        .supportsJkgmPbr = false,
        .supportsOnlineCoop = false,
        .supportsMusicPlayback = false,
        .hasWasmRamAndP2pCaps = true,
        .expands16BitMatToRgba8OnUpload = true,
        .supportsOversized1MipMats = true,
        .matUnitRule = assets::MatUnitRule::atMost256,
    },
} };

} // namespace

std::string_view engineProfileName(const EngineProfileId id) noexcept
{
    const auto index = static_cast<std::size_t>(id);
    return index < kProfiles.size() ? kProfiles[index].name : kProfiles[0].name;
}

std::optional<EngineProfileId> parseEngineProfileId(
    const std::string_view text,
    const ProjectType defaultGame) noexcept
{
    std::string_view trimmed = text;
    while ( !trimmed.empty() && (trimmed.front() == ' ' || trimmed.front() == '\t' || trimmed.front() == '\r' || trimmed.front() == '\n') )
    {
        trimmed.remove_prefix(1);
    }
    while ( !trimmed.empty() && (trimmed.back() == ' ' || trimmed.back() == '\t' || trimmed.back() == '\r' || trimmed.back() == '\n') )
    {
        trimmed.remove_suffix(1);
    }
    if ( trimmed.empty() )
    {
        return std::nullopt;
    }

    if ( sed::text::iequalsAscii(trimmed, "retail-jk")
        || sed::text::iequalsAscii(trimmed, "retail-jkdf2")
        || sed::text::iequalsAscii(trimmed, "jk")
        || sed::text::iequalsAscii(trimmed, "jkdf2") )
    {
        return EngineProfileId::RetailJk;
    }
    if ( sed::text::iequalsAscii(trimmed, "retail-mots")
        || sed::text::iequalsAscii(trimmed, "mots") )
    {
        return EngineProfileId::RetailMots;
    }
    if ( sed::text::iequalsAscii(trimmed, "retail") )
    {
        return defaultGame == ProjectType::MOTS ? EngineProfileId::RetailMots : EngineProfileId::RetailJk;
    }
    if ( sed::text::iequalsAscii(trimmed, "openjedaii")
        || sed::text::iequalsAscii(trimmed, "openjkdf2-mots-fixes")
        || sed::text::iequalsAscii(trimmed, "openjkdf2")
        || sed::text::iequalsAscii(trimmed, "mots-fixes") )
    {
        return EngineProfileId::OpenJkdf2MotsFixes;
    }
    if ( sed::text::iequalsAscii(trimmed, "jkweb")
        || sed::text::iequalsAscii(trimmed, "jkweb-mp")
        || sed::text::iequalsAscii(trimmed, "jkzone") )
    {
        return EngineProfileId::JkWeb;
    }
    return std::nullopt;
}

EngineProfileId defaultRetailProfileForLevel(const Level& level) noexcept
{
    return level.kind == ProjectType::MOTS ? EngineProfileId::RetailMots : EngineProfileId::RetailJk;
}

const EngineProfileSpec& engineProfileSpec(const EngineProfileId id) noexcept
{
    const auto index = static_cast<std::size_t>(id);
    return index < kProfiles.size() ? kProfiles[index] : kProfiles[0];
}

std::span<const EngineProfileSpec> allEngineProfiles() noexcept
{
    return kProfiles;
}

} // namespace sed::level
