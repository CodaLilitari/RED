#include "sed/level/shared_openings.hpp"

#include "sed/level/geometry.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <utility>

namespace sed::level
{
namespace
{

const Surface* findSurface(const Level& level, const SurfaceRef ref) noexcept
{
    if ( ref.sector < 0 || ref.surface < 0
        || static_cast<std::size_t>(ref.sector) >= level.sectors.size() )
    {
        return nullptr;
    }
    const auto& surfaces = level.sectors[static_cast<std::size_t>(ref.sector)].surfaces;
    if ( static_cast<std::size_t>(ref.surface) >= surfaces.size() )
    {
        return nullptr;
    }
    return &surfaces[static_cast<std::size_t>(ref.surface)];
}

/** Far beyond any gap a hand-built adjoin has. */
constexpr double kPlaneGap = 0.01;

/** One face as a flat outline: its corners, their mean and its own direction. */
class Outline
{
public:
    Outline(const Level& level, const SurfaceRef ref) noexcept
        : sector_(level.sectors[static_cast<std::size_t>(ref.sector)]),
          surface_(sector_.surfaces[static_cast<std::size_t>(ref.surface)]),
          normal_(surfaceCalcNormalNewell(sector_, surface_))
    {
        for ( std::size_t i = 0; i < surface_.vertices.size(); ++i )
        {
            const auto vertex = surface_.vertices[i];
            if ( vertex < 0 || static_cast<std::size_t>(vertex) >= sector_.vertices.size() )
            {
                return;
            }
            centre_ = centre_ + corner(i);
        }
        valid_ = surface_.vertices.size() >= 3 && normal_.lengthSqr() > 0.5;
        centre_ = centre_ * (1.0 / static_cast<double>(std::max<std::size_t>(surface_.vertices.size(), 1)));
    }

    /**
     * True when the two faces could be the two sides of one ordinary adjoin:
     * opposite directions, one plane, and the middle of either within the
     * other. A face counts as well while the other one is being cut in two.
     */
    bool liesBackToBackWith(const Outline& other) const noexcept
    {
        constexpr double kOppositeNormals = -0.99;
        if ( !valid_ || !other.valid_ )
        {
            return true;
        }
        return normal_.dot(other.normal_) <= kOppositeNormals
            && std::abs(normal_.dot(other.centre_ - centre_)) <= kPlaneGap
            && (contains(other.centre_) || other.contains(centre_));
    }

private:
    TVector corner(const std::size_t index) const noexcept
    {
        const Vertex& v = sector_.vertices[static_cast<std::size_t>(surface_.vertices[index % surface_.vertices.size()])];
        return { v.x, v.y, v.z };
    }

    bool contains(const TVector& point) const noexcept
    {
        for ( std::size_t i = 0; i < surface_.vertices.size(); ++i )
        {
            const TVector edge = corner(i + 1) - corner(i);
            if ( normal_.dot(edge.cross(point - corner(i))) < -kPlaneGap * edge.length() )
            {
                return false;
            }
        }
        return true;
    }

    const Sector& sector_;
    const Surface& surface_;
    TVector normal_{};
    TVector centre_{};
    bool valid_{ false };
};

/** True unless two existing faces clearly are not the two sides of one opening. */
bool lieBackToBack(const Level& level, const SurfaceRef a, const SurfaceRef b) noexcept
{
    return Outline(level, a).liesBackToBackWith(Outline(level, b));
}

bool comesBefore(const SurfaceRef a, const SurfaceRef b) noexcept
{
    return a.sector != b.sector ? a.sector < b.sector : a.surface < b.surface;
}

/** The closed back of a pair with one, from either side of it. */
std::optional<SurfaceRef> closedBackOfPair(const Level& level, const SurfaceRef surface) noexcept
{
    if ( levelOpeningLink(level, surface) != OpeningLink::Paired )
    {
        return std::nullopt;
    }
    const Surface& near = *findSurface(level, surface);
    const bool nearIsBack = surfaceIsClosedBack(near);
    if ( nearIsBack == surfaceIsClosedBack(*findSurface(level, *near.adjoin)) )
    {
        return std::nullopt;
    }
    return nearIsBack ? surface : *near.adjoin;
}

} // namespace

OpeningLink levelOpeningLink(const Level& level, const SurfaceRef surface) noexcept
{
    const Surface* const near = findSurface(level, surface);
    if ( !near )
    {
        return OpeningLink::Broken;
    }
    if ( !near->adjoin )
    {
        return OpeningLink::None;
    }
    const Surface* const far = findSurface(level, *near->adjoin);
    if ( !far || *near->adjoin == surface )
    {
        return OpeningLink::Broken;
    }
    if ( !far->adjoin || *far->adjoin == *near->adjoin || !findSurface(level, *far->adjoin) )
    {
        return OpeningLink::Unanswered;
    }
    return *far->adjoin == surface ? OpeningLink::Paired : OpeningLink::Shared;
}

bool surfaceIsClosedBack(const Surface& surface) noexcept
{
    return surface.adjoin.has_value() && (surface.adjoinFlags & (SAF_Visible | SAF_Move)) == 0;
}

bool surfaceIsOneWayOpening(const Level& level, const SurfaceRef surface) noexcept
{
    const OpeningLink link = levelOpeningLink(level, surface);
    if ( link == OpeningLink::Shared )
    {
        return true;
    }
    if ( link != OpeningLink::Paired )
    {
        return false;
    }
    const Surface& near = *findSurface(level, surface);
    return !surfaceIsClosedBack(near) && surfaceIsClosedBack(*findSurface(level, *near.adjoin));
}

bool openingStandsAlone(const Level& level, const SurfaceRef surface) noexcept
{
    if ( levelOpeningLink(level, surface) == OpeningLink::Shared )
    {
        return !lieBackToBack(level, surface, *findSurface(level, surface)->adjoin);
    }
    const auto back = closedBackOfPair(level, surface);
    if ( !back )
    {
        return false;
    }
    const SurfaceRef partner = *findSurface(level, *back)->adjoin;
    return !lieBackToBack(level, partner, *back) || levelFindOpeningOnto(level, *back, partner).has_value();
}

StandaloneOpenings::StandaloneOpenings(const Level& level)
{
    std::vector<SurfaceRef> borrowed;
    std::vector<SurfaceRef> pairs;
    for ( std::size_t sector = 0; sector < level.sectors.size(); ++sector )
    {
        const auto& surfaces = level.sectors[sector].surfaces;
        for ( std::size_t surface = 0; surface < surfaces.size(); ++surface )
        {
            const SurfaceRef ref{ static_cast<std::int32_t>(sector), static_cast<std::int32_t>(surface) };
            if ( levelOpeningLink(level, ref) == OpeningLink::Shared )
            {
                borrowed.push_back(*surfaces[surface].adjoin);
                if ( !lieBackToBack(level, ref, *surfaces[surface].adjoin) )
                {
                    openings_.push_back(ref);
                }
            }
            else if ( closedBackOfPair(level, ref) )
            {
                pairs.push_back(ref);
            }
        }
    }
    std::sort(borrowed.begin(), borrowed.end(), comesBefore);
    for ( const SurfaceRef ref : pairs )
    {
        const SurfaceRef back = *closedBackOfPair(level, ref);
        if ( !lieBackToBack(level, *findSurface(level, back)->adjoin, back)
            || std::binary_search(borrowed.begin(), borrowed.end(), back, comesBefore) )
        {
            openings_.push_back(ref);
        }
    }
    std::sort(openings_.begin(), openings_.end(), comesBefore);
}

bool StandaloneOpenings::contains(const SurfaceRef surface) const noexcept
{
    return std::binary_search(openings_.begin(), openings_.end(), surface, comesBefore);
}

std::optional<SurfaceRef> levelFindOpeningOnto(
    const Level& level, const SurfaceRef back, const SurfaceRef except) noexcept
{
    for ( std::size_t sector = 0; sector < level.sectors.size(); ++sector )
    {
        const auto sectorIndex = static_cast<std::int32_t>(sector);
        if ( sectorIndex == except.sector && except.surface < 0 )
        {
            continue;
        }
        const auto& surfaces = level.sectors[sector].surfaces;
        for ( std::size_t surface = 0; surface < surfaces.size(); ++surface )
        {
            const SurfaceRef ref{ sectorIndex, static_cast<std::int32_t>(surface) };
            if ( surfaces[surface].adjoin && *surfaces[surface].adjoin == back && ref != except && ref != back )
            {
                return ref;
            }
        }
    }
    return std::nullopt;
}

std::vector<SurfaceRef> levelOpeningsOnto(const Level& level, const SurfaceRef back)
{
    std::vector<SurfaceRef> out;
    for ( std::size_t sector = 0; sector < level.sectors.size(); ++sector )
    {
        const auto& surfaces = level.sectors[sector].surfaces;
        for ( std::size_t surface = 0; surface < surfaces.size(); ++surface )
        {
            const SurfaceRef ref{ static_cast<std::int32_t>(sector), static_cast<std::int32_t>(surface) };
            if ( surfaces[surface].adjoin && *surfaces[surface].adjoin == back && ref != back )
            {
                out.push_back(ref);
            }
        }
    }
    return out;
}

bool levelReleaseClosedBack(Level& level, const SurfaceRef back, const SurfaceRef except) noexcept
{
    const Surface* const found = findSurface(level, back);
    if ( !found || !surfaceIsClosedBack(*found) )
    {
        return false;
    }
    Surface& surface = level.sectors[static_cast<std::size_t>(back.sector)]
                           .surfaces[static_cast<std::size_t>(back.surface)];
    surface.adjoin = levelFindOpeningOnto(level, back, except);
    surface.nAdj = -1;
    if ( surface.adjoin )
    {
        return true;
    }
    if ( surface.geo == 0 )
    {
        surfaceClearAdjoinParams(surface);
        surfaceCheckIfFloor(surface);
        return true;
    }
    // A wall without an adjoin stops nothing unless it says so.
    surface.surfaceFlags |= SF_Collision;
    return true;
}

bool sectorIsLookedInto(const Level& level, const std::int32_t sector) noexcept
{
    if ( sector < 0 || static_cast<std::size_t>(sector) >= level.sectors.size() )
    {
        return false;
    }
    const auto& surfaces = level.sectors[static_cast<std::size_t>(sector)].surfaces;
    for ( std::size_t surface = 0; surface < surfaces.size(); ++surface )
    {
        if ( surfaceIsClosedBack(surfaces[surface])
            && openingStandsAlone(level, SurfaceRef{ sector, static_cast<std::int32_t>(surface) }) )
        {
            return true;
        }
    }
    return false;
}

bool openingIsOneWayForPlayers(const Level& level, const SurfaceRef surface) noexcept
{
    const Surface* const near = findSurface(level, surface);
    return near && (near->adjoinFlags & (SAF_Move | SAF_NoPlayerMove)) == SAF_Move && openingStandsAlone(level, surface);
}

bool openingIsInsideFarRoom(const Level& level, const SurfaceRef surface) noexcept
{
    const Surface* const near = findSurface(level, surface);
    if ( !near || !near->adjoin || !findSurface(level, *near->adjoin) )
    {
        return false;
    }
    const Sector& owner = level.sectors[static_cast<std::size_t>(surface.sector)];
    const Sector& room = level.sectors[static_cast<std::size_t>(near->adjoin->sector)];
    for ( const Surface& wall : room.surfaces )
    {
        if ( wall.vertices.empty() || wall.vertices.front() < 0
            || static_cast<std::size_t>(wall.vertices.front()) >= room.vertices.size() )
        {
            return false;
        }
        if ( wall.geo == 0 && surfaceIsClosedBack(wall) )
        {
            continue;
        }
        const Vertex& on = room.vertices[static_cast<std::size_t>(wall.vertices.front())];
        for ( const std::int32_t corner : near->vertices )
        {
            if ( corner < 0 || static_cast<std::size_t>(corner) >= owner.vertices.size() )
            {
                return false;
            }
            const Vertex& v = owner.vertices[static_cast<std::size_t>(corner)];
            if ( wall.normal.dot(TVector{ v.x - on.x, v.y - on.y, v.z - on.z }) < -kPlaneGap )
            {
                return false;
            }
        }
    }
    return true;
}

std::vector<SharedOpening> levelSharedOpenings(const Level& level)
{
    std::vector<std::pair<SurfaceRef, SurfaceRef>> uses;
    for ( std::size_t sector = 0; sector < level.sectors.size(); ++sector )
    {
        const auto& surfaces = level.sectors[sector].surfaces;
        for ( std::size_t surface = 0; surface < surfaces.size(); ++surface )
        {
            const SurfaceRef ref{ static_cast<std::int32_t>(sector), static_cast<std::int32_t>(surface) };
            if ( levelOpeningLink(level, ref) == OpeningLink::Shared )
            {
                uses.emplace_back(*surfaces[surface].adjoin, ref);
            }
        }
    }
    std::stable_sort(uses.begin(), uses.end(),
        [](const auto& a, const auto& b) { return comesBefore(a.first, b.first); });

    std::vector<SharedOpening> out;
    for ( const auto& [back, opening] : uses )
    {
        if ( out.empty() || out.back().back != back )
        {
            out.push_back({ back, *findSurface(level, back)->adjoin, {} });
        }
        out.back().borrowers.push_back(opening);
    }
    return out;
}

} // namespace sed::level
