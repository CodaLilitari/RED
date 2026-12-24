#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "sed/assets/cmp.hpp"
#include "sed/assets/png.hpp"
#include "sed/level.hpp"

namespace sed::assets
{

inline constexpr std::size_t kJkgmMetadataMaxBytes = 4u * 1024u * 1024u;
inline constexpr std::uint32_t kVulkanRtAtlasMaxTiles = 1024u;
inline constexpr std::uint32_t kVulkanRtMaxShadowLights = 16u;
inline constexpr std::uint32_t kModernGlMaxPointLights = 64u;
inline constexpr std::uint32_t kModernGlMaxCapsuleLights = 16u;

enum class JkgmSeverity : std::uint8_t
{
    Info = 0,
    Warning = 1,
    Error = 2,
};

struct JkgmDiagnostic
{
    JkgmSeverity severity{ JkgmSeverity::Error };
    std::string code{};
    std::string path{};
    std::string message{};
};

/** One `replaces` entry (`{"name": "mat/foo.mat", "cel": 0}`). */
struct JkgmReplaceTarget
{
    std::string name{};
    std::int32_t cel{ 0 };

    bool operator==(const JkgmReplaceTarget&) const noexcept = default;
};

/** One material record in `jkgm/materials/<pack>/metadata.json`. */
struct JkgmMaterialEntry
{
    std::string albedoMap{};
    std::string emissiveMap{};
    std::string normalMap{};
    std::string roughnessMap{};
    std::string metallicMap{};
    std::string displacementMap{};

    std::optional<std::array<float, 4>> albedoFactor{};
    /** Unclamped HDR RGB multiplier (`> 1.0` supported for Modern Graphics bloom/PT). */
    std::optional<std::array<float, 3>> emissiveFactor{};
    /** Clamped by the engine to `[0.04, 1.0]`, default `0.72`. */
    std::optional<float> roughnessFactor{};
    /** Clamped by the engine to `[0.0, 1.0]`, default `0.0`. */
    std::optional<float> metallicFactor{};
    std::optional<float> displacementFactor{};

    /** True when no `albedo_map` is set and either `albedo_factor` or `emissive_map` is provided. */
    bool constantAlbedo{ false };

    std::vector<JkgmReplaceTarget> replaces{};
    /** Lowercase 32-char MD5 hex digests matching `jkgm_get_tex_hash`. */
    std::vector<std::string> replacesSignatures{};
};

struct JkgmMetadataDocument
{
    std::vector<JkgmMaterialEntry> materials{};
};

struct JkgmParseResult
{
    bool ok{ false };
    JkgmMetadataDocument document{};
    std::vector<JkgmDiagnostic> diagnostics{};
};

/** Signature digest computed for one MAT cel at mip 0, matching `jkgm_get_tex_hash`. */
struct JkgmCelSignature
{
    std::int32_t cel{ 0 };
    std::uint32_t width{ 0 };
    std::uint32_t height{ 0 };
    bool is16Bit{ false };
    bool alphaEnabled{ false };
    std::string md5Hex{};
};

/** Result of inspecting a tangent-space normal map PNG for OpenGL `+Y` hygiene. */
struct JkgmNormalMapAudit
{
    bool valid{ false };
    std::int32_t width{ 0 };
    std::int32_t height{ 0 };
    double meanNormalZ{ 0.0 };
    double meanLengthError{ 0.0 };
    double positiveZFraction{ 0.0 };
    /** Optional correlation with reference luminance heightfield (`> 0` = OpenGL +Y, `< 0` = DirectX -Y). */
    std::optional<double> openGlPlusYCorrelation{};
    bool likelyDirectXMinusY{ false };
    std::vector<JkgmDiagnostic> diagnostics{};
};

/** Result of `std3D_sceneInferPbrDefaults` for one material name + surface flag combination. */
struct StockPbrInference
{
    std::string matchedClass{};
    std::string matchedToken{};
    float roughness{ 0.65f };
    float metallic{ 0.08f };
    float displacement{ 0.0f };
    bool fallbackDefault{ false };
};

/** Per-material audit row for a level under OpenJKDF2 Modern Graphics Phases 1-3. */
struct LevelModernMaterialAudit
{
    std::string material{};
    std::size_t surfaceCount{ 0 };
    bool hasSkyFlag{ false };
    bool hasWaterFlag{ false };
    bool hasMetalFlag{ false };
    bool hasFullbrightLightMode{ false };
    bool coveredByJkgm{ false };
    StockPbrInference stockPbr{};
    bool misleadingName{ false };
    std::string misleadingReason{};
};

/** Level-wide Modern Graphics Phases 1-3 audit (PBR heuristics, Vulkan atlas, sky-sun gating, light caps). */
struct LevelModernGfxAuditReport
{
    std::vector<LevelModernMaterialAudit> materials{};

    std::uint32_t uniqueMaterialCount{ 0 };
    std::uint32_t vulkanAtlasMaxTiles{ kVulkanRtAtlasMaxTiles };
    bool exceedsVulkanAtlasCap{ false };

    std::size_t totalSectors{ 0 };
    std::size_t outdoorSkySectors{ 0 };
    std::size_t indoorSectorsAdjacentToSky{ 0 };
    bool outdoorSunActiveInAnySector{ false };

    std::uint32_t totalLevelLights{ 0 };
    std::uint32_t maxSectorClusterLights{ 0 };
    std::uint32_t glMaxPointLights{ kModernGlMaxPointLights };
    std::uint32_t glMaxCapsuleLights{ kModernGlMaxCapsuleLights };
    std::uint32_t rtMaxShadowLights{ kVulkanRtMaxShadowLights };
    bool exceedsRtShadowCap{ false };
    bool exceedsGlPointCap{ false };

    std::vector<JkgmDiagnostic> diagnostics{};
};

struct JkgmScaffoldOptions
{
    std::int32_t cel{ 0 };
    std::string replaceName{};
    std::string textureSubdir{ "textures" };
    std::string stem{};
    bool generateNormal{ true };
    float normalStrength{ 2.0f };
    bool generateRoughness{ true };
    std::array<float, 3> emissiveFactor{ 2.0f, 2.0f, 2.0f };
    std::optional<float> roughnessFactor{};
    std::optional<float> metallicFactor{};
};

struct JkgmScaffoldResult
{
    bool ok{ false };
    std::string error{};
    std::uint32_t width{ 0 };
    std::uint32_t height{ 0 };
    std::string md5Signature{};
    std::size_t fullbrightTexelCount{ 0 };
    double fullbrightTexelShare{ 0.0 };
    bool hasEmissiveMap{ false };
    JkgmMaterialEntry entry{};
    JkgmMetadataDocument metadata{};
    std::vector<std::uint8_t> albedoPng{};
    std::vector<std::uint8_t> emissivePng{};
    std::vector<std::uint8_t> normalPng{};
    std::vector<std::uint8_t> roughnessPng{};
    JkgmNormalMapAudit normalAudit{};
};

/** Returns true if `path` contains root prefixes, drive letters, `..` traversal, or control characters. */
[[nodiscard]] bool isUnsafeJkgmRelativePath(std::string_view path) noexcept;

/** Returns true if `stem` is a safe single filename component without separators, traversal, or control characters. */
[[nodiscard]] bool isSafeJkgmFilenameStem(std::string_view stem) noexcept;

/** Computes raw RFC 1321 MD5 lowercase 32-character hex digest. */
[[nodiscard]] std::string md5Hex(std::span<const std::byte> data);

/**
 * Computes the exact `jkgm_get_tex_hash` MD5 signature for a 16-bit MAT cel
 * (`uint32_t width` LE + `uint32_t height` LE + tightly-packed `uint16_t` LE pixels).
 */
[[nodiscard]] std::string computeJkgmSignatureMd5From16Bit(
    std::uint32_t width,
    std::uint32_t height,
    std::span<const std::uint16_t> pixelsLE);

/**
 * Computes the exact `jkgm_get_tex_hash` MD5 signature for an 8-bit indexed MAT cel
 * using `scenePalette` and `isAlphaTex` (`texture->alpha_en & 1`).
 */
[[nodiscard]] std::string computeJkgmSignatureMd5FromIndexed(
    std::uint32_t width,
    std::uint32_t height,
    std::span<const std::uint8_t> indices,
    const CmpPalette& scenePalette,
    bool isAlphaTex);

/**
 * Parses a raw `.mat` binary buffer and computes exact `jkgm_get_tex_hash` MD5
 * signatures for every texture cel (mip 0). Indexed MATs require `scenePalette`.
 * Throws `std::runtime_error` for malformed MATs or missing palette on 8-bit MATs.
 */
[[nodiscard]] std::vector<JkgmCelSignature> computeJkgmMatCelSignatures(
    std::span<const std::byte> matBytes,
    const CmpPalette* scenePalette = nullptr);

/** Parses and validates `jkgm/materials/<pack>/metadata.json` (`materials[]`). */
[[nodiscard]] JkgmParseResult parseJkgmMetadataJson(std::string_view jsonText);

/** Deterministically serializes `JkgmMetadataDocument` to `metadata.json`. */
[[nodiscard]] std::string serializeJkgmMetadataJson(const JkgmMetadataDocument& document);

/** Validates an in-memory `JkgmMetadataDocument` (factors, paths, duplicates, reachability). */
[[nodiscard]] std::vector<JkgmDiagnostic> validateJkgmMetadata(const JkgmMetadataDocument& document);

/**
 * Audits a decoded tangent-space normal map PNG for OpenGL `+Y` convention,
 * positive Z hemisphere, and unit-length encoding. If `referenceAlbedo` with
 * matching dimensions is supplied, computes luminance Sobel `+Y` correlation.
 */
[[nodiscard]] JkgmNormalMapAudit inspectTangentNormalMap(
    const RgbaImage& normalMap,
    const RgbaImage* referenceAlbedo = nullptr);

/**
 * Replicates OpenJKDF2 `std3D_sceneInferPbrDefaults` exactly for a material name
 * and surface properties.
 */
[[nodiscard]] StockPbrInference inferStockPbrDefaults(
    std::string_view matName,
    bool isSkySurface = false,
    bool isWaterSurface = false,
    bool isMetalSurface = false,
    bool isFullbrightSurface = false,
    bool isSaberBlade = false);

/**
 * Audits a level's world materials, Vulkan Phase 3 `VK_RT_ATLAS_MAX_TILES = 1024`
 * budget, outdoor sky-sun gating (`SF_SkyCeiling`/`SF_SkyHorizon`), and Phase 2/3
 * dynamic light caps (16 RT shadow / 64 GL point lights).
 */
[[nodiscard]] LevelModernGfxAuditReport auditLevelModernGraphics(
    const Level& level,
    const JkgmMetadataDocument* sidecar = nullptr);

/**
 * Scaffolds a JKGM PBR sidecar from an 8-bit indexed (or 16-bit) `.mat` file:
 * extracts alpha-dilated albedo PNG, row-0 fullbright palette `emissive_map` PNG
 * + HDR `emissive_factor`, optional tileable Sobel OpenGL `+Y` `normal_map` PNG,
 * optional micro-roughness PNG, and exact engine `replaces_signatures` MD5.
 */
[[nodiscard]] JkgmScaffoldResult scaffoldJkgmPbrFromMat(
    std::span<const std::byte> matBytes,
    const CmpFile* sceneCmp,
    const JkgmScaffoldOptions& options = {});

} // namespace sed::assets
