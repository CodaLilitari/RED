#include "sed/level/model_sector_clip.hpp"

#include "sed/level/geometry.hpp"
#include "sed/text.hpp"
#include "sed/values.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <iomanip>
#include <limits>
#include <map>
#include <set>
#include <sstream>
#include <tuple>
#include <unordered_map>

namespace sed::level
{
namespace
{

constexpr double kClipEps = 1e-7;
constexpr double kPi = 3.14159265358979323846;

struct SoupVertex
{
    TVector pos{};
    float u{};
    float v{};
    ColorF color{ ColorWhite };
    TVector normal{};
};

struct SoupFace
{
    std::string material{};
    std::string meshName{};
    std::uint32_t faceFlags{};
    std::int32_t geo{ 4 };
    std::int32_t light{ 3 };
    std::int32_t tex{ 1 };
    ColorF extraLight{ 0.0f, 0.0f, 0.0f, 1.0f };
    std::vector<SoupVertex> corners{};
    TVector faceNormal{};
    std::size_t sourceFaceId{};
};

TVector rotateYaw(const TVector& v, const double yawDeg) noexcept
{
    if ( std::abs(yawDeg) < 1e-12 )
    {
        return v;
    }
    const double rad = yawDeg * (kPi / 180.0);
    const double c = std::cos(rad);
    const double s = std::sin(rad);
    return { v.x * c - v.y * s, v.x * s + v.y * c, v.z };
}

TVector computeNewellNormal(const std::vector<SoupVertex>& corners) noexcept
{
    TVector n{};
    const std::size_t count = corners.size();
    for ( std::size_t i = 0; i < count; ++i )
    {
        const TVector& a = corners[i].pos;
        const TVector& b = corners[(i + 1) % count].pos;
        n.x += (a.y - b.y) * (a.z + b.z);
        n.y += (a.z - b.z) * (a.x + b.x);
        n.z += (a.x - b.x) * (a.y + b.y);
    }
    (void)n.Normalize();
    return n;
}

double polygonArea3d(const std::vector<SoupVertex>& corners) noexcept
{
    if ( corners.size() < 3 )
    {
        return 0.0;
    }
    const TVector& p0 = corners[0].pos;
    double area = 0.0;
    for ( std::size_t i = 1; i + 1 < corners.size(); ++i )
    {
        const TVector e1 = corners[i].pos.Sub(p0);
        const TVector e2 = corners[i + 1].pos.Sub(p0);
        area += 0.5 * e1.Cross(e2).Length();
    }
    return area;
}

SoupVertex lerpVertex(const SoupVertex& a, const SoupVertex& b, const double t) noexcept
{
    SoupVertex out{};
    out.pos = {
        a.pos.x + (b.pos.x - a.pos.x) * t,
        a.pos.y + (b.pos.y - a.pos.y) * t,
        a.pos.z + (b.pos.z - a.pos.z) * t
    };
    out.u = static_cast<float>(static_cast<double>(a.u) + (static_cast<double>(b.u) - a.u) * t);
    out.v = static_cast<float>(static_cast<double>(a.v) + (static_cast<double>(b.v) - a.v) * t);
    out.color = {
        static_cast<float>(a.color.r + (b.color.r - a.color.r) * t),
        static_cast<float>(a.color.g + (b.color.g - a.color.g) * t),
        static_cast<float>(a.color.b + (b.color.b - a.color.b) * t),
        static_cast<float>(a.color.a + (b.color.a - a.color.a) * t)
    };
    out.normal = {
        a.normal.x + (b.normal.x - a.normal.x) * t,
        a.normal.y + (b.normal.y - a.normal.y) * t,
        a.normal.z + (b.normal.z - a.normal.z) * t
    };
    if ( out.normal.Normalize() == 0.0 )
    {
        out.normal = a.normal;
    }
    return out;
}

struct SectorPlane
{
    TVector point{};
    TVector inwardNormal{};
    std::int32_t adjoinSector{ -1 };
};

struct Aabb
{
    TVector lo{ std::numeric_limits<double>::infinity(), std::numeric_limits<double>::infinity(),
        std::numeric_limits<double>::infinity() };
    TVector hi{ -std::numeric_limits<double>::infinity(), -std::numeric_limits<double>::infinity(),
        -std::numeric_limits<double>::infinity() };

    void expand(const TVector& p) noexcept
    {
        lo.x = std::min(lo.x, p.x); lo.y = std::min(lo.y, p.y); lo.z = std::min(lo.z, p.z);
        hi.x = std::max(hi.x, p.x); hi.y = std::max(hi.y, p.y); hi.z = std::max(hi.z, p.z);
    }

    bool overlaps(const Aabb& o, const double pad = 1e-4) const noexcept
    {
        return lo.x <= o.hi.x + pad && hi.x >= o.lo.x - pad
            && lo.y <= o.hi.y + pad && hi.y >= o.lo.y - pad
            && lo.z <= o.hi.z + pad && hi.z >= o.lo.z - pad;
    }
};

std::vector<SectorPlane> extractSectorPlanes(const Sector& sector, Aabb& outBox)
{
    std::vector<SectorPlane> planes{};
    if ( sector.vertices.empty() || sector.surfaces.empty() )
    {
        return planes;
    }
    const TVector center = sectorCalcCenter(sector);
    for ( const Vertex& v : sector.vertices )
    {
        outBox.expand({ v.x, v.y, v.z });
    }
    planes.reserve(sector.surfaces.size());
    for ( const Surface& surf : sector.surfaces )
    {
        if ( surf.vertices.size() < 3 )
        {
            continue;
        }
        const std::int32_t i0 = surf.vertices.front();
        if ( i0 < 0 || static_cast<std::size_t>(i0) >= sector.vertices.size() )
        {
            continue;
        }
        const Vertex& v0 = sector.vertices[static_cast<std::size_t>(i0)];
        TVector p0{ v0.x, v0.y, v0.z };
        TVector n = surfaceCalcNormalNewell(sector, surf);
        if ( n.Normalize() == 0.0 )
        {
            n = surf.normal;
            if ( n.Normalize() == 0.0 )
            {
                continue;
            }
        }
        // Orient inward toward the convex sector interior.
        if ( center.Sub(p0).Dot(n) < 0.0 )
        {
            n = { -n.x, -n.y, -n.z };
        }
        const std::int32_t adjoinSec = surf.adjoin ? surf.adjoin->sector : -1;
        planes.push_back({ p0, n, adjoinSec });
    }
    return planes;
}

std::vector<SoupVertex> clipPolygonAgainstPlane(
    const std::vector<SoupVertex>& poly,
    const SectorPlane& plane)
{
    std::vector<SoupVertex> out{};
    const std::size_t n = poly.size();
    if ( n < 3 )
    {
        return out;
    }
    out.reserve(n + 1);
    for ( std::size_t i = 0; i < n; ++i )
    {
        const SoupVertex& a = poly[i];
        const SoupVertex& b = poly[(i + 1) % n];
        const double da = a.pos.Sub(plane.point).Dot(plane.inwardNormal);
        const double db = b.pos.Sub(plane.point).Dot(plane.inwardNormal);
        const bool aIn = da >= -kClipEps;
        const bool bIn = db >= -kClipEps;
        if ( aIn )
        {
            out.push_back(a);
        }
        if ( (da < -kClipEps && db > kClipEps) || (da > kClipEps && db < -kClipEps) )
        {
            const double t = da / (da - db);
            out.push_back(lerpVertex(a, b, std::clamp(t, 0.0, 1.0)));
        }
        (void)bIn;
    }
    // Collapse consecutive coincident vertices introduced near plane corners.
    std::vector<SoupVertex> cleaned{};
    cleaned.reserve(out.size());
    for ( const SoupVertex& v : out )
    {
        if ( cleaned.empty() || cleaned.back().pos.Sub(v.pos).Length() > 1e-7 )
        {
            cleaned.push_back(v);
        }
    }
    if ( cleaned.size() >= 2 && cleaned.front().pos.Sub(cleaned.back().pos).Length() <= 1e-7 )
    {
        cleaned.pop_back();
    }
    return cleaned;
}

std::string sanitizeToken(std::string text, const std::size_t maxLen)
{
    std::string out{};
    for ( const char ch : text )
    {
        const unsigned char u = static_cast<unsigned char>(ch);
        if ( (u >= 'a' && u <= 'z') || (u >= 'A' && u <= 'Z') || (u >= '0' && u <= '9') || ch == '_' || ch == '-' )
        {
            out.push_back(static_cast<char>(std::tolower(u)));
        }
        else if ( ch == ' ' || ch == '.' )
        {
            out.push_back('_');
        }
        if ( out.size() >= maxLen )
        {
            break;
        }
    }
    if ( out.empty() )
    {
        out = "part";
    }
    return out;
}

std::string formatDecimal(const double v)
{
    std::ostringstream os;
    os << std::fixed << std::setprecision(4) << v;
    return os.str();
}

void upsertTemplate(
    Level& level,
    const std::string& name,
    const std::string& parent,
    const std::string& modelFileName,
    const double radius,
    const std::int32_t collide,
    const std::uint32_t thingFlags)
{
    const auto makeParam = [](const std::string& key, const std::string& val) -> TplValue
    {
        TplValue tv{};
        tv.name = key;
        tv.type = ValueType::str;
        tv.stringValue = val;
        return tv;
    };

    const double safeRadius = std::max(0.01, std::ceil(radius * 1000.0) / 1000.0);
    std::vector<TplValue> values{};
    values.push_back(makeParam("model3d", modelFileName));
    values.push_back(makeParam("size", formatDecimal(safeRadius)));
    values.push_back(makeParam("movesize", formatDecimal(safeRadius)));
    if ( collide >= 0 )
    {
        values.push_back(makeParam("collide", std::to_string(collide)));
    }
    if ( thingFlags != 0u )
    {
        std::ostringstream hex;
        hex << "0x" << std::hex << thingFlags;
        values.push_back(makeParam("thingflags", hex.str()));
    }

    for ( ThingTemplate& existing : level.templates )
    {
        if ( sed::text::iequalsAscii(existing.name, name) )
        {
            existing.parent = parent;
            existing.values = std::move(values);
            return;
        }
    }
    ThingTemplate tpl{};
    tpl.name = name;
    tpl.parent = parent;
    tpl.values = std::move(values);
    level.templates.push_back(std::move(tpl));
}

assets::Model3do buildPartModel(
    const std::vector<SoupFace>& faces,
    const TVector& origin,
    const ModelSectorClipOptions& options,
    const double version,
    std::size_t& outWalkableCount)
{
    assets::Model3do model{};
    model.version = (version == 2.3) ? 2.3 : 2.1;
    model.geosetCount = 1;
    model.insertOffset = {};
    model.hierarchyTransformsApplied = false;

    std::unordered_map<std::string, std::int32_t> matIndex{};
    std::vector<std::string> meshOrder{};
    std::unordered_map<std::string, std::vector<SoupFace>> grouped{};
    for ( const SoupFace& face : faces )
    {
        if ( !face.material.empty() && !matIndex.contains(face.material) )
        {
            matIndex.emplace(face.material, static_cast<std::int32_t>(model.materials.size()));
            model.materials.push_back(face.material);
        }
        if ( !grouped.contains(face.meshName) )
        {
            meshOrder.push_back(face.meshName);
        }
        grouped[face.meshName].push_back(face);
    }

    const std::size_t maxV = std::clamp<std::size_t>(options.maxVerticesPerMesh, 12, assets::kModel3doMaxMeshVertices);
    const std::size_t maxUv = std::clamp<std::size_t>(options.maxTexVerticesPerMesh, 12, assets::kModel3doMaxMeshTextureVertices);
    const std::size_t maxF = std::clamp<std::size_t>(options.maxFacesPerMesh, 1, assets::kModel3doMaxMeshFaces);

    struct VertexKey
    {
        std::int64_t x{}, y{}, z{}, r{}, g{}, b{}, a{};
        bool operator==(const VertexKey&) const noexcept = default;
    };
    struct VertexKeyHash
    {
        std::size_t operator()(const VertexKey& k) const noexcept
        {
            std::size_t h = static_cast<std::size_t>(k.x) * 73856093u;
            h ^= static_cast<std::size_t>(k.y) * 19349663u;
            h ^= static_cast<std::size_t>(k.z) * 83492791u;
            h ^= static_cast<std::size_t>(k.r) * 2654435761u;
            h ^= static_cast<std::size_t>(k.g) * 1013904223u;
            h ^= static_cast<std::size_t>(k.b) * 1664525u;
            return h;
        }
    };
    struct UvKey
    {
        std::int64_t u{}, v{};
        bool operator==(const UvKey&) const noexcept = default;
    };
    struct UvKeyHash
    {
        std::size_t operator()(const UvKey& k) const noexcept
        {
            return (static_cast<std::size_t>(k.u) * 73856093u) ^ (static_cast<std::size_t>(k.v) * 19349663u);
        }
    };

    outWalkableCount = 0;
    double modelRadius = 0.0;

    for ( const std::string& groupName : meshOrder )
    {
        std::vector<SoupFace> groupFaces = grouped[groupName];
        // Expand any polygon exceeding JK's 24-corner face cap via triangle fan.
        std::vector<SoupFace> retailFaces{};
        retailFaces.reserve(groupFaces.size());
        for ( const SoupFace& f : groupFaces )
        {
            if ( f.corners.size() <= assets::kModel3doMaxFaceVertices )
            {
                retailFaces.push_back(f);
            }
            else
            {
                for ( std::size_t i = 1; i + 1 < f.corners.size(); ++i )
                {
                    SoupFace tri = f;
                    tri.corners = { f.corners[0], f.corners[i], f.corners[i + 1] };
                    retailFaces.push_back(std::move(tri));
                }
            }
        }

        if ( options.sortWalkableFacesFirst )
        {
            std::stable_sort(retailFaces.begin(), retailFaces.end(),
                [](const SoupFace& a, const SoupFace& b)
                {
                    const bool aWalk = a.faceNormal.z > 0.8;
                    const bool bWalk = b.faceNormal.z > 0.8;
                    return aWalk && !bWalk;
                });
        }

        std::size_t partIdx = 0;
        const auto makeFreshMesh = [&](const std::size_t idx) -> assets::Model3doMesh
        {
            assets::Model3doMesh mesh{};
            const std::string base = sanitizeToken(groupName, 24);
            mesh.name = (idx == 0) ? base : (base + "_" + std::to_string(idx));
            mesh.geo = 4;
            mesh.light = 3;
            mesh.tex = 1;
            return mesh;
        };

        assets::Model3doMesh current = makeFreshMesh(0);
        std::unordered_map<VertexKey, std::int32_t, VertexKeyHash> vMap{};
        std::unordered_map<UvKey, std::int32_t, UvKeyHash> uvMap{};

        const auto finalizeMesh = [&](assets::Model3doMesh& mesh)
        {
            if ( mesh.faces.empty() )
            {
                return;
            }
            double r = 0.0;
            for ( const assets::Model3doVertex& v : mesh.vertices )
            {
                r = std::max(r, std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z));
            }
            mesh.authoredRadius = r;
            mesh.radius = r;
            modelRadius = std::max(modelRadius, r);
            model.meshes.push_back(std::move(mesh));
        };

        for ( const SoupFace& f : retailFaces )
        {
            const std::size_t cCount = f.corners.size();
            if ( !current.faces.empty()
                && (current.vertices.size() + cCount > maxV
                    || current.texVertices.size() + cCount > maxUv
                    || current.faces.size() + 1 > maxF) )
            {
                finalizeMesh(current);
                ++partIdx;
                current = makeFreshMesh(partIdx);
                vMap.clear();
                uvMap.clear();
            }

            if ( f.faceNormal.z > 0.8 )
            {
                ++outWalkableCount;
            }

            assets::Model3doFace outFace{};
            outFace.material = f.material.empty() ? -1 : matIndex.at(f.material);
            outFace.faceFlags = f.faceFlags;
            outFace.geo = f.geo;
            outFace.light = f.light;
            outFace.tex = f.tex;
            outFace.extraLight = f.extraLight;
            outFace.vertices.reserve(cCount);
            outFace.texVertices.reserve(cCount);

            for ( const SoupVertex& corner : f.corners )
            {
                const TVector local = corner.pos.Sub(origin);
                const VertexKey vk{
                    static_cast<std::int64_t>(std::llround(local.x * 1e6)),
                    static_cast<std::int64_t>(std::llround(local.y * 1e6)),
                    static_cast<std::int64_t>(std::llround(local.z * 1e6)),
                    static_cast<std::int64_t>(std::llround(corner.color.r * 1e4)),
                    static_cast<std::int64_t>(std::llround(corner.color.g * 1e4)),
                    static_cast<std::int64_t>(std::llround(corner.color.b * 1e4)),
                    static_cast<std::int64_t>(std::llround(corner.color.a * 1e4))
                };
                auto vit = vMap.find(vk);
                std::int32_t vi{};
                if ( vit == vMap.end() )
                {
                    vi = static_cast<std::int32_t>(current.vertices.size());
                    vMap.emplace(vk, vi);
                    current.vertices.push_back({ local.x, local.y, local.z, corner.color });
                    current.vertexNormals.push_back(corner.normal);
                }
                else
                {
                    vi = vit->second;
                }
                outFace.vertices.push_back(vi);

                const UvKey tk{
                    static_cast<std::int64_t>(std::llround(static_cast<double>(corner.u) * 1e4)),
                    static_cast<std::int64_t>(std::llround(static_cast<double>(corner.v) * 1e4))
                };
                auto tit = uvMap.find(tk);
                std::int32_t ti{};
                if ( tit == uvMap.end() )
                {
                    ti = static_cast<std::int32_t>(current.texVertices.size());
                    uvMap.emplace(tk, ti);
                    current.texVertices.push_back({ corner.u, corner.v });
                }
                else
                {
                    ti = tit->second;
                }
                outFace.texVertices.push_back(ti);
            }

            current.faces.push_back(std::move(outFace));
            current.faceNormals.push_back(f.faceNormal);
        }
        finalizeMesh(current);
    }

    model.radius = modelRadius;
    model.authoredModelRadius = modelRadius;
    model.nodes.reserve(model.meshes.size());
    model.meshSourceIndices.reserve(model.meshes.size());
    for ( std::size_t i = 0; i < model.meshes.size(); ++i )
    {
        assets::Model3doNode node{};
        node.id = static_cast<std::int32_t>(i);
        node.flags = 0;
        node.type = 0;
        node.mesh = static_cast<std::int32_t>(i);
        node.parent = (i == 0) ? -1 : 0;
        node.name = model.meshes[i].name;
        model.nodes.push_back(std::move(node));
        model.meshSourceIndices.push_back(static_cast<std::int32_t>(i));
    }
    return model;
}

} // namespace

ModelSectorClipResult clipModelToSectorPlanes(
    Level& level,
    const assets::Model3do& sourceModel,
    const ModelSectorClipOptions& options)
{
    ModelSectorClipResult out{};
    if ( sourceModel.meshes.empty() )
    {
        out.error = "Source 3DO contains no meshes.";
        return out;
    }
    if ( level.sectors.empty() )
    {
        out.error = "Level contains no sectors to clip against.";
        return out;
    }

    // Flatten source model into world-space polygon soup.
    std::vector<SoupFace> soup{};
    Aabb modelBox{};
    std::size_t nextFaceId = 0;
    for ( std::size_t m = 0; m < sourceModel.meshes.size(); ++m )
    {
        const assets::Model3doMesh& mesh = sourceModel.meshes[m];
        const std::string meshName = mesh.name.empty() ? ("mesh_" + std::to_string(m)) : mesh.name;
        for ( std::size_t f = 0; f < mesh.faces.size(); ++f )
        {
            const assets::Model3doFace& face = mesh.faces[f];
            if ( face.vertices.size() < 3 )
            {
                continue;
            }
            SoupFace sf{};
            sf.meshName = meshName;
            if ( face.material >= 0 && static_cast<std::size_t>(face.material) < sourceModel.materials.size() )
            {
                sf.material = sourceModel.materials[static_cast<std::size_t>(face.material)];
            }
            sf.faceFlags = face.faceFlags;
            sf.geo = face.geo;
            sf.light = face.light;
            sf.tex = face.tex;
            sf.extraLight = face.extraLight;
            sf.sourceFaceId = nextFaceId++;
            sf.corners.reserve(face.vertices.size());

            bool valid = true;
            for ( std::size_t c = 0; c < face.vertices.size(); ++c )
            {
                const std::int32_t vi = face.vertices[c];
                if ( vi < 0 || static_cast<std::size_t>(vi) >= mesh.vertices.size() )
                {
                    valid = false;
                    break;
                }
                const assets::Model3doVertex& mv = mesh.vertices[static_cast<std::size_t>(vi)];
                SoupVertex sv{};
                const TVector rotated = rotateYaw({ mv.x, mv.y, mv.z }, options.yawDeg);
                sv.pos = { rotated.x + options.origin.x, rotated.y + options.origin.y, rotated.z + options.origin.z };
                sv.color = mv.color;
                if ( c < face.texVertices.size() )
                {
                    const std::int32_t ti = face.texVertices[c];
                    if ( ti >= 0 && static_cast<std::size_t>(ti) < mesh.texVertices.size() )
                    {
                        sv.u = mesh.texVertices[static_cast<std::size_t>(ti)].u;
                        sv.v = mesh.texVertices[static_cast<std::size_t>(ti)].v;
                    }
                }
                if ( static_cast<std::size_t>(vi) < mesh.vertexNormals.size() )
                {
                    sv.normal = rotateYaw(mesh.vertexNormals[static_cast<std::size_t>(vi)], options.yawDeg);
                }
                modelBox.expand(sv.pos);
                sf.corners.push_back(sv);
            }
            if ( !valid || sf.corners.size() < 3 )
            {
                continue;
            }
            sf.faceNormal = computeNewellNormal(sf.corners);
            for ( SoupVertex& sv : sf.corners )
            {
                if ( sv.normal.Length() < 1e-9 )
                {
                    sv.normal = sf.faceNormal;
                }
                else
                {
                    (void)sv.normal.Normalize();
                }
            }
            soup.push_back(std::move(sf));
        }
    }

    if ( soup.empty() )
    {
        out.error = "Source 3DO contains no valid polygon faces.";
        return out;
    }

    // Build candidate sector list.
    std::vector<std::int32_t> targetSectors{};
    if ( !options.sectors.empty() )
    {
        std::set<std::int32_t> uniq{};
        for ( const std::int32_t s : options.sectors )
        {
            if ( s < 0 || static_cast<std::size_t>(s) >= level.sectors.size() )
            {
                out.error = "Sector index out of range: " + std::to_string(s);
                return out;
            }
            if ( uniq.insert(s).second )
            {
                targetSectors.push_back(s);
            }
        }
    }
    else
    {
        targetSectors.reserve(level.sectors.size());
        for ( std::size_t i = 0; i < level.sectors.size(); ++i )
        {
            targetSectors.push_back(static_cast<std::int32_t>(i));
        }
    }

    Level candidate = level;
    const std::string cleanPrefix = sanitizeToken(options.namePrefix, 16);
    const std::string defaultParent = !options.templateParent.empty()
        ? options.templateParent
        : (options.collide == 3 || options.sortWalkableFacesFirst ? "_walkstruct" : "_decor");

    for ( const std::int32_t secIdx : targetSectors )
    {
        const Sector& sector = candidate.sectors[static_cast<std::size_t>(secIdx)];
        Aabb secBox{};
        const std::vector<SectorPlane> planes = extractSectorPlanes(sector, secBox);
        if ( planes.empty() || !secBox.overlaps(modelBox) )
        {
            continue;
        }
        ++out.sectorsTested;

        std::vector<SoupFace> clippedFaces{};
        Aabb partBox{};
        for ( const SoupFace& face : soup )
        {
            std::vector<SoupVertex> poly = face.corners;
            bool skipCoplanarTie = false;
            for ( const SectorPlane& plane : planes )
            {
                // If the entire polygon lies coplanar on a shared portal plane with a lower-index
                // sector, assign it deterministically to the lower-index sector to prevent Z-fighting.
                if ( plane.adjoinSector >= 0 && plane.adjoinSector < secIdx )
                {
                    bool allOnPlane = true;
                    for ( const SoupVertex& v : poly )
                    {
                        if ( std::abs(v.pos.Sub(plane.point).Dot(plane.inwardNormal)) > 1e-5 )
                        {
                            allOnPlane = false;
                            break;
                        }
                    }
                    if ( allOnPlane )
                    {
                        skipCoplanarTie = true;
                        break;
                    }
                }
                poly = clipPolygonAgainstPlane(poly, plane);
                if ( poly.size() < 3 )
                {
                    break;
                }
            }
            if ( skipCoplanarTie || poly.size() < 3 || polygonArea3d(poly) <= 1e-9 )
            {
                continue;
            }
            SoupFace cf = face;
            cf.corners = std::move(poly);
            cf.faceNormal = computeNewellNormal(cf.corners);
            if ( cf.faceNormal.Length() < 1e-9 )
            {
                cf.faceNormal = face.faceNormal;
            }
            for ( const SoupVertex& v : cf.corners )
            {
                partBox.expand(v.pos);
            }
            clippedFaces.push_back(std::move(cf));
        }

        if ( clippedFaces.empty() )
        {
            continue;
        }

        // Place Thing origin at the midpoint of the clipped part's bounds clamped inside sector bounds
        // (minimizes 3DO bounding radius while staying strictly inside the owning sector).
        const TVector partOrigin{
            0.5 * (partBox.lo.x + partBox.hi.x),
            0.5 * (partBox.lo.y + partBox.hi.y),
            0.5 * (partBox.lo.z + partBox.hi.z)
        };

        std::size_t walkableCount = 0;
        assets::Model3do partModel = buildPartModel(
            clippedFaces, partOrigin, options, sourceModel.version, walkableCount);
        if ( partModel.meshes.empty() )
        {
            continue;
        }

        ClippedSectorModelPart part{};
        part.sector = secIdx;
        part.origin = partOrigin;
        part.modelFileName = cleanPrefix + "_s" + std::to_string(secIdx) + ".3do";
        part.radius = partModel.radius;
        part.walkableFacesFirst = walkableCount;
        for ( const assets::Model3doMesh& m : partModel.meshes )
        {
            part.totalVertices += m.vertices.size();
            part.totalTexVertices += m.texVertices.size();
            part.totalFaces += m.faces.size();
        }
        part.model3doText = assets::saveTo3DO(partModel);
        part.model = std::move(partModel);

        if ( options.placeThings )
        {
            part.templateName = cleanPrefix + "_s" + std::to_string(secIdx);
            upsertTemplate(candidate, part.templateName, defaultParent, part.modelFileName,
                part.radius, options.collide, options.thingFlags);
            Thing& thing = candidate.newThing();
            thing.name = part.templateName;
            thing.templateName = part.templateName;
            thing.sector = secIdx;
            thing.x = partOrigin.x;
            thing.y = partOrigin.y;
            thing.z = partOrigin.z;
            thing.layer = sector.layer;
            part.thingIndex = static_cast<std::int32_t>(candidate.things.size() - 1);
        }

        out.totalFaces += part.totalFaces;
        out.totalMeshes += part.model.meshes.size();
        out.parts.push_back(std::move(part));
    }

    if ( options.placeThings )
    {
        level = std::move(candidate);
    }
    out.ok = true;
    return out;
}

} // namespace sed::level
