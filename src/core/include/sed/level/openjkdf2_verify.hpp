#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "sed/geometry.hpp"
#include "sed/level.hpp"

namespace sed::level
{

inline constexpr std::size_t kOpenJkdf2VerifyMaxShots = 16;

enum class OpenJkdf2GfxPreset : std::uint8_t
{
    Classic = 0,
    Modern = 1,
    Ultra = 2,
    Pathtrace = 3,
};

[[nodiscard]] std::string_view toString(OpenJkdf2GfxPreset preset) noexcept;
[[nodiscard]] std::optional<OpenJkdf2GfxPreset> parseOpenJkdf2GfxPreset(std::string_view text) noexcept;

/** Optional workspace SavedViewpoint passed into shot selection (portable, Qt-free). */
struct VerificationSavedViewpoint
{
    std::string name{};
    TVector position{};
    TVector pyr{}; // pitch, yaw, roll in degrees
    double fov{ 90.0 };
    std::optional<std::int32_t> sector{};
};

struct OpenJkdf2CaptureShot
{
    std::string name{};
    std::string source{}; // "spawn", "savedViewpoint", "renderBudget", "litChamber"
    std::int32_t sector{ 0 };
    TVector pos{};
    TVector pyr{}; // [pitch, yaw, roll] degrees (yaw 0 looks along +Y)
    double fov{ 90.0 };
    std::int32_t width{ 960 };
    std::int32_t height{ 640 };
    std::int32_t frame{ 3 };
    std::int32_t timeoutMs{ 30000 };
};

struct OpenJkdf2VerifyPlanOptions
{
    std::string episode{ "redverify" };
    std::string map{ "level.jkl" };
    std::vector<OpenJkdf2GfxPreset> presets{ OpenJkdf2GfxPreset::Classic, OpenJkdf2GfxPreset::Modern };
    std::vector<VerificationSavedViewpoint> savedViewpoints{};
    std::size_t maxShots{ 6 };
    std::size_t maxSpawnShots{ 2 };
    std::size_t maxSavedViewpointShots{ 4 };
    std::size_t maxRenderBudgetShots{ 2 };
    std::size_t maxLitChamberShots{ 2 };
    std::int32_t width{ 960 };
    std::int32_t height{ 640 };
    std::int32_t frame{ 3 };
    std::int32_t timeoutMs{ 30000 };
    double eyeHeight{ 0.157 };
    double defaultFov{ 90.0 };
    std::string backend{ "sdl-offscreen" };
    bool software{ true };
    bool noHud{ true };
    bool includeRenderProbe{ true };
    bool includeNetworkGraphicsRun{ false };
    bool renderProbeBloom{ true };
    bool renderProbeSsao{ true };
    std::string startupDir{};
    std::vector<std::string> episodeFiles{};
    std::string fogJsonPath{};
    std::string jkgmDir{};
};

struct OpenJkdf2PresetPlan
{
    OpenJkdf2GfxPreset preset{ OpenJkdf2GfxPreset::Classic };
    std::string presetName{};
    std::string cliFlag{}; // "--gfx-preset <name>"
    std::string envVarName{ "OPENJKDF2_GFX_PRESET" };
    std::string envVarValue{};
    bool bloom{ false };
    bool ssao{ false };
};

struct OpenJkdf2VerifyPlan
{
    int schemaVersion{ 1 };
    std::string mcpProtocolTarget{ "openjkdf2-mcp-1.3.0" };
    std::string captureFormat{ "sed-engine-capture-v1" };
    std::string game{ "jk" }; // "jk" or "mots"
    std::string episode{};
    std::string map{};
    std::string backend{ "sdl-offscreen" };
    bool software{ true };
    bool noHud{ true };
    bool includeRenderProbe{ true };
    bool includeNetworkGraphicsRun{ false };
    std::string startupDir{};
    std::vector<std::string> episodeFiles{};
    std::string fogJsonPath{};
    std::string jkgmDir{};
    std::vector<OpenJkdf2CaptureShot> shots{};
    std::vector<OpenJkdf2PresetPlan> presets{};
};

struct CaptureSidecarSummary
{
    bool valid{ false };
    std::int32_t width{};
    std::int32_t height{};
    std::optional<double> meanLuma8{};
    std::optional<bool> allBlack{};
    std::string glRenderer{};
    std::string sdlVideoDriver{};
    std::string gfxPreset{};
    std::string sha256{};
    std::string error{};
};

struct RenderProbeJkgmUpload
{
    std::string status{};
    std::string kind{};
    std::string material{};
    std::string pack{};
    std::string signature{};
    std::string path{};
    std::int32_t cel{ 0 };
    bool uploaded{ false };
};

struct OpenJkdf2ShotReceipt
{
    std::string name{};
    std::string preset{ "classic" };
    bool ok{ false };
    std::int32_t width{};
    std::int32_t height{};
    std::optional<double> meanLuma8{};
    bool allBlack{ false };
    std::string pngSha256{};
    std::string ppmSha256{};
    std::string glRenderer{};
    std::string sdlVideoDriver{};
    std::string error{};
};

struct OpenJkdf2ReceiptGradeOptions
{
    double minMeanLuma8{ 2.0 };
    bool requireSha256{ true };
    bool requireNonBlack{ true };
    bool requireDistinctPresets{ false };
    std::size_t minExpectedJkgmUploads{ 0 };
};

struct OpenJkdf2ReceiptGrade
{
    bool passed{ false };
    std::size_t totalShots{};
    std::size_t passedShots{};
    std::size_t allBlackShots{};
    std::size_t missingSha256Shots{};
    std::size_t jkgmUploadCount{};
    std::size_t jkgmFailedUploadCount{};
    std::size_t presetPairsChecked{};
    std::size_t identicalPresetPairs{};
    std::vector<std::string> failures{};
    std::vector<std::string> warnings{};
};

/**
 * Formats one shot as an exact `sed-engine-capture-v1` text request file.
 * Uses shortest deterministic ASCII decimals (no locale dependence).
 */
[[nodiscard]] std::string formatSedEngineCaptureV1(
    const OpenJkdf2CaptureShot& shot,
    std::string_view outputPpmPath);

/**
 * Auto-selects deterministic camera shots from a RED level (spawns, caller-supplied
 * `SavedViewpoint`s, worst `renderBudget` viewpoints, and largest lit chambers) and builds
 * a paired OpenJKDF2 MCP 1.3.0 verification plan (`capture_view`, `render_probe`,
 * `network_graphics_run`) across `--gfx-preset classic|modern|ultra|pathtrace`.
 * Read-only and deterministic.
 */
[[nodiscard]] OpenJkdf2VerifyPlan buildOpenJkdf2VerifyPlan(
    const Level& level,
    const OpenJkdf2VerifyPlanOptions& options = {});

/**
 * Parses an OpenJKDF2 `.ppm.json` sidecar JSON payload using `sed::text::fromChars`
 * for numeric extraction (strictly Qt-free, bounded, locale-independent).
 */
[[nodiscard]] CaptureSidecarSummary parseCaptureSidecarJson(std::string_view jsonText);

/**
 * Extracts `RENDERPROBE_JKGM_UPLOAD {...}` lines from an OpenJKDF2 `-renderprobe` stdout log.
 */
[[nodiscard]] std::vector<RenderProbeJkgmUpload> parseRenderProbeJkgmUploads(std::string_view stdoutText);

/**
 * Grades captured shot receipts and optional `RENDERPROBE_JKGM_UPLOAD` records against
 * non-black luma, SHA-256 integrity, JKGM upload, and paired-preset criteria.
 */
[[nodiscard]] OpenJkdf2ReceiptGrade gradeOpenJkdf2VerifyReceipt(
    const std::vector<OpenJkdf2ShotReceipt>& shots,
    const std::vector<RenderProbeJkgmUpload>& jkgmUploads = {},
    const OpenJkdf2ReceiptGradeOptions& options = {});

} // namespace sed::level
