#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "sed/level.hpp"
#include "sed/level/engine_profile.hpp"
#include "sed/level/package.hpp"

namespace sed::level
{

inline constexpr std::size_t kJkWebMaxEpisodeBasenameLen = 31u;
inline constexpr std::size_t kJkWebMaxModNameLen = 63u;
inline constexpr std::size_t kJkWebMaxPathLen = 127u;
inline constexpr std::size_t kJkWebMaxDepth = 8u;
inline constexpr std::size_t kJkWebMaxModFiles = 50'000u;
inline constexpr std::uint64_t kJkWebMaxMapBytes = 1024ull * 1024ull * 1024ull;
inline constexpr std::uint64_t kJkWebMaxModBytes = 1024ull * 1024ull * 1024ull;
inline constexpr std::uint64_t kJkWebMaxPackBytes = 2047ull * 1024ull * 1024ull;
inline constexpr std::uint64_t kJkWebMaxIndexedDbBytes = 2048ull * 1024ull * 1024ull;
inline constexpr std::size_t kJkWebDeflateBlockBytes = 1024u * 1024u;
inline constexpr double kJkWebDirectTransferBytesPerSec = 2'000'000.0;
inline constexpr double kJkWebRelayTransferBytesPerSec = 1'500'000.0;
inline constexpr int kJkWebHostTypesJk1 = 2 | 4 | 8;
inline constexpr int kJkWebHostTypesMots = 2 | 4 | 8 | 16;

/** All 10 reserved retail episode basenames never transferred over JKWeb `JKMT`. */
[[nodiscard]] std::span<const std::string_view> reservedRetailEpisodeNames() noexcept;

/** Case-insensitively checks whether `nameOrFileName` (with or without `.gob`/`.goo`) is reserved retail. */
[[nodiscard]] bool isReservedRetailEpisodeName(std::string_view nameOrFileName) noexcept;

/** Exact `maps.js` `validEpisodeName`: 1..31 chars, no leading dot, no `..`, no Windows-illegal/control chars. */
[[nodiscard]] bool isValidJkWebEpisodeBasename(std::string_view basename) noexcept;

/** All 13 top-level `-path` mod directories recognized by JKWeb `mods.js` (`MOD_RESOURCE_DIRS`). */
[[nodiscard]] std::span<const std::string_view> jkWebModResourceDirs() noexcept;

/** Excluded file extensions rejected by JKWeb `mods.js` (`packable`). */
[[nodiscard]] std::span<const std::string_view> jkWebExcludedExtensions() noexcept;

/** Returns true if `extension` (with or without leading `.`) is excluded by JKWeb `mods.js`. */
[[nodiscard]] bool isJkWebExcludedExtension(std::string_view extension) noexcept;

/** Optional local graphics packs (`OPTIONAL_PACKS`, `.gob` only) that never taint mod fingerprints. */
[[nodiscard]] std::span<const std::string_view> jkWebOptionalLocalGraphicsPacks() noexcept;

/** Returns true if `fileName` matches one of JKWeb's optional local graphics packs. */
[[nodiscard]] bool isJkWebOptionalGraphicsPack(std::string_view fileName) noexcept;

/** Exact `mods.js` `validRel`: 1..127 printable ASCII bytes, depth <= 8, no bad chars or trailing space/dot. */
[[nodiscard]] bool isValidJkWebRelativePath(std::string_view relPath, std::string* reasonOut = nullptr);

/** Exact `mods.js` `packable`: rejects dotfiles, `__macosx`, `thumbs.db`, `desktop.ini`, and excluded extensions. */
[[nodiscard]] bool isJkWebPackableModPath(std::string_view relPath) noexcept;

/** Checks `episode.jk TYPE` against JKWeb/JKZone `HOST_TYPES` (`2|4|8` JK1, `2|4|8|16` MotS). */
[[nodiscard]] bool isHostableEpisodeType(int episodeType, ProjectType game) noexcept;

struct WireTransferEstimate
{
    std::uint64_t rawBytes{};
    std::uint64_t estimatedDeflateWireBytes{};
    std::size_t blockCount{};
    double compressionRatio{ 1.0 };
    double estimatedP2pSeconds{};
    double estimatedRelaySeconds{};
};

/**
 * Estimates JKWeb `1 MiB` deflate block wire size and P2P WebRTC (~2 MB/s direct,
 * ~1.5 MB/s 48 KiB relay) transfer time using a deterministic portable LZ77/entropy model.
 */
[[nodiscard]] WireTransferEstimate estimateJkWebWireTransfer(std::string_view payloadBytes) noexcept;

enum class JkWebBundleMode : std::uint8_t
{
    EpisodeArchive = 0,
    PathModPack = 1,
};

struct JkWebBundleFileEntry
{
    std::string relativePath{};
    std::string bytes{};
    std::string source{ "input" };
};

struct JkWebBundleIssue
{
    std::string severity{ "error" }; // "error" | "warning" | "info"
    std::string code{};
    std::string reference{};
    std::string message{};
};

struct JkWebBundleRequest
{
    JkWebBundleMode mode{ JkWebBundleMode::EpisodeArchive };
    EngineProfileId targetProfile{ EngineProfileId::JkWeb };
    ProjectType game{ ProjectType::JKDF2 };
    /** Episode basename without extension (<=31 chars) or mod pack name (<=63 chars). */
    std::string outputBasename{};
    /** `.gob` for JKDF2, `.goo` for MotS (EpisodeArchive mode). */
    std::string archiveExtension{ ".gob" };
    /** When true, strips `misc/fog.json` and `jkgm/` on profiles that lack them instead of warning. */
    bool stripUnsupported{ false };
    /** When true, TYPE 1 single-player episodes fail validation on JKWeb instead of warning. */
    bool requireHostableMultiplayer{ false };
    /** In EpisodeArchive mode, auto-generates minimal `misc/cogstrings.uni` if absent. */
    bool autoGenerateCogStrings{ false };
    /** Existing browser IndexedDB usage for cumulative 2 GiB cap validation. */
    std::uint64_t existingStoredIndexedDbBytes{ 0u };

    // EpisodeArchive inputs
    PackageRequest packageRequest{};
    std::optional<std::string> levelDisplayName{};
    std::optional<std::string> fogJsonBytes{};
    std::vector<JkWebBundleFileEntry> jkgmFiles{};
    std::vector<JkWebBundleFileEntry> additionalEntries{};

    // PathModPack inputs
    std::vector<JkWebBundleFileEntry> modFiles{};
    std::vector<std::string> modelsDatLayers{};
    std::vector<std::string> sabersDatLayers{};
    std::vector<std::string> jkStringsUniLayers{};
    std::vector<std::string> optionalGraphicsPacks{};
    bool buildArchiveBytes{ true };
};

struct JkWebBundlePlan
{
    bool canBuild{ false };
    bool runtimeClosureVerified{ false };
    JkWebBundleMode mode{ JkWebBundleMode::EpisodeArchive };
    EngineProfileId targetProfile{ EngineProfileId::JkWeb };
    std::string targetProfileName{};
    std::string archiveExtension{};
    std::string normalizedBasename{};
    std::string outputSha256{};
    /** Spectator feed / `JKMD` deterministic SHA-256 fingerprint (excludes local optional packs). */
    std::string fingerprintSha256{};
    std::string manifestSha256{};
    std::size_t outputBytes{ 0u };
    std::string outputData{};
    bool cogStringsChecked{ false };
    bool cogStringsHasLevelName{ false };
    bool fogJsonIncluded{ false };
    std::size_t jkgmFilesIncluded{ 0u };
    std::size_t mergedModelsCount{ 0u };
    std::size_t mergedSabersCount{ 0u };
    WireTransferEstimate wireTransfer{};
    std::vector<PackageEntry> entries{};
    std::vector<PackageEntry> stockOmissions{};
    std::vector<std::string> strippedEntries{};
    std::vector<std::string> optionalLocalPacks{};
    std::vector<JkWebBundleIssue> issues{};
    std::vector<std::string> unverifiedScopes{};

    [[nodiscard]] bool hasErrors() const noexcept;
    [[nodiscard]] bool hasIssue(std::string_view code) const noexcept;
};

/**
 * Validates and deterministically builds a JKWeb/JKZone or OpenJKDF2-MotS-Fixes
 * episode archive (`.gob`/`.goo`) or `-path` mod pack, enforcing all `maps.js`/`mods.js`/`library.js`
 * naming, path, directory, size, `HOST_TYPES`, `cogstrings.uni`, `misc/fog.json`, `jkgm/`,
 * and multi-mod `models.dat`/`sabers.dat` merge contracts.
 */
[[nodiscard]] JkWebBundlePlan planJkWebBundle(const JkWebBundleRequest& request);

} // namespace sed::level
