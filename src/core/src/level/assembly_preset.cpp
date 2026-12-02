#include "sed/level/assembly_preset.hpp"

#include "sed/level/cleave.hpp"
#include "sed/level/clipboard.hpp"
#include "sed/level/cog_bindings.hpp"
#include "sed/level/geometry.hpp"
#include "sed/level/thing.hpp"
#include "sed/text.hpp"
#include "sed/update/updater.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cctype>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <map>
#include <set>
#include <sstream>
#include <unordered_map>
#include <unordered_set>

namespace sed::level
{
namespace
{

constexpr std::string_view kBinaryMagic = "REDPRST1";

struct AssemblyFrame
{
    TVector origin{};
    TVector right{};   // +X local: horizontal tangent along mounting wall
    TVector forward{}; // +Y local: depth into mounted assembly (-targetNormal)
    TVector up{};      // +Z local: right x forward (det == +1)
};

AssemblyFrame buildRightHandedAssemblyFrame(const TVector& origin, const TVector& unitForward) noexcept
{
    AssemblyFrame f{};
    f.origin = origin;
    f.forward = unitForward.Normalized();
    if ( std::abs(f.forward.z) < 0.999 )
    {
        f.right = f.forward.Cross(TVector{ 0.0, 0.0, 1.0 });
    }
    else
    {
        f.right = f.forward.Cross(TVector{ 0.0, 1.0, 0.0 });
    }
    if ( f.right.Normalize() <= 1e-12 )
    {
        f.right = { 1.0, 0.0, 0.0 };
    }
    f.up = f.right.Cross(f.forward);
    (void)f.up.Normalize();
    return f;
}

TVector worldToLocalPoint(const AssemblyFrame& f, const TVector& worldPt) noexcept
{
    const TVector d = worldPt - f.origin;
    return { d.Dot(f.right), d.Dot(f.forward), d.Dot(f.up) };
}

TVector localToWorldPoint(const AssemblyFrame& f, const TVector& localPt) noexcept
{
    return f.origin + f.right.Scaled(localPt.x) + f.forward.Scaled(localPt.y) + f.up.Scaled(localPt.z);
}

TVector worldToLocalVector(const AssemblyFrame& f, const TVector& worldVec) noexcept
{
    return { worldVec.Dot(f.right), worldVec.Dot(f.forward), worldVec.Dot(f.up) };
}

TVector localToWorldVector(const AssemblyFrame& f, const TVector& localVec) noexcept
{
    return f.right.Scaled(localVec.x) + f.forward.Scaled(localVec.y) + f.up.Scaled(localVec.z);
}

void worldToLocalOrientation(
    const AssemblyFrame& f,
    const double pch,
    const double yaw,
    const double rol,
    double& outPch,
    double& outYaw,
    double& outRol) noexcept
{
    VecRotData rd{};
    calcRotVecData(rd, pch, yaw, rol);
    const TVector lr = worldToLocalVector(f, rd.rvec);
    const TVector ll = worldToLocalVector(f, rd.lvec);
    const TVector lu = worldToLocalVector(f, rd.uvec);
    getJKPYR(lr, ll, lu, outPch, outYaw, outRol);
}

void localToWorldOrientation(
    const AssemblyFrame& f,
    const double localPch,
    const double localYaw,
    const double localRol,
    double& outPch,
    double& outYaw,
    double& outRol) noexcept
{
    VecRotData rd{};
    calcRotVecData(rd, localPch, localYaw, localRol);
    const TVector wr = localToWorldVector(f, rd.rvec);
    const TVector wl = localToWorldVector(f, rd.lvec);
    const TVector wu = localToWorldVector(f, rd.uvec);
    getJKPYR(wr, wl, wu, outPch, outYaw, outRol);
}

void transformThingValuesWorldToLocal(const AssemblyFrame& f, std::vector<TplValue>& values)
{
    for ( TplValue& val : values )
    {
        if ( sed::text::iequalsAscii(val.name, "frame") )
        {
            double x{}, y{}, z{}, pch{}, yaw{}, rol{};
            if ( val.tryGetFrame(x, y, z, pch, yaw, rol) )
            {
                const TVector lp = worldToLocalPoint(f, { x, y, z });
                double lpch{}, lyaw{}, lrol{};
                worldToLocalOrientation(f, pch, yaw, rol, lpch, lyaw, lrol);
                val.setFrame(lp.x, lp.y, lp.z, lpch, lyaw, lrol);
            }
        }
    }
}

void transformThingValuesLocalToWorld(const AssemblyFrame& f, std::vector<TplValue>& values)
{
    for ( TplValue& val : values )
    {
        if ( sed::text::iequalsAscii(val.name, "frame") )
        {
            double x{}, y{}, z{}, pch{}, yaw{}, rol{};
            if ( val.tryGetFrame(x, y, z, pch, yaw, rol) )
            {
                const TVector wp = localToWorldPoint(f, { x, y, z });
                double wpch{}, wyaw{}, wrol{};
                localToWorldOrientation(f, pch, yaw, rol, wpch, wyaw, wrol);
                val.setFrame(wp.x, wp.y, wp.z, wpch, wyaw, wrol);
            }
        }
    }
}

std::string folderForAssetExtension(const std::string_view fileName)
{
    const std::string ext = sed::text::lowerAscii(std::filesystem::path(fileName).extension().string());
    if ( ext == ".3do" ) return "3do";
    if ( ext == ".mat" ) return "mat";
    if ( ext == ".cog" ) return "cog";
    if ( ext == ".wav" ) return "sound";
    if ( ext == ".snd" ) return "misc/snd";
    if ( ext == ".pup" ) return "misc/pup";
    if ( ext == ".key" ) return "3do/key";
    if ( ext == ".ai" )  return "misc/ai";
    if ( ext == ".spr" ) return "misc/spr";
    if ( ext == ".par" ) return "misc/par";
    return {};
}

std::string sha256OfBytes(const std::span<const std::byte> bytes)
{
    const std::string_view sv(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    return sed::update::sha256Hex(sv);
}

// --- Binary Stream Primitives ---

void putI32(std::vector<std::byte>& out, const std::int32_t v)
{
    const auto u = static_cast<std::uint32_t>(v);
    for ( int s = 0; s < 32; s += 8 )
    {
        out.push_back(static_cast<std::byte>((u >> s) & 0xFFu));
    }
}

void putU32(std::vector<std::byte>& out, const std::uint32_t u)
{
    putI32(out, static_cast<std::int32_t>(u));
}

void putF64(std::vector<std::byte>& out, const double v)
{
    const auto bits = std::bit_cast<std::uint64_t>(v);
    for ( int s = 0; s < 64; s += 8 )
    {
        out.push_back(static_cast<std::byte>((bits >> s) & 0xFFu));
    }
}

void putStr(std::vector<std::byte>& out, const std::string_view s)
{
    putU32(out, static_cast<std::uint32_t>(s.size()));
    for ( const char ch : s )
    {
        out.push_back(static_cast<std::byte>(static_cast<unsigned char>(ch)));
    }
}

void putBytes(std::vector<std::byte>& out, const std::span<const std::byte> b)
{
    putU32(out, static_cast<std::uint32_t>(b.size()));
    out.insert(out.end(), b.begin(), b.end());
}

void putTplValue(std::vector<std::byte>& out, const TplValue& v)
{
    putStr(out, v.name);
    putI32(out, static_cast<std::int32_t>(v.type));
    putI32(out, static_cast<std::int32_t>(v.adjType));
    putI32(out, v.intValue);
    putF64(out, v.floatValue);
    putStr(out, v.stringValue);
}

void putCogValue(std::vector<std::byte>& out, const CogValue& v)
{
    putStr(out, v.name);
    putI32(out, static_cast<std::int32_t>(v.type));
    putI32(out, static_cast<std::int32_t>(v.cogType));
    putI32(out, v.intValue);
    putF64(out, v.floatValue);
    putStr(out, v.stringValue);
    putI32(out, v.local ? 1 : 0);
    putStr(out, v.description);
    putI32(out, v.mask);
    putI32(out, v.explicitLinkId.has_value() ? 1 : 0);
    putI32(out, v.explicitLinkId.value_or(0));
    putI32(out, v.explicitMask.has_value() ? 1 : 0);
    putU32(out, v.explicitMask.value_or(0u));
    putI32(out, v.noLink ? 1 : 0);
}

bool getI32(const std::span<const std::byte> in, std::size_t& pos, std::int32_t& out) noexcept
{
    if ( pos + 4u > in.size() )
    {
        return false;
    }
    std::uint32_t u = 0;
    for ( int i = 0; i < 4; ++i )
    {
        u |= static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(in[pos + static_cast<std::size_t>(i)])) << (i * 8);
    }
    pos += 4u;
    out = static_cast<std::int32_t>(u);
    return true;
}

bool getU32(const std::span<const std::byte> in, std::size_t& pos, std::uint32_t& out) noexcept
{
    std::int32_t i = 0;
    if ( !getI32(in, pos, i) )
    {
        return false;
    }
    out = static_cast<std::uint32_t>(i);
    return true;
}

bool getF64(const std::span<const std::byte> in, std::size_t& pos, double& out) noexcept
{
    if ( pos + 8u > in.size() )
    {
        return false;
    }
    std::uint64_t u = 0;
    for ( int i = 0; i < 8; ++i )
    {
        u |= static_cast<std::uint64_t>(std::to_integer<std::uint8_t>(in[pos + static_cast<std::size_t>(i)])) << (i * 8);
    }
    pos += 8u;
    out = std::bit_cast<double>(u);
    return std::isfinite(out);
}

bool getStr(const std::span<const std::byte> in, std::size_t& pos, std::string& out)
{
    std::uint32_t len = 0;
    if ( !getU32(in, pos, len) || len > in.size() - pos || len > (64u << 20) )
    {
        return false;
    }
    out.resize(len);
    for ( std::size_t i = 0; i < len; ++i )
    {
        out[i] = static_cast<char>(std::to_integer<std::uint8_t>(in[pos + i]));
    }
    pos += len;
    return true;
}

bool getBytes(const std::span<const std::byte> in, std::size_t& pos, std::vector<std::byte>& out)
{
    std::uint32_t len = 0;
    if ( !getU32(in, pos, len) || len > in.size() - pos || len > (128u << 20) )
    {
        return false;
    }
    out.assign(in.begin() + static_cast<std::ptrdiff_t>(pos), in.begin() + static_cast<std::ptrdiff_t>(pos + len));
    pos += len;
    return true;
}

bool getTplValue(const std::span<const std::byte> in, std::size_t& pos, TplValue& out)
{
    std::int32_t vt = 0, at = 0;
    if ( !getStr(in, pos, out.name)
        || !getI32(in, pos, vt)
        || !getI32(in, pos, at)
        || !getI32(in, pos, out.intValue)
        || !getF64(in, pos, out.floatValue)
        || !getStr(in, pos, out.stringValue) )
    {
        return false;
    }
    out.type = static_cast<ValueType>(vt);
    out.adjType = static_cast<AdjType>(at);
    return true;
}

bool getCogValue(const std::span<const std::byte> in, std::size_t& pos, CogValue& out)
{
    std::int32_t vt = 0, ct = 0, loc = 0, hasLid = 0, lid = 0, hasMask = 0, nl = 0;
    std::uint32_t emask = 0;
    if ( !getStr(in, pos, out.name)
        || !getI32(in, pos, vt)
        || !getI32(in, pos, ct)
        || !getI32(in, pos, out.intValue)
        || !getF64(in, pos, out.floatValue)
        || !getStr(in, pos, out.stringValue)
        || !getI32(in, pos, loc)
        || !getStr(in, pos, out.description)
        || !getI32(in, pos, out.mask)
        || !getI32(in, pos, hasLid)
        || !getI32(in, pos, lid)
        || !getI32(in, pos, hasMask)
        || !getU32(in, pos, emask)
        || !getI32(in, pos, nl) )
    {
        return false;
    }
    out.type = static_cast<ValueType>(vt);
    out.cogType = static_cast<CogType>(ct);
    out.local = loc != 0;
    out.explicitLinkId = hasLid != 0 ? std::optional<std::int32_t>(lid) : std::nullopt;
    out.explicitMask = hasMask != 0 ? std::optional<std::uint32_t>(emask) : std::nullopt;
    out.noLink = nl != 0;
    return true;
}

std::optional<std::vector<std::byte>> encodeCanonicalBody(const AssemblyPreset& preset)
{
    if ( preset.sectors.empty() )
    {
        return std::nullopt;
    }

    SectorClipboardPayload secPayload{};
    secPayload.sourceProject = preset.sourceProject;
    secPayload.uvCoordinateSpace = preset.uvCoordinateSpace;
    secPayload.sectors = preset.sectors;
    for ( std::size_t i = 0; i < preset.sectorLayerNames.size(); ++i )
    {
        secPayload.layers.push_back({ static_cast<std::int32_t>(i), preset.sectorLayerNames[i] });
    }
    const auto secBytes = encodeEntityClipboard(EntityClipboard{ std::move(secPayload) });
    if ( !secBytes.has_value() || secBytes->empty() )
    {
        return std::nullopt;
    }

    std::vector<std::byte> body{};
    putU32(body, preset.version);
    putStr(body, preset.name);
    putI32(body, static_cast<std::int32_t>(preset.sourceProject));
    putI32(body, static_cast<std::int32_t>(preset.uvCoordinateSpace));
    putI32(body, preset.localMountingFace.sector);
    putI32(body, preset.localMountingFace.surface);
    putBytes(body, *secBytes);

    putU32(body, static_cast<std::uint32_t>(preset.sectorLayerNames.size()));
    for ( const auto& ln : preset.sectorLayerNames )
    {
        putStr(body, ln);
    }

    putU32(body, static_cast<std::uint32_t>(preset.things.size()));
    for ( const auto& pt : preset.things )
    {
        putI32(body, pt.localSectorIndex);
        putStr(body, pt.layerName);
        putStr(body, pt.thing.templateName);
        putStr(body, pt.thing.name);
        putF64(body, pt.thing.x);
        putF64(body, pt.thing.y);
        putF64(body, pt.thing.z);
        putF64(body, pt.thing.pch);
        putF64(body, pt.thing.yaw);
        putF64(body, pt.thing.rol);
        putU32(body, pt.thing.editorFlags);
        putF64(body, pt.thing.bbox.x1);
        putF64(body, pt.thing.bbox.y1);
        putF64(body, pt.thing.bbox.z1);
        putF64(body, pt.thing.bbox.x2);
        putF64(body, pt.thing.bbox.y2);
        putF64(body, pt.thing.bbox.z2);
        putU32(body, static_cast<std::uint32_t>(pt.thing.values.size()));
        for ( const auto& v : pt.thing.values )
        {
            putTplValue(body, v);
        }
    }

    putU32(body, static_cast<std::uint32_t>(preset.cogs.size()));
    for ( const auto& pc : preset.cogs )
    {
        putStr(body, pc.scriptName);
        putU32(body, static_cast<std::uint32_t>(pc.params.size()));
        for ( const auto& p : pc.params )
        {
            putCogValue(body, p.rawValue);
            putI32(body, p.localSector);
            putI32(body, p.localSurface.sector);
            putI32(body, p.localSurface.surface);
            putI32(body, p.localThing);
            putI32(body, p.localCog);
        }
    }

    putU32(body, static_cast<std::uint32_t>(preset.templates.size()));
    for ( const auto& t : preset.templates )
    {
        putStr(body, t.name);
        putStr(body, t.parent);
        putStr(body, t.desc);
        putF64(body, t.bbox.x1);
        putF64(body, t.bbox.y1);
        putF64(body, t.bbox.z1);
        putF64(body, t.bbox.x2);
        putF64(body, t.bbox.y2);
        putF64(body, t.bbox.z2);
        putU32(body, static_cast<std::uint32_t>(t.values.size()));
        for ( const auto& v : t.values )
        {
            putTplValue(body, v);
        }
    }

    putU32(body, static_cast<std::uint32_t>(preset.bundledAssets.size()));
    for ( const auto& a : preset.bundledAssets )
    {
        putStr(body, a.folder);
        putStr(body, a.fileName);
        putStr(body, a.sha256Hex);
        putBytes(body, a.bytes);
    }

    return body;
}

bool decodeCanonicalBody(const std::span<const std::byte> body, AssemblyPreset& out)
{
    std::size_t pos = 0;
    std::int32_t proj = 0, uvSpace = 0;
    std::vector<std::byte> secBytes{};
    if ( !getU32(body, pos, out.version) || out.version != kAssemblyPresetVersion
        || !getStr(body, pos, out.name)
        || !getI32(body, pos, proj)
        || !getI32(body, pos, uvSpace)
        || !getI32(body, pos, out.localMountingFace.sector)
        || !getI32(body, pos, out.localMountingFace.surface)
        || !getBytes(body, pos, secBytes) )
    {
        return false;
    }
    out.sourceProject = static_cast<ProjectType>(proj);
    out.uvCoordinateSpace = uvSpace == static_cast<std::int32_t>(UvCoordinateSpace::TexturePixels)
        ? UvCoordinateSpace::TexturePixels
        : UvCoordinateSpace::Normalized;

    const auto decodedClipboard = decodeEntityClipboard(secBytes);
    if ( !decodedClipboard.has_value() )
    {
        return false;
    }
    const auto* secPayload = std::get_if<SectorClipboardPayload>(&*decodedClipboard);
    if ( !secPayload || secPayload->sectors.empty() )
    {
        return false;
    }
    out.sectors = secPayload->sectors;

    std::uint32_t layerCount = 0;
    if ( !getU32(body, pos, layerCount) || layerCount > 65536u )
    {
        return false;
    }
    out.sectorLayerNames.resize(layerCount);
    for ( std::uint32_t i = 0; i < layerCount; ++i )
    {
        if ( !getStr(body, pos, out.sectorLayerNames[i]) )
        {
            return false;
        }
    }

    std::uint32_t thingCount = 0;
    if ( !getU32(body, pos, thingCount) || thingCount > 65536u )
    {
        return false;
    }
    out.things.resize(thingCount);
    for ( std::uint32_t i = 0; i < thingCount; ++i )
    {
        auto& pt = out.things[i];
        std::uint32_t valCount = 0;
        if ( !getI32(body, pos, pt.localSectorIndex)
            || !getStr(body, pos, pt.layerName)
            || !getStr(body, pos, pt.thing.templateName)
            || !getStr(body, pos, pt.thing.name)
            || !getF64(body, pos, pt.thing.x)
            || !getF64(body, pos, pt.thing.y)
            || !getF64(body, pos, pt.thing.z)
            || !getF64(body, pos, pt.thing.pch)
            || !getF64(body, pos, pt.thing.yaw)
            || !getF64(body, pos, pt.thing.rol)
            || !getU32(body, pos, pt.thing.editorFlags)
            || !getF64(body, pos, pt.thing.bbox.x1)
            || !getF64(body, pos, pt.thing.bbox.y1)
            || !getF64(body, pos, pt.thing.bbox.z1)
            || !getF64(body, pos, pt.thing.bbox.x2)
            || !getF64(body, pos, pt.thing.bbox.y2)
            || !getF64(body, pos, pt.thing.bbox.z2)
            || !getU32(body, pos, valCount) || valCount > 4096u )
        {
            return false;
        }
        pt.thing.values.resize(valCount);
        for ( std::uint32_t k = 0; k < valCount; ++k )
        {
            if ( !getTplValue(body, pos, pt.thing.values[k]) )
            {
                return false;
            }
        }
    }

    std::uint32_t cogCount = 0;
    if ( !getU32(body, pos, cogCount) || cogCount > 65536u )
    {
        return false;
    }
    out.cogs.resize(cogCount);
    for ( std::uint32_t i = 0; i < cogCount; ++i )
    {
        auto& pc = out.cogs[i];
        std::uint32_t pCount = 0;
        if ( !getStr(body, pos, pc.scriptName) || !getU32(body, pos, pCount) || pCount > 4096u )
        {
            return false;
        }
        pc.params.resize(pCount);
        for ( std::uint32_t k = 0; k < pCount; ++k )
        {
            auto& p = pc.params[k];
            if ( !getCogValue(body, pos, p.rawValue)
                || !getI32(body, pos, p.localSector)
                || !getI32(body, pos, p.localSurface.sector)
                || !getI32(body, pos, p.localSurface.surface)
                || !getI32(body, pos, p.localThing)
                || !getI32(body, pos, p.localCog) )
            {
                return false;
            }
        }
    }

    std::uint32_t tplCount = 0;
    if ( !getU32(body, pos, tplCount) || tplCount > 65536u )
    {
        return false;
    }
    out.templates.resize(tplCount);
    for ( std::uint32_t i = 0; i < tplCount; ++i )
    {
        auto& t = out.templates[i];
        std::uint32_t valCount = 0;
        if ( !getStr(body, pos, t.name)
            || !getStr(body, pos, t.parent)
            || !getStr(body, pos, t.desc)
            || !getF64(body, pos, t.bbox.x1)
            || !getF64(body, pos, t.bbox.y1)
            || !getF64(body, pos, t.bbox.z1)
            || !getF64(body, pos, t.bbox.x2)
            || !getF64(body, pos, t.bbox.y2)
            || !getF64(body, pos, t.bbox.z2)
            || !getU32(body, pos, valCount) || valCount > 4096u )
        {
            return false;
        }
        t.values.resize(valCount);
        for ( std::uint32_t k = 0; k < valCount; ++k )
        {
            if ( !getTplValue(body, pos, t.values[k]) )
            {
                return false;
            }
        }
    }

    std::uint32_t assetCount = 0;
    if ( !getU32(body, pos, assetCount) || assetCount > 4096u )
    {
        return false;
    }
    out.bundledAssets.resize(assetCount);
    for ( std::uint32_t i = 0; i < assetCount; ++i )
    {
        auto& a = out.bundledAssets[i];
        if ( !getStr(body, pos, a.folder)
            || !getStr(body, pos, a.fileName)
            || !getStr(body, pos, a.sha256Hex)
            || !getBytes(body, pos, a.bytes) )
        {
            return false;
        }
        if ( sha256OfBytes(a.bytes) != a.sha256Hex )
        {
            return false;
        }
    }

    return pos == body.size();
}

std::string bytesToHex(const std::span<const std::byte> bytes)
{
    static constexpr char kHex[] = "0123456789abcdef";
    std::string s;
    s.reserve(bytes.size() * 2u);
    for ( const std::byte b : bytes )
    {
        const unsigned v = std::to_integer<unsigned>(b);
        s.push_back(kHex[(v >> 4u) & 0xFu]);
        s.push_back(kHex[v & 0xFu]);
    }
    return s;
}

std::optional<std::vector<std::byte>> hexToBytes(const std::string_view hex)
{
    if ( hex.empty() || (hex.size() % 2u) != 0u )
    {
        return std::nullopt;
    }
    auto nib = [](const char c) -> int
    {
        if ( c >= '0' && c <= '9' ) return c - '0';
        if ( c >= 'a' && c <= 'f' ) return c - 'a' + 10;
        if ( c >= 'A' && c <= 'F' ) return c - 'A' + 10;
        return -1;
    };
    std::vector<std::byte> out;
    out.reserve(hex.size() / 2u);
    for ( std::size_t i = 0; i < hex.size(); i += 2u )
    {
        const int hi = nib(hex[i]);
        const int lo = nib(hex[i + 1u]);
        if ( hi < 0 || lo < 0 )
        {
            return std::nullopt;
        }
        out.push_back(static_cast<std::byte>((hi << 4) | lo));
    }
    return out;
}

std::string escapeJson(const std::string_view s)
{
    std::string out;
    out.reserve(s.size() + 4u);
    for ( const unsigned char ch : s )
    {
        switch ( ch )
        {
            case '"':  out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if ( ch < 0x20u )
                {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned>(ch));
                    out += buf;
                }
                else
                {
                    out.push_back(static_cast<char>(ch));
                }
                break;
        }
    }
    return out;
}

std::optional<std::string> extractJsonStringField(const std::string_view json, const std::string_view key)
{
    const std::string pattern = "\"" + std::string(key) + "\"";
    std::size_t pos = json.find(pattern);
    while ( pos != std::string_view::npos )
    {
        std::size_t after = pos + pattern.size();
        while ( after < json.size() && std::isspace(static_cast<unsigned char>(json[after])) )
        {
            ++after;
        }
        if ( after < json.size() && json[after] == ':' )
        {
            ++after;
            while ( after < json.size() && std::isspace(static_cast<unsigned char>(json[after])) )
            {
                ++after;
            }
            if ( after < json.size() && json[after] == '"' )
            {
                ++after;
                std::string val;
                while ( after < json.size() )
                {
                    const char ch = json[after++];
                    if ( ch == '"' )
                    {
                        return val;
                    }
                    if ( ch == '\\' )
                    {
                        if ( after >= json.size() )
                        {
                            return std::nullopt;
                        }
                        const char esc = json[after++];
                        switch ( esc )
                        {
                            case '"':  val.push_back('"'); break;
                            case '\\': val.push_back('\\'); break;
                            case '/':  val.push_back('/'); break;
                            case 'n':  val.push_back('\n'); break;
                            case 'r':  val.push_back('\r'); break;
                            case 't':  val.push_back('\t'); break;
                            default:   return std::nullopt;
                        }
                    }
                    else
                    {
                        val.push_back(ch);
                    }
                }
                return std::nullopt;
            }
        }
        pos = json.find(pattern, pos + 1u);
    }
    return std::nullopt;
}

bool parseCogParamIndex(const Level& level, const CogValue& val, std::int32_t& outIdx) noexcept
{
    if ( val.type == ValueType::ptr || val.type == ValueType::integer )
    {
        outIdx = val.intValue;
        return true;
    }
    const std::string text = sed::text::trim(val.stringValue.empty() ? val.asJedString(level) : val.stringValue);
    return tryParseCogIndex(text, outIdx);
}

bool pointInConvexPolygon2D(
    const std::span<const TVector2> poly,
    const TVector2& pt,
    const double tol = 1e-4) noexcept
{
    if ( poly.size() < 3 )
    {
        return false;
    }
    double sign = 0.0;
    for ( std::size_t i = 0; i < poly.size(); ++i )
    {
        const TVector2& a = poly[i];
        const TVector2& b = poly[(i + 1u) % poly.size()];
        const TVector2 edge = b - a;
        const double edgeLen = edge.Length();
        if ( edgeLen <= 1e-12 )
        {
            continue;
        }
        const double signedDist = edge.Cross(pt - a) / edgeLen;
        if ( std::abs(signedDist) <= tol )
        {
            continue;
        }
        if ( sign == 0.0 )
        {
            sign = signedDist;
        }
        else if ( (sign > 0.0 && signedDist < -tol) || (sign < 0.0 && signedDist > tol) )
        {
            return false;
        }
    }
    return true;
}

std::optional<SurfaceRef> findCoplanarSurfaceContainingPoint(
    const Level& level,
    const std::int32_t sectorIndex,
    const TVector& expectedNormal,
    const double expectedPlaneD,
    const TVector& interiorPt)
{
    if ( sectorIndex < 0 || static_cast<std::size_t>(sectorIndex) >= level.sectors.size() )
    {
        return std::nullopt;
    }
    const Sector& sec = level.sectors[static_cast<std::size_t>(sectorIndex)];
    for ( std::size_t s = 0; s < sec.surfaces.size(); ++s )
    {
        const Surface& surf = sec.surfaces[s];
        if ( surf.adjoin.has_value() || surf.vertices.size() < 3 )
        {
            continue;
        }
        TVector n = surfaceCalcNormalNewell(sec, surf);
        if ( n.Normalize() <= 1e-9 || n.Dot(expectedNormal) < 0.995 )
        {
            continue;
        }
        const Vertex& v0 = sec.vertices[static_cast<std::size_t>(surf.vertices[0])];
        const double d = expectedNormal.Dot(TVector{ v0.x, v0.y, v0.z });
        if ( std::abs(d - expectedPlaneD) > 1e-3 )
        {
            continue;
        }
        if ( surfaceIsPointOn(sec, surf, interiorPt.x, interiorPt.y, interiorPt.z) )
        {
            return SurfaceRef{ sectorIndex, static_cast<std::int32_t>(s) };
        }
    }
    return std::nullopt;
}

} // namespace

AssemblyPresetCaptureResult captureAssemblyPreset(
    const Level& level,
    const std::span<const std::int32_t> sectors,
    const SurfaceRef mountingFace,
    const std::span<const std::int32_t> things,
    const AssemblyCaptureOptions& options)
{
    return captureAssemblyPreset(level, nullptr, sectors, mountingFace, things, options);
}

AssemblyPresetCaptureResult captureAssemblyPreset(
    const Level& level,
    const assets::ResourceLocator* const resources,
    const std::span<const std::int32_t> sectors,
    const SurfaceRef mountingFace,
    const std::span<const std::int32_t> things,
    const AssemblyCaptureOptions& options)
{
    AssemblyPresetCaptureResult res{};

    // 1. Collect explicit sectors + auto-include containing sectors of selected Things.
    std::set<std::int32_t> sectorSet{};
    for ( const std::int32_t s : sectors )
    {
        if ( s < 0 || static_cast<std::size_t>(s) >= level.sectors.size() )
        {
            res.errorCode = "sectorOutOfRange";
            res.error = "Selected sector index " + std::to_string(s) + " is out of range.";
            return res;
        }
        sectorSet.insert(s);
    }

    std::set<std::int32_t> thingSet{};
    for ( const std::int32_t tIdx : things )
    {
        if ( tIdx < 0 || static_cast<std::size_t>(tIdx) >= level.things.size() )
        {
            res.errorCode = "thingOutOfRange";
            res.error = "Selected Thing index " + std::to_string(tIdx) + " is out of range.";
            return res;
        }
        const Thing& th = level.things[static_cast<std::size_t>(tIdx)];
        std::int32_t ownerSec = th.sector;
        if ( ownerSec < 0 || static_cast<std::size_t>(ownerSec) >= level.sectors.size() )
        {
            ownerSec = levelFindSectorForThing(level, th);
        }
        if ( ownerSec < 0 || static_cast<std::size_t>(ownerSec) >= level.sectors.size() )
        {
            res.errorCode = "thingWithoutSector";
            res.error = "Selected Thing " + std::to_string(tIdx) + " has no valid containing sector.";
            return res;
        }
        sectorSet.insert(ownerSec);
        thingSet.insert(tIdx);
    }

    if ( sectorSet.empty() )
    {
        res.errorCode = "emptySelection";
        res.error = "Select at least one sector or Thing to capture an AssemblyPreset.";
        return res;
    }

    if ( mountingFace.sector < 0 || static_cast<std::size_t>(mountingFace.sector) >= level.sectors.size()
        || !sectorSet.contains(mountingFace.sector) )
    {
        res.errorCode = "invalidMountingFace";
        res.error = "mountingFace must belong to one of the captured sectors.";
        return res;
    }
    const Sector& mountSrcSec = level.sectors[static_cast<std::size_t>(mountingFace.sector)];
    if ( mountingFace.surface < 0 || static_cast<std::size_t>(mountingFace.surface) >= mountSrcSec.surfaces.size() )
    {
        res.errorCode = "invalidMountingFace";
        res.error = "mountingFace surface index is out of range.";
        return res;
    }
    const Surface& mountSrcSurf = mountSrcSec.surfaces[static_cast<std::size_t>(mountingFace.surface)];
    if ( mountSrcSurf.vertices.size() < 3 )
    {
        res.errorCode = "invalidMountingFace";
        res.error = "mountingFace must have at least 3 vertices.";
        return res;
    }
    if ( mountSrcSurf.adjoin.has_value() && sectorSet.contains(mountSrcSurf.adjoin->sector) )
    {
        res.errorCode = "internalMountingFace";
        res.error = "mountingFace cannot be an internal portal between two captured sectors; choose an exterior boundary face.";
        return res;
    }

    if ( options.autoIncludeSectorThings )
    {
        for ( std::size_t tIdx = 0; tIdx < level.things.size(); ++tIdx )
        {
            if ( sectorSet.contains(level.things[tIdx].sector) )
            {
                thingSet.insert(static_cast<std::int32_t>(tIdx));
            }
        }
    }

    const std::vector<std::int32_t> sortedSectors(sectorSet.begin(), sectorSet.end());
    const std::vector<std::int32_t> sortedThings(thingSet.begin(), thingSet.end());

    std::unordered_map<std::int32_t, std::int32_t> sectorWorldToLocal{};
    for ( std::size_t i = 0; i < sortedSectors.size(); ++i )
    {
        sectorWorldToLocal.emplace(sortedSectors[i], static_cast<std::int32_t>(i));
    }
    std::unordered_map<std::int32_t, std::int32_t> thingWorldToLocal{};
    for ( std::size_t i = 0; i < sortedThings.size(); ++i )
    {
        thingWorldToLocal.emplace(sortedThings[i], static_cast<std::int32_t>(i));
    }

    // 2. Capture sector geometry via copySectorsToClipboard (severs external adjoins cleanly!).
    const auto secClipboard = copySectorsToClipboard(level, sortedSectors, mountingFace.sector);
    if ( !secClipboard.has_value() )
    {
        res.errorCode = "sectorCaptureFailed";
        res.error = "Failed to copy selected sectors into preset payload.";
        return res;
    }
    const auto* secPayload = std::get_if<SectorClipboardPayload>(&*secClipboard);
    if ( !secPayload || secPayload->sectors.size() != sortedSectors.size() )
    {
        res.errorCode = "sectorCaptureFailed";
        res.error = "Sector clipboard payload count mismatch.";
        return res;
    }

    // 3. Build right-handed mounting-face frame: origin = mountingFace center, +Y = inward mountingFace normal!
    TVector mountCenter{};
    if ( !surfaceCalcCenter(mountSrcSec, mountSrcSurf, mountCenter) )
    {
        res.errorCode = "invalidMountingFace";
        res.error = "Could not compute mountingFace centroid.";
        return res;
    }
    TVector mountInwardNormal = surfaceCalcNormalNewell(mountSrcSec, mountSrcSurf);
    if ( mountInwardNormal.Normalize() <= 1e-9 )
    {
        res.errorCode = "invalidMountingFace";
        res.error = "mountingFace has degenerate normal.";
        return res;
    }
    const AssemblyFrame mountFrame = buildRightHandedAssemblyFrame(mountCenter, mountInwardNormal);

    AssemblyPreset preset{};
    preset.version = kAssemblyPresetVersion;
    preset.name = options.name.empty() ? "assembly" : options.name;
    preset.sourceProject = level.kind;
    preset.uvCoordinateSpace = level.uvCoordinateSpace;
    preset.localMountingFace = {
        sectorWorldToLocal.at(mountingFace.sector),
        mountingFace.surface,
    };

    // Transform captured sectors into mounting-face local coordinates.
    preset.sectors = secPayload->sectors;
    for ( const auto& layerRef : secPayload->layers )
    {
        preset.sectorLayerNames.push_back(layerRef.name);
    }
    for ( Sector& sec : preset.sectors )
    {
        for ( Vertex& v : sec.vertices )
        {
            const TVector lp = worldToLocalPoint(mountFrame, { v.x, v.y, v.z });
            v.x = lp.x;
            v.y = lp.y;
            v.z = lp.z;
        }
        for ( Surface& surf : sec.surfaces )
        {
            surf.normal = surfaceCalcNormalNewell(sec, surf).Normalized();
        }
    }
    // Pin mountingFace vertices strictly to y_local = 0.0 to remove sub-ULP trig noise.
    {
        Sector& mSec = preset.sectors[static_cast<std::size_t>(preset.localMountingFace.sector)];
        Surface& mSurf = mSec.surfaces[static_cast<std::size_t>(preset.localMountingFace.surface)];
        for ( const std::int32_t vIdx : mSurf.vertices )
        {
            if ( vIdx >= 0 && static_cast<std::size_t>(vIdx) < mSec.vertices.size() )
            {
                mSec.vertices[static_cast<std::size_t>(vIdx)].y = 0.0;
            }
        }
    }

    // 4. Transform captured Things and their local path `frame` waypoints into mounting-face local space.
    for ( const std::int32_t worldThingIdx : sortedThings )
    {
        const Thing& srcThing = level.things[static_cast<std::size_t>(worldThingIdx)];
        std::int32_t ownerSec = srcThing.sector;
        if ( !sectorWorldToLocal.contains(ownerSec) )
        {
            ownerSec = levelFindSectorForThing(level, srcThing);
        }

        AssemblyPresetThing pt{};
        pt.thing = srcThing;
        pt.localSectorIndex = sectorWorldToLocal.at(ownerSec);
        pt.layerName = level.getLayerName(srcThing.layer);
        pt.thing.archLightingIndex = -1;

        const TVector lp = worldToLocalPoint(mountFrame, { srcThing.x, srcThing.y, srcThing.z });
        pt.thing.x = lp.x;
        pt.thing.y = lp.y;
        pt.thing.z = lp.z;
        worldToLocalOrientation(
            mountFrame,
            srcThing.pch, srcThing.yaw, srcThing.rol,
            pt.thing.pch, pt.thing.yaw, pt.thing.rol);
        transformThingValuesWorldToLocal(mountFrame, pt.thing.values);

        preset.things.push_back(std::move(pt));
    }

    // 5. Inspect PlacedCogs: capture COGs referencing assembly entities, guarding against external dangling links!
    std::vector<std::int32_t> capturedCogIndices{};
    std::unordered_map<std::int32_t, std::int32_t> cogWorldToLocal{};

    struct EvaluatedCog
    {
        std::int32_t worldCogIndex{};
        AssemblyPresetCog presetCog{};
    };
    std::vector<EvaluatedCog> evaluatedCogs{};

    for ( std::size_t cIdx = 0; cIdx < level.cogs.size(); ++cIdx )
    {
        const Cog& srcCog = level.cogs[cIdx];
        std::optional<assets::CogSchema> schemaOpt{};
        std::vector<const assets::CogSymbol*> schemaLevelValues{};
        if ( options.cogSchemaResolver )
        {
            if ( schemaOpt = options.cogSchemaResolver(srcCog.name); schemaOpt.has_value() )
            {
                schemaLevelValues = schemaOpt->levelValues();
            }
        }

        bool touchesCaptured = false;
        std::vector<std::string> externalRefs{};
        AssemblyPresetCog pc{};
        pc.scriptName = srcCog.name;
        pc.params.reserve(srcCog.values.size());

        for ( std::size_t pIdx = 0; pIdx < srcCog.values.size(); ++pIdx )
        {
            CogValue cv = srcCog.values[pIdx];
            if ( cv.cogType == CogType::unk && pIdx < schemaLevelValues.size() && schemaLevelValues[pIdx] != nullptr )
            {
                cv.cogType = schemaLevelValues[pIdx]->cogType();
                if ( cv.name.empty() )
                {
                    cv.name = schemaLevelValues[pIdx]->name;
                }
            }

            AssemblyPresetCogParam param{};
            param.rawValue = cv;

            std::int32_t idxVal = -1;
            if ( cv.cogType == CogType::sec && parseCogParamIndex(level, cv, idxVal) && idxVal >= 0 )
            {
                if ( const auto it = sectorWorldToLocal.find(idxVal); it != sectorWorldToLocal.end() )
                {
                    touchesCaptured = true;
                    param.localSector = it->second;
                }
                else
                {
                    externalRefs.push_back("sector parameter '" + cv.name + "' -> sector " + std::to_string(idxVal));
                    param.rawValue.intValue = -1;
                    param.rawValue.stringValue = "-1";
                }
            }
            else if ( cv.cogType == CogType::surface && parseCogParamIndex(level, cv, idxVal) && idxVal >= 0 )
            {
                const auto surfRefOpt = level.tryGetSurfaceRefByGlobalSurfaceNumber(idxVal);
                if ( surfRefOpt.has_value() )
                {
                    if ( const auto it = sectorWorldToLocal.find(surfRefOpt->sector); it != sectorWorldToLocal.end() )
                    {
                        touchesCaptured = true;
                        param.localSurface = { it->second, surfRefOpt->surface };
                    }
                    else
                    {
                        externalRefs.push_back("surface parameter '" + cv.name + "' -> surface " + std::to_string(idxVal));
                        param.rawValue.intValue = -1;
                        param.rawValue.stringValue = "-1";
                    }
                }
                else
                {
                    externalRefs.push_back("surface parameter '" + cv.name + "' -> out-of-range surface " + std::to_string(idxVal));
                    param.rawValue.intValue = -1;
                    param.rawValue.stringValue = "-1";
                }
            }
            else if ( cv.cogType == CogType::thing && parseCogParamIndex(level, cv, idxVal) && idxVal >= 0 )
            {
                if ( const auto it = thingWorldToLocal.find(idxVal); it != thingWorldToLocal.end() )
                {
                    touchesCaptured = true;
                    param.localThing = it->second;
                }
                else
                {
                    externalRefs.push_back("thing parameter '" + cv.name + "' -> thing " + std::to_string(idxVal));
                    param.rawValue.intValue = -1;
                    param.rawValue.stringValue = "-1";
                }
            }

            pc.params.push_back(std::move(param));
        }

        if ( !touchesCaptured )
        {
            continue;
        }

        if ( !externalRefs.empty() )
        {
            const std::string detail = "PlacedCog " + std::to_string(cIdx) + " ('" + srcCog.name
                + "') references unselected external entity (" + externalRefs.front() + ").";
            if ( options.refuseExternalCogLinks )
            {
                res.errorCode = "danglingExternalCogLink";
                res.error = detail;
                return res;
            }
            res.warnings.push_back(detail + " Severed external reference to -1.");
        }

        const auto localCogIdx = static_cast<std::int32_t>(evaluatedCogs.size());
        cogWorldToLocal.emplace(static_cast<std::int32_t>(cIdx), localCogIdx);
        evaluatedCogs.push_back({ static_cast<std::int32_t>(cIdx), std::move(pc) });
    }

    // Resolve any inter-COG `CogType::cog` links among captured COGs.
    for ( auto& ec : evaluatedCogs )
    {
        for ( auto& p : ec.presetCog.params )
        {
            std::int32_t idxVal = -1;
            if ( p.rawValue.cogType == CogType::cog && parseCogParamIndex(level, p.rawValue, idxVal) && idxVal >= 0 )
            {
                if ( const auto it = cogWorldToLocal.find(idxVal); it != cogWorldToLocal.end() )
                {
                    p.localCog = it->second;
                }
                else if ( options.refuseExternalCogLinks )
                {
                    res.errorCode = "danglingExternalCogLink";
                    res.error = "PlacedCog " + std::to_string(ec.worldCogIndex) + " references external COG " + std::to_string(idxVal) + ".";
                    return res;
                }
                else
                {
                    p.rawValue.intValue = -1;
                    p.rawValue.stringValue = "-1";
                    res.warnings.push_back("Severed external COG reference on PlacedCog " + std::to_string(ec.worldCogIndex) + ".");
                }
            }
        }
        preset.cogs.push_back(std::move(ec.presetCog));
    }

    // 6. Bundle referenced level templates (with ancestor closure) and custom asset payloads + SHA-256 manifest.
    std::unordered_set<std::string> visitedTemplates{};
    std::vector<std::string> pendingTemplates{};
    auto enqueueTemplate = [&](const std::string_view tplName)
    {
        if ( tplName.empty() || sed::text::iequalsAscii(tplName, "none") )
        {
            return;
        }
        const std::string low = sed::text::lowerAscii(tplName);
        if ( visitedTemplates.insert(low).second )
        {
            pendingTemplates.emplace_back(tplName);
        }
    };

    for ( const auto& pt : preset.things )
    {
        enqueueTemplate(pt.thing.templateName);
    }
    for ( const auto& pc : preset.cogs )
    {
        for ( const auto& p : pc.params )
        {
            if ( p.rawValue.cogType == CogType::template_ && !p.rawValue.stringValue.empty() )
            {
                enqueueTemplate(p.rawValue.stringValue);
            }
        }
    }

    std::set<std::string> referencedAssetNames{};
    while ( !pendingTemplates.empty() )
    {
        const std::string cur = std::move(pendingTemplates.back());
        pendingTemplates.pop_back();
        for ( const auto& lvlTpl : level.templates )
        {
            if ( sed::text::iequalsAscii(lvlTpl.name, cur) )
            {
                preset.templates.push_back(lvlTpl);
                enqueueTemplate(lvlTpl.parent);
                for ( const auto& v : lvlTpl.values )
                {
                    const std::string valStr = sed::text::trim(v.stringValue.empty() ? v.asString() : v.stringValue);
                    if ( sed::text::iequalsAscii(v.name, "weapon")
                        || sed::text::iequalsAscii(v.name, "weapon2")
                        || sed::text::iequalsAscii(v.name, "explode")
                        || sed::text::iequalsAscii(v.name, "fleshhit")
                        || sed::text::iequalsAscii(v.name, "creatething") )
                    {
                        enqueueTemplate(valStr);
                    }
                    else if ( !folderForAssetExtension(valStr).empty() )
                    {
                        referencedAssetNames.insert(valStr);
                    }
                }
                break;
            }
        }
    }
    // Reverse templates so parents precede derived leaves.
    std::reverse(preset.templates.begin(), preset.templates.end());

    for ( const auto& sec : preset.sectors )
    {
        if ( !sec.sound.empty() )
        {
            referencedAssetNames.insert(sec.sound);
        }
        for ( const auto& surf : sec.surfaces )
        {
            if ( !surf.material.empty() )
            {
                referencedAssetNames.insert(surf.material);
            }
        }
    }
    for ( const auto& pc : preset.cogs )
    {
        if ( !pc.scriptName.empty() )
        {
            referencedAssetNames.insert(pc.scriptName);
        }
        for ( const auto& p : pc.params )
        {
            if ( !p.rawValue.stringValue.empty() && !folderForAssetExtension(p.rawValue.stringValue).empty() )
            {
                referencedAssetNames.insert(p.rawValue.stringValue);
            }
        }
    }

    std::unordered_set<std::string> bundledSeen{};
    for ( AssemblyBundledAsset explicitAsset : options.explicitAssets )
    {
        if ( explicitAsset.fileName.empty() )
        {
            continue;
        }
        if ( explicitAsset.folder.empty() )
        {
            explicitAsset.folder = folderForAssetExtension(explicitAsset.fileName);
        }
        explicitAsset.sha256Hex = sha256OfBytes(explicitAsset.bytes);
        if ( bundledSeen.insert(sed::text::lowerAscii(explicitAsset.fileName)).second )
        {
            preset.bundledAssets.push_back(std::move(explicitAsset));
        }
    }

    if ( resources != nullptr && options.bundleLooseLocatorAssets )
    {
        for ( const std::string& assetName : referencedAssetNames )
        {
            const std::string base = std::filesystem::path(assetName).filename().string();
            if ( base.empty() || !bundledSeen.insert(sed::text::lowerAscii(base)).second )
            {
                continue;
            }
            // Bundle loose custom project files (non-GOB stock overrides).
            if ( const auto diskWin = resources->findSelectedOnDisk(assetName); diskWin.has_value() )
            {
                if ( const auto bytes = resources->tryReadBinary(assetName, 16u << 20); bytes.has_value() )
                {
                    AssemblyBundledAsset asset{};
                    asset.folder = folderForAssetExtension(base);
                    asset.fileName = base;
                    asset.sha256Hex = sha256OfBytes(*bytes);
                    asset.bytes = *bytes;
                    preset.bundledAssets.push_back(std::move(asset));
                }
            }
        }
    }

    const auto body = encodeCanonicalBody(preset);
    if ( !body.has_value() )
    {
        res.errorCode = "encodeFailed";
        res.error = "Failed to encode canonical AssemblyPreset body.";
        return res;
    }
    preset.manifestSha256Hex = sha256OfBytes(*body);

    res.ok = true;
    res.preset = std::move(preset);
    return res;
}

bool assemblyPresetHasValidManifest(const AssemblyPreset& preset)
{
    if ( preset.version != kAssemblyPresetVersion
        || preset.sectors.empty()
        || preset.manifestSha256Hex.size() != 64u )
    {
        return false;
    }
    if ( preset.localMountingFace.sector < 0
        || static_cast<std::size_t>(preset.localMountingFace.sector) >= preset.sectors.size() )
    {
        return false;
    }
    const Sector& mSec = preset.sectors[static_cast<std::size_t>(preset.localMountingFace.sector)];
    if ( preset.localMountingFace.surface < 0
        || static_cast<std::size_t>(preset.localMountingFace.surface) >= mSec.surfaces.size() )
    {
        return false;
    }
    for ( const auto& a : preset.bundledAssets )
    {
        if ( sha256OfBytes(a.bytes) != a.sha256Hex )
        {
            return false;
        }
    }
    const auto body = encodeCanonicalBody(preset);
    return body.has_value() && sha256OfBytes(*body) == preset.manifestSha256Hex;
}

std::vector<std::byte> serializeAssemblyPresetBinary(const AssemblyPreset& preset)
{
    const auto body = encodeCanonicalBody(preset);
    if ( !body.has_value() )
    {
        return {};
    }
    const std::string sha = sha256OfBytes(*body);
    if ( !preset.manifestSha256Hex.empty() && preset.manifestSha256Hex != sha )
    {
        return {};
    }
    std::vector<std::byte> out;
    out.reserve(kBinaryMagic.size() + 64u + body->size());
    for ( const char ch : kBinaryMagic )
    {
        out.push_back(static_cast<std::byte>(static_cast<unsigned char>(ch)));
    }
    for ( const char ch : sha )
    {
        out.push_back(static_cast<std::byte>(static_cast<unsigned char>(ch)));
    }
    out.insert(out.end(), body->begin(), body->end());
    return out;
}

AssemblyPresetParseResult deserializeAssemblyPresetBinary(const std::span<const std::byte> bytes)
{
    AssemblyPresetParseResult res{};
    const std::size_t headerLen = kBinaryMagic.size() + 64u;
    if ( bytes.size() <= headerLen )
    {
        res.error = "Binary .redpreset input is truncated.";
        return res;
    }
    for ( std::size_t i = 0; i < kBinaryMagic.size(); ++i )
    {
        if ( static_cast<char>(std::to_integer<std::uint8_t>(bytes[i])) != kBinaryMagic[i] )
        {
            res.error = "Binary .redpreset magic header mismatch.";
            return res;
        }
    }
    std::string declaredSha(64u, '\0');
    for ( std::size_t i = 0; i < 64u; ++i )
    {
        declaredSha[i] = static_cast<char>(std::to_integer<std::uint8_t>(bytes[kBinaryMagic.size() + i]));
    }
    const std::span<const std::byte> body = bytes.subspan(headerLen);
    if ( sha256OfBytes(body) != declaredSha )
    {
        res.error = "Binary .redpreset SHA-256 manifest digest mismatch.";
        return res;
    }

    AssemblyPreset parsed{};
    if ( !decodeCanonicalBody(body, parsed) )
    {
        res.error = "Malformed binary .redpreset payload.";
        return res;
    }
    parsed.manifestSha256Hex = std::move(declaredSha);
    if ( !assemblyPresetHasValidManifest(parsed) )
    {
        res.error = "Decoded .redpreset failed manifest validation.";
        return res;
    }
    res.ok = true;
    res.preset = std::move(parsed);
    return res;
}

std::string serializeAssemblyPresetJson(const AssemblyPreset& preset)
{
    const std::vector<std::byte> bin = serializeAssemblyPresetBinary(preset);
    if ( bin.empty() )
    {
        return {};
    }
    const std::string sha = std::string(
        reinterpret_cast<const char*>(bin.data() + kBinaryMagic.size()),
        64u);

    std::ostringstream out;
    out << "{\n";
    out << "  \"format\": \"redpreset\",\n";
    out << "  \"version\": " << preset.version << ",\n";
    out << "  \"name\": \"" << escapeJson(preset.name) << "\",\n";
    out << "  \"sourceProject\": " << static_cast<std::int32_t>(preset.sourceProject) << ",\n";
    out << "  \"mountingFace\": { \"sector\": " << preset.localMountingFace.sector
        << ", \"surface\": " << preset.localMountingFace.surface << " },\n";
    out << "  \"sectorCount\": " << preset.sectors.size() << ",\n";
    out << "  \"thingCount\": " << preset.things.size() << ",\n";
    out << "  \"cogCount\": " << preset.cogs.size() << ",\n";
    out << "  \"bundledAssets\": [";
    for ( std::size_t i = 0; i < preset.bundledAssets.size(); ++i )
    {
        const auto& a = preset.bundledAssets[i];
        out << (i == 0 ? "\n" : ",\n")
            << "    { \"folder\": \"" << escapeJson(a.folder)
            << "\", \"fileName\": \"" << escapeJson(a.fileName)
            << "\", \"sha256\": \"" << escapeJson(a.sha256Hex)
            << "\", \"size\": " << a.bytes.size() << " }";
    }
    if ( !preset.bundledAssets.empty() )
    {
        out << "\n  ";
    }
    out << "],\n";
    out << "  \"manifestSha256\": \"" << sha << "\",\n";
    out << "  \"payloadHex\": \"" << bytesToHex(bin) << "\"\n";
    out << "}\n";
    return out.str();
}

AssemblyPresetParseResult deserializeAssemblyPresetJson(const std::string_view jsonText)
{
    AssemblyPresetParseResult res{};
    const auto fmt = extractJsonStringField(jsonText, "format");
    if ( !fmt.has_value() || *fmt != "redpreset" )
    {
        res.error = "JSON .redpreset missing or invalid 'format' field.";
        return res;
    }
    const auto sha = extractJsonStringField(jsonText, "manifestSha256");
    const auto hex = extractJsonStringField(jsonText, "payloadHex");
    if ( !sha.has_value() || !hex.has_value() )
    {
        res.error = "JSON .redpreset missing 'manifestSha256' or 'payloadHex'.";
        return res;
    }
    const auto bin = hexToBytes(*hex);
    if ( !bin.has_value() )
    {
        res.error = "JSON .redpreset contains invalid hex in 'payloadHex'.";
        return res;
    }
    res = deserializeAssemblyPresetBinary(*bin);
    if ( res.ok && res.preset.manifestSha256Hex != *sha )
    {
        res.ok = false;
        res.error = "JSON .redpreset 'manifestSha256' disagrees with binary envelope.";
        res.preset = {};
    }
    return res;
}

AssemblyMountReceipt mountAssemblyPresetOnSurface(
    Level& level,
    assets::Templates& templates,
    const AssemblyPreset& preset,
    const SurfaceRef targetWall,
    const TVector2 tangentOffset,
    const AssemblyMountOptions& options)
{
    AssemblyMountReceipt receipt{};

    if ( !assemblyPresetHasValidManifest(preset) )
    {
        receipt.errorCode = "invalidPresetManifest";
        receipt.error = "AssemblyPreset failed structural or SHA-256 manifest validation.";
        return receipt;
    }
    if ( preset.sourceProject != level.kind )
    {
        receipt.errorCode = "projectMismatch";
        receipt.error = "AssemblyPreset sourceProject does not match destination Level kind.";
        return receipt;
    }
    if ( !std::isfinite(tangentOffset.x) || !std::isfinite(tangentOffset.y) )
    {
        receipt.errorCode = "invalidOffset";
        receipt.error = "tangentOffset must be finite.";
        return receipt;
    }
    if ( targetWall.sector < 0 || static_cast<std::size_t>(targetWall.sector) >= level.sectors.size() )
    {
        receipt.errorCode = "targetOutOfRange";
        receipt.error = "targetWall sector index is out of range.";
        return receipt;
    }
    const Sector& origTargetSec = level.sectors[static_cast<std::size_t>(targetWall.sector)];
    if ( targetWall.surface < 0 || static_cast<std::size_t>(targetWall.surface) >= origTargetSec.surfaces.size() )
    {
        receipt.errorCode = "targetOutOfRange";
        receipt.error = "targetWall surface index is out of range.";
        return receipt;
    }
    const Surface& origTargetSurf = origTargetSec.surfaces[static_cast<std::size_t>(targetWall.surface)];
    if ( origTargetSurf.adjoin.has_value() )
    {
        receipt.errorCode = "targetAlreadyAdjoined";
        receipt.error = "targetWall is already an adjoined portal surface.";
        return receipt;
    }
    if ( origTargetSurf.vertices.size() < 3 )
    {
        receipt.errorCode = "invalidTargetWall";
        receipt.error = "targetWall must have at least 3 vertices.";
        return receipt;
    }

    // 1. Compute targetWall inward normal, centroid, and assembly frame (-targetNormal).
    TVector targetCenter{};
    if ( !surfaceCalcCenter(origTargetSec, origTargetSurf, targetCenter) )
    {
        receipt.errorCode = "invalidTargetWall";
        receipt.error = "Could not compute targetWall centroid.";
        return receipt;
    }
    TVector targetNormal = surfaceCalcNormalNewell(origTargetSec, origTargetSurf);
    if ( targetNormal.Normalize() <= 1e-9 )
    {
        receipt.errorCode = "invalidTargetWall";
        receipt.error = "targetWall has degenerate normal.";
        return receipt;
    }
    const Vertex& wallV0 = origTargetSec.vertices[static_cast<std::size_t>(origTargetSurf.vertices[0])];
    const double wallPlaneD = targetNormal.Dot(TVector{ wallV0.x, wallV0.y, wallV0.z });

    AssemblyFrame baseWallFrame = buildRightHandedAssemblyFrame(targetCenter, -targetNormal);
    AssemblyFrame mountFrame = baseWallFrame;
    mountFrame.origin = targetCenter
        + baseWallFrame.right.Scaled(tangentOffset.x)
        + baseWallFrame.up.Scaled(tangentOffset.y);
    // Keep mountFrame.origin strictly on targetWall's plane.
    mountFrame.origin = mountFrame.origin - targetNormal.Scaled(targetNormal.Dot(mountFrame.origin) - wallPlaneD);

    // 2. Transform mountingFace polygon onto targetWall and verify it fits inside targetWall!
    const Sector& localMountSec = preset.sectors[static_cast<std::size_t>(preset.localMountingFace.sector)];
    const Surface& localMountSurf = localMountSec.surfaces[static_cast<std::size_t>(preset.localMountingFace.surface)];

    std::vector<TVector2> targetWallPoly2D{};
    targetWallPoly2D.reserve(origTargetSurf.vertices.size());
    for ( const std::int32_t vIdx : origTargetSurf.vertices )
    {
        const Vertex& v = origTargetSec.vertices[static_cast<std::size_t>(vIdx)];
        const TVector d = TVector{ v.x, v.y, v.z } - targetCenter;
        targetWallPoly2D.push_back({ d.Dot(baseWallFrame.right), d.Dot(baseWallFrame.up) });
    }

    std::vector<TVector> portalCornersWorld{};
    portalCornersWorld.reserve(localMountSurf.vertices.size());
    TVector portalCenterWorld{};
    for ( const std::int32_t vIdx : localMountSurf.vertices )
    {
        const Vertex& lv = localMountSec.vertices[static_cast<std::size_t>(vIdx)];
        TVector wp = localToWorldPoint(mountFrame, { lv.x, lv.y, lv.z });
        wp = wp - targetNormal.Scaled(targetNormal.Dot(wp) - wallPlaneD);
        const TVector d = wp - targetCenter;
        const TVector2 pt2D{ d.Dot(baseWallFrame.right), d.Dot(baseWallFrame.up) };
        if ( !pointInConvexPolygon2D(targetWallPoly2D, pt2D, 1e-4) )
        {
            receipt.errorCode = "portalExceedsTargetWall";
            receipt.error = "Mounted assembly opening extends outside targetWall bounds at the requested tangentOffset.";
            return receipt;
        }
        portalCornersWorld.push_back(wp);
        portalCenterWorld = portalCenterWorld + wp;
    }
    portalCenterWorld = portalCenterWorld.Scaled(1.0 / static_cast<double>(portalCornersWorld.size()));

    // 3. Stage candidate Level transactionally.
    Level candidate = level;

    // Carve matching portal opening on targetWall using edge-by-edge surface cleaves.
    const std::size_t edgeCount = portalCornersWorld.size();
    for ( std::size_t k = 0; k < edgeCount; ++k )
    {
        const TVector& qA = portalCornersWorld[k];
        const TVector& qB = portalCornersWorld[(k + 1u) % edgeCount];
        const TVector edgeDir = qB - qA;
        if ( edgeDir.LengthSqr() <= 1e-12 )
        {
            continue;
        }
        TVector cutNormal = edgeDir.Cross(targetNormal);
        if ( cutNormal.Normalize() <= 1e-9 )
        {
            continue;
        }
        if ( cutNormal.Dot(portalCenterWorld - qA) < 0.0 )
        {
            cutNormal = -cutNormal;
        }

        const auto activeRef = findCoplanarSurfaceContainingPoint(
            candidate, targetWall.sector, targetNormal, wallPlaneD, portalCenterWorld);
        if ( !activeRef.has_value() )
        {
            receipt.errorCode = "portalCarveFailed";
            receipt.error = "Lost targetWall portal patch while carving opening.";
            return receipt;
        }

        const Sector& curSec = candidate.sectors[static_cast<std::size_t>(activeRef->sector)];
        const Surface& curSurf = curSec.surfaces[static_cast<std::size_t>(activeRef->surface)];
        bool hasOutside = false;
        bool hasInside = false;
        for ( const std::int32_t vIdx : curSurf.vertices )
        {
            const Vertex& cv = curSec.vertices[static_cast<std::size_t>(vIdx)];
            const double signedDist = cutNormal.Dot(TVector{ cv.x, cv.y, cv.z } - qA);
            if ( signedDist < -1e-4 )
            {
                hasOutside = true;
            }
            else if ( signedDist > 1e-4 )
            {
                hasInside = true;
            }
        }

        if ( hasOutside && hasInside )
        {
            if ( !levelCleaveSurface(candidate, *activeRef, cutNormal, qA.x, qA.y, qA.z) )
            {
                receipt.errorCode = "portalCarveFailed";
                receipt.error = "Surface cleave failed while carving portal opening on targetWall.";
                return receipt;
            }
        }
    }

    const auto carvedTargetPortal = findCoplanarSurfaceContainingPoint(
        candidate, targetWall.sector, targetNormal, wallPlaneD, portalCenterWorld);
    if ( !carvedTargetPortal.has_value() )
    {
        receipt.errorCode = "portalCarveFailed";
        receipt.error = "Could not locate carved portal surface on targetWall.";
        return receipt;
    }

    // 4. Transform and append preset sectors to candidate.
    const std::int32_t sectorBase = static_cast<std::int32_t>(candidate.sectors.size());
    std::vector<std::int32_t> mountedSectorIndices{};
    mountedSectorIndices.reserve(preset.sectors.size());

    for ( std::size_t i = 0; i < preset.sectors.size(); ++i )
    {
        Sector transformed = preset.sectors[i];
        transformed.id = candidate.newId();
        transformed.num = sectorBase + static_cast<std::int32_t>(i);
        if ( i < preset.sectorLayerNames.size() && !preset.sectorLayerNames[i].empty() )
        {
            transformed.layer = candidate.addLayer(preset.sectorLayerNames[i]);
        }
        else
        {
            transformed.layer = candidate.sectors[static_cast<std::size_t>(targetWall.sector)].layer;
        }

        for ( Vertex& v : transformed.vertices )
        {
            const TVector wp = localToWorldPoint(mountFrame, { v.x, v.y, v.z });
            v.x = wp.x;
            v.y = wp.y;
            v.z = wp.z;
        }

        // Convert UV space if needed.
        if ( preset.uvCoordinateSpace != candidate.uvCoordinateSpace )
        {
            const UvTextureDimensionsResolver fallbackResolver = [&](const Surface& s) -> std::optional<UvTextureDimensions>
            {
                if ( options.resolveDimensions )
                {
                    if ( const auto d = options.resolveDimensions(s) )
                    {
                        return d;
                    }
                }
                return UvTextureDimensions{ 64.0, 64.0 };
            };
            const auto conv = convertSectorUvCoordinateSpace(
                transformed,
                transformed.num,
                preset.uvCoordinateSpace,
                candidate.uvCoordinateSpace,
                fallbackResolver);
            if ( !conv )
            {
                receipt.errorCode = "uvSpaceConversionFailed";
                receipt.error = conv.error;
                return receipt;
            }
        }

        // Remap internal adjoins and material slots.
        for ( Surface& surf : transformed.surfaces )
        {
            if ( surf.adjoin.has_value() )
            {
                surf.adjoin = SurfaceRef{
                    sectorBase + surf.adjoin->sector,
                    surf.adjoin->surface,
                };
            }
            if ( !surf.material.empty() )
            {
                bool foundMat = false;
                for ( std::size_t m = 0; m < candidate.materials.size(); ++m )
                {
                    if ( sed::text::iequalsAscii(candidate.materials[m], surf.material) )
                    {
                        surf.nMat = static_cast<std::int32_t>(m);
                        foundMat = true;
                        break;
                    }
                }
                if ( !foundMat )
                {
                    candidate.materials.push_back(surf.material);
                    surf.nMat = static_cast<std::int32_t>(candidate.materials.size() - 1u);
                }
            }
            surf.normal = surfaceCalcNormalNewell(transformed, surf).Normalized();
            surfaceCheckIfFloor(surf);
        }

        candidate.sectors.push_back(std::move(transformed));
        mountedSectorIndices.push_back(sectorBase + static_cast<std::int32_t>(i));
    }

    const SurfaceRef mountedPortalRef{
        mountedSectorIndices[static_cast<std::size_t>(preset.localMountingFace.sector)],
        preset.localMountingFace.surface,
    };

    // Snap mountedPortalRef vertices onto carvedTargetPortal's exact vertices so boundary matching is bit-exact.
    {
        const Sector& cSec = candidate.sectors[static_cast<std::size_t>(carvedTargetPortal->sector)];
        const Surface& cSurf = cSec.surfaces[static_cast<std::size_t>(carvedTargetPortal->surface)];
        Sector& mSec = candidate.sectors[static_cast<std::size_t>(mountedPortalRef.sector)];
        const Surface& mSurf = mSec.surfaces[static_cast<std::size_t>(mountedPortalRef.surface)];
        for ( const std::int32_t mvIdx : mSurf.vertices )
        {
            Vertex& mv = mSec.vertices[static_cast<std::size_t>(mvIdx)];
            for ( const std::int32_t cvIdx : cSurf.vertices )
            {
                const Vertex& cv = cSec.vertices[static_cast<std::size_t>(cvIdx)];
                const double dx = mv.x - cv.x;
                const double dy = mv.y - cv.y;
                const double dz = mv.z - cv.z;
                if ( dx * dx + dy * dy + dz * dz <= 1e-6 )
                {
                    mv.x = cv.x;
                    mv.y = cv.y;
                    mv.z = cv.z;
                    break;
                }
            }
        }
    }

    // 5. Adjoin carved targetWall portal to mounted assembly portal!
    bool connected = levelConnectSurfaces(candidate, *carvedTargetPortal, mountedPortalRef);
    if ( !connected )
    {
        connected = levelSysAdjoinSurfaces(candidate, *carvedTargetPortal, mountedPortalRef, true);
    }
    if ( !connected )
    {
        receipt.errorCode = "portalAdjoinFailed";
        receipt.error = "Failed to adjoin carved targetWall opening to mounted assembly face.";
        return receipt;
    }

    // Re-locate final adjoined pair (in case connectSurfaces refined either side).
    SurfaceRef finalTargetPortal = *carvedTargetPortal;
    SurfaceRef finalMountedPortal = mountedPortalRef;
    {
        const Surface& s = candidate.sectors[static_cast<std::size_t>(finalMountedPortal.sector)]
            .surfaces[static_cast<std::size_t>(finalMountedPortal.surface)];
        if ( s.adjoin.has_value() )
        {
            finalTargetPortal = *s.adjoin;
        }
    }

    // 6. Provision bundled custom assets collision-safely when projectDir is provided.
    std::vector<std::filesystem::path> writtenFiles{};
    if ( !options.projectDir.empty() && !preset.bundledAssets.empty() )
    {
        for ( const auto& asset : preset.bundledAssets )
        {
            const std::filesystem::path rel = asset.folder.empty()
                ? std::filesystem::path(asset.fileName)
                : (std::filesystem::path(asset.folder) / asset.fileName);
            const std::filesystem::path dest = options.projectDir / rel;
            std::error_code ec{};
            if ( std::filesystem::exists(dest, ec) )
            {
                // Allow idempotent re-mount when existing file matches SHA-256; refuse on content conflict!
                std::ifstream existingIn(dest, std::ios::binary);
                const std::string existingBytes(
                    (std::istreambuf_iterator<char>(existingIn)),
                    std::istreambuf_iterator<char>());
                if ( sed::update::sha256Hex(existingBytes) == asset.sha256Hex )
                {
                    continue;
                }
                for ( const auto& created : writtenFiles )
                {
                    std::error_code rmEc{};
                    std::filesystem::remove(created, rmEc);
                }
                receipt.errorCode = "assetConflict";
                receipt.error = "Bundled custom asset conflicts with existing file on disk: " + dest.string();
                return receipt;
            }

            if ( dest.has_parent_path() )
            {
                std::filesystem::create_directories(dest.parent_path(), ec);
            }
            std::ofstream out(dest, std::ios::binary | std::ios::trunc);
            if ( !out )
            {
                for ( const auto& created : writtenFiles )
                {
                    std::error_code rmEc{};
                    std::filesystem::remove(created, rmEc);
                }
                receipt.errorCode = "ioError";
                receipt.error = "Failed to provision custom asset file: " + dest.string();
                return receipt;
            }
            if ( !asset.bytes.empty() )
            {
                out.write(
                    reinterpret_cast<const char*>(asset.bytes.data()),
                    static_cast<std::streamsize>(asset.bytes.size()));
            }
            out.flush();
            writtenFiles.push_back(dest);
        }
    }

    // 7. Register bundled templates into candidate.templates and `templates`.
    for ( const auto& tpl : preset.templates )
    {
        bool existsInLevel = false;
        for ( const auto& cur : candidate.templates )
        {
            if ( sed::text::iequalsAscii(cur.name, tpl.name) )
            {
                existsInLevel = true;
                break;
            }
        }
        if ( !existsInLevel )
        {
            candidate.templates.push_back(tpl);
        }
    }

    // 8. Transform and append Things (including local -> world path `frame` poses!).
    std::vector<std::int32_t> mountedThingIndices{};
    mountedThingIndices.reserve(preset.things.size());
    for ( const auto& pt : preset.things )
    {
        Thing& th = candidate.newThing();
        const std::int32_t newId = th.id;
        const std::int32_t newNum = th.num;
        th = pt.thing;
        th.id = newId;
        th.num = newNum;
        th.sector = mountedSectorIndices[static_cast<std::size_t>(pt.localSectorIndex)];
        if ( !pt.layerName.empty() )
        {
            th.layer = candidate.addLayer(pt.layerName);
        }
        else
        {
            th.layer = candidate.sectors[static_cast<std::size_t>(th.sector)].layer;
        }

        const TVector wp = localToWorldPoint(mountFrame, { pt.thing.x, pt.thing.y, pt.thing.z });
        th.x = wp.x;
        th.y = wp.y;
        th.z = wp.z;
        localToWorldOrientation(
            mountFrame,
            pt.thing.pch, pt.thing.yaw, pt.thing.rol,
            th.pch, th.yaw, th.rol);
        transformThingValuesLocalToWorld(mountFrame, th.values);
        thingSyncNumFrames(th);

        mountedThingIndices.push_back(static_cast<std::int32_t>(candidate.things.size() - 1u));
    }

    // 9. Clone and append PlacedCogs, remapping all Sector/Surface/Thing/COG indices!
    const std::int32_t cogBase = static_cast<std::int32_t>(candidate.cogs.size());
    std::vector<std::int32_t> mountedCogIndices{};
    mountedCogIndices.reserve(preset.cogs.size());
    for ( std::size_t i = 0; i < preset.cogs.size(); ++i )
    {
        const auto& pc = preset.cogs[i];
        Cog& cloned = candidate.newCog();
        cloned.name = pc.scriptName;
        cloned.values.reserve(pc.params.size());

        for ( const auto& p : pc.params )
        {
            CogValue cv = p.rawValue;
            if ( cv.cogType == CogType::sec )
            {
                const std::int32_t mapped = (p.localSector >= 0
                    && static_cast<std::size_t>(p.localSector) < mountedSectorIndices.size())
                    ? mountedSectorIndices[static_cast<std::size_t>(p.localSector)]
                    : -1;
                cv.type = ValueType::ptr;
                cv.intValue = mapped;
                cv.stringValue = std::to_string(mapped);
            }
            else if ( cv.cogType == CogType::surface )
            {
                std::int32_t mapped = -1;
                if ( p.localSurface.sector >= 0
                    && static_cast<std::size_t>(p.localSurface.sector) < mountedSectorIndices.size()
                    && p.localSurface.surface >= 0 )
                {
                    const std::int32_t dstSec = mountedSectorIndices[static_cast<std::size_t>(p.localSurface.sector)];
                    mapped = candidate.getGlobalSurfaceNumber(dstSec, p.localSurface.surface);
                }
                cv.type = ValueType::ptr;
                cv.intValue = mapped;
                cv.stringValue = std::to_string(mapped);
            }
            else if ( cv.cogType == CogType::thing )
            {
                const std::int32_t mapped = (p.localThing >= 0
                    && static_cast<std::size_t>(p.localThing) < mountedThingIndices.size())
                    ? mountedThingIndices[static_cast<std::size_t>(p.localThing)]
                    : -1;
                cv.type = ValueType::ptr;
                cv.intValue = mapped;
                cv.stringValue = std::to_string(mapped);
            }
            else if ( cv.cogType == CogType::cog )
            {
                const std::int32_t mapped = (p.localCog >= 0
                    && static_cast<std::size_t>(p.localCog) < preset.cogs.size())
                    ? (cogBase + p.localCog)
                    : -1;
                cv.type = ValueType::ptr;
                cv.intValue = mapped;
                cv.stringValue = std::to_string(mapped);
            }
            cloned.values.push_back(std::move(cv));
        }
        mountedCogIndices.push_back(static_cast<std::int32_t>(candidate.cogs.size() - 1u));
    }

    // Commit templates & candidate Level!
    for ( const auto& tpl : preset.templates )
    {
        if ( templates.find(tpl.name) == nullptr )
        {
            templates.addOrUpdate(tpl, false);
        }
    }
    level = std::move(candidate);

    receipt.ok = true;
    receipt.targetPortal = finalTargetPortal;
    receipt.mountedPortal = finalMountedPortal;
    receipt.mountedSectors = std::move(mountedSectorIndices);
    receipt.mountedThings = std::move(mountedThingIndices);
    receipt.mountedCogs = std::move(mountedCogIndices);
    receipt.provisionedFiles = std::move(writtenFiles);
    return receipt;
}

} // namespace sed::level
