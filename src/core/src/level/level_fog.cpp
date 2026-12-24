#include "sed/level/level_fog.hpp"

#include "sed/float_chars.hpp"
#include "sed/level.hpp"

#include <algorithm>
#include <array>
#include <cfloat>
#include <charconv>
#include <cmath>
#include <limits>
#include <set>
#include <stdexcept>
#include <system_error>
#include <utility>

namespace sed::level
{
namespace
{

// ---------------------------------------------------------------------------
// JSON, read the way the engine's library (nlohmann/json 3) reads it: strict
// grammar, a leading byte order mark skipped, well-formed UTF-8 only, and a
// number too large for a double refuses the whole text. Members keep their
// order and their repeats so that a repeated key can be reported; the engine
// keeps the last one.
// ---------------------------------------------------------------------------

struct Node
{
    enum class Kind : std::uint8_t { Null, Bool, Number, String, Array, Object };

    Kind kind{ Kind::Null };
    bool boolean{};
    /// A whole number the library keeps as an integer: no fraction or exponent, and it fits 64 bits.
    bool integer{};
    /// That integer's low 64 bits.
    std::uint64_t integerBits{};
    double number{};
    /// A string's text, or a number as written.
    std::string text{};
    /// An array's items, or an object's values in member order.
    std::vector<Node> items{};
    std::vector<std::string> keys{};
    std::vector<std::size_t> keyOffsets{};
    std::size_t offset{};
    /// One past the value's last character.
    std::size_t end{};
    /// An array or object below the depth RED keeps: checked like any other, but its contents are not held. No fog
    /// field can be that deep, so only its kind and its text `offset..end` matter.
    bool skimmed{};

    [[nodiscard]] bool isObject() const noexcept { return kind == Kind::Object; }
    [[nodiscard]] bool isArray() const noexcept { return kind == Kind::Array; }
    [[nodiscard]] bool isNumber() const noexcept { return kind == Kind::Number; }
    [[nodiscard]] bool isString() const noexcept { return kind == Kind::String; }
    [[nodiscard]] bool isBool() const noexcept { return kind == Kind::Bool; }

    /// The last member with this key, which is the one the engine's library keeps.
    [[nodiscard]] const Node* find(const std::string_view key) const noexcept
    {
        for ( std::size_t i = keys.size(); i-- > 0; )
        {
            if ( keys[i] == key )
            {
                return &items[i];
            }
        }
        return nullptr;
    }
};

// Fog fields end six levels down. Anything nested deeper than this belongs to a member the engine never looks at,
// and is checked without being held, so a text can nest as deeply as the engine's library accepts: without limit.
constexpr std::size_t kKeptJsonDepth = 32;

class JsonReader
{
public:
    explicit JsonReader(const std::string_view text) : text_(text) {}

    /// False with `error()` and `errorOffset()` set when the text is not one JSON value.
    bool read(Node& out)
    {
        if ( text_.size() >= 3 && static_cast<unsigned char>(text_[0]) == 0xEF
            && static_cast<unsigned char>(text_[1]) == 0xBB && static_cast<unsigned char>(text_[2]) == 0xBF )
        {
            pos_ = 3;
        }
        skipSpace();
        if ( !value(out, 0) )
        {
            return false;
        }
        skipSpace();
        if ( pos_ != text_.size() )
        {
            return fail("text after the end of the JSON value");
        }
        return true;
    }

    [[nodiscard]] const std::string& error() const noexcept { return error_; }
    [[nodiscard]] std::size_t errorOffset() const noexcept { return errorOffset_; }

private:
    bool fail(std::string message)
    {
        if ( error_.empty() )
        {
            error_ = std::move(message);
            errorOffset_ = std::min(pos_, text_.size());
        }
        return false;
    }

    void skipSpace() noexcept
    {
        while ( pos_ < text_.size()
            && (text_[pos_] == ' ' || text_[pos_] == '\t' || text_[pos_] == '\n' || text_[pos_] == '\r') )
        {
            ++pos_;
        }
    }

    bool literal(const std::string_view word)
    {
        if ( text_.substr(pos_, word.size()) != word )
        {
            return fail("unexpected text");
        }
        pos_ += word.size();
        return true;
    }

    bool value(Node& out, const std::size_t depth)
    {
        if ( pos_ >= text_.size() )
        {
            return fail("the JSON ends where a value should be");
        }
        out.offset = pos_;
        const char c = text_[pos_];
        if ( c == '{' || c == '[' )
        {
            bool read = false;
            if ( depth >= kKeptJsonDepth )
            {
                out.kind = c == '{' ? Node::Kind::Object : Node::Kind::Array;
                out.skimmed = true;
                read = skim();
                if ( read )
                {
                    // Kept as written, for a file that is rewritten around it.
                    out.text.assign(text_.substr(out.offset, pos_ - out.offset));
                }
            }
            else
            {
                read = c == '{' ? object(out, depth) : array(out, depth);
            }
            out.end = pos_;
            return read;
        }
        const bool read = scalar(out);
        out.end = pos_;
        return read;
    }

    // A value that is not an array or an object.
    bool scalar(Node& out)
    {
        const char c = text_[pos_];
        if ( c == '"' )
        {
            out.kind = Node::Kind::String;
            return string(out.text);
        }
        if ( c == 't' )
        {
            out.kind = Node::Kind::Bool;
            out.boolean = true;
            return literal("true");
        }
        if ( c == 'f' )
        {
            out.kind = Node::Kind::Bool;
            out.boolean = false;
            return literal("false");
        }
        if ( c == 'n' )
        {
            out.kind = Node::Kind::Null;
            return literal("null");
        }
        if ( c == '-' || (c >= '0' && c <= '9') )
        {
            return number(out);
        }
        return fail("unexpected character where a value should be");
    }

    // An object member's name and colon, leaving the position at its value.
    bool memberName(std::string& key, std::size_t& keyOffset)
    {
        skipSpace();
        if ( pos_ >= text_.size() || text_[pos_] != '"' )
        {
            return fail("an object member needs a name in double quotes");
        }
        keyOffset = pos_;
        if ( !string(key) )
        {
            return false;
        }
        skipSpace();
        if ( pos_ >= text_.size() || text_[pos_] != ':' )
        {
            return fail("an object member needs a colon after its name");
        }
        ++pos_;
        skipSpace();
        return true;
    }

    // Checks the array or object at the position by the same grammar as `object` and `array`, holding only which
    // containers are open. It does not call itself, so the depth of the text costs a byte a level and no stack.
    bool skim()
    {
        std::vector<char> open{};
        std::string name{};
        std::size_t nameOffset = 0;
        bool atValue = true;
        for ( ;; )
        {
            if ( atValue )
            {
                if ( pos_ >= text_.size() )
                {
                    return fail("the JSON ends where a value should be");
                }
                const char c = text_[pos_];
                if ( c == '{' || c == '[' )
                {
                    ++pos_;
                    skipSpace();
                    if ( pos_ < text_.size() && text_[pos_] == (c == '{' ? '}' : ']') )
                    {
                        ++pos_;
                        atValue = false;
                    }
                    else
                    {
                        open.push_back(c);
                        name.clear();
                        if ( c == '{' && !memberName(name, nameOffset) )
                        {
                            return false;
                        }
                        continue;
                    }
                }
                else
                {
                    Node item{};
                    if ( !scalar(item) )
                    {
                        return false;
                    }
                    atValue = false;
                }
            }
            if ( open.empty() )
            {
                return true;
            }
            skipSpace();
            const bool inObject = open.back() == '{';
            if ( pos_ < text_.size() && text_[pos_] == ',' )
            {
                ++pos_;
                skipSpace();
                name.clear();
                if ( inObject && !memberName(name, nameOffset) )
                {
                    return false;
                }
                atValue = true;
                continue;
            }
            if ( pos_ < text_.size() && text_[pos_] == (inObject ? '}' : ']') )
            {
                ++pos_;
                open.pop_back();
                continue;
            }
            return fail(inObject ? "an object needs a comma or a closing brace here"
                                 : "an array needs a comma or a closing bracket here");
        }
    }

    bool object(Node& out, const std::size_t depth)
    {
        out.kind = Node::Kind::Object;
        ++pos_;
        skipSpace();
        if ( pos_ < text_.size() && text_[pos_] == '}' )
        {
            ++pos_;
            return true;
        }
        for ( ;; )
        {
            std::size_t keyOffset = 0;
            std::string key{};
            if ( !memberName(key, keyOffset) )
            {
                return false;
            }
            Node child{};
            if ( !value(child, depth + 1) )
            {
                return false;
            }
            out.keys.push_back(std::move(key));
            out.keyOffsets.push_back(keyOffset);
            out.items.push_back(std::move(child));
            skipSpace();
            if ( pos_ < text_.size() && text_[pos_] == ',' )
            {
                ++pos_;
                continue;
            }
            if ( pos_ < text_.size() && text_[pos_] == '}' )
            {
                ++pos_;
                return true;
            }
            return fail("an object needs a comma or a closing brace here");
        }
    }

    bool array(Node& out, const std::size_t depth)
    {
        out.kind = Node::Kind::Array;
        ++pos_;
        skipSpace();
        if ( pos_ < text_.size() && text_[pos_] == ']' )
        {
            ++pos_;
            return true;
        }
        for ( ;; )
        {
            skipSpace();
            Node child{};
            if ( !value(child, depth + 1) )
            {
                return false;
            }
            out.items.push_back(std::move(child));
            skipSpace();
            if ( pos_ < text_.size() && text_[pos_] == ',' )
            {
                ++pos_;
                continue;
            }
            if ( pos_ < text_.size() && text_[pos_] == ']' )
            {
                ++pos_;
                return true;
            }
            return fail("an array needs a comma or a closing bracket here");
        }
    }

    static void appendUtf8(std::string& out, const std::uint32_t code)
    {
        if ( code < 0x80 )
        {
            out.push_back(static_cast<char>(code));
        }
        else if ( code < 0x800 )
        {
            out.push_back(static_cast<char>(0xC0 | (code >> 6)));
            out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
        }
        else if ( code < 0x10000 )
        {
            out.push_back(static_cast<char>(0xE0 | (code >> 12)));
            out.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
        }
        else
        {
            out.push_back(static_cast<char>(0xF0 | (code >> 18)));
            out.push_back(static_cast<char>(0x80 | ((code >> 12) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
        }
    }

    bool hex4(std::uint32_t& out)
    {
        if ( pos_ + 4 > text_.size() )
        {
            return fail("a \\u escape needs four hexadecimal digits");
        }
        out = 0;
        for ( std::size_t i = 0; i < 4; ++i )
        {
            const char c = text_[pos_ + i];
            std::uint32_t digit = 0;
            if ( c >= '0' && c <= '9' )
            {
                digit = static_cast<std::uint32_t>(c - '0');
            }
            else if ( c >= 'a' && c <= 'f' )
            {
                digit = static_cast<std::uint32_t>(c - 'a') + 10;
            }
            else if ( c >= 'A' && c <= 'F' )
            {
                digit = static_cast<std::uint32_t>(c - 'A') + 10;
            }
            else
            {
                return fail("a \\u escape needs four hexadecimal digits");
            }
            out = (out << 4) | digit;
        }
        pos_ += 4;
        return true;
    }

    // One well-formed UTF-8 sequence of two to four bytes, by the ranges of the Unicode standard's table 3-7.
    bool multibyte(std::string& out)
    {
        const auto byte = [this](const std::size_t at) -> unsigned
        {
            return at < text_.size() ? static_cast<unsigned char>(text_[at]) : 0x100u;
        };
        const unsigned lead = byte(pos_);
        std::size_t length = 0;
        unsigned low = 0x80;
        unsigned high = 0xBF;
        if ( lead >= 0xC2 && lead <= 0xDF )
        {
            length = 2;
        }
        else if ( lead >= 0xE0 && lead <= 0xEF )
        {
            length = 3;
            low = lead == 0xE0 ? 0xA0 : 0x80;
            high = lead == 0xED ? 0x9F : 0xBF;
        }
        else if ( lead >= 0xF0 && lead <= 0xF4 )
        {
            length = 4;
            low = lead == 0xF0 ? 0x90 : 0x80;
            high = lead == 0xF4 ? 0x8F : 0xBF;
        }
        else
        {
            return fail("a string holds bytes that are not UTF-8");
        }
        for ( std::size_t i = 1; i < length; ++i )
        {
            const unsigned next = byte(pos_ + i);
            const unsigned from = i == 1 ? low : 0x80u;
            const unsigned to = i == 1 ? high : 0xBFu;
            if ( next < from || next > to )
            {
                return fail("a string holds bytes that are not UTF-8");
            }
        }
        out.append(text_.substr(pos_, length));
        pos_ += length;
        return true;
    }

    bool string(std::string& out)
    {
        ++pos_;
        for ( ;; )
        {
            if ( pos_ >= text_.size() )
            {
                return fail("a string has no closing double quote");
            }
            const auto c = static_cast<unsigned char>(text_[pos_]);
            if ( c == '"' )
            {
                ++pos_;
                return true;
            }
            if ( c < 0x20 )
            {
                return fail("a string holds a control character; write it as an escape");
            }
            if ( c == '\\' )
            {
                ++pos_;
                if ( pos_ >= text_.size() )
                {
                    return fail("a string ends in a backslash");
                }
                const char escape = text_[pos_++];
                switch ( escape )
                {
                    case '"': out.push_back('"'); break;
                    case '\\': out.push_back('\\'); break;
                    case '/': out.push_back('/'); break;
                    case 'b': out.push_back('\b'); break;
                    case 'f': out.push_back('\f'); break;
                    case 'n': out.push_back('\n'); break;
                    case 'r': out.push_back('\r'); break;
                    case 't': out.push_back('\t'); break;
                    case 'u':
                    {
                        std::uint32_t code = 0;
                        if ( !hex4(code) )
                        {
                            return false;
                        }
                        if ( code >= 0xD800 && code <= 0xDBFF )
                        {
                            std::uint32_t second = 0;
                            if ( text_.substr(pos_, 2) != "\\u" )
                            {
                                return fail("a string holds half of a surrogate pair");
                            }
                            pos_ += 2;
                            if ( !hex4(second) )
                            {
                                return false;
                            }
                            if ( second < 0xDC00 || second > 0xDFFF )
                            {
                                return fail("a string holds half of a surrogate pair");
                            }
                            code = 0x10000 + ((code - 0xD800) << 10) + (second - 0xDC00);
                        }
                        else if ( code >= 0xDC00 && code <= 0xDFFF )
                        {
                            return fail("a string holds half of a surrogate pair");
                        }
                        appendUtf8(out, code);
                        break;
                    }
                    default:
                        --pos_;
                        return fail("a string holds an escape JSON does not have");
                }
                continue;
            }
            if ( c < 0x80 )
            {
                out.push_back(static_cast<char>(c));
                ++pos_;
                continue;
            }
            if ( !multibyte(out) )
            {
                return false;
            }
        }
    }

    bool number(Node& out)
    {
        const std::size_t begin = pos_;
        const auto digit = [this]() { return pos_ < text_.size() && text_[pos_] >= '0' && text_[pos_] <= '9'; };
        const bool negative = text_[pos_] == '-';
        if ( negative )
        {
            ++pos_;
        }
        if ( !digit() )
        {
            return fail("a number needs a digit here");
        }
        if ( text_[pos_] == '0' )
        {
            ++pos_;
        }
        else
        {
            while ( digit() )
            {
                ++pos_;
            }
        }
        bool whole = true;
        std::size_t integerDigits = pos_ - begin - (negative ? 1 : 0);
        if ( pos_ < text_.size() && text_[pos_] == '.' )
        {
            whole = false;
            ++pos_;
            if ( !digit() )
            {
                return fail("a number needs a digit after its decimal point");
            }
            while ( digit() )
            {
                ++pos_;
            }
        }
        long long exponent = 0;
        if ( pos_ < text_.size() && (text_[pos_] == 'e' || text_[pos_] == 'E') )
        {
            whole = false;
            ++pos_;
            const bool negativeExponent = pos_ < text_.size() && text_[pos_] == '-';
            if ( pos_ < text_.size() && (text_[pos_] == '+' || text_[pos_] == '-') )
            {
                ++pos_;
            }
            if ( !digit() )
            {
                return fail("a number needs a digit in its exponent");
            }
            while ( digit() )
            {
                exponent = std::min<long long>(exponent * 10 + (text_[pos_] - '0'), 1'000'000);
                ++pos_;
            }
            exponent = negativeExponent ? -exponent : exponent;
        }
        out.kind = Node::Kind::Number;
        out.text.assign(text_.substr(begin, pos_ - begin));
        const char* const first = out.text.data();
        const char* const last = first + out.text.size();
        if ( whole )
        {
            // The library keeps a whole number as a signed or an unsigned 64-bit integer when it fits.
            if ( negative )
            {
                std::int64_t parsed = 0;
                const auto result = std::from_chars(first, last, parsed);
                if ( result.ec == std::errc{} && result.ptr == last )
                {
                    out.integer = true;
                    out.integerBits = static_cast<std::uint64_t>(parsed);
                    out.number = static_cast<double>(parsed);
                    return true;
                }
            }
            else
            {
                std::uint64_t parsed = 0;
                const auto result = std::from_chars(first, last, parsed);
                if ( result.ec == std::errc{} && result.ptr == last )
                {
                    out.integer = true;
                    out.integerBits = parsed;
                    out.number = static_cast<double>(parsed);
                    return true;
                }
            }
        }
        double parsed = 0.0;
        const auto result = sed::text::fromChars(first, last, parsed);
        if ( result.ec == std::errc::result_out_of_range )
        {
            // Too small rounds to zero and is kept; too large is refused, as the library refuses it.
            const bool tiny = exponent + static_cast<long long>(integerDigits) <= 300;
            if ( !tiny )
            {
                pos_ = begin;
                return fail("a number is too large");
            }
            parsed = negative ? -0.0 : 0.0;
        }
        else if ( result.ec != std::errc{} || result.ptr != last || !std::isfinite(parsed) )
        {
            pos_ = begin;
            return fail("a number is too large");
        }
        out.number = parsed;
        return true;
    }

    std::string_view text_{};
    std::size_t pos_{};
    std::string error_{};
    std::size_t errorOffset_{};
};

std::size_t lineOf(const std::string_view text, const std::size_t offset) noexcept
{
    const std::size_t end = std::min(offset, text.size());
    const auto last = text.begin() + static_cast<std::ptrdiff_t>(end);
    return 1 + static_cast<std::size_t>(std::count(text.begin(), last, '\n'));
}

// ---------------------------------------------------------------------------
// The engine's own small rules.
// ---------------------------------------------------------------------------

std::string lowerAscii(const std::string_view text)
{
    std::string out(text);
    for ( char& c : out )
    {
        if ( c >= 'A' && c <= 'Z' )
        {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    return out;
}

// The engine's normalizeBasename. It takes the name as a C string, so a NUL character ends it.
std::string baseNameLower(std::string_view name)
{
    name = name.substr(0, name.find('\0'));
    const std::size_t slash = name.find_last_of("/\\");
    return lowerAscii(slash == std::string_view::npos ? name : name.substr(slash + 1));
}

bool holdsNul(const std::string_view name) noexcept
{
    return name.find('\0') != std::string_view::npos;
}

// The part of a name the engine reads.
std::string_view readName(const std::string_view name) noexcept
{
    return name.substr(0, name.find('\0'));
}

bool endsWith(const std::string_view text, const std::string_view tail) noexcept
{
    return text.size() >= tail.size() && text.substr(text.size() - tail.size()) == tail;
}

// A double the way the engine narrows it: rounded to the nearest float, and an infinity once it rounds past the
// largest one. The comparison keeps the conversion defined; halfway to the next power of two rounds up.
float toFloat(const double value) noexcept
{
    constexpr double kRoundsToInfinity = 0x1.ffffffp127;
    if ( value >= kRoundsToInfinity )
    {
        return std::numeric_limits<float>::infinity();
    }
    if ( value <= -kRoundsToInfinity )
    {
        return -std::numeric_limits<float>::infinity();
    }
    return static_cast<float>(value);
}

// The engine's clampFloat: anything that is not finite becomes the low bound.
float clampFloat(const float value, const float low, const float high) noexcept
{
    if ( !std::isfinite(value) )
    {
        return low;
    }
    return value < low ? low : (value > high ? high : value);
}

float fogStart(const double value) noexcept
{
    return static_cast<float>(std::max(-10000.0, std::min(10000.0, value)));
}

struct NumberRule
{
    const char* name;
    float low;
    float high;
    std::optional<float> LevelFogPatch::* field;
};

const std::array<NumberRule, 6>& numberRules()
{
    static const std::array<NumberRule, 6> rules{ {
        { "end", 0.001f, 10000.0f, &LevelFogPatch::end },
        { "density", 0.0f, 10.0f, &LevelFogPatch::density },
        { "maxOpacity", 0.0f, 1.0f, &LevelFogPatch::maxOpacity },
        { "skyFogFactor", 0.0f, 1.0f, &LevelFogPatch::skyFogFactor },
        { "emissiveAttenuation", 0.0f, 1.0f, &LevelFogPatch::emissiveAttenuation },
        { "transitionSec", 0.0f, 10.0f, &LevelFogPatch::transitionSec },
    } };
    return rules;
}

constexpr std::array<std::string_view, 11> kPatchFields{ "enabled", "mode", "radial", "color", "start", "end",
    "density", "maxOpacity", "skyFogFactor", "emissiveAttenuation", "transitionSec" };
constexpr std::array<std::string_view, 5> kEntryFields{ "underwater", "heightZones", "sectors", "skyMaterials",
    "excludeMaterials" };
constexpr std::array<std::string_view, 2> kZoneFields{ "minZ", "maxZ" };

template <std::size_t N>
bool contains(const std::array<std::string_view, N>& names, const std::string_view name) noexcept
{
    return std::find(names.begin(), names.end(), name) != names.end();
}

// How many single-character changes turn one short name into the other.
std::size_t editDistance(const std::string_view a, const std::string_view b)
{
    std::vector<std::size_t> row(b.size() + 1);
    for ( std::size_t j = 0; j <= b.size(); ++j )
    {
        row[j] = j;
    }
    for ( std::size_t i = 1; i <= a.size(); ++i )
    {
        std::size_t diagonal = row[0];
        row[0] = i;
        for ( std::size_t j = 1; j <= b.size(); ++j )
        {
            const std::size_t above = row[j];
            row[j] = std::min({ row[j] + 1, row[j - 1] + 1, diagonal + (a[i - 1] == b[j - 1] ? 0u : 1u) });
            diagonal = above;
        }
    }
    return row[b.size()];
}

// A member a designer added for people to read: the engine ignores it, and nobody needs telling.
bool isRemark(const std::string_view key) noexcept
{
    if ( key.empty() || key.front() == '_' || key.front() == '$' || key.front() == '#' || key.substr(0, 2) == "//" )
    {
        return true;
    }
    const std::string lower = lowerAscii(key);
    return lower == "comment" || lower == "comments" || lower == "note" || lower == "notes" || lower == "description"
        || lower == "name" || lower == "title" || lower == "author";
}

std::string formatFloat(const float value)
{
    std::array<char, 48> buffer{};
    const auto result = std::to_chars(buffer.data(), buffer.data() + buffer.size(), value);
    if ( result.ec != std::errc{} )
    {
        throw std::runtime_error("Failed to format a fog value");
    }
    return std::string(buffer.data(), result.ptr);
}

std::string describe(const Node& node)
{
    switch ( node.kind )
    {
        case Node::Kind::Null: return "null";
        case Node::Kind::Bool: return node.boolean ? "true" : "false";
        case Node::Kind::Number: return "the number " + node.text;
        case Node::Kind::String: return "a string";
        case Node::Kind::Array: return "an array";
        case Node::Kind::Object: return "an object";
    }
    return "a value";
}

class Reader
{
public:
    Reader(const std::string_view text, LevelFogDocument& document) : text_(text), document_(document) {}

    void add(const LevelFogSeverity severity, std::string code, std::string message, std::string path,
        const std::size_t offset)
    {
        document_.diagnostics.push_back({ severity, std::move(code), std::move(message), std::move(path),
            lineOf(text_, offset) });
    }

    void repeats(const Node& object, const std::string& path)
    {
        std::set<std::string_view> seen{};
        std::set<std::string_view> reported{};
        for ( std::size_t i = object.keys.size(); i-- > 0; )
        {
            const std::string_view key = object.keys[i];
            if ( !seen.insert(key).second && reported.insert(key).second )
            {
                add(LevelFogSeverity::Warning, "fogDuplicateKey",
                    "\"" + std::string(key) + "\" is written more than once; the engine keeps the last one",
                    path, object.keyOffsets[i]);
            }
        }
    }

    // Members the engine does not look at in this object.
    template <typename Known>
    void strays(const Node& object, const std::string& path, const Known& known, const bool nested)
    {
        for ( std::size_t i = 0; i < object.keys.size(); ++i )
        {
            const std::string& key = object.keys[i];
            if ( known(key) || isRemark(key) )
            {
                continue;
            }
            const std::string child = path + "/" + key;
            if ( nested && contains(kEntryFields, key) )
            {
                add(LevelFogSeverity::Error, "fogFieldMisplaced",
                    "\"" + key + "\" only works on the level's own entry; the engine ignores it here", child,
                    object.keyOffsets[i]);
                continue;
            }
            const std::string lower = lowerAscii(key);
            std::string_view meant{};
            bool capitalsOnly = false;
            const auto consider = [&](const std::string_view candidate)
            {
                if ( !known(candidate) || capitalsOnly )
                {
                    return;
                }
                const std::string name = lowerAscii(candidate);
                if ( name == lower )
                {
                    meant = candidate;
                    capitalsOnly = true;
                }
                else if ( meant.empty() && editDistance(name, lower) <= (name.size() > 4 ? 2u : 1u) )
                {
                    meant = candidate;
                }
            };
            for ( const std::string_view candidate : kPatchFields )
            {
                consider(candidate);
            }
            for ( const std::string_view candidate : kEntryFields )
            {
                consider(candidate);
            }
            for ( const std::string_view candidate : kZoneFields )
            {
                consider(candidate);
            }
            if ( !meant.empty() )
            {
                add(LevelFogSeverity::Error, "fogFieldMisspelled",
                    "\"" + key + "\" is not read: the engine's name is \"" + std::string(meant) + "\""
                        + (capitalsOnly ? ", with those capitals" : ""),
                    child, object.keyOffsets[i]);
            }
            else
            {
                add(LevelFogSeverity::Warning, "fogUnknownField",
                    "the engine does not read \"" + key + "\"", child, object.keyOffsets[i]);
            }
        }
    }

    LevelFogPatch patch(const Node& object, const std::string& path)
    {
        LevelFogPatch out{};
        const auto ignored = [&](const std::string_view name, const Node& node, const std::string& expected)
        {
            add(LevelFogSeverity::Error, "fogFieldIgnored",
                "\"" + std::string(name) + "\" must be " + expected + "; the engine ignores " + describe(node),
                path + "/" + std::string(name), node.offset);
        };
        for ( const auto& [name, field] : { std::pair{ "enabled", &LevelFogPatch::enabled },
                  std::pair{ "radial", &LevelFogPatch::radial } } )
        {
            if ( const Node* node = object.find(name) )
            {
                if ( node->isBool() )
                {
                    out.*field = node->boolean;
                }
                else
                {
                    ignored(name, *node, "true or false");
                }
            }
        }
        if ( const Node* node = object.find("mode") )
        {
            std::optional<LevelFogMode> mode{};
            if ( node->isString() )
            {
                const std::string word = lowerAscii(node->text);
                if ( word == "off" || word == "none" )
                {
                    mode = LevelFogMode::Off;
                }
                else if ( word == "linear" )
                {
                    mode = LevelFogMode::Linear;
                }
                else if ( word == "exp2" || word == "exp" )
                {
                    mode = LevelFogMode::Exp2;
                }
            }
            else if ( node->isNumber() && node->integer )
            {
                // The library hands the engine the integer narrowed to 32 bits.
                const auto narrowed = static_cast<std::int32_t>(static_cast<std::uint32_t>(node->integerBits));
                if ( narrowed >= 0 && narrowed <= 2 )
                {
                    mode = static_cast<LevelFogMode>(narrowed);
                }
            }
            if ( mode )
            {
                out.mode = mode;
            }
            else
            {
                ignored("mode", *node, "\"linear\", \"exp2\" or \"off\"");
            }
        }
        if ( const Node* node = object.find("color") )
        {
            const bool usable = node->isArray() && node->items.size() >= 3 && node->items[0].isNumber()
                && node->items[1].isNumber() && node->items[2].isNumber();
            if ( !usable )
            {
                ignored("color", *node, "an array of three numbers");
            }
            else
            {
                double r = node->items[0].number;
                double g = node->items[1].number;
                double b = node->items[2].number;
                const bool bytes = r > 1.0 || g > 1.0 || b > 1.0;
                const std::string child = path + "/color";
                if ( node->items.size() > 3 )
                {
                    add(LevelFogSeverity::Warning, "fogColorExtra",
                        "\"color\" has more than three numbers; the engine reads the first three", child, node->offset);
                }
                if ( r < 0.0 || g < 0.0 || b < 0.0 || (bytes && (r > 255.0 || g > 255.0 || b > 255.0)) )
                {
                    add(LevelFogSeverity::Warning, "fogValueClamped",
                        "a colour component is outside its scale and is clamped", child, node->offset);
                }
                if ( bytes && std::max({ r, g, b }) < 3.0 )
                {
                    add(LevelFogSeverity::Warning, "fogColorScale",
                        "a component above 1 puts all three on the 0 to 255 scale, where this colour is almost black",
                        child, node->offset);
                }
                if ( bytes )
                {
                    r /= 255.0;
                    g /= 255.0;
                    b /= 255.0;
                }
                out.color = LevelFogColor{ clampFloat(toFloat(r), 0.0f, 1.0f), clampFloat(toFloat(g), 0.0f, 1.0f),
                    clampFloat(toFloat(b), 0.0f, 1.0f) };
            }
        }
        const auto clamped = [&](const std::string_view name, const Node& node, const float kept)
        {
            add(LevelFogSeverity::Warning, "fogValueClamped",
                "\"" + std::string(name) + "\" is " + node.text + "; the engine uses " + formatFloat(kept),
                path + "/" + std::string(name), node.offset);
        };
        if ( const Node* node = object.find("start") )
        {
            if ( node->isNumber() )
            {
                out.start = fogStart(node->number);
                if ( node->number < -10000.0 || node->number > 10000.0 )
                {
                    clamped("start", *node, *out.start);
                }
            }
            else
            {
                ignored("start", *node, "a number");
            }
        }
        for ( const NumberRule& rule : numberRules() )
        {
            const Node* node = object.find(rule.name);
            if ( !node )
            {
                continue;
            }
            if ( !node->isNumber() )
            {
                ignored(rule.name, *node, "a number");
                continue;
            }
            const float kept = clampFloat(toFloat(node->number), rule.low, rule.high);
            out.*(rule.field) = kept;
            if ( node->number < static_cast<double>(rule.low) || node->number > static_cast<double>(rule.high) )
            {
                clamped(rule.name, *node, kept);
            }
        }
        return out;
    }

    void materials(const Node& entry, const std::string& path, const char* name, std::vector<std::string>& out)
    {
        const Node* list = entry.find(name);
        if ( !list )
        {
            return;
        }
        const std::string child = path + "/" + name;
        if ( !list->isArray() )
        {
            add(LevelFogSeverity::Error, "fogFieldIgnored",
                std::string("\"") + name + "\" must be an array of MAT file names; the engine ignores "
                    + describe(*list),
                child, list->offset);
            return;
        }
        std::set<std::string> names{};
        for ( const Node& item : list->items )
        {
            if ( !item.isString() )
            {
                add(LevelFogSeverity::Error, "fogFieldIgnored",
                    "a material must be a MAT file name in quotes; the engine ignores " + describe(item), child,
                    item.offset);
                continue;
            }
            const std::string key = baseNameLower(item.text);
            if ( holdsNul(item.text) )
            {
                add(LevelFogSeverity::Warning, "fogNameCutAtNul",
                    "this name holds a NUL character; the engine reads it only up to there, as \"" + key + "\"", child,
                    item.offset);
            }
            if ( key.empty() )
            {
                add(LevelFogSeverity::Error, "fogFieldIgnored", "an empty material name matches nothing", child,
                    item.offset);
                continue;
            }
            if ( readName(item.text).find_first_of("/\\") != std::string_view::npos )
            {
                add(LevelFogSeverity::Warning, "fogMaterialFolder",
                    "\"" + item.text + "\" is compared without its folder, as \"" + key + "\"", child, item.offset);
            }
            if ( !endsWith(key, ".mat") )
            {
                add(LevelFogSeverity::Error, "fogMaterialNotAFile",
                    "\"" + item.text + "\" never matches: the engine compares the whole file name, such as \"" + key
                        + ".mat\"",
                    child, item.offset);
            }
            names.insert(key);
        }
        out.assign(names.begin(), names.end());
    }

    LevelFogEntry entry(const Node& object, const std::string& path)
    {
        LevelFogEntry out{};
        repeats(object, path);
        strays(object, path,
            [](const std::string_view key) { return contains(kPatchFields, key) || contains(kEntryFields, key); },
            false);
        out.base = patch(object, path);

        if ( const Node* node = object.find("underwater") )
        {
            const std::string child = path + "/underwater";
            if ( node->isObject() )
            {
                repeats(*node, child);
                strays(*node, child, [](const std::string_view key) { return contains(kPatchFields, key); }, true);
                out.underwater = patch(*node, child);
            }
            else
            {
                add(LevelFogSeverity::Error, "fogFieldIgnored",
                    "\"underwater\" must be an object; the engine ignores " + describe(*node), child, node->offset);
            }
        }

        if ( const Node* node = object.find("heightZones") )
        {
            const std::string list = path + "/heightZones";
            if ( !node->isArray() )
            {
                add(LevelFogSeverity::Error, "fogFieldIgnored",
                    "\"heightZones\" must be an array; the engine ignores " + describe(*node), list, node->offset);
            }
            else
            {
                for ( std::size_t i = 0; i < node->items.size(); ++i )
                {
                    const Node& item = node->items[i];
                    const std::string child = list + "/" + std::to_string(i);
                    if ( !item.isObject() )
                    {
                        add(LevelFogSeverity::Error, "fogFieldIgnored",
                            "a height zone must be an object; the engine skips " + describe(item), child, item.offset);
                        continue;
                    }
                    repeats(item, child);
                    strays(item, child,
                        [](const std::string_view key)
                        {
                            return contains(kPatchFields, key) || contains(kZoneFields, key);
                        },
                        true);
                    LevelFogHeightZone zone{};
                    for ( const auto& [name, bound] : { std::pair{ "minZ", &LevelFogHeightZone::minZ },
                              std::pair{ "maxZ", &LevelFogHeightZone::maxZ } } )
                    {
                        if ( const Node* value = item.find(name) )
                        {
                            if ( value->isNumber() )
                            {
                                zone.*bound = toFloat(value->number);
                            }
                            else
                            {
                                add(LevelFogSeverity::Error, "fogFieldIgnored",
                                    std::string("\"") + name + "\" must be a number; the engine ignores "
                                        + describe(*value),
                                    child + "/" + name, value->offset);
                            }
                        }
                    }
                    if ( !zone.minZ && !zone.maxZ )
                    {
                        add(LevelFogSeverity::Error, "fogHeightZoneDropped",
                            "a height zone needs \"minZ\" or \"maxZ\"; the engine drops this one", child, item.offset);
                        continue;
                    }
                    zone.patch = patch(item, child);
                    if ( zone.minZ && zone.maxZ && *zone.minZ > *zone.maxZ )
                    {
                        add(LevelFogSeverity::Error, "fogHeightZoneEmpty",
                            "\"minZ\" is above \"maxZ\", so no camera height is in this zone", child, item.offset);
                    }
                    else if ( zone.patch.empty() )
                    {
                        add(LevelFogSeverity::Warning, "fogOverrideEmpty", "this height zone changes no fog field",
                            child, item.offset);
                    }
                    out.heightZones.push_back(std::move(zone));
                }
            }
        }

        if ( const Node* node = object.find("sectors") )
        {
            const std::string list = path + "/sectors";
            if ( !node->isObject() )
            {
                add(LevelFogSeverity::Error, "fogFieldIgnored",
                    "\"sectors\" must be an object; the engine ignores " + describe(*node), list, node->offset);
            }
            else
            {
                // The library hands the engine an object's members by key, compared byte by byte, each key once.
                std::map<std::string, std::size_t> ordered{};
                for ( std::size_t i = 0; i < node->keys.size(); ++i )
                {
                    ordered[node->keys[i]] = i;
                }
                repeats(*node, list);
                for ( const auto& [key, index] : ordered )
                {
                    const Node& item = node->items[index];
                    const std::string child = list + "/" + key;
                    if ( !item.isObject() )
                    {
                        add(LevelFogSeverity::Error, "fogFieldIgnored",
                            "a sector entry must be an object; the engine skips " + describe(item), child, item.offset);
                        continue;
                    }
                    const auto range = parseLevelFogSectorKey(key);
                    if ( !range )
                    {
                        add(LevelFogSeverity::Error, "fogSectorKeyDropped",
                            "the engine cannot read \"" + key
                                + "\" and drops the entry: write one sector as \"6\" or a run as \"4-9\"",
                            child, node->keyOffsets[index]);
                        continue;
                    }
                    const std::string plain = range->first == range->second ? std::to_string(range->first)
                        : std::to_string(range->first) + "-" + std::to_string(range->second);
                    if ( plain != key )
                    {
                        add(LevelFogSeverity::Warning, "fogSectorKeySpelling",
                            "\"" + key + "\" is read as \"" + plain + "\"; write it that way", child,
                            node->keyOffsets[index]);
                    }
                    repeats(item, child);
                    strays(item, child, [](const std::string_view name) { return contains(kPatchFields, name); },
                        true);
                    LevelFogSectorOverride entryOverride{ key, range->first, range->second, patch(item, child) };
                    if ( entryOverride.patch.empty() )
                    {
                        add(LevelFogSeverity::Warning, "fogOverrideEmpty", "this sector entry changes no fog field",
                            child, item.offset);
                    }
                    out.sectors.push_back(std::move(entryOverride));
                }
                sectorOverlaps(out, list, node->offset);
            }
        }

        materials(object, path, "skyMaterials", out.skyMaterials);
        materials(object, path, "excludeMaterials", out.excludeMaterials);
        for ( const std::string& name : out.skyMaterials )
        {
            if ( std::binary_search(out.excludeMaterials.begin(), out.excludeMaterials.end(), name) )
            {
                add(LevelFogSeverity::Warning, "fogMaterialInBothLists",
                    "\"" + name + "\" is in both material lists; the engine leaves it out of the fog", path,
                    object.offset);
            }
        }
        meaning(out, path, object.offset);
        return out;
    }

    void document(const Node& root)
    {
        repeats(root, "");
        for ( std::size_t i = 0; i < root.keys.size(); ++i )
        {
            const std::string& key = root.keys[i];
            if ( key != "schemaVersion" && key != "levels" && !isRemark(key) )
            {
                add(LevelFogSeverity::Warning, "fogUnknownField", "the engine does not read \"" + key + "\"", key,
                    root.keyOffsets[i]);
            }
        }
        const Node* version = root.find("schemaVersion");
        if ( !version )
        {
            add(LevelFogSeverity::Warning, "fogSchemaVersionMissing",
                "add \"schemaVersion\": 1; a later engine may need it to read this file", "", root.offset);
        }
        else if ( !(version->isNumber() && version->integer && version->integerBits == 1) )
        {
            add(LevelFogSeverity::Error, "fogFileIgnored",
                "\"schemaVersion\" must be the whole number 1; the engine ignores the file", "schemaVersion",
                version->offset);
            return;
        }
        const Node* levels = root.find("levels");
        if ( !levels || !levels->isObject() )
        {
            add(LevelFogSeverity::Error, "fogFileIgnored",
                "the file needs a \"levels\" object that maps JKL file names to fog; the engine ignores it without one",
                "levels", levels ? levels->offset : root.offset);
            return;
        }
        std::map<std::string, std::size_t> ordered{};
        for ( std::size_t i = 0; i < levels->keys.size(); ++i )
        {
            ordered[levels->keys[i]] = i;
        }
        repeats(*levels, "levels");
        std::map<std::string, std::string> takenBy{};
        for ( const auto& [name, index] : ordered )
        {
            const Node& item = levels->items[index];
            const std::string path = "levels/" + name;
            if ( !item.isObject() )
            {
                add(LevelFogSeverity::Error, "fogFieldIgnored",
                    "a level's fog must be an object; the engine skips " + describe(item), path, item.offset);
                continue;
            }
            const std::string key = levelFogLevelKey(name);
            if ( holdsNul(name) )
            {
                add(LevelFogSeverity::Warning, "fogNameCutAtNul",
                    "this name holds a NUL character; the engine reads it only up to there, as \"" + key + "\"", path,
                    levels->keyOffsets[index]);
            }
            if ( key.empty() )
            {
                add(LevelFogSeverity::Error, "fogFieldIgnored", "the engine skips a level without a file name", path,
                    levels->keyOffsets[index]);
                continue;
            }
            if ( readName(name).find_first_of("/\\") != std::string_view::npos )
            {
                add(LevelFogSeverity::Warning, "fogLevelKeyFolder",
                    "\"" + name + "\" is looked up without its folder, as \"" + key + "\"", path,
                    levels->keyOffsets[index]);
            }
            if ( !endsWith(key, ".jkl") )
            {
                add(LevelFogSeverity::Warning, "fogLevelKeyNotJkl",
                    "the engine looks a level up by its JKL file name with the extension; \"" + name
                        + "\" matches no JKL file",
                    path, levels->keyOffsets[index]);
            }
            if ( const auto [previous, fresh] = takenBy.emplace(key, name); !fresh )
            {
                add(LevelFogSeverity::Error, "fogLevelKeyRepeated",
                    "\"" + previous->second + "\" and \"" + name
                        + "\" are the same level to the engine; it keeps this one and drops the other",
                    path, levels->keyOffsets[index]);
                previous->second = name;
            }
            document_.levels[key] = entry(item, path);
        }
        document_.loads = !document_.levels.empty();
        if ( !document_.loads )
        {
            add(LevelFogSeverity::Error, "fogFileIgnored", "the file holds no level the engine can use", "levels",
                levels->offset);
        }
    }

private:
    static bool sameField(const LevelFogPatch& a, const LevelFogPatch& b) noexcept
    {
        return (a.enabled && b.enabled && a.enabled != b.enabled) || (a.mode && b.mode && a.mode != b.mode)
            || (a.radial && b.radial && a.radial != b.radial) || (a.color && b.color && a.color != b.color)
            || (a.start && b.start && a.start != b.start) || (a.end && b.end && a.end != b.end)
            || (a.density && b.density && a.density != b.density)
            || (a.maxOpacity && b.maxOpacity && a.maxOpacity != b.maxOpacity)
            || (a.skyFogFactor && b.skyFogFactor && a.skyFogFactor != b.skyFogFactor)
            || (a.emissiveAttenuation && b.emissiveAttenuation && a.emissiveAttenuation != b.emissiveAttenuation)
            || (a.transitionSec && b.transitionSec && a.transitionSec != b.transitionSec);
    }

    void sectorOverlaps(const LevelFogEntry& entry, const std::string& path, const std::size_t offset)
    {
        for ( std::size_t later = 0; later < entry.sectors.size(); ++later )
        {
            const LevelFogSectorOverride& b = entry.sectors[later];
            for ( std::size_t earlier = 0; earlier < later; ++earlier )
            {
                const LevelFogSectorOverride& a = entry.sectors[earlier];
                const bool singleA = a.first == a.last;
                const bool singleB = b.first == b.last;
                if ( singleA != singleB || a.last < b.first || b.last < a.first )
                {
                    // A single sector inside a run is the intended way to make an exception.
                    continue;
                }
                if ( singleA )
                {
                    add(LevelFogSeverity::Error, "fogSectorRepeated",
                        "\"" + a.key + "\" and \"" + b.key + "\" are the same sector; the engine keeps \"" + b.key
                            + "\" and drops the other",
                        path + "/" + b.key, offset);
                    continue;
                }
                const std::string shared = std::to_string(std::max(a.first, b.first)) + " to "
                    + std::to_string(std::min(a.last, b.last));
                add(sameField(a.patch, b.patch) ? LevelFogSeverity::Warning : LevelFogSeverity::Note,
                    "fogSectorRangesOverlap",
                    "sectors " + shared + " are in both \"" + a.key + "\" and \"" + b.key + "\"; the engine applies \""
                        + a.key + "\" first and \"" + b.key
                        + "\" over it, in the order of the keys as text, not as numbers",
                    path + "/" + b.key, offset);
            }
        }
    }

    // Whether a set of fields is written to bring fog on.
    static bool wantsFog(const LevelFogPatch& patch) noexcept
    {
        if ( patch.enabled == false || patch.mode == LevelFogMode::Off )
        {
            return false;
        }
        return patch.mode || patch.color || patch.start || patch.end || patch.density || patch.maxOpacity;
    }

    void shape(const LevelFogState& state, const LevelFogPatch& base, const LevelFogPatch* over,
        const std::string& path,
        const std::size_t offset)
    {
        if ( !state.enabled )
        {
            return;
        }
        const auto authored = [&](std::optional<float> LevelFogPatch::* field, const float fallback)
        {
            if ( over && over->*field )
            {
                return *(over->*field);
            }
            return base.*field ? *(base.*field) : fallback;
        };
        const auto sets = [&](std::optional<float> LevelFogPatch::* field)
        {
            return over ? static_cast<bool>(over->*field) : static_cast<bool>(base.*field);
        };
        if ( state.mode == LevelFogMode::Linear )
        {
            const float start = authored(&LevelFogPatch::start, 2.0f);
            const float end = authored(&LevelFogPatch::end, 24.0f);
            if ( end <= start )
            {
                add(LevelFogSeverity::Error, "fogEndNotAfterStart",
                    "\"end\" (" + formatFloat(end) + ") is not past \"start\" (" + formatFloat(start)
                        + "); the engine moves it just past the start, which draws a wall of fog there",
                    path, offset);
            }
            if ( sets(&LevelFogPatch::density) )
            {
                add(LevelFogSeverity::Note, "fogFieldUnusedByMode", "linear fog does not use \"density\"",
                    path + "/density", offset);
            }
        }
        else if ( state.mode == LevelFogMode::Exp2 )
        {
            if ( state.density <= 0.0f )
            {
                add(LevelFogSeverity::Error, "fogDensityZero", "exp2 fog with a \"density\" of 0 draws no fog", path,
                    offset);
            }
            if ( sets(&LevelFogPatch::end) )
            {
                add(LevelFogSeverity::Note, "fogFieldUnusedByMode", "exp2 fog does not use \"end\"", path + "/end",
                    offset);
            }
        }
        if ( state.maxOpacity <= 0.0f && state.skyFogFactor <= 0.0f )
        {
            add(LevelFogSeverity::Warning, "fogInvisible",
                "with \"maxOpacity\" 0 and \"skyFogFactor\" 0 this fog changes no pixel", path, offset);
        }
    }

    void meaning(const LevelFogEntry& entry, const std::string& path, const std::size_t offset)
    {
        LevelFogEntry alone{};
        alone.base = entry.base;
        const LevelFogState base = evaluateLevelFog(alone, -1, false, 0.0f);
        shape(base, entry.base, nullptr, path, offset);
        const auto over = [&](const LevelFogPatch& patch, const std::string& child)
        {
            LevelFogEntry with = alone;
            with.underwater = patch;
            const LevelFogState state = evaluateLevelFog(with, -1, true, 0.0f);
            if ( !state.enabled && wantsFog(patch) )
            {
                // The level's own entry is off. Fog comes back only with both of these.
                const bool needsEnabled = patch.enabled != true;
                const bool needsMode = entry.base.mode == LevelFogMode::Off && !patch.mode;
                add(LevelFogSeverity::Error, "fogOverrideStaysOff",
                    std::string("the level's own entry turns fog off, and these fields do not turn it back on: add ")
                        + (needsEnabled ? "\"enabled\": true" : "") + (needsEnabled && needsMode ? " and " : "")
                        + (needsMode ? "a \"mode\"" : ""),
                    child, offset);
            }
            shape(state, entry.base, &patch, child, offset);
        };
        if ( entry.underwater )
        {
            over(*entry.underwater, path + "/underwater");
        }
        for ( std::size_t i = 0; i < entry.heightZones.size(); ++i )
        {
            over(entry.heightZones[i].patch, path + "/heightZones/" + std::to_string(i));
        }
        for ( const LevelFogSectorOverride& sector : entry.sectors )
        {
            over(sector.patch, path + "/sectors/" + sector.key);
        }
    }

    std::string_view text_{};
    LevelFogDocument& document_;
};

// One field of a patch laid over the same field of a state, when the patch has it.
template <typename Value>
void applyField(Value& into, const std::optional<Value>& from) noexcept
{
    if ( from )
    {
        into = *from;
    }
}

void applyPatch(LevelFogState& state, const LevelFogPatch& patch) noexcept
{
    applyField(state.enabled, patch.enabled);
    applyField(state.mode, patch.mode);
    applyField(state.radial, patch.radial);
    applyField(state.color, patch.color);
    applyField(state.start, patch.start);
    applyField(state.end, patch.end);
    applyField(state.density, patch.density);
    applyField(state.maxOpacity, patch.maxOpacity);
    applyField(state.skyFogFactor, patch.skyFogFactor);
    applyField(state.emissiveAttenuation, patch.emissiveAttenuation);
    applyField(state.transitionSec, patch.transitionSec);
}

// ---------------------------------------------------------------------------
// Writing.
// ---------------------------------------------------------------------------

Node makeNumber(std::string written)
{
    Node node{};
    node.kind = Node::Kind::Number;
    node.text = std::move(written);
    return node;
}

Node makeString(std::string value)
{
    Node node{};
    node.kind = Node::Kind::String;
    node.text = std::move(value);
    return node;
}

Node makeBool(const bool value)
{
    Node node{};
    node.kind = Node::Kind::Bool;
    node.boolean = value;
    return node;
}

Node makeObject()
{
    Node node{};
    node.kind = Node::Kind::Object;
    return node;
}

Node makeArray()
{
    Node node{};
    node.kind = Node::Kind::Array;
    return node;
}

void member(Node& object, std::string key, Node value)
{
    object.keys.push_back(std::move(key));
    object.keyOffsets.push_back(0);
    object.items.push_back(std::move(value));
}

Node colorNode(const LevelFogColor& color)
{
    Node list = makeArray();
    const std::array<float, 3> parts{ color.r, color.g, color.b };
    // Whole 0..255 values are easier to read. The engine takes that scale only when a component is above 1.
    std::array<int, 3> bytes{};
    bool whole = true;
    for ( std::size_t i = 0; i < 3; ++i )
    {
        bytes[i] = static_cast<int>(std::lround(static_cast<double>(parts[i]) * 255.0));
        whole = whole && clampFloat(toFloat(static_cast<double>(bytes[i]) / 255.0), 0.0f, 1.0f) == parts[i];
    }
    if ( whole && *std::max_element(bytes.begin(), bytes.end()) > 1 )
    {
        for ( const int byte : bytes )
        {
            list.items.push_back(makeNumber(std::to_string(byte)));
        }
    }
    else
    {
        for ( const float part : parts )
        {
            list.items.push_back(makeNumber(formatFloat(part)));
        }
    }
    return list;
}

void patchMembers(Node& object, const LevelFogPatch& patch)
{
    const auto flag = [&object](const char* name, const std::optional<bool>& value)
    {
        if ( value )
        {
            member(object, name, makeBool(*value));
        }
    };
    const auto number = [&object](const char* name, const std::optional<float>& value)
    {
        if ( value )
        {
            member(object, name, makeNumber(formatFloat(*value)));
        }
    };
    flag("enabled", patch.enabled);
    if ( patch.mode )
    {
        member(object, "mode", makeString(std::string(levelFogModeName(*patch.mode))));
    }
    flag("radial", patch.radial);
    if ( patch.color )
    {
        member(object, "color", colorNode(*patch.color));
    }
    number("start", patch.start);
    number("end", patch.end);
    number("density", patch.density);
    number("maxOpacity", patch.maxOpacity);
    number("skyFogFactor", patch.skyFogFactor);
    number("emissiveAttenuation", patch.emissiveAttenuation);
    number("transitionSec", patch.transitionSec);
}

Node entryNode(const LevelFogEntry& entry)
{
    Node object = makeObject();
    patchMembers(object, entry.base);
    for ( const auto& [name, names] : { std::pair{ "skyMaterials", &entry.skyMaterials },
              std::pair{ "excludeMaterials", &entry.excludeMaterials } } )
    {
        if ( !names->empty() )
        {
            Node list = makeArray();
            for ( const std::string& material : *names )
            {
                list.items.push_back(makeString(material));
            }
            member(object, name, std::move(list));
        }
    }
    if ( !entry.heightZones.empty() )
    {
        Node list = makeArray();
        for ( const LevelFogHeightZone& zone : entry.heightZones )
        {
            Node item = makeObject();
            if ( zone.minZ )
            {
                member(item, "minZ", makeNumber(formatFloat(*zone.minZ)));
            }
            if ( zone.maxZ )
            {
                member(item, "maxZ", makeNumber(formatFloat(*zone.maxZ)));
            }
            patchMembers(item, zone.patch);
            list.items.push_back(std::move(item));
        }
        member(object, "heightZones", std::move(list));
    }
    if ( !entry.sectors.empty() )
    {
        Node map = makeObject();
        for ( const LevelFogSectorOverride& sector : entry.sectors )
        {
            Node item = makeObject();
            patchMembers(item, sector.patch);
            member(map, sector.key, std::move(item));
        }
        member(object, "sectors", std::move(map));
    }
    if ( entry.underwater )
    {
        Node item = makeObject();
        patchMembers(item, *entry.underwater);
        member(object, "underwater", std::move(item));
    }
    return object;
}

void writeString(std::string& out, const std::string_view text)
{
    static constexpr char kHex[] = "0123456789abcdef";
    out.push_back('"');
    for ( const char raw : text )
    {
        const auto c = static_cast<unsigned char>(raw);
        switch ( c )
        {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if ( c < 0x20 )
                {
                    out += "\\u00";
                    out.push_back(kHex[c >> 4]);
                    out.push_back(kHex[c & 0xF]);
                }
                else
                {
                    out.push_back(raw);
                }
        }
    }
    out.push_back('"');
}

bool scalarsOnly(const Node& array) noexcept
{
    return std::none_of(array.items.begin(), array.items.end(),
        [](const Node& item) { return item.isArray() || item.isObject(); });
}

void writeNode(std::string& out, const Node& node, const std::size_t indent)
{
    const auto pad = [&out](const std::size_t depth) { out.append(depth * 2, ' '); };
    if ( node.skimmed )
    {
        out += node.text;
        return;
    }
    switch ( node.kind )
    {
        case Node::Kind::Null: out += "null"; return;
        case Node::Kind::Bool: out += node.boolean ? "true" : "false"; return;
        case Node::Kind::Number: out += node.text; return;
        case Node::Kind::String: writeString(out, node.text); return;
        case Node::Kind::Array:
            if ( node.items.empty() )
            {
                out += "[]";
                return;
            }
            if ( scalarsOnly(node) )
            {
                out.push_back('[');
                for ( std::size_t i = 0; i < node.items.size(); ++i )
                {
                    out += i == 0 ? "" : ", ";
                    writeNode(out, node.items[i], indent);
                }
                out.push_back(']');
                return;
            }
            out += "[\n";
            for ( std::size_t i = 0; i < node.items.size(); ++i )
            {
                pad(indent + 1);
                writeNode(out, node.items[i], indent + 1);
                out += i + 1 < node.items.size() ? ",\n" : "\n";
            }
            pad(indent);
            out.push_back(']');
            return;
        case Node::Kind::Object:
            if ( node.items.empty() )
            {
                out += "{}";
                return;
            }
            out += "{\n";
            for ( std::size_t i = 0; i < node.items.size(); ++i )
            {
                pad(indent + 1);
                writeString(out, node.keys[i]);
                out += ": ";
                writeNode(out, node.items[i], indent + 1);
                out += i + 1 < node.items.size() ? ",\n" : "\n";
            }
            pad(indent);
            out.push_back('}');
            return;
    }
}

std::size_t countKey(const Node& object, const std::string_view key) noexcept
{
    return static_cast<std::size_t>(std::count(object.keys.begin(), object.keys.end(), key));
}

LevelFogWrite refuseWrite(std::string code, std::string message)
{
    LevelFogWrite out{};
    out.errorCode = std::move(code);
    out.error = std::move(message);
    return out;
}

// The text of a whole file. The engine must read back exactly what was asked for, which `asWritten` decides.
template <typename AsWritten>
LevelFogWrite writeRoot(const Node& root, const AsWritten& asWritten)
{
    LevelFogWrite out{};
    writeNode(out.text, root, 0);
    out.text.push_back('\n');
    if ( out.text.size() > kLevelFogMaxFileBytes )
    {
        return refuseWrite("fogFileTooLarge", "the file would be larger than 4 MiB; the engine would ignore it");
    }
    const LevelFogDocument read = readLevelFogDocument(out.text);
    if ( !read.loads || !asWritten(read) )
    {
        return refuseWrite("fogWriteMismatch",
            "the engine would not read this fog back as written; the entry holds a value it cannot keep");
    }
    out.ok = true;
    return out;
}

LevelFogBuild refuseBuild(std::string code, std::string message)
{
    LevelFogBuild out{};
    out.errorCode = std::move(code);
    out.error = std::move(message);
    return out;
}

// The first value of a request's fields that the engine would not keep as written.
std::optional<std::string> outOfRange(const LevelFogPatch& patch)
{
    const auto outside = [](const std::optional<float>& value, const float low, const float high)
    {
        return value && !(std::isfinite(*value) && *value >= low && *value <= high);
    };
    if ( outside(patch.start, -10000.0f, 10000.0f) )
    {
        return "start must be from -10000 to 10000";
    }
    for ( const NumberRule& rule : numberRules() )
    {
        if ( outside(patch.*(rule.field), rule.low, rule.high) )
        {
            return std::string(rule.name) + " must be from " + formatFloat(rule.low) + " to " + formatFloat(rule.high);
        }
    }
    if ( patch.color )
    {
        for ( const float part : { patch.color->r, patch.color->g, patch.color->b } )
        {
            if ( !(std::isfinite(part) && part >= 0.0f && part <= 1.0f) )
            {
                return "a colour component must be from 0 to 1";
            }
        }
    }
    return std::nullopt;
}

} // namespace

bool LevelFogPatch::empty() const noexcept
{
    return *this == LevelFogPatch{};
}

std::size_t LevelFogDocument::count(const LevelFogSeverity severity) const noexcept
{
    return static_cast<std::size_t>(std::count_if(diagnostics.begin(), diagnostics.end(),
        [severity](const LevelFogDiagnostic& diagnostic) { return diagnostic.severity == severity; }));
}

std::size_t LevelFogAudit::count(const LevelFogSeverity severity) const noexcept
{
    return static_cast<std::size_t>(std::count_if(diagnostics.begin(), diagnostics.end(),
        [severity](const LevelFogDiagnostic& diagnostic) { return diagnostic.severity == severity; }));
}

std::string_view levelFogSeverityName(const LevelFogSeverity severity) noexcept
{
    switch ( severity )
    {
        case LevelFogSeverity::Error: return "error";
        case LevelFogSeverity::Warning: return "warning";
        case LevelFogSeverity::Note: return "note";
    }
    return "note";
}

std::string_view levelFogModeName(const LevelFogMode mode) noexcept
{
    switch ( mode )
    {
        case LevelFogMode::Off: return "off";
        case LevelFogMode::Linear: return "linear";
        case LevelFogMode::Exp2: return "exp2";
    }
    return "off";
}

std::string levelFogLevelKey(const std::string_view levelFileName)
{
    return baseNameLower(levelFileName);
}

std::optional<std::pair<std::int32_t, std::int32_t>> parseLevelFogSectorKey(const std::string_view key)
{
    // std::stoi as the engine calls it: blanks, an optional sign, digits, and nothing after them.
    const auto whole = [](const std::string_view text) -> std::optional<std::int32_t>
    {
        std::size_t at = 0;
        while ( at < text.size()
            && (text[at] == ' ' || text[at] == '\t' || text[at] == '\n' || text[at] == '\v' || text[at] == '\f'
                || text[at] == '\r') )
        {
            ++at;
        }
        bool negative = false;
        if ( at < text.size() && (text[at] == '+' || text[at] == '-') )
        {
            negative = text[at] == '-';
            ++at;
        }
        if ( at >= text.size() )
        {
            return std::nullopt;
        }
        std::int64_t value = 0;
        for ( ; at < text.size(); ++at )
        {
            if ( text[at] < '0' || text[at] > '9' )
            {
                return std::nullopt;
            }
            value = value * 10 + (text[at] - '0');
            if ( value > static_cast<std::int64_t>(std::numeric_limits<std::int32_t>::max()) + 1 )
            {
                return std::nullopt;
            }
        }
        value = negative ? -value : value;
        if ( value < 0 || value > std::numeric_limits<std::int32_t>::max() )
        {
            return std::nullopt;
        }
        return static_cast<std::int32_t>(value);
    };
    if ( key.empty() )
    {
        return std::nullopt;
    }
    const std::size_t dash = key.find('-');
    if ( dash == std::string_view::npos )
    {
        const auto single = whole(key);
        return single ? std::optional{ std::pair{ *single, *single } } : std::nullopt;
    }
    const auto low = whole(key.substr(0, dash));
    const auto high = whole(key.substr(dash + 1));
    if ( !low || !high || *high < *low )
    {
        return std::nullopt;
    }
    return std::pair{ *low, *high };
}

LevelFogDocument readLevelFogDocument(const std::string_view text)
{
    LevelFogDocument document{};
    const auto ignored = [&document](std::string code, std::string message, const std::size_t line)
    {
        document.diagnostics.push_back({ LevelFogSeverity::Error, std::move(code), std::move(message), "", line });
    };
    if ( text.empty() )
    {
        ignored("fogFileIgnored", "the file is empty; the engine ignores it", 0);
        return document;
    }
    if ( text.size() > kLevelFogMaxFileBytes )
    {
        ignored("fogFileIgnored", "the file is larger than 4 MiB; the engine ignores it", 0);
        return document;
    }
    Node root{};
    JsonReader json(text);
    if ( !json.read(root) )
    {
        ignored("fogJsonInvalid", "the engine cannot read the file as JSON and ignores it: " + json.error(),
            lineOf(text, json.errorOffset()));
        return document;
    }
    if ( !root.isObject() )
    {
        ignored("fogFileIgnored", "the file must be a JSON object; the engine ignores it", lineOf(text, root.offset));
        return document;
    }
    Reader reader(text, document);
    reader.document(root);
    if ( !document.loads )
    {
        document.levels.clear();
    }
    return document;
}

LevelFogState evaluateLevelFog(const LevelFogEntry& entry, const std::int32_t sector, const bool underwater,
    const float cameraZ) noexcept
{
    // The engine's defaults, with fog on because the level has an entry.
    LevelFogState state{};
    state.enabled = true;
    state.mode = LevelFogMode::Linear;
    state.radial = true;
    state.start = 2.0f;
    state.end = 24.0f;
    state.density = 0.05f;
    state.maxOpacity = 1.0f;
    state.skyFogFactor = 0.0f;
    state.emissiveAttenuation = 0.75f;
    state.transitionSec = 0.4f;
    applyPatch(state, entry.base);
    if ( state.mode == LevelFogMode::Off )
    {
        state.enabled = false;
    }
    for ( const LevelFogHeightZone& zone : entry.heightZones )
    {
        if ( (!zone.minZ || cameraZ >= *zone.minZ) && (!zone.maxZ || cameraZ <= *zone.maxZ) )
        {
            applyPatch(state, zone.patch);
        }
    }
    if ( sector >= 0 )
    {
        const LevelFogSectorOverride* exact = nullptr;
        for ( const LevelFogSectorOverride& item : entry.sectors )
        {
            if ( item.first == item.last )
            {
                exact = item.first == sector ? &item : exact;
            }
            else if ( sector >= item.first && sector <= item.last )
            {
                applyPatch(state, item.patch);
            }
        }
        if ( exact )
        {
            applyPatch(state, exact->patch);
        }
    }
    if ( underwater && entry.underwater )
    {
        applyPatch(state, *entry.underwater);
    }

    LevelFogState out{};
    out.enabled = state.enabled && state.mode != LevelFogMode::Off;
    out.mode = out.enabled ? state.mode : LevelFogMode::Off;
    out.radial = state.radial;
    out.color = { clampFloat(state.color.r, 0.0f, 1.0f), clampFloat(state.color.g, 0.0f, 1.0f),
        clampFloat(state.color.b, 0.0f, 1.0f) };
    out.start = fogStart(static_cast<double>(state.start));
    out.end = std::max(out.start + 0.001f, clampFloat(state.end, 0.001f, 10000.0f));
    out.density = clampFloat(state.density, 0.0f, 10.0f);
    out.maxOpacity = clampFloat(state.maxOpacity, 0.0f, 1.0f);
    out.skyFogFactor = clampFloat(state.skyFogFactor, 0.0f, 1.0f);
    out.emissiveAttenuation = clampFloat(state.emissiveAttenuation, 0.0f, 1.0f);
    out.transitionSec = clampFloat(state.transitionSec, 0.0f, 10.0f);
    return out;
}

float levelFogFactor(const LevelFogState& state, const float distance) noexcept
{
    if ( !state.enabled || !std::isfinite(distance) )
    {
        return 0.0f;
    }
    float factor = 0.0f;
    if ( state.mode == LevelFogMode::Linear )
    {
        factor = std::clamp((distance - state.start) * (1.0f / (state.end - state.start)), 0.0f, 1.0f);
    }
    else if ( state.mode == LevelFogMode::Exp2 )
    {
        const float depth = std::max(distance - state.start, 0.0f) * state.density;
        factor = 1.0f - std::exp(-(depth * depth));
    }
    return std::min(factor, state.maxOpacity);
}

LevelFogSurface levelFogSurface(const LevelFogEntry& entry, const std::string_view material, const bool skySurface)
{
    const std::string name = baseNameLower(material);
    if ( std::binary_search(entry.excludeMaterials.begin(), entry.excludeMaterials.end(), name) )
    {
        return LevelFogSurface::Exempt;
    }
    return skySurface || std::binary_search(entry.skyMaterials.begin(), entry.skyMaterials.end(), name)
        ? LevelFogSurface::Sky
        : LevelFogSurface::Normal;
}

float levelFogFactor(const LevelFogState& state, const float distance, const LevelFogSurface surface) noexcept
{
    if ( !state.enabled || surface == LevelFogSurface::Exempt )
    {
        return 0.0f;
    }
    return surface == LevelFogSurface::Sky ? state.skyFogFactor : levelFogFactor(state, distance);
}

std::optional<float> levelFogDistanceForFactor(const LevelFogState& state, const float factor) noexcept
{
    if ( !state.enabled || !(factor > 0.0f) || factor > state.maxOpacity || factor > 1.0f )
    {
        return std::nullopt;
    }
    if ( state.mode == LevelFogMode::Linear )
    {
        return std::max(0.0f, state.start + factor * (state.end - state.start));
    }
    if ( state.mode == LevelFogMode::Exp2 && state.density > 0.0f && factor < 1.0f )
    {
        return std::max(0.0f, state.start + std::sqrt(-std::log(1.0f - factor)) / state.density);
    }
    return std::nullopt;
}

LevelFogAudit auditLevelFog(const Level& level, const LevelFogEntry& entry, const LevelFogAuditOptions& options)
{
    LevelFogAudit audit{};
    const auto add = [&audit](const LevelFogSeverity severity, std::string code, std::string message,
                         std::string path = {})
    {
        audit.diagnostics.push_back({ severity, std::move(code), std::move(message), std::move(path), 0 });
    };
    const auto sectorCount = static_cast<std::int64_t>(level.sectors.size());

    for ( const LevelFogSectorOverride& item : entry.sectors )
    {
        if ( item.first >= sectorCount )
        {
            add(LevelFogSeverity::Error, "fogSectorMissing",
                "the level has " + std::to_string(sectorCount) + " sectors, numbered from 0; \"" + item.key
                    + "\" never applies",
                "sectors/" + item.key);
        }
        else if ( item.last >= sectorCount )
        {
            add(LevelFogSeverity::Warning, "fogSectorMissing",
                "the level has " + std::to_string(sectorCount) + " sectors, numbered from 0; \"" + item.key
                    + "\" runs past the last one",
                "sectors/" + item.key);
        }
    }

    // What the level holds.
    std::set<std::string> worldMaterials{};
    double levelLow = std::numeric_limits<double>::infinity();
    double levelHigh = -std::numeric_limits<double>::infinity();
    struct Extent
    {
        double low{};
        double high{};
        bool usable{};
    };
    std::vector<Extent> extents(level.sectors.size());
    for ( std::size_t i = 0; i < level.sectors.size(); ++i )
    {
        const Sector& sector = level.sectors[i];
        audit.underwaterSectors += (sector.flags & SECF_Underwater) != 0 ? 1 : 0;
        Extent& extent = extents[i];
        extent.low = std::numeric_limits<double>::infinity();
        extent.high = -std::numeric_limits<double>::infinity();
        for ( const Vertex& vertex : sector.vertices )
        {
            if ( std::isfinite(vertex.z) )
            {
                extent.low = std::min(extent.low, vertex.z);
                extent.high = std::max(extent.high, vertex.z);
                extent.usable = true;
            }
        }
        if ( extent.usable )
        {
            levelLow = std::min(levelLow, extent.low);
            levelHigh = std::max(levelHigh, extent.high);
        }
        for ( const Surface& surface : sector.surfaces )
        {
            audit.usesSkySurfaces = audit.usesSkySurfaces
                || (surface.surfaceFlags & (SF_SkyHorizon | SF_SkyCeiling)) != 0;
            if ( !surface.material.empty() )
            {
                worldMaterials.insert(baseNameLower(surface.material));
            }
        }
    }

    for ( const auto& [list, names] : { std::pair{ "skyMaterials", &entry.skyMaterials },
              std::pair{ "excludeMaterials", &entry.excludeMaterials } } )
    {
        for ( const std::string& name : *names )
        {
            if ( !worldMaterials.contains(name) )
            {
                add(LevelFogSeverity::Note, "fogMaterialNotOnWorld",
                    "no surface of the level's sectors uses \"" + name + "\"; it only matters when a model uses it",
                    list);
            }
        }
    }

    for ( std::size_t i = 0; i < entry.heightZones.size(); ++i )
    {
        const LevelFogHeightZone& zone = entry.heightZones[i];
        if ( std::isfinite(levelLow)
            && ((zone.minZ && static_cast<double>(*zone.minZ) > levelHigh)
                || (zone.maxZ && static_cast<double>(*zone.maxZ) < levelLow)) )
        {
            add(LevelFogSeverity::Warning, "fogHeightZoneOutsideLevel",
                "the level reaches from Z " + formatFloat(toFloat(levelLow)) + " to " + formatFloat(toFloat(levelHigh))
                    + "; no camera inside it is in this height zone",
                "heightZones/" + std::to_string(i));
        }
    }

    // Each sector's fog.
    const auto stateAt = [&](const std::size_t index, const double z)
    {
        return evaluateLevelFog(entry, static_cast<std::int32_t>(index),
            (level.sectors[index].flags & SECF_Underwater) != 0, toFloat(z));
    };
    // Two states draw the same picture: fog off on both, or the same fog whatever time it takes to arrive.
    // Two fogs that are off are the same fog whatever else they hold.
    const auto sameFog = [](const LevelFogState& a, const LevelFogState& b) noexcept
    {
        return (!a.enabled && !b.enabled) || a == b;
    };
    // The same picture: the blend time does not show once the fog has arrived.
    const auto sameLook = [&sameFog](LevelFogState a, LevelFogState b) noexcept
    {
        a.transitionSec = 0.0f;
        b.transitionSec = 0.0f;
        return sameFog(a, b);
    };
    std::vector<LevelFogState> distinct{};
    bool anySkyFog = false;
    bool anyFog = false;
    audit.sectors.reserve(level.sectors.size());
    for ( std::size_t i = 0; i < level.sectors.size(); ++i )
    {
        const Extent& extent = extents[i];
        const double middle = extent.usable ? (extent.low + extent.high) / 2.0 : 0.0;
        LevelFogSectorState row{};
        row.sector = static_cast<std::int32_t>(i);
        row.underwater = (level.sectors[i].flags & SECF_Underwater) != 0;
        row.state = stateAt(i, middle);
        if ( extent.usable )
        {
            std::vector<double> heights{ extent.low, extent.high };
            for ( const LevelFogHeightZone& zone : entry.heightZones )
            {
                for ( const std::optional<float>& bound : { zone.minZ, zone.maxZ } )
                {
                    if ( !bound || static_cast<double>(*bound) < extent.low
                        || static_cast<double>(*bound) > extent.high )
                    {
                        continue;
                    }
                    // Just under the bound, on it and just over it.
                    constexpr float kFar = std::numeric_limits<float>::infinity();
                    heights.push_back(static_cast<double>(std::nextafter(*bound, -kFar)));
                    heights.push_back(static_cast<double>(*bound));
                    heights.push_back(static_cast<double>(std::nextafter(*bound, kFar)));
                }
            }
            for ( const double height : heights )
            {
                row.variesWithHeight = row.variesWithHeight
                    || (height >= extent.low && height <= extent.high && !sameLook(stateAt(i, height), row.state));
            }
        }
        const bool fogged = row.state.enabled && (row.state.maxOpacity > 0.0f || row.state.skyFogFactor > 0.0f);
        audit.foggedSectors += fogged ? 1 : 0;
        anyFog = anyFog || fogged;
        anySkyFog = anySkyFog || (row.state.enabled && row.state.skyFogFactor > 0.0f);
        if ( std::none_of(distinct.begin(), distinct.end(),
                 [&](const LevelFogState& known) { return sameFog(known, row.state); }) )
        {
            distinct.push_back(row.state);
        }
        audit.sectors.push_back(row);
    }
    audit.distinctStates = distinct.size();

    if ( entry.underwater && audit.underwaterSectors == 0 )
    {
        add(LevelFogSeverity::Warning, "fogUnderwaterUnused",
            "the level has no sector with the underwater flag, so \"underwater\" never applies", "underwater");
    }
    else if ( !entry.underwater && audit.underwaterSectors > 0 && anyFog )
    {
        add(LevelFogSeverity::Note, "fogUnderwaterUnset",
            std::to_string(audit.underwaterSectors)
                + " underwater sectors get the same fog as the air above them; add \"underwater\" to change it there");
    }
    if ( !anyFog && !level.sectors.empty() )
    {
        add(LevelFogSeverity::Warning, "fogNeverOn", "no sector of the level gets any fog from this entry");
    }
    if ( anySkyFog && !audit.usesSkySurfaces && entry.skyMaterials.empty() )
    {
        add(LevelFogSeverity::Warning, "fogSkyFactorUnused",
            "\"skyFogFactor\" is set, but the level has no sky surface and names no sky material");
    }
    else if ( anyFog && !anySkyFog && audit.usesSkySurfaces )
    {
        add(LevelFogSeverity::Note, "fogSkyUnfogged",
            "the sky keeps its own colour while distant walls fade to the fog colour and stand out against it; "
            "set \"skyFogFactor\" to blend the sky as well");
    }

    // The engine's modern world shader is handed the mode, colour, start, end and density, and fixed values for the
    // rest (gl_modern_pbr.c): a maxOpacity of 1, a skyFogFactor of 0.35, distance from the eye and glow faded fully.
    // It knows sky by the level's surface flags and never asks the file's two material lists. A run in the engine
    // showed that: an excluded wall and a wall listed as sky were both fogged like any other.
    {
        constexpr std::array<std::string_view, 6> kFixed{ "maxOpacity", "skyFogFactor", "radial",
            "emissiveAttenuation", "skyMaterials", "excludeMaterials" };
        std::array<bool, 6> set{};
        set[4] = !entry.skyMaterials.empty();
        set[5] = !entry.excludeMaterials.empty();
        const auto look = [&set](const LevelFogPatch& patch)
        {
            set[0] = set[0] || (patch.maxOpacity && *patch.maxOpacity != 1.0f);
            set[1] = set[1] || (patch.skyFogFactor && *patch.skyFogFactor != 0.35f);
            set[2] = set[2] || (patch.radial && !*patch.radial);
            set[3] = set[3] || (patch.emissiveAttenuation && *patch.emissiveAttenuation != 1.0f);
        };
        look(entry.base);
        if ( entry.underwater )
        {
            look(*entry.underwater);
        }
        for ( const LevelFogHeightZone& zone : entry.heightZones )
        {
            look(zone.patch);
        }
        for ( const LevelFogSectorOverride& item : entry.sectors )
        {
            look(item.patch);
        }
        std::string names{};
        for ( std::size_t i = 0; i < kFixed.size(); ++i )
        {
            if ( set[i] )
            {
                names += (names.empty() ? "\"" : ", \"") + std::string(kFixed[i]) + "\"";
            }
        }
        if ( !names.empty() )
        {
            add(LevelFogSeverity::Note, "fogModernRendererDiffers",
                "the engine's modern renderer does not read " + names
                    + ": it always fogs up to a \"maxOpacity\" of 1, the level's sky surfaces by a "
                      "\"skyFogFactor\" of 0.35, by distance from the eye, fades glow fully, and fogs the "
                      "materials a file lists like any other surface");
        }
    }

    // Portals with different fog on each side: one row for each pair of sectors, taken at an adjoin the player's
    // camera can cross when the pair has one, and otherwise at one they only see through.
    struct Portal
    {
        std::size_t sector{};
        std::size_t surface{};
        bool crossable{};
    };
    std::map<std::pair<std::int32_t, std::int32_t>, Portal> portals{};
    for ( std::size_t i = 0; i < level.sectors.size(); ++i )
    {
        const Sector& sector = level.sectors[i];
        for ( std::size_t s = 0; s < sector.surfaces.size(); ++s )
        {
            const Surface& surface = sector.surfaces[s];
            if ( !surface.adjoin )
            {
                continue;
            }
            const bool crossable = (surface.adjoinFlags & SAF_Move) != 0
                && (surface.adjoinFlags & SAF_NoPlayerMove) == 0;
            if ( !crossable && (surface.adjoinFlags & SAF_Visible) == 0 )
            {
                continue;
            }
            const std::int32_t other = surface.adjoin->sector;
            if ( other < 0 || static_cast<std::size_t>(other) >= level.sectors.size()
                || static_cast<std::size_t>(other) == i )
            {
                continue;
            }
            const auto self = static_cast<std::int32_t>(i);
            const auto [known, fresh] = portals.try_emplace({ std::min(self, other), std::max(self, other) },
                Portal{ i, s, crossable });
            if ( !fresh && crossable && !known->second.crossable )
            {
                known->second = Portal{ i, s, true };
            }
        }
    }
    std::size_t snaps = 0;
    for ( const auto& [pair, portal] : portals )
    {
        const Sector& sector = level.sectors[portal.sector];
        const Surface& surface = sector.surfaces[portal.surface];
        const auto other = static_cast<std::size_t>(surface.adjoin->sector);
        double height = 0.0;
        std::size_t corners = 0;
        for ( const std::int32_t corner : surface.vertices )
        {
            if ( corner >= 0 && static_cast<std::size_t>(corner) < sector.vertices.size()
                && std::isfinite(sector.vertices[static_cast<std::size_t>(corner)].z) )
            {
                height += sector.vertices[static_cast<std::size_t>(corner)].z;
                ++corners;
            }
        }
        if ( corners == 0 )
        {
            continue;
        }
        height /= static_cast<double>(corners);
        const LevelFogState here = stateAt(portal.sector, height);
        const LevelFogState there = stateAt(other, height);
        if ( sameLook(here, there) )
        {
            continue;
        }
        LevelFogStep step{};
        step.sector = static_cast<std::int32_t>(portal.sector);
        step.surface = static_cast<std::int32_t>(portal.surface);
        step.otherSector = static_cast<std::int32_t>(other);
        step.crossable = portal.crossable;
        step.from = here;
        step.to = there;
        step.toggles = here.enabled != there.enabled;
        if ( here.enabled && there.enabled )
        {
            step.colorChange = std::max({ std::fabs(here.color.r - there.color.r),
                std::fabs(here.color.g - there.color.g), std::fabs(here.color.b - there.color.b) });
        }
        step.factorChange = std::fabs(levelFogFactor(here, options.compareDistance)
            - levelFogFactor(there, options.compareDistance));
        // The engine blends over the time of the fog it is going to; at or under a millisecond it jumps.
        snaps += portal.crossable && (here.transitionSec <= 0.001f || there.transitionSec <= 0.001f) ? 1 : 0;
        ++audit.stepCount;
        audit.crossableStepCount += portal.crossable ? 1 : 0;
        audit.steps.push_back(step);
    }
    std::stable_sort(audit.steps.begin(), audit.steps.end(), [](const LevelFogStep& a, const LevelFogStep& b)
    {
        if ( a.crossable != b.crossable )
        {
            return a.crossable;
        }
        if ( a.toggles != b.toggles )
        {
            return a.toggles;
        }
        if ( a.factorChange != b.factorChange )
        {
            return a.factorChange > b.factorChange;
        }
        if ( a.colorChange != b.colorChange )
        {
            return a.colorChange > b.colorChange;
        }
        return a.sector != b.sector ? a.sector < b.sector : a.surface < b.surface;
    });
    if ( audit.steps.size() > options.maxSteps )
    {
        audit.steps.resize(options.maxSteps);
    }
    if ( snaps > 0 )
    {
        add(LevelFogSeverity::Warning, "fogStepSnaps",
            std::to_string(snaps)
                + " portals a player crosses lead into fog with a \"transitionSec\" of 0: the fog jumps there");
    }
    return audit;
}

LevelFogBuild buildLevelFogEntry(const Level& level, const LevelFogRequest& request)
{
    LevelFogBuild out{};
    const auto checkPatch = [](const LevelFogPatch& patch, const std::string& where) -> std::optional<LevelFogBuild>
    {
        if ( const auto problem = outOfRange(patch) )
        {
            return refuseBuild("fogValueOutOfRange", where + ": " + *problem);
        }
        return std::nullopt;
    };
    if ( auto refused = checkPatch(request.base, "the level's fog") )
    {
        return *refused;
    }
    LevelFogEntry entry{};
    entry.base = request.base;
    const LevelFogState base = evaluateLevelFog(entry, -1, false, 0.0f);

    // The same traps the reader reports, refused before anything is written.
    const auto shape = [](const LevelFogState& state, const LevelFogPatch& baseFields, const LevelFogPatch* over,
                           const std::string& where) -> std::optional<LevelFogBuild>
    {
        if ( !state.enabled )
        {
            return std::nullopt;
        }
        const auto authored = [&](std::optional<float> LevelFogPatch::* field, const float fallback)
        {
            if ( over && over->*field )
            {
                return *(over->*field);
            }
            return baseFields.*field ? *(baseFields.*field) : fallback;
        };
        if ( state.mode == LevelFogMode::Linear
            && authored(&LevelFogPatch::end, 24.0f) <= authored(&LevelFogPatch::start, 2.0f) )
        {
            return refuseBuild("fogEndNotAfterStart", where + ": end must be past start");
        }
        if ( state.mode == LevelFogMode::Exp2 && state.density <= 0.0f )
        {
            return refuseBuild("fogDensityZero", where + ": exp2 fog needs a density above 0");
        }
        return std::nullopt;
    };
    if ( auto refused = shape(base, request.base, nullptr, "the level's fog") )
    {
        return *refused;
    }
    const auto overPatch = [&](const LevelFogPatch& patch, const std::string& where) -> std::optional<LevelFogBuild>
    {
        if ( patch.empty() )
        {
            return refuseBuild("fogOverrideEmpty", where + " changes no fog field");
        }
        if ( auto refused = checkPatch(patch, where) )
        {
            return refused;
        }
        LevelFogEntry with{};
        with.base = request.base;
        with.underwater = patch;
        const LevelFogState state = evaluateLevelFog(with, -1, true, 0.0f);
        const bool wants = patch.enabled != false && patch.mode != LevelFogMode::Off
            && (patch.mode || patch.color || patch.start || patch.end || patch.density || patch.maxOpacity);
        if ( !state.enabled && wants )
        {
            return refuseBuild("fogOverrideStaysOff",
                where + " cannot bring fog on while the level's own fog is off: give it enabled true and a mode");
        }
        return shape(state, request.base, &patch, where);
    };

    if ( request.underwater )
    {
        if ( auto refused = overPatch(*request.underwater, "underwater") )
        {
            return *refused;
        }
        entry.underwater = request.underwater;
    }
    for ( std::size_t i = 0; i < request.heightZones.size(); ++i )
    {
        const LevelFogHeightZone& zone = request.heightZones[i];
        const std::string where = "height zone " + std::to_string(i);
        if ( !zone.minZ && !zone.maxZ )
        {
            return refuseBuild("fogHeightZoneDropped", where + " needs minZ or maxZ");
        }
        for ( const std::optional<float>& bound : { zone.minZ, zone.maxZ } )
        {
            if ( bound && !std::isfinite(*bound) )
            {
                return refuseBuild("fogValueOutOfRange", where + ": a bound must be a finite number");
            }
        }
        if ( zone.minZ && zone.maxZ && *zone.minZ > *zone.maxZ )
        {
            return refuseBuild("fogHeightZoneEmpty", where + ": minZ is above maxZ");
        }
        if ( auto refused = overPatch(zone.patch, where) )
        {
            return *refused;
        }
        entry.heightZones.push_back(zone);
    }

    std::vector<char> taken(level.sectors.size(), 0);
    for ( std::size_t g = 0; g < request.sectorGroups.size(); ++g )
    {
        const LevelFogSectorGroup& group = request.sectorGroups[g];
        const std::string where = "sector group " + std::to_string(g);
        if ( group.sectors.empty() )
        {
            return refuseBuild("fogSectorGroupEmpty", where + " names no sector");
        }
        if ( auto refused = overPatch(group.patch, where) )
        {
            return *refused;
        }
        std::vector<std::int32_t> sorted = group.sectors;
        std::sort(sorted.begin(), sorted.end());
        for ( const std::int32_t sector : sorted )
        {
            if ( sector < 0 || static_cast<std::size_t>(sector) >= level.sectors.size() )
            {
                return refuseBuild("fogSectorMissing",
                    where + " names sector " + std::to_string(sector) + "; the level has "
                        + std::to_string(level.sectors.size()) + ", numbered from 0");
            }
            if ( taken[static_cast<std::size_t>(sector)] )
            {
                return refuseBuild("fogSectorGroupsOverlap",
                    "sector " + std::to_string(sector) + " is named twice; give every sector one set of fog fields");
            }
            taken[static_cast<std::size_t>(sector)] = 1;
        }
        for ( std::size_t i = 0; i < sorted.size(); )
        {
            std::size_t last = i;
            while ( last + 1 < sorted.size() && sorted[last + 1] == sorted[last] + 1 )
            {
                ++last;
            }
            const std::string key = i == last ? std::to_string(sorted[i])
                : std::to_string(sorted[i]) + "-" + std::to_string(sorted[last]);
            entry.sectors.push_back({ key, sorted[i], sorted[last], group.patch });
            i = last + 1;
        }
    }
    std::sort(entry.sectors.begin(), entry.sectors.end(),
        [](const LevelFogSectorOverride& a, const LevelFogSectorOverride& b) { return a.key < b.key; });

    const auto materialNames = [](const std::vector<std::string>& names, std::vector<std::string>& kept)
        -> std::optional<LevelFogBuild>
    {
        std::set<std::string> unique{};
        for ( const std::string& name : names )
        {
            const std::string key = lowerAscii(name);
            const bool plain = std::all_of(key.begin(), key.end(),
                [](const char c) { return static_cast<unsigned char>(c) >= 0x20 && c != 0x7F; });
            if ( key.size() <= 4 || !endsWith(key, ".mat") || key.find_first_of("/\\") != std::string::npos || !plain )
            {
                return refuseBuild("fogMaterialNotAFile",
                    "\"" + name + "\" must be a MAT file name without a folder, such as sky01.mat");
            }
            unique.insert(key);
        }
        kept.assign(unique.begin(), unique.end());
        return std::nullopt;
    };
    if ( auto refused = materialNames(request.skyMaterials, entry.skyMaterials) )
    {
        return *refused;
    }
    if ( auto refused = materialNames(request.excludeMaterials, entry.excludeMaterials) )
    {
        return *refused;
    }
    for ( const std::string& name : entry.skyMaterials )
    {
        if ( std::binary_search(entry.excludeMaterials.begin(), entry.excludeMaterials.end(), name) )
        {
            return refuseBuild("fogMaterialInBothLists", "\"" + name + "\" is in both material lists");
        }
    }
    out.ok = true;
    out.entry = std::move(entry);
    return out;
}

LevelFogWrite writeLevelFogDocument(const std::string_view levelKey, const LevelFogEntry& entry,
    const std::string_view existingText)
{
    const std::string key = levelFogLevelKey(levelKey);
    if ( key.empty() || !endsWith(key, ".jkl") || key.size() <= 4 || key != levelKey )
    {
        return refuseWrite("fogLevelKeyNotJkl",
            "the level's fog needs its JKL file name in lower case without a folder, such as canyon.jkl");
    }
    Node root = makeObject();
    bool replaced = false;
    if ( existingText.empty() )
    {
        member(root, "schemaVersion", makeNumber("1"));
        Node levels = makeObject();
        member(levels, key, entryNode(entry));
        member(root, "levels", std::move(levels));
    }
    else
    {
        if ( existingText.size() > kLevelFogMaxFileBytes )
        {
            return refuseWrite("fogMergeSourceIgnored",
                "the existing file is larger than 4 MiB; the engine ignores it");
        }
        JsonReader json(existingText);
        if ( !json.read(root) )
        {
            return refuseWrite("fogMergeSourceIgnored",
                "the existing file is not JSON the engine reads (line "
                    + std::to_string(lineOf(existingText, json.errorOffset())) + "): " + json.error());
        }
        if ( !root.isObject() || countKey(root, "levels") != 1 || !root.find("levels")->isObject()
            || countKey(root, "schemaVersion") > 1 )
        {
            return refuseWrite("fogMergeSourceIgnored",
                "the existing file needs one \"levels\" object and at most one \"schemaVersion\"");
        }
        if ( const Node* version = root.find("schemaVersion") )
        {
            if ( !(version->isNumber() && version->integer && version->integerBits == 1) )
            {
                return refuseWrite("fogMergeSourceIgnored",
                    "the existing file's \"schemaVersion\" is not 1; the engine ignores it");
            }
        }
        else
        {
            root.keys.insert(root.keys.begin(), "schemaVersion");
            root.keyOffsets.insert(root.keyOffsets.begin(), 0);
            root.items.insert(root.items.begin(), makeNumber("1"));
        }
        Node* levels = nullptr;
        for ( std::size_t i = 0; i < root.keys.size(); ++i )
        {
            if ( root.keys[i] == "levels" )
            {
                levels = &root.items[i];
            }
        }
        std::optional<std::size_t> match{};
        for ( std::size_t i = 0; i < levels->keys.size(); ++i )
        {
            if ( levelFogLevelKey(levels->keys[i]) == key )
            {
                if ( match )
                {
                    return refuseWrite("fogLevelKeyRepeated",
                        "the existing file has more than one entry for " + key + "; remove all but one first");
                }
                match = i;
            }
        }
        if ( match )
        {
            levels->keys[*match] = key;
            levels->items[*match] = entryNode(entry);
            replaced = true;
        }
        else
        {
            member(*levels, key, entryNode(entry));
        }
    }
    LevelFogWrite out = writeRoot(root, [&](const LevelFogDocument& read)
    {
        const auto found = read.levels.find(key);
        return found != read.levels.end() && found->second == entry;
    });
    out.replaced = out.ok && replaced;
    return out;
}

LevelFogWrite writeLevelFogDocument(const std::map<std::string, LevelFogEntry>& levels)
{
    Node root = makeObject();
    member(root, "schemaVersion", makeNumber("1"));
    Node entries = makeObject();
    for ( const auto& [key, entry] : levels )
    {
        member(entries, key, entryNode(entry));
    }
    member(root, "levels", std::move(entries));
    return writeRoot(root, [&](const LevelFogDocument& read) { return read.levels == levels; });
}

} // namespace sed::level
