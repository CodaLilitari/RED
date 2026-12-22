#include "agent_player_view.hpp"

#include "agent_workspace.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace sed_agent
{
namespace
{

using sed::level::PlayerViewOptions;
using sed::level::PlayerViewReport;

[[noreturn]] void usage(const std::string& message)
{
    throw AgentError{ kExitUsage, "player-view-audit " + message, "playerViewInvalidRequest" };
}

/** Reads one of playerViewNumbers(), or gives its standard value. */
double number(const Json& request, const std::string_view name)
{
    const auto numbers = playerViewNumbers();
    const auto& rule = *std::find_if(
        numbers.begin(), numbers.end(), [&](const PlayerViewNumber& own) { return own.name == name; });
    const Json* value = request.find(name);
    if ( !value )
    {
        return rule.standard;
    }
    if ( value->type != Json::Type::Number || !(value->number >= rule.minimum && value->number <= rule.maximum)
        || (rule.whole && !value->isInteger()) )
    {
        usage(std::string("'") + rule.name + "' must be " + (rule.whole ? "a whole number" : "a number") + " from "
            + toJsonString(Json::makeNumber(rule.minimum)) + " to " + toJsonString(Json::makeNumber(rule.maximum)));
    }
    return value->number;
}

Json count(const std::size_t value)
{
    return Json::makeNumber(static_cast<double>(value));
}

/** Lengths and angles to four decimals, enough to stand on the spot. */
Json rounded(const double value)
{
    const double result = std::round(value * 1.0e4) / 1.0e4;
    return Json::makeNumber(result == 0.0 ? 0.0 : result);
}

Json point(const sed::TVector& at)
{
    Json result = Json::makeArray();
    result.array = { rounded(at.x), rounded(at.y), rounded(at.z) };
    return result;
}

/** Builds the report. Every list goes through here, so each is counted and cut the same way. */
class ReportWriter
{
public:
    ReportWriter(const sed::Level& level, const std::size_t limit) : level_(level), limit_(limit) {}

    template <class Row, class Write>
    void list(Json& into, const char* name, const std::vector<Row>& rows, Write&& write, const char* counted = nullptr)
    {
        Json shown = Json::makeArray();
        for ( std::size_t i = 0; i < std::min(limit_, rows.size()); ++i )
        {
            shown.array.push_back(write(rows[i]));
        }
        into.set(name, std::move(shown));
        counts_.set(counted ? counted : name, count(rows.size()));
        if ( rows.size() > limit_ )
        {
            truncated_.array.push_back(Json::makeString(counted ? counted : name));
        }
    }

    [[nodiscard]] Json templateOf(const std::int32_t thing) const
    {
        const auto& own = level_.things[static_cast<std::size_t>(thing)];
        return Json::makeString(own.templateName.empty() ? own.name : own.templateName);
    }

    [[nodiscard]] Json thingRow(const std::int32_t thing) const
    {
        Json row = Json::makeObject();
        row.set("thing", Json::makeNumber(thing));
        row.set("template", templateOf(thing));
        return row;
    }

    [[nodiscard]] std::size_t limit() const noexcept { return limit_; }
    [[nodiscard]] Json takeCounts() { return std::move(counts_); }
    [[nodiscard]] Json takeTruncated() { return std::move(truncated_); }

private:
    const sed::Level& level_;
    std::size_t limit_;
    Json counts_ = Json::makeObject();
    Json truncated_ = Json::makeArray();
};

/** Where to stand and look, in the form a snapshot request takes. */
Json camera(const sed::level::PlayerViewGap& gap)
{
    Json result = Json::makeObject();
    result.set("position", point(gap.eye));
    result.set("target", point(gap.target));
    return result;
}

Json settings(const PlayerViewOptions& options)
{
    Json result = Json::makeObject();
    result.set("climb", Json::makeNumber(options.climb));
    result.set("gapDepth", Json::makeNumber(options.gapDepth));
    result.set("gapDegrees", Json::makeNumber(options.gapDegrees));
    result.set("pickupSpacing", Json::makeNumber(options.pickupSpacing));
    result.set("maxPlaces", count(options.maxPlaces));
    return result;
}

Json reachJson(const sed::level::PlayerViewReach& reach)
{
    Json result = Json::makeObject();
    result.set("step", Json::makeNumber(reach.step));
    result.set("places", count(reach.places));
    result.set("eyes", count(reach.eyes));
    result.set("roomsWithFloor", count(reach.roomsWithFloor));
    result.set("roomsReached", count(reach.roomsReached));
    result.set("stoppedEarly", Json::makeBool(reach.stoppedEarly));
    return result;
}

} // namespace

PlayerViewRequest parsePlayerViewRequest(const Json& request, const sed::Level& level)
{
    constexpr std::array<std::string_view, 6> kOthers{ "schemaVersion", "inputSha256", "resourceRoots", "gobs",
        "templateSource", "alsoFrom" };
    const auto numbers = playerViewNumbers();
    for ( const auto& entry : request.object )
    {
        const auto named = [&](const std::string_view name) { return entry.first == name; };
        const bool known = std::any_of(kOthers.begin(), kOthers.end(), named)
            || std::any_of(numbers.begin(), numbers.end(),
                [&](const PlayerViewNumber& own) { return named(own.name); });
        if ( !known )
        {
            usage("request has an unknown field '" + entry.first + "'");
        }
    }

    PlayerViewRequest result{};
    PlayerViewOptions& options = result.options;
    options.step = number(request, "step");
    options.climb = number(request, "climb");
    options.gapDepth = number(request, "gapDepth");
    options.gapDegrees = number(request, "gapDegrees");
    options.pickupSpacing = number(request, "pickupSpacing");
    options.maxPlaces = static_cast<std::size_t>(number(request, "maxPlaces"));
    result.limit = static_cast<std::size_t>(number(request, "limit"));
    if ( const Json* from = request.find("alsoFrom") )
    {
        if ( from->type != Json::Type::Array || from->array.size() > kMaxPlayerViewStarts )
        {
            usage("'alsoFrom' must be a list of at most " + std::to_string(kMaxPlayerViewStarts) + " Thing indices");
        }
        for ( const Json& entry : from->array )
        {
            if ( entry.type != Json::Type::Number || !entry.isInteger()
                || !(entry.number >= 0.0 && entry.number < static_cast<double>(level.things.size())) )
            {
                usage("'alsoFrom' entries must be indices of Things in the level");
            }
            options.alsoFrom.push_back(static_cast<std::int32_t>(entry.number));
        }
    }
    return result;
}

Json playerViewReportJson(
    const PlayerViewReport& report, const sed::Level& level, const PlayerViewRequest& request)
{
    ReportWriter writer(level, request.limit);
    const auto thing = [&](const std::int32_t index) { return writer.thingRow(index); };
    const auto index = [](const std::int32_t value) { return Json::makeNumber(value); };
    Json out = Json::makeObject();
    out.set("settings", settings(request.options));
    out.set("reach", reachJson(report.reach));

    writer.list(out, "walkThrough", report.walkThrough,
        [&](const sed::level::PlayerViewWalkThrough& found)
        {
            Json row = Json::makeObject();
            if ( found.surface )
            {
                Json surface = Json::makeObject();
                surface.set("sector", Json::makeNumber(found.surface->sector));
                surface.set("surface", Json::makeNumber(found.surface->surface));
                row.set("surface", std::move(surface));
            }
            else
            {
                row = writer.thingRow(found.thing);
                row.set("model", Json::makeString(found.model));
                row.set("mesh", Json::makeNumber(found.mesh));
                row.set("face", Json::makeNumber(found.face));
            }
            row.set("material", Json::makeString(found.material));
            row.set("crossings", count(found.crossings));
            row.set("from", point(found.from));
            row.set("to", point(found.to));
            return row;
        });
    writer.list(out, "inside", report.inside,
        [&](const sed::level::PlayerViewInside& found)
        {
            Json row = writer.thingRow(found.thing);
            row.set("model", Json::makeString(found.model));
            row.set("eyes", count(found.eyes));
            row.set("eye", point(found.eye));
            return row;
        });
    writer.list(out, "gapModels", report.gapModels,
        [&](const sed::level::PlayerViewGapModel& found)
        {
            Json row = Json::makeObject();
            row.set("model", Json::makeString(found.model));
            row.set("faces", count(found.faces));
            row.set("degrees", rounded(found.degrees));
            row.set("thingCount", count(found.things.size()));
            Json things = Json::makeArray();
            for ( std::size_t i = 0; i < std::min(writer.limit(), found.things.size()); ++i )
            {
                things.array.push_back(Json::makeNumber(found.things[i]));
            }
            row.set("things", std::move(things));
            // Gaps come widest first, so the first of a model is its widest.
            const auto widest = std::find_if(report.gaps.begin(), report.gaps.end(),
                [&](const sed::level::PlayerViewGap& gap) { return gap.model == found.model; });
            if ( widest != report.gaps.end() )
            {
                row.set("camera", camera(*widest));
            }
            return row;
        });
    writer.list(out, "gaps", report.gaps,
        [&](const sed::level::PlayerViewGap& found)
        {
            Json row = writer.thingRow(found.thing);
            row.set("model", Json::makeString(found.model));
            row.set("mesh", Json::makeNumber(found.mesh));
            row.set("face", Json::makeNumber(found.face));
            row.set("material", Json::makeString(found.material));
            row.set("degrees", rounded(found.degrees));
            row.set("distance", rounded(found.distance));
            row.set("views", count(found.views));
            row.set("viewsTried", count(found.viewsTried));
            row.set("camera", camera(found));
            return row;
        });
    writer.list(out, "overlappingPickups", report.overlappingPickups,
        [&](const sed::level::PlayerViewPickupPair& found)
        {
            Json row = Json::makeObject();
            Json things = Json::makeArray();
            things.array = { Json::makeNumber(found.first), Json::makeNumber(found.second) };
            Json templates = Json::makeArray();
            templates.array = { writer.templateOf(found.first), writer.templateOf(found.second) };
            row.set("things", std::move(things));
            row.set("templates", std::move(templates));
            row.set("distance", rounded(found.distance));
            return row;
        });
    writer.list(out, "flatLit", report.flatLit,
        [&](const sed::level::PlayerViewFlatLight& found)
        {
            Json row = writer.thingRow(found.thing);
            row.set("model", Json::makeString(found.model));
            row.set("distance", rounded(found.distance));
            row.set("eye", point(found.eye));
            return row;
        });
    out.set("gouraudDistance", rounded(report.gouraudDistance));
    if ( level.kind == sed::ProjectType::MOTS )
    {
        Json light = Json::makeObject();
        writer.list(light, "archRecords", report.motsLight.archRecords, index, "motsArchRecords");
        writer.list(light, "doubleLit", report.motsLight.doubleLit, index, "motsDoubleLit");
        writer.list(light, "noDepthTest", report.motsLight.noDepthTest, index, "motsNoDepthTest");
        out.set("motsLight", std::move(light));
    }
    writer.list(out, "startsWithoutFloor", report.reach.startsWithoutFloor, thing);
    writer.list(out, "pickupsNotReached", report.reach.pickupsNotReached, thing);
    writer.list(out, "liftsRidden", report.reach.liftsRidden, thing);
    writer.list(out, "skipped", report.skipped,
        [&](const sed::level::PlayerViewSkipped& found)
        {
            Json row = writer.thingRow(found.thing);
            row.set("reason", Json::makeString(found.reason));
            row.set("name", Json::makeString(found.name));
            return row;
        });
    out.set("counts", writer.takeCounts());
    out.set("truncated", writer.takeTruncated());
    out.set("gameplayVerified", Json::makeBool(false));
    return out;
}

std::span<const PlayerViewNumber> playerViewNumbers()
{
    static const PlayerViewRequest standard{};
    static const std::array<PlayerViewNumber, 7> numbers{ {
        { "step", 0.02, 1.0, false, 0.0,
            "Distance between the places tried, in JKU. Leave it out for the finest that fits maxPlaces." },
        { "climb", 0.0, 8.0, false, standard.options.climb,
            "Highest ledge the player gets onto. Force Jump rises 0.72, 1.2, 1.8 and 2.5 at levels 1 to 4." },
        { "gapDepth", 0.0, 10.0, false, standard.options.gapDepth,
            "How far behind a face the game must draw nothing for it to count as a gap." },
        { "gapDegrees", 0.1, 180.0, false, standard.options.gapDegrees,
            "Gaps that never look wider than this are left out." },
        { "pickupSpacing", 0.0, 10.0, false, standard.options.pickupSpacing,
            "Pickups closer together than this share a spot. The original maps keep 0.05." },
        { "maxPlaces", 1000.0, 5'000'000.0, true, static_cast<double>(standard.options.maxPlaces),
            "Most places to try before stopping early." },
        { "limit", 1.0, 1000.0, true, static_cast<double>(standard.limit),
            "Most rows in any one list. Counts are always complete." },
    } };
    return numbers;
}

} // namespace sed_agent
