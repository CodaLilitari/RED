#pragma once

// The rooms and placed models of a level as triangles, for auditPlayerView().

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include "sed/geometry.hpp"
#include "sed/level.hpp"
#include "sed/level/player_view_audit.hpp"

namespace sed::level::player_view
{

/** Farther than any level reaches, and safe to turn into a grid cell. */
inline constexpr double kFar = 1.0e6;
/** Two hits closer together than this are one. */
inline constexpr double kTouch = 1.0e-6;

// The player's real body has radius 0.065. A thinner trial body can follow a
// grid line through any doorway the real one fits through.
inline constexpr double kPlayerRadius = 0.065;
inline constexpr double kBody = 0.045;
/**
 * Body centre above the floor while it moves. The trial body then spans the
 * height a player steps over (0.055) up to the head of a crouched one (0.145).
 */
inline constexpr double kCentre = 0.10;
inline constexpr double kStepOver = kCentre - kBody;
/** The game lets a player stand on a model face from this normal z upward. */
inline constexpr double kStandSlope = 0.6;
/** Steeper faces than this do not even slow a falling player down. */
inline constexpr double kSlideSlope = 0.2;

// TVector's own operations are calls into another file. These run per ray.
[[nodiscard]] inline double dot(const TVector& a, const TVector& b) noexcept
{
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

[[nodiscard]] inline TVector cross(const TVector& a, const TVector& b) noexcept
{
    return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x };
}

[[nodiscard]] inline TVector less(const TVector& a, const TVector& b) noexcept
{
    return { a.x - b.x, a.y - b.y, a.z - b.z };
}

/** The point `distance` along `way` from `from`. */
[[nodiscard]] inline TVector along(const TVector& from, const TVector& way, const double distance) noexcept
{
    return { from.x + way.x * distance, from.y + way.y * distance, from.z + way.z * distance };
}

/** Neither damaged nor absurdly far away. */
[[nodiscard]] inline bool usable(const TVector& v) noexcept
{
    return std::abs(v.x) <= kFar && std::abs(v.y) <= kFar && std::abs(v.z) <= kFar;
}

struct Bounds
{
    TVector lo{ kFar, kFar, kFar };
    TVector hi{ -kFar, -kFar, -kFar };

    void add(const TVector& point) noexcept
    {
        lo = { std::min(lo.x, point.x), std::min(lo.y, point.y), std::min(lo.z, point.z) };
        hi = { std::max(hi.x, point.x), std::max(hi.y, point.y), std::max(hi.z, point.z) };
    }

    [[nodiscard]] Bounds grown(const double by) const noexcept
    {
        return { { lo.x - by, lo.y - by, lo.z - by }, { hi.x + by, hi.y + by, hi.z + by } };
    }

    [[nodiscard]] bool holds(const TVector& point) const noexcept
    {
        return point.x >= lo.x && point.x <= hi.x && point.y >= lo.y && point.y <= hi.y && point.z >= lo.z
            && point.z <= hi.z;
    }

    [[nodiscard]] bool meets(const Bounds& other) const noexcept
    {
        return lo.x <= other.hi.x && hi.x >= other.lo.x && lo.y <= other.hi.y && hi.y >= other.lo.y
            && lo.z <= other.hi.z && hi.z >= other.lo.z;
    }
};

struct Triangle
{
    TVector a{};
    TVector b{};
    TVector c{};
    std::int32_t face{ -1 };
};

struct Hit
{
    double distance{ kFar };
    std::int32_t triangle{ -1 };

    explicit operator bool() const noexcept { return triangle >= 0; }
};

/** How far along `way`, in multiples of it, a line meets the triangle; negative for a miss. */
[[nodiscard]] double lineTriangle(const TVector& from, const TVector& way, const Triangle& triangle) noexcept;
[[nodiscard]] double segmentPointSqr(const TVector& from, const TVector& to, const TVector& point) noexcept;
[[nodiscard]] double segmentTriangleSqr(const TVector& from, const TVector& to, const Triangle& triangle) noexcept;

/** Finds triangles near a line or a box. Holds any number of separate sets. */
class TriangleTree
{
public:
    /** Adds one set and returns the root to search it by, or -1 for an empty set. */
    std::int32_t add(std::vector<Triangle> triangles);

    [[nodiscard]] const Triangle& triangle(const std::int32_t index) const
    {
        return triangles_[static_cast<std::size_t>(index)];
    }

    /** First triangle `accept` takes between the two distances along a unit direction. */
    template <class Accept>
    [[nodiscard]] Hit nearest(const std::int32_t root, const TVector& from, const TVector& direction,
        const double minimum, const double maximum, Accept&& accept) const
    {
        Hit best{ maximum, -1 };
        if ( root < 0 )
        {
            return best;
        }
        const TVector inverse{ reciprocal(direction.x), reciprocal(direction.y), reciprocal(direction.z) };
        std::array<std::int32_t, kStack> stack{};
        std::size_t waiting = 0;
        stack[waiting++] = root;
        while ( waiting > 0 )
        {
            const Node& node = nodes_[static_cast<std::size_t>(stack[--waiting])];
            if ( !node.onLine(from, inverse, best.distance) )
            {
                continue;
            }
            if ( node.count == 0 )
            {
                const bool forward = axis(direction, node.axis) >= 0.0;
                stack[waiting++] = forward ? node.right : node.left;
                stack[waiting++] = forward ? node.left : node.right;
                continue;
            }
            for ( std::int32_t i = node.first; i < node.first + node.count; ++i )
            {
                const Triangle& candidate = triangles_[static_cast<std::size_t>(i)];
                const double distance = lineTriangle(from, direction, candidate);
                if ( distance >= minimum && distance < best.distance && accept(candidate) )
                {
                    best = { distance, i };
                }
            }
        }
        return best;
    }

    /** Whether `accept(triangle, distance)` takes any triangle between the two distances. */
    template <class Accept>
    [[nodiscard]] bool any(const std::int32_t root, const TVector& from, const TVector& direction,
        const double minimum, const double maximum, Accept&& accept) const
    {
        if ( root < 0 )
        {
            return false;
        }
        const TVector inverse{ reciprocal(direction.x), reciprocal(direction.y), reciprocal(direction.z) };
        std::array<std::int32_t, kStack> stack{};
        std::size_t waiting = 0;
        stack[waiting++] = root;
        while ( waiting > 0 )
        {
            const Node& node = nodes_[static_cast<std::size_t>(stack[--waiting])];
            if ( !node.onLine(from, inverse, maximum) )
            {
                continue;
            }
            if ( node.count == 0 )
            {
                stack[waiting++] = node.right;
                stack[waiting++] = node.left;
                continue;
            }
            for ( std::int32_t i = node.first; i < node.first + node.count; ++i )
            {
                const Triangle& candidate = triangles_[static_cast<std::size_t>(i)];
                const double distance = lineTriangle(from, direction, candidate);
                if ( distance >= minimum && distance <= maximum && accept(candidate, distance) )
                {
                    return true;
                }
            }
        }
        return false;
    }

    /** Calls `visit` for every triangle whose own box meets `box`. */
    template <class Visit>
    void overlapping(const std::int32_t root, const Bounds& box, Visit&& visit) const
    {
        if ( root < 0 )
        {
            return;
        }
        std::array<std::int32_t, kStack> stack{};
        std::size_t waiting = 0;
        stack[waiting++] = root;
        while ( waiting > 0 )
        {
            const Node& node = nodes_[static_cast<std::size_t>(stack[--waiting])];
            if ( !node.box.meets(box) )
            {
                continue;
            }
            if ( node.count == 0 )
            {
                stack[waiting++] = node.right;
                stack[waiting++] = node.left;
                continue;
            }
            for ( std::int32_t i = node.first; i < node.first + node.count; ++i )
            {
                const Triangle& candidate = triangles_[static_cast<std::size_t>(i)];
                Bounds own{};
                own.add(candidate.a);
                own.add(candidate.b);
                own.add(candidate.c);
                if ( own.meets(box) )
                {
                    visit(candidate);
                }
            }
        }
    }

private:
    // Sets split at the median, so the depth stays below 32 for any 32-bit count.
    static constexpr std::size_t kStack = 72;

    struct Node
    {
        Bounds box{};
        std::int32_t left{ -1 };
        std::int32_t right{ -1 };
        std::int32_t first{};
        std::int32_t count{};
        int axis{};

        [[nodiscard]] bool onLine(const TVector& from, const TVector& inverse, const double maximum) const noexcept
        {
            double enter = 0.0;
            double leave = maximum;
            for ( int side = 0; side < 3; ++side )
            {
                const double one = (TriangleTree::axis(box.lo, side) - TriangleTree::axis(from, side))
                    * TriangleTree::axis(inverse, side);
                const double two = (TriangleTree::axis(box.hi, side) - TriangleTree::axis(from, side))
                    * TriangleTree::axis(inverse, side);
                enter = std::max(enter, std::min(one, two));
                leave = std::min(leave, std::max(one, two));
            }
            return enter <= leave;
        }
    };

    [[nodiscard]] static double axis(const TVector& vector, const int side) noexcept
    {
        return side == 0 ? vector.x : side == 1 ? vector.y : vector.z;
    }

    [[nodiscard]] static double reciprocal(const double value) noexcept
    {
        constexpr double huge = 1.0e18;
        return std::abs(value) > 1.0 / huge ? 1.0 / value : std::copysign(huge, value);
    }

    std::int32_t split(std::int32_t first, std::int32_t count);

    std::vector<Node> nodes_{};
    std::vector<Triangle> triangles_{};
};

/** One polygon of a room or of a placed model. */
struct Face
{
    /** Points to the side the game draws and collides with. */
    TVector normal{};
    /** Room surface. */
    SurfaceRef surface{};
    /** Model face: its prop, and its mesh and face ordinals in the 3DO. */
    std::int32_t prop{ -1 };
    std::int32_t mesh{ -1 };
    std::int32_t polygon{ -1 };
    /** Sector on the other side of an opening between rooms. */
    std::int32_t beyond{ -1 };
    bool letsBodyPass{ false };
    bool letsSightPass{ false };
    /** Drawn, and neither translucent nor colour-keyed. */
    bool opaque{ false };
    bool twoSided{ false };
    std::string_view material{};
};

struct ShapeFace
{
    std::vector<TVector> corners{};
    TVector normal{};
    std::int32_t mesh{ -1 };
    std::int32_t polygon{ -1 };
    std::string material{};
    bool twoSided{ false };
    /** Part of a closed shell: from outside, its front always hides its back. */
    bool sealed{ false };
};

/** One 3DO: the opaque faces the game draws, and the faces it collides with. */
struct Shape
{
    std::string name{};
    std::vector<ShapeFace> drawn{};
    std::vector<ShapeFace> solid{};
    double radius{};
    /** Brightest stored vertex light on a face that uses it. */
    float light{};
};

/** One placed piece of scenery with a model. */
struct Prop
{
    std::int32_t thing{ -1 };
    const Shape* shape{ nullptr };
    TMatrix43 pose{};
    TVector at{};
    std::int32_t room{ -1 };
    std::int32_t flags{};
    /** Face collision only works this close to the Thing's position. */
    double size{};
    bool solid{ false };
    /** Moves along a path or under physics, so it never counts as a wall. */
    bool moves{ false };
    bool drawn{ false };
    /** Where a path takes it, in order, for a lift that carries the player. */
    std::vector<TMatrix43> stops{};
    /** Rooms the model reaches into, sorted. */
    std::vector<std::int32_t> rooms{};
    Bounds bounds{};
};

/** A Thing with sphere collision. */
struct Ball
{
    std::int32_t prop{ -1 };
    TVector at{};
    double radius{};
};

struct Pickup
{
    std::int32_t thing{ -1 };
    TVector at{};
    std::int32_t room{ -1 };
    std::int32_t flags{};
};

/** What stands near one place, so that several short moves can share it. */
struct Nearby
{
    std::vector<std::int32_t> rooms{};
    std::vector<const Triangle*> walls{};
    std::vector<const Ball*> balls{};
};

struct Landing
{
    double z{};
    /** Upward part of the floor's normal: 1 is level. */
    double slope{ 1.0 };
    std::int32_t room{ -1 };
    /** Held up by water; `z` is then where the swimmer's feet are. */
    bool afloat{ false };
};

/** Water over a point. */
struct Depth
{
    double distance{};
    /** Ends at open air rather than at a ceiling. */
    bool surface{ false };
};

struct Lifted
{
    TVector at{};
    std::int32_t room{ -1 };
};

class Scene
{
public:
    Scene(const Level& level, const PlayerViewOptions& options, std::vector<PlayerViewSkipped>& skipped);
    Scene(const Scene&) = delete;
    Scene& operator=(const Scene&) = delete;

    [[nodiscard]] const Level& level() const noexcept { return level_; }
    [[nodiscard]] const std::vector<Prop>& props() const noexcept { return props_; }
    [[nodiscard]] const std::vector<Pickup>& pickups() const noexcept { return pickups_; }
    [[nodiscard]] const std::vector<std::int32_t>& starts() const noexcept { return starts_; }
    [[nodiscard]] const Face& face(const Triangle& triangle) const
    {
        return faces_[static_cast<std::size_t>(triangle.face)];
    }
    /** Whether a room has a floor of its own to stand on. */
    [[nodiscard]] const std::vector<bool>& floors() const noexcept { return floors_; }

    [[nodiscard]] bool validRoom(const std::int32_t room) const noexcept
    {
        return room >= 0 && static_cast<std::size_t>(room) < roots_.size()
            && roots_[static_cast<std::size_t>(room)] >= 0;
    }
    [[nodiscard]] bool underwater(const std::int32_t room) const
    {
        return (level_.sectors[static_cast<std::size_t>(room)].flags & SECF_Underwater) != 0;
    }
    [[nodiscard]] bool touches(const std::int32_t prop, const std::int32_t room) const
    {
        const auto& rooms = props_[static_cast<std::size_t>(prop)].rooms;
        return std::binary_search(rooms.begin(), rooms.end(), room);
    }
    /** Whether two rooms are one, or open into each other. */
    [[nodiscard]] bool neighbours(std::int32_t one, std::int32_t two) const;

    void gather(std::int32_t room, const Bounds& box, Nearby& nearby) const;
    /** Whether the trial body gets from one point to another in a straight line. */
    [[nodiscard]] bool passes(const Nearby& nearby, const TVector& from, const TVector& to) const;
    /** Whether a body of this radius has room at a point. */
    [[nodiscard]] bool fits(const Nearby& nearby, const TVector& at, double radius = kBody) const;
    /** Room at the end of a short open move, or -1 behind a wall. */
    [[nodiscard]] std::int32_t roomAfter(std::int32_t room, const TVector& from, const TVector& to) const;
    /** The floor straight below. */
    [[nodiscard]] std::optional<Landing> drop(std::int32_t room, const TVector& from) const;
    /** Moves a point up as far as wanted, stopping short of a ceiling. */
    [[nodiscard]] Lifted lift(std::int32_t room, const TVector& from, double wanted) const;
    /** Water above a point under water. */
    [[nodiscard]] Depth depth(std::int32_t room, const TVector& from) const;
    /**
     * Whether the game draws nothing opaque on a line up to `limit`, following
     * openings from room to room. With a prop, the line must also be in a room
     * that prop reaches into at the distance `at`.
     */
    [[nodiscard]] bool seesPast(std::int32_t room, const TVector& eye, const TVector& direction, double limit,
        std::int32_t prop = -1, double at = 0.0) const;
    /** The prop whose undrawn back a line meets before anything drawn, and how far off, or -1. */
    [[nodiscard]] std::pair<std::int32_t, double> backOnLine(
        std::int32_t room, const TVector& eye, const TVector& direction, double limit) const;

    /** Calls `visit` for each opaque drawn model face a short move goes through from its drawn side. */
    template <class Visit>
    void drawnBetween(const std::int32_t room, const TVector& from, const TVector& to, Visit&& visit) const
    {
        const TVector way = less(to, from);
        const double length = std::sqrt(dot(way, way));
        if ( length <= kTouch )
        {
            return;
        }
        const TVector direction = along({}, way, 1.0 / length);
        (void)drawn_.nearest(drawnRoot_, from, direction, 0.0, length,
            [&](const Triangle& candidate)
            {
                const Face& hit = face(candidate);
                if ( shows(hit, direction) && touches(hit.prop, room) )
                {
                    visit(hit);
                }
                return false;
            });
    }

    /** Calls `visit` for each opening between rooms a short move goes through. */
    template <class Visit>
    void openingsBetween(const std::int32_t room, const TVector& from, const TVector& to, Visit&& visit) const
    {
        const TVector way = less(to, from);
        const double length = std::sqrt(dot(way, way));
        if ( length <= kTouch )
        {
            return;
        }
        (void)follow(room, from, along({}, way, 1.0 / length), length,
            [&](const Face& opening)
            {
                if ( opening.letsBodyPass )
                {
                    visit(opening);
                }
                return opening.letsBodyPass;
            },
            [](std::int32_t, double, double) { return false; });
    }

private:
    struct Path
    {
        enum class End
        {
            Reached,
            Stopped,
            Lost,
        };
        End end{ End::Lost };
        std::int32_t room{ -1 };
        double distance{};
        const Face* face{ nullptr };
    };

    static bool shows(const Face& face, const TVector& direction) noexcept
    {
        return face.twoSided || dot(face.normal, direction) < 0.0;
    }

    /**
     * Follows a line through the rooms it crosses. `opens` decides about each
     * opening. `within(room, from, to)` sees each stretch and may end the line.
     */
    template <class Opens, class Within>
    [[nodiscard]] Path follow(std::int32_t room, const TVector& from, const TVector& direction, const double length,
        Opens&& opens, Within&& within) const
    {
        constexpr int kMaxRooms = 256;
        double at = 0.0;
        for ( int crossed = 0; crossed < kMaxRooms; ++crossed )
        {
            const Hit wall = rooms_.nearest(roots_[static_cast<std::size_t>(room)], from, direction, at - kTouch, kFar,
                [&](const Triangle& candidate) { return dot(face(candidate).normal, direction) < 0.0; });
            const double end = std::min(wall.distance, length);
            if ( within(room, at, end) )
            {
                return { Path::End::Stopped, room, end, nullptr };
            }
            if ( !wall )
            {
                return { Path::End::Lost, room, end, nullptr };
            }
            if ( wall.distance > length )
            {
                return { Path::End::Reached, room, length, nullptr };
            }
            const Face& met = face(rooms_.triangle(wall.triangle));
            if ( met.beyond < 0 || !opens(met) )
            {
                return { Path::End::Stopped, room, wall.distance, &met };
            }
            room = met.beyond;
            at = wall.distance;
        }
        return { Path::End::Lost, room, at, nullptr };
    }

    /** First solid model face on a line, from its solid side, in rooms the line is in. */
    [[nodiscard]] Hit solidOnLine(const TVector& from, const TVector& direction, double minimum, double maximum) const;
    [[nodiscard]] bool withinSize(const Face& face, double distanceSqr) const;

    void readRooms();
    void readThings(const PlayerViewOptions& options, std::vector<PlayerViewSkipped>& skipped);
    void addProp(Prop prop, int collide, std::vector<Triangle>& drawn, std::vector<Triangle>& solid);
    const Shape* shapeNamed(const std::string& name, const assets::ResourceLocator* resources, std::string& problem);
    [[nodiscard]] bool colourKeyed(const std::string& material, const assets::ResourceLocator* resources);
    [[nodiscard]] std::vector<std::int32_t> roomsAround(std::int32_t room, const Bounds& box);

    const Level& level_;
    std::vector<Face> faces_{};
    TriangleTree rooms_{};
    std::vector<std::int32_t> roots_{};
    std::vector<Bounds> roomBounds_{};
    std::vector<std::int32_t> roomSeen_{};
    std::int32_t roomSearch_{};
    TriangleTree drawn_{};
    std::int32_t drawnRoot_{ -1 };
    TriangleTree solids_{};
    std::int32_t solidRoot_{ -1 };
    std::vector<Prop> props_{};
    std::vector<Ball> balls_{};
    std::vector<Pickup> pickups_{};
    std::vector<std::int32_t> starts_{};
    std::map<std::string, std::optional<Shape>> shapes_{};
    std::map<std::string, std::string> shapeProblems_{};
    std::unordered_map<std::string, bool> keyed_{};
    std::vector<bool> floors_{};
};

} // namespace sed::level::player_view
