#pragma once

#include "agent_json.hpp"
#include "sed/level.hpp"
#include "sed/level/player_view_audit.hpp"

#include <cstddef>
#include <span>

namespace sed_agent
{

/** A player-view-audit request apart from its files. */
struct PlayerViewRequest
{
    sed::level::PlayerViewOptions options{};
    /** Most rows any one list shows. The counts are always complete. */
    std::size_t limit{ 20 };
};

/** Throws AgentError for an unknown field, a wrong type or a value out of range. */
PlayerViewRequest parsePlayerViewRequest(const Json& request, const sed::Level& level);

Json playerViewReportJson(
    const sed::level::PlayerViewReport& report, const sed::Level& level, const PlayerViewRequest& request);

/** A number a request may set, shared by the parser and `schema player-view-audit`. */
struct PlayerViewNumber
{
    const char* name;
    double minimum;
    double maximum;
    bool whole;
    /** 0 where leaving it out means something no number says. */
    double standard;
    const char* description;
};
std::span<const PlayerViewNumber> playerViewNumbers();
inline constexpr std::size_t kMaxPlayerViewStarts = 1024;

} // namespace sed_agent
