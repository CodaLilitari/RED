#include "sed/level/surface_texture_bake.hpp"

#include "sed/level/engine_profile.hpp"
#include "sed/level/geometry.hpp"
#include "sed/text.hpp"
#include "sed/update/updater.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstring>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <unordered_map>

namespace sed::level
{
namespace
{

bool isValidRgbaImage(const assets::RgbaImage& img) noexcept
{
    return img.width >= 1 && img.height >= 1
        && img.rgba.size() == static_cast<std::size_t>(img.width) * static_cast<std::size_t>(img.height) * 4u;
}

bool isPowerOfTwoInRange(const std::int32_t v, const std::int32_t lo, const std::int32_t hi) noexcept
{
    return v >= lo && v <= hi && std::has_single_bit(static_cast<unsigned>(v));
}

std::int32_t choosePowerOfTwo(const double span, const std::int32_t maxRes) noexcept
{
    const std::int32_t cap = std::clamp(maxRes, 8, 1024);
    std::int32_t best = 8;
    while ( best * 2 <= cap && static_cast<double>(best) * 1.41421356 < span )
    {
        best *= 2;
    }
    return best;
}

std::array<std::uint8_t, 4> sampleWrappedNearest(
    const assets::RgbaImage& img,
    const double texelU,
    const double texelV) noexcept
{
    int ix = static_cast<int>(std::floor(texelU)) % img.width;
    if ( ix < 0 )
    {
        ix += img.width;
    }
    int iy = static_cast<int>(std::floor(texelV)) % img.height;
    if ( iy < 0 )
    {
        iy += img.height;
    }
    const std::size_t off = (static_cast<std::size_t>(iy) * static_cast<std::size_t>(img.width)
        + static_cast<std::size_t>(ix)) * 4u;
    return { img.rgba[off], img.rgba[off + 1u], img.rgba[off + 2u], img.rgba[off + 3u] };
}

void computeSurfaceOrthonormalFrame(const TVector& unitNormal, TVector& tU, TVector& tV) noexcept
{
    if ( std::abs(unitNormal.z) > 0.7071067811865475 )
    {
        tU = TVector{ 1.0, 0.0, 0.0 } - unitNormal.Scaled(unitNormal.x);
    }
    else
    {
        tU = TVector{ -unitNormal.y, unitNormal.x, 0.0 };
    }
    if ( tU.Normalize() <= 1e-12 )
    {
        tU = TVector{ 0.0, 1.0, 0.0 } - unitNormal.Scaled(unitNormal.y);
        (void)tU.Normalize();
    }
    tV = unitNormal.Cross(tU);
    (void)tV.Normalize();
}

std::int32_t ensureMaterialSlot(Level& level, const std::string& matName)
{
    for ( std::size_t i = 0; i < level.materials.size(); ++i )
    {
        if ( sed::text::iequalsAscii(level.materials[i], matName) )
        {
            return static_cast<std::int32_t>(i);
        }
    }
    level.materials.push_back(matName);
    return static_cast<std::int32_t>(level.materials.size() - 1u);
}

void putLe32(std::vector<std::byte>& out, const std::int32_t value)
{
    const auto u = static_cast<std::uint32_t>(value);
    out.push_back(static_cast<std::byte>(u & 0xFFu));
    out.push_back(static_cast<std::byte>((u >> 8u) & 0xFFu));
    out.push_back(static_cast<std::byte>((u >> 16u) & 0xFFu));
    out.push_back(static_cast<std::byte>((u >> 24u) & 0xFFu));
}

void putLeU64(std::vector<std::byte>& out, const std::uint64_t value)
{
    for ( int s = 0; s < 64; s += 8 )
    {
        out.push_back(static_cast<std::byte>((value >> s) & 0xFFu));
    }
}

void putLeFloat(std::vector<std::byte>& out, const float value)
{
    const auto bits = std::bit_cast<std::uint32_t>(value);
    putLe32(out, static_cast<std::int32_t>(bits));
}

void putString(std::vector<std::byte>& out, const std::string_view s)
{
    putLe32(out, static_cast<std::int32_t>(s.size()));
    for ( const char ch : s )
    {
        out.push_back(static_cast<std::byte>(static_cast<unsigned char>(ch)));
    }
}

bool readLe32(std::span<const std::byte> in, std::size_t& pos, std::int32_t& out) noexcept
{
    if ( pos + 4u > in.size() )
    {
        return false;
    }
    const std::uint32_t u = static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(in[pos]))
        | (static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(in[pos + 1u])) << 8u)
        | (static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(in[pos + 2u])) << 16u)
        | (static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(in[pos + 3u])) << 24u);
    pos += 4u;
    out = static_cast<std::int32_t>(u);
    return true;
}

bool readLeU64(std::span<const std::byte> in, std::size_t& pos, std::uint64_t& out) noexcept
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
    out = u;
    return true;
}

bool readLeFloat(std::span<const std::byte> in, std::size_t& pos, float& out) noexcept
{
    std::int32_t bits = 0;
    if ( !readLe32(in, pos, bits) )
    {
        return false;
    }
    out = std::bit_cast<float>(static_cast<std::uint32_t>(bits));
    return std::isfinite(out);
}

bool readString(std::span<const std::byte> in, std::size_t& pos, std::string& out)
{
    std::int32_t len = 0;
    if ( !readLe32(in, pos, len) || len < 0 || static_cast<std::size_t>(len) > in.size() - pos )
    {
        return false;
    }
    out.resize(static_cast<std::size_t>(len));
    for ( std::size_t i = 0; i < static_cast<std::size_t>(len); ++i )
    {
        out[i] = static_cast<char>(std::to_integer<std::uint8_t>(in[pos + i]));
    }
    pos += static_cast<std::size_t>(len);
    return true;
}

/**
 * Encodes an RGB565 MAT up to 2048x2048. Uses buildRgb565Mat directly for <= 1024,
 * and writes the identical MAT 0x32 5:6:5 binary layout with 4 box-filtered mips at 2048.
 */
std::vector<std::byte> encodeRgb565MatUpTo2048(
    const assets::RgbaImage& cel,
    const std::int32_t requestedMipmaps,
    const bool neutralGreys,
    std::int32_t& storedMipsOut)
{
    if ( cel.width <= 1024 && cel.height <= 1024 )
    {
        assets::Rgb565MatOptions opts{};
        opts.mipmaps = std::clamp(requestedMipmaps, 1, assets::kRetailMatMipLevels);
        opts.neutralGreys = neutralGreys;
        const assets::Rgb565MatResult built = assets::buildRgb565Mat({ cel }, opts);
        storedMipsOut = built.report.mipmaps;
        const auto span = std::as_bytes(std::span<const char>(built.bytes.data(), built.bytes.size()));
        return std::vector<std::byte>(span.begin(), span.end());
    }

    const int width = cel.width;
    const int height = cel.height;
    const int maxMips = std::bit_width(static_cast<unsigned>(std::min(width, height))) - 3;
    const int mipmaps = std::clamp(requestedMipmaps, 1, std::max(1, std::min(maxMips, assets::kRetailMatMipLevels)));
    storedMipsOut = mipmaps;

    std::size_t pixelsTotal = 0;
    for ( int m = 0; m < mipmaps; ++m )
    {
        pixelsTotal += static_cast<std::size_t>(width >> m) * static_cast<std::size_t>(height >> m);
    }

    std::vector<std::byte> out;
    out.reserve(76u + 40u + 24u + 2u * pixelsTotal);
    for ( const char ch : { 'M', 'A', 'T', ' ' } )
    {
        out.push_back(static_cast<std::byte>(static_cast<unsigned char>(ch)));
    }
    putLe32(out, 0x32);
    putLe32(out, 2);
    putLe32(out, 1);
    putLe32(out, 1);
    for ( const std::int32_t word : { 1, 16, 5, 6, 5, 11, 5, 0, 3, 2, 3, 0, 0, 0 } )
    {
        putLe32(out, word);
    }
    // 40-byte MatTextureHeaderRaw
    putLe32(out, 8);
    putLe32(out, 0);
    for ( int i = 0; i < 4; ++i )
    {
        putLe32(out, 0x3F800000);
    }
    putLe32(out, 0);
    putLe32(out, 0);
    putLe32(out, static_cast<std::int32_t>(0xBFF78482u));
    putLe32(out, 0);

    // 24-byte MatTextureDataRaw
    putLe32(out, width);
    putLe32(out, height);
    putLe32(out, 0);
    putLe32(out, 0);
    putLe32(out, 0);
    putLe32(out, mipmaps);

    struct Rgbf { float r, g, b; };
    std::vector<Rgbf> level(static_cast<std::size_t>(width) * static_cast<std::size_t>(height));
    for ( std::size_t i = 0; i < level.size(); ++i )
    {
        level[i] = {
            static_cast<float>(cel.rgba[i * 4u]),
            static_cast<float>(cel.rgba[i * 4u + 1u]),
            static_cast<float>(cel.rgba[i * 4u + 2u]),
        };
    }

    const auto decode5 = [](const unsigned v) { return static_cast<int>((v * 255u + 15u) / 31u); };
    const auto decode6 = [](const unsigned v) { return static_cast<int>((v * 255u + 31u) / 63u); };
    const auto quantize = [](const float v, const unsigned maxVal)
    {
        return static_cast<unsigned>(std::clamp(std::lround(v * static_cast<float>(maxVal) / 255.0f),
            0L, static_cast<long>(maxVal)));
    };
    const auto neutralGreen = [&](const unsigned rb)
    {
        const unsigned lo = std::min(2u * rb, 63u);
        const unsigned hi = std::min(2u * rb + 1u, 63u);
        const int target = decode5(rb);
        return std::abs(decode6(hi) - target) < std::abs(decode6(lo) - target) ? hi : lo;
    };

    int lw = width;
    int lh = height;
    for ( int m = 0; m < mipmaps; ++m )
    {
        for ( const Rgbf& px : level )
        {
            const unsigned r5 = quantize(px.r, 31u);
            unsigned g6 = quantize(px.g, 63u);
            const unsigned b5 = quantize(px.b, 31u);
            if ( neutralGreys && px.r == px.g && px.g == px.b && r5 == b5 )
            {
                g6 = neutralGreen(r5);
            }
            const unsigned packed = (r5 << 11u) | (g6 << 5u) | b5;
            out.push_back(static_cast<std::byte>(packed & 0xFFu));
            out.push_back(static_cast<std::byte>((packed >> 8u) & 0xFFu));
        }
        if ( m + 1 < mipmaps )
        {
            const int nw = lw / 2;
            const int nh = lh / 2;
            std::vector<Rgbf> next(static_cast<std::size_t>(nw) * static_cast<std::size_t>(nh));
            for ( int y = 0; y < nh; ++y )
            {
                for ( int x = 0; x < nw; ++x )
                {
                    Rgbf sum{};
                    for ( int dy = 0; dy < 2; ++dy )
                    {
                        for ( int dx = 0; dx < 2; ++dx )
                        {
                            const Rgbf& p = level[static_cast<std::size_t>((y * 2 + dy) * lw + x * 2 + dx)];
                            sum.r += p.r;
                            sum.g += p.g;
                            sum.b += p.b;
                        }
                    }
                    next[static_cast<std::size_t>(y * nw + x)] = { sum.r * 0.25f, sum.g * 0.25f, sum.b * 0.25f };
                }
            }
            level = std::move(next);
            lw = nw;
            lh = nh;
        }
    }
    return out;
}

} // namespace

std::optional<assets::SedOptionalSection> makeSedSurfaceBakeSection(
    const std::span<const SurfaceTiledUvBackup> backups)
{
    if ( backups.empty() )
    {
        return std::nullopt;
    }
    std::vector<std::byte> payload;
    putLe32(payload, 1); // version 1
    putLe32(payload, static_cast<std::int32_t>(backups.size()));
    for ( const auto& b : backups )
    {
        putLe32(payload, b.target.sector);
        putLe32(payload, b.target.surface);
        putLeU64(payload, b.logicalId);
        putString(payload, b.originalMaterial);
        putLe32(payload, b.originalNMat);
        putLeFloat(payload, b.originalUScale);
        putLeFloat(payload, b.originalVScale);
        putLe32(payload, static_cast<std::int32_t>(b.uvCoordinateSpace));
        putLe32(payload, static_cast<std::int32_t>(b.originalTexVertices.size()));
        for ( const auto& tv : b.originalTexVertices )
        {
            putLeFloat(payload, tv.u);
            putLeFloat(payload, tv.v);
            putLeFloat(payload, tv.color.r);
            putLeFloat(payload, tv.color.g);
            putLeFloat(payload, tv.color.b);
            putLeFloat(payload, tv.color.a);
        }
    }
    assets::SedOptionalSection sec{};
    sec.type = SedSurfaceBakeSectionType;
    sec.payload = std::move(payload);
    return sec;
}

std::vector<SurfaceTiledUvBackup> readSedSurfaceBakeBackups(
    const std::span<const assets::SedOptionalSection> sections)
{
    std::vector<SurfaceTiledUvBackup> out;
    for ( const auto& sec : sections )
    {
        if ( sec.type != SedSurfaceBakeSectionType )
        {
            continue;
        }
        std::size_t pos = 0;
        std::int32_t version = 0;
        std::int32_t count = 0;
        if ( !readLe32(sec.payload, pos, version) || version != 1
            || !readLe32(sec.payload, pos, count) || count < 0 || count > 65536 )
        {
            return {};
        }
        for ( std::int32_t i = 0; i < count; ++i )
        {
            SurfaceTiledUvBackup b{};
            std::int32_t spaceRaw = 0;
            std::int32_t tvCount = 0;
            if ( !readLe32(sec.payload, pos, b.target.sector)
                || !readLe32(sec.payload, pos, b.target.surface)
                || !readLeU64(sec.payload, pos, b.logicalId)
                || !readString(sec.payload, pos, b.originalMaterial)
                || !readLe32(sec.payload, pos, b.originalNMat)
                || !readLeFloat(sec.payload, pos, b.originalUScale)
                || !readLeFloat(sec.payload, pos, b.originalVScale)
                || !readLe32(sec.payload, pos, spaceRaw)
                || !readLe32(sec.payload, pos, tvCount)
                || tvCount < 0 || tvCount > 256 )
            {
                return {};
            }
            b.uvCoordinateSpace = spaceRaw == static_cast<std::int32_t>(UvCoordinateSpace::TexturePixels)
                ? UvCoordinateSpace::TexturePixels
                : UvCoordinateSpace::Normalized;
            b.originalTexVertices.resize(static_cast<std::size_t>(tvCount));
            for ( std::int32_t k = 0; k < tvCount; ++k )
            {
                TexVertex& tv = b.originalTexVertices[static_cast<std::size_t>(k)];
                if ( !readLeFloat(sec.payload, pos, tv.u)
                    || !readLeFloat(sec.payload, pos, tv.v)
                    || !readLeFloat(sec.payload, pos, tv.color.r)
                    || !readLeFloat(sec.payload, pos, tv.color.g)
                    || !readLeFloat(sec.payload, pos, tv.color.b)
                    || !readLeFloat(sec.payload, pos, tv.color.a) )
                {
                    return {};
                }
            }
            out.push_back(std::move(b));
        }
    }
    return out;
}

SurfaceTextureBakeResult levelStampSurfaceDecal(
    Level& level,
    const SurfaceRef target,
    const DecalStampOptions& options,
    const MaterialImageResolver& resolver)
{
    SurfaceTextureBakeResult res{};

    if ( target.sector < 0 || static_cast<std::size_t>(target.sector) >= level.sectors.size() )
    {
        res.error = "Target sector index is out of range.";
        return res;
    }
    Sector& sector = level.sectors[static_cast<std::size_t>(target.sector)];
    if ( target.surface < 0 || static_cast<std::size_t>(target.surface) >= sector.surfaces.size() )
    {
        res.error = "Target surface index is out of range.";
        return res;
    }
    Surface& surface = sector.surfaces[static_cast<std::size_t>(target.surface)];
    if ( surface.vertices.size() < 3 || surface.texVertices.size() != surface.vertices.size() )
    {
        res.error = "Target surface must have at least 3 corners with matching UV vertices.";
        return res;
    }
    if ( !resolver )
    {
        res.error = "MaterialImageResolver is required to sample base and brush materials.";
        return res;
    }

    if ( options.overrideWidth != 0 && !isPowerOfTwoInRange(options.overrideWidth, 8, 1024) )
    {
        res.error = "overrideWidth must be 0 or a power of two in [8, 1024].";
        return res;
    }
    if ( options.overrideHeight != 0 && !isPowerOfTwoInRange(options.overrideHeight, 8, 1024) )
    {
        res.error = "overrideHeight must be 0 or a power of two in [8, 1024].";
        return res;
    }
    if ( options.mipmaps < 1 || options.mipmaps > assets::kRetailMatMipLevels )
    {
        res.error = "mipmaps must be between 1 and 4.";
        return res;
    }

    for ( const auto& d : options.decals )
    {
        if ( !isValidRgbaImage(d.image)
            || !std::isfinite(d.widthJku) || !(d.widthJku > 0.0)
            || !std::isfinite(d.heightJku) || !(d.heightJku > 0.0)
            || !std::isfinite(d.rotationDeg) || !std::isfinite(d.opacity) )
        {
            res.error = "Projected decal has invalid RGBA image dimensions or non-positive JKU size.";
            return res;
        }
    }
    for ( const auto& s : options.strokes )
    {
        if ( !std::isfinite(s.radiusJku) || !(s.radiusJku > 0.0)
            || !std::isfinite(s.strength) || s.strength < 0.0 || s.strength > 1.0 )
        {
            res.error = "Radial brush stroke requires positive radiusJku and strength in [0, 1].";
            return res;
        }
    }

    // Determine source tiled backup (either priorBackup from an earlier pass or current surface state).
    SurfaceTiledUvBackup backup{};
    if ( options.priorBackup.has_value()
        && options.priorBackup->originalTexVertices.size() == surface.vertices.size() )
    {
        backup = *options.priorBackup;
        backup.target = target;
    }
    else
    {
        if ( surface.logicalId == 0 )
        {
            surface.logicalId = level.allocateLogicalId();
        }
        backup.target = target;
        backup.logicalId = surface.logicalId;
        backup.originalMaterial = surface.material;
        if ( backup.originalMaterial.empty()
            && surface.nMat >= 0
            && static_cast<std::size_t>(surface.nMat) < level.materials.size() )
        {
            backup.originalMaterial = level.materials[static_cast<std::size_t>(surface.nMat)];
        }
        backup.originalNMat = surface.nMat;
        backup.originalUScale = surface.uScale;
        backup.originalVScale = surface.vScale;
        backup.uvCoordinateSpace = level.uvCoordinateSpace;
        backup.originalTexVertices = surface.texVertices;
    }

    const std::string baseMatName = backup.originalMaterial.empty() ? "dflt.mat" : backup.originalMaterial;
    const auto baseImgOpt = resolver(baseMatName);
    if ( !baseImgOpt.has_value() || !isValidRgbaImage(*baseImgOpt) )
    {
        res.error = "Failed to resolve base material image for '" + baseMatName + "'.";
        return res;
    }
    const assets::RgbaImage& baseImg = *baseImgOpt;

    // Pre-resolve any secondary brush materials before mutating anything.
    std::unordered_map<std::string, assets::RgbaImage> brushImages{};
    for ( const auto& s : options.strokes )
    {
        if ( !s.brushMaterial.empty() && !brushImages.contains(s.brushMaterial) )
        {
            const auto bImg = resolver(s.brushMaterial);
            if ( !bImg.has_value() || !isValidRgbaImage(*bImg) )
            {
                res.error = "Failed to resolve brush material image for '" + s.brushMaterial + "'.";
                return res;
            }
            brushImages.emplace(s.brushMaterial, *bImg);
        }
    }

    // Gather 3D corner positions and surface normal.
    const std::size_t cornerCount = surface.vertices.size();
    std::vector<TVector> cornerPts(cornerCount);
    for ( std::size_t i = 0; i < cornerCount; ++i )
    {
        const std::int32_t vIdx = surface.vertices[i];
        if ( vIdx < 0 || static_cast<std::size_t>(vIdx) >= sector.vertices.size() )
        {
            res.error = "Surface references an out-of-range sector vertex.";
            return res;
        }
        const Vertex& v = sector.vertices[static_cast<std::size_t>(vIdx)];
        cornerPts[i] = { v.x, v.y, v.z };
    }

    TVector normal = surfaceCalcNormalNewell(sector, surface);
    if ( normal.Normalize() <= 1e-9 )
    {
        res.error = "Target surface has degenerate normal.";
        return res;
    }

    TVector tU{}, tV{};
    computeSurfaceOrthonormalFrame(normal, tU, tV);

    // Express original tiled UVs in base-material pixel units (U_k, V_k).
    std::vector<double> pixU(cornerCount);
    std::vector<double> pixV(cornerCount);
    for ( std::size_t i = 0; i < cornerCount; ++i )
    {
        const TexVertex& tv = backup.originalTexVertices[i];
        if ( backup.uvCoordinateSpace == UvCoordinateSpace::TexturePixels )
        {
            pixU[i] = static_cast<double>(tv.u);
            pixV[i] = static_cast<double>(tv.v);
        }
        else
        {
            pixU[i] = static_cast<double>(tv.u) * static_cast<double>(baseImg.width);
            pixV[i] = static_cast<double>(tv.v) * static_cast<double>(baseImg.height);
        }
    }

    double minU = *std::min_element(pixU.begin(), pixU.end());
    double maxU = *std::max_element(pixU.begin(), pixU.end());
    double minV = *std::min_element(pixV.begin(), pixV.end());
    double maxV = *std::max_element(pixV.begin(), pixV.end());

    // Fallback to clean planar world projection if the surface had collapsed UVs.
    const double ppu = std::max(1.0, levelPixelPerUnit(level));
    if ( !(maxU - minU > 1e-5) || !(maxV - minV > 1e-5) )
    {
        for ( std::size_t i = 0; i < cornerCount; ++i )
        {
            pixU[i] = cornerPts[i].Dot(tU) * ppu;
            pixV[i] = cornerPts[i].Dot(tV) * ppu;
        }
        minU = *std::min_element(pixU.begin(), pixU.end());
        maxU = *std::max_element(pixU.begin(), pixU.end());
        minV = *std::min_element(pixV.begin(), pixV.end());
        maxV = *std::max_element(pixV.begin(), pixV.end());
    }

    const double spanU = std::max(1e-3, maxU - minU);
    const double spanV = std::max(1e-3, maxV - minV);

    // JK and MotS engines that take MATs over 256 pixels cover a side with at most 256 units.
    const assets::MatUnitRule matUnitRule = matUnitRuleFor(level.kind, assets::MatUnitRule::atMost256);
    const double basePixelsPerUnitU = assets::matPixelsPerUnit(baseImg.width, matUnitRule);
    const double basePixelsPerUnitV = assets::matPixelsPerUnit(baseImg.height, matUnitRule);

    const std::int32_t outW = options.overrideWidth > 0
        ? options.overrideWidth
        : choosePowerOfTwo(spanU * basePixelsPerUnitU, options.maxResolution);
    const std::int32_t outH = options.overrideHeight > 0
        ? options.overrideHeight
        : choosePowerOfTwo(spanV * basePixelsPerUnitV, options.maxResolution);

    // Solve affine Jacobian dP/dU, dP/dV from the largest-area UV triangle on the polygon.
    TVector dPdU = tU.Scaled(1.0 / ppu);
    TVector dPdV = tV.Scaled(1.0 / ppu);
    double bestDet = 0.0;
    for ( std::size_t i = 1; i + 1 < cornerCount; ++i )
    {
        for ( std::size_t j = i + 1; j < cornerCount; ++j )
        {
            const double du1 = pixU[i] - pixU[0];
            const double dv1 = pixV[i] - pixV[0];
            const double du2 = pixU[j] - pixU[0];
            const double dv2 = pixV[j] - pixV[0];
            const double det = du1 * dv2 - dv1 * du2;
            if ( std::abs(det) > std::abs(bestDet) )
            {
                bestDet = det;
                const TVector dp1 = cornerPts[i] - cornerPts[0];
                const TVector dp2 = cornerPts[j] - cornerPts[0];
                const double invDet = 1.0 / det;
                dPdU = (dp1.Scaled(dv2) - dp2.Scaled(dv1)).Scaled(invDet);
                dPdV = (dp2.Scaled(du1) - dp1.Scaled(du2)).Scaled(invDet);
            }
        }
    }

    assets::RgbaImage composite{};
    composite.width = outW;
    composite.height = outH;
    composite.rgba.resize(static_cast<std::size_t>(outW) * static_cast<std::size_t>(outH) * 4u, 255u);

    // Precompute decal projection bases on the surface plane.
    struct PreparedDecal
    {
        const ProjectedSurfaceDecal* src{};
        TVector centerOnPlane{};
        TVector axisU{};
        TVector axisV{};
        double opacity{};
    };
    std::vector<PreparedDecal> preparedDecals{};
    preparedDecals.reserve(options.decals.size());
    for ( const auto& d : options.decals )
    {
        PreparedDecal pd{};
        pd.src = &d;
        pd.centerOnPlane = d.worldCenter - normal.Scaled(normal.Dot(d.worldCenter - cornerPts[0]));
        const double rad = DegToRad(d.rotationDeg);
        const double c = std::cos(rad);
        const double s = std::sin(rad);
        pd.axisU = tU.Scaled(c) + tV.Scaled(s);
        pd.axisV = tV.Scaled(c) - tU.Scaled(s);
        pd.opacity = std::clamp(d.opacity, 0.0, 1.0);
        preparedDecals.push_back(pd);
    }

    struct PreparedStroke
    {
        const RadialBrushStroke* src{};
        TVector centerOnPlane{};
        const assets::RgbaImage* brushImg{ nullptr };
    };
    std::vector<PreparedStroke> preparedStrokes{};
    preparedStrokes.reserve(options.strokes.size());
    for ( const auto& s : options.strokes )
    {
        PreparedStroke ps{};
        ps.src = &s;
        ps.centerOnPlane = s.worldCenter - normal.Scaled(normal.Dot(s.worldCenter - cornerPts[0]));
        if ( !s.brushMaterial.empty() )
        {
            ps.brushImg = &brushImages.at(s.brushMaterial);
        }
        preparedStrokes.push_back(ps);
    }

    for ( std::int32_t y = 0; y < outH; ++y )
    {
        const double t = (static_cast<double>(y) + 0.5) / static_cast<double>(outH);
        const double uV = minV + t * spanV;
        for ( std::int32_t x = 0; x < outW; ++x )
        {
            const double s = (static_cast<double>(x) + 0.5) / static_cast<double>(outW);
            const double uU = minU + s * spanU;

            const auto basePx = sampleWrappedNearest(
                baseImg, uU * basePixelsPerUnitU, uV * basePixelsPerUnitV);
            double r = static_cast<double>(basePx[0]);
            double g = static_cast<double>(basePx[1]);
            double b = static_cast<double>(basePx[2]);

            const TVector worldPos = cornerPts[0]
                + dPdU.Scaled(uU - pixU[0])
                + dPdV.Scaled(uV - pixV[0]);

            // Alpha-blend projected decals in order.
            for ( const auto& pd : preparedDecals )
            {
                if ( pd.opacity <= 0.0 )
                {
                    continue;
                }
                const TVector rel = worldPos - pd.centerOnPlane;
                const double du = rel.Dot(pd.axisU) / pd.src->widthJku + 0.5;
                const double dv = rel.Dot(pd.axisV) / pd.src->heightJku + 0.5;
                if ( du < 0.0 || du >= 1.0 || dv < 0.0 || dv >= 1.0 )
                {
                    continue;
                }
                const int dx = std::clamp(
                    static_cast<int>(std::floor(du * static_cast<double>(pd.src->image.width))),
                    0, pd.src->image.width - 1);
                const int dy = std::clamp(
                    static_cast<int>(std::floor(dv * static_cast<double>(pd.src->image.height))),
                    0, pd.src->image.height - 1);
                const std::size_t dOff = (static_cast<std::size_t>(dy) * static_cast<std::size_t>(pd.src->image.width)
                    + static_cast<std::size_t>(dx)) * 4u;
                const std::uint8_t dr = pd.src->image.rgba[dOff];
                const std::uint8_t dg = pd.src->image.rgba[dOff + 1u];
                const std::uint8_t db = pd.src->image.rgba[dOff + 2u];
                const std::uint8_t da = pd.src->image.rgba[dOff + 3u];
                if ( pd.src->colorKeyBlack && dr == 0u && dg == 0u && db == 0u )
                {
                    continue;
                }
                const double alpha = (static_cast<double>(da) / 255.0) * pd.opacity;
                if ( alpha <= 0.0 )
                {
                    continue;
                }
                r = r * (1.0 - alpha) + static_cast<double>(dr) * alpha;
                g = g * (1.0 - alpha) + static_cast<double>(dg) * alpha;
                b = b * (1.0 - alpha) + static_cast<double>(db) * alpha;
            }

            // Soft-falloff radial paint strokes.
            for ( const auto& ps : preparedStrokes )
            {
                const double dist = (worldPos - ps.centerOnPlane).Length();
                if ( dist >= ps.src->radiusJku )
                {
                    continue;
                }
                const double q = dist / ps.src->radiusJku;
                const double falloff = (1.0 - q * q) * (1.0 - q * q);
                const double w = ps.src->strength * falloff;
                if ( w <= 0.0 )
                {
                    continue;
                }
                double sr = static_cast<double>(ps.src->rgb[0]);
                double sg = static_cast<double>(ps.src->rgb[1]);
                double sb = static_cast<double>(ps.src->rgb[2]);
                if ( ps.brushImg != nullptr )
                {
                    const double bDensity = ps.src->brushPixelsPerJku > 0.0 ? ps.src->brushPixelsPerJku : ppu;
                    const auto bPx = sampleWrappedNearest(
                        *ps.brushImg,
                        worldPos.Dot(tU) * bDensity,
                        worldPos.Dot(tV) * bDensity);
                    sr = static_cast<double>(bPx[0]);
                    sg = static_cast<double>(bPx[1]);
                    sb = static_cast<double>(bPx[2]);
                }
                r = r * (1.0 - w) + sr * w;
                g = g * (1.0 - w) + sg * w;
                b = b * (1.0 - w) + sb * w;
            }

            const std::size_t outOff = (static_cast<std::size_t>(y) * static_cast<std::size_t>(outW)
                + static_cast<std::size_t>(x)) * 4u;
            composite.rgba[outOff]      = static_cast<std::uint8_t>(std::clamp(std::lround(r), 0L, 255L));
            composite.rgba[outOff + 1u] = static_cast<std::uint8_t>(std::clamp(std::lround(g), 0L, 255L));
            composite.rgba[outOff + 2u] = static_cast<std::uint8_t>(std::clamp(std::lround(b), 0L, 255L));
            composite.rgba[outOff + 3u] = 255u;
        }
    }

    // Encode RGB565 MAT with mipmaps via mat_write.hpp.
    assets::Rgb565MatOptions matOpts{};
    matOpts.mipmaps = options.mipmaps;
    matOpts.neutralGreys = options.neutralGreys;
    assets::Rgb565MatResult builtMat{};
    try
    {
        builtMat = assets::buildRgb565Mat({ composite }, matOpts);
    }
    catch ( const std::exception& ex )
    {
        res.error = std::string("Failed to encode RGB565 MAT: ") + ex.what();
        return res;
    }

    const std::string sha = sed::update::sha256Hex(builtMat.bytes);
    std::string prefix = options.outputMaterialPrefix.empty() ? "rbk_" : sed::text::lowerAscii(options.outputMaterialPrefix);
    for ( char& ch : prefix )
    {
        if ( !(std::isalnum(static_cast<unsigned char>(ch)) || ch == '_' || ch == '-') )
        {
            ch = '_';
        }
    }
    if ( prefix.size() > 14u )
    {
        prefix.resize(14u);
    }
    const std::string bakedMatName = prefix + sha.substr(0, 12u) + ".mat";

    const auto byteSpan = std::as_bytes(std::span<const char>(builtMat.bytes.data(), builtMat.bytes.size()));
    std::vector<std::byte> matBytes(byteSpan.begin(), byteSpan.end());
    assets::MatFile parsedMat{};
    try
    {
        parsedMat = assets::MatFile::parse(matBytes);
    }
    catch ( const std::exception& ex )
    {
        res.error = std::string("Encoded RGB565 MAT failed parse validation: ") + ex.what();
        return res;
    }

    // The surface shows one copy of the result: min(side, 256) units, which JKL export reaches in a
    // normalized Level by multiplying with the full side.
    std::vector<TexVertex> texelUvs(cornerCount);
    std::vector<TexVertex> levelSpaceUvs(cornerCount);
    for ( std::size_t i = 0; i < cornerCount; ++i )
    {
        const double normU = (pixU[i] - minU) / spanU;
        const double normV = (pixV[i] - minV) / spanV;

        TexVertex texTv = surface.texVertices[i];
        texTv.u = static_cast<float>(normU * assets::matUnits(outW, matUnitRule));
        texTv.v = static_cast<float>(normV * assets::matUnits(outH, matUnitRule));
        texelUvs[i] = texTv;

        TexVertex lvlTv = surface.texVertices[i];
        if ( level.uvCoordinateSpace == UvCoordinateSpace::TexturePixels )
        {
            lvlTv.u = texTv.u;
            lvlTv.v = texTv.v;
        }
        else
        {
            lvlTv.u = static_cast<float>(normU / assets::matPixelsPerUnit(outW, matUnitRule));
            lvlTv.v = static_cast<float>(normV / assets::matPixelsPerUnit(outH, matUnitRule));
        }
        levelSpaceUvs[i] = lvlTv;
    }

    const std::int32_t matSlot = ensureMaterialSlot(level, bakedMatName);
    surface.material = bakedMatName;
    surface.nMat = matSlot;
    surface.uScale = 1.0f;
    surface.vScale = 1.0f;
    surface.texVertices = std::move(levelSpaceUvs);

    res.ok = true;
    res.bakedMaterialName = bakedMatName;
    res.matBytes = std::move(matBytes);
    res.parsedMat = std::move(parsedMat);
    res.compositeImage = std::move(composite);
    res.width = outW;
    res.height = outH;
    res.mipmaps = builtMat.report.mipmaps;
    res.remappedTexelUvs = std::move(texelUvs);
    res.uvBackup = backup;
    if ( const auto secOpt = makeSedSurfaceBakeSection(std::span<const SurfaceTiledUvBackup>(&res.uvBackup, 1u)) )
    {
        res.sedMetadataSection = *secOpt;
    }
    return res;
}

bool levelRestoreTiledSurfaceUv(
    Level& level,
    const SurfaceRef target,
    const SurfaceTiledUvBackup& backup,
    const std::string_view replacementMaterial)
{
    if ( target.sector < 0 || static_cast<std::size_t>(target.sector) >= level.sectors.size() )
    {
        return false;
    }
    Sector& sector = level.sectors[static_cast<std::size_t>(target.sector)];
    if ( target.surface < 0 || static_cast<std::size_t>(target.surface) >= sector.surfaces.size() )
    {
        return false;
    }
    Surface& surface = sector.surfaces[static_cast<std::size_t>(target.surface)];
    if ( backup.originalTexVertices.size() != surface.vertices.size() )
    {
        return false;
    }
    if ( backup.uvCoordinateSpace != level.uvCoordinateSpace )
    {
        return false;
    }

    // Restore original tiled UV coordinates while keeping any updated vertex light colors on the face.
    for ( std::size_t i = 0; i < surface.vertices.size(); ++i )
    {
        const ColorF currentLight = i < surface.texVertices.size()
            ? surface.texVertices[i].color
            : backup.originalTexVertices[i].color;
        surface.texVertices[i] = backup.originalTexVertices[i];
        surface.texVertices[i].color = currentLight;
    }

    surface.uScale = backup.originalUScale;
    surface.vScale = backup.originalVScale;

    const std::string matToApply = replacementMaterial.empty()
        ? backup.originalMaterial
        : std::string(replacementMaterial);
    if ( !matToApply.empty() )
    {
        surface.material = matToApply;
        surface.nMat = ensureMaterialSlot(level, matToApply);
    }
    else
    {
        surface.material.clear();
        surface.nMat = backup.originalNMat;
    }
    return true;
}

bool levelRestoreTiledSurfaceUv(
    Level& level,
    const SurfaceRef target,
    const std::span<const SurfaceTiledUvBackup> backups,
    const std::string_view replacementMaterial)
{
    if ( target.sector < 0 || static_cast<std::size_t>(target.sector) >= level.sectors.size() )
    {
        return false;
    }
    const Sector& sector = level.sectors[static_cast<std::size_t>(target.sector)];
    if ( target.surface < 0 || static_cast<std::size_t>(target.surface) >= sector.surfaces.size() )
    {
        return false;
    }
    const Surface& surface = sector.surfaces[static_cast<std::size_t>(target.surface)];

    for ( const auto& b : backups )
    {
        if ( b.target == target || (surface.logicalId != 0 && b.logicalId == surface.logicalId) )
        {
            return levelRestoreTiledSurfaceUv(level, target, b, replacementMaterial);
        }
    }
    return false;
}

TerrainAtlasBakeResult bakeMultiLayerTerrainAtlas(
    const TerrainParameters& parameters,
    const std::span<const TerrainPaintLayer> layers,
    const std::int32_t resolution)
{
    TerrainAtlasBakeResult res{};

    if ( parameters.columns < 1 || parameters.rows < 1
        || !std::isfinite(parameters.cellSize) || !(parameters.cellSize > 0.0)
        || parameters.heights.size() != static_cast<std::size_t>(parameters.columns) * static_cast<std::size_t>(parameters.rows) )
    {
        res.error = "Invalid TerrainParameters dimensions or height array.";
        return res;
    }
    if ( !isPowerOfTwoInRange(resolution, 8, 2048) )
    {
        res.error = "Terrain atlas resolution must be a power of two in [8, 2048].";
        return res;
    }
    if ( layers.empty() || layers.size() > 16u )
    {
        res.error = "Provide 1 to 16 TerrainPaintLayer entries.";
        return res;
    }

    const std::size_t nodeCols = static_cast<std::size_t>(parameters.columns) + 1u;
    const std::size_t nodeRows = static_cast<std::size_t>(parameters.rows) + 1u;
    const std::size_t expectedNodes = nodeCols * nodeRows;

    for ( const auto& layer : layers )
    {
        if ( !isValidRgbaImage(layer.texture) )
        {
            res.error = "Terrain paint layer '" + layer.name + "' has an invalid RGBA8 texture.";
            return res;
        }
        if ( !std::isfinite(layer.tilesPerCell) || !(layer.tilesPerCell > 0.0) )
        {
            res.error = "Terrain paint layer '" + layer.name + "' must have tilesPerCell > 0.";
            return res;
        }
        if ( layer.vertexWeights.size() != expectedNodes )
        {
            res.error = "Terrain paint layer '" + layer.name + "' vertexWeights size ("
                + std::to_string(layer.vertexWeights.size()) + ") does not match (columns + 1) * (rows + 1) ("
                + std::to_string(expectedNodes) + ").";
            return res;
        }
        for ( const double w : layer.vertexWeights )
        {
            if ( !std::isfinite(w) || w < 0.0 )
            {
                res.error = "Terrain paint layer '" + layer.name + "' has negative or non-finite vertex weight.";
                return res;
            }
        }
    }

    assets::RgbaImage atlas{};
    atlas.width = resolution;
    atlas.height = resolution;
    atlas.rgba.resize(static_cast<std::size_t>(resolution) * static_cast<std::size_t>(resolution) * 4u, 255u);

    const double colsD = static_cast<double>(parameters.columns);
    const double rowsD = static_cast<double>(parameters.rows);
    std::vector<double> weights(layers.size(), 0.0);

    for ( std::int32_t py = 0; py < resolution; ++py )
    {
        const double vNorm = (static_cast<double>(py) + 0.5) / static_cast<double>(resolution);
        const double gridY = std::clamp(vNorm * rowsD, 0.0, rowsD);
        const std::size_t cellR = std::min(
            static_cast<std::size_t>(std::floor(gridY)),
            static_cast<std::size_t>(parameters.rows - 1));
        const double eta = std::clamp(gridY - static_cast<double>(cellR), 0.0, 1.0);

        for ( std::int32_t px = 0; px < resolution; ++px )
        {
            const double uNorm = (static_cast<double>(px) + 0.5) / static_cast<double>(resolution);
            const double gridX = std::clamp(uNorm * colsD, 0.0, colsD);
            const std::size_t cellC = std::min(
                static_cast<std::size_t>(std::floor(gridX)),
                static_cast<std::size_t>(parameters.columns - 1));
            const double xi = std::clamp(gridX - static_cast<double>(cellC), 0.0, 1.0);

            // Exact barycentric interpolation matching terrain_water_tools.cpp cell triangulation:
            // Lower-right triangle (bl, br, tr) when xi >= eta; upper-left triangle (bl, tr, tl) when eta > xi.
            const std::size_t idxBl = cellR * nodeCols + cellC;
            const std::size_t idxBr = cellR * nodeCols + (cellC + 1u);
            const std::size_t idxTl = (cellR + 1u) * nodeCols + cellC;
            const std::size_t idxTr = (cellR + 1u) * nodeCols + (cellC + 1u);

            double wBl = 0.0, wBr = 0.0, wTl = 0.0, wTr = 0.0;
            if ( xi >= eta )
            {
                wBl = 1.0 - xi;
                wBr = xi - eta;
                wTr = eta;
            }
            else
            {
                wBl = 1.0 - eta;
                wTr = xi;
                wTl = eta - xi;
            }

            double weightSum = 0.0;
            for ( std::size_t k = 0; k < layers.size(); ++k )
            {
                const auto& vw = layers[k].vertexWeights;
                const double wk = std::max(0.0, wBl * vw[idxBl] + wBr * vw[idxBr] + wTl * vw[idxTl] + wTr * vw[idxTr]);
                weights[k] = wk;
                weightSum += wk;
            }

            double outR = 0.0, outG = 0.0, outB = 0.0;
            for ( std::size_t k = 0; k < layers.size(); ++k )
            {
                const double normW = weightSum > 1e-12 ? (weights[k] / weightSum) : (k == 0u ? 1.0 : 0.0);
                if ( normW <= 0.0 )
                {
                    continue;
                }
                const auto& tex = layers[k].texture;
                const double texU = gridX * layers[k].tilesPerCell * static_cast<double>(tex.width);
                const double texV = gridY * layers[k].tilesPerCell * static_cast<double>(tex.height);
                const auto sample = sampleWrappedNearest(tex, texU, texV);
                outR += normW * static_cast<double>(sample[0]);
                outG += normW * static_cast<double>(sample[1]);
                outB += normW * static_cast<double>(sample[2]);
            }

            const std::size_t outOff = (static_cast<std::size_t>(py) * static_cast<std::size_t>(resolution)
                + static_cast<std::size_t>(px)) * 4u;
            atlas.rgba[outOff]      = static_cast<std::uint8_t>(std::clamp(std::lround(outR), 0L, 255L));
            atlas.rgba[outOff + 1u] = static_cast<std::uint8_t>(std::clamp(std::lround(outG), 0L, 255L));
            atlas.rgba[outOff + 2u] = static_cast<std::uint8_t>(std::clamp(std::lround(outB), 0L, 255L));
            atlas.rgba[outOff + 3u] = 255u;
        }
    }

    std::int32_t storedMips = 0;
    std::vector<std::byte> matBytes{};
    try
    {
        matBytes = encodeRgb565MatUpTo2048(atlas, assets::kRetailMatMipLevels, false, storedMips);
        res.mat = assets::MatFile::parse(matBytes);
    }
    catch ( const std::exception& ex )
    {
        res.error = std::string("Failed to encode/parse terrain RGB565 MAT: ") + ex.what();
        return res;
    }

    res.ok = true;
    res.matBytes = std::move(matBytes);
    res.compositeImage = std::move(atlas);
    res.width = resolution;
    res.height = resolution;
    res.mipmaps = storedMips;
    return res;
}

} // namespace sed::level
