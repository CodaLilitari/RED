#include "sed/assets/thing_resize_variant.hpp"

#include "sed/assets/3do.hpp"
#include "sed/assets/cog_compiler.hpp"
#include "sed/assets/key.hpp"
#include "sed/assets/native_model_document.hpp"
#include "sed/assets/pup.hpp"
#include "sed/assets/snd.hpp"
#include "sed/assets/wav.hpp"
#include "sed/float_chars.hpp"
#include "sed/level/thing.hpp"
#include "sed/text.hpp"
#include "sed/values.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstring>
#include <fstream>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>

namespace sed::assets
{
namespace
{

constexpr double kMinResizeScale = 0.1;
constexpr double kMaxResizeScale = 16.0;
constexpr double kMinPlaybackScale = 0.25;
constexpr double kMaxPlaybackScale = 4.0;
constexpr double kMaxExplosionCap = 4.0;
constexpr std::int64_t kMinSampleRateHz = 1000;
constexpr std::int64_t kMaxSampleRateHz = 384000;
constexpr std::size_t kMaxEngineFilenameLen = 31;

std::string lowerAscii(std::string_view s)
{
    return sed::text::lowerAscii(s);
}

bool iequals(std::string_view a, std::string_view b) noexcept
{
    return sed::text::iequalsAscii(a, b);
}

std::string formatDoubleCompact(const double value)
{
    std::ostringstream oss;
    oss.precision(6);
    oss << std::defaultfloat << value;
    return oss.str();
}

std::string buildScaleTag(const double scale, const std::string_view customSuffix)
{
    if ( !customSuffix.empty() )
    {
        std::string out;
        for ( const unsigned char ch : customSuffix )
        {
            if ( std::isalnum(ch) || ch == '_' || ch == '-' )
            {
                out.push_back(static_cast<char>(std::tolower(ch)));
            }
            else if ( ch == '.' )
            {
                out.push_back('_');
            }
        }
        if ( !out.empty() )
        {
            return out;
        }
    }

    std::ostringstream oss;
    oss.precision(4);
    oss << std::fixed << scale;
    std::string s = oss.str();
    while ( s.size() > 1 && s.back() == '0' )
    {
        s.pop_back();
    }
    if ( !s.empty() && s.back() == '.' )
    {
        s.pop_back();
    }
    for ( char& ch : s )
    {
        if ( ch == '.' )
        {
            ch = '_';
        }
    }
    s += 'x';
    return s;
}

const ThingTemplate* findAnyTemplate(
    const Level& level,
    const Templates& templates,
    const std::string_view name) noexcept
{
    for ( const auto& tpl : level.templates )
    {
        if ( iequals(tpl.name, name) )
        {
            return &tpl;
        }
    }
    return templates.find(name);
}

std::optional<std::vector<const ThingTemplate*>> resolveChain(
    const Level& level,
    const Templates& templates,
    const std::string_view leafName)
{
    if ( leafName.empty() || iequals(leafName, "none") )
    {
        return std::nullopt;
    }
    std::vector<const ThingTemplate*> chain;
    std::string current(leafName);
    for ( int depth = 0; depth < 32; ++depth )
    {
        const ThingTemplate* tpl = findAnyTemplate(level, templates, current);
        if ( !tpl )
        {
            return std::nullopt;
        }
        for ( const ThingTemplate* seen : chain )
        {
            if ( seen == tpl || iequals(seen->name, tpl->name) )
            {
                return std::nullopt;
            }
        }
        chain.push_back(tpl);
        if ( tpl->parent.empty() || iequals(tpl->parent, "none") )
        {
            return chain;
        }
        current = tpl->parent;
    }
    return std::nullopt;
}

const TplValue* findFieldInChain(
    const std::span<const ThingTemplate* const> chain,
    const std::string_view field) noexcept
{
    for ( const ThingTemplate* tpl : chain )
    {
        for ( const auto& val : tpl->values )
        {
            if ( iequals(val.name, field) )
            {
                return &val;
            }
        }
    }
    return nullptr;
}

std::optional<double> parseScalarField(const TplValue* val) noexcept
{
    if ( !val )
    {
        return std::nullopt;
    }
    if ( val->type == ValueType::floating )
    {
        return val->floatValue;
    }
    if ( val->type == ValueType::integer )
    {
        return static_cast<double>(val->intValue);
    }
    const std::string text = val->stringValue.empty() ? val->asString() : val->stringValue;
    char* end = nullptr;
    const double parsed = std::strtod(text.c_str(), &end);
    if ( end != text.c_str() && std::isfinite(parsed) )
    {
        return parsed;
    }
    return std::nullopt;
}

std::optional<std::array<double, 3>> parseTuple3Field(const TplValue* val)
{
    if ( !val )
    {
        return std::nullopt;
    }
    std::string text = val->stringValue.empty() ? val->asString() : val->stringValue;
    for ( char& ch : text )
    {
        if ( ch == '(' || ch == ')' || ch == '/' || ch == ',' )
        {
            ch = ' ';
        }
    }
    std::istringstream in(text);
    std::array<double, 3> out{};
    if ( !(in >> out[0] >> out[1] >> out[2]) )
    {
        return std::nullopt;
    }
    if ( !std::isfinite(out[0]) || !std::isfinite(out[1]) || !std::isfinite(out[2]) )
    {
        return std::nullopt;
    }
    return out;
}

std::string stringFieldValue(const TplValue* val)
{
    if ( !val )
    {
        return {};
    }
    return sed::text::trim(val->stringValue.empty() ? val->asString() : val->stringValue);
}

void setOrReplaceTplValue(ThingTemplate& tpl, TplValue replacement)
{
    for ( auto& v : tpl.values )
    {
        if ( iequals(v.name, replacement.name) )
        {
            v = std::move(replacement);
            return;
        }
    }
    tpl.values.push_back(std::move(replacement));
}

struct NamingContext
{
    const Level& level;
    const Templates& templates;
    const ResourceLocator& resources;
    std::string scaleTag;
    std::unordered_set<std::string> reservedTemplates;
    std::unordered_set<std::string> reservedFiles;

    bool templateExists(const std::string_view name) const
    {
        const std::string low = lowerAscii(name);
        if ( reservedTemplates.contains(low) )
        {
            return true;
        }
        return findAnyTemplate(level, templates, name) != nullptr;
    }

    bool fileExists(const std::string_view folder, const std::string_view fileName) const
    {
        const std::string low = lowerAscii(fileName);
        if ( reservedFiles.contains(low) )
        {
            return true;
        }
        bool exceeded = false;
        if ( resources.tryReadBinary(fileName, 1, exceeded).has_value() || exceeded )
        {
            return true;
        }
        if ( !folder.empty() )
        {
            const std::string rel = std::string(folder) + "/" + std::string(fileName);
            if ( resources.tryReadBinary(rel, 1, exceeded).has_value() || exceeded )
            {
                return true;
            }
        }
        return false;
    }

    std::string makeUniqueTemplateName(const std::string_view baseName)
    {
        bool leadingPlus = !baseName.empty() && baseName.front() == '+';
        std::string stem(leadingPlus ? baseName.substr(1) : baseName);
        stem = lowerAscii(stem);

        for ( int attempt = 1; attempt < 10000; ++attempt )
        {
            const std::string suffix = attempt == 1
                ? ("_" + scaleTag)
                : ("_" + scaleTag + "_" + std::to_string(attempt));
            const std::size_t maxStem = kMaxEngineFilenameLen - (leadingPlus ? 1u : 0u)
                - std::min(suffix.size(), kMaxEngineFilenameLen - 2u);
            std::string candidate = (leadingPlus ? "+" : "") + stem.substr(0, maxStem) + suffix;
            if ( !templateExists(candidate) )
            {
                reservedTemplates.insert(lowerAscii(candidate));
                return candidate;
            }
        }
        return std::string(baseName) + "_" + scaleTag;
    }

    std::string makeUniqueAssetFileName(const std::string_view folder, const std::string_view sourceFile)
    {
        const std::filesystem::path p(lowerAscii(sourceFile));
        const std::string stem = p.stem().string();
        const std::string ext = p.extension().string();

        for ( int attempt = 1; attempt < 10000; ++attempt )
        {
            const std::string suffix = attempt == 1
                ? ("_" + scaleTag)
                : ("_" + scaleTag + "_" + std::to_string(attempt));
            const std::size_t overhead = suffix.size() + ext.size();
            const std::size_t maxStem = overhead < kMaxEngineFilenameLen
                ? (kMaxEngineFilenameLen - overhead)
                : 1u;
            const std::string candidate = stem.substr(0, maxStem) + suffix + ext;
            if ( !fileExists(folder, candidate) )
            {
                reservedFiles.insert(lowerAscii(candidate));
                return candidate;
            }
        }
        return stem + "_" + scaleTag + ext;
    }
};

std::string serializeMultiGeosetModel3do(std::span<const Model3do> geosets)
{
    if ( geosets.empty() )
    {
        throw std::runtime_error("Cannot serialize empty 3DO geoset list.");
    }
    if ( geosets.size() == 1 )
    {
        Model3do single = geosets[0];
        single.geosetCount = 1;
        return saveTo3DO(single);
    }

    Model3do base = geosets[0];
    base.geosetCount = 1;
    const std::string baseText = saveTo3DO(base);

    const std::string geosetHeader = "GEOSETS 1\nGEOSET 0\n";
    const std::string hierarchyAnchor = "\nSECTION: HIERARCHYDEF";
    const std::size_t gsPos = baseText.find(geosetHeader);
    const std::size_t hierPos = baseText.find(hierarchyAnchor);
    if ( gsPos == std::string::npos || hierPos == std::string::npos || hierPos < gsPos + geosetHeader.size() )
    {
        throw std::runtime_error("Unexpected 3DO serialization layout while assembling LOD geosets.");
    }

    std::string out = baseText.substr(0, gsPos);
    out += "GEOSETS " + std::to_string(geosets.size()) + "\n";
    out += "GEOSET 0\n";
    out += baseText.substr(gsPos + geosetHeader.size(), hierPos - (gsPos + geosetHeader.size()));

    for ( std::size_t i = 1; i < geosets.size(); ++i )
    {
        Model3do lod = geosets[i];
        lod.geosetCount = 1;
        lod.nodes.clear(); // HIERARCHYDEF is emitted once at the end from geoset 0.
        const std::string lodText = saveTo3DO(lod);
        const std::size_t lodGsPos = lodText.find(geosetHeader);
        const std::size_t lodHierPos = lodText.find(hierarchyAnchor);
        if ( lodGsPos == std::string::npos || lodHierPos == std::string::npos
            || lodHierPos < lodGsPos + geosetHeader.size() )
        {
            throw std::runtime_error("Unexpected 3DO LOD serialization layout.");
        }
        out += "GEOSET " + std::to_string(i) + "\n";
        out += lodText.substr(lodGsPos + geosetHeader.size(), lodHierPos - (lodGsPos + geosetHeader.size()));
    }

    out += baseText.substr(hierPos);
    return out;
}

std::uint16_t readLe16(std::span<const std::byte> b, const std::size_t off) noexcept
{
    return static_cast<std::uint16_t>(std::to_integer<std::uint8_t>(b[off]))
        | static_cast<std::uint16_t>(std::to_integer<std::uint8_t>(b[off + 1u]) << 8u);
}

std::uint32_t readLe32(std::span<const std::byte> b, const std::size_t off) noexcept
{
    return static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(b[off]))
        | (static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(b[off + 1u])) << 8u)
        | (static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(b[off + 2u])) << 16u)
        | (static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(b[off + 3u])) << 24u);
}

void writeLe32(std::vector<std::byte>& b, const std::size_t off, const std::uint32_t val) noexcept
{
    b[off]      = static_cast<std::byte>(val & 0xFFu);
    b[off + 1u] = static_cast<std::byte>((val >> 8u) & 0xFFu);
    b[off + 2u] = static_cast<std::byte>((val >> 16u) & 0xFFu);
    b[off + 3u] = static_cast<std::byte>((val >> 24u) & 0xFFu);
}

struct WavRewriteResult
{
    bool ok{ false };
    std::string errorCode{};
    std::string error{};
    std::vector<std::byte> bytes{};
};

WavRewriteResult rewritePcmWavSampleRate(
    std::span<const std::byte> source,
    const double clampedPlaybackScale,
    const std::string_view wavName)
{
    WavRewriteResult res{};
    if ( !decodePcmWave(source).has_value() || source.size() < 44u )
    {
        res.errorCode = "invalidPcmWav";
        res.error = "WAV '" + std::string(wavName) + "' is not a valid uncompressed PCM/float RIFF WAVE file.";
        return res;
    }

    std::size_t offset = 12u;
    std::optional<std::size_t> fmtPayloadOffset{};
    std::size_t fmtSize = 0;
    while ( offset + 8u <= source.size() )
    {
        const char id0 = static_cast<char>(std::to_integer<std::uint8_t>(source[offset]));
        const char id1 = static_cast<char>(std::to_integer<std::uint8_t>(source[offset + 1u]));
        const char id2 = static_cast<char>(std::to_integer<std::uint8_t>(source[offset + 2u]));
        const char id3 = static_cast<char>(std::to_integer<std::uint8_t>(source[offset + 3u]));
        const std::uint32_t chunkSize = readLe32(source, offset + 4u);
        const std::size_t payload = offset + 8u;
        if ( chunkSize > source.size() - payload )
        {
            break;
        }
        if ( id0 == 'f' && id1 == 'm' && id2 == 't' && id3 == ' ' && chunkSize >= 16u )
        {
            fmtPayloadOffset = payload;
            fmtSize = chunkSize;
            break;
        }
        const std::size_t step = static_cast<std::size_t>(chunkSize) + (chunkSize & 1u);
        if ( step > source.size() - payload )
        {
            break;
        }
        offset = payload + step;
    }

    if ( !fmtPayloadOffset.has_value() || fmtSize < 16u )
    {
        res.errorCode = "invalidPcmWav";
        res.error = "WAV '" + std::string(wavName) + "' is missing a valid fmt chunk.";
        return res;
    }

    const std::uint32_t origRate = readLe32(source, *fmtPayloadOffset + 4u);
    const std::uint16_t blockAlign = readLe16(source, *fmtPayloadOffset + 12u);
    const std::int64_t newRate = std::llround(static_cast<double>(origRate) / clampedPlaybackScale);
    if ( newRate < kMinSampleRateHz || newRate > kMaxSampleRateHz )
    {
        res.errorCode = "wavSampleRateOutOfRange";
        res.error = "Scaled sample rate " + std::to_string(newRate) + " Hz for WAV '" + std::string(wavName)
            + "' falls outside the supported [1000, 384000] Hz range.";
        return res;
    }

    res.bytes.assign(source.begin(), source.end());
    const auto rate32 = static_cast<std::uint32_t>(newRate);
    const std::uint32_t byteRate = rate32 * static_cast<std::uint32_t>(blockAlign);
    writeLe32(res.bytes, *fmtPayloadOffset + 4u, rate32);
    writeLe32(res.bytes, *fmtPayloadOffset + 8u, byteRate);
    res.ok = true;
    return res;
}

std::vector<std::byte> toBytes(const std::string_view text)
{
    const auto span = std::as_bytes(std::span<const char>(text.data(), text.size()));
    return std::vector<std::byte>(span.begin(), span.end());
}

std::string scaleAiText(const std::string_view source, const double scale)
{
    static const std::unordered_set<std::string> kDistanceHeaderKeys{
        "maxstep", "sightdist", "heardist", "wakeupdist",
        "engagedist", "meleedist", "mindist", "maxdist", "firemin", "firemax"
    };

    // Map lowercase instinct name -> 0-based numeric argument indices (after the instinct keyword) that represent distances.
    static const std::unordered_map<std::string, std::vector<std::size_t>> kInstinctDistanceArgSlots{
        { "lookfortarget", { 2 } },
        { "listen", { 0 } },
        { "primaryfire", { 4, 5 } },
        { "secondaryfire", { 4, 5 } },
        { "lobfire", { 4, 5 } },
        { "follow", { 0 } },
        { "retreat", { 1 } },
        { "circlestrafe", { 2 } },
        { "jump", { 1 } },
        { "charge", { 0 } },
    };

    std::istringstream in{ std::string(source) };
    std::ostringstream out;
    std::string rawLine;
    bool firstLine = true;
    while ( std::getline(in, rawLine) )
    {
        if ( !firstLine )
        {
            out << '\n';
        }
        firstLine = false;

        if ( !rawLine.empty() && rawLine.back() == '\r' )
        {
            rawLine.pop_back();
        }

        std::string commentPart;
        std::string codePart = rawLine;
        if ( const std::size_t hashPos = rawLine.find('#'); hashPos != std::string::npos )
        {
            codePart = rawLine.substr(0, hashPos);
            commentPart = rawLine.substr(hashPos);
        }

        const std::string trimmed = sed::text::trim(codePart);
        if ( trimmed.empty() )
        {
            out << rawLine;
            continue;
        }

        // Tokenize by whitespace/commas while rewriting key=value or instinct args.
        if ( codePart.find('=') != std::string::npos )
        {
            // Header / attribute line (comma or whitespace separated key=value pairs)
            std::string rebuilt;
            std::size_t pos = 0;
            while ( pos < codePart.size() )
            {
                if ( std::isspace(static_cast<unsigned char>(codePart[pos])) || codePart[pos] == ',' )
                {
                    rebuilt.push_back(codePart[pos]);
                    ++pos;
                    continue;
                }
                const std::size_t start = pos;
                while ( pos < codePart.size()
                    && !std::isspace(static_cast<unsigned char>(codePart[pos]))
                    && codePart[pos] != ',' )
                {
                    ++pos;
                }
                const std::string token = codePart.substr(start, pos - start);
                const std::size_t eq = token.find('=');
                if ( eq != std::string::npos )
                {
                    const std::string key = lowerAscii(token.substr(0, eq));
                    const std::string valStr = token.substr(eq + 1u);
                    if ( kDistanceHeaderKeys.contains(key) )
                    {
                        char* end = nullptr;
                        const double v = std::strtod(valStr.c_str(), &end);
                        if ( end != valStr.c_str() && *end == '\0' && std::isfinite(v) )
                        {
                            rebuilt += token.substr(0, eq + 1u) + formatDoubleCompact(v * scale);
                            continue;
                        }
                    }
                }
                rebuilt += token;
            }
            out << rebuilt << commentPart;
        }
        else
        {
            const auto words = sed::text::splitWords(trimmed);
            if ( words.empty() )
            {
                out << rawLine;
                continue;
            }
            const std::string instinct = lowerAscii(words[0]);
            const auto it = kInstinctDistanceArgSlots.find(instinct);
            if ( it == kInstinctDistanceArgSlots.end() )
            {
                out << rawLine;
                continue;
            }
            std::ostringstream lineOut;
            lineOut << words[0];
            for ( std::size_t i = 1; i < words.size(); ++i )
            {
                std::string tok(words[i]);
                bool trailingComma = false;
                if ( !tok.empty() && tok.back() == ',' )
                {
                    trailingComma = true;
                    tok.pop_back();
                }
                const std::size_t argIdx = i - 1u;
                if ( std::find(it->second.begin(), it->second.end(), argIdx) != it->second.end() )
                {
                    char* end = nullptr;
                    const double v = std::strtod(tok.c_str(), &end);
                    if ( end != tok.c_str() && *end == '\0' && std::isfinite(v) && v > 0.0 )
                    {
                        tok = formatDoubleCompact(v * scale);
                    }
                }
                lineOut << ' ' << tok;
                if ( trailingComma )
                {
                    lineOut << ',';
                }
            }
            if ( !commentPart.empty() )
            {
                lineOut << ' ' << commentPart;
            }
            out << lineOut.str();
        }
    }
    if ( !source.empty() && source.back() == '\n' )
    {
        out << '\n';
    }
    return out.str();
}

struct FamilyScaleBuilder
{
    const Level& level;
    const Templates& templates;
    const ResourceLocator& resources;
    const ThingResizeOptions& options;
    NamingContext& naming;

    double scale{ 1.0 };
    double clampedPlayback{ 1.0 };
    double explosionCap{ 1.0 };

    std::unordered_map<std::string, std::string> scaled3doMap{};
    std::unordered_map<std::string, std::string> scaledKeyMap{};
    std::unordered_map<std::string, std::string> scaledPupMap{};
    std::unordered_map<std::string, std::string> scaledWavMap{};
    std::unordered_map<std::string, std::string> scaledSndMap{};
    std::unordered_map<std::string, std::string> scaledAiMap{};
    std::unordered_map<std::string, std::string> scaledCogMap{};
    std::unordered_map<std::string, std::string> scaledExplosionMap{};
    std::unordered_map<std::string, std::string> scaledProjectileMap{};
    std::unordered_map<std::string, std::string> scaledDropMap{};

    std::vector<ThingTemplate> derivedTemplates{};
    std::vector<StagedResizeFile> stagedFiles{};
    std::vector<std::string> warnings{};
    std::string errorCode{};
    std::string error{};

    bool failed() const noexcept { return !errorCode.empty(); }

    void fail(std::string code, std::string msg)
    {
        if ( errorCode.empty() )
        {
            errorCode = std::move(code);
            error = std::move(msg);
        }
    }

    void stageFile(std::string_view folder, std::string assetName, std::vector<std::byte> bytes)
    {
        StagedResizeFile f{};
        f.assetName = std::move(assetName);
        f.relativePath = std::filesystem::path(folder) / f.assetName;
        f.bytes = std::move(bytes);
        stagedFiles.push_back(std::move(f));
    }

    std::optional<std::string> scaleModel3do(const std::string_view modelName, const double factor)
    {
        if ( modelName.empty() || iequals(modelName, "none") )
        {
            return std::nullopt;
        }
        const std::string key = lowerAscii(modelName) + "@" + formatDoubleCompact(factor);
        if ( const auto it = scaled3doMap.find(key); it != scaled3doMap.end() )
        {
            return it->second;
        }

        const auto text = resources.tryReadText(modelName);
        if ( !text.has_value() )
        {
            warnings.push_back("Model '" + std::string(modelName) + "' was not found in ResourceLocator; keeping original reference.");
            return std::nullopt;
        }

        std::vector<Model3do> geosets;
        try
        {
            geosets = readModelGeosets(*text);
        }
        catch ( const std::exception& ex )
        {
            fail("invalid3do", "Failed to read 3DO '" + std::string(modelName) + "': " + ex.what());
            return std::nullopt;
        }

        const bool collapse = options.collapseToLod0 || (options.collapseToLod0WhenEnlarged && factor > 1.0);
        if ( collapse && geosets.size() > 1 )
        {
            geosets.resize(1);
        }

        for ( auto& g : geosets )
        {
            g.radius *= factor;
            if ( g.authoredModelRadius.has_value() )
            {
                *g.authoredModelRadius *= factor;
                g.radius = *g.authoredModelRadius;
            }
            g.insertOffset = g.insertOffset * factor;
            g.geosetCount = geosets.size();
            for ( auto& mesh : g.meshes )
            {
                mesh.radius *= factor;
                mesh.authoredRadius *= factor;
                for ( auto& v : mesh.vertices )
                {
                    v.x *= factor;
                    v.y *= factor;
                    v.z *= factor;
                }
            }
            for ( auto& node : g.nodes )
            {
                node.position = node.position * factor;
                node.pivot = node.pivot * factor;
            }
        }

        std::string serialized;
        try
        {
            serialized = serializeMultiGeosetModel3do(geosets);
        }
        catch ( const std::exception& ex )
        {
            fail("serialize3doFailed", "Failed to serialize scaled 3DO '" + std::string(modelName) + "': " + ex.what());
            return std::nullopt;
        }

        const std::string newName = naming.makeUniqueAssetFileName("3do", modelName);
        stageFile("3do", newName, toBytes(serialized));
        scaled3doMap.emplace(key, newName);
        return newName;
    }

    std::optional<std::string> scaleKeyFile(const std::string_view keyName)
    {
        const std::string norm = lowerAscii(keyName);
        if ( const auto it = scaledKeyMap.find(norm); it != scaledKeyMap.end() )
        {
            return it->second;
        }

        const auto text = resources.tryReadText(keyName);
        if ( !text.has_value() )
        {
            warnings.push_back("KEY '" + std::string(keyName) + "' was not found in ResourceLocator; keeping original reference.");
            return std::nullopt;
        }

        KeyFile key{};
        try
        {
            std::istringstream in(*text);
            key = loadFromKEY(in);
        }
        catch ( const std::exception& ex )
        {
            fail("invalidKey", "Failed to read KEY '" + std::string(keyName) + "': " + ex.what());
            return std::nullopt;
        }

        if ( key.fps > 0.0 )
        {
            key.fps /= clampedPlayback;
        }
        for ( auto& node : key.nodes )
        {
            for ( auto& entry : node.entries )
            {
                entry.position = entry.position * scale;
                entry.dPosition = entry.dPosition * scale;
            }
        }

        std::string serialized;
        try
        {
            serialized = saveToKEYText(key);
        }
        catch ( const std::exception& ex )
        {
            fail("serializeKeyFailed", "Failed to serialize KEY '" + std::string(keyName) + "': " + ex.what());
            return std::nullopt;
        }

        const std::string newName = naming.makeUniqueAssetFileName("3do/key", keyName);
        stageFile("3do/key", newName, toBytes(serialized));
        scaledKeyMap.emplace(norm, newName);
        return newName;
    }

    std::optional<std::string> scalePupFile(const std::string_view pupName)
    {
        if ( !options.scaleAnimations || pupName.empty() || iequals(pupName, "none") )
        {
            return std::nullopt;
        }
        const std::string norm = lowerAscii(pupName);
        if ( const auto it = scaledPupMap.find(norm); it != scaledPupMap.end() )
        {
            return it->second;
        }

        const auto text = resources.tryReadText(pupName);
        if ( !text.has_value() )
        {
            warnings.push_back("PUP '" + std::string(pupName) + "' was not found in ResourceLocator; keeping original reference.");
            return std::nullopt;
        }

        std::istringstream in(*text);
        std::ostringstream out;
        std::string line;
        bool first = true;
        while ( std::getline(in, line) )
        {
            if ( !first )
            {
                out << '\n';
            }
            first = false;
            if ( !line.empty() && line.back() == '\r' )
            {
                line.pop_back();
            }

            std::string codePart = line;
            std::string commentPart;
            if ( const std::size_t hashPos = line.find('#'); hashPos != std::string::npos )
            {
                codePart = line.substr(0, hashPos);
                commentPart = line.substr(hashPos);
            }
            const auto words = sed::text::splitWords(codePart);
            if ( words.size() >= 2 && words[1].size() >= 4
                && iequals(words[1].substr(words[1].size() - 4u), ".key") )
            {
                const std::string origFirst(words[0]);
                const std::string origKey(words[1]);
                const auto mappedKey = scaleKeyFile(origKey);
                if ( failed() )
                {
                    return std::nullopt;
                }
                if ( mappedKey.has_value() )
                {
                    // Replace only the second token in codePart, keeping indentation and flags intact.
                    const std::size_t firstTok = codePart.find(origFirst);
                    const std::size_t secondTok = codePart.find(
                        origKey,
                        firstTok == std::string::npos ? 0u : firstTok + origFirst.size());
                    if ( secondTok != std::string::npos )
                    {
                        codePart.replace(secondTok, origKey.size(), *mappedKey);
                    }
                }
                out << codePart << commentPart;
            }
            else
            {
                out << line;
            }
        }
        if ( !text->empty() && text->back() == '\n' )
        {
            out << '\n';
        }

        const std::string newName = naming.makeUniqueAssetFileName("misc/pup", pupName);
        stageFile("misc/pup", newName, toBytes(out.str()));
        scaledPupMap.emplace(norm, newName);
        return newName;
    }

    std::optional<std::string> scaleWavFile(const std::string_view wavName)
    {
        if ( wavName.empty() || iequals(wavName, "none") )
        {
            return std::nullopt;
        }
        const std::string norm = lowerAscii(wavName);
        if ( const auto it = scaledWavMap.find(norm); it != scaledWavMap.end() )
        {
            return it->second;
        }

        const auto bytes = resources.tryReadBinary(wavName);
        if ( !bytes.has_value() )
        {
            warnings.push_back("WAV '" + std::string(wavName) + "' was not found in ResourceLocator; keeping original reference.");
            return std::nullopt;
        }

        WavRewriteResult rewritten = rewritePcmWavSampleRate(*bytes, clampedPlayback, wavName);
        if ( !rewritten.ok )
        {
            fail(rewritten.errorCode, rewritten.error);
            return std::nullopt;
        }

        const std::string newName = naming.makeUniqueAssetFileName("sound", wavName);
        stageFile("sound", newName, std::move(rewritten.bytes));
        scaledWavMap.emplace(norm, newName);
        return newName;
    }

    std::optional<std::string> scaleSoundClass(const std::string_view sndName, const double radiusScale)
    {
        if ( !options.scaleSoundAndAudio || sndName.empty() || iequals(sndName, "none") )
        {
            return std::nullopt;
        }
        const std::string key = lowerAscii(sndName) + "@" + formatDoubleCompact(radiusScale);
        if ( const auto it = scaledSndMap.find(key); it != scaledSndMap.end() )
        {
            return it->second;
        }

        const auto text = resources.tryReadText(sndName);
        if ( !text.has_value() )
        {
            warnings.push_back("SND '" + std::string(sndName) + "' was not found in ResourceLocator; keeping original reference.");
            return std::nullopt;
        }

        const SoundClassProfile profile =
            level.kind == ProjectType::IJIM ? SoundClassProfile::ijim : SoundClassProfile::classic;
        SoundClassFile snd{};
        try
        {
            std::istringstream in(*text);
            snd = loadFromSoundClass(in, profile);
        }
        catch ( const std::exception& ex )
        {
            fail("invalidSnd", "Failed to read SND '" + std::string(sndName) + "': " + ex.what());
            return std::nullopt;
        }

        for ( auto& entry : snd.entries )
        {
            entry.minRadius = static_cast<float>(static_cast<double>(entry.minRadius) * radiusScale);
            entry.maxRadius = static_cast<float>(static_cast<double>(entry.maxRadius) * radiusScale);
            if ( !entry.wav.empty() && !iequals(entry.wav, "none") )
            {
                const auto mappedWav = scaleWavFile(entry.wav);
                if ( failed() )
                {
                    return std::nullopt;
                }
                if ( mappedWav.has_value() )
                {
                    entry.wav = *mappedWav;
                }
            }
        }

        std::string serialized;
        try
        {
            serialized = saveToSoundClassText(snd, profile);
        }
        catch ( const std::exception& ex )
        {
            fail("serializeSndFailed", "Failed to serialize SND '" + std::string(sndName) + "': " + ex.what());
            return std::nullopt;
        }

        const std::string newName = naming.makeUniqueAssetFileName("misc/snd", sndName);
        stageFile("misc/snd", newName, toBytes(serialized));
        scaledSndMap.emplace(key, newName);
        return newName;
    }

    std::optional<std::string> scaleAiFile(const std::string_view aiName)
    {
        if ( !options.scaleAi || aiName.empty() || iequals(aiName, "none") )
        {
            return std::nullopt;
        }
        const std::string norm = lowerAscii(aiName);
        if ( const auto it = scaledAiMap.find(norm); it != scaledAiMap.end() )
        {
            return it->second;
        }

        const auto text = resources.tryReadText(aiName);
        if ( !text.has_value() )
        {
            warnings.push_back("AI '" + std::string(aiName) + "' was not found in ResourceLocator; keeping original reference.");
            return std::nullopt;
        }

        const std::string scaledText = scaleAiText(*text, scale);
        const std::string newName = naming.makeUniqueAssetFileName("misc/ai", aiName);
        stageFile("misc/ai", newName, toBytes(scaledText));
        scaledAiMap.emplace(norm, newName);
        return newName;
    }

    std::optional<std::string> scaleVisualChildTemplate(const std::string_view tplName, const int depth = 0)
    {
        if ( depth > 4 || tplName.empty() || iequals(tplName, "none") )
        {
            return std::nullopt;
        }
        const std::string norm = lowerAscii(tplName);
        if ( const auto it = scaledDropMap.find(norm); it != scaledDropMap.end() )
        {
            return it->second;
        }
        const auto chain = resolveChain(level, templates, tplName);
        if ( !chain.has_value() )
        {
            return std::nullopt;
        }

        ThingTemplate derived = *chain->front();
        derived.name = naming.makeUniqueTemplateName(tplName);
        scaledDropMap.emplace(norm, derived.name);

        for ( const std::string_view scalarName : { "size", "movesize", "elementsize", "range" } )
        {
            if ( const auto val = parseScalarField(findFieldInChain(*chain, scalarName)) )
            {
                if ( *val > 0.0 )
                {
                    setOrReplaceTplValue(derived, deserializeTplValue(scalarName, formatDoubleCompact(*val * scale)));
                }
            }
        }
        const std::string modelName = stringFieldValue(findFieldInChain(*chain, "model3d"));
        if ( !modelName.empty() )
        {
            if ( const auto newModel = scaleModel3do(modelName, scale) )
            {
                setOrReplaceTplValue(derived, deserializeTplValue("model3d", *newModel));
            }
            if ( failed() )
            {
                return std::nullopt;
            }
        }
        derivedTemplates.push_back(derived);
        return derived.name;
    }

    std::optional<std::string> scaleExplosionTemplate(const std::string_view expName, const int depth = 0)
    {
        if ( depth > 4 || expName.empty() || iequals(expName, "none") )
        {
            return std::nullopt;
        }
        const std::string norm = lowerAscii(expName);
        if ( const auto it = scaledExplosionMap.find(norm); it != scaledExplosionMap.end() )
        {
            return it->second;
        }
        const auto chain = resolveChain(level, templates, expName);
        if ( !chain.has_value() )
        {
            warnings.push_back("Explosion template '" + std::string(expName) + "' was not found; keeping original reference.");
            return std::nullopt;
        }

        ThingTemplate derived = *chain->front();
        derived.name = naming.makeUniqueTemplateName(expName);
        scaledExplosionMap.emplace(norm, derived.name);

        // Capped gameplay blast fields (min(scale, 4.0) cap).
        for ( const std::string_view cappedField : { "damage", "mindamage", "blastradius", "range", "force", "maxlight" } )
        {
            if ( const auto val = parseScalarField(findFieldInChain(*chain, cappedField)) )
            {
                if ( *val > 0.0 )
                {
                    setOrReplaceTplValue(derived, deserializeTplValue(cappedField, formatDoubleCompact(*val * explosionCap)));
                }
            }
        }

        // Visual size / debris / particle child fields scale linearly by s.
        for ( const std::string_view visualField : { "size", "movesize", "elementsize" } )
        {
            if ( const auto val = parseScalarField(findFieldInChain(*chain, visualField)) )
            {
                if ( *val > 0.0 )
                {
                    setOrReplaceTplValue(derived, deserializeTplValue(visualField, formatDoubleCompact(*val * scale)));
                }
            }
        }

        const std::string modelName = stringFieldValue(findFieldInChain(*chain, "model3d"));
        if ( !modelName.empty() )
        {
            if ( const auto newModel = scaleModel3do(modelName, scale) )
            {
                setOrReplaceTplValue(derived, deserializeTplValue("model3d", *newModel));
            }
            if ( failed() )
            {
                return std::nullopt;
            }
        }

        const std::string sndName = stringFieldValue(findFieldInChain(*chain, "soundclass"));
        if ( !sndName.empty() )
        {
            if ( const auto newSnd = scaleSoundClass(sndName, scale) )
            {
                setOrReplaceTplValue(derived, deserializeTplValue("soundclass", *newSnd));
            }
            if ( failed() )
            {
                return std::nullopt;
            }
        }

        for ( const std::string_view childKey : { "creatething", "debris" } )
        {
            for ( auto& v : derived.values )
            {
                if ( iequals(v.name, childKey) )
                {
                    const std::string childTpl = stringFieldValue(&v);
                    if ( const auto newChild = scaleVisualChildTemplate(childTpl, depth + 1) )
                    {
                        v = deserializeTplValue(v.name, *newChild);
                    }
                    if ( failed() )
                    {
                        return std::nullopt;
                    }
                }
            }
            if ( const TplValue* inheritedChild = findFieldInChain(*chain, childKey) )
            {
                bool alreadyLocal = false;
                for ( const auto& v : derived.values )
                {
                    if ( iequals(v.name, childKey) )
                    {
                        alreadyLocal = true;
                        break;
                    }
                }
                if ( !alreadyLocal )
                {
                    if ( const auto newChild = scaleVisualChildTemplate(stringFieldValue(inheritedChild), depth + 1) )
                    {
                        setOrReplaceTplValue(derived, deserializeTplValue(childKey, *newChild));
                    }
                    if ( failed() )
                    {
                        return std::nullopt;
                    }
                }
            }
        }

        derivedTemplates.push_back(derived);
        return derived.name;
    }

    std::optional<std::string> scaleProjectileTemplate(const std::string_view projName)
    {
        if ( !options.scaleProjectilesAndExplosions || projName.empty() || iequals(projName, "none") )
        {
            return std::nullopt;
        }
        const std::string norm = lowerAscii(projName);
        if ( const auto it = scaledProjectileMap.find(norm); it != scaledProjectileMap.end() )
        {
            return it->second;
        }
        const auto chain = resolveChain(level, templates, projName);
        if ( !chain.has_value() )
        {
            warnings.push_back("Projectile template '" + std::string(projName) + "' was not found; keeping original reference.");
            return std::nullopt;
        }

        ThingTemplate derived = *chain->front();
        derived.name = naming.makeUniqueTemplateName(projName);
        scaledProjectileMap.emplace(norm, derived.name);

        // Scale collision size/movesize (and melee reach `range` when present), keeping velocity (`vel`) untouched!
        for ( const std::string_view scalarField : { "size", "movesize", "range" } )
        {
            if ( const auto val = parseScalarField(findFieldInChain(*chain, scalarField)) )
            {
                if ( *val > 0.0 )
                {
                    setOrReplaceTplValue(derived, deserializeTplValue(scalarField, formatDoubleCompact(*val * scale)));
                }
            }
        }

        const std::string modelName = stringFieldValue(findFieldInChain(*chain, "model3d"));
        if ( !modelName.empty() )
        {
            if ( const auto newModel = scaleModel3do(modelName, scale) )
            {
                setOrReplaceTplValue(derived, deserializeTplValue("model3d", *newModel));
            }
            if ( failed() )
            {
                return std::nullopt;
            }
        }

        const std::string sndName = stringFieldValue(findFieldInChain(*chain, "soundclass"));
        if ( !sndName.empty() )
        {
            if ( const auto newSnd = scaleSoundClass(sndName, scale) )
            {
                setOrReplaceTplValue(derived, deserializeTplValue("soundclass", *newSnd));
            }
            if ( failed() )
            {
                return std::nullopt;
            }
        }

        for ( const std::string_view expField : { "explode", "fleshhit" } )
        {
            const std::string expTpl = stringFieldValue(findFieldInChain(*chain, expField));
            if ( !expTpl.empty() )
            {
                if ( const auto newExp = scaleExplosionTemplate(expTpl, 0) )
                {
                    setOrReplaceTplValue(derived, deserializeTplValue(expField, *newExp));
                }
                if ( failed() )
                {
                    return std::nullopt;
                }
            }
        }

        derivedTemplates.push_back(derived);
        return derived.name;
    }

    std::optional<std::string> scaleActorDropCog(const std::string_view cogName)
    {
        if ( !options.scaleActorDropCogs || cogName.empty() || iequals(cogName, "none") )
        {
            return std::nullopt;
        }
        const std::string norm = lowerAscii(cogName);
        if ( const auto it = scaledCogMap.find(norm); it != scaledCogMap.end() )
        {
            return it->second;
        }

        const auto text = resources.tryReadText(cogName);
        if ( !text.has_value() )
        {
            return std::nullopt;
        }

        std::istringstream in(*text);
        std::ostringstream out;
        std::string line;
        bool inSymbols = false;
        bool modifiedAny = false;
        bool first = true;
        while ( std::getline(in, line) )
        {
            if ( !first )
            {
                out << '\n';
            }
            first = false;
            if ( !line.empty() && line.back() == '\r' )
            {
                line.pop_back();
            }

            std::string codePart = line;
            std::string commentPart;
            if ( const std::size_t hashPos = line.find('#'); hashPos != std::string::npos )
            {
                codePart = line.substr(0, hashPos);
                commentPart = line.substr(hashPos);
            }
            const std::string trimmed = lowerAscii(sed::text::trim(codePart));
            if ( trimmed == "symbols" )
            {
                inSymbols = true;
                out << line;
                continue;
            }
            if ( inSymbols && trimmed == "end" )
            {
                inSymbols = false;
                out << line;
                continue;
            }

            if ( inSymbols )
            {
                const auto words = sed::text::splitWords(codePart);
                if ( words.size() >= 2 && iequals(words[0], "template") )
                {
                    const std::string secondWord(words[1]);
                    const std::size_t eq = secondWord.find('=');
                    if ( eq != std::string::npos && eq + 1u < secondWord.size() )
                    {
                        const std::string symName = secondWord.substr(0, eq);
                        const std::string tplVal = secondWord.substr(eq + 1u);
                        if ( const auto newDrop = scaleVisualChildTemplate(tplVal, 0) )
                        {
                            const std::string newToken = symName + "=" + *newDrop;
                            if ( const std::size_t tokPos = codePart.find(secondWord); tokPos != std::string::npos )
                            {
                                codePart.replace(tokPos, secondWord.size(), newToken);
                                modifiedAny = true;
                                out << codePart << commentPart;
                                continue;
                            }
                        }
                        if ( failed() )
                        {
                            return std::nullopt;
                        }
                    }
                }
            }
            out << line;
        }
        if ( !modifiedAny )
        {
            return std::nullopt;
        }
        if ( !text->empty() && text->back() == '\n' )
        {
            out << '\n';
        }

        const std::string newCogText = out.str();
        const std::string newName = naming.makeUniqueAssetFileName("cog", cogName);
        if ( level.kind == ProjectType::JKDF2 || level.kind == ProjectType::MOTS )
        {
            const CogPreflightTarget target =
                level.kind == ProjectType::MOTS ? CogPreflightTarget::mots : CogPreflightTarget::jk;
            const CogCompileResult compiled = compileCog(newName, newCogText, target);
            if ( !compiled.loads || compiled.count(CogDiagnosticSeverity::error) > 0 )
            {
                warnings.push_back("Skipped actor drop COG clone for '" + std::string(cogName) + "' due to compile diagnostics.");
                return std::nullopt;
            }
        }

        stageFile("cog", newName, toBytes(newCogText));
        scaledCogMap.emplace(norm, newName);
        return newName;
    }
};

double computeSupportHeight(
    const Thing& thing,
    const std::span<const ThingTemplate* const> chain,
    const ResourceLocator& resources)
{
    const std::string modelName = stringFieldValue(findFieldInChain(chain, "model3d"));
    if ( !modelName.empty() && !iequals(modelName, "none") )
    {
        if ( const auto bytes = resources.tryReadBinary(modelName) )
        {
            try
            {
                const Model3do bindPose = loadFrom3DO(*bytes, { .lod = 0, .applyHierarchyTransforms = true });
                double minZ = std::numeric_limits<double>::infinity();
                for ( const auto& mesh : bindPose.meshes )
                {
                    for ( const auto& v : mesh.vertices )
                    {
                        minZ = std::min(minZ, v.z);
                    }
                }
                if ( std::isfinite(minZ) && minZ < 0.0 )
                {
                    return -minZ;
                }
                if ( std::isfinite(bindPose.insertOffset.z) && bindPose.insertOffset.z > 0.0 )
                {
                    return bindPose.insertOffset.z;
                }
            }
            catch ( const std::exception& )
            {
                // Fall back to template/bbox metrics if bind-pose inspection fails.
            }
        }
    }

    if ( std::isfinite(thing.bbox.z1) && thing.bbox.z1 < 0.0 )
    {
        return -thing.bbox.z1;
    }
    if ( const auto moveSize = parseScalarField(findFieldInChain(chain, "movesize")); moveSize && *moveSize > 0.0 )
    {
        return *moveSize;
    }
    if ( const auto size = parseScalarField(findFieldInChain(chain, "size")); size && *size > 0.0 )
    {
        return *size;
    }
    if ( const auto height = parseScalarField(findFieldInChain(chain, "height")); height && *height > 0.0 )
    {
        return *height * 0.5;
    }
    return 0.0;
}

} // namespace

ThingResizePlan planScaledThingFamily(
    const Level& level,
    const Templates& templates,
    const ResourceLocator& resources,
    const std::int32_t thingIndex,
    const ThingResizeOptions& options)
{
    ThingResizePlan plan{};
    plan.thingIndex = thingIndex;
    plan.scale = options.scale;

    if ( !std::isfinite(options.scale)
        || options.scale < kMinResizeScale
        || options.scale > kMaxResizeScale )
    {
        plan.errorCode = "invalidScale";
        plan.error = "Scale factor must be finite and within [0.1, 16.0].";
        return plan;
    }

    if ( thingIndex < 0 || static_cast<std::size_t>(thingIndex) >= level.things.size() )
    {
        plan.errorCode = "thingOutOfRange";
        plan.error = "Thing index is out of range.";
        return plan;
    }

    const Thing& thing = level.things[static_cast<std::size_t>(thingIndex)];
    plan.sourceTemplateName = thing.templateName;
    plan.originalPosition = { thing.x, thing.y, thing.z };

    const auto chain = resolveChain(level, templates, thing.templateName);
    if ( !chain.has_value() || chain->empty() )
    {
        plan.errorCode = "unresolvedTemplate";
        plan.error = "Could not resolve template chain for '" + thing.templateName + "'.";
        return plan;
    }

    plan.clampedPlaybackScale = std::clamp(options.scale, kMinPlaybackScale, kMaxPlaybackScale);
    plan.explosionCapScale = std::min(options.scale, kMaxExplosionCap);

    NamingContext naming{
        .level = level,
        .templates = templates,
        .resources = resources,
        .scaleTag = buildScaleTag(options.scale, options.customSuffix),
        .reservedTemplates = {},
        .reservedFiles = {},
    };

    FamilyScaleBuilder builder{
        .level = level,
        .templates = templates,
        .resources = resources,
        .options = options,
        .naming = naming,
        .scale = options.scale,
        .clampedPlayback = plan.clampedPlaybackScale,
        .explosionCap = plan.explosionCapScale,
    };

    // Reserve primary derived template name first so it gets the cleanest suffix.
    ThingTemplate primary = *chain->front();
    primary.name = naming.makeUniqueTemplateName(thing.templateName);
    plan.derivedTemplateName = primary.name;

    // 1. Scale scalar bounds & heights on the primary template.
    for ( const std::string_view field : { "size", "movesize", "height", "elementsize" } )
    {
        if ( const auto val = parseScalarField(findFieldInChain(*chain, field)) )
        {
            if ( *val > 0.0 )
            {
                setOrReplaceTplValue(primary, deserializeTplValue(field, formatDoubleCompact(*val * options.scale)));
            }
        }
    }

    // Optional particle / explosion check if the placed Thing itself is an explosion or particle.
    const std::string thingType = lowerAscii(stringFieldValue(findFieldInChain(*chain, "type")));
    if ( thingType == "explosion" )
    {
        for ( const std::string_view cappedField : { "damage", "mindamage", "blastradius", "range", "force", "maxlight" } )
        {
            if ( const auto val = parseScalarField(findFieldInChain(*chain, cappedField)) )
            {
                if ( *val > 0.0 )
                {
                    setOrReplaceTplValue(primary, deserializeTplValue(cappedField, formatDoubleCompact(*val * plan.explosionCapScale)));
                }
            }
        }
    }
    else if ( thingType == "particle" )
    {
        if ( const auto val = parseScalarField(findFieldInChain(*chain, "range")); val && *val > 0.0 )
        {
            setOrReplaceTplValue(primary, deserializeTplValue("range", formatDoubleCompact(*val * options.scale)));
        }
    }

    // Optional health / maxhealth scaling.
    if ( options.scaleHealth )
    {
        for ( const std::string_view healthField : { "health", "maxhealth" } )
        {
            if ( const auto val = parseScalarField(findFieldInChain(*chain, healthField)) )
            {
                if ( *val > 0.0 )
                {
                    setOrReplaceTplValue(primary, deserializeTplValue(healthField, formatDoubleCompact(*val * options.scale)));
                }
            }
        }
    }

    // Scale 3D vector offset tuples (eyeoffset, weaponoffset, fireoffset, lightoffset).
    for ( const std::string_view tupleField : { "eyeoffset", "weaponoffset", "fireoffset", "lightoffset" } )
    {
        if ( const auto vec = parseTuple3Field(findFieldInChain(*chain, tupleField)) )
        {
            const std::string formatted = formatTplTuple({
                (*vec)[0] * options.scale,
                (*vec)[1] * options.scale,
                (*vec)[2] * options.scale,
            });
            setOrReplaceTplValue(primary, deserializeTplValue(tupleField, formatted));
        }
    }

    // 2. Scale 3DO + Hierarchy + All LODs.
    const std::string modelName = stringFieldValue(findFieldInChain(*chain, "model3d"));
    if ( !modelName.empty() )
    {
        if ( const auto newModel = builder.scaleModel3do(modelName, options.scale) )
        {
            setOrReplaceTplValue(primary, deserializeTplValue("model3d", *newModel));
        }
        if ( builder.failed() )
        {
            plan.errorCode = builder.errorCode;
            plan.error = builder.error;
            return plan;
        }
    }

    // 3. Scale PUP + KEY animations.
    const std::string pupName = stringFieldValue(findFieldInChain(*chain, "puppet"));
    if ( !pupName.empty() )
    {
        if ( const auto newPup = builder.scalePupFile(pupName) )
        {
            setOrReplaceTplValue(primary, deserializeTplValue("puppet", *newPup));
        }
        if ( builder.failed() )
        {
            plan.errorCode = builder.errorCode;
            plan.error = builder.error;
            return plan;
        }
    }

    // 4. Scale SND + uncompressed PCM WAV sample rates.
    const std::string sndName = stringFieldValue(findFieldInChain(*chain, "soundclass"));
    if ( !sndName.empty() )
    {
        if ( const auto newSnd = builder.scaleSoundClass(sndName, options.scale) )
        {
            setOrReplaceTplValue(primary, deserializeTplValue("soundclass", *newSnd));
        }
        if ( builder.failed() )
        {
            plan.errorCode = builder.errorCode;
            plan.error = builder.error;
            return plan;
        }
    }

    // 5. Scale AI + Projectiles + Capped Explosions + Actor Drop COGs.
    const std::string aiName = stringFieldValue(findFieldInChain(*chain, "aiclass"));
    if ( !aiName.empty() )
    {
        if ( const auto newAi = builder.scaleAiFile(aiName) )
        {
            setOrReplaceTplValue(primary, deserializeTplValue("aiclass", *newAi));
        }
        if ( builder.failed() )
        {
            plan.errorCode = builder.errorCode;
            plan.error = builder.error;
            return plan;
        }
    }

    for ( const std::string_view weapField : { "weapon", "weapon2" } )
    {
        const std::string weapTpl = stringFieldValue(findFieldInChain(*chain, weapField));
        if ( !weapTpl.empty() )
        {
            if ( const auto newWeap = builder.scaleProjectileTemplate(weapTpl) )
            {
                setOrReplaceTplValue(primary, deserializeTplValue(weapField, *newWeap));
            }
            if ( builder.failed() )
            {
                plan.errorCode = builder.errorCode;
                plan.error = builder.error;
                return plan;
            }
        }
    }

    if ( options.scaleProjectilesAndExplosions && thingType != "explosion" )
    {
        for ( const std::string_view expField : { "explode", "fleshhit" } )
        {
            const std::string expTpl = stringFieldValue(findFieldInChain(*chain, expField));
            if ( !expTpl.empty() )
            {
                if ( const auto newExp = builder.scaleExplosionTemplate(expTpl) )
                {
                    setOrReplaceTplValue(primary, deserializeTplValue(expField, *newExp));
                }
                if ( builder.failed() )
                {
                    plan.errorCode = builder.errorCode;
                    plan.error = builder.error;
                    return plan;
                }
            }
        }
    }

    const std::string cogName = stringFieldValue(findFieldInChain(*chain, "cog"));
    if ( !cogName.empty() )
    {
        if ( const auto newCog = builder.scaleActorDropCog(cogName) )
        {
            setOrReplaceTplValue(primary, deserializeTplValue("cog", *newCog));
        }
        if ( builder.failed() )
        {
            plan.errorCode = builder.errorCode;
            plan.error = builder.error;
            return plan;
        }
    }

    if ( !primary.bbox.IsZero() )
    {
        primary.bbox.Set(
            primary.bbox.x1 * options.scale,
            primary.bbox.y1 * options.scale,
            primary.bbox.z1 * options.scale,
            primary.bbox.x2 * options.scale,
            primary.bbox.y2 * options.scale,
            primary.bbox.z2 * options.scale);
    }

    // Grounding shift along Thing's local +Z up-axis: delta = (s - 1) * h_support.
    plan.supportHeight = computeSupportHeight(thing, *chain, resources);
    TVector up{ 0.0, 0.0, 1.0 };
    rotateVector(up, thing.pch, thing.yaw, thing.rol);
    if ( up.LengthSqr() > 1e-12 )
    {
        up.Normalize();
    }
    else
    {
        up = { 0.0, 0.0, 1.0 };
    }
    plan.upAxis = up;
    const double shift = (options.scale - 1.0) * plan.supportHeight;
    plan.groundedPosition = plan.originalPosition + up.Scaled(shift);
    plan.deltaZ = plan.groundedPosition.z - plan.originalPosition.z;

    // Order derived templates child-first so dependencies precede the actor template.
    plan.derivedTemplates = std::move(builder.derivedTemplates);
    plan.derivedTemplates.push_back(std::move(primary));
    plan.stagedFiles = std::move(builder.stagedFiles);
    plan.warnings = std::move(builder.warnings);
    plan.ok = true;
    return plan;
}

ThingResizeReceipt applyScaledThingFamily(
    Level& level,
    Templates& templates,
    const ThingResizePlan& plan,
    const std::filesystem::path& projectDir)
{
    ThingResizeReceipt receipt{};
    receipt.thingIndex = plan.thingIndex;

    if ( !plan.ok )
    {
        receipt.errorCode = plan.errorCode.empty() ? "invalidPlan" : plan.errorCode;
        receipt.error = plan.error.empty() ? "Cannot apply an unsuccessful ThingResizePlan." : plan.error;
        return receipt;
    }

    if ( plan.thingIndex < 0 || static_cast<std::size_t>(plan.thingIndex) >= level.things.size() )
    {
        receipt.errorCode = "thingOutOfRange";
        receipt.error = "Target Thing index in plan is out of range.";
        return receipt;
    }

    if ( projectDir.empty() && !plan.stagedFiles.empty() )
    {
        receipt.errorCode = "emptyProjectDir";
        receipt.error = "Project directory is required to stage derived assets.";
        return receipt;
    }

    // Create-only preflight check: never overwrite an existing file on disk!
    for ( const auto& staged : plan.stagedFiles )
    {
        if ( staged.relativePath.empty() || staged.relativePath.is_absolute() )
        {
            receipt.errorCode = "invalidRelativePath";
            receipt.error = "Staged asset path must be non-empty and relative.";
            return receipt;
        }
        const std::filesystem::path dest = projectDir / staged.relativePath;
        std::error_code ec{};
        if ( std::filesystem::exists(dest, ec) )
        {
            receipt.errorCode = "fileAlreadyExists";
            receipt.error = "Create-only staging refused to overwrite existing file: " + dest.string();
            return receipt;
        }
    }

    // Stage files atomically, rolling back newly created files if an I/O error occurs.
    std::vector<std::filesystem::path> created{};
    created.reserve(plan.stagedFiles.size());
    for ( const auto& staged : plan.stagedFiles )
    {
        const std::filesystem::path dest = projectDir / staged.relativePath;
        std::error_code ec{};
        if ( dest.has_parent_path() )
        {
            std::filesystem::create_directories(dest.parent_path(), ec);
            if ( ec )
            {
                for ( const auto& written : created )
                {
                    std::error_code rmEc{};
                    std::filesystem::remove(written, rmEc);
                }
                receipt.errorCode = "ioError";
                receipt.error = "Failed to create directory for '" + dest.string() + "': " + ec.message();
                return receipt;
            }
        }

        std::ofstream out(dest, std::ios::binary | std::ios::trunc);
        if ( !out )
        {
            for ( const auto& written : created )
            {
                std::error_code rmEc{};
                std::filesystem::remove(written, rmEc);
            }
            receipt.errorCode = "ioError";
            receipt.error = "Failed to open staged file for writing: " + dest.string();
            return receipt;
        }
        if ( !staged.bytes.empty() )
        {
            out.write(reinterpret_cast<const char*>(staged.bytes.data()), static_cast<std::streamsize>(staged.bytes.size()));
        }
        out.flush();
        if ( !out )
        {
            out.close();
            created.push_back(dest);
            for ( const auto& written : created )
            {
                std::error_code rmEc{};
                std::filesystem::remove(written, rmEc);
            }
            receipt.errorCode = "ioError";
            receipt.error = "Failed while writing staged file: " + dest.string();
            return receipt;
        }
        created.push_back(dest);
    }

    // Register derived templates in both Templates database and Level::templates.
    for ( const auto& tpl : plan.derivedTemplates )
    {
        templates.addOrUpdate(tpl, true);
        auto existing = std::find_if(level.templates.begin(), level.templates.end(),
            [&](const ThingTemplate& cur) { return iequals(cur.name, tpl.name); });
        if ( existing != level.templates.end() )
        {
            *existing = tpl;
        }
        else
        {
            level.templates.push_back(tpl);
        }
    }

    // Update target Thing template & grounded position.
    Thing& target = level.things[static_cast<std::size_t>(plan.thingIndex)];
    target.templateName = plan.derivedTemplateName;
    target.x = plan.groundedPosition.x;
    target.y = plan.groundedPosition.y;
    target.z = plan.groundedPosition.z;
    if ( !target.bbox.IsZero() )
    {
        target.bbox.Set(
            target.bbox.x1 * plan.scale,
            target.bbox.y1 * plan.scale,
            target.bbox.z1 * plan.scale,
            target.bbox.x2 * plan.scale,
            target.bbox.y2 * plan.scale,
            target.bbox.z2 * plan.scale);
    }

    receipt.ok = true;
    receipt.appliedTemplateName = plan.derivedTemplateName;
    receipt.appliedPosition = plan.groundedPosition;
    receipt.templatesAdded = plan.derivedTemplates.size();
    receipt.writtenFiles = std::move(created);
    return receipt;
}

} // namespace sed::assets
