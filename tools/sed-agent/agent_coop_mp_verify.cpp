#include "agent_coop_mp_verify.hpp"

#include "agent_workspace.hpp"
#include "sed/assets/episode.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace sed_agent
{
namespace
{

constexpr std::string_view kSchemaDialect = "https://json-schema.org/draft/2020-12/schema";

[[noreturn]] void usage(const std::string& command, const std::string& message, const char* code)
{
    throw AgentError{ kExitUsage, command + " " + message, code };
}

Json rounded(const double v)
{
    const double r = std::round(v * 1.0e4) / 1.0e4;
    return Json::makeNumber(r == 0.0 ? 0.0 : r);
}

Json vec3Json(const sed::TVector& v)
{
    Json arr = Json::makeArray();
    arr.array = { rounded(v.x), rounded(v.y), rounded(v.z) };
    return arr;
}

Json countJson(const std::size_t v)
{
    return Json::makeNumber(static_cast<double>(v));
}

bool readOptionalBool(const Json& obj, const char* key, const bool fallback, const std::string& cmd, const char* code)
{
    const Json* v = obj.find(key);
    if ( !v ) return fallback;
    if ( v->type != Json::Type::Bool )
    {
        usage(cmd, std::string("'") + key + "' must be a boolean", code);
    }
    return v->boolean;
}

double readOptionalDouble(
    const Json& obj,
    const char* key,
    const double fallback,
    const double lo,
    const double hi,
    const std::string& cmd,
    const char* code)
{
    const Json* v = obj.find(key);
    if ( !v ) return fallback;
    if ( v->type != Json::Type::Number || !std::isfinite(v->number) || v->number < lo || v->number > hi )
    {
        usage(cmd, std::string("'") + key + "' must be a number in [" + std::to_string(lo) + ", " + std::to_string(hi) + "]", code);
    }
    return v->number;
}

std::size_t readOptionalSize(
    const Json& obj,
    const char* key,
    const std::size_t fallback,
    const std::size_t lo,
    const std::size_t hi,
    const std::string& cmd,
    const char* code)
{
    const Json* v = obj.find(key);
    if ( !v ) return fallback;
    if ( v->type != Json::Type::Number || !v->isInteger()
        || v->number < static_cast<double>(lo) || v->number > static_cast<double>(hi) )
    {
        usage(cmd, std::string("'") + key + "' must be an integer in [" + std::to_string(lo) + ", " + std::to_string(hi) + "]", code);
    }
    return static_cast<std::size_t>(v->number);
}

std::string readOptionalString(const Json& obj, const char* key, const std::string& fallback, const std::string& cmd, const char* code)
{
    const Json* v = obj.find(key);
    if ( !v ) return fallback;
    if ( v->type != Json::Type::String )
    {
        usage(cmd, std::string("'") + key + "' must be a string", code);
    }
    return v->str;
}

sed::TVector parseVec3Field(const Json& obj, const char* key, const std::string& cmd, const char* code)
{
    const Json* v = obj.find(key);
    if ( !v || v->type != Json::Type::Array || v->array.size() != 3 )
    {
        usage(cmd, std::string("'") + key + "' must be a 3-number array", code);
    }
    std::array<double, 3> out{};
    for ( std::size_t i = 0; i < 3; ++i )
    {
        const Json& el = v->array[i];
        if ( el.type != Json::Type::Number || !std::isfinite(el.number) )
        {
            usage(cmd, std::string("'") + key + "' entries must be finite numbers", code);
        }
        out[i] = el.number;
    }
    return sed::TVector{ out[0], out[1], out[2] };
}

void rejectUnknownFields(
    const Json& obj,
    const std::initializer_list<std::string_view> allowed,
    const std::string& cmd,
    const char* code)
{
    for ( const auto& [key, unused] : obj.object )
    {
        (void)unused;
        const bool ok = std::any_of(allowed.begin(), allowed.end(),
            [&](const std::string_view name) { return name == key; });
        if ( !ok )
        {
            usage(cmd, "request has an unknown field '" + key + "'", code);
        }
    }
}

std::string severityString(const sed::level::CoopIssueSeverity s)
{
    switch ( s )
    {
        case sed::level::CoopIssueSeverity::Error: return "error";
        case sed::level::CoopIssueSeverity::Warning: return "warning";
        case sed::level::CoopIssueSeverity::Info: return "info";
    }
    return "info";
}

std::string severityString(const sed::level::MpIssueSeverity s)
{
    switch ( s )
    {
        case sed::level::MpIssueSeverity::Error: return "error";
        case sed::level::MpIssueSeverity::Warning: return "warning";
        case sed::level::MpIssueSeverity::Info: return "info";
    }
    return "info";
}

std::string pickupCategoryString(const sed::level::MpPickupCategory c)
{
    switch ( c )
    {
        case sed::level::MpPickupCategory::Weapon: return "weapon";
        case sed::level::MpPickupCategory::Health: return "health";
        case sed::level::MpPickupCategory::Shield: return "shield";
        case sed::level::MpPickupCategory::Ammo: return "ammo";
        case sed::level::MpPickupCategory::Powerup: return "powerup";
    }
    return "powerup";
}

Json makeSchemaObject(
    std::initializer_list<std::pair<const char*, Json>> properties,
    const bool additionalProperties = false)
{
    Json obj = Json::makeObject();
    obj.set("type", Json::makeString("object"));
    Json props = Json::makeObject();
    for ( const auto& [k, v] : properties )
    {
        props.set(k, v);
    }
    obj.set("properties", std::move(props));
    obj.set("additionalProperties", Json::makeBool(additionalProperties));
    return obj;
}

Json makeType(const char* name)
{
    Json obj = Json::makeObject();
    obj.set("type", Json::makeString(name));
    return obj;
}

Json makeNumberRule(const double lo, const double hi, const bool integer = false)
{
    Json obj = makeType(integer ? "integer" : "number");
    obj.set("minimum", Json::makeNumber(lo));
    obj.set("maximum", Json::makeNumber(hi));
    return obj;
}

Json makeStringRule(const std::size_t minLen = 1)
{
    Json obj = makeType("string");
    if ( minLen > 0 )
    {
        obj.set("minLength", Json::makeNumber(static_cast<double>(minLen)));
    }
    return obj;
}

Json makeHashRule()
{
    Json obj = makeType("string");
    obj.set("pattern", Json::makeString("^[0-9a-fA-F]{64}$"));
    return obj;
}

Json makeArrayRule(Json items, const std::size_t minItems = 0, const std::size_t maxItems = 0)
{
    Json obj = makeType("array");
    obj.set("items", std::move(items));
    if ( minItems > 0 ) obj.set("minItems", Json::makeNumber(static_cast<double>(minItems)));
    if ( maxItems > 0 ) obj.set("maxItems", Json::makeNumber(static_cast<double>(maxItems)));
    return obj;
}

} // namespace

ParsedCoopAuditRequest parseCoopAuditRequest(const Json& request)
{
    rejectUnknownFields(request,
        { "schemaVersion", "inputSha256", "resourceRoots", "gobs", "templateSource", "episodePath",
          "cogSources", "aiAlignments", "minWalkableLedgeClearance", "lethalFallDamageThreshold", "limit" },
        "coop-audit", "coopAuditInvalidRequest");

    ParsedCoopAuditRequest out{};
    out.options.minWalkableLedgeClearance = readOptionalDouble(
        request, "minWalkableLedgeClearance", sed::level::kCoopMinWalkableLedgeClearance, 0.05, 4.0,
        "coop-audit", "coopAuditInvalidRequest");
    out.options.lethalFallDamageThreshold = readOptionalDouble(
        request, "lethalFallDamageThreshold", sed::level::kCoopDefaultLethalFallDamage, 1.0, 1000.0,
        "coop-audit", "coopAuditInvalidRequest");
    out.limit = readOptionalSize(request, "limit", 100, 1, 1000, "coop-audit", "coopAuditInvalidRequest");

    if ( const Json* ep = request.find("episodePath") )
    {
        if ( ep->type != Json::Type::String || ep->str.empty() )
        {
            usage("coop-audit", "'episodePath' must be a non-empty file path", "coopAuditInvalidRequest");
        }
        const std::string epText = readFileBytes(std::filesystem::path(ep->str), 4u << 20);
        std::istringstream iss(epText);
        out.options.episode = sed::assets::loadFromEpisodeJk(iss);
    }

    if ( const Json* cogs = request.find("cogSources") )
    {
        if ( !cogs->isObject() )
        {
            usage("coop-audit", "'cogSources' must be an object mapping script filename to source text", "coopAuditInvalidRequest");
        }
        for ( const auto& [name, text] : cogs->object )
        {
            if ( text.type != Json::Type::String )
            {
                usage("coop-audit", "'cogSources' entries must be strings", "coopAuditInvalidRequest");
            }
            out.options.cogSources[name] = text.str;
        }
    }

    if ( const Json* aligns = request.find("aiAlignments") )
    {
        if ( !aligns->isObject() )
        {
            usage("coop-audit", "'aiAlignments' must be an object mapping template/AI name to numeric alignment", "coopAuditInvalidRequest");
        }
        for ( const auto& [name, val] : aligns->object )
        {
            if ( val.type != Json::Type::Number || !std::isfinite(val.number) )
            {
                usage("coop-audit", "'aiAlignments' entries must be finite numbers", "coopAuditInvalidRequest");
            }
            out.options.aiAlignments[name] = val.number;
        }
    }

    return out;
}

Json coopAuditReportJson(const sed::level::CoopAuditReport& report, const std::size_t limit)
{
    Json out = Json::makeObject();
    out.set("ready", Json::makeBool(report.ready));
    out.set("errorCount", countJson(report.errorCount));
    out.set("warningCount", countJson(report.warningCount));
    out.set("infoCount", countJson(report.infoCount));

    Json episode = Json::makeObject();
    episode.set("checked", Json::makeBool(report.episodeChecked));
    if ( report.episodeType.has_value() )
    {
        episode.set("type", Json::makeNumber(*report.episodeType));
    }
    episode.set("typeValid", Json::makeBool(report.episodeTypeValid));
    out.set("episode", std::move(episode));

    Json tf = Json::makeObject();
    tf.set("totalThings", countJson(report.thingFlags.totalThings));
    tf.set("noEasyCount", countJson(report.thingFlags.noEasyCount));
    tf.set("noMediumCount", countJson(report.thingFlags.noMediumCount));
    tf.set("noHardCount", countJson(report.thingFlags.noHardCount));
    tf.set("noMultiCount", countJson(report.thingFlags.noMultiCount));
    tf.set("disabledCount", countJson(report.thingFlags.disabledCount));
    Json alwaysFiltered = Json::makeArray();
    for ( std::size_t i = 0; i < std::min(limit, report.thingFlags.alwaysFilteredThings.size()); ++i )
    {
        alwaysFiltered.array.push_back(Json::makeNumber(report.thingFlags.alwaysFilteredThings[i]));
    }
    tf.set("alwaysFilteredThings", std::move(alwaysFiltered));
    Json diffCrit = Json::makeArray();
    for ( std::size_t i = 0; i < std::min(limit, report.thingFlags.difficultyFilteredCriticalThings.size()); ++i )
    {
        diffCrit.array.push_back(Json::makeNumber(report.thingFlags.difficultyFilteredCriticalThings[i]));
    }
    tf.set("difficultyFilteredCriticalThings", std::move(diffCrit));
    Json disabledStarts = Json::makeArray();
    for ( std::size_t i = 0; i < std::min(limit, report.thingFlags.disabledPlayerStarts.size()); ++i )
    {
        disabledStarts.array.push_back(Json::makeNumber(report.thingFlags.disabledPlayerStarts[i]));
    }
    tf.set("disabledPlayerStarts", std::move(disabledStarts));
    out.set("thingFlags", std::move(tf));

    Json ss = Json::makeObject();
    ss.set("start0Thing", Json::makeNumber(report.sharedStarts.start0Thing));
    ss.set("start0Sector", Json::makeNumber(report.sharedStarts.start0Sector));
    ss.set("start0Position", vec3Json(report.sharedStarts.start0Position));
    ss.set("authoredPlayerStarts", countJson(report.sharedStarts.authoredPlayerStarts));
    ss.set("disabledDevStartsRelocated", countJson(report.sharedStarts.disabledDevStartsRelocated));
    ss.set("placedRingSlots", countJson(report.sharedStarts.placedRingSlots));
    ss.set("collapsedSlots", countJson(report.sharedStarts.collapsedSlots));
    ss.set("start0MinWallClearance", rounded(report.sharedStarts.start0MinWallClearance));
    ss.set("start0WalkableLedgeClearance", rounded(report.sharedStarts.start0WalkableLedgeClearance));
    ss.set("totalSlots", countJson(report.sharedStarts.slots.size()));
    out.set("sharedStarts", std::move(ss));

    Json probes = Json::makeArray();
    for ( std::size_t i = 0; i < std::min(limit, report.respawnProbes.size()); ++i )
    {
        const auto& p = report.respawnProbes[i];
        Json row = Json::makeObject();
        row.set("kind", Json::makeString(p.kind));
        row.set("thing", Json::makeNumber(p.thing));
        row.set("sector", Json::makeNumber(p.sector));
        if ( p.frameIndex >= 0 ) row.set("frameIndex", Json::makeNumber(p.frameIndex));
        row.set("position", vec3Json(p.position));
        row.set("anchorInFallDeath", Json::makeBool(p.anchorInFallDeath));
        row.set("underwater", Json::makeBool(p.underwater));
        row.set("safeRingOffsets", countJson(p.safeRingOffsets));
        row.set("wallBlockedOffsets", countJson(p.wallBlockedOffsets));
        row.set("occupancyBlockedOffsets", countJson(p.occupancyBlockedOffsets));
        row.set("fallDeathBlockedOffsets", countJson(p.fallDeathBlockedOffsets));
        row.set("missingFloorOffsets", countJson(p.missingFloorOffsets));
        row.set("minWalkableLedgeClearance", rounded(p.minWalkableLedgeClearance));
        row.set("ledgeClearanceLow", Json::makeBool(p.ledgeClearanceLow));
        row.set("safe", Json::makeBool(p.safe));
        probes.array.push_back(std::move(row));
    }
    out.set("respawnProbes", std::move(probes));

    auto writeHealthList = [&](const std::vector<sed::level::CoopScaledHealthEntry>& entries)
    {
        Json arr = Json::makeArray();
        for ( std::size_t i = 0; i < std::min(limit, entries.size()); ++i )
        {
            const auto& e = entries[i];
            Json row = Json::makeObject();
            row.set("thing", Json::makeNumber(e.thing));
            row.set("template", Json::makeString(e.templateName));
            row.set("isBoss", Json::makeBool(e.isBoss));
            row.set("baseHealth", rounded(e.baseHealth));
            row.set("hp2Players", rounded(e.hp2Players));
            row.set("hp4Players", rounded(e.hp4Players));
            row.set("hp8Players", rounded(e.hp8Players));
            row.set("hp16Players", rounded(e.hp16Players));
            arr.array.push_back(std::move(row));
        }
        return arr;
    };

    Json ck = Json::makeObject();
    ck.set("bossActors", writeHealthList(report.checkpoints.bossActors));
    ck.set("hostileActors", writeHealthList(report.checkpoints.hostileActors));
    Json quests = Json::makeArray();
    for ( std::size_t i = 0; i < std::min(limit, report.checkpoints.questPickupThings.size()); ++i )
    {
        quests.array.push_back(Json::makeNumber(report.checkpoints.questPickupThings[i]));
    }
    ck.set("questPickupThings", std::move(quests));
    Json writes = Json::makeArray();
    for ( std::size_t i = 0; i < std::min(limit, report.checkpoints.binWrites.size()); ++i )
    {
        const auto& bw = report.checkpoints.binWrites[i];
        Json row = Json::makeObject();
        row.set("cog", Json::makeNumber(bw.cog));
        row.set("scriptName", Json::makeString(bw.scriptName));
        row.set("binIndex", Json::makeNumber(bw.binIndex));
        row.set("isGoalComplete", Json::makeBool(bw.isGoalComplete));
        row.set("isQuestBin", Json::makeBool(bw.isQuestBin));
        row.set("motsWeaponCollision", Json::makeBool(bw.motsWeaponCollision));
        writes.array.push_back(std::move(row));
    }
    ck.set("binWrites", std::move(writes));
    ck.set("motsWeaponBinCollisions", countJson(report.checkpoints.motsWeaponBinCollisions));
    out.set("checkpoints", std::move(ck));

    Json soft = Json::makeObject();
    Json oneWay = Json::makeArray();
    for ( std::size_t i = 0; i < std::min(limit, report.softlocks.oneWayDoorCogs.size()); ++i )
    {
        oneWay.array.push_back(Json::makeNumber(report.softlocks.oneWayDoorCogs[i]));
    }
    soft.set("oneWayDoorCogs", std::move(oneWay));
    Json elevs = Json::makeArray();
    for ( std::size_t i = 0; i < std::min(limit, report.softlocks.elevatorsMissingCallSwitch.size()); ++i )
    {
        elevs.array.push_back(Json::makeNumber(report.softlocks.elevatorsMissingCallSwitch[i]));
    }
    soft.set("elevatorsMissingCallSwitch", std::move(elevs));
    Json pits = Json::makeArray();
    for ( std::size_t i = 0; i < std::min(limit, report.softlocks.untaggedLethalPits.size()); ++i )
    {
        const auto& pit = report.softlocks.untaggedLethalPits[i];
        Json row = Json::makeObject();
        row.set("sector", Json::makeNumber(pit.sector));
        row.set("dropHeight", rounded(pit.dropHeight));
        row.set("impactSpeed", rounded(pit.impactSpeed));
        row.set("fallDamage", rounded(pit.fallDamage));
        row.set("hasFallDeathFlag", Json::makeBool(pit.hasFallDeathFlag));
        row.set("hasWalkOutExit", Json::makeBool(pit.hasWalkOutExit));
        pits.array.push_back(std::move(row));
    }
    soft.set("untaggedLethalPits", std::move(pits));
    Json friendly = Json::makeArray();
    for ( std::size_t i = 0; i < std::min(limit, report.softlocks.friendlyCombatHazards.size()); ++i )
    {
        const auto& f = report.softlocks.friendlyCombatHazards[i];
        Json row = Json::makeObject();
        row.set("actorThing", Json::makeNumber(f.actorThing));
        row.set("template", Json::makeString(f.templateName));
        row.set("sector", Json::makeNumber(f.sector));
        row.set("alignment", rounded(f.alignment));
        row.set("hasNoTargetFlag", Json::makeBool(f.hasNoTargetFlag));
        row.set("nearbyHostileThing", Json::makeNumber(f.nearbyHostileThing));
        row.set("distanceToHostile", rounded(f.distanceToHostile));
        friendly.array.push_back(std::move(row));
    }
    soft.set("friendlyCombatHazards", std::move(friendly));
    out.set("softlocks", std::move(soft));

    Json issues = Json::makeArray();
    for ( std::size_t i = 0; i < std::min(limit, report.issues.size()); ++i )
    {
        const auto& iss = report.issues[i];
        Json row = Json::makeObject();
        row.set("severity", Json::makeString(severityString(iss.severity)));
        row.set("code", Json::makeString(iss.code));
        row.set("message", Json::makeString(iss.message));
        if ( iss.sector >= 0 ) row.set("sector", Json::makeNumber(iss.sector));
        if ( iss.thing >= 0 ) row.set("thing", Json::makeNumber(iss.thing));
        if ( iss.cog >= 0 ) row.set("cog", Json::makeNumber(iss.cog));
        issues.array.push_back(std::move(row));
    }
    out.set("issues", std::move(issues));
    return out;
}

sed::level::CoopRepairOptions parseRepairCoopReadinessOp(const Json& op)
{
    rejectUnknownFields(op,
        { "op", "tagLethalPits", "widenStart0Clearance", "minWalkableLedgeClearance", "lethalFallDamageThreshold" },
        "repairCoopReadiness", "repairCoopInvalidRequest");

    sed::level::CoopRepairOptions out{};
    out.tagLethalPits = readOptionalBool(op, "tagLethalPits", true, "repairCoopReadiness", "repairCoopInvalidRequest");
    out.widenStart0Clearance = readOptionalBool(op, "widenStart0Clearance", true, "repairCoopReadiness", "repairCoopInvalidRequest");
    out.minWalkableLedgeClearance = readOptionalDouble(
        op, "minWalkableLedgeClearance", sed::level::kCoopMinWalkableLedgeClearance, 0.05, 4.0,
        "repairCoopReadiness", "repairCoopInvalidRequest");
    out.lethalFallDamageThreshold = readOptionalDouble(
        op, "lethalFallDamageThreshold", sed::level::kCoopDefaultLethalFallDamage, 1.0, 1000.0,
        "repairCoopReadiness", "repairCoopInvalidRequest");
    return out;
}

Json coopRepairReportJson(const sed::level::CoopRepairReport& report)
{
    Json out = Json::makeObject();
    Json tagged = Json::makeArray();
    for ( const std::int32_t s : report.taggedFallDeathSectors )
    {
        tagged.array.push_back(Json::makeNumber(s));
    }
    out.set("taggedFallDeathSectors", std::move(tagged));
    out.set("start0Repositioned", Json::makeBool(report.start0Repositioned));
    if ( report.start0Repositioned )
    {
        out.set("start0Thing", Json::makeNumber(report.start0Thing));
        out.set("start0Sector", Json::makeNumber(report.start0Sector));
        out.set("oldStart0Position", vec3Json(report.oldStart0Position));
        out.set("newStart0Position", vec3Json(report.newStart0Position));
        out.set("oldStart0Clearance", rounded(report.oldStart0Clearance));
        out.set("newStart0Clearance", rounded(report.newStart0Clearance));
    }
    out.set("totalChanges", countJson(report.totalChanges));
    out.set("afterReady", Json::makeBool(report.afterAudit.ready));
    out.set("afterErrorCount", countJson(report.afterAudit.errorCount));
    out.set("afterWarningCount", countJson(report.afterAudit.warningCount));
    return out;
}

ParsedMpFlowAuditRequest parseMpFlowAuditRequest(const Json& request)
{
    rejectUnknownFields(request,
        { "schemaVersion", "inputSha256", "templateSource", "episodePath", "cogStringsPath",
          "eyeHeight", "minSpawnSeparation", "minRecommendedSpawns", "maxPickupParityRatio",
          "maxPickupHopSpread", "maxCtfHopAsymmetry", "limit" },
        "mp-flow-audit", "mpFlowAuditInvalidRequest");

    ParsedMpFlowAuditRequest out{};
    out.options.eyeHeight = readOptionalDouble(request, "eyeHeight", 0.157, 0.0, 2.0, "mp-flow-audit", "mpFlowAuditInvalidRequest");
    out.options.minSpawnSeparation = readOptionalDouble(request, "minSpawnSeparation", 0.50, 0.05, 50.0, "mp-flow-audit", "mpFlowAuditInvalidRequest");
    out.options.minRecommendedSpawns = readOptionalSize(request, "minRecommendedSpawns", sed::level::kJkWebRecommendedMinSpawns, 1, 32, "mp-flow-audit", "mpFlowAuditInvalidRequest");
    out.options.maxPickupParityRatio = readOptionalDouble(request, "maxPickupParityRatio", 2.5, 1.0, 100.0, "mp-flow-audit", "mpFlowAuditInvalidRequest");
    out.options.maxPickupHopSpread = readOptionalSize(request, "maxPickupHopSpread", 4, 0, 100, "mp-flow-audit", "mpFlowAuditInvalidRequest");
    out.options.maxCtfHopAsymmetry = readOptionalSize(request, "maxCtfHopAsymmetry", 2, 0, 100, "mp-flow-audit", "mpFlowAuditInvalidRequest");
    out.limit = readOptionalSize(request, "limit", 100, 1, 1000, "mp-flow-audit", "mpFlowAuditInvalidRequest");

    if ( const Json* ep = request.find("episodePath") )
    {
        if ( ep->type != Json::Type::String || ep->str.empty() )
        {
            usage("mp-flow-audit", "'episodePath' must be a non-empty file path", "mpFlowAuditInvalidRequest");
        }
        const std::string epText = readFileBytes(std::filesystem::path(ep->str), 4u << 20);
        std::istringstream iss(epText);
        out.options.episode = sed::assets::loadFromEpisodeJk(iss);
    }
    if ( const Json* cs = request.find("cogStringsPath") )
    {
        if ( cs->type != Json::Type::String || cs->str.empty() )
        {
            usage("mp-flow-audit", "'cogStringsPath' must be a non-empty file path", "mpFlowAuditInvalidRequest");
        }
        const std::string csText = readFileBytes(std::filesystem::path(cs->str), 4u << 20);
        std::istringstream iss(csText);
        out.options.cogStrings = sed::assets::loadFromCogStringsUni(iss);
    }
    return out;
}

Json mpFlowAuditReportJson(const sed::level::MpFlowAuditReport& report, const std::size_t limit)
{
    Json out = Json::makeObject();
    out.set("ready", Json::makeBool(report.ready));
    out.set("distinctSpawnCount", countJson(report.distinctSpawnCount));
    out.set("ringClusteringRisk", Json::makeBool(report.ringClusteringRisk));
    out.set("minPairwiseSeparation", rounded(report.minPairwiseSeparation));
    out.set("connectedComponentCount", countJson(report.connectedComponentCount));
    out.set("errorCount", countJson(report.errorCount));
    out.set("warningCount", countJson(report.warningCount));
    out.set("infoCount", countJson(report.infoCount));

    Json spawns = Json::makeArray();
    for ( std::size_t i = 0; i < std::min(limit, report.spawns.size()); ++i )
    {
        const auto& s = report.spawns[i];
        Json row = Json::makeObject();
        row.set("spawnIndex", countJson(s.spawnIndex));
        row.set("thingIndex", Json::makeNumber(s.thingIndex));
        row.set("sector", Json::makeNumber(s.sector));
        row.set("template", Json::makeString(s.templateName));
        row.set("position", vec3Json(s.position));
        row.set("yaw", rounded(s.yaw));
        row.set("team", Json::makeNumber(s.team));
        row.set("passableSectorDegree", countJson(s.passableSectorDegree));
        row.set("deadEndSector", Json::makeBool(s.deadEndSector));
        row.set("isolated", Json::makeBool(s.isolated));
        row.set("directLosCount", countJson(s.directLosCount));
        spawns.array.push_back(std::move(row));
    }
    out.set("spawns", std::move(spawns));

    const std::size_t n = report.spawns.size();
    Json losRows = Json::makeArray();
    Json hopRows = Json::makeArray();
    if ( n <= 64 && report.losMatrix.size() == n * n && report.portalHopMatrix.size() == n * n )
    {
        for ( std::size_t i = 0; i < n; ++i )
        {
            Json losRow = Json::makeArray();
            Json hopRow = Json::makeArray();
            for ( std::size_t j = 0; j < n; ++j )
            {
                losRow.array.push_back(Json::makeBool(report.losMatrix[i * n + j].clearLos));
                hopRow.array.push_back(Json::makeNumber(report.portalHopMatrix[i * n + j]));
            }
            losRows.array.push_back(std::move(losRow));
            hopRows.array.push_back(std::move(hopRow));
        }
    }
    out.set("losMatrix", std::move(losRows));
    out.set("portalHopMatrix", std::move(hopRows));

    Json sightlines = Json::makeArray();
    for ( std::size_t i = 0; i < std::min(limit, report.spawnKillSightlines.size()); ++i )
    {
        const auto& sl = report.spawnKillSightlines[i];
        Json row = Json::makeObject();
        row.set("firstSpawn", countJson(sl.firstSpawn));
        row.set("secondSpawn", countJson(sl.secondSpawn));
        row.set("firstThing", Json::makeNumber(sl.firstThing));
        row.set("secondThing", Json::makeNumber(sl.secondThing));
        row.set("distance", rounded(sl.distance));
        sightlines.array.push_back(std::move(row));
    }
    out.set("spawnKillSightlines", std::move(sightlines));

    Json isolated = Json::makeArray();
    for ( const std::size_t s : report.isolatedSpawns ) isolated.array.push_back(countJson(s));
    out.set("isolatedSpawns", std::move(isolated));

    Json deadEnds = Json::makeArray();
    for ( const std::size_t s : report.deadEndSpawns ) deadEnds.array.push_back(countJson(s));
    out.set("deadEndSpawns", std::move(deadEnds));

    Json unreach = Json::makeArray();
    for ( std::size_t i = 0; i < std::min(limit, report.unreachablePickups.size()); ++i )
    {
        unreach.array.push_back(Json::makeNumber(report.unreachablePickups[i]));
    }
    out.set("unreachablePickups", std::move(unreach));

    Json parity = Json::makeArray();
    for ( const auto& p : report.pickupParity )
    {
        Json row = Json::makeObject();
        row.set("category", Json::makeString(pickupCategoryString(p.category)));
        row.set("totalCount", countJson(p.totalCount));
        row.set("reachableCount", countJson(p.reachableCount));
        if ( p.minSpawnHops ) row.set("minSpawnHops", countJson(*p.minSpawnHops));
        if ( p.maxSpawnHops ) row.set("maxSpawnHops", countJson(*p.maxSpawnHops));
        if ( p.minSpawnDistance ) row.set("minSpawnDistance", rounded(*p.minSpawnDistance));
        if ( p.maxSpawnDistance ) row.set("maxSpawnDistance", rounded(*p.maxSpawnDistance));
        row.set("distanceParityRatio", rounded(p.distanceParityRatio));
        row.set("imbalanced", Json::makeBool(p.imbalanced));
        parity.array.push_back(std::move(row));
    }
    out.set("pickupParity", std::move(parity));

    Json ctf = Json::makeObject();
    ctf.set("detected", Json::makeBool(report.ctf.detected));
    ctf.set("redSpawnCount", countJson(report.ctf.redSpawnCount));
    ctf.set("blueSpawnCount", countJson(report.ctf.blueSpawnCount));
    if ( report.ctf.redToBlueFlagMinHops ) ctf.set("redToBlueFlagMinHops", countJson(*report.ctf.redToBlueFlagMinHops));
    if ( report.ctf.blueToRedFlagMinHops ) ctf.set("blueToRedFlagMinHops", countJson(*report.ctf.blueToRedFlagMinHops));
    if ( report.ctf.redToBlueFlagMinDistance ) ctf.set("redToBlueFlagMinDistance", rounded(*report.ctf.redToBlueFlagMinDistance));
    if ( report.ctf.blueToRedFlagMinDistance ) ctf.set("blueToRedFlagMinDistance", rounded(*report.ctf.blueToRedFlagMinDistance));
    ctf.set("hopAsymmetry", countJson(report.ctf.hopAsymmetry));
    ctf.set("distanceRatio", rounded(report.ctf.distanceRatio));
    ctf.set("asymmetric", Json::makeBool(report.ctf.asymmetric));
    out.set("ctf", std::move(ctf));

    Json ep = Json::makeObject();
    ep.set("episodeChecked", Json::makeBool(report.episodeCheck.episodeChecked));
    if ( report.episodeCheck.episodeType ) ep.set("episodeType", Json::makeNumber(*report.episodeCheck.episodeType));
    ep.set("hostTypeValid", Json::makeBool(report.episodeCheck.hostTypeValid));
    ep.set("cogStringsChecked", Json::makeBool(report.episodeCheck.cogStringsChecked));
    ep.set("missingLevelNameEntries", countJson(report.episodeCheck.missingLevelNameEntries));
    Json missingNames = Json::makeArray();
    for ( const auto& name : report.episodeCheck.missingLevelNames )
    {
        missingNames.array.push_back(Json::makeString(name));
    }
    ep.set("missingLevelNames", std::move(missingNames));
    out.set("episodeCheck", std::move(ep));

    Json issues = Json::makeArray();
    for ( std::size_t i = 0; i < std::min(limit, report.issues.size()); ++i )
    {
        const auto& iss = report.issues[i];
        Json row = Json::makeObject();
        row.set("severity", Json::makeString(severityString(iss.severity)));
        row.set("code", Json::makeString(iss.code));
        row.set("message", Json::makeString(iss.message));
        if ( iss.sector >= 0 ) row.set("sector", Json::makeNumber(iss.sector));
        if ( iss.thing >= 0 ) row.set("thing", Json::makeNumber(iss.thing));
        if ( iss.otherThing >= 0 ) row.set("otherThing", Json::makeNumber(iss.otherThing));
        issues.array.push_back(std::move(row));
    }
    out.set("issues", std::move(issues));
    return out;
}

ParsedOpenJkdf2VerifyRequest parseOpenJkdf2VerifyRequest(const Json& request)
{
    rejectUnknownFields(request,
        { "schemaVersion", "inputSha256", "episode", "map", "presets", "savedViewpoints", "maxShots",
          "width", "height", "frame", "timeoutMs", "eyeHeight", "defaultFov", "backend", "software", "noHud",
          "includeRenderProbe", "includeNetworkGraphicsRun", "renderProbeBloom", "renderProbeSsao",
          "startupDir", "episodeFiles", "fogJsonPath", "jkgmDir", "gradeReceipt" },
        "openjkdf2-verify-plan", "openjkdf2VerifyInvalidRequest");

    ParsedOpenJkdf2VerifyRequest out{};
    auto& opts = out.options;
    opts.episode = readOptionalString(request, "episode", opts.episode, "openjkdf2-verify-plan", "openjkdf2VerifyInvalidRequest");
    opts.map = readOptionalString(request, "map", opts.map, "openjkdf2-verify-plan", "openjkdf2VerifyInvalidRequest");
    opts.maxShots = readOptionalSize(request, "maxShots", opts.maxShots, 1, 16, "openjkdf2-verify-plan", "openjkdf2VerifyInvalidRequest");
    opts.width = static_cast<std::int32_t>(readOptionalSize(request, "width", static_cast<std::size_t>(opts.width), 64, 2048, "openjkdf2-verify-plan", "openjkdf2VerifyInvalidRequest"));
    opts.height = static_cast<std::int32_t>(readOptionalSize(request, "height", static_cast<std::size_t>(opts.height), 64, 2048, "openjkdf2-verify-plan", "openjkdf2VerifyInvalidRequest"));
    opts.frame = static_cast<std::int32_t>(readOptionalSize(request, "frame", static_cast<std::size_t>(opts.frame), 1, 120, "openjkdf2-verify-plan", "openjkdf2VerifyInvalidRequest"));
    opts.timeoutMs = static_cast<std::int32_t>(readOptionalSize(request, "timeoutMs", static_cast<std::size_t>(opts.timeoutMs), 1000, 60000, "openjkdf2-verify-plan", "openjkdf2VerifyInvalidRequest"));
    opts.eyeHeight = readOptionalDouble(request, "eyeHeight", opts.eyeHeight, 0.0, 2.0, "openjkdf2-verify-plan", "openjkdf2VerifyInvalidRequest");
    opts.defaultFov = readOptionalDouble(request, "defaultFov", opts.defaultFov, 20.0, 140.0, "openjkdf2-verify-plan", "openjkdf2VerifyInvalidRequest");
    opts.backend = readOptionalString(request, "backend", opts.backend, "openjkdf2-verify-plan", "openjkdf2VerifyInvalidRequest");
    if ( opts.backend != "sdl-offscreen" && opts.backend != "xvfb" && opts.backend != "native" )
    {
        usage("openjkdf2-verify-plan", "'backend' must be 'sdl-offscreen', 'xvfb', or 'native'", "openjkdf2VerifyInvalidRequest");
    }
    opts.software = readOptionalBool(request, "software", opts.software, "openjkdf2-verify-plan", "openjkdf2VerifyInvalidRequest");
    opts.noHud = readOptionalBool(request, "noHud", opts.noHud, "openjkdf2-verify-plan", "openjkdf2VerifyInvalidRequest");
    opts.includeRenderProbe = readOptionalBool(request, "includeRenderProbe", opts.includeRenderProbe, "openjkdf2-verify-plan", "openjkdf2VerifyInvalidRequest");
    opts.includeNetworkGraphicsRun = readOptionalBool(request, "includeNetworkGraphicsRun", opts.includeNetworkGraphicsRun, "openjkdf2-verify-plan", "openjkdf2VerifyInvalidRequest");
    opts.renderProbeBloom = readOptionalBool(request, "renderProbeBloom", opts.renderProbeBloom, "openjkdf2-verify-plan", "openjkdf2VerifyInvalidRequest");
    opts.renderProbeSsao = readOptionalBool(request, "renderProbeSsao", opts.renderProbeSsao, "openjkdf2-verify-plan", "openjkdf2VerifyInvalidRequest");
    opts.startupDir = readOptionalString(request, "startupDir", {}, "openjkdf2-verify-plan", "openjkdf2VerifyInvalidRequest");
    opts.fogJsonPath = readOptionalString(request, "fogJsonPath", {}, "openjkdf2-verify-plan", "openjkdf2VerifyInvalidRequest");
    opts.jkgmDir = readOptionalString(request, "jkgmDir", {}, "openjkdf2-verify-plan", "openjkdf2VerifyInvalidRequest");

    if ( const Json* presets = request.find("presets") )
    {
        if ( presets->type != Json::Type::Array || presets->array.empty() || presets->array.size() > 4 )
        {
            usage("openjkdf2-verify-plan", "'presets' must be an array of 1..4 preset names", "openjkdf2VerifyInvalidRequest");
        }
        opts.presets.clear();
        for ( const Json& p : presets->array )
        {
            if ( p.type != Json::Type::String )
            {
                usage("openjkdf2-verify-plan", "'presets' entries must be strings", "openjkdf2VerifyInvalidRequest");
            }
            const auto parsed = sed::level::parseOpenJkdf2GfxPreset(p.str);
            if ( !parsed )
            {
                usage("openjkdf2-verify-plan", "unknown preset '" + p.str + "' (expected classic|modern|ultra|pathtrace)", "openjkdf2VerifyInvalidRequest");
            }
            opts.presets.push_back(*parsed);
        }
    }

    if ( const Json* epFiles = request.find("episodeFiles") )
    {
        if ( epFiles->type != Json::Type::Array || epFiles->array.size() > 32 )
        {
            usage("openjkdf2-verify-plan", "'episodeFiles' must be an array of up to 32 file paths", "openjkdf2VerifyInvalidRequest");
        }
        for ( const Json& item : epFiles->array )
        {
            if ( item.type != Json::Type::String || item.str.empty() )
            {
                usage("openjkdf2-verify-plan", "'episodeFiles' entries must be non-empty strings", "openjkdf2VerifyInvalidRequest");
            }
            opts.episodeFiles.push_back(item.str);
        }
    }

    if ( const Json* vps = request.find("savedViewpoints") )
    {
        if ( vps->type != Json::Type::Array || vps->array.size() > 32 )
        {
            usage("openjkdf2-verify-plan", "'savedViewpoints' must be an array of up to 32 objects", "openjkdf2VerifyInvalidRequest");
        }
        for ( const Json& vp : vps->array )
        {
            if ( !vp.isObject() )
            {
                usage("openjkdf2-verify-plan", "'savedViewpoints' entries must be objects", "openjkdf2VerifyInvalidRequest");
            }
            sed::level::VerificationSavedViewpoint sv{};
            sv.name = readOptionalString(vp, "name", "view", "openjkdf2-verify-plan", "openjkdf2VerifyInvalidRequest");
            sv.position = parseVec3Field(vp, "position", "openjkdf2-verify-plan", "openjkdf2VerifyInvalidRequest");
            sv.pyr = parseVec3Field(vp, "pyr", "openjkdf2-verify-plan", "openjkdf2VerifyInvalidRequest");
            sv.fov = readOptionalDouble(vp, "fov", opts.defaultFov, 20.0, 140.0, "openjkdf2-verify-plan", "openjkdf2VerifyInvalidRequest");
            if ( const Json* sec = vp.find("sector") )
            {
                if ( sec->type != Json::Type::Number || !sec->isInteger() || sec->number < 0.0 )
                {
                    usage("openjkdf2-verify-plan", "savedViewpoint 'sector' must be a nonnegative integer", "openjkdf2VerifyInvalidRequest");
                }
                sv.sector = static_cast<std::int32_t>(sec->number);
            }
            opts.savedViewpoints.push_back(std::move(sv));
        }
    }

    if ( const Json* gradeReq = request.find("gradeReceipt") )
    {
        if ( !gradeReq->isObject() )
        {
            usage("openjkdf2-verify-plan", "'gradeReceipt' must be an object", "openjkdf2VerifyInvalidRequest");
        }
        out.hasGradeReceipt = true;
        out.gradeOptions.minMeanLuma8 = readOptionalDouble(*gradeReq, "minMeanLuma8", 2.0, 0.0, 255.0, "openjkdf2-verify-plan", "openjkdf2VerifyInvalidRequest");
        out.gradeOptions.requireSha256 = readOptionalBool(*gradeReq, "requireSha256", true, "openjkdf2-verify-plan", "openjkdf2VerifyInvalidRequest");
        out.gradeOptions.requireNonBlack = readOptionalBool(*gradeReq, "requireNonBlack", true, "openjkdf2-verify-plan", "openjkdf2VerifyInvalidRequest");
        out.gradeOptions.requireDistinctPresets = readOptionalBool(*gradeReq, "requireDistinctPresets", false, "openjkdf2-verify-plan", "openjkdf2VerifyInvalidRequest");
        out.gradeOptions.minExpectedJkgmUploads = readOptionalSize(*gradeReq, "minExpectedJkgmUploads", 0, 0, 4096, "openjkdf2-verify-plan", "openjkdf2VerifyInvalidRequest");

        if ( const Json* shots = gradeReq->find("shots") )
        {
            if ( shots->type != Json::Type::Array )
            {
                usage("openjkdf2-verify-plan", "'gradeReceipt.shots' must be an array", "openjkdf2VerifyInvalidRequest");
            }
            for ( const Json& s : shots->array )
            {
                if ( !s.isObject() ) continue;
                sed::level::OpenJkdf2ShotReceipt rec{};
                rec.name = readOptionalString(s, "name", "shot", "openjkdf2-verify-plan", "openjkdf2VerifyInvalidRequest");
                rec.preset = readOptionalString(s, "preset", "classic", "openjkdf2-verify-plan", "openjkdf2VerifyInvalidRequest");
                rec.ok = readOptionalBool(s, "ok", false, "openjkdf2-verify-plan", "openjkdf2VerifyInvalidRequest");
                rec.width = static_cast<std::int32_t>(readOptionalSize(s, "width", 0, 0, 8192, "openjkdf2-verify-plan", "openjkdf2VerifyInvalidRequest"));
                rec.height = static_cast<std::int32_t>(readOptionalSize(s, "height", 0, 0, 8192, "openjkdf2-verify-plan", "openjkdf2VerifyInvalidRequest"));
                if ( const Json* luma = s.find("meanLuma8"); luma && luma->type == Json::Type::Number && std::isfinite(luma->number) )
                {
                    rec.meanLuma8 = luma->number;
                }
                rec.allBlack = readOptionalBool(s, "allBlack", false, "openjkdf2-verify-plan", "openjkdf2VerifyInvalidRequest");
                rec.pngSha256 = readOptionalString(s, "pngSha256", {}, "openjkdf2-verify-plan", "openjkdf2VerifyInvalidRequest");
                rec.ppmSha256 = readOptionalString(s, "ppmSha256", {}, "openjkdf2-verify-plan", "openjkdf2VerifyInvalidRequest");
                rec.glRenderer = readOptionalString(s, "glRenderer", {}, "openjkdf2-verify-plan", "openjkdf2VerifyInvalidRequest");
                rec.sdlVideoDriver = readOptionalString(s, "sdlVideoDriver", {}, "openjkdf2-verify-plan", "openjkdf2VerifyInvalidRequest");
                rec.error = readOptionalString(s, "error", {}, "openjkdf2-verify-plan", "openjkdf2VerifyInvalidRequest");
                out.receiptShots.push_back(std::move(rec));
            }
        }
        if ( const Json* stdoutText = gradeReq->find("renderProbeStdout"); stdoutText && stdoutText->type == Json::Type::String )
        {
            out.receiptJkgmUploads = sed::level::parseRenderProbeJkgmUploads(stdoutText->str);
        }
        if ( const Json* uploads = gradeReq->find("jkgmUploads"); uploads && uploads->type == Json::Type::Array )
        {
            for ( const Json& u : uploads->array )
            {
                if ( !u.isObject() ) continue;
                sed::level::RenderProbeJkgmUpload rec{};
                rec.status = readOptionalString(u, "status", {}, "openjkdf2-verify-plan", "openjkdf2VerifyInvalidRequest");
                rec.kind = readOptionalString(u, "kind", {}, "openjkdf2-verify-plan", "openjkdf2VerifyInvalidRequest");
                rec.material = readOptionalString(u, "material", {}, "openjkdf2-verify-plan", "openjkdf2VerifyInvalidRequest");
                rec.pack = readOptionalString(u, "pack", {}, "openjkdf2-verify-plan", "openjkdf2VerifyInvalidRequest");
                rec.signature = readOptionalString(u, "signature", {}, "openjkdf2-verify-plan", "openjkdf2VerifyInvalidRequest");
                rec.path = readOptionalString(u, "path", {}, "openjkdf2-verify-plan", "openjkdf2VerifyInvalidRequest");
                rec.cel = static_cast<std::int32_t>(readOptionalSize(u, "cel", 0, 0, 1024, "openjkdf2-verify-plan", "openjkdf2VerifyInvalidRequest"));
                if ( !rec.status.empty() )
                {
                    rec.uploaded = sed::text::iequalsAscii(rec.status, "uploaded");
                }
                else if ( const Json* up = u.find("uploaded"); up && up->type == Json::Type::Bool )
                {
                    rec.uploaded = up->boolean;
                    rec.status = up->boolean ? "uploaded" : "failed";
                }
                else
                {
                    rec.uploaded = false;
                }
                out.receiptJkgmUploads.push_back(std::move(rec));
            }
        }
    }

    return out;
}

Json openJkdf2VerifyPlanJson(
    const sed::level::OpenJkdf2VerifyPlan& plan,
    const ParsedOpenJkdf2VerifyRequest& parsed)
{
    Json planObj = Json::makeObject();
    planObj.set("schemaVersion", Json::makeNumber(plan.schemaVersion));
    planObj.set("mcpProtocolTarget", Json::makeString(plan.mcpProtocolTarget));
    planObj.set("captureFormat", Json::makeString(plan.captureFormat));
    planObj.set("game", Json::makeString(plan.game));
    planObj.set("episode", Json::makeString(plan.episode));
    planObj.set("map", Json::makeString(plan.map));
    planObj.set("backend", Json::makeString(plan.backend));
    planObj.set("software", Json::makeBool(plan.software));
    planObj.set("noHud", Json::makeBool(plan.noHud));
    planObj.set("includeRenderProbe", Json::makeBool(plan.includeRenderProbe));
    planObj.set("includeNetworkGraphicsRun", Json::makeBool(plan.includeNetworkGraphicsRun));
    if ( !plan.startupDir.empty() ) planObj.set("startupDir", Json::makeString(plan.startupDir));
    if ( !plan.fogJsonPath.empty() ) planObj.set("fogJsonPath", Json::makeString(plan.fogJsonPath));
    if ( !plan.jkgmDir.empty() ) planObj.set("jkgmDir", Json::makeString(plan.jkgmDir));
    Json epFiles = Json::makeArray();
    for ( const auto& f : plan.episodeFiles ) epFiles.array.push_back(Json::makeString(f));
    planObj.set("episodeFiles", std::move(epFiles));

    Json shotsArr = Json::makeArray();
    Json manifestsArr = Json::makeArray();
    for ( const auto& shot : plan.shots )
    {
        Json s = Json::makeObject();
        s.set("name", Json::makeString(shot.name));
        s.set("source", Json::makeString(shot.source));
        s.set("sector", Json::makeNumber(shot.sector));
        s.set("pos", vec3Json(shot.pos));
        s.set("pyr", vec3Json(shot.pyr));
        s.set("fov", rounded(shot.fov));
        s.set("width", Json::makeNumber(shot.width));
        s.set("height", Json::makeNumber(shot.height));
        s.set("frame", Json::makeNumber(shot.frame));
        s.set("timeoutMs", Json::makeNumber(shot.timeoutMs));
        shotsArr.array.push_back(std::move(s));

        Json m = Json::makeObject();
        m.set("name", Json::makeString(shot.name));
        m.set("sedEngineCaptureV1", Json::makeString(sed::level::formatSedEngineCaptureV1(shot, shot.name + ".ppm")));
        manifestsArr.array.push_back(std::move(m));
    }
    planObj.set("shots", std::move(shotsArr));
    planObj.set("manifests", std::move(manifestsArr));

    Json presetsArr = Json::makeArray();
    for ( const auto& pp : plan.presets )
    {
        Json p = Json::makeObject();
        p.set("preset", Json::makeString(pp.presetName));
        p.set("cliFlag", Json::makeString(pp.cliFlag));
        p.set("envVarName", Json::makeString(pp.envVarName));
        p.set("envVarValue", Json::makeString(pp.envVarValue));
        p.set("bloom", Json::makeBool(pp.bloom));
        p.set("ssao", Json::makeBool(pp.ssao));
        presetsArr.array.push_back(std::move(p));
    }
    planObj.set("presets", std::move(presetsArr));

    Json out = Json::makeObject();
    out.set("plan", std::move(planObj));
    out.set("shotCount", countJson(plan.shots.size()));
    out.set("presetCount", countJson(plan.presets.size()));

    if ( parsed.hasGradeReceipt )
    {
        const auto grade = sed::level::gradeOpenJkdf2VerifyReceipt(
            parsed.receiptShots, parsed.receiptJkgmUploads, parsed.gradeOptions);
        Json g = Json::makeObject();
        g.set("passed", Json::makeBool(grade.passed));
        g.set("totalShots", countJson(grade.totalShots));
        g.set("passedShots", countJson(grade.passedShots));
        g.set("allBlackShots", countJson(grade.allBlackShots));
        g.set("missingSha256Shots", countJson(grade.missingSha256Shots));
        g.set("jkgmUploadCount", countJson(grade.jkgmUploadCount));
        g.set("jkgmFailedUploadCount", countJson(grade.jkgmFailedUploadCount));
        g.set("presetPairsChecked", countJson(grade.presetPairsChecked));
        g.set("identicalPresetPairs", countJson(grade.identicalPresetPairs));
        Json fails = Json::makeArray();
        for ( const auto& f : grade.failures ) fails.array.push_back(Json::makeString(f));
        g.set("failures", std::move(fails));
        Json warns = Json::makeArray();
        for ( const auto& w : grade.warnings ) warns.array.push_back(Json::makeString(w));
        g.set("warnings", std::move(warns));
        out.set("receiptGrade", std::move(g));
    }
    return out;
}

Json coopAuditRequestSchema()
{
    Json templatesChoice = Json::makeObject();
    Json alts = Json::makeArray();
    alts.array.push_back(makeStringRule(1));
    Json boundObj = makeSchemaObject({ { "path", makeStringRule(1) }, { "sha256", makeHashRule() } });
    Json req = Json::makeArray();
    req.array = { Json::makeString("path"), Json::makeString("sha256") };
    boundObj.set("required", std::move(req));
    alts.array.push_back(std::move(boundObj));
    templatesChoice.set("oneOf", std::move(alts));

    Json cogSourcesRule = makeType("object");
    cogSourcesRule.set("additionalProperties", makeType("string"));
    Json aiAlignRule = makeType("object");
    aiAlignRule.set("additionalProperties", makeType("number"));

    Json result = makeSchemaObject({
        { "schemaVersion", makeNumberRule(1, 1, true) },
        { "inputSha256", makeHashRule() },
        { "resourceRoots", makeArrayRule(makeStringRule(1)) },
        { "gobs", makeArrayRule(makeStringRule(1)) },
        { "templateSource", std::move(templatesChoice) },
        { "episodePath", makeStringRule(1) },
        { "cogSources", std::move(cogSourcesRule) },
        { "aiAlignments", std::move(aiAlignRule) },
        { "minWalkableLedgeClearance", makeNumberRule(0.05, 4.0) },
        { "lethalFallDamageThreshold", makeNumberRule(1.0, 1000.0) },
        { "limit", makeNumberRule(1, 1000, true) },
    });
    result.set("$schema", Json::makeString(std::string(kSchemaDialect)));
    result.set("title", Json::makeString("RED OpenJKDF2 Online Co-op audit request"));
    return result;
}

Json mpFlowAuditRequestSchema()
{
    Json templatesChoice = Json::makeObject();
    Json alts = Json::makeArray();
    alts.array.push_back(makeStringRule(1));
    Json boundObj = makeSchemaObject({ { "path", makeStringRule(1) }, { "sha256", makeHashRule() } });
    Json req = Json::makeArray();
    req.array = { Json::makeString("path"), Json::makeString("sha256") };
    boundObj.set("required", std::move(req));
    alts.array.push_back(std::move(boundObj));
    templatesChoice.set("oneOf", std::move(alts));

    Json result = makeSchemaObject({
        { "schemaVersion", makeNumberRule(1, 1, true) },
        { "inputSha256", makeHashRule() },
        { "templateSource", std::move(templatesChoice) },
        { "episodePath", makeStringRule(1) },
        { "cogStringsPath", makeStringRule(1) },
        { "eyeHeight", makeNumberRule(0.0, 2.0) },
        { "minSpawnSeparation", makeNumberRule(0.05, 50.0) },
        { "minRecommendedSpawns", makeNumberRule(1, 32, true) },
        { "maxPickupParityRatio", makeNumberRule(1.0, 100.0) },
        { "maxPickupHopSpread", makeNumberRule(0, 100, true) },
        { "maxCtfHopAsymmetry", makeNumberRule(0, 100, true) },
        { "limit", makeNumberRule(1, 1000, true) },
    });
    result.set("$schema", Json::makeString(std::string(kSchemaDialect)));
    result.set("title", Json::makeString("RED JKWeb 32-player MP flow audit request"));
    return result;
}

Json openJkdf2VerifyPlanRequestSchema()
{
    Json presetEnum = makeType("string");
    Json presetVals = Json::makeArray();
    presetVals.array = {
        Json::makeString("classic"),
        Json::makeString("modern"),
        Json::makeString("ultra"),
        Json::makeString("pathtrace"),
    };
    presetEnum.set("enum", std::move(presetVals));

    Json backendEnum = makeType("string");
    Json backendVals = Json::makeArray();
    backendVals.array = {
        Json::makeString("sdl-offscreen"),
        Json::makeString("xvfb"),
        Json::makeString("native"),
    };
    backendEnum.set("enum", std::move(backendVals));

    Json vec3Rule = makeArrayRule(makeType("number"), 3, 3);
    Json vpRule = makeSchemaObject({
        { "name", makeStringRule(1) },
        { "position", vec3Rule },
        { "pyr", vec3Rule },
        { "fov", makeNumberRule(20.0, 140.0) },
        { "sector", makeNumberRule(0, 1000000, true) },
    });
    Json vpReq = Json::makeArray();
    vpReq.array = { Json::makeString("position"), Json::makeString("pyr") };
    vpRule.set("required", std::move(vpReq));

    Json gradeReceiptRule = makeType("object");
    gradeReceiptRule.set("additionalProperties", Json::makeBool(true));

    Json result = makeSchemaObject({
        { "schemaVersion", makeNumberRule(1, 1, true) },
        { "inputSha256", makeHashRule() },
        { "episode", makeStringRule(1) },
        { "map", makeStringRule(1) },
        { "presets", makeArrayRule(std::move(presetEnum), 1, 4) },
        { "savedViewpoints", makeArrayRule(std::move(vpRule), 0, 32) },
        { "maxShots", makeNumberRule(1, 16, true) },
        { "width", makeNumberRule(64, 2048, true) },
        { "height", makeNumberRule(64, 2048, true) },
        { "frame", makeNumberRule(1, 120, true) },
        { "timeoutMs", makeNumberRule(1000, 60000, true) },
        { "eyeHeight", makeNumberRule(0.0, 2.0) },
        { "defaultFov", makeNumberRule(20.0, 140.0) },
        { "backend", std::move(backendEnum) },
        { "software", makeType("boolean") },
        { "noHud", makeType("boolean") },
        { "includeRenderProbe", makeType("boolean") },
        { "includeNetworkGraphicsRun", makeType("boolean") },
        { "renderProbeBloom", makeType("boolean") },
        { "renderProbeSsao", makeType("boolean") },
        { "startupDir", makeStringRule(1) },
        { "episodeFiles", makeArrayRule(makeStringRule(1), 0, 32) },
        { "fogJsonPath", makeStringRule(1) },
        { "jkgmDir", makeStringRule(1) },
        { "gradeReceipt", std::move(gradeReceiptRule) },
    });
    result.set("$schema", Json::makeString(std::string(kSchemaDialect)));
    result.set("title", Json::makeString("RED OpenJKDF2 MCP 1.3.0 verification plan request"));
    return result;
}

} // namespace sed_agent
