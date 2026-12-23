#include "sed/level/road_builder.hpp"

#include "sed/geometry.hpp"
#include "sed/level/cleave.hpp"
#include "sed/level/geometry.hpp"
#include "sed/level/outdoor_windows.hpp"
#include "sed/level/parity_gap_builders.hpp"
#include "sed/text.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <iomanip>
#include <iterator>
#include <limits>
#include <numbers>
#include <set>
#include <sstream>

namespace sed::level
{
namespace
{

constexpr double kMaximumCoordinate = 1.0e5;
constexpr double kMinimumSize = 0.05;
constexpr double kMaximumSize = 1.0e3;
constexpr double kMaximumFlare = 4.0;
constexpr double kMinimumCurb = 0.01;
constexpr double kMaximumBankDegrees = 45.0;
constexpr std::size_t kMaximumKnots = 1024;
constexpr std::size_t kMaximumStyles = 256;
constexpr std::size_t kMaximumRooms = 4096;
constexpr std::size_t kMaximumOverlaps = 64;
constexpr double kMaximumLength = 2.0e4;
constexpr std::size_t kMaximumThings = 1024;

constexpr std::size_t kSamplesPerSpan = 200;
constexpr double kStationSearchStep = 0.05;
constexpr double kMinimumAdvance = 1.0e-3;
constexpr double kSamePoint = 1.0e-4;
constexpr double kSameHeight = 1.0e-3;
constexpr double kHullFlatness = 1.0e-5;
constexpr double kTrace = 1.0e-9;
constexpr double kInLine = 1.0e-4;
/** In chord lengths, as in METAFONT. */
constexpr double kLongestTangent = 4.0;
constexpr double kUprightNormalZ = 0.70710678118654752;

/** What changes along the middle line, in the order the interpolation treats it. */
enum Column : std::size_t
{
    kX,
    kY,
    kZ,
    kWidth,
    kHeight,
    kBank,
    kColumns,
};

using Columns = std::array<double, kColumns>;

struct LineSample
{
    double distance{};
    Columns values{};
    /** Radians, counterclockwise from +X and continuous along the line. */
    double heading{};
    /** Rise over horizontal run. */
    double slope{};
};

struct LineKnot
{
    Columns values{};
    /** The road runs straight to the next knot. */
    bool straight{ false };
};

/** Horizontal directions in which an open road has to leave its first knot and reach its last. */
struct RoadEnds
{
    std::optional<TVector2> start{};
    std::optional<TVector2> end{};
};

/** The direction at the other end of an even bend over a chord. */
TVector2 mirroredAcross(const TVector2& chord, const TVector2& direction) noexcept
{
    return (chord * (2.0 * chord.Dot(direction)) - direction).Normalized();
}

/**
 * Hobby's rule for the length of a cubic's end tangent, in chord lengths: `here`
 * and `there` are the angles between the chord and the tangents at this end and
 * at the other one, equal for an arc of a circle. It draws arcs as arcs.
 */
double tangentLength(const double here, const double there) noexcept
{
    const double share = (3.0 - std::sqrt(5.0)) / 2.0;
    const double skew = std::numbers::sqrt2 * (std::sin(here) - std::sin(there) / 16.0) * (std::sin(there) - std::sin(here) / 16.0)
        * (std::cos(here) - std::cos(there));
    const double divisor = 1.0 + (1.0 - share) * std::cos(here) + share * std::cos(there);
    return divisor > 0.5 ? std::min((2.0 + skew) / divisor, kLongestTangent) : kLongestTangent;
}

/** Value and derivative of a cubic over one span, from the values and derivatives at its ends. */
std::pair<double, double> cubic(const double t, const double from, const double fromRate, const double to, const double toRate) noexcept
{
    const double t2 = t * t;
    const double t3 = t2 * t;
    return { (2.0 * t3 - 3.0 * t2 + 1.0) * from + (t3 - 2.0 * t2 + t) * fromRate + (3.0 * t2 - 2.0 * t3) * to + (t3 - t2) * toRate,
        (6.0 * t2 - 6.0 * t) * (from - to) + (3.0 * t2 - 4.0 * t + 1.0) * fromRate + (3.0 * t2 - 2.0 * t) * toRate };
}

/**
 * The middle line. From above it is a chain of cubics that pass each knot along
 * the circle through that knot and its two neighbours, so that knots on a circle
 * give a circle; stretches marked straight are straight. The height above the
 * ground, the width, the height of the rooms and the bank follow the horizontal
 * distance and may not overshoot, so their slopes are limited to a monotone cubic.
 */
class RoadLine
{
public:
    RoadLine(const std::vector<LineKnot>& knots, const bool closed, const RoadEnds& ends)
        : knots_(knots), closed_(closed)
    {
        for ( std::size_t span = 0; span < spanCount(); ++span )
        {
            const TVector2 way{ next(span).values[kX] - knots_[span].values[kX], next(span).values[kY] - knots_[span].values[kY] };
            chordLengths_.push_back(way.Length());
            chords_.push_back(way.Normalized());
        }
        findDirections(ends);
        drawPlan();
        findSlopes();
        raiseProfile();
    }

    double length() const noexcept
    {
        return samples_.back().distance;
    }

    double tightestRadius() const noexcept
    {
        return tightestRadius_;
    }

    /** The first knot at which two straights meet at an angle. */
    std::optional<std::size_t> corner() const noexcept
    {
        return corner_;
    }

    /** Distance along the line at which a knot lies. */
    double knotDistance(const std::size_t knot) const noexcept
    {
        return samples_[knot * kSamplesPerSpan].distance;
    }

    LineSample at(const double distance) const noexcept
    {
        const auto after = std::lower_bound(samples_.begin(), samples_.end(), distance,
            [](const LineSample& sample, const double value) { return sample.distance < value; });
        if ( after == samples_.begin() )
        {
            return samples_.front();
        }
        if ( after == samples_.end() )
        {
            return samples_.back();
        }
        const LineSample& a = *(after - 1);
        const LineSample& b = *after;
        const double span = b.distance - a.distance;
        const double t = span > 0.0 ? (distance - a.distance) / span : 0.0;
        LineSample out{};
        out.distance = distance;
        for ( std::size_t c = 0; c < kColumns; ++c )
        {
            out.values[c] = a.values[c] + (b.values[c] - a.values[c]) * t;
        }
        out.heading = a.heading + (b.heading - a.heading) * t;
        out.slope = a.slope + (b.slope - a.slope) * t;
        return out;
    }

private:
    std::size_t spanCount() const noexcept
    {
        return closed_ ? knots_.size() : knots_.size() - 1;
    }

    const LineKnot& next(const std::size_t span) const noexcept
    {
        return knots_[(span + 1) % knots_.size()];
    }

    std::size_t spanBefore(const std::size_t knot) const noexcept
    {
        return (knot + spanCount() - 1) % spanCount();
    }

    bool isEnd(const std::size_t knot) const noexcept
    {
        return !closed_ && (knot == 0 || knot + 1 == knots_.size());
    }

    void findDirections(const RoadEnds& ends)
    {
        directions_.resize(knots_.size());
        for ( std::size_t i = 0; i < knots_.size(); ++i )
        {
            if ( isEnd(i) )
            {
                continue;
            }
            const std::size_t before = spanBefore(i);
            const bool straightBefore = knots_[before].straight;
            if ( straightBefore && knots_[i].straight && !corner_
                && (chords_[before].Dot(chords_[i]) < 0.0 || std::abs(chords_[before].Cross(chords_[i])) > kInLine) )
            {
                corner_ = i;
            }
            if ( straightBefore != knots_[i].straight )
            {
                directions_[i] = chords_[straightBefore ? before : i];
                continue;
            }
            // The tangent of the circle through three points divides the turn in the ratio of the chords.
            const TVector2 along = chords_[before] * chordLengths_[i] + chords_[i] * chordLengths_[before];
            const bool turnsBack = along.Length() < kInLine * chordLengths_[i];
            directions_[i] = turnsBack ? TVector2{ -chords_[i].y, chords_[i].x } : along.Normalized();
        }
        if ( closed_ )
        {
            return;
        }
        // At a door the road stands square to it. At a free end the bend of the last stretch runs on evenly.
        const bool single = knots_.size() == 2;
        const auto end = [&](const std::size_t span, const std::optional<TVector2>& door, const std::optional<TVector2>& other)
        {
            return knots_[span].straight ? chords_[span] : door ? *door : other ? mirroredAcross(chords_[span], *other) : chords_[span];
        };
        const std::size_t last = knots_.size() - 1;
        directions_[0] = end(0, ends.start, single ? ends.end : std::optional<TVector2>(directions_[1]));
        directions_[last] = end(last - 1, ends.end, single ? ends.start : std::optional<TVector2>(directions_[last - 1]));
    }

    void drawPlan()
    {
        samples_.reserve(spanCount() * kSamplesPerSpan + 1);
        runs_.assign(1, 0.0);
        double heading = 0.0;
        double sharpest = 0.0;
        for ( std::size_t span = 0; span < spanCount(); ++span )
        {
            const Columns& a = knots_[span].values;
            const Columns& b = next(span).values;
            const TVector2& from = directions_[span];
            const TVector2& to = directions_[(span + 1) % knots_.size()];
            const TVector2& chord = chords_[span];
            const double leaves = std::atan2(chord.Cross(from), chord.Dot(from));
            const double arrives = std::atan2(to.Cross(chord), to.Dot(chord));
            const double fromLength = tangentLength(leaves, arrives) * chordLengths_[span];
            const double toLength = tangentLength(arrives, leaves) * chordLengths_[span];
            const std::size_t steps = kSamplesPerSpan + (span + 1 == spanCount() ? 1 : 0);
            for ( std::size_t step = 0; step < steps; ++step )
            {
                const double t = static_cast<double>(step) / static_cast<double>(kSamplesPerSpan);
                const auto [x, xRate] = cubic(t, a[kX], from.x * fromLength, b[kX], to.x * toLength);
                const auto [y, yRate] = cubic(t, a[kY], from.y * fromLength, b[kY], to.y * toLength);
                double turned = 0.0;
                if ( std::hypot(xRate, yRate) > 1.0e-9 )
                {
                    const double raw = std::atan2(yRate, xRate);
                    turned = samples_.empty() ? 0.0 : std::remainder(raw - heading, 2.0 * std::numbers::pi);
                    heading = samples_.empty() ? raw : heading + turned;
                }
                if ( !samples_.empty() )
                {
                    const double flat = std::hypot(x - samples_.back().values[kX], y - samples_.back().values[kY]);
                    runs_.push_back(runs_.back() + flat);
                    sharpest = std::max(sharpest, flat > 1.0e-9 ? std::abs(turned) / flat : 0.0);
                }
                LineSample sample{};
                sample.values[kX] = x;
                sample.values[kY] = y;
                sample.heading = heading;
                samples_.push_back(sample);
            }
        }
        tightestRadius_ = sharpest > 1.0e-6 ? 1.0 / sharpest : std::numeric_limits<double>::infinity();
    }

    double spanRun(const std::size_t span) const noexcept
    {
        return runs_[(span + 1) * kSamplesPerSpan] - runs_[span * kSamplesPerSpan];
    }

    double secant(const std::size_t span, const std::size_t column) const noexcept
    {
        return (next(span).values[column] - knots_[span].values[column]) / spanRun(span);
    }

    void findSlopes()
    {
        slopes_.resize(knots_.size());
        for ( std::size_t i = 0; i < knots_.size(); ++i )
        {
            for ( std::size_t c = kZ; c < kColumns; ++c )
            {
                if ( isEnd(i) )
                {
                    slopes_[i][c] = secant(i == 0 ? 0 : i - 1, c);
                    continue;
                }
                const double before = secant(spanBefore(i), c);
                const double after = secant(i, c);
                const double runBefore = spanRun(spanBefore(i));
                const double runAfter = spanRun(i);
                const double even = (before * runAfter + after * runBefore) / (runBefore + runAfter);
                slopes_[i][c] = before * after <= 0.0
                    ? 0.0
                    : std::copysign(std::min({ std::abs(even), 3.0 * std::abs(before), 3.0 * std::abs(after) }), before);
            }
        }
    }

    void raiseProfile()
    {
        for ( std::size_t i = 0; i < samples_.size(); ++i )
        {
            const std::size_t span = std::min(i / kSamplesPerSpan, spanCount() - 1);
            const double run = spanRun(span);
            const double t = (runs_[i] - runs_[span * kSamplesPerSpan]) / run;
            for ( std::size_t c = kZ; c < kColumns; ++c )
            {
                const auto [value, rate] = cubic(t, knots_[span].values[c], slopes_[span][c] * run, next(span).values[c],
                    slopes_[(span + 1) % knots_.size()][c] * run);
                samples_[i].values[c] = value;
                if ( c == kZ )
                {
                    samples_[i].slope = rate / run;
                }
            }
            if ( i > 0 )
            {
                samples_[i].distance = samples_[i - 1].distance
                    + std::hypot(runs_[i] - runs_[i - 1], samples_[i].values[kZ] - samples_[i - 1].values[kZ]);
            }
        }
    }

    std::vector<LineKnot> knots_{};
    bool closed_{};
    std::vector<double> chordLengths_{};
    std::vector<TVector2> chords_{};
    std::vector<TVector2> directions_{};
    std::vector<Columns> slopes_{};
    std::vector<LineSample> samples_{};
    /** Horizontal distance of each sample. */
    std::vector<double> runs_{};
    double tightestRadius_{};
    std::optional<std::size_t> corner_{};
};

/** One corner of a cross-section. */
struct RingCorner
{
    TVector position{};
    /** Distance from the middle line, positive to the right. */
    double across{};
    /** Height above the road surface. */
    double above{};
    /** One of the two edges of the road surface. */
    bool edge{ false };
};

struct Ring
{
    std::vector<RingCorner> corners{};
    TVector origin{};
    /** Horizontal directions along the road and to its right. */
    TVector forward{};
    TVector right{};
    /** Points along the road out of the plane of the cross-section. */
    TVector planeNormal{};
    double width{};
};

bool isFinite(const TVector& v) noexcept
{
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

bool isReasonable(const TVector& v) noexcept
{
    return isFinite(v) && std::max({ std::abs(v.x), std::abs(v.y), std::abs(v.z) }) <= kMaximumCoordinate;
}

bool isWithin(const double value, const double low, const double high) noexcept
{
    return std::isfinite(value) && value >= low && value <= high;
}

std::string placeText(const TVector& p)
{
    std::ostringstream out;
    out << std::fixed << std::setprecision(2) << '(' << p.x << ", " << p.y << ", " << p.z << ')';
    return out.str();
}

/** The yaw of a Thing that looks in this direction, in degrees: 0 is +Y, counterclockwise is positive. */
double yawOf(const double heading, const double turnDegrees = 0.0) noexcept
{
    return std::remainder(heading * 180.0 / std::numbers::pi - 90.0 + turnDegrees, 360.0);
}

const Surface* findFace(const Level& level, const SurfaceRef ref) noexcept
{
    if ( ref.sector < 0 || static_cast<std::size_t>(ref.sector) >= level.sectors.size() )
    {
        return nullptr;
    }
    const Sector& sector = level.sectors[static_cast<std::size_t>(ref.sector)];
    if ( ref.surface < 0 || static_cast<std::size_t>(ref.surface) >= sector.surfaces.size() )
    {
        return nullptr;
    }
    return &sector.surfaces[static_cast<std::size_t>(ref.surface)];
}

TVector vertexPosition(const Sector& sector, const std::int32_t vertex)
{
    const Vertex& v = sector.vertices.at(static_cast<std::size_t>(vertex));
    return { v.x, v.y, v.z };
}

std::string checkTexture(const RoadTexture& texture)
{
    if ( !std::isfinite(texture.pixelsPerUnit) || texture.pixelsPerUnit < 0.0 || texture.pixelsPerUnit > 1.0e5 )
    {
        return "A road texture's density must be zero or a positive number of pixels per unit.";
    }
    if ( !isWithin(texture.size.width, 1.0, 1.0e5) || !isWithin(texture.size.height, 1.0, 1.0e5) )
    {
        return "A road texture's size must be at least one pixel each way.";
    }
    return {};
}

/** Refuses what no road can be built from, before anything is computed. */
std::string checkOptions(const RoadOptions& options, const std::vector<RoadStyle>& styles)
{
    if ( options.knots.size() < (options.closedLoop ? 3U : 2U) || options.knots.size() > kMaximumKnots )
    {
        return options.closedLoop ? "A closed road needs 3 to 1024 knots." : "A road needs 2 to 1024 knots.";
    }
    if ( styles.size() > kMaximumStyles )
    {
        return "A road has at most 256 styles.";
    }
    if ( !isWithin(options.width, kMinimumSize, kMaximumSize) || !isWithin(options.height, kMinimumSize, kMaximumSize) )
    {
        return "The road's width and height must lie between 0.05 and 1000 units.";
    }
    if ( !isWithin(options.maxTurnDegrees, 1.0, 60.0) || !isWithin(options.maxSlopeChange, 0.01, 2.0) )
    {
        return "A room may turn 1 to 60 degrees and change its slope by 0.01 to 2.";
    }
    if ( !isWithin(options.minLength, 0.05, kMaximumSize) || !isWithin(options.maxLength, options.minLength, kMaximumSize) )
    {
        return "The longest room must be at least as long as the shortest, which is at least 0.05 units.";
    }
    double lowest = options.height;
    for ( const RoadKnot& knot : options.knots )
    {
        if ( !isReasonable(knot.position) )
        {
            return "Every knot needs a place within 100000 units of the origin.";
        }
        if ( (knot.width && !isWithin(*knot.width, kMinimumSize, kMaximumSize))
            || (knot.height && !isWithin(*knot.height, kMinimumSize, kMaximumSize)) )
        {
            return "A knot's width and height must lie between 0.05 and 1000 units.";
        }
        if ( !isWithin(knot.bankDegrees, -kMaximumBankDegrees, kMaximumBankDegrees) )
        {
            return "A road banks by at most 45 degrees.";
        }
        if ( knot.style < -1 || (knot.style >= 0 && static_cast<std::size_t>(knot.style) >= styles.size()) )
        {
            return "A knot names a style that does not exist.";
        }
        lowest = std::min(lowest, knot.height.value_or(options.height));
    }
    const std::size_t spans = options.closedLoop ? options.knots.size() : options.knots.size() - 1;
    for ( std::size_t i = 0; i < spans; ++i )
    {
        const TVector& a = options.knots[i].position;
        const TVector& b = options.knots[(i + 1) % options.knots.size()].position;
        if ( std::hypot(b.x - a.x, b.y - a.y) < 0.01 )
        {
            return "Two knots in a row lie over each other near " + placeText(a) + ".";
        }
    }
    for ( const RoadStyle& style : styles )
    {
        if ( !isWithin(style.flare, 1.0, kMaximumFlare) )
        {
            return "A road's flare must lie between 1 and 4.";
        }
        if ( !isWithin(style.curbHeight, 0.0, kMaximumSize) || style.curbHeight >= lowest - kMinimumSize )
        {
            return "A curb must be lower than the road is high.";
        }
        if ( style.curbHeight > 0.0 && style.curbHeight < kMinimumCurb )
        {
            return "A curb is at least 0.01 units high.";
        }
        if ( (style.openLeft || style.openRight || style.openTop) && !options.outdoorSector )
        {
            return "Open sides need an outdoor sector to look into.";
        }
        for ( const RoadTexture* texture : { &style.floor, &style.walls, &style.ceiling, &style.curb } )
        {
            if ( std::string error = checkTexture(*texture); !error.empty() )
            {
                return error;
            }
        }
    }
    std::size_t things = 0;
    for ( const RoadThing& thing : options.things )
    {
        if ( thing.templateName.empty() )
        {
            return "A Thing on the road needs a template.";
        }
        const std::array<double, 5> numbers{ thing.distance, thing.side, thing.above, thing.turn, thing.every };
        if ( !std::all_of(numbers.begin(), numbers.end(), [](const double value) { return isWithin(value, -kMaximumCoordinate, kMaximumCoordinate); }) )
        {
            return "The place of " + thing.templateName + " needs finite numbers.";
        }
        if ( thing.knot && *thing.knot >= options.knots.size() )
        {
            return "The place of " + thing.templateName + " counts from a knot that does not exist.";
        }
        if ( thing.count == 0 || thing.count > kMaximumThings - things )
        {
            return "A road places 1 to 1024 Things.";
        }
        if ( thing.count > 1 && std::abs(thing.every) < 0.01 )
        {
            return "A row of " + thing.templateName + " needs a distance between them.";
        }
        things += thing.count;
    }
    if ( options.closedLoop && (options.startAt || options.endAt) )
    {
        return "A closed road has no end that could meet a face.";
    }
    if ( !options.closedLoop && options.knots.back().straight )
    {
        return "The last knot of an open road has no stretch after it that could be straight.";
    }
    return {};
}

std::vector<LineKnot> lineKnots(const RoadOptions& options)
{
    std::vector<LineKnot> out;
    out.reserve(options.knots.size());
    for ( const RoadKnot& knot : options.knots )
    {
        out.push_back({ { knot.position.x, knot.position.y, knot.position.z, knot.width.value_or(options.width),
            knot.height.value_or(options.height), knot.bankDegrees }, knot.straight });
    }
    return out;
}

/** Doors are entered and left at right angles. A face that is not there or lies flat is refused later, by name. */
RoadEnds lineEnds(const Level& level, const RoadOptions& options)
{
    const auto across = [&level](const std::optional<SurfaceRef>& door, const double sign) -> std::optional<TVector2>
    {
        const Surface* face = door ? findFace(level, *door) : nullptr;
        const double run = face ? std::hypot(face->normal.x, face->normal.y) : 0.0;
        if ( run < 0.5 )
        {
            return std::nullopt;
        }
        return TVector2{ face->normal.x / run * sign, face->normal.y / run * sign };
    };
    // A face looks into its own room: the road leaves the first room against it and enters the last one with it.
    return { across(options.startAt, -1.0), across(options.endAt, 1.0) };
}

/** The style from each knot on. */
std::vector<std::int32_t> knotStyles(const RoadOptions& options)
{
    std::vector<std::int32_t> out;
    std::int32_t style = 0;
    for ( const RoadKnot& knot : options.knots )
    {
        style = knot.style >= 0 ? knot.style : style;
        out.push_back(style);
    }
    return out;
}

/**
 * Where rooms begin and end. Every bit of road uses up a share of a room: more
 * of it in a bend or where the slope changes, never more than the shortest room
 * allows. Rooms between two changes of style get equal shares, so none is a
 * leftover sliver.
 */
std::vector<double> placeStations(const RoadLine& line, const RoadOptions& options, const std::vector<std::int32_t>& styles)
{
    const auto count = static_cast<std::size_t>(std::max(1.0, std::ceil(line.length() / kStationSearchStep)));
    const double step = line.length() / static_cast<double>(count);
    const double maxTurn = options.maxTurnDegrees * std::numbers::pi / 180.0;
    std::vector<double> used{ 0.0 };
    used.reserve(count + 1);
    LineSample before = line.at(0.0);
    for ( std::size_t i = 1; i <= count; ++i )
    {
        const LineSample here = line.at(static_cast<double>(i) * step);
        const double share = std::max({ step / options.maxLength, std::abs(here.heading - before.heading) / maxTurn,
            std::abs(here.slope - before.slope) / options.maxSlopeChange });
        used.push_back(used.back() + std::min(share, step / options.minLength));
        before = here;
    }
    const auto usedAt = [&](const double distance)
    {
        const double at = std::clamp(distance / step, 0.0, static_cast<double>(count));
        const auto i = std::min(static_cast<std::size_t>(at), count - 1);
        return used[i] + (used[i + 1] - used[i]) * (at - static_cast<double>(i));
    };
    const auto distanceFor = [&](const double share)
    {
        const auto after = std::upper_bound(used.begin() + 1, used.end() - 1, share);
        const auto i = static_cast<std::size_t>(after - used.begin()) - 1;
        return (static_cast<double>(i) + (share - used[i]) / (used[i + 1] - used[i])) * step;
    };

    std::vector<double> marks;
    for ( std::size_t i = 1; i < styles.size(); ++i )
    {
        if ( styles[i] != styles[i - 1] )
        {
            marks.push_back(line.knotDistance(i));
        }
    }
    marks.push_back(line.length());
    std::vector<double> out{ 0.0 };
    for ( const double mark : marks )
    {
        const double first = usedAt(out.back());
        const double all = usedAt(mark) - first;
        const auto rooms = static_cast<std::size_t>(std::max(1.0, std::ceil(all - 1.0e-6)));
        if ( out.size() + rooms > kMaximumRooms + 1 )
        {
            return {};
        }
        for ( std::size_t i = 1; i < rooms; ++i )
        {
            out.push_back(distanceFor(first + all * static_cast<double>(i) / static_cast<double>(rooms)));
        }
        out.push_back(mark);
    }
    return out;
}

/** Corners as (across, above), counterclockwise as seen by a rider, from the right edge of the road. */
std::vector<TVector2> profileCorners(const RoadStyle& style, const double width, const double height)
{
    const double half = width * 0.5;
    const double wide = half * style.flare;
    switch ( style.profile )
    {
    case RoadProfile::Canyon:
        return { { half, 0.0 }, { -half, 0.0 }, { -wide, height }, { wide, height } };
    case RoadProfile::Arch:
        return { { half, 0.0 }, { -half, 0.0 }, { -half, height * 0.55 }, { -half * 0.62, height * 0.88 },
            { -half * 0.22, height }, { half * 0.22, height }, { half * 0.62, height * 0.88 }, { half, height * 0.55 } };
    case RoadProfile::Tube:
    {
        std::vector<TVector2> out{ { half, 0.0 }, { -half, 0.0 } };
        const bool bulges = style.flare > 1.001;
        if ( bulges )
        {
            out.push_back({ -wide, height * 0.22 });
        }
        for ( const TVector2& corner : { TVector2{ -wide, height * 0.58 }, TVector2{ -wide * 0.66, height * 0.89 },
                  TVector2{ -wide * 0.24, height }, TVector2{ wide * 0.24, height }, TVector2{ wide * 0.66, height * 0.89 },
                  TVector2{ wide, height * 0.58 } } )
        {
            out.push_back(corner);
        }
        if ( bulges )
        {
            out.push_back({ wide, height * 0.22 });
        }
        return out;
    }
    case RoadProfile::Box:
        break;
    }
    return { { half, 0.0 }, { -half, 0.0 }, { -half, height }, { half, height } };
}

/**
 * Sines and blends leave traces such as 3e-18 where a value should be zero. The geometry checks scale their allowance with
 * the coordinates: in a cross-section that should stand along an axis, or lie level, a trace counts as a tilt.
 */
double withoutTrace(const double value) noexcept
{
    return std::abs(value) < kTrace ? 0.0 : value;
}

/** How a cross-section stands on the road. */
struct Joint
{
    /** Horizontal direction it looks in. */
    TVector2 forward{};
    /** Widening along the cross-section that keeps the rooms beside it as wide as the road. */
    double stretch{ 1.0 };
};

/**
 * Between two rooms the cross-section stands halfway between their directions,
 * like a mitred joint, so that the edges of a room run parallel and its sides
 * stay flat. At the ends of an open road it stands square to the road.
 */
std::vector<Joint> findJoints(const std::vector<LineSample>& stops, const bool closed)
{
    std::vector<TVector2> ways;
    for ( std::size_t i = 0; i + 1 < stops.size(); ++i )
    {
        ways.push_back(TVector2{ stops[i + 1].values[kX] - stops[i].values[kX], stops[i + 1].values[kY] - stops[i].values[kY] }
                .Normalized());
    }
    std::vector<Joint> out;
    for ( std::size_t i = 0; i < stops.size(); ++i )
    {
        const TVector2& way = ways[i % ways.size()];
        const TVector2& before = ways[(i + ways.size() - 1) % ways.size()];
        const bool end = !closed && (i == 0 || i == ways.size());
        Joint joint{};
        const TVector2 forward = end ? TVector2{ std::cos(stops[i].heading), std::sin(stops[i].heading) } : (before + way).Normalized();
        joint.forward = { withoutTrace(forward.x), withoutTrace(forward.y) };
        joint.stretch = 1.0 / std::max(0.5, joint.forward.Dot(i == ways.size() ? before : way));
        out.push_back(joint);
    }
    return out;
}

Ring ringAxes(const LineSample& sample, const Joint& joint)
{
    Ring out{};
    out.origin = { sample.values[kX], sample.values[kY], sample.values[kZ] };
    out.forward = { joint.forward.x, joint.forward.y, 0.0 };
    out.right = { out.forward.y, -out.forward.x, 0.0 };
    out.planeNormal = out.forward;
    out.width = sample.values[kWidth];
    return out;
}

Ring profileRing(const LineSample& sample, const Joint& joint, const RoadStyle& style)
{
    Ring out = ringAxes(sample, joint);
    const double tilt = withoutTrace(std::tan(sample.values[kBank] * std::numbers::pi / 180.0));
    for ( const TVector2& corner : profileCorners(style, sample.values[kWidth], sample.values[kHeight]) )
    {
        TVector p = out.origin + out.right * (corner.x * joint.stretch);
        p.z += corner.y + corner.x * tilt;
        out.corners.push_back({ p, corner.x, corner.y, corner.y == 0.0 });
    }
    return out;
}

/** Adds a corner to every edge that passes a height, so that a curb ends at the same points on both sides of a joint. */
void cutAtHeight(Ring& ring, const double height)
{
    if ( height <= 0.0 )
    {
        return;
    }
    std::vector<RingCorner> corners;
    for ( std::size_t i = 0; i < ring.corners.size(); ++i )
    {
        const RingCorner& a = ring.corners[i];
        const RingCorner& b = ring.corners[(i + 1) % ring.corners.size()];
        corners.push_back(a);
        if ( std::min(a.above, b.above) < height - kSameHeight && std::max(a.above, b.above) > height + kSameHeight )
        {
            const RingCorner& low = a.above < b.above ? a : b;
            const RingCorner& high = a.above < b.above ? b : a;
            const double t = (height - low.above) / (high.above - low.above);
            corners.push_back({ low.position + (high.position - low.position) * t, low.across + (high.across - low.across) * t,
                height, false });
        }
    }
    ring.corners = std::move(corners);
}

/** A cross-section that is an existing face, so that the road opens exactly there. */
std::optional<Ring> faceRing(const Level& level, const SurfaceRef ref, const Ring& axes, const bool leaving, std::string& error)
{
    const Surface* face = findFace(level, ref);
    if ( face == nullptr || face->vertices.size() < 3 )
    {
        error = "The road is to meet a face that does not exist.";
        return std::nullopt;
    }
    if ( face->adjoin )
    {
        error = "The road can only meet a solid face, not an opening.";
        return std::nullopt;
    }
    const Sector& sector = level.sectors[static_cast<std::size_t>(ref.sector)];
    if ( std::abs(face->normal.z) > 0.3 || !surfaceIsPlanar(sector, *face) || !surfaceIsConvex(sector, *face) )
    {
        error = "The road can only meet a flat, upright face.";
        return std::nullopt;
    }
    Ring out = axes;
    // The face looks into its own room; the road leaves that room, or comes in to it.
    out.planeNormal = leaving ? -face->normal : face->normal;
    if ( out.planeNormal.Dot(out.forward) < 0.3 )
    {
        error = leaving ? "The road must lead away from the room it begins at." : "The road must lead toward the room it ends at.";
        return std::nullopt;
    }
    double floor = std::numeric_limits<double>::infinity();
    for ( const std::int32_t vertex : face->vertices )
    {
        const TVector p = vertexPosition(sector, vertex);
        floor = std::min(floor, p.z);
        out.corners.push_back({ p, (p - out.origin).Dot(out.right), 0.0, false });
    }
    double low = std::numeric_limits<double>::infinity();
    double high = -std::numeric_limits<double>::infinity();
    for ( RingCorner& corner : out.corners )
    {
        corner.above = corner.position.z - floor;
        corner.edge = corner.above < 1.0e-3;
        low = std::min(low, corner.across);
        high = std::max(high, corner.across);
    }
    if ( std::abs((out.origin - out.corners.front().position).Dot(out.planeNormal)) > 0.5
        || std::abs(out.origin.z - floor) > 0.5 || low > 0.5 || high < -0.5 )
    {
        error = "The road's end must lie at the foot of the face it meets.";
        return std::nullopt;
    }
    if ( std::count_if(out.corners.begin(), out.corners.end(), [](const RingCorner& corner) { return corner.edge; }) != 2 )
    {
        error = "The face that the road meets needs a level lower edge.";
        return std::nullopt;
    }
    out.width = high - low;
    return out;
}

/** True when each cross-section lies wholly beyond the other's plane, which makes both of them faces of the room between them. */
bool followsWithoutFolding(const Ring& near, const Ring& far)
{
    const auto beyond = [](const Ring& plane, const Ring& other, const double sign)
    {
        const TVector& on = plane.corners.front().position;
        return std::all_of(other.corners.begin(), other.corners.end(), [&](const RingCorner& corner)
        {
            return (corner.position - on).Dot(plane.planeNormal) * sign >= kMinimumAdvance;
        });
    };
    return beyond(near, far, 1.0) && beyond(far, near, -1.0);
}

/** A corner of a room of the road, with what its textures need to know. */
struct RoomCorner
{
    double along{};
    double across{};
    double above{};
    double width{};
    bool edge{ false };
    bool far{ false };
};

enum class FaceKind : std::uint8_t
{
    Floor,
    Left,
    Right,
    Top,
    End,
};

struct RoadRoom
{
    std::int32_t sector{ -1 };
    std::int32_t nearFace{ -1 };
    std::int32_t farFace{ -1 };
};

/** Dresses the rooms: textures, curbs and the choice of open sides. */
class RoadDresser
{
public:
    RoadDresser(Level& level, const bool closed, const double length)
        : level_(level), pixelsPerUnit_(levelPixelPerUnit(level)), closed_(closed), length_(length)
    {
    }

    /** The sides that become windows with this pane. */
    std::vector<SurfaceRef> openFaces(const std::string& glassMaterial) const
    {
        std::vector<SurfaceRef> out;
        for ( const auto& [glass, face] : openFaces_ )
        {
            if ( glass == glassMaterial )
            {
                out.push_back(face);
            }
        }
        return out;
    }

    /** Works out which face of a new room is which, and textures them. False when the room is not what the road needs. */
    bool dress(RoadRoom& made, const Ring& near, const Ring& far, const double from, const double to, const RoadStyle& style)
    {
        Sector& sector = level_.sectors[static_cast<std::size_t>(made.sector)];
        corners_.clear();
        for ( std::size_t v = 0; v < sector.vertices.size(); ++v )
        {
            const std::optional<RoomCorner> corner = matchCorner(vertexPosition(sector, static_cast<std::int32_t>(v)), near, far, from, to);
            if ( !corner )
            {
                return false;
            }
            corners_.push_back(*corner);
        }
        for ( const Ring* ring : { &near, &far } )
        {
            weave(sector, *ring, ring == &far ? to : from, ring == &far);
        }
        TVector right = near.right + far.right;
        (void)right.Normalize();
        const std::size_t faces = sector.surfaces.size();
        for ( std::size_t i = 0; i < faces; ++i )
        {
            dressFace(made, i, near.corners.size(), far.corners.size(), right, style);
        }
        for ( std::size_t i = 0; i < sector.surfaces.size(); ++i )
        {
            sector.surfaces[i].num = static_cast<std::int32_t>(i);
        }
        return made.nearFace >= 0 && made.farFace >= 0;
    }

private:
    static std::optional<RoomCorner> matchCorner(const TVector& p, const Ring& near, const Ring& far, const double from, const double to)
    {
        for ( const Ring* ring : { &near, &far } )
        {
            for ( const RingCorner& corner : ring->corners )
            {
                if ( (corner.position - p).Length() <= kSamePoint )
                {
                    return RoomCorner{ ring == &far ? to : from, corner.across, corner.above, ring->width, corner.edge, ring == &far };
                }
            }
        }
        return std::nullopt;
    }

    const RoomCorner& cornerOf(const std::int32_t vertex) const
    {
        return corners_.at(static_cast<std::size_t>(vertex));
    }

    /**
     * The hull drops corners on a straight edge. The room next door has them,
     * so they go back into every face that shares the edge.
     */
    void weave(Sector& sector, const Ring& ring, const double along, const bool isFar)
    {
        const std::size_t count = ring.corners.size();
        std::vector<std::int32_t> vertices(count, -1);
        for ( std::size_t v = 0; v < corners_.size(); ++v )
        {
            const TVector p = vertexPosition(sector, static_cast<std::int32_t>(v));
            for ( std::size_t i = 0; i < count; ++i )
            {
                if ( corners_[v].far == isFar && (ring.corners[i].position - p).Length() <= kSamePoint )
                {
                    vertices[i] = static_cast<std::int32_t>(v);
                }
            }
        }
        for ( std::size_t i = 0; i < count; ++i )
        {
            const std::int32_t before = vertices[(i + count - 1) % count];
            if ( vertices[i] >= 0 || before < 0 )
            {
                continue;
            }
            std::size_t next = i;
            while ( vertices[next % count] < 0 )
            {
                ++next;
            }
            const RingCorner& corner = ring.corners[i];
            const std::int32_t added = sector.newVertex(corner.position.x, corner.position.y, corner.position.z);
            corners_.push_back({ along, corner.across, corner.above, ring.width, corner.edge, isFar });
            for ( Surface& face : sector.surfaces )
            {
                insertBetween(face.vertices, before, vertices[next % count], added);
            }
            vertices[i] = added;
        }
    }

    static void insertBetween(std::vector<std::int32_t>& loop, const std::int32_t a, const std::int32_t b, const std::int32_t added)
    {
        for ( std::size_t i = 0; i < loop.size(); ++i )
        {
            const std::int32_t from = loop[i];
            const std::int32_t to = loop[(i + 1) % loop.size()];
            if ( (from == a && to == b) || (from == b && to == a) )
            {
                loop.insert(loop.begin() + static_cast<std::ptrdiff_t>(i + 1), added);
                return;
            }
        }
    }

    void dressFace(RoadRoom& made, const std::size_t index, const std::size_t nearCount, const std::size_t farCount,
        const TVector& right, const RoadStyle& style)
    {
        Sector& sector = level_.sectors[static_cast<std::size_t>(made.sector)];
        const std::vector<std::int32_t> vertices = sector.surfaces[index].vertices;
        const auto allOf = [&](const auto& test)
        {
            return std::all_of(vertices.begin(), vertices.end(), [&](const std::int32_t v) { return test(cornerOf(v)); });
        };
        const bool atNear = allOf([](const RoomCorner& corner) { return !corner.far; });
        const bool atFar = allOf([](const RoomCorner& corner) { return corner.far; });
        if ( atNear || atFar )
        {
            if ( vertices.size() == (atNear ? nearCount : farCount) )
            {
                (atNear ? made.nearFace : made.farFace) = static_cast<std::int32_t>(index);
            }
            texture(sector, sector.surfaces[index], style.walls, FaceKind::End, false);
            return;
        }
        if ( allOf([](const RoomCorner& corner) { return corner.edge; }) )
        {
            texture(sector, sector.surfaces[index], style.floor, FaceKind::Floor, style.fitFloor);
            return;
        }
        const TVector normal = sector.surfaces[index].normal;
        if ( normal.z < -kUprightNormalZ )
        {
            texture(sector, sector.surfaces[index], style.ceiling, FaceKind::Top, false);
            openIf(style.openTop, made.sector, index, style);
            return;
        }
        const FaceKind side = normal.Dot(right) > 0.0 ? FaceKind::Left : FaceKind::Right;
        const std::optional<std::size_t> wall = cutCurb(sector, index, side, style);
        if ( wall )
        {
            texture(sector, sector.surfaces[*wall], style.walls, side, false);
            openIf(side == FaceKind::Left ? style.openLeft : style.openRight, made.sector, *wall, style);
        }
    }

    void openIf(const bool open, const std::int32_t sector, const std::size_t face, const RoadStyle& style)
    {
        if ( open )
        {
            openFaces_.emplace_back(style.glassMaterial, SurfaceRef{ sector, static_cast<std::int32_t>(face) });
        }
    }

    /**
     * Cuts a side at the height of the curb and textures the curb. Returns the
     * face left for the wall, or none when all of it is curb. The cut follows
     * the road, so neighbouring faces and rooms meet it at the same points.
     */
    std::optional<std::size_t> cutCurb(Sector& sector, const std::size_t index, const FaceKind side, const RoadStyle& style)
    {
        const double height = style.curbHeight;
        const std::vector<std::int32_t> vertices = sector.surfaces[index].vertices;
        const auto isBelow = [&](const std::int32_t v) { return cornerOf(v).above < height - kSameHeight; };
        const auto below = std::count_if(vertices.begin(), vertices.end(), isBelow);
        if ( height <= 0.0 || below == 0 )
        {
            return index;
        }
        const bool reachesOver = std::any_of(vertices.begin(), vertices.end(),
            [&](const std::int32_t v) { return cornerOf(v).above > height + kSameHeight; });
        if ( !reachesOver )
        {
            texture(sector, sector.surfaces[index], style.curb, side, false);
            return std::nullopt;
        }
        std::vector<std::int32_t> lower;
        std::vector<std::int32_t> upper;
        for ( std::size_t i = 0; i < vertices.size(); ++i )
        {
            const std::int32_t a = vertices[i];
            const std::int32_t b = vertices[(i + 1) % vertices.size()];
            const double over = cornerOf(a).above - height;
            const double nextOver = cornerOf(b).above - height;
            const bool onCut = std::abs(over) <= kSameHeight;
            if ( onCut || over < 0.0 )
            {
                lower.push_back(a);
            }
            if ( onCut || over > 0.0 )
            {
                upper.push_back(a);
            }
            if ( !onCut && std::abs(nextOver) > kSameHeight && (over < 0.0) != (nextOver < 0.0) )
            {
                const std::int32_t cut = cutEdge(sector, a, b, height);
                lower.push_back(cut);
                upper.push_back(cut);
            }
        }
        if ( lower.size() < 3 || upper.size() < 3 )
        {
            return index;
        }
        Surface curb = sector.surfaces[index];
        curb.vertices = std::move(lower);
        curb.logicalId = level_.allocateLogicalId();
        sector.surfaces[index].vertices = std::move(upper);
        const auto added = static_cast<std::size_t>(sector.addSurface(std::move(curb)));
        texture(sector, sector.surfaces[added], style.curb, side, false);
        return index;
    }

    std::int32_t cutEdge(Sector& sector, std::int32_t a, std::int32_t b, const double height)
    {
        // Always from the lower corner, so that both faces of an edge get the very same point.
        if ( cornerOf(a).above > cornerOf(b).above )
        {
            std::swap(a, b);
        }
        const RoomCorner low = cornerOf(a);
        const RoomCorner high = cornerOf(b);
        const double t = (height - low.above) / (high.above - low.above);
        const TVector from = vertexPosition(sector, a);
        const TVector p = from + (vertexPosition(sector, b) - from) * t;
        const std::int32_t vertex = sector.addVertex(p.x, p.y, p.z);
        if ( static_cast<std::size_t>(vertex) == corners_.size() )
        {
            const auto mix = [t](const double x, const double y) { return x + (y - x) * t; };
            corners_.push_back({ mix(low.along, high.along), mix(low.across, high.across), height, mix(low.width, high.width),
                false, low.far && high.far });
        }
        return vertex;
    }

    /** Stretches a texture along a closed road so that it ends on a whole repeat. */
    double alongScale(const double density, const double repeat) const
    {
        if ( !closed_ )
        {
            return density;
        }
        const double repeats = std::max(1.0, std::round(length_ * density / repeat));
        return repeats * repeat / length_;
    }

    void texture(const Sector& sector, Surface& face, const RoadTexture& texture, const FaceKind kind, const bool fit)
    {
        face.material = texture.material.empty() ? "dflt.mat" : texture.material;
        face.nMat = materialSlot(face.material);
        face.normal = surfaceCalcNormalNewell(sector, face);
        const double density = texture.pixelsPerUnit > 0.0 ? texture.pixelsPerUnit : pixelsPerUnit_;
        const bool lengthwise = kind == FaceKind::Left || kind == FaceKind::Right;
        const double along = alongScale(density, lengthwise ? texture.size.width : texture.size.height);
        const bool pixels = level_.uvCoordinateSpace == UvCoordinateSpace::TexturePixels;
        face.texVertices.clear();
        for ( const std::int32_t vertex : face.vertices )
        {
            const RoomCorner& corner = cornerOf(vertex);
            double u = corner.across * density;
            double v = -corner.above * density;
            switch ( kind )
            {
            case FaceKind::Floor:
                // The top of the picture points along the road.
                u = fit ? (corner.across / corner.width + 0.5) * texture.size.width : u;
                v = -corner.along * along;
                break;
            case FaceKind::Top:
                v = corner.along * along;
                break;
            case FaceKind::Left:
                u = corner.along * along;
                break;
            case FaceKind::Right:
                // Seen from the road, forward is to the left here.
                u = -corner.along * along;
                break;
            case FaceKind::End:
                break;
            }
            TexVertex tv{};
            tv.u = static_cast<float>(pixels ? u : u / texture.size.width);
            tv.v = static_cast<float>(pixels ? v : v / texture.size.height);
            face.texVertices.push_back(tv);
        }
    }

    std::int32_t materialSlot(const std::string& name)
    {
        const auto found = std::find(level_.materials.begin(), level_.materials.end(), name);
        if ( found != level_.materials.end() )
        {
            return static_cast<std::int32_t>(found - level_.materials.begin());
        }
        level_.materials.push_back(name);
        return static_cast<std::int32_t>(level_.materials.size() - 1);
    }

    Level& level_;
    double pixelsPerUnit_{};
    bool closed_{};
    double length_{};
    std::vector<RoomCorner> corners_{};
    std::vector<std::pair<std::string, SurfaceRef>> openFaces_{};
};

bool isSound(const Sector& sector)
{
    return sectorIsConvex(sector)
        && std::all_of(sector.surfaces.begin(), sector.surfaces.end(), [&sector](const Surface& face)
        {
            return face.vertices.size() <= 24 && surfaceIsPlanar(sector, face) && surfaceIsConvex(sector, face);
        });
}

/** Cuts a polygon down to the part that lies at least `margin` inside a convex room. */
std::vector<TVector> partInside(std::vector<TVector> polygon, const Sector& sector, const double margin)
{
    for ( const Surface& face : sector.surfaces )
    {
        const TVector on = vertexPosition(sector, face.vertices.front());
        std::vector<TVector> kept;
        for ( std::size_t i = 0; i < polygon.size(); ++i )
        {
            const TVector& a = polygon[i];
            const TVector& b = polygon[(i + 1) % polygon.size()];
            const double da = (a - on).Dot(face.normal) - margin;
            const double db = (b - on).Dot(face.normal) - margin;
            if ( da >= 0.0 )
            {
                kept.push_back(a);
            }
            if ( (da >= 0.0) != (db >= 0.0) )
            {
                kept.push_back(a + (b - a) * (da / (da - db)));
            }
        }
        polygon = std::move(kept);
        if ( polygon.size() < 3 )
        {
            return {};
        }
    }
    return polygon;
}

bool shareSpace(const Sector& a, const Sector& b)
{
    constexpr double kMargin = 0.01;
    const auto reachesInto = [](const Sector& from, const Sector& into)
    {
        return std::any_of(from.surfaces.begin(), from.surfaces.end(), [&](const Surface& face)
        {
            std::vector<TVector> polygon;
            for ( const std::int32_t vertex : face.vertices )
            {
                polygon.push_back(vertexPosition(from, vertex));
            }
            return !partInside(std::move(polygon), into, kMargin).empty();
        });
    };
    return reachesInto(a, b) || reachesInto(b, a);
}

/** Rooms that share space without following each other. */
std::vector<std::pair<std::int32_t, std::int32_t>> findOverlaps(const Level& level, const std::vector<std::int32_t>& sectors, const bool closed)
{
    std::vector<TBox> boxes;
    boxes.reserve(sectors.size());
    for ( const std::int32_t sector : sectors )
    {
        boxes.push_back(sectorCalcBBox(level.sectors[static_cast<std::size_t>(sector)]));
    }
    std::vector<std::pair<std::int32_t, std::int32_t>> out;
    for ( std::size_t i = 0; i < sectors.size(); ++i )
    {
        for ( std::size_t j = i + 2; j < sectors.size(); ++j )
        {
            const TBox& a = boxes[i];
            const TBox& b = boxes[j];
            if ( (closed && i == 0 && j + 1 == sectors.size()) || a.x2 <= b.x1 || b.x2 <= a.x1 || a.y2 <= b.y1 || b.y2 <= a.y1
                || a.z2 <= b.z1 || b.z2 <= a.z1 )
            {
                continue;
            }
            if ( shareSpace(level.sectors[static_cast<std::size_t>(sectors[i])], level.sectors[static_cast<std::size_t>(sectors[j])]) )
            {
                out.emplace_back(sectors[i], sectors[j]);
                if ( out.size() >= kMaximumOverlaps )
                {
                    return out;
                }
            }
        }
    }
    return out;
}

/** Sets Things down along the road as its rooms were built, which is straight from one cross-section to the next. */
class ThingPlacer
{
public:
    ThingPlacer(Level& level, const RoadLine& line, const std::vector<LineSample>& stops, const std::vector<Joint>& joints,
        const std::vector<std::int32_t>& rooms, const bool closed)
        : level_(level), line_(line), stops_(stops), joints_(joints), rooms_(rooms), closed_(closed)
    {
        for ( const Thing& thing : level.things )
        {
            names_.insert(text::lowerAscii(thing.name));
        }
    }

    /** Places one entry of the request. Returns why it cannot be placed, or nothing. */
    std::string place(const RoadThing& what, std::vector<std::int32_t>& placed)
    {
        const double from = what.knot ? line_.knotDistance(*what.knot) : 0.0;
        for ( std::size_t i = 0; i < what.count; ++i )
        {
            double distance = from + what.distance + what.every * static_cast<double>(i);
            if ( closed_ )
            {
                distance -= std::floor(distance / line_.length()) * line_.length();
            }
            else if ( distance < 0.0 || distance > line_.length() )
            {
                return "The road ends before the place of " + what.templateName + " at " + numberText(distance) + ".";
            }
            const std::size_t station = stationAt(distance);
            const TVector position = placeAt(station, distance, what);
            const std::int32_t sector = roomOf(station, position);
            if ( sector < 0 )
            {
                return "No room holds " + what.templateName + " near " + placeText(position) + ".";
            }
            if ( !level_.canAllocateIds(1) )
            {
                return "The level has no entity IDs left for the Things on the road.";
            }
            Thing& thing = level_.newThing();
            thing.templateName = what.templateName;
            thing.name = freeName(what.name.empty() ? what.templateName : what.name);
            thing.sector = sector;
            thing.x = position.x;
            thing.y = position.y;
            thing.z = position.z;
            thing.yaw = withoutTrace(yawOf(line_.at(distance).heading, what.turn));
            placed.push_back(thing.num);
        }
        return {};
    }

private:
    static std::string numberText(const double value)
    {
        std::ostringstream out;
        out << std::fixed << std::setprecision(2) << value;
        return out.str();
    }

    std::size_t stationAt(const double distance) const
    {
        const auto after = std::upper_bound(stops_.begin(), stops_.end(), distance,
            [](const double value, const LineSample& stop) { return value < stop.distance; });
        const auto station = static_cast<std::size_t>(std::max<std::ptrdiff_t>(after - stops_.begin() - 1, 0));
        return std::min(station, stops_.size() - 2);
    }

    TVector placeAt(const std::size_t station, const double distance, const RoadThing& what) const
    {
        const auto across = [&](const std::size_t i)
        {
            const Ring axes = ringAxes(stops_[i], joints_[i]);
            TVector p = axes.origin + axes.right * (what.side * joints_[i].stretch);
            p.z += what.side * std::tan(stops_[i].values[kBank] * std::numbers::pi / 180.0) + what.above;
            return p;
        };
        const TVector near = across(station);
        const TVector far = across(station + 1);
        const double span = stops_[station + 1].distance - stops_[station].distance;
        return near + (far - near) * (span > 0.0 ? (distance - stops_[station].distance) / span : 0.0);
    }

    std::int32_t roomOf(const std::size_t station, const TVector& p) const
    {
        const std::int32_t own = rooms_[std::min(station, rooms_.size() - 1)];
        return sectorContainsPoint(level_.sectors[static_cast<std::size_t>(own)], p.x, p.y, p.z)
            ? own : levelFindSectorForXYZ(level_, p.x, p.y, p.z);
    }

    std::string freeName(const std::string& wanted)
    {
        std::string name = wanted;
        for ( std::size_t number = 1; !names_.insert(text::lowerAscii(name)).second; ++number )
        {
            name = wanted + "_" + std::to_string(number);
        }
        return name;
    }

    Level& level_;
    const RoadLine& line_;
    const std::vector<LineSample>& stops_;
    const std::vector<Joint>& joints_;
    const std::vector<std::int32_t>& rooms_;
    bool closed_{};
    std::set<std::string> names_{};
};

RoadStation describe(const LineSample& sample, const std::int32_t style)
{
    RoadStation out{};
    out.distance = sample.distance;
    out.position = { sample.values[kX], sample.values[kY], sample.values[kZ] };
    out.headingDegrees = yawOf(sample.heading);
    out.width = sample.values[kWidth];
    out.height = sample.values[kHeight];
    out.bankDegrees = sample.values[kBank];
    out.slope = sample.slope;
    out.style = style;
    return out;
}

RoadResult refuse(std::string error)
{
    RoadResult out{};
    out.error = std::move(error);
    return out;
}

} // namespace

RoadResult levelBuildRoad(Level& level, const RoadOptions& options)
{
    const std::vector<RoadStyle> styles = options.styles.empty() ? std::vector<RoadStyle>{ RoadStyle{} } : options.styles;
    if ( std::string error = checkOptions(options, styles); !error.empty() )
    {
        return refuse(std::move(error));
    }
    const RoadLine line(lineKnots(options), options.closedLoop, lineEnds(level, options));
    if ( line.corner() )
    {
        return refuse("Two straights meet at an angle near " + placeText(options.knots[*line.corner()].position)
            + ". Let a bend join them.");
    }
    if ( line.length() > kMaximumLength )
    {
        return refuse("A road is at most 20000 units long.");
    }
    const std::vector<std::int32_t> fromKnot = knotStyles(options);
    const std::vector<double> stops = placeStations(line, options, fromKnot);
    if ( stops.empty() )
    {
        return refuse("The road would need more than 4096 rooms.");
    }
    if ( options.closedLoop && stops.size() < 4 )
    {
        return refuse("A closed road needs at least three rooms.");
    }
    const auto styleAt = [&](const double distance)
    {
        std::size_t knot = 0;
        while ( knot + 1 < fromKnot.size() && line.knotDistance(knot + 1) <= distance + 1.0e-6 )
        {
            ++knot;
        }
        return fromKnot[knot];
    };

    // Every cross-section belongs to the style that begins there; the room before it reaches over to it.
    RoadResult out{};
    std::vector<LineSample> samples;
    samples.reserve(stops.size());
    std::transform(stops.begin(), stops.end(), std::back_inserter(samples), [&line](const double stop) { return line.at(stop); });
    const std::vector<Joint> joints = findJoints(samples, options.closedLoop);
    std::vector<Ring> rings;
    rings.reserve(stops.size());
    for ( std::size_t i = 0; i < stops.size(); ++i )
    {
        const bool last = i + 1 == stops.size();
        if ( options.closedLoop && last )
        {
            rings.push_back(rings.front());
            break;
        }
        const LineSample& sample = samples[i];
        const std::int32_t style = styleAt(last ? stops[i - 1] : stops[i]);
        out.stations.push_back(describe(sample, style));
        const std::optional<SurfaceRef>& door = i == 0 ? options.startAt : options.endAt;
        if ( (i == 0 || last) && door )
        {
            std::string error;
            std::optional<Ring> ring = faceRing(level, *door, ringAxes(sample, joints[i]), i == 0, error);
            if ( !ring )
            {
                return refuse(std::move(error));
            }
            rings.push_back(std::move(*ring));
            continue;
        }
        Ring ring = profileRing(sample, joints[i], styles[static_cast<std::size_t>(style)]);
        cutAtHeight(ring, styles[static_cast<std::size_t>(style)].curbHeight);
        if ( i > 0 || options.closedLoop )
        {
            const std::int32_t previous = styleAt(stops[i > 0 ? i - 1 : stops.size() - 2]);
            cutAtHeight(ring, styles[static_cast<std::size_t>(previous)].curbHeight);
        }
        rings.push_back(std::move(ring));
    }

    Level candidate = level;
    RoadDresser dresser(candidate, options.closedLoop, line.length());
    std::vector<RoadRoom> rooms;
    rooms.reserve(stops.size() - 1);
    for ( std::size_t i = 0; i + 1 < rings.size(); ++i )
    {
        const Ring& near = rings[i];
        const Ring& far = rings[i + 1];
        if ( !followsWithoutFolding(near, far) )
        {
            return refuse("The road bends too tightly for its width near " + placeText(near.origin) + ".");
        }
        std::vector<TVector> points;
        for ( const Ring* ring : { &near, &far } )
        {
            for ( const RingCorner& corner : ring->corners )
            {
                points.push_back(corner.position);
            }
        }
        const auto built = levelBuildSectorFromPointCloud(candidate, points, kHullFlatness);
        if ( !built.ok() )
        {
            return refuse("No room fits the road near " + placeText(near.origin) + ": " + built.error() + ".");
        }
        RoadRoom room{};
        room.sector = *built;
        const RoadStyle& style = styles[static_cast<std::size_t>(styleAt(stops[i]))];
        if ( !dresser.dress(room, near, far, stops[i], stops[i + 1], style)
            || !isSound(candidate.sectors[static_cast<std::size_t>(room.sector)]) )
        {
            return refuse("No convex room fits the road near " + placeText(near.origin) + ". Make its rooms shorter.");
        }
        rooms.push_back(room);
        out.sectors.push_back(room.sector);
    }

    const auto join = [&candidate](const SurfaceRef a, const SurfaceRef b) { return levelConnectSurfaces(candidate, a, b); };
    bool joined = true;
    for ( std::size_t i = 0; i + 1 < rooms.size(); ++i )
    {
        joined = joined && join({ rooms[i].sector, rooms[i].farFace }, { rooms[i + 1].sector, rooms[i + 1].nearFace });
    }
    const SurfaceRef start{ rooms.front().sector, rooms.front().nearFace };
    const SurfaceRef end{ rooms.back().sector, rooms.back().farFace };
    if ( options.closedLoop )
    {
        joined = joined && join(end, start);
    }
    else
    {
        joined = joined && (!options.startAt || join(*options.startAt, start)) && (!options.endAt || join(end, *options.endAt));
        out.startFace = options.startAt ? std::nullopt : std::optional<SurfaceRef>(start);
        out.endFace = options.endAt ? std::nullopt : std::optional<SurfaceRef>(end);
    }
    if ( !joined )
    {
        return refuse("The rooms of the road could not be joined.");
    }

    std::set<std::string> panes;
    for ( const RoadStyle& style : styles )
    {
        const std::vector<SurfaceRef> faces = dresser.openFaces(style.glassMaterial);
        if ( !panes.insert(style.glassMaterial).second || faces.empty() )
        {
            continue;
        }
        OutdoorWindowOptions windows{};
        windows.glassMaterial = style.glassMaterial;
        const OutdoorWindowResult opened = levelOpenOutdoorWindows(candidate, *options.outdoorSector, faces, windows);
        if ( !opened.ok )
        {
            return refuse("The road's sides cannot open: " + opened.error);
        }
        out.windows += opened.opened;
    }

    ThingPlacer placer(candidate, line, samples, joints, out.sectors, options.closedLoop);
    for ( const RoadThing& thing : options.things )
    {
        std::vector<std::int32_t> placed;
        if ( std::string error = placer.place(thing, placed); !error.empty() )
        {
            return refuse(std::move(error));
        }
        out.things.push_back(std::move(placed));
    }

    for ( std::size_t i = 0; i < out.stations.size(); ++i )
    {
        out.stations[i].sector = rooms[std::min(i, rooms.size() - 1)].sector;
    }
    for ( std::size_t i = 0; i < options.knots.size(); ++i )
    {
        const double distance = line.knotDistance(i);
        std::size_t holder = 0;
        while ( holder + 1 < rooms.size() && stops[holder + 1] <= distance + 1.0e-6 )
        {
            ++holder;
        }
        RoadStation knot = describe(line.at(distance), fromKnot[i]);
        knot.sector = rooms[holder].sector;
        out.knots.push_back(knot);
    }
    out.overlaps = findOverlaps(candidate, out.sectors, options.closedLoop);
    out.length = line.length();
    out.tightestRadius = line.tightestRadius();
    out.ok = true;
    level = std::move(candidate);
    return out;
}

} // namespace sed::level
