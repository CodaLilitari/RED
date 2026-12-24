#include "sed/level/static_thing_and_headroom.hpp"

#include "sed/assets/cog_schema.hpp"
#include "sed/level/cog_bindings.hpp"
#include "sed/level/geometry.hpp"
#include "sed/level/thing.hpp"
#include "sed/text.hpp"
#include "sed/values.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <limits>
#include <map>
#include <numeric>
#include <set>
#include <sstream>
#include <unordered_map>
#include <unordered_set>

namespace sed::level
{
namespace
{

bool iequals(const std::string_view a, const std::string_view b) noexcept
{
    return sed::text::iequalsAscii(a, b);
}

std::string lowerAscii(const std::string_view s)
{
    return sed::text::lowerAscii(s);
}

const ThingTemplate* findTplAny(
    const Level& level,
    const assets::Templates* const catalog,
    const std::string_view name) noexcept
{
    for ( const auto& t : level.templates )
    {
        if ( iequals(t.name, name) )
        {
            return &t;
        }
    }
    return catalog ? catalog->find(name) : nullptr;
}

std::string findChainStringField(
    const Level& level,
    const assets::Templates* const catalog,
    const std::string_view leafName,
    const std::string_view fieldName)
{
    std::string cur(leafName);
    for ( int depth = 0; depth < 32 && !cur.empty() && !iequals(cur, "none"); ++depth )
    {
        const ThingTemplate* tpl = findTplAny(level, catalog, cur);
        if ( !tpl )
        {
            break;
        }
        for ( const auto& v : tpl->values )
        {
            if ( iequals(v.name, fieldName) )
            {
                return sed::text::trim(v.stringValue.empty() ? v.asString() : v.stringValue);
            }
        }
        cur = tpl->parent;
    }
    return {};
}

std::string findCatalogChainStringField(
    const assets::Templates& catalog,
    const std::string_view leafName,
    const std::string_view fieldName)
{
    if ( const TplValue* val = catalog.findField(leafName, fieldName) )
    {
        return sed::text::trim(val->stringValue.empty() ? val->asString() : val->stringValue);
    }
    return {};
}

std::string effectiveThingStringField(
    const Level& level,
    const assets::Templates* const catalog,
    const Thing& thing,
    const std::string_view fieldName)
{
    for ( const auto& v : thing.values )
    {
        if ( iequals(v.name, fieldName) )
        {
            return sed::text::trim(v.stringValue.empty() ? v.asString() : v.stringValue);
        }
    }
    return findChainStringField(level, catalog, thing.templateName, fieldName);
}

bool parseCogSlotInt(const Level& level, const CogValue& cv, std::int32_t& out) noexcept
{
    if ( cv.type == ValueType::ptr || cv.type == ValueType::integer )
    {
        out = cv.intValue;
        return true;
    }
    const std::string raw = sed::text::trim(cv.stringValue.empty() ? cv.asJedString(level) : cv.stringValue);
    return tryParseCogIndex(raw, out);
}

std::unordered_map<std::string, assets::CogSchema> loadSchemasForPlacedCogs(
    const Level& level,
    const assets::ResourceLocator* const resources)
{
    std::unordered_map<std::string, assets::CogSchema> out{};
    if ( !resources )
    {
        return out;
    }
    for ( const Cog& cog : level.cogs )
    {
        const std::string key = lowerAscii(cog.name);
        if ( key.empty() || out.contains(key) )
        {
            continue;
        }
        if ( const auto text = resources->tryReadText(cog.name) )
        {
            out.emplace(key, assets::parseCogSchema(cog.name, *text));
        }
    }
    return out;
}

std::unordered_set<std::int32_t> collectCogBoundThings(
    const Level& level,
    const assets::ResourceLocator* const resources)
{
    std::unordered_set<std::int32_t> bound{};
    const auto schemas = loadSchemasForPlacedCogs(level, resources);
    for ( const Cog& cog : level.cogs )
    {
        std::vector<const assets::CogSymbol*> schemaParams{};
        if ( const auto it = schemas.find(lowerAscii(cog.name)); it != schemas.end() && it->second.isComplete() )
        {
            schemaParams = it->second.levelValues();
        }
        for ( std::size_t p = 0; p < cog.values.size(); ++p )
        {
            const CogValue& cv = cog.values[p];
            CogType kind = cv.cogType;
            if ( kind == CogType::unk && p < schemaParams.size() && schemaParams[p] != nullptr )
            {
                kind = schemaParams[p]->cogType();
            }
            if ( kind == CogType::thing )
            {
                std::int32_t idx = -1;
                if ( parseCogSlotInt(level, cv, idx) && idx >= 0 )
                {
                    bound.insert(idx);
                }
            }
        }
    }
    return bound;
}

std::size_t countSpawnerCallsInText(const std::string_view cogText)
{
    std::size_t count = 0;
    std::istringstream in{ std::string(cogText) };
    std::string line;
    bool inCode = false;
    while ( std::getline(in, line) )
    {
        sed::text::stripHashComment(line);
        const std::string low = lowerAscii(sed::text::trim(line));
        if ( low == "code" )
        {
            inCode = true;
            continue;
        }
        if ( inCode && low == "end" )
        {
            break;
        }
        if ( !inCode )
        {
            continue;
        }
        for ( const std::string_view needle : { "creatething(", "createthingnr(", "createthingatpos(", "createthingatposnr(", "fireprojectile(" } )
        {
            std::size_t pos = low.find(needle);
            while ( pos != std::string::npos )
            {
                ++count;
                pos = low.find(needle, pos + needle.size());
            }
        }
    }
    return count;
}

double boxSurfaceArea(const TBox& b) noexcept
{
    const double dx = std::max(0.0, b.x2 - b.x1);
    const double dy = std::max(0.0, b.y2 - b.y1);
    const double dz = std::max(0.0, b.z2 - b.z1);
    return 2.0 * (dx * dy + dy * dz + dz * dx);
}

TBox unionBox(const TBox& a, const TBox& b) noexcept
{
    TBox out{};
    out.Set(
        std::min(a.x1, b.x1),
        std::min(a.y1, b.y1),
        std::min(a.z1, b.z1),
        std::max(a.x2, b.x2),
        std::max(a.y2, b.y2),
        std::max(a.z2, b.z2));
    return out;
}

struct PreparedStaticMember
{
    std::int32_t thingIndex{ -1 };
    std::int32_t sector{ -1 };
    std::int32_t collide{ 0 };
    std::uint32_t flags{ 0 };
    TVector position{};
    VecRotData rot{};
    assets::Model3do rawModel{};     // local meshes rotated by Thing orientation (centered at Thing origin)
    TBox worldBox{};
    std::size_t totalVertices{};
    std::size_t totalTexVertices{};
    std::size_t totalFaces{};
};

PreparedStaticMember buildPreparedStaticMember(
    const Thing& thing,
    const std::int32_t thingIndex,
    const std::int32_t collide,
    const std::uint32_t flags,
    const std::span<const std::byte> modelBytes)
{
    PreparedStaticMember m{};
    m.thingIndex = thingIndex;
    m.sector = thing.sector;
    m.collide = collide;
    m.flags = flags;
    m.position = { thing.x, thing.y, thing.z };
    calcRotVecData(m.rot, thing.pch, thing.yaw, thing.rol);

    // For collide == 3, retail sithCollide tests mesh faces in root model space (ignoring HNode offsets);
    // for collide == 0, load hierarchy-transformed meshes so each member sits cleanly in Thing-local space.
    assets::Model3doLoadOptions loadOpts{};
    loadOpts.lod = 0;
    loadOpts.applyHierarchyTransforms = (collide == 0);
    m.rawModel = assets::loadFrom3DO(modelBytes, loadOpts);
    m.rawModel.version = 2.1;
    m.rawModel.geosetCount = 1;
    m.rawModel.hierarchyTransformsApplied = false;

    double minX = std::numeric_limits<double>::infinity();
    double minY = std::numeric_limits<double>::infinity();
    double minZ = std::numeric_limits<double>::infinity();
    double maxX = -std::numeric_limits<double>::infinity();
    double maxY = -std::numeric_limits<double>::infinity();
    double maxZ = -std::numeric_limits<double>::infinity();

    for ( auto& mesh : m.rawModel.meshes )
    {
        double localR = 0.0;
        for ( auto& v : mesh.vertices )
        {
            TVector p{ v.x, v.y, v.z };
            rotVecByData(p, m.rot);
            v.x = p.x;
            v.y = p.y;
            v.z = p.z;
            localR = std::max(localR, p.Length());

            const TVector wp = p + m.position;
            minX = std::min(minX, wp.x);
            minY = std::min(minY, wp.y);
            minZ = std::min(minZ, wp.z);
            maxX = std::max(maxX, wp.x);
            maxY = std::max(maxY, wp.y);
            maxZ = std::max(maxZ, wp.z);
        }
        mesh.radius = localR;
        mesh.authoredRadius = localR;
        for ( auto& vn : mesh.vertexNormals )
        {
            rotVecByData(vn, m.rot);
        }
        for ( auto& fn : mesh.faceNormals )
        {
            rotVecByData(fn, m.rot);
        }
        m.totalVertices += mesh.vertices.size();
        m.totalTexVertices += mesh.texVertices.size();
        m.totalFaces += mesh.faces.size();
    }

    if ( !std::isfinite(minX) )
    {
        minX = maxX = m.position.x;
        minY = maxY = m.position.y;
        minZ = maxZ = m.position.z;
    }
    m.worldBox.Set(minX, minY, minZ, maxX, maxY, maxZ);
    return m;
}

std::string flexCompact(const double v)
{
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(6) << v;
    return oss.str();
}

std::string hexFlags(const std::uint32_t f)
{
    std::ostringstream oss;
    oss << "0x" << std::hex << f;
    return oss.str();
}

} // namespace

bool RuntimeHeadroomReport::hasErrors() const noexcept
{
    for ( const auto& f : findings )
    {
        if ( f.severity == HeadroomFindingSeverity::Error )
        {
            return true;
        }
    }
    return false;
}

bool RuntimeHeadroomReport::hasFinding(const std::string_view code) const noexcept
{
    for ( const auto& f : findings )
    {
        if ( f.code == code )
        {
            return true;
        }
    }
    return false;
}

RuntimeHeadroomReport auditRuntimeThingAndPoolHeadroom(
    const Level& level,
    const assets::Templates* const catalogTemplates,
    const RuntimeHeadroomOptions& options)
{
    RuntimeHeadroomReport report{};
    const EngineProfileId effectiveProfile = options.engineProfile.value_or(
        options.retailProfile ? defaultRetailProfileForLevel(level) : EngineProfileId::OpenJkdf2MotsFixes);
    const EngineProfileSpec& profileSpec = engineProfileSpec(effectiveProfile);
    const bool enforceRetail639 = options.engineProfile.has_value()
        ? profileSpec.isRetail
        : options.retailProfile;
    const std::size_t effectiveSlotLimit = enforceRetail639
        ? static_cast<std::size_t>(options.maxRetailSlots)
        : profileSpec.maxWorldThings;

    report.effectiveEngineProfile = effectiveProfile;
    report.profileThingSlotLimit = effectiveSlotLimit;
    report.placedThingCount = level.things.size();
    report.exportedWorldThingsHeader = level.things.size() + static_cast<std::size_t>(level.exportBufferExtras.things);

    for ( const Thing& th : level.things )
    {
        const auto flags = static_cast<std::uint32_t>(thingFlags(level, catalogTemplates, th));
        if ( (flags & static_cast<std::uint32_t>(TF_DISABLED)) != 0u )
        {
            continue;
        }
        if ( (flags & static_cast<std::uint32_t>(TF_NOEASY)) == 0u )
        {
            ++report.activeEasy;
        }
        if ( (flags & static_cast<std::uint32_t>(TF_NOMEDIUM)) == 0u )
        {
            ++report.activeMedium;
        }
        if ( (flags & static_cast<std::uint32_t>(TF_NOHARD)) == 0u )
        {
            ++report.activeHard;
        }
        if ( (flags & static_cast<std::uint32_t>(TF_NOMULTI)) == 0u )
        {
            ++report.activeMultiplayer;
        }
    }

    report.maxActiveThings = std::max({
        report.activeEasy,
        report.activeMedium,
        report.activeHard,
        report.activeMultiplayer,
    });

    if ( options.resources != nullptr )
    {
        std::unordered_set<std::string> scannedCogs{};
        for ( const Cog& cog : level.cogs )
        {
            const std::string key = lowerAscii(cog.name);
            if ( key.empty() || !scannedCogs.insert(key).second )
            {
                continue;
            }
            if ( const auto text = options.resources->tryReadText(cog.name) )
            {
                report.cogDynamicSpawnerCalls += countSpawnerCallsInText(*text);
            }
        }
    }

    const std::size_t poolCeiling = enforceRetail639
        ? std::min<std::size_t>(options.maxRetailSlots, report.exportedWorldThingsHeader)
        : std::min<std::size_t>(effectiveSlotLimit, report.exportedWorldThingsHeader);
    report.effectiveDynamicHeadroom = poolCeiling > report.maxActiveThings
        ? (poolCeiling - report.maxActiveThings)
        : 0u;

    if ( enforceRetail639 )
    {
        if ( report.placedThingCount > options.maxRetailSlots )
        {
            report.findings.push_back({
                .severity = HeadroomFindingSeverity::Error,
                .code = "placed_things_exceed_retail_639",
                .message = "Placed Things (" + std::to_string(report.placedThingCount)
                    + ") exceed retail JK/MotS 640-slot sister-array hard limit (" + std::to_string(options.maxRetailSlots) + ").",
            });
        }
        if ( report.exportedWorldThingsHeader > options.maxRetailSlots )
        {
            report.findings.push_back({
                .severity = HeadroomFindingSeverity::Error,
                .code = "world_things_header_exceeds_retail_639",
                .message = "Exported 'World things' header (" + std::to_string(report.exportedWorldThingsHeader)
                    + ") exceeds retail 639 slot ceiling; clamp exportBufferExtras.things via levelClampRetailWorldThingsBuffer.",
            });
        }
    }
    else if ( options.engineProfile.has_value() )
    {
        if ( report.placedThingCount > effectiveSlotLimit )
        {
            report.findings.push_back({
                .severity = HeadroomFindingSeverity::Error,
                .code = "placed_things_exceed_profile_limit",
                .message = "Placed Things (" + std::to_string(report.placedThingCount)
                    + ") exceed " + std::string(profileSpec.name) + " limit ("
                    + std::to_string(effectiveSlotLimit) + ").",
            });
        }
        if ( report.exportedWorldThingsHeader > effectiveSlotLimit )
        {
            report.findings.push_back({
                .severity = HeadroomFindingSeverity::Error,
                .code = "world_things_header_exceeds_profile_limit",
                .message = "Exported 'World things' header (" + std::to_string(report.exportedWorldThingsHeader)
                    + ") exceeds " + std::string(profileSpec.name) + " ceiling ("
                    + std::to_string(effectiveSlotLimit) + ").",
            });
        }
    }

    if ( report.effectiveDynamicHeadroom < options.minDynamicHeadroom )
    {
        report.findings.push_back({
            .severity = HeadroomFindingSeverity::Warning,
            .code = "low_dynamic_spawn_headroom",
            .message = "Dynamic Thing spawn headroom is " + std::to_string(report.effectiveDynamicHeadroom)
                + " slots (< " + std::to_string(options.minDynamicHeadroom) + " recommended above max active mode count "
                + std::to_string(report.maxActiveThings) + ").",
        });
    }

    // Embedded Level template vs catalog template drift lint for cog / ai / pup / snd fields.
    if ( catalogTemplates != nullptr )
    {
        static constexpr std::array<std::pair<std::string_view, std::string_view>, 4> kDriftPairs{ {
            { "cog", "cog" },
            { "aiclass", "ai" },
            { "puppet", "pup" },
            { "soundclass", "snd" },
        } };

        for ( const ThingTemplate& lvlTpl : level.templates )
        {
            if ( catalogTemplates->find(lvlTpl.name) == nullptr )
            {
                continue;
            }
            for ( const auto& [primaryKey, aliasKey] : kDriftPairs )
            {
                std::string catVal = findCatalogChainStringField(*catalogTemplates, lvlTpl.name, primaryKey);
                if ( catVal.empty() && primaryKey != aliasKey )
                {
                    catVal = findCatalogChainStringField(*catalogTemplates, lvlTpl.name, aliasKey);
                }
                std::string lvlVal = findChainStringField(level, catalogTemplates, lvlTpl.name, primaryKey);
                if ( lvlVal.empty() && primaryKey != aliasKey )
                {
                    lvlVal = findChainStringField(level, catalogTemplates, lvlTpl.name, aliasKey);
                }
                // Check direct authored drop: if lvlTpl redefines a catalog template without inheriting from it,
                // `findChainStringField` resolves lvlTpl's parent chain (which may be `_decor` without `cog=`).
                if ( !iequals(catVal, lvlVal) )
                {
                    report.findings.push_back({
                        .severity = HeadroomFindingSeverity::Warning,
                        .code = "embedded_template_script_or_ai_drift",
                        .message = "Embedded template '" + lvlTpl.name + "' changed or dropped '"
                            + std::string(primaryKey) + "' ('" + lvlVal + "' vs catalog '" + catVal + "').",
                        .templateName = lvlTpl.name,
                        .fieldName = std::string(primaryKey),
                    });
                }
            }
        }
    }

    return report;
}

bool levelClampRetailWorldThingsBuffer(Level& level, const std::uint32_t maxRetailSlots) noexcept
{
    if ( level.things.size() > maxRetailSlots )
    {
        return false;
    }
    level.exportBufferExtras.things = static_cast<std::uint32_t>(maxRetailSlots - level.things.size());
    return true;
}

CogThingRenumberResult renumberCogThingReferencesBySchema(
    Level& level,
    const std::span<const std::int32_t> oldToNewThingIndex,
    const assets::ResourceLocator* const resources,
    const bool forceUnbindDeleted)
{
    CogThingRenumberResult res{};
    std::vector<Cog> updatedCogs = level.cogs;
    const auto schemas = loadSchemasForPlacedCogs(level, resources);

    for ( std::size_t cIdx = 0; cIdx < updatedCogs.size(); ++cIdx )
    {
        Cog& cog = updatedCogs[cIdx];
        std::vector<const assets::CogSymbol*> schemaParams{};
        if ( const auto it = schemas.find(lowerAscii(cog.name)); it != schemas.end() && it->second.isComplete() )
        {
            schemaParams = it->second.levelValues();
        }

        for ( std::size_t pIdx = 0; pIdx < cog.values.size(); ++pIdx )
        {
            CogValue& cv = cog.values[pIdx];
            CogType kind = cv.cogType;
            if ( kind == CogType::unk && pIdx < schemaParams.size() && schemaParams[pIdx] != nullptr )
            {
                kind = schemaParams[pIdx]->cogType();
            }
            if ( kind != CogType::thing )
            {
                continue;
            }

            std::int32_t oldIdx = -1;
            if ( !parseCogSlotInt(level, cv, oldIdx) || oldIdx < 0 )
            {
                continue;
            }
            if ( static_cast<std::size_t>(oldIdx) >= oldToNewThingIndex.size() )
            {
                res.errorCode = "thingIndexOutOfBounds";
                res.error = "PlacedCog " + std::to_string(cIdx) + " ('" + cog.name
                    + "') references Thing " + std::to_string(oldIdx) + " outside mapping table.";
                return res;
            }

            const std::int32_t mapped = oldToNewThingIndex[static_cast<std::size_t>(oldIdx)];
            if ( mapped < 0 )
            {
                if ( !forceUnbindDeleted )
                {
                    res.errorCode = "referencedThingDeleted";
                    res.error = "PlacedCog " + std::to_string(cIdx) + " ('" + cog.name
                        + "') references deleted/merged Thing " + std::to_string(oldIdx) + ".";
                    return res;
                }
                cv.cogType = CogType::thing;
                cv.type = ValueType::ptr;
                cv.intValue = -1;
                cv.stringValue = "-1";
                ++res.unboundSlotCount;
                continue;
            }

            cv.cogType = CogType::thing;
            cv.type = ValueType::ptr;
            if ( oldIdx != mapped || cv.intValue != mapped || cv.stringValue != std::to_string(mapped) )
            {
                ++res.remappedSlotCount;
            }
            cv.intValue = mapped;
            cv.stringValue = std::to_string(mapped);
        }
    }

    level.cogs = std::move(updatedCogs);
    res.ok = true;
    return res;
}

StaticThingMergePlan planStaticWorldThingMerge(
    const Level& level,
    const assets::Templates& templates,
    const assets::ResourceLocator& resources,
    const StaticThingMergeOptions& options)
{
    StaticThingMergePlan plan{};
    plan.originalThingCount = level.things.size();
    plan.clampRetailWorldThingsHeader = options.clampRetailWorldThingsHeader;

    if ( !std::isfinite(options.maxClusterRadius) || !(options.maxClusterRadius > 0.0)
        || options.maxVisualMembersPerCluster < 2u )
    {
        plan.errorCode = "invalidMergeOptions";
        plan.error = "Invalid maxClusterRadius or maxVisualMembersPerCluster.";
        return plan;
    }

    const std::unordered_set<std::int32_t> cogBoundThings = collectCogBoundThings(level, &resources);

    std::unordered_set<std::int32_t> explicitFilter{};
    if ( !options.explicitCandidateThings.empty() )
    {
        for ( const std::int32_t idx : options.explicitCandidateThings )
        {
            if ( idx < 0 || static_cast<std::size_t>(idx) >= level.things.size() )
            {
                plan.errorCode = "thingOutOfRange";
                plan.error = "Explicit candidate Thing index " + std::to_string(idx) + " is out of range.";
                return plan;
            }
            if ( cogBoundThings.contains(idx) )
            {
                plan.errorCode = "candidateThingCogBound";
                plan.error = "Explicit candidate Thing " + std::to_string(idx) + " is referenced by a PlacedCog.";
                return plan;
            }
            explicitFilter.insert(idx);
        }
    }

    struct GroupKey
    {
        std::int32_t sector{};
        std::int32_t collide{};
        std::uint32_t flags{};

        bool operator<(const GroupKey& other) const noexcept
        {
            return std::tie(sector, collide, flags) < std::tie(other.sector, other.collide, other.flags);
        }
    };

    std::map<GroupKey, std::vector<PreparedStaticMember>> groups{};
    std::unordered_map<std::string, std::optional<std::vector<std::byte>>> modelByteCache{};

    for ( std::size_t tIdx = 0; tIdx < level.things.size(); ++tIdx )
    {
        const auto iIdx = static_cast<std::int32_t>(tIdx);
        if ( !explicitFilter.empty() && !explicitFilter.contains(iIdx) )
        {
            continue;
        }
        if ( cogBoundThings.contains(iIdx) )
        {
            continue;
        }

        const Thing& th = level.things[tIdx];
        if ( th.sector < 0 || static_cast<std::size_t>(th.sector) >= level.sectors.size() )
        {
            if ( !explicitFilter.empty() )
            {
                plan.errorCode = "candidateThingIneligible";
                plan.error = "Candidate Thing " + std::to_string(iIdx) + " has an invalid sector.";
                return plan;
            }
            continue;
        }
        if ( thingCountFrames(th) > 0 )
        {
            if ( !explicitFilter.empty() )
            {
                plan.errorCode = "candidateThingIneligible";
                plan.error = "Candidate Thing " + std::to_string(iIdx) + " has path frames.";
                return plan;
            }
            continue;
        }

        const std::string moveType = lowerAscii(effectiveThingStringField(level, &templates, th, "move"));
        if ( !moveType.empty() && moveType != "none" )
        {
            if ( !explicitFilter.empty() )
            {
                plan.errorCode = "candidateThingIneligible";
                plan.error = "Candidate Thing " + std::to_string(iIdx) + " does not use move=none.";
                return plan;
            }
            continue;
        }

        const std::string thingType = lowerAscii(effectiveThingStringField(level, &templates, th, "type"));
        if ( thingType == "actor" || thingType == "player" || thingType == "weapon"
            || thingType == "powerup" || thingType == "explosion" || thingType == "particle" )
        {
            if ( !explicitFilter.empty() )
            {
                plan.errorCode = "candidateThingIneligible";
                plan.error = "Candidate Thing " + std::to_string(iIdx) + " has dynamic type '" + thingType + "'.";
                return plan;
            }
            continue;
        }

        const std::string cogField = effectiveThingStringField(level, &templates, th, "cog");
        if ( !cogField.empty() && !iequals(cogField, "none") )
        {
            if ( !explicitFilter.empty() )
            {
                plan.errorCode = "candidateThingIneligible";
                plan.error = "Candidate Thing " + std::to_string(iIdx) + " carries a template/instance COG.";
                return plan;
            }
            continue;
        }

        const std::string collideStr = effectiveThingStringField(level, &templates, th, "collide");
        const std::int32_t collideVal = collideStr.empty() ? 0 : static_cast<std::int32_t>(std::strtol(collideStr.c_str(), nullptr, 10));
        if ( collideVal != 0 && collideVal != 3 )
        {
            if ( !explicitFilter.empty() )
            {
                plan.errorCode = "candidateThingIneligible";
                plan.error = "Candidate Thing " + std::to_string(iIdx) + " must have collide=0 or collide=3.";
                return plan;
            }
            continue;
        }

        const std::string modelName = effectiveThingStringField(level, &templates, th, "model3d");
        if ( modelName.empty() || iequals(modelName, "none") )
        {
            continue;
        }
        const std::string modelKey = lowerAscii(modelName);
        if ( !modelByteCache.contains(modelKey) )
        {
            modelByteCache.emplace(modelKey, resources.tryReadBinary(modelName));
        }
        const auto& bytesOpt = modelByteCache.at(modelKey);
        if ( !bytesOpt.has_value() )
        {
            plan.warnings.push_back("Model '" + modelName + "' not found for Thing " + std::to_string(iIdx) + "; skipped.");
            continue;
        }

        PreparedStaticMember prep{};
        try
        {
            const auto flags = static_cast<std::uint32_t>(thingFlags(level, &templates, th));
            prep = buildPreparedStaticMember(th, iIdx, collideVal, flags, *bytesOpt);
        }
        catch ( const std::exception& ex )
        {
            plan.warnings.push_back("Failed to load 3DO '" + modelName + "': " + ex.what());
            continue;
        }

        if ( prep.totalFaces == 0 || prep.totalVertices == 0 )
        {
            continue;
        }
        // Skip single models that already exceed JK mesh limits on their own.
        bool exceedsMeshLimits = false;
        for ( const auto& mesh : prep.rawModel.meshes )
        {
            if ( mesh.vertices.size() > assets::kModel3doMaxMeshVertices
                || mesh.texVertices.size() > assets::kModel3doMaxMeshTextureVertices
                || mesh.faces.size() > assets::kModel3doMaxMeshFaces )
            {
                exceedsMeshLimits = true;
                break;
            }
        }
        if ( exceedsMeshLimits )
        {
            continue;
        }

        groups[GroupKey{ prep.sector, prep.collide, prep.flags }].push_back(std::move(prep));
    }

    std::string prefix = options.namePrefix.empty() ? "mrg" : lowerAscii(options.namePrefix);
    for ( char& ch : prefix )
    {
        if ( !(std::isalnum(static_cast<unsigned char>(ch)) || ch == '_') )
        {
            ch = '_';
        }
    }
    if ( prefix.size() > 12u )
    {
        prefix.resize(12u);
    }

    std::size_t clusterOrdinal = 0;

    auto emitCluster = [&](const GroupKey& key, const std::vector<const PreparedStaticMember*>& members) -> std::optional<StaticThingMergeCluster>
    {
        if ( members.size() < 2u )
        {
            return std::nullopt;
        }

        const Sector& hostSec = level.sectors[static_cast<std::size_t>(key.sector)];
        TVector origin{};
        for ( const auto* m : members )
        {
            origin = origin + m->position;
        }
        origin = origin.Scaled(1.0 / static_cast<double>(members.size()));
        if ( !sectorContainsPoint(hostSec, origin.x, origin.y, origin.z) )
        {
            // Snap origin to nearest member position inside sector!
            double bestDistSqr = std::numeric_limits<double>::infinity();
            TVector fallback = members.front()->position;
            for ( const auto* m : members )
            {
                if ( sectorContainsPoint(hostSec, m->position.x, m->position.y, m->position.z) )
                {
                    const double d2 = m->position.DistanceSqr(origin);
                    if ( d2 < bestDistSqr )
                    {
                        bestDistSqr = d2;
                        fallback = m->position;
                    }
                }
            }
            origin = fallback;
        }

        assets::Model3do merged{};
        merged.version = 2.1;
        merged.geosetCount = 1;
        merged.hierarchyTransformsApplied = false;

        std::unordered_map<std::string, std::int32_t> matMap{};
        auto resolveMat = [&](const std::string& name) -> std::int32_t
        {
            const std::string k = lowerAscii(name);
            if ( const auto it = matMap.find(k); it != matMap.end() )
            {
                return it->second;
            }
            const auto slot = static_cast<std::int32_t>(merged.materials.size());
            merged.materials.push_back(name);
            matMap.emplace(k, slot);
            return slot;
        };

        double modelRadius = 0.0;

        if ( key.collide == 3 )
        {
            // Regime A: collide=3 root-space mesh baking (<= 512 verts, <= 768 TVs, <= 512 faces per mesh).
            assets::Model3doMesh curMesh{};
            int meshSeq = 0;
            auto resetMesh = [&]()
            {
                curMesh = assets::Model3doMesh{};
                curMesh.name = "col_" + std::to_string(meshSeq++);
                curMesh.geo = 4;
                curMesh.light = 3;
                curMesh.tex = 1;
            };
            auto flushMesh = [&]()
            {
                if ( curMesh.faces.empty() )
                {
                    return;
                }
                double r = 0.0;
                for ( const auto& v : curMesh.vertices )
                {
                    r = std::max(r, std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z));
                }
                curMesh.radius = r;
                curMesh.authoredRadius = r;
                modelRadius = std::max(modelRadius, r);
                merged.meshes.push_back(std::move(curMesh));
            };
            resetMesh();

            for ( const auto* m : members )
            {
                const TVector delta = m->position - origin;
                for ( const auto& srcMesh : m->rawModel.meshes )
                {
                    if ( srcMesh.faces.empty() )
                    {
                        continue;
                    }
                    if ( curMesh.vertices.size() + srcMesh.vertices.size() > assets::kModel3doMaxMeshVertices
                        || curMesh.texVertices.size() + srcMesh.texVertices.size() > assets::kModel3doMaxMeshTextureVertices
                        || curMesh.faces.size() + srcMesh.faces.size() > assets::kModel3doMaxMeshFaces )
                    {
                        flushMesh();
                        resetMesh();
                    }

                    const auto vBase = static_cast<std::int32_t>(curMesh.vertices.size());
                    const auto tvBase = static_cast<std::int32_t>(curMesh.texVertices.size());

                    for ( const auto& sv : srcMesh.vertices )
                    {
                        assets::Model3doVertex dv = sv;
                        dv.x += delta.x;
                        dv.y += delta.y;
                        dv.z += delta.z;
                        curMesh.vertices.push_back(dv);
                    }
                    for ( const auto& stv : srcMesh.texVertices )
                    {
                        curMesh.texVertices.push_back(stv);
                    }
                    if ( srcMesh.vertexNormals.size() == srcMesh.vertices.size() )
                    {
                        curMesh.vertexNormals.insert(
                            curMesh.vertexNormals.end(),
                            srcMesh.vertexNormals.begin(),
                            srcMesh.vertexNormals.end());
                    }
                    else
                    {
                        curMesh.vertexNormals.resize(curMesh.vertices.size(), TVector{ 0.0, 0.0, 1.0 });
                    }

                    for ( std::size_t fIdx = 0; fIdx < srcMesh.faces.size(); ++fIdx )
                    {
                        assets::Model3doFace df = srcMesh.faces[fIdx];
                        const std::string matName = (df.material >= 0
                            && static_cast<std::size_t>(df.material) < m->rawModel.materials.size())
                            ? m->rawModel.materials[static_cast<std::size_t>(df.material)]
                            : "dflt.mat";
                        df.material = resolveMat(matName);
                        for ( auto& vi : df.vertices )
                        {
                            vi += vBase;
                        }
                        for ( auto& tvi : df.texVertices )
                        {
                            tvi += tvBase;
                        }
                        curMesh.faces.push_back(std::move(df));
                        if ( fIdx < srcMesh.faceNormals.size() )
                        {
                            curMesh.faceNormals.push_back(srcMesh.faceNormals[fIdx]);
                        }
                    }
                }
            }
            flushMesh();

            if ( merged.meshes.size() == 1u )
            {
                assets::Model3doNode root{};
                root.id = 0;
                root.type = 1;
                root.mesh = 0;
                root.parent = -1;
                root.name = merged.meshes[0].name;
                merged.nodes.push_back(std::move(root));
            }
            else
            {
                assets::Model3doNode root{};
                root.id = 0;
                root.type = 0;
                root.mesh = -1;
                root.parent = -1;
                root.name = "root";
                merged.nodes.push_back(std::move(root));
                for ( std::size_t mi = 0; mi < merged.meshes.size(); ++mi )
                {
                    assets::Model3doNode child{};
                    child.id = static_cast<std::int32_t>(mi + 1u);
                    child.type = 1;
                    child.mesh = static_cast<std::int32_t>(mi);
                    child.parent = 0;
                    child.name = merged.meshes[mi].name;
                    merged.nodes.push_back(std::move(child));
                }
            }
        }
        else
        {
            // Regime B: collide=0 visual-only local meshes under offset HNodes for tight frustum culling!
            assets::Model3doNode root{};
            root.id = 0;
            root.type = 0;
            root.mesh = -1;
            root.parent = -1;
            root.name = "root";
            merged.nodes.push_back(std::move(root));

            for ( const auto* m : members )
            {
                const TVector nodeOffset = m->position - origin;
                for ( const auto& srcMesh : m->rawModel.meshes )
                {
                    if ( srcMesh.faces.empty() )
                    {
                        continue;
                    }
                    assets::Model3doMesh localMesh = srcMesh;
                    const auto meshIdx = static_cast<std::int32_t>(merged.meshes.size());
                    localMesh.name = "vis_" + std::to_string(meshIdx);
                    for ( auto& f : localMesh.faces )
                    {
                        const std::string matName = (f.material >= 0
                            && static_cast<std::size_t>(f.material) < m->rawModel.materials.size())
                            ? m->rawModel.materials[static_cast<std::size_t>(f.material)]
                            : "dflt.mat";
                        f.material = resolveMat(matName);
                    }
                    for ( const auto& v : localMesh.vertices )
                    {
                        const TVector rel{ v.x + nodeOffset.x, v.y + nodeOffset.y, v.z + nodeOffset.z };
                        modelRadius = std::max(modelRadius, rel.Length());
                    }
                    merged.meshes.push_back(std::move(localMesh));

                    assets::Model3doNode child{};
                    child.id = static_cast<std::int32_t>(merged.nodes.size());
                    child.type = 1;
                    child.mesh = meshIdx;
                    child.parent = 0;
                    child.position = nodeOffset;
                    child.name = "n_" + std::to_string(meshIdx);
                    merged.nodes.push_back(std::move(child));
                }
            }
        }

        if ( merged.materials.empty() )
        {
            merged.materials.push_back("dflt.mat");
        }
        merged.radius = modelRadius;
        merged.authoredModelRadius = modelRadius;

        std::string serialized3do;
        try
        {
            serialized3do = assets::saveTo3DO(merged);
        }
        catch ( const std::exception& )
        {
            return std::nullopt;
        }

        const std::string stem = prefix + "_s" + std::to_string(key.sector) + "_c" + std::to_string(clusterOrdinal++);
        StaticThingMergeCluster cl{};
        cl.sector = key.sector;
        cl.collide = key.collide;
        cl.thingFlags = key.flags;
        cl.origin = origin;
        cl.radius = modelRadius;
        for ( const auto* m : members )
        {
            cl.memberThingIndices.push_back(m->thingIndex);
        }
        std::sort(cl.memberThingIndices.begin(), cl.memberThingIndices.end());
        cl.mergedModelFileName = stem + ".3do";
        cl.mergedTemplateName = stem;
        cl.mergedModel = std::move(merged);
        cl.mergedModel3doText = std::move(serialized3do);

        ThingTemplate tpl{};
        tpl.name = cl.mergedTemplateName;
        tpl.parent = key.collide == 3 ? "_walkstruct" : "_ghostdecor";
        const std::string radStr = flexCompact(std::max(0.01, modelRadius));
        tpl.values = {
            deserializeTplValue("type", "cog"),
            deserializeTplValue("move", "none"),
            deserializeTplValue("collide", std::to_string(key.collide)),
            deserializeTplValue("model3d", cl.mergedModelFileName),
            deserializeTplValue("size", radStr),
            deserializeTplValue("movesize", radStr),
        };
        if ( key.flags != 0u )
        {
            tpl.values.push_back(deserializeTplValue("thingflags", hexFlags(key.flags)));
        }
        cl.mergedTemplate = std::move(tpl);
        return cl;
    };

    for ( auto& [key, members] : groups )
    {
        if ( members.size() < 2u )
        {
            continue;
        }
        const Sector& hostSec = level.sectors[static_cast<std::size_t>(key.sector)];

        if ( key.collide == 3 )
        {
            // Greedy agglomerative SAH clustering minimizing Area(AABB_C) * |Faces_C|
            struct AggNode
            {
                bool active{ true };
                std::vector<const PreparedStaticMember*> items{};
                TBox box{};
                std::size_t verts{};
                std::size_t tvs{};
                std::size_t faces{};
                TVector posSum{};
            };
            std::vector<AggNode> nodes{};
            nodes.reserve(members.size());
            for ( const auto& m : members )
            {
                nodes.push_back({
                    .active = true,
                    .items = { &m },
                    .box = m.worldBox,
                    .verts = m.totalVertices,
                    .tvs = m.totalTexVertices,
                    .faces = m.totalFaces,
                    .posSum = m.position,
                });
            }

            while ( true )
            {
                double bestDelta = std::numeric_limits<double>::infinity();
                std::size_t bestA = 0, bestB = 0;
                bool foundPair = false;

                for ( std::size_t i = 0; i < nodes.size(); ++i )
                {
                    if ( !nodes[i].active )
                    {
                        continue;
                    }
                    for ( std::size_t j = i + 1u; j < nodes.size(); ++j )
                    {
                        if ( !nodes[j].active )
                        {
                            continue;
                        }
                        // Enforce single-mesh <= 512v / <= 768uv / <= 512f ceiling for tight collide=3 clusters!
                        if ( nodes[i].verts + nodes[j].verts > assets::kModel3doMaxMeshVertices
                            || nodes[i].tvs + nodes[j].tvs > assets::kModel3doMaxMeshTextureVertices
                            || nodes[i].faces + nodes[j].faces > assets::kModel3doMaxMeshFaces )
                        {
                            continue;
                        }
                        const TBox uBox = unionBox(nodes[i].box, nodes[j].box);
                        const double diagHalf = 0.5 * TVector{ uBox.x2 - uBox.x1, uBox.y2 - uBox.y1, uBox.z2 - uBox.z1 }.Length();
                        if ( diagHalf > options.maxClusterRadius )
                        {
                            continue;
                        }
                        const TVector candOrigin = (nodes[i].posSum + nodes[j].posSum).Scaled(
                            1.0 / static_cast<double>(nodes[i].items.size() + nodes[j].items.size()));
                        if ( !sectorContainsPoint(hostSec, candOrigin.x, candOrigin.y, candOrigin.z) )
                        {
                            continue;
                        }

                        const double costBefore = boxSurfaceArea(nodes[i].box) * static_cast<double>(nodes[i].faces)
                            + boxSurfaceArea(nodes[j].box) * static_cast<double>(nodes[j].faces);
                        const double costAfter = boxSurfaceArea(uBox) * static_cast<double>(nodes[i].faces + nodes[j].faces);
                        const double delta = costAfter - costBefore;
                        if ( delta < bestDelta )
                        {
                            bestDelta = delta;
                            bestA = i;
                            bestB = j;
                            foundPair = true;
                        }
                    }
                }

                if ( !foundPair )
                {
                    break;
                }
                nodes[bestA].items.insert(
                    nodes[bestA].items.end(),
                    nodes[bestB].items.begin(),
                    nodes[bestB].items.end());
                nodes[bestA].box = unionBox(nodes[bestA].box, nodes[bestB].box);
                nodes[bestA].verts += nodes[bestB].verts;
                nodes[bestA].tvs += nodes[bestB].tvs;
                nodes[bestA].faces += nodes[bestB].faces;
                nodes[bestA].posSum = nodes[bestA].posSum + nodes[bestB].posSum;
                nodes[bestB].active = false;
            }

            for ( const auto& node : nodes )
            {
                if ( !node.active || node.items.size() < 2u )
                {
                    continue;
                }
                if ( auto cl = emitCluster(key, node.items) )
                {
                    plan.mergedInputThingCount += cl->memberThingIndices.size();
                    plan.clusters.push_back(std::move(*cl));
                }
            }
        }
        else
        {
            // Spatial k-means for collide=0 visual-only Things (respecting <= 63 child HNodes per merged 3DO).
            const std::size_t maxPer = std::clamp<std::size_t>(options.maxVisualMembersPerCluster, 2u, 60u);
            std::size_t totalChildMeshes = 0;
            for ( const auto& m : members )
            {
                totalChildMeshes += std::max<std::size_t>(1u, m.rawModel.meshes.size());
            }
            const std::size_t kClusters = std::max<std::size_t>(
                1u,
                std::max((members.size() + maxPer - 1u) / maxPer, (totalChildMeshes + 59u) / 60u));

            // Deterministic farthest-point k-means initialization
            std::vector<TVector> centroids{};
            centroids.reserve(kClusters);
            centroids.push_back(members.front().position);
            while ( centroids.size() < kClusters )
            {
                double farthest = -1.0;
                TVector nextPt = members.front().position;
                for ( const auto& m : members )
                {
                    double minDist = std::numeric_limits<double>::infinity();
                    for ( const TVector& c : centroids )
                    {
                        minDist = std::min(minDist, m.position.DistanceSqr(c));
                    }
                    if ( minDist > farthest )
                    {
                        farthest = minDist;
                        nextPt = m.position;
                    }
                }
                centroids.push_back(nextPt);
            }

            std::vector<std::size_t> assign(members.size(), 0u);
            for ( int iter = 0; iter < 12; ++iter )
            {
                std::vector<std::size_t> counts(kClusters, 0u);
                std::vector<TVector> sums(kClusters);
                for ( std::size_t i = 0; i < members.size(); ++i )
                {
                    std::size_t bestK = 0u;
                    double bestD = std::numeric_limits<double>::infinity();
                    for ( std::size_t k = 0; k < kClusters; ++k )
                    {
                        // Cap cluster occupancy so HNode count never overflows 63!
                        if ( counts[k] >= 60u )
                        {
                            continue;
                        }
                        const double d = members[i].position.DistanceSqr(centroids[k]);
                        if ( d < bestD )
                        {
                            bestD = d;
                            bestK = k;
                        }
                    }
                    assign[i] = bestK;
                    counts[bestK] += std::max<std::size_t>(1u, members[i].rawModel.meshes.size());
                    sums[bestK] = sums[bestK] + members[i].position;
                }
                std::vector<std::size_t> itemCounts(kClusters, 0u);
                for ( const std::size_t k : assign )
                {
                    ++itemCounts[k];
                }
                for ( std::size_t k = 0; k < kClusters; ++k )
                {
                    if ( itemCounts[k] > 0u )
                    {
                        centroids[k] = sums[k].Scaled(1.0 / static_cast<double>(itemCounts[k]));
                    }
                }
            }

            std::vector<std::vector<const PreparedStaticMember*>> buckets(kClusters);
            for ( std::size_t i = 0; i < members.size(); ++i )
            {
                buckets[assign[i]].push_back(&members[i]);
            }
            std::vector<std::vector<const PreparedStaticMember*>> pending{};
            for ( auto& bucket : buckets )
            {
                if ( bucket.size() >= 2u )
                {
                    pending.push_back(std::move(bucket));
                }
            }
            while ( !pending.empty() )
            {
                auto bucket = std::move(pending.back());
                pending.pop_back();
                if ( bucket.size() < 2u )
                {
                    continue;
                }
                TBox uBox = bucket.front()->worldBox;
                for ( std::size_t bi = 1u; bi < bucket.size(); ++bi )
                {
                    uBox = unionBox(uBox, bucket[bi]->worldBox);
                }
                const double dx = uBox.x2 - uBox.x1;
                const double dy = uBox.y2 - uBox.y1;
                const double dz = uBox.z2 - uBox.z1;
                const double halfDiag = 0.5 * std::sqrt(dx * dx + dy * dy + dz * dz);
                if ( halfDiag > options.maxClusterRadius && bucket.size() > 2u )
                {
                    const int axis = (dx >= dy && dx >= dz) ? 0 : (dy >= dz ? 1 : 2);
                    std::sort(bucket.begin(), bucket.end(), [axis](const PreparedStaticMember* a, const PreparedStaticMember* b) {
                        const double va = axis == 0 ? a->position.x : (axis == 1 ? a->position.y : a->position.z);
                        const double vb = axis == 0 ? b->position.x : (axis == 1 ? b->position.y : b->position.z);
                        return va < vb;
                    });
                    const std::size_t mid = bucket.size() / 2u;
                    pending.emplace_back(bucket.begin() + static_cast<std::ptrdiff_t>(mid), bucket.end());
                    pending.emplace_back(bucket.begin(), bucket.begin() + static_cast<std::ptrdiff_t>(mid));
                    continue;
                }
                if ( auto cl = emitCluster(key, bucket) )
                {
                    if ( cl->radius <= options.maxClusterRadius )
                    {
                        plan.mergedInputThingCount += cl->memberThingIndices.size();
                        plan.clusters.push_back(std::move(*cl));
                    }
                }
            }
        }
    }

    plan.projectedThingCount = plan.originalThingCount - plan.mergedInputThingCount + plan.clusters.size();
    plan.ok = true;
    return plan;
}

StaticThingMergeReceipt applyStaticWorldThingMerge(
    Level& level,
    assets::Templates& templates,
    const StaticThingMergePlan& plan,
    const std::filesystem::path& modelOutDir,
    const assets::ResourceLocator* const resources)
{
    StaticThingMergeReceipt receipt{};
    receipt.beforeThingCount = level.things.size();

    if ( !plan.ok )
    {
        receipt.errorCode = plan.errorCode.empty() ? "invalidPlan" : plan.errorCode;
        receipt.error = plan.error.empty() ? "Cannot apply an unsuccessful StaticThingMergePlan." : plan.error;
        return receipt;
    }
    if ( plan.originalThingCount != level.things.size() )
    {
        receipt.errorCode = "stalePlan";
        receipt.error = "Level Thing count changed since StaticThingMergePlan was built.";
        return receipt;
    }
    if ( modelOutDir.empty() && !plan.clusters.empty() )
    {
        receipt.errorCode = "emptyModelOutDir";
        receipt.error = "modelOutDir is required to stage merged 3DO files.";
        return receipt;
    }

    std::unordered_set<std::int32_t> mergedMembers{};
    for ( const auto& cl : plan.clusters )
    {
        for ( const std::int32_t idx : cl.memberThingIndices )
        {
            if ( idx < 0 || static_cast<std::size_t>(idx) >= level.things.size() || !mergedMembers.insert(idx).second )
            {
                receipt.errorCode = "invalidClusterMember";
                receipt.error = "Cluster contains duplicate or out-of-range member Thing index.";
                return receipt;
            }
        }
        const std::filesystem::path dest = modelOutDir / cl.mergedModelFileName;
        std::error_code ec{};
        if ( std::filesystem::exists(dest, ec) )
        {
            receipt.errorCode = "fileAlreadyExists";
            receipt.error = "Create-only staging refused to overwrite existing file: " + dest.string();
            return receipt;
        }
    }

    // Build old -> new Thing index table and new Thing array on a transactional candidate Level.
    Level candidate = level;
    std::vector<std::int32_t> oldToNew(candidate.things.size(), -1);
    std::vector<Thing> nextThings{};
    nextThings.reserve(plan.projectedThingCount);

    for ( std::size_t i = 0; i < candidate.things.size(); ++i )
    {
        if ( mergedMembers.contains(static_cast<std::int32_t>(i)) )
        {
            continue;
        }
        oldToNew[i] = static_cast<std::int32_t>(nextThings.size());
        Thing kept = candidate.things[i];
        kept.num = oldToNew[i];
        nextThings.push_back(std::move(kept));
    }

    for ( const auto& cl : plan.clusters )
    {
        Thing mergedThing{};
        mergedThing.id = candidate.newId();
        mergedThing.num = static_cast<std::int32_t>(nextThings.size());
        mergedThing.sector = cl.sector;
        mergedThing.templateName = cl.mergedTemplateName;
        mergedThing.name = cl.mergedTemplateName;
        mergedThing.x = cl.origin.x;
        mergedThing.y = cl.origin.y;
        mergedThing.z = cl.origin.z;
        if ( !cl.memberThingIndices.empty() )
        {
            mergedThing.layer = candidate.things[static_cast<std::size_t>(cl.memberThingIndices.front())].layer;
        }
        nextThings.push_back(std::move(mergedThing));
    }

    // Renumber PlacedCog Thing references (refusing cleanly if any COG references a merged member!).
    const CogThingRenumberResult renum = renumberCogThingReferencesBySchema(candidate, oldToNew, resources, false);
    if ( !renum.ok )
    {
        receipt.errorCode = renum.errorCode;
        receipt.error = renum.error;
        return receipt;
    }

    candidate.things = std::move(nextThings);

    // Stage merged 3DO files atomically.
    std::vector<std::filesystem::path> written{};
    written.reserve(plan.clusters.size());
    if ( !plan.clusters.empty() )
    {
        std::error_code ec{};
        std::filesystem::create_directories(modelOutDir, ec);
        if ( ec )
        {
            receipt.errorCode = "ioError";
            receipt.error = "Failed to create modelOutDir: " + ec.message();
            return receipt;
        }
    }
    for ( const auto& cl : plan.clusters )
    {
        const std::filesystem::path dest = modelOutDir / cl.mergedModelFileName;
        std::ofstream out(dest, std::ios::binary | std::ios::trunc);
        if ( !out )
        {
            for ( const auto& f : written )
            {
                std::error_code rmEc{};
                std::filesystem::remove(f, rmEc);
            }
            receipt.errorCode = "ioError";
            receipt.error = "Failed to write merged 3DO file: " + dest.string();
            return receipt;
        }
        out.write(cl.mergedModel3doText.data(), static_cast<std::streamsize>(cl.mergedModel3doText.size()));
        out.flush();
        written.push_back(dest);
    }

    // Register merged templates while keeping all existing Level templates (including script-spawned templates!) intact.
    for ( const auto& cl : plan.clusters )
    {
        templates.addOrUpdate(cl.mergedTemplate, true);
        auto it = std::find_if(candidate.templates.begin(), candidate.templates.end(),
            [&](const ThingTemplate& t) { return iequals(t.name, cl.mergedTemplate.name); });
        if ( it != candidate.templates.end() )
        {
            *it = cl.mergedTemplate;
        }
        else
        {
            candidate.templates.push_back(cl.mergedTemplate);
        }
    }

    if ( plan.clampRetailWorldThingsHeader
        && candidate.things.size() <= kRetailMaxWorldThingSlots
        && candidate.things.size() + candidate.exportBufferExtras.things > kRetailMaxWorldThingSlots )
    {
        (void)levelClampRetailWorldThingsBuffer(candidate, kRetailMaxWorldThingSlots);
    }

    receipt.afterThingCount = candidate.things.size();
    receipt.clustersCreated = plan.clusters.size();
    receipt.cogThingSlotsRemapped = renum.remappedSlotCount;
    receipt.oldToNewThingIndex = std::move(oldToNew);
    receipt.writtenModelFiles = std::move(written);
    receipt.ok = true;
    level = std::move(candidate);
    return receipt;
}

} // namespace sed::level
