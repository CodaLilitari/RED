#include "sed/level/cog_lowering.hpp"

#include "sed/level/cog_logical_bindings.hpp"
#include "sed/text.hpp"
#include "sed/update/updater.hpp"

#include <algorithm>
#include <cctype>
#include <map>
#include <set>
#include <sstream>
#include <unordered_map>
#include <unordered_set>

namespace sed::level
{
namespace
{

enum class TokKind
{
    Ident,
    Punct,
    Other,
};

struct CodeToken
{
    TokKind kind{ TokKind::Other };
    std::size_t start{};
    std::size_t length{};
    std::int32_t line{ 1 };
    std::string text{};
    std::string lower{};
};

bool isIdentStart(const char c) noexcept
{
    return std::isalpha(static_cast<unsigned char>(c)) != 0 || c == '_';
}

bool isIdentChar(const char c) noexcept
{
    return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '_';
}

std::vector<CodeToken> tokenizeCode(const std::string_view code, const std::int32_t startLine)
{
    std::vector<CodeToken> tokens{};
    std::size_t i = 0;
    std::int32_t line = startLine;
    while ( i < code.size() )
    {
        const char c = code[i];
        if ( c == '\n' )
        {
            ++line;
            ++i;
            continue;
        }
        if ( std::isspace(static_cast<unsigned char>(c)) != 0 )
        {
            ++i;
            continue;
        }
        if ( c == '#' || (c == '/' && i + 1 < code.size() && code[i + 1] == '/') )
        {
            while ( i < code.size() && code[i] != '\n' )
            {
                ++i;
            }
            continue;
        }
        if ( c == '/' && i + 1 < code.size() && code[i + 1] == '*' )
        {
            i += 2;
            while ( i + 1 < code.size() && !(code[i] == '*' && code[i + 1] == '/') )
            {
                if ( code[i] == '\n' )
                {
                    ++line;
                }
                ++i;
            }
            if ( i + 1 < code.size() )
            {
                i += 2;
            }
            continue;
        }
        if ( c == '"' || c == '\'' )
        {
            const char quote = c;
            const std::size_t begin = i++;
            const std::int32_t tokLine = line;
            while ( i < code.size() && code[i] != quote )
            {
                if ( code[i] == '\\' && i + 1 < code.size() )
                {
                    i += 2;
                    continue;
                }
                if ( code[i] == '\n' )
                {
                    ++line;
                }
                ++i;
            }
            if ( i < code.size() )
            {
                ++i;
            }
            const std::string_view slice = code.substr(begin, i - begin);
            tokens.push_back(CodeToken{ TokKind::Other, begin, i - begin, tokLine, std::string(slice), {} });
            continue;
        }
        if ( isIdentStart(c) )
        {
            const std::size_t begin = i++;
            while ( i < code.size() && isIdentChar(code[i]) )
            {
                ++i;
            }
            const std::string_view slice = code.substr(begin, i - begin);
            tokens.push_back(CodeToken{
                TokKind::Ident,
                begin,
                i - begin,
                line,
                std::string(slice),
                sed::text::lowerAscii(slice),
            });
            continue;
        }
        if ( (c == '=' || c == '!' || c == '<' || c == '>' || c == '&' || c == '|')
            && i + 1 < code.size()
            && (code[i + 1] == '=' || (c == '&' && code[i + 1] == '&') || (c == '|' && code[i + 1] == '|')) )
        {
            const std::string_view slice = code.substr(i, 2);
            tokens.push_back(CodeToken{ TokKind::Punct, i, 2, line, std::string(slice), std::string(slice) });
            i += 2;
            continue;
        }
        const std::string_view slice = code.substr(i, 1);
        tokens.push_back(CodeToken{ TokKind::Punct, i, 1, line, std::string(slice), std::string(slice) });
        ++i;
    }
    return tokens;
}

const std::unordered_set<std::string>& safeSurfaceMutatorVerbs()
{
    static const std::unordered_set<std::string> verbs{
        "setwallcel",
        "setsurfacemat",
        "slidewall",
        "setfacegeomode",
        "setsurfaceflags",
        "clearsurfaceflags",
        "setadjoinflags",
        "clearadjoinflags",
        "surfacelight",
        "surfaceanim",
        "setsurfacelight",
        "setfacetype",
        "clearfacetype",
        "setsurfacetexture",
    };
    return verbs;
}

const std::unordered_set<std::string>& safeSurfaceReaderVerbs()
{
    static const std::unordered_set<std::string> verbs{
        "getwallcel",
        "getsurfaceflags",
        "getadjoinflags",
        "getfacegeomode",
        "getfacetype",
        "getsurfacelight",
    };
    return verbs;
}

const std::unordered_set<std::string>& safeSectorMutatorVerbs()
{
    static const std::unordered_set<std::string> verbs{
        "setsectortint",
        "setsectorflags",
        "clearsectorflags",
        "sectorthrust",
        "sectorlight",
        "setsectorcolormap",
        "setsectoradjoins",
        "setsectorgravity",
        "setsectorfriction",
        "setsectorsound",
        "setsectorlight",
    };
    return verbs;
}

const std::unordered_set<std::string>& safeSectorReaderVerbs()
{
    static const std::unordered_set<std::string> verbs{
        "getsectorflags",
        "getsectorlight",
        "getsectortint",
        "getsectorcolormap",
    };
    return verbs;
}

const std::unordered_set<std::string>& routableEvents()
{
    static const std::unordered_set<std::string> events{
        "activate",
        "activated",
        "crossed",
        "touched",
        "damaged",
        "entered",
        "exited",
        "sighted",
    };
    return events;
}

struct SectionSpans
{
    std::size_t symbolsStart{};
    std::size_t symbolsEnd{};
    std::size_t codeStart{};
    std::size_t codeEnd{};
    std::int32_t codeStartLine{ 1 };
    bool valid{ false };
};

SectionSpans findCogSections(const std::string_view source)
{
    SectionSpans spans{};
    std::size_t pos = 0;
    std::int32_t line = 1;
    enum class State { Header, Symbols, AfterSymbols, Code, Done };
    State state = State::Header;

    while ( pos < source.size() )
    {
        const std::size_t lineStart = pos;
        std::size_t lineEnd = source.find('\n', pos);
        if ( lineEnd == std::string_view::npos )
        {
            lineEnd = source.size();
        }
        std::string_view raw = source.substr(lineStart, lineEnd - lineStart);
        if ( !raw.empty() && raw.back() == '\r' )
        {
            raw.remove_suffix(1);
        }
        // Strip line comment for section keyword matching
        std::string_view cleaned = raw;
        if ( const std::size_t hash = cleaned.find('#'); hash != std::string_view::npos )
        {
            cleaned = cleaned.substr(0, hash);
        }
        if ( const std::size_t slash = cleaned.find("//"); slash != std::string_view::npos )
        {
            cleaned = cleaned.substr(0, slash);
        }
        const std::string trimmed = sed::text::trim(cleaned);
        const std::string low = sed::text::lowerAscii(trimmed);

        const std::size_t nextPos = (lineEnd < source.size()) ? lineEnd + 1 : source.size();
        if ( state == State::Header && low == "symbols" )
        {
            spans.symbolsStart = nextPos;
            state = State::Symbols;
        }
        else if ( state == State::Symbols && low == "end" )
        {
            spans.symbolsEnd = lineStart;
            state = State::AfterSymbols;
        }
        else if ( state == State::AfterSymbols && low == "code" )
        {
            spans.codeStart = nextPos;
            spans.codeStartLine = line + 1;
            state = State::Code;
        }
        else if ( state == State::Code && low == "end" )
        {
            spans.codeEnd = lineStart;
            state = State::Done;
            spans.valid = true;
            break;
        }
        pos = nextPos;
        ++line;
    }

    return spans;
}

struct PendingExpansion
{
    std::size_t parameterIndex{};
    CogType targetType{ CogType::unk };
    CogSplitPolicy policy{ CogSplitPolicy::Auto };
    std::string symbolName{};
    std::string lowerSymbolName{};
    std::int32_t linkId{};
    bool noLink{};
    std::uint32_t mask{ 0x401 };
    std::vector<std::int32_t> targetIndices{}; // global surface indices or sector indices
};

struct TextEdit
{
    std::size_t start{};
    std::size_t end{};
    std::string replacement{};
};

struct AnalysisOutcome
{
    bool canFanOut{ true };
    bool eventOnly{ true };
    std::vector<TextEdit> codeEdits{};
    std::vector<CogLoweringDiagnostic> errors{};
    bool needsLoopIndex{ false };
    bool needsSectorEnterExitGuard{ false };
};

std::string buildMembershipExpr(
    const std::string_view lhsExpr,
    const std::string& symName,
    const std::size_t count,
    const bool negated)
{
    std::ostringstream out;
    out << "(";
    for ( std::size_t i = 0; i < count; ++i )
    {
        if ( i > 0 )
        {
            out << (negated ? " && " : " || ");
        }
        out << "(" << lhsExpr << (negated ? " != " : " == ") << symName << "_" << i << ")";
    }
    out << ")";
    return out.str();
}

AnalysisOutcome analyzeAndPlanCodeRewrites(
    const std::string_view code,
    const std::int32_t codeStartLine,
    const std::int32_t cogIndex,
    const std::string& scriptName,
    const std::vector<PendingExpansion>& expansions,
    const assets::CogCompileResult& compiled)
{
    AnalysisOutcome outcome{};
    const std::vector<CodeToken> tokens = tokenizeCode(code, codeStartLine);

    std::unordered_map<std::string, const PendingExpansion*> byLower{};
    for ( const PendingExpansion& exp : expansions )
    {
        byLower.emplace(exp.lowerSymbolName, &exp);
    }

    auto addError = [&](const std::string& codeId, const PendingExpansion& exp, const std::int32_t line, const std::string& msg)
    {
        outcome.canFanOut = false;
        outcome.errors.push_back(CogLoweringDiagnostic{
            assets::CogDiagnosticSeverity::error,
            codeId,
            cogIndex,
            scriptName,
            exp.symbolName,
            line,
            msg,
        });
    };

    // Check if any sector expansion has entered/exited handlers
    bool hasEntered = false;
    bool hasExited = false;
    for ( const assets::CogCompiledHandler& handler : compiled.handlers )
    {
        const std::string low = sed::text::lowerAscii(handler.message);
        if ( low == "entered" && handler.address >= 0 )
        {
            hasEntered = true;
        }
        if ( low == "exited" && handler.address >= 0 )
        {
            hasExited = true;
        }
    }

    // Track already-rewritten token indices so nested scans don't overlap.
    std::unordered_set<std::size_t> consumed{};

    for ( std::size_t idx = 0; idx < tokens.size(); ++idx )
    {
        if ( consumed.contains(idx) )
        {
            continue;
        }
        const CodeToken& tok = tokens[idx];
        if ( tok.kind != TokKind::Ident )
        {
            continue;
        }

        // Case A: Verb call `Verb(sym, ...);`
        if ( idx + 3 < tokens.size() && tokens[idx + 1].text == "(" && tokens[idx + 2].kind == TokKind::Ident )
        {
            const auto expIt = byLower.find(tokens[idx + 2].lower);
            if ( expIt != byLower.end() )
            {
                const PendingExpansion& exp = *expIt->second;
                // Find matching ')'
                int depth = 0;
                std::size_t closeIdx = idx + 1;
                for ( ; closeIdx < tokens.size(); ++closeIdx )
                {
                    if ( tokens[closeIdx].text == "(" )
                    {
                        ++depth;
                    }
                    else if ( tokens[closeIdx].text == ")" )
                    {
                        --depth;
                        if ( depth == 0 )
                        {
                            break;
                        }
                    }
                }
                if ( closeIdx >= tokens.size() )
                {
                    addError("unterminatedCall", exp, tok.line, "Cannot lower malformed call referencing '" + exp.symbolName + "'.");
                    continue;
                }
                // Check if target is already subscripted inside call: Verb(sym[i], ...)
                if ( idx + 3 < closeIdx && tokens[idx + 3].text == "[" )
                {
                    addError("alreadyIndexedArray", exp, tokens[idx + 2].line,
                        "Symbol '" + exp.symbolName + "' is already indexed as an array; automatic split expansion is refused.");
                    consumed.insert(idx + 2);
                    continue;
                }

                const bool isSurface = exp.targetType == CogType::surface;
                const auto& mutators = isSurface ? safeSurfaceMutatorVerbs() : safeSectorMutatorVerbs();
                const auto& readers = isSurface ? safeSurfaceReaderVerbs() : safeSectorReaderVerbs();

                if ( mutators.contains(tok.lower) )
                {
                    outcome.eventOnly = false;
                    // Must be a statement call ending in ';'
                    if ( closeIdx + 1 >= tokens.size() || tokens[closeIdx + 1].text != ";" )
                    {
                        addError("nonStatementMutator", exp, tok.line,
                            "Verb '" + tok.text + "' using split symbol '" + exp.symbolName
                                + "' must be a standalone statement to expand into a fan-out loop.");
                        consumed.insert(idx + 2);
                        continue;
                    }
                    // Ensure no OTHER expanded symbol is also in the remaining args of the same call
                    bool nestedConflict = false;
                    for ( std::size_t a = idx + 3; a < closeIdx; ++a )
                    {
                        if ( tokens[a].kind == TokKind::Ident && byLower.contains(tokens[a].lower) )
                        {
                            nestedConflict = true;
                            break;
                        }
                    }
                    if ( nestedConflict )
                    {
                        addError("multipleSplitArgs", exp, tok.line,
                            "Verb '" + tok.text + "' references multiple split symbols in one call.");
                        for ( std::size_t a = idx + 2; a < closeIdx; ++a )
                        {
                            consumed.insert(a);
                        }
                        continue;
                    }

                    const std::size_t restStart = tokens[idx + 2].start + tokens[idx + 2].length;
                    const std::size_t restEnd = tokens[closeIdx].start;
                    const std::string_view restArgs = code.substr(restStart, restEnd - restStart);

                    std::ostringstream repl;
                    repl << "for (red_i = 0; red_i < " << exp.targetIndices.size()
                         << "; red_i = red_i + 1) { " << tok.text << "(" << exp.symbolName << "_0[red_i]"
                         << restArgs << "); }";
                    outcome.codeEdits.push_back(TextEdit{
                        tok.start,
                        tokens[closeIdx + 1].start + tokens[closeIdx + 1].length,
                        repl.str(),
                    });
                    outcome.needsLoopIndex = true;
                    for ( std::size_t c = idx; c <= closeIdx + 1; ++c )
                    {
                        consumed.insert(c);
                    }
                    continue;
                }
                if ( readers.contains(tok.lower) )
                {
                    outcome.eventOnly = false;
                    outcome.codeEdits.push_back(TextEdit{
                        tokens[idx + 2].start,
                        tokens[idx + 2].start + tokens[idx + 2].length,
                        exp.symbolName + "_0",
                    });
                    consumed.insert(idx + 2);
                    continue;
                }
                // Any other verb taking the bound handle (e.g. GetSurfaceCenter, GetSurfaceNormal) is unsafe!
                outcome.eventOnly = false;
                addError("unsafeVerbForSplit", exp, tok.line,
                    "Verb '" + tok.text + "' takes split symbol '" + exp.symbolName
                        + "' and cannot be proven safe to fan out automatically. Protect this binding from splits or refactor.");
                consumed.insert(idx + 2);
                continue;
            }
        }

        // Case B: Direct occurrence of an expanded symbol outside a handled verb call
        const auto expIt = byLower.find(tok.lower);
        if ( expIt == byLower.end() )
        {
            continue;
        }
        const PendingExpansion& exp = *expIt->second;

        // Check subscript `sym[...]`
        if ( idx + 1 < tokens.size() && tokens[idx + 1].text == "[" )
        {
            outcome.eventOnly = false;
            addError("alreadyIndexedArray", exp, tok.line,
                "Symbol '" + exp.symbolName + "' is already indexed as an array; automatic split expansion is refused.");
            continue;
        }
        // Check assignment `sym = ...`
        if ( idx + 1 < tokens.size() && tokens[idx + 1].text == "=" )
        {
            outcome.eventOnly = false;
            addError("mutatesBindingHandle", exp, tok.line,
                "Script assigns directly to split symbol '" + exp.symbolName + "'; automatic fan-out is refused.");
            continue;
        }
        // Check `GetSenderRef() == sym` or `GetSenderRef() != sym`
        if ( idx >= 4
            && tokens[idx - 4].lower == "getsenderref"
            && tokens[idx - 3].text == "("
            && tokens[idx - 2].text == ")"
            && (tokens[idx - 1].text == "==" || tokens[idx - 1].text == "!=") )
        {
            const bool negated = tokens[idx - 1].text == "!=";
            outcome.codeEdits.push_back(TextEdit{
                tokens[idx - 4].start,
                tok.start + tok.length,
                buildMembershipExpr("GetSenderRef()", exp.symbolName, exp.targetIndices.size(), negated),
            });
            for ( std::size_t c = idx - 4; c <= idx; ++c )
            {
                consumed.insert(c);
            }
            continue;
        }
        // Check `sym == GetSenderRef()` or `sym != GetSenderRef()`
        if ( idx + 4 < tokens.size()
            && (tokens[idx + 1].text == "==" || tokens[idx + 1].text == "!=")
            && tokens[idx + 2].lower == "getsenderref"
            && tokens[idx + 3].text == "("
            && tokens[idx + 4].text == ")" )
        {
            const bool negated = tokens[idx + 1].text == "!=";
            outcome.codeEdits.push_back(TextEdit{
                tok.start,
                tokens[idx + 4].start + tokens[idx + 4].length,
                buildMembershipExpr("GetSenderRef()", exp.symbolName, exp.targetIndices.size(), negated),
            });
            for ( std::size_t c = idx; c <= idx + 4; ++c )
            {
                consumed.insert(c);
            }
            continue;
        }

        // Any remaining raw use of `sym` cannot be proven safe
        outcome.eventOnly = false;
        addError("unsupportedSymbolUse", exp, tok.line,
            "Symbol '" + exp.symbolName + "' is used in an expression that cannot be automatically lowered across split fragments.");
    }

    // Add internal split-portal transition guards for split sector bindings when entered/exited exist
    for ( const PendingExpansion& exp : expansions )
    {
        if ( exp.targetType != CogType::sec || (!hasEntered && !hasExited) )
        {
            continue;
        }
        outcome.needsSectorEnterExitGuard = true;
        outcome.needsLoopIndex = true;
        for ( std::size_t idx = 0; idx + 1 < tokens.size(); ++idx )
        {
            if ( tokens[idx].kind != TokKind::Ident || tokens[idx + 1].text != ":" )
            {
                continue;
            }
            const std::size_t insertPos = tokens[idx + 1].start + tokens[idx + 1].length;
            if ( tokens[idx].lower == "entered" )
            {
                std::ostringstream guard;
                guard << "\n   red_hit = 0; for (red_i = 0; red_i < " << exp.targetIndices.size()
                      << "; red_i = red_i + 1) { if (GetSenderRef() == " << exp.symbolName
                      << "_0[red_i]) red_hit = 1; }\n"
                      << "   if (red_hit) { if (red_in_" << exp.symbolName << ") return; red_in_"
                      << exp.symbolName << " = 1; }";
                outcome.codeEdits.push_back(TextEdit{ insertPos, insertPos, guard.str() });
            }
            else if ( tokens[idx].lower == "exited" )
            {
                std::ostringstream guard;
                guard << "\n   red_hit = 0; for (red_i = 0; red_i < " << exp.targetIndices.size()
                      << "; red_i = red_i + 1) { if (GetSenderRef() == " << exp.symbolName
                      << "_0[red_i]) red_hit = 1; }\n"
                      << "   if (red_hit) { red_chk = 0; for (red_i = 0; red_i < " << exp.targetIndices.size()
                      << "; red_i = red_i + 1) { if (GetThingSector(GetSourceRef()) == " << exp.symbolName
                      << "_0[red_i]) red_chk = 1; } if (red_chk) return; red_in_" << exp.symbolName << " = 0; }";
                outcome.codeEdits.push_back(TextEdit{ insertPos, insertPos, guard.str() });
            }
        }
    }

    return outcome;
}

std::string applyTextEdits(const std::string_view input, std::vector<TextEdit> edits)
{
    std::sort(edits.begin(), edits.end(), [](const TextEdit& a, const TextEdit& b)
    {
        if ( a.start != b.start )
        {
            return a.start < b.start;
        }
        return a.end < b.end;
    });

    std::string out{};
    out.reserve(input.size() + 256);
    std::size_t cursor = 0;
    for ( const TextEdit& edit : edits )
    {
        if ( edit.start < cursor )
        {
            continue;
        }
        out.append(input.substr(cursor, edit.start - cursor));
        out.append(edit.replacement);
        cursor = edit.end;
    }
    out.append(input.substr(cursor));
    return out;
}

std::string rewriteSymbolsSection(
    const std::string_view symbolsBody,
    const std::vector<PendingExpansion>& expansions,
    const bool needsLoopIndex,
    const bool needsSectorGuard)
{
    std::unordered_map<std::string, const PendingExpansion*> byLower{};
    for ( const PendingExpansion& exp : expansions )
    {
        byLower.emplace(exp.lowerSymbolName, &exp);
    }

    std::ostringstream out;
    std::size_t pos = 0;
    while ( pos < symbolsBody.size() )
    {
        std::size_t lineEnd = symbolsBody.find('\n', pos);
        const bool hasNewline = lineEnd != std::string_view::npos;
        if ( !hasNewline )
        {
            lineEnd = symbolsBody.size();
        }
        std::string_view rawLine = symbolsBody.substr(pos, lineEnd - pos);
        if ( !rawLine.empty() && rawLine.back() == '\r' )
        {
            rawLine.remove_suffix(1);
        }

        std::string_view codePart = rawLine;
        if ( const std::size_t hash = codePart.find('#'); hash != std::string_view::npos )
        {
            codePart = codePart.substr(0, hash);
        }
        if ( const std::size_t slash = codePart.find("//"); slash != std::string_view::npos )
        {
            codePart = codePart.substr(0, slash);
        }
        std::istringstream iss{ std::string(codePart) };
        std::string typeTok{};
        std::string nameTok{};
        iss >> typeTok >> nameTok;
        if ( const std::size_t eq = nameTok.find('='); eq != std::string::npos )
        {
            nameTok = nameTok.substr(0, eq);
        }
        const std::string lowerType = sed::text::lowerAscii(typeTok);
        const std::string lowerName = sed::text::lowerAscii(nameTok);

        const auto expIt = byLower.find(lowerName);
        if ( expIt != byLower.end() && (lowerType == "surface" || lowerType == "sector") )
        {
            const PendingExpansion& exp = *expIt->second;
            for ( std::size_t k = 0; k < exp.targetIndices.size(); ++k )
            {
                out << lowerType << " " << exp.symbolName << "_" << k;
                if ( exp.noLink )
                {
                    out << " nolink";
                }
                else
                {
                    if ( exp.linkId != 0 )
                    {
                        out << " linkid=" << exp.linkId;
                    }
                    if ( exp.mask != 0x401u )
                    {
                        out << " mask=0x" << std::hex << exp.mask << std::dec;
                    }
                }
                out << "\n";
            }
        }
        else
        {
            out << rawLine;
            if ( hasNewline )
            {
                out << "\n";
            }
        }
        pos = hasNewline ? lineEnd + 1 : symbolsBody.size();
    }

    if ( needsLoopIndex )
    {
        out << "int red_i=0 local\n";
    }
    if ( needsSectorGuard )
    {
        out << "int red_hit=0 local\n";
        out << "int red_chk=0 local\n";
        for ( const PendingExpansion& exp : expansions )
        {
            if ( exp.targetType == CogType::sec )
            {
                out << "int red_in_" << exp.symbolName << "=0 local\n";
            }
        }
    }
    return out.str();
}

std::string buildRouterProxyScript(
    const PendingExpansion& exp,
    const std::vector<std::string>& handlers)
{
    std::ostringstream out;
    out << "# Generated by RED split-COG lowering (router proxy)\n";
    out << "symbols\n";
    for ( const std::string& h : handlers )
    {
        out << "message " << h << "\n";
    }
    out << "cog target nolink\n";
    const std::string typeWord = exp.targetType == CogType::surface ? "surface" : "sector";
    // Fragment 0 remains bound to the original COG; proxy handles fragments 1..k-1.
    for ( std::size_t i = 1; i < exp.targetIndices.size(); ++i )
    {
        out << typeWord << " frag_" << (i - 1) << " linkid=" << (exp.linkId != 0 ? exp.linkId : 1);
        if ( exp.mask != 0x401u )
        {
            out << " mask=0x" << std::hex << exp.mask << std::dec;
        }
        out << "\n";
    }
    out << "end\n";
    out << "code\n";
    for ( const std::string& h : handlers )
    {
        out << h << ":\n";
        out << "   SendMessage(target, " << h << ");\n";
        out << "   return;\n";
    }
    out << "end\n";
    return out.str();
}

std::string makeGeneratedFileName(const std::string& prefix, const std::string& sha256Hex)
{
    std::string cleanPrefix = prefix.empty() ? "red_sp_" : prefix;
    if ( cleanPrefix.size() > 14 )
    {
        cleanPrefix.resize(14);
    }
    return cleanPrefix + sha256Hex.substr(0, 12) + ".cog";
}

} // namespace

CogLoweringResult lowerSplitCogBindings(
    const Level& level,
    const CogSourceResolver& resolveSource,
    const CogLoweringOptions& options)
{
    CogLoweringResult result{};
    result.loweredLevel = level;
    (void)levelEnsureCogLogicalBindings(result.loweredLevel);

    // Group logical bindings by COG index
    std::unordered_map<std::int32_t, std::size_t> cogIdToIndex{};
    for ( std::size_t i = 0; i < result.loweredLevel.cogs.size(); ++i )
    {
        cogIdToIndex.emplace(result.loweredLevel.cogs[i].id, i);
    }

    std::map<std::size_t, std::vector<CogLogicalBinding>> byCog{};
    for ( const CogLogicalBinding& binding : result.loweredLevel.cogLogicalBindings )
    {
        const auto it = cogIdToIndex.find(binding.cogId);
        if ( it == cogIdToIndex.end() )
        {
            continue;
        }
        byCog[it->second].push_back(binding);
    }

    bool anyError = false;
    std::vector<Cog> appendedRouterCogs{};

    for ( auto& [cogIndex, bindings] : byCog )
    {
        Cog& cog = result.loweredLevel.cogs[cogIndex];
        std::vector<PendingExpansion> splitBindings{};

        for ( const CogLogicalBinding& binding : bindings )
        {
            ++result.bindingsInspected;
            if ( binding.parameterIndex >= cog.values.size() )
            {
                continue;
            }
            std::vector<std::int32_t> targets{};
            if ( binding.targetType == CogType::surface )
            {
                const std::vector<SurfaceRef> refs =
                    levelSurfacesForLogicalId(result.loweredLevel, binding.logicalId);
                targets.reserve(refs.size());
                for ( const SurfaceRef ref : refs )
                {
                    const std::int32_t globalSurface =
                        result.loweredLevel.getGlobalSurfaceNumber(ref.sector, ref.surface);
                    if ( globalSurface >= 0 )
                    {
                        targets.push_back(globalSurface);
                    }
                }
            }
            else if ( binding.targetType == CogType::sec )
            {
                targets = levelSectorsForLogicalId(result.loweredLevel, binding.logicalId);
            }

            if ( targets.size() <= 1 )
            {
                continue; // 1-to-1 binding: stock COG row unchanged!
            }

            if ( binding.policy == CogSplitPolicy::PrimaryOnly )
            {
                ++result.bindingsPrimaryOnly;
                result.diagnostics.push_back(CogLoweringDiagnostic{
                    assets::CogDiagnosticSeverity::warning,
                    "primaryOnlySplitBinding",
                    static_cast<std::int32_t>(cogIndex),
                    cog.name,
                    cog.values[binding.parameterIndex].name,
                    0,
                    "Binding kept on primary fragment only; "
                        + std::to_string(targets.size() - 1) + " split fragment(s) are unbound.",
                });
                continue;
            }

            if ( binding.policy == CogSplitPolicy::Protect )
            {
                anyError = true;
                result.diagnostics.push_back(CogLoweringDiagnostic{
                    assets::CogDiagnosticSeverity::error,
                    "protectedBindingWasSplit",
                    static_cast<std::int32_t>(cogIndex),
                    cog.name,
                    cog.values[binding.parameterIndex].name,
                    0,
                    "Binding is marked Protect but now spans " + std::to_string(targets.size())
                        + " fragments. Merge fragments or change split policy.",
                });
                continue;
            }

            PendingExpansion exp{};
            exp.parameterIndex = binding.parameterIndex;
            exp.targetType = binding.targetType;
            exp.policy = binding.policy;
            exp.targetIndices = std::move(targets);
            splitBindings.push_back(std::move(exp));
        }

        if ( splitBindings.empty() )
        {
            continue;
        }

        // Resolve and compile source script
        const std::optional<std::string> source = resolveSource ? resolveSource(cog.name) : std::nullopt;
        if ( !source )
        {
            anyError = true;
            result.diagnostics.push_back(CogLoweringDiagnostic{
                assets::CogDiagnosticSeverity::error,
                "missingScriptSource",
                static_cast<std::int32_t>(cogIndex),
                cog.name,
                {},
                0,
                "Cannot lower split bindings for '" + cog.name + "': script source could not be resolved.",
            });
            continue;
        }

        const assets::CogCompileResult compiled = assets::compileCog(cog.name, *source, options.target);
        if ( !compiled.loads )
        {
            anyError = true;
            result.diagnostics.push_back(CogLoweringDiagnostic{
                assets::CogDiagnosticSeverity::error,
                "sourceScriptCompileFailed",
                static_cast<std::int32_t>(cogIndex),
                cog.name,
                {},
                0,
                "Cannot lower split bindings for '" + cog.name + "': source script fails retail compilation.",
            });
            continue;
        }

        // Map parameterIndex -> compiled public symbol metadata
        std::vector<const assets::CogCompiledSymbol*> publicSymbols{};
        for ( const assets::CogCompiledSymbol& sym : compiled.symbols )
        {
            if ( sym.local || sym.kind == "message" || sym.kind == "implicit" || sym.kind == "string" )
            {
                continue;
            }
            publicSymbols.push_back(&sym);
        }

        bool symbolMapOk = true;
        for ( PendingExpansion& exp : splitBindings )
        {
            if ( exp.parameterIndex >= publicSymbols.size() )
            {
                anyError = true;
                symbolMapOk = false;
                result.diagnostics.push_back(CogLoweringDiagnostic{
                    assets::CogDiagnosticSeverity::error,
                    "parameterSchemaMismatch",
                    static_cast<std::int32_t>(cogIndex),
                    cog.name,
                    {},
                    0,
                    "Placed COG parameter index " + std::to_string(exp.parameterIndex)
                        + " exceeds public symbols in '" + cog.name + "'.",
                });
                continue;
            }
            const assets::CogCompiledSymbol& sym = *publicSymbols[exp.parameterIndex];
            exp.symbolName = sym.name;
            exp.lowerSymbolName = sed::text::lowerAscii(sym.name);
            exp.linkId = sym.linkId;
            exp.noLink = sym.noLink;
            exp.mask = sym.mask;
        }
        if ( !symbolMapOk )
        {
            continue;
        }

        // Separate explicit RouterProxy requests from FanOut/Auto expansions
        std::vector<PendingExpansion> fanOutList{};
        std::vector<PendingExpansion> routerList{};
        for ( PendingExpansion& exp : splitBindings )
        {
            if ( exp.policy == CogSplitPolicy::RouterProxy )
            {
                routerList.push_back(std::move(exp));
            }
            else
            {
                fanOutList.push_back(std::move(exp));
            }
        }

        const SectionSpans spans = findCogSections(*source);
        if ( !fanOutList.empty() && !spans.valid )
        {
            anyError = true;
            result.diagnostics.push_back(CogLoweringDiagnostic{
                assets::CogDiagnosticSeverity::error,
                "unstructuredCogSections",
                static_cast<std::int32_t>(cogIndex),
                cog.name,
                {},
                0,
                "Cannot locate canonical symbols/code sections in '" + cog.name + "'.",
            });
            continue;
        }

        if ( !fanOutList.empty() )
        {
            // Check retail symbol/link limits before rewriting
            std::size_t addedSymbols = 0;
            std::size_t addedLinks = 0;
            for ( const PendingExpansion& exp : fanOutList )
            {
                const std::size_t extra = exp.targetIndices.size() - 1;
                addedSymbols += extra;
                if ( !exp.noLink )
                {
                    addedLinks += extra;
                }
            }
            const std::size_t helperOverhead = 4 + fanOutList.size();
            if ( compiled.limits.symbols + addedSymbols + helperOverhead > compiled.limits.symbolLimit
                || compiled.limits.links + addedLinks > compiled.limits.linkLimit )
            {
                anyError = true;
                result.diagnostics.push_back(CogLoweringDiagnostic{
                    assets::CogDiagnosticSeverity::error,
                    "retailSymbolLimitExceeded",
                    static_cast<std::int32_t>(cogIndex),
                    cog.name,
                    fanOutList.front().symbolName,
                    0,
                    "Expanding split fragments would exceed retail COG symbol ("
                        + std::to_string(compiled.limits.symbolLimit) + ") or link ("
                        + std::to_string(compiled.limits.linkLimit) + ") limits.",
                });
                continue;
            }

            const std::string_view codeSlice =
                std::string_view(*source).substr(spans.codeStart, spans.codeEnd - spans.codeStart);
            const AnalysisOutcome analysis = analyzeAndPlanCodeRewrites(
                codeSlice, spans.codeStartLine, static_cast<std::int32_t>(cogIndex), cog.name, fanOutList, compiled);

            if ( !analysis.canFanOut )
            {
                // If Auto policy and router fallback allowed and only one event-listening binding failed, fall back only if explicitly event-only
                anyError = true;
                for ( const CogLoweringDiagnostic& err : analysis.errors )
                {
                    result.diagnostics.push_back(err);
                }
                continue;
            }

            const std::string_view symbolsSlice =
                std::string_view(*source).substr(spans.symbolsStart, spans.symbolsEnd - spans.symbolsStart);
            const std::string rewrittenSymbols = rewriteSymbolsSection(
                symbolsSlice, fanOutList, analysis.needsLoopIndex, analysis.needsSectorEnterExitGuard);
            const std::string rewrittenCode = applyTextEdits(codeSlice, analysis.codeEdits);

            std::string generatedSource{};
            generatedSource.reserve(source->size() + rewrittenSymbols.size() + rewrittenCode.size());
            generatedSource.append(std::string_view(*source).substr(0, spans.symbolsStart));
            generatedSource.append(rewrittenSymbols);
            generatedSource.append(std::string_view(*source).substr(spans.symbolsEnd, spans.codeStart - spans.symbolsEnd));
            generatedSource.append(rewrittenCode);
            generatedSource.append(std::string_view(*source).substr(spans.codeEnd));

            const std::string sha = sed::update::sha256Hex(generatedSource);
            const std::string generatedName = makeGeneratedFileName(options.generatedPrefix, sha);

            // Mandatory retail compile gate on generated script
            const assets::CogCompileResult checkCompile =
                assets::compileCog(generatedName, generatedSource, options.target);
            if ( !checkCompile.loads || checkCompile.count(assets::CogDiagnosticSeverity::error) > 0 )
            {
                anyError = true;
                result.diagnostics.push_back(CogLoweringDiagnostic{
                    assets::CogDiagnosticSeverity::error,
                    "generatedScriptFailedCompile",
                    static_cast<std::int32_t>(cogIndex),
                    generatedName,
                    fanOutList.front().symbolName,
                    0,
                    "Generated fan-out script failed retail compiler verification.",
                });
                continue;
            }

            // Rebuild Cog::values replacing each expanded parameter slot with k contiguous values
            std::unordered_map<std::size_t, const PendingExpansion*> expByParam{};
            for ( const PendingExpansion& exp : fanOutList )
            {
                expByParam.emplace(exp.parameterIndex, &exp);
            }

            std::vector<CogValue> newValues{};
            newValues.reserve(cog.values.size() + addedSymbols);
            for ( std::size_t p = 0; p < cog.values.size(); ++p )
            {
                const auto it = expByParam.find(p);
                if ( it == expByParam.end() )
                {
                    newValues.push_back(cog.values[p]);
                    continue;
                }
                const PendingExpansion& exp = *it->second;
                const CogValue& tmpl = cog.values[p];
                for ( std::size_t k = 0; k < exp.targetIndices.size(); ++k )
                {
                    CogValue v = tmpl;
                    v.name = exp.symbolName + "_" + std::to_string(k);
                    v.intValue = exp.targetIndices[k];
                    v.stringValue.clear();
                    newValues.push_back(std::move(v));
                }
            }

            const std::string originalName = cog.name;
            cog.name = generatedName;
            cog.values = std::move(newValues);
            result.bindingsExpanded += fanOutList.size();
            result.generatedScripts.push_back(GeneratedCogScript{
                generatedName,
                std::move(generatedSource),
                sha,
                static_cast<std::int32_t>(cogIndex),
                originalName,
                "fanOut",
            });
        }

        // Handle explicit RouterProxy bindings
        if ( !routerList.empty() )
        {
            std::vector<std::string> subscribedHandlers{};
            for ( const assets::CogCompiledHandler& h : compiled.handlers )
            {
                const std::string low = sed::text::lowerAscii(h.message);
                if ( h.address >= 0 && routableEvents().contains(low) )
                {
                    if ( std::find(subscribedHandlers.begin(), subscribedHandlers.end(), low)
                        == subscribedHandlers.end() )
                    {
                        subscribedHandlers.push_back(low);
                    }
                }
            }
            if ( subscribedHandlers.empty() )
            {
                anyError = true;
                result.diagnostics.push_back(CogLoweringDiagnostic{
                    assets::CogDiagnosticSeverity::error,
                    "routerNoRoutableEvents",
                    static_cast<std::int32_t>(cogIndex),
                    cog.name,
                    routerList.front().symbolName,
                    0,
                    "RouterProxy policy requires at least one routable event handler (activated/crossed/touched/damaged/entered/exited/sighted).",
                });
                continue;
            }

            for ( const PendingExpansion& exp : routerList )
            {
                if ( exp.targetIndices.size() - 1 > compiled.limits.linkLimit )
                {
                    anyError = true;
                    result.diagnostics.push_back(CogLoweringDiagnostic{
                        assets::CogDiagnosticSeverity::error,
                        "routerLinkLimitExceeded",
                        static_cast<std::int32_t>(cogIndex),
                        cog.name,
                        exp.symbolName,
                        0,
                        "RouterProxy fragment count exceeds retail link limit.",
                    });
                    continue;
                }
                const std::string proxySrc = buildRouterProxyScript(exp, subscribedHandlers);
                const std::string sha = sed::update::sha256Hex(proxySrc);
                const std::string proxyName = makeGeneratedFileName("red_rt_", sha);
                const assets::CogCompileResult checkProxy =
                    assets::compileCog(proxyName, proxySrc, options.target);
                if ( !checkProxy.loads || checkProxy.count(assets::CogDiagnosticSeverity::error) > 0 )
                {
                    anyError = true;
                    result.diagnostics.push_back(CogLoweringDiagnostic{
                        assets::CogDiagnosticSeverity::error,
                        "routerScriptFailedCompile",
                        static_cast<std::int32_t>(cogIndex),
                        proxyName,
                        exp.symbolName,
                        0,
                        "Generated router proxy script failed retail compiler verification.",
                    });
                    continue;
                }

                Cog proxyCog{};
                proxyCog.id = result.loweredLevel.newId();
                proxyCog.num = static_cast<std::int32_t>(
                    result.loweredLevel.cogs.size() + appendedRouterCogs.size());
                proxyCog.name = proxyName;

                CogValue targetVal{};
                targetVal.name = "target";
                targetVal.cogType = CogType::cog;
                targetVal.type = ValueType::ptr;
                targetVal.intValue = static_cast<std::int32_t>(cogIndex);
                proxyCog.values.push_back(std::move(targetVal));

                for ( std::size_t i = 1; i < exp.targetIndices.size(); ++i )
                {
                    CogValue fragVal{};
                    fragVal.name = "frag_" + std::to_string(i - 1);
                    fragVal.cogType = exp.targetType;
                    fragVal.type = ValueType::ptr;
                    fragVal.intValue = exp.targetIndices[i];
                    proxyCog.values.push_back(std::move(fragVal));
                }

                appendedRouterCogs.push_back(std::move(proxyCog));
                ++result.bindingsRouted;
                result.generatedScripts.push_back(GeneratedCogScript{
                    proxyName,
                    proxySrc,
                    sha,
                    static_cast<std::int32_t>(cogIndex),
                    cog.name,
                    "routerProxy",
                });
            }
        }
    }

    for ( Cog& routerCog : appendedRouterCogs )
    {
        routerCog.num = static_cast<std::int32_t>(result.loweredLevel.cogs.size());
        result.loweredLevel.cogs.push_back(std::move(routerCog));
    }

    result.ok = !anyError;
    return result;
}

} // namespace sed::level
