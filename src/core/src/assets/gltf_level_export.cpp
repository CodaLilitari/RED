#include "sed/assets/gltf_level_export.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iomanip>
#include <limits>
#include <map>
#include <numbers>
#include <optional>
#include <sstream>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "sed/assets/3do.hpp"
#include "sed/assets/cmp.hpp"
#include "sed/assets/mat.hpp"
#include "sed/level/engine_profile.hpp"
#include "sed/level/geometry.hpp"
#include "sed/level/overview.hpp"
#include "sed/level/thing.hpp"
#include "sed/render/software_snapshot.hpp"
#include "sed/text.hpp"

namespace sed::assets
{
namespace
{

constexpr std::uint32_t kComponentUnsignedInt = 5125u;
constexpr std::uint32_t kComponentFloat = 5126u;
constexpr std::uint32_t kTargetArrayBuffer = 34962u;
constexpr std::uint32_t kTargetElementArrayBuffer = 34963u;
constexpr float kTranslucentFaceAlpha = 90.0f / 255.0f;

[[nodiscard]] bool isFiniteVec(const TVector& v) noexcept
{
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

[[nodiscard]] double clamp01d(const double v) noexcept
{
    return std::clamp(v, 0.0, 1.0);
}

/** Sith Z-up (x, y, z) -> glTF right-handed Y-up (x, z, -y). */
[[nodiscard]] std::array<float, 3> toGltfVec3(const TVector& sith) noexcept
{
    return {
        static_cast<float>(sith.x),
        static_cast<float>(sith.z),
        static_cast<float>(-sith.y),
    };
}

/** Converts Sith 4x3 rigid transform M_sith to glTF column-major 4x4 C * M_sith * C^-1. */
[[nodiscard]] std::array<double, 16> sithMatrixToGltfColumnMajor16(const TMatrix43& m) noexcept
{
    const TVector c0 = m.rvec;
    const TVector c1 = m.uvec;
    const TVector c2 = -m.lvec;
    const TVector c3 = m.dvec;
    return {
        c0.x, c0.z, -c0.y, 0.0,
        c1.x, c1.z, -c1.y, 0.0,
        c2.x, c2.z, -c2.y, 0.0,
        c3.x, c3.z, -c3.y, 1.0,
    };
}

[[nodiscard]] std::array<double, 16> cameraLookToGltfColumnMajor16(
    const TVector& eyeSith,
    const TVector& targetSith) noexcept
{
    TVector fwd = targetSith - eyeSith;
    if (fwd.LengthSqr() <= 1e-12)
    {
        fwd = TVector{ 0.0, 1.0, 0.0 };
    }
    fwd = fwd.Normalized();
    const TVector upHint = (std::abs(fwd.Dot(TVector::up)) > 0.999)
        ? TVector{ 0.0, 1.0, 0.0 }
        : TVector::up;
    const TVector rightSith = fwd.Cross(upHint).Normalized();
    const TVector upSith = rightSith.Cross(fwd).Normalized();
    const TVector backSith = -fwd; // glTF camera looks along local -Z, so local +Z is -forward!

    return {
        rightSith.x, rightSith.z, -rightSith.y, 0.0,
        upSith.x,    upSith.z,    -upSith.y,    0.0,
        backSith.x,  backSith.z,  -backSith.y,  0.0,
        eyeSith.x,   eyeSith.z,   -eyeSith.y,   1.0,
    };
}

[[nodiscard]] std::string escapeJson(const std::string_view s)
{
    std::string out;
    out.reserve(s.size() + 4);
    for (const unsigned char ch : s)
    {
        switch (ch)
        {
        case '"':
            out += "\\\"";
            break;
        case '\\':
            out += "\\\\";
            break;
        case '\b':
            out += "\\b";
            break;
        case '\f':
            out += "\\f";
            break;
        case '\n':
            out += "\\n";
            break;
        case '\r':
            out += "\\r";
            break;
        case '\t':
            out += "\\t";
            break;
        default:
            if (ch < 0x20u)
            {
                char buf[8]{};
                std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned int>(ch));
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

[[nodiscard]] std::string fmtDouble(const double v)
{
    const double clean = std::isfinite(v) ? (std::abs(v) < 1e-12 ? 0.0 : v) : 0.0;
    std::ostringstream oss;
    oss << std::setprecision(9) << clean;
    return oss.str();
}

void appendLe32(std::vector<std::uint8_t>& buf, const std::uint32_t v)
{
    buf.push_back(static_cast<std::uint8_t>(v & 0xFFu));
    buf.push_back(static_cast<std::uint8_t>((v >> 8u) & 0xFFu));
    buf.push_back(static_cast<std::uint8_t>((v >> 16u) & 0xFFu));
    buf.push_back(static_cast<std::uint8_t>((v >> 24u) & 0xFFu));
}

void appendF32(std::vector<std::uint8_t>& buf, const float v)
{
    appendLe32(buf, std::bit_cast<std::uint32_t>(std::isfinite(v) ? v : 0.0f));
}

void padBuffer4(std::vector<std::uint8_t>& buf, const std::uint8_t padByte = 0u)
{
    while ((buf.size() & 3u) != 0u)
    {
        buf.push_back(padByte);
    }
}

[[nodiscard]] std::string lowerAscii(const std::string_view s)
{
    std::string out(s);
    std::transform(out.begin(), out.end(), out.begin(), [](const unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
    });
    return out;
}

enum class AlphaKind : std::uint8_t
{
    Opaque = 0,
    Mask = 1,
    Blend = 2,
};

struct DecodedTextureAsset
{
    std::int32_t gltfTextureIndex{ -1 };
    std::int32_t width{ 64 };
    std::int32_t height{ 64 };
    bool hasColorKey{ false };
};

struct VertexData
{
    std::array<float, 3> pos{};
    std::array<float, 3> norm{};
    std::array<float, 2> uv{};
    std::array<float, 4> color{ 1.0f, 1.0f, 1.0f, 1.0f };
};

struct PrimitiveBatch
{
    std::int32_t materialIndex{ 0 };
    std::vector<VertexData> vertices{};
    std::vector<std::uint32_t> indices{};
};

struct BufferViewRec
{
    std::size_t byteOffset{};
    std::size_t byteLength{};
    std::optional<std::uint32_t> target{};
};

struct AccessorRec
{
    std::size_t bufferView{};
    std::uint32_t componentType{};
    std::size_t count{};
    std::string type{};
    std::vector<double> minVals{};
    std::vector<double> maxVals{};
};

struct ImageRec
{
    std::string name{};
    std::size_t bufferView{};
};

struct MaterialRec
{
    std::string name{};
    std::int32_t baseColorTexture{ -1 };
    AlphaKind alphaKind{ AlphaKind::Opaque };
    bool doubleSided{ false };
};

struct PrimitiveRec
{
    std::size_t posAcc{};
    std::size_t normAcc{};
    std::size_t uvAcc{};
    std::size_t colorAcc{};
    std::size_t idxAcc{};
    std::int32_t material{};
};

struct MeshRec
{
    std::string name{};
    std::vector<PrimitiveRec> primitives{};
};

struct CameraRec
{
    std::string name{};
    bool orthographic{ false };
    double xmag{ 1.0 };
    double ymag{ 1.0 };
    double aspectRatio{ 4.0 / 3.0 };
    double yfov{ 0.8 };
    double znear{ 0.05 };
    double zfar{ 1000.0 };
};

struct NodeRec
{
    std::string name{};
    std::optional<std::size_t> mesh{};
    std::optional<std::size_t> camera{};
    std::optional<std::array<double, 16>> matrix{};
    std::optional<std::array<float, 3>> translation{};
    std::vector<std::size_t> children{};
};

[[nodiscard]] TVector worldSurfaceInwardNormal(const Sector& sector, const Surface& surf) noexcept
{
    if (surf.normal.LengthSqr() > 1e-12 && isFiniteVec(surf.normal))
    {
        return surf.normal.Normalized();
    }
    TVector n = level::surfaceCalcNormalNewell(sector, surf);
    if (n.LengthSqr() <= 1e-12 || surf.vertices.empty())
    {
        return TVector{ 0.0, 0.0, 1.0 };
    }
    n = n.Normalized();
    const std::int32_t i0 = surf.vertices[0];
    if (i0 >= 0 && static_cast<std::size_t>(i0) < sector.vertices.size())
    {
        const Vertex& v0 = sector.vertices[static_cast<std::size_t>(i0)];
        if (n.Dot(level::sectorCalcCenter(sector) - TVector{ v0.x, v0.y, v0.z }) < 0.0)
        {
            n = -n;
        }
    }
    return n;
}

} // namespace

Result<std::vector<std::uint8_t>> exportLevelSceneToGlb(
    const Level& level,
    const Templates* templates,
    const ResourceLocator* resources,
    const GlbLevelExportOptions& options)
{
    try
    {
        std::vector<std::uint8_t> bin;
        std::vector<BufferViewRec> bufferViews;
        std::vector<AccessorRec> accessors;
        std::vector<ImageRec> images;
        std::vector<std::size_t> textures; // image index per texture
        std::vector<MaterialRec> materials;
        std::vector<MeshRec> meshes;
        std::vector<CameraRec> cameras;
        std::vector<NodeRec> nodes;
        std::vector<std::size_t> rootNodes;

        auto addBufferView = [&](const std::span<const std::uint8_t> bytes,
                                 const std::optional<std::uint32_t> target) -> std::size_t {
            padBuffer4(bin, 0u);
            const std::size_t offset = bin.size();
            bin.insert(bin.end(), bytes.begin(), bytes.end());
            const std::size_t idx = bufferViews.size();
            bufferViews.push_back(BufferViewRec{ offset, bytes.size(), target });
            return idx;
        };

        // Resolve optional master CMP palette and per-colormap tints.
        std::optional<CmpPalette> masterPalette;
        if (resources != nullptr)
        {
            std::string masterName = level.getMasterCMP();
            if (masterName.empty() && !level.colormaps.empty())
            {
                masterName = level.colormaps.front();
            }
            if (!masterName.empty())
            {
                auto cmpBytes = resources->tryReadBinary(masterName, 4u * 1024u * 1024u);
                if (!cmpBytes.has_value())
                {
                    cmpBytes = resources->tryReadBinary("misc/cmp/" + masterName, 4u * 1024u * 1024u);
                }
                if (cmpBytes.has_value())
                {
                    masterPalette = parseCmpPalette(*cmpBytes);
                }
            }
        }
        if (!masterPalette.has_value())
        {
            masterPalette = makeGrayscalePalette();
        }

        std::vector<ColorF> sectorCmpTints = options.colormapTints;
        if (sectorCmpTints.empty() && resources != nullptr && !level.colormaps.empty())
        {
            sectorCmpTints.assign(level.colormaps.size(), ColorWhite);
            for (std::size_t c = 1; c < level.colormaps.size(); ++c)
            {
                auto cmpBytes = resources->tryReadBinary(level.colormaps[c], 4u * 1024u * 1024u);
                if (!cmpBytes.has_value())
                {
                    cmpBytes = resources->tryReadBinary("misc/cmp/" + level.colormaps[c], 4u * 1024u * 1024u);
                }
                if (cmpBytes.has_value())
                {
                    if (const auto t = parseCmpTint(*cmpBytes))
                    {
                        sectorCmpTints[c] = ColorF{ t->r, t->g, t->b, 1.0f };
                    }
                }
            }
        }

        // Deduplicated PNG texture & glTF material cache.
        std::unordered_map<std::string, DecodedTextureAsset> textureCache;
        auto resolveTexture = [&](const std::string& matName) -> DecodedTextureAsset {
            const std::string key = lowerAscii(sed::text::trimView(matName));
            if (key.empty())
            {
                return DecodedTextureAsset{};
            }
            if (const auto it = textureCache.find(key); it != textureCache.end())
            {
                return it->second;
            }

            DecodedTextureAsset tex{};
            if (resources != nullptr)
            {
                auto matBytes = resources->tryReadBinary(key, 16u * 1024u * 1024u);
                if (!matBytes.has_value())
                {
                    matBytes = resources->tryReadBinary("mat/" + key, 16u * 1024u * 1024u);
                }
                if (matBytes.has_value())
                {
                    try
                    {
                        const MatFile parsed = MatFile::parse(*matBytes, &(*masterPalette));
                        tex.hasColorKey = parsed.hasColorKey();
                        if (parsed.celCount() > 0)
                        {
                            Rgba8Image cel0 = parsed.decodeCelRgba8(0);
                            if (cel0.empty() && parsed.isColor())
                            {
                                cel0.width = 4;
                                cel0.height = 4;
                                const CmpColor sc = parsed.cel(0).solidColor;
                                cel0.rgba.resize(4u * 4u * 4u);
                                for (std::size_t p = 0; p < cel0.rgba.size(); p += 4)
                                {
                                    cel0.rgba[p] = sc.r;
                                    cel0.rgba[p + 1] = sc.g;
                                    cel0.rgba[p + 2] = sc.b;
                                    cel0.rgba[p + 3] = 255u;
                                }
                            }
                            if (!cel0.empty())
                            {
                                tex.width = cel0.width;
                                tex.height = cel0.height;
                                const std::vector<std::uint8_t> png =
                                    render::encodePngRgba8(cel0.width, cel0.height, cel0.rgba);
                                const std::size_t bv = addBufferView(png, std::nullopt);
                                const std::size_t imgIdx = images.size();
                                images.push_back(ImageRec{ key, bv });
                                const auto texIdx = static_cast<std::int32_t>(textures.size());
                                textures.push_back(imgIdx);
                                tex.gltfTextureIndex = texIdx;
                            }
                        }
                    }
                    catch (const std::exception&)
                    {
                        tex = DecodedTextureAsset{};
                    }
                }
            }
            textureCache.emplace(key, tex);
            return tex;
        };

        std::map<std::tuple<std::string, AlphaKind, bool>, std::int32_t> materialCache;
        auto resolveMaterial = [&](const std::string& matName,
                                   const std::uint32_t faceFlags,
                                   DecodedTextureAsset& texOut) -> std::int32_t {
            texOut = resolveTexture(matName);
            const bool isTranslucent = (faceFlags & FF_Transluent) != 0u;
            const bool isDoubleSided = isTranslucent || ((faceFlags & FF_DoubleSided) != 0u);
            const AlphaKind alpha = isTranslucent
                ? AlphaKind::Blend
                : (texOut.hasColorKey ? AlphaKind::Mask : AlphaKind::Opaque);
            const std::string key = lowerAscii(sed::text::trimView(matName));
            const auto cacheKey = std::make_tuple(key, alpha, isDoubleSided);
            if (const auto it = materialCache.find(cacheKey); it != materialCache.end())
            {
                return it->second;
            }
            const auto matIdx = static_cast<std::int32_t>(materials.size());
            materials.push_back(MaterialRec{
                .name = key.empty() ? "default" : key,
                .baseColorTexture = texOut.gltfTextureIndex,
                .alphaKind = alpha,
                .doubleSided = isDoubleSided,
            });
            materialCache.emplace(cacheKey, matIdx);
            return matIdx;
        };

        auto emitMeshFromBatches = [&](const std::string& meshName,
                                       const std::map<std::int32_t, PrimitiveBatch>& batchMap)
            -> std::optional<std::size_t> {
            MeshRec meshRec{};
            meshRec.name = meshName;

            for (const auto& [matIdx, batch] : batchMap)
            {
                if (batch.vertices.empty() || batch.indices.empty())
                {
                    continue;
                }

                std::vector<std::uint8_t> posBytes;
                std::vector<std::uint8_t> normBytes;
                std::vector<std::uint8_t> uvBytes;
                std::vector<std::uint8_t> colBytes;
                std::vector<std::uint8_t> idxBytes;
                posBytes.reserve(batch.vertices.size() * 12u);
                normBytes.reserve(batch.vertices.size() * 12u);
                uvBytes.reserve(batch.vertices.size() * 8u);
                colBytes.reserve(batch.vertices.size() * 16u);
                idxBytes.reserve(batch.indices.size() * 4u);

                std::array<double, 3> minP{
                    std::numeric_limits<double>::infinity(),
                    std::numeric_limits<double>::infinity(),
                    std::numeric_limits<double>::infinity(),
                };
                std::array<double, 3> maxP{
                    -std::numeric_limits<double>::infinity(),
                    -std::numeric_limits<double>::infinity(),
                    -std::numeric_limits<double>::infinity(),
                };

                for (const VertexData& v : batch.vertices)
                {
                    for (std::size_t k = 0; k < 3; ++k)
                    {
                        const float pv = std::isfinite(v.pos[k]) ? v.pos[k] : 0.0f;
                        appendF32(posBytes, pv);
                        minP[k] = std::min(minP[k], static_cast<double>(pv));
                        maxP[k] = std::max(maxP[k], static_cast<double>(pv));
                        appendF32(normBytes, v.norm[k]);
                    }
                    appendF32(uvBytes, v.uv[0]);
                    appendF32(uvBytes, v.uv[1]);
                    for (std::size_t k = 0; k < 4; ++k)
                    {
                        appendF32(colBytes, v.color[k]);
                    }
                }
                for (const std::uint32_t idx : batch.indices)
                {
                    appendLe32(idxBytes, idx);
                }

                const std::size_t posBv = addBufferView(posBytes, kTargetArrayBuffer);
                const std::size_t normBv = addBufferView(normBytes, kTargetArrayBuffer);
                const std::size_t uvBv = addBufferView(uvBytes, kTargetArrayBuffer);
                const std::size_t colBv = addBufferView(colBytes, kTargetArrayBuffer);
                const std::size_t idxBv = addBufferView(idxBytes, kTargetElementArrayBuffer);

                const std::size_t posAcc = accessors.size();
                accessors.push_back(AccessorRec{
                    posBv,
                    kComponentFloat,
                    batch.vertices.size(),
                    "VEC3",
                    { minP[0], minP[1], minP[2] },
                    { maxP[0], maxP[1], maxP[2] },
                });
                const std::size_t normAcc = accessors.size();
                accessors.push_back(AccessorRec{ normBv, kComponentFloat, batch.vertices.size(), "VEC3", {}, {} });
                const std::size_t uvAcc = accessors.size();
                accessors.push_back(AccessorRec{ uvBv, kComponentFloat, batch.vertices.size(), "VEC2", {}, {} });
                const std::size_t colAcc = accessors.size();
                accessors.push_back(AccessorRec{ colBv, kComponentFloat, batch.vertices.size(), "VEC4", {}, {} });
                const std::size_t idxAcc = accessors.size();
                accessors.push_back(AccessorRec{ idxBv, kComponentUnsignedInt, batch.indices.size(), "SCALAR", {}, {} });

                meshRec.primitives.push_back(PrimitiveRec{ posAcc, normAcc, uvAcc, colAcc, idxAcc, matIdx });
            }

            if (meshRec.primitives.empty())
            {
                return std::nullopt;
            }
            const std::size_t mIdx = meshes.size();
            meshes.push_back(std::move(meshRec));
            return mIdx;
        };

        // 1. Build world geometry grouped into one glTF mesh node (or per-material primitives).
        const bool monoLight = (level.kind == ProjectType::JKDF2 || level.kind == ProjectType::DroidWorks);
        const MatUnitRule matUnitRule =
            sed::level::matUnitRuleFor(level.kind, options.matUnitRule, options.droidWorksEnhanced);
        std::map<std::int32_t, PrimitiveBatch> worldBatches;

        for (std::size_t secIdx = 0; secIdx < level.sectors.size(); ++secIdx)
        {
            const Sector& sector = level.sectors[secIdx];
            if ((sector.editorFlags & EF_DoNotExport) != 0u)
            {
                continue;
            }
            ColorF cmpTint = ColorWhite;
            if (sector.colormapIndex > 0
                && static_cast<std::size_t>(sector.colormapIndex) < sectorCmpTints.size())
            {
                cmpTint = sectorCmpTints[static_cast<std::size_t>(sector.colormapIndex)];
            }

            for (const Surface& surf : sector.surfaces)
            {
                if (surf.vertices.size() < 3)
                {
                    continue;
                }
                if (surf.geo == 0 || (surf.adjoin.has_value() && surf.material.empty()))
                {
                    continue;
                }

                DecodedTextureAsset texInfo{};
                const std::int32_t matIdx = resolveMaterial(surf.material, surf.faceFlags, texInfo);
                PrimitiveBatch& batch = worldBatches[matIdx];

                const TVector nIn = worldSurfaceInwardNormal(sector, surf);
                const std::array<float, 3> gltfNorm = toGltfVec3(nIn);
                const auto baseVertex = static_cast<std::uint32_t>(batch.vertices.size());

                std::vector<TVector> polyPos(surf.vertices.size());
                bool validPoly = true;
                for (std::size_t k = 0; k < surf.vertices.size(); ++k)
                {
                    const std::int32_t vi = surf.vertices[k];
                    if (vi < 0 || static_cast<std::size_t>(vi) >= sector.vertices.size())
                    {
                        validPoly = false;
                        break;
                    }
                    const Vertex& v = sector.vertices[static_cast<std::size_t>(vi)];
                    polyPos[k] = TVector{ v.x, v.y, v.z };
                    if (!isFiniteVec(polyPos[k]))
                    {
                        validPoly = false;
                        break;
                    }
                }
                if (!validPoly)
                {
                    continue;
                }

                // Copies of the picture per stored unit, at the size the chosen engine gives it.
                const bool textureUnits = level.uvCoordinateSpace == UvCoordinateSpace::TexturePixels;
                const double copiesU = textureUnits
                    ? 1.0 / std::max(1, matUnits(texInfo.width, matUnitRule))
                    : matPixelsPerUnit(texInfo.width, matUnitRule);
                const double copiesV = textureUnits
                    ? 1.0 / std::max(1, matUnits(texInfo.height, matUnitRule))
                    : matPixelsPerUnit(texInfo.height, matUnitRule);

                for (std::size_t k = 0; k < surf.vertices.size(); ++k)
                {
                    float u = 0.0f;
                    float v = 0.0f;
                    if (k < surf.texVertices.size())
                    {
                        u = static_cast<float>(static_cast<double>(surf.texVertices[k].u) * copiesU);
                        v = static_cast<float>(static_cast<double>(surf.texVertices[k].v) * copiesV);
                    }

                    // Hardware-matched baked corner light:
                    // 1.0 for lightMode == 0, else clamp(max(E_sec, min(1, I_corner + E_surf))) * cmpTint
                    double lr = 1.0;
                    double lg = 1.0;
                    double lb = 1.0;
                    if (surf.light != 0)
                    {
                        const ColorF c = (k < surf.texVertices.size()) ? surf.texVertices[k].color : ColorF{};
                        const double cr = monoLight ? c.a : c.r;
                        const double cg = monoLight ? c.a : c.g;
                        const double cb = monoLight ? c.a : c.b;
                        lr = std::max(clamp01d(sector.extraLight.r), clamp01d(cr + surf.extraLight.r));
                        lg = std::max(clamp01d(sector.extraLight.g), clamp01d(cg + surf.extraLight.g));
                        lb = std::max(clamp01d(sector.extraLight.b), clamp01d(cb + surf.extraLight.b));
                    }
                    lr = clamp01d(lr * cmpTint.r);
                    lg = clamp01d(lg * cmpTint.g);
                    lb = clamp01d(lb * cmpTint.b);

                    batch.vertices.push_back(VertexData{
                        .pos = toGltfVec3(polyPos[k]),
                        .norm = gltfNorm,
                        .uv = { u, v },
                        .color = {
                            static_cast<float>(lr),
                            static_cast<float>(lg),
                            static_cast<float>(lb),
                            1.0f,
                        },
                    });
                }

                // Fan-triangulate with CCW winding facing inward normal.
                const bool flipWinding =
                    ((polyPos[1] - polyPos[0]).Cross(polyPos[2] - polyPos[0]).Dot(nIn) < 0.0);
                for (std::size_t k = 1; k + 1 < surf.vertices.size(); ++k)
                {
                    const auto i1 = static_cast<std::uint32_t>(k);
                    const auto i2 = static_cast<std::uint32_t>(k + 1);
                    batch.indices.push_back(baseVertex);
                    batch.indices.push_back(baseVertex + (flipWinding ? i2 : i1));
                    batch.indices.push_back(baseVertex + (flipWinding ? i1 : i2));
                }
            }
        }

        if (const auto worldMeshIdx = emitMeshFromBatches("world_geometry", worldBatches))
        {
            const std::size_t worldNodeIdx = nodes.size();
            nodes.push_back(NodeRec{
                .name = "world",
                .mesh = *worldMeshIdx,
            });
            rootNodes.push_back(worldNodeIdx);
        }

        // 2. Instantiate visible placed 3DO node hierarchies!
        if (options.includePlacedModels && resources != nullptr)
        {
            std::unordered_map<std::string, std::optional<Model3do>> rawModelCache;
            auto loadRaw3do = [&](const std::string& modelFile) -> const Model3do* {
                if (const auto it = rawModelCache.find(modelFile); it != rawModelCache.end())
                {
                    return it->second.has_value() ? &(*it->second) : nullptr;
                }
                auto bytes = resources->tryReadBinary(modelFile, 16u * 1024u * 1024u);
                if (!bytes.has_value())
                {
                    bytes = resources->tryReadBinary("3do/" + modelFile, 16u * 1024u * 1024u);
                }
                std::optional<Model3do> parsed;
                if (bytes.has_value())
                {
                    try
                    {
                        Model3doLoadOptions loadOpts{};
                        loadOpts.lod = 0;
                        loadOpts.applyHierarchyTransforms = false;
                        parsed = loadFrom3DO(*bytes, loadOpts);
                    }
                    catch (const std::exception&)
                    {
                        parsed.reset();
                    }
                }
                const auto [insIt, _] = rawModelCache.emplace(modelFile, std::move(parsed));
                return insIt->second.has_value() ? &(*insIt->second) : nullptr;
            };

            for (std::size_t tIdx = 0; tIdx < level.things.size(); ++tIdx)
            {
                const Thing& thing = level.things[tIdx];
                if ((thing.editorFlags & EF_DoNotExport) != 0u)
                {
                    continue;
                }
                const TVector thingPos{ thing.x, thing.y, thing.z };
                const TVector thingPyr{ thing.pch, thing.yaw, thing.rol };
                if (!isFiniteVec(thingPos) || !isFiniteVec(thingPyr))
                {
                    continue;
                }

                const auto flags = static_cast<std::uint32_t>(level::thingFlags(level, templates, thing));
                if (options.skipHiddenThings && (flags & 0x80012u) != 0u)
                {
                    continue;
                }
                if (!options.includePlayerStarts)
                {
                    if (const TplValue* typeVal = level::thingFindValue(level, templates, thing, "type"))
                    {
                        const std::string typeStr(sed::text::trimView(
                            typeVal->stringValue.empty() ? typeVal->asString() : typeVal->stringValue));
                        if (sed::text::iequalsAscii(typeStr, "player"))
                        {
                            continue;
                        }
                    }
                }

                const TplValue* modelVal = level::thingFindValue(level, templates, thing, "model3d");
                if (modelVal == nullptr)
                {
                    modelVal = level::thingFindValue(level, templates, thing, "model3do");
                }
                if (modelVal == nullptr)
                {
                    continue;
                }
                std::string modelName = lowerAscii(sed::text::trimView(
                    modelVal->stringValue.empty() ? modelVal->asString() : modelVal->stringValue));
                if (modelName.empty() || modelName == "none")
                {
                    continue;
                }
                if (!modelName.ends_with(".3do"))
                {
                    modelName += ".3do";
                }

                const Model3do* model = loadRaw3do(modelName);
                if (model == nullptr || model->nodes.empty())
                {
                    continue;
                }

                const ColorF secAmbient =
                    (thing.sector >= 0 && static_cast<std::size_t>(thing.sector) < level.sectors.size())
                    ? level.sectors[static_cast<std::size_t>(thing.sector)].ambient
                    : ColorWhite;
                const bool normalizedUv = (std::abs(model->version - 2.3) <= 1e-6);

                // Emit per-mesh glTF MeshRecs for this Thing instance (capturing sector ambient lighting).
                std::vector<std::optional<std::size_t>> instanceMeshes(model->meshes.size());
                for (std::size_t m = 0; m < model->meshes.size(); ++m)
                {
                    const Model3doMesh& srcMesh = model->meshes[m];
                    if (srcMesh.geo == 0 || srcMesh.vertices.empty())
                    {
                        continue;
                    }
                    std::map<std::int32_t, PrimitiveBatch> meshBatches;
                    for (std::size_t f = 0; f < srcMesh.faces.size(); ++f)
                    {
                        const Model3doFace& face = srcMesh.faces[f];
                        if (face.geo == 0 || face.vertices.size() < 3)
                        {
                            continue;
                        }
                        const std::string faceMatName =
                            (face.material >= 0 && static_cast<std::size_t>(face.material) < model->materials.size())
                            ? model->materials[static_cast<std::size_t>(face.material)]
                            : std::string{};
                        DecodedTextureAsset texInfo{};
                        const std::int32_t gltfMat = resolveMaterial(faceMatName, face.faceFlags, texInfo);
                        PrimitiveBatch& batch = meshBatches[gltfMat];

                        const double copiesU = normalizedUv ? 1.0 : 1.0 / std::max(1, matUnits(texInfo.width, matUnitRule));
                        const double copiesV = normalizedUv ? 1.0 : 1.0 / std::max(1, matUnits(texInfo.height, matUnitRule));

                        TVector faceNorm = (f < srcMesh.faceNormals.size() && isFiniteVec(srcMesh.faceNormals[f])
                                            && srcMesh.faceNormals[f].LengthSqr() > 1e-12)
                            ? srcMesh.faceNormals[f].Normalized()
                            : TVector{ 0.0, 0.0, 1.0 };

                        const auto baseV = static_cast<std::uint32_t>(batch.vertices.size());
                        bool okFace = true;
                        for (std::size_t k = 0; k < face.vertices.size(); ++k)
                        {
                            const std::int32_t vi = face.vertices[k];
                            if (vi < 0 || static_cast<std::size_t>(vi) >= srcMesh.vertices.size())
                            {
                                okFace = false;
                                break;
                            }
                            const Model3doVertex& mv = srcMesh.vertices[static_cast<std::size_t>(vi)];
                            const TVector vn =
                                (static_cast<std::size_t>(vi) < srcMesh.vertexNormals.size()
                                 && srcMesh.vertexNormals[static_cast<std::size_t>(vi)].LengthSqr() > 1e-12)
                                ? srcMesh.vertexNormals[static_cast<std::size_t>(vi)].Normalized()
                                : faceNorm;

                            float u = 0.0f;
                            float v = 0.0f;
                            if (k < face.texVertices.size())
                            {
                                const std::int32_t tvi = face.texVertices[k];
                                if (tvi >= 0 && static_cast<std::size_t>(tvi) < srcMesh.texVertices.size())
                                {
                                    const Model3doTexVertex& tv = srcMesh.texVertices[static_cast<std::size_t>(tvi)];
                                    u = static_cast<float>(static_cast<double>(tv.u) * copiesU);
                                    v = static_cast<float>(static_cast<double>(tv.v) * copiesV);
                                }
                            }

                            float cr = 1.0f;
                            float cg = 1.0f;
                            float cb = 1.0f;
                            if (srcMesh.light != 0 && face.light != 0)
                            {
                                cr = static_cast<float>(clamp01d(static_cast<double>(secAmbient.r) + mv.color.r));
                                cg = static_cast<float>(clamp01d(static_cast<double>(secAmbient.g) + mv.color.g));
                                cb = static_cast<float>(clamp01d(static_cast<double>(secAmbient.b) + mv.color.b));
                            }

                            batch.vertices.push_back(VertexData{
                                .pos = toGltfVec3(TVector{ mv.x, mv.y, mv.z }),
                                .norm = toGltfVec3(vn),
                                .uv = { u, v },
                                .color = { cr, cg, cb, 1.0f },
                            });
                        }
                        if (!okFace)
                        {
                            continue;
                        }
                        for (std::size_t k = 1; k + 1 < face.vertices.size(); ++k)
                        {
                            batch.indices.push_back(baseV);
                            batch.indices.push_back(baseV + static_cast<std::uint32_t>(k));
                            batch.indices.push_back(baseV + static_cast<std::uint32_t>(k + 1));
                        }
                    }
                    instanceMeshes[m] = emitMeshFromBatches(
                        "thing_" + std::to_string(tIdx) + "_" + srcMesh.name, meshBatches);
                }

                // Create Thing root node (Rz(yaw)*Rx(pitch)*Ry(roll) at thing.pos without double insertOffset!).
                const std::size_t thingRootNode = nodes.size();
                nodes.push_back(NodeRec{
                    .name = "thing_" + std::to_string(tIdx) + "_" + thing.templateName,
                    .matrix = sithMatrixToGltfColumnMajor16(TMatrix43::Create(thingPos, thingPyr)),
                });

                std::vector<std::size_t> hnodeGltfIndices(model->nodes.size());
                for (std::size_t n = 0; n < model->nodes.size(); ++n)
                {
                    const Model3doNode& hn = model->nodes[n];
                    const std::size_t gIdx = nodes.size();
                    hnodeGltfIndices[n] = gIdx;
                    nodes.push_back(NodeRec{
                        .name = hn.name.empty() ? ("hnode_" + std::to_string(n)) : hn.name,
                        .matrix = sithMatrixToGltfColumnMajor16(TMatrix43::Create(hn.position, hn.rotation)),
                    });

                    if (hn.mesh >= 0 && static_cast<std::size_t>(hn.mesh) < instanceMeshes.size()
                        && instanceMeshes[static_cast<std::size_t>(hn.mesh)].has_value())
                    {
                        const std::size_t meshId = *instanceMeshes[static_cast<std::size_t>(hn.mesh)];
                        if (hn.pivot.IsZero())
                        {
                            nodes[gIdx].mesh = meshId;
                        }
                        else
                        {
                            const std::size_t pivotNode = nodes.size();
                            nodes.push_back(NodeRec{
                                .name = nodes[gIdx].name + "_pivot",
                                .mesh = meshId,
                                .translation = toGltfVec3(hn.pivot),
                            });
                            nodes[gIdx].children.push_back(pivotNode);
                        }
                    }
                }

                for (std::size_t n = 0; n < model->nodes.size(); ++n)
                {
                    const std::int32_t parent = model->nodes[n].parent;
                    if (parent >= 0 && static_cast<std::size_t>(parent) < model->nodes.size()
                        && static_cast<std::size_t>(parent) != n)
                    {
                        nodes[hnodeGltfIndices[static_cast<std::size_t>(parent)]].children.push_back(
                            hnodeGltfIndices[n]);
                    }
                    else
                    {
                        nodes[thingRootNode].children.push_back(hnodeGltfIndices[n]);
                    }
                }

                rootNodes.push_back(thingRootNode);
            }
        }

        // 3. Embed Wren `overhead` (ortho) and `threequarter` (`35mm`) glTF cameras!
        if (options.includeOverviewCameras)
        {
            TBox bounds{};
            if (const auto wb = level::worldSurfaceBounds(level); wb.has_value()
                && std::max(wb->x2 - wb->x1, wb->y2 - wb->y1) >= 1e-5)
            {
                bounds = *wb;
            }
            else
            {
                bounds.Set(-2.0, -2.0, 0.0, 2.0, 2.0, 2.0);
            }

            const int vpW = std::max(1, options.cameraViewportWidth);
            const int vpH = std::max(1, options.cameraViewportHeight);
            const double aspect = static_cast<double>(vpW) / static_cast<double>(vpH);

            const level::OverviewCamera overCam =
                level::computeOverviewCamera(bounds, level::kOverviewOverhead, level::kOverviewWren, vpW, vpH, 0.05);
            const std::size_t overCamIdx = cameras.size();
            cameras.push_back(CameraRec{
                .name = "overhead",
                .orthographic = true,
                .xmag = 0.5 * overCam.orthographicHeight * aspect,
                .ymag = 0.5 * overCam.orthographicHeight,
                .znear = std::max(1e-3, overCam.nearPlane),
                .zfar = std::max(overCam.nearPlane + 1.0, overCam.farPlane),
            });
            const std::size_t overNodeIdx = nodes.size();
            nodes.push_back(NodeRec{
                .name = "camera_overhead",
                .camera = overCamIdx,
                .matrix = cameraLookToGltfColumnMajor16(overCam.position, overCam.target),
            });
            rootNodes.push_back(overNodeIdx);

            const level::OverviewCamera tqCam = level::computeOverviewCamera(
                bounds, level::kOverviewThreeQuarter, level::kOverviewWren, vpW, vpH, 0.05);
            const std::size_t tqCamIdx = cameras.size();
            cameras.push_back(CameraRec{
                .name = "threequarter",
                .orthographic = false,
                .aspectRatio = aspect,
                .yfov = DegToRad(tqCam.fieldOfViewDegrees),
                .znear = std::max(1e-3, tqCam.nearPlane),
                .zfar = std::max(tqCam.nearPlane + 1.0, tqCam.farPlane),
            });
            const std::size_t tqNodeIdx = nodes.size();
            nodes.push_back(NodeRec{
                .name = "camera_threequarter",
                .camera = tqCamIdx,
                .matrix = cameraLookToGltfColumnMajor16(tqCam.position, tqCam.target),
            });
            rootNodes.push_back(tqNodeIdx);
        }

        // Ensure BIN buffer is non-empty and 4-byte aligned.
        if (bin.empty())
        {
            bin.resize(4, 0u);
        }
        padBuffer4(bin, 0u);

        // 4. Serialize strict glTF 2.0 JSON chunk!
        std::ostringstream js;
        js << "{\"asset\":{\"version\":\"2.0\",\"generator\":\"RED sed_core glTF Exporter\"},";
        js << "\"scene\":0,";
        js << "\"scenes\":[{\"name\":\"level\",\"nodes\":[";
        for (std::size_t i = 0; i < rootNodes.size(); ++i)
        {
            if (i > 0)
            {
                js << ",";
            }
            js << rootNodes[i];
        }
        js << "]}],";

        js << "\"nodes\":[";
        for (std::size_t i = 0; i < nodes.size(); ++i)
        {
            if (i > 0)
            {
                js << ",";
            }
            const NodeRec& nd = nodes[i];
            js << "{\"name\":\"" << escapeJson(nd.name) << "\"";
            if (nd.mesh.has_value())
            {
                js << ",\"mesh\":" << *nd.mesh;
            }
            if (nd.camera.has_value())
            {
                js << ",\"camera\":" << *nd.camera;
            }
            if (nd.matrix.has_value())
            {
                js << ",\"matrix\":[";
                for (std::size_t k = 0; k < 16; ++k)
                {
                    if (k > 0)
                    {
                        js << ",";
                    }
                    js << fmtDouble((*nd.matrix)[k]);
                }
                js << "]";
            }
            else if (nd.translation.has_value())
            {
                js << ",\"translation\":[" << fmtDouble((*nd.translation)[0]) << ","
                   << fmtDouble((*nd.translation)[1]) << "," << fmtDouble((*nd.translation)[2]) << "]";
            }
            if (!nd.children.empty())
            {
                js << ",\"children\":[";
                for (std::size_t c = 0; c < nd.children.size(); ++c)
                {
                    if (c > 0)
                    {
                        js << ",";
                    }
                    js << nd.children[c];
                }
                js << "]";
            }
            js << "}";
        }
        js << "],";

        if (!cameras.empty())
        {
            js << "\"cameras\":[";
            for (std::size_t i = 0; i < cameras.size(); ++i)
            {
                if (i > 0)
                {
                    js << ",";
                }
                const CameraRec& cam = cameras[i];
                js << "{\"name\":\"" << escapeJson(cam.name) << "\",";
                if (cam.orthographic)
                {
                    js << "\"type\":\"orthographic\",\"orthographic\":{"
                       << "\"xmag\":" << fmtDouble(cam.xmag) << ","
                       << "\"ymag\":" << fmtDouble(cam.ymag) << ","
                       << "\"znear\":" << fmtDouble(cam.znear) << ","
                       << "\"zfar\":" << fmtDouble(cam.zfar) << "}}";
                }
                else
                {
                    js << "\"type\":\"perspective\",\"perspective\":{"
                       << "\"aspectRatio\":" << fmtDouble(cam.aspectRatio) << ","
                       << "\"yfov\":" << fmtDouble(cam.yfov) << ","
                       << "\"znear\":" << fmtDouble(cam.znear) << ","
                       << "\"zfar\":" << fmtDouble(cam.zfar) << "}}";
                }
            }
            js << "],";
        }

        if (!meshes.empty())
        {
            js << "\"meshes\":[";
            for (std::size_t i = 0; i < meshes.size(); ++i)
            {
                if (i > 0)
                {
                    js << ",";
                }
                const MeshRec& m = meshes[i];
                js << "{\"name\":\"" << escapeJson(m.name) << "\",\"primitives\":[";
                for (std::size_t p = 0; p < m.primitives.size(); ++p)
                {
                    if (p > 0)
                    {
                        js << ",";
                    }
                    const PrimitiveRec& pr = m.primitives[p];
                    js << "{\"attributes\":{"
                       << "\"POSITION\":" << pr.posAcc << ","
                       << "\"NORMAL\":" << pr.normAcc << ","
                       << "\"TEXCOORD_0\":" << pr.uvAcc << ","
                       << "\"COLOR_0\":" << pr.colorAcc
                       << "},\"indices\":" << pr.idxAcc
                       << ",\"material\":" << pr.material << "}";
                }
                js << "]}";
            }
            js << "],";
        }

        if (!materials.empty())
        {
            js << "\"materials\":[";
            for (std::size_t i = 0; i < materials.size(); ++i)
            {
                if (i > 0)
                {
                    js << ",";
                }
                const MaterialRec& mat = materials[i];
                const double alphaFactor = (mat.alphaKind == AlphaKind::Blend)
                    ? static_cast<double>(kTranslucentFaceAlpha)
                    : 1.0;
                js << "{\"name\":\"" << escapeJson(mat.name) << "\",\"pbrMetallicRoughness\":{"
                   << "\"baseColorFactor\":[1,1,1," << fmtDouble(alphaFactor) << "],"
                   << "\"metallicFactor\":0,\"roughnessFactor\":1";
                if (mat.baseColorTexture >= 0)
                {
                    js << ",\"baseColorTexture\":{\"index\":" << mat.baseColorTexture << "}";
                }
                js << "}";
                if (mat.alphaKind == AlphaKind::Mask)
                {
                    js << ",\"alphaMode\":\"MASK\",\"alphaCutoff\":0.5";
                }
                else if (mat.alphaKind == AlphaKind::Blend)
                {
                    js << ",\"alphaMode\":\"BLEND\"";
                }
                else
                {
                    js << ",\"alphaMode\":\"OPAQUE\"";
                }
                if (mat.doubleSided)
                {
                    js << ",\"doubleSided\":true";
                }
                js << "}";
            }
            js << "],";
        }

        if (!textures.empty())
        {
            js << "\"samplers\":[{\"magFilter\":9728,\"minFilter\":9984,\"wrapS\":10497,\"wrapT\":10497}],";
            js << "\"textures\":[";
            for (std::size_t i = 0; i < textures.size(); ++i)
            {
                if (i > 0)
                {
                    js << ",";
                }
                js << "{\"sampler\":0,\"source\":" << textures[i] << "}";
            }
            js << "],\"images\":[";
            for (std::size_t i = 0; i < images.size(); ++i)
            {
                if (i > 0)
                {
                    js << ",";
                }
                js << "{\"name\":\"" << escapeJson(images[i].name) << "\",\"bufferView\":" << images[i].bufferView
                   << ",\"mimeType\":\"image/png\"}";
            }
            js << "],";
        }

        if (!accessors.empty())
        {
            js << "\"accessors\":[";
            for (std::size_t i = 0; i < accessors.size(); ++i)
            {
                if (i > 0)
                {
                    js << ",";
                }
                const AccessorRec& ac = accessors[i];
                js << "{\"bufferView\":" << ac.bufferView
                   << ",\"componentType\":" << ac.componentType
                   << ",\"count\":" << ac.count
                   << ",\"type\":\"" << ac.type << "\"";
                if (!ac.minVals.empty() && !ac.maxVals.empty())
                {
                    js << ",\"min\":[" << fmtDouble(ac.minVals[0]) << "," << fmtDouble(ac.minVals[1]) << ","
                       << fmtDouble(ac.minVals[2]) << "]"
                       << ",\"max\":[" << fmtDouble(ac.maxVals[0]) << "," << fmtDouble(ac.maxVals[1]) << ","
                       << fmtDouble(ac.maxVals[2]) << "]";
                }
                js << "}";
            }
            js << "],";
        }

        if (!bufferViews.empty())
        {
            js << "\"bufferViews\":[";
            for (std::size_t i = 0; i < bufferViews.size(); ++i)
            {
                if (i > 0)
                {
                    js << ",";
                }
                const BufferViewRec& bv = bufferViews[i];
                js << "{\"buffer\":0,\"byteOffset\":" << bv.byteOffset << ",\"byteLength\":" << bv.byteLength;
                if (bv.target.has_value())
                {
                    js << ",\"target\":" << *bv.target;
                }
                js << "}";
            }
            js << "],";
        }

        js << "\"buffers\":[{\"byteLength\":" << bin.size() << "}]}";

        const std::string jsonStr = js.str();
        std::vector<std::uint8_t> jsonBytes(jsonStr.begin(), jsonStr.end());
        padBuffer4(jsonBytes, 0x20u); // JSON chunk pads with ASCII space 0x20 per glTF 2.0 spec!

        const std::size_t totalLength = 12u + 8u + jsonBytes.size() + 8u + bin.size();
        if (totalLength > static_cast<std::size_t>(std::numeric_limits<std::uint32_t>::max()))
        {
            return Result<std::vector<std::uint8_t>>::failure("Exported GLB exceeds 4 GiB container limit.");
        }

        std::vector<std::uint8_t> glb;
        glb.reserve(totalLength);
        appendLe32(glb, kGlbContainerMagic);
        appendLe32(glb, kGlbContainerVersion);
        appendLe32(glb, static_cast<std::uint32_t>(totalLength));

        appendLe32(glb, static_cast<std::uint32_t>(jsonBytes.size()));
        appendLe32(glb, kGlbJsonChunkType);
        glb.insert(glb.end(), jsonBytes.begin(), jsonBytes.end());

        appendLe32(glb, static_cast<std::uint32_t>(bin.size()));
        appendLe32(glb, kGlbBinChunkType);
        glb.insert(glb.end(), bin.begin(), bin.end());

        return Result<std::vector<std::uint8_t>>::success(std::move(glb));
    }
    catch (const std::exception& ex)
    {
        return Result<std::vector<std::uint8_t>>::failure(ex.what());
    }
}

} // namespace sed::assets
