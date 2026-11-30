#pragma once

#include "sed/assets/cog_runtime.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace sed::assets
{

struct RuntimeCogStatusEntry
{
    std::int32_t cogIndex{ -1 };
    std::string scriptName{};
    std::string state{};
    double nextPulseTime{};
};

struct RuntimeCogTraceDocument
{
    bool ok{ false };
    std::string engineId{};
    std::string appliedRevision{};
    std::vector<CogMessageBreakpoint> breakpoints{};
    std::vector<RuntimeCogStatusEntry> cogStatuses{};
    std::size_t skippedLines{};
    bool truncated{ false };
    std::string error{};
};

inline constexpr std::size_t kMaxRuntimeTraceLines = 16384u;

/**
 * Parses bounded OpenJKDF2/OpenMotS runtime trace captures (`cogtrace`,
 * `coglist`, `cogstatus`, plus optional `revision <sha>` acknowledgement lines)
 * into structured `CogMessageBreakpoint` rows compatible with RED's COG Trace
 * Review UI. Enforces bounded line budgets and optional expected-revision matching.
 */
[[nodiscard]] RuntimeCogTraceDocument parseRuntimeCogTrace(
    std::string_view traceText,
    std::string_view expectedRevision = {},
    std::size_t maxLines = kMaxRuntimeTraceLines);

} // namespace sed::assets
