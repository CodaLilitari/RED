#include "sed/assets/level_fog.hpp"

#include "sed/float_chars.hpp"
#include "sed/text.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <limits>
#include <locale>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace sed::assets
{
namespace
{

constexpr std::size_t kMaxJsonDepth = 64u;
constexpr std::size_t kMaxJsonNodes = 200000u;

struct FogJsonValue
{
    enum class Kind : std::uint8_t
    {
        Null,
        Bool,
        Number,
        String,
        Array,
        Object,
    };

    Kind kind{ Kind::Null };
    bool boolVal{ false };
    double numVal{ 0.0 };
    std::int64_t intVal{ 0 };
    bool isExactInt{ false };
    std::string strVal{};
    std::vector<FogJsonValue> arrVal{};
    std::vector<std::pair<std::string, FogJsonValue>> objVal{};

    [[nodiscard]] const FogJsonValue* find(const std::string_view key) const noexcept
    {
        if ( kind != Kind::Object )
        {
            return nullptr;
        }
        for ( const auto& [k, v] : objVal )
        {
            if ( k == key )
            {
                return &v;
            }
        }
        return nullptr;
    }
};

class FogJsonParser
{
public:
    explicit FogJsonParser(const std::string_view src) noexcept
        : src_(src)
    {
    }

    bool parse(FogJsonValue& out, std::string& outError)
    {
        skipWs();
        if ( !parseValue(out, 0u, outError) )
        {
            return false;
        }
        skipWs();
        if ( pos_ != src_.size() )
        {
            outError = "unexpected trailing characters after JSON document";
            return false;
        }
        return true;
    }

private:
    void skipWs() noexcept
    {
        while ( pos_ < src_.size() )
        {
            const char c = src_[pos_];
            if ( c == ' ' || c == '\t' || c == '\r' || c == '\n' )
            {
                ++pos_;
            }
            else
            {
                break;
            }
        }
    }

    bool parseValue(FogJsonValue& out, const std::size_t depth, std::string& err)
    {
        if ( depth > kMaxJsonDepth )
        {
            err = "JSON nesting depth exceeds limit";
            return false;
        }
        if ( ++nodes_ > kMaxJsonNodes )
        {
            err = "JSON node count exceeds limit";
            return false;
        }
        skipWs();
        if ( pos_ >= src_.size() )
        {
            err = "unexpected end of JSON input";
            return false;
        }
        const char c = src_[pos_];
        if ( c == '{' )
        {
            return parseObject(out, depth + 1u, err);
        }
        if ( c == '[' )
        {
            return parseArray(out, depth + 1u, err);
        }
        if ( c == '"' )
        {
            out.kind = FogJsonValue::Kind::String;
            return parseString(out.strVal, err);
        }
        if ( c == 't' && src_.substr(pos_, 4u) == "true" )
        {
            pos_ += 4u;
            out.kind = FogJsonValue::Kind::Bool;
            out.boolVal = true;
            return true;
        }
        if ( c == 'f' && src_.substr(pos_, 5u) == "false" )
        {
            pos_ += 5u;
            out.kind = FogJsonValue::Kind::Bool;
            out.boolVal = false;
            return true;
        }
        if ( c == 'n' && src_.substr(pos_, 4u) == "null" )
        {
            pos_ += 4u;
            out.kind = FogJsonValue::Kind::Null;
            return true;
        }
        if ( c == '-' || (c >= '0' && c <= '9') )
        {
            return parseNumber(out, err);
        }
        err = "invalid JSON value token";
        return false;
    }

    bool parseString(std::string& out, std::string& err)
    {
        if ( pos_ >= src_.size() || src_[pos_] != '"' )
        {
            err = "expected '\"'";
            return false;
        }
        ++pos_;
        out.clear();
        while ( pos_ < src_.size() )
        {
            const unsigned char ch = static_cast<unsigned char>(src_[pos_++]);
            if ( ch == '"' )
            {
                return true;
            }
            if ( ch < 0x20u )
            {
                err = "unescaped control character in JSON string";
                return false;
            }
            if ( ch == '\\' )
            {
                if ( pos_ >= src_.size() )
                {
                    err = "truncated escape sequence in JSON string";
                    return false;
                }
                const char esc = src_[pos_++];
                switch ( esc )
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
                        if ( pos_ + 4u > src_.size() )
                        {
                            err = "truncated \\u escape in JSON string";
                            return false;
                        }
                        const auto code = sed::text::parseInt<std::uint32_t>(src_.substr(pos_, 4u), 16);
                        if ( !code )
                        {
                            err = "invalid \\u hex escape in JSON string";
                            return false;
                        }
                        pos_ += 4u;
                        if ( *code < 0x80u )
                        {
                            out.push_back(static_cast<char>(*code));
                        }
                        else if ( *code < 0x800u )
                        {
                            out.push_back(static_cast<char>(0xC0u | (*code >> 6u)));
                            out.push_back(static_cast<char>(0x80u | (*code & 0x3Fu)));
                        }
                        else
                        {
                            out.push_back(static_cast<char>(0xE0u | (*code >> 12u)));
                            out.push_back(static_cast<char>(0x80u | ((*code >> 6u) & 0x3Fu)));
                            out.push_back(static_cast<char>(0x80u | (*code & 0x3Fu)));
                        }
                        break;
                    }
                    default:
                        err = "unsupported escape sequence in JSON string";
                        return false;
                }
            }
            else
            {
                out.push_back(static_cast<char>(ch));
            }
        }
        err = "unterminated JSON string";
        return false;
    }

    bool parseNumber(FogJsonValue& out, std::string& err)
    {
        const std::size_t start = pos_;
        if ( pos_ < src_.size() && src_[pos_] == '-' )
        {
            ++pos_;
        }
        if ( pos_ >= src_.size() )
        {
            err = "malformed JSON number";
            return false;
        }
        if ( src_[pos_] == '0' )
        {
            ++pos_;
            if ( pos_ < src_.size() && src_[pos_] >= '0' && src_[pos_] <= '9' )
            {
                err = "leading zero in JSON number";
                return false;
            }
        }
        else if ( src_[pos_] >= '1' && src_[pos_] <= '9' )
        {
            while ( pos_ < src_.size() && src_[pos_] >= '0' && src_[pos_] <= '9' )
            {
                ++pos_;
            }
        }
        else
        {
            err = "malformed JSON number";
            return false;
        }

        bool hasFractionOrExp = false;
        if ( pos_ < src_.size() && src_[pos_] == '.' )
        {
            hasFractionOrExp = true;
            ++pos_;
            if ( pos_ >= src_.size() || src_[pos_] < '0' || src_[pos_] > '9' )
            {
                err = "malformed fractional JSON number";
                return false;
            }
            while ( pos_ < src_.size() && src_[pos_] >= '0' && src_[pos_] <= '9' )
            {
                ++pos_;
            }
        }
        if ( pos_ < src_.size() && (src_[pos_] == 'e' || src_[pos_] == 'E') )
        {
            hasFractionOrExp = true;
            ++pos_;
            if ( pos_ < src_.size() && (src_[pos_] == '+' || src_[pos_] == '-') )
            {
                ++pos_;
            }
            if ( pos_ >= src_.size() || src_[pos_] < '0' || src_[pos_] > '9' )
            {
                err = "malformed exponent in JSON number";
                return false;
            }
            while ( pos_ < src_.size() && src_[pos_] >= '0' && src_[pos_] <= '9' )
            {
                ++pos_;
            }
        }

        const std::string_view token = src_.substr(start, pos_ - start);
        double dVal = 0.0;
        const auto res = sed::text::fromChars(token.data(), token.data() + token.size(), dVal);
        if ( res.ec != std::errc{} || res.ptr != token.data() + token.size() || !std::isfinite(dVal) )
        {
            err = "non-finite or out-of-range JSON number";
            return false;
        }
        out.kind = FogJsonValue::Kind::Number;
        out.numVal = dVal;
        out.isExactInt = false;
        if ( !hasFractionOrExp )
        {
            const auto iVal = sed::text::parseInt<std::int64_t>(token, 10);
            if ( iVal )
            {
                out.intVal = *iVal;
                out.isExactInt = true;
            }
        }
        return true;
    }

    bool parseArray(FogJsonValue& out, const std::size_t depth, std::string& err)
    {
        ++pos_; // '['
        out.kind = FogJsonValue::Kind::Array;
        out.arrVal.clear();
        skipWs();
        if ( pos_ < src_.size() && src_[pos_] == ']' )
        {
            ++pos_;
            return true;
        }
        for ( ;; )
        {
            FogJsonValue item{};
            if ( !parseValue(item, depth, err) )
            {
                return false;
            }
            out.arrVal.push_back(std::move(item));
            skipWs();
            if ( pos_ >= src_.size() )
            {
                err = "unterminated JSON array";
                return false;
            }
            if ( src_[pos_] == ']' )
            {
                ++pos_;
                return true;
            }
            if ( src_[pos_] != ',' )
            {
                err = "expected ',' or ']' in JSON array";
                return false;
            }
            ++pos_;
        }
    }

    bool parseObject(FogJsonValue& out, const std::size_t depth, std::string& err)
    {
        ++pos_; // '{'
        out.kind = FogJsonValue::Kind::Object;
        out.objVal.clear();
        skipWs();
        if ( pos_ < src_.size() && src_[pos_] == '}' )
        {
            ++pos_;
            return true;
        }
        std::set<std::string> seenKeys{};
        for ( ;; )
        {
            skipWs();
            std::string key{};
            if ( !parseString(key, err) )
            {
                return false;
            }
            if ( !seenKeys.insert(key).second )
            {
                err = "duplicate JSON object key '" + key + "'";
                return false;
            }
            skipWs();
            if ( pos_ >= src_.size() || src_[pos_] != ':' )
            {
                err = "expected ':' after JSON object key";
                return false;
            }
            ++pos_;
            FogJsonValue val{};
            if ( !parseValue(val, depth, err) )
            {
                return false;
            }
            out.objVal.emplace_back(std::move(key), std::move(val));
            skipWs();
            if ( pos_ >= src_.size() )
            {
                err = "unterminated JSON object";
                return false;
            }
            if ( src_[pos_] == '}' )
            {
                ++pos_;
                return true;
            }
            if ( src_[pos_] != ',' )
            {
                err = "expected ',' or '}' in JSON object";
                return false;
            }
            ++pos_;
        }
    }

    std::string_view src_{};
    std::size_t pos_{ 0u };
    std::size_t nodes_{ 0u };
};

float clampFloat(const float v, const float lo, const float hi) noexcept
{
    if ( !std::isfinite(v) )
    {
        return lo;
    }
    return std::clamp(v, lo, hi);
}

float clampFogStart(const double v) noexcept
{
    if ( !std::isfinite(v) )
    {
        return 0.0f;
    }
    return static_cast<float>(std::clamp(v, -10000.0, 10000.0));
}

bool parseFogModeValue(const FogJsonValue& v, LevelFogMode& outMode) noexcept
{
    if ( v.kind == FogJsonValue::Kind::String )
    {
        const std::string lower = sed::text::lowerAscii(v.strVal);
        if ( lower == "off" || lower == "none" )
        {
            outMode = LevelFogMode::Off;
            return true;
        }
        if ( lower == "linear" )
        {
            outMode = LevelFogMode::Linear;
            return true;
        }
        if ( lower == "exp2" || lower == "exp" )
        {
            outMode = LevelFogMode::Exp2;
            return true;
        }
        return false;
    }
    if ( v.kind == FogJsonValue::Kind::Number && v.isExactInt )
    {
        if ( v.intVal == 0 )
        {
            outMode = LevelFogMode::Off;
            return true;
        }
        if ( v.intVal == 1 )
        {
            outMode = LevelFogMode::Linear;
            return true;
        }
        if ( v.intVal == 2 )
        {
            outMode = LevelFogMode::Exp2;
            return true;
        }
    }
    return false;
}

bool parseColor3Value(
    const FogJsonValue& v,
    std::array<float, 3>& outColor,
    std::vector<LevelFogDiagnostic>& diags,
    const std::string& path)
{
    if ( v.kind != FogJsonValue::Kind::Array || v.arrVal.size() < 3u )
    {
        diags.push_back({ LevelFogSeverity::Warning, "fogInvalidColor", path,
            "'color' must be a 3-number RGB array (0..1 or 0..255)" });
        return false;
    }
    for ( std::size_t i = 0u; i < 3u; ++i )
    {
        if ( v.arrVal[i].kind != FogJsonValue::Kind::Number || !std::isfinite(v.arrVal[i].numVal) )
        {
            diags.push_back({ LevelFogSeverity::Warning, "fogInvalidColor", path,
                "'color' components must be finite numbers" });
            return false;
        }
    }
    double r = v.arrVal[0].numVal;
    double g = v.arrVal[1].numVal;
    double b = v.arrVal[2].numVal;
    if ( r > 1.0 || g > 1.0 || b > 1.0 )
    {
        if ( r > 255.0 || g > 255.0 || b > 255.0 )
        {
            diags.push_back({ LevelFogSeverity::Warning, "fogColorClamped", path,
                "'color' component exceeds 255 and will be clamped to [0, 1]" });
        }
        r /= 255.0;
        g /= 255.0;
        b /= 255.0;
    }
    if ( r < 0.0 || g < 0.0 || b < 0.0 )
    {
        diags.push_back({ LevelFogSeverity::Warning, "fogColorClamped", path,
            "negative 'color' component will be clamped to 0" });
    }
    outColor = {
        clampFloat(static_cast<float>(r), 0.0f, 1.0f),
        clampFloat(static_cast<float>(g), 0.0f, 1.0f),
        clampFloat(static_cast<float>(b), 0.0f, 1.0f),
    };
    return true;
}

bool parseSectorKey(const std::string_view key, std::int32_t& outMin, std::int32_t& outMax) noexcept
{
    if ( key.empty() )
    {
        return false;
    }
    const std::size_t dash = key.find('-');
    if ( dash == std::string_view::npos )
    {
        const auto val = sed::text::parseInt<std::int32_t>(key, 10);
        if ( !val || *val < 0 )
        {
            return false;
        }
        outMin = *val;
        outMax = *val;
        return true;
    }
    const std::string_view loStr = key.substr(0u, dash);
    const std::string_view hiStr = key.substr(dash + 1u);
    if ( loStr.empty() || hiStr.empty() )
    {
        return false;
    }
    const auto lo = sed::text::parseInt<std::int32_t>(loStr, 10);
    const auto hi = sed::text::parseInt<std::int32_t>(hiStr, 10);
    if ( !lo || !hi || *lo < 0 || *hi < *lo )
    {
        return false;
    }
    outMin = *lo;
    outMax = *hi;
    return true;
}

void parseFogPatchObject(
    const FogJsonValue& obj,
    LevelFogPatch& patch,
    std::vector<LevelFogDiagnostic>& diags,
    const std::string& path,
    const bool allowLevelKeys,
    const bool allowHeightKeys)
{
    if ( obj.kind != FogJsonValue::Kind::Object )
    {
        return;
    }
    for ( const auto& [key, val] : obj.objVal )
    {
        const std::string fieldPath = path + "." + key;
        if ( key == "enabled" )
        {
            if ( val.kind == FogJsonValue::Kind::Bool )
            {
                patch.enabled = val.boolVal;
            }
            else
            {
                diags.push_back({ LevelFogSeverity::Warning, "fogInvalidFieldType", fieldPath,
                    "'enabled' must be a boolean" });
            }
        }
        else if ( key == "mode" )
        {
            LevelFogMode m = LevelFogMode::Linear;
            if ( parseFogModeValue(val, m) )
            {
                patch.mode = m;
            }
            else
            {
                diags.push_back({ LevelFogSeverity::Warning, "fogInvalidMode", fieldPath,
                    "'mode' must be \"linear\", \"exp2\", or \"off\" (or integer 0..2)" });
            }
        }
        else if ( key == "radial" )
        {
            if ( val.kind == FogJsonValue::Kind::Bool )
            {
                patch.radial = val.boolVal;
            }
            else
            {
                diags.push_back({ LevelFogSeverity::Warning, "fogInvalidFieldType", fieldPath,
                    "'radial' must be a boolean" });
            }
        }
        else if ( key == "color" )
        {
            std::array<float, 3> col{};
            if ( parseColor3Value(val, col, diags, fieldPath) )
            {
                patch.color = col;
            }
        }
        else if ( key == "start" )
        {
            if ( val.kind == FogJsonValue::Kind::Number && std::isfinite(val.numVal) )
            {
                if ( val.numVal < -10000.0 || val.numVal > 10000.0 )
                {
                    diags.push_back({ LevelFogSeverity::Warning, "fogValueClamped", fieldPath,
                        "'start' outside [-10000, 10000] will be clamped by sithFog" });
                }
                patch.start = clampFogStart(val.numVal);
            }
            else
            {
                diags.push_back({ LevelFogSeverity::Warning, "fogInvalidFieldType", fieldPath,
                    "'start' must be a finite number" });
            }
        }
        else if ( key == "end" )
        {
            if ( val.kind == FogJsonValue::Kind::Number && std::isfinite(val.numVal) )
            {
                if ( val.numVal < 0.001 || val.numVal > 10000.0 )
                {
                    diags.push_back({ LevelFogSeverity::Warning, "fogValueClamped", fieldPath,
                        "'end' outside [0.001, 10000] will be clamped by sithFog" });
                }
                patch.end = clampFloat(static_cast<float>(val.numVal), 0.001f, 10000.0f);
            }
            else
            {
                diags.push_back({ LevelFogSeverity::Warning, "fogInvalidFieldType", fieldPath,
                    "'end' must be a finite number" });
            }
        }
        else if ( key == "density" )
        {
            if ( val.kind == FogJsonValue::Kind::Number && std::isfinite(val.numVal) )
            {
                if ( val.numVal < 0.0 || val.numVal > 10.0 )
                {
                    diags.push_back({ LevelFogSeverity::Warning, "fogValueClamped", fieldPath,
                        "'density' outside [0, 10] will be clamped by sithFog" });
                }
                patch.density = clampFloat(static_cast<float>(val.numVal), 0.0f, 10.0f);
            }
            else
            {
                diags.push_back({ LevelFogSeverity::Warning, "fogInvalidFieldType", fieldPath,
                    "'density' must be a finite number" });
            }
        }
        else if ( key == "maxOpacity" )
        {
            if ( val.kind == FogJsonValue::Kind::Number && std::isfinite(val.numVal) )
            {
                if ( val.numVal < 0.0 || val.numVal > 1.0 )
                {
                    diags.push_back({ LevelFogSeverity::Warning, "fogValueClamped", fieldPath,
                        "'maxOpacity' outside [0, 1] will be clamped by sithFog" });
                }
                patch.maxOpacity = clampFloat(static_cast<float>(val.numVal), 0.0f, 1.0f);
            }
            else
            {
                diags.push_back({ LevelFogSeverity::Warning, "fogInvalidFieldType", fieldPath,
                    "'maxOpacity' must be a finite number" });
            }
        }
        else if ( key == "skyFogFactor" )
        {
            if ( val.kind == FogJsonValue::Kind::Number && std::isfinite(val.numVal) )
            {
                if ( val.numVal < 0.0 || val.numVal > 1.0 )
                {
                    diags.push_back({ LevelFogSeverity::Warning, "fogValueClamped", fieldPath,
                        "'skyFogFactor' outside [0, 1] will be clamped by sithFog" });
                }
                patch.skyFogFactor = clampFloat(static_cast<float>(val.numVal), 0.0f, 1.0f);
            }
            else
            {
                diags.push_back({ LevelFogSeverity::Warning, "fogInvalidFieldType", fieldPath,
                    "'skyFogFactor' must be a finite number" });
            }
        }
        else if ( key == "emissiveAttenuation" )
        {
            if ( val.kind == FogJsonValue::Kind::Number && std::isfinite(val.numVal) )
            {
                if ( val.numVal < 0.0 || val.numVal > 1.0 )
                {
                    diags.push_back({ LevelFogSeverity::Warning, "fogValueClamped", fieldPath,
                        "'emissiveAttenuation' outside [0, 1] will be clamped by sithFog" });
                }
                patch.emissiveAttenuation = clampFloat(static_cast<float>(val.numVal), 0.0f, 1.0f);
            }
            else
            {
                diags.push_back({ LevelFogSeverity::Warning, "fogInvalidFieldType", fieldPath,
                    "'emissiveAttenuation' must be a finite number" });
            }
        }
        else if ( key == "transitionSec" )
        {
            if ( val.kind == FogJsonValue::Kind::Number && std::isfinite(val.numVal) )
            {
                if ( val.numVal < 0.0 || val.numVal > 10.0 )
                {
                    diags.push_back({ LevelFogSeverity::Warning, "fogValueClamped", fieldPath,
                        "'transitionSec' outside [0, 10] will be clamped by sithFog" });
                }
                patch.transitionSec = clampFloat(static_cast<float>(val.numVal), 0.0f, 10.0f);
            }
            else
            {
                diags.push_back({ LevelFogSeverity::Warning, "fogInvalidFieldType", fieldPath,
                    "'transitionSec' must be a finite number" });
            }
        }
        else if ( allowLevelKeys
                  && (key == "underwater" || key == "heightZones" || key == "sectors"
                      || key == "skyMaterials" || key == "excludeMaterials") )
        {
            // Handled at level-entry scope.
        }
        else if ( allowHeightKeys && (key == "minZ" || key == "maxZ") )
        {
            // Handled at height-zone scope.
        }
        else
        {
            diags.push_back({ LevelFogSeverity::Warning, "fogUnknownField", fieldPath,
                "unknown fog field '" + key + "' is ignored by sithFog" });
        }
    }
}

std::string jsonEscapeString(const std::string_view text)
{
    std::string out;
    out.reserve(text.size() + 2u);
    out.push_back('"');
    for ( const unsigned char ch : text )
    {
        switch ( ch )
        {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if ( ch < 0x20u )
                {
                    static constexpr char kHex[] = "0123456789abcdef";
                    out += "\\u00";
                    out.push_back(kHex[(ch >> 4u) & 0xFu]);
                    out.push_back(kHex[ch & 0xFu]);
                }
                else
                {
                    out.push_back(static_cast<char>(ch));
                }
                break;
        }
    }
    out.push_back('"');
    return out;
}

std::string formatFloat(const float value)
{
    const float clean = (value == 0.0f) ? 0.0f : value;
    std::ostringstream oss;
    oss.imbue(std::locale::classic());
    oss << std::setprecision(6) << clean;
    return oss.str();
}

void writePatchFields(
    std::ostringstream& out,
    const LevelFogPatch& patch,
    const std::string_view indent,
    bool& needComma)
{
    const auto sep = [&]()
    {
        if ( needComma )
        {
            out << ",\n";
        }
        needComma = true;
    };
    if ( patch.enabled )
    {
        sep();
        out << indent << "\"enabled\": " << (*patch.enabled ? "true" : "false");
    }
    if ( patch.mode )
    {
        sep();
        out << indent << "\"mode\": " << jsonEscapeString(levelFogModeName(*patch.mode));
    }
    if ( patch.radial )
    {
        sep();
        out << indent << "\"radial\": " << (*patch.radial ? "true" : "false");
    }
    if ( patch.color )
    {
        sep();
        out << indent << "\"color\": [" << formatFloat((*patch.color)[0]) << ", "
            << formatFloat((*patch.color)[1]) << ", " << formatFloat((*patch.color)[2]) << "]";
    }
    if ( patch.start )
    {
        sep();
        out << indent << "\"start\": " << formatFloat(*patch.start);
    }
    if ( patch.end )
    {
        sep();
        out << indent << "\"end\": " << formatFloat(*patch.end);
    }
    if ( patch.density )
    {
        sep();
        out << indent << "\"density\": " << formatFloat(*patch.density);
    }
    if ( patch.maxOpacity )
    {
        sep();
        out << indent << "\"maxOpacity\": " << formatFloat(*patch.maxOpacity);
    }
    if ( patch.skyFogFactor )
    {
        sep();
        out << indent << "\"skyFogFactor\": " << formatFloat(*patch.skyFogFactor);
    }
    if ( patch.emissiveAttenuation )
    {
        sep();
        out << indent << "\"emissiveAttenuation\": " << formatFloat(*patch.emissiveAttenuation);
    }
    if ( patch.transitionSec )
    {
        sep();
        out << indent << "\"transitionSec\": " << formatFloat(*patch.transitionSec);
    }
}

void normalizeUniqueSorted(std::vector<std::string>& items)
{
    std::vector<std::string> clean{};
    clean.reserve(items.size());
    for ( const std::string& item : items )
    {
        std::string norm = normalizeFogBasename(item);
        if ( !norm.empty() )
        {
            clean.push_back(std::move(norm));
        }
    }
    std::sort(clean.begin(), clean.end());
    clean.erase(std::unique(clean.begin(), clean.end()), clean.end());
    items = std::move(clean);
}

} // namespace

bool LevelFogPatch::empty() const noexcept
{
    return !enabled && !mode && !radial && !color && !start && !end && !density
        && !maxOpacity && !skyFogFactor && !emissiveAttenuation && !transitionSec;
}

std::string normalizeFogBasename(const std::string_view name)
{
    if ( name.empty() )
    {
        return {};
    }
    const std::size_t sep = name.find_last_of("/\\");
    const std::string_view base = (sep == std::string_view::npos) ? name : name.substr(sep + 1u);
    return sed::text::lowerAscii(base);
}

std::string normalizeFogLevelKey(const std::string_view levelFilename)
{
    std::string key = normalizeFogBasename(levelFilename);
    if ( key.empty() )
    {
        return {};
    }
    for ( const std::string_view editorExt : { std::string_view{ ".sed" }, std::string_view{ ".jed" },
              std::string_view{ ".ned" } } )
    {
        if ( key.size() > editorExt.size() && sed::text::iendsWithAscii(key, editorExt) )
        {
            key.resize(key.size() - editorExt.size());
            break;
        }
    }
    if ( !sed::text::iendsWithAscii(key, ".jkl") )
    {
        key += ".jkl";
    }
    return key;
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

void applyLevelFogPatch(LevelFogProfile& dst, const LevelFogPatch& patch) noexcept
{
    if ( patch.enabled ) dst.enabled = *patch.enabled;
    if ( patch.mode ) dst.mode = *patch.mode;
    if ( patch.radial ) dst.radial = *patch.radial;
    if ( patch.color ) dst.color = *patch.color;
    if ( patch.start ) dst.start = *patch.start;
    if ( patch.end ) dst.end = *patch.end;
    if ( patch.density ) dst.density = *patch.density;
    if ( patch.maxOpacity ) dst.maxOpacity = *patch.maxOpacity;
    if ( patch.skyFogFactor ) dst.skyFogFactor = *patch.skyFogFactor;
    if ( patch.emissiveAttenuation ) dst.emissiveAttenuation = *patch.emissiveAttenuation;
    if ( patch.transitionSec ) dst.transitionSec = *patch.transitionSec;
}

LevelFogParseResult parseLevelFogJson(const std::string_view jsonText)
{
    LevelFogParseResult result{};
    if ( jsonText.empty() )
    {
        result.diagnostics.push_back({ LevelFogSeverity::Error, "fogEmptyInput", "",
            "fog.json content is empty" });
        return result;
    }
    if ( jsonText.size() > kLevelFogMaxJsonBytes )
    {
        result.diagnostics.push_back({ LevelFogSeverity::Error, "fogFileTooLarge", "",
            "fog.json exceeds OpenJKDF2 4 MiB limit (" + std::to_string(jsonText.size()) + " bytes)" });
        return result;
    }

    FogJsonValue root{};
    std::string parseErr{};
    FogJsonParser parser(jsonText);
    if ( !parser.parse(root, parseErr) )
    {
        result.diagnostics.push_back({ LevelFogSeverity::Error, "fogJsonSyntaxError", "", parseErr });
        return result;
    }
    if ( root.kind != FogJsonValue::Kind::Object )
    {
        result.diagnostics.push_back({ LevelFogSeverity::Error, "fogRootNotObject", "",
            "fog.json root must be a JSON object" });
        return result;
    }

    if ( const FogJsonValue* ver = root.find("schemaVersion") )
    {
        if ( ver->kind != FogJsonValue::Kind::Number || !ver->isExactInt || ver->intVal != kLevelFogSchemaVersion )
        {
            result.diagnostics.push_back({ LevelFogSeverity::Error, "fogUnsupportedSchemaVersion", "schemaVersion",
                "fog.json requires integer schemaVersion 1" });
            return result;
        }
        result.document.schemaVersion = kLevelFogSchemaVersion;
    }

    const FogJsonValue* levels = root.find("levels");
    if ( !levels || levels->kind != FogJsonValue::Kind::Object )
    {
        result.diagnostics.push_back({ LevelFogSeverity::Error, "fogMissingLevelsObject", "levels",
            "fog.json requires a 'levels' object mapping JKL basenames to fog profiles" });
        return result;
    }

    for ( const auto& [rawKey, val] : root.objVal )
    {
        if ( rawKey != "schemaVersion" && rawKey != "levels" )
        {
            result.diagnostics.push_back({ LevelFogSeverity::Warning, "fogUnknownRootField", rawKey,
                "unknown root field '" + rawKey + "' is ignored by sithFog" });
        }
    }

    std::size_t loadedCount = 0u;
    for ( const auto& [rawLevelKey, levelVal] : levels->objVal )
    {
        const std::string levelPath = "levels." + rawLevelKey;
        if ( levelVal.kind != FogJsonValue::Kind::Object )
        {
            result.diagnostics.push_back({ LevelFogSeverity::Warning, "fogLevelEntryNotObject", levelPath,
                "level entry must be a JSON object" });
            continue;
        }
        const std::string normKey = normalizeFogBasename(rawLevelKey);
        if ( normKey.empty() )
        {
            result.diagnostics.push_back({ LevelFogSeverity::Warning, "fogEmptyLevelKey", levelPath,
                "level key normalized to empty string and was skipped" });
            continue;
        }
        if ( result.document.levels.contains(normKey) )
        {
            result.diagnostics.push_back({ LevelFogSeverity::Warning, "fogDuplicateNormalizedLevelKey", levelPath,
                "level key '" + rawLevelKey + "' normalizes to duplicate key '" + normKey + "'" });
        }

        LevelFogEntry entry{};
        // Default enabled=true when an entry exists in "levels" unless explicitly false or mode=="off".
        entry.base.enabled = true;
        LevelFogPatch basePatch{};
        parseFogPatchObject(levelVal, basePatch, result.diagnostics, levelPath, true, false);
        applyLevelFogPatch(entry.base, basePatch);
        if ( entry.base.mode == LevelFogMode::Off )
        {
            entry.base.enabled = false;
        }

        if ( const FogJsonValue* uw = levelVal.find("underwater") )
        {
            if ( uw->kind == FogJsonValue::Kind::Object )
            {
                LevelFogPatch uwPatch{};
                parseFogPatchObject(*uw, uwPatch, result.diagnostics, levelPath + ".underwater", false, false);
                entry.underwater = std::move(uwPatch);
            }
            else
            {
                result.diagnostics.push_back({ LevelFogSeverity::Warning, "fogInvalidFieldType",
                    levelPath + ".underwater", "'underwater' must be an object" });
            }
        }

        if ( const FogJsonValue* hzArr = levelVal.find("heightZones") )
        {
            if ( hzArr->kind == FogJsonValue::Kind::Array )
            {
                for ( std::size_t zi = 0u; zi < hzArr->arrVal.size(); ++zi )
                {
                    const FogJsonValue& zObj = hzArr->arrVal[zi];
                    const std::string zPath = levelPath + ".heightZones[" + std::to_string(zi) + "]";
                    if ( zObj.kind != FogJsonValue::Kind::Object )
                    {
                        result.diagnostics.push_back({ LevelFogSeverity::Warning, "fogInvalidHeightZone", zPath,
                            "heightZone entry must be an object" });
                        continue;
                    }
                    LevelFogHeightZone hz{};
                    if ( const FogJsonValue* minIt = zObj.find("minZ") )
                    {
                        if ( minIt->kind == FogJsonValue::Kind::Number && std::isfinite(minIt->numVal) )
                        {
                            hz.minZ = static_cast<float>(minIt->numVal);
                        }
                        else
                        {
                            result.diagnostics.push_back({ LevelFogSeverity::Warning, "fogInvalidFieldType",
                                zPath + ".minZ", "'minZ' must be a finite number" });
                        }
                    }
                    if ( const FogJsonValue* maxIt = zObj.find("maxZ") )
                    {
                        if ( maxIt->kind == FogJsonValue::Kind::Number && std::isfinite(maxIt->numVal) )
                        {
                            hz.maxZ = static_cast<float>(maxIt->numVal);
                        }
                        else
                        {
                            result.diagnostics.push_back({ LevelFogSeverity::Warning, "fogInvalidFieldType",
                                zPath + ".maxZ", "'maxZ' must be a finite number" });
                        }
                    }
                    if ( !hz.minZ && !hz.maxZ )
                    {
                        result.diagnostics.push_back({ LevelFogSeverity::Warning, "fogHeightZoneNoBounds", zPath,
                            "heightZone requires at least one of 'minZ' or 'maxZ' (ignored by sithFog)" });
                        continue;
                    }
                    if ( hz.minZ && hz.maxZ && *hz.minZ > *hz.maxZ )
                    {
                        result.diagnostics.push_back({ LevelFogSeverity::Warning, "fogHeightZoneInverted", zPath,
                            "heightZone has minZ > maxZ and can never match" });
                    }
                    parseFogPatchObject(zObj, hz.patch, result.diagnostics, zPath, false, true);
                    entry.heightZones.push_back(std::move(hz));
                }
            }
            else
            {
                result.diagnostics.push_back({ LevelFogSeverity::Warning, "fogInvalidFieldType",
                    levelPath + ".heightZones", "'heightZones' must be an array" });
            }
        }

        if ( const FogJsonValue* secObj = levelVal.find("sectors") )
        {
            if ( secObj->kind == FogJsonValue::Kind::Object )
            {
                for ( const auto& [secKey, secVal] : secObj->objVal )
                {
                    const std::string sPath = levelPath + ".sectors." + secKey;
                    if ( secVal.kind != FogJsonValue::Kind::Object )
                    {
                        result.diagnostics.push_back({ LevelFogSeverity::Warning, "fogInvalidFieldType", sPath,
                            "sector override must be an object" });
                        continue;
                    }
                    std::int32_t lo = 0;
                    std::int32_t hi = 0;
                    if ( !parseSectorKey(secKey, lo, hi) )
                    {
                        result.diagnostics.push_back({ LevelFogSeverity::Warning, "fogInvalidSectorKey", sPath,
                            "sector override key '" + secKey + "' must be \"<id>\" or \"<min>-<max>\" with 0 <= min <= max" });
                        continue;
                    }
                    LevelFogSectorOverride ov{};
                    ov.minSector = lo;
                    ov.maxSector = hi;
                    parseFogPatchObject(secVal, ov.patch, result.diagnostics, sPath, false, false);
                    entry.sectorOverrides.push_back(std::move(ov));
                }
            }
            else
            {
                result.diagnostics.push_back({ LevelFogSeverity::Warning, "fogInvalidFieldType",
                    levelPath + ".sectors", "'sectors' must be an object" });
            }
        }

        const auto parseMatList = [&](const char* key, std::vector<std::string>& dst)
        {
            const FogJsonValue* arr = levelVal.find(key);
            if ( !arr )
            {
                return;
            }
            if ( arr->kind != FogJsonValue::Kind::Array )
            {
                result.diagnostics.push_back({ LevelFogSeverity::Warning, "fogInvalidFieldType",
                    levelPath + "." + key, std::string("'") + key + "' must be an array of MAT strings" });
                return;
            }
            for ( const FogJsonValue& item : arr->arrVal )
            {
                if ( item.kind == FogJsonValue::Kind::String )
                {
                    std::string norm = normalizeFogBasename(item.strVal);
                    if ( !norm.empty() )
                    {
                        dst.push_back(std::move(norm));
                    }
                }
                else
                {
                    result.diagnostics.push_back({ LevelFogSeverity::Warning, "fogInvalidFieldType",
                        levelPath + "." + key, std::string("'") + key + "' entries must be strings" });
                }
            }
            normalizeUniqueSorted(dst);
        };
        parseMatList("skyMaterials", entry.skyMaterials);
        parseMatList("excludeMaterials", entry.excludeMaterials);

        result.document.levels[normKey] = std::move(entry);
        ++loadedCount;
    }

    if ( loadedCount == 0u )
    {
        result.diagnostics.push_back({ LevelFogSeverity::Error, "fogNoLevelsLoaded", "levels",
            "fog.json contains no valid level entries" });
        return result;
    }

    result.ok = true;
    return result;
}

std::string serializeLevelFogJson(const LevelFogDocument& document)
{
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << "{\n";
    out << "  \"schemaVersion\": " << document.schemaVersion << ",\n";
    out << "  \"levels\": {\n";

    std::size_t levelIdx = 0u;
    for ( const auto& [rawKey, entry] : document.levels )
    {
        const std::string key = normalizeFogBasename(rawKey);
        out << "    " << jsonEscapeString(key) << ": {\n";
        out << "      \"enabled\": " << (entry.base.enabled ? "true" : "false") << ",\n";
        out << "      \"mode\": " << jsonEscapeString(levelFogModeName(entry.base.mode)) << ",\n";
        out << "      \"radial\": " << (entry.base.radial ? "true" : "false") << ",\n";
        out << "      \"color\": [" << formatFloat(entry.base.color[0]) << ", "
            << formatFloat(entry.base.color[1]) << ", " << formatFloat(entry.base.color[2]) << "],\n";
        out << "      \"start\": " << formatFloat(entry.base.start) << ",\n";
        out << "      \"end\": " << formatFloat(entry.base.end) << ",\n";
        out << "      \"density\": " << formatFloat(entry.base.density) << ",\n";
        out << "      \"maxOpacity\": " << formatFloat(entry.base.maxOpacity) << ",\n";
        out << "      \"skyFogFactor\": " << formatFloat(entry.base.skyFogFactor) << ",\n";
        out << "      \"emissiveAttenuation\": " << formatFloat(entry.base.emissiveAttenuation) << ",\n";
        out << "      \"transitionSec\": " << formatFloat(entry.base.transitionSec);

        std::vector<std::string> skyMats = entry.skyMaterials;
        normalizeUniqueSorted(skyMats);
        if ( !skyMats.empty() )
        {
            out << ",\n      \"skyMaterials\": [";
            for ( std::size_t i = 0u; i < skyMats.size(); ++i )
            {
                if ( i > 0u ) out << ", ";
                out << jsonEscapeString(skyMats[i]);
            }
            out << "]";
        }

        std::vector<std::string> exclMats = entry.excludeMaterials;
        normalizeUniqueSorted(exclMats);
        if ( !exclMats.empty() )
        {
            out << ",\n      \"excludeMaterials\": [";
            for ( std::size_t i = 0u; i < exclMats.size(); ++i )
            {
                if ( i > 0u ) out << ", ";
                out << jsonEscapeString(exclMats[i]);
            }
            out << "]";
        }

        if ( !entry.heightZones.empty() )
        {
            out << ",\n      \"heightZones\": [\n";
            for ( std::size_t zi = 0u; zi < entry.heightZones.size(); ++zi )
            {
                const auto& hz = entry.heightZones[zi];
                out << "        {\n";
                bool needComma = false;
                if ( hz.minZ )
                {
                    out << "          \"minZ\": " << formatFloat(*hz.minZ);
                    needComma = true;
                }
                if ( hz.maxZ )
                {
                    if ( needComma ) out << ",\n";
                    out << "          \"maxZ\": " << formatFloat(*hz.maxZ);
                    needComma = true;
                }
                writePatchFields(out, hz.patch, "          ", needComma);
                out << "\n        }";
                if ( zi + 1u < entry.heightZones.size() ) out << ",";
                out << "\n";
            }
            out << "      ]";
        }

        if ( !entry.sectorOverrides.empty() )
        {
            // Sort ranges first (by minSector, maxSector), then exact sectors (by minSector) deterministically.
            std::vector<LevelFogSectorOverride> sorted = entry.sectorOverrides;
            std::stable_sort(sorted.begin(), sorted.end(),
                [](const LevelFogSectorOverride& a, const LevelFogSectorOverride& b)
                {
                    if ( a.isRange() != b.isRange() ) return a.isRange() > b.isRange();
                    if ( a.minSector != b.minSector ) return a.minSector < b.minSector;
                    return a.maxSector < b.maxSector;
                });
            out << ",\n      \"sectors\": {\n";
            for ( std::size_t si = 0u; si < sorted.size(); ++si )
            {
                const auto& ov = sorted[si];
                const std::string keyStr = ov.isRange()
                    ? (std::to_string(ov.minSector) + "-" + std::to_string(ov.maxSector))
                    : std::to_string(ov.minSector);
                out << "        " << jsonEscapeString(keyStr) << ": {\n";
                bool needComma = false;
                writePatchFields(out, ov.patch, "          ", needComma);
                out << "\n        }";
                if ( si + 1u < sorted.size() ) out << ",";
                out << "\n";
            }
            out << "      }";
        }

        if ( entry.underwater )
        {
            out << ",\n      \"underwater\": {\n";
            bool needComma = false;
            writePatchFields(out, *entry.underwater, "        ", needComma);
            out << "\n      }";
        }

        out << "\n    }";
        if ( ++levelIdx < document.levels.size() ) out << ",";
        out << "\n";
    }

    out << "  }\n";
    out << "}\n";
    return out.str();
}

LevelFogProfile evaluateLevelFog(
    const LevelFogEntry& entry,
    const std::int32_t sectorId,
    const bool underwater,
    const float cameraZ) noexcept
{
    LevelFogProfile resolved = entry.base;

    // 1. Apply height zones in declaration order.
    for ( const LevelFogHeightZone& hz : entry.heightZones )
    {
        const bool matchMin = !hz.minZ || (cameraZ >= *hz.minZ);
        const bool matchMax = !hz.maxZ || (cameraZ <= *hz.maxZ);
        if ( matchMin && matchMax )
        {
            applyLevelFogPatch(resolved, hz.patch);
        }
    }

    // 2. Apply sector range overrides first, then exact sector ID overrides.
    if ( sectorId >= 0 )
    {
        for ( const LevelFogSectorOverride& ov : entry.sectorOverrides )
        {
            if ( ov.isRange() && sectorId >= ov.minSector && sectorId <= ov.maxSector )
            {
                applyLevelFogPatch(resolved, ov.patch);
            }
        }
        for ( const LevelFogSectorOverride& ov : entry.sectorOverrides )
        {
            if ( !ov.isRange() && sectorId == ov.minSector )
            {
                applyLevelFogPatch(resolved, ov.patch);
            }
        }
    }

    // 3. Underwater takes highest priority when camera is inside SECF_Underwater.
    if ( underwater && entry.underwater )
    {
        applyLevelFogPatch(resolved, *entry.underwater);
    }

    // Finalize matching sithFog.cpp::profileToParams.
    LevelFogProfile out{};
    out.enabled = resolved.enabled && resolved.mode != LevelFogMode::Off;
    out.mode = out.enabled ? resolved.mode : LevelFogMode::Off;
    out.radial = resolved.radial;
    out.color[0] = clampFloat(resolved.color[0], 0.0f, 1.0f);
    out.color[1] = clampFloat(resolved.color[1], 0.0f, 1.0f);
    out.color[2] = clampFloat(resolved.color[2], 0.0f, 1.0f);
    out.start = clampFogStart(resolved.start);
    out.end = std::max(out.start + 0.001f, clampFloat(resolved.end, 0.001f, 10000.0f));
    out.density = clampFloat(resolved.density, 0.0f, 10.0f);
    out.maxOpacity = clampFloat(resolved.maxOpacity, 0.0f, 1.0f);
    out.skyFogFactor = clampFloat(resolved.skyFogFactor, 0.0f, 1.0f);
    out.emissiveAttenuation = clampFloat(resolved.emissiveAttenuation, 0.0f, 1.0f);
    out.transitionSec = clampFloat(resolved.transitionSec, 0.0f, 10.0f);
    return out;
}

LevelFogSurfaceClass classifyLevelFogMaterial(
    const LevelFogEntry& entry,
    const std::string_view materialName,
    const bool surfaceIsSky) noexcept
{
    const std::string norm = normalizeFogBasename(materialName);
    if ( !norm.empty() )
    {
        for ( const std::string& excl : entry.excludeMaterials )
        {
            if ( normalizeFogBasename(excl) == norm )
            {
                return LevelFogSurfaceClass::Exempt;
            }
        }
        for ( const std::string& sky : entry.skyMaterials )
        {
            if ( normalizeFogBasename(sky) == norm )
            {
                return LevelFogSurfaceClass::Sky;
            }
        }
    }
    if ( surfaceIsSky )
    {
        return LevelFogSurfaceClass::Sky;
    }
    return LevelFogSurfaceClass::Normal;
}

float computeLevelFogFactor(
    const LevelFogProfile& profile,
    const float fogDistance,
    const LevelFogSurfaceClass surfaceClass) noexcept
{
    if ( !profile.enabled || profile.mode == LevelFogMode::Off || surfaceClass == LevelFogSurfaceClass::Exempt )
    {
        return 0.0f;
    }
    if ( surfaceClass == LevelFogSurfaceClass::Sky )
    {
        return clampFloat(profile.skyFogFactor, 0.0f, 1.0f);
    }
    if ( !std::isfinite(fogDistance) )
    {
        return 0.0f;
    }
    float factor = 0.0f;
    if ( profile.mode == LevelFogMode::Linear )
    {
        const float range = std::max(profile.end - profile.start, 0.001f);
        factor = std::clamp((fogDistance - profile.start) / range, 0.0f, 1.0f);
    }
    else if ( profile.mode == LevelFogMode::Exp2 )
    {
        const float d = std::max(fogDistance - profile.start, 0.0f) * std::max(profile.density, 0.0f);
        factor = 1.0f - std::exp(-(d * d));
    }
    return std::min(factor, clampFloat(profile.maxOpacity, 0.0f, 1.0f));
}

std::vector<LevelFogDiagnostic> validateLevelFogForLevel(
    const LevelFogEntry& entry,
    const Level& level,
    const std::string_view levelKey)
{
    std::vector<LevelFogDiagnostic> diags{};
    const std::string prefix = levelKey.empty() ? "level" : ("levels." + std::string(levelKey));

    // Collect level geometry Z bounds, underwater sectors, sky surfaces, and referenced world MAT basenames.
    bool hasZBounds = false;
    double minLevelZ = std::numeric_limits<double>::infinity();
    double maxLevelZ = -std::numeric_limits<double>::infinity();
    std::size_t underwaterSectorCount = 0u;
    std::size_t skySurfaceCount = 0u;
    std::set<std::string> levelMats{};

    for ( const Sector& sec : level.sectors )
    {
        if ( (sec.flags & SECF_Underwater) != 0 )
        {
            ++underwaterSectorCount;
        }
        for ( const Vertex& v : sec.vertices )
        {
            if ( std::isfinite(v.z) )
            {
                hasZBounds = true;
                minLevelZ = std::min(minLevelZ, v.z);
                maxLevelZ = std::max(maxLevelZ, v.z);
            }
        }
        for ( const Surface& sf : sec.surfaces )
        {
            if ( (sf.surfaceFlags & (SF_SkyCeiling | SF_SkyHorizon)) != 0 )
            {
                ++skySurfaceCount;
            }
            if ( !sf.material.empty() )
            {
                levelMats.insert(normalizeFogBasename(sf.material));
            }
        }
    }

    // 1. Validate base profile parameter consistency.
    if ( entry.base.enabled && entry.base.mode == LevelFogMode::Linear && entry.base.end <= entry.base.start )
    {
        diags.push_back({ LevelFogSeverity::Warning, "fogLinearEndNotGreaterThanStart", prefix + ".end",
            "linear fog end (" + formatFloat(entry.base.end) + ") should exceed start ("
                + formatFloat(entry.base.start) + ")" });
    }
    if ( entry.base.enabled && entry.base.mode == LevelFogMode::Exp2 && entry.base.density <= 0.0f )
    {
        diags.push_back({ LevelFogSeverity::Warning, "fogExp2ZeroDensity", prefix + ".density",
            "exp2 fog has density <= 0 and will produce no attenuation" });
    }
    if ( entry.base.enabled && entry.base.maxOpacity <= 0.0f )
    {
        diags.push_back({ LevelFogSeverity::Warning, "fogZeroMaxOpacity", prefix + ".maxOpacity",
            "fog is enabled with maxOpacity == 0 (geometry fog invisible)" });
    }

    // 2. Check sector IDs and ranges against level.sectors.size() and detect overlapping ranges.
    const auto sectorCount = static_cast<std::int32_t>(level.sectors.size());
    std::vector<const LevelFogSectorOverride*> ranges{};
    for ( std::size_t i = 0u; i < entry.sectorOverrides.size(); ++i )
    {
        const auto& ov = entry.sectorOverrides[i];
        const std::string keyStr = ov.isRange()
            ? (std::to_string(ov.minSector) + "-" + std::to_string(ov.maxSector))
            : std::to_string(ov.minSector);
        const std::string sPath = prefix + ".sectors." + keyStr;
        if ( ov.minSector < 0 || ov.maxSector < ov.minSector || ov.maxSector >= sectorCount )
        {
            diags.push_back({ LevelFogSeverity::Error, "fogSectorOutOfRange", sPath,
                "sector override '" + keyStr + "' exceeds level sector range 0.."
                    + std::to_string(sectorCount > 0 ? sectorCount - 1 : 0) });
        }
        if ( ov.isRange() )
        {
            for ( const auto* prev : ranges )
            {
                if ( ov.minSector <= prev->maxSector && prev->minSector <= ov.maxSector )
                {
                    diags.push_back({ LevelFogSeverity::Warning, "fogSectorRangeOverlap", sPath,
                        "sector range '" + keyStr + "' overlaps earlier range '"
                            + std::to_string(prev->minSector) + "-" + std::to_string(prev->maxSector) + "'" });
                }
            }
            ranges.push_back(&ov);
        }
    }

    // 3. Check heightZones against sector Z bounds.
    for ( std::size_t zi = 0u; zi < entry.heightZones.size(); ++zi )
    {
        const auto& hz = entry.heightZones[zi];
        const std::string zPath = prefix + ".heightZones[" + std::to_string(zi) + "]";
        if ( hz.minZ && hz.maxZ && *hz.minZ > *hz.maxZ )
        {
            diags.push_back({ LevelFogSeverity::Error, "fogHeightZoneInverted", zPath,
                "heightZone minZ exceeds maxZ" });
            continue;
        }
        if ( hasZBounds )
        {
            const bool entirelyAbove = hz.minZ && static_cast<double>(*hz.minZ) > maxLevelZ;
            const bool entirelyBelow = hz.maxZ && static_cast<double>(*hz.maxZ) < minLevelZ;
            if ( entirelyAbove || entirelyBelow )
            {
                diags.push_back({ LevelFogSeverity::Warning, "fogHeightZoneOutsideLevel", zPath,
                    "heightZone lies completely outside level sector Z bounds ["
                        + formatFloat(static_cast<float>(minLevelZ)) + ", "
                        + formatFloat(static_cast<float>(maxLevelZ)) + "]" });
            }
        }
    }

    // 4. Underwater sector advisory.
    if ( underwaterSectorCount > 0u && !entry.underwater )
    {
        diags.push_back({ LevelFogSeverity::Warning, "fogMissingUnderwaterOverride", prefix + ".underwater",
            "level has " + std::to_string(underwaterSectorCount)
                + " SECF_Underwater sector(s) but no 'underwater' fog override" });
    }

    // 5. Sky / exclude material reference check (only when level has world surfaces).
    if ( !levelMats.empty() )
    {
        for ( const std::string& sm : entry.skyMaterials )
        {
            const std::string norm = normalizeFogBasename(sm);
            if ( !levelMats.contains(norm) )
            {
                diags.push_back({ LevelFogSeverity::Info, "fogUnusedSkyMaterial", prefix + ".skyMaterials",
                    "skyMaterial '" + norm + "' is not referenced on world surfaces (may still be used by a 3DO sky)" });
            }
        }
        for ( const std::string& em : entry.excludeMaterials )
        {
            const std::string norm = normalizeFogBasename(em);
            if ( !levelMats.contains(norm) )
            {
                diags.push_back({ LevelFogSeverity::Info, "fogUnusedExcludeMaterial", prefix + ".excludeMaterials",
                    "excludeMaterial '" + norm + "' is not referenced on world surfaces (may still be used by a 3DO)" });
            }
        }
    }

    if ( skySurfaceCount > 0u && entry.base.enabled && entry.base.skyFogFactor == 0.0f )
    {
        diags.push_back({ LevelFogSeverity::Info, "fogSkyUntinted", prefix + ".skyFogFactor",
            "level has " + std::to_string(skySurfaceCount)
                + " sky surface(s) with skyFogFactor=0 (horizon will remain sharp against fogged geometry)" });
    }

    return diags;
}

LevelFogDocument scaffoldLevelFogForLevel(
    const Level& level,
    const std::string_view levelFilename,
    const LevelFogScaffoldOptions& options)
{
    LevelFogDocument doc{};
    doc.schemaVersion = kLevelFogSchemaVersion;

    std::string levelKey = normalizeFogLevelKey(levelFilename);
    if ( levelKey.empty() )
    {
        levelKey = "level.jkl";
    }

    // Inspect level bounding span, sky materials, and underwater sectors.
    bool hasBounds = false;
    double minX = 0.0, maxX = 0.0, minY = 0.0, maxY = 0.0;
    bool hasUnderwater = false;
    std::vector<std::string> skyMats{};

    for ( const Sector& sec : level.sectors )
    {
        if ( (sec.flags & SECF_Underwater) != 0 )
        {
            hasUnderwater = true;
        }
        for ( const Vertex& v : sec.vertices )
        {
            if ( !std::isfinite(v.x) || !std::isfinite(v.y) ) continue;
            if ( !hasBounds )
            {
                minX = maxX = v.x;
                minY = maxY = v.y;
                hasBounds = true;
            }
            else
            {
                minX = std::min(minX, v.x);
                maxX = std::max(maxX, v.x);
                minY = std::min(minY, v.y);
                maxY = std::max(maxY, v.y);
            }
        }
        if ( options.autoDetectSkyMaterials )
        {
            for ( const Surface& sf : sec.surfaces )
            {
                if ( (sf.surfaceFlags & (SF_SkyCeiling | SF_SkyHorizon)) != 0 && !sf.material.empty() )
                {
                    skyMats.push_back(sf.material);
                }
            }
        }
    }
    normalizeUniqueSorted(skyMats);

    const double span = hasBounds ? std::hypot(maxX - minX, maxY - minY) : 24.0;
    const float adaptiveEnd = std::clamp(static_cast<float>(span * 0.85), 8.0f, 80.0f);

    LevelFogEntry entry{};
    entry.base.enabled = true;
    entry.base.mode = LevelFogMode::Linear;
    entry.base.radial = true;
    entry.base.color = { 0.65f, 0.72f, 0.80f };
    entry.base.start = 2.0f;
    entry.base.end = adaptiveEnd;
    entry.base.density = 0.05f;
    entry.base.maxOpacity = 0.90f;
    entry.base.skyFogFactor = skyMats.empty() ? 0.0f : 0.30f;
    entry.base.emissiveAttenuation = 0.70f;
    entry.base.transitionSec = 0.40f;

    const std::string preset = sed::text::lowerAscii(options.preset);
    if ( preset == "canyon" )
    {
        entry.base.color = { 180.0f / 255.0f, 196.0f / 255.0f, 215.0f / 255.0f };
        entry.base.radial = false;
        entry.base.start = -2.0f;
        entry.base.end = std::max(18.0f, adaptiveEnd);
        entry.base.skyFogFactor = 0.35f;
    }
    else if ( preset == "horror" )
    {
        entry.base.mode = LevelFogMode::Exp2;
        entry.base.color = { 0.06f, 0.07f, 0.09f };
        entry.base.start = 0.5f;
        entry.base.end = 10.0f;
        entry.base.density = 0.14f;
        entry.base.maxOpacity = 0.96f;
        entry.base.emissiveAttenuation = 0.50f;
    }
    else if ( preset == "underwater" )
    {
        entry.base.color = { 24.0f / 255.0f, 75.0f / 255.0f, 85.0f / 255.0f };
        entry.base.start = -1.0f;
        entry.base.end = 5.0f;
        entry.base.maxOpacity = 0.95f;
        entry.base.skyFogFactor = 0.95f;
    }
    else if ( preset == "clear" )
    {
        entry.base.enabled = false;
        entry.base.mode = LevelFogMode::Off;
    }

    if ( options.baseOverride )
    {
        applyLevelFogPatch(entry.base, *options.baseOverride);
        if ( entry.base.mode == LevelFogMode::Off )
        {
            entry.base.enabled = false;
        }
    }

    entry.skyMaterials = std::move(skyMats);

    if ( options.autoDetectUnderwater && hasUnderwater )
    {
        LevelFogPatch uw{};
        uw.enabled = true;
        uw.mode = LevelFogMode::Linear;
        uw.color = std::array<float, 3>{ 24.0f / 255.0f, 75.0f / 255.0f, 85.0f / 255.0f };
        uw.start = -1.0f;
        uw.end = 4.5f;
        uw.maxOpacity = 0.95f;
        uw.skyFogFactor = 0.95f;
        uw.transitionSec = 0.25f;
        entry.underwater = std::move(uw);
    }

    doc.levels[levelKey] = std::move(entry);
    return doc;
}

} // namespace sed::assets
