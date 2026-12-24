#pragma once

#include "agent_json.hpp"
#include "sed/level.hpp"
#include "sed/level/engine_budget_audit.hpp"
#include "sed/level/engine_profile.hpp"
#include "sed/level/jkweb_bundle.hpp"

#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace sed_agent
{

/** Parses a JSON string value as a canonical EngineProfileId or throws AgentError(kExitUsage). */
sed::level::EngineProfileId parseEngineProfileField(
    const Json& value,
    sed::ProjectType defaultGame,
    const char* context);

/** Parsed request for `engine-budget-audit` (`sed_engine_budget_audit`). */
struct EngineBudgetCliRequest
{
    sed::level::EngineBudgetAuditOptions options{};
    bool explicitRenderHeatmap{ false };
};

/** Parses and validates an `engine-budget-audit` JSON request (strict unknown-field rejection). */
EngineBudgetCliRequest parseEngineBudgetRequest(
    const Json& request,
    sed::ProjectType defaultGame,
    bool hasHeatmapOutput);

/** Serializes an `EngineBudgetAuditReport` to canonical JSON. */
Json engineBudgetReportJson(
    const sed::level::EngineBudgetAuditReport& report,
    const std::string& inputSha256);

/** Standalone Draft 2020-12 JSON Schema for `engine-budget-audit` / `sed_engine_budget_audit`. */
Json engineBudgetRequestSchema();

/** Archive loader callback injected by `agent_workspace` so `jkweb-bundle` shares archive budgets & policy. */
struct JkWebBundleIoCallbacks
{
    std::function<sed::level::PackageArchiveInput(const std::filesystem::path&, bool, const std::optional<std::string>&)> loadArchive;
    std::function<std::string(const std::filesystem::path&, std::size_t)> readFile;
};

struct JkWebBundleCliRequest
{
    sed::level::JkWebBundleRequest core{};
    std::optional<std::string> expectedOutputSha256{};
    std::optional<std::string> expectedManifestSha256{};
};

/** Parses and validates a `jkweb-bundle` JSON request for episode or `-path` mod bundling. */
JkWebBundleCliRequest parseJkWebBundleRequest(
    const Json& request,
    const std::optional<std::filesystem::path>& levelPath,
    const std::optional<std::string>& levelBytes,
    const std::optional<std::filesystem::path>& outputPath,
    const JkWebBundleIoCallbacks& io);

/** Serializes a `JkWebBundlePlan` to canonical JSON. */
Json jkWebBundlePlanJson(
    const sed::level::JkWebBundlePlan& plan,
    const std::string& inputSha256);

/** Standalone Draft 2020-12 JSON Schema for `jkweb-bundle` / `sed_jkweb_bundle`. */
Json jkWebBundleRequestSchema();

} // namespace sed_agent
