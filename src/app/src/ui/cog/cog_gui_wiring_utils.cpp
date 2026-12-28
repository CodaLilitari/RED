#include "ui/cog/cog_gui_wiring_utils.hpp"

#include "sed/assets/cog_target.hpp"

#include <algorithm>
#include <cctype>

namespace sed::ui::cog
{
namespace
{

std::string lowerAscii(const std::string_view text)
{
    std::string out{};
    out.reserve(text.size());
    for (const char ch : text)
    {
        out.push_back(static_cast<char>(
            std::tolower(static_cast<unsigned char>(ch))));
    }
    return out;
}

std::string_view symbolKindName(
    const assets::CogSchemaSymbolKind kind) noexcept
{
    using Kind = assets::CogSchemaSymbolKind;
    switch (kind)
    {
        case Kind::message: return "message";
        case Kind::int_: return "int";
        case Kind::flex: return "flex";
        case Kind::float_: return "float";
        case Kind::vector: return "vector";
        case Kind::thing: return "thing";
        case Kind::sector: return "sector";
        case Kind::surface: return "surface";
        case Kind::sound: return "sound";
        case Kind::material: return "material";
        case Kind::model: return "model";
        case Kind::template_: return "template";
        case Kind::keyframe: return "keyframe";
        case Kind::ai: return "ai";
        case Kind::cog: return "cog";
        case Kind::unknown: return "unknown";
    }
    return "unknown";
}

std::string_view targetStatusName(
    const level::CogBindingTargetStatus status) noexcept
{
    using Status = level::CogBindingTargetStatus;
    switch (status)
    {
        case Status::unknown: return "Unknown";
        case Status::notReference: return "NotReference";
        case Status::missing: return "Missing";
        case Status::invalid: return "Invalid";
        case Status::null: return "Null";
        case Status::level: return "Level";
        case Status::unplacedUnchecked: return "UnplacedUnchecked";
        case Status::staticUnchecked: return "StaticUnchecked";
    }
    return "Unknown";
}

std::string joinLines(const std::vector<std::int32_t>& lines)
{
    std::string out{};
    for (std::size_t i = 0; i < lines.size(); ++i)
    {
        if (i != 0)
        {
            out += ", ";
        }
        out += std::to_string(lines[i]);
    }
    return out;
}

} // namespace

PlacedCogRowMode placedCogRowMode(
    const level::CogBindingDescription& description) noexcept
{
    if ( !description.parameterCountMatches.value_or(false) )
    {
        return PlacedCogRowMode::positionalFallback;
    }
    if ( description.positionalOnly )
    {
        return PlacedCogRowMode::indyReadOnly;
    }
    return description.schemaComplete ? PlacedCogRowMode::typed : PlacedCogRowMode::positionalFallback;
}

std::string placedCogParameterLabel(const level::CogBindingRow& row, const PlacedCogRowMode mode)
{
    if ( !row.symbolName || mode == PlacedCogRowMode::positionalFallback )
    {
        return "value " + std::to_string(row.parameterIndex);
    }
    if ( mode == PlacedCogRowMode::indyReadOnly )
    {
        return "#" + std::to_string(row.parameterIndex) + " " + *row.symbolName;
    }
    return *row.symbolName;
}

std::vector<PlacedCogMapSlot> placedCogMapSlots(const level::CogBindingDescription& description)
{
    std::vector<PlacedCogMapSlot> result;
    const auto mode = placedCogRowMode(description);
    if ( mode != PlacedCogRowMode::positionalFallback )
    {
        for ( const auto& row : description.rows )
        {
            using Kind = level::CogReferenceKind;
            if ( row.symbolName && (row.target.kind == Kind::thing || row.target.kind == Kind::sector
                || row.target.kind == Kind::surface) )
            {
                result.push_back({placedCogParameterLabel(row, mode), row.target});
            }
        }
    }
    return result;
}

std::vector<PlacedCogRowView> buildPlacedCogRows(
    const level::CogBindingDescription& description)
{
    const auto mode = placedCogRowMode(description);
    std::vector<PlacedCogRowView> rows{};
    rows.reserve(description.rows.size());
    for (const level::CogBindingRow& row : description.rows)
    {
        PlacedCogRowView view{};
        view.parameterIndex = row.parameterIndex;
        view.label = placedCogParameterLabel(row, mode);
        if ( mode != PlacedCogRowMode::positionalFallback && row.symbolName )
        {
            view.typeName = std::string(symbolKindName(row.symbolKind));
        }
        view.rawValue = row.rawValue.value_or(std::string{});
        view.targetText = std::string(targetStatusName(row.target.status));
        if (!row.target.detail.empty())
        {
            view.targetText += ": ";
            view.targetText += row.target.detail;
        }
        if (row.symbol != nullptr)
        {
            view.linkText = "linkid "
                + std::to_string(row.symbol->effectiveLinkId)
                + ", mask 0x"
                + [&row]()
                {
                    std::string hex{};
                    std::uint32_t mask = row.symbol->effectiveMask;
                    if (mask == 0)
                    {
                        return std::string("0");
                    }
                    constexpr char digits[] = "0123456789abcdef";
                    while (mask != 0)
                    {
                        hex.push_back(digits[mask & 0xfu]);
                        mask >>= 4u;
                    }
                    std::reverse(hex.begin(), hex.end());
                    return hex;
                }();
        }
        view.eventLinkCandidate = row.eventLinkCandidate.value_or(false);
        rows.push_back(std::move(view));
    }
    return rows;
}

std::string placedCogFallbackNote(
    const level::CogBindingDescription& description)
{
    const auto mode = placedCogRowMode(description);
    if ( mode == PlacedCogRowMode::indyReadOnly )
    {
        std::string note = "Read-only Indy parameters in declaration order. Rebinding by name is disabled.";
        if ( !description.diagnostics.empty() )
        {
            const auto& issue = description.diagnostics.front();
            note += " " + issue.code;
            if ( issue.lineNumber )
            {
                note += " at script line " + std::to_string(*issue.lineNumber);
            }
        }
        return note;
    }
    if ( mode == PlacedCogRowMode::typed )
    {
        return {};
    }
    std::string note(kCogPositionalFallbackLabel);
    note += " (";
    switch (description.scriptStatus)
    {
        case level::CogScriptStatus::missing:
            note += "script missing; no symbol layout is assumed";
            break;
        case level::CogScriptStatus::nameMismatch:
            note += "script name mismatch; no symbol layout is assumed";
            break;
        case level::CogScriptStatus::incomplete:
            note += "schema incomplete; no symbol layout is assumed";
            break;
        case level::CogScriptStatus::complete:
            note += "parameter count mismatch; no symbol layout is assumed";
            break;
    }
    note += ")";
    return note;
}

assets::CogPreflightTarget cogPreflightTargetForProject(
    const ProjectType kind) noexcept
{
    return assets::cogTargetForProject(kind);
}

std::vector<std::string> formatCogCompileLines(
    const assets::CogCompileResult& result, const bool listing)
{
    std::vector<std::string> lines{};
    const std::size_t errors = result.count(assets::CogDiagnosticSeverity::error);
    const std::size_t warnings = result.count(assets::CogDiagnosticSeverity::warning);
    std::string verdict;
    if (assets::cogHasClassicProfile(result.target))
    {
        const std::string target = result.target == assets::CogPreflightTarget::mots ? "MotS" : "JK";
        verdict = result.loads ? "Compiler: " + target + " loads this script"
                               : "Compiler: " + target + " refuses to load this script";
    }
    else
    {
        const std::string target = result.target == assets::CogPreflightTarget::ijim ? "Infernal Machine" : "DroidWorks";
        verdict = target + " shared grammar " + (result.loads ? "accepted this script" : "rejected this script");
    }
    verdict += "; " + std::to_string(errors) + (errors == 1 ? " error, " : " errors, ") + std::to_string(warnings)
        + (warnings == 1 ? " warning." : " warnings.");
    lines.push_back(verdict);
    if (!assets::cogHasClassicProfile(result.target))
        lines.push_back("Names and message IDs come from the game. RED uses a shared grammar. "
            "Native loading, execution and argument counts are unverified.");
    for (const assets::CogDiagnostic& d : result.diagnostics)
    {
        std::string line = d.line > 0 ? "line " + std::to_string(d.line) + ": " : std::string();
        line += std::string(assets::cogDiagnosticSeverityName(d.severity)) + ": " + d.message + " [" + d.code + "]";
        lines.push_back(line);
    }
    if (listing && !result.disassembly.empty())
    {
        lines.push_back("");
        lines.push_back("Compiled code (" + std::to_string(result.code.size()) + " words):");
        std::size_t start = 0;
        while (start < result.disassembly.size())
        {
            const std::size_t end = result.disassembly.find('\n', start);
            lines.push_back(result.disassembly.substr(start, end == std::string::npos ? std::string::npos : end - start));
            if (end == std::string::npos) break;
            start = end + 1;
        }
    }
    return lines;
}

std::vector<std::string> formatCogPreflightLines(
    const assets::CogPreflightResult& result)
{
    std::vector<std::string> lines{};
    lines.push_back("COG preflight: " + result.method);
    lines.push_back("Target: " + result.targetName);
    if (result.status == assets::CogPreflightStatus::targetUnmeasured)
    {
        lines.push_back(
            "target-unmeasured: no measured registry exists for this "
            "target; no availability is claimed.");
        return lines;
    }
    if (result.retailBinarySha256.has_value())
    {
        lines.push_back(
            "Retail binary SHA-256: " + *result.retailBinarySha256);
    }
    for (const assets::CogPreflightAbsentCall& absent : result.absentCalls)
    {
        std::string line = "Call absent from target registry: "
            + absent.name + " (lines " + joinLines(absent.lines) + ")";
        if (absent.presentInOtherRetailTable)
        {
            line += " [present in other retail table]";
        }
        lines.push_back(std::move(line));
    }
    for (const std::string& absent : result.absentMessages)
    {
        lines.push_back("Message absent from target registry: " + absent);
    }
    for (const auto& binding : result.nonstandardMessageBindings)
    {
        lines.push_back(
            "Nonstandard message binding: " + binding.name
            + " (normal event delivery is not established)");
    }
    for (const std::string& missing : result.missingMessageHandlers)
    {
        lines.push_back("Declared message without handler: " + missing);
    }
    for (const auto& label : result.duplicateLabels)
    {
        lines.push_back(
            "Duplicate label: " + label.name + " (lines "
            + joinLines(label.lines) + ")");
    }
    for (const std::string& warning : result.warnings)
    {
        lines.push_back("Warning: " + warning);
    }
    for (const std::string& note : result.notes)
    {
        lines.push_back(note);
    }
    if (result.absentCalls.empty() && result.absentMessages.empty())
    {
        lines.push_back(
            "No availability findings for the measured target registry.");
    }
    return lines;
}

std::string formatCogMutationRefusal(
    const level::CogMutationFailure& failure)
{
    return failure.code + ": " + failure.message;
}

bool cogCompletionWordIsNonWorkingStatement(
    const std::string_view word) noexcept
{
    const std::string lower = lowerAscii(word);
    return lower == "break" || lower == "continue" || lower == "switch";
}

} // namespace sed::ui::cog
