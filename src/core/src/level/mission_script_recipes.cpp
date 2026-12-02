#include "sed/level/mission_script_recipes.hpp"

#include "sed/level/thing.hpp"
#include "sed/parse_frame.hpp"
#include "sed/text.hpp"
#include "sed/values.hpp"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <map>
#include <set>
#include <sstream>
#include <unordered_set>

namespace sed::level
{
namespace
{

std::string flexLit(const double v)
{
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(4) << v;
    std::string s = oss.str();
    if ( const auto dot = s.find('.'); dot != std::string::npos )
    {
        while ( s.size() > dot + 2u && s.back() == '0' )
        {
            s.pop_back();
        }
    }
    if ( s == "-0.0" )
    {
        s = "0.0";
    }
    return s;
}

CogValue makeLinkVal(const std::string& name, const CogType ct, const std::int32_t idx)
{
    CogValue cv{};
    cv.name = name;
    cv.cogType = ct;
    cv.type = ValueType::ptr;
    cv.intValue = idx;
    cv.stringValue = std::to_string(idx);
    return cv;
}

CogValue makeIntVal(const std::string& name, const std::int32_t v)
{
    CogValue cv{};
    cv.name = name;
    cv.cogType = CogType::int_;
    cv.type = ValueType::integer;
    cv.intValue = v;
    cv.stringValue = std::to_string(v);
    return cv;
}

CogValue makeFlexVal(const std::string& name, const double v)
{
    CogValue cv{};
    cv.name = name;
    cv.cogType = CogType::float_;
    cv.type = ValueType::floating;
    cv.floatValue = v;
    cv.stringValue = flexLit(v);
    return cv;
}

std::map<std::pair<std::int32_t, std::int32_t>, std::int32_t> buildGlobalSurfaceMap(const Level& level)
{
    std::map<std::pair<std::int32_t, std::int32_t>, std::int32_t> out{};
    std::int32_t g = 0;
    for ( std::size_t s = 0; s < level.sectors.size(); ++s )
    {
        for ( std::size_t f = 0; f < level.sectors[s].surfaces.size(); ++f )
        {
            out.emplace(std::make_pair(static_cast<std::int32_t>(s), static_cast<std::int32_t>(f)), g++);
        }
    }
    return out;
}

void upsertStringTableEntry(assets::StringTableFile& table, const std::string& key, const std::string& value)
{
    for ( auto& entry : table.entries )
    {
        if ( sed::text::iequalsAscii(entry.key, key) )
        {
            entry.value = value;
            table.capacity = std::max<std::uint32_t>(table.capacity, static_cast<std::uint32_t>(table.entries.size()));
            return;
        }
    }
    table.entries.push_back(assets::StringTableEntry{
        .key = key,
        .numericValue = 0,
        .value = value,
    });
    table.capacity = std::max<std::uint32_t>(table.capacity, static_cast<std::uint32_t>(table.entries.size()));
}

std::string resolveThingField(
    const Level& level,
    const assets::Templates* const catalog,
    const Thing& th,
    const std::string_view fieldName)
{
    for ( const auto& v : th.values )
    {
        if ( sed::text::iequalsAscii(v.name, fieldName) )
        {
            return sed::text::trim(v.stringValue.empty() ? v.asString() : v.stringValue);
        }
    }
    std::string cur = th.templateName;
    for ( int depth = 0; depth < 32 && !cur.empty() && !sed::text::iequalsAscii(cur, "none"); ++depth )
    {
        const ThingTemplate* tpl = nullptr;
        for ( const auto& lt : level.templates )
        {
            if ( sed::text::iequalsAscii(lt.name, cur) )
            {
                tpl = &lt;
                break;
            }
        }
        if ( !tpl && catalog )
        {
            tpl = catalog->find(cur);
        }
        if ( !tpl )
        {
            break;
        }
        for ( const auto& v : tpl->values )
        {
            if ( sed::text::iequalsAscii(v.name, fieldName) )
            {
                return sed::text::trim(v.stringValue.empty() ? v.asString() : v.stringValue);
            }
        }
        cur = tpl->parent;
    }
    return {};
}

bool hasPrerequisiteCycle(const std::vector<MissionGoalSpec>& goals)
{
    const std::size_t n = goals.size();
    std::vector<int> color(n, 0); // 0 = unvisited, 1 = visiting, 2 = done
    auto dfs = [&](auto& self, const std::size_t u) -> bool {
        color[u] = 1;
        const std::uint32_t mask = goals[u].prerequisiteGoalMask;
        for ( std::size_t v = 0; v < n; ++v )
        {
            if ( (mask & (1u << v)) == 0u )
            {
                continue;
            }
            if ( v == u || color[v] == 1 )
            {
                return true;
            }
            if ( color[v] == 0 && self(self, v) )
            {
                return true;
            }
        }
        color[u] = 2;
        return false;
    };
    for ( std::size_t i = 0; i < n; ++i )
    {
        if ( color[i] == 0 && dfs(dfs, i) )
        {
            return true;
        }
    }
    return false;
}

} // namespace

std::string formatPaddedUniKey(const std::string_view prefix, const std::int32_t id)
{
    std::ostringstream oss;
    oss << prefix;
    if ( id >= 0 && id < 100000 )
    {
        oss << std::setw(5) << std::setfill('0') << id;
    }
    else
    {
        oss << id;
    }
    return oss.str();
}

MissionGoalsReceipt authorMissionGoalsWithStrings(
    Level& level,
    assets::StringTableFile& cogStrings,
    const MissionGoalsRequest& request)
{
    MissionGoalsReceipt res{};
    const std::size_t nGoals = request.goals.size();
    if ( nGoals == 0u || nGoals > 16u )
    {
        res.errorCode = "invalidGoalCount";
        res.error = "MissionGoalsRequest must specify between 1 and 16 goals.";
        return res;
    }
    if ( request.goalBase < 0 )
    {
        res.errorCode = "invalidGoalBase";
        res.error = "goalBase must be non-negative.";
        return res;
    }

    const std::uint32_t validGoalBits = (nGoals == 32u) ? 0xFFFFFFFFu : ((1u << nGoals) - 1u);
    for ( std::size_t i = 0; i < nGoals; ++i )
    {
        if ( (request.goals[i].prerequisiteGoalMask & ~validGoalBits) != 0u )
        {
            res.errorCode = "invalidPrerequisiteMask";
            res.error = "Goal " + std::to_string(i) + " prerequisiteGoalMask references an out-of-range goal bit.";
            return res;
        }
    }
    if ( hasPrerequisiteCycle(request.goals) )
    {
        res.errorCode = "prerequisiteCycle";
        res.error = "Mission goal prerequisite graph contains a self-dependency or cycle.";
        return res;
    }

    const auto surfMap = buildGlobalSurfaceMap(level);

    std::int32_t globalExitSurf = -1;
    if ( request.exitSurface.has_value() )
    {
        const auto it = surfMap.find({ request.exitSurface->sector, request.exitSurface->surface });
        if ( it == surfMap.end() )
        {
            res.errorCode = "exitSurfaceOutOfRange";
            res.error = "exitSurface is outside the level's sector/surface bounds.";
            return res;
        }
        globalExitSurf = it->second;
    }

    // Validate all goal targets before mutating `level` or `cogStrings`.
    for ( std::size_t i = 0; i < nGoals; ++i )
    {
        const MissionGoalSpec& g = request.goals[i];
        switch ( g.triggerKind )
        {
        case MissionGoalTriggerKind::ReachSector:
            if ( g.targetIndex < 0 || static_cast<std::size_t>(g.targetIndex) >= level.sectors.size() )
            {
                res.errorCode = "targetOutOfRange";
                res.error = "Goal " + std::to_string(i) + " ReachSector index is out of range.";
                return res;
            }
            break;
        case MissionGoalTriggerKind::ActivateThing:
        case MissionGoalTriggerKind::PickupItem:
            if ( g.targetIndex < 0 || static_cast<std::size_t>(g.targetIndex) >= level.things.size() )
            {
                res.errorCode = "targetOutOfRange";
                res.error = "Goal " + std::to_string(i) + " Thing index is out of range.";
                return res;
            }
            break;
        case MissionGoalTriggerKind::ActivateSurface:
            if ( !surfMap.contains({ g.targetSurface.sector, g.targetSurface.surface }) )
            {
                res.errorCode = "targetOutOfRange";
                res.error = "Goal " + std::to_string(i) + " ActivateSurface is out of range.";
                return res;
            }
            break;
        case MissionGoalTriggerKind::KillActors:
            if ( g.actorTargets.empty() || g.actorTargets.size() > 8u )
            {
                res.errorCode = "invalidActorTargets";
                res.error = "Goal " + std::to_string(i) + " KillActors requires 1..8 actor Thing indices.";
                return res;
            }
            for ( const std::int32_t aIdx : g.actorTargets )
            {
                if ( aIdx < 0 || static_cast<std::size_t>(aIdx) >= level.things.size() )
                {
                    res.errorCode = "targetOutOfRange";
                    res.error = "Goal " + std::to_string(i) + " KillActors Thing index is out of range.";
                    return res;
                }
            }
            break;
        }
    }

    // BuildCOG script and PlacedCog / CogRuntimeBinding tables.
    const std::string fileName = request.scriptFileName.empty() ? "red_mission_goals.cog" : request.scriptFileName;
    const std::string soundName = request.accomplishSound.empty() ? "accomplish1.wav" : request.accomplishSound;
    Cog placed{};
    placed.name = fileName;
    std::vector<assets::CogRuntimeBinding> rtBindings{};

    bool hasEntered = false;
    bool hasActivated = false;
    bool hasKilled = false;
    bool hasTaken = false;
    for ( const auto& g : request.goals )
    {
        if ( g.triggerKind == MissionGoalTriggerKind::ReachSector ) hasEntered = true;
        if ( g.triggerKind == MissionGoalTriggerKind::ActivateThing
            || g.triggerKind == MissionGoalTriggerKind::ActivateSurface ) hasActivated = true;
        if ( g.triggerKind == MissionGoalTriggerKind::KillActors ) hasKilled = true;
        if ( g.triggerKind == MissionGoalTriggerKind::PickupItem ) hasTaken = true;
    }

    std::uint32_t mandatoryMask = 0u;
    for ( std::size_t i = 0; i < nGoals; ++i )
    {
        const bool isSecret = request.goals[i].secret || ((request.goals[i].initialFlags & kGoalFlagSecret) != 0u);
        if ( !isSecret )
        {
            mandatoryMask |= (1u << i);
        }
    }

    std::ostringstream src;
    src << "# " << fileName << "\n";
    src << "# Generated by RED authorMissionGoalsWithStrings (Goal! prerequisite & secret goals).\n\n";
    src << "symbols\n";
    src << "message startup\n";
    if ( hasEntered ) src << "message entered\n";
    if ( hasActivated ) src << "message activated\n";
    if ( hasKilled ) src << "message killed\n";
    if ( hasTaken )
    {
        src << "message taken\n";
        src << "message touched\n";
    }
    if ( globalExitSurf >= 0 ) src << "message crossed\n";

    src << "int goalbase=" << request.goalBase << "\n";
    placed.values.push_back(makeIntVal("goalbase", request.goalBase));
    rtBindings.push_back({ "goalbase", assets::CogRuntimeValue::ofInt(request.goalBase) });

    src << "int endwhendone=" << (request.endWhenMandatoryDone ? 1 : 0) << "\n";
    placed.values.push_back(makeIntVal("endwhendone", request.endWhenMandatoryDone ? 1 : 0));
    rtBindings.push_back({ "endwhendone", assets::CogRuntimeValue::ofInt(request.endWhenMandatoryDone ? 1 : 0) });

    // Link IDs:
    // ReachSector goal i -> 100 + i
    // ActivateThing/ActivateSurface goal i -> 200 + i
    // PickupItem goal i -> 300 + i
    // KillActors goal i, slot k -> 400 + i * 8 + k
    // Exit surface -> 900
    for ( std::size_t i = 0; i < nGoals; ++i )
    {
        const MissionGoalSpec& g = request.goals[i];
        const std::string suf = std::to_string(i);
        if ( g.triggerKind == MissionGoalTriggerKind::ReachSector )
        {
            const std::string sym = "reach_sec" + suf;
            src << "sector " << sym << " linkid=" << (100 + i) << " mask=0x400\n";
            placed.values.push_back(makeLinkVal(sym, CogType::sec, g.targetIndex));
            rtBindings.push_back({ sym, assets::CogRuntimeValue::ofInt(g.targetIndex) });
        }
        else if ( g.triggerKind == MissionGoalTriggerKind::ActivateThing )
        {
            const std::string sym = "act_thg" + suf;
            src << "thing " << sym << " linkid=" << (200 + i) << " mask=0x400\n";
            placed.values.push_back(makeLinkVal(sym, CogType::thing, g.targetIndex));
            rtBindings.push_back({ sym, assets::CogRuntimeValue::ofInt(g.targetIndex) });
        }
        else if ( g.triggerKind == MissionGoalTriggerKind::ActivateSurface )
        {
            const std::string sym = "act_srf" + suf;
            const std::int32_t gSurf = surfMap.at({ g.targetSurface.sector, g.targetSurface.surface });
            src << "surface " << sym << " linkid=" << (200 + i) << " mask=0x448\n";
            placed.values.push_back(makeLinkVal(sym, CogType::surface, gSurf));
            rtBindings.push_back({ sym, assets::CogRuntimeValue::ofInt(gSurf) });
        }
        else if ( g.triggerKind == MissionGoalTriggerKind::PickupItem )
        {
            const std::string sym = "item_thg" + suf;
            src << "thing " << sym << " linkid=" << (300 + i) << " mask=0x400\n";
            placed.values.push_back(makeLinkVal(sym, CogType::thing, g.targetIndex));
            rtBindings.push_back({ sym, assets::CogRuntimeValue::ofInt(g.targetIndex) });
        }
        else if ( g.triggerKind == MissionGoalTriggerKind::KillActors )
        {
            for ( std::size_t k = 0; k < g.actorTargets.size(); ++k )
            {
                const std::string sym = "kill_g" + suf + "_a" + std::to_string(k);
                src << "thing " << sym << " linkid=" << (400 + i * 8u + k) << " mask=0xfff\n";
                placed.values.push_back(makeLinkVal(sym, CogType::thing, g.actorTargets[k]));
                rtBindings.push_back({ sym, assets::CogRuntimeValue::ofInt(g.actorTargets[k]) });
            }
        }
    }

    if ( globalExitSurf >= 0 )
    {
        src << "surface exit_srf linkid=900 mask=0x400\n";
        placed.values.push_back(makeLinkVal("exit_srf", CogType::surface, globalExitSurf));
        rtBindings.push_back({ "exit_srf", assets::CogRuntimeValue::ofInt(globalExitSurf) });
    }

    src << "sound goalsound=" << soundName << " local\n";
    src << "int player=-1 local\n";
    src << "int completed_mask=0 local\n";
    src << "int cand_goal=-1 local\n";
    src << "int sender_id=0 local\n";
    src << "int dummy_snd=0 local\n";
    if ( hasKilled )
    {
        for ( std::size_t i = 0; i < nGoals; ++i )
        {
            if ( request.goals[i].triggerKind == MissionGoalTriggerKind::KillActors )
            {
                src << "int kill_mask_g" << i << "=0 local\n";
                src << "int kills_done" << i << "=0 local\n";
            }
        }
    }
    src << "end\n\n";

    src << "code\n";
    src << "startup:\n";
    src << "   player = GetLocalPlayerThing();\n";
    src << "   if (player >= 0) SetInv(player, 99, goalbase);\n";
    for ( std::size_t i = 0; i < nGoals; ++i )
    {
        std::uint32_t initFlags = request.goals[i].initialFlags;
        if ( request.goals[i].secret )
        {
            initFlags |= kGoalFlagSecret;
        }
        if ( initFlags != 0u )
        {
            src << "   if (player >= 0) SetGoalFlags(player, " << i << ", " << initFlags << ");\n";
        }
    }
    src << "   return;\n\n";

    if ( hasEntered )
    {
        src << "entered:\n";
        src << "   sender_id = GetSenderId();\n";
        src << "   if (sender_id >= 100 && sender_id < " << (100 + nGoals) << ") {\n";
        src << "      cand_goal = sender_id - 100;\n";
        src << "      call try_complete_goal;\n";
        src << "   }\n";
        src << "   return;\n\n";
    }
    if ( hasActivated )
    {
        src << "activated:\n";
        src << "   sender_id = GetSenderId();\n";
        src << "   if (sender_id >= 200 && sender_id < " << (200 + nGoals) << ") {\n";
        src << "      cand_goal = sender_id - 200;\n";
        src << "      call try_complete_goal;\n";
        src << "   }\n";
        src << "   return;\n\n";
    }
    if ( hasTaken )
    {
        src << "taken:\n";
        src << "   sender_id = GetSenderId();\n";
        src << "   if (sender_id >= 300 && sender_id < " << (300 + nGoals) << ") {\n";
        src << "      cand_goal = sender_id - 300;\n";
        src << "      call try_complete_goal;\n";
        src << "   }\n";
        src << "   return;\n\n";

        src << "touched:\n";
        src << "   sender_id = GetSenderId();\n";
        src << "   if (sender_id >= 300 && sender_id < " << (300 + nGoals) << ") {\n";
        src << "      cand_goal = sender_id - 300;\n";
        src << "      call try_complete_goal;\n";
        src << "   }\n";
        src << "   return;\n\n";
    }
    if ( hasKilled )
    {
        src << "killed:\n";
        src << "   sender_id = GetSenderId();\n";
        for ( std::size_t i = 0; i < nGoals; ++i )
        {
            const auto& g = request.goals[i];
            if ( g.triggerKind != MissionGoalTriggerKind::KillActors )
            {
                continue;
            }
            for ( std::size_t k = 0; k < g.actorTargets.size(); ++k )
            {
                const std::size_t lid = 400 + i * 8u + k;
                const std::uint32_t slotBit = (1u << k);
                src << "   if (sender_id == " << lid << ") {\n";
                src << "      if (BitTest(kill_mask_g" << i << ", " << slotBit << ") == 0) {\n";
                src << "         kill_mask_g" << i << " = kill_mask_g" << i << " + " << slotBit << ";\n";
                src << "         kills_done" << i << " = kills_done" << i << " + 1;\n";
                src << "      }\n";
                src << "      if (kills_done" << i << " >= " << g.actorTargets.size() << ") {\n";
                src << "         cand_goal = " << i << ";\n";
                src << "         call try_complete_goal;\n";
                src << "      }\n";
                src << "   }\n";
            }
        }
        src << "   return;\n\n";
    }
    if ( globalExitSurf >= 0 )
    {
        src << "crossed:\n";
        src << "   if (GetSenderId() != 900) return;\n";
        src << "   if (BitTest(completed_mask, " << mandatoryMask << ") != " << mandatoryMask << ") {\n";
        src << "      Print(\"Objectives incomplete\");\n";
        src << "      return;\n";
        src << "   }\n";
        src << "   jkEndLevel(1);\n";
        src << "   return;\n\n";
    }

    src << "try_complete_goal:\n";
    for ( std::size_t i = 0; i < nGoals; ++i )
    {
        const std::uint32_t bit = (1u << i);
        const std::uint32_t prereq = request.goals[i].prerequisiteGoalMask;
        const bool isSecret = request.goals[i].secret || ((request.goals[i].initialFlags & kGoalFlagSecret) != 0u);
        src << "   " << (i == 0 ? "if (" : "else if (") << "cand_goal == " << i << ") {\n";
        src << "      if (BitTest(completed_mask, " << bit << ") != 0) return;\n";
        if ( prereq != 0u )
        {
            src << "      if (BitTest(completed_mask, " << prereq << ") != " << prereq << ") return;\n";
        }
        src << "      completed_mask = completed_mask + " << bit << ";\n";
        if ( isSecret )
        {
            // Reveal and mark complete (`0x1 | 0x2 = 3`)
            src << "      if (player >= 0) SetGoalFlags(player, " << i << ", 3);\n";
        }
        else
        {
            src << "      if (player >= 0) SetGoalFlags(player, " << i << ", 2);\n";
        }
        src << "      if (player >= 0) dummy_snd = PlaySoundThing(goalsound, player, 1.0, -1.0, -1.0, 0);\n";
        src << "   }\n";
    }
    if ( globalExitSurf < 0 )
    {
        src << "   if (endwhendone != 0 && BitTest(completed_mask, " << mandatoryMask << ") == " << mandatoryMask << ") {\n";
        src << "      jkEndLevel(1);\n";
        src << "   }\n";
    }
    src << "   return;\n";
    src << "end\n";

    const assets::CogPreflightTarget target =
        level.kind == ProjectType::MOTS ? assets::CogPreflightTarget::mots : assets::CogPreflightTarget::jk;
    assets::CogCompileResult compiled = assets::compileCog(fileName, src.str(), target);
    if ( !compiled.loads || !compiled.diagnostics.empty() )
    {
        res.errorCode = "cogCompileFailed";
        res.error = "Generated mission goals COG reported compile diagnostics.";
        return res;
    }

    // Commit atomic `GOAL_xxxxx` updates to `cogStrings` and append PlacedCog to `level.cogs`.
    for ( std::size_t i = 0; i < nGoals; ++i )
    {
        const std::string key = formatPaddedUniKey("GOAL_", request.goalBase + static_cast<std::int32_t>(i));
        upsertStringTableEntry(cogStrings, key, request.goals[i].text);
        res.upsertedUniKeys.push_back(key);
    }

    res.cogIndex = static_cast<std::int32_t>(level.cogs.size());
    level.cogs.push_back(std::move(placed));
    res.mandatoryGoalMask = mandatoryMask;
    res.scriptFileName = fileName;
    res.scriptSource = src.str();
    res.runtimeBindings = std::move(rtBindings);
    res.compileResult = std::move(compiled);
    res.ok = true;
    return res;
}

AssistantResult levelActorPatrolAssistant(
    Level& level,
    const assets::Templates* const templates,
    const ActorPatrolRequest& request,
    PatrolScriptOutput* const outScript)
{
    auto fail = [](std::string code, std::string msg) {
        AssistantResult r{};
        r.failure = WorkbenchFailure{ std::move(code), std::move(msg) };
        return r;
    };

    if ( request.actorThing < 0 || static_cast<std::size_t>(request.actorThing) >= level.things.size() )
    {
        return fail("assistantTargetOutOfRange", "Actor Thing index is out of range.");
    }
    const Thing& actor = level.things[static_cast<std::size_t>(request.actorThing)];
    const std::string actorType = sed::text::lowerAscii(resolveThingField(level, templates, actor, "type"));
    if ( actorType != "actor"
        && !sed::text::istartsWithAscii(actor.templateName, "_actor")
        && actor.templateName.find("troop") == std::string::npos
        && actor.templateName.find("enemy") == std::string::npos )
    {
        return fail("assistantNotActor", "Patrol target Thing must use an _actor / type=actor template.");
    }

    if ( request.waypoints.size() < 2u || request.waypoints.size() > 16u )
    {
        return fail("assistantInvalidSetting", "Actor patrol requires between 2 and 16 ghost waypoints.");
    }
    if ( !std::isfinite(request.moveSpeed) || !(request.moveSpeed > 0.0) || request.moveSpeed > 20.0 )
    {
        return fail("assistantInvalidSetting", "moveSpeed must be in (0, 20].");
    }
    if ( !std::isfinite(request.arrivalRadius) || !(request.arrivalRadius > 0.01) || request.arrivalRadius > 10.0 )
    {
        return fail("assistantInvalidSetting", "arrivalRadius must be in (0.01, 10].");
    }
    if ( !std::isfinite(request.resumeAfterCombatSeconds) || request.resumeAfterCombatSeconds < 0.1 )
    {
        return fail("assistantInvalidSetting", "resumeAfterCombatSeconds must be >= 0.1.");
    }

    std::unordered_set<std::int32_t> seenWp{ request.actorThing };
    for ( std::size_t i = 0; i < request.waypoints.size(); ++i )
    {
        const std::int32_t wpIdx = request.waypoints[i].ghostThing;
        if ( wpIdx < 0 || static_cast<std::size_t>(wpIdx) >= level.things.size() )
        {
            return fail("assistantTargetOutOfRange", "Waypoint " + std::to_string(i) + " Thing index is out of range.");
        }
        if ( !seenWp.insert(wpIdx).second )
        {
            return fail("assistantDuplicateTarget", "Waypoints must be distinct Things and cannot include the actor.");
        }
        if ( !std::isfinite(request.waypoints[i].dwellSeconds) || request.waypoints[i].dwellSeconds < 0.0 )
        {
            return fail("assistantInvalidSetting", "Waypoint dwellSeconds must be >= 0.");
        }
    }

    const std::size_t nWp = request.waypoints.size();
    const std::string fileName = request.scriptFileName.empty() ? "red_patrol.cog" : request.scriptFileName;
    const int modeInt = static_cast<int>(request.mode);

    Cog placed{};
    placed.name = fileName;
    std::vector<assets::CogRuntimeBinding> rtBindings{};

    std::ostringstream src;
    src << "# " << fileName << "\n";
    src << "# Generated by RED levelActorPatrolAssistant (PathFinder AI patrol).\n\n";
    src << "symbols\n";
    src << "message startup\n";
    src << "message pulse\n";
    src << "message damaged\n";
    src << "message sighted\n";
    src << "message timer\n";

    src << "thing actor linkid=100 mask=0xfff\n";
    placed.values.push_back(makeLinkVal("actor", CogType::thing, request.actorThing));
    rtBindings.push_back({ "actor", assets::CogRuntimeValue::ofInt(request.actorThing) });

    for ( std::size_t i = 0; i < nWp; ++i )
    {
        const std::string sym = "wp" + std::to_string(i);
        src << "thing " << sym << " nolink\n";
        placed.values.push_back(makeLinkVal(sym, CogType::thing, request.waypoints[i].ghostThing));
        rtBindings.push_back({ sym, assets::CogRuntimeValue::ofInt(request.waypoints[i].ghostThing) });
    }

    src << "flex move_speed=" << flexLit(request.moveSpeed) << "\n";
    placed.values.push_back(makeFlexVal("move_speed", request.moveSpeed));
    rtBindings.push_back({ "move_speed", assets::CogRuntimeValue::ofFlex(static_cast<float>(request.moveSpeed)) });

    src << "flex arrive_rad=" << flexLit(request.arrivalRadius) << "\n";
    placed.values.push_back(makeFlexVal("arrive_rad", request.arrivalRadius));
    rtBindings.push_back({ "arrive_rad", assets::CogRuntimeValue::ofFlex(static_cast<float>(request.arrivalRadius)) });

    src << "flex resume_sec=" << flexLit(request.resumeAfterCombatSeconds) << "\n";
    placed.values.push_back(makeFlexVal("resume_sec", request.resumeAfterCombatSeconds));
    rtBindings.push_back({ "resume_sec", assets::CogRuntimeValue::ofFlex(static_cast<float>(request.resumeAfterCombatSeconds)) });

    src << "int route_mode=" << modeInt << "\n";
    placed.values.push_back(makeIntVal("route_mode", modeInt));
    rtBindings.push_back({ "route_mode", assets::CogRuntimeValue::ofInt(modeInt) });

    src << "int cur_wp=0 local\n";
    src << "int dir_step=1 local\n";
    src << "int target_wp=-1 local\n";
    src << "int alerted=0 local\n";
    src << "int dwelling=0 local\n";
    src << "int finished=0 local\n";
    src << "int cand_wp=-1 local\n";
    src << "flex cur_dwell=0.0 local\n";
    src << "flex d_cur=0.0 local\n";
    src << "flex best_dist=99999.0 local\n";
    src << "end\n\n";

    src << "code\n";
    src << "startup:\n";
    src << "   if (actor < 0) return;\n";
    src << "   cur_wp = 0;\n";
    src << "   dir_step = 1;\n";
    src << "   alerted = 0;\n";
    src << "   dwelling = 0;\n";
    src << "   finished = 0;\n";
    src << "   call issue_move;\n";
    src << "   SetPulse(0.1);\n";
    src << "   return;\n\n";

    src << "pulse:\n";
    src << "   if (actor < 0 || alerted != 0 || dwelling != 0 || finished != 0) return;\n";
    src << "   if (GetThingHealth(actor) <= 0.0) { SetPulse(0.0); return; }\n";
    src << "   call resolve_cur_wp;\n";
    src << "   if (target_wp < 0) return;\n";
    src << "   if (VectorDist(GetThingPos(actor), GetThingPos(target_wp)) <= arrive_rad) {\n";
    src << "      if (cur_dwell > 0.001) {\n";
    src << "         dwelling = 1;\n";
    src << "         SetTimerEx(cur_dwell, 10, 0.0, 0.0);\n";
    src << "         return;\n";
    src << "      }\n";
    src << "      call advance_waypoint;\n";
    src << "   }\n";
    src << "   return;\n\n";

    src << "damaged:\n";
    src << "   if (GetSenderId() != 100) return;\n";
    src << "   call enter_combat_alert;\n";
    src << "   return;\n\n";

    src << "sighted:\n";
    src << "   if (GetSenderId() != 100) return;\n";
    src << "   call enter_combat_alert;\n";
    src << "   return;\n\n";

    src << "enter_combat_alert:\n";
    src << "   alerted = 1;\n";
    src << "   dwelling = 0;\n";
    src << "   KillTimerEx(10);\n";
    src << "   KillTimerEx(20);\n";
    src << "   SetTimerEx(resume_sec, 20, 0.0, 0.0);\n";
    src << "   return;\n\n";

    src << "timer:\n";
    src << "   if (GetSenderId() == 10) {\n";
    src << "      dwelling = 0;\n";
    src << "      if (alerted == 0 && finished == 0) call advance_waypoint;\n";
    src << "      return;\n";
    src << "   }\n";
    src << "   if (GetSenderId() == 20) {\n";
    src << "      if (actor < 0 || GetThingHealth(actor) <= 0.0) return;\n";
    src << "      alerted = 0;\n";
    src << "      best_dist = 99999.0;\n";
    for ( std::size_t i = 0; i < nWp; ++i )
    {
        src << "      cand_wp = wp" << i << ";\n";
        src << "      if (cand_wp >= 0) {\n";
        src << "         d_cur = VectorDist(GetThingPos(actor), GetThingPos(cand_wp));\n";
        src << "         if (d_cur < best_dist) { best_dist = d_cur; cur_wp = " << i << "; }\n";
        src << "      }\n";
    }
    src << "      call issue_move;\n";
    src << "   }\n";
    src << "   return;\n\n";

    src << "resolve_cur_wp:\n";
    src << "   target_wp = -1;\n";
    src << "   cur_dwell = 0.0;\n";
    for ( std::size_t i = 0; i < nWp; ++i )
    {
        src << "   " << (i == 0 ? "if (" : "else if (") << "cur_wp == " << i << ") { "
            << "target_wp = wp" << i << "; cur_dwell = " << flexLit(request.waypoints[i].dwellSeconds) << "; }\n";
    }
    src << "   return;\n\n";

    src << "advance_waypoint:\n";
    src << "   if (route_mode == 0) {\n";
    src << "      cur_wp = cur_wp + 1;\n";
    src << "      if (cur_wp >= " << nWp << ") cur_wp = 0;\n";
    src << "   } else if (route_mode == 1) {\n";
    src << "      if (dir_step > 0) {\n";
    src << "         if (cur_wp + 1 >= " << nWp << ") { dir_step = -1; cur_wp = cur_wp - 1; }\n";
    src << "         else cur_wp = cur_wp + 1;\n";
    src << "      } else {\n";
    src << "         if (cur_wp <= 0) { dir_step = 1; cur_wp = 1; }\n";
    src << "         else cur_wp = cur_wp - 1;\n";
    src << "      }\n";
    src << "   } else {\n";
    src << "      if (cur_wp + 1 >= " << nWp << ") { finished = 1; SetPulse(0.0); return; }\n";
    src << "      cur_wp = cur_wp + 1;\n";
    src << "   }\n";
    src << "   call issue_move;\n";
    src << "   return;\n\n";

    src << "issue_move:\n";
    src << "   call resolve_cur_wp;\n";
    src << "   if (target_wp < 0) return;\n";
    src << "   AISetMoveSpeed(actor, move_speed);\n";
    src << "   AISetMoveThing(actor, target_wp);\n";
    src << "   AISetLookPos(actor, GetThingPos(target_wp));\n";
    src << "   return;\n";
    src << "end\n";

    const assets::CogPreflightTarget target =
        level.kind == ProjectType::MOTS ? assets::CogPreflightTarget::mots : assets::CogPreflightTarget::jk;
    assets::CogCompileResult compiled = assets::compileCog(fileName, src.str(), target);
    if ( !compiled.loads || !compiled.diagnostics.empty() )
    {
        return fail("cogCompileFailed", "Generated red_patrol.cog reported compile diagnostics.");
    }

    AssistantResult okRes{};
    okRes.cog = static_cast<std::int32_t>(level.cogs.size());
    level.cogs.push_back(std::move(placed));
    if ( outScript )
    {
        outScript->scriptFileName = fileName;
        outScript->scriptSource = src.str();
        outScript->runtimeBindings = std::move(rtBindings);
        outScript->compileResult = std::move(compiled);
    }
    return okRes;
}

TimelineCutsceneReceipt levelTimelineCutsceneAssistant(
    Level& level,
    assets::StringTableFile* const cogStrings,
    const TimelineCutsceneRequest& request)
{
    TimelineCutsceneReceipt res{};
    if ( request.shots.empty() || request.shots.size() > 12u )
    {
        res.errorCode = "invalidShotCount";
        res.error = "TimelineCutsceneRequest requires 1..12 CutsceneShot entries.";
        return res;
    }
    if ( request.keyCues.size() > 16u || request.audioCues.size() > 16u
        || request.surfaceCelCues.size() > 16u || request.subtitleCues.size() > 16u )
    {
        res.errorCode = "tooManyCues";
        res.error = "Each cue track supports up to 16 entries per cutscene.";
        return res;
    }

    const auto surfMap = buildGlobalSurfaceMap(level);

    if ( request.triggerSector.has_value()
        && (*request.triggerSector < 0 || static_cast<std::size_t>(*request.triggerSector) >= level.sectors.size()) )
    {
        res.errorCode = "triggerSectorOutOfRange";
        res.error = "triggerSector is out of range.";
        return res;
    }
    std::int32_t globalSkipSurf = -1;
    if ( request.skipSwitchSurface.has_value() )
    {
        const auto it = surfMap.find({ request.skipSwitchSurface->sector, request.skipSwitchSurface->surface });
        if ( it == surfMap.end() )
        {
            res.errorCode = "skipSurfaceOutOfRange";
            res.error = "skipSwitchSurface is out of range.";
            return res;
        }
        globalSkipSurf = it->second;
    }

    for ( std::size_t i = 0; i < request.shots.size(); ++i )
    {
        const CutsceneShot& sh = request.shots[i];
        if ( sh.cameraThing < 0 || static_cast<std::size_t>(sh.cameraThing) >= level.things.size() )
        {
            res.errorCode = "cameraOutOfRange";
            res.error = "Shot " + std::to_string(i) + " cameraThing is out of range.";
            return res;
        }
        if ( sh.focusThing.has_value()
            && (*sh.focusThing < 0 || static_cast<std::size_t>(*sh.focusThing) >= level.things.size()) )
        {
            res.errorCode = "focusThingOutOfRange";
            res.error = "Shot " + std::to_string(i) + " focusThing is out of range.";
            return res;
        }
        if ( !std::isfinite(sh.duration) || !(sh.duration > 0.01) )
        {
            res.errorCode = "invalidShotDuration";
            res.error = "Shot " + std::to_string(i) + " duration must be > 0.01s.";
            return res;
        }
        if ( sh.startFrame < 0 || sh.endFrame < sh.startFrame )
        {
            res.errorCode = "invalidShotFrameSpan";
            res.error = "Shot " + std::to_string(i) + " frame span must satisfy 0 <= startFrame <= endFrame.";
            return res;
        }
        if ( sh.endFrame > 0 )
        {
            std::int32_t nFrames = 0;
            for ( const TplValue& v : level.things[static_cast<std::size_t>(sh.cameraThing)].values )
            {
                if ( sed::text::iequalsAscii(v.name, "frame") )
                {
                    const std::string raw = v.stringValue.empty() ? v.asString() : v.stringValue;
                    if ( sed::parse::frameValue(raw).has_value() )
                    {
                        ++nFrames;
                    }
                }
            }
            if ( nFrames <= sh.endFrame )
            {
                res.errorCode = "insufficientCameraFrames";
                res.error = "Shot " + std::to_string(i) + " camera lacks path frames up to endFrame.";
                return res;
            }
        }
    }

    for ( const auto& kc : request.keyCues )
    {
        if ( kc.actorThing < 0 || static_cast<std::size_t>(kc.actorThing) >= level.things.size() || kc.keyName.empty() )
        {
            res.errorCode = "invalidKeyCue";
            res.error = "ActorKeyCue has an out-of-range actorThing or empty keyName.";
            return res;
        }
    }
    for ( const auto& ac : request.audioCues )
    {
        if ( ac.wavName.empty() )
        {
            res.errorCode = "invalidAudioCue";
            res.error = "AudioCue wavName cannot be empty.";
            return res;
        }
    }
    for ( const auto& sc : request.surfaceCelCues )
    {
        if ( !surfMap.contains({ sc.surface.sector, sc.surface.surface }) )
        {
            res.errorCode = "invalidSurfaceCelCue";
            res.error = "SurfaceCelCue target surface is out of range.";
            return res;
        }
    }

    // Deduplicate Thing & Surface symbols so shots and cues share clean link slots.
    std::map<std::int32_t, std::string> thingSyms{};
    std::map<std::int32_t, std::string> surfSyms{};
    auto ensureThingSym = [&](const std::int32_t tIdx) -> std::string {
        if ( const auto it = thingSyms.find(tIdx); it != thingSyms.end() ) return it->second;
        const std::string s = "thg" + std::to_string(thingSyms.size());
        thingSyms.emplace(tIdx, s);
        return s;
    };
    auto ensureSurfSym = [&](const std::int32_t gSurf) -> std::string {
        if ( const auto it = surfSyms.find(gSurf); it != surfSyms.end() ) return it->second;
        const std::string s = "csrf" + std::to_string(surfSyms.size());
        surfSyms.emplace(gSurf, s);
        return s;
    };

    for ( const auto& sh : request.shots )
    {
        (void)ensureThingSym(sh.cameraThing);
        if ( sh.focusThing.has_value() ) (void)ensureThingSym(*sh.focusThing);
    }
    for ( const auto& kc : request.keyCues ) (void)ensureThingSym(kc.actorThing);
    for ( const auto& sc : request.surfaceCelCues )
    {
        (void)ensureSurfSym(surfMap.at({ sc.surface.sector, sc.surface.surface }));
    }

    const std::string fileName = request.scriptFileName.empty() ? "red_timeline_cutscene.cog" : request.scriptFileName;
    Cog placed{};
    placed.name = fileName;
    std::vector<assets::CogRuntimeBinding> rtBindings{};

    std::ostringstream src;
    src << "# " << fileName << "\n";
    src << "# Generated by RED levelTimelineCutsceneAssistant (CutMaster2 multi-shot timeline).\n\n";
    src << "symbols\n";
    src << "message startup\n";
    src << "message timer\n";
    src << "message user0\n";
    if ( request.triggerSector.has_value() ) src << "message entered\n";
    if ( globalSkipSurf >= 0 ) src << "message activated\n";

    if ( request.triggerSector.has_value() )
    {
        src << "sector trig_sec linkid=1 mask=0x400\n";
        placed.values.push_back(makeLinkVal("trig_sec", CogType::sec, *request.triggerSector));
        rtBindings.push_back({ "trig_sec", assets::CogRuntimeValue::ofInt(*request.triggerSector) });
    }
    if ( globalSkipSurf >= 0 )
    {
        src << "surface skip_srf linkid=2 mask=0x448\n";
        placed.values.push_back(makeLinkVal("skip_srf", CogType::surface, globalSkipSurf));
        rtBindings.push_back({ "skip_srf", assets::CogRuntimeValue::ofInt(globalSkipSurf) });
    }

    src << "int onstartup=" << (request.playOnStartup ? 1 : 0) << "\n";
    placed.values.push_back(makeIntVal("onstartup", request.playOnStartup ? 1 : 0));
    rtBindings.push_back({ "onstartup", assets::CogRuntimeValue::ofInt(request.playOnStartup ? 1 : 0) });

    src << "int play_once=" << (request.playOnce ? 1 : 0) << "\n";
    placed.values.push_back(makeIntVal("play_once", request.playOnce ? 1 : 0));
    rtBindings.push_back({ "play_once", assets::CogRuntimeValue::ofInt(request.playOnce ? 1 : 0) });

    for ( const auto& [tIdx, sym] : thingSyms )
    {
        src << "thing " << sym << " nolink\n";
        placed.values.push_back(makeLinkVal(sym, CogType::thing, tIdx));
        rtBindings.push_back({ sym, assets::CogRuntimeValue::ofInt(tIdx) });
    }
    for ( const auto& [gSurf, sym] : surfSyms )
    {
        src << "surface " << sym << " nolink\n";
        placed.values.push_back(makeLinkVal(sym, CogType::surface, gSurf));
        rtBindings.push_back({ sym, assets::CogRuntimeValue::ofInt(gSurf) });
    }

    for ( std::size_t i = 0; i < request.keyCues.size(); ++i )
    {
        src << "keyframe key" << i << "=" << request.keyCues[i].keyName << " local\n";
    }
    for ( std::size_t i = 0; i < request.audioCues.size(); ++i )
    {
        src << "sound wav" << i << "=" << request.audioCues[i].wavName << " local\n";
    }

    src << "int player=-1 local\n";
    src << "int playing=0 local\n";
    src << "int played=0 local\n";
    src << "int prev_cam=0 local\n";
    src << "int cur_shot=0 local\n";
    src << "int tid=0 local\n";
    src << "int dummy_i=0 local\n";
    src << "end\n\n";

    // Compute frame travel distances for moving shots so MoveToFrame speed matches `duration`!
    std::vector<double> shotMoveSpeeds(request.shots.size(), 1.0);
    for ( std::size_t i = 0; i < request.shots.size(); ++i )
    {
        const CutsceneShot& sh = request.shots[i];
        if ( sh.endFrame > sh.startFrame )
        {
            const Thing& cam = level.things[static_cast<std::size_t>(sh.cameraThing)];
            std::vector<FrameValue> parsedFrames{};
            for ( const TplValue& v : cam.values )
            {
                if ( sed::text::iequalsAscii(v.name, "frame") )
                {
                    const std::string raw = v.stringValue.empty() ? v.asString() : v.stringValue;
                    if ( const auto fv = sed::parse::frameValue(raw) )
                    {
                        parsedFrames.push_back(*fv);
                    }
                }
            }
            double totalDist = 0.0;
            for ( std::int32_t f = sh.startFrame; f < sh.endFrame && static_cast<std::size_t>(f + 1) < parsedFrames.size(); ++f )
            {
                const FrameValue& a = parsedFrames[static_cast<std::size_t>(f)];
                const FrameValue& b = parsedFrames[static_cast<std::size_t>(f + 1)];
                const TVector pa{ a.x, a.y, a.z };
                const TVector pb{ b.x, b.y, b.z };
                totalDist += pa.Distance(pb);
            }
            shotMoveSpeeds[i] = std::max(0.05, totalDist / std::max(0.05, sh.duration));
        }
    }

    // Sort SurfaceCelCues by time for deterministic final-state application on skip!
    std::vector<std::size_t> celSkipOrder(request.surfaceCelCues.size());
    for ( std::size_t i = 0; i < celSkipOrder.size(); ++i ) celSkipOrder[i] = i;
    std::stable_sort(celSkipOrder.begin(), celSkipOrder.end(), [&](std::size_t a, std::size_t b) {
        return request.surfaceCelCues[a].time < request.surfaceCelCues[b].time;
    });

    // Timer ID layout:
    // 100 : advance shot
    // 200 + i : keyCue i
    // 300 + i : audioCue i
    // 400 + i : surfaceCelCue i
    // 500 + i : subtitleCue i
    src << "code\n";
    src << "startup:\n";
    src << "   player = GetLocalPlayerThing();\n";
    src << "   if (onstartup != 0) call start_cutscene;\n";
    src << "   return;\n\n";

    if ( request.triggerSector.has_value() )
    {
        src << "entered:\n";
        src << "   if (GetSenderId() != 1) return;\n";
        src << "   if (GetSourceRef() != player) return;\n";
        src << "   call start_cutscene;\n";
        src << "   return;\n\n";
    }
    if ( globalSkipSurf >= 0 )
    {
        src << "activated:\n";
        src << "   if (GetSenderId() != 2) return;\n";
        src << "   if (playing != 0) call skip_cutscene;\n";
        src << "   return;\n\n";
    }

    // user0: param0 == 0 starts cutscene, param0 == 1 skips cutscene!
    src << "user0:\n";
    src << "   if (GetParam(0) >= 0.5) { if (playing != 0) call skip_cutscene; return; }\n";
    src << "   call start_cutscene;\n";
    src << "   return;\n\n";

    src << "start_cutscene:\n";
    src << "   if (playing != 0) return;\n";
    src << "   if (played != 0 && play_once != 0) return;\n";
    src << "   player = GetLocalPlayerThing();\n";
    src << "   if (player < 0) return;\n";
    src << "   playing = 1;\n";
    src << "   played = 1;\n";
    src << "   prev_cam = GetCurrentCamera();\n";
    src << "   SetActorFlags(player, 10485760);\n";
    src << "   StopThing(player);\n";
    src << "   SetCurrentCamera(0);\n";

    // Schedule timed cues (firing t <= 0.001 immediately and > 0.001 via SetTimerEx)
    auto emitSchedule = [&](const double t, const std::size_t timerId) {
        if ( t <= 0.001 )
        {
            src << "   tid = " << timerId << ";\n";
            src << "   call run_cue;\n";
        }
        else
        {
            src << "   SetTimerEx(" << flexLit(t) << ", " << timerId << ", 0.0, 0.0);\n";
        }
    };
    for ( std::size_t i = 0; i < request.keyCues.size(); ++i ) emitSchedule(request.keyCues[i].time, 200u + i);
    for ( std::size_t i = 0; i < request.audioCues.size(); ++i ) emitSchedule(request.audioCues[i].time, 300u + i);
    for ( std::size_t i = 0; i < request.surfaceCelCues.size(); ++i ) emitSchedule(request.surfaceCelCues[i].time, 400u + i);
    for ( std::size_t i = 0; i < request.subtitleCues.size(); ++i ) emitSchedule(request.subtitleCues[i].time, 500u + i);

    src << "   cur_shot = 0;\n";
    src << "   call enter_shot;\n";
    src << "   return;\n\n";

    src << "enter_shot:\n";
    for ( std::size_t i = 0; i < request.shots.size(); ++i )
    {
        const CutsceneShot& sh = request.shots[i];
        const std::string& camSym = thingSyms.at(sh.cameraThing);
        const std::string& focSym = sh.focusThing.has_value() ? thingSyms.at(*sh.focusThing) : camSym;
        src << "   " << (i == 0 ? "if (" : "else if (") << "cur_shot == " << i << ") {\n";
        if ( sh.endFrame > 0 || sh.startFrame > 0 )
        {
            src << "      JumpToFrame(" << camSym << ", " << sh.startFrame << ", GetThingSector(" << camSym << "));\n";
        }
        src << "      SetCameraFocus(0, " << focSym << ");\n";
        if ( sh.fov.has_value() && level.kind == ProjectType::MOTS )
        {
            src << "      SetCameraZoom(0, " << flexLit(*sh.fov) << ", 0.0);\n";
        }
        if ( sh.endFrame > sh.startFrame )
        {
            src << "      MoveToFrame(" << camSym << ", " << sh.endFrame << ", " << flexLit(shotMoveSpeeds[i]) << ");\n";
        }
        src << "      SetTimerEx(" << flexLit(sh.duration) << ", 100, 0.0, 0.0);\n";
        src << "   }\n";
    }
    src << "   return;\n\n";

    src << "timer:\n";
    src << "   if (playing == 0) return;\n";
    src << "   tid = GetSenderId();\n";
    src << "   if (tid == 100) {\n";
    src << "      cur_shot = cur_shot + 1;\n";
    src << "      if (cur_shot >= " << request.shots.size() << ") { call finish_restore; return; }\n";
    src << "      call enter_shot;\n";
    src << "      return;\n";
    src << "   }\n";
    src << "   call run_cue;\n";
    src << "   return;\n\n";

    src << "run_cue:\n";
    for ( std::size_t i = 0; i < request.keyCues.size(); ++i )
    {
        const auto& kc = request.keyCues[i];
        src << "   if (tid == " << (200u + i) << ") dummy_i = PlayKey("
            << thingSyms.at(kc.actorThing) << ", key" << i << ", " << kc.priority << ", " << kc.flags << ");\n";
    }
    for ( std::size_t i = 0; i < request.audioCues.size(); ++i )
    {
        const auto& ac = request.audioCues[i];
        if ( ac.worldPos.has_value() )
        {
            src << "   if (tid == " << (300u + i) << ") dummy_i = PlaySoundPos(wav" << i
                << ", VectorSet(" << flexLit(ac.worldPos->x) << ", " << flexLit(ac.worldPos->y) << ", " << flexLit(ac.worldPos->z)
                << "), " << flexLit(ac.volume) << ", -1.0, -1.0, 0);\n";
        }
        else
        {
            src << "   if (tid == " << (300u + i) << ") dummy_i = PlaySoundLocal(wav" << i
                << ", " << flexLit(ac.volume) << ", 0.0, 0);\n";
        }
    }
    for ( std::size_t i = 0; i < request.surfaceCelCues.size(); ++i )
    {
        const auto& sc = request.surfaceCelCues[i];
        const std::int32_t gs = surfMap.at({ sc.surface.sector, sc.surface.surface });
        src << "   if (tid == " << (400u + i) << ") dummy_i = SetWallCel("
            << surfSyms.at(gs) << ", " << sc.cel << ");\n";
    }
    for ( std::size_t i = 0; i < request.subtitleCues.size(); ++i )
    {
        const auto& sub = request.subtitleCues[i];
        src << "   if (tid == " << (500u + i) << " && player >= 0) jkPrintUNIString(player, " << sub.uniId << ");\n";
    }
    src << "   return;\n\n";

    src << "skip_cutscene:\n";
    src << "   if (playing == 0) return;\n";
    src << "   KillTimerEx(100);\n";
    for ( std::size_t i = 0; i < request.keyCues.size(); ++i ) src << "   KillTimerEx(" << (200u + i) << ");\n";
    for ( std::size_t i = 0; i < request.audioCues.size(); ++i ) src << "   KillTimerEx(" << (300u + i) << ");\n";
    for ( std::size_t i = 0; i < request.surfaceCelCues.size(); ++i ) src << "   KillTimerEx(" << (400u + i) << ");\n";
    for ( std::size_t i = 0; i < request.subtitleCues.size(); ++i ) src << "   KillTimerEx(" << (500u + i) << ");\n";
    for ( const auto& sh : request.shots )
    {
        if ( sh.endFrame > sh.startFrame )
        {
            src << "   StopThing(" << thingSyms.at(sh.cameraThing) << ");\n";
        }
    }
    for ( const std::size_t idx : celSkipOrder )
    {
        const auto& sc = request.surfaceCelCues[idx];
        if ( sc.applyOnSkip )
        {
            const std::int32_t gs = surfMap.at({ sc.surface.sector, sc.surface.surface });
            src << "   dummy_i = SetWallCel(" << surfSyms.at(gs) << ", " << sc.cel << ");\n";
        }
    }
    src << "   call finish_restore;\n";
    src << "   return;\n\n";

    src << "finish_restore:\n";
    src << "   playing = 0;\n";
    src << "   if (player >= 0) {\n";
    src << "      ClearActorFlags(player, 10485760);\n";
    src << "      SetCameraFocus(0, player);\n";
    src << "   }\n";
    src << "   SetCurrentCamera(prev_cam);\n";
    src << "   return;\n";
    src << "end\n";

    const assets::CogPreflightTarget target =
        level.kind == ProjectType::MOTS ? assets::CogPreflightTarget::mots : assets::CogPreflightTarget::jk;
    assets::CogCompileResult compiled = assets::compileCog(fileName, src.str(), target);
    if ( !compiled.loads || !compiled.diagnostics.empty() )
    {
        res.errorCode = "cogCompileFailed";
        res.error = "Generated red_timeline_cutscene.cog reported compile diagnostics.";
        return res;
    }

    if ( cogStrings != nullptr )
    {
        for ( const auto& sub : request.subtitleCues )
        {
            if ( !sub.text.empty() )
            {
                const std::string key = formatPaddedUniKey("COG_", sub.uniId);
                upsertStringTableEntry(*cogStrings, key, sub.text);
                res.upsertedUniKeys.push_back(key);
            }
        }
    }

    res.cogIndex = static_cast<std::int32_t>(level.cogs.size());
    level.cogs.push_back(std::move(placed));
    res.scriptFileName = fileName;
    res.scriptSource = src.str();
    res.runtimeBindings = std::move(rtBindings);
    res.compileResult = std::move(compiled);
    res.ok = true;
    return res;
}

} // namespace sed::level
