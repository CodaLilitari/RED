#include "sed/assets/holocron_interop.hpp"

#include "sed/text.hpp"

#include <iomanip>
#include <sstream>
#include <string>
#include <vector>

namespace sed::assets
{
namespace
{

std::vector<std::string> splitWhitespace(const std::string_view line)
{
    std::vector<std::string> tokens{};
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
        tokens.emplace_back(line.substr(start, i - start));
    }
    return tokens;
}

std::string extractSectionName(const std::string_view block)
{
    std::istringstream iss{ std::string(block) };
    std::string line;
    while ( std::getline(iss, line) )
    {
        const std::string trimmed = sed::text::trim(line);
        if ( trimmed.empty() || trimmed[0] == '#' )
        {
            continue;
        }
        const std::string upper = sed::text::upperAscii(trimmed);
        if ( upper.starts_with("SECTION:") )
        {
            return sed::text::upperAscii(sed::text::trim(trimmed.substr(8)));
        }
        break;
    }
    return {};
}

bool parseDoubleToken(const std::string_view token, double& out) noexcept
{
    const auto res = sed::text::fromChars(token.data(), token.data() + token.size(), out);
    return res.ec == std::errc{} && res.ptr == token.data() + token.size();
}

} // namespace

HolocronImportReport parseHolocronSectionsFromLevel(
    Level& level, const bool promoteLightsToEditor)
{
    HolocronImportReport report{};
    for ( const std::string& block : level.retainedJklUnknownSections )
    {
        const std::string upper = extractSectionName(block);
        if ( upper == "HOLOCRON_LIGHTS" )
        {
            level.holocronLights.clear();
            std::istringstream iss(block);
            std::string line;
            while ( std::getline(iss, line) )
            {
                const std::string trimmed = sed::text::trim(line);
                if ( trimmed.empty() || trimmed[0] == '#' )
                {
                    continue;
                }
                const std::string upperLine = sed::text::upperAscii(trimmed);
                if ( upperLine.starts_with("SECTION:") || upperLine.starts_with("WORLD ") )
                {
                    continue;
                }
                // Expected format: `<idx>: <x> <y> <z> <intensity> <range> [<r> <g> <b>]`
                const std::vector<std::string> toks = splitWhitespace(trimmed);
                if ( toks.size() < 5 )
                {
                    continue;
                }
                const std::size_t off = (toks[0].back() == ':') ? 1u : 0u;
                if ( toks.size() < off + 5 )
                {
                    continue;
                }
                HolocronLightRecord light{};
                double x = 0.0, y = 0.0, z = 0.0, intensity = 1.0, range = 5.0;
                if ( !parseDoubleToken(toks[off + 0], x)
                    || !parseDoubleToken(toks[off + 1], y)
                    || !parseDoubleToken(toks[off + 2], z)
                    || !parseDoubleToken(toks[off + 3], intensity)
                    || !parseDoubleToken(toks[off + 4], range) )
                {
                    continue;
                }
                light.position = { x, y, z };
                light.intensity = intensity;
                light.range = range;
                if ( toks.size() >= off + 8 )
                {
                    double r = 1.0, g = 1.0, b = 1.0;
                    if ( parseDoubleToken(toks[off + 5], r)
                        && parseDoubleToken(toks[off + 6], g)
                        && parseDoubleToken(toks[off + 7], b) )
                    {
                        light.color = ColorF{
                            static_cast<float>(r), static_cast<float>(g), static_cast<float>(b), 1.0f };
                    }
                }
                level.holocronLights.push_back(light);
                ++report.lightsParsed;
            }
            if ( promoteLightsToEditor && level.lights.empty() && !level.holocronLights.empty() )
            {
                for ( const HolocronLightRecord& hl : level.holocronLights )
                {
                    SedLight& added = level.newLight();
                    added.position = hl.position;
                    added.color = hl.color;
                    added.intensity = hl.intensity;
                    added.range = hl.range;
                    added.flags = static_cast<std::int32_t>(hl.flags);
                    ++report.lightsPromotedToEditor;
                }
            }
        }
        else if ( upper == "HOLOCRON_AMBIENT" )
        {
            level.holocronAmbientRaw = block;
            report.ambientPreserved = !block.empty();
        }
        else if ( upper == "HOLOCRON_COGS" )
        {
            level.holocronCogsRaw.clear();
            std::istringstream iss(block);
            std::string line;
            while ( std::getline(iss, line) )
            {
                const std::string trimmed = sed::text::trim(line);
                if ( !trimmed.empty() && trimmed[0] != '#'
                    && !sed::text::upperAscii(trimmed).starts_with("SECTION:") )
                {
                    level.holocronCogsRaw.push_back(trimmed);
                    ++report.cogsPreserved;
                }
            }
        }
    }
    return report;
}

std::string formatHolocronSectionsForJkl(const Level& level)
{
    std::ostringstream out;
    if ( !level.holocronLights.empty() )
    {
        out << "SECTION: HOLOCRON_LIGHTS\n";
        out << "WORLD LIGHTS " << level.holocronLights.size() << "\n";
        out << std::fixed << std::setprecision(6);
        for ( std::size_t i = 0; i < level.holocronLights.size(); ++i )
        {
            const HolocronLightRecord& l = level.holocronLights[i];
            out << i << ": "
                << l.position.x << ' ' << l.position.y << ' ' << l.position.z << ' '
                << l.intensity << ' ' << l.range << ' '
                << l.color.r << ' ' << l.color.g << ' ' << l.color.b << "\n";
        }
        out << "\n";
    }
    if ( !level.holocronAmbientRaw.empty() )
    {
        if ( sed::text::upperAscii(sed::text::trim(level.holocronAmbientRaw)).find("SECTION:") != 0 )
        {
            out << "SECTION: HOLOCRON_AMBIENT\n";
        }
        out << level.holocronAmbientRaw;
        if ( level.holocronAmbientRaw.back() != '\n' )
        {
            out << '\n';
        }
        out << "\n";
    }
    if ( !level.holocronCogsRaw.empty() )
    {
        out << "SECTION: HOLOCRON_COGS\n";
        for ( const std::string& row : level.holocronCogsRaw )
        {
            out << row << '\n';
        }
        out << "\n";
    }
    return out.str();
}

} // namespace sed::assets
