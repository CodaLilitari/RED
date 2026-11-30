#include "sed/level/geometry_accelerators.hpp"

#include "sed/level/cleave.hpp"
#include "sed/level/geometry.hpp"
#include "sed/level/uv.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <numbers>
#include <utility>
#include <vector>

namespace sed::level
{
namespace
{

// Deterministic cross-platform SplitMix64 PRNG
class SplitMix64
{
public:
    explicit SplitMix64(const std::uint64_t seed) noexcept : state_(seed) {}

    std::uint64_t nextU64() noexcept
    {
        std::uint64_t z = (state_ += 0x9e3779b97f4a7c15ull);
        z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
        z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
        return z ^ (z >> 31);
    }

    double nextUnit() noexcept
    {
        return static_cast<double>(nextU64() >> 11) * (1.0 / 9007199254740992.0);
    }

private:
    std::uint64_t state_{};
};

double pointToSegmentDistance3d(const TVector& p, const TVector& a, const TVector& b) noexcept
{
    const TVector ab = b.Sub(a);
    const double len2 = ab.Dot(ab);
    if ( !(len2 > 1e-12) )
    {
        return p.Distance(a.x, a.y, a.z);
    }
    const double t = std::clamp(p.Sub(a).Dot(ab) / len2, 0.0, 1.0);
    const TVector proj = a.Add(ab.Scaled(t));
    return p.Distance(proj.x, proj.y, proj.z);
}

bool resolveVertexPosition(const Level& level, const VertexRef& ref, TVector& out) noexcept
{
    if ( ref.sector < 0 || static_cast<std::size_t>(ref.sector) >= level.sectors.size() )
    {
        return false;
    }
    const Sector& sec = level.sectors[static_cast<std::size_t>(ref.sector)];
    if ( ref.vertex < 0 || static_cast<std::size_t>(ref.vertex) >= sec.vertices.size() )
    {
        return false;
    }
    const Vertex& v = sec.vertices[static_cast<std::size_t>(ref.vertex)];
    out = { v.x, v.y, v.z };
    return std::isfinite(out.x) && std::isfinite(out.y) && std::isfinite(out.z);
}

} // namespace

ThreePointPlaneResult computePlaneFromThreePoints(
    const TVector& a, const TVector& b, const TVector& c) noexcept
{
    ThreePointPlaneResult out{};
    if ( !std::isfinite(a.x) || !std::isfinite(a.y) || !std::isfinite(a.z)
        || !std::isfinite(b.x) || !std::isfinite(b.y) || !std::isfinite(b.z)
        || !std::isfinite(c.x) || !std::isfinite(c.y) || !std::isfinite(c.z) )
    {
        out.error = "Non-finite vertex coordinates.";
        return out;
    }
    const TVector ab = b.Sub(a);
    const TVector ac = c.Sub(a);
    const TVector cross = ab.Cross(ac);
    const double len = cross.Length();
    if ( !(len > 1e-9) || !std::isfinite(len) )
    {
        out.error = "The three selected vertices are collinear or coincident.";
        return out;
    }
    out.normal = { cross.x / len, cross.y / len, cross.z / len };
    out.point = a;
    out.ok = true;
    return out;
}

bool levelCleaveSectorByThreeVertices(
    Level& level,
    const std::int32_t sector,
    const VertexRef& a,
    const VertexRef& b,
    const VertexRef& c) noexcept
{
    TVector pa{};
    TVector pb{};
    TVector pc{};
    if ( !resolveVertexPosition(level, a, pa)
        || !resolveVertexPosition(level, b, pb)
        || !resolveVertexPosition(level, c, pc) )
    {
        return false;
    }
    const ThreePointPlaneResult plane = computePlaneFromThreePoints(pa, pb, pc);
    if ( !plane.ok )
    {
        return false;
    }
    return levelCleaveSector(level, sector, plane.normal, plane.point.x, plane.point.y, plane.point.z);
}

std::optional<std::int32_t> levelExtrudeSurfaceDirectional(
    Level& level,
    const SurfaceRef surfaceRef,
    const TVector& offset,
    const double capScale)
{
    if ( surfaceRef.sector < 0 || static_cast<std::size_t>(surfaceRef.sector) >= level.sectors.size() )
    {
        return std::nullopt;
    }
    if ( !std::isfinite(offset.x) || !std::isfinite(offset.y) || !std::isfinite(offset.z)
        || !std::isfinite(capScale) || !(capScale >= 0.05 && capScale <= 20.0) )
    {
        return std::nullopt;
    }

    const Sector& srcSector = level.sectors[static_cast<std::size_t>(surfaceRef.sector)];
    if ( surfaceRef.surface < 0 || static_cast<std::size_t>(surfaceRef.surface) >= srcSector.surfaces.size() )
    {
        return std::nullopt;
    }
    const Surface& srcSurface = srcSector.surfaces[static_cast<std::size_t>(surfaceRef.surface)];
    if ( srcSurface.adjoin.has_value() || srcSurface.vertices.size() < 3 )
    {
        return std::nullopt;
    }
    // Extrusion must move outward opposite to the inward-facing room normal
    if ( offset.Dot(srcSurface.normal) >= -1e-4 )
    {
        return std::nullopt;
    }

    Level candidate = level;
    const Sector& srcSec = candidate.sectors[static_cast<std::size_t>(surfaceRef.sector)];
    const Surface& srcSurf = srcSec.surfaces[static_cast<std::size_t>(surfaceRef.surface)];
    const std::size_t n = srcSurf.vertices.size();

    std::vector<TVector> basePts(n);
    TVector baseCentroid{};
    for ( std::size_t i = 0; i < n; ++i )
    {
        const std::int32_t vi = srcSurf.vertices[i];
        if ( vi < 0 || static_cast<std::size_t>(vi) >= srcSec.vertices.size() )
        {
            return std::nullopt;
        }
        const Vertex& v = srcSec.vertices[static_cast<std::size_t>(vi)];
        basePts[i] = { v.x, v.y, v.z };
        baseCentroid = baseCentroid.Add(basePts[i]);
    }
    baseCentroid = baseCentroid.Scaled(1.0 / static_cast<double>(n));
    const TVector capCentroid = baseCentroid.Add(offset);

    Sector& ext = candidate.newSector();
    ext.colormap = srcSec.colormap;
    ext.colormapIndex = srcSec.colormapIndex;
    ext.ambient = srcSec.ambient;
    ext.extraLight = srcSec.extraLight;
    ext.tint = srcSec.tint;
    ext.layer = srcSec.layer;

    ext.vertices.reserve(2 * n);
    // Vertices 0..n-1: base polygon; n..2n-1: extruded + scaled cap polygon
    for ( std::size_t i = 0; i < n; ++i )
    {
        ext.vertices.push_back(Vertex{ basePts[i].x, basePts[i].y, basePts[i].z, 0 });
    }
    for ( std::size_t i = 0; i < n; ++i )
    {
        const TVector rel = basePts[i].Sub(baseCentroid).Scaled(capScale);
        const TVector p = capCentroid.Add(rel);
        ext.vertices.push_back(Vertex{ p.x, p.y, p.z, 0 });
    }

    auto makeFace = [&](const std::vector<std::int32_t>& verts) -> Surface
    {
        Surface f{};
        f.num = static_cast<std::int32_t>(ext.surfaces.size());
        f.surfaceFlags = srcSurf.surfaceFlags;
        f.faceFlags = srcSurf.faceFlags;
        f.geo = srcSurf.geo;
        f.light = srcSurf.light;
        f.tex = srcSurf.tex;
        f.extraLight = srcSurf.extraLight;
        f.material = srcSurf.material;
        f.uScale = srcSurf.uScale;
        f.vScale = srcSurf.vScale;
        f.vertices = verts;
        f.texVertices.resize(verts.size());
        f.normal = surfaceCalcNormalNewell(ext, f);
        surfaceCheckIfFloor(f);
        return f;
    };

    // Base face (reversed winding so its normal points into the new extruded sector, opposite to srcSurf)
    std::vector<std::int32_t> baseVerts(n);
    for ( std::size_t i = 0; i < n; ++i )
    {
        baseVerts[i] = static_cast<std::int32_t>(n - 1 - i);
    }
    const std::int32_t baseFaceIdx = static_cast<std::int32_t>(ext.surfaces.size());
    ext.surfaces.push_back(makeFace(baseVerts));

    // Cap face (same winding as srcSurf so its normal points inward back toward the base)
    std::vector<std::int32_t> capVerts(n);
    for ( std::size_t i = 0; i < n; ++i )
    {
        capVerts[i] = static_cast<std::int32_t>(n + i);
    }
    ext.surfaces.push_back(makeFace(capVerts));

    // Side quads
    for ( std::size_t i = 0; i < n; ++i )
    {
        const std::int32_t b0 = static_cast<std::int32_t>(i);
        const std::int32_t b1 = static_cast<std::int32_t>((i + 1) % n);
        const std::int32_t t1 = static_cast<std::int32_t>(n + ((i + 1) % n));
        const std::int32_t t0 = static_cast<std::int32_t>(n + i);
        ext.surfaces.push_back(makeFace({ b0, b1, t1, t0 }));
    }

    const std::int32_t newSectorIndex = static_cast<std::int32_t>(candidate.sectors.size() - 1);
    if ( !sectorIsConvex(candidate.sectors[static_cast<std::size_t>(newSectorIndex)]) )
    {
        return std::nullopt;
    }

    if ( !levelSysAdjoinSurfaces(candidate, surfaceRef, SurfaceRef{ newSectorIndex, baseFaceIdx }, true) )
    {
        return std::nullopt;
    }

    level = std::move(candidate);
    return newSectorIndex;
}

ThingScatterResult levelScatterThings(
    Level& level,
    const ThingScatterOptions& options)
{
    ThingScatterResult out{};
    if ( options.targetSurfaces.empty() || options.templates.empty() || options.count == 0
        || options.count > 2048 || !std::isfinite(options.minSpacing) || options.minSpacing < 0.0
        || !std::isfinite(options.maxSlopeDegrees) || options.maxSlopeDegrees < 0.0
        || options.maxSlopeDegrees > 180.0 || !std::isfinite(options.wallClearance)
        || options.wallClearance < 0.0 || !std::isfinite(options.heightOffset) )
    {
        out.error = "Invalid scatter options.";
        return out;
    }

    const double minNormalZ = std::cos(options.maxSlopeDegrees * std::numbers::pi / 180.0);

    struct TriCandidate
    {
        std::int32_t sector{};
        std::int32_t surface{};
        TVector a{}, b{}, c{};
        double area{};
        double cumulativeArea{};
    };
    std::vector<TriCandidate> tris{};
    double totalArea = 0.0;

    for ( const SurfaceRef ref : options.targetSurfaces )
    {
        if ( ref.sector < 0 || static_cast<std::size_t>(ref.sector) >= level.sectors.size() )
        {
            continue;
        }
        const Sector& sec = level.sectors[static_cast<std::size_t>(ref.sector)];
        if ( ref.surface < 0 || static_cast<std::size_t>(ref.surface) >= sec.surfaces.size() )
        {
            continue;
        }
        const Surface& surf = sec.surfaces[static_cast<std::size_t>(ref.surface)];
        if ( surf.vertices.size() < 3 )
        {
            continue;
        }
        if ( surf.normal.z < minNormalZ - 1e-6 )
        {
            ++out.rejectedSlope;
            continue;
        }
        const Vertex& v0 = sec.vertices[static_cast<std::size_t>(surf.vertices[0])];
        const TVector p0{ v0.x, v0.y, v0.z };
        for ( std::size_t k = 1; k + 1 < surf.vertices.size(); ++k )
        {
            const Vertex& v1 = sec.vertices[static_cast<std::size_t>(surf.vertices[k])];
            const Vertex& v2 = sec.vertices[static_cast<std::size_t>(surf.vertices[k + 1])];
            const TVector p1{ v1.x, v1.y, v1.z };
            const TVector p2{ v2.x, v2.y, v2.z };
            const double triArea = 0.5 * p1.Sub(p0).Cross(p2.Sub(p0)).Length();
            if ( triArea > 1e-8 )
            {
                totalArea += triArea;
                tris.push_back(TriCandidate{ ref.sector, ref.surface, p0, p1, p2, triArea, totalArea });
            }
        }
    }

    if ( tris.empty() || !(totalArea > 0.0) )
    {
        out.error = "No eligible target surfaces met the slope criteria.";
        return out;
    }

    Level candidate = level;
    SplitMix64 rng(options.seed);
    std::vector<TVector> placedPositions{};
    placedPositions.reserve(options.count);
    const std::size_t maxAttempts = std::max<std::size_t>(options.count * 32u, 256u);
    const double minSpacing2 = options.minSpacing * options.minSpacing;

    using Segment = std::pair<TVector, TVector>;
    std::map<std::pair<std::int32_t, std::int32_t>, std::vector<Segment>> boundaryByFace{};
    const auto floorBoundary = [&candidate, &boundaryByFace](const std::int32_t sectorIndex, const std::int32_t surfaceIndex)
        -> const std::vector<Segment>&
    {
        const auto key = std::make_pair(sectorIndex, surfaceIndex);
        if ( const auto found = boundaryByFace.find(key); found != boundaryByFace.end() )
        {
            return found->second;
        }
        const Sector& sec = candidate.sectors[static_cast<std::size_t>(sectorIndex)];
        const Surface& surf = sec.surfaces[static_cast<std::size_t>(surfaceIndex)];
        const auto planeOffset = [&sec](const Surface& face)
        {
            const Vertex& v = sec.vertices[static_cast<std::size_t>(face.vertices.front())];
            return face.normal.Dot(TVector{ v.x, v.y, v.z });
        };
        const double offset = planeOffset(surf);
        std::map<std::pair<std::int32_t, std::int32_t>, int> uses{};
        for ( const Surface& face : sec.surfaces )
        {
            if ( face.vertices.size() < 3 || face.normal.Dot(surf.normal) < 0.999 || std::abs(planeOffset(face) - offset) > 1e-4 )
            {
                continue;
            }
            for ( std::size_t k = 0; k < face.vertices.size(); ++k )
            {
                const std::int32_t a = face.vertices[k];
                const std::int32_t b = face.vertices[(k + 1) % face.vertices.size()];
                ++uses[std::minmax(a, b)];
            }
        }
        std::vector<Segment> segments{};
        for ( const auto& [edge, count] : uses )
        {
            if ( count != 1 )
            {
                continue;
            }
            const Vertex& va = sec.vertices[static_cast<std::size_t>(edge.first)];
            const Vertex& vb = sec.vertices[static_cast<std::size_t>(edge.second)];
            segments.emplace_back(TVector{ va.x, va.y, va.z }, TVector{ vb.x, vb.y, vb.z });
        }
        return boundaryByFace.emplace(key, std::move(segments)).first->second;
    };

    while ( placedPositions.size() < options.count && out.attempts < maxAttempts )
    {
        ++out.attempts;
        const double pickArea = rng.nextUnit() * totalArea;
        auto it = std::lower_bound(
            tris.begin(), tris.end(), pickArea,
            [](const TriCandidate& t, const double val) { return t.cumulativeArea < val; });
        if ( it == tris.end() )
        {
            it = tris.end() - 1;
        }

        // Uniform barycentric sample on triangle
        const double r1 = std::sqrt(rng.nextUnit());
        const double r2 = rng.nextUnit();
        const double w0 = 1.0 - r1;
        const double w1 = r1 * (1.0 - r2);
        const double w2 = r1 * r2;
        const TVector pos{
            it->a.x * w0 + it->b.x * w1 + it->c.x * w2,
            it->a.y * w0 + it->b.y * w1 + it->c.y * w2,
            it->a.z * w0 + it->b.z * w1 + it->c.z * w2 + options.heightOffset,
        };

        // Check wall clearance against the edge of the floor the face is part of: every edge of the
        // room's faces lying in the face's plane, except the edges two of them share. A floor cut
        // into many faces has seams, and a seam is not a wall; measuring to the picked face's own
        // edges would refuse almost every point on such a floor.
        const auto& walls = floorBoundary(it->sector, it->surface);
        const TVector onFloor{ pos.x, pos.y, pos.z - options.heightOffset };
        bool tooCloseToEdge = false;
        if ( options.wallClearance > 0.0 )
        {
            for ( const auto& [from, to] : walls )
            {
                if ( pointToSegmentDistance3d(onFloor, from, to) < options.wallClearance )
                {
                    tooCloseToEdge = true;
                    break;
                }
            }
        }
        if ( tooCloseToEdge )
        {
            ++out.rejectedClearance;
            continue;
        }

        // Check minimum spacing from already placed points
        bool tooClose = false;
        for ( const TVector& prev : placedPositions )
        {
            const TVector d = pos.Sub(prev);
            if ( d.Dot(d) < minSpacing2 )
            {
                tooClose = true;
                break;
            }
        }
        if ( tooClose )
        {
            ++out.rejectedSpacing;
            continue;
        }

        const std::size_t tplIdx = static_cast<std::size_t>(rng.nextU64() % options.templates.size());
        const double yaw = options.randomYaw ? rng.nextUnit() * 360.0 : 0.0;

        Thing& thing = candidate.newThing();
        thing.sector = it->sector;
        thing.templateName = options.templates[tplIdx];
        thing.name = options.templates[tplIdx];
        thing.x = pos.x;
        thing.y = pos.y;
        thing.z = pos.z;
        thing.yaw = yaw;
        thing.layer = options.layer;

        placedPositions.push_back(pos);
        out.placedThings.push_back(static_cast<std::int32_t>(candidate.things.size() - 1));
    }

    level = std::move(candidate);
    out.ok = true;
    return out;
}

} // namespace sed::level
