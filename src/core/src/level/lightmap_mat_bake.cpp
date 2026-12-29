#include "sed/level/lightmap_mat_bake.hpp"

#include "sed/assets/mat_write.hpp"
#include "sed/level/arch_lighting.hpp"
#include "sed/level/engine_profile.hpp"
#include "sed/level/geometry.hpp"
#include "sed/render/software_snapshot.hpp"
#include "sed/text.hpp"
#include "sed/update/updater.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <map>
#include <numbers>
#include <numeric>
#include <set>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace sed::level
{
namespace
{

using Vec = RayLightVec;
using Tri = RayLightTriangle;
constexpr float kFar = std::numeric_limits<float>::max();
constexpr unsigned kMaxPortalSteps = 256u;

Vec operator+(const Vec a, const Vec b) noexcept { return { a.x + b.x, a.y + b.y, a.z + b.z }; }
Vec operator-(const Vec a, const Vec b) noexcept { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
Vec operator*(const Vec a, const float k) noexcept { return { a.x * k, a.y * k, a.z * k }; }
float dot(const Vec a, const Vec b) noexcept { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec cross(const Vec a, const Vec b) noexcept
{
    return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x };
}
Vec modulate(const Vec a, const Vec b) noexcept { return { a.x * b.x, a.y * b.y, a.z * b.z }; }
Vec lower(const Vec a, const Vec b) noexcept
{
    return { std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z) };
}
Vec upper(const Vec a, const Vec b) noexcept
{
    return { std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z) };
}
float axis(const Vec v, const int i) noexcept { return i == 0 ? v.x : (i == 1 ? v.y : v.z); }
bool finite(const Vec v) noexcept { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }
Vec rgb(const ColorF c) noexcept { return { c.r, c.g, c.b }; }

bool isValidRgbaImage(const assets::RgbaImage& img) noexcept
{
    return img.width >= 1 && img.height >= 1
        && img.rgba.size() == static_cast<std::size_t>(img.width) * static_cast<std::size_t>(img.height) * 4u;
}

bool isPowerOfTwoInRange(const std::int32_t v, const std::int32_t lo, const std::int32_t hi) noexcept
{
    return v >= lo && v <= hi && std::has_single_bit(static_cast<unsigned>(v));
}

std::int32_t choosePowerOfTwo(const double targetSpan, const std::int32_t maxRes) noexcept
{
    const std::int32_t cap = std::clamp(maxRes, 16, 2048);
    std::int32_t best = 16;
    while ( best * 2 <= cap && static_cast<double>(best) * 1.41421356 < targetSpan )
    {
        best *= 2;
    }
    return best;
}

std::array<double, 3> sampleWrappedBilinear(
    const assets::RgbaImage& img,
    const double texelU,
    const double texelV) noexcept
{
    const double u = texelU - 0.5;
    const double v = texelV - 0.5;
    const double fx = std::floor(u);
    const double fy = std::floor(v);
    const double tx = u - fx;
    const double ty = v - fy;

    const auto wrap = [](int idx, const int dim) noexcept -> int
    {
        idx %= dim;
        if ( idx < 0 )
        {
            idx += dim;
        }
        return idx;
    };

    const int x0 = wrap(static_cast<int>(fx), img.width);
    const int y0 = wrap(static_cast<int>(fy), img.height);
    const int x1 = wrap(x0 + 1, img.width);
    const int y1 = wrap(y0 + 1, img.height);

    const auto fetch = [&](const int x, const int y) noexcept -> const std::uint8_t*
    {
        const std::size_t off = (static_cast<std::size_t>(y) * static_cast<std::size_t>(img.width)
            + static_cast<std::size_t>(x)) * 4u;
        return img.rgba.data() + off;
    };

    const std::uint8_t* p00 = fetch(x0, y0);
    const std::uint8_t* p10 = fetch(x1, y0);
    const std::uint8_t* p01 = fetch(x0, y1);
    const std::uint8_t* p11 = fetch(x1, y1);

    const double w00 = (1.0 - tx) * (1.0 - ty);
    const double w10 = tx * (1.0 - ty);
    const double w01 = (1.0 - tx) * ty;
    const double w11 = tx * ty;

    return {
        (w00 * p00[0] + w10 * p10[0] + w01 * p01[0] + w11 * p11[0]) / 255.0,
        (w00 * p00[1] + w10 * p10[1] + w01 * p01[1] + w11 * p11[1]) / 255.0,
        (w00 * p00[2] + w10 * p10[2] + w01 * p01[2] + w11 * p11[2]) / 255.0,
    };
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

    // Dimensions > 1024 (up to 2048) always store 1 mip per std3D_GetValidDimension.
    const int width = cel.width;
    const int height = cel.height;
    const int mipmaps = 1;
    storedMipsOut = mipmaps;

    const std::size_t pixelsTotal = static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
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

    const auto decode5 = [](const unsigned v) noexcept { return static_cast<int>((v * 255u + 15u) / 31u); };
    const auto decode6 = [](const unsigned v) noexcept { return static_cast<int>((v * 255u + 31u) / 63u); };
    const auto quantize = [](const std::uint8_t v, const unsigned maxVal) noexcept
    {
        return static_cast<unsigned>(std::clamp(
            std::lround(static_cast<double>(v) * static_cast<double>(maxVal) / 255.0),
            0L, static_cast<long>(maxVal)));
    };
    const auto neutralGreen = [&](const unsigned rb) noexcept
    {
        const unsigned lo = std::min(2u * rb, 63u);
        const unsigned hi = std::min(2u * rb + 1u, 63u);
        const int target = decode5(rb);
        return std::abs(decode6(hi) - target) < std::abs(decode6(lo) - target) ? hi : lo;
    };

    for ( std::size_t i = 0; i < pixelsTotal; ++i )
    {
        const std::uint8_t pr = cel.rgba[i * 4u];
        const std::uint8_t pg = cel.rgba[i * 4u + 1u];
        const std::uint8_t pb = cel.rgba[i * 4u + 2u];
        const unsigned r5 = quantize(pr, 31u);
        unsigned g6 = quantize(pg, 63u);
        const unsigned b5 = quantize(pb, 31u);
        if ( neutralGreys && pr == pg && pg == pb && r5 == b5 )
        {
            g6 = neutralGreen(r5);
        }
        const unsigned packed = (r5 << 11u) | (g6 << 5u) | b5;
        out.push_back(static_cast<std::byte>(packed & 0xFFu));
        out.push_back(static_cast<std::byte>((packed >> 8u) & 0xFFu));
    }
    return out;
}

struct LmFaceData
{
    int sector{ -1 };
    int surface{ -1 };
    int portal{ -1 };
    bool sky{ false };
    bool ceilingSky{ false };
    Vec normal{};
    Vec albedo{ 1.0f, 1.0f, 1.0f };
    Vec emission{ 0.0f, 0.0f, 0.0f };
    std::size_t firstCorner{};
};

struct LmPrimitive
{
    Tri shape{};
    int face{ -1 };
    std::array<int, 3> corner{};
    int ordinal{};
};

struct LmScene
{
    std::vector<RayLightNode> nodes{};
    std::vector<Tri> triangles{};
    std::vector<LmPrimitive> primitives{};
    std::vector<LmFaceData> faces{};
    std::vector<Vec> cornerRadiance{};
    std::vector<int> roots{};
    std::vector<int> firstTriangle{};
    std::vector<int> endTriangle{};
    bool hasAnyEmission{ false };

    int buildNode(const int begin, const int end)
    {
        Vec low{ kFar, kFar, kFar };
        Vec high{ -kFar, -kFar, -kFar };
        for ( int i = begin; i < end; ++i )
        {
            const Tri& t = primitives[static_cast<std::size_t>(i)].shape;
            low = lower(low, lower(t.a, lower(t.b, t.c)));
            high = upper(high, upper(t.a, upper(t.b, t.c)));
        }
        const int idx = static_cast<int>(nodes.size());
        nodes.push_back({ low, high, -1, -1, begin, end - begin });
        if ( end - begin <= 8 )
        {
            std::sort(primitives.begin() + begin, primitives.begin() + end,
                [](const LmPrimitive& a, const LmPrimitive& b) { return a.ordinal < b.ordinal; });
            return idx;
        }
        const Vec extent = high - low;
        const int dim = extent.x >= extent.y && extent.x >= extent.z ? 0 : (extent.y >= extent.z ? 1 : 2);
        const int mid = begin + (end - begin) / 2;
        const auto center = [dim](const Tri& t) noexcept
        {
            return axis(t.a, dim) + axis(t.b, dim) + axis(t.c, dim);
        };
        std::nth_element(primitives.begin() + begin, primitives.begin() + mid, primitives.begin() + end,
            [&](const LmPrimitive& a, const LmPrimitive& b)
            {
                const float x = center(a.shape);
                const float y = center(b.shape);
                return x == y ? a.ordinal < b.ordinal : x < y;
            });
        const int left = buildNode(begin, mid);
        const int right = buildNode(mid, end);
        nodes[static_cast<std::size_t>(idx)] = { low, high, left, right, 0, 0 };
        return idx;
    }
};

TVector computeInwardSurfaceNormal(const Sector& sector, const Surface& surface) noexcept
{
    TVector n = surface.normal;
    if ( n.Normalize() > 1e-9 )
    {
        return n;
    }
    n = surfaceCalcNormalNewell(sector, surface);
    if ( n.Normalize() > 1e-9 )
    {
        return n;
    }
    return TVector::zero;
}

LmScene buildLmScene(
    const Level& level,
    const std::span<const RayLightingMaterial> rayMaterials,
    const std::span<const RayLightingBlocker> blockers,
    const Level* const worldRadianceLevel)
{
    LmScene scene{};
    const std::size_t sectorCount = level.sectors.size();
    std::map<std::pair<int, int>, const RayLightingMaterial*> overrides{};
    for ( const RayLightingMaterial& m : rayMaterials )
    {
        overrides.emplace(std::pair{ m.sector, m.surface }, &m);
    }
    std::vector<std::vector<Tri>> sectorBlockers(sectorCount);
    for ( const RayLightingBlocker& b : blockers )
    {
        if ( b.sector >= 0 && static_cast<std::size_t>(b.sector) < sectorCount )
        {
            sectorBlockers[static_cast<std::size_t>(b.sector)].push_back(b.triangle);
        }
    }

    for ( std::size_t s = 0; s < sectorCount; ++s )
    {
        const Sector& sector = level.sectors[s];
        scene.firstTriangle.push_back(static_cast<int>(scene.primitives.size()));
        for ( std::size_t f = 0; f < sector.surfaces.size(); ++f )
        {
            const Surface& surf = sector.surfaces[f];
            if ( surf.vertices.size() < 3u )
            {
                continue;
            }
            int portal = -1;
            if ( surf.adjoin.has_value() )
            {
                const auto [ps, pf] = *surf.adjoin;
                if ( ps >= 0 && static_cast<std::size_t>(ps) < sectorCount
                    && pf >= 0 && static_cast<std::size_t>(pf) < level.sectors[static_cast<std::size_t>(ps)].surfaces.size() )
                {
                    const Surface& other = level.sectors[static_cast<std::size_t>(ps)].surfaces[static_cast<std::size_t>(pf)];
                    if ( ((surf.adjoinFlags | other.adjoinFlags) & SAF_BlockLight) == 0 )
                    {
                        portal = ps;
                    }
                }
            }

            LmFaceData fd{};
            fd.sector = static_cast<int>(s);
            fd.surface = static_cast<int>(f);
            fd.portal = portal;
            fd.sky = !surf.adjoin.has_value() && ((surf.surfaceFlags & (SF_SkyHorizon | SF_SkyCeiling)) != 0);
            fd.ceilingSky = !surf.adjoin.has_value() && ((surf.surfaceFlags & SF_SkyCeiling) != 0);
            const TVector n = computeInwardSurfaceNormal(sector, surf);
            if ( n.Length() > 1e-9 )
            {
                fd.normal = { static_cast<float>(n.x), static_cast<float>(n.y), static_cast<float>(n.z) };
            }
            if ( const auto it = overrides.find({ static_cast<int>(s), static_cast<int>(f) }); it != overrides.end() )
            {
                fd.albedo = rgb(it->second->albedo);
                if ( !surf.adjoin.has_value() )
                {
                    fd.sky = fd.sky || it->second->sky;
                    fd.emission = rgb(it->second->emission);
                }
            }
            if ( fd.emission.x > 0.0f || fd.emission.y > 0.0f || fd.emission.z > 0.0f )
            {
                scene.hasAnyEmission = true;
            }
            fd.firstCorner = scene.cornerRadiance.size();
            const std::size_t nVerts = surf.vertices.size();
            for ( std::size_t i = 0; i < nVerts; ++i )
            {
                if ( worldRadianceLevel != nullptr
                    && i < worldRadianceLevel->sectors[s].surfaces[f].texVertices.size() )
                {
                    scene.cornerRadiance.push_back(
                        rgb(worldRadianceLevel->sectors[s].surfaces[f].texVertices[i].color));
                }
                else
                {
                    scene.cornerRadiance.push_back({ 0.0f, 0.0f, 0.0f });
                }
            }

            const int faceIdx = static_cast<int>(scene.faces.size());
            scene.faces.push_back(fd);

            std::vector<Vec> verts(nVerts);
            bool vertsOk = true;
            for ( std::size_t i = 0; i < nVerts; ++i )
            {
                const std::int32_t vIdx = surf.vertices[i];
                if ( vIdx < 0 || static_cast<std::size_t>(vIdx) >= sector.vertices.size() )
                {
                    vertsOk = false;
                    break;
                }
                const Vertex& v = sector.vertices[static_cast<std::size_t>(vIdx)];
                verts[i] = { static_cast<float>(v.x), static_cast<float>(v.y), static_cast<float>(v.z) };
            }
            if ( !vertsOk )
            {
                continue;
            }
            for ( std::size_t i = 1; i + 1 < nVerts; ++i )
            {
                const Vec area = cross(verts[i] - verts[0], verts[i + 1] - verts[0]);
                if ( dot(area, area) <= 0.0f )
                {
                    continue;
                }
                scene.primitives.push_back(LmPrimitive{
                    Tri{ verts[0], verts[i], verts[i + 1] },
                    faceIdx,
                    { 0, static_cast<int>(i), static_cast<int>(i + 1) },
                    static_cast<int>(scene.primitives.size()) });
            }
        }
        for ( const Tri& tri : sectorBlockers[s] )
        {
            scene.primitives.push_back(LmPrimitive{
                tri,
                -1,
                { 0, 0, 0 },
                static_cast<int>(scene.primitives.size()) });
        }
        const int end = static_cast<int>(scene.primitives.size());
        scene.endTriangle.push_back(end);
        scene.roots.push_back(scene.firstTriangle.back() < end ? scene.buildNode(scene.firstTriangle.back(), end) : -1);
    }

    scene.triangles.reserve(scene.primitives.size());
    for ( const LmPrimitive& p : scene.primitives )
    {
        scene.triangles.push_back(p.shape);
    }
    return scene;
}

struct TraceOutcome
{
    int triangle{ -1 };
    float u{};
    float v{};
    bool hitBlocker{ false };
};

TraceOutcome traceLmRay(
    const LmScene& scene,
    const Vec origin,
    const Vec direction,
    int sector,
    const float minDist,
    const float maxDist,
    const bool include3doBlockers,
    std::uint64_t& queryCount)
{
    if ( sector < 0 || static_cast<std::size_t>(sector) >= scene.roots.size() )
    {
        return TraceOutcome{};
    }
    RayLightRay ray{ origin, direction, minDist, maxDist, scene.roots[static_cast<std::size_t>(sector)] };
    for ( unsigned step = 0; step <= kMaxPortalSteps; ++step )
    {
        ++queryCount;
        RayLightHit hit{};
        const std::span<const RayLightRay> packets(&ray, 1u);
        const std::span<RayLightHit> responses(&hit, 1u);
        if ( !intersectRayLightingCpu(scene.triangles, scene.nodes, packets, responses) )
        {
            return TraceOutcome{};
        }
        if ( hit.triangle < 0 )
        {
            return TraceOutcome{};
        }
        const LmPrimitive& prim = scene.primitives[static_cast<std::size_t>(hit.triangle)];
        if ( prim.face < 0 )
        {
            if ( !include3doBlockers )
            {
                ray.minDistance = hit.distance;
                if ( !(ray.maxDistance > ray.minDistance) )
                {
                    return TraceOutcome{};
                }
                continue;
            }
            return TraceOutcome{ hit.triangle, hit.u, hit.v, true };
        }
        const LmFaceData& face = scene.faces[static_cast<std::size_t>(prim.face)];
        if ( face.portal >= 0 )
        {
            if ( dot(face.normal, ray.direction) < 0.0f )
            {
                const float consumed = hit.distance;
                sector = face.portal;
                const Tri& t = scene.triangles[static_cast<std::size_t>(hit.triangle)];
                ray.origin = t.a + (t.b - t.a) * hit.u + (t.c - t.a) * hit.v;
                ray.minDistance = 0.0f;
                if ( ray.maxDistance < kFar )
                {
                    ray.maxDistance = std::max(0.0f, ray.maxDistance - consumed);
                    if ( !(ray.maxDistance > ray.minDistance) )
                    {
                        return TraceOutcome{};
                    }
                }
                ray.root = scene.roots[static_cast<std::size_t>(sector)];
            }
            else
            {
                ray.minDistance = hit.distance;
                if ( !(ray.maxDistance > ray.minDistance) )
                {
                    return TraceOutcome{};
                }
            }
            continue;
        }
        return TraceOutcome{ hit.triangle, hit.u, hit.v, false };
    }
    return TraceOutcome{};
}

bool pointInPolygon2D(
    const double px, const double py,
    const std::vector<double>& polyX,
    const std::vector<double>& polyY) noexcept
{
    bool inside = false;
    const std::size_t n = polyX.size();
    for ( std::size_t i = 0, j = n - 1u; i < n; j = i++ )
    {
        const double xi = polyX[i], yi = polyY[i];
        const double xj = polyX[j], yj = polyY[j];
        const bool intersect = ((yi > py) != (yj > py))
            && (px < (xj - xi) * (py - yi) / ((yj - yi) == 0.0 ? 1e-18 : (yj - yi)) + xi);
        if ( intersect )
        {
            inside = !inside;
        }
    }
    return inside;
}

std::pair<double, double> closestPointOnPolygonBoundary2D(
    const double px, const double py,
    const std::vector<double>& polyX,
    const std::vector<double>& polyY,
    double& distSqOut) noexcept
{
    distSqOut = std::numeric_limits<double>::infinity();
    double bestX = polyX.front();
    double bestY = polyY.front();
    const std::size_t n = polyX.size();
    for ( std::size_t i = 0; i < n; ++i )
    {
        const std::size_t j = (i + 1u) % n;
        const double ax = polyX[i], ay = polyY[i];
        const double bx = polyX[j], by = polyY[j];
        const double abx = bx - ax, aby = by - ay;
        const double abLenSq = abx * abx + aby * aby;
        const double t = abLenSq > 1e-18 ? std::clamp(((px - ax) * abx + (py - ay) * aby) / abLenSq, 0.0, 1.0) : 0.0;
        const double qx = ax + t * abx;
        const double qy = ay + t * aby;
        const double dx = px - qx, dy = py - qy;
        const double dSq = dx * dx + dy * dy;
        if ( dSq < distSqOut )
        {
            distSqOut = dSq;
            bestX = qx;
            bestY = qy;
        }
    }
    return { bestX, bestY };
}

double deterministicHash01(const std::int32_t x, const std::int32_t y, const std::int32_t s) noexcept
{
    std::uint32_t h = static_cast<std::uint32_t>(x) * 374761393u
        ^ static_cast<std::uint32_t>(y) * 668265263u
        ^ static_cast<std::uint32_t>(s) * 2246822519u;
    h = (h ^ (h >> 13u)) * 1274126177u;
    h ^= (h >> 16u);
    return static_cast<double>(h & 0xFFFFFFu) / static_cast<double>(0x1000000u);
}

std::vector<Vec> cosineHemisphereSamples(const std::uint32_t count)
{
    std::vector<Vec> dirs;
    dirs.reserve(count);
    for ( std::uint32_t i = 0; i < count; ++i )
    {
        const double r2 = (static_cast<double>(i) + 0.5) / static_cast<double>(count);
        const double angle = static_cast<double>(i) * (std::numbers::pi * (3.0 - std::sqrt(5.0)));
        dirs.push_back(Vec{
            static_cast<float>(std::sqrt(r2) * std::cos(angle)),
            static_cast<float>(std::sqrt(r2) * std::sin(angle)),
            static_cast<float>(std::sqrt(1.0 - r2)) });
    }
    return dirs;
}

double applyToneMapChannel(const double value, const LightmapToneMap mode) noexcept
{
    const double nonNeg = std::max(0.0, value);
    if ( mode == LightmapToneMap::Reinhard )
    {
        return nonNeg / (1.0 + nonNeg);
    }
    return std::clamp(nonNeg, 0.0, 1.0);
}

} // namespace

LightmapMatBakeResult bakeSurfaceLightmapsToMat(
    Level& level,
    const LightmapMatBakeOptions& options,
    const MaterialImageResolver& resolver,
    const std::span<const RayLightingMaterial> rayMaterials,
    const std::span<const RayLightingBlocker> blockers,
    const LightingProgressCallback& progress)
{
    LightmapMatBakeResult result{};
    result.existingTextureSlots = std::max(0, options.existingTextureSlotCount);

    if ( options.targets.empty() )
    {
        result.error = "Lightmap MAT bake requires at least one target surface.";
        return result;
    }
    if ( !resolver )
    {
        result.error = "Lightmap MAT bake requires a MaterialImageResolver.";
        return result;
    }
    if ( !isPowerOfTwoInRange(options.maxResolution, 16, 2048) )
    {
        result.error = "maxResolution must be a power of two in [16, 2048].";
        return result;
    }
    if ( options.overrideWidth != 0 && !isPowerOfTwoInRange(options.overrideWidth, 16, 2048) )
    {
        result.error = "overrideWidth must be 0 or a power of two in [16, 2048].";
        return result;
    }
    if ( options.overrideHeight != 0 && !isPowerOfTwoInRange(options.overrideHeight, 16, 2048) )
    {
        result.error = "overrideHeight must be 0 or a power of two in [16, 2048].";
        return result;
    }
    if ( !std::isfinite(options.texelsPerJku) || !(options.texelsPerJku > 0.0) )
    {
        result.error = "texelsPerJku must be finite and positive.";
        return result;
    }
    if ( options.mipmaps < 1 || options.mipmaps > assets::kRetailMatMipLevels )
    {
        result.error = "mipmaps must be between 1 and 4.";
        return result;
    }
    if ( options.supersample < 1 || options.supersample > 4 )
    {
        result.error = "supersample must be between 1 and 4.";
        return result;
    }
    if ( options.edgeDilationPixels < 0 || options.edgeDilationPixels > 8 )
    {
        result.error = "edgeDilationPixels must be between 0 and 8.";
        return result;
    }
    if ( !std::isfinite(options.exposure) || !(options.exposure > 0.0) )
    {
        result.error = "exposure must be finite and positive.";
        return result;
    }
    if ( !std::isfinite(options.ambientFloor) || options.ambientFloor < 0.0 || options.ambientFloor > 1.0 )
    {
        result.error = "ambientFloor must be finite and in [0, 1].";
        return result;
    }
    if ( options.rayOptions.samples == 0 || options.rayOptions.samples > kRayLightingMaxSamples
        || options.rayOptions.bounces > kRayLightingMaxBounces
        || !std::isfinite(options.rayOptions.reflectivity)
        || options.rayOptions.reflectivity < 0.0 || options.rayOptions.reflectivity > 1.0
        || !std::isfinite(options.rayOptions.skyIntensity)
        || options.rayOptions.skyIntensity < 0.0 || options.rayOptions.skyIntensity > 1000.0
        || !std::isfinite(options.rayOptions.skyColor.r) || options.rayOptions.skyColor.r < 0.0f || options.rayOptions.skyColor.r > 1.0f
        || !std::isfinite(options.rayOptions.skyColor.g) || options.rayOptions.skyColor.g < 0.0f || options.rayOptions.skyColor.g > 1.0f
        || !std::isfinite(options.rayOptions.skyColor.b) || options.rayOptions.skyColor.b < 0.0f || options.rayOptions.skyColor.b > 1.0f )
    {
        result.error = "Invalid ray lighting options for lightmap MAT bake.";
        return result;
    }

    // Validate all targets and resolve all base MAT images before any mutation (failure-atomic).
    struct PreparedTarget
    {
        SurfaceRef ref{};
        SurfaceTiledUvBackup backup{};
        assets::RgbaImage baseImage{};
        double basePixelsPerUnitU{ 1.0 };
        double basePixelsPerUnitV{ 1.0 };
        std::vector<TVector> cornerPts{};
        TVector normal{};
        TVector tU{};
        TVector tV{};
        std::vector<double> pixU{};
        std::vector<double> pixV{};
        double minU{};
        double maxU{};
        double minV{};
        double maxV{};
        double spanU{};
        double spanV{};
        TVector dPdU{};
        TVector dPdV{};
        std::int32_t outW{};
        std::int32_t outH{};
        std::int32_t storedMips{};
        std::int32_t uvDomainW{};
        std::int32_t uvDomainH{};
        bool oversizedSingleMipEnforced{ false };
        std::int32_t originalLightMode{ 3 };
        bool assignLogicalId{ false };
        std::uint64_t nextLogicalId{ 0 };
    };

    std::set<std::pair<std::int32_t, std::int32_t>> seenTargets{};
    std::vector<PreparedTarget> prepared{};
    prepared.reserve(options.targets.size());
    std::unordered_map<std::string, assets::RgbaImage> imageCache{};
    std::uint64_t stagedLogicalId = level.nextLogicalId;
    const double ppu = std::max(1.0, levelPixelPerUnit(level));
    // JK and MotS engines that take MATs over 256 pixels cover a side with at most 256 units.
    const assets::MatUnitRule matUnitRule = matUnitRuleFor(level.kind, assets::MatUnitRule::atMost256);

    for ( const SurfaceRef& ref : options.targets )
    {
        if ( !seenTargets.emplace(ref.sector, ref.surface).second )
        {
            result.error = "Duplicate target surface in lightmap MAT bake request.";
            return result;
        }
        if ( ref.sector < 0 || static_cast<std::size_t>(ref.sector) >= level.sectors.size() )
        {
            result.error = "Target sector index is out of range.";
            return result;
        }
        const Sector& sector = level.sectors[static_cast<std::size_t>(ref.sector)];
        if ( ref.surface < 0 || static_cast<std::size_t>(ref.surface) >= sector.surfaces.size() )
        {
            result.error = "Target surface index is out of range.";
            return result;
        }
        const Surface& surface = sector.surfaces[static_cast<std::size_t>(ref.surface)];
        if ( surface.adjoin.has_value() )
        {
            result.error = "Adjoin portal surfaces cannot be lightmap-MAT baked.";
            return result;
        }
        if ( (surface.surfaceFlags & (SF_SkyHorizon | SF_SkyCeiling)) != 0 )
        {
            result.error = "Sky surfaces cannot be lightmap-MAT baked.";
            return result;
        }
        if ( surface.vertices.size() < 3u || surface.texVertices.size() != surface.vertices.size() )
        {
            result.error = "Target surface must have at least 3 vertices with matching texture vertices.";
            return result;
        }

        PreparedTarget pt{};
        pt.ref = ref;
        pt.originalLightMode = surface.light;

        // Reuse matching prior backup if re-baking; otherwise snapshot current tiled state.
        const SurfaceTiledUvBackup* foundPrior = nullptr;
        for ( const SurfaceTiledUvBackup& b : options.priorBackups )
        {
            if ( (b.target == ref || (surface.logicalId != 0 && b.logicalId == surface.logicalId))
                && b.originalTexVertices.size() == surface.vertices.size() )
            {
                foundPrior = &b;
                break;
            }
        }
        if ( foundPrior != nullptr )
        {
            pt.backup = *foundPrior;
            pt.backup.target = ref;
        }
        else
        {
            pt.backup.target = ref;
            if ( surface.logicalId != 0 )
            {
                pt.backup.logicalId = surface.logicalId;
            }
            else
            {
                pt.assignLogicalId = true;
                pt.nextLogicalId = stagedLogicalId++;
                pt.backup.logicalId = pt.nextLogicalId;
            }
            pt.backup.originalMaterial = surface.material;
            if ( pt.backup.originalMaterial.empty()
                && surface.nMat >= 0
                && static_cast<std::size_t>(surface.nMat) < level.materials.size() )
            {
                pt.backup.originalMaterial = level.materials[static_cast<std::size_t>(surface.nMat)];
            }
            pt.backup.originalNMat = surface.nMat;
            pt.backup.originalUScale = surface.uScale;
            pt.backup.originalVScale = surface.vScale;
            pt.backup.uvCoordinateSpace = level.uvCoordinateSpace;
            pt.backup.originalTexVertices = surface.texVertices;
        }

        const std::string baseMatName = pt.backup.originalMaterial.empty() ? "dflt.mat" : pt.backup.originalMaterial;
        const std::string cacheKey = text::lowerAscii(baseMatName);
        if ( const auto cached = imageCache.find(cacheKey); cached != imageCache.end() )
        {
            pt.baseImage = cached->second;
        }
        else
        {
            const auto imgOpt = resolver(baseMatName);
            if ( !imgOpt.has_value() || !isValidRgbaImage(*imgOpt) )
            {
                result.error = "Failed to resolve base material image for '" + baseMatName + "'.";
                return result;
            }
            imageCache.emplace(cacheKey, *imgOpt);
            pt.baseImage = *imgOpt;
        }
        pt.basePixelsPerUnitU = assets::matPixelsPerUnit(pt.baseImage.width, matUnitRule);
        pt.basePixelsPerUnitV = assets::matPixelsPerUnit(pt.baseImage.height, matUnitRule);

        const std::size_t cornerCount = surface.vertices.size();
        pt.cornerPts.resize(cornerCount);
        for ( std::size_t i = 0; i < cornerCount; ++i )
        {
            const std::int32_t vIdx = surface.vertices[i];
            if ( vIdx < 0 || static_cast<std::size_t>(vIdx) >= sector.vertices.size() )
            {
                result.error = "Target surface references an out-of-range sector vertex.";
                return result;
            }
            const Vertex& v = sector.vertices[static_cast<std::size_t>(vIdx)];
            pt.cornerPts[i] = { v.x, v.y, v.z };
        }

        pt.normal = computeInwardSurfaceNormal(sector, surface);
        if ( pt.normal.Length() <= 1e-9 )
        {
            result.error = "Target surface has a degenerate normal.";
            return result;
        }
        computeSurfaceOrthonormalFrame(pt.normal, pt.tU, pt.tV);

        pt.pixU.resize(cornerCount);
        pt.pixV.resize(cornerCount);
        for ( std::size_t i = 0; i < cornerCount; ++i )
        {
            const TexVertex& tv = pt.backup.originalTexVertices[i];
            if ( pt.backup.uvCoordinateSpace == UvCoordinateSpace::TexturePixels )
            {
                pt.pixU[i] = static_cast<double>(tv.u);
                pt.pixV[i] = static_cast<double>(tv.v);
            }
            else
            {
                pt.pixU[i] = static_cast<double>(tv.u) * static_cast<double>(pt.baseImage.width);
                pt.pixV[i] = static_cast<double>(tv.v) * static_cast<double>(pt.baseImage.height);
            }
        }
        pt.minU = *std::min_element(pt.pixU.begin(), pt.pixU.end());
        pt.maxU = *std::max_element(pt.pixU.begin(), pt.pixU.end());
        pt.minV = *std::min_element(pt.pixV.begin(), pt.pixV.end());
        pt.maxV = *std::max_element(pt.pixV.begin(), pt.pixV.end());

        if ( !(pt.maxU - pt.minU > 1e-5) || !(pt.maxV - pt.minV > 1e-5) )
        {
            for ( std::size_t i = 0; i < cornerCount; ++i )
            {
                pt.pixU[i] = pt.cornerPts[i].Dot(pt.tU) * ppu;
                pt.pixV[i] = pt.cornerPts[i].Dot(pt.tV) * ppu;
            }
            pt.minU = *std::min_element(pt.pixU.begin(), pt.pixU.end());
            pt.maxU = *std::max_element(pt.pixU.begin(), pt.pixU.end());
            pt.minV = *std::min_element(pt.pixV.begin(), pt.pixV.end());
            pt.maxV = *std::max_element(pt.pixV.begin(), pt.pixV.end());
        }

        pt.spanU = std::max(1e-3, pt.maxU - pt.minU);
        pt.spanV = std::max(1e-3, pt.maxV - pt.minV);

        pt.dPdU = pt.tU.Scaled(1.0 / ppu);
        pt.dPdV = pt.tV.Scaled(1.0 / ppu);
        double bestDet = 0.0;
        for ( std::size_t i = 1; i + 1 < cornerCount; ++i )
        {
            for ( std::size_t j = i + 1; j < cornerCount; ++j )
            {
                const double du1 = pt.pixU[i] - pt.pixU[0];
                const double dv1 = pt.pixV[i] - pt.pixV[0];
                const double du2 = pt.pixU[j] - pt.pixU[0];
                const double dv2 = pt.pixV[j] - pt.pixV[0];
                const double det = du1 * dv2 - dv1 * du2;
                if ( std::abs(det) > std::abs(bestDet) )
                {
                    bestDet = det;
                    const TVector dp1 = pt.cornerPts[i] - pt.cornerPts[0];
                    const TVector dp2 = pt.cornerPts[j] - pt.cornerPts[0];
                    const double invDet = 1.0 / det;
                    pt.dPdU = (dp1.Scaled(dv2) - dp2.Scaled(dv1)).Scaled(invDet);
                    pt.dPdV = (dp2.Scaled(du1) - dp1.Scaled(du2)).Scaled(invDet);
                }
            }
        }

        const double worldSpanU = pt.spanU * pt.dPdU.Length();
        const double worldSpanV = pt.spanV * pt.dPdV.Length();
        pt.outW = options.overrideWidth > 0
            ? options.overrideWidth
            : choosePowerOfTwo(worldSpanU * options.texelsPerJku, options.maxResolution);
        pt.outH = options.overrideHeight > 0
            ? options.overrideHeight
            : choosePowerOfTwo(worldSpanV * options.texelsPerJku, options.maxResolution);

        const bool oversized = std::max(pt.outW, pt.outH) > kOversizedMatUvDomain;
        pt.oversizedSingleMipEnforced = oversized;
        pt.storedMips = oversized ? 1 : std::clamp(options.mipmaps, 1, assets::kRetailMatMipLevels);
        pt.uvDomainW = assets::matUnits(pt.outW, matUnitRule);
        pt.uvDomainH = assets::matUnits(pt.outH, matUnitRule);
        if ( oversized && options.mipmaps > 1 )
        {
            result.warnings.push_back(
                "Surface " + std::to_string(ref.sector) + "/" + std::to_string(ref.surface)
                + " baked at " + std::to_string(pt.outW) + "x" + std::to_string(pt.outH)
                + " (>256 px): enforced 1 stored mip and 256-UV domain per std3D_GetValidDimension.");
        }

        prepared.push_back(std::move(pt));
    }

    // Solve multi-bounce world corner radiance once when diffuse bounces are enabled.
    Level worldGiLevel{};
    const Level* worldRadiancePtr = nullptr;
    if ( options.rayOptions.bounces > 0 )
    {
        worldGiLevel.kind = level.kind;
        worldGiLevel.extendedRgbLightingForJk = level.extendedRgbLightingForJk;
        worldGiLevel.header = level.header;
        worldGiLevel.sectors = level.sectors;
        worldGiLevel.lights = level.lights;
        std::vector<std::int32_t> allSectors(worldGiLevel.sectors.size());
        std::iota(allSectors.begin(), allSectors.end(), 0);
        const auto giRes = bakeRayLighting(worldGiLevel, allSectors, options.rayOptions, rayMaterials, blockers, {}, progress);
        if ( !giRes.succeeded )
        {
            result.error = giRes.message.empty() ? "World ray GI pre-pass failed." : giRes.message;
            return result;
        }
        result.totalRays += giRes.rays;
        worldRadiancePtr = &worldGiLevel;
    }

    const LmScene scene = buildLmScene(level, rayMaterials, blockers, worldRadiancePtr);
    const std::vector<Vec> hemiDirs = cosineHemisphereSamples(options.rayOptions.samples);
    const Vec skyVec = rgb(options.rayOptions.skyColor) * static_cast<float>(options.rayOptions.skyIntensity);
    const bool needHemisphereGather = options.rayOptions.samples > 0
        && (options.rayOptions.skyIntensity > 0.0 || options.rayOptions.bounces > 0 || scene.hasAnyEmission);

    Vec sunAnchorPos{ 0.0f, 0.0f, 0.0f };
    for ( const SedLight& light : level.lights )
    {
        if ( (light.flags & LF_SunAnchor) != 0 )
        {
            sunAnchorPos = {
                static_cast<float>(light.position.x),
                static_cast<float>(light.position.y),
                static_cast<float>(light.position.z) };
            break;
        }
    }

    std::string prefix = options.outputMaterialPrefix.empty() ? "lm_" : text::lowerAscii(options.outputMaterialPrefix);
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

    std::unordered_map<std::string, std::size_t> matBySha{};
    std::vector<LightmapSurfaceReport> stagedReports{};
    stagedReports.reserve(prepared.size());
    std::vector<std::vector<TexVertex>> stagedLevelSpaceUvs(prepared.size());

    for ( std::size_t idx = 0; idx < prepared.size(); ++idx )
    {
        if ( progress && !progress(idx, prepared.size()) )
        {
            result.error = "Lightmap MAT bake cancelled.";
            return result;
        }
        const PreparedTarget& pt = prepared[idx];
        const Vec normalF{
            static_cast<float>(pt.normal.x),
            static_cast<float>(pt.normal.y),
            static_cast<float>(pt.normal.z) };
        const Vec tangentU{
            static_cast<float>(pt.tU.x),
            static_cast<float>(pt.tU.y),
            static_cast<float>(pt.tU.z) };
        const Vec tangentV{
            static_cast<float>(pt.tV.x),
            static_cast<float>(pt.tV.y),
            static_cast<float>(pt.tV.z) };

        double polyCenterU = 0.0;
        double polyCenterV = 0.0;
        for ( std::size_t k = 0; k < pt.pixU.size(); ++k )
        {
            polyCenterU += pt.pixU[k];
            polyCenterV += pt.pixV[k];
        }
        polyCenterU /= static_cast<double>(pt.pixU.size());
        polyCenterV /= static_cast<double>(pt.pixV.size());

        const std::size_t texelCount = static_cast<std::size_t>(pt.outW) * static_cast<std::size_t>(pt.outH);
        assets::RgbaImage composite{};
        composite.width = pt.outW;
        composite.height = pt.outH;
        composite.rgba.assign(texelCount * 4u, 0u);
        std::vector<std::uint8_t> validMask(texelCount, 0u);

        const double texelStepU = pt.spanU / static_cast<double>(pt.outW);
        const double texelStepV = pt.spanV / static_cast<double>(pt.outH);
        const double borderTolSq = 0.55 * 0.55 * (texelStepU * texelStepU + texelStepV * texelStepV);

        double sumIrrR = 0.0, sumIrrG = 0.0, sumIrrB = 0.0;
        double minIrr = std::numeric_limits<double>::infinity();
        double maxIrr = 0.0;
        std::size_t validTexels = 0;
        std::size_t shadowedTexels = 0;

        const int ss = options.supersample;
        const double invSs = 1.0 / static_cast<double>(ss);
        const double invSsSq = invSs * invSs;

        for ( std::int32_t y = 0; y < pt.outH; ++y )
        {
            for ( std::int32_t x = 0; x < pt.outW; ++x )
            {
                const double centerU = pt.minU + (static_cast<double>(x) + 0.5) * texelStepU;
                const double centerV = pt.minV + (static_cast<double>(y) + 0.5) * texelStepV;
                bool inside = pointInPolygon2D(centerU, centerV, pt.pixU, pt.pixV);
                if ( !inside )
                {
                    double dSq = 0.0;
                    (void)closestPointOnPolygonBoundary2D(centerU, centerV, pt.pixU, pt.pixV, dSq);
                    inside = dSq <= borderTolSq;
                }
                if ( !inside )
                {
                    continue;
                }

                double accOutR = 0.0, accOutG = 0.0, accOutB = 0.0;
                double accIrrR = 0.0, accIrrG = 0.0, accIrrB = 0.0;
                bool texelShadowed = false;

                for ( int sy = 0; sy < ss; ++sy )
                {
                    for ( int sx = 0; sx < ss; ++sx )
                    {
                        double uU = pt.minU + (static_cast<double>(x) + (static_cast<double>(sx) + 0.5) * invSs) * texelStepU;
                        double uV = pt.minV + (static_cast<double>(y) + (static_cast<double>(sy) + 0.5) * invSs) * texelStepV;
                        const auto albedo = sampleWrappedBilinear(
                            pt.baseImage, uU * pt.basePixelsPerUnitU, uV * pt.basePixelsPerUnitV);

                        // Clamp ray origin strictly inside the polygon so edge subsamples stay inside the owning sector.
                        if ( !pointInPolygon2D(uU, uV, pt.pixU, pt.pixV) )
                        {
                            double dSq = 0.0;
                            const auto [cx, cy] = closestPointOnPolygonBoundary2D(uU, uV, pt.pixU, pt.pixV, dSq);
                            uU = cx + (polyCenterU - cx) * 1e-3;
                            uV = cy + (polyCenterV - cy) * 1e-3;
                        }
                        else
                        {
                            uU = uU + (polyCenterU - uU) * 1e-4;
                            uV = uV + (polyCenterV - uV) * 1e-4;
                        }

                        const TVector worldPos = pt.cornerPts[0]
                            + pt.dPdU.Scaled(uU - pt.pixU[0])
                            + pt.dPdV.Scaled(uV - pt.pixV[0]);
                        const Vec rayOrigin{
                            static_cast<float>(worldPos.x + pt.normal.x * 2e-3),
                            static_cast<float>(worldPos.y + pt.normal.y * 2e-3),
                            static_cast<float>(worldPos.z + pt.normal.z * 2e-3) };

                        Vec irr{ 0.0f, 0.0f, 0.0f };

                        // 1. Direct editor lights (point + sun, with world & 3DO blocker shadow rays).
                        const bool useExtendedRgb = supportsArchLighting(level);
                        for ( const SedLight& light : level.lights )
                        {
                            if ( (light.flags & LF_SunAnchor) != 0 )
                            {
                                continue;
                            }
                            const bool isSun = (light.flags & LF_Sun) != 0;
                            const bool isMultiply = (light.flags & LF_Multiply) != 0
                                && !isSun && !useExtendedRgb;
                            if ( isMultiply )
                            {
                                continue;
                            }
                            const double effInt = useExtendedRgb
                                ? light.effectiveRgbIntensity() : light.intensity;
                            if ( !(effInt > 0.0) || !std::isfinite(effInt) )
                            {
                                continue;
                            }
                            const Vec lPos{
                                static_cast<float>(light.position.x),
                                static_cast<float>(light.position.y),
                                static_cast<float>(light.position.z) };
                            const bool noBlock = (light.flags & LF_NoBlock) != 0;

                            if ( isSun )
                            {
                                const Vec raw = lPos - sunAnchorPos;
                                const float len = std::sqrt(dot(raw, raw));
                                if ( !(len > 1e-6f) || !std::isfinite(len) )
                                {
                                    continue;
                                }
                                const Vec sunDir = raw * (1.0f / len);
                                const float cosA = dot(normalF, sunDir);
                                if ( !(cosA > 0.0f) )
                                {
                                    continue;
                                }
                                bool reachesSky = noBlock;
                                float horizonFade = 1.0f;
                                if ( !noBlock )
                                {
                                    const TraceOutcome hit = traceLmRay(
                                        scene, rayOrigin, sunDir, pt.ref.sector, 1e-4f, kFar,
                                        options.rayOptions.cast3doDirectShadows, result.totalRays);
                                    if ( hit.triangle >= 0 && !hit.hitBlocker )
                                    {
                                        const int fIdx = scene.primitives[static_cast<std::size_t>(hit.triangle)].face;
                                        if ( fIdx >= 0 && scene.faces[static_cast<std::size_t>(fIdx)].sky )
                                        {
                                            reachesSky = true;
                                            if ( scene.faces[static_cast<std::size_t>(fIdx)].ceilingSky )
                                            {
                                                horizonFade = std::clamp(100.0f * sunDir.z, 0.0f, 1.0f);
                                            }
                                        }
                                    }
                                    if ( !reachesSky )
                                    {
                                        texelShadowed = true;
                                    }
                                }
                                if ( reachesSky )
                                {
                                    irr = irr + rgb(light.color) * (static_cast<float>(effInt) * cosA * horizonFade);
                                }
                            }
                            else
                            {
                                if ( !(light.range > 0.0) || !std::isfinite(light.range) )
                                {
                                    continue;
                                }
                                const Vec delta{
                                    static_cast<float>(light.position.x - worldPos.x),
                                    static_cast<float>(light.position.y - worldPos.y),
                                    static_cast<float>(light.position.z - worldPos.z) };
                                const float dist = std::sqrt(dot(delta, delta));
                                const float rangeF = static_cast<float>(light.range);
                                if ( !std::isfinite(dist) || dist >= rangeF )
                                {
                                    continue;
                                }
                                const float cosA = dist > 1e-6f ? dot(delta, normalF) / dist : 1.0f;
                                if ( !(cosA > 0.0f) )
                                {
                                    continue;
                                }
                                if ( !noBlock && dist > 3e-3f )
                                {
                                    const Vec dir = delta * (1.0f / dist);
                                    const TraceOutcome hit = traceLmRay(
                                        scene, rayOrigin, dir, pt.ref.sector, 1e-4f, dist - 2e-3f,
                                        options.rayOptions.cast3doDirectShadows, result.totalRays);
                                    if ( hit.triangle >= 0 )
                                    {
                                        texelShadowed = true;
                                        continue;
                                    }
                                }
                                const float falloff = (rangeF - dist) / rangeF;
                                const float ndotl = options.rayOptions.direct.angleShading ? cosA : 1.0f;
                                const float weight = falloff * falloff * ndotl;
                                irr = irr + rgb(light.color) * (static_cast<float>(effInt) * weight);
                            }
                        }

                        // Apply LF_Multiply lights (plain JKDF2/non-extended only) after additive direct sources.
                        if ( !useExtendedRgb )
                        {
                            for ( const SedLight& light : level.lights )
                            {
                                if ( (light.flags & LF_Multiply) == 0 || (light.flags & (LF_Sun | LF_SunAnchor)) != 0
                                    || !(light.range > 0.0) || !std::isfinite(light.range) || !std::isfinite(light.intensity) )
                                {
                                    continue;
                                }
                                const Vec delta{
                                    static_cast<float>(light.position.x - worldPos.x),
                                    static_cast<float>(light.position.y - worldPos.y),
                                    static_cast<float>(light.position.z - worldPos.z) };
                                const float dist = std::sqrt(dot(delta, delta));
                                const float rangeF = static_cast<float>(light.range);
                                if ( !std::isfinite(dist) || dist >= rangeF || dot(delta, normalF) <= 0.0f )
                                {
                                    continue;
                                }
                                const bool noBlock = (light.flags & LF_NoBlock) != 0;
                                if ( !noBlock && dist > 3e-3f )
                                {
                                    const TraceOutcome hit = traceLmRay(
                                        scene, rayOrigin, delta * (1.0f / dist), pt.ref.sector, 1e-4f, dist - 2e-3f,
                                        options.rayOptions.cast3doDirectShadows, result.totalRays);
                                    if ( hit.triangle >= 0 )
                                    {
                                        continue;
                                    }
                                }
                                const float falloff = (rangeF - dist) / rangeF;
                                const float w = falloff * falloff;
                                const auto mulFactor = [&](const float ch) noexcept
                                {
                                    return 1.0f + (ch * static_cast<float>(light.intensity) - 1.0f) * w;
                                };
                                irr = Vec{
                                    irr.x * mulFactor(light.color.r),
                                    irr.y * mulFactor(light.color.g),
                                    irr.z * mulFactor(light.color.b) };
                            }
                        }

                        // 2. Sky + Emissive + Multi-bounce diffuse GI hemisphere gather.
                        if ( needHemisphereGather )
                        {
                            const double rot = deterministicHash01(x, y, sy * ss + sx) * (2.0 * std::numbers::pi);
                            const float cr = static_cast<float>(std::cos(rot));
                            const float sr = static_cast<float>(std::sin(rot));
                            Vec gather{ 0.0f, 0.0f, 0.0f };
                            for ( const Vec& local : hemiDirs )
                            {
                                const float rx = local.x * cr - local.y * sr;
                                const float ry = local.x * sr + local.y * cr;
                                const Vec rayDir = tangentU * rx + tangentV * ry + normalF * local.z;
                                const TraceOutcome hit = traceLmRay(
                                    scene, rayOrigin, rayDir, pt.ref.sector, 1e-4f, kFar,
                                    true, result.totalRays);
                                if ( hit.triangle < 0 || hit.hitBlocker )
                                {
                                    continue;
                                }
                                const LmPrimitive& p = scene.primitives[static_cast<std::size_t>(hit.triangle)];
                                if ( p.face < 0 )
                                {
                                    continue;
                                }
                                const LmFaceData& f = scene.faces[static_cast<std::size_t>(p.face)];
                                if ( f.sky )
                                {
                                    gather = gather + modulate(skyVec, f.albedo);
                                }
                                else if ( f.emission.x > 0.0f || f.emission.y > 0.0f || f.emission.z > 0.0f )
                                {
                                    gather = gather + f.emission;
                                }
                                else if ( options.rayOptions.bounces > 0 )
                                {
                                    const auto start = f.firstCorner;
                                    const Vec incoming = scene.cornerRadiance[start + static_cast<std::size_t>(p.corner[0])] * (1.0f - hit.u - hit.v)
                                        + scene.cornerRadiance[start + static_cast<std::size_t>(p.corner[1])] * hit.u
                                        + scene.cornerRadiance[start + static_cast<std::size_t>(p.corner[2])] * hit.v;
                                    gather = gather + modulate(incoming, f.albedo) * static_cast<float>(options.rayOptions.reflectivity);
                                }
                            }
                            irr = irr + gather * (1.0f / static_cast<float>(hemiDirs.size()));
                        }

                        if ( !finite(irr) )
                        {
                            irr = { 0.0f, 0.0f, 0.0f };
                        }
                        const double irR = applyToneMapChannel(std::max(options.ambientFloor, static_cast<double>(irr.x) * options.exposure), options.toneMap);
                        const double irG = applyToneMapChannel(std::max(options.ambientFloor, static_cast<double>(irr.y) * options.exposure), options.toneMap);
                        const double irB = applyToneMapChannel(std::max(options.ambientFloor, static_cast<double>(irr.z) * options.exposure), options.toneMap);

                        accIrrR += irR * invSsSq;
                        accIrrG += irG * invSsSq;
                        accIrrB += irB * invSsSq;
                        accOutR += albedo[0] * irR * invSsSq;
                        accOutG += albedo[1] * irG * invSsSq;
                        accOutB += albedo[2] * irB * invSsSq;
                    }
                }

                const std::size_t tIdx = static_cast<std::size_t>(y) * static_cast<std::size_t>(pt.outW)
                    + static_cast<std::size_t>(x);
                composite.rgba[tIdx * 4u]      = static_cast<std::uint8_t>(std::clamp(std::lround(accOutR * 255.0), 0L, 255L));
                composite.rgba[tIdx * 4u + 1u] = static_cast<std::uint8_t>(std::clamp(std::lround(accOutG * 255.0), 0L, 255L));
                composite.rgba[tIdx * 4u + 2u] = static_cast<std::uint8_t>(std::clamp(std::lround(accOutB * 255.0), 0L, 255L));
                composite.rgba[tIdx * 4u + 3u] = 255u;
                validMask[tIdx] = 1u;

                ++validTexels;
                if ( texelShadowed )
                {
                    ++shadowedTexels;
                }
                sumIrrR += accIrrR;
                sumIrrG += accIrrG;
                sumIrrB += accIrrB;
                const double luma = (accIrrR + accIrrG + accIrrB) / 3.0;
                minIrr = std::min(minIrr, luma);
                maxIrr = std::max(maxIrr, luma);
            }
        }

        // O(W*H) bounded ring-by-ring BFS dilation respecting options.edgeDilationPixels
        // to eliminate dark bilinear UV seam bleeding around non-rectangular polygon edges.
        const int dilationRings = std::max(0, options.edgeDilationPixels);
        if ( dilationRings > 0 && validTexels > 0 && validTexels < texelCount )
        {
            std::vector<std::uint32_t> frontier{};
            std::vector<std::uint32_t> nextFrontier{};
            std::vector<std::uint8_t> queued(texelCount, 0u);
            frontier.reserve(texelCount / 4u + 16u);
            nextFrontier.reserve(texelCount / 4u + 16u);

            for ( std::int32_t y = 0; y < pt.outH; ++y )
            {
                for ( std::int32_t x = 0; x < pt.outW; ++x )
                {
                    const std::size_t tIdx = static_cast<std::size_t>(y) * static_cast<std::size_t>(pt.outW)
                        + static_cast<std::size_t>(x);
                    if ( validMask[tIdx] == 0u )
                    {
                        continue;
                    }
                    for ( int dy = -1; dy <= 1; ++dy )
                    {
                        const int ny = y + dy;
                        if ( ny < 0 || ny >= pt.outH )
                        {
                            continue;
                        }
                        for ( int dx = -1; dx <= 1; ++dx )
                        {
                            if ( dx == 0 && dy == 0 )
                            {
                                continue;
                            }
                            const int nx = x + dx;
                            if ( nx < 0 || nx >= pt.outW )
                            {
                                continue;
                            }
                            const std::size_t nIdx = static_cast<std::size_t>(ny) * static_cast<std::size_t>(pt.outW)
                                + static_cast<std::size_t>(nx);
                            if ( validMask[nIdx] == 0u && queued[nIdx] == 0u )
                            {
                                queued[nIdx] = 1u;
                                frontier.push_back(static_cast<std::uint32_t>(nIdx));
                            }
                        }
                    }
                }
            }

            std::vector<std::array<std::uint8_t, 3>> ringColors{};
            for ( int ring = 0; ring < dilationRings && !frontier.empty(); ++ring )
            {
                ringColors.resize(frontier.size());
                for ( std::size_t fi = 0; fi < frontier.size(); ++fi )
                {
                    const std::size_t tIdx = static_cast<std::size_t>(frontier[fi]);
                    const std::int32_t x = static_cast<std::int32_t>(tIdx % static_cast<std::size_t>(pt.outW));
                    const std::int32_t y = static_cast<std::int32_t>(tIdx / static_cast<std::size_t>(pt.outW));
                    int sr = 0, sg = 0, sb = 0, cnt = 0;
                    for ( int dy = -1; dy <= 1; ++dy )
                    {
                        const int ny = y + dy;
                        if ( ny < 0 || ny >= pt.outH )
                        {
                            continue;
                        }
                        for ( int dx = -1; dx <= 1; ++dx )
                        {
                            if ( dx == 0 && dy == 0 )
                            {
                                continue;
                            }
                            const int nx = x + dx;
                            if ( nx < 0 || nx >= pt.outW )
                            {
                                continue;
                            }
                            const std::size_t nIdx = static_cast<std::size_t>(ny) * static_cast<std::size_t>(pt.outW)
                                + static_cast<std::size_t>(nx);
                            if ( validMask[nIdx] != 0u )
                            {
                                sr += composite.rgba[nIdx * 4u];
                                sg += composite.rgba[nIdx * 4u + 1u];
                                sb += composite.rgba[nIdx * 4u + 2u];
                                ++cnt;
                            }
                        }
                    }
                    if ( cnt > 0 )
                    {
                        ringColors[fi] = {
                            static_cast<std::uint8_t>(sr / cnt),
                            static_cast<std::uint8_t>(sg / cnt),
                            static_cast<std::uint8_t>(sb / cnt) };
                    }
                    else
                    {
                        ringColors[fi] = { 0u, 0u, 0u };
                    }
                }

                nextFrontier.clear();
                for ( std::size_t fi = 0; fi < frontier.size(); ++fi )
                {
                    const std::size_t tIdx = static_cast<std::size_t>(frontier[fi]);
                    composite.rgba[tIdx * 4u]      = ringColors[fi][0];
                    composite.rgba[tIdx * 4u + 1u] = ringColors[fi][1];
                    composite.rgba[tIdx * 4u + 2u] = ringColors[fi][2];
                    composite.rgba[tIdx * 4u + 3u] = 255u;
                    validMask[tIdx] = 1u;

                    if ( ring + 1 < dilationRings )
                    {
                        const std::int32_t x = static_cast<std::int32_t>(tIdx % static_cast<std::size_t>(pt.outW));
                        const std::int32_t y = static_cast<std::int32_t>(tIdx / static_cast<std::size_t>(pt.outW));
                        for ( int dy = -1; dy <= 1; ++dy )
                        {
                            const int ny = y + dy;
                            if ( ny < 0 || ny >= pt.outH )
                            {
                                continue;
                            }
                            for ( int dx = -1; dx <= 1; ++dx )
                            {
                                if ( dx == 0 && dy == 0 )
                                {
                                    continue;
                                }
                                const int nx = x + dx;
                                if ( nx < 0 || nx >= pt.outW )
                                {
                                    continue;
                                }
                                const std::size_t nIdx = static_cast<std::size_t>(ny) * static_cast<std::size_t>(pt.outW)
                                    + static_cast<std::size_t>(nx);
                                if ( validMask[nIdx] == 0u && queued[nIdx] == 0u )
                                {
                                    queued[nIdx] = 1u;
                                    nextFrontier.push_back(static_cast<std::uint32_t>(nIdx));
                                }
                            }
                        }
                    }
                }
                frontier.swap(nextFrontier);
            }
        }
        for ( std::size_t i = 0; i < texelCount; ++i )
        {
            composite.rgba[i * 4u + 3u] = 255u;
        }

        // Encode 16-bit RGB565 MAT and verify parseability.
        std::int32_t actualMips = 0;
        std::vector<std::byte> matBytes{};
        try
        {
            matBytes = encodeRgb565MatUpTo2048(composite, pt.storedMips, options.neutralGreys, actualMips);
            (void)assets::MatFile::parse(matBytes);
        }
        catch ( const std::exception& ex )
        {
            result.error = std::string("Failed to encode/validate lightmap RGB565 MAT: ") + ex.what();
            return result;
        }

        const std::string_view matView(reinterpret_cast<const char*>(matBytes.data()), matBytes.size());
        const std::string sha = update::sha256Hex(matView);
        std::string matName{};
        bool deduplicated = false;
        if ( const auto found = matBySha.find(sha); found != matBySha.end() )
        {
            matName = result.materials[found->second].materialName;
            deduplicated = true;
        }
        else
        {
            matName = prefix + sha.substr(0, 12u) + ".mat";
            LightmapBakedMaterial bakedMat{};
            bakedMat.materialName = matName;
            bakedMat.sha256Hex = sha;
            bakedMat.width = pt.outW;
            bakedMat.height = pt.outH;
            bakedMat.mipmaps = actualMips;
            bakedMat.uvDomainWidth = pt.uvDomainW;
            bakedMat.uvDomainHeight = pt.uvDomainH;
            bakedMat.oversizedSingleMipEnforced = pt.oversizedSingleMipEnforced;
            bakedMat.matBytes = std::move(matBytes);
            if ( options.emitPngSidecar )
            {
                bakedMat.pngBytes = render::encodePngRgba8(composite.width, composite.height, composite.rgba);
            }
            bakedMat.compositeImage = std::move(composite);
            matBySha.emplace(sha, result.materials.size());
            result.materials.push_back(std::move(bakedMat));
        }

        // The surface shows one copy of the result: min(side, 256) units, which JKL export reaches in a
        // normalized Level by multiplying with the full side.
        const std::size_t cornerCount = pt.cornerPts.size();
        std::vector<TexVertex> texelUvs(cornerCount);
        std::vector<TexVertex> levelUvs(cornerCount);
        for ( std::size_t i = 0; i < cornerCount; ++i )
        {
            const double normU = (pt.pixU[i] - pt.minU) / pt.spanU;
            const double normV = (pt.pixV[i] - pt.minV) / pt.spanV;

            TexVertex texTv{};
            texTv.u = static_cast<float>(normU * static_cast<double>(pt.uvDomainW));
            texTv.v = static_cast<float>(normV * static_cast<double>(pt.uvDomainH));
            texTv.color = ColorWhite;
            texelUvs[i] = texTv;

            TexVertex lvlTv{};
            if ( level.uvCoordinateSpace == UvCoordinateSpace::TexturePixels )
            {
                lvlTv.u = texTv.u;
                lvlTv.v = texTv.v;
            }
            else
            {
                lvlTv.u = static_cast<float>(normU / assets::matPixelsPerUnit(pt.outW, matUnitRule));
                lvlTv.v = static_cast<float>(normV / assets::matPixelsPerUnit(pt.outH, matUnitRule));
            }
            lvlTv.color = ColorWhite;
            levelUvs[i] = lvlTv;
        }
        stagedLevelSpaceUvs[idx] = std::move(levelUvs);

        LightmapSurfaceReport rep{};
        rep.target = pt.ref;
        rep.originalMaterial = pt.backup.originalMaterial;
        rep.bakedMaterialName = matName;
        rep.width = pt.outW;
        rep.height = pt.outH;
        rep.mipmaps = actualMips;
        rep.uvDomainWidth = pt.uvDomainW;
        rep.uvDomainHeight = pt.uvDomainH;
        rep.oversizedSingleMipEnforced = pt.oversizedSingleMipEnforced;
        rep.deduplicated = deduplicated;
        rep.originalLightMode = pt.originalLightMode;
        rep.bakedLightMode = options.setFullyLit ? 0 : 3;
        if ( validTexels > 0 )
        {
            const double invValid = 1.0 / static_cast<double>(validTexels);
            rep.meanIrradianceR = sumIrrR * invValid;
            rep.meanIrradianceG = sumIrrG * invValid;
            rep.meanIrradianceB = sumIrrB * invValid;
            rep.minIrradiance = std::isfinite(minIrr) ? minIrr : 0.0;
            rep.maxIrradiance = maxIrr;
            rep.shadowedTexelFraction = static_cast<double>(shadowedTexels) * invValid;
        }
        rep.remappedTexelUvs = std::move(texelUvs);
        rep.uvBackup = pt.backup;
        stagedReports.push_back(std::move(rep));
    }

    // Slot accounting vs STD3D_MAX_TEXTURES = 4096.
    std::int32_t addedSlots = 0;
    for ( const LightmapBakedMaterial& mat : result.materials )
    {
        addedSlots += std::min(mat.mipmaps, assets::kRetailMatMipLevels);
    }
    result.addedTextureSlots = addedSlots;
    result.projectedTotalTextureSlots = result.existingTextureSlots + addedSlots;
    result.exceedsStd3dMaxTextures = result.projectedTotalTextureSlots > kStd3dMaxTextures;
    if ( result.exceedsStd3dMaxTextures )
    {
        result.warnings.push_back(
            "Projected GPU texture cache slots (" + std::to_string(result.projectedTotalTextureSlots)
            + ") exceed STD3D_MAX_TEXTURES (" + std::to_string(kStd3dMaxTextures)
            + "); consider lower mip counts or fewer unique lightmap MATs.");
    }

    // Merge backups deterministically (preserving untouched prior backups + updating baked targets).
    std::vector<SurfaceTiledUvBackup> mergedBackups = options.priorBackups;
    for ( const LightmapSurfaceReport& rep : stagedReports )
    {
        bool replaced = false;
        for ( SurfaceTiledUvBackup& b : mergedBackups )
        {
            if ( b.target == rep.target || (rep.uvBackup.logicalId != 0 && b.logicalId == rep.uvBackup.logicalId) )
            {
                b = rep.uvBackup;
                replaced = true;
                break;
            }
        }
        if ( !replaced )
        {
            mergedBackups.push_back(rep.uvBackup);
        }
    }
    std::sort(mergedBackups.begin(), mergedBackups.end(),
        [](const SurfaceTiledUvBackup& a, const SurfaceTiledUvBackup& b) noexcept
        {
            if ( a.target.sector != b.target.sector )
            {
                return a.target.sector < b.target.sector;
            }
            if ( a.target.surface != b.target.surface )
            {
                return a.target.surface < b.target.surface;
            }
            return a.logicalId < b.logicalId;
        });

    // Failure-atomic publication to Level (skipped in planOnly mode).
    if ( !options.planOnly )
    {
        level.nextLogicalId = std::max(level.nextLogicalId, stagedLogicalId);
        for ( std::size_t idx = 0; idx < prepared.size(); ++idx )
        {
            const PreparedTarget& pt = prepared[idx];
            const LightmapSurfaceReport& rep = stagedReports[idx];
            Surface& surf = level.sectors[static_cast<std::size_t>(pt.ref.sector)]
                .surfaces[static_cast<std::size_t>(pt.ref.surface)];
            if ( pt.assignLogicalId )
            {
                surf.logicalId = pt.nextLogicalId;
            }
            const std::int32_t slot = ensureMaterialSlot(level, rep.bakedMaterialName);
            surf.material = rep.bakedMaterialName;
            surf.nMat = slot;
            surf.uScale = 1.0f;
            surf.vScale = 1.0f;
            surf.light = rep.bakedLightMode;
            surf.texVertices = std::move(stagedLevelSpaceUvs[idx]);
        }
    }

    result.surfaces = std::move(stagedReports);
    result.uvBackups = std::move(mergedBackups);
    result.sedMetadataSection = makeSedSurfaceBakeSection(result.uvBackups);
    result.ok = true;
    return result;
}

LightmapRestoreResult restoreLightmapBakedSurfaces(
    Level& level,
    const std::span<const SurfaceTiledUvBackup> backups,
    const std::span<const SurfaceRef> targets,
    const std::int32_t restoredLightMode)
{
    LightmapRestoreResult res{};
    if ( backups.empty() )
    {
        res.error = "No sbak surface backups supplied to restore.";
        return res;
    }

    std::vector<SurfaceRef> workList{};
    if ( targets.empty() )
    {
        workList.reserve(backups.size());
        for ( const SurfaceTiledUvBackup& b : backups )
        {
            workList.push_back(b.target);
        }
    }
    else
    {
        workList.assign(targets.begin(), targets.end());
    }

    // Validate all matched targets before mutating (failure-atomic).
    struct PendingRestore
    {
        SurfaceRef ref{};
        const SurfaceTiledUvBackup* backup{};
    };
    std::vector<PendingRestore> pending{};
    pending.reserve(workList.size());

    for ( const SurfaceRef& ref : workList )
    {
        if ( ref.sector < 0 || static_cast<std::size_t>(ref.sector) >= level.sectors.size() )
        {
            res.skippedSurfaces.push_back(ref);
            continue;
        }
        const Sector& sector = level.sectors[static_cast<std::size_t>(ref.sector)];
        if ( ref.surface < 0 || static_cast<std::size_t>(ref.surface) >= sector.surfaces.size() )
        {
            res.skippedSurfaces.push_back(ref);
            continue;
        }
        const Surface& surf = sector.surfaces[static_cast<std::size_t>(ref.surface)];
        const SurfaceTiledUvBackup* match = nullptr;
        for ( const SurfaceTiledUvBackup& b : backups )
        {
            if ( b.target == ref || (surf.logicalId != 0 && b.logicalId == surf.logicalId) )
            {
                match = &b;
                break;
            }
        }
        if ( match == nullptr
            || match->originalTexVertices.size() != surf.vertices.size()
            || match->uvCoordinateSpace != level.uvCoordinateSpace )
        {
            res.skippedSurfaces.push_back(ref);
            continue;
        }
        pending.push_back(PendingRestore{ ref, match });
    }

    if ( pending.empty() )
    {
        res.error = "No target surfaces matched a compatible sbak backup.";
        return res;
    }

    for ( const PendingRestore& item : pending )
    {
        Surface& surf = level.sectors[static_cast<std::size_t>(item.ref.sector)]
            .surfaces[static_cast<std::size_t>(item.ref.surface)];
        surf.texVertices = item.backup->originalTexVertices;
        surf.uScale = item.backup->originalUScale;
        surf.vScale = item.backup->originalVScale;
        surf.light = restoredLightMode;
        if ( !item.backup->originalMaterial.empty() )
        {
            surf.material = item.backup->originalMaterial;
            surf.nMat = ensureMaterialSlot(level, item.backup->originalMaterial);
        }
        else
        {
            surf.material.clear();
            surf.nMat = item.backup->originalNMat;
        }
        res.restoredSurfaces.push_back(item.ref);
    }

    res.ok = true;
    return res;
}

} // namespace sed::level
