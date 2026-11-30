#include "sed/assets/runtime_cog_trace.hpp"

#include "sed/text.hpp"

#include <sstream>
#include <string>
#include <vector>

namespace sed::assets
{
namespace
{

std::vector<std::string> splitFields(const std::string_view line)
{
    std::vector<std::string> fields{};
    std::size_t i = 0;
    while ( i < line.size() )
    {
        while ( i < line.size() && (line[i] == ' ' || line[i] == '\t' || line[i] == '\r') )
        {
            ++i;
        }
        if ( i >= line.size() )
        {
            break;
        }
        const std::size_t start = i;
        while ( i < line.size() && line[i] != ' ' && line[i] != '\t' && line[i] != '\r' )
        {
            ++i;
        }
        fields.emplace_back(line.substr(start, i - start));
    }
    return fields;
}

bool parseInt32(const std::string_view sv, std::int32_t& out) noexcept
{
    const std::string s = sed::text::trim(sv);
    if ( s.empty() )
    {
        return false;
    }
    try
    {
        std::size_t pos = 0;
        const long v = std::stol(s, &pos, 0);
        if ( pos != s.size() )
        {
            return false;
        }
        out = static_cast<std::int32_t>(v);
        return true;
    }
    catch ( ... )
    {
        return false;
    }
}

} // namespace

RuntimeCogTraceDocument parseRuntimeCogTrace(
    const std::string_view traceText,
    const std::string_view expectedRevision,
    const std::size_t maxLines)
{
    RuntimeCogTraceDocument doc{};
    const std::size_t budget = maxLines == 0 ? kMaxRuntimeTraceLines : maxLines;

    std::istringstream iss{ std::string(traceText) };
    std::string rawLine;
    std::size_t lineCount = 0;

    while ( std::getline(iss, rawLine) )
    {
        if ( ++lineCount > budget )
        {
            doc.truncated = true;
            break;
        }
        const std::string trimmed = sed::text::trim(rawLine);
        if ( trimmed.empty() || trimmed[0] == '#' )
        {
            continue;
        }

        const std::vector<std::string> toks = splitFields(trimmed);
        if ( toks.empty() )
        {
            continue;
        }
        const std::string tag = sed::text::lowerAscii(toks[0]);

        if ( tag == "engine" && toks.size() >= 2 )
        {
            doc.engineId = toks[1];
            continue;
        }
        if ( tag == "revision" && toks.size() >= 2 )
        {
            doc.appliedRevision = toks[1];
            continue;
        }
        if ( tag == "cogtrace" )
        {
            // Format: cogtrace t=<sec> cog=<idx> msg=<name> [sender=<type>:<ref>] [source=<type>:<ref>] [watch:<k>=<v>]...
            CogMessageBreakpoint bp{};
            bool hasCog = false;
            bool hasMsg = false;
            for ( std::size_t i = 1; i < toks.size(); ++i )
            {
                const std::size_t eq = toks[i].find('=');
                if ( eq == std::string::npos || eq == 0 )
                {
                    continue;
                }
                const std::string key = sed::text::lowerAscii(toks[i].substr(0, eq));
                const std::string val = toks[i].substr(eq + 1);
                if ( key == "t" || key == "time" )
                {
                    (void)sed::text::fromChars(val.data(), val.data() + val.size(), bp.time);
                }
                else if ( key == "cog" )
                {
                    hasCog = parseInt32(val, bp.cog);
                }
                else if ( key == "msg" || key == "message" )
                {
                    bp.message = val;
                    hasMsg = !bp.message.empty();
                }
                else if ( key == "sender" )
                {
                    const std::size_t colon = val.find(':');
                    if ( colon != std::string::npos )
                    {
                        (void)parseInt32(val.substr(0, colon), bp.senderType);
                        (void)parseInt32(val.substr(colon + 1), bp.senderRef);
                    }
                    else
                    {
                        (void)parseInt32(val, bp.senderRef);
                    }
                }
                else if ( key == "source" )
                {
                    const std::size_t colon = val.find(':');
                    if ( colon != std::string::npos )
                    {
                        (void)parseInt32(val.substr(0, colon), bp.sourceType);
                        (void)parseInt32(val.substr(colon + 1), bp.sourceRef);
                    }
                    else
                    {
                        (void)parseInt32(val, bp.sourceRef);
                    }
                }
                else if ( key.starts_with("watch:") && key.size() > 6 )
                {
                    bp.watches[key.substr(6)] = val;
                }
            }
            if ( hasCog && hasMsg )
            {
                doc.breakpoints.push_back(std::move(bp));
            }
            else
            {
                ++doc.skippedLines;
            }
            continue;
        }
        if ( tag == "cogstatus" || tag == "coglist" )
        {
            // Format: cogstatus cog=<idx> script=<name> state=<state> [pulse=<sec>]
            RuntimeCogStatusEntry entry{};
            bool hasCog = false;
            for ( std::size_t i = 1; i < toks.size(); ++i )
            {
                const std::size_t eq = toks[i].find('=');
                if ( eq == std::string::npos || eq == 0 )
                {
                    continue;
                }
                const std::string key = sed::text::lowerAscii(toks[i].substr(0, eq));
                const std::string val = toks[i].substr(eq + 1);
                if ( key == "cog" )
                {
                    hasCog = parseInt32(val, entry.cogIndex);
                }
                else if ( key == "script" || key == "name" )
                {
                    entry.scriptName = val;
                }
                else if ( key == "state" )
                {
                    entry.state = val;
                }
                else if ( key == "pulse" )
                {
                    (void)sed::text::fromChars(val.data(), val.data() + val.size(), entry.nextPulseTime);
                }
            }
            if ( hasCog )
            {
                doc.cogStatuses.push_back(std::move(entry));
            }
            else
            {
                ++doc.skippedLines;
            }
            continue;
        }

        ++doc.skippedLines;
    }

    if ( !expectedRevision.empty() )
    {
        if ( doc.appliedRevision.empty() || doc.appliedRevision != expectedRevision )
        {
            doc.error = "Runtime trace revision '" + doc.appliedRevision
                + "' does not match expected revision '" + std::string(expectedRevision) + "'.";
            doc.ok = false;
            return doc;
        }
    }

    doc.ok = true;
    return doc;
}

} // namespace sed::assets
