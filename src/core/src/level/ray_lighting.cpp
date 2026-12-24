#include "sed/level/ray_lighting.hpp"
#include "sed/level/arch_authoring.hpp"
#include "sed/level/arch_lighting.hpp"
#include "sed/level/lighting_layers.hpp"
#include "sed/level/mirror.hpp"
#include "sed/level/shared_openings.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <limits>
#include <map>
#include <numbers>
#include <numeric>
#include <stdexcept>
#include <unordered_set>
#include <utility>
#include <vector>

namespace sed::level
{
namespace
{
using Vec = RayLightVec;
using Triangle = RayLightTriangle;
constexpr std::size_t kBatch = 512;
constexpr std::size_t kMaxPaths = 8'000'000;
constexpr unsigned kMaxPortalSteps = 256;
constexpr float kFar = std::numeric_limits<float>::max();

void require(bool valid, const char* message)
{
    if ( !valid )
    {
        throw std::runtime_error(message);
    }
}

Vec operator+(Vec a, Vec b)
{
    return {a.x + b.x, a.y + b.y, a.z + b.z};
}
Vec operator-(Vec a, Vec b)
{
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}
Vec operator*(Vec a, float k)
{
    return {a.x * k, a.y * k, a.z * k};
}
float dot(Vec a, Vec b)
{
    return a.x * b.x + a.y * b.y + a.z * b.z;
}
Vec cross(Vec a, Vec b)
{
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
bool finite(Vec v)
{
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}
float maxAbs(Vec v)
{
    return std::max({std::abs(v.x), std::abs(v.y), std::abs(v.z)});
}
Vec unit(Vec v)
{
    const float length = std::sqrt(dot(v, v));
    require(length > 0 && std::isfinite(length), "Invalid normal in ray lighting scene.");
    return v * (1.0f / length);
}
float axis(Vec v, int i)
{
    return i == 0 ? v.x : (i == 1 ? v.y : v.z);
}
Vec lower(Vec a, Vec b)
{
    return {std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z)};
}
Vec upper(Vec a, Vec b)
{
    return {std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z)};
}
Vec rgb(ColorF c)
{
    return {c.r, c.g, c.b};
}
Vec modulate(Vec a, Vec b)
{
    return {a.x * b.x, a.y * b.y, a.z * b.z};
}
bool validColor(Vec c, float maximum)
{
    return finite(c) && c.x >= 0 && c.y >= 0 && c.z >= 0 && c.x <= maximum && c.y <= maximum && c.z <= maximum;
}

bool boundsHit(const RayLightNode& node, const RayLightRay& ray, float near, float far)
{
    for ( int i = 0; i < 3; ++i )
    {
        const float d = axis(ray.direction, i), p = axis(ray.origin, i);
        const float low = axis(node.minimum, i), high = axis(node.maximum, i);
        if ( d == 0 )
        {
            if ( p < low || p > high )
            {
                return false;
            }
            continue;
        }
        float a = (low - p) / d, b = (high - p) / d;
        if ( a > b )
        {
            std::swap(a, b);
        }
        near = std::max(near, a);
        far = std::min(far, b);
        if ( far < near )
        {
            return false;
        }
    }
    return true;
}

void triangleHit(const Triangle& tri, int index, const RayLightRay& ray, RayLightHit& best)
{
    const Vec ab = tri.b - tri.a, ac = tri.c - tri.a;
    const Vec p = cross(ray.direction, ac);
    const float det = dot(ab, p);
    // Scale the parallel tolerance with the face area. A small mesh triangle
    // still blocks a head-on ray, even if its area is below 1e-8 square JKU.
    const float tolerance = 1.e-8f * maxAbs(cross(ab, ac)) * maxAbs(ray.direction);
    if ( !std::isfinite(det) || std::abs(det) <= tolerance )
    {
        return;
    }
    const float inv = 1.0f / det;
    const Vec diff = ray.origin - tri.a;
    const float u = dot(diff, p) * inv;
    if ( u < 0 || u > 1 )
    {
        return;
    }
    const Vec q = cross(diff, ab);
    const float v = dot(ray.direction, q) * inv;
    if ( v < 0 || u + v > 1 )
    {
        return;
    }
    const float t = dot(ac, q) * inv;
    if ( t > ray.minDistance && t <= ray.maxDistance &&
         (best.triangle < 0 || t < best.distance || (t == best.distance && index < best.triangle)) )
    {
        best = {index, t, u, v};
    }
}

struct FaceData
{
    int sector{}, surface{}, portal{-1};
    std::size_t firstCorner{};
    bool sky{};
    Vec albedo{1, 1, 1}, emission{};
};
struct Primitive
{
    Triangle shape;
    int face{-1};
    std::array<int, 3> corner{};
    int ordinal{};
};
struct Corner
{
    Vec origin, normal;
    int sector{};
};
struct Scene
{
    std::vector<RayLightNode> nodes;
    std::vector<Triangle> triangles;
    std::vector<Primitive> primitives;
    std::vector<FaceData> faces;
    std::vector<Corner> corners;
    std::vector<int> roots, firstTriangle, endTriangle;
};

int buildNode(Scene& scene, int begin, int end)
{
    Vec low{kFar, kFar, kFar}, high{-kFar, -kFar, -kFar};
    for ( int i = begin; i < end; ++i )
    {
        const auto& t = scene.primitives[i].shape;
        low = lower(low, lower(t.a, lower(t.b, t.c)));
        high = upper(high, upper(t.a, upper(t.b, t.c)));
    }
    const int index = static_cast<int>(scene.nodes.size());
    scene.nodes.push_back({low, high, -1, -1, begin, end - begin});
    if ( end - begin <= 8 )
    {
        std::sort(scene.primitives.begin() + begin, scene.primitives.begin() + end,
                  [](const Primitive& a, const Primitive& b) { return a.ordinal < b.ordinal; });
        return index;
    }
    const Vec extent = high - low;
    const int dimension = extent.x >= extent.y && extent.x >= extent.z ? 0 : (extent.y >= extent.z ? 1 : 2);
    const int mid = begin + (end - begin) / 2;
    auto center = [dimension](const Triangle& t)
    { return axis(t.a, dimension) + axis(t.b, dimension) + axis(t.c, dimension); };
    std::nth_element(scene.primitives.begin() + begin, scene.primitives.begin() + mid, scene.primitives.begin() + end,
                     [&](const auto& a, const auto& b)
                     {
                         const float x = center(a.shape), y = center(b.shape);
                         return x == y ? a.ordinal < b.ordinal : x < y;
                     });
    const int left = buildNode(scene, begin, mid);
    const int right = buildNode(scene, mid, end);
    scene.nodes[index] = {low, high, left, right, 0, 0};
    return index;
}

Vec point(const Sector& sector, int index)
{
    require(index >= 0 && static_cast<std::size_t>(index) < sector.vertices.size(),
            "Ray lighting surface has an out-of-range vertex.");
    const auto& p = sector.vertices[index];
    Vec v{static_cast<float>(p.x), static_cast<float>(p.y), static_cast<float>(p.z)};
    require(finite(v) && std::max({std::abs(v.x), std::abs(v.y), std::abs(v.z)}) <= 1.e7f,
            "Ray lighting position is outside its finite coordinate budget.");
    return v;
}

int portalTarget(const Level& level, const Surface& face, int sectorIndex, int faceIndex)
{
    const SurfaceRef self{sectorIndex, faceIndex};
    if ( !face.adjoin )
    {
        return -1;
    }
    if ( openingStandsAlone(level, self) )
    {
        // The far face is a wall elsewhere in the room beyond, not the other side of this opening.
        return surfaceIsClosedBack(face) || (face.adjoinFlags & SAF_BlockLight) ? -1 : face.adjoin->sector;
    }
    const auto [s, f] = *face.adjoin;
    require(s >= 0 && static_cast<std::size_t>(s) < level.sectors.size() && s != sectorIndex && f >= 0 &&
                static_cast<std::size_t>(f) < level.sectors[s].surfaces.size(),
            "Ray lighting requires valid reciprocal adjoins.");
    const auto& other = level.sectors[s].surfaces[f];
    require(other.adjoin == self && other.vertices.size() == face.vertices.size(),
            "Ray lighting requires valid reciprocal adjoins.");
    // The two directions must describe the same physical opening, in reverse.
    const auto count = face.vertices.size();
    bool matching = false;
    for ( std::size_t start = 0; start < count && !matching; ++start )
    {
        matching = true;
        for ( std::size_t i = 0; i < count; ++i )
        {
            const Vec delta = point(level.sectors[sectorIndex], face.vertices[i]) -
                              point(level.sectors[s], other.vertices[(start + count - i) % count]);
            if ( dot(delta, delta) > 1.e-12f )
            {
                matching = false;
                break;
            }
        }
    }
    require(matching, "Ray lighting adjoin polygons do not match.");
    return ((face.adjoinFlags | other.adjoinFlags) & SAF_BlockLight) ? -1 : s;
}

void appendFace(Scene& scene, const Level& level, int s, int f, const RayLightingMaterial* material)
{
    const auto& sec = level.sectors[s];
    const auto& surface = sec.surfaces[f];
    const std::size_t n = surface.vertices.size();
    require(n >= 3 && n <= 64 && surface.texVertices.size() == n,
            "Ray lighting needs matched geometry and lighting corners on 3 to 64 vertex faces.");
    require(scene.corners.size() + n <= kRayLightingMaxCorners &&
                scene.primitives.size() + n - 2 <= kRayLightingMaxTriangles,
            "Ray lighting geometry budget exceeded.");
    FaceData data{s, f, portalTarget(level, surface, s, f), scene.corners.size()};
    data.sky = (surface.surfaceFlags & (SF_SkyHorizon | SF_SkyCeiling)) != 0;
    if ( material )
    {
        data.sky |= material->sky;
        data.albedo = rgb(material->albedo);
        data.emission = rgb(material->emission);
    }
    if ( surface.adjoin && !(surfaceIsClosedBack(surface) && openingStandsAlone(level, SurfaceRef{s, f})) )
    {
        // A blocked portal remains a blocker even when it carries a sky MAT.
        data.sky = false;
        data.emission = {};
    }
    const int faceIndex = static_cast<int>(scene.faces.size());
    scene.faces.push_back(data);
    std::array<Vec, 64> vertices{};
    Vec center{};
    for ( std::size_t i = 0; i < n; ++i )
    {
        vertices[i] = point(sec, surface.vertices[i]);
        center = center + vertices[i] * (1.0f / static_cast<float>(n));
    }
    const Vec norm = unit({static_cast<float>(surface.normal.dx), static_cast<float>(surface.normal.dy),
                           static_cast<float>(surface.normal.dz)});
    // A fan represents convex JKL faces. Refuse concavity or nonplanarity
    // rather than inventing blockers outside the authored boundary.
    float winding = 0;
    for ( std::size_t i = 0; i < n; ++i )
    {
        const Vec a = vertices[i], edge = vertices[(i + 1) % n] - a;
        const float length = std::sqrt(dot(edge, edge));
        require(length > 0 && std::abs(dot(a - vertices[0], norm)) <= 1.e-5f * std::max(1.0f, length),
                "Ray lighting requires planar, noncollapsed faces.");
        for ( std::size_t j = 0; j < n; ++j )
        {
            const float side = dot(cross(edge, vertices[j] - a), norm);
            if ( std::abs(side) <= 1.e-7f * length )
            {
                continue;
            }
            if ( winding == 0 )
            {
                winding = side;
            }
            require((side < 0) == (winding < 0), "Ray lighting requires convex surface polygons.");
        }
        const Vec localOrigin = a + (center - a) * 0.0001f + norm * 0.000001f;
        scene.corners.push_back({localOrigin, norm, s});
    }
    require(winding != 0, "Ray lighting face is degenerate.");
    for ( std::size_t i = 1; i + 1 < n; ++i )
    {
        const Vec area = cross(vertices[i] - vertices[0], vertices[i + 1] - vertices[0]);
        if ( dot(area, area) == 0 )
        {
            continue;
        }
        scene.primitives.push_back({{vertices[0], vertices[i], vertices[i + 1]},
                                    faceIndex,
                                    {0, static_cast<int>(i), static_cast<int>(i + 1)},
                                    static_cast<int>(scene.primitives.size())});
    }
}

struct Cancelled
{
};
void poll(const LightingProgressCallback& progress, std::size_t done, std::size_t total)
{
    if ( progress && !progress(done, total) )
    {
        throw Cancelled{};
    }
}

Scene prepare(const Level& level, std::span<const RayLightingMaterial> materials,
              std::span<const RayLightingBlocker> blockers, const LightingProgressCallback& progress)
{
    require(!level.sectors.empty() && level.sectors.size() <= 65536 && blockers.size() <= kRayLightingMaxTriangles &&
                materials.size() <= kRayLightingMaxTriangles,
            "Ray lighting scene exceeds its sector or input budget.");
    const int count = static_cast<int>(level.sectors.size());
    std::map<std::pair<int, int>, const RayLightingMaterial*> overrides;
    for ( const auto& m : materials )
    {
        require(m.sector >= 0 && m.sector < count && m.surface >= 0 &&
                    static_cast<std::size_t>(m.surface) < level.sectors[m.sector].surfaces.size() &&
                    validColor(rgb(m.albedo), 1) && validColor(rgb(m.emission), 1000),
                "Invalid ray lighting material reference, albedo or emission.");
        require(overrides.emplace(std::pair{m.sector, m.surface}, &m).second, "Duplicate ray lighting material.");
    }
    std::vector<std::vector<Triangle>> models(count);
    for ( const auto& b : blockers )
    {
        const auto& t = b.triangle;
        const Vec area = cross(t.b - t.a, t.c - t.a);
        require(b.sector >= 0 && b.sector < count && finite(t.a) && finite(t.b) && finite(t.c) && finite(area) &&
                    std::isfinite(dot(area, area)) && dot(area, area) > 0,
                "Invalid ray lighting model blocker.");
        models[b.sector].push_back(t);
    }
    Scene scene;
    std::size_t vertices = 0;
    for ( int s = 0; s < count; ++s )
    {
        poll(progress, 0, 1);
        const auto& sector = level.sectors[s];
        require(sector.vertices.size() <= kRayLightingMaxCorners - vertices,
                "Ray lighting world vertex budget exceeded.");
        vertices += sector.vertices.size();
        scene.firstTriangle.push_back(static_cast<int>(scene.primitives.size()));
        for ( std::size_t f = 0; f < sector.surfaces.size(); ++f )
        {
            if ( f % 128 == 0 )
            {
                poll(progress, 0, 1);
            }
            const auto it = overrides.find({s, static_cast<int>(f)});
            appendFace(scene, level, s, static_cast<int>(f), it == overrides.end() ? nullptr : it->second);
        }
        require(models[s].size() <= kRayLightingMaxTriangles - scene.primitives.size(),
                "Ray lighting triangle budget exceeded.");
        for ( const auto& triangle : models[s] )
        {
            scene.primitives.push_back({triangle, -1, {}, static_cast<int>(scene.primitives.size())});
        }
        const int end = static_cast<int>(scene.primitives.size());
        scene.endTriangle.push_back(end);
        scene.roots.push_back(scene.firstTriangle.back() < end ? buildNode(scene, scene.firstTriangle.back(), end)
                                                               : -1);
    }
    scene.triangles.reserve(scene.primitives.size());
    for ( const auto& p : scene.primitives )
    {
        scene.triangles.push_back(p.shape);
    }
    return scene;
}

std::vector<Vec> hemisphere(unsigned samples)
{
    std::vector<Vec> directions;
    for ( unsigned i = 0; i < samples; ++i )
    {
        // Equal projected-area annuli with golden-angle azimuth ordering.
        const double r2 = (i + 0.5) / samples;
        const double angle = i * (std::numbers::pi * (3.0 - std::sqrt(5.0)));
        directions.push_back({static_cast<float>(std::sqrt(r2) * std::cos(angle)),
                              static_cast<float>(std::sqrt(r2) * std::sin(angle)),
                              static_cast<float>(std::sqrt(1 - r2))});
    }
    return directions;
}

struct Contact
{
    int triangle{-1};
    float u{}, v{};
};

bool intersectCpu(std::span<const RayLightTriangle> triangles, std::span<const RayLightNode> nodes,
                  std::span<const RayLightRay> rays, std::span<RayLightHit> hits, std::uint64_t& remaining);

std::vector<Contact> trace(const Scene& scene, const std::vector<Vec>& directions, const RayLightIntersector& intersect,
                           const LightingProgressCallback& progress, RayLightingResult& result)
{
    const std::size_t count = scene.corners.size() * directions.size();
    std::vector<Contact> contacts(count);
    std::uint64_t remaining = kRayLightingMaxTraversalWork;
    std::array<RayLightRay, kBatch> rays;
    std::array<RayLightHit, kBatch> hits;
    std::array<int, kBatch> sectors{};
    std::array<std::size_t, kBatch> paths{};
    for ( std::size_t base = 0; base < count; base += kBatch )
    {
        std::size_t active = std::min(kBatch, count - base);
        for ( std::size_t j = 0; j < active; ++j )
        {
            const auto& corner = scene.corners[(base + j) / directions.size()];
            const Vec n = corner.normal;
            const Vec t = unit(cross(std::abs(n.z) < .9f ? Vec{0, 0, 1} : Vec{0, 1, 0}, n));
            const Vec local = directions[(base + j) % directions.size()];
            rays[j] = {corner.origin, t * local.x + cross(n, t) * local.y + n * local.z, 0, kFar,
                       scene.roots[corner.sector]};
            paths[j] = base + j;
            sectors[j] = corner.sector;
        }
        for ( unsigned step = 0; active; ++step )
        {
            poll(progress, base, count);
            require(step <= kMaxPortalSteps, "Ray lighting portal traversal budget exceeded.");
            result.rays += active;
            require(result.rays <= kRayLightingMaxQueries, "Ray lighting query budget exceeded.");
            const auto packets = std::span(rays).first(active);
            auto responses = std::span(hits).first(active);
            std::fill(responses.begin(), responses.end(), RayLightHit{-2, 0, 0, 0});
            const bool ok = intersect ? intersect(scene.triangles, scene.nodes, packets, responses)
                                      : intersectCpu(scene.triangles, scene.nodes, packets, responses, remaining);
            require(ok, intersect ? "Ray lighting intersection backend failed."
                                  : "Ray lighting CPU traversal budget exceeded or prepared BVH is invalid.");
            std::size_t continued = 0;
            for ( std::size_t j = 0; j < active; ++j )
            {
                const auto h = hits[j];
                require(std::isfinite(h.distance) && std::isfinite(h.u) && std::isfinite(h.v),
                        "Ray lighting backend returned a non-finite hit.");
                if ( h.triangle == -1 )
                {
                    continue;
                }
                const int s = sectors[j];
                require(h.triangle >= scene.firstTriangle[s] && h.triangle < scene.endTriangle[s] &&
                            h.distance > rays[j].minDistance && h.distance <= rays[j].maxDistance && h.u >= 0 &&
                            h.v >= 0 && h.u + h.v <= 1,
                        "Ray lighting backend returned an invalid hit or sector.");
                const int face = scene.primitives[h.triangle].face;
                if ( face >= 0 && scene.faces[face].portal >= 0 )
                {
                    auto ray = rays[j];
                    const auto& boundary = scene.faces[face];
                    const Vec normal = scene.corners[boundary.firstCorner].normal;
                    int destination = s;
                    if ( dot(normal, ray.direction) < 0 )
                    {
                        destination = boundary.portal;
                        const auto& triangle = scene.triangles[h.triangle];
                        // Start the next query on the crossed polygon itself. A
                        // world-distance epsilon can skip a real thin blocker.
                        ray.origin = triangle.a + (triangle.b - triangle.a) * h.u + (triangle.c - triangle.a) * h.v;
                        ray.minDistance = 0;
                        ray.root = scene.roots[destination];
                    }
                    else
                    {
                        // Rounding may put the incoming mirror just ahead of
                        // our new origin. It is an entrance, not an exit.
                        ray.minDistance = h.distance;
                    }
                    rays[continued] = ray;
                    paths[continued] = paths[j];
                    sectors[continued++] = destination;
                }
                else
                {
                    contacts[paths[j]] = {h.triangle, h.u, h.v};
                }
            }
            active = continued;
        }
    }
    return contacts;
}

bool intersectCpu(std::span<const RayLightTriangle> triangles, std::span<const RayLightNode> nodes,
                  std::span<const RayLightRay> rays, std::span<RayLightHit> hits, std::uint64_t& remaining)
{
    if ( rays.size() != hits.size() || triangles.size() > kRayLightingMaxTriangles ||
         nodes.size() > 2 * kRayLightingMaxTriangles )
    {
        return false;
    }
    for ( std::size_t i = 0; i < rays.size(); ++i )
    {
        const auto& ray = rays[i];
        hits[i] = {};
        if ( !finite(ray.origin) || !finite(ray.direction) || !std::isfinite(ray.minDistance) ||
             !std::isfinite(ray.maxDistance) || ray.minDistance < 0 || ray.minDistance >= ray.maxDistance ||
             dot(ray.direction, ray.direction) <= 0 )
        {
            return false;
        }
        if ( ray.root == -1 )
        {
            continue;
        }
        std::uint32_t operations = 0;
        std::array<int, 64> stack{};
        std::size_t size = 1, visited = 0;
        stack[0] = ray.root;
        while ( size )
        {
            if ( remaining == 0 || ++operations > kRayLightingMaxQueryWork )
            {
                return false;
            }
            --remaining;
            const int index = stack[--size];
            if ( index < 0 || static_cast<std::size_t>(index) >= nodes.size() || ++visited > nodes.size() )
            {
                return false;
            }
            const auto& node = nodes[index];
            const float far = hits[i].triangle < 0 ? ray.maxDistance : hits[i].distance;
            if ( !boundsHit(node, ray, ray.minDistance, far) )
            {
                continue;
            }
            if ( node.count > 0 )
            {
                if ( node.first < 0 || static_cast<std::size_t>(node.first) > triangles.size() ||
                     static_cast<std::size_t>(node.count) > triangles.size() - node.first )
                {
                    return false;
                }
                const auto tests = static_cast<std::uint32_t>(node.count);
                if ( tests > remaining || tests > kRayLightingMaxQueryWork - operations )
                {
                    return false;
                }
                remaining -= tests;
                operations += tests;
                for ( int j = node.first; j < node.first + node.count; ++j )
                {
                    triangleHit(triangles[j], j, ray, hits[i]);
                }
            }
            else
            {
                if ( node.count < 0 || size + 2 > stack.size() )
                {
                    return false;
                }
                stack[size++] = node.right;
                stack[size++] = node.left;
            }
        }
    }
    return true;
}

struct BlockerBvh
{
    std::vector<RayLightTriangle> triangles{};
    std::vector<RayLightNode> nodes{};
    int root{ -1 };

    static bool sameVecBits(const Vec a, const Vec b) noexcept
    {
        return std::bit_cast<std::uint32_t>(a.x) == std::bit_cast<std::uint32_t>(b.x)
            && std::bit_cast<std::uint32_t>(a.y) == std::bit_cast<std::uint32_t>(b.y)
            && std::bit_cast<std::uint32_t>(a.z) == std::bit_cast<std::uint32_t>(b.z);
    }

    struct TriKey
    {
        std::array<std::uint32_t, 9> bits{};
        bool operator==(const TriKey&) const noexcept = default;
    };

    struct TriKeyHash
    {
        std::size_t operator()(const TriKey& k) const noexcept
        {
            std::size_t h = 1469598103934665603ull;
            for ( const std::uint32_t w : k.bits )
            {
                h = (h ^ w) * 1099511628211ull;
            }
            return h;
        }
    };

    int buildRecursive(std::vector<std::pair<Triangle, int>>& items, const int begin, const int end)
    {
        Vec low{ kFar, kFar, kFar };
        Vec high{ -kFar, -kFar, -kFar };
        for ( int i = begin; i < end; ++i )
        {
            const auto& t = items[static_cast<std::size_t>(i)].first;
            low = lower(low, lower(t.a, lower(t.b, t.c)));
            high = upper(high, upper(t.a, upper(t.b, t.c)));
        }
        const int idx = static_cast<int>(nodes.size());
        nodes.push_back({ low, high, -1, -1, begin, end - begin });
        if ( end - begin <= 8 )
        {
            std::sort(items.begin() + begin, items.begin() + end,
                [](const auto& a, const auto& b) { return a.second < b.second; });
            return idx;
        }
        const Vec extent = high - low;
        const int dim = extent.x >= extent.y && extent.x >= extent.z ? 0 : (extent.y >= extent.z ? 1 : 2);
        const int mid = begin + (end - begin) / 2;
        const auto center = [dim](const Triangle& t)
        {
            return axis(t.a, dim) + axis(t.b, dim) + axis(t.c, dim);
        };
        std::nth_element(items.begin() + begin, items.begin() + mid, items.begin() + end,
            [&](const auto& a, const auto& b)
            {
                const float x = center(a.first);
                const float y = center(b.first);
                return x == y ? a.second < b.second : x < y;
            });
        const int left = buildRecursive(items, begin, mid);
        const int right = buildRecursive(items, mid, end);
        nodes[static_cast<std::size_t>(idx)] = { low, high, left, right, 0, 0 };
        return idx;
    }

    void build(const std::span<const RayLightingBlocker> blockers)
    {
        triangles.clear();
        nodes.clear();
        root = -1;
        if ( blockers.empty() )
        {
            return;
        }
        std::unordered_set<TriKey, TriKeyHash> seen{};
        seen.reserve(blockers.size());
        std::vector<std::pair<Triangle, int>> items{};
        items.reserve(blockers.size());
        for ( const RayLightingBlocker& b : blockers )
        {
            const Triangle& t = b.triangle;
            const TriKey key{ {
                std::bit_cast<std::uint32_t>(t.a.x), std::bit_cast<std::uint32_t>(t.a.y), std::bit_cast<std::uint32_t>(t.a.z),
                std::bit_cast<std::uint32_t>(t.b.x), std::bit_cast<std::uint32_t>(t.b.y), std::bit_cast<std::uint32_t>(t.b.z),
                std::bit_cast<std::uint32_t>(t.c.x), std::bit_cast<std::uint32_t>(t.c.y), std::bit_cast<std::uint32_t>(t.c.z)
            } };
            if ( seen.insert(key).second )
            {
                items.emplace_back(t, static_cast<int>(items.size()));
            }
        }
        if ( items.empty() )
        {
            return;
        }
        root = buildRecursive(items, 0, static_cast<int>(items.size()));
        triangles.reserve(items.size());
        for ( const auto& item : items )
        {
            triangles.push_back(item.first);
        }
    }

    bool occluded(const Vec origin, const Vec direction, const float minDist, const float maxDist) const noexcept
    {
        if ( root < 0 || !(maxDist > minDist) || !finite(origin) || !finite(direction) )
        {
            return false;
        }
        const RayLightRay ray{ origin, direction, minDist, maxDist, root };
        std::array<int, 64> stack{};
        std::size_t size = 1;
        stack[0] = root;
        while ( size > 0 )
        {
            const int nodeIdx = stack[--size];
            if ( nodeIdx < 0 || static_cast<std::size_t>(nodeIdx) >= nodes.size() )
            {
                continue;
            }
            const RayLightNode& node = nodes[static_cast<std::size_t>(nodeIdx)];
            if ( !boundsHit(node, ray, minDist, maxDist) )
            {
                continue;
            }
            if ( node.count > 0 )
            {
                RayLightHit hit{};
                for ( int j = node.first; j < node.first + node.count; ++j )
                {
                    triangleHit(triangles[static_cast<std::size_t>(j)], j, ray, hit);
                    if ( hit.triangle >= 0 )
                    {
                        return true;
                    }
                }
            }
            else if ( size + 2 <= stack.size() )
            {
                stack[size++] = node.right;
                stack[size++] = node.left;
            }
        }
        return false;
    }
};

struct SectorBox
{
    Vec lo{ kFar, kFar, kFar };
    Vec hi{ -kFar, -kFar, -kFar };
    bool valid{ false };

    bool intersectsSphere(const Vec center, const float radius) const noexcept
    {
        if ( !valid )
        {
            return false;
        }
        const float cx = std::clamp(center.x, lo.x, hi.x);
        const float cy = std::clamp(center.y, lo.y, hi.y);
        const float cz = std::clamp(center.z, lo.z, hi.z);
        const Vec d{ center.x - cx, center.y - cy, center.z - cz };
        return dot(d, d) <= radius * radius;
    }
};

std::vector<SectorBox> computeSectorBoxes(const Level& level)
{
    std::vector<SectorBox> boxes(level.sectors.size());
    for ( std::size_t s = 0; s < level.sectors.size(); ++s )
    {
        for ( const Vertex& v : level.sectors[s].vertices )
        {
            const Vec p{ static_cast<float>(v.x), static_cast<float>(v.y), static_cast<float>(v.z) };
            boxes[s].lo = lower(boxes[s].lo, p);
            boxes[s].hi = upper(boxes[s].hi, p);
            boxes[s].valid = true;
        }
    }
    return boxes;
}

void computeDirectSeedWith3doBlockers(
    const Level& level,
    const Scene& scene,
    const BlockerBvh& blockerBvh,
    const RayLightingOptions& options,
    const LightingProgressCallback& progress,
    std::vector<Vec>& totalOut)
{
    totalOut.assign(scene.corners.size(), Vec{ 0.0f, 0.0f, 0.0f });
    const std::vector<SectorBox> sectorBoxes = computeSectorBoxes(level);

    // Locate first sun anchor (if any) for directional LF_Sun sources.
    std::optional<SedLight> sunAnchor{};
    for ( const SedLight& light : level.lights )
    {
        if ( (light.flags & LF_SunAnchor) != 0 )
        {
            sunAnchor = light;
            break;
        }
    }
    const Vec sunAnchorPos = sunAnchor
        ? Vec{ static_cast<float>(sunAnchor->position.x),
               static_cast<float>(sunAnchor->position.y),
               static_cast<float>(sunAnchor->position.z) }
        : Vec{ 0.0f, 0.0f, 0.0f };

    const bool useExtendedRgb = supportsArchLighting(level);
    std::vector<const SedLight*> additiveLights{};
    std::vector<const SedLight*> multiplyLights{};
    for ( const SedLight& light : level.lights )
    {
        if ( (light.flags & LF_SunAnchor) != 0 )
        {
            continue;
        }
        const bool isMultiply = (light.flags & LF_Multiply) != 0
            && (light.flags & LF_Sun) == 0
            && !useExtendedRgb;
        if ( isMultiply )
        {
            if ( light.range > 0.0 && std::isfinite(light.range) && std::isfinite(light.intensity) )
            {
                multiplyLights.push_back(&light);
            }
        }
        else
        {
            const double effInt = useExtendedRgb
                ? light.effectiveRgbIntensity() : light.intensity;
            if ( effInt > 0.0 && std::isfinite(effInt)
                && ((light.flags & LF_Sun) != 0 || (light.range > 0.0 && std::isfinite(light.range))) )
            {
                additiveLights.push_back(&light);
            }
        }
    }

    Level singleLight{};
    singleLight.kind = useExtendedRgb ? ProjectType::MOTS : level.kind;
    singleLight.extendedRgbLightingForJk = level.extendedRgbLightingForJk;
    singleLight.header = level.header;
    singleLight.sectors = level.sectors;

    std::vector<std::int32_t> allSectors(level.sectors.size());
    std::iota(allSectors.begin(), allSectors.end(), 0);
    std::vector<bool> inAffected(level.sectors.size(), false);
    std::vector<std::int32_t> affected{};

    for ( const SedLight* lightPtr : additiveLights )
    {
        const SedLight& light = *lightPtr;
        const bool isSun = (light.flags & LF_Sun) != 0;
        const Vec lightPos{
            static_cast<float>(light.position.x),
            static_cast<float>(light.position.y),
            static_cast<float>(light.position.z) };
        affected.clear();
        std::fill(inAffected.begin(), inAffected.end(), false);
        if ( isSun )
        {
            affected = allSectors;
            std::fill(inAffected.begin(), inAffected.end(), true);
        }
        else
        {
            const float rangeF = static_cast<float>(light.range);
            for ( std::size_t s = 0; s < sectorBoxes.size(); ++s )
            {
                if ( sectorBoxes[s].intersectsSphere(lightPos, rangeF) )
                {
                    affected.push_back(static_cast<std::int32_t>(s));
                    inAffected[s] = true;
                }
            }
        }
        if ( affected.empty() )
        {
            continue;
        }
        singleLight.lights.clear();
        singleLight.lights.push_back(light);
        if ( isSun && sunAnchor.has_value() )
        {
            singleLight.lights.push_back(*sunAnchor);
        }
        if ( !levelCalcRayDirectLightingSeed(singleLight, affected, progress, options.direct) )
        {
            throw Cancelled{};
        }

        const bool skipBlock = (light.flags & LF_NoBlock) != 0;
        Vec sunDir{};
        bool sunDirValid = false;
        if ( isSun )
        {
            const Vec raw = lightPos - sunAnchorPos;
            const float len = std::sqrt(dot(raw, raw));
            if ( len > 1e-6f && std::isfinite(len) )
            {
                sunDir = raw * (1.0f / len);
                sunDirValid = true;
            }
        }

        for ( const FaceData& f : scene.faces )
        {
            if ( !inAffected[static_cast<std::size_t>(f.sector)] )
            {
                continue;
            }
            const auto& corners = singleLight.sectors[static_cast<std::size_t>(f.sector)]
                .surfaces[static_cast<std::size_t>(f.surface)].texVertices;
            for ( std::size_t i = 0; i < corners.size(); ++i )
            {
                const Vec contrib = rgb(corners[i].color);
                require(finite(contrib), "Direct bake returned non-finite radiance.");
                if ( contrib.x == 0.0f && contrib.y == 0.0f && contrib.z == 0.0f )
                {
                    continue;
                }
                const std::size_t cornerIdx = f.firstCorner + i;
                bool blocked = false;
                if ( !skipBlock )
                {
                    const Vec origin = scene.corners[cornerIdx].origin;
                    if ( isSun )
                    {
                        if ( sunDirValid )
                        {
                            blocked = blockerBvh.occluded(origin, sunDir, 1e-4f, kFar);
                        }
                    }
                    else
                    {
                        const Vec delta = lightPos - origin;
                        const float dist = std::sqrt(dot(delta, delta));
                        if ( dist > 2e-4f && std::isfinite(dist) )
                        {
                            blocked = blockerBvh.occluded(origin, delta * (1.0f / dist), 1e-4f, dist - 1e-4f);
                        }
                    }
                }
                if ( !blocked )
                {
                    totalOut[cornerIdx] = totalOut[cornerIdx] + contrib;
                }
            }
        }
    }

    // Apply multiply lights after additive/sun accumulation.
    for ( const SedLight* lightPtr : multiplyLights )
    {
        const SedLight& light = *lightPtr;
        const Vec lightPos{
            static_cast<float>(light.position.x),
            static_cast<float>(light.position.y),
            static_cast<float>(light.position.z) };
        const float rangeF = static_cast<float>(light.range);
        const bool skipBlock = (light.flags & LF_NoBlock) != 0;
        for ( const FaceData& f : scene.faces )
        {
            if ( !sectorBoxes[static_cast<std::size_t>(f.sector)].intersectsSphere(lightPos, rangeF) )
            {
                continue;
            }
            const auto& surf = level.sectors[static_cast<std::size_t>(f.sector)]
                .surfaces[static_cast<std::size_t>(f.surface)];
            for ( std::size_t i = 0; i < surf.texVertices.size(); ++i )
            {
                const std::size_t cornerIdx = f.firstCorner + i;
                const Vec origin = scene.corners[cornerIdx].origin;
                const Vec delta = lightPos - origin;
                const float dist = std::sqrt(dot(delta, delta));
                if ( !(dist < rangeF) || dot(delta, scene.corners[cornerIdx].normal) <= 0.0f )
                {
                    continue;
                }
                if ( !skipBlock && dist > 2e-4f
                    && blockerBvh.occluded(origin, delta * (1.0f / dist), 1e-4f, dist - 1e-4f) )
                {
                    continue;
                }
                const float falloff = (rangeF - dist) / rangeF;
                const float w = falloff * falloff;
                const auto factor = [&](const float ch) noexcept
                {
                    return 1.0f + (ch * static_cast<float>(light.intensity) - 1.0f) * w;
                };
                totalOut[cornerIdx] = Vec{
                    totalOut[cornerIdx].x * factor(light.color.r),
                    totalOut[cornerIdx].y * factor(light.color.g),
                    totalOut[cornerIdx].z * factor(light.color.b) };
            }
        }
    }
}

Contact traceSingleRay(
    const Scene& scene,
    Vec origin,
    const Vec direction,
    int sector,
    const float minDist,
    const float maxDist,
    const RayLightIntersector& intersect,
    std::uint64_t& remaining,
    std::uint64_t& queryCount)
{
    if ( sector < 0 || static_cast<std::size_t>(sector) >= scene.roots.size() )
    {
        return Contact{};
    }
    RayLightRay ray{ origin, direction, minDist, maxDist, scene.roots[static_cast<std::size_t>(sector)] };
    for ( unsigned step = 0; step <= kMaxPortalSteps; ++step )
    {
        ++queryCount;
        require(queryCount <= kRayLightingMaxQueries, "Ray lighting query budget exceeded.");
        RayLightHit hit{ -2, 0.0f, 0.0f, 0.0f };
        const std::span<const RayLightRay> packets(&ray, 1u);
        const std::span<RayLightHit> responses(&hit, 1u);
        const bool ok = intersect ? intersect(scene.triangles, scene.nodes, packets, responses)
                                  : intersectCpu(scene.triangles, scene.nodes, packets, responses, remaining);
        require(ok, "Ray lighting intersection backend failed.");
        require(std::isfinite(hit.distance) && std::isfinite(hit.u) && std::isfinite(hit.v),
            "Ray lighting backend returned a non-finite hit.");
        if ( hit.triangle == -1 )
        {
            return Contact{};
        }
        require(hit.triangle >= scene.firstTriangle[static_cast<std::size_t>(sector)]
                && hit.triangle < scene.endTriangle[static_cast<std::size_t>(sector)]
                && hit.distance > ray.minDistance && hit.distance <= ray.maxDistance
                && hit.u >= 0.0f && hit.v >= 0.0f && hit.u + hit.v <= 1.0f,
            "Ray lighting backend returned an invalid hit or sector.");
        const int face = scene.primitives[static_cast<std::size_t>(hit.triangle)].face;
        if ( face >= 0 && scene.faces[static_cast<std::size_t>(face)].portal >= 0 )
        {
            const auto& boundary = scene.faces[static_cast<std::size_t>(face)];
            const Vec normal = scene.corners[boundary.firstCorner].normal;
            if ( dot(normal, ray.direction) < 0.0f )
            {
                const float consumed = hit.distance;
                sector = boundary.portal;
                const auto& tri = scene.triangles[static_cast<std::size_t>(hit.triangle)];
                ray.origin = tri.a + (tri.b - tri.a) * hit.u + (tri.c - tri.a) * hit.v;
                ray.minDistance = 0.0f;
                if ( ray.maxDistance < kFar )
                {
                    ray.maxDistance = std::max(0.0f, ray.maxDistance - consumed);
                    if ( !(ray.maxDistance > ray.minDistance) )
                    {
                        return Contact{};
                    }
                }
                ray.root = scene.roots[static_cast<std::size_t>(sector)];
            }
            else
            {
                ray.minDistance = hit.distance;
                if ( !(ray.maxDistance > ray.minDistance) )
                {
                    return Contact{};
                }
            }
        }
        else
        {
            return Contact{ hit.triangle, hit.u, hit.v };
        }
    }
    return Contact{};
}

} // namespace

bool intersectRayLightingCpu(std::span<const RayLightTriangle> triangles, std::span<const RayLightNode> nodes,
                             std::span<const RayLightRay> rays, std::span<RayLightHit> hits)
{
    std::uint64_t remaining = kRayLightingMaxTraversalWork;
    return intersectCpu(triangles, nodes, rays, hits, remaining);
}

RayLightingResult bakeRayLighting(Level& level, std::span<const std::int32_t> targets,
                                  const RayLightingOptions& options, std::span<const RayLightingMaterial> materials,
                                  std::span<const RayLightingBlocker> blockers, const RayLightIntersector& intersector,
                                  const LightingProgressCallback& progress)
{
    RayLightingContributions ignored;
    return bakeRayLightingWithReport(level, targets, options, materials, blockers, intersector, progress, ignored);
}

RayLightingResult bakeRayLightingWithReport(Level& level, std::span<const std::int32_t> targets,
    const RayLightingOptions& options, std::span<const RayLightingMaterial> materials,
    std::span<const RayLightingBlocker> blockers, const RayLightIntersector& intersector,
    const LightingProgressCallback& progress, RayLightingContributions& contributions)
{
    RayLightingContributions report{};
    const auto mean = [](Vec v) { return (double(v.x) + v.y + v.z) / 3; };
    RayLightingResult result;
    try
    {
        require(options.samples > 0 && options.samples <= kRayLightingMaxSamples &&
                    options.bounces <= kRayLightingMaxBounces && std::isfinite(options.reflectivity) &&
                    options.reflectivity >= 0 && options.reflectivity <= 1 && std::isfinite(options.skyIntensity) &&
                    options.skyIntensity >= 0 && options.skyIntensity <= 1000 && validColor(rgb(options.skyColor), 1),
                "Invalid ray lighting sampling, sky or reflectivity options.");
        require(!targets.empty() && targets.size() <= level.sectors.size() && level.sectors.size() <= 65536,
                "Ray lighting requires target sectors within the scene budget.");
        std::vector<bool> selected(level.sectors.size());
        for ( int s : targets )
        {
            require(s >= 0 && static_cast<std::size_t>(s) < level.sectors.size() && !selected[s],
                    "Ray lighting requires unique valid target sectors.");
            selected[s] = true;
        }
        poll(progress, 0, 1);
        Scene scene = prepare(level, materials, blockers, progress);
        require(levelFindMirrorFloors(level).empty(), "Ray lighting does not support generated mirror floors.");
        const auto paths = scene.corners.size() * static_cast<std::uint64_t>(options.samples);
        require(paths <= kMaxPaths && paths * (options.bounces + 1) <= kRayLightingMaxQueries,
                "Ray lighting sampling/work budget exceeded.");
        require(level.lights.size() <= 65536 &&
                    (level.lights.empty() || scene.corners.size() <= kRayLightingMaxQueries / level.lights.size()),
                "Ray lighting direct-light budget exceeded.");
        Level prepared;
        prepared.kind = level.kind;
        prepared.extendedRgbLightingForJk = level.extendedRgbLightingForJk;
        prepared.header = level.header;
        prepared.sectors = level.sectors;
        prepared.lights = level.lights;
        std::vector<int> all(prepared.sectors.size());
        std::iota(all.begin(), all.end(), 0);
        std::vector<Vec> total;
        if ( options.cast3doDirectShadows && !blockers.empty() )
        {
            BlockerBvh blockerBvh{};
            blockerBvh.build(blockers);
            computeDirectSeedWith3doBlockers(prepared, scene, blockerBvh, options, progress, total);
            for ( const auto& f : scene.faces )
            {
                if ( !selected[static_cast<std::size_t>(f.sector)] )
                {
                    continue;
                }
                const auto cornerCount = prepared.sectors[static_cast<std::size_t>(f.sector)]
                    .surfaces[static_cast<std::size_t>(f.surface)].texVertices.size();
                for ( std::size_t i = 0; i < cornerCount; ++i )
                {
                    report.direct += mean(total[f.firstCorner + i]);
                }
            }
        }
        else
        {
            const ProjectType savedKind = prepared.kind;
            if ( supportsArchLighting(prepared) )
            {
                prepared.kind = ProjectType::MOTS;
            }
            const bool seedOk = levelCalcRayDirectLightingSeed(prepared, all, progress, options.direct);
            prepared.kind = savedKind;
            if ( !seedOk )
            {
                throw Cancelled{};
            }
            total.reserve(scene.corners.size());
            for ( const auto& f : scene.faces )
            {
                for ( const auto& v : prepared.sectors[f.sector].surfaces[f.surface].texVertices )
                {
                    require(finite(rgb(v.color)), "Direct bake returned non-finite radiance.");
                    total.push_back(rgb(v.color));
                    if ( selected[f.sector] ) report.direct += mean(rgb(v.color));
                }
            }
        }
        auto contacts = trace(scene, hemisphere(options.samples), intersector, progress, result);
        std::vector<Vec> previous, next(scene.corners.size());
        previous = total;
        const Vec sky = rgb(options.skyColor) * static_cast<float>(options.skyIntensity);
        for ( unsigned order = 0; order <= options.bounces; ++order )
        {
            for ( std::size_t j = 0; j < scene.corners.size(); ++j )
            {
                if ( j % 128 == 0 )
                {
                    poll(progress, j, scene.corners.size());
                }
                Vec sum{};
                double primarySky = 0, primaryEmission = 0;
                for ( unsigned k = 0; k < options.samples; ++k )
                {
                    const auto& hit = contacts[j * options.samples + k];
                    if ( hit.triangle < 0 )
                    {
                        continue;
                    }
                    const auto& p = scene.primitives[hit.triangle];
                    if ( p.face < 0 )
                    {
                        continue;
                    }
                    const auto& f = scene.faces[p.face];
                    if ( order == 0 )
                    {
                        const Vec primary = f.sky ? modulate(sky, f.albedo) : f.emission;
                        sum = sum + primary;
                        if ( f.sky ) primarySky += mean(primary);
                        else primaryEmission += mean(primary);
                    }
                    else if ( !f.sky && !level.sectors[f.sector].surfaces[f.surface].adjoin )
                    {
                        const auto start = f.firstCorner;
                        const Vec incoming = previous[start + p.corner[0]] * (1 - hit.u - hit.v) +
                                             previous[start + p.corner[1]] * hit.u +
                                             previous[start + p.corner[2]] * hit.v;
                        sum = sum + modulate(incoming, f.albedo) * static_cast<float>(options.reflectivity);
                    }
                }
                next[j] = sum * (1.0f / static_cast<float>(options.samples));
                total[j] = total[j] + next[j];
                if ( selected[scene.corners[j].sector] )
                {
                    if ( order > 0 ) report.diffuse += mean(next[j]);
                    else
                    {
                        report.sky += primarySky / options.samples;
                        report.emission += primaryEmission / options.samples;
                    }
                }
                require(finite(total[j]), "Ray lighting generated non-finite radiance.");
            }
            if ( order == 0 )
            {
                previous = total; // Direct plus primary sky/emission seeds bounce one.
            }
            else
            {
                previous.swap(next);
            }
        }
        const bool scalar = (level.kind == ProjectType::JKDF2 && !level.extendedRgbLightingForJk)
            || level.kind == ProjectType::DroidWorks;
        for ( const auto& f : scene.faces )
        {
            if ( !selected[f.sector] )
            {
                continue;
            }
            const auto& sector = level.sectors[f.sector];
            const auto& face = sector.surfaces[f.surface];
            ++report.surfaces;
            report.corners += face.vertices.size();
            for ( std::size_t i = 0; i < face.vertices.size(); ++i )
            {
                const auto& a = sector.vertices[face.vertices[i]];
                const auto& b = sector.vertices[face.vertices[(i + 1) % face.vertices.size()]];
                report.longestEdge = std::max(report.longestEdge, std::hypot(b.x - a.x, b.y - a.y, b.z - a.z));
            }
            auto& corners = prepared.sectors[f.sector].surfaces[f.surface].texVertices;
            for ( std::size_t i = 0; i < corners.size(); ++i )
            {
                const Vec c = total[f.firstCorner + i];
                const float grey = (c.x + c.y + c.z) / 3;
                corners[i].color =
                    scalar ? ColorF{grey, grey, grey, grey}
                           : ColorF{c.x, c.y, c.z, level.sectors[f.sector].surfaces[f.surface].texVertices[i].color.a};
                corners[i].color.normalize();
            }
        }
        poll(progress, 1, 1);
        for ( const int s : targets )
        {
            auto& out = level.sectors[s];
            const auto& source = prepared.sectors[s];
            for ( std::size_t f = 0; f < out.surfaces.size(); ++f )
            {
                auto& corners = out.surfaces[f].texVertices;
                for ( std::size_t i = 0; i < corners.size(); ++i )
                {
                    const float originalWhite = corners[i].color.a;
                    corners[i].color = source.surfaces[f].texVertices[i].color;
                    if ( !scalar )
                    {
                        corners[i].color.a = originalWhite;
                    }
                }
            }
        }
        (void)levelApplyLightingAdjustments(level, targets);
        contributions = report;
        result.succeeded = true;
    }
    catch ( const Cancelled& )
    {
        result.cancelled = true;
        result.message = "Ray lighting cancelled.";
    }
    catch ( const std::exception& e )
    {
        result.message = e.what();
    }
    return result;
}

RayArchLightingResult bakeRayArchLighting(
    Level& level,
    const std::span<const RayArchLightingTarget> targets,
    const RayLightingOptions& options,
    const std::span<const RayLightingMaterial> materials,
    const std::span<const RayLightingBlocker> blockers,
    const assets::Templates* const templates,
    const RayLightIntersector& intersector,
    const LightingProgressCallback& progress)
{
    RayArchLightingResult result{};
    try
    {
        require(supportsArchLighting(level),
            "Ray ARCH lighting requires a MotS level or JKDF2 with extendedRgbLightingForJk.");
        require(!targets.empty(), "Ray ARCH lighting requires at least one target Thing.");
        require(options.samples > 0 && options.samples <= kRayLightingMaxSamples
                && options.bounces <= kRayLightingMaxBounces
                && std::isfinite(options.reflectivity) && options.reflectivity >= 0.0 && options.reflectivity <= 1.0
                && std::isfinite(options.skyIntensity) && options.skyIntensity >= 0.0 && options.skyIntensity <= 1000.0
                && validColor(rgb(options.skyColor), 1.0f),
            "Invalid ray lighting sampling, sky or reflectivity options.");

        std::unordered_set<std::int32_t> seenThings{};
        seenThings.reserve(targets.size());
        for ( const RayArchLightingTarget& target : targets )
        {
            require(target.thingIndex >= 0 && static_cast<std::size_t>(target.thingIndex) < level.things.size(),
                "Ray ARCH target Thing index is out of range.");
            require(seenThings.insert(target.thingIndex).second,
                "Ray ARCH targets contain a duplicate Thing index.");
            const Thing& thing = level.things[static_cast<std::size_t>(target.thingIndex)];
            require(isMotsArchThing(level, thing, templates),
                "Ray ARCH target Thing must have effective thingflags 0x8.");
            require(thing.sector >= 0 && static_cast<std::size_t>(thing.sector) < level.sectors.size(),
                "Ray ARCH target Thing must reside in a valid sector.");
            require(!target.topology.geosets.empty(),
                "Ray ARCH target requires resolved model topology.");
            const auto& g0 = target.topology.geosets.front();
            require(target.meshes.size() == g0.size(),
                "Ray ARCH target meshes must match geoset zero.");
            for ( std::size_t m = 0; m < g0.size(); ++m )
            {
                require(target.meshes[m].worldVertices.size() == g0[m],
                    "Ray ARCH target mesh vertex count must match geoset zero.");
                for ( const TVector& pt : target.meshes[m].worldVertices )
                {
                    require(std::isfinite(pt.x) && std::isfinite(pt.y) && std::isfinite(pt.z),
                        "Ray ARCH target vertex must be finite.");
                }
                if ( !target.meshes[m].worldNormals.empty() )
                {
                    require(target.meshes[m].worldNormals.size() == g0[m],
                        "Ray ARCH target mesh normals must match vertex count when supplied.");
                    for ( const TVector& n : target.meshes[m].worldNormals )
                    {
                        require(std::isfinite(n.x) && std::isfinite(n.y) && std::isfinite(n.z),
                            "Ray ARCH target vertex normal must be finite.");
                    }
                }
            }
        }

        poll(progress, 0, 1);
        const Scene scene = prepare(level, materials, blockers, progress);

        // Compute multi-bounce world radiance on a clean full-RGB copy for bounce gathers.
        Level worldCopy{};
        worldCopy.kind = level.kind;
        worldCopy.extendedRgbLightingForJk = level.kind == ProjectType::JKDF2 ? true : level.extendedRgbLightingForJk;
        worldCopy.header = level.header;
        worldCopy.sectors = level.sectors;
        worldCopy.lights = level.lights;
        std::vector<std::int32_t> allSectors(worldCopy.sectors.size());
        std::iota(allSectors.begin(), allSectors.end(), 0);

        std::vector<Vec> worldTotal;
        BlockerBvh blockerBvh{};
        if ( !blockers.empty() )
        {
            blockerBvh.build(blockers);
        }
        if ( options.cast3doDirectShadows && !blockers.empty() )
        {
            computeDirectSeedWith3doBlockers(worldCopy, scene, blockerBvh, options, progress, worldTotal);
        }
        else
        {
            const ProjectType savedKind = worldCopy.kind;
            if ( supportsArchLighting(worldCopy) )
            {
                worldCopy.kind = ProjectType::MOTS;
            }
            const bool seedOk = levelCalcRayDirectLightingSeed(worldCopy, allSectors, progress, options.direct);
            worldCopy.kind = savedKind;
            if ( !seedOk )
            {
                throw Cancelled{};
            }
            worldTotal.reserve(scene.corners.size());
            for ( const FaceData& f : scene.faces )
            {
                for ( const TexVertex& v : worldCopy.sectors[static_cast<std::size_t>(f.sector)]
                    .surfaces[static_cast<std::size_t>(f.surface)].texVertices )
                {
                    require(finite(rgb(v.color)), "Direct bake returned non-finite radiance.");
                    worldTotal.push_back(rgb(v.color));
                }
            }
        }

        const Vec sky = rgb(options.skyColor) * static_cast<float>(options.skyIntensity);
        const std::vector<Vec> dirs = hemisphere(options.samples);
        if ( options.bounces > 0 )
        {
            RayLightingResult worldTraceResult{};
            const auto contacts = trace(scene, dirs, intersector, progress, worldTraceResult);
            result.rays += worldTraceResult.rays;
            std::vector<Vec> previous = worldTotal;
            std::vector<Vec> next(scene.corners.size());
            for ( unsigned order = 0; order <= options.bounces; ++order )
            {
                for ( std::size_t j = 0; j < scene.corners.size(); ++j )
                {
                    Vec sum{};
                    for ( unsigned k = 0; k < options.samples; ++k )
                    {
                        const auto& hit = contacts[j * options.samples + k];
                        if ( hit.triangle < 0 )
                        {
                            continue;
                        }
                        const auto& p = scene.primitives[static_cast<std::size_t>(hit.triangle)];
                        if ( p.face < 0 )
                        {
                            continue;
                        }
                        const auto& f = scene.faces[static_cast<std::size_t>(p.face)];
                        if ( order == 0 )
                        {
                            sum = sum + (f.sky ? modulate(sky, f.albedo) : f.emission);
                        }
                        else if ( !f.sky && !level.sectors[static_cast<std::size_t>(f.sector)]
                            .surfaces[static_cast<std::size_t>(f.surface)].adjoin )
                        {
                            const auto start = f.firstCorner;
                            const Vec incoming = previous[start + static_cast<std::size_t>(p.corner[0])] * (1.0f - hit.u - hit.v)
                                + previous[start + static_cast<std::size_t>(p.corner[1])] * hit.u
                                + previous[start + static_cast<std::size_t>(p.corner[2])] * hit.v;
                            sum = sum + modulate(incoming, f.albedo) * static_cast<float>(options.reflectivity);
                        }
                    }
                    next[j] = sum * (1.0f / static_cast<float>(options.samples));
                    worldTotal[j] = worldTotal[j] + next[j];
                }
                if ( order == 0 )
                {
                    previous = worldTotal;
                }
                else
                {
                    previous.swap(next);
                }
            }
        }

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

        std::uint64_t remainingWork = kRayLightingMaxTraversalWork;
        std::int64_t nextWireIndex = 0;
        for ( const MotsArchLightObject& existing : level.motsArchLighting )
        {
            nextWireIndex = std::max(nextWireIndex, static_cast<std::int64_t>(existing.wireIndex) + 1);
        }

        struct StagedArchBake
        {
            std::int32_t thingIndex{ -1 };
            MotsArchLightObject object{};
            MotsArchAuthoringEntry entry{};
        };
        std::vector<StagedArchBake> staged{};
        staged.reserve(targets.size());

        for ( std::size_t tIdx = 0; tIdx < targets.size(); ++tIdx )
        {
            poll(progress, tIdx, targets.size());
            const RayArchLightingTarget& target = targets[tIdx];
            const Thing& thing = level.things[static_cast<std::size_t>(target.thingIndex)];

            std::size_t maxMeshCount = 0;
            for ( const auto& geoset : target.topology.geosets )
            {
                maxMeshCount = std::max(maxMeshCount, geoset.size());
            }
            std::vector<std::size_t> maxVertCounts(maxMeshCount, 0u);
            for ( const auto& geoset : target.topology.geosets )
            {
                for ( std::size_t m = 0; m < geoset.size(); ++m )
                {
                    maxVertCounts[m] = std::max(maxVertCounts[m], geoset[m]);
                }
            }

            MotsArchLightObject baked{};
            require(nextWireIndex <= std::numeric_limits<std::int32_t>::max(),
                "Ray ARCH lighting wire index exhausted.");
            baked.wireIndex = static_cast<std::int32_t>(nextWireIndex++);
            baked.meshes.resize(maxMeshCount);
            for ( std::size_t m = 0; m < maxMeshCount; ++m )
            {
                baked.meshes[m].wireIndex = static_cast<std::int32_t>(m);
                baked.meshes[m].vertices.assign(maxVertCounts[m], MotsArchLightVertex{});
            }

            std::vector<std::vector<TVector>> digestVertices(target.meshes.size());
            for ( std::size_t m = 0; m < target.meshes.size(); ++m )
            {
                digestVertices[m] = target.meshes[m].worldVertices;
                for ( std::size_t v = 0; v < target.meshes[m].worldVertices.size(); ++v )
                {
                    const TVector& ptD = target.meshes[m].worldVertices[v];
                    const Vec pt{
                        static_cast<float>(ptD.x),
                        static_cast<float>(ptD.y),
                        static_cast<float>(ptD.z) };
                    Vec normal{ 0.0f, 0.0f, 1.0f };
                    bool hasNormal = false;
                    if ( v < target.meshes[m].worldNormals.size() )
                    {
                        const TVector& nD = target.meshes[m].worldNormals[v];
                        const Vec rawN{ static_cast<float>(nD.x), static_cast<float>(nD.y), static_cast<float>(nD.z) };
                        const float nLen = std::sqrt(dot(rawN, rawN));
                        if ( nLen > 1e-6f && std::isfinite(nLen) )
                        {
                            normal = rawN * (1.0f / nLen);
                            hasNormal = true;
                        }
                    }
                    const Vec rayOrigin = hasNormal ? (pt + normal * 1e-3f) : pt;

                    // 1. Direct lighting (point lights + suns + multiply lights) with world+3DO occlusion.
                    const bool useExtendedRgb = supportsArchLighting(level);
                    Vec directSum{ 0.0f, 0.0f, 0.0f };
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
                            const float ndotl = hasNormal ? std::max(0.0f, dot(normal, sunDir)) : 1.0f;
                            if ( !(ndotl > 0.0f) )
                            {
                                continue;
                            }
                            bool reachesSky = noBlock;
                            if ( !noBlock )
                            {
                                const Contact hit = traceSingleRay(
                                    scene, rayOrigin, sunDir, thing.sector, 1e-3f, kFar,
                                    intersector, remainingWork, result.rays);
                                if ( hit.triangle >= 0 )
                                {
                                    const int faceIdx = scene.primitives[static_cast<std::size_t>(hit.triangle)].face;
                                    reachesSky = faceIdx >= 0 && scene.faces[static_cast<std::size_t>(faceIdx)].sky;
                                }
                            }
                            if ( reachesSky )
                            {
                                directSum = directSum + rgb(light.color) * (static_cast<float>(effInt) * ndotl);
                            }
                        }
                        else
                        {
                            if ( !(light.range > 0.0) || !std::isfinite(light.range) )
                            {
                                continue;
                            }
                            const Vec delta = lPos - pt;
                            const float dist = std::sqrt(dot(delta, delta));
                            const float rangeF = static_cast<float>(light.range);
                            if ( !std::isfinite(dist) || dist >= rangeF )
                            {
                                continue;
                            }
                            const Vec dir = dist > 1e-6f ? (delta * (1.0f / dist)) : normal;
                            float ndotl = 1.0f;
                            if ( hasNormal )
                            {
                                const float cosA = dot(normal, dir);
                                if ( cosA <= 0.0f )
                                {
                                    continue;
                                }
                                ndotl = options.direct.angleShading ? cosA : 1.0f;
                            }
                            if ( !noBlock && dist > 2e-3f )
                            {
                                const Contact hit = traceSingleRay(
                                    scene, rayOrigin, dir, thing.sector, 1e-3f, dist - 1e-3f,
                                    intersector, remainingWork, result.rays);
                                if ( hit.triangle >= 0 )
                                {
                                    continue;
                                }
                            }
                            const float falloff = (rangeF - dist) / rangeF;
                            const float weight = falloff * falloff * ndotl;
                            directSum = directSum + rgb(light.color) * (static_cast<float>(effInt) * weight);
                        }
                    }

                    // 2. Hemisphere ray-GI gather (sky + emissive + multi-bounce world diffuse).
                    Vec gatherSum{ 0.0f, 0.0f, 0.0f };
                    const Vec t = unit(cross(std::abs(normal.z) < 0.9f ? Vec{ 0.0f, 0.0f, 1.0f } : Vec{ 0.0f, 1.0f, 0.0f }, normal));
                    const Vec b = cross(normal, t);
                    for ( unsigned k = 0; k < options.samples; ++k )
                    {
                        const Vec local = dirs[k];
                        const float hemiSign = (!hasNormal && (k & 1u) != 0u) ? -1.0f : 1.0f;
                        const Vec rayDir = t * local.x + b * local.y + normal * (local.z * hemiSign);
                        const Contact hit = traceSingleRay(
                            scene, rayOrigin, rayDir, thing.sector, 1e-3f, kFar,
                            intersector, remainingWork, result.rays);
                        if ( hit.triangle < 0 )
                        {
                            continue;
                        }
                        const auto& p = scene.primitives[static_cast<std::size_t>(hit.triangle)];
                        if ( p.face < 0 )
                        {
                            continue;
                        }
                        const auto& f = scene.faces[static_cast<std::size_t>(p.face)];
                        if ( f.sky )
                        {
                            gatherSum = gatherSum + modulate(sky, f.albedo);
                        }
                        else if ( f.emission.x > 0.0f || f.emission.y > 0.0f || f.emission.z > 0.0f )
                        {
                            gatherSum = gatherSum + f.emission;
                        }
                        else if ( options.bounces > 0 && !level.sectors[static_cast<std::size_t>(f.sector)]
                            .surfaces[static_cast<std::size_t>(f.surface)].adjoin )
                        {
                            const auto start = f.firstCorner;
                            const Vec incoming = worldTotal[start + static_cast<std::size_t>(p.corner[0])] * (1.0f - hit.u - hit.v)
                                + worldTotal[start + static_cast<std::size_t>(p.corner[1])] * hit.u
                                + worldTotal[start + static_cast<std::size_t>(p.corner[2])] * hit.v;
                            gatherSum = gatherSum + modulate(incoming, f.albedo) * static_cast<float>(options.reflectivity);
                        }
                    }
                    const Vec giMean = gatherSum * (1.0f / static_cast<float>(options.samples));
                    const Vec combined = directSum + giMean;
                    require(finite(combined), "Ray ARCH lighting produced non-finite radiance.");
                    const float outR = std::clamp(combined.x, 0.0f, 1.0f);
                    const float outG = std::clamp(combined.y, 0.0f, 1.0f);
                    const float outB = std::clamp(combined.z, 0.0f, 1.0f);
                    const float outMono = (outR + outG + outB) / 3.0f;
                    baked.meshes[m].vertices[v] = MotsArchLightVertex{ outMono, outR, outG, outB };
                }
            }

            MotsArchAuthoringEntry entry{};
            entry.thingIndex = target.thingIndex;
            entry.origin = MotsArchSampleOrigin::BakedRayGiV1;
            entry.modelName = target.modelName;
            entry.modelEntrySha256Hex = target.modelEntrySha256Hex;
            entry.bakeProfile = std::string(archBakeProfileToken(ArchBakeProfile::RayGiV1));
            entry.bakeInputSha256Hex = archBakeInputDigestHex(ArchBakeProfile::RayGiV1, level.lights, digestVertices);
            entry.sampleSha256Hex = archSampleDigestHex(baked);

            staged.push_back(StagedArchBake{ target.thingIndex, std::move(baked), std::move(entry) });
        }

        // Failure-atomic publication.
        level.motsArchLighting.reserve(level.motsArchLighting.size() + staged.size());
        result.changedThingIndices.reserve(staged.size());
        for ( StagedArchBake& item : staged )
        {
            const std::int32_t newIdx = static_cast<std::int32_t>(level.motsArchLighting.size());
            level.motsArchLighting.push_back(std::move(item.object));
            level.things[static_cast<std::size_t>(item.thingIndex)].archLightingIndex = newIdx;
            std::erase_if(level.motsArchAuthoring,
                [thingIndex = item.thingIndex](const MotsArchAuthoringEntry& existing)
                {
                    return existing.thingIndex == thingIndex;
                });
            level.motsArchAuthoring.push_back(std::move(item.entry));
            result.changedThingIndices.push_back(item.thingIndex);
        }
        std::sort(level.motsArchAuthoring.begin(), level.motsArchAuthoring.end(),
            [](const MotsArchAuthoringEntry& a, const MotsArchAuthoringEntry& b)
            {
                return a.thingIndex < b.thingIndex;
            });
        result.succeeded = true;
    }
    catch ( const Cancelled& )
    {
        result.cancelled = true;
        result.message = "Ray ARCH lighting cancelled.";
    }
    catch ( const std::exception& e )
    {
        result.message = e.what();
    }
    return result;
}

} // namespace sed::level
