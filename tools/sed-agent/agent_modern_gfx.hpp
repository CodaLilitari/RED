#pragma once

#include "agent_json.hpp"
#include "sed/assets/level_fog.hpp"
#include "sed/geometry.hpp"
#include "sed/level.hpp"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace sed_agent
{

/** Draft 2020-12 JSON Schema for `fog-author` / `sed_fog_author`. */
Json fogAuthorRequestSchema();

/** Draft 2020-12 JSON Schema for `jkgm-pbr` / `sed_jkgm_pbr`. */
Json jkgmPbrRequestSchema();

/**
 * Author, validate, scaffold, and evaluate OpenJKDF2-MotS-Fixes `misc/fog.json`
 * (`schemaVersion: 1`) profiles.
 * Usage: `red-agent fog-author <request.json|-> [new-output.json]`
 */
Json cmdFogAuthor(const std::vector<std::string>& args);

/**
 * Validate, compute `replaces_signatures` MD5s, audit levels against
 * `std3D_sceneInferPbrDefaults` / Vulkan RT atlas / sky-sun / light caps, and
 * scaffold 8-bit MAT+CMP -> PBR PNG packs (`jkgm/materials/<pack>/metadata.json`).
 * Usage: `red-agent jkgm-pbr <request.json|-> [output-dir]`
 */
Json cmdJkgmPbr(const std::vector<std::string>& args);

/**
 * Resolves optional `fogJson` / `fogLevelKey` / `fogSector` / `fogUnderwater`
 * snapshot request options into a `LevelFogEntry` for software depth-fog preview.
 */
std::optional<sed::assets::LevelFogEntry> resolveSnapshotFogOption(
    const Json& request,
    const sed::Level& level,
    const std::filesystem::path& levelPath,
    const sed::TVector& cameraPos,
    std::int32_t& outSectorId,
    bool& outUnderwater,
    std::string& outResolvedLevelKey);

} // namespace sed_agent
