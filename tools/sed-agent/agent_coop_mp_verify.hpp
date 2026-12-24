#pragma once

#include "agent_json.hpp"
#include "sed/level.hpp"
#include "sed/level/coop_audit.hpp"
#include "sed/level/mp_flow_audit.hpp"
#include "sed/level/openjkdf2_verify.hpp"

#include <cstddef>

namespace sed_agent
{

struct ParsedCoopAuditRequest
{
    sed::level::CoopAuditOptions options{};
    std::size_t limit{ 100 };
};

struct ParsedMpFlowAuditRequest
{
    sed::level::MpFlowAuditOptions options{};
    std::size_t limit{ 100 };
};

struct ParsedOpenJkdf2VerifyRequest
{
    sed::level::OpenJkdf2VerifyPlanOptions options{};
    bool hasGradeReceipt{ false };
    std::vector<sed::level::OpenJkdf2ShotReceipt> receiptShots{};
    std::vector<sed::level::RenderProbeJkgmUpload> receiptJkgmUploads{};
    sed::level::OpenJkdf2ReceiptGradeOptions gradeOptions{};
};

[[nodiscard]] ParsedCoopAuditRequest parseCoopAuditRequest(const Json& request);
[[nodiscard]] Json coopAuditReportJson(
    const sed::level::CoopAuditReport& report,
    std::size_t limit);

[[nodiscard]] sed::level::CoopRepairOptions parseRepairCoopReadinessOp(const Json& op);
[[nodiscard]] Json coopRepairReportJson(const sed::level::CoopRepairReport& report);

[[nodiscard]] ParsedMpFlowAuditRequest parseMpFlowAuditRequest(const Json& request);
[[nodiscard]] Json mpFlowAuditReportJson(
    const sed::level::MpFlowAuditReport& report,
    std::size_t limit);

[[nodiscard]] ParsedOpenJkdf2VerifyRequest parseOpenJkdf2VerifyRequest(const Json& request);
[[nodiscard]] Json openJkdf2VerifyPlanJson(
    const sed::level::OpenJkdf2VerifyPlan& plan,
    const ParsedOpenJkdf2VerifyRequest& parsed);

[[nodiscard]] Json coopAuditRequestSchema();
[[nodiscard]] Json mpFlowAuditRequestSchema();
[[nodiscard]] Json openJkdf2VerifyPlanRequestSchema();

} // namespace sed_agent
