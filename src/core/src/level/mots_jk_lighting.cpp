#include "sed/level/mots_jk_lighting.hpp"

#include "sed/float_chars.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cmath>
#include <stdexcept>
#include <string>
#include <vector>

namespace sed::level
{
namespace
{

[[noreturn]] void refuse(const std::string& detail)
{
    throw std::runtime_error("MotS to JK lighting: " + detail);
}

void require(const bool condition, const char* detail)
{
    if ( !condition )
    {
        refuse(detail);
    }
}

bool isSpace(const char value) noexcept
{
    return value == ' ' || value == '\t' || value == '\r';
}

struct Token
{
    std::size_t begin{};
    std::size_t end{};
};

// Whitespace-separated tokens of the part of a line before any '#'.
std::vector<Token> tokens(const std::string_view line, const std::size_t active)
{
    std::vector<Token> result;
    for ( std::size_t at = 0; at < active; )
    {
        while ( at < active && isSpace(line[at]) )
        {
            ++at;
        }
        if ( at >= active )
        {
            break;
        }
        const std::size_t begin = at;
        while ( at < active && !isSpace(line[at]) )
        {
            ++at;
        }
        result.push_back({ begin, at });
    }
    return result;
}

std::string_view text(const std::string_view line, const Token& token)
{
    return line.substr(token.begin, token.end - token.begin);
}

float number(const std::string_view token)
{
    // The engines read these with atof; require a complete finite decimal here.
    float value{};
    std::string_view digits = token;
    if ( !digits.empty() && digits.front() == '+' )
    {
        digits.remove_prefix(1);
    }
    const auto result = sed::text::fromChars(digits.data(), digits.data() + digits.size(), value);
    require(!digits.empty() && result.ec == std::errc{} && result.ptr == digits.data() + digits.size()
            && std::isfinite(value),
        "a surface light sample is not a finite number.");
    return value;
}

bool unsignedInteger(const std::string_view value) noexcept
{
    return !value.empty() && std::all_of(value.begin(), value.end(), [](const char c) { return c >= '0' && c <= '9'; });
}

bool signedInteger(std::string_view value) noexcept
{
    if ( !value.empty() && value.front() == '-' )
    {
        value.remove_prefix(1);
    }
    return unsignedInteger(value);
}

bool vertexPair(const std::string_view value) noexcept
{
    const auto comma = value.find(',');
    return comma != std::string_view::npos && signedInteger(value.substr(0, comma))
        && signedInteger(value.substr(comma + 1));
}

std::string shortest(const float value)
{
    std::array<char, 64> buffer{};
    const auto result = std::to_chars(buffer.data(), buffer.data() + buffer.size(), value);
    require(result.ec == std::errc{}, "unable to format a light value.");
    return { buffer.data(), result.ptr };
}

bool startsWithWord(const std::string_view line, const std::string_view first, const std::string_view second)
{
    const auto words = tokens(line, std::min(line.size(), line.find('#')));
    if ( words.size() < 2 )
    {
        return false;
    }
    const auto lower = [](std::string_view value)
    {
        std::string out(value);
        std::transform(out.begin(), out.end(), out.begin(), [](const unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return out;
    };
    return lower(text(line, words[0])) == first && lower(text(line, words[1])) == second;
}

} // namespace

std::optional<MotsJkScalarProfile> motsJkScalarProfile(const std::string_view name) noexcept
{
    if ( name == "mono" )
    {
        return MotsJkScalarProfile::Mono;
    }
    if ( name == "luma" )
    {
        return MotsJkScalarProfile::Luma;
    }
    if ( name == "peak" )
    {
        return MotsJkScalarProfile::Peak;
    }
    return std::nullopt;
}

std::string_view motsJkScalarProfileName(const MotsJkScalarProfile profile) noexcept
{
    switch ( profile )
    {
        case MotsJkScalarProfile::Luma:
            return "luma";
        case MotsJkScalarProfile::Peak:
            return "peak";
        case MotsJkScalarProfile::Mono:
        default:
            return "mono";
    }
}

float motsJkScalar(const MotsArchLightVertex& sample, const MotsJkScalarProfile profile) noexcept
{
    if ( profile == MotsJkScalarProfile::Mono )
    {
        return sample.mono;
    }
    const float red = std::clamp(sample.red, 0.0f, 1.0f);
    const float green = std::clamp(sample.green, 0.0f, 1.0f);
    const float blue = std::clamp(sample.blue, 0.0f, 1.0f);
    if ( profile == MotsJkScalarProfile::Peak )
    {
        return std::max({ red, green, blue });
    }
    return 0.299f * red + 0.587f * green + 0.114f * blue;
}

MotsJkSurfaceLighting reduceMotsSurfaceLightingForJk(const std::string_view jkl, const MotsJkScalarProfile profile,
    const std::size_t maximumBytes)
{
    require(jkl.size() <= maximumBytes, "the world exceeds the input byte limit.");
    MotsJkSurfaceLighting result;
    result.text.reserve(jkl.size());
    std::size_t at = 0;
    std::size_t declared = 0;
    bool inTable = false;
    bool found = false;
    while ( at < jkl.size() )
    {
        const std::size_t newline = jkl.find('\n', at);
        const std::size_t end = newline == std::string_view::npos ? jkl.size() : newline + 1;
        const std::string_view whole = jkl.substr(at, end - at);
        at = end;
        // The row body excludes its line ending, which is copied unchanged.
        std::size_t bodyEnd = whole.size();
        while ( bodyEnd > 0 && (whole[bodyEnd - 1] == '\n' || whole[bodyEnd - 1] == '\r') )
        {
            --bodyEnd;
        }
        const std::string_view line = whole.substr(0, bodyEnd);
        if ( !inTable )
        {
            if ( startsWithWord(line, "world", "surfaces") )
            {
                require(!found, "the world declares more than one surface table.");
                const auto words = tokens(line, std::min(line.size(), line.find('#')));
                require(words.size() == 3 && unsignedInteger(text(line, words[2])),
                    "the surface table header is malformed.");
                declared = static_cast<std::size_t>(std::stoull(std::string(text(line, words[2]))));
                found = true;
                inTable = declared > 0;
            }
            result.text.append(whole);
            continue;
        }
        const std::size_t active = std::min(line.size(), line.find('#'));
        const auto words = tokens(line, active);
        if ( words.empty() )
        {
            result.text.append(whole);
            continue;
        }
        const std::string_view label = text(line, words[0]);
        require(label.size() > 1 && label.back() == ':' && unsignedInteger(label.substr(0, label.size() - 1)),
            "a surface table ends before its declared count.");
        require(std::stoull(std::string(label.substr(0, label.size() - 1))) == result.surfaces,
            "surface rows are not sequential.");
        require(words.size() >= 10 && unsignedInteger(text(line, words[9])), "a surface row is malformed.");
        const std::size_t corners = static_cast<std::size_t>(std::stoull(std::string(text(line, words[9]))));
        const std::size_t prefix = 10 + corners;
        require(corners <= (words.size() - 10) / 5 && words.size() == prefix + 4 * corners,
            "the surface row is not MotS four-channel lighting.");
        for ( std::size_t i = 10; i < prefix; ++i )
        {
            require(vertexPair(text(line, words[i])), "a surface vertex/UV pair is malformed.");
        }
        std::string row(line.substr(0, words[prefix - 1].end));
        for ( std::size_t corner = 0; corner < corners; ++corner )
        {
            const std::size_t first = prefix + 4 * corner;
            const MotsArchLightVertex sample{ number(text(line, words[first])), number(text(line, words[first + 1])),
                number(text(line, words[first + 2])), number(text(line, words[first + 3])) };
            // Keep the separator that preceded this corner's white sample.
            row.append(line.substr(words[first - 1].end, words[first].begin - words[first - 1].end));
            if ( profile == MotsJkScalarProfile::Mono )
            {
                row.append(text(line, words[first]));
            }
            else
            {
                const float value = motsJkScalar(sample, profile);
                result.cornersDifferingFromMono += value != sample.mono ? 1u : 0u;
                row.append(shortest(value));
            }
        }
        row.append(line.substr(words.back().end));
        result.text.append(row);
        result.text.append(whole.substr(bodyEnd));
        result.corners += corners;
        if ( ++result.surfaces == declared )
        {
            inTable = false;
        }
    }
    require(found, "the world has no surface table.");
    require(!inTable, "the surface table is truncated.");
    return result;
}

sed::assets::ModelLightingBakeResult bakeMotsArchRecordIntoModel(const std::span<const std::byte> model,
    const MotsArchLightObject& record, const MotsJkScalarProfile profile,
    const sed::assets::ModelLightingLimits& limits)
{
    std::vector<std::vector<float>> meshes;
    meshes.reserve(record.meshes.size());
    for ( const auto& mesh : record.meshes )
    {
        std::vector<float> values;
        values.reserve(mesh.vertices.size());
        for ( const auto& sample : mesh.vertices )
        {
            require(std::isfinite(sample.mono) && std::isfinite(sample.red) && std::isfinite(sample.green)
                    && std::isfinite(sample.blue),
                "ARCH light samples must be finite.");
            values.push_back(motsJkScalar(sample, profile));
        }
        meshes.push_back(std::move(values));
    }
    return sed::assets::bakeModelArchLight(model, meshes, limits);
}

} // namespace sed::level
