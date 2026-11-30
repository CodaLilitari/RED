#pragma once

#include "sed/assets/3do.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace sed::assets
{

enum class ModelLintSeverity : std::uint8_t
{
    Error,
    Warning,
    Note,
};

struct ModelParsecIssue
{
    ModelLintSeverity severity{ ModelLintSeverity::Warning };
    std::string code{};
    std::string message{};
    std::int32_t geoset{ 0 };
    std::int32_t mesh{ -1 };
    std::int32_t face{ -1 };
    std::int32_t node{ -1 };
};

struct ModelParsecOptions
{
    double microVertexThreshold{ 1e-4 };
    double planarityTolerance{ 1e-4 };
    double degenerateAreaThreshold{ 1e-8 };
    double maxUvSkewRatio{ 64.0 };
    double hardEdgeAngleDeg{ 89.0 };
    bool flagDefaultMaterial{ true };
    /** Optional resource-existence predicate for checking model materials against mounted archives. */
    std::function<bool(std::string_view materialName)> materialExists{};
};

struct ModelParsecReport
{
    bool passed{ true };
    std::size_t errorCount{};
    std::size_t warningCount{};
    std::size_t noteCount{};
    std::vector<ModelParsecIssue> issues{};
};

/**
 * Deep static 3DO audit ("Parsec for 3DOs"): checks degenerate/non-planar faces,
 * micro-distance unmerged vertices, unused vertices/TVs/materials, `dflt.mat`
 * leaks, missing materials, extreme UV skew, suspect face flags, hard-edge
 * normal splits, broken node hierarchy, and retail mesh/face limits.
 */
[[nodiscard]] ModelParsecReport auditModel3doParsec(
    const Model3do& model,
    const ModelParsecOptions& options = {},
    std::int32_t geosetIndex = 0);

} // namespace sed::assets
