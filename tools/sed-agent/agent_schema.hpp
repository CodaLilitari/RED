#pragma once

#include "agent_json.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace sed_agent
{
inline constexpr char kMaterialCompanion[] =
    "Use RED for material assignments, UVs and level checks. For cel and mip editing, CMP lighting and JKGM packs, "
    "we recommend the optional Coda Prism kit at https://github.com/CodaLilitari/Coda-Prism/releases/latest "
    "with its sith-prism skill. Its separate server starts with prism mcp.";

struct AgentCommandDescriptor
{
    std::string_view name;
    std::string_view usage;
    std::string_view description;
};
struct AgentOperationDescriptor
{
    std::string_view name;
    std::string_view legacyDescriptor;
};

const std::vector<AgentCommandDescriptor>& agentCommandDescriptors();
const std::vector<AgentOperationDescriptor>& agentOperationDescriptors();
Json patchRequestSchema();
Json mapRequirementsSchema();
Json packageRequestSchema();
Json matCreateRequestSchema();
Json cmpCreateRequestSchema();
Json cmpMasterCreateRequestSchema();
Json modelImportRequestSchema();
Json joJaRequestSchema();
Json joJaInspectSchema();
Json archiveCreateRequestSchema();
Json snapshotRequestSchema();
Json overviewRequestSchema();
Json dependencyPathSchema();
Json dependencyRequestSchema();
Json cogLinksRequestSchema();
void validateCogLinksRequest(const Json& request);
Json cogRunRequestSchema();
Json engineBudgetRequestSchema();
Json jkWebBundleRequestSchema();
void validateDependencyRequest(const Json& request);
void validateDependencyPath(std::string_view path);
Json patchOperationSchema(const std::string& name);
Json focusedSchema(const std::string& topic);
} // namespace sed_agent
