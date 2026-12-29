#include "sed/render/software_snapshot.hpp"
#include "sed/level/engine_profile.hpp"
#include "sed/text.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace sed::render
{

namespace
{

// Normalized texture coordinates; matches the Editor viewport ruler.
std::array<double, 3> uvRuler(double u, double v) noexcept
{
    u -= std::floor(u);
    v -= std::floor(v);
    const double x = u * 8.0;
    const double y = v * 8.0;
    if ( (v < 0.46 && std::abs(u - 0.10) < 0.016)
        || (v > 0.36 && std::abs(u - 0.10) < (0.50 - v) * 0.5) )
    {
        return {0.12, 0.86, 1.0};
    }
    if ( (u < 0.70 && std::abs(v - 0.10) < 0.016)
        || (u > 0.60 && std::abs(v - 0.10) < (0.74 - u) * 0.5) )
    {
        return {1.0, 0.48, 0.08};
    }
    if ( std::min(x - std::floor(x), y - std::floor(y)) < 0.06 )
    {
        return {0.74, 0.74, 0.74};
    }
    return (static_cast<int>(x) + static_cast<int>(y)) % 2 == 0
        ? std::array<double, 3>{0.18, 0.20, 0.25}
        : std::array<double, 3>{0.42, 0.45, 0.49};
}

// Cogking's 128x128 asymmetric "F" + texel graduation overlay.
// Strictly asymmetric under U-mirror, V-flip, and 90/180/270-degree rotations,
// with 16/32/64/128-texel graduations and directional +U/+V bars.
std::array<double, 3> uvAsymmetricF(double u, double v) noexcept
{
    u -= std::floor(u);
    v -= std::floor(v);
    const double tx = u * 128.0;
    const double ty = v * 128.0;
    const int ix = std::clamp(static_cast<int>(tx), 0, 127);
    const int iy = std::clamp(static_cast<int>(ty), 0, 127);

    // 128-texel outer tile border (2 texels wide) in crisp yellow-gold.
    if ( ix < 2 || ix >= 126 || iy < 2 || iy >= 126 )
    {
        // 16-texel graduation notches along the outer frame.
        if ( (ix % 16 == 0) || (iy % 16 == 0) )
        {
            return { 0.08, 0.08, 0.10 };
        }
        return { 0.96, 0.88, 0.18 };
    }

    // Directional +U arrow bar along top edge (orange) and +V arrow bar along left edge (cyan).
    const bool uShaft = (iy >= 5 && iy < 10 && ix >= 12 && ix < 92);
    const bool uHead = (ix >= 84 && ix < 98 && std::abs(iy - 7) <= (97 - ix) / 2);
    if ( uShaft || uHead )
    {
        return { 1.0, 0.45, 0.08 };
    }
    const bool vShaft = (ix >= 5 && ix < 10 && iy >= 12 && iy < 76);
    const bool vHead = (iy >= 68 && iy < 82 && std::abs(ix - 7) <= (81 - iy) / 2);
    if ( vShaft || vHead )
    {
        return { 0.08, 0.85, 1.0 };
    }

    // Bold asymmetric "F" glyph with top-bar right serif drop (unique under all 8 dihedral symmetries).
    auto inGlyph = [](const int x, const int y, const int pad) noexcept -> bool {
        const bool stem = (x >= 32 - pad && x < 48 + pad && y >= 24 - pad && y < 106 + pad);
        const bool topBar = (x >= 32 - pad && x < 100 + pad && y >= 24 - pad && y < 40 + pad);
        const bool topSerif = (x >= 88 - pad && x < 100 + pad && y >= 40 - pad && y < 50 + pad);
        const bool midBar = (x >= 32 - pad && x < 80 + pad && y >= 58 - pad && y < 72 + pad);
        return stem || topBar || topSerif || midBar;
    };
    if ( inGlyph(ix, iy, 0) )
    {
        return { 0.98, 0.98, 0.98 };
    }
    if ( inGlyph(ix, iy, 2) )
    {
        return { 0.06, 0.06, 0.08 };
    }

    // 64-texel quadrant crosshairs & 16-texel graduation ticks.
    if ( ix == 64 || iy == 64 )
    {
        return { 0.80, 0.80, 0.82 };
    }
    if ( (ix % 16 == 0) || (iy % 16 == 0) )
    {
        const bool major32 = (ix % 32 == 0) || (iy % 32 == 0);
        return major32 ? std::array<double, 3>{ 0.56, 0.58, 0.62 }
                       : std::array<double, 3>{ 0.34, 0.36, 0.40 };
    }

    // Distinct quadrant-tinted 16-texel checker for instant orientation + density read.
    const bool even = ((ix / 16) + (iy / 16)) % 2 == 0;
    const bool rightHalf = ix >= 64;
    const bool bottomHalf = iy >= 64;
    if ( !rightHalf && !bottomHalf )
    {
        return even ? std::array<double, 3>{ 0.16, 0.22, 0.32 } : std::array<double, 3>{ 0.26, 0.34, 0.46 };
    }
    if ( rightHalf && !bottomHalf )
    {
        return even ? std::array<double, 3>{ 0.30, 0.23, 0.16 } : std::array<double, 3>{ 0.44, 0.35, 0.25 };
    }
    if ( !rightHalf && bottomHalf )
    {
        return even ? std::array<double, 3>{ 0.14, 0.28, 0.26 } : std::array<double, 3>{ 0.22, 0.40, 0.38 };
    }
    return even ? std::array<double, 3>{ 0.28, 0.18, 0.24 } : std::array<double, 3>{ 0.40, 0.28, 0.35 };
}

UvDiagnosticMode effectiveUvDiagnosticMode(const SoftwareSnapshotOptions& options) noexcept
{
    if ( options.uvDiagnosticMode != UvDiagnosticMode::none )
    {
        return options.uvDiagnosticMode;
    }
    return options.uvDiagnostic ? UvDiagnosticMode::ruler : UvDiagnosticMode::none;
}

struct ViewVertex
{
    double x{}; // view-space (right)
    double y{}; // view-space (up)
    double z{}; // view-space depth (forward, positive in front)
    double u{};
    double v{};
    // Baked corner light, interpolated like the texture coordinates.
    double lr{ 1.0 };
    double lg{ 1.0 };
    double lb{ 1.0 };
};

std::size_t indexedSectorSlot(const Sector& sector, const SoftwareSnapshotOptions& options)
{
    int slot = sector.colormapIndex;
    const bool named = !sector.colormap.empty() && !text::iequalsAscii(sector.colormap, "none");
    if (slot == -1 && named)
    {
        for (std::size_t i = 0; i < options.indexedColormapNames.size(); ++i)
        {
            if (!text::iequalsAscii(options.indexedColormapNames[i], sector.colormap)) continue;
            if (slot >= 0) throw std::runtime_error("indexed8bit ambiguous sector colormap: " + sector.colormap);
            slot = static_cast<int>(i);
        }
        if (slot < 0) throw std::runtime_error("indexed8bit unavailable sector colormap: " + sector.colormap);
    }
    if (slot == -1) slot = 0;
    if (slot < 0 || static_cast<std::size_t>(slot) >= options.indexedColormaps.size())
        throw std::runtime_error("indexed8bit unavailable sector CMP slot: " + std::to_string(slot));
    if (named && (static_cast<std::size_t>(slot) >= options.indexedColormapNames.size()
        || !text::iequalsAscii(options.indexedColormapNames[slot], sector.colormap)))
        throw std::runtime_error("indexed8bit sector colormap index disagrees with " + sector.colormap);
    return static_cast<std::size_t>(slot);
}

double clamp01(const double v) noexcept
{
    return std::clamp(v, 0.0, 1.0);
}

std::uint32_t crc32(const std::uint8_t* data, const std::size_t size) noexcept
{
    std::uint32_t crc = 0xFFFFFFFFu;
    for (std::size_t i = 0; i < size; ++i)
    {
        crc ^= data[i];
        for (int bit = 0; bit < 8; ++bit)
        {
            crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
        }
    }
    return crc ^ 0xFFFFFFFFu;
}

std::uint32_t adler32(const std::uint8_t* data, const std::size_t size) noexcept
{
    std::uint32_t a = 1, b = 0;
    for (std::size_t i = 0; i < size; ++i)
    {
        a = (a + data[i]) % 65521u;
        b = (b + a) % 65521u;
    }
    return (b << 16) | a;
}

void appendU32BE(std::vector<std::uint8_t>& out, const std::uint32_t v)
{
    out.push_back(static_cast<std::uint8_t>((v >> 24) & 0xFFu));
    out.push_back(static_cast<std::uint8_t>((v >> 16) & 0xFFu));
    out.push_back(static_cast<std::uint8_t>((v >> 8) & 0xFFu));
    out.push_back(static_cast<std::uint8_t>(v & 0xFFu));
}

void appendChunk(std::vector<std::uint8_t>& out, const char type[4],
                 const std::vector<std::uint8_t>& data)
{
    appendU32BE(out, static_cast<std::uint32_t>(data.size()));
    const std::size_t crcStart = out.size();
    out.insert(out.end(), type, type + 4);
    out.insert(out.end(), data.begin(), data.end());
    appendU32BE(out, crc32(out.data() + crcStart, 4 + data.size()));
}

} // namespace

std::vector<std::uint8_t> encodePngRgba8(const int width, const int height,
                                         const std::vector<std::uint8_t>& rgba)
{
    if (width < 1 || height < 1
        || rgba.size() != static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4u)
    {
        throw std::invalid_argument("encodePngRgba8 needs a matching RGBA8 buffer");
    }
    // Raw scanlines, one filter byte (0) per row.
    std::vector<std::uint8_t> raw{};
    raw.reserve(static_cast<std::size_t>(height) * (1u + static_cast<std::size_t>(width) * 4u));
    for (int y = 0; y < height; ++y)
    {
        raw.push_back(0);
        const auto* row = rgba.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(width) * 4u;
        raw.insert(raw.end(), row, row + static_cast<std::size_t>(width) * 4u);
    }
    // zlib stream of stored blocks.
    std::vector<std::uint8_t> z{ 0x78, 0x01 };
    std::size_t offset = 0;
    while (offset < raw.size())
    {
        const std::size_t chunk = std::min<std::size_t>(65535, raw.size() - offset);
        const bool last = (offset + chunk == raw.size());
        z.push_back(last ? 0x01 : 0x00);
        z.push_back(static_cast<std::uint8_t>(chunk & 0xFFu));
        z.push_back(static_cast<std::uint8_t>((chunk >> 8) & 0xFFu));
        const auto nlen = static_cast<std::uint16_t>(~static_cast<std::uint16_t>(chunk));
        z.push_back(static_cast<std::uint8_t>(nlen & 0xFFu));
        z.push_back(static_cast<std::uint8_t>((nlen >> 8) & 0xFFu));
        z.insert(z.end(), raw.begin() + static_cast<std::ptrdiff_t>(offset),
                 raw.begin() + static_cast<std::ptrdiff_t>(offset + chunk));
        offset += chunk;
    }
    const std::uint32_t adler = adler32(raw.data(), raw.size());
    appendU32BE(z, adler);

    std::vector<std::uint8_t> png{ 0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A };
    std::vector<std::uint8_t> ihdr{};
    appendU32BE(ihdr, static_cast<std::uint32_t>(width));
    appendU32BE(ihdr, static_cast<std::uint32_t>(height));
    ihdr.push_back(8); // bit depth
    ihdr.push_back(6); // colour type RGBA
    ihdr.push_back(0);
    ihdr.push_back(0);
    ihdr.push_back(0);
    appendChunk(png, "IHDR", ihdr);
    appendChunk(png, "IDAT", z);
    appendChunk(png, "IEND", {});
    return png;
}

SoftwareSnapshotResult renderSoftwareSnapshot(const Level& level,
                                              const SnapshotMaterialResolver& materials,
                                              const SoftwareSnapshotOptions& options)
{
    return renderSoftwareSnapshot(level, materials, options, {});
}

SoftwareSnapshotResult renderSoftwareSnapshot(const Level& level,
                                              const SnapshotMaterialResolver& materials,
                                              const SoftwareSnapshotOptions& options,
                                              const std::span<const SnapshotGeometry> things)
{
    if (options.width < 1 || options.height < 1)
    {
        throw std::invalid_argument("snapshot dimensions must be positive");
    }
    const UvDiagnosticMode diagMode = effectiveUvDiagnosticMode(options);
    if (options.indexed8bit)
    {
        if ( diagMode != UvDiagnosticMode::none )
        {
            throw std::invalid_argument("uvDiagnostic is not an indexed8bit render");
        }
        if ( options.matUnitRule != assets::MatUnitRule::perPixel )
        {
            throw std::invalid_argument("indexed8bit counts every pixel, as the original 8-bit renderer does");
        }
        if (level.kind != ProjectType::JKDF2 || !things.empty())
            throw std::invalid_argument("indexed8bit requires JKDF2 world surfaces");
        if (options.lighting != SnapshotLighting::baked && !options.fullbright)
            throw std::invalid_argument("indexed8bit requires baked scalar light or fullbright");
        if (options.indexedColormaps.empty())
            throw std::invalid_argument("indexed8bit requires a complete master CMP");
    }
    const SnapshotCamera& cam = options.camera;
    const TVector forwardRaw = cam.target.Sub(cam.position);
    if (forwardRaw.Length() < 1e-12)
    {
        throw std::invalid_argument("snapshot camera position and target must differ");
    }
    const TVector forward = forwardRaw.Normalized();
    const TVector upHint = std::abs(forward.Dot(TVector::up)) > 0.999
        ? TVector{ 0, 1, 0 }
        : TVector::up;
    const TVector right = forward.Cross(upHint).Normalized();
    const TVector up = right.Cross(forward);
    if (!cam.orthographic && (cam.fieldOfViewDegrees <= 0.0 || cam.fieldOfViewDegrees >= 180.0))
    {
        throw std::invalid_argument("snapshot fieldOfViewDegrees must be within (0, 180)");
    }
    if (cam.orthographic && cam.orthographicHeight <= 0.0)
    {
        throw std::invalid_argument("snapshot orthographicHeight must be positive");
    }
    const double aspect = static_cast<double>(options.width) / static_cast<double>(options.height);
    const double tanV = cam.orthographic ? 0.0
                      : std::tan(cam.fieldOfViewDegrees * 3.14159265358979323846 / 360.0);
    const double tanH = tanV * aspect;
    const double halfH = cam.orthographicHeight / 2.0;
    const double halfW = halfH * aspect;
    const double nearPlane = std::max(1e-6, cam.nearPlane);

    std::vector<std::uint8_t> pixels(
        static_cast<std::size_t>(options.width) * static_cast<std::size_t>(options.height) * 4u, 0);
    for (std::size_t i = 3; i < pixels.size(); i += 4) pixels[i] = 255;
    std::vector<double> zbuffer(
        static_cast<std::size_t>(options.width) * static_cast<std::size_t>(options.height),
        std::numeric_limits<double>::infinity());

    SoftwareSnapshotResult result{};

    const bool monoCornerLight =
        (level.kind == ProjectType::JKDF2 && !level.extendedRgbLightingForJk)
        || level.kind == ProjectType::DroidWorks;
    const assets::MatUnitRule matUnitRule =
        sed::level::matUnitRuleFor(level.kind, options.matUnitRule, options.droidWorksEnhanced);
    // Translucent world faces (face flag 0x2) are drawn after everything
    // opaque, farthest first, blended over what lies behind them at the
    // engine's fixed translucency: the face contributes 90/255 and the
    // background the rest. They test depth but do not write it. This is what
    // shows a mirror floor's reflection, a window or a water surface.
    struct DeferredSurface
    {
        const Sector* sector{};
        const Surface* surface{};
        UvCoordinateSpace uvSpace{};
        double depth{};
    };
    std::vector<DeferredSurface> translucentSurfaces{};
    constexpr double kTranslucentAlpha = 90.0 / 255.0;
    // A pixel on the edge two triangles of one face share is covered by
    // both; blending it twice would show the seam, so each blended face
    // stamps the pixels it has already blended.
    std::vector<std::uint32_t> blendStamp{};
    std::uint32_t blendId = 0;
    std::vector<std::uint8_t> fogClassBuf{};
    if ( options.levelFog )
    {
        fogClassBuf.assign(zbuffer.size(), static_cast<std::uint8_t>(sed::level::LevelFogSurface::Normal));
    }
    // `only` set: the blended pass, drawing that one deferred surface.
    const auto drawSector = [&](const Sector& sector, const UvCoordinateSpace uvSpace,
                                const bool thing, const bool doubleSided,
                                const Surface* only = nullptr, const bool wholePicture = false)
    {
        const bool blend = only != nullptr;
        const bool baked = !thing && !options.fullbright && options.lighting == SnapshotLighting::baked;
        // Under baked lighting a Thing's face is lit as the engine lights it: its room's ambient
        // light plus the light stored at the model's own vertices, clamped to full.
        const bool thingLit = thing && !options.fullbright && options.lighting == SnapshotLighting::baked;
        const double shadeR = options.fullbright || baked ? 1.0 : clamp01(sector.ambient.r);
        const double shadeG = options.fullbright || baked ? 1.0 : clamp01(sector.ambient.g);
        const double shadeB = options.fullbright || baked ? 1.0 : clamp01(sector.ambient.b);
        // The hardware renderer multiplies a sector on any colormap but the
        // master one by that colormap's tint.
        ColorF tint{ 1.0f, 1.0f, 1.0f };
        if ( baked && !options.indexed8bit && sector.colormapIndex > 0
            && static_cast<std::size_t>(sector.colormapIndex) < options.colormapTints.size() )
        {
            tint = options.colormapTints[static_cast<std::size_t>(sector.colormapIndex)];
        }
        const assets::CmpFile* indexedCmp = nullptr;
        for (const Surface& surface : sector.surfaces)
        {
            if ( only && &surface != only )
            {
                continue;
            }
            if (surface.vertices.size() < 3)
            {
                continue;
            }
            // Geometry mode zero is hidden even when adjoin creation
            // retains the authored material. Skip it before material
            // lookup or depth writes so a hidden portal cannot seal a room.
            // Keep the existing material-less adjoin portal convention.
            if ( surface.geo == 0 || (surface.adjoin && surface.material.empty()) )
            {
                if ( surface.adjoin )
                {
                    ++result.portalsSkipped;
                }
                continue;
            }
            const assets::IndexedMatCel* indexed = nullptr;
            if (options.indexed8bit)
            {
                const auto refuse = [&](const std::string& reason) {
                    throw std::runtime_error("indexed8bit surface '" + surface.material + "': " + reason);
                };
                if (surface.geo != 3 && surface.geo != 4) refuse("unsupported geometry mode " + std::to_string(surface.geo));
                if (surface.light != 0 && surface.light != 3) refuse("unsupported light mode " + std::to_string(surface.light));
                if (surface.faceFlags & FF_Transluent) refuse("translucent faces are unsupported");
                if (surface.surfaceFlags & (SF_SkyHorizon | SF_SkyCeiling)) refuse("sky projection is unsupported");
                if (!indexedCmp) indexedCmp = &options.indexedColormaps[indexedSectorSlot(sector, options)];
                const auto* resolved = materials && !surface.material.empty() ? materials(surface.material) : nullptr;
                if (!resolved || !resolved->indexed) refuse("missing indexed MAT");
                indexed = &*resolved->indexed;
                if (!indexed->colorMaterial && (indexed->width < 1 || indexed->height < 1 ||
                    static_cast<std::uint64_t>(indexed->width) * indexed->height != indexed->indices.size()))
                    refuse("invalid indexed texel plane");
                const bool needsCorners = (baked && surface.light == 3) || (surface.geo == 4 && !indexed->colorMaterial);
                if (needsCorners && surface.vertices.size() != surface.texVertices.size()) refuse("incomplete corner data");
                if (baked && surface.light == 3)
                {
                    if (!std::isfinite(sector.extraLight.r) || !std::isfinite(surface.extraLight.r))
                        refuse("non-finite scalar extra light");
                    for (const auto& corner : surface.texVertices)
                        if (!std::isfinite(corner.color.a)) refuse("non-finite scalar corner light");
                }
            }
            // Facing uses the authored surface normal when present,
            // else the winding normal (same rule as D-06).
            TVector normal = surface.normal;
            auto vertexAt = [&](const std::size_t i) -> TVector {
                const std::int32_t index = surface.vertices[i];
                if (index < 0 || static_cast<std::size_t>(index) >= sector.vertices.size())
                {
                    throw std::runtime_error("snapshot: surface vertex index out of range");
                }
                const Vertex& v = sector.vertices[static_cast<std::size_t>(index)];
                return TVector{ v.x, v.y, v.z };
            };
            if (normal.Length() < 1e-12)
            {
                normal = vertexAt(1).Sub(vertexAt(0)).Cross(vertexAt(2).Sub(vertexAt(0)));
            }
            if (options.cullBackFaces && !(thing && (doubleSided || (surface.faceFlags & FF_DoubleSided)))
                && normal.Length() > 1e-12
                && normal.Dot(cam.position.Sub(vertexAt(0))) < 0.0)
            {
                continue;
            }
            if ( !blend && !thing && (surface.faceFlags & FF_Transluent) != 0 )
            {
                double farthest = -std::numeric_limits<double>::infinity();
                for (std::size_t i = 0; i < surface.vertices.size(); ++i)
                {
                    farthest = std::max(farthest, vertexAt(i).Sub(cam.position).Dot(forward));
                }
                translucentSurfaces.push_back(DeferredSurface{ &sector, &surface, uvSpace, farthest });
                continue;
            }

            const SnapshotMaterial* material = nullptr;
            if (!indexed && materials && !surface.material.empty())
            {
                material = materials(surface.material);
            }
            const bool drawRuler = !thing && surface.geo >= 4
                && !(surface.surfaceFlags & (SF_SkyHorizon | SF_SkyCeiling))
                && ((diagMode == UvDiagnosticMode::ruler && material && !material->image.empty())
                    || diagMode == UvDiagnosticMode::asymmetricF);
            const sed::level::LevelFogSurface surfaceFogClass = options.levelFog
                ? sed::level::levelFogSurface(
                    *options.levelFog, surface.material, (surface.surfaceFlags & (SF_SkyHorizon | SF_SkyCeiling)) != 0)
                : sed::level::LevelFogSurface::Normal;
            if (material || indexed) ++result.materialsUsed; else ++result.materialsMissing;

            // Stored coordinates that one copy of the picture covers. A normalized unit is the full side,
            // so it holds more than one copy where the engine covers the side with fewer units.
            double unitsPerCopyU = 1.0;
            double unitsPerCopyV = 1.0;
            if ( material && !material->image.empty() && !wholePicture )
            {
                const Rgba8Image& img = material->image;
                const bool pixelSpace = uvSpace == UvCoordinateSpace::TexturePixels;
                unitsPerCopyU = pixelSpace ? assets::matUnits(img.width, matUnitRule)
                                           : 1.0 / assets::matPixelsPerUnit(img.width, matUnitRule);
                unitsPerCopyV = pixelSpace ? assets::matUnits(img.height, matUnitRule)
                                           : 1.0 / assets::matPixelsPerUnit(img.height, matUnitRule);
            }

            std::vector<ViewVertex> poly{};
            poly.reserve(surface.vertices.size());
            for (std::size_t i = 0; i < surface.vertices.size(); ++i)
            {
                const TVector p = vertexAt(i);
                const TVector rel = p.Sub(cam.position);
                ViewVertex vv{};
                vv.x = rel.Dot(right);
                vv.y = rel.Dot(up);
                vv.z = rel.Dot(forward);
                if (i < surface.texVertices.size())
                {
                    vv.u = surface.texVertices[i].u;
                    vv.v = surface.texVertices[i].v;
                }
                if ( baked )
                {
                    // Light mode 0 is fully lit. Otherwise the corner's light
                    // plus the face's extra light, clamped to full, and never
                    // below the sector's extra light.
                    const auto channel = [&](const double corner, const double faceExtra, const double sectorExtra)
                    {
                        return std::max(clamp01(sectorExtra), clamp01(corner + faceExtra));
                    };
                    double r = 1.0, g = 1.0, b = 1.0;
                    if ( surface.light != 0 )
                    {
                        const ColorF corner = i < surface.texVertices.size() ? surface.texVertices[i].color : ColorF{};
                        const double cr = monoCornerLight ? corner.a : corner.r;
                        const double cg = monoCornerLight ? corner.a : corner.g;
                        const double cb = monoCornerLight ? corner.a : corner.b;
                        r = channel(cr, surface.extraLight.r, sector.extraLight.r);
                        g = channel(cg, surface.extraLight.g, sector.extraLight.g);
                        b = channel(cb, surface.extraLight.b, sector.extraLight.b);
                    }
                    vv.lr = r * tint.r;
                    vv.lg = g * tint.g;
                    vv.lb = b * tint.b;
                }
                else if ( thingLit && surface.light != 0 )
                {
                    const ColorF corner = i < surface.texVertices.size() ? surface.texVertices[i].color : ColorF{ 0.0f, 0.0f, 0.0f, 1.0f };
                    const auto stored = [](const float value) { return std::isfinite(value) ? static_cast<double>(value) : 0.0; };
                    vv.lr = clamp01(shadeR + stored(corner.r));
                    vv.lg = clamp01(shadeG + stored(corner.g));
                    vv.lb = clamp01(shadeB + stored(corner.b));
                }
                poly.push_back(vv);
            }
            // Near-plane clip (Sutherland against z >= near).
            std::vector<ViewVertex> clipped{};
            for (std::size_t i = 0; i < poly.size(); ++i)
            {
                const ViewVertex& cur = poly[i];
                const ViewVertex& prv = poly[(i + poly.size() - 1) % poly.size()];
                const bool curIn = cur.z >= nearPlane;
                const bool prvIn = prv.z >= nearPlane;
                auto intersect = [&]() {
                    const double t = (nearPlane - prv.z) / (cur.z - prv.z);
                    ViewVertex out{};
                    out.x = prv.x + (cur.x - prv.x) * t;
                    out.y = prv.y + (cur.y - prv.y) * t;
                    out.z = nearPlane;
                    out.u = prv.u + (cur.u - prv.u) * t;
                    out.v = prv.v + (cur.v - prv.v) * t;
                    out.lr = prv.lr + (cur.lr - prv.lr) * t;
                    out.lg = prv.lg + (cur.lg - prv.lg) * t;
                    out.lb = prv.lb + (cur.lb - prv.lb) * t;
                    return out;
                };
                if (curIn && !prvIn) clipped.push_back(intersect());
                if (curIn) clipped.push_back(cur);
                if (!curIn && prvIn) clipped.push_back(intersect());
            }
            if (clipped.size() < 3)
            {
                continue;
            }
            if ( blend )
            {
                if ( blendStamp.empty() ) blendStamp.assign(zbuffer.size(), 0u);
                ++blendId;
            }
            if ( thing ) ++result.thingSurfacesSubmitted;
            else ++result.surfacesDrawn;

            struct ScreenVertex
            {
                double x, y;     // pixels
                double depth;    // view z
                double u, v;     // texture coords (pre-divided by z when perspective)
                double invZ;
                double lr, lg, lb; // baked light, pre-divided like u and v
            };
            std::vector<ScreenVertex> screen{};
            screen.reserve(clipped.size());
            for (const ViewVertex& vv : clipped)
            {
                ScreenVertex sv{};
                sv.depth = vv.z;
                if (cam.orthographic)
                {
                    sv.x = (vv.x / halfW * 0.5 + 0.5) * options.width;
                    sv.y = (0.5 - vv.y / halfH * 0.5) * options.height;
                    sv.invZ = 1.0;
                    sv.u = vv.u;
                    sv.v = vv.v;
                    sv.lr = vv.lr;
                    sv.lg = vv.lg;
                    sv.lb = vv.lb;
                }
                else
                {
                    sv.x = (vv.x / (vv.z * tanH) * 0.5 + 0.5) * options.width;
                    sv.y = (0.5 - vv.y / (vv.z * tanV) * 0.5) * options.height;
                    sv.invZ = 1.0 / vv.z;
                    sv.u = vv.u * sv.invZ;
                    sv.v = vv.v * sv.invZ;
                    sv.lr = vv.lr * sv.invZ;
                    sv.lg = vv.lg * sv.invZ;
                    sv.lb = vv.lb * sv.invZ;
                }
                if ( !std::isfinite(sv.x) || !std::isfinite(sv.y) || !std::isfinite(sv.depth)
                    || !std::isfinite(sv.invZ) || !std::isfinite(sv.u) || !std::isfinite(sv.v) )
                {
                    throw std::runtime_error("snapshot: non-finite projected geometry");
                }
                screen.push_back(sv);
            }

            auto rasterTriangle = [&](const ScreenVertex& a, const ScreenVertex& b,
                                      const ScreenVertex& c) {
                const double area = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
                if ( !std::isfinite(area) )
                {
                    throw std::runtime_error("snapshot: non-finite projected geometry");
                }
                if (std::abs(area) < 1e-12) return;
                const double left = std::floor(std::min({ a.x, b.x, c.x }));
                const double right = std::ceil(std::max({ a.x, b.x, c.x }));
                const double top = std::floor(std::min({ a.y, b.y, c.y }));
                const double bottom = std::ceil(std::max({ a.y, b.y, c.y }));
                const double lastX = options.width - 1;
                const double lastY = options.height - 1;
                if ( left > lastX || right < 0.0 || top > lastY || bottom < 0.0 )
                {
                    if ( thing ) ++result.thingTrianglesSubmitted;
                    else ++result.trianglesDrawn;
                    return;
                }
                // A valid finite projection can exceed the integer range.
                // Intersect in double space before narrowing to pixel indices.
                const int minX = static_cast<int>(std::clamp(left, 0.0, lastX));
                const int maxX = static_cast<int>(std::clamp(right, 0.0, lastX));
                const int minY = static_cast<int>(std::clamp(top, 0.0, lastY));
                const int maxY = static_cast<int>(std::clamp(bottom, 0.0, lastY));
                const auto samples = static_cast<std::size_t>(maxX - minX + 1)
                    * static_cast<std::size_t>(maxY - minY + 1);
                if ( samples > options.maxRasterSamples - result.rasterSamples )
                {
                    throw std::runtime_error("snapshot: raster sample budget exceeded");
                }
                result.rasterSamples += samples;
                for (int y = minY; y <= maxY; ++y)
                {
                    for (int x = minX; x <= maxX; ++x)
                    {
                        const double px = x + 0.5, py = y + 0.5;
                        const double w0 = ((b.x - px) * (c.y - py) - (b.y - py) * (c.x - px)) / area;
                        const double w1 = ((c.x - px) * (a.y - py) - (c.y - py) * (a.x - px)) / area;
                        const double w2 = 1.0 - w0 - w1;
                        if ( !std::isfinite(w0) || !std::isfinite(w1) || !std::isfinite(w2) )
                        {
                            throw std::runtime_error("snapshot: non-finite projected geometry");
                        }
                        if (w0 < 0.0 || w1 < 0.0 || w2 < 0.0) continue;
                        const double invZ = w0 * a.invZ + w1 * b.invZ + w2 * c.invZ;
                        if (invZ <= 0.0) continue;
                        // Orthographic UV interpolation keeps invZ=1, so
                        // depth must instead interpolate view-space Z.
                        const double depth = cam.orthographic
                            ? w0 * a.depth + w1 * b.depth + w2 * c.depth
                            : 1.0 / invZ;
                        const std::size_t pi = static_cast<std::size_t>(y)
                            * static_cast<std::size_t>(options.width) + static_cast<std::size_t>(x);
                        if (depth >= zbuffer[pi]) continue;
                        double u = (w0 * a.u + w1 * b.u + w2 * c.u) / invZ;
                        double v = (w0 * a.v + w1 * b.v + w2 * c.v) / invZ;
                        if ( !std::isfinite(depth) || !std::isfinite(u) || !std::isfinite(v) )
                        {
                            throw std::runtime_error("snapshot: non-finite projected geometry");
                        }
                        if (indexed)
                        {
                            auto index = indexed->solidColorIndex;
                            if (surface.geo == 4 && !indexed->colorMaterial)
                            {
                                if (uvSpace == UvCoordinateSpace::TexturePixels)
                                {
                                    u /= indexed->width;
                                    v /= indexed->height;
                                }
                                const auto x = std::min(indexed->width - 1, static_cast<int>((u - std::floor(u)) * indexed->width));
                                const auto y = std::min(indexed->height - 1, static_cast<int>((v - std::floor(v)) * indexed->height));
                                index = indexed->indices[static_cast<std::size_t>(y) * indexed->width + x];
                                if (indexed->keyed && index == 0) continue;
                            }
                            if (!options.fullbright && surface.light != 0)
                            {
                                const double light = (w0 * a.lr + w1 * b.lr + w2 * c.lr) / invZ;
                                if (!std::isfinite(light)) throw std::runtime_error("indexed8bit non-finite raster light");
                                const auto row = static_cast<std::size_t>(clamp01(light) * 63.0);
                                index = indexedCmp->lightLevels[row][index];
                            }
                            const auto color = options.indexedColormaps.front().palette[index];
                            pixels[pi * 4] = color.r;
                            pixels[pi * 4 + 1] = color.g;
                            pixels[pi * 4 + 2] = color.b;
                            zbuffer[pi] = depth;
                            if ( !fogClassBuf.empty() ) fogClassBuf[pi] = static_cast<std::uint8_t>(surfaceFogClass);
                            continue;
                        }
                        std::array<double, 3> rgb{ 0.75, 0.75, 0.75 };
                        if (material && !material->image.empty())
                        {
                            const Rgba8Image& img = material->image;
                            u /= unitsPerCopyU;
                            v /= unitsPerCopyV;
                            const double uu = u - std::floor(u);
                            const double vv = v - std::floor(v);
                            const int tx = std::min(img.width - 1, static_cast<int>(uu * img.width));
                            const int ty = std::min(img.height - 1, static_cast<int>(vv * img.height));
                            const std::size_t ti = (static_cast<std::size_t>(ty)
                                * static_cast<std::size_t>(img.width) + static_cast<std::size_t>(tx)) * 4u;
                            const std::uint8_t alpha = img.rgba[ti + 3];
                            if (alpha == 0 || (material->trueColor && alpha < 128)) continue;
                            rgb = { img.rgba[ti] / 255.0, img.rgba[ti + 1] / 255.0,
                                    img.rgba[ti + 2] / 255.0 };
                        }
                        if ( blend )
                        {
                            if ( blendStamp[pi] == blendId ) continue;
                            blendStamp[pi] = blendId;
                        }
                        else
                        {
                            zbuffer[pi] = depth;
                            if ( !fogClassBuf.empty() ) fogClassBuf[pi] = static_cast<std::uint8_t>(surfaceFogClass);
                        }
                        double lightR = shadeR, lightG = shadeG, lightB = shadeB;
                        if ( thing && surface.light == 0 )
                        {
                            // a model face in light mode 0 (fully lit), such as a lamp's lens
                            lightR = lightG = lightB = 1.0;
                        }
                        if ( baked || (thingLit && surface.light != 0) )
                        {
                            lightR = (w0 * a.lr + w1 * b.lr + w2 * c.lr) / invZ;
                            lightG = (w0 * a.lg + w1 * b.lg + w2 * c.lg) / invZ;
                            lightB = (w0 * a.lb + w1 * b.lb + w2 * c.lb) / invZ;
                        }
                        if ( drawRuler )
                        {
                            double du = u;
                            double dv = v;
                            if ( diagMode == UvDiagnosticMode::asymmetricF
                                && (!material || material->image.empty())
                                && uvSpace == UvCoordinateSpace::TexturePixels )
                            {
                                du /= 128.0;
                                dv /= 128.0;
                            }
                            rgb = (diagMode == UvDiagnosticMode::asymmetricF)
                                ? uvAsymmetricF(du, dv)
                                : uvRuler(du, dv);
                            lightR = lightG = lightB = 1.0;
                        }
                        const std::array<double, 3> lit{ std::clamp(rgb[0] * lightR, 0.0, 1.0) * 255.0,
                            std::clamp(rgb[1] * lightG, 0.0, 1.0) * 255.0, std::clamp(rgb[2] * lightB, 0.0, 1.0) * 255.0 };
                        for (std::size_t ch = 0; ch < 3; ++ch)
                        {
                            const double out = blend
                                ? kTranslucentAlpha * lit[ch] + (1.0 - kTranslucentAlpha) * pixels[pi * 4 + ch]
                                : lit[ch];
                            pixels[pi * 4 + ch] = static_cast<std::uint8_t>(std::clamp(out, 0.0, 255.0));
                        }
                        pixels[pi * 4 + 3] = 255;
                    }
                }
                if ( thing ) ++result.thingTrianglesSubmitted;
                else ++result.trianglesDrawn;
            };
            for (std::size_t t = 1; t + 1 < screen.size(); ++t)
            {
                rasterTriangle(screen[0], screen[t], screen[t + 1]);
            }
        }
    };

    for ( const Sector& sector : level.sectors )
    {
        drawSector(sector, level.uvCoordinateSpace, false, false);
    }
    for ( const SnapshotGeometry& geometry : things )
    {
        drawSector(geometry.sector, geometry.uvCoordinateSpace, true, geometry.doubleSided, nullptr,
            geometry.wholePicture);
    }
    std::stable_sort(translucentSurfaces.begin(), translucentSurfaces.end(),
        [](const DeferredSurface& a, const DeferredSurface& b) { return a.depth > b.depth; });
    for ( const DeferredSurface& deferred : translucentSurfaces )
    {
        drawSector(*deferred.sector, deferred.uvSpace, false, false, deferred.surface);
    }

    if ( options.levelFog )
    {
        const sed::level::LevelFogState fog = sed::level::evaluateLevelFog(
            *options.levelFog, options.levelFogSector, options.levelFogUnderwater,
            static_cast<float>(cam.position.z));
        if ( fog.enabled )
        {
            const std::array<float, 3> fogColor{ fog.color.r, fog.color.g, fog.color.b };
            for ( int y = 0; y < options.height; ++y )
            {
                const double ndcY = 1.0 - ((static_cast<double>(y) + 0.5) / static_cast<double>(options.height)) * 2.0;
                const double ry = ndcY * tanV;
                for ( int x = 0; x < options.width; ++x )
                {
                    const std::size_t pi = static_cast<std::size_t>(y)
                        * static_cast<std::size_t>(options.width) + static_cast<std::size_t>(x);
                    if ( !std::isfinite(zbuffer[pi]) ) continue;
                    const auto surfClass = static_cast<sed::level::LevelFogSurface>(fogClassBuf[pi]);
                    double fogDist = zbuffer[pi];
                    if ( fog.radial && !cam.orthographic )
                    {
                        const double ndcX = ((static_cast<double>(x) + 0.5) / static_cast<double>(options.width)) * 2.0 - 1.0;
                        const double rx = ndcX * tanH;
                        fogDist = zbuffer[pi] * std::sqrt(1.0 + rx * rx + ry * ry);
                    }
                    const float factor = sed::level::levelFogFactor(fog, static_cast<float>(fogDist), surfClass);
                    if ( factor <= 0.0f ) continue;
                    const double f = static_cast<double>(factor);
                    for ( std::size_t ch = 0u; ch < 3u; ++ch )
                    {
                        const double src = static_cast<double>(pixels[pi * 4u + ch]);
                        const double dst = static_cast<double>(fogColor[ch]) * 255.0;
                        const double blended = src + (dst - src) * f;
                        pixels[pi * 4u + ch] = static_cast<std::uint8_t>(std::clamp(std::lround(blended), 0L, 255L));
                    }
                }
            }
        }
    }

    result.png = encodePngRgba8(options.width, options.height, pixels);
    return result;
}

} // namespace sed::render
