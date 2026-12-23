#include "agent_request.hpp"

#include "agent_workspace.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace sed_agent
{

void RequestReader::invalid(const std::string& message) const
{
    throw AgentError{ kExitUsage, message, errorCode_ };
}

void RequestReader::requireObject(
    const Json& value, const std::initializer_list<std::string_view> allowed, const std::string& what) const
{
    if ( !value.isObject() )
    {
        invalid(what + " must be an object");
    }
    for ( const auto& [name, field] : value.object )
    {
        (void)field;
        if ( std::find(allowed.begin(), allowed.end(), name) == allowed.end() )
        {
            invalid("Unknown field '" + name + "' in " + what);
        }
    }
}

double RequestReader::number(const Json& value, const std::string& name) const
{
    if ( value.type != Json::Type::Number || !std::isfinite(value.number) )
    {
        invalid("'" + name + "' must be a finite number");
    }
    return value.number;
}

void RequestReader::readNumber(const Json& object, const std::string& name, double& out) const
{
    if ( const Json* value = object.find(name) )
    {
        out = number(*value, name);
    }
}

std::int32_t RequestReader::integer(const Json& value, const std::string& name) const
{
    constexpr double kLargest = std::numeric_limits<std::int32_t>::max();
    if ( !value.isInteger() || std::abs(value.number) > kLargest )
    {
        invalid("'" + name + "' must be a whole number");
    }
    return static_cast<std::int32_t>(value.number);
}

std::int32_t RequestReader::index(const Json& value, const std::size_t count, const std::string& name) const
{
    if ( !value.isInteger() || value.number < 0.0 || value.number >= static_cast<double>(count) )
    {
        invalid("'" + name + "' must name an existing record");
    }
    return static_cast<std::int32_t>(value.number);
}

bool RequestReader::flag(const Json& object, const std::string& name) const
{
    const Json* value = object.find(name);
    if ( value && value->type != Json::Type::Bool )
    {
        invalid("'" + name + "' must be true or false");
    }
    return value && value->boolean;
}

std::string RequestReader::word(const Json& value, const std::size_t longest, const std::string& name) const
{
    const auto isPlain = [](const char c) { return c > ' ' && c <= '~' && c != '"' && c != '#' && c != '/' && c != '\\'; };
    if ( value.type != Json::Type::String || value.str.empty() || value.str.size() > longest
        || !std::all_of(value.str.begin(), value.str.end(), isPlain) )
    {
        invalid("'" + name + "' must be one plain word of 1 to " + std::to_string(longest) + " characters");
    }
    return value.str;
}

const std::vector<Json>& RequestReader::entries(const Json& value, const std::size_t most, const std::string& name) const
{
    if ( value.type != Json::Type::Array || value.array.empty() || value.array.size() > most )
    {
        invalid("'" + name + "' must list 1.." + std::to_string(most) + " entries");
    }
    return value.array;
}

} // namespace sed_agent
