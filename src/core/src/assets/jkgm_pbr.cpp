#include "sed/assets/jkgm_pbr.hpp"

#include "sed/assets/mat.hpp"
#include "sed/binary_reader.hpp"
#include "sed/float_chars.hpp"
#include "sed/render/software_snapshot.hpp"
#include "sed/text.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iomanip>
#include <locale>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace sed::assets
{
namespace
{

// ---------------------------------------------------------------------------
// Clean-room RFC 1321 MD5 (matches OpenJKDF2 src/General/md5.c output)
// ---------------------------------------------------------------------------

struct Md5State
{
    std::array<std::uint32_t, 4> h{ 0x67452301u, 0xEFCDAB89u, 0x98BADCFEu, 0x10325476u };
    std::array<std::uint8_t, 64> block{};
    std::uint64_t totalBytes{ 0u };
    std::size_t blockLen{ 0u };
};

void md5ProcessBlock(std::array<std::uint32_t, 4>& state, const std::uint8_t block[64]) noexcept
{
    static constexpr std::array<std::uint32_t, 64> kShift{
        7u, 12u, 17u, 22u, 7u, 12u, 17u, 22u, 7u, 12u, 17u, 22u, 7u, 12u, 17u, 22u,
        5u,  9u, 14u, 20u, 5u,  9u, 14u, 20u, 5u,  9u, 14u, 20u, 5u,  9u, 14u, 20u,
        4u, 11u, 16u, 23u, 4u, 11u, 16u, 23u, 4u, 11u, 16u, 23u, 4u, 11u, 16u, 23u,
        6u, 10u, 15u, 21u, 6u, 10u, 15u, 21u, 6u, 10u, 15u, 21u, 6u, 10u, 15u, 21u,
    };
    static constexpr std::array<std::uint32_t, 64> kConst{
        0xd76aa478u, 0xe8c7b756u, 0x242070dbu, 0xc1bdceeeu,
        0xf57c0fafu, 0x4787c62au, 0xa8304613u, 0xfd469501u,
        0x698098d8u, 0x8b44f7afu, 0xffff5bb1u, 0x895cd7beu,
        0x6b901122u, 0xfd987193u, 0xa679438eu, 0x49b40821u,
        0xf61e2562u, 0xc040b340u, 0x265e5a51u, 0xe9b6c7aau,
        0xd62f105du, 0x02441453u, 0xd8a1e681u, 0xe7d3fbc8u,
        0x21e1cde6u, 0xc33707d6u, 0xf4d50d87u, 0x455a14edu,
        0xa9e3e905u, 0xfcefa3f8u, 0x676f02d9u, 0x8d2a4c8au,
        0xfffa3942u, 0x8771f681u, 0x6d9d6122u, 0xfde5380cu,
        0xa4beea44u, 0x4bdecfa9u, 0xf6bb4b60u, 0xbebfbc70u,
        0x289b7ec6u, 0xeaa127fau, 0xd4ef3085u, 0x04881d05u,
        0xd9d4d039u, 0xe6db99e5u, 0x1fa27cf8u, 0xc4ac5665u,
        0xf4292244u, 0x432aff97u, 0xab9423a7u, 0xfc93a039u,
        0x655b59c3u, 0x8f0ccc92u, 0xffeff47du, 0x85845dd1u,
        0x6fa87e4fu, 0xfe2ce6e0u, 0xa3014314u, 0x4e0811a1u,
        0xf7537e82u, 0xbd3af235u, 0x2ad7d2bbu, 0xeb86d391u,
    };

    std::array<std::uint32_t, 16> m{};
    for ( std::size_t i = 0u; i < 16u; ++i )
    {
        m[i] = static_cast<std::uint32_t>(block[i * 4u + 0u])
             | (static_cast<std::uint32_t>(block[i * 4u + 1u]) << 8u)
             | (static_cast<std::uint32_t>(block[i * 4u + 2u]) << 16u)
             | (static_cast<std::uint32_t>(block[i * 4u + 3u]) << 24u);
    }

    std::uint32_t a = state[0];
    std::uint32_t b = state[1];
    std::uint32_t c = state[2];
    std::uint32_t d = state[3];

    for ( std::uint32_t i = 0u; i < 64u; ++i )
    {
        std::uint32_t f = 0u;
        std::uint32_t g = 0u;
        if ( i < 16u )
        {
            f = (b & c) | ((~b) & d);
            g = i;
        }
        else if ( i < 32u )
        {
            f = (d & b) | ((~d) & c);
            g = (5u * i + 1u) % 16u;
        }
        else if ( i < 48u )
        {
            f = b ^ c ^ d;
            g = (3u * i + 5u) % 16u;
        }
        else
        {
            f = c ^ (b | (~d));
            g = (7u * i) % 16u;
        }
        const std::uint32_t tmp = d;
        d = c;
        c = b;
        b = b + std::rotl(a + f + kConst[i] + m[g], static_cast<int>(kShift[i]));
        a = tmp;
    }

    state[0] += a;
    state[1] += b;
    state[2] += c;
    state[3] += d;
}

void md5UpdateBytes(Md5State& st, const std::uint8_t* data, std::size_t len) noexcept
{
    st.totalBytes += static_cast<std::uint64_t>(len);
    std::size_t idx = 0u;
    if ( st.blockLen > 0u )
    {
        const std::size_t take = std::min(len, 64u - st.blockLen);
        std::memcpy(st.block.data() + st.blockLen, data, take);
        st.blockLen += take;
        idx += take;
        if ( st.blockLen == 64u )
        {
            md5ProcessBlock(st.h, st.block.data());
            st.blockLen = 0u;
        }
    }
    while ( idx + 64u <= len )
    {
        md5ProcessBlock(st.h, data + idx);
        idx += 64u;
    }
    if ( idx < len )
    {
        st.blockLen = len - idx;
        std::memcpy(st.block.data(), data + idx, st.blockLen);
    }
}

void md5UpdateU32LE(Md5State& st, const std::uint32_t v) noexcept
{
    const std::uint8_t b[4]{
        static_cast<std::uint8_t>(v & 0xFFu),
        static_cast<std::uint8_t>((v >> 8u) & 0xFFu),
        static_cast<std::uint8_t>((v >> 16u) & 0xFFu),
        static_cast<std::uint8_t>((v >> 24u) & 0xFFu),
    };
    md5UpdateBytes(st, b, 4u);
}

void md5UpdateU16LE(Md5State& st, const std::uint16_t v) noexcept
{
    const std::uint8_t b[2]{
        static_cast<std::uint8_t>(v & 0xFFu),
        static_cast<std::uint8_t>((v >> 8u) & 0xFFu),
    };
    md5UpdateBytes(st, b, 2u);
}

std::string md5FinishHex(Md5State& st)
{
    const std::uint64_t bitCount = st.totalBytes * 8u;
    const std::uint8_t padStart = 0x80u;
    md5UpdateBytes(st, &padStart, 1u);
    static constexpr std::array<std::uint8_t, 64> kZeros{};
    if ( st.blockLen > 56u )
    {
        md5UpdateBytes(st, kZeros.data(), 64u - st.blockLen);
    }
    if ( st.blockLen < 56u )
    {
        md5UpdateBytes(st, kZeros.data(), 56u - st.blockLen);
    }
    std::uint8_t lenBuf[8]{};
    for ( std::size_t i = 0u; i < 8u; ++i )
    {
        lenBuf[i] = static_cast<std::uint8_t>((bitCount >> (i * 8u)) & 0xFFu);
    }
    md5UpdateBytes(st, lenBuf, 8u);

    static constexpr char kHex[] = "0123456789abcdef";
    std::string out(32u, '0');
    for ( std::size_t i = 0u; i < 4u; ++i )
    {
        for ( std::size_t b = 0u; b < 4u; ++b )
        {
            const std::uint8_t byte = static_cast<std::uint8_t>((st.h[i] >> (b * 8u)) & 0xFFu);
            out[(i * 4u + b) * 2u + 0u] = kHex[(byte >> 4u) & 0xFu];
            out[(i * 4u + b) * 2u + 1u] = kHex[byte & 0xFu];
        }
    }
    return out;
}

// ---------------------------------------------------------------------------
// Bounded JSON parser (uses sed::text::fromChars for floating-point values)
// ---------------------------------------------------------------------------

constexpr std::size_t kMaxJsonDepth = 64u;
constexpr std::size_t kMaxJsonNodes = 250000u;

struct JkgmJson
{
    enum class Kind : std::uint8_t { Null, Bool, Number, String, Array, Object };
    Kind kind{ Kind::Null };
    bool boolVal{ false };
    double numVal{ 0.0 };
    std::int64_t intVal{ 0 };
    bool isExactInt{ false };
    std::string strVal{};
    std::vector<JkgmJson> arrVal{};
    std::vector<std::pair<std::string, JkgmJson>> objVal{};

    [[nodiscard]] const JkgmJson* find(const std::string_view key) const noexcept
    {
        if ( kind != Kind::Object ) return nullptr;
        for ( const auto& [k, v] : objVal )
        {
            if ( k == key ) return &v;
        }
        return nullptr;
    }
};

class JkgmJsonParser
{
public:
    explicit JkgmJsonParser(const std::string_view src) noexcept : src_(src) {}

    bool parse(JkgmJson& out, std::string& err)
    {
        skipWs();
        if ( !parseValue(out, 0u, err) ) return false;
        skipWs();
        if ( pos_ != src_.size() )
        {
            err = "unexpected trailing characters after JSON document";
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
            if ( c == ' ' || c == '\t' || c == '\r' || c == '\n' ) ++pos_;
            else break;
        }
    }

    bool parseValue(JkgmJson& out, const std::size_t depth, std::string& err)
    {
        if ( depth > kMaxJsonDepth ) { err = "JSON nesting depth exceeds limit"; return false; }
        if ( ++nodes_ > kMaxJsonNodes ) { err = "JSON node count exceeds limit"; return false; }
        skipWs();
        if ( pos_ >= src_.size() ) { err = "unexpected end of JSON input"; return false; }
        const char c = src_[pos_];
        if ( c == '{' ) return parseObject(out, depth + 1u, err);
        if ( c == '[' ) return parseArray(out, depth + 1u, err);
        if ( c == '"' ) { out.kind = JkgmJson::Kind::String; return parseString(out.strVal, err); }
        if ( c == 't' && src_.substr(pos_, 4u) == "true" ) { pos_ += 4u; out.kind = JkgmJson::Kind::Bool; out.boolVal = true; return true; }
        if ( c == 'f' && src_.substr(pos_, 5u) == "false" ) { pos_ += 5u; out.kind = JkgmJson::Kind::Bool; out.boolVal = false; return true; }
        if ( c == 'n' && src_.substr(pos_, 4u) == "null" ) { pos_ += 4u; out.kind = JkgmJson::Kind::Null; return true; }
        if ( c == '-' || (c >= '0' && c <= '9') ) return parseNumber(out, err);
        err = "invalid JSON value token";
        return false;
    }

    bool parseString(std::string& out, std::string& err)
    {
        if ( pos_ >= src_.size() || src_[pos_] != '"' ) { err = "expected '\"'"; return false; }
        ++pos_;
        out.clear();
        while ( pos_ < src_.size() )
        {
            const unsigned char ch = static_cast<unsigned char>(src_[pos_++]);
            if ( ch == '"' ) return true;
            if ( ch < 0x20u ) { err = "unescaped control character in JSON string"; return false; }
            if ( ch == '\\' )
            {
                if ( pos_ >= src_.size() ) { err = "truncated escape in JSON string"; return false; }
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
                        if ( pos_ + 4u > src_.size() ) { err = "truncated \\u escape"; return false; }
                        const auto code = sed::text::parseInt<std::uint32_t>(src_.substr(pos_, 4u), 16);
                        if ( !code ) { err = "invalid \\u escape"; return false; }
                        pos_ += 4u;
                        if ( *code < 0x80u ) out.push_back(static_cast<char>(*code));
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
                    default: err = "unsupported escape sequence"; return false;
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

    bool parseNumber(JkgmJson& out, std::string& err)
    {
        const std::size_t start = pos_;
        if ( pos_ < src_.size() && src_[pos_] == '-' ) ++pos_;
        if ( pos_ >= src_.size() ) { err = "malformed JSON number"; return false; }
        if ( src_[pos_] == '0' )
        {
            ++pos_;
            if ( pos_ < src_.size() && src_[pos_] >= '0' && src_[pos_] <= '9' ) { err = "leading zero in number"; return false; }
        }
        else if ( src_[pos_] >= '1' && src_[pos_] <= '9' )
        {
            while ( pos_ < src_.size() && src_[pos_] >= '0' && src_[pos_] <= '9' ) ++pos_;
        }
        else { err = "malformed JSON number"; return false; }

        bool fracOrExp = false;
        if ( pos_ < src_.size() && src_[pos_] == '.' )
        {
            fracOrExp = true;
            ++pos_;
            if ( pos_ >= src_.size() || src_[pos_] < '0' || src_[pos_] > '9' ) { err = "malformed fractional number"; return false; }
            while ( pos_ < src_.size() && src_[pos_] >= '0' && src_[pos_] <= '9' ) ++pos_;
        }
        if ( pos_ < src_.size() && (src_[pos_] == 'e' || src_[pos_] == 'E') )
        {
            fracOrExp = true;
            ++pos_;
            if ( pos_ < src_.size() && (src_[pos_] == '+' || src_[pos_] == '-') ) ++pos_;
            if ( pos_ >= src_.size() || src_[pos_] < '0' || src_[pos_] > '9' ) { err = "malformed exponent"; return false; }
            while ( pos_ < src_.size() && src_[pos_] >= '0' && src_[pos_] <= '9' ) ++pos_;
        }

        const std::string_view token = src_.substr(start, pos_ - start);
        double dVal = 0.0;
        const auto res = sed::text::fromChars(token.data(), token.data() + token.size(), dVal);
        if ( res.ec != std::errc{} || res.ptr != token.data() + token.size() || !std::isfinite(dVal) )
        {
            err = "non-finite or out-of-range JSON number";
            return false;
        }
        out.kind = JkgmJson::Kind::Number;
        out.numVal = dVal;
        out.isExactInt = false;
        if ( !fracOrExp )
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

    bool parseArray(JkgmJson& out, const std::size_t depth, std::string& err)
    {
        ++pos_;
        out.kind = JkgmJson::Kind::Array;
        out.arrVal.clear();
        skipWs();
        if ( pos_ < src_.size() && src_[pos_] == ']' ) { ++pos_; return true; }
        for ( ;; )
        {
            JkgmJson item{};
            if ( !parseValue(item, depth, err) ) return false;
            out.arrVal.push_back(std::move(item));
            skipWs();
            if ( pos_ >= src_.size() ) { err = "unterminated array"; return false; }
            if ( src_[pos_] == ']' ) { ++pos_; return true; }
            if ( src_[pos_] != ',' ) { err = "expected ',' or ']'"; return false; }
            ++pos_;
        }
    }

    bool parseObject(JkgmJson& out, const std::size_t depth, std::string& err)
    {
        ++pos_;
        out.kind = JkgmJson::Kind::Object;
        out.objVal.clear();
        skipWs();
        if ( pos_ < src_.size() && src_[pos_] == '}' ) { ++pos_; return true; }
        std::set<std::string> seen{};
        for ( ;; )
        {
            skipWs();
            std::string key{};
            if ( !parseString(key, err) ) return false;
            if ( !seen.insert(key).second ) { err = "duplicate key '" + key + "'"; return false; }
            skipWs();
            if ( pos_ >= src_.size() || src_[pos_] != ':' ) { err = "expected ':'"; return false; }
            ++pos_;
            JkgmJson val{};
            if ( !parseValue(val, depth, err) ) return false;
            out.objVal.emplace_back(std::move(key), std::move(val));
            skipWs();
            if ( pos_ >= src_.size() ) { err = "unterminated object"; return false; }
            if ( src_[pos_] == '}' ) { ++pos_; return true; }
            if ( src_[pos_] != ',' ) { err = "expected ',' or '}'"; return false; }
            ++pos_;
        }
    }

    std::string_view src_{};
    std::size_t pos_{ 0u };
    std::size_t nodes_{ 0u };
};

bool isValidMd5Hex(const std::string_view s) noexcept
{
    if ( s.size() != 32u ) return false;
    for ( const unsigned char ch : s )
    {
        if ( !std::isxdigit(ch) ) return false;
    }
    return true;
}

bool isLowercaseMd5Hex(const std::string_view s) noexcept
{
    if ( s.size() != 32u ) return false;
    for ( const unsigned char ch : s )
    {
        if ( !((ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f')) ) return false;
    }
    return true;
}

bool hasUnsafeRelativePath(const std::string_view path) noexcept
{
    if ( path.empty() ) return false;
    if ( path.front() == '/' || path.front() == '\\' ) return true;
    for ( const unsigned char ch : path )
    {
        if ( ch < 0x20u || ch == 0x7fu || ch == ':' ) return true;
    }
    std::size_t start = 0u;
    while ( start <= path.size() )
    {
        const std::size_t sep = path.find_first_of("/\\", start);
        const std::string_view seg = (sep == std::string_view::npos)
            ? path.substr(start) : path.substr(start, sep - start);
        if ( seg == ".." ) return true;
        if ( sep == std::string_view::npos ) break;
        start = sep + 1u;
    }
    return false;
}

bool containsCI(const std::string_view haystack, const std::string_view needle) noexcept
{
    if ( haystack.empty() || needle.empty() || needle.size() > haystack.size() ) return false;
    for ( std::size_t i = 0u; i + needle.size() <= haystack.size(); ++i )
    {
        bool match = true;
        for ( std::size_t j = 0u; j < needle.size(); ++j )
        {
            if ( std::tolower(static_cast<unsigned char>(haystack[i + j]))
                 != std::tolower(static_cast<unsigned char>(needle[j])) )
            {
                match = false;
                break;
            }
        }
        if ( match ) return true;
    }
    return false;
}

std::string matBasenameLower(const std::string_view name)
{
    const std::size_t sep = name.find_last_of("/\\");
    const std::string_view base = (sep == std::string_view::npos) ? name : name.substr(sep + 1u);
    return sed::text::lowerAscii(base);
}

std::string jsonEscapeStr(const std::string_view s)
{
    std::string out;
    out.reserve(s.size() + 2u);
    out.push_back('"');
    for ( const unsigned char ch : s )
    {
        switch ( ch )
        {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default: out.push_back(static_cast<char>(ch)); break;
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

#pragma pack(push, 1)
struct RawMatHeader
{
    char tag[4]{};
    std::int32_t version{};
    std::int32_t matType{};
    std::int32_t celCount{};
    std::int32_t textureCount{};
    sed::ColorInfo colorInfo{};
};
struct RawMatTexInfo
{
    std::int32_t words[10]{};
};
struct RawMatTexData
{
    std::int32_t sizeX{};
    std::int32_t sizeY{};
    std::int32_t alphaFlags{};
    std::int32_t pad1{};
    std::int32_t pad2{};
    std::int32_t numMipMaps{};
};
#pragma pack(pop)

template <typename T>
T readRaw(sed::ByteReader& r)
{
    const auto bytes = r.readBytes(sizeof(T));
    T out{};
    std::memcpy(&out, bytes.data(), sizeof(T));
    return out;
}

struct ParsedRawMatCel
{
    std::int32_t cel{ 0 };
    std::uint32_t width{ 0u };
    std::uint32_t height{ 0u };
    bool is16Bit{ false };
    bool alphaEnabled{ false };
    std::vector<std::uint8_t> indexedMip0{};
    std::vector<std::uint16_t> words16Mip0{};
};

std::vector<ParsedRawMatCel> extractRawMatCels(const std::span<const std::byte> matBytes)
{
    sed::ByteReader r(matBytes);
    const RawMatHeader hdr = readRaw<RawMatHeader>(r);
    if ( std::string_view(hdr.tag, 4u) != "MAT " || hdr.version != 0x32 )
    {
        throw std::runtime_error("not a valid v0x32 MAT file");
    }
    if ( hdr.matType != 2 || hdr.celCount <= 0 || hdr.textureCount <= 0 )
    {
        throw std::runtime_error("MAT does not contain texture cels");
    }
    const bool is16Bit = hdr.colorInfo.mode != sed::ColorMode::Indexed
        && hdr.colorInfo.mode != sed::ColorMode::IndexedCols;
    const std::size_t pixelSize = is16Bit ? 2u : 1u;
    if ( (is16Bit && hdr.colorInfo.bpp != 16u) || (!is16Bit && hdr.colorInfo.bpp != 8u) )
    {
        throw std::runtime_error("jkgm signature requires 8-bit indexed or 16-bit MAT");
    }
    if ( static_cast<std::size_t>(hdr.celCount) > r.remaining() / sizeof(RawMatTexInfo) )
    {
        throw std::runtime_error("MAT cel headers truncated");
    }

    std::vector<std::int32_t> celToTex(static_cast<std::size_t>(hdr.celCount), 0);
    for ( std::int32_t i = 0; i < hdr.celCount; ++i )
    {
        const RawMatTexInfo ti = readRaw<RawMatTexInfo>(r);
        if ( (ti.words[0] & 8) == 0 || ti.words[9] < 0 || ti.words[9] >= hdr.textureCount )
        {
            throw std::runtime_error("MAT cel texture selector out of range");
        }
        celToTex[static_cast<std::size_t>(i)] = ti.words[9];
    }

    struct RawTexRecord
    {
        std::uint32_t w{ 0u };
        std::uint32_t h{ 0u };
        bool alphaEnabled{ false };
        std::vector<std::uint8_t> idx{};
        std::vector<std::uint16_t> words{};
    };
    std::vector<RawTexRecord> textures(static_cast<std::size_t>(hdr.textureCount));
    for ( std::int32_t t = 0; t < hdr.textureCount; ++t )
    {
        const RawMatTexData td = readRaw<RawMatTexData>(r);
        if ( td.sizeX <= 0 || td.sizeY <= 0 || td.sizeX > 4096 || td.sizeY > 4096 || td.numMipMaps <= 0 )
        {
            throw std::runtime_error("invalid MAT texture header");
        }
        RawTexRecord rec{};
        rec.w = static_cast<std::uint32_t>(td.sizeX);
        rec.h = static_cast<std::uint32_t>(td.sizeY);
        rec.alphaEnabled = (td.alphaFlags & 1) != 0;

        std::uint32_t mw = rec.w;
        std::uint32_t mh = rec.h;
        for ( std::int32_t m = 0; m < td.numMipMaps; ++m )
        {
            const std::size_t pxCount = static_cast<std::size_t>(mw) * static_cast<std::size_t>(mh);
            const std::size_t byteCount = pxCount * pixelSize;
            if ( byteCount > r.remaining() )
            {
                throw std::runtime_error("MAT mip pixel payload truncated");
            }
            const auto rawMip = r.readBytes(byteCount);
            if ( m == 0 )
            {
                if ( is16Bit )
                {
                    rec.words.resize(pxCount);
                    for ( std::size_t p = 0u; p < pxCount; ++p )
                    {
                        const std::uint16_t lo = std::to_integer<std::uint8_t>(rawMip[p * 2u + 0u]);
                        const std::uint16_t hi = std::to_integer<std::uint8_t>(rawMip[p * 2u + 1u]);
                        rec.words[p] = static_cast<std::uint16_t>(lo | (hi << 8u));
                    }
                }
                else
                {
                    rec.idx.resize(pxCount);
                    std::memcpy(rec.idx.data(), rawMip.data(), pxCount);
                }
            }
            mw = std::max(1u, mw / 2u);
            mh = std::max(1u, mh / 2u);
        }
        textures[static_cast<std::size_t>(t)] = std::move(rec);
    }

    std::vector<ParsedRawMatCel> out{};
    out.reserve(static_cast<std::size_t>(hdr.celCount));
    for ( std::int32_t c = 0; c < hdr.celCount; ++c )
    {
        const RawTexRecord& src = textures[static_cast<std::size_t>(celToTex[static_cast<std::size_t>(c)])];
        ParsedRawMatCel cel{};
        cel.cel = c;
        cel.width = src.w;
        cel.height = src.h;
        cel.is16Bit = is16Bit;
        cel.alphaEnabled = src.alphaEnabled;
        cel.indexedMip0 = src.idx;
        cel.words16Mip0 = src.words;
        out.push_back(std::move(cel));
    }
    return out;
}

} // namespace

bool isUnsafeJkgmRelativePath(const std::string_view path) noexcept
{
    return hasUnsafeRelativePath(path);
}

bool isSafeJkgmFilenameStem(const std::string_view stem) noexcept
{
    if ( stem.empty() || stem == "." || stem == ".." )
    {
        return false;
    }
    for ( const unsigned char ch : stem )
    {
        if ( ch < 0x20u || ch == 0x7fu || ch == '/' || ch == '\\' || ch == ':' )
        {
            return false;
        }
    }
    return true;
}

std::string md5Hex(const std::span<const std::byte> data)
{
    Md5State st{};
    if ( !data.empty() )
    {
        md5UpdateBytes(st, reinterpret_cast<const std::uint8_t*>(data.data()), data.size());
    }
    return md5FinishHex(st);
}

std::string computeJkgmSignatureMd5From16Bit(
    const std::uint32_t width,
    const std::uint32_t height,
    const std::span<const std::uint16_t> pixelsLE)
{
    if ( width == 0u || height == 0u
         || static_cast<std::uint64_t>(width) * static_cast<std::uint64_t>(height) != pixelsLE.size() )
    {
        throw std::invalid_argument("jkgm 16-bit signature: pixel buffer does not match width * height");
    }
    Md5State st{};
    md5UpdateU32LE(st, width);
    md5UpdateU32LE(st, height);
    for ( const std::uint16_t w : pixelsLE )
    {
        md5UpdateU16LE(st, w);
    }
    return md5FinishHex(st);
}

std::string computeJkgmSignatureMd5FromIndexed(
    const std::uint32_t width,
    const std::uint32_t height,
    const std::span<const std::uint8_t> indices,
    const CmpPalette& scenePalette,
    const bool isAlphaTex)
{
    if ( width == 0u || height == 0u
         || static_cast<std::uint64_t>(width) * static_cast<std::uint64_t>(height) != indices.size() )
    {
        throw std::invalid_argument("jkgm indexed signature: index buffer does not match width * height");
    }
    // Exact byte-level match to OpenJKDF2 src/Platform/GL/jkgm.cpp::jkgm_get_tex_hash.
    Md5State st{};
    md5UpdateU32LE(st, width);
    md5UpdateU32LE(st, height);
    for ( const std::uint8_t val : indices )
    {
        const CmpColor& c = scenePalette[val];
        const std::uint8_t b = c.r;
        const std::uint8_t g = c.g;
        const std::uint8_t r = c.b;
        if ( isAlphaTex )
        {
            const std::uint16_t rgb565 = static_cast<std::uint16_t>(
                (((b >> 3u) & 0x1Fu) << 0u)
                | (((g >> 2u) & 0x3Fu) << 5u)
                | (((r >> 3u) & 0x1Fu) << 11u));
            md5UpdateU16LE(st, rgb565);
        }
        else
        {
            const std::uint16_t argb1555 = static_cast<std::uint16_t>(
                (((b >> 3u) & 0x1Fu) << 0u)
                | (((g >> 3u) & 0x1Fu) << 5u)
                | (((r >> 3u) & 0x1Fu) << 10u)
                | (val == 0u ? 0u : 0x8000u));
            md5UpdateU16LE(st, argb1555);
        }
    }
    return md5FinishHex(st);
}

std::vector<JkgmCelSignature> computeJkgmMatCelSignatures(
    const std::span<const std::byte> matBytes,
    const CmpPalette* scenePalette)
{
    const auto cels = extractRawMatCels(matBytes);
    std::vector<JkgmCelSignature> out{};
    out.reserve(cels.size());
    for ( const ParsedRawMatCel& cel : cels )
    {
        JkgmCelSignature sig{};
        sig.cel = cel.cel;
        sig.width = cel.width;
        sig.height = cel.height;
        sig.is16Bit = cel.is16Bit;
        sig.alphaEnabled = cel.alphaEnabled;
        if ( cel.is16Bit )
        {
            sig.md5Hex = computeJkgmSignatureMd5From16Bit(cel.width, cel.height, cel.words16Mip0);
        }
        else
        {
            if ( !scenePalette )
            {
                throw std::runtime_error("8-bit indexed MAT requires a CMP scene palette to compute jkgm signature");
            }
            sig.md5Hex = computeJkgmSignatureMd5FromIndexed(
                cel.width, cel.height, cel.indexedMip0, *scenePalette, cel.alphaEnabled);
        }
        out.push_back(std::move(sig));
    }
    return out;
}

JkgmParseResult parseJkgmMetadataJson(const std::string_view jsonText)
{
    JkgmParseResult result{};
    if ( jsonText.empty() )
    {
        result.diagnostics.push_back({ JkgmSeverity::Error, "jkgmEmptyInput", "",
            "JKGM metadata JSON is empty" });
        return result;
    }
    if ( jsonText.size() > kJkgmMetadataMaxBytes )
    {
        result.diagnostics.push_back({ JkgmSeverity::Error, "jkgmFileTooLarge", "",
            "JKGM metadata JSON exceeds 4 MiB limit" });
        return result;
    }

    JkgmJson root{};
    std::string err{};
    JkgmJsonParser parser(jsonText);
    if ( !parser.parse(root, err) )
    {
        result.diagnostics.push_back({ JkgmSeverity::Error, "jkgmJsonSyntaxError", "", err });
        return result;
    }
    if ( root.kind != JkgmJson::Kind::Object )
    {
        result.diagnostics.push_back({ JkgmSeverity::Error, "jkgmRootNotObject", "",
            "JKGM metadata root must be a JSON object" });
        return result;
    }

    const JkgmJson* mats = root.find("materials");
    if ( !mats )
    {
        if ( root.find("replace") )
        {
            result.diagnostics.push_back({ JkgmSeverity::Error, "jkgmWrongRootKey", "replace",
                "OpenJKDF2 jkgm.cpp reads root array 'materials', not 'replace'" });
        }
        else
        {
            result.diagnostics.push_back({ JkgmSeverity::Error, "jkgmMissingMaterialsArray", "materials",
                "JKGM metadata requires a 'materials' array" });
        }
        return result;
    }
    if ( mats->kind != JkgmJson::Kind::Array )
    {
        result.diagnostics.push_back({ JkgmSeverity::Error, "jkgmMaterialsNotArray", "materials",
            "'materials' must be a JSON array" });
        return result;
    }

    for ( std::size_t i = 0u; i < mats->arrVal.size(); ++i )
    {
        const JkgmJson& item = mats->arrVal[i];
        const std::string itemPath = "materials[" + std::to_string(i) + "]";
        if ( item.kind != JkgmJson::Kind::Object )
        {
            result.diagnostics.push_back({ JkgmSeverity::Error, "jkgmEntryNotObject", itemPath,
                "material entry must be an object" });
            continue;
        }
        JkgmMaterialEntry entry{};

        const auto readMap = [&](const char* key, std::string& dst)
        {
            const JkgmJson* v = item.find(key);
            if ( !v || v->kind == JkgmJson::Kind::Null ) return;
            if ( v->kind != JkgmJson::Kind::String )
            {
                result.diagnostics.push_back({ JkgmSeverity::Error, "jkgmInvalidFieldType",
                    itemPath + "." + key, std::string("'") + key + "' must be a string" });
                return;
            }
            dst = v->strVal;
        };
        readMap("albedo_map", entry.albedoMap);
        readMap("emissive_map", entry.emissiveMap);
        readMap("normal_map", entry.normalMap);
        readMap("roughness_map", entry.roughnessMap);
        readMap("metallic_map", entry.metallicMap);
        readMap("displacement_map", entry.displacementMap);

        if ( const JkgmJson* af = item.find("albedo_factor"); af && af->kind != JkgmJson::Kind::Null )
        {
            if ( af->kind == JkgmJson::Kind::Array && af->arrVal.size() == 4u
                 && af->arrVal[0].kind == JkgmJson::Kind::Number && af->arrVal[1].kind == JkgmJson::Kind::Number
                 && af->arrVal[2].kind == JkgmJson::Kind::Number && af->arrVal[3].kind == JkgmJson::Kind::Number )
            {
                entry.albedoFactor = std::array<float, 4>{
                    static_cast<float>(af->arrVal[0].numVal),
                    static_cast<float>(af->arrVal[1].numVal),
                    static_cast<float>(af->arrVal[2].numVal),
                    static_cast<float>(af->arrVal[3].numVal),
                };
            }
            else
            {
                result.diagnostics.push_back({ JkgmSeverity::Error, "jkgmInvalidAlbedoFactor",
                    itemPath + ".albedo_factor", "'albedo_factor' must be [r, g, b, a] numbers" });
            }
        }

        if ( const JkgmJson* ef = item.find("emissive_factor"); ef && ef->kind != JkgmJson::Kind::Null )
        {
            if ( ef->kind == JkgmJson::Kind::Array && ef->arrVal.size() == 3u
                 && ef->arrVal[0].kind == JkgmJson::Kind::Number && ef->arrVal[1].kind == JkgmJson::Kind::Number
                 && ef->arrVal[2].kind == JkgmJson::Kind::Number )
            {
                entry.emissiveFactor = std::array<float, 3>{
                    static_cast<float>(ef->arrVal[0].numVal),
                    static_cast<float>(ef->arrVal[1].numVal),
                    static_cast<float>(ef->arrVal[2].numVal),
                };
            }
            else
            {
                result.diagnostics.push_back({ JkgmSeverity::Error, "jkgmInvalidEmissiveFactor",
                    itemPath + ".emissive_factor", "'emissive_factor' must be [r, g, b] numbers" });
            }
        }

        if ( const JkgmJson* rf = item.find("roughness_factor"); rf && rf->kind != JkgmJson::Kind::Null )
        {
            if ( rf->kind == JkgmJson::Kind::Number )
            {
                entry.roughnessFactor = static_cast<float>(rf->numVal);
            }
            else
            {
                result.diagnostics.push_back({ JkgmSeverity::Error, "jkgmInvalidFieldType",
                    itemPath + ".roughness_factor", "'roughness_factor' must be a number" });
            }
        }

        if ( const JkgmJson* mf = item.find("metallic_factor"); mf && mf->kind != JkgmJson::Kind::Null )
        {
            if ( mf->kind == JkgmJson::Kind::Number )
            {
                entry.metallicFactor = static_cast<float>(mf->numVal);
            }
            else
            {
                result.diagnostics.push_back({ JkgmSeverity::Error, "jkgmInvalidFieldType",
                    itemPath + ".metallic_factor", "'metallic_factor' must be a number" });
            }
        }

        if ( const JkgmJson* df = item.find("displacement_factor"); df && df->kind != JkgmJson::Kind::Null )
        {
            if ( df->kind == JkgmJson::Kind::Number )
            {
                entry.displacementFactor = static_cast<float>(df->numVal);
            }
            else
            {
                result.diagnostics.push_back({ JkgmSeverity::Error, "jkgmInvalidFieldType",
                    itemPath + ".displacement_factor", "'displacement_factor' must be a number" });
            }
        }

        // Exact jkgm.cpp:540 constant_albedo rule: no albedo_map + (albedo_factor or emissive_map).
        entry.constantAlbedo = entry.albedoMap.empty()
            && (entry.albedoFactor.has_value() || !entry.emissiveMap.empty());

        if ( const JkgmJson* rep = item.find("replaces"); rep && rep->kind != JkgmJson::Kind::Null )
        {
            if ( rep->kind == JkgmJson::Kind::Array )
            {
                for ( std::size_t ri = 0u; ri < rep->arrVal.size(); ++ri )
                {
                    const JkgmJson& rObj = rep->arrVal[ri];
                    const std::string rPath = itemPath + ".replaces[" + std::to_string(ri) + "]";
                    const JkgmJson* nameIt = rObj.find("name");
                    const JkgmJson* celIt = rObj.find("cel");
                    if ( !nameIt || nameIt->kind != JkgmJson::Kind::String || nameIt->strVal.empty()
                         || !celIt || celIt->kind != JkgmJson::Kind::Number || !celIt->isExactInt
                         || celIt->intVal < 0 || celIt->intVal >= 16 )
                    {
                        result.diagnostics.push_back({ JkgmSeverity::Error, "jkgmInvalidReplaceTarget", rPath,
                            "replaces entry requires non-empty 'name' and integer 'cel' in 0..15" });
                        continue;
                    }
                    entry.replaces.push_back({ nameIt->strVal, static_cast<std::int32_t>(celIt->intVal) });
                }
            }
            else
            {
                result.diagnostics.push_back({ JkgmSeverity::Error, "jkgmInvalidFieldType",
                    itemPath + ".replaces", "'replaces' must be an array" });
            }
        }

        if ( const JkgmJson* sigs = item.find("replaces_signatures"); sigs && sigs->kind != JkgmJson::Kind::Null )
        {
            if ( sigs->kind == JkgmJson::Kind::Array )
            {
                for ( std::size_t si = 0u; si < sigs->arrVal.size(); ++si )
                {
                    const JkgmJson& sVal = sigs->arrVal[si];
                    const std::string sPath = itemPath + ".replaces_signatures[" + std::to_string(si) + "]";
                    if ( sVal.kind != JkgmJson::Kind::String )
                    {
                        result.diagnostics.push_back({ JkgmSeverity::Error, "jkgmInvalidSignature", sPath,
                            "replaces_signatures entry must be a 32-hex MD5 string" });
                        continue;
                    }
                    entry.replacesSignatures.push_back(sVal.strVal);
                }
            }
            else
            {
                result.diagnostics.push_back({ JkgmSeverity::Error, "jkgmInvalidFieldType",
                    itemPath + ".replaces_signatures", "'replaces_signatures' must be an array" });
            }
        }

        result.document.materials.push_back(std::move(entry));
    }

    auto valDiags = validateJkgmMetadata(result.document);
    result.diagnostics.insert(result.diagnostics.end(),
        std::make_move_iterator(valDiags.begin()), std::make_move_iterator(valDiags.end()));

    bool anyError = false;
    for ( const auto& d : result.diagnostics )
    {
        if ( d.severity == JkgmSeverity::Error )
        {
            anyError = true;
            break;
        }
    }
    result.ok = !anyError;
    return result;
}

std::vector<JkgmDiagnostic> validateJkgmMetadata(const JkgmMetadataDocument& document)
{
    std::vector<JkgmDiagnostic> diags{};
    std::set<std::string> seenSigs{};
    std::set<std::string> seenPaths{};

    for ( std::size_t i = 0u; i < document.materials.size(); ++i )
    {
        const auto& m = document.materials[i];
        const std::string p = "materials[" + std::to_string(i) + "]";

        const auto checkPath = [&](const char* field, const std::string& val)
        {
            if ( !val.empty() && hasUnsafeRelativePath(val) )
            {
                diags.push_back({ JkgmSeverity::Error, "jkgmPathTraversal", p + "." + field,
                    std::string("'") + field + "' must be a pack-relative path without '..' or leading root" });
            }
        };
        checkPath("albedo_map", m.albedoMap);
        checkPath("emissive_map", m.emissiveMap);
        checkPath("normal_map", m.normalMap);
        checkPath("roughness_map", m.roughnessMap);
        checkPath("metallic_map", m.metallicMap);
        checkPath("displacement_map", m.displacementMap);

        if ( m.albedoMap.empty() && !m.constantAlbedo )
        {
            diags.push_back({ JkgmSeverity::Warning, "jkgmMissingAlbedo", p,
                "entry has no 'albedo_map', 'albedo_factor', or 'emissive_map'" });
        }
        if ( m.albedoFactor )
        {
            for ( const float c : *m.albedoFactor )
            {
                if ( !std::isfinite(c) || c < 0.0f )
                {
                    diags.push_back({ JkgmSeverity::Error, "jkgmInvalidAlbedoFactor", p + ".albedo_factor",
                        "albedo_factor components must be finite and >= 0" });
                    break;
                }
            }
        }
        if ( m.emissiveFactor )
        {
            for ( const float c : *m.emissiveFactor )
            {
                if ( !std::isfinite(c) || c < 0.0f )
                {
                    diags.push_back({ JkgmSeverity::Error, "jkgmInvalidEmissiveFactor", p + ".emissive_factor",
                        "emissive_factor components must be finite and >= 0 (values > 1.0 are valid HDR)" });
                    break;
                }
            }
        }
        if ( m.roughnessFactor )
        {
            if ( !std::isfinite(*m.roughnessFactor) || *m.roughnessFactor < 0.04f || *m.roughnessFactor > 1.0f )
            {
                diags.push_back({ JkgmSeverity::Warning, "jkgmRoughnessOutOfRange", p + ".roughness_factor",
                    "roughness_factor outside [0.04, 1.0] will be clamped by OpenJKDF2" });
            }
        }
        if ( m.metallicFactor )
        {
            if ( !std::isfinite(*m.metallicFactor) || *m.metallicFactor < 0.0f || *m.metallicFactor > 1.0f )
            {
                diags.push_back({ JkgmSeverity::Warning, "jkgmMetallicOutOfRange", p + ".metallic_factor",
                    "metallic_factor outside [0.0, 1.0] will be clamped by OpenJKDF2" });
            }
        }
        if ( !m.displacementMap.empty() && (!m.displacementFactor || *m.displacementFactor == 0.0f) )
        {
            diags.push_back({ JkgmSeverity::Warning, "jkgmDisplacementFactorMissing", p + ".displacement_map",
                "jkgm.cpp only loads displacement_map when displacement_factor is present and non-zero" });
        }
        if ( m.replaces.empty() && m.replacesSignatures.empty() )
        {
            diags.push_back({ JkgmSeverity::Warning, "jkgmUnreachableMaterial", p,
                "material has neither 'replaces' nor 'replaces_signatures' and will never bind" });
        }
        for ( const auto& rep : m.replaces )
        {
            const std::string key = sed::text::lowerAscii(rep.name) + "#" + std::to_string(rep.cel);
            if ( !seenPaths.insert(key).second )
            {
                diags.push_back({ JkgmSeverity::Warning, "jkgmDuplicateReplaceTarget", p + ".replaces",
                    "duplicate replaces target '" + rep.name + "' cel " + std::to_string(rep.cel) });
            }
        }
        for ( std::size_t si = 0u; si < m.replacesSignatures.size(); ++si )
        {
            const std::string& rawSig = m.replacesSignatures[si];
            if ( !isValidMd5Hex(rawSig) )
            {
                diags.push_back({ JkgmSeverity::Error, "jkgmInvalidSignature",
                    p + ".replaces_signatures[" + std::to_string(si) + "]",
                    "signature '" + rawSig + "' is not a valid 32-character hexadecimal MD5" });
            }
            else if ( !isLowercaseMd5Hex(rawSig) )
            {
                diags.push_back({ JkgmSeverity::Error, "jkgmUppercaseSignature",
                    p + ".replaces_signatures[" + std::to_string(si) + "]",
                    "signature '" + rawSig
                        + "' contains uppercase hex; OpenJKDF2 jkgm.cpp matches replaces_signatures case-sensitively in lowercase" });
            }
            else if ( !seenSigs.insert(rawSig).second )
            {
                diags.push_back({ JkgmSeverity::Warning, "jkgmDuplicateSignature",
                    p + ".replaces_signatures[" + std::to_string(si) + "]",
                    "duplicate replaces_signatures '" + rawSig + "' (JkGfxMod first-wins policy ignores later entries)" });
            }
        }
    }
    return diags;
}

std::string serializeJkgmMetadataJson(const JkgmMetadataDocument& document)
{
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << "{\n  \"materials\": [\n";
    for ( std::size_t i = 0u; i < document.materials.size(); ++i )
    {
        const auto& m = document.materials[i];
        out << "    {\n";
        bool needComma = false;
        const auto field = [&](const std::string_view key)
        {
            if ( needComma ) out << ",\n";
            needComma = true;
            out << "      " << jsonEscapeStr(key) << ": ";
        };
        if ( !m.albedoMap.empty() ) { field("albedo_map"); out << jsonEscapeStr(m.albedoMap); }
        if ( !m.emissiveMap.empty() ) { field("emissive_map"); out << jsonEscapeStr(m.emissiveMap); }
        if ( !m.normalMap.empty() ) { field("normal_map"); out << jsonEscapeStr(m.normalMap); }
        if ( !m.roughnessMap.empty() ) { field("roughness_map"); out << jsonEscapeStr(m.roughnessMap); }
        if ( !m.metallicMap.empty() ) { field("metallic_map"); out << jsonEscapeStr(m.metallicMap); }
        if ( !m.displacementMap.empty() ) { field("displacement_map"); out << jsonEscapeStr(m.displacementMap); }
        if ( m.albedoFactor )
        {
            field("albedo_factor");
            out << "[" << formatFloat((*m.albedoFactor)[0]) << ", " << formatFloat((*m.albedoFactor)[1])
                << ", " << formatFloat((*m.albedoFactor)[2]) << ", " << formatFloat((*m.albedoFactor)[3]) << "]";
        }
        if ( m.emissiveFactor )
        {
            field("emissive_factor");
            out << "[" << formatFloat((*m.emissiveFactor)[0]) << ", " << formatFloat((*m.emissiveFactor)[1])
                << ", " << formatFloat((*m.emissiveFactor)[2]) << "]";
        }
        if ( m.roughnessFactor ) { field("roughness_factor"); out << formatFloat(*m.roughnessFactor); }
        if ( m.metallicFactor ) { field("metallic_factor"); out << formatFloat(*m.metallicFactor); }
        if ( m.displacementFactor ) { field("displacement_factor"); out << formatFloat(*m.displacementFactor); }
        if ( !m.replaces.empty() )
        {
            field("replaces");
            out << "[";
            for ( std::size_t r = 0u; r < m.replaces.size(); ++r )
            {
                if ( r > 0u ) out << ", ";
                out << "{\"name\": " << jsonEscapeStr(m.replaces[r].name) << ", \"cel\": " << m.replaces[r].cel << "}";
            }
            out << "]";
        }
        if ( !m.replacesSignatures.empty() )
        {
            field("replaces_signatures");
            out << "[";
            for ( std::size_t s = 0u; s < m.replacesSignatures.size(); ++s )
            {
                if ( s > 0u ) out << ", ";
                out << jsonEscapeStr(sed::text::lowerAscii(m.replacesSignatures[s]));
            }
            out << "]";
        }
        out << "\n    }";
        if ( i + 1u < document.materials.size() ) out << ",";
        out << "\n";
    }
    out << "  ]\n}\n";
    return out.str();
}

JkgmNormalMapAudit inspectTangentNormalMap(
    const RgbaImage& normalMap,
    const RgbaImage* referenceAlbedo)
{
    JkgmNormalMapAudit audit{};
    audit.width = normalMap.width;
    audit.height = normalMap.height;
    const std::size_t pxCount = (normalMap.width > 0 && normalMap.height > 0)
        ? static_cast<std::size_t>(normalMap.width) * static_cast<std::size_t>(normalMap.height)
        : 0u;
    if ( pxCount == 0u || normalMap.rgba.size() != pxCount * 4u )
    {
        audit.diagnostics.push_back({ JkgmSeverity::Error, "jkgmNormalInvalidImage", "",
            "normal map image is empty or has mismatched RGBA byte count" });
        return audit;
    }

    double sumZ = 0.0;
    double sumLenErr = 0.0;
    std::size_t posZCount = 0u;
    for ( std::size_t i = 0u; i < pxCount; ++i )
    {
        const double nx = (static_cast<double>(normalMap.rgba[i * 4u + 0u]) / 255.0) * 2.0 - 1.0;
        const double ny = (static_cast<double>(normalMap.rgba[i * 4u + 1u]) / 255.0) * 2.0 - 1.0;
        const double nz = (static_cast<double>(normalMap.rgba[i * 4u + 2u]) / 255.0) * 2.0 - 1.0;
        const double len = std::sqrt(nx * nx + ny * ny + nz * nz);
        sumZ += nz;
        sumLenErr += std::abs(len - 1.0);
        if ( nz > 0.0 ) ++posZCount;
    }

    audit.meanNormalZ = sumZ / static_cast<double>(pxCount);
    audit.meanLengthError = sumLenErr / static_cast<double>(pxCount);
    audit.positiveZFraction = static_cast<double>(posZCount) / static_cast<double>(pxCount);

    bool ok = true;
    if ( audit.positiveZFraction < 0.90 || audit.meanNormalZ < 0.30 )
    {
        ok = false;
        audit.diagnostics.push_back({ JkgmSeverity::Error, "jkgmNormalNegativeZ", "",
            "normal map Z (blue) channel is not predominantly positive (+Z tangent hemisphere)" });
    }
    if ( audit.meanLengthError > 0.15 )
    {
        ok = false;
        audit.diagnostics.push_back({ JkgmSeverity::Error, "jkgmNormalNonUnit", "",
            "normal map vectors deviate significantly from unit length (mean error "
                + formatFloat(static_cast<float>(audit.meanLengthError)) + ")" });
    }

    // Optional OpenGL +Y vs DirectX -Y check against matching reference albedo heightfield.
    if ( referenceAlbedo && referenceAlbedo->width == normalMap.width && referenceAlbedo->height == normalMap.height
         && referenceAlbedo->rgba.size() == pxCount * 4u )
    {
        const int w = normalMap.width;
        const int h = normalMap.height;
        auto lumaAt = [&](int x, int y) -> double
        {
            x = (x % w + w) % w;
            y = (y % h + h) % h;
            const std::size_t p = (static_cast<std::size_t>(y) * static_cast<std::size_t>(w)
                + static_cast<std::size_t>(x)) * 4u;
            return (0.2126 * referenceAlbedo->rgba[p + 0u]
                  + 0.7152 * referenceAlbedo->rgba[p + 1u]
                  + 0.0722 * referenceAlbedo->rgba[p + 2u]) / 255.0;
        };
        double dot = 0.0;
        double normNySq = 0.0;
        double normGySq = 0.0;
        for ( int y = 0; y < h; ++y )
        {
            for ( int x = 0; x < w; ++x )
            {
                // Sobel dH/dRow: positive when bottom row is brighter (top edge of a raised bump).
                // In OpenGL +Y tangent space, top edge of a raised bump has +Y normal (ny > 0),
                // so ny correlates POSITIVELY with gy = H(y+1) - H(y-1)!
                const double gy =
                    (lumaAt(x - 1, y + 1) + 2.0 * lumaAt(x, y + 1) + lumaAt(x + 1, y + 1))
                  - (lumaAt(x - 1, y - 1) + 2.0 * lumaAt(x, y - 1) + lumaAt(x + 1, y - 1));
                const std::size_t p = (static_cast<std::size_t>(y) * static_cast<std::size_t>(w)
                    + static_cast<std::size_t>(x)) * 4u;
                const double ny = (static_cast<double>(normalMap.rgba[p + 1u]) / 255.0) * 2.0 - 1.0;
                dot += ny * gy;
                normNySq += ny * ny;
                normGySq += gy * gy;
            }
        }
        if ( normNySq > 1e-8 && normGySq > 1e-8 )
        {
            const double corr = dot / std::sqrt(normNySq * normGySq);
            audit.openGlPlusYCorrelation = corr;
            if ( corr < -0.25 )
            {
                audit.likelyDirectXMinusY = true;
                audit.diagnostics.push_back({ JkgmSeverity::Warning, "jkgmNormalLikelyDirectXMinusY", "",
                    "normal map green channel correlates negatively with luminance gradient (likely DirectX -Y; invert G for OpenGL +Y)" });
            }
        }
    }

    audit.valid = ok;
    return audit;
}

StockPbrInference inferStockPbrDefaults(
    const std::string_view matName,
    const bool isSkySurface,
    const bool isWaterSurface,
    const bool isMetalSurface,
    const bool isFullbrightSurface,
    const bool isSaberBlade)
{
    // Exact replica of OpenJKDF2 src/Platform/std3D_scene.c::std3D_sceneInferPbrDefaults.
    const auto matchAny = [&](const std::initializer_list<const char*> tokens) -> std::string
    {
        for ( const char* tok : tokens )
        {
            if ( containsCI(matName, tok) ) return std::string(tok);
        }
        return {};
    };

    if ( isSkySurface )
    {
        return { "sky", "STD3D_SURF_FLAG_SKY", 1.0f, 0.0f, 0.0f, false };
    }
    if ( isWaterSurface )
    {
        return { "water", "STD3D_SURF_FLAG_WATER", 0.08f, 0.0f, 0.015f, false };
    }
    if ( const std::string tok = matchAny({ "wat", "slime", "liq", "pool", "river", "ocean" }); !tok.empty() )
    {
        return { "water", tok, 0.08f, 0.0f, 0.015f, false };
    }
    if ( isSaberBlade )
    {
        return { "saber_blade", "STD3D_SURF_FLAG_SABER_BLADE", 0.15f, 0.0f, 0.0f, false };
    }
    if ( const std::string tok = matchAny({ "chrome", "mirror", "gold", "brass", "hilt", "gloss" }); !tok.empty() )
    {
        return { "chrome_gloss", tok, 0.18f, 0.90f, 0.005f, false };
    }
    if ( const std::string tok = matchAny({ "saber", "sab" }); !tok.empty() )
    {
        return { "saber", tok, 0.15f, 0.0f, 0.0f, false };
    }
    if ( const std::string tok = matchAny({ "glass", "win", "ice", "cryst", "visor", "lens", "scrn", "mon" }); !tok.empty() )
    {
        return { "glass_screen", tok, 0.12f, 0.06f, 0.0f, false };
    }
    if ( const std::string tok = matchAny({ "rust", "corrod" }); !tok.empty() )
    {
        return { "rust_metal", tok, 0.68f, 0.35f, 0.015f, false };
    }
    if ( isMetalSurface )
    {
        return { "metal_flag", "STD3D_SURF_FLAG_METAL", 0.54f, 0.40f, 0.01f, false };
    }
    if ( const std::string tok = matchAny({
            "met", "mtl", "steel", "iron", "hull", "imp", "pipe", "grat", "vent", "door", "trim",
            "plat", "pan", "rail", "tech", "comp", "mach", "drd", "turr", "ship", "tie", "atst" });
         !tok.empty() )
    {
        return { "industrial_metal", tok, 0.58f, 0.28f, 0.008f, false };
    }
    if ( isFullbrightSurface )
    {
        return { "light_fixture", "STD3D_SURF_FLAG_FULLBRIGHT", 0.56f, 0.12f, 0.0f, false };
    }
    if ( const std::string tok = matchAny({
            "lit", "lgt", "light", "lamp", "glow", "neon", "cons", "sign", "lava", "fire" });
         !tok.empty() )
    {
        return { "light_fixture", tok, 0.56f, 0.12f, 0.0f, false };
    }
    if ( containsCI(matName, "marb") )
    {
        return { "marble", "marb", 0.38f, 0.04f, 0.01f, false };
    }
    if ( const std::string tok = matchAny({ "tile", "flr", "floor" }); !tok.empty() )
    {
        return { "tile_floor", tok, 0.56f, 0.04f, 0.01f, false };
    }
    if ( const std::string tok = matchAny({
            "stn", "stone", "rock", "rck", "brk", "brick", "conc", "wall", "cyn", "tmp", "ruin", "cave", "mtn" });
         !tok.empty() )
    {
        return { "stone", tok, 0.82f, 0.0f, 0.025f, false };
    }
    if ( const std::string tok = matchAny({ "wood", "crat", "plank", "bark", "tree" }); !tok.empty() )
    {
        return { "wood", tok, 0.74f, 0.0f, 0.015f, false };
    }
    if ( const std::string tok = matchAny({
            "sand", "dirt", "mud", "gras", "moss", "snow", "clth", "fab", "carp", "rug", "skin", "face", "hair" });
         !tok.empty() )
    {
        return { "organic_matte", tok, 0.88f, 0.0f, 0.008f, false };
    }
    return { "default", "", 0.65f, 0.08f, 0.0f, true };
}

LevelModernGfxAuditReport auditLevelModernGraphics(
    const Level& level,
    const JkgmMetadataDocument* sidecar)
{
    LevelModernGfxAuditReport report{};
    report.totalSectors = level.sectors.size();

    std::set<std::string> coveredMats{};
    if ( sidecar )
    {
        for ( const auto& entry : sidecar->materials )
        {
            for ( const auto& rep : entry.replaces )
            {
                coveredMats.insert(matBasenameLower(rep.name));
            }
        }
    }

    // Exact OpenJKDF2 src/Engine/sithRender.c:1485-1491 surface flag forwarding.
    constexpr std::int32_t kSithSurfaceMetal = 0x10000;
    constexpr std::int32_t kSithSurfaceWaterMask = SF_Water | 0x40000 | 0x100000;

    struct MatAccum
    {
        std::string displayName{};
        std::size_t surfaceCount{ 0u };
        bool sky{ false };
        bool water{ false };
        bool metal{ false };
        bool fullbright{ false };
    };
    std::map<std::string, MatAccum> matMap{};
    std::vector<bool> sectorHasSky(level.sectors.size(), false);

    for ( std::size_t si = 0u; si < level.sectors.size(); ++si )
    {
        const Sector& sec = level.sectors[si];
        for ( const Surface& sf : sec.surfaces )
        {
            const bool isSky = (sf.surfaceFlags & (SF_SkyCeiling | SF_SkyHorizon)) != 0;
            if ( isSky )
            {
                sectorHasSky[si] = true;
            }
            if ( sf.geo == 0 || sf.material.empty() ) continue;
            const std::string key = matBasenameLower(sf.material);
            auto& acc = matMap[key];
            if ( acc.displayName.empty() ) acc.displayName = key;
            ++acc.surfaceCount;
            acc.sky = acc.sky || isSky;
            acc.water = acc.water || ((sf.surfaceFlags & kSithSurfaceWaterMask) != 0);
            acc.metal = acc.metal || ((sf.surfaceFlags & kSithSurfaceMetal) != 0);
            acc.fullbright = acc.fullbright || (sf.light == 0);
        }
    }

    // Outdoor sky-sun gating audit (sithRender.c:1778).
    for ( std::size_t si = 0u; si < level.sectors.size(); ++si )
    {
        if ( sectorHasSky[si] )
        {
            ++report.outdoorSkySectors;
        }
        else
        {
            bool adjToSky = false;
            for ( const Surface& sf : level.sectors[si].surfaces )
            {
                if ( sf.adjoin && sf.adjoin->sector >= 0
                     && static_cast<std::size_t>(sf.adjoin->sector) < sectorHasSky.size()
                     && sectorHasSky[static_cast<std::size_t>(sf.adjoin->sector)] )
                {
                    adjToSky = true;
                    break;
                }
            }
            if ( adjToSky ) ++report.indoorSectorsAdjacentToSky;
        }
    }
    report.outdoorSunActiveInAnySector = report.outdoorSkySectors > 0u;
    if ( report.indoorSectorsAdjacentToSky > 0u )
    {
        report.diagnostics.push_back({ JkgmSeverity::Info, "modernGfxSkySunGating", "",
            std::to_string(report.indoorSectorsAdjacentToSky)
                + " indoor sector(s) adjoin outdoor sky sectors: Modern Graphics directional sky sun only activates when the camera sector itself has SF_SkyCeiling or SF_SkyHorizon" });
    }

    // Material PBR heuristic & misleading-name audit.
    static constexpr std::array<const char*, 21> kMatteTokens{
        "stn", "stone", "rock", "rck", "brk", "brick", "conc", "wall", "cyn",
        "ruin", "cave", "wood", "crat", "plank", "sand", "dirt", "mud", "gras",
        "moss", "clth", "carp"
    };

    report.uniqueMaterialCount = static_cast<std::uint32_t>(matMap.size());
    report.materials.reserve(matMap.size());
    for ( const auto& [key, acc] : matMap )
    {
        LevelModernMaterialAudit row{};
        row.material = key;
        row.surfaceCount = acc.surfaceCount;
        row.hasSkyFlag = acc.sky;
        row.hasWaterFlag = acc.water;
        row.hasMetalFlag = acc.metal;
        row.hasFullbrightLightMode = acc.fullbright;
        row.coveredByJkgm = coveredMats.contains(key);
        row.stockPbr = inferStockPbrDefaults(key, acc.sky, acc.water, acc.metal, acc.fullbright, false);

        // Detect false substring collisions (e.g. "twin_stone.mat" hitting "win" -> glass roughness 0.12).
        if ( !row.coveredByJkgm && !acc.sky && !acc.water && !acc.metal
             && (row.stockPbr.matchedClass == "water" || row.stockPbr.matchedClass == "chrome_gloss"
                 || row.stockPbr.matchedClass == "saber" || row.stockPbr.matchedClass == "glass_screen"
                 || row.stockPbr.matchedClass == "industrial_metal") )
        {
            for ( const char* matte : kMatteTokens )
            {
                if ( containsCI(key, matte) )
                {
                    row.misleadingName = true;
                    row.misleadingReason = "MAT basename '" + key + "' contains matte token '" + matte
                        + "' but std3D_sceneInferPbrDefaults matches higher-priority '" + row.stockPbr.matchedToken
                        + "' (" + row.stockPbr.matchedClass + ", roughness=" + formatFloat(row.stockPbr.roughness)
                        + ", metallic=" + formatFloat(row.stockPbr.metallic) + "); add a JKGM PBR override or rename";
                    report.diagnostics.push_back({ JkgmSeverity::Warning, "modernGfxMisleadingMatName", key,
                        row.misleadingReason });
                    break;
                }
            }
        }
        report.materials.push_back(std::move(row));
    }

    // Vulkan Phase 3 4096x4096 atlas cap (32x32 128x128 tiles = 1024).
    report.exceedsVulkanAtlasCap = report.uniqueMaterialCount > kVulkanRtAtlasMaxTiles;
    if ( report.exceedsVulkanAtlasCap )
    {
        report.diagnostics.push_back({ JkgmSeverity::Error, "modernGfxVulkanAtlasOverflow", "",
            "level references " + std::to_string(report.uniqueMaterialCount)
                + " unique world MATs, exceeding Vulkan Phase 3 VK_RT_ATLAS_MAX_TILES ("
                + std::to_string(kVulkanRtAtlasMaxTiles) + ")" });
    }
    else if ( report.uniqueMaterialCount >= (kVulkanRtAtlasMaxTiles * 3u) / 4u )
    {
        report.diagnostics.push_back({ JkgmSeverity::Warning, "modernGfxVulkanAtlasNearCap", "",
            "level references " + std::to_string(report.uniqueMaterialCount) + " / "
                + std::to_string(kVulkanRtAtlasMaxTiles) + " Vulkan Phase 3 RT atlas tiles (>= 75%)" });
    }

    // Phase 2 GL (64 point) and Phase 3 RT Hybrid (16 shadow) light budget audit.
    report.totalLevelLights = static_cast<std::uint32_t>(level.lights.size());
    std::vector<std::uint32_t> sectorLights(level.sectors.size(), 0u);
    for ( const SedLight& lt : level.lights )
    {
        for ( std::size_t si = 0u; si < level.sectors.size(); ++si )
        {
            const auto& sec = level.sectors[si];
            if ( sec.vertices.empty() ) continue;
            double minX = sec.vertices[0].x, maxX = minX;
            double minY = sec.vertices[0].y, maxY = minY;
            double minZ = sec.vertices[0].z, maxZ = minZ;
            for ( const Vertex& v : sec.vertices )
            {
                minX = std::min(minX, v.x); maxX = std::max(maxX, v.x);
                minY = std::min(minY, v.y); maxY = std::max(maxY, v.y);
                minZ = std::min(minZ, v.z); maxZ = std::max(maxZ, v.z);
            }
            const double r = std::max(0.0, lt.range);
            if ( lt.position.x >= minX - r && lt.position.x <= maxX + r
                 && lt.position.y >= minY - r && lt.position.y <= maxY + r
                 && lt.position.z >= minZ - r && lt.position.z <= maxZ + r )
            {
                ++sectorLights[si];
            }
        }
    }
    for ( const std::uint32_t c : sectorLights )
    {
        report.maxSectorClusterLights = std::max(report.maxSectorClusterLights, c);
    }
    const std::uint32_t peakLights = std::max(report.totalLevelLights, report.maxSectorClusterLights);
    report.exceedsRtShadowCap = peakLights > kVulkanRtMaxShadowLights;
    report.exceedsGlPointCap = peakLights > kModernGlMaxPointLights;
    if ( report.exceedsGlPointCap )
    {
        report.diagnostics.push_back({ JkgmSeverity::Warning, "modernGfxGlLightCapExceeded", "",
            "level has " + std::to_string(report.totalLevelLights)
                + " lights (cluster peak " + std::to_string(report.maxSectorClusterLights)
                + "), exceeding Phase 2 GL GLMOD_MAX_POINT_LIGHTS (" + std::to_string(kModernGlMaxPointLights) + ")" });
    }
    else if ( report.exceedsRtShadowCap )
    {
        report.diagnostics.push_back({ JkgmSeverity::Warning, "modernGfxRtShadowCapExceeded", "",
            "level has " + std::to_string(report.totalLevelLights)
                + " lights (cluster peak " + std::to_string(report.maxSectorClusterLights)
                + "), exceeding Phase 3 Vulkan RT Hybrid 16 shadow-casting light slots" });
    }

    return report;
}

JkgmScaffoldResult scaffoldJkgmPbrFromMat(
    const std::span<const std::byte> matBytes,
    const CmpFile* sceneCmp,
    const JkgmScaffoldOptions& options)
{
    JkgmScaffoldResult res{};
    if ( !options.stem.empty() && !isSafeJkgmFilenameStem(options.stem) )
    {
        res.error = "scaffold 'stem' must be a single safe filename component without separators or '..'";
        return res;
    }
    if ( !options.textureSubdir.empty() && isUnsafeJkgmRelativePath(options.textureSubdir) )
    {
        res.error = "scaffold 'textureSubdir' must be a pack-relative path without leading root, drive prefix, or '..'";
        return res;
    }
    try
    {
        const auto cels = extractRawMatCels(matBytes);
        if ( options.cel < 0 || static_cast<std::size_t>(options.cel) >= cels.size() )
        {
            res.error = "requested cel index is out of range for MAT";
            return res;
        }
        const ParsedRawMatCel& cel = cels[static_cast<std::size_t>(options.cel)];
        if ( !cel.is16Bit && !sceneCmp )
        {
            res.error = "8-bit indexed MAT scaffolding requires a CMP colormap";
            return res;
        }

        res.width = cel.width;
        res.height = cel.height;
        const int w = static_cast<int>(cel.width);
        const int h = static_cast<int>(cel.height);
        const std::size_t pxCount = static_cast<std::size_t>(cel.width) * static_cast<std::size_t>(cel.height);

        // 1. Compute exact engine replaces_signatures MD5.
        res.md5Signature = cel.is16Bit
            ? computeJkgmSignatureMd5From16Bit(cel.width, cel.height, cel.words16Mip0)
            : computeJkgmSignatureMd5FromIndexed(cel.width, cel.height, cel.indexedMip0, sceneCmp->palette, cel.alphaEnabled);

        // 2. Build albedo RGBA8 + row-0 fullbright emissive RGBA8.
        RgbaImage albedo{ w, h, std::vector<std::uint8_t>(pxCount * 4u, 0u) };
        std::vector<std::uint8_t> emissiveRgba(pxCount * 4u, 0u);

        if ( !cel.is16Bit )
        {
            const auto fbFlags = cmpFullbrightIndices(*sceneCmp);
            for ( std::size_t i = 0u; i < pxCount; ++i )
            {
                const std::uint8_t idx = cel.indexedMip0[i];
                const CmpColor c = sceneCmp->palette[idx];
                const bool transparent = cel.alphaEnabled && idx == 0u;
                albedo.rgba[i * 4u + 0u] = c.r;
                albedo.rgba[i * 4u + 1u] = c.g;
                albedo.rgba[i * 4u + 2u] = c.b;
                albedo.rgba[i * 4u + 3u] = transparent ? 0u : 255u;

                if ( !transparent )
                {
                    // Match gl_modern_post.c:534-550 row-0 fullbright detection OR cmpFullbrightIndices.
                    const std::uint8_t darkIdx = sceneCmp->lightLevels[0][idx];
                    const CmpColor dc = sceneCmp->palette[darkIdx];
                    const float baseLuma = 0.2126f * c.r + 0.7152f * c.g + 0.0722f * c.b;
                    const float darkLuma = 0.2126f * dc.r + 0.7152f * dc.g + 0.0722f * dc.b;
                    if ( fbFlags[idx] || (darkLuma > 40.0f && darkLuma >= baseLuma * 0.75f) )
                    {
                        emissiveRgba[i * 4u + 0u] = dc.r;
                        emissiveRgba[i * 4u + 1u] = dc.g;
                        emissiveRgba[i * 4u + 2u] = dc.b;
                        emissiveRgba[i * 4u + 3u] = 255u;
                        ++res.fullbrightTexelCount;
                    }
                    else
                    {
                        emissiveRgba[i * 4u + 3u] = 255u;
                    }
                }
                else
                {
                    emissiveRgba[i * 4u + 3u] = 255u;
                }
            }
            // Dilate RGB into alpha==0 texels from opaque neighbors (gl_modern_post.c:553).
            if ( cel.alphaEnabled )
            {
                std::vector<std::uint8_t> dilated = albedo.rgba;
                for ( int y = 0; y < h; ++y )
                {
                    for ( int x = 0; x < w; ++x )
                    {
                        const std::size_t p = (static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x)) * 4u;
                        if ( albedo.rgba[p + 3u] != 0u ) continue;
                        std::uint32_t rs = 0u, gs = 0u, bs = 0u, cnt = 0u;
                        for ( int dy = -1; dy <= 1; ++dy )
                        {
                            const int ny = y + dy;
                            if ( ny < 0 || ny >= h ) continue;
                            for ( int dx = -1; dx <= 1; ++dx )
                            {
                                const int nx = x + dx;
                                if ( nx < 0 || nx >= w ) continue;
                                const std::size_t np = (static_cast<std::size_t>(ny) * static_cast<std::size_t>(w) + static_cast<std::size_t>(nx)) * 4u;
                                if ( albedo.rgba[np + 3u] != 0u )
                                {
                                    rs += albedo.rgba[np + 0u];
                                    gs += albedo.rgba[np + 1u];
                                    bs += albedo.rgba[np + 2u];
                                    ++cnt;
                                }
                            }
                        }
                        if ( cnt > 0u )
                        {
                            dilated[p + 0u] = static_cast<std::uint8_t>(rs / cnt);
                            dilated[p + 1u] = static_cast<std::uint8_t>(gs / cnt);
                            dilated[p + 2u] = static_cast<std::uint8_t>(bs / cnt);
                        }
                    }
                }
                albedo.rgba = std::move(dilated);
            }
        }
        else
        {
            std::vector<std::byte> copy(matBytes.begin(), matBytes.end());
            const MatFile mf = MatFile::parse(std::move(copy), nullptr);
            const sed::Rgba8Image dec = mf.decodeCelRgba8(options.cel);
            albedo.rgba = dec.rgba;
        }

        res.fullbrightTexelShare = pxCount > 0u
            ? static_cast<double>(res.fullbrightTexelCount) / static_cast<double>(pxCount) : 0.0;
        res.hasEmissiveMap = res.fullbrightTexelCount > 0u;
        res.albedoPng = sed::render::encodePngRgba8(w, h, albedo.rgba);
        if ( res.hasEmissiveMap )
        {
            res.emissivePng = sed::render::encodePngRgba8(w, h, emissiveRgba);
        }

        // Compute normalized luminance plane for Sobel normal & roughness derivation.
        std::vector<double> luma(pxCount, 0.0);
        for ( std::size_t i = 0u; i < pxCount; ++i )
        {
            luma[i] = (0.2126 * albedo.rgba[i * 4u + 0u]
                     + 0.7152 * albedo.rgba[i * 4u + 1u]
                     + 0.0722 * albedo.rgba[i * 4u + 2u]) / 255.0;
        }
        auto sampleLuma = [&](int x, int y) -> double
        {
            x = (x % w + w) % w;
            y = (y % h + h) % h;
            return luma[static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x)];
        };

        // 3. Optional tileable Sobel OpenGL +Y tangent-space normal map.
        if ( options.generateNormal )
        {
            const double strength = std::clamp(static_cast<double>(options.normalStrength), 0.05, 16.0);
            RgbaImage normalImg{ w, h, std::vector<std::uint8_t>(pxCount * 4u, 255u) };
            for ( int y = 0; y < h; ++y )
            {
                for ( int x = 0; x < w; ++x )
                {
                    const double gx =
                        (sampleLuma(x + 1, y - 1) + 2.0 * sampleLuma(x + 1, y) + sampleLuma(x + 1, y + 1))
                      - (sampleLuma(x - 1, y - 1) + 2.0 * sampleLuma(x - 1, y) + sampleLuma(x - 1, y + 1));
                    const double gy =
                        (sampleLuma(x - 1, y + 1) + 2.0 * sampleLuma(x, y + 1) + sampleLuma(x + 1, y + 1))
                      - (sampleLuma(x - 1, y - 1) + 2.0 * sampleLuma(x, y - 1) + sampleLuma(x + 1, y - 1));
                    const double nx = -gx * strength;
                    const double ny = gy * strength; // OpenGL +Y up!
                    const double nz = 1.0;
                    const double invLen = 1.0 / std::sqrt(nx * nx + ny * ny + nz * nz);
                    const std::size_t p = (static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x)) * 4u;
                    normalImg.rgba[p + 0u] = static_cast<std::uint8_t>(std::clamp(std::lround((nx * invLen * 0.5 + 0.5) * 255.0), 0L, 255L));
                    normalImg.rgba[p + 1u] = static_cast<std::uint8_t>(std::clamp(std::lround((ny * invLen * 0.5 + 0.5) * 255.0), 0L, 255L));
                    normalImg.rgba[p + 2u] = static_cast<std::uint8_t>(std::clamp(std::lround((nz * invLen * 0.5 + 0.5) * 255.0), 0L, 255L));
                    normalImg.rgba[p + 3u] = 255u;
                }
            }
            res.normalAudit = inspectTangentNormalMap(normalImg, &albedo);
            res.normalPng = sed::render::encodePngRgba8(w, h, normalImg.rgba);
        }

        // 4. Optional micro-roughness PNG modulated around stock/explicit base roughness.
        const StockPbrInference inferred = inferStockPbrDefaults(
            options.replaceName.empty() ? options.stem : options.replaceName);
        const float baseRough = std::clamp(options.roughnessFactor.value_or(inferred.roughness), 0.04f, 1.0f);
        const float baseMetal = std::clamp(options.metallicFactor.value_or(inferred.metallic), 0.0f, 1.0f);

        if ( options.generateRoughness )
        {
            std::vector<std::uint8_t> roughRgba(pxCount * 4u, 255u);
            for ( int y = 0; y < h; ++y )
            {
                for ( int x = 0; x < w; ++x )
                {
                    const double center = sampleLuma(x, y);
                    const double meanNbr = 0.25 * (sampleLuma(x - 1, y) + sampleLuma(x + 1, y)
                                                 + sampleLuma(x, y - 1) + sampleLuma(x, y + 1));
                    const double detail = std::abs(center - meanNbr);
                    // Crevices/high-frequency detail slightly rougher, smooth highlights slightly shinier.
                    const double rVal = std::clamp(
                        static_cast<double>(baseRough) + detail * 0.35 - (center - 0.5) * 0.12, 0.04, 1.0);
                    const auto rByte = static_cast<std::uint8_t>(std::clamp(std::lround(rVal * 255.0), 10L, 255L));
                    const std::size_t p = (static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x)) * 4u;
                    roughRgba[p + 0u] = rByte;
                    roughRgba[p + 1u] = rByte;
                    roughRgba[p + 2u] = rByte;
                    roughRgba[p + 3u] = 255u;
                }
            }
            res.roughnessPng = sed::render::encodePngRgba8(w, h, roughRgba);
        }

        // 5. Assemble metadata.json entry.
        const std::string stem = options.stem.empty() ? "material" : options.stem;
        const std::string dirPrefix = options.textureSubdir.empty() ? "" : (options.textureSubdir + "/");
        res.entry.albedoMap = dirPrefix + stem + "_albedo.png";
        if ( res.hasEmissiveMap )
        {
            res.entry.emissiveMap = dirPrefix + stem + "_emissive.png";
            res.entry.emissiveFactor = options.emissiveFactor;
        }
        if ( options.generateNormal )
        {
            res.entry.normalMap = dirPrefix + stem + "_normal.png";
        }
        if ( options.generateRoughness )
        {
            res.entry.roughnessMap = dirPrefix + stem + "_roughness.png";
            res.entry.roughnessFactor = 1.0f; // roughness_map encodes absolute roughness directly!
        }
        else
        {
            res.entry.roughnessFactor = baseRough;
        }
        res.entry.metallicFactor = baseMetal;
        res.entry.albedoFactor = std::array<float, 4>{ 1.0f, 1.0f, 1.0f, 1.0f };
        if ( !options.replaceName.empty() )
        {
            res.entry.replaces.push_back({ options.replaceName, options.cel });
        }
        res.entry.replacesSignatures.push_back(res.md5Signature);
        res.metadata.materials.push_back(res.entry);
        res.ok = true;
    }
    catch ( const std::exception& ex )
    {
        res.ok = false;
        res.error = ex.what();
    }
    return res;
}

} // namespace sed::assets
