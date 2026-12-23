#include "sed/level/ride_audit.hpp"

#include "sed/assets/tpl.hpp"
#include "sed/geometry.hpp"
#include "sed/level/geometry.hpp"
#include "sed/level/shared_openings.hpp"
#include "sed/level/thing.hpp"
#include "sed/text.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <iomanip>
#include <limits>
#include <map>
#include <numbers>
#include <queue>
#include <set>
#include <sstream>
#include <string_view>
#include <utility>

namespace sed::level
{
namespace
{

// The swoop scripts take any face steeper than this for a wall (swp_aux.cog, `probes`).
constexpr double kGroundNormalZ = 0.25;
// surfaceCheckIfFloor's own line between a floor and a wall.
constexpr double kFlatNormalZ = 0.70710678118654752;
// The swoop looks at the room it is in and at no more than fifteen others.
constexpr std::size_t kGatheredRooms = 16;
// The scripts look this far past the bike's nose for the next room.
constexpr double kProbeReach = 0.35;
constexpr double kStep = 0.2;
constexpr double kLookDown = 100.0;
constexpr double kLookAside = 4.0;
constexpr double kBigDrop = 2.0;
// No swoop flies further than this, boost or not. A gap beyond it is a fault.
constexpr double kLongestJump = 10.0;
constexpr double kSkin = 1.0e-6;
// The bike's middle hovers this far above the highest step it climbs.
constexpr double kHover = 0.02;
// How far a standing player's middle is above the ground, measured with JK's own player in OpenJKDF2.
constexpr double kStandingHeight = 0.12;
constexpr double kSamePlane = 1.0e-2;
constexpr double kOutlineGap = 1.0e-3;
constexpr std::size_t kMaxRoomsPerMove = 4096;
constexpr std::size_t kMaxSamples = 200'000;
constexpr double kMaxCoordinate = 1.0e6;

/** What a face is to a player on a swoop. */
enum class Passage : std::uint8_t
{
    Open,        ///< The rider passes.
    MarkedSolid, ///< Players pass, but the collision flag makes the swoop take it for a wall.
    Underwater,  ///< The far room is under water, which the swoop takes for ground or a wall.
    Closed,      ///< The adjoin does not let players through.
    Wall,
    Hole, ///< No adjoin and no collision flag: nothing stops a player, and the swoop's probe can crash.
};

bool isUsable(const Sector& room, const Surface& surface) noexcept
{
    return surface.vertices.size() >= 3
        && std::all_of(surface.vertices.begin(), surface.vertices.end(), [&room](const std::int32_t vertex)
            { return vertex >= 0 && static_cast<std::size_t>(vertex) < room.vertices.size(); });
}

TVector corner(const Sector& room, const Surface& surface, const std::size_t index) noexcept
{
    const Vertex& v = room.vertices[static_cast<std::size_t>(surface.vertices[index % surface.vertices.size()])];
    return { v.x, v.y, v.z };
}

double height(const Sector& room, const Surface& surface, const TVector& point) noexcept
{
    return surface.normal.dot(point - corner(room, surface, 0));
}

/** How far a point of a face's plane lies inside its outline; negative outside. */
double insideBy(const Sector& room, const Surface& surface, const TVector& point) noexcept
{
    double least = std::numeric_limits<double>::infinity();
    for ( std::size_t i = 0; i < surface.vertices.size(); ++i )
    {
        const TVector from = corner(room, surface, i);
        const TVector edge = corner(room, surface, i + 1) - from;
        const double length = edge.length();
        if ( length > kSkin )
        {
            least = std::min(least, surface.normal.dot(edge.cross(point - from)) / length);
        }
    }
    return least;
}

struct Exit
{
    std::int32_t surface{ -1 };
    double amount{};
};

/**
 * The face through which a straight move leaves a convex room, if it does.
 *
 * Saved coordinates are rounded, so the pieces of one wall lie in slightly
 * different planes. The first face whose own outline holds the crossing counts,
 * not the first plane. Only a move that ends clearly outside a plane counts
 * where no outline holds it, which happens at a gap between two pieces.
 */
std::optional<Exit> leaveRoom(const Sector& room, const TVector& from, const TVector& to) noexcept
{
    std::optional<Exit> held{};
    std::optional<Exit> nearest{};
    double nearestMargin = -std::numeric_limits<double>::infinity();
    for ( std::size_t i = 0; i < room.surfaces.size(); ++i )
    {
        const Surface& surface = room.surfaces[i];
        if ( !isUsable(room, surface) )
        {
            continue;
        }
        const double start = height(room, surface, from);
        const double end = height(room, surface, to);
        if ( end >= -kSkin || end >= start - kSkin )
        {
            continue;
        }
        const Exit exit{ static_cast<std::int32_t>(i), std::clamp(start / (start - end), 0.0, 1.0) };
        const double margin = insideBy(room, surface, from + (to - from) * exit.amount);
        if ( margin >= -kOutlineGap )
        {
            held = !held || exit.amount < held->amount ? exit : *held;
        }
        else if ( end < -kSamePlane && margin > nearestMargin )
        {
            nearest = exit;
            nearestMargin = margin;
        }
    }
    return held ? held : nearest;
}

std::string shortNumber(const double value)
{
    std::ostringstream out;
    out << std::fixed << std::setprecision(2) << value;
    return out.str();
}

std::string hexNumber(const std::uint32_t value)
{
    std::ostringstream out;
    out << "0x" << std::hex << value;
    return out.str();
}

class RideAudit
{
public:
    RideAudit(const Level& level, const RideAuditOptions& options)
        : level_(level), options_(options), standalone_(level)
    {
    }

    RideAuditReport run()
    {
        if ( level_.kind != ProjectType::JKDF2 && level_.kind != ProjectType::MOTS )
        {
            report_.notChecked.emplace_back("The swoop rules apply to JK and MotS levels only; nothing was checked.");
            return std::move(report_);
        }
        findStarts();
        locateRoute();
        spreadFromStarts();
        checkRooms();
        checkVehicles();
        checkTemplates();
        checkRoute();
        checkThingsOnRoute();
        report_.notChecked.emplace_back(
            "Lap scripts, speeds, jumps and other riders were not checked. Ride the finished lap in the game as well.");
        finish();
        return std::move(report_);
    }

private:
    struct Stop
    {
        bool arrived{ false };
        std::int32_t sector{ -1 };
        TVector point{};
        SurfaceRef face{};
        Passage passage{ Passage::Wall };
    };

    struct Ground
    {
        bool found{ false };
        SurfaceRef face{};
        Passage passage{ Passage::Wall };
        double z{};
        TVector normal{};
    };

    struct Way
    {
        bool found{ false };
        std::vector<SurfaceRef> openings{};
    };

    struct Station
    {
        std::int32_t sector{ -1 };
        TVector point{};
    };

    /** Where the ground fell away from under the rider. */
    struct TakeOff
    {
        double z{};
        double travelled{};
        TVector ahead{};

        /** A rider in the air flies on in much the same direction, and not forever. */
        bool carries(const TVector& direction, const double distance) const noexcept
        {
            return ahead.dot(direction) > 0.7 && distance - travelled <= kLongestJump;
        }
    };

    struct Ledge
    {
        double top{};
        Stop beyond{};
    };

    // ---- the level -------------------------------------------------------------------------------------------

    const Surface& surfaceAt(const SurfaceRef ref) const noexcept
    {
        return level_.sectors[static_cast<std::size_t>(ref.sector)].surfaces[static_cast<std::size_t>(ref.surface)];
    }

    const Sector& roomAt(const std::int32_t sector) const noexcept
    {
        return level_.sectors[static_cast<std::size_t>(sector)];
    }

    bool isSector(const std::int32_t sector) const noexcept
    {
        return sector >= 0 && static_cast<std::size_t>(sector) < level_.sectors.size();
    }

    bool hasFarSide(const Surface& surface) const noexcept
    {
        return surface.adjoin && isSector(surface.adjoin->sector) && surface.adjoin->surface >= 0
            && static_cast<std::size_t>(surface.adjoin->surface) < roomAt(surface.adjoin->sector).surfaces.size();
    }

    static bool letsPlayersMove(const Surface& surface) noexcept
    {
        return (surface.adjoinFlags & (SAF_Move | SAF_NoPlayerMove)) == SAF_Move;
    }

    Passage passageAt(const SurfaceRef ref) const noexcept
    {
        const Surface& surface = surfaceAt(ref);
        const bool hasCollision = (surface.surfaceFlags & SF_Collision) != 0;
        if ( !surface.adjoin )
        {
            return hasCollision ? Passage::Wall : Passage::Hole;
        }
        if ( !hasFarSide(surface) || !letsPlayersMove(surface) )
        {
            return Passage::Closed;
        }
        if ( (roomAt(surface.adjoin->sector).flags & SECF_Underwater) != 0 )
        {
            return Passage::Underwater;
        }
        return hasCollision ? Passage::MarkedSolid : Passage::Open;
    }

    /** Moves in a straight line until something `passes` refuses, or the end is reached. */
    template <typename Passes>
    Stop move(std::int32_t sector, TVector from, const TVector& to, const Passes& passes) const
    {
        for ( std::size_t rooms = 0; rooms < kMaxRoomsPerMove; ++rooms )
        {
            const auto exit = leaveRoom(roomAt(sector), from, to);
            if ( !exit )
            {
                return { true, sector, to, {}, Passage::Open };
            }
            const SurfaceRef face{ sector, exit->surface };
            const TVector point = from + (to - from) * exit->amount;
            const Passage passage = passageAt(face);
            if ( !passes(face, passage) )
            {
                return { false, sector, point, face, passage };
            }
            sector = surfaceAt(face).adjoin->sector;
            from = point;
        }
        return { false, sector, from, {}, Passage::Wall };
    }

    static bool onlyOpen(const SurfaceRef, const Passage passage) noexcept
    {
        return passage == Passage::Open;
    }

    /** What the engine lets a player fall through; the swoop hovers over water. */
    Ground groundBelow(const std::int32_t sector, const TVector& from) const
    {
        const Stop stop = move(sector, from, from - TVector{ 0.0, 0.0, kLookDown },
            [](const SurfaceRef, const Passage passage) { return passage == Passage::Open || passage == Passage::MarkedSolid; });
        if ( stop.arrived || stop.face.surface < 0 )
        {
            return {};
        }
        return { true, stop.face, stop.passage, stop.point.z, surfaceAt(stop.face).normal };
    }

    // ---- findings --------------------------------------------------------------------------------------------

    void add(const std::string_view code, const RideSeverity severity, const std::string& message, const RideExample& example)
    {
        auto found = std::find_if(report_.findings.begin(), report_.findings.end(),
            [code](const RideFinding& finding) { return finding.code == code; });
        if ( found == report_.findings.end() )
        {
            report_.findings.push_back({ std::string(code), severity, message, 0, {} });
            found = std::prev(report_.findings.end());
        }
        // The same face or thing met twice is one place.
        const std::array<std::int32_t, 3> place{ example.sector, example.surface, example.thing };
        const bool isNew = example.surface < 0 && example.thing < 0 ? true : places_[found->code].insert(place).second;
        if ( severity < found->severity )
        {
            // The heavier case speaks for the finding, and its places come first.
            found->severity = severity;
            found->message = message;
            found->examples.insert(found->examples.begin(), example);
        }
        else if ( isNew )
        {
            found->examples.push_back(example);
        }
        found->count += isNew;
        if ( found->examples.size() > options_.maxExamples )
        {
            found->examples.resize(options_.maxExamples);
        }
    }

    /** For faults that last a while: a room counts once, however many steps the route takes through it. */
    void addForRoom(const std::string_view code, const RideSeverity severity, const std::string& message, const RideExample& example)
    {
        if ( rooms_[std::string(code)].insert(example.sector).second )
        {
            add(code, severity, message, example);
        }
    }

    RideExample placeOf(const SurfaceRef face) const
    {
        RideExample out{ face.sector, face.surface, -1, {} };
        const Sector& room = roomAt(face.sector);
        const Surface& surface = surfaceAt(face);
        if ( isUsable(room, surface) )
        {
            for ( std::size_t i = 0; i < surface.vertices.size(); ++i )
            {
                out.position = out.position + corner(room, surface, i) * (1.0 / static_cast<double>(surface.vertices.size()));
            }
        }
        return out;
    }

    static RideExample placeOf(const std::int32_t thing, const Thing& value)
    {
        return { value.sector, -1, thing, { value.x, value.y, value.z } };
    }

    void finish()
    {
        std::stable_sort(report_.findings.begin(), report_.findings.end(),
            [](const RideFinding& a, const RideFinding& b) { return a.severity < b.severity; });
        for ( const RideFinding& finding : report_.findings )
        {
            report_.errorCount += finding.severity == RideSeverity::Error;
            report_.warningCount += finding.severity == RideSeverity::Warning;
            report_.advisoryCount += finding.severity == RideSeverity::Advisory;
        }
        if ( !std::isfinite(report_.routeMinWidth) )
        {
            report_.routeMinWidth = 0.0;
        }
        if ( !std::isfinite(report_.routeMinHeadroom) )
        {
            report_.routeMinHeadroom = 0.0;
        }
    }

    // ---- players ---------------------------------------------------------------------------------------------

    std::string value(const Thing& thing, const std::string_view name) const
    {
        const TplValue* found = options_.templates ? thingFindValue(level_, options_.templates, thing, name)
                                                   : thingFindValue(level_, thing, name);
        return found ? found->asString() : std::string{};
    }

    static std::optional<double> parsedNumber(const std::string& text)
    {
        if ( text.empty() )
        {
            return std::nullopt;
        }
        char* end = nullptr;
        const double number = text.size() > 2 && text[0] == '0' && (text[1] == 'x' || text[1] == 'X')
            ? static_cast<double>(std::strtoull(text.c_str(), &end, 16))
            : std::strtod(text.c_str(), &end);
        return end && *end == '\0' && std::isfinite(number) ? std::optional<double>(number) : std::nullopt;
    }

    bool isPlayerStart(const Thing& thing) const
    {
        const std::string type = text::lowerAscii(value(thing, "type"));
        return type.empty() ? text::lowerAscii(thing.name) == "walkplayer" : type == "player";
    }

    bool standsIn(const Thing& thing) const
    {
        return isSector(thing.sector) && sectorContainsPoint(roomAt(thing.sector), thing.x, thing.y, thing.z);
    }

    void findStarts()
    {
        bool isUnknown = false;
        for ( std::size_t i = 0; i < level_.things.size(); ++i )
        {
            const Thing& thing = level_.things[i];
            if ( !isPlayerStart(thing) )
            {
                continue;
            }
            const auto index = static_cast<std::int32_t>(i);
            ++report_.playerStarts;
            if ( standsIn(thing) )
            {
                starts_.push_back(thing.sector);
            }
            else
            {
                add("startOutside", RideSeverity::Error, "This player start is outside the room it belongs to.", placeOf(index, thing));
            }
            const auto flags = parsedNumber(value(thing, "physflags"));
            if ( !flags )
            {
                isUnknown = true;
                continue;
            }
            // swp_ride.cog refuses a rider without gravity, surface thrust and ground hugging, or one who flies or swims.
            constexpr std::uint32_t kNeeded = 0x43u;
            constexpr std::uint32_t kRefused = 0x2080u;
            const auto bits = static_cast<std::uint32_t>(static_cast<std::int64_t>(*flags));
            const std::uint32_t missing = kNeeded & ~bits;
            const std::uint32_t extra = kRefused & bits;
            if ( missing != 0 || extra != 0 )
            {
                add("riderCannotMount", RideSeverity::Error,
                    "Players cannot get on the swoop: their template's physflags are " + hexNumber(bits)
                        + (missing != 0 ? ", without " + hexNumber(missing) : std::string{})
                        + (extra != 0 ? ", with " + hexNumber(extra) : std::string{})
                        + ". The swoop needs 0x43 and refuses 0x2080.",
                    placeOf(index, thing));
            }
        }
        if ( isUnknown )
        {
            report_.notChecked.emplace_back("Whether players can get on was not checked: the walkplayer template is not known. "
                                            "Give the game's resources or a template file.");
        }
        if ( report_.playerStarts == 0 )
        {
            report_.notChecked.emplace_back(options_.route.empty()
                ? "The level has no player start, so every room was judged as if players could get there."
                : "The level has no player start, so its rooms were judged from the route alone.");
        }
    }

    /** Every room a player can get to on foot. */
    void spreadFromStarts()
    {
        std::vector<std::int32_t> pending = starts_;
        if ( pending.empty() )
        {
            for ( const Station& station : route_ )
            {
                if ( station.sector >= 0 )
                {
                    pending.push_back(station.sector);
                }
            }
        }
        for ( std::size_t sector = 0; route_.empty() && report_.playerStarts == 0 && sector < level_.sectors.size(); ++sector )
        {
            if ( const auto index = static_cast<std::int32_t>(sector); !sectorIsLookedInto(level_, index) )
            {
                pending.push_back(index);
            }
        }
        reachable_.assign(level_.sectors.size(), false);
        while ( !pending.empty() )
        {
            const std::int32_t sector = pending.back();
            pending.pop_back();
            if ( reachable_[static_cast<std::size_t>(sector)] )
            {
                continue;
            }
            reachable_[static_cast<std::size_t>(sector)] = true;
            ++report_.reachableSectors;
            for ( const Surface& surface : roomAt(sector).surfaces )
            {
                if ( hasFarSide(surface) && letsPlayersMove(surface) )
                {
                    pending.push_back(surface.adjoin->sector);
                }
            }
        }
    }

    // ---- rooms -----------------------------------------------------------------------------------------------

    void addPassage(const SurfaceRef face, const Passage passage, const bool isOnRoute)
    {
        switch ( passage )
        {
            case Passage::MarkedSolid:
                add("openingMarkedSolid", isOnRoute ? RideSeverity::Error : RideSeverity::Warning,
                    "This opening carries the collision flag (0x4). Players walk through it, but the swoop takes it for a wall. "
                    "Clear the flag on both sides.",
                    placeOf(face));
                break;
            case Passage::Underwater:
                add("openingUnderwater", RideSeverity::Error,
                    "The route goes under water here, and the swoop does not enter water.", placeOf(face));
                break;
            case Passage::Closed:
                add("openingClosed", RideSeverity::Error,
                    "The route goes through this opening, but it does not let players through. It needs the Move adjoin flag and "
                    "must not have No player move.",
                    placeOf(face));
                break;
            case Passage::Hole:
                add("faceWithoutCollision", RideSeverity::Error,
                    "Nothing stops players at this face: it has no collision flag (0x4), so they leave the level. "
                    "The swoop also asks such a face for its far side, which can crash the game.",
                    placeOf(face));
                break;
            case Passage::Open:
            case Passage::Wall:
                break;
        }
    }

    void checkRooms()
    {
        for ( std::size_t sector = 0; sector < level_.sectors.size(); ++sector )
        {
            if ( !reachable_[sector] )
            {
                continue;
            }
            const Sector& room = level_.sectors[sector];
            for ( std::size_t surface = 0; surface < room.surfaces.size(); ++surface )
            {
                const SurfaceRef ref{ static_cast<std::int32_t>(sector), static_cast<std::int32_t>(surface) };
                checkFace(room, room.surfaces[surface], ref);
            }
        }
    }

    void checkFace(const Sector& room, const Surface& surface, const SurfaceRef ref)
    {
        const Passage passage = passageAt(ref);
        // Swoops do not go under water, and there players swim.
        const bool isDry = (room.flags & SECF_Underwater) == 0;
        if ( passage == Passage::Hole || (passage == Passage::MarkedSolid && isDry) )
        {
            addPassage(ref, passage, false);
        }
        if ( passage == Passage::Wall && isDry && surface.normal.z > kFlatNormalZ && (surface.surfaceFlags & SF_Floor) == 0
            && isUsable(room, surface) )
        {
            addFloorNotMarked(ref, false);
        }
        if ( !hasFarSide(surface) || !letsPlayersMove(surface) )
        {
            return;
        }
        if ( standalone_.contains(ref) )
        {
            add("windowLetsPlayersOut", RideSeverity::Error,
                "Players can leave through this window into a room that has no way back. Set its No player move adjoin flag.",
                placeOf(ref));
        }
        else if ( !letsPlayersMove(surfaceAt(*surface.adjoin)) )
        {
            add("oneWayOpening", RideSeverity::Advisory, "This opening lets players through in one direction only.", placeOf(ref));
        }
    }

    void addFloorNotMarked(const SurfaceRef face, const bool isUphill)
    {
        add("floorNotMarked", isUphill ? RideSeverity::Error : RideSeverity::Warning,
            isUphill ? "The route climbs this ground, but it lacks the floor flag (0x1), so the swoop cannot go up it."
                     : "This ground lacks the floor flag (0x1). The swoop crosses it on the level, but nobody can stand on it.",
            placeOf(face));
    }

    // ---- vehicles and templates ------------------------------------------------------------------------------

    std::vector<std::int32_t> parkedVehicles() const
    {
        if ( !options_.vehicles.empty() )
        {
            return options_.vehicles;
        }
        std::vector<std::int32_t> out;
        for ( const Cog& cog : level_.cogs )
        {
            const auto isParameter = [](const CogValue& candidate) { return !candidate.local; };
            const auto bike = std::find_if(cog.values.begin(), cog.values.end(), isParameter);
            if ( text::lowerAscii(cog.name) != "swp_ride.cog" || bike == cog.values.end() )
            {
                continue;
            }
            // Without the script's own text the value stays the number that the level file holds.
            const auto index = bike->type == ValueType::ptr ? std::optional<double>(bike->intValue) : parsedNumber(bike->asString());
            out.push_back(index ? static_cast<std::int32_t>(*index) : -1);
        }
        return out;
    }

    void checkVehicles()
    {
        for ( const std::int32_t index : parkedVehicles() )
        {
            ++report_.vehicles;
            if ( index < 0 || static_cast<std::size_t>(index) >= level_.things.size() )
            {
                add("vehicleMissing", RideSeverity::Error, "A swoop script names a thing that the level does not have.",
                    { -1, -1, index, {} });
                continue;
            }
            const Thing& bike = level_.things[static_cast<std::size_t>(index)];
            if ( !standsIn(bike) )
            {
                add("vehicleOutside", RideSeverity::Error, "This swoop is outside the room it belongs to.", placeOf(index, bike));
                continue;
            }
            const TVector position{ bike.x, bike.y, bike.z };
            const Ground ground = groundBelow(bike.sector, position);
            if ( !ground.found || position.z - ground.z > 0.6 )
            {
                add("vehicleOffGround", RideSeverity::Warning, "There is no ground just below this swoop.", placeOf(index, bike));
                continue;
            }
            const double yaw = bike.yaw * std::numbers::pi / 180.0;
            const TVector ahead{ -std::sin(yaw), std::cos(yaw), 0.0 };
            const TVector right{ ahead.y, -ahead.x, 0.0 };
            const RideVehicle& size = options_.vehicle;
            if ( std::abs(position.z - ground.z - kStandingHeight) > size.mountTolerance + kSkin )
            {
                add("vehicleNotLevel", RideSeverity::Warning,
                    "Nobody can mount this swoop: its middle has to be " + shortNumber(kStandingHeight - size.mountTolerance) + " to "
                        + shortNumber(kStandingHeight + size.mountTolerance) + " above the ground, level with a standing rider's.",
                    placeOf(index, bike));
            }
            const Station middle = lifted(bike.sector, position, std::max(position.z, ground.z + size.stepUp));
            for ( const TVector& reach : { ahead * size.nose, ahead * -size.tail, right * size.halfWidth, right * -size.halfWidth } )
            {
                const Stop stop = move(middle.sector, middle.point, middle.point + reach, onlyOpen);
                // A slope that the swoop can ride up is ground, not a wall.
                const bool isGround = stop.face.surface >= 0 && surfaceAt(stop.face).normal.z > kGroundNormalZ;
                if ( !stop.arrived && !isGround )
                {
                    add("vehicleInWall", RideSeverity::Warning, "This swoop is parked inside a wall or against one.", placeOf(index, bike));
                    break;
                }
            }
            if ( !starts_.empty() && !reachable_[static_cast<std::size_t>(bike.sector)] )
            {
                add("vehicleOutOfReach", RideSeverity::Warning, "Players cannot get to this swoop from any start.", placeOf(index, bike));
            }
        }
    }

    void checkTemplates()
    {
        if ( !options_.templates )
        {
            report_.notChecked.emplace_back(
                "Whether the game knows every thing's template was not checked. Give the game's resources or a template file.");
            return;
        }
        std::set<std::string> known;
        for ( const ThingTemplate& tpl : level_.templates )
        {
            known.insert(text::lowerAscii(tpl.name));
        }
        for ( std::size_t i = 0; i < level_.things.size(); ++i )
        {
            const Thing& thing = level_.things[i];
            const std::string& name = thing.templateName.empty() ? thing.name : thing.templateName;
            if ( !known.contains(text::lowerAscii(name)) && !options_.templates->find(name) )
            {
                add("templateMissing", RideSeverity::Warning,
                    "No template named \"" + name + "\" exists. OpenJKDF2 leaves such a thing out; the original game does not check.",
                    placeOf(static_cast<std::int32_t>(i), thing));
            }
        }
    }

    // ---- the route -------------------------------------------------------------------------------------------

    void locateRoute()
    {
        for ( const TVector& point : options_.route )
        {
            const bool isFinite = std::isfinite(point.x) && std::isfinite(point.y) && std::isfinite(point.z)
                && std::max({ std::abs(point.x), std::abs(point.y), std::abs(point.z) }) <= kMaxCoordinate;
            route_.push_back({ isFinite ? levelFindSectorForXYZ(level_, point.x, point.y, point.z) : -1, point });
        }
    }

    /** The point where a route crosses an opening: the middle of its width, a little above its lowest edge. */
    TVector crossingPoint(const SurfaceRef face) const
    {
        const Sector& room = roomAt(face.sector);
        const Surface& surface = surfaceAt(face);
        double low = std::numeric_limits<double>::infinity();
        double high = -low;
        for ( std::size_t i = 0; i < surface.vertices.size(); ++i )
        {
            low = std::min(low, corner(room, surface, i).z);
            high = std::max(high, corner(room, surface, i).z);
        }
        const double level = low + std::min(options_.vehicle.stepUp, 0.5 * (high - low));
        std::vector<TVector> cut;
        for ( std::size_t i = 0; i < surface.vertices.size(); ++i )
        {
            const TVector a = corner(room, surface, i);
            const TVector b = corner(room, surface, i + 1);
            if ( (a.z <= level) != (b.z <= level) )
            {
                cut.push_back(a + (b - a) * ((level - a.z) / (b.z - a.z)));
            }
        }
        return cut.size() < 2 ? placeOf(face).position : (cut.front() + cut.back()) * 0.5;
    }

    /** True for an opening that is meant to be passed: a player gets through it from this side or from the other. */
    bool isMeantToPass(const SurfaceRef face, const Passage passage) const
    {
        return passage == Passage::Open || passage == Passage::MarkedSolid
            || (passage == Passage::Closed && letsPlayersMove(surfaceAt(*surfaceAt(face).adjoin)));
    }

    /** The shortest way through openings. A window onto a shared far face is never part of one. */
    Way findWay(const Station& from, const Station& to, const bool alsoClosed) const
    {
        struct Visit
        {
            double cost{ std::numeric_limits<double>::infinity() };
            SurfaceRef through{};
            TVector point{};
        };
        std::vector<Visit> best(level_.sectors.size());
        using Entry = std::pair<double, std::int32_t>;
        std::priority_queue<Entry, std::vector<Entry>, std::greater<>> pending;
        best[static_cast<std::size_t>(from.sector)] = { 0.0, {}, from.point };
        pending.emplace(0.0, from.sector);
        while ( !pending.empty() )
        {
            const auto [cost, sector] = pending.top();
            pending.pop();
            const Visit here = best[static_cast<std::size_t>(sector)];
            if ( cost > here.cost )
            {
                continue;
            }
            if ( sector == to.sector )
            {
                break;
            }
            const Sector& room = roomAt(sector);
            for ( std::size_t i = 0; i < room.surfaces.size(); ++i )
            {
                const SurfaceRef face{ sector, static_cast<std::int32_t>(i) };
                const Surface& surface = room.surfaces[i];
                if ( !hasFarSide(surface) || !isUsable(room, surface) || standalone_.contains(face)
                    || !(alsoClosed || isMeantToPass(face, passageAt(face))) )
                {
                    continue;
                }
                const TVector point = crossingPoint(face);
                const std::int32_t next = surface.adjoin->sector;
                const double total = cost + (point - here.point).length()
                    + (next == to.sector ? (to.point - point).length() : 0.0);
                if ( total < best[static_cast<std::size_t>(next)].cost )
                {
                    best[static_cast<std::size_t>(next)] = { total, face, point };
                    pending.emplace(total, next);
                }
            }
        }
        Way out{};
        out.found = std::isfinite(best[static_cast<std::size_t>(to.sector)].cost);
        for ( std::int32_t sector = to.sector; out.found && sector != from.sector; )
        {
            const SurfaceRef through = best[static_cast<std::size_t>(sector)].through;
            out.openings.push_back(through);
            sector = through.sector;
        }
        std::reverse(out.openings.begin(), out.openings.end());
        return out;
    }

    void checkRoute()
    {
        report_.routeChecked = !route_.empty();
        report_.routeMinWidth = std::numeric_limits<double>::infinity();
        report_.routeMinHeadroom = std::numeric_limits<double>::infinity();
        if ( route_.empty() )
        {
            report_.notChecked.emplace_back("No route was given, so whether a lap can be ridden was not checked.");
            return;
        }
        routeIsWhole_ = true;
        for ( std::size_t i = 0; i < route_.size(); ++i )
        {
            if ( route_[i].sector < 0 )
            {
                routeIsWhole_ = false;
                RideExample place{};
                place.position = route_[i].point;
                add("routePointOutside", RideSeverity::Error,
                    "Route point " + std::to_string(i + 1) + " lies in no room of the level.", place);
            }
        }
        const std::size_t legs = options_.closed && route_.size() > 1 ? route_.size() : route_.size() - 1;
        for ( std::size_t i = 0; i < legs; ++i )
        {
            const Station& from = route_[i];
            const Station& to = route_[(i + 1) % route_.size()];
            if ( from.sector >= 0 && to.sector >= 0 )
            {
                checkLeg(i, from, to);
            }
        }
        report_.routeComplete = routeIsWhole_;
        if ( report_.routeSamples >= kMaxSamples )
        {
            report_.routeComplete = false;
            report_.notChecked.emplace_back("The route is too long to check whole; its last part was left out.");
        }
    }

    void checkLeg(const std::size_t leg, const Station& from, const Station& to)
    {
        // Points close together on a road need no search. The straight line is tried first, without a word.
        const std::vector<Station> straight{ from, to };
        if ( ride(straight, false) )
        {
            (void)ride(straight, true);
            return;
        }
        Way way = findWay(from, to, false);
        if ( !way.found )
        {
            way = findWay(from, to, true);
        }
        if ( !way.found )
        {
            routeIsWhole_ = false;
            RideExample place{ from.sector, -1, -1, from.point };
            const bool isLast = leg + 1 == route_.size();
            add("noWay", RideSeverity::Error,
                "No openings lead from route point " + std::to_string(leg + 1) + " to point " + std::to_string(isLast ? 1 : leg + 2)
                    + ".",
                place);
            return;
        }
        std::vector<Station> stations{ from };
        for ( const SurfaceRef face : way.openings )
        {
            if ( const Passage passage = passageAt(face); passage != Passage::Open )
            {
                routeIsWhole_ = false;
                addPassage(face, passage, true);
            }
            stations.push_back({ surfaceAt(face).adjoin->sector, crossingPoint(face) });
        }
        stations.push_back(to);
        (void)ride(stations, true);
    }

    /**
     * Rides from station to station in short steps, following the ground. A
     * station's room is the one behind its opening. Returns whether the way was
     * free; with `isRecorded` the faults and measures go into the report, and
     * after a fault the ride goes on at the next station.
     */
    bool ride(const std::vector<Station>& stations, const bool isRecorded)
    {
        const auto passes = [isRecorded](const SurfaceRef face, const Passage passage)
        {
            // A recorded ride has its bad openings reported already.
            return passage == Passage::Open
                || (isRecorded && face.surface >= 0 && passage != Passage::Wall && passage != Passage::Hole);
        };
        bool isFree = true;
        std::int32_t sector = stations.front().sector;
        TVector here = stations.front().point;
        Ground ground = settle(sector, here, isRecorded, isFree);
        // A route may have points in the air, so a jump can start on one leg and land on another.
        std::optional<TakeOff> takeOff = takeOff_;
        double travelled = travelled_;
        for ( std::size_t next = 1; next < stations.size(); ++next )
        {
            const TVector start = here;
            const TVector across{ stations[next].point.x - start.x, stations[next].point.y - start.y, 0.0 };
            const double distance = across.length();
            const auto steps = static_cast<std::size_t>(std::ceil(distance / kStep));
            const TVector ahead = distance > kSkin ? across * (1.0 / distance) : TVector{};
            bool isStopped = false;
            for ( std::size_t step = 1; step <= steps && !isStopped && report_.routeSamples < kMaxSamples; ++step )
            {
                const double done = distance * static_cast<double>(step) / static_cast<double>(steps);
                const TVector target{ start.x + ahead.x * done, start.y + ahead.y * done, 0.0 };
                const double slope = ground.found && ground.normal.z > kGroundNormalZ
                    ? -(ground.normal.x * (target.x - here.x) + ground.normal.y * (target.y - here.y)) / ground.normal.z
                    : 0.0;
                const Station from = lifted(sector, here, here.z + options_.vehicle.stepUp + kHover);
                const TVector to{ target.x, target.y, from.point.z + slope };
                double expected = here.z + slope;
                Stop stop = move(from.sector, from.point, to, passes);
                if ( !stop.arrived )
                {
                    const auto ledge = wayOver(stop, from, to);
                    if ( !ledge || !takeOff || !takeOff->carries(ahead, travelled) || ledge->top > takeOff->z + options_.vehicle.stepUp )
                    {
                        isFree = false;
                        isStopped = true;
                        if ( isRecorded )
                        {
                            addObstacle(stop, ledge, here.z);
                        }
                        break;
                    }
                    if ( isRecorded )
                    {
                        addJump(stop, *takeOff, ledge->top, travelled);
                    }
                    stop = ledge->beyond;
                    expected = ledge->top;
                }
                travelled += distance / static_cast<double>(steps);
                sector = stop.sector;
                here = stop.point;
                const Ground below = settle(sector, here, isRecorded, isFree);
                if ( below.found && expected - below.z > options_.vehicle.stepUp
                    && (!takeOff || !takeOff->carries(ahead, travelled) || expected > takeOff->z) )
                {
                    takeOff = TakeOff{ expected, travelled, ahead };
                }
                if ( isRecorded )
                {
                    if ( below.found )
                    {
                        checkGround(below, ahead, expected);
                    }
                    measure(sector, here, ahead);
                    report_.routeLength += distance / static_cast<double>(steps);
                    ++report_.routeSamples;
                }
                if ( below.found )
                {
                    ground = below;
                }
                else
                {
                    here.z = expected;
                    ground = {};
                }
            }
            if ( isStopped && !isRecorded )
            {
                return false;
            }
            if ( isStopped || steps == 0 )
            {
                sector = stations[next].sector;
                here = stations[next].point;
                ground = settle(sector, here, false, isFree);
                takeOff.reset();
            }
        }
        if ( isRecorded )
        {
            takeOff_ = takeOff;
            travelled_ = travelled;
        }
        return isFree && endsAt(sector, here, stations.back());
    }

    /** A straight line may end at the same place on the plan, but on another storey. */
    bool endsAt(const std::int32_t sector, const TVector& ground, const Station& station) const
    {
        const Ground below = groundBelow(station.sector, station.point);
        return below.found && below.face.sector == sector && std::abs(below.z - ground.z) <= options_.vehicle.stepUp;
    }

    /** Raises a point to a height, through openings but not through a ceiling. The room there may be another. */
    Station lifted(const std::int32_t sector, const TVector& point, const double z) const
    {
        const Stop stop = move(sector, point, { point.x, point.y, z }, onlyOpen);
        return { stop.sector, stop.arrived ? stop.point : TVector{ point.x, point.y, std::max(point.z, stop.point.z - 1.0e-3) } };
    }

    /** Puts a point on the ground below it, which may lie in another room. Leaves it where it is when there is none. */
    Ground settle(std::int32_t& sector, TVector& point, const bool isRecorded, bool& isFree)
    {
        const Ground ground = groundBelow(sector, point);
        if ( ground.found && ground.passage != Passage::Hole )
        {
            sector = ground.face.sector;
            point.z = ground.z;
            return ground;
        }
        isFree = false;
        if ( isRecorded )
        {
            routeIsWhole_ = false;
            if ( ground.found )
            {
                addPassage(ground.face, Passage::Hole, true);
            }
            else
            {
                addForRoom("noGround", RideSeverity::Error, "There is no ground below the route here.", { sector, -1, -1, point });
            }
        }
        return {};
    }

    double topOf(const SurfaceRef face) const
    {
        const Sector& room = roomAt(face.sector);
        const Surface& surface = surfaceAt(face);
        double top = -std::numeric_limits<double>::infinity();
        for ( std::size_t i = 0; i < surface.vertices.size(); ++i )
        {
            top = std::max(top, corner(room, surface, i).z);
        }
        return top;
    }

    /** The way over the wall that stopped a step, if there is one. The wall may consist of several faces. */
    std::optional<Ledge> wayOver(const Stop& stop, const Station& from, const TVector& to) const
    {
        SurfaceRef face = stop.face;
        double top = -std::numeric_limits<double>::infinity();
        while ( face.surface >= 0 && topOf(face) > top + kSkin )
        {
            top = topOf(face);
            const double over = top + 0.05;
            const Stop above = move(from.sector, from.point, { from.point.x, from.point.y, over }, onlyOpen);
            if ( !above.arrived )
            {
                return std::nullopt;
            }
            const Stop beyond = move(above.sector, above.point, { to.x, to.y, over }, onlyOpen);
            if ( beyond.arrived )
            {
                return Ledge{ top, beyond };
            }
            face = beyond.face;
        }
        return std::nullopt;
    }

    void addJump(const Stop& stop, const TakeOff& takeOff, const double landing, const double travelled)
    {
        RideExample place = placeOf(stop.face);
        place.position = { stop.point.x, stop.point.y, landing };
        const double rise = landing - takeOff.z;
        add("jump", RideSeverity::Warning,
            "The route jumps a gap here, " + shortNumber(travelled - takeOff.travelled + kStep) + " long, and lands "
                + shortNumber(std::abs(rise)) + (rise > 0.0 ? " higher" : " lower")
                + ". Whether a rider gets across depends on the speed: try it in the game.",
            place);
    }

    void addObstacle(const Stop& stop, const std::optional<Ledge>& ledge, const double groundZ)
    {
        routeIsWhole_ = false;
        RideExample place = stop.face.surface >= 0 ? placeOf(stop.face) : RideExample{ stop.sector, -1, -1, {} };
        place.position = stop.point;
        if ( stop.passage == Passage::Hole )
        {
            addPassage(stop.face, Passage::Hole, true);
            return;
        }
        if ( ledge )
        {
            add("ledge", RideSeverity::Error,
                "The route climbs a ledge " + shortNumber(ledge->top - groundZ) + " high here. The swoop climbs "
                    + shortNumber(options_.vehicle.stepUp) + " at most.",
                place);
        }
        else
        {
            add("wallInTheWay", RideSeverity::Error, "A wall stands across the route here.", place);
        }
    }

    void checkGround(const Ground& ground, const TVector& ahead, const double expectedZ)
    {
        const Surface& surface = surfaceAt(ground.face);
        if ( expectedZ - ground.z > kBigDrop )
        {
            RideExample place = placeOf(ground.face);
            add("bigDrop", RideSeverity::Warning,
                "The ground drops by " + shortNumber(expectedZ - ground.z) + " under the route here.", place);
        }
        if ( ground.passage == Passage::Underwater )
        {
            return;
        }
        if ( ground.normal.z <= kGroundNormalZ )
        {
            routeIsWhole_ = false;
            add("groundTooSteep", RideSeverity::Error, "The ground under the route is too steep here: the swoop takes it for a wall.",
                placeOf(ground.face));
        }
        else if ( (surface.surfaceFlags & SF_Floor) == 0 )
        {
            const bool isUphill = ground.normal.dot(ahead) < -1.0e-3;
            routeIsWhole_ = routeIsWhole_ && !isUphill;
            addFloorNotMarked(ground.face, isUphill);
        }
    }

    /** Free width and height at one place of the route, and whether the swoop can see all the rooms around it. */
    void measure(const std::int32_t sector, const TVector& ground, const TVector& ahead)
    {
        const RideVehicle& size = options_.vehicle;
        const Station middle = lifted(sector, ground, ground.z + size.stepUp + kHover);
        const TVector& body = middle.point;
        path_.push_back(ground);
        const RideExample place{ middle.sector, -1, -1, ground };

        const TVector up = move(middle.sector, body, body + TVector{ 0.0, 0.0, kLookAside }, onlyOpen).point;
        const double headroom = up.z - ground.z;
        report_.routeMinHeadroom = std::min(report_.routeMinHeadroom, headroom);
        if ( headroom < size.headroom )
        {
            routeIsWhole_ = false;
            addForRoom("lowCeiling", RideSeverity::Error,
                "The ceiling is only " + shortNumber(headroom) + " above the ground here. A rider needs "
                    + shortNumber(size.headroom) + ".",
                place);
        }

        if ( ahead.lengthSqr() > 0.5 )
        {
            const TVector right{ ahead.y * kLookAside, -ahead.x * kLookAside, 0.0 };
            const double width = (move(middle.sector, body, body + right, onlyOpen).point - body).length()
                + (move(middle.sector, body, body - right, onlyOpen).point - body).length();
            report_.routeMinWidth = std::min(report_.routeMinWidth, width);
            if ( width < 2.0 * size.halfWidth )
            {
                routeIsWhole_ = false;
                addForRoom("tooNarrow", RideSeverity::Error,
                    "The way is only " + shortNumber(width) + " wide here. The swoop needs " + shortNumber(2.0 * size.halfWidth) + ".",
                    place);
            }
        }

        if ( gathersTooManyRooms(middle.sector, body) )
        {
            addForRoom("tooManyRooms", RideSeverity::Advisory,
                "More than sixteen rooms lie within the swoop's reach here. It looks at no more than that, so it can miss walls or "
                "ground of the others. Make the rooms longer or merge some.",
                place);
        }
    }

    /** Gathers rooms as swp_aux.cog does and tells whether its list overflows. */
    bool gathersTooManyRooms(const std::int32_t sector, const TVector& position) const
    {
        const double reach = options_.vehicle.nose + kProbeReach;
        std::vector<std::int32_t> gathered{ sector };
        for ( std::size_t scan = 0; scan < gathered.size(); ++scan )
        {
            const Sector& room = roomAt(gathered[scan]);
            for ( std::size_t i = 0; i < room.surfaces.size(); ++i )
            {
                const Surface& surface = room.surfaces[i];
                if ( !isUsable(room, surface) || !hasFarSide(surface)
                    || passageAt({ gathered[scan], static_cast<std::int32_t>(i) }) != Passage::Open )
                {
                    continue;
                }
                const double distance = height(room, surface, position);
                const std::int32_t next = surface.adjoin->sector;
                if ( distance >= reach || distance <= -kProbeReach
                    || std::find(gathered.begin(), gathered.end(), next) != gathered.end() )
                {
                    continue;
                }
                if ( gathered.size() == kGatheredRooms )
                {
                    return true;
                }
                gathered.push_back(next);
            }
        }
        return false;
    }

    // ---- things on the route ---------------------------------------------------------------------------------

    void checkThingsOnRoute()
    {
        static constexpr std::array<std::string_view, 9> kPassing{ "player", "actor", "item", "weapon", "ghost", "corpse", "debris",
            "explosion", "particle" };
        std::size_t models = 0;
        for ( std::size_t i = 0; i < level_.things.size() && !path_.empty(); ++i )
        {
            const Thing& thing = level_.things[i];
            const std::string type = text::lowerAscii(value(thing, "type"));
            const double collide = parsedNumber(value(thing, "collide")).value_or(0.0);
            if ( collide == 0.0 || std::find(kPassing.begin(), kPassing.end(), type) != kPassing.end() )
            {
                continue;
            }
            const double size = parsedNumber(value(thing, "size")).value_or(0.0);
            const double radius = collide == 1.0 ? parsedNumber(value(thing, "movesize")).value_or(size) : size;
            const auto blocks = [&](const TVector& point)
            {
                const double x = point.x - thing.x;
                const double y = point.y - thing.y;
                const double reach = radius + options_.vehicle.halfWidth;
                return x * x + y * y < reach * reach && thing.z + radius > point.z + 0.05
                    && thing.z - radius < point.z + options_.vehicle.headroom;
            };
            if ( std::none_of(path_.begin(), path_.end(), blocks) )
            {
                continue;
            }
            if ( collide == 1.0 )
            {
                add("thingInTheWay", RideSeverity::Warning, "This solid thing stands on the route.",
                    placeOf(static_cast<std::int32_t>(i), thing));
            }
            else
            {
                ++models;
            }
        }
        if ( models > 0 )
        {
            report_.notChecked.emplace_back("Things that collide by their model's faces stand on or over the route: "
                + std::to_string(models) + ". Whether a rider fits past or under them was not checked.");
        }
    }

    const Level& level_;
    const RideAuditOptions& options_;
    StandaloneOpenings standalone_;
    RideAuditReport report_{};
    std::map<std::string, std::set<std::array<std::int32_t, 3>>> places_{};
    std::map<std::string, std::set<std::int32_t>> rooms_{};
    std::vector<std::int32_t> starts_{};
    std::vector<bool> reachable_{};
    std::vector<Station> route_{};
    std::vector<TVector> path_{};
    std::optional<TakeOff> takeOff_{};
    double travelled_{};
    bool routeIsWhole_{ false };
};

} // namespace

RideAuditReport levelAuditRide(const Level& level, const RideAuditOptions& options)
{
    return RideAudit(level, options).run();
}

} // namespace sed::level
