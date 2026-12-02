#include "sed/level/cog_retail_lints.hpp"

#include "sed/assets/cog_compiler.hpp"
#include "sed/assets/tpl.hpp"
#include "sed/text.hpp"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <sstream>
#include <string>
#include <unordered_set>
#include <vector>

namespace sed::level
{
namespace
{

constexpr std::uint32_t kTfNoEasy = 0x1000u;
constexpr std::uint32_t kTfNoMedium = 0x2000u;
constexpr std::uint32_t kTfNoHard = 0x4000u;
constexpr std::uint32_t kTfNoMulti = 0x8000u;
constexpr std::uint32_t kTfDifficultyMask = kTfNoEasy | kTfNoMedium | kTfNoHard | kTfNoMulti;

bool parseThingFlagsInt(const std::string_view text, std::uint32_t& out) noexcept
{
    const std::string trimmed = sed::text::trim(text);
    if ( trimmed.empty() )
    {
        return false;
    }
    try
    {
        std::size_t pos = 0;
        const unsigned long val = std::stoul(trimmed, &pos, 0);
        if ( pos != trimmed.size() )
        {
            return false;
        }
        out = static_cast<std::uint32_t>(val);
        return true;
    }
    catch ( ... )
    {
        return false;
    }
}

std::uint32_t resolveEffectiveThingFlags(
    const Thing& thing, const assets::Templates* templates)
{
    std::uint32_t flags = 0u;
    if ( templates != nullptr && !thing.templateName.empty() )
    {
        if ( const TplValue* inherited = templates->findField(thing.templateName, "thingflags") )
        {
            std::uint32_t parsed = 0u;
            if ( parseThingFlagsInt(inherited->asString(), parsed) )
            {
                flags = parsed;
            }
        }
    }
    for ( const TplValue& kv : thing.values )
    {
        if ( sed::text::lowerAscii(kv.name) == "thingflags" )
        {
            std::uint32_t parsed = 0u;
            if ( parseThingFlagsInt(kv.asString(), parsed) )
            {
                flags = parsed;
            }
            else if ( kv.type == ValueType::flag || kv.type == ValueType::integer )
            {
                flags = static_cast<std::uint32_t>(kv.intValue);
            }
        }
    }
    return flags;
}

std::string formatOmittedModes(const std::uint32_t mask)
{
    std::vector<std::string> parts{};
    if ( (mask & kTfNoEasy) != 0u ) parts.emplace_back("Easy (0x1000)");
    if ( (mask & kTfNoMedium) != 0u ) parts.emplace_back("Medium (0x2000)");
    if ( (mask & kTfNoHard) != 0u ) parts.emplace_back("Hard (0x4000)");
    if ( (mask & kTfNoMulti) != 0u ) parts.emplace_back("Multiplayer (0x8000)");
    std::string out;
    for ( std::size_t i = 0; i < parts.size(); ++i )
    {
        if ( i > 0 ) out += ", ";
        out += parts[i];
    }
    return out;
}

std::string stripComment(const std::string_view line)
{
    std::string out;
    bool inQuotes = false;
    for ( std::size_t i = 0; i < line.size(); ++i )
    {
        const char ch = line[i];
        if ( ch == '"' )
        {
            inQuotes = !inQuotes;
        }
        if ( !inQuotes )
        {
            if ( ch == '#' )
            {
                break;
            }
            if ( ch == '/' && i + 1 < line.size() && line[i + 1] == '/' )
            {
                break;
            }
        }
        out.push_back(ch);
    }
    return out;
}

} // namespace

std::vector<CogDifficultyRecyclingIssue> lintCogDifficultySlotRecycling(
    const Level& level,
    const assets::Templates* templates)
{
    std::vector<CogDifficultyRecyclingIssue> issues{};
    for ( std::size_t cIdx = 0; cIdx < level.cogs.size(); ++cIdx )
    {
        const Cog& cog = level.cogs[cIdx];
        for ( std::size_t pIdx = 0; pIdx < cog.values.size(); ++pIdx )
        {
            const CogValue& val = cog.values[pIdx];
            if ( val.cogType != CogType::thing )
            {
                continue;
            }
            const std::int32_t tIdx = val.intValue;
            if ( tIdx < 0 || static_cast<std::size_t>(tIdx) >= level.things.size() )
            {
                continue;
            }
            const Thing& thing = level.things[static_cast<std::size_t>(tIdx)];
            const std::uint32_t effFlags = resolveEffectiveThingFlags(thing, templates);
            const std::uint32_t diffMask = effFlags & kTfDifficultyMask;
            if ( diffMask == 0u )
            {
                continue;
            }
            CogDifficultyRecyclingIssue issue{};
            issue.cogIndex = static_cast<std::int32_t>(cIdx);
            issue.parameterIndex = pIdx;
            issue.cogName = cog.name;
            issue.parameterName = val.name;
            issue.thingIndex = tIdx;
            issue.thingName = thing.name.empty() ? thing.templateName : thing.name;
            issue.omittedDifficultyFlags = diffMask;
            issue.message = "COG '" + cog.name + "' parameter '" + val.name + "' binds Thing "
                + std::to_string(tIdx) + " ('" + issue.thingName + "'), which is omitted on "
                + formatOmittedModes(diffMask)
                + "; retail JK/MotS recycles that Thing slot at runtime.";
            issues.push_back(std::move(issue));
        }
    }
    return issues;
}

std::vector<assets::CogDiagnostic> lintCogSourceHazards(
    const std::string_view fileName,
    const std::string_view rawBytes,
    const assets::CogPreflightTarget target)
{
    return lintCogSourceHazards(fileName, rawBytes, target, assets::CogCompileOptions{});
}

std::vector<assets::CogDiagnostic> lintCogSourceHazards(
    const std::string_view fileName,
    const std::string_view rawBytes,
    const assets::CogPreflightTarget target,
    const assets::CogCompileOptions& compileOptions)
{
    std::vector<assets::CogDiagnostic> diagnostics{};

    // 1. Scan raw bytes for embedded NULs and non-ASCII bytes
    std::int32_t lineNum = 1;
    bool reportedNul = false;
    bool reportedNonAscii = false;
    std::string sanitized;
    sanitized.reserve(rawBytes.size());

    for ( const char ch : rawBytes )
    {
        const unsigned char u = static_cast<unsigned char>(ch);
        if ( ch == '\n' )
        {
            ++lineNum;
        }
        if ( u == 0u )
        {
            if ( !reportedNul )
            {
                diagnostics.push_back(assets::CogDiagnostic{
                    assets::CogDiagnosticSeverity::error,
                    "embeddedNulByte",
                    "COG source contains an embedded NUL (0x00) byte; retail Sith truncates the script here.",
                    lineNum });
                reportedNul = true;
            }
            sanitized.push_back(' ');
            continue;
        }
        if ( u >= 0x80u )
        {
            if ( !reportedNonAscii )
            {
                diagnostics.push_back(assets::CogDiagnostic{
                    assets::CogDiagnosticSeverity::warning,
                    "nonAsciiSourceBytes",
                    "COG source contains non-ASCII high bytes (0x80-0xFF), which can misparse or corrupt retail JK/MotS.",
                    lineNum });
                reportedNonAscii = true;
            }
        }
        sanitized.push_back(ch);
    }

    // 2. Compile through retail compiler to catch undeclared implicit symbols
    if ( target != assets::CogPreflightTarget::ijim )
    {
        const assets::CogCompileResult compiled =
            assets::compileCog(fileName, sanitized, target, compileOptions);
        for ( const assets::CogCompiledSymbol& sym : compiled.symbols )
        {
            if ( sym.kind == "implicit" && !(sym.definedAsLabel && !sym.usedAsValue && !sym.assigned) )
            {
                diagnostics.push_back(assets::CogDiagnostic{
                    assets::CogDiagnosticSeverity::warning,
                    "undeclaredImplicitSymbol",
                    "Identifier '" + sym.name + "' is not declared in symbols and becomes an implicit local.",
                    sym.line });
            }
        }

        // 3. Detect message handler fallthrough (label followed by code statements and another handler label without return/stop)
        std::unordered_set<std::string> handlerNames{};
        for ( const assets::CogCompiledHandler& h : compiled.handlers )
        {
            handlerNames.insert(sed::text::lowerAscii(h.message));
        }

        if ( !handlerNames.empty() && compiled.codeLine > 0 )
        {
            std::istringstream iss(sanitized);
            std::string rawLine;
            std::int32_t curLine = 0;
            bool inCode = false;
            std::string activeHandler{};
            std::int32_t activeHandlerLine = 0;
            bool hasStatements = false;
            bool terminated = false;

            while ( std::getline(iss, rawLine) )
            {
                ++curLine;
                const std::string clean = sed::text::trim(stripComment(rawLine));
                if ( clean.empty() )
                {
                    continue;
                }
                const std::string lower = sed::text::lowerAscii(clean);
                if ( !inCode )
                {
                    if ( lower == "code" )
                    {
                        inCode = true;
                    }
                    continue;
                }
                if ( lower == "end" )
                {
                    break;
                }

                // Check for a standalone label line `<ident>:`
                const std::size_t colonPos = lower.find(':');
                bool isLabel = false;
                std::string labelName{};
                if ( colonPos != std::string::npos && colonPos > 0 )
                {
                    const std::string prefix = sed::text::trim(lower.substr(0, colonPos));
                    const bool validIdent = !prefix.empty()
                        && std::all_of(prefix.begin(), prefix.end(), [](const unsigned char c)
                        {
                            return std::isalnum(c) || c == '_';
                        });
                    if ( validIdent )
                    {
                        isLabel = true;
                        labelName = prefix;
                    }
                }

                if ( isLabel )
                {
                    if ( !activeHandler.empty() && hasStatements && !terminated
                        && handlerNames.contains(labelName) )
                    {
                        diagnostics.push_back(assets::CogDiagnostic{
                            assets::CogDiagnosticSeverity::warning,
                            "messageHandlerFallthrough",
                            "Message handler '" + activeHandler + ":' falls through into '" + labelName
                            + ":' without an explicit 'return;' or 'stop;'.",
                            activeHandlerLine });
                    }
                    if ( handlerNames.contains(labelName) )
                    {
                        activeHandler = labelName;
                        activeHandlerLine = curLine;
                        hasStatements = false;
                        terminated = false;
                    }
                    continue;
                }

                if ( !activeHandler.empty() )
                {
                    hasStatements = true;
                    if ( lower.find("return;") != std::string::npos
                        || lower.find("stop;") != std::string::npos
                        || lower == "return" || lower == "stop" )
                    {
                        terminated = true;
                    }
                    else
                    {
                        terminated = false;
                    }
                }
            }
        }
    }

    return diagnostics;
}

} // namespace sed::level
