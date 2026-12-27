#include "agent_engine_bundle.hpp"

#include "agent_workspace.hpp"
#include "sed/text.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace sed_agent
{
namespace
{

constexpr std::string_view kSchemaDialect = "https://json-schema.org/draft/2020-12/schema";
constexpr std::size_t kMaxBundleSingleFileBytes = 64u * 1024u * 1024u;
constexpr std::size_t kMaxBundleFogBytes = 4u * 1024u * 1024u;

[[noreturn]] void usageErr(const std::string& message, const std::string& code = {})
{
    throw AgentError{ kExitUsage, message, code };
}

std::size_t parseIntInRange(
    const Json& obj,
    const char* key,
    const std::size_t minVal,
    const std::size_t maxVal,
    const std::size_t defaultVal,
    const char* context)
{
    const Json* v = obj.find(key);
    if ( !v )
    {
        return defaultVal;
    }
    if ( v->type != Json::Type::Number || !std::isfinite(v->number) || !v->isInteger()
        || v->number < static_cast<double>(minVal) || v->number > static_cast<double>(maxVal) )
    {
        usageErr(std::string(context) + " '" + key + "' must be an integer in "
            + std::to_string(minVal) + ".." + std::to_string(maxVal));
    }
    return static_cast<std::size_t>(v->number);
}

std::uint64_t parseU64Field(
    const Json& obj,
    const char* key,
    const std::uint64_t defaultVal,
    const char* context)
{
    const Json* v = obj.find(key);
    if ( !v )
    {
        return defaultVal;
    }
    if ( v->type != Json::Type::Number || !std::isfinite(v->number) || !v->isInteger() || v->number < 0.0 )
    {
        usageErr(std::string(context) + " '" + key + "' must be a nonnegative integer");
    }
    return static_cast<std::uint64_t>(v->number);
}

bool parseBoolField(const Json& obj, const char* key, const bool defaultVal, const char* context)
{
    const Json* v = obj.find(key);
    if ( !v )
    {
        return defaultVal;
    }
    if ( v->type != Json::Type::Bool )
    {
        usageErr(std::string(context) + " '" + key + "' must be a boolean");
    }
    return v->boolean;
}

std::optional<std::string> parseOptString(const Json& obj, const char* key, const char* context)
{
    const Json* v = obj.find(key);
    if ( !v )
    {
        return std::nullopt;
    }
    if ( v->type != Json::Type::String )
    {
        usageErr(std::string(context) + " '" + key + "' must be a string");
    }
    return v->str;
}

double round4(const double value) noexcept
{
    const double r = std::round(value * 1.0e4) / 1.0e4;
    return r == 0.0 ? 0.0 : r;
}

Json num(const std::size_t v)
{
    return Json::makeNumber(static_cast<double>(v));
}

Json numU64(const std::uint64_t v)
{
    return Json::makeNumber(static_cast<double>(v));
}

Json vec3Json(const sed::TVector& v)
{
    Json arr = Json::makeArray();
    arr.array = { Json::makeNumber(round4(v.x)), Json::makeNumber(round4(v.y)), Json::makeNumber(round4(v.z)) };
    return arr;
}

Json engineProfileEnumSchema()
{
    Json s = Json::makeObject();
    s.set("type", Json::makeString("string"));
    Json vals = Json::makeArray();
    for ( const char* name : { "retail-jk", "retail-mots", "retail", "openjedaii", "openjkdf2-mots-fixes", "openjkdf2", "mots-fixes", "jkweb" } )
    {
        vals.array.push_back(Json::makeString(name));
    }
    s.set("enum", std::move(vals));
    return s;
}

Json stringArraySchema()
{
    Json s = Json::makeObject();
    s.set("type", Json::makeString("array"));
    Json item = Json::makeObject();
    item.set("type", Json::makeString("string"));
    item.set("minLength", Json::makeNumber(1));
    s.set("items", std::move(item));
    return s;
}

Json intRangeSchema(const double minVal, const double maxVal, const double defVal)
{
    Json s = Json::makeObject();
    s.set("type", Json::makeString("integer"));
    s.set("minimum", Json::makeNumber(minVal));
    s.set("maximum", Json::makeNumber(maxVal));
    s.set("default", Json::makeNumber(defVal));
    return s;
}

Json boolSchema(const bool defVal)
{
    Json s = Json::makeObject();
    s.set("type", Json::makeString("boolean"));
    s.set("default", Json::makeBool(defVal));
    return s;
}

} // namespace

sed::level::EngineProfileId parseEngineProfileField(
    const Json& value,
    const sed::ProjectType defaultGame,
    const char* context)
{
    if ( value.type != Json::Type::String )
    {
        usageErr(std::string(context) + " 'engineProfile' must be a string", "invalidEngineProfile");
    }
    const auto parsed = sed::level::parseEngineProfileId(value.str, defaultGame);
    if ( !parsed.has_value() )
    {
        usageErr(std::string(context) + " unknown engineProfile '" + value.str
            + "' (expected retail-jk, retail-mots, retail, openjedaii, openjkdf2-mots-fixes, openjkdf2, mots-fixes, or jkweb)",
            "invalidEngineProfile");
    }
    return *parsed;
}

EngineBudgetCliRequest parseEngineBudgetRequest(
    const Json& request,
    const sed::ProjectType defaultGame,
    const bool hasHeatmapOutput)
{
    if ( !request.isObject() )
    {
        usageErr("engine-budget-audit request must be a JSON object", "engineBudgetInvalidRequest");
    }
    constexpr std::array<std::string_view, 15> kAllowed = {
        "schemaVersion", "inputSha256", "engineProfile", "resourceRoots", "gobs",
        "templateSource", "yawSteps", "pitchDegrees", "maxViewpoints", "renderHeatmap",
        "heatmapWidth", "heatmapHeight", "maxTopMaterialConsumers", "maxWorstViews",
        "jkWebUniqueMatWarningThreshold",
    };
    for ( const auto& [key, val] : request.object )
    {
        (void)val;
        const bool known = std::find(kAllowed.begin(), kAllowed.end(), key) != kAllowed.end();
        if ( !known )
        {
            usageErr("Unknown field '" + key + "' in engine-budget-audit request", "engineBudgetInvalidRequest");
        }
    }

    EngineBudgetCliRequest parsed{};
    auto& opts = parsed.options;
    opts.profile = sed::level::EngineProfileId::JkWeb;
    if ( const Json* ep = request.find("engineProfile") )
    {
        opts.profile = parseEngineProfileField(*ep, defaultGame, "engine-budget-audit");
    }
    opts.yawSteps = parseIntInRange(request, "yawSteps", 1u, 72u, 8u, "engine-budget-audit");
    opts.maxViewpoints = parseIntInRange(request, "maxViewpoints", 1u, 4096u, 256u, "engine-budget-audit");
    opts.heatmapWidth = static_cast<int>(parseIntInRange(request, "heatmapWidth", 64u, 2048u, 512u, "engine-budget-audit"));
    opts.heatmapHeight = static_cast<int>(parseIntInRange(request, "heatmapHeight", 64u, 2048u, 512u, "engine-budget-audit"));
    opts.maxTopMaterialConsumers = parseIntInRange(request, "maxTopMaterialConsumers", 1u, 128u, 16u, "engine-budget-audit");
    opts.maxWorstViews = parseIntInRange(request, "maxWorstViews", 1u, 128u, 16u, "engine-budget-audit");
    opts.jkWebUniqueMatWarningThreshold = parseIntInRange(
        request, "jkWebUniqueMatWarningThreshold", 1u, 4096u, 96u, "engine-budget-audit");

    if ( const Json* rh = request.find("renderHeatmap") )
    {
        if ( rh->type != Json::Type::Bool )
        {
            usageErr("engine-budget-audit 'renderHeatmap' must be boolean", "engineBudgetInvalidRequest");
        }
        parsed.explicitRenderHeatmap = true;
        opts.renderHeatmap = rh->boolean;
    }
    else
    {
        opts.renderHeatmap = hasHeatmapOutput;
    }
    if ( hasHeatmapOutput && !opts.renderHeatmap )
    {
        usageErr("engine-budget-audit cannot set renderHeatmap=false when a heatmap PNG output path is supplied",
            "engineBudgetInvalidRequest");
    }

    if ( const Json* pitches = request.find("pitchDegrees") )
    {
        if ( pitches->type != Json::Type::Array || pitches->array.empty() || pitches->array.size() > 9u )
        {
            usageErr("engine-budget-audit 'pitchDegrees' must list 1..9 angles", "engineBudgetInvalidRequest");
        }
        opts.pitchDegrees.clear();
        for ( const Json& p : pitches->array )
        {
            if ( p.type != Json::Type::Number || !std::isfinite(p.number) || p.number < -89.0 || p.number > 89.0 )
            {
                usageErr("engine-budget-audit 'pitchDegrees' entries must be numbers in -89..89",
                    "engineBudgetInvalidRequest");
            }
            opts.pitchDegrees.push_back(p.number);
        }
    }

    return parsed;
}

Json engineBudgetReportJson(
    const sed::level::EngineBudgetAuditReport& report,
    const std::string& inputSha256)
{
    const auto& spec = sed::level::engineProfileSpec(report.profile);

    Json profileLimits = Json::makeObject();
    profileLimits.set("maxWorldThings", num(spec.maxWorldThings));
    profileLimits.set("maxVisibleSectors", num(spec.maxVisibleSectors));
    profileLimits.set("maxPass2Sectors", num(spec.maxPass2Sectors));
    profileLimits.set("maxAlphaSurfaces", num(spec.maxAlphaSurfaces));
    profileLimits.set("maxBatchTriangles", num(spec.maxBatchTriangles));
    profileLimits.set("maxGpuTextureSlots", num(spec.maxGpuTextureSlots));
    profileLimits.set("maxVerticesPerSurface", num(spec.maxVerticesPerSurface));
    profileLimits.set("maxModel3doVerticesPerMesh", num(spec.maxModel3doVerticesPerMesh));
    profileLimits.set("maxModel3doTexVerticesPerMesh", num(spec.maxModel3doTexVerticesPerMesh));
    profileLimits.set("maxModel3doFacesPerMesh", num(spec.maxModel3doFacesPerMesh));
    profileLimits.set("maxModel3doGeosets", num(spec.maxModel3doGeosets));
    profileLimits.set("maxMatCels", num(spec.maxMatCels));
    profileLimits.set("maxResidentMatMips", num(spec.maxResidentMatMips));
    profileLimits.set("maxKeyMarkers", num(spec.maxKeyMarkers));
    profileLimits.set("maxPuppetNodes", num(spec.maxPuppetNodes));
    profileLimits.set("maxWorldResourceIds", num(spec.maxWorldResourceIds));
    profileLimits.set("maxCogSymbols", num(spec.maxCogSymbols));
    profileLimits.set("maxCogLinks", num(spec.maxCogLinks));
    profileLimits.set("cameraZFar", Json::makeNumber(spec.cameraZFar));
    profileLimits.set("maxPlayingSounds", num(spec.maxPlayingSounds));
    profileLimits.set("supportsJkdf2RgbLighting", Json::makeBool(spec.supportsJkdf2RgbLighting));
    profileLimits.set("supportsJkdf2ArchLighting", Json::makeBool(spec.supportsJkdf2ArchLighting));
    profileLimits.set("supportsLevelFogJson", Json::makeBool(spec.supportsLevelFogJson));
    profileLimits.set("supportsJkgmPbr", Json::makeBool(spec.supportsJkgmPbr));
    profileLimits.set("supportsOnlineCoop", Json::makeBool(spec.supportsOnlineCoop));
    profileLimits.set("supportsMusicPlayback", Json::makeBool(spec.supportsMusicPlayback));
    profileLimits.set("hasWasmRamAndP2pCaps", Json::makeBool(spec.hasWasmRamAndP2pCaps));

    Json counts = Json::makeObject();
    counts.set("sectors", num(report.sectorCount));
    counts.set("surfaces", num(report.surfaceCount));
    counts.set("things", num(report.thingCount));
    counts.set("surfacesOver24Vertices", num(report.surfacesOver24Vertices));
    counts.set("modelsInspected", num(report.modelsInspected));
    counts.set("modelsOverHardCaps", num(report.modelsOverHardCaps));
    counts.set("spritesInspected", num(report.spritesInspected));

    Json topConsumers = Json::makeArray();
    for ( const auto& c : report.topMaterialConsumers )
    {
        Json row = Json::makeObject();
        row.set("name", Json::makeString(c.name));
        row.set("usedByWorld", Json::makeBool(c.usedByWorld));
        row.set("usedByModel3do", Json::makeBool(c.usedByModel3do));
        row.set("usedBySprite", Json::makeBool(c.usedBySprite));
        row.set("resolved", Json::makeBool(c.resolved));
        row.set("isColorMat", Json::makeBool(c.isColorMat));
        row.set("width", Json::makeNumber(c.width));
        row.set("height", Json::makeNumber(c.height));
        row.set("bitsPerPixel", num(c.bitsPerPixel));
        row.set("celCount", num(c.celCount));
        row.set("storedMipCount", num(c.storedMipCount));
        row.set("residentMipCount", num(c.residentMipCount));
        row.set("gpuTextureSlots", num(c.gpuTextureSlots));
        row.set("diskBytes", num(c.diskBytes));
        row.set("vramBytes", numU64(c.vramBytes));
        row.set("oversizedMultiMipHazard", Json::makeBool(c.oversizedMultiMipHazard));
        row.set("surfaceUseCount", num(c.surfaceUseCount));
        topConsumers.array.push_back(std::move(row));
    }

    Json textures = Json::makeObject();
    textures.set("distinctMaterials", num(report.distinctMaterials));
    textures.set("resolvedMaterials", num(report.resolvedMaterials));
    textures.set("unresolvedMaterials", num(report.unresolvedMaterials));
    textures.set("totalGpuTextureSlots", num(report.totalGpuTextureSlots));
    textures.set("gpuTextureSlotLimit", num(report.gpuTextureSlotLimit));
    textures.set("gpuTextureSlotUtilization", Json::makeNumber(round4(report.gpuTextureSlotUtilization)));
    textures.set("oversizedMultiMipMaterials", num(report.oversizedMultiMipMaterials));
    textures.set("topConsumers", std::move(topConsumers));

    Json memory = Json::makeObject();
    memory.set("estimatedTextureVramBytes", numU64(report.estimatedTextureVramBytes));
    memory.set("estimatedFramebufferVramBytes", numU64(report.estimatedFramebufferVramBytes));
    memory.set("estimatedTotalVramBytes", numU64(report.estimatedTotalVramBytes));
    memory.set("totalResolvedAssetDiskBytes", numU64(report.totalResolvedAssetDiskBytes));
    memory.set("estimatedWasmHeapAndMemfsBytes", numU64(report.estimatedWasmHeapAndMemfsBytes));
    memory.set("estimatedSha256DoubleBufferBytes", numU64(report.estimatedSha256DoubleBufferBytes));
    memory.set("estimatedPeakWasmTabRamBytes", numU64(report.estimatedPeakWasmTabRamBytes));

    Json worstViews = Json::makeArray();
    for ( const auto& v : report.worstViews )
    {
        Json row = Json::makeObject();
        row.set("sector", Json::makeNumber(v.sector));
        row.set("position", vec3Json(v.position));
        row.set("yawDegrees", Json::makeNumber(round4(v.yawDegrees)));
        row.set("pitchDegrees", Json::makeNumber(round4(v.pitchDegrees)));
        row.set("visibleSectors", num(v.visibleSectors));
        row.set("alphaSurfaces", num(v.alphaSurfaces));
        row.set("worldTriangles", num(v.worldTriangles));
        row.set("uniqueMaterials", num(v.uniqueMaterials));
        row.set("estimatedFlushSplits", num(v.estimatedFlushSplits));
        row.set("heatScore", Json::makeNumber(round4(v.heatScore)));
        row.set("complete", Json::makeBool(v.complete));
        worstViews.array.push_back(std::move(row));
    }

    Json frames = Json::makeObject();
    frames.set("viewpointsSampled", num(report.viewpointsSampled));
    frames.set("framesSampled", num(report.framesSampled));
    frames.set("worstVisibleSectors", num(report.worstVisibleSectors));
    frames.set("worstAlphaSurfaces", num(report.worstAlphaSurfaces));
    frames.set("worstWorldTriangles", num(report.worstWorldTriangles));
    frames.set("worstUniqueMaterials", num(report.worstUniqueMaterials));
    frames.set("worstEstimatedFlushSplits", num(report.worstEstimatedFlushSplits));
    frames.set("viewpointsOverSectorLimit", num(report.viewpointsOverSectorLimit));
    frames.set("viewpointsOverAlphaLimit", num(report.viewpointsOverAlphaLimit));
    frames.set("viewpointsOverBatchTriangleLimit", num(report.viewpointsOverBatchTriangleLimit));
    frames.set("worstViews", std::move(worstViews));

    Json findings = Json::makeArray();
    for ( const auto& f : report.findings )
    {
        Json row = Json::makeObject();
        row.set("severity", Json::makeString(
            f.severity == sed::level::BudgetFindingSeverity::Error ? "error"
            : f.severity == sed::level::BudgetFindingSeverity::Warning ? "warning" : "advisory"));
        row.set("code", Json::makeString(f.code));
        row.set("category", Json::makeString(f.category));
        row.set("message", Json::makeString(f.message));
        row.set("value", Json::makeNumber(round4(f.value)));
        row.set("limit", Json::makeNumber(round4(f.limit)));
        if ( !f.target.empty() )
        {
            row.set("target", Json::makeString(f.target));
        }
        findings.array.push_back(std::move(row));
    }

    Json recs = Json::makeArray();
    for ( const std::string& r : report.recommendations )
    {
        recs.array.push_back(Json::makeString(r));
    }

    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("engine-budget-audit"));
    out.set("inputSha256", Json::makeString(inputSha256));
    out.set("engineProfile", Json::makeString(report.profileName));
    out.set("complete", Json::makeBool(report.complete));
    out.set("hasErrors", Json::makeBool(report.hasErrors()));
    out.set("errorCount", num(report.errorCount));
    out.set("warningCount", num(report.warningCount));
    out.set("advisoryCount", num(report.advisoryCount));
    out.set("profileLimits", std::move(profileLimits));
    out.set("counts", std::move(counts));
    out.set("textures", std::move(textures));
    out.set("memory", std::move(memory));
    out.set("frames", std::move(frames));
    out.set("findings", std::move(findings));
    out.set("recommendations", std::move(recs));
    return out;
}

Json engineBudgetRequestSchema()
{
    Json props = Json::makeObject();
    Json sv = Json::makeObject();
    sv.set("type", Json::makeString("integer"));
    sv.set("const", Json::makeNumber(1));
    props.set("schemaVersion", std::move(sv));
    Json hash = Json::makeObject();
    hash.set("type", Json::makeString("string"));
    hash.set("pattern", Json::makeString("^[0-9a-fA-F]{64}$"));
    props.set("inputSha256", std::move(hash));
    props.set("engineProfile", engineProfileEnumSchema());
    props.set("resourceRoots", stringArraySchema());
    props.set("gobs", stringArraySchema());
    Json ts = Json::makeObject();
    ts.set("description", Json::makeString("Optional .tpl template path string or {path, sha256} binding."));
    props.set("templateSource", std::move(ts));
    props.set("yawSteps", intRangeSchema(1, 72, 8));
    Json pitches = Json::makeObject();
    pitches.set("type", Json::makeString("array"));
    pitches.set("minItems", Json::makeNumber(1));
    pitches.set("maxItems", Json::makeNumber(9));
    Json pItem = Json::makeObject();
    pItem.set("type", Json::makeString("number"));
    pItem.set("minimum", Json::makeNumber(-89));
    pItem.set("maximum", Json::makeNumber(89));
    pitches.set("items", std::move(pItem));
    props.set("pitchDegrees", std::move(pitches));
    props.set("maxViewpoints", intRangeSchema(1, 4096, 256));
    props.set("renderHeatmap", boolSchema(false));
    props.set("heatmapWidth", intRangeSchema(64, 2048, 512));
    props.set("heatmapHeight", intRangeSchema(64, 2048, 512));
    props.set("maxTopMaterialConsumers", intRangeSchema(1, 128, 16));
    props.set("maxWorstViews", intRangeSchema(1, 128, 16));
    props.set("jkWebUniqueMatWarningThreshold", intRangeSchema(1, 4096, 96));

    Json schema = Json::makeObject();
    schema.set("$schema", Json::makeString(std::string(kSchemaDialect)));
    schema.set("title", Json::makeString("RED engine budget audit request"));
    schema.set("description", Json::makeString(
        "Shared request for engine-budget-audit and sed_engine_budget_audit: profiles STD3D_MAX_TEXTURES = 4096 "
        "resident mip slots, WebGL2/WASM VRAM + RAM, 8,192-tri GL flush splits, and optional 2D heatmap PNG."));
    schema.set("type", Json::makeString("object"));
    schema.set("properties", std::move(props));
    schema.set("additionalProperties", Json::makeBool(false));
    schema.set("x-runtimeConstraints", Json::makeString(
        "Provide an optional output PNG path to write the deterministic top-down diagnostic heatmap (create-only). "
        "MCP admits level, resourceRoots, gobs, templateSource, and output paths inside its workspace/resource policy."));
    return schema;
}

JkWebBundleCliRequest parseJkWebBundleRequest(
    const Json& request,
    const std::optional<std::filesystem::path>& levelPath,
    const std::optional<std::string>& levelBytes,
    const std::optional<std::filesystem::path>& outputPath,
    const JkWebBundleIoCallbacks& io)
{
    if ( !request.isObject() )
    {
        usageErr("jkweb-bundle request must be a JSON object", "jkwebBundleInvalidRequest");
    }
    constexpr std::array<std::string_view, 25> kAllowed = {
        "schemaVersion", "mode", "engineProfile", "game", "outputBasename", "archiveExtension",
        "stripUnsupported", "requireHostableMultiplayer", "autoGenerateCogStrings",
        "existingStoredIndexedDbBytes", "inputSha256", "episode", "archives", "stockArchives",
        "extraResources", "options", "fogJsonPath", "jkgmFiles", "additionalFiles",
        "modFiles", "modelsDatFiles", "sabersDatFiles", "jkStringsUniFiles",
        "optionalGraphicsPacks", "buildArchiveBytes",
    };
    for ( const auto& [key, val] : request.object )
    {
        (void)val;
        const bool known = std::find(kAllowed.begin(), kAllowed.end(), key) != kAllowed.end()
            || key == "expectedOutputSha256" || key == "expectedManifestSha256";
        if ( !known )
        {
            usageErr("Unknown field '" + key + "' in jkweb-bundle request", "jkwebBundleInvalidRequest");
        }
    }

    JkWebBundleCliRequest out{};
    auto& core = out.core;

    const std::optional<std::string> modeStr = parseOptString(request, "mode", "jkweb-bundle");
    if ( modeStr.has_value() )
    {
        const std::string m = sed::text::lowerAscii(*modeStr);
        if ( m == "episode" )
        {
            core.mode = sed::level::JkWebBundleMode::EpisodeArchive;
        }
        else if ( m == "mod" || m == "path-mod" )
        {
            core.mode = sed::level::JkWebBundleMode::PathModPack;
        }
        else
        {
            usageErr("jkweb-bundle 'mode' must be 'episode' or 'mod'", "jkwebBundleInvalidRequest");
        }
    }
    else
    {
        core.mode = levelPath.has_value()
            ? sed::level::JkWebBundleMode::EpisodeArchive
            : sed::level::JkWebBundleMode::PathModPack;
    }

    if ( const auto gameStr = parseOptString(request, "game", "jkweb-bundle") )
    {
        const std::string g = sed::text::lowerAscii(*gameStr);
        if ( g == "jk" || g == "jkdf2" || g == "jk1" )
        {
            core.game = sed::ProjectType::JKDF2;
        }
        else if ( g == "mots" )
        {
            core.game = sed::ProjectType::MOTS;
        }
        else
        {
            usageErr("jkweb-bundle 'game' must be 'jk', 'jkdf2', or 'mots'", "jkwebBundleInvalidRequest");
        }
    }
    else if ( const auto extStr = parseOptString(request, "archiveExtension", "jkweb-bundle") )
    {
        if ( sed::text::lowerAscii(*extStr) == ".goo" )
        {
            core.game = sed::ProjectType::MOTS;
        }
    }

    if ( const Json* ep = request.find("engineProfile") )
    {
        core.targetProfile = parseEngineProfileField(*ep, core.game, "jkweb-bundle");
    }
    else
    {
        core.targetProfile = sed::level::EngineProfileId::JkWeb;
    }

    if ( const auto ext = parseOptString(request, "archiveExtension", "jkweb-bundle") )
    {
        core.archiveExtension = sed::text::lowerAscii(*ext);
    }
    else
    {
        core.archiveExtension = (core.game == sed::ProjectType::MOTS) ? ".goo" : ".gob";
    }

    if ( const auto bn = parseOptString(request, "outputBasename", "jkweb-bundle") )
    {
        core.outputBasename = *bn;
    }
    else if ( outputPath.has_value() )
    {
        core.outputBasename = outputPath->stem().string();
    }
    else if ( levelPath.has_value() )
    {
        core.outputBasename = levelPath->stem().string();
    }

    core.stripUnsupported = parseBoolField(request, "stripUnsupported", false, "jkweb-bundle");
    core.requireHostableMultiplayer = parseBoolField(request, "requireHostableMultiplayer", false, "jkweb-bundle");
    core.autoGenerateCogStrings = parseBoolField(request, "autoGenerateCogStrings", false, "jkweb-bundle");
    core.existingStoredIndexedDbBytes = parseU64Field(request, "existingStoredIndexedDbBytes", 0u, "jkweb-bundle");
    core.buildArchiveBytes = parseBoolField(request, "buildArchiveBytes", true, "jkweb-bundle");
    out.expectedOutputSha256 = parseOptString(request, "expectedOutputSha256", "jkweb-bundle");
    out.expectedManifestSha256 = parseOptString(request, "expectedManifestSha256", "jkweb-bundle");

    auto parseFileEntries = [&](const char* fieldName, std::vector<sed::level::JkWebBundleFileEntry>& dest)
    {
        const Json* arr = request.find(fieldName);
        if ( !arr )
        {
            return;
        }
        if ( arr->type != Json::Type::Array )
        {
            usageErr(std::string("jkweb-bundle '") + fieldName + "' must be an array", "jkwebBundleInvalidRequest");
        }
        for ( const Json& item : arr->array )
        {
            if ( !item.isObject() )
            {
                usageErr(std::string("jkweb-bundle '") + fieldName + "' entries must be objects", "jkwebBundleInvalidRequest");
            }
            const auto rel = parseOptString(item, "relativePath", fieldName);
            const auto path = parseOptString(item, "path", fieldName);
            if ( !rel || rel->empty() || !path || path->empty() )
            {
                usageErr(std::string("jkweb-bundle '") + fieldName + "' entries require non-empty 'relativePath' and 'path'",
                    "jkwebBundleInvalidRequest");
            }
            const std::filesystem::path fsPath(*path);
            dest.push_back(sed::level::JkWebBundleFileEntry{
                .relativePath = *rel,
                .bytes = io.readFile(fsPath, kMaxBundleSingleFileBytes),
                .source = fsPath.filename().string(),
            });
        }
    };

    if ( core.mode == sed::level::JkWebBundleMode::EpisodeArchive )
    {
        if ( !levelPath.has_value() || !levelBytes.has_value() )
        {
            usageErr("jkweb-bundle mode='episode' requires an exported .jkl level path", "jkwebBundleInvalidRequest");
        }
        core.packageRequest.inputBytes = *levelBytes;
        core.packageRequest.levelFileName = levelPath->filename().string();
        core.packageRequest.archiveExtension = core.archiveExtension;

        const Json* epObj = request.find("episode");
        if ( !epObj || !epObj->isObject() )
        {
            usageErr("jkweb-bundle mode='episode' requires an 'episode' object", "jkwebBundleInvalidRequest");
        }
        const auto title = parseOptString(*epObj, "episodeTitle", "episode");
        if ( !title || title->empty() )
        {
            usageErr("jkweb-bundle episode.episodeTitle is required", "jkwebBundleInvalidRequest");
        }
        core.packageRequest.episodeTitle = *title;
        if ( const auto lfn = parseOptString(*epObj, "levelFileName", "episode") )
        {
            core.packageRequest.levelFileName = *lfn;
        }
        if ( const Json* et = epObj->find("episodeType") )
        {
            if ( et->type != Json::Type::Number || !std::isfinite(et->number) || !et->isInteger() )
            {
                usageErr("jkweb-bundle episode.episodeType must be an integer", "jkwebBundleInvalidRequest");
            }
            core.packageRequest.episodeType = static_cast<std::int32_t>(et->number);
        }
        else
        {
            core.packageRequest.episodeType = 2; // Default MP hostable for JKWeb episode bundler
        }
        core.levelDisplayName = parseOptString(*epObj, "levelDisplayName", "episode");

        if ( const Json* archives = request.find("archives") )
        {
            if ( archives->type != Json::Type::Array )
            {
                usageErr("jkweb-bundle 'archives' must be an array", "jkwebBundleInvalidRequest");
            }
            for ( const Json& item : archives->array )
            {
                if ( item.type == Json::Type::String )
                {
                    core.packageRequest.archives.push_back(io.loadArchive(std::filesystem::path(item.str), false, std::nullopt));
                }
                else if ( item.isObject() )
                {
                    const auto p = parseOptString(item, "path", "archives");
                    const auto sha = parseOptString(item, "sha256", "archives");
                    if ( !p || p->empty() )
                    {
                        usageErr("jkweb-bundle archives entry requires 'path'", "jkwebBundleInvalidRequest");
                    }
                    core.packageRequest.archives.push_back(io.loadArchive(std::filesystem::path(*p), false, sha));
                }
                else
                {
                    usageErr("jkweb-bundle archives entries must be strings or {path, sha256?} objects",
                        "jkwebBundleInvalidRequest");
                }
            }
        }
        if ( const Json* stocks = request.find("stockArchives") )
        {
            if ( stocks->type != Json::Type::Array )
            {
                usageErr("jkweb-bundle 'stockArchives' must be an array of paths", "jkwebBundleInvalidRequest");
            }
            for ( const Json& item : stocks->array )
            {
                if ( item.type != Json::Type::String || item.str.empty() )
                {
                    usageErr("jkweb-bundle 'stockArchives' entries must be non-empty strings", "jkwebBundleInvalidRequest");
                }
                core.packageRequest.archives.push_back(io.loadArchive(std::filesystem::path(item.str), true, std::nullopt));
            }
        }
        if ( const Json* extras = request.find("extraResources") )
        {
            if ( extras->type != Json::Type::Array )
            {
                usageErr("jkweb-bundle 'extraResources' must be an array", "jkwebBundleInvalidRequest");
            }
            for ( const Json& item : extras->array )
            {
                if ( !item.isObject() )
                {
                    usageErr("jkweb-bundle extraResources entries must be objects", "jkwebBundleInvalidRequest");
                }
                const auto name = parseOptString(item, "name", "extraResources");
                const auto folder = parseOptString(item, "folder", "extraResources");
                if ( !name || name->empty() || !folder || folder->empty() )
                {
                    usageErr("jkweb-bundle extraResources entries require 'name' and 'folder'", "jkwebBundleInvalidRequest");
                }
                core.packageRequest.extraResources.push_back(sed::level::PackageExtraResource{ *name, *folder });
            }
        }
        if ( const Json* optsObj = request.find("options") )
        {
            if ( !optsObj->isObject() )
            {
                usageErr("jkweb-bundle 'options' must be an object", "jkwebBundleInvalidRequest");
            }
            core.packageRequest.options.maxNodes = parseIntInRange(*optsObj, "maxNodes", 0u, 1'000'000u, 4096u, "options");
            core.packageRequest.options.maxEdges = parseIntInRange(*optsObj, "maxEdges", 0u, 10'000'000u, 8192u, "options");
            core.packageRequest.options.maxDepth = parseIntInRange(*optsObj, "maxDepth", 0u, 100'000u, 0u, "options");
            core.packageRequest.options.maxPackageBytes = static_cast<std::size_t>(
                parseU64Field(*optsObj, "maxPackageBytes", 128ull * 1024ull * 1024ull, "options"));
            core.packageRequest.options.allowUnverifiedReferences =
                parseBoolField(*optsObj, "allowUnverifiedReferences", false, "options");
        }
        if ( const auto fogPath = parseOptString(request, "fogJsonPath", "jkweb-bundle") )
        {
            if ( !fogPath->empty() )
            {
                core.fogJsonBytes = io.readFile(std::filesystem::path(*fogPath), kMaxBundleFogBytes);
            }
        }
        parseFileEntries("jkgmFiles", core.jkgmFiles);
        parseFileEntries("additionalFiles", core.additionalEntries);
    }
    else
    {
        parseFileEntries("modFiles", core.modFiles);
        auto readLayerArray = [&](const char* key, std::vector<std::string>& dest)
        {
            const Json* arr = request.find(key);
            if ( !arr )
            {
                return;
            }
            if ( arr->type != Json::Type::Array )
            {
                usageErr(std::string("jkweb-bundle '") + key + "' must be an array of paths", "jkwebBundleInvalidRequest");
            }
            for ( const Json& item : arr->array )
            {
                if ( item.type != Json::Type::String || item.str.empty() )
                {
                    usageErr(std::string("jkweb-bundle '") + key + "' entries must be non-empty paths",
                        "jkwebBundleInvalidRequest");
                }
                dest.push_back(io.readFile(std::filesystem::path(item.str), 4u * 1024u * 1024u));
            }
        };
        readLayerArray("modelsDatFiles", core.modelsDatLayers);
        readLayerArray("sabersDatFiles", core.sabersDatLayers);
        readLayerArray("jkStringsUniFiles", core.jkStringsUniLayers);
        if ( const Json* optPacks = request.find("optionalGraphicsPacks") )
        {
            if ( optPacks->type != Json::Type::Array )
            {
                usageErr("jkweb-bundle 'optionalGraphicsPacks' must be an array of filenames",
                    "jkwebBundleInvalidRequest");
            }
            for ( const Json& item : optPacks->array )
            {
                if ( item.type != Json::Type::String || item.str.empty() )
                {
                    usageErr("jkweb-bundle 'optionalGraphicsPacks' entries must be non-empty strings",
                        "jkwebBundleInvalidRequest");
                }
                core.optionalGraphicsPacks.push_back(item.str);
            }
        }
    }

    return out;
}

Json jkWebBundlePlanJson(
    const sed::level::JkWebBundlePlan& plan,
    const std::string& inputSha256)
{
    Json wire = Json::makeObject();
    wire.set("rawBytes", numU64(plan.wireTransfer.rawBytes));
    wire.set("estimatedDeflateWireBytes", numU64(plan.wireTransfer.estimatedDeflateWireBytes));
    wire.set("blockCount", num(plan.wireTransfer.blockCount));
    wire.set("compressionRatio", Json::makeNumber(round4(plan.wireTransfer.compressionRatio)));
    wire.set("estimatedP2pSeconds", Json::makeNumber(round4(plan.wireTransfer.estimatedP2pSeconds)));
    wire.set("estimatedRelaySeconds", Json::makeNumber(round4(plan.wireTransfer.estimatedRelaySeconds)));

    auto entriesToJson = [](const std::vector<sed::level::PackageEntry>& list)
    {
        Json arr = Json::makeArray();
        for ( const auto& e : list )
        {
            Json row = Json::makeObject();
            row.set("path", Json::makeString(e.path));
            row.set("source", Json::makeString(e.source));
            row.set("bytes", num(e.bytes));
            row.set("sha256", Json::makeString(e.sha256));
            arr.array.push_back(std::move(row));
        }
        return arr;
    };

    Json stripped = Json::makeArray();
    for ( const std::string& s : plan.strippedEntries )
    {
        stripped.array.push_back(Json::makeString(s));
    }
    Json optPacks = Json::makeArray();
    for ( const std::string& p : plan.optionalLocalPacks )
    {
        optPacks.array.push_back(Json::makeString(p));
    }
    Json issues = Json::makeArray();
    for ( const auto& i : plan.issues )
    {
        Json row = Json::makeObject();
        row.set("severity", Json::makeString(i.severity));
        row.set("code", Json::makeString(i.code));
        row.set("reference", Json::makeString(i.reference));
        row.set("message", Json::makeString(i.message));
        issues.array.push_back(std::move(row));
    }
    Json scopes = Json::makeArray();
    for ( const std::string& s : plan.unverifiedScopes )
    {
        scopes.array.push_back(Json::makeString(s));
    }

    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(plan.canBuild));
    out.set("command", Json::makeString("jkweb-bundle"));
    out.set("mode", Json::makeString(plan.mode == sed::level::JkWebBundleMode::EpisodeArchive ? "episode" : "mod"));
    out.set("engineProfile", Json::makeString(plan.targetProfileName));
    out.set("canBuild", Json::makeBool(plan.canBuild));
    out.set("runtimeClosureVerified", Json::makeBool(false));
    if ( !inputSha256.empty() )
    {
        out.set("inputSha256", Json::makeString(inputSha256));
    }
    out.set("normalizedBasename", Json::makeString(plan.normalizedBasename));
    out.set("archiveExtension", Json::makeString(plan.archiveExtension));
    out.set("outputSha256", plan.canBuild ? Json::makeString(plan.outputSha256) : Json{});
    out.set("fingerprintSha256", Json::makeString(plan.fingerprintSha256));
    out.set("manifestSha256", Json::makeString(plan.manifestSha256));
    out.set("outputBytes", num(plan.outputBytes));
    out.set("cogStringsChecked", Json::makeBool(plan.cogStringsChecked));
    out.set("cogStringsHasLevelName", Json::makeBool(plan.cogStringsHasLevelName));
    out.set("fogJsonIncluded", Json::makeBool(plan.fogJsonIncluded));
    out.set("jkgmFilesIncluded", num(plan.jkgmFilesIncluded));
    out.set("mergedModelsCount", num(plan.mergedModelsCount));
    out.set("mergedSabersCount", num(plan.mergedSabersCount));
    out.set("wireTransfer", std::move(wire));
    out.set("entries", entriesToJson(plan.entries));
    out.set("stockOmissions", entriesToJson(plan.stockOmissions));
    out.set("strippedEntries", std::move(stripped));
    out.set("optionalLocalPacks", std::move(optPacks));
    out.set("issues", std::move(issues));
    out.set("unverifiedScopes", std::move(scopes));
    return out;
}

Json jkWebBundleRequestSchema()
{
    Json fileEntry = Json::makeObject();
    fileEntry.set("type", Json::makeString("object"));
    Json feProps = Json::makeObject();
    Json nonEmptyStr = Json::makeObject();
    nonEmptyStr.set("type", Json::makeString("string"));
    nonEmptyStr.set("minLength", Json::makeNumber(1));
    feProps.set("relativePath", nonEmptyStr);
    feProps.set("path", nonEmptyStr);
    fileEntry.set("properties", std::move(feProps));
    Json feReq = Json::makeArray();
    feReq.array = { Json::makeString("relativePath"), Json::makeString("path") };
    fileEntry.set("required", std::move(feReq));
    fileEntry.set("additionalProperties", Json::makeBool(false));

    Json fileEntryArray = Json::makeObject();
    fileEntryArray.set("type", Json::makeString("array"));
    fileEntryArray.set("items", fileEntry);

    Json props = Json::makeObject();
    Json sv = Json::makeObject();
    sv.set("type", Json::makeString("integer"));
    sv.set("const", Json::makeNumber(1));
    props.set("schemaVersion", std::move(sv));
    Json mode = Json::makeObject();
    mode.set("type", Json::makeString("string"));
    Json modeVals = Json::makeArray();
    modeVals.array = { Json::makeString("episode"), Json::makeString("mod") };
    mode.set("enum", std::move(modeVals));
    props.set("mode", std::move(mode));
    props.set("engineProfile", engineProfileEnumSchema());
    Json game = Json::makeObject();
    game.set("type", Json::makeString("string"));
    Json gameVals = Json::makeArray();
    gameVals.array = { Json::makeString("jk"), Json::makeString("jkdf2"), Json::makeString("mots") };
    game.set("enum", std::move(gameVals));
    props.set("game", std::move(game));
    props.set("outputBasename", nonEmptyStr);
    Json ext = Json::makeObject();
    ext.set("type", Json::makeString("string"));
    Json extVals = Json::makeArray();
    extVals.array = { Json::makeString(".gob"), Json::makeString(".goo") };
    ext.set("enum", std::move(extVals));
    props.set("archiveExtension", std::move(ext));
    props.set("stripUnsupported", boolSchema(false));
    props.set("requireHostableMultiplayer", boolSchema(false));
    props.set("autoGenerateCogStrings", boolSchema(false));
    props.set("existingStoredIndexedDbBytes", intRangeSchema(0, 1e12, 0));
    Json hash = Json::makeObject();
    hash.set("type", Json::makeString("string"));
    hash.set("pattern", Json::makeString("^[0-9a-fA-F]{64}$"));
    props.set("inputSha256", hash);
    props.set("expectedOutputSha256", hash);
    props.set("expectedManifestSha256", hash);
    Json ep = Json::makeObject();
    ep.set("type", Json::makeString("object"));
    props.set("episode", std::move(ep));
    Json archives = Json::makeObject();
    archives.set("type", Json::makeString("array"));
    props.set("archives", std::move(archives));
    props.set("stockArchives", stringArraySchema());
    Json extras = Json::makeObject();
    extras.set("type", Json::makeString("array"));
    props.set("extraResources", std::move(extras));
    Json opts = Json::makeObject();
    opts.set("type", Json::makeString("object"));
    props.set("options", std::move(opts));
    props.set("fogJsonPath", nonEmptyStr);
    props.set("jkgmFiles", fileEntryArray);
    props.set("additionalFiles", fileEntryArray);
    props.set("modFiles", fileEntryArray);
    props.set("modelsDatFiles", stringArraySchema());
    props.set("sabersDatFiles", stringArraySchema());
    props.set("jkStringsUniFiles", stringArraySchema());
    props.set("optionalGraphicsPacks", stringArraySchema());
    props.set("buildArchiveBytes", boolSchema(true));

    Json schema = Json::makeObject();
    schema.set("$schema", Json::makeString(std::string(kSchemaDialect)));
    schema.set("title", Json::makeString("RED JKWeb/JKZone episode and mod bundler request"));
    schema.set("description", Json::makeString(
        "Shared request for jkweb-bundle and sed_jkweb_bundle: validates maps.js/mods.js/library.js rules, "
        "reserved retail episode names, HOST_TYPES, cogstrings.uni, target-aware fog.json/jkgm/, "
        "multi-mod models.dat/sabers.dat merge, and 1 MiB deflate P2P transfer estimates."));
    schema.set("type", Json::makeString("object"));
    schema.set("properties", std::move(props));
    schema.set("additionalProperties", Json::makeBool(false));
    schema.set("x-runtimeConstraints", Json::makeString(
        "Supply an optional create-only output .gob/.goo path to write the reviewed bundle. "
        "Rejects all 10 reserved retail episode names, >31-char basenames, excluded mod extensions, "
        "paths >127 bytes or >8 depth, >50,000 mod files, >1 GiB map/mod, and >2 GiB IndexedDB usage."));
    return schema;
}

} // namespace sed_agent
