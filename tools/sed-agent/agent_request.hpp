#pragma once

#include "agent_json.hpp"

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>

namespace sed_agent
{

/** Reads the fields of one operation and refuses whatever is malformed with that operation's error code. */
class RequestReader
{
public:
    explicit constexpr RequestReader(const char* const errorCode) noexcept
        : errorCode_(errorCode)
    {
    }

    [[noreturn]] void invalid(const std::string& message) const;

    /** Refuses anything but an object with these fields. */
    void requireObject(const Json& value, std::initializer_list<std::string_view> allowed, const std::string& what) const;

    double number(const Json& value, const std::string& name) const;

    /** Leaves `out` alone when the field is missing. */
    void readNumber(const Json& object, const std::string& name, double& out) const;

    /** A whole number that fits a level file, such as a count. */
    std::int32_t integer(const Json& value, const std::string& name) const;

    /** The number of one of `count` existing records. */
    std::int32_t index(const Json& value, std::size_t count, const std::string& name) const;

    /** False when the field is missing. */
    bool flag(const Json& object, const std::string& name) const;

    /** One word that a level file can hold as a name. */
    std::string word(const Json& value, std::size_t longest, const std::string& name) const;

    /** The entries of a list that has at least one and at most `most`. */
    const std::vector<Json>& entries(const Json& value, std::size_t most, const std::string& name) const;

private:
    const char* errorCode_{};
};

} // namespace sed_agent
