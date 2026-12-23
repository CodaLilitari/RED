#include "sed/level/thing_light_budget.hpp"

#include "sed/assets/tpl.hpp"
#include "sed/float_chars.hpp"
#include "sed/level.hpp"
#include "sed/level/geometry.hpp"
#include "sed/text.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <unordered_set>

namespace sed::level
{
namespace
{

// Thing flags the light list looks at (sithRender.c).
constexpr std::uint32_t kEmitsLight = 0x1;
constexpr std::uint32_t kDestroyed = 0x2;
constexpr auto kPassedOverInView = static_cast<std::uint32_t>(TF_INVISIBLE);
constexpr auto kDisabled = static_cast<std::uint32_t>(TF_DISABLED);
// Actor type flag: the headlight is on.
constexpr std::uint32_t kHeadlight = 0x4;

constexpr std::size_t kMaxTemplateDepth = 1000;

// A parameter's text as the level states it.
std::string textOf(const TplValue& value)
{
    return value.asString();
}

// The engine reads `light` and `lightintensity` with atof: the number the text begins with, or 0.
double leadingNumber(const std::string_view text) noexcept
{
    const std::string_view trimmed = text::trimView(text);
    const char* const first = trimmed.data();
    const char* const last = first + trimmed.size();
    const char* from = first;
    if ( from != last && *from == '+' )
    {
        ++from;
    }
    double parsed = 0.0;
    const auto result = sed::text::fromChars(from, last, parsed);
    return result.ec == std::errc{} && std::isfinite(parsed) ? parsed : 0.0;
}

// The engine reads flags with sscanf("%x"): hexadecimal digits, with or without 0x in front.
std::optional<std::uint32_t> leadingHex(const std::string_view text) noexcept
{
    std::string_view digits = text::trimView(text);
    if ( digits.size() >= 2 && digits[0] == '0' && (digits[1] == 'x' || digits[1] == 'X') )
    {
        digits.remove_prefix(2);
    }
    std::uint64_t value = 0;
    std::size_t used = 0;
    for ( const char c : digits )
    {
        std::uint32_t digit = 0;
        if ( c >= '0' && c <= '9' )
        {
            digit = static_cast<std::uint32_t>(c - '0');
        }
        else if ( c >= 'a' && c <= 'f' )
        {
            digit = static_cast<std::uint32_t>(c - 'a') + 10;
        }
        else if ( c >= 'A' && c <= 'F' )
        {
            digit = static_cast<std::uint32_t>(c - 'A') + 10;
        }
        else
        {
            break;
        }
        value = std::min<std::uint64_t>((value << 4) | digit, 0xFFFFFFFFull);
        ++used;
    }
    return used == 0 ? std::nullopt : std::optional{ static_cast<std::uint32_t>(value) };
}

// What the light list reads of a Thing, as its parameters leave it.
struct LightState
{
    std::uint32_t flags{};
    double light{};
    bool actor{};
    std::uint32_t actorFlags{};
    double lightIntensity{};
};

// One parameter, applied the way sithThing_ParseArg applies it.
void apply(LightState& state, const TplValue& value)
{
    const std::string_view name = value.name;
    if ( text::iequalsAscii(name, "type") )
    {
        const std::string type = text::lowerAscii(text::trimView(textOf(value)));
        state.actor = type == "actor" || type == "player";
    }
    else if ( text::iequalsAscii(name, "thingflags") )
    {
        if ( const auto flags = leadingHex(textOf(value)) )
        {
            state.flags = *flags;
        }
    }
    else if ( text::iequalsAscii(name, "light") )
    {
        const double light = leadingNumber(textOf(value));
        if ( light >= 0.0 )
        {
            state.light = light;
            state.flags |= kEmitsLight;
        }
    }
    else if ( state.actor && text::iequalsAscii(name, "typeflags") )
    {
        if ( const auto flags = leadingHex(textOf(value)) )
        {
            state.actorFlags = *flags;
        }
    }
    else if ( state.actor && text::iequalsAscii(name, "lightintensity") )
    {
        state.lightIntensity = leadingNumber(textOf(value));
        state.flags |= kEmitsLight;
    }
}

class TemplateLookup
{
public:
    TemplateLookup(const Level& level, const assets::Templates* base) : base_(base)
    {
        for ( const ThingTemplate& row : level.templates )
        {
            // The engine keeps the first template of a name.
            own_.try_emplace(text::lowerAscii(row.name), &row);
        }
    }

    [[nodiscard]] const ThingTemplate* find(const std::string_view name) const
    {
        const auto it = own_.find(text::lowerAscii(name));
        if ( it != own_.end() )
        {
            return it->second;
        }
        return base_ ? base_->find(name) : nullptr;
    }

    // Root first. Nothing when a template is missing or the chain turns back on itself.
    [[nodiscard]] std::optional<std::vector<const ThingTemplate*>> chain(std::string_view leaf) const
    {
        std::vector<const ThingTemplate*> rows{};
        std::unordered_set<const ThingTemplate*> seen{};
        while ( rows.size() < kMaxTemplateDepth )
        {
            const ThingTemplate* row = find(leaf);
            if ( !row || !seen.insert(row).second )
            {
                return std::nullopt;
            }
            rows.push_back(row);
            if ( row->parent.empty() || text::iequalsAscii(row->parent, "none") )
            {
                std::reverse(rows.begin(), rows.end());
                return rows;
            }
            leaf = row->parent;
        }
        return std::nullopt;
    }

private:
    std::map<std::string, const ThingTemplate*> own_{};
    const assets::Templates* base_{};
};

// A distance as the JKL writer prints it and the engine reads it back: two decimals.
double asStated(const double distance) noexcept
{
    std::array<char, 64> buffer{};
    const auto written = std::to_chars(buffer.data(), buffer.data() + buffer.size(), distance,
        std::chars_format::fixed, 2);
    double stated = distance;
    if ( written.ec == std::errc{} )
    {
        (void)sed::text::fromChars(buffer.data(), written.ptr, stated);
    }
    return stated;
}

bool hasVisibleAdjoin(const Level& level, const Surface& surface) noexcept
{
    return surface.adjoin && (surface.adjoinFlags & SAF_Visible) != 0 && surface.adjoin->sector >= 0
        && static_cast<std::size_t>(surface.adjoin->sector) < level.sectors.size();
}

// The engine's list while it is filled.
class Gather
{
public:
    Gather(const ThingLightIndex& index, ThingLightFrame& frame) : index_(index), frame_(frame) {}

    void sector(const std::size_t sector, const bool inView)
    {
        if ( sector >= index_.bySector.size() )
        {
            return;
        }
        for ( const std::uint32_t at : index_.bySector[sector] )
        {
            const ThingLightSource& source = index_.sources[at];
            if ( inView && source.onlyFromNeighbours )
            {
                continue;
            }
            const std::size_t asked = source.slots();
            const std::size_t free = kThingLightSlots - std::min(taken_, kThingLightSlots);
            frame_.wanted += asked;
            frame_.wantedByNeighbours += inView ? 0 : asked;
            taken_ += asked;
            if ( free > 0 )
            {
                frame_.lit.push_back(source.thing);
            }
            else
            {
                frame_.unlit.push_back(source.thing);
            }
        }
    }

private:
    const ThingLightIndex& index_;
    ThingLightFrame& frame_;
    std::size_t taken_{};
};

} // namespace

ThingLightSources collectThingLightSources(const Level& level, const assets::Templates* templates)
{
    ThingLightSources out{};
    const TemplateLookup lookup(level, templates);
    // Many Things share a template: follow each chain once.
    std::map<std::string, std::optional<LightState>> known{};
    for ( std::size_t i = 0; i < level.things.size(); ++i )
    {
        const Thing& thing = level.things[i];
        // A Thing that is not exported is not in the game, and one outside every sector is in no sector's list.
        if ( (thing.editorFlags & EF_DoNotExport) != 0u || thing.sector < 0
            || static_cast<std::size_t>(thing.sector) >= level.sectors.size() )
        {
            continue;
        }
        const std::string_view templateName = !thing.templateName.empty() ? thing.templateName : thing.name;
        const std::string key = text::lowerAscii(templateName);
        auto found = known.find(key);
        if ( found == known.end() )
        {
            std::optional<LightState> state{};
            if ( const auto chain = lookup.chain(templateName) )
            {
                state.emplace();
                for ( const ThingTemplate* row : *chain )
                {
                    for ( const TplValue& value : row->values )
                    {
                        apply(*state, value);
                    }
                }
            }
            found = known.emplace(key, state).first;
        }
        if ( !found->second )
        {
            out.unresolved.push_back(static_cast<std::int32_t>(i));
            continue;
        }
        LightState state = *found->second;
        for ( const TplValue& value : thing.values )
        {
            apply(state, value);
        }
        if ( (state.flags & kEmitsLight) == 0 || (state.flags & (kDisabled | kDestroyed)) != 0 )
        {
            continue;
        }
        ThingLightSource source{};
        source.thing = static_cast<std::int32_t>(i);
        source.sector = thing.sector;
        source.light = state.light > 0.0 ? state.light : 0.0;
        source.headlight = state.actor && (state.actorFlags & kHeadlight) != 0 && state.lightIntensity > 0.0
            ? state.lightIntensity
            : 0.0;
        source.onlyFromNeighbours = (state.flags & kPassedOverInView) != 0;
        if ( source.slots() > 0 )
        {
            out.sources.push_back(source);
        }
    }
    return out;
}

ThingLightIndex buildThingLightIndex(const Level& level, const std::span<const ThingLightSource> sources)
{
    ThingLightIndex index{};
    index.sources.assign(sources.begin(), sources.end());
    index.bySector.resize(level.sectors.size());
    // A Thing that enters a sector goes to the front of the sector's list, so at level start the last one placed
    // is the first one the engine comes to.
    std::vector<std::uint32_t> order(index.sources.size());
    for ( std::size_t i = 0; i < order.size(); ++i )
    {
        order[i] = static_cast<std::uint32_t>(i);
    }
    std::stable_sort(order.begin(), order.end(), [&index](const std::uint32_t a, const std::uint32_t b)
    {
        return index.sources[a].thing > index.sources[b].thing;
    });
    for ( const std::uint32_t at : order )
    {
        const std::int32_t sector = index.sources[at].sector;
        if ( sector >= 0 && static_cast<std::size_t>(sector) < index.bySector.size() )
        {
            index.bySector[static_cast<std::size_t>(sector)].push_back(at);
        }
    }
    index.adjoinDistance.resize(level.sectors.size());
    for ( std::size_t i = 0; i < level.sectors.size(); ++i )
    {
        const Sector& sector = level.sectors[i];
        const TVector middle = sectorCalcCenter(sector);
        std::vector<double>& distances = index.adjoinDistance[i];
        distances.assign(sector.surfaces.size(), 0.0);
        for ( std::size_t s = 0; s < sector.surfaces.size(); ++s )
        {
            if ( sector.surfaces[s].adjoin )
            {
                distances[s] = asStated(
                    surfaceDistToPlaneAbs(sector, sector.surfaces[s], middle.x, middle.y, middle.z));
            }
        }
    }
    return index;
}

ThingLightFrame traceThingLights(const Level& level, const ThingLightIndex& index, const std::int32_t cameraSector,
    const TVector& eye, const double yawDegrees, const double pitchDegrees, const RenderCamera& camera,
    const std::size_t workLimit)
{
    ThingLightFrame out{};
    const RenderFrame frame = traceRenderFrame(level, cameraSector, eye, yawDegrees, pitchDegrees, camera, workLimit);
    out.complete = frame.complete;
    out.visibleSectors = frame.sectors.size();
    out.work = frame.work;

    Gather gather(index, out);
    std::vector<char> reached(level.sectors.size(), 0);
    for ( const std::int32_t sector : frame.sectors )
    {
        if ( sector >= 0 && static_cast<std::size_t>(sector) < reached.size() )
        {
            reached[static_cast<std::size_t>(sector)] = 1;
            gather.sector(static_cast<std::size_t>(sector), true);
        }
    }

    // sithRender_BuildVisibleSectorsThingList: from every listed sector, in order, into the sectors behind its
    // visible adjoins that the frame did not list, and on through theirs while the way stays short. The engine
    // does this by calling itself; the sectors still to finish are kept in a list here.
    const auto distanceAt = [&index](const std::size_t sector, const std::size_t surface)
    {
        return sector < index.adjoinDistance.size() && surface < index.adjoinDistance[sector].size()
            ? index.adjoinDistance[sector][surface]
            : 0.0;
    };
    struct Visit
    {
        std::size_t sector{};
        double distance{};
        double extra{};
        std::size_t nextSurface{};
    };
    std::vector<Visit> open{};
    const auto enter = [&](const std::size_t sector, const double distance, const double extra)
    {
        if ( reached[sector] )
        {
            return;
        }
        reached[sector] = 1;
        if ( distance < kThingLightNeighbourReach )
        {
            gather.sector(sector, false);
        }
        open.push_back({ sector, distance, extra, 0 });
    };
    for ( const std::int32_t listed : frame.sectors )
    {
        if ( listed < 0 || static_cast<std::size_t>(listed) >= level.sectors.size() )
        {
            continue;
        }
        const Sector& from = level.sectors[static_cast<std::size_t>(listed)];
        for ( std::size_t s = 0; s < from.surfaces.size(); ++s )
        {
            const Surface& surface = from.surfaces[s];
            if ( !hasVisibleAdjoin(level, surface) )
            {
                continue;
            }
            enter(static_cast<std::size_t>(surface.adjoin->sector), 0.0,
                distanceAt(static_cast<std::size_t>(listed), s));
            while ( !open.empty() )
            {
                Visit& visit = open.back();
                const Sector& sector = level.sectors[visit.sector];
                if ( visit.nextSurface >= sector.surfaces.size() )
                {
                    open.pop_back();
                    continue;
                }
                const std::size_t at = visit.nextSurface++;
                const Surface& onward = sector.surfaces[at];
                if ( !hasVisibleAdjoin(level, onward) )
                {
                    continue;
                }
                const auto next = static_cast<std::size_t>(onward.adjoin->sector);
                if ( reached[next] )
                {
                    continue;
                }
                const auto mirror = onward.adjoin->surface >= 0 ? static_cast<std::size_t>(onward.adjoin->surface) : 0;
                const double along = distanceAt(next, mirror) + distanceAt(visit.sector, at) + visit.extra
                    + visit.distance;
                if ( along < kThingLightNeighbourReach )
                {
                    // `enter` may move the list, so `visit` is not used after it.
                    enter(next, along, 0.0);
                }
            }
        }
    }
    return out;
}

ThingLightBudgetReport auditThingLightBudget(const Level& level, const ThingLightIndex& index,
    const std::span<const RenderViewpoint> viewpoints, const ThingLightBudgetOptions& options)
{
    constexpr std::size_t kNamedUnlit = 8;
    ThingLightBudgetReport report{};
    if ( options.yawSteps == 0 || options.pitchDegrees.empty() )
    {
        report.complete = false;
        return report;
    }
    std::size_t remaining = options.workLimit;
    for ( const RenderViewpoint& viewpoint : viewpoints )
    {
        if ( remaining == 0 )
        {
            report.complete = false;
            break;
        }
        ThingLightBudgetView view{};
        view.sector = viewpoint.sector;
        view.position = viewpoint.position;
        bool first = true;
        const auto trace = [&](const double yaw, const double pitch)
        {
            const ThingLightFrame frame = traceThingLights(level, index, viewpoint.sector, viewpoint.position, yaw,
                pitch, options.camera, std::min(remaining, options.frameWorkLimit));
            remaining -= std::min(remaining, frame.work);
            ++report.frames;
            view.complete = view.complete && frame.complete;
            if ( first || frame.wanted > view.wanted )
            {
                view.wanted = frame.wanted;
                view.wantedByNeighbours = frame.wantedByNeighbours;
                view.visibleSectors = frame.visibleSectors;
                view.yawDegrees = yaw;
                view.pitchDegrees = pitch;
                view.unlitCount = frame.unlit.size();
                view.unlit.assign(frame.unlit.begin(),
                    frame.unlit.begin() + static_cast<std::ptrdiff_t>(std::min(frame.unlit.size(), kNamedUnlit)));
            }
            first = false;
        };
        if ( viewpoint.heading )
        {
            trace(viewpoint.heading->yawDegrees, viewpoint.heading->pitchDegrees);
        }
        else
        {
            for ( const double pitch : options.pitchDegrees )
            {
                for ( std::size_t step = 0; step < options.yawSteps; ++step )
                {
                    if ( remaining == 0 )
                    {
                        view.complete = false;
                        break;
                    }
                    trace(360.0 * static_cast<double>(step) / static_cast<double>(options.yawSteps), pitch);
                }
            }
        }
        ++report.viewpoints;
        report.complete = report.complete && view.complete;
        if ( view.wanted > kThingLightSlots )
        {
            ++report.overLimit;
        }
        else if ( kThingLightSlots - view.wanted < options.reserve )
        {
            ++report.tight;
        }
        report.views.push_back(std::move(view));
    }
    std::stable_sort(report.views.begin(), report.views.end(),
        [](const ThingLightBudgetView& a, const ThingLightBudgetView& b)
        {
            return a.wanted != b.wanted ? a.wanted > b.wanted : a.sector < b.sector;
        });
    return report;
}

} // namespace sed::level
