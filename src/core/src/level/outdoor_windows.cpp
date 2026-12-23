#include "sed/level/outdoor_windows.hpp"

#include "sed/geometry.hpp"
#include "sed/level/build.hpp"
#include "sed/level/geometry.hpp"
#include "sed/level/shared_openings.hpp"

#include <algorithm>
#include <cmath>
#include <set>
#include <utility>

namespace sed::level
{
namespace
{

// The containment tolerance sectorContainsPoint uses for its own plane tests.
constexpr double kInsideTolerance = 1.0e-4;
constexpr double kUprightNormalZ = 0.70710678118654752;
constexpr double kMinimumSectorSize = 1.0e-2;
constexpr double kMaximumCoordinate = 1.0e6;

bool isSector(const Level& level, const std::int32_t sector) noexcept
{
    return sector >= 0 && static_cast<std::size_t>(sector) < level.sectors.size();
}

bool isSurface(const Level& level, const SurfaceRef ref) noexcept
{
    return isSector(level, ref.sector) && ref.surface >= 0
        && static_cast<std::size_t>(ref.surface) < level.sectors[static_cast<std::size_t>(ref.sector)].surfaces.size();
}

/** True when a point is inside or on every face of a convex room. */
bool isInside(const Sector& room, const Vertex& point) noexcept
{
    for ( const Surface& face : room.surfaces )
    {
        if ( face.vertices.empty() || face.vertices.front() < 0
            || static_cast<std::size_t>(face.vertices.front()) >= room.vertices.size() )
        {
            return false;
        }
        const Vertex& on = room.vertices[static_cast<std::size_t>(face.vertices.front())];
        if ( face.normal.dot(TVector{ point.x - on.x, point.y - on.y, point.z - on.z }) < -kInsideTolerance )
        {
            return false;
        }
    }
    return !room.surfaces.empty();
}

bool faceIsInside(const Sector& room, const Sector& owner, const Surface& face) noexcept
{
    if ( face.vertices.size() < 3 )
    {
        return false;
    }
    return std::all_of(face.vertices.begin(), face.vertices.end(), [&](const std::int32_t vertex)
    {
        return vertex >= 0 && static_cast<std::size_t>(vertex) < owner.vertices.size()
            && isInside(room, owner.vertices[static_cast<std::size_t>(vertex)]);
    });
}

std::int32_t materialSlot(Level& level, const std::string& name)
{
    const auto found = std::find(level.materials.begin(), level.materials.end(), name);
    if ( found != level.materials.end() )
    {
        return static_cast<std::int32_t>(found - level.materials.begin());
    }
    level.materials.push_back(name);
    return static_cast<std::int32_t>(level.materials.size() - 1);
}

void setMaterial(Level& level, Surface& face, const std::string& name)
{
    face.material = name.empty() ? "dflt.mat" : name;
    face.nMat = materialSlot(level, face.material);
}

/** Keeps the wall's look, so unadjoining a window can give it back. */
void rememberWall(Surface& face)
{
    if ( face.adjoin || face.preAdjoinMemory )
    {
        return;
    }
    face.preAdjoinMemory = PreAdjoinSurfaceMemory{ face.material, face.nMat, face.surfaceFlags, face.faceFlags, face.geo,
        face.light, face.tex, face.extraLight, face.uScale, face.vScale, face.texVertices };
}

/** The outdoor face to share: one already shared, or else the lowest solid face that is not sky. */
std::optional<std::int32_t> chooseBack(const Level& level, const std::int32_t outdoors)
{
    const Sector& room = level.sectors[static_cast<std::size_t>(outdoors)];
    std::optional<std::int32_t> best{};
    double bestScore = 0.0;
    for ( std::size_t i = 0; i < room.surfaces.size(); ++i )
    {
        const Surface& face = room.surfaces[i];
        if ( surfaceIsClosedBack(face) && openingStandsAlone(level, SurfaceRef{ outdoors, static_cast<std::int32_t>(i) }) )
        {
            return static_cast<std::int32_t>(i);
        }
        if ( face.adjoin || face.geo == 0 )
        {
            continue;
        }
        // Up-facing ground first, then plain walls, and sky only when nothing else is left.
        const bool isSky = (face.surfaceFlags & (SF_SkyHorizon | SF_SkyCeiling)) != 0;
        const double score = (isSky ? 0.0 : 10.0) + face.normal.z + 2.0;
        if ( !best || score > bestScore )
        {
            best = static_cast<std::int32_t>(i);
            bestScore = score;
        }
    }
    return best;
}

} // namespace

OutdoorSectorResult levelAddOutdoorSector(Level& level, const OutdoorSectorOptions& options)
{
    OutdoorSectorResult out{};
    if ( level.kind != ProjectType::JKDF2 && level.kind != ProjectType::MOTS )
    {
        out.error = "Outdoor rooms are supported in JK and MotS levels.";
        return out;
    }
    const double lows[] = { options.minCorner.x, options.minCorner.y, options.minCorner.z };
    const double highs[] = { options.maxCorner.x, options.maxCorner.y, options.maxCorner.z };
    for ( std::size_t axis = 0; axis < 3; ++axis )
    {
        if ( !std::isfinite(lows[axis]) || !std::isfinite(highs[axis]) || highs[axis] - lows[axis] < kMinimumSectorSize
            || std::abs(lows[axis]) > kMaximumCoordinate || std::abs(highs[axis]) > kMaximumCoordinate )
        {
            out.error = "The outdoor room needs finite corners with the maximum above the minimum on every axis.";
            return out;
        }
    }

    Level candidate = level;
    const Sector cube = makeSectorPrimitiveShape(candidate.kind, SectorPrimitive::Cube);
    const std::int32_t index = levelCreateSectorFromShapeBox(candidate, cube, options.minCorner, options.maxCorner);
    if ( index < 0 || static_cast<std::size_t>(index) + 1 != candidate.sectors.size() )
    {
        out.error = "The outdoor room could not be created.";
        return out;
    }
    Sector& room = candidate.sectors[static_cast<std::size_t>(index)];
    for ( Surface& face : room.surfaces )
    {
        const bool ground = face.normal.z > kUprightNormalZ;
        const bool top = face.normal.z < -kUprightNormalZ;
        setMaterial(candidate, face, ground ? options.groundMaterial : top ? options.topMaterial : options.sideMaterial);
        if ( options.sky && !ground )
        {
            face.surfaceFlags |= top ? SF_SkyCeiling : SF_SkyHorizon;
        }
    }
    if ( options.ambient )
    {
        room.ambient = *options.ambient;
    }

    for ( std::size_t i = 0; i + 1 < candidate.sectors.size(); ++i )
    {
        const auto& vertices = candidate.sectors[i].vertices;
        const auto within = static_cast<std::size_t>(std::count_if(vertices.begin(), vertices.end(),
            [&room](const Vertex& vertex) { return isInside(room, vertex); }));
        if ( within == 0 )
        {
            continue;
        }
        (within == vertices.size() ? out.inside : out.crossing).push_back(static_cast<std::int32_t>(i));
    }
    level = std::move(candidate);
    out.sector = index;
    out.ok = true;
    return out;
}

OutdoorWindowResult levelOpenOutdoorWindows(
    Level& level,
    const std::int32_t outdoors,
    const std::span<const SurfaceRef> faces,
    const OutdoorWindowOptions& options)
{
    OutdoorWindowResult out{};
    const auto refuse = [&out](std::string message, const std::optional<SurfaceRef> face = std::nullopt)
    {
        out.error = std::move(message);
        out.refused = face;
        return out;
    };
    if ( level.kind != ProjectType::JKDF2 && level.kind != ProjectType::MOTS )
    {
        return refuse("Outdoor windows are supported in JK and MotS levels.");
    }
    if ( !isSector(level, outdoors) )
    {
        return refuse("The outdoor room does not exist.");
    }
    if ( faces.empty() )
    {
        return refuse("No faces were given.");
    }
    const Sector& room = level.sectors[static_cast<std::size_t>(outdoors)];
    if ( !sectorIsConvex(room) )
    {
        return refuse("The outdoor room is not convex.");
    }

    const auto chosen = options.backSurface ? options.backSurface : chooseBack(level, outdoors);
    if ( !chosen || !isSurface(level, SurfaceRef{ outdoors, *chosen }) )
    {
        return refuse("The outdoor room has no free face for the windows to share.");
    }
    const SurfaceRef back{ outdoors, *chosen };
    const Surface& backFace = room.surfaces[static_cast<std::size_t>(*chosen)];
    if ( backFace.adjoin && !surfaceIsClosedBack(backFace) )
    {
        return refuse("The outdoor face to share is already an open passage.", back);
    }

    std::set<std::pair<std::int32_t, std::int32_t>> seen;
    for ( const SurfaceRef ref : faces )
    {
        if ( !isSurface(level, ref) )
        {
            return refuse("A face does not exist.", ref);
        }
        if ( ref.sector == outdoors )
        {
            return refuse("A face of the outdoor room cannot be a window onto it.", ref);
        }
        if ( !seen.emplace(ref.sector, ref.surface).second )
        {
            return refuse("A face is listed twice.", ref);
        }
        const Sector& owner = level.sectors[static_cast<std::size_t>(ref.sector)];
        const Surface& face = owner.surfaces[static_cast<std::size_t>(ref.surface)];
        if ( face.adjoin )
        {
            return refuse("A face is already adjoined.", ref);
        }
        if ( !faceIsInside(room, owner, face) )
        {
            return refuse("A face lies outside the outdoor room.", ref);
        }
    }

    Level candidate = level;
    const std::int32_t glassSlot = options.glassMaterial.empty() ? -1 : materialSlot(candidate, options.glassMaterial);
    for ( const SurfaceRef ref : faces )
    {
        Surface& window = candidate.sectors[static_cast<std::size_t>(ref.sector)]
                              .surfaces[static_cast<std::size_t>(ref.surface)];
        rememberWall(window);
        window.surfaceFlags = SF_Collision;
        window.faceFlags = options.glassMaterial.empty() ? 0u : FF_Transluent;
        window.geo = options.glassMaterial.empty() ? 0 : 4;
        window.material = options.glassMaterial;
        window.nMat = glassSlot;
        window.adjoin = back;
        window.nAdj = -1;
        window.adjoinFlags = SAF_Visible | SAF_AllowSoundPass;
        if ( options.passShots )
        {
            window.adjoinFlags |= SAF_Move | SAF_NoPlayerMove;
        }
    }
    Surface& shared = candidate.sectors[static_cast<std::size_t>(back.sector)]
                          .surfaces[static_cast<std::size_t>(back.surface)];
    if ( !shared.adjoin )
    {
        shared.adjoin = faces.front();
        shared.nAdj = -1;
        shared.adjoinFlags = 0;
        shared.surfaceFlags |= SF_Collision;
    }
    level = std::move(candidate);
    out.back = back;
    out.opened = faces.size();
    out.ok = true;
    return out;
}

std::vector<SurfaceRef> levelOutdoorWindowCandidates(
    const Level& level,
    const std::int32_t outdoors,
    const std::span<const std::int32_t> sectors,
    const OutdoorWindowFacing facing)
{
    std::vector<SurfaceRef> out;
    if ( !isSector(level, outdoors) )
    {
        return out;
    }
    const Sector& room = level.sectors[static_cast<std::size_t>(outdoors)];
    std::set<std::int32_t> wanted(sectors.begin(), sectors.end());
    for ( const std::int32_t index : wanted )
    {
        if ( index == outdoors || !isSector(level, index) )
        {
            continue;
        }
        const Sector& owner = level.sectors[static_cast<std::size_t>(index)];
        for ( std::size_t i = 0; i < owner.surfaces.size(); ++i )
        {
            const Surface& face = owner.surfaces[i];
            const bool isTop = face.normal.z < -kUprightNormalZ;
            const bool isSide = std::abs(face.normal.z) <= kUprightNormalZ;
            if ( face.adjoin || !((isTop && facing.top) || (isSide && facing.sides)) || !faceIsInside(room, owner, face) )
            {
                continue;
            }
            out.push_back({ index, static_cast<std::int32_t>(i) });
        }
    }
    return out;
}

} // namespace sed::level
