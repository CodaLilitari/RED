#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "sed/assets/cog_schema.hpp"
#include "sed/assets/resource_locator.hpp"
#include "sed/assets/tpl.hpp"
#include "sed/geometry.hpp"
#include "sed/level.hpp"
#include "sed/level/prefab.hpp"

namespace sed::level
{

inline constexpr std::uint32_t kAssemblyPresetVersion = 1;

/** Custom non-stock asset file bundled inside a `.redpreset` archive. */
struct AssemblyBundledAsset
{
    /** Category folder ("3do", "mat", "cog", "sound", "misc/snd", "misc/pup", "3do/key", "misc/ai"). */
    std::string folder{};
    /** Engine asset filename (e.g. "custom_door.3do", "door_lock.cog"). */
    std::string fileName{};
    /** Lowercase hex SHA-256 digest of `bytes`. */
    std::string sha256Hex{};
    /** Raw file payload bytes. */
    std::vector<std::byte> bytes{};
};

/** Captured Thing in mounting-face local coordinates (including local-space path `frame`s). */
struct AssemblyPresetThing
{
    Thing thing{};
    std::int32_t localSectorIndex{ 0 };
    std::string layerName{};
};

/** Typed parameter inside a captured `PlacedCog`, with assembly-local entity references. */
struct AssemblyPresetCogParam
{
    CogValue rawValue{};
    /** Local sector index [0..N) when `rawValue.cogType == CogType::sec` (-1 when null). */
    std::int32_t localSector{ -1 };
    /** Local (sector, surface) when `rawValue.cogType == CogType::surface` (-1 when null). */
    SurfaceRef localSurface{ -1, -1 };
    /** Local Thing index [0..M) when `rawValue.cogType == CogType::thing` (-1 when null). */
    std::int32_t localThing{ -1 };
    /** Local COG index [0..K) when `rawValue.cogType == CogType::cog` (-1 when null). */
    std::int32_t localCog{ -1 };
};

struct AssemblyPresetCog
{
    std::string scriptName{};
    std::vector<AssemblyPresetCogParam> params{};
};

/**
 * Dependency-complete `.redpreset` mounting-face assembly (Roadmap `ASM-01` / `E-04`).
 * All geometry, Things, and Thing `frame` waypoints are stored in mounting-face local
 * coordinates (`origin = mountingFace centroid`, `+X = horizontal right`, `+Y = inward
 * assembly depth`, `+Z = up`, `mountingFace` lying on `y = 0`).
 */
struct AssemblyPreset
{
    std::uint32_t version{ kAssemblyPresetVersion };
    std::string name{ "assembly" };
    ProjectType sourceProject{ ProjectType::JKDF2 };
    UvCoordinateSpace uvCoordinateSpace{ UvCoordinateSpace::Normalized };

    /** Payload-local (sector, surface) index of the mounting portal face (`y_local == 0`). */
    SurfaceRef localMountingFace{ 0, 0 };

    std::vector<Sector> sectors{};
    std::vector<std::string> sectorLayerNames{};
    std::vector<AssemblyPresetThing> things{};
    std::vector<AssemblyPresetCog> cogs{};
    std::vector<ThingTemplate> templates{};
    std::vector<AssemblyBundledAsset> bundledAssets{};

    /** Lowercase hex SHA-256 over the canonical binary preset content (excluding this field). */
    std::string manifestSha256Hex{};
};

using AssemblyCogSchemaResolver = std::function<std::optional<assets::CogSchema>(std::string_view scriptName)>;

struct AssemblyCaptureOptions
{
    std::string name{ "assembly" };
    /** Auto-include all Things whose sector is in the captured sector set. */
    bool autoIncludeSectorThings{ true };
    /** When true (default), refuse capture if a captured PlacedCog links to unselected external entities; when false, warn and sever to -1. */
    bool refuseExternalCogLinks{ true };
    /** Optional schema resolver to type untyped/raw JKL COG arguments during capture. */
    AssemblyCogSchemaResolver cogSchemaResolver{};
    /** Explicit non-stock custom assets to bundle into the `.redpreset` manifest. */
    std::vector<AssemblyBundledAsset> explicitAssets{};
    /** Bundle custom assets discoverable on loose disk roots in `ResourceLocator`. */
    bool bundleLooseLocatorAssets{ true };
};

struct AssemblyPresetCaptureResult
{
    bool ok{ false };
    std::string errorCode{};
    std::string error{};
    AssemblyPreset preset{};
    std::vector<std::string> warnings{};

    [[nodiscard]] explicit operator bool() const noexcept { return ok; }
    [[nodiscard]] const AssemblyPreset& value() const { return preset; }
};

struct AssemblyMountOptions
{
    /** Optional project directory where bundled custom assets are provisioned (create-only / hash-matched). */
    std::filesystem::path projectDir{};
    /** Optional texture dimensions resolver when converting UV coordinate spaces across levels. */
    UvTextureDimensionsResolver resolveDimensions{};
};

struct AssemblyMountReceipt
{
    bool ok{ false };
    std::string errorCode{};
    std::string error{};

    SurfaceRef targetPortal{};
    SurfaceRef mountedPortal{};
    std::vector<std::int32_t> mountedSectors{};
    std::vector<std::int32_t> mountedThings{};
    std::vector<std::int32_t> mountedCogs{};
    std::vector<std::filesystem::path> provisionedFiles{};
    std::vector<std::string> warnings{};

    [[nodiscard]] explicit operator bool() const noexcept { return ok; }
};

struct AssemblyPresetParseResult
{
    bool ok{ false };
    std::string error{};
    AssemblyPreset preset{};

    [[nodiscard]] explicit operator bool() const noexcept { return ok; }
    [[nodiscard]] const AssemblyPreset& value() const { return preset; }
};

/** Captures selected sectors, Things, PlacedCogs, templates, and custom assets relative to `mountingFace`. */
[[nodiscard]] AssemblyPresetCaptureResult captureAssemblyPreset(
    const Level& level,
    const assets::ResourceLocator* resources,
    std::span<const std::int32_t> sectors,
    SurfaceRef mountingFace,
    std::span<const std::int32_t> things = {},
    const AssemblyCaptureOptions& options = {});

/** Convenience overload without a ResourceLocator. */
[[nodiscard]] AssemblyPresetCaptureResult captureAssemblyPreset(
    const Level& level,
    std::span<const std::int32_t> sectors,
    SurfaceRef mountingFace,
    std::span<const std::int32_t> things = {},
    const AssemblyCaptureOptions& options = {});

/**
 * Aligns `preset`'s mounting face onto `targetWall` (`-targetNormal` depth frame + 2D
 * `tangentOffset`), carves a matching portal opening on `targetWall`, adjoins the
 * mounted assembly behind `targetWall`, remaps all Sector/Surface/Thing/COG indices
 * in cloned `PlacedCog`s and Thing path `frame`s, and provisions custom assets.
 */
[[nodiscard]] AssemblyMountReceipt mountAssemblyPresetOnSurface(
    Level& level,
    assets::Templates& templates,
    const AssemblyPreset& preset,
    SurfaceRef targetWall,
    TVector2 tangentOffset = {},
    const AssemblyMountOptions& options = {});

/** Verifies structural invariants and `manifestSha256Hex` integrity of `preset`. */
[[nodiscard]] bool assemblyPresetHasValidManifest(const AssemblyPreset& preset);

/** Serializes `preset` as deterministic binary `.redpreset` bytes. */
[[nodiscard]] std::vector<std::byte> serializeAssemblyPresetBinary(const AssemblyPreset& preset);

/** Parses and SHA-256-verifies binary `.redpreset` bytes. */
[[nodiscard]] AssemblyPresetParseResult deserializeAssemblyPresetBinary(std::span<const std::byte> bytes);

/** Serializes `preset` as portable JSON `.redpreset` text. */
[[nodiscard]] std::string serializeAssemblyPresetJson(const AssemblyPreset& preset);

/** Parses and SHA-256-verifies JSON `.redpreset` text. */
[[nodiscard]] AssemblyPresetParseResult deserializeAssemblyPresetJson(std::string_view jsonText);

} // namespace sed::level
