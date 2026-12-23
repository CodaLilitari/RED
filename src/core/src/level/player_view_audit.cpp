#include "sed/level/player_view_audit.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <map>
#include <numbers>
#include <optional>
#include <set>
#include <tuple>
#include <unordered_map>
#include <utility>

#include "player_view_scene.hpp"
#include "sed/level/geometry.hpp"

namespace sed::level
{
namespace
{

using namespace player_view;

/** Steps to choose from, finest first. A level too large for one gets the next. */
constexpr std::array<double, 5> kSteps{ 0.075, 0.11, 0.16, 0.24, 0.48 };
constexpr double kFinestStep = 0.02;
constexpr double kHighestClimb = 8.0;
constexpr std::size_t kMaxLiftSpots = 100'000;
constexpr double kEyesWanted = 12'000.0;
/** A running jump still has nearly all its height after this distance. */
constexpr double kLeap = 1.0;
/** A swimmer's body centre lies this far below the surface. */
constexpr double kAfloat = 0.02;
constexpr std::int32_t kLevelGeometry = 0x8;
constexpr std::int32_t kIgnoreGouraudDistance = 0x4000000;

struct Place
{
    std::int32_t i{};
    std::int32_t j{};
    /** Floor height, and the body centre's height above it. */
    double z{};
    double rest{ kCentre };
    /** Room around the body's centre, and the room the floor belongs to. */
    std::int32_t room{ -1 };
    std::int32_t under{ -1 };
    bool afloat{ false };
};

/** The eight directions a body moves in from one grid cell to the next. */
constexpr std::array<std::pair<int, int>, 8> kWays{ {
    { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 }, { 1, 1 }, { 1, -1 }, { -1, 1 }, { -1, -1 },
} };
/** The place a player walks to in each direction without a jump, or -1. */
using Walks = std::array<std::int32_t, kWays.size()>;

/** Spreads out from the starts to every place a player can get to. */
class Reach
{
public:
    Reach(const Scene& scene, const PlayerViewOptions& options, const double step, PlayerViewReach& report)
        : scene_(scene), report_(report), step_(step),
          climb_(std::clamp(options.climb, kStepOver, kHighestClimb)), most_(options.maxPlaces)
    {
        report_.step = step_;
        readLifts();
    }

    /** Puts a player at a Thing's position and lets them drop to the floor. */
    bool start(const TVector& at, std::int32_t room)
    {
        if ( !scene_.validRoom(room) )
        {
            room = containing(at, -1);
        }
        if ( !scene_.validRoom(room) )
        {
            return false;
        }
        Bounds box{};
        box.add(at);
        scene_.gather(room, box.grown(2.0 * step_), nearby_);
        const auto i = static_cast<std::int32_t>(std::floor(at.x / step_));
        const auto j = static_cast<std::int32_t>(std::floor(at.y / step_));
        constexpr std::array<std::pair<int, int>, 4> kCorners{ { { 0, 0 }, { 1, 0 }, { 0, 1 }, { 1, 1 } } };
        bool found = false;
        for ( const auto& [di, dj] : kCorners )
        {
            const TVector node{ (i + di) * step_, (j + dj) * step_, at.z };
            if ( !scene_.passes(nearby_, at, node) )
            {
                continue;
            }
            const auto end = scene_.roomAfter(room, at, node);
            const auto landing = end < 0 ? std::nullopt : scene_.drop(end, node);
            found = (landing && stand(i + di, j + dj, *landing) >= 0) || found;
        }
        return found;
    }

    void spread()
    {
        for ( ; next_ < places_.size(); ++next_ )
        {
            if ( places_.size() >= most_ )
            {
                report_.stoppedEarly = true;
                return;
            }
            const Place here = places_[next_];
            board(here);
            leave(here);
        }
    }

    [[nodiscard]] TVector centre(const Place& place) const
    {
        return { place.i * step_, place.j * step_, place.z + place.rest };
    }
    /** Whether the player's real body, not just the thin trial one, has room here. */
    [[nodiscard]] bool roomy(const Place& place)
    {
        const TVector at = centre(place);
        look(place.room, at, at, kPlayerRadius, beside_);
        return scene_.fits(beside_, at, kPlayerRadius - 0.005);
    }
    [[nodiscard]] const std::vector<Place>& places() const noexcept { return places_; }
    [[nodiscard]] const std::vector<Walks>& walks() const noexcept { return walks_; }
    [[nodiscard]] double step() const noexcept { return step_; }

    /** Whether a player standing somewhere can take a pickup at this point. */
    [[nodiscard]] bool takes(const Pickup& pickup) const
    {
        const int around = std::max(1, static_cast<int>(std::ceil(kArm / step_)));
        const auto i = static_cast<std::int32_t>(std::lround(pickup.at.x / step_));
        const auto j = static_cast<std::int32_t>(std::lround(pickup.at.y / step_));
        for ( std::int32_t di = -around; di <= around; ++di )
        {
            for ( std::int32_t dj = -around; dj <= around; ++dj )
            {
                const auto cell = cells_.find(key(i + di, j + dj));
                if ( cell == cells_.end() )
                {
                    continue;
                }
                for ( const auto& [z, index] : cell->second )
                {
                    if ( index >= 0 && pickup.at.z > z - kArm && pickup.at.z < z + climb_ + kArm
                        && scene_.neighbours(places_[static_cast<std::size_t>(index)].room, pickup.room) )
                    {
                        return true;
                    }
                }
            }
        }
        return false;
    }

private:
    /** How far from a body's centre line a pickup may lie. */
    static constexpr double kArm = 0.2;

    struct Spot
    {
        std::int32_t i{};
        std::int32_t j{};
        double z{};
    };
    struct Stop
    {
        TMatrix43 pose{};
        std::vector<Spot> spots{};
        bool taken{ false };
    };
    struct Ride
    {
        std::int32_t thing{ -1 };
        std::vector<Stop> stops{};
        bool ridden{ false };
    };
    struct RideCell
    {
        double z{};
        std::size_t ride{};
        std::size_t stop{};
    };
    struct Rider
    {
        TVector at{};
        std::int32_t room{ -1 };
    };

    static std::uint64_t key(const std::int32_t i, const std::int32_t j) noexcept
    {
        return static_cast<std::uint64_t>(static_cast<std::uint32_t>(i)) << 32u | static_cast<std::uint32_t>(j);
    }

    std::int32_t containing(const TVector& at, const std::int32_t preferred)
    {
        if ( index_.empty() )
        {
            index_.rebuild(scene_.level());
        }
        return index_.findContainingSector(scene_.level(), at.x, at.y, at.z, preferred);
    }

    /** The place on a floor, new or known, or -1 where a body does not fit. */
    std::int32_t stand(const std::int32_t i, const std::int32_t j, const Landing& landing)
    {
        if ( landing.slope < kSlideSlope || !scene_.validRoom(landing.room) )
        {
            return -1;
        }
        auto& cell = cells_[key(i, j)];
        for ( const auto& [z, index] : cell )
        {
            if ( std::abs(z - landing.z) < 0.02 )
            {
                return index;
            }
        }
        Place place{ i, j, landing.z, std::max(kCentre, (kBody + 0.005) / landing.slope), -1, landing.room,
            landing.afloat };
        const TVector at = centre(place);
        // A shallow pool or a sunken floor can end below the body's centre.
        place.room = scene_.roomAfter(landing.room, { at.x, at.y, landing.z }, at);
        bool fits = place.room >= 0;
        if ( fits )
        {
            look(place.room, at, at, 0.0, beside_);
            fits = scene_.fits(beside_, at);
        }
        cell.emplace_back(landing.z, fits ? static_cast<std::int32_t>(places_.size()) : -1);
        if ( !fits )
        {
            return -1;
        }
        places_.push_back(place);
        walks_.push_back({ -1, -1, -1, -1, -1, -1, -1, -1 });
        return static_cast<std::int32_t>(places_.size()) - 1;
    }

    /** Heights the body tries to cross at: walking, jumping, and up through water. */
    void chooseHeights(const Place& here)
    {
        constexpr double kGap = 0.125;
        const double top = climb_ - kStepOver;
        const auto jumps = static_cast<int>(std::ceil(top / kGap - 1.0e-9));
        heights_.assign(1, 0.0);
        for ( int k = 1; k <= jumps; ++k )
        {
            heights_.push_back(top * k / jumps);
        }
        if ( !here.afloat && scene_.underwater(here.room) )
        {
            constexpr double kStroke = 0.25;
            constexpr int kMaxStrokes = 48;
            const double water = scene_.depth(here.room, centre(here)).distance - kAfloat;
            const double stroke = std::max(kStroke, water / kMaxStrokes);
            for ( double height = heights_.back() + stroke; height < water; height += stroke )
            {
                heights_.push_back(height);
            }
        }
    }

    /** Gathers what a body moving between two points can touch. */
    void look(const std::int32_t room, const TVector& from, const TVector& to, const double around, Nearby& nearby)
    {
        Bounds box{};
        box.add(from);
        box.add(to);
        scene_.gather(room, box.grown(around + kBody + 0.02), nearby);
    }

    /** Whether a floor lies over a grid cell between two heights. */
    [[nodiscard]] bool floorBetween(const TVector& at, const double low, const double high) const
    {
        return std::any_of(nearby_.walls.begin(), nearby_.walls.end(),
            [&](const Triangle* wall)
            {
                return scene_.face(*wall).normal.z >= kSlideSlope && std::max({ wall->a.z, wall->b.z, wall->c.z }) > low
                    && std::min({ wall->a.z, wall->b.z, wall->c.z }) < high
                    && std::min({ wall->a.x, wall->b.x, wall->c.x }) <= at.x
                    && std::max({ wall->a.x, wall->b.x, wall->c.x }) >= at.x
                    && std::min({ wall->a.y, wall->b.y, wall->c.y }) <= at.y
                    && std::max({ wall->a.y, wall->b.y, wall->c.y }) >= at.y;
            });
    }

    /** Swims on along the surface, and up to it or down from it. */
    void swim(const Place& here)
    {
        const TVector from = centre(here);
        if ( here.afloat )
        {
            if ( const auto bottom = scene_.drop(here.room, from) )
            {
                (void)stand(here.i, here.j, *bottom);
            }
            return;
        }
        const Depth water = scene_.depth(here.room, from);
        const TVector top = along(from, { 0.0, 0.0, 1.0 }, water.distance - kAfloat);
        look(here.room, from, top, 0.0, nearby_);
        if ( water.surface && scene_.passes(nearby_, from, top) )
        {
            (void)stand(here.i, here.j, { top.z - kCentre, 1.0, here.room, true });
        }
    }

    /** What a body finds under it, or the water that holds it. */
    std::optional<Landing> settle(const Place& here, const double height, const std::int32_t room, const TVector& at)
    {
        if ( here.afloat && height == 0.0 && scene_.underwater(room) )
        {
            const Depth water = scene_.depth(room, at);
            if ( water.surface )
            {
                return Landing{ at.z + water.distance - kAfloat - kCentre, 1.0, room, true };
            }
        }
        return scene_.drop(room, at);
    }

    /** Tries every direction from one place, at every height. */
    void leave(const Place& here)
    {
        const TVector from = centre(here);
        if ( scene_.underwater(here.room) )
        {
            swim(here);
        }
        chooseHeights(here);
        look(here.room, from, along(from, { 0.0, 0.0, 1.0 }, heights_.back()), step_, nearby_);
        // Level ground already found one cell away, by direction.
        std::array<double, kWays.size()> ground{};
        ground.fill(kFar);
        for ( const double height : heights_ )
        {
            const TVector raised = along(from, { 0.0, 0.0, 1.0 }, height);
            const std::int32_t above = height > 0.0 ? scene_.roomAfter(here.room, from, raised) : here.room;
            if ( above < 0 || (height > 0.0 && !scene_.passes(nearby_, from, raised)) )
            {
                break;
            }
            for ( std::size_t way = 0; way < kWays.size(); ++way )
            {
                fly(here, height, raised, above, way, ground[way]);
            }
        }
    }

    /** Moves off one place at one height, and on over a gap or beside a ledge. */
    void fly(const Place& here, const double height, const TVector& raised, const std::int32_t above,
        const std::size_t way, double& ground)
    {
        constexpr double kWalkRise = 0.11;
        const auto [di, dj] = kWays[way];
        const int most = height > 0.0 ? std::max(2, static_cast<int>(kLeap / (step_ * std::hypot(di, dj)))) : 1;
        const auto self = next_;
        TVector at = raised;
        std::int32_t room = above;
        for ( int cell = 1; cell <= most; ++cell )
        {
            const auto i = here.i + cell * di;
            const auto j = here.j + cell * dj;
            const TVector across{ i * step_, j * step_, raised.z };
            if ( cell == 1 && ground < kFar && !floorBetween(across, ground + 0.02, across.z) )
            {
                return;
            }
            if ( cell > 1 )
            {
                look(room, at, across, 0.0, ahead_);
            }
            if ( !scene_.passes(cell > 1 ? ahead_ : nearby_, at, across) )
            {
                return;
            }
            room = scene_.roomAfter(room, at, across);
            if ( room < 0 )
            {
                return;
            }
            at = across;
            const auto landing = settle(here, height, room, across);
            if ( !landing || (landing->z > here.z + 0.02 && landing->slope < kStandSlope) )
            {
                continue;
            }
            const auto there = stand(i, j, *landing);
            if ( there < 0 || landing->z < here.z - kWalkRise )
            {
                continue;
            }
            if ( cell == 1 )
            {
                ground = landing->z;
                if ( walks_[self][way] < 0 && !here.afloat && landing->z <= here.z + kWalkRise )
                {
                    const TVector from = centre(here);
                    const TVector to = centre(places_[static_cast<std::size_t>(there)]);
                    if ( (height == 0.0 && to.z == from.z) || scene_.passes(nearby_, from, to) )
                    {
                        walks_[self][way] = there;
                    }
                }
            }
            return;
        }
    }

    /** Finds the tops of every path-moving platform at each of its stops. */
    void readLifts()
    {
        std::size_t total = 0;
        for ( const Prop& prop : scene_.props() )
        {
            if ( !prop.solid || prop.stops.size() < 2u )
            {
                continue;
            }
            Ride ride{};
            ride.thing = prop.thing;
            for ( const TMatrix43& pose : prop.stops )
            {
                Stop stop{ pose, {}, false };
                for ( const ShapeFace& face : prop.shape->solid )
                {
                    if ( pose.TransformVector(face.normal).z >= kStandSlope )
                    {
                        findSpots(face, stop, total);
                    }
                }
                for ( const Spot& spot : stop.spots )
                {
                    rideCells_[key(spot.i, spot.j)].push_back({ spot.z, rides_.size(), ride.stops.size() });
                }
                ride.stops.push_back(std::move(stop));
            }
            rides_.push_back(std::move(ride));
        }
    }

    void findSpots(const ShapeFace& face, Stop& stop, std::size_t& total)
    {
        Bounds box{};
        std::vector<TVector> corners;
        for ( const TVector& corner : face.corners )
        {
            corners.push_back(stop.pose.TransformPoint(corner));
            box.add(corners.back());
        }
        const double cells = (box.hi.x - box.lo.x + step_) * (box.hi.y - box.lo.y + step_) / (step_ * step_);
        if ( !(cells < static_cast<double>(kMaxLiftSpots - total)) )
        {
            report_.stoppedEarly = true;
            return;
        }
        for ( auto i = static_cast<std::int32_t>(std::ceil(box.lo.x / step_)); i * step_ <= box.hi.x; ++i )
        {
            for ( auto j = static_cast<std::int32_t>(std::ceil(box.lo.y / step_)); j * step_ <= box.hi.y; ++j )
            {
                const TVector over{ i * step_, j * step_, box.hi.z + 1.0 };
                for ( std::size_t k = 1; k + 1 < corners.size(); ++k )
                {
                    const double fall =
                        lineTriangle(over, { 0.0, 0.0, -1.0 }, { corners[0], corners[k], corners[k + 1], 0 });
                    if ( fall >= 0.0 )
                    {
                        stop.spots.push_back({ i, j, over.z - fall });
                        ++total;
                        break;
                    }
                }
            }
        }
    }

    /** Steps onto any lift beside a place. */
    void board(const Place& here)
    {
        if ( rideCells_.empty() )
        {
            return;
        }
        for ( std::int32_t di = -1; di <= 1; ++di )
        {
            for ( std::int32_t dj = -1; dj <= 1; ++dj )
            {
                const auto cell = rideCells_.find(key(here.i + di, here.j + dj));
                if ( cell == rideCells_.end() )
                {
                    continue;
                }
                for ( const RideCell& top : cell->second )
                {
                    if ( rides_[top.ride].stops[top.stop].taken || std::abs(top.z - here.z) > climb_ )
                    {
                        continue;
                    }
                    const TVector from = centre(here);
                    const TVector raised = along(from, { 0.0, 0.0, 1.0 }, std::max(0.0, top.z - here.z));
                    const TVector to{ (here.i + di) * step_, (here.j + dj) * step_, top.z + kCentre };
                    look(here.room, from, raised, step_, ahead_);
                    const auto above = scene_.roomAfter(here.room, from, raised);
                    const auto room = above < 0 ? above : scene_.roomAfter(above, raised, to);
                    if ( room >= 0 && scene_.passes(ahead_, from, raised) && scene_.passes(ahead_, raised, to) )
                    {
                        carry(top, { here.i + di, here.j + dj, top.z }, room);
                    }
                }
            }
        }
    }

    /** Every part of a platform a player can walk to from where they step on. */
    std::vector<Rider> walkOver(const RideCell& top, const Spot& first, const std::int32_t room)
    {
        const auto over = [this](const Spot& spot)
        { return TVector{ spot.i * step_, spot.j * step_, spot.z + kCentre }; };
        std::vector<Rider> riders;
        std::set<std::tuple<std::int32_t, std::int32_t, double>> tried;
        std::vector<std::pair<Spot, std::int32_t>> open{ { first, containing(over(first), room) } };
        while ( !open.empty() )
        {
            const auto [spot, in] = open.back();
            open.pop_back();
            if ( !tried.insert({ spot.i, spot.j, spot.z }).second || stand(spot.i, spot.j, { spot.z, 1.0, in }) < 0 )
            {
                continue;
            }
            const TVector from = over(spot);
            riders.push_back({ from, in });
            for ( const auto& [di, dj] : kWays )
            {
                const auto cell = rideCells_.find(key(spot.i + di, spot.j + dj));
                if ( cell == rideCells_.end() )
                {
                    continue;
                }
                for ( const RideCell& beside : cell->second )
                {
                    const Spot next{ spot.i + di, spot.j + dj, beside.z };
                    if ( beside.ride != top.ride || beside.stop != top.stop || std::abs(next.z - spot.z) > climb_ )
                    {
                        continue;
                    }
                    const TVector to = over(next);
                    look(in, from, to, 0.0, ahead_);
                    const auto end = scene_.roomAfter(in, from, to);
                    if ( end >= 0 && scene_.passes(ahead_, from, to) )
                    {
                        open.push_back({ next, end });
                    }
                }
            }
        }
        return riders;
    }

    /** Finds the grid cells of a platform that its riders stand on or beside. */
    void stepOnto(const Stop& stop, const std::vector<Rider>& riders)
    {
        std::unordered_map<std::uint64_t, std::vector<const Rider*>> byCell;
        for ( const Rider& rider : riders )
        {
            const auto i = static_cast<std::int32_t>(std::floor(rider.at.x / step_));
            const auto j = static_cast<std::int32_t>(std::floor(rider.at.y / step_));
            for ( const auto& [di, dj] : { kWays[0], kWays[2], kWays[4] } )
            {
                byCell[key(i + di, j + dj)].push_back(&rider);
            }
            byCell[key(i, j)].push_back(&rider);
        }
        for ( const Spot& top : stop.spots )
        {
            const auto cell = byCell.find(key(top.i, top.j));
            if ( cell == byCell.end() )
            {
                continue;
            }
            const TVector at{ top.i * step_, top.j * step_, top.z + kCentre };
            const auto beside = std::find_if(cell->second.begin(), cell->second.end(),
                [&](const Rider* rider) { return std::abs(rider->at.z - at.z) < climb_; });
            if ( beside != cell->second.end() )
            {
                (void)stand(top.i, top.j, { top.z, 1.0, containing(at, (*beside)->room) });
            }
        }
    }

    /** Rides a platform both ways from one of its stops, as far as no wall is in the way. */
    void carry(const RideCell& top, const Spot& spot, const std::int32_t room)
    {
        Ride& ride = rides_[top.ride];
        const auto first = top.stop;
        ride.stops[first].taken = true;
        const auto riders = walkOver(top, spot, room);
        for ( const int direction : { 1, -1 } )
        {
            auto aboard = riders;
            auto stop = first;
            while ( !aboard.empty() && (direction > 0 ? stop + 1u < ride.stops.size() : stop > 0u) )
            {
                const TMatrix43 back = ride.stops[stop].pose.InvertOrtho();
                stop = direction > 0 ? stop + 1u : stop - 1u;
                Stop& next = ride.stops[stop];
                std::vector<Rider> arrived;
                for ( const Rider& rider : aboard )
                {
                    const TVector at = next.pose.TransformPoint(back.TransformPoint(rider.at));
                    look(rider.room, rider.at, at, 0.0, ahead_);
                    const auto end = scene_.roomAfter(rider.room, rider.at, at);
                    if ( end >= 0 && scene_.passes(ahead_, rider.at, at) )
                    {
                        arrived.push_back({ at, end });
                    }
                }
                stepOnto(next, arrived);
                if ( !arrived.empty() )
                {
                    next.taken = true;
                    if ( !ride.ridden )
                    {
                        ride.ridden = true;
                        report_.liftsRidden.push_back(ride.thing);
                    }
                }
                aboard = std::move(arrived);
            }
        }
    }

    const Scene& scene_;
    PlayerViewReach& report_;
    double step_;
    double climb_;
    std::size_t most_;
    std::vector<Place> places_{};
    std::vector<Walks> walks_{};
    std::size_t next_{};
    /** Floors tried per grid cell: height, and the place or -1. */
    std::unordered_map<std::uint64_t, std::vector<std::pair<double, std::int32_t>>> cells_{};
    std::vector<Ride> rides_{};
    std::unordered_map<std::uint64_t, std::vector<RideCell>> rideCells_{};
    std::vector<double> heights_{};
    /** Around the place being left, a cell further on, and a place being tried. */
    Nearby nearby_{};
    Nearby ahead_{};
    Nearby beside_{};
    SectorContainmentIndex index_{};
};

struct Eye
{
    TVector at{};
    std::int32_t room{ -1 };
};

constexpr double kGolden = 0.6180339887498949;

/** Fraction number `k` of an evenly spread sequence. */
double evenly(const std::size_t k, const double ratio) noexcept
{
    const double value = 0.5 + static_cast<double>(k) * ratio;
    return value - std::floor(value);
}

/** Where players look from: standing, at the top of a jump, and afloat. */
std::vector<Eye> chooseEyes(const Scene& scene, Reach& reach, const PlayerViewOptions& options,
    std::vector<PlayerViewInside>& inside)
{
    const auto block = static_cast<std::int32_t>(
        std::max(1.0, std::ceil(std::sqrt(static_cast<double>(reach.places().size()) / kEyesWanted))));
    const auto coarse = [block](const std::int32_t cell)
    { return static_cast<std::int32_t>(std::floor(static_cast<double>(cell) / block)); };
    std::set<std::tuple<std::int32_t, std::int32_t, std::int32_t, std::int32_t>> taken;
    std::vector<Eye> eyes;
    const auto add = [&](const TVector& at, const std::int32_t room)
    {
        if ( scene.validRoom(room) )
        {
            eyes.push_back({ at, room });
        }
    };
    for ( const Place& place : reach.places() )
    {
        const std::tuple own{ coarse(place.i), coarse(place.j), static_cast<std::int32_t>(std::floor(place.z / 0.3)),
            place.room };
        if ( taken.contains(own) || !reach.roomy(place) )
        {
            continue;
        }
        taken.insert(own);
        const TVector from = reach.centre(place);
        const double up = place.afloat ? kAfloat + 0.03 : std::max(0.0, options.eyeHeight - place.rest);
        const Lifted standing = scene.lift(place.room, from, up);
        add(standing.at, standing.room);
        if ( scene.validRoom(standing.room) && !scene.underwater(standing.room) )
        {
            const Lifted jumping = scene.lift(standing.room, standing.at, options.jumpRise);
            if ( jumping.at.z > standing.at.z + 0.08 )
            {
                add(jumping.at, jumping.room);
            }
        }
    }

    std::vector<TVector> directions;
    for ( int x = -1; x <= 1; ++x )
    {
        for ( int y = -1; y <= 1; ++y )
        {
            for ( int z = -1; z <= 1; ++z )
            {
                if ( x != 0 || y != 0 || z != 0 )
                {
                    const TVector way{ static_cast<double>(x), static_cast<double>(y), static_cast<double>(z) };
                    directions.push_back(along({}, way, 1.0 / std::sqrt(dot(way, way))));
                }
            }
        }
    }
    constexpr double kLargestModel = 8.0;
    const std::size_t enclosed = directions.size() * 2u / 5u;
    std::map<std::int32_t, PlayerViewInside> hollow;
    std::map<std::int32_t, std::size_t> backs;
    std::vector<Eye> outside;
    for ( const Eye& eye : eyes )
    {
        backs.clear();
        std::size_t total = 0;
        std::size_t clear = 0;
        bool dipped = false;
        for ( const TVector& direction : directions )
        {
            const auto [prop, distance] = scene.backOnLine(eye.room, eye.at, direction, kLargestModel);
            if ( prop >= 0 )
            {
                const bool solid = scene.props()[static_cast<std::size_t>(prop)].solid;
                ++backs[prop];
                ++total;
                clear += (solid || distance > 2.0 * kPlayerRadius) ? 1u : 0u;
                dipped = dipped || (!solid && distance < kPlayerRadius);
            }
        }
        // A head that dips into trim the player can walk through is neither
        // inside a model nor a view anyone would complain about.
        if ( total <= enclosed )
        {
            if ( !dipped )
            {
                outside.push_back(eye);
            }
            continue;
        }
        const auto most = std::max_element(backs.begin(), backs.end(),
            [](const auto& left, const auto& right) { return left.second < right.second; });
        const Prop& prop = scene.props()[static_cast<std::size_t>(most->first)];
        if ( clear <= enclosed || prop.moves )
        {
            continue;
        }
        PlayerViewInside& row = hollow[prop.thing];
        if ( row.eyes++ == 0u )
        {
            row.thing = prop.thing;
            row.model = prop.shape->name;
            row.eye = eye.at;
        }
    }
    for ( auto& [thing, row] : hollow )
    {
        inside.push_back(std::move(row));
    }
    std::stable_sort(inside.begin(), inside.end(),
        [](const auto& left, const auto& right) { return left.eyes > right.eyes; });
    return outside;
}

/** A placed face's corners, and points spread over it. */
class Patch
{
public:
    Patch(const ShapeFace& face, const TMatrix43& pose)
    {
        for ( const TVector& corner : face.corners )
        {
            corners_.push_back(pose.TransformPoint(corner));
        }
        normal = pose.TransformVector(face.normal);
        TVector sum{};
        for ( std::size_t i = 1; i + 1 < corners_.size(); ++i )
        {
            const TVector turned = cross(less(corners_[i], corners_[0]), less(corners_[i + 1], corners_[0]));
            const double part = std::sqrt(dot(turned, turned)) / 2.0;
            area += part;
            shares_.push_back(area);
            for ( const TVector& corner : { corners_[0], corners_[i], corners_[i + 1] } )
            {
                sum = along(sum, corner, part / 3.0);
            }
        }
        middle = area > 0.0 ? along({}, sum, 1.0 / area) : corners_.front();
        for ( const TVector& corner : corners_ )
        {
            const TVector out = less(corner, middle);
            radius = std::max(radius, std::sqrt(dot(out, out)));
        }
    }

    /** Point number `k`, kept a little inside the edges. */
    [[nodiscard]] TVector point(const std::size_t k) const
    {
        const double pick = evenly(k, kGolden) * area;
        const auto found = std::lower_bound(shares_.begin(), shares_.end(), pick);
        const auto part = std::min(static_cast<std::size_t>(found - shares_.begin()), shares_.size() - 1);
        double u = evenly(k, 0.7548776662466927);
        double v = evenly(k, 0.5698402909980532);
        if ( u + v > 1.0 )
        {
            u = 1.0 - u;
            v = 1.0 - v;
        }
        const TVector& a = corners_[0];
        TVector at = along(a, less(corners_[part + 1], a), u);
        at = along(at, less(corners_[part + 2], a), v);
        return along(at, less(middle, at), 0.05);
    }

    /** How much of the view it fills from a point, up to half of it. */
    [[nodiscard]] double solidAngle(const TVector& eye) const
    {
        double sum = 0.0;
        const TVector a = less(corners_[0], eye);
        const double al = std::sqrt(dot(a, a));
        for ( std::size_t i = 1; i + 1 < corners_.size(); ++i )
        {
            const TVector b = less(corners_[i], eye);
            const TVector c = less(corners_[i + 1], eye);
            const double bl = std::sqrt(dot(b, b));
            const double cl = std::sqrt(dot(c, c));
            sum += 2.0 * std::atan2(std::abs(dot(a, cross(b, c))),
                al * bl * cl + dot(a, b) * cl + dot(a, c) * bl + dot(b, c) * al);
        }
        return std::min(sum, 2.0 * std::numbers::pi);
    }

    TVector normal{};
    TVector middle{};
    double area{};
    /** From the middle to the farthest corner. */
    double radius{};

private:
    std::vector<TVector> corners_{};
    std::vector<double> shares_{};
};

/** Width of a round patch that fills the same part of the view. */
double degreesWide(const double solid) noexcept
{
    return 2.0 * std::acos(1.0 - solid / (2.0 * std::numbers::pi)) * 180.0 / std::numbers::pi;
}

/** Eyes by position, to find those near enough to a face to notice it. */
class EyeMap
{
public:
    explicit EyeMap(const std::vector<Eye>& eyes) : eyes_(eyes)
    {
        for ( std::size_t e = 0; e < eyes.size(); ++e )
        {
            cells_[{ cell(eyes[e].at.x), cell(eyes[e].at.y) }].push_back(static_cast<std::int32_t>(e));
        }
    }

    /** Visits each eye whose map square lies within `reach` of a point. */
    template <class Visit>
    void visitNear(const TVector& at, const double reach, Visit&& visit) const
    {
        const auto last = cells_.upper_bound({ cell(at.x + reach), cell(at.y + reach) });
        for ( auto found = cells_.lower_bound({ cell(at.x - reach), cell(at.y - reach) }); found != last; ++found )
        {
            if ( found->first.second < cell(at.y - reach) || found->first.second > cell(at.y + reach) )
            {
                continue;
            }
            for ( const auto e : found->second )
            {
                visit(e, eyes_[static_cast<std::size_t>(e)]);
            }
        }
    }

private:
    static std::int32_t cell(const double value) noexcept
    {
        constexpr double kSquare = 4.0;
        return static_cast<std::int32_t>(std::floor(std::clamp(value, -kFar, kFar) / kSquare));
    }

    const std::vector<Eye>& eyes_;
    std::map<std::pair<std::int32_t, std::int32_t>, std::vector<std::int32_t>> cells_{};
};

/** Keeps the nearest candidates and an even spread of the rest. */
void thinOut(
    std::vector<std::pair<double, std::int32_t>>& candidates, const std::size_t closest, const std::size_t others)
{
    if ( candidates.size() <= closest + others )
    {
        return;
    }
    const auto split = candidates.begin() + static_cast<std::ptrdiff_t>(closest);
    std::nth_element(candidates.begin(), split, candidates.end());
    // Each half comes back in an order of the library's own, and the order
    // decides which point of the face an eye looks at.
    std::sort(candidates.begin(), split);
    std::sort(split, candidates.end(), [](const auto& left, const auto& right) { return left.second < right.second; });
    const std::size_t rest = candidates.size() - closest;
    for ( std::size_t k = 0; k < others; ++k )
    {
        candidates[closest + k] = candidates[closest + k * rest / others];
    }
    candidates.resize(closest + others);
}

void findGaps(const Scene& scene, const std::vector<Eye>& eyes, const PlayerViewOptions& options,
    PlayerViewReport& report)
{
    constexpr std::size_t kNear = 32;
    constexpr std::size_t kFarViews = 64;
    /** Lines drawn to a face. With fewer eyes than that, each looks at several points of it. */
    constexpr std::size_t kLines = kNear + kFarViews;
    const double half = options.gapDegrees * std::numbers::pi / 360.0;
    const double smallest = 2.0 * std::numbers::pi * (1.0 - std::cos(half));
    const EyeMap map(eyes);
    std::map<std::string, PlayerViewGapModel> models;
    std::map<std::string, std::set<std::pair<std::int32_t, std::int32_t>>> modelFaces;
    std::vector<std::pair<double, std::int32_t>> candidates;
    for ( std::size_t p = 0; p < scene.props().size(); ++p )
    {
        const Prop& prop = scene.props()[p];
        if ( !prop.drawn )
        {
            continue;
        }
        // Doors and lifts do not block the search, so it can stand inside one.
        const Bounds own = prop.moves ? prop.bounds.grown(kPlayerRadius) : Bounds{};
        for ( const ShapeFace& face : prop.shape->drawn )
        {
            if ( face.twoSided || face.sealed )
            {
                continue;
            }
            const Patch patch(face, prop.pose);
            candidates.clear();
            const double beside = 2.0 * patch.radius;
            map.visitNear(patch.middle, std::max(std::sqrt(patch.area / smallest), beside),
                [&](const std::int32_t e, const Eye& eye)
                {
                    const TVector way = less(patch.middle, eye.at);
                    const double behind = dot(way, patch.normal);
                    const double sqr = dot(way, way);
                    if ( behind <= 0.005 || own.holds(eye.at) )
                    {
                        return;
                    }
                    // The distance to the middle tells how wide a face looks, but not from right beside it.
                    if ( sqr < beside * beside ? patch.solidAngle(eye.at) > smallest
                                               : patch.area * behind > smallest * sqr * std::sqrt(sqr) )
                    {
                        candidates.emplace_back(sqr, e);
                    }
                });
            if ( candidates.empty() )
            {
                continue;
            }
            thinOut(candidates, kNear, kFarViews);

            PlayerViewGap gap{};
            double widest = 0.0;
            for ( std::size_t k = 0; k < kLines; ++k )
            {
                const Eye& eye = eyes[static_cast<std::size_t>(candidates[k % candidates.size()].second)];
                const TVector target = patch.point(k);
                const TVector way = less(target, eye.at);
                const double distance = std::sqrt(dot(way, way));
                if ( distance < 0.01 || dot(way, patch.normal) <= 0.0 )
                {
                    continue;
                }
                ++gap.viewsTried;
                const TVector direction = along({}, way, 1.0 / distance);
                if ( !scene.seesPast(eye.room, eye.at, direction, distance + options.gapDepth,
                         static_cast<std::int32_t>(p), distance) )
                {
                    continue;
                }
                ++gap.views;
                const double solid = patch.solidAngle(eye.at);
                if ( solid > widest )
                {
                    widest = solid;
                    gap.eye = eye.at;
                    gap.target = target;
                    gap.distance = distance;
                }
            }
            // A single line may only have slipped between two faces that nearly meet.
            if ( gap.views < 2 || widest < smallest )
            {
                continue;
            }
            gap.thing = prop.thing;
            gap.model = prop.shape->name;
            gap.mesh = face.mesh;
            gap.face = face.polygon;
            gap.material = face.material;
            gap.degrees = degreesWide(widest);
            PlayerViewGapModel& model = models[gap.model];
            model.model = gap.model;
            model.degrees = std::max(model.degrees, gap.degrees);
            if ( model.things.empty() || model.things.back() != prop.thing )
            {
                model.things.push_back(prop.thing);
            }
            modelFaces[gap.model].insert({ gap.mesh, gap.face });
            report.gaps.push_back(std::move(gap));
        }
    }
    std::stable_sort(report.gaps.begin(), report.gaps.end(),
        [](const PlayerViewGap& left, const PlayerViewGap& right) { return left.degrees > right.degrees; });
    for ( auto& [name, model] : models )
    {
        model.faces = modelFaces[name].size();
        report.gapModels.push_back(std::move(model));
    }
    std::stable_sort(report.gapModels.begin(), report.gapModels.end(),
        [](const PlayerViewGapModel& left, const PlayerViewGapModel& right) { return left.degrees > right.degrees; });
}

/** A wall, rather than a floor or a sheet of water. */
bool upright(const Face& face) noexcept
{
    return std::abs(face.normal.z) < 0.7;
}

void findWalkThrough(const Scene& scene, const Reach& reach, const PlayerViewOptions& options,
    PlayerViewReport& report)
{
    constexpr double kShoulder = 0.05;
    /** The player gets at least this far beyond the face. Less is a thin trim they clip into. */
    constexpr double kBeyond = 0.2;
    std::map<std::int32_t, PlayerViewWalkThrough> things;
    std::map<std::pair<std::int32_t, std::int32_t>, PlayerViewWalkThrough> surfaces;
    const auto count = [](PlayerViewWalkThrough& row, const Face& face, const TVector& from, const TVector& to)
    {
        if ( row.crossings++ == 0u )
        {
            row.material = std::string(face.material);
            row.from = from;
            row.to = to;
        }
    };
    const auto& places = reach.places();
    const auto& walks = reach.walks();
    std::vector<const Face*> hidden;
    for ( std::size_t p = 0; p < places.size(); ++p )
    {
        for ( std::size_t way = 0; way < kWays.size(); ++way )
        {
            const auto next = walks[p][way];
            if ( next < 0 )
            {
                continue;
            }
            const Place& here = places[p];
            const Place& there = places[static_cast<std::size_t>(next)];
            const TVector from = reach.centre(here);
            const TVector to = reach.centre(there);
            scene.openingsBetween(here.room, from, to,
                [&](const Face& face)
                {
                    // A floor of water is no wall, and neither is its edge.
                    if ( face.opaque && upright(face)
                        && scene.underwater(face.surface.sector) == scene.underwater(face.beyond) )
                    {
                        PlayerViewWalkThrough& row = surfaces[{ face.surface.sector, face.surface.surface }];
                        row.surface = face.surface;
                        count(row, face, from, to);
                    }
                });

            // The model has to cover the whole body: eyes, waist and shoulders.
            const TVector side = along({}, { from.y - to.y, to.x - from.x, 0.0 },
                kShoulder / std::hypot(to.x - from.x, to.y - from.y));
            const auto crossed = [&](const double height, const double sideways, auto&& visit)
            {
                const TVector start{ from.x + side.x * sideways, from.y + side.y * sideways, here.z + height };
                const TVector end{ to.x + side.x * sideways, to.y + side.y * sideways, there.z + height };
                scene.drawnBetween(here.room, start, end, visit);
            };
            hidden.clear();
            crossed(options.eyeHeight, 0.0,
                [&](const Face& face)
                {
                    const bool known = std::any_of(hidden.begin(), hidden.end(),
                        [&](const Face* other) { return other->prop == face.prop; });
                    if ( !known && upright(face) && !scene.props()[static_cast<std::size_t>(face.prop)].moves )
                    {
                        hidden.push_back(&face);
                    }
                });
            const std::array<std::pair<double, double>, 3> rest{ {
                { kCentre, 0.0 }, { options.eyeHeight, 1.0 }, { options.eyeHeight, -1.0 },
            } };
            for ( const auto& [height, sideways] : rest )
            {
                if ( hidden.empty() )
                {
                    break;
                }
                std::set<std::int32_t> also;
                crossed(height, sideways, [&](const Face& face) { also.insert(face.prop); });
                std::erase_if(hidden, [&](const Face* face) { return !also.contains(face->prop); });
            }
            if ( hidden.empty() )
            {
                continue;
            }
            auto last = next;
            for ( double gone = 0.0; last >= 0 && gone < kBeyond; gone += reach.step() )
            {
                last = walks[static_cast<std::size_t>(last)][way];
            }
            if ( last < 0 )
            {
                continue;
            }
            for ( const Face* face : hidden )
            {
                const Prop& prop = scene.props()[static_cast<std::size_t>(face->prop)];
                PlayerViewWalkThrough& row = things[prop.thing];
                if ( row.crossings == 0u )
                {
                    row.thing = prop.thing;
                    row.model = prop.shape->name;
                    row.mesh = face->mesh;
                    row.face = face->polygon;
                }
                count(row, *face, from, to);
            }
        }
    }
    for ( auto& [id, row] : things )
    {
        report.walkThrough.push_back(std::move(row));
    }
    for ( auto& [id, row] : surfaces )
    {
        report.walkThrough.push_back(std::move(row));
    }
    std::stable_sort(report.walkThrough.begin(), report.walkThrough.end(),
        [](const auto& left, const auto& right) { return left.crossings > right.crossings; });
}

/** Whether one of the three difficulties has both Things. */
bool together(const std::int32_t one, const std::int32_t two) noexcept
{
    const std::int32_t either = one | two;
    return (either & TF_NOEASY) == 0 || (either & TF_NOMEDIUM) == 0 || (either & TF_NOHARD) == 0;
}

void findPickups(const Scene& scene, const Reach& reach, const PlayerViewOptions& options, PlayerViewReport& report)
{
    // Sorted by x, so each pickup only meets the few that share its strip.
    auto pickups = scene.pickups();
    std::stable_sort(pickups.begin(), pickups.end(),
        [](const Pickup& left, const Pickup& right) { return left.at.x < right.at.x; });
    for ( std::size_t a = 0; a < pickups.size(); ++a )
    {
        for ( std::size_t b = a + 1; b < pickups.size(); ++b )
        {
            const TVector way = less(pickups[b].at, pickups[a].at);
            if ( way.x >= options.pickupSpacing )
            {
                break;
            }
            const double distance = std::sqrt(dot(way, way));
            if ( distance < options.pickupSpacing && together(pickups[a].flags, pickups[b].flags) )
            {
                const auto [first, second] = std::minmax(pickups[a].thing, pickups[b].thing);
                report.overlappingPickups.push_back({ first, second, distance });
            }
        }
    }
    std::sort(report.overlappingPickups.begin(), report.overlappingPickups.end(),
        [](const auto& left, const auto& right)
        { return std::pair{ left.first, left.second } < std::pair{ right.first, right.second }; });
    for ( const Pickup& pickup : scene.pickups() )
    {
        if ( !reach.takes(pickup) )
        {
            report.reach.pickupsNotReached.push_back(pickup.thing);
        }
    }
}

void findFlatLight(const Scene& scene, const std::vector<Eye>& eyes, PlayerViewReport& report)
{
    constexpr float kNoticeable = 0.1f;
    const double beyond = report.gouraudDistance;
    std::vector<std::pair<double, std::int32_t>> candidates;
    for ( const Prop& prop : scene.props() )
    {
        const auto& ambient = scene.level().sectors[static_cast<std::size_t>(prop.room)].ambient;
        if ( !prop.drawn || (prop.flags & (kLevelGeometry | kIgnoreGouraudDistance)) != 0
            || prop.shape->light < std::max({ ambient.r, ambient.g, ambient.b }) + kNoticeable )
        {
            continue;
        }
        candidates.clear();
        for ( std::size_t e = 0; e < eyes.size(); ++e )
        {
            const TVector way = less(prop.at, eyes[e].at);
            const double sqr = dot(way, way);
            if ( sqr >= beyond * beyond )
            {
                candidates.emplace_back(sqr, static_cast<std::int32_t>(e));
            }
        }
        thinOut(candidates, 32, 32);
        std::size_t views = 0;
        PlayerViewFlatLight row{ prop.thing, prop.shape->name, kFar, {} };
        for ( std::size_t k = 0; k < candidates.size() * 2u && !prop.shape->drawn.empty(); ++k )
        {
            const Eye& eye = eyes[static_cast<std::size_t>(candidates[k % candidates.size()].second)];
            const auto pick = static_cast<std::size_t>(
                evenly(k, kGolden) * static_cast<double>(prop.shape->drawn.size()));
            const Patch patch(prop.shape->drawn[std::min(pick, prop.shape->drawn.size() - 1u)], prop.pose);
            const TVector way = less(patch.middle, eye.at);
            const double distance = std::sqrt(dot(way, way));
            if ( distance < 0.1 || dot(way, patch.normal) >= 0.0 )
            {
                continue;
            }
            const TVector direction = along({}, way, 1.0 / distance);
            if ( !scene.seesPast(eye.room, eye.at, direction, distance - 0.005) )
            {
                continue;
            }
            ++views;
            const TVector apart = less(prop.at, eye.at);
            const double away = std::sqrt(dot(apart, apart));
            if ( away < row.distance )
            {
                row.distance = away;
                row.eye = eye.at;
            }
        }
        if ( views >= 2 )
        {
            report.flatLit.push_back(std::move(row));
        }
    }
}

void findMotsLight(const Scene& scene, PlayerViewReport& report)
{
    if ( scene.level().kind != ProjectType::MOTS )
    {
        return;
    }
    for ( const Prop& prop : scene.props() )
    {
        if ( !prop.drawn || (prop.flags & kLevelGeometry) == 0 )
        {
            continue;
        }
        report.motsLight.noDepthTest.push_back(prop.thing);
        if ( prop.shape->light > 0.0f )
        {
            report.motsLight.doubleLit.push_back(prop.thing);
        }
        if ( scene.level().things[static_cast<std::size_t>(prop.thing)].archLightingIndex >= 0 )
        {
            report.motsLight.archRecords.push_back(prop.thing);
        }
    }
}

} // namespace

PlayerViewReport auditPlayerView(const Level& level, const PlayerViewOptions& options)
{
    PlayerViewReport report{};
    report.gouraudDistance = level.header.gouraudDistance;
    const Scene scene(level, options, report.skipped);
    const auto& floors = scene.floors();
    const auto roomsWithFloor = static_cast<std::size_t>(std::count(floors.begin(), floors.end(), true));

    auto from = scene.starts();
    from.insert(from.end(), options.alsoFrom.begin(), options.alsoFrom.end());
    std::optional<Reach> reach;
    const auto walk = [&](const double step)
    {
        report.reach = {};
        report.reach.roomsWithFloor = roomsWithFloor;
        reach.emplace(scene, options, step, report.reach);
        for ( const auto index : from )
        {
            if ( index < 0 || static_cast<std::size_t>(index) >= level.things.size() )
            {
                continue;
            }
            const Thing& thing = level.things[static_cast<std::size_t>(index)];
            const TVector at{ thing.x, thing.y, thing.z };
            if ( !usable(at) || !reach->start(at, thing.sector) )
            {
                report.reach.startsWithoutFloor.push_back(index);
            }
        }
        reach->spread();
        return !report.reach.stoppedEarly;
    };
    const bool finished = walk(options.step > 0.0 ? std::clamp(options.step, kFinestStep, 1.0) : kSteps.back());
    if ( finished && options.step <= 0.0 )
    {
        // The coarse walk tells how many places a finer one needs at least.
        const double area = static_cast<double>(reach->places().size()) * kSteps.back() * kSteps.back();
        for ( const double step : kSteps )
        {
            const bool worthwhile = area < static_cast<double>(options.maxPlaces) * step * step;
            const bool done = report.reach.step == step && !report.reach.stoppedEarly;
            if ( worthwhile && (done || walk(step)) )
            {
                break;
            }
        }
    }
    report.reach.places = reach->places().size();
    std::set<std::int32_t> rooms;
    for ( const Place& place : reach->places() )
    {
        for ( const auto room : { place.room, place.under } )
        {
            if ( floors[static_cast<std::size_t>(room)] )
            {
                rooms.insert(room);
            }
        }
    }
    report.reach.roomsReached = rooms.size();

    const auto eyes = chooseEyes(scene, *reach, options, report.inside);
    report.reach.eyes = eyes.size();
    findGaps(scene, eyes, options, report);
    findWalkThrough(scene, *reach, options, report);
    findPickups(scene, *reach, options, report);
    findFlatLight(scene, eyes, report);
    findMotsLight(scene, report);
    return report;
}

} // namespace sed::level
