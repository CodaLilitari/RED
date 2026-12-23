#pragma once

// Applies patch operations to files the way red-agent does, for tests that follow an operation from request to saved level.

#include "../agent_workspace.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

namespace operation_tests
{

namespace fs = std::filesystem;
using sed_agent::Json;

inline int failures = 0;
inline int requestNumber = 0;

inline void check(const bool condition, const std::string& message)
{
    if ( !condition )
    {
        ++failures;
        std::cerr << "FAIL: " << message << '\n';
    }
}

inline fs::path writeRequest(const fs::path& root, const std::string& text)
{
    const auto path = root / ("request-" + std::to_string(++requestNumber) + ".json");
    std::ofstream(path, std::ios::binary) << text;
    return path;
}

inline fs::path writePatch(const fs::path& root, const std::string& operations)
{
    return writeRequest(root, "{\"schemaVersion\":1,\"operations\":[" + operations + "]}");
}

/** Applies a patch to a new file and returns the report of its last operation. */
inline Json apply(const fs::path& root, const fs::path& source, const fs::path& output, const std::string& operations)
{
    const auto patch = writePatch(root, operations);
    const auto planned = sed_agent::runCommand("plan", { source.string(), patch.string() });
    const auto applied = sed_agent::runCommand(
        "apply", { source.string(), patch.string(), output.string(), planned.find("outputSha256")->str });
    return applied.find("editReports")->array.back();
}

inline void refuses(const fs::path& root, const fs::path& source, const std::string& operations, const std::string& code)
{
    const auto patch = writePatch(root, operations);
    try
    {
        (void)sed_agent::runCommand("plan", { source.string(), patch.string() });
        check(false, "must refuse with " + code + ": " + operations);
    }
    catch ( const sed_agent::AgentError& error )
    {
        check(error.errorCode == code, "expected " + code + ", received " + error.errorCode + ": " + error.message);
    }
}

inline const Json& field(const Json& object, const std::string& name)
{
    const Json* value = object.find(name);
    if ( !value )
    {
        throw std::runtime_error("the report has no '" + name + "'");
    }
    return *value;
}

inline bool isValid(const fs::path& level)
{
    const auto result = sed_agent::runCommand("validate", { level.string() });
    if ( field(result, "valid").boolean )
    {
        return true;
    }
    std::cerr << sed_agent::toJsonString(result).substr(0, 1500) << '\n';
    return false;
}

} // namespace operation_tests
