#include "agent_lightmap_bake.hpp"
#include "agent_model_native.hpp"
#include "agent_map_requirements.hpp"
#include "agent_modern_gfx.hpp"
#include "agent_player_view.hpp"
#include "agent_coop_mp_verify.hpp"
#include "agent_engine_bundle.hpp"
#include "agent_level_fog.hpp"
#include "agent_ride_audit.hpp"
#include "agent_road_operations.hpp"
#include "agent_schema.hpp"
#include "sed/level/race_assistants.hpp"
#include "sed/level/ray_lighting.hpp"
#include "sed/level/ride_audit.hpp"
#include "sed/level/road_builder.hpp"
#include "agent_campaign.hpp"

#include "agent_workspace.hpp"
#include "sed/level/overview.hpp"
#include "sed/level/package.hpp"
#include "sed/render/software_snapshot.hpp"
#include "sed/assets/jo_ja_lightmap_refine.hpp"
#include "sed/assets/mat_write.hpp"
#include "sed/assets/obj_import.hpp"
#include "sed/assets/runtime_archive.hpp"

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <iterator>
#include <limits>
#include <stdexcept>
#include <utility>

namespace sed_agent
{
namespace
{
// Reconstructed from the published validators. The retained command catalog,
// archive helper and patch envelope below preserve recovered source text.
constexpr std::string_view kDialect = "https://json-schema.org/draft/2020-12/schema";
constexpr double kInt32Minimum = -2147483648.0;
constexpr double kInt32Maximum = 2147483647.0;
constexpr double kUint32Maximum = 4294967295.0;
constexpr double kFinite = std::numeric_limits<double>::max();
constexpr double kFloat = std::numeric_limits<float>::max();
using Names = std::initializer_list<const char*>;
using Properties = std::initializer_list<std::pair<const char*, Json>>;

Json type(const char* name)
{
    Json result = Json::makeObject();
    result.set("type", Json::makeString(name));
    return result;
}
Json strings(const Names names)
{
    Json result = Json::makeArray();
    for ( const auto* name : names ) result.array.push_back(Json::makeString(name));
    return result;
}
Json numeric(double minimum = -kFinite, double maximum = kFinite, bool integer = false)
{
    Json result = type(integer ? "integer" : "number");
    result.set("minimum", Json::makeNumber(minimum));
    result.set("maximum", Json::makeNumber(maximum));
    return result;
}
Json positive(double maximum = kFinite)
{
    Json result = numeric(0, maximum);
    result.set("exclusiveMinimum", Json::makeNumber(0));
    return result;
}
Json index()
{
    return numeric(0, kInt32Maximum, true);
}
Json signedIndex()
{
    return numeric(kInt32Minimum, kInt32Maximum, true);
}
Json uint32()
{
    return numeric(0, kUint32Maximum, true);
}
Json text(std::size_t minimum = 0, std::size_t maximum = 0)
{
    Json result = type("string");
    if ( minimum ) result.set("minLength", Json::makeNumber(static_cast<double>(minimum)));
    if ( maximum ) result.set("maxLength", Json::makeNumber(static_cast<double>(maximum)));
    return result;
}
Json pattern(const std::string& expression, std::size_t minimum = 0, std::size_t maximum = 0)
{
    Json result = text(minimum, maximum);
    // '$' alone can match before a final newline in standards validators.
    result.set("pattern", Json::makeString(expression + "(?![\\s\\S])"));
    return result;
}
Json token(std::size_t maximum = 127)
{
    return pattern(R"(^(?!.*["#])[!-~]+$)", 1, maximum);
}
Json resourceName(bool material)
{
    return pattern(material
        ? R"(^(?!.*\.\.)(?!.*[/\\:<>|*?,="'#])[!-~]+\.[mM][aA][tT]$)"
        : R"(^(?!.*\.\.)(?!.*[/\\:<>|*?,="'#])[!-~]+\.[cC][mM][pP]$)", 5, 127);
}
Json hash()
{
    return pattern("^[0-9a-fA-F]{64}$", 64, 64);
}
Json authoredCogScriptName()
{
    // Match isValidAuthoredCogScriptName, whose punctuation domain differs
    // from material/colormap registration (for example #, .., comma and =).
    return pattern(R"(^(?!.*[/\\:*?"<>|])[!-~]+\.[cC][oO][gG]$)", 5, 31);
}
Json enumeration(const Names names)
{
    Json result = type("string");
    result.set("enum", strings(names));
    return result;
}
Json constant(const char* value)
{
    Json result = type("string");
    result.set("const", Json::makeString(value));
    return result;
}
Json described(Json schema, const char* description)
{
    schema.set("description", Json::makeString(description));
    return schema;
}
Json array(Json item, std::size_t minimum = 0, std::size_t maximum = 0)
{
    Json result = type("array");
    result.set("items", std::move(item));
    if ( minimum ) result.set("minItems", Json::makeNumber(static_cast<double>(minimum)));
    if ( maximum ) result.set("maxItems", Json::makeNumber(static_cast<double>(maximum)));
    return result;
}
Json tuple(Json item, std::size_t count)
{
    return array(std::move(item), count, count);
}
Json vector(double minimum = -kFinite, double maximum = kFinite)
{
    return tuple(numeric(minimum, maximum), 3);
}
Json coordinate()
{
    return vector(-1000000, 1000000);
}
Json choice(const char* keyword, std::initializer_list<Json> choices)
{
    Json result = Json::makeObject();
    Json list = Json::makeArray();
    for ( const auto& item : choices ) list.array.push_back(item);
    result.set(keyword, std::move(list));
    return result;
}
Json nullable(Json schema)
{
    return choice("anyOf", { std::move(schema), type("null") });
}
Json required(const Names names)
{
    Json result = Json::makeObject();
    result.set("required", strings(names));
    return result;
}
Json absent(const Names names)
{
    Json choices = Json::makeArray();
    for ( const auto* name : names ) choices.array.push_back(required({ name }));
    Json present = Json::makeObject();
    present.set("anyOf", std::move(choices));
    Json result = Json::makeObject();
    result.set("not", std::move(present));
    return result;
}
Json propertyRule(const Properties properties)
{
    Json result = Json::makeObject();
    Json fields = Json::makeObject();
    for ( const auto& [name, schema] : properties ) fields.set(name, schema);
    result.set("properties", std::move(fields));
    return result;
}
Json object(const Properties properties, const Names names = {}, bool closed = true)
{
    Json result = propertyRule(properties);
    result.set("type", Json::makeString("object"));
    result.set("required", strings(names));
    result.set("additionalProperties", Json::makeBool(!closed));
    return result;
}
void allOf(Json& schema, Json rule)
{
    Json list = schema.find("allOf") ? *schema.find("allOf") : Json::makeArray();
    list.array.push_back(std::move(rule));
    schema.set("allOf", std::move(list));
}
Json condition(Json test, Json consequence)
{
    Json result = Json::makeObject();
    result.set("if", std::move(test));
    result.set("then", std::move(consequence));
    return result;
}
Json hasProperty(const char* name, Json rule)
{
    Json result = propertyRule({ { name, std::move(rule) } });
    result.set("required", strings({ name }));
    return result;
}
Json atLeastOne(const Names names)
{
    Json list = Json::makeArray();
    for ( const auto* name : names ) list.array.push_back(required({ name }));
    Json result = Json::makeObject();
    result.set("anyOf", std::move(list));
    return result;
}
Json exactlyOne(const char* first, const char* second)
{
    return choice("oneOf", { required({ first }), required({ second }) });
}
Json nonzero(Json schema)
{
    schema.set("not", parseJson(R"({"const":[0,0,0]})"));
    return schema;
}
Json nonzeroNumber(Json schema)
{
    schema.set("not", parseJson(R"({"const":0})"));
    return schema;
}
Json boundFile(bool closed)
{
    return object({ { "path", text(1) }, { "sha256", hash() } }, { "path", "sha256" }, closed);
}
Json archives()
{
    return described(array(boundFile(false), 1, 16),
        "Explicit captured archives in precedence order. Entry extension fields remain accepted by the legacy loader.");
}

Json surfacePair(const bool validIndex = true)
{
    return tuple(validIndex ? index() : numeric(kInt32Minimum, kInt32Maximum, true), 2);
}

Json surfaces(const bool batch)
{
    Json result = array(surfacePair(batch), 1, batch ? 256 : 0);
    if ( batch ) result.set("uniqueItems", Json::makeBool(true));
    return result;
}
Json color(bool unitRgb = true)
{
    Json result = type("array");
    result.set("minItems", Json::makeNumber(3));
    result.set("maxItems", Json::makeNumber(4));
    Json prefix = Json::makeArray();
    for ( int i = 0; i < 3; ++i ) prefix.array.push_back(unitRgb ? numeric(0, 1) : numeric(-kFloat, kFloat));
    prefix.array.push_back(numeric(-kFloat, kFloat));
    result.set("prefixItems", std::move(prefix));
    result.set("items", Json::makeBool(false));
    return result;
}
Json frameList()
{
    return array(object({ { "position", coordinate() }, { "orientation", coordinate() } },
        { "position", "orientation" }, false), 1, 256);
}
Json placementLayout()
{
    Json result = object({
        { "kind", enumeration({ "linear", "grid", "radial" }) },
        { "origin", vector() }, { "step", vector() }, { "stepU", vector() }, { "stepV", vector() },
        { "axis", vector() }, { "count", signedIndex() }, { "countU", signedIndex() }, { "countV", signedIndex() },
        { "radius", numeric() }, { "startDegrees", numeric() }, { "sweepDegrees", numeric() }
    }, {}, false);
    allOf(result, propertyRule({ { "origin", coordinate() } }));
    Json linear = propertyRule({ { "kind", constant("linear") } });
    allOf(result, condition(std::move(linear), propertyRule({
        { "count", numeric(1, 256, true) }, { "step", coordinate() } })));
    allOf(result, condition(hasProperty("kind", constant("grid")), propertyRule({
        { "countU", numeric(1, 256, true) }, { "countV", numeric(1, 256, true) },
        { "stepU", coordinate() }, { "stepV", coordinate() } })));
    allOf(result, condition(hasProperty("kind", constant("radial")), propertyRule({
        { "count", numeric(1, 256, true) }, { "axis", nonzero(coordinate()) },
        { "radius", positive(1000000) }, { "startDegrees", numeric(-1000000, 1000000) },
        { "sweepDegrees", nonzeroNumber(numeric(-360, 360)) } })));
    result.set("x-runtimeConstraints", Json::makeString(
        "Active grid countU*countV must be <=256; generated positions must be distinct and within +/-1000000. Layout defaults are applied by runtime. Inactive fields retain typed legacy admission."));
    return result;
}
Json flagMask()
{
    Json result = object({ { "any", uint32() }, { "all", uint32() }, { "none", uint32() } }, {}, false);
    allOf(result, atLeastOne({ "any", "all", "none" }));
    return result;
}
std::string foldedPattern(const std::string& textValue)
{
    std::string result;
    for ( char c : textValue )
    {
        if ( c >= 'a' && c <= 'z' )
        {
            result += '[';
            result += c;
            result += static_cast<char>(c - 'a' + 'A');
            result += ']';
        }
        else result += c;
    }
    return result;
}
Json kinds(bool referencesOnly = false)
{
    std::string expression = "^(?:";
    bool first = true;
    const Names references{ "thing", "thg", "sector", "sec", "surface", "srf", "cog" };
    const Names all{ "message", "int", "integer", "flex", "float", "vector", "vect", "thing",
        "sector", "surface", "sound", "wav", "material", "mat", "model", "3do",
        "template", "tpl", "keyframe", "key", "ai", "cog" };
    for ( const auto* name : referencesOnly ? references : all )
    {
        if ( !first ) expression += '|';
        first = false;
        expression += foldedPattern(name);
    }
    return pattern(expression + ")$");
}
Json cogValue()
{
    return choice("anyOf", { text(), numeric() });
}
Json cogTarget()
{
    Json pair = required({ "sector", "surface" });
    allOf(pair, absent({ "targetIndex" }));
    Json numbered = required({ "targetIndex" });
    allOf(numbered, absent({ "sector", "surface" }));
    return choice("oneOf", { std::move(pair), std::move(numbered) });
}
void cogTargetRules(Json& result, bool rebind = false)
{
    Json pairSeen = atLeastOne({ "sector", "surface" });
    Json pair = required({ "sector", "surface" });
    allOf(pair, absent({ "targetIndex" }));
    allOf(pair, propertyRule({ { "kind", pattern("^" + foldedPattern("surface") + "$") } }));
    if ( rebind )
    {
        // kind takes precedence; type is read only when kind is absent.
        allOf(pair, condition(absent({ "kind" }), propertyRule({
            { "type", pattern("^" + foldedPattern("surface") + "$") } })));
    }
    allOf(result, condition(std::move(pairSeen), std::move(pair)));
}
Json cogBinding()
{
    Json result = object({ { "symbol", text() }, { "symbolName", text() }, { "name", text() },
        { "kind", kinds() }, { "targetIndex", numeric(-1, kInt32Maximum, true) },
        { "sector", index() }, { "surface", index() }, { "value", cogValue() },
        { "default", parseJson(R"({"type":"boolean","const":true})") } }, { "kind" }, false);
    allOf(result, atLeastOne({ "symbol", "symbolName", "name" }));
    cogTargetRules(result);
    Json valueSelection = exactlyOne("value", "default");
    allOf(valueSelection, absent({ "targetIndex", "sector", "surface" }));
    Json referenceKind = hasProperty("kind", kinds(true));
    Json nonReferenceKind = Json::makeObject();
    nonReferenceKind.set("not", referenceKind);
    allOf(valueSelection, std::move(nonReferenceKind));
    Json targetSelection = cogTarget();
    allOf(targetSelection, absent({ "value", "default" }));
    allOf(targetSelection, std::move(referenceKind));
    allOf(result, choice("oneOf", { std::move(valueSelection), std::move(targetSelection) }));
    allOf(result, condition(hasProperty("kind", pattern("^(?:" + foldedPattern("int") + "|"
        + foldedPattern("integer") + ")$")), propertyRule({ { "value", choice("anyOf", {
            text(), numeric(kInt32Minimum, kInt32Maximum, true) }) } })));
    allOf(result, condition(hasProperty("kind", pattern("^(?:" + foldedPattern("flex") + "|"
        + foldedPattern("float") + ")$")), propertyRule({ { "value", choice("anyOf", {
            text(), numeric(-kFloat, kFloat) }) } })));
    return result;
}
Json operation(const std::string& name, Json result)
{
    Json properties = *result.find("properties");
    properties.set("op", constant(name.c_str()));
    result.set("properties", std::move(properties));
    Json names = *result.find("required");
    names.array.insert(names.array.begin(), Json::makeString("op"));
    result.set("required", std::move(names));
    result.set("$schema", Json::makeString(std::string(kDialect)));
    result.set("title", Json::makeString("RED patch operation " + name));
    std::string runtime = "Current record ranges, project support, geometry validity, source/resource hashes, COG declaration compatibility, generated counts and cross-field arithmetic are runtime checks. A schema match does not prove gameplay or geometry safety.";
    if ( name == "bindThingArchitecture" || name == "rebindThingArchitecture" || name == "bakeThingArchitecture" )
    {
        runtime += " Requires captured patch-root resourceArchives and an effective MotS Arch owner with a resolvable model; operation-local archives are not supported. Samples must exactly match geoset-zero mesh/vertex counts and every lower LOD must fit those prefixes. A larger lower LOD refuses with archLowerLodOverflow. Successful authoring creates private samples and clears only the selected owner's automatic-bake baseline.";
        if ( name == "bakeThingArchitecture" )
        {
            runtime += " Hierarchy/world addressing, source-light and blocker budgets remain runtime checks. These explicit editor profiles do not claim retail-baker equivalence; the v1 bake-input digest excludes blocker geometry.";
        }
    }
    if ( name == "removeIndyPvs" )
        runtime += " Indy only. Discard one imported precomputed visibility section in the output copy before editing geometry. No replacement visibility is generated.";
    if ( name == "addPrism" )
    {
        runtime += " center is the middle of the floor. radius reaches the corners, wallDistance the middle of each wall; give one. The first corner points along +X before rotationDegrees turns the room about its vertical axis. Geometry must not overlap an existing sector.";
    }
    if ( name == "setThingPosition" || name == "setThingOrientation" || name == "translateThings" )
        runtime += " Existing Thing poses are editable in JK, MotS, Indy and DroidWorks. Positions must be strictly inside a single sector.";
    if ( name == "addBox" || name == "addPrism" || name == "extrudeSurface" )
        runtime += " For imported Indy or DroidWorks missions, supply hash-bound resourceArchives at the request root to resolve ambiguous COG values before appending sectors.";
    if ( name == "addBox" )
    {
        runtime += " Corner spelling requires each max-min extent in 0.0002..200000; all final coordinates must remain within +/-1000000. Geometry must be closed, convex and non-overlapping.";
    }
    if ( name == "addOutdoorSector" )
    {
        runtime += " Appends one large box sector that other sectors look into: it holds the sky, the ground and the scenery models, and may overlap the sectors inside it. margin is measured from the given sectors, or from every sector except earlier outdoor ones. The report lists the sectors wholly inside it and those that cross its boundary. sky draws the sides as horizon sky and the top as ceiling sky.";
    }
    if ( name == "openOutdoorWindows" )
    {
        runtime += " Turns solid, unadjoined faces that lie inside the outdoor sector into windows onto it; with sectors, every such face that looks sideways (sides, on by default) or down from the ceiling (top). Floors are never opened. All windows share one far face, which keeps the engine's visibility walk short and that face's look and collision unchanged. Players cannot pass; shots can unless passShots is false. JK and MotS only. Not yet tried in the original game executables.";
    }
    if ( name == "buildRoad" )
    {
        runtime += " Builds a road as a chain of convex sectors along a smooth line through the knots, joined end to end. A knot is the middle of the road surface, [x, y, z] or {at, ...}; a knot's style holds until another knot names one. Width, height, bank and the height above the ground never overshoot their knots. Bends and changes of slope get shorter sectors; a road that bends too tightly for its width is refused with the place. startAt and endAt name solid upright faces of existing sectors that the road opens into, with the first or last knot at their foot; closed joins the end to the start. open turns sides into windows onto outdoorSector, which must hold the whole road. The report gives the new sectors in order, the length, the tightest radius, pairs of sectors that share space (overlaps), the faces that close its ends, and for every knot its sector, distance and heading; listStations adds the same for every sector. A heading is the yaw of a Thing that looks along the road.";
    }
    if ( name == "defineTemplate" )
    {
        runtime += " Template tokens must have balanced parentheses and parse through the shared template loader; parent availability and preservation of referenced templates are checked against the current document.";
    }
    if ( name == "buildStairs" || name == "buildSwitchbackStairs" )
    {
        runtime += " Optional walkability.maxStepRise is a caller-supplied advisory only; exceeding a valid limit never clamps or refuses structurally valid stairs. Reports compare recipe-internal rises at creation, exclude external joins, later edits, clearance and player/engine settings, and always leave gameplayVerified false. The level output hash does not bind advisory settings.";
    }
    if ( name == "setLevelHeader" )
    {
        runtime += " mipmapDistances and lodDistances must be non-decreasing.";
    }
    if ( name == "setExtraBuffers" )
    {
        runtime += " Each value is spare capacity the exported level declares beyond what it needs, as in Level Settings > Extra Buffers. Omitted buffers keep their stored values. A multiplayer level needs spare materials for joining players' models; validate warns below 32.";
    }
    if ( name == "setSurfaceUv" )
    {
        runtime += " Supply one UV pair per corner in query order. uvCoordinateSpace must match query. Omitted means texturePixels. Use normalized for NDY.";
    }
    if ( name == "setVertexLight" )
    {
        runtime += " JK and DroidWorks store mono. Indy uses red, green and blue. MotS supports all four channels.";
    }
    if ( name == "fitSurfaceTexture" )
    {
        runtime += " Fit a texture-pixel face using explicit width and height. For a normalized face supply uvCoordinateSpace 'normalized' alone to fit one repeat. Units must match query.";
    }
    if ( name == "alignSurfaceTexture" )
    {
        runtime += " Requires one exact complete shared edge, a compatible affine reference mapping and shared-core representability. The otherSector/otherSurface face is the reference.";
    }
    if ( name == "bakeLighting" )
    {
        runtime += " Ray CPU transport requires opaque single-cel material resources, refuses mirror floors and legacy intensity/range/skyRange/bounce/mirror settings, and accepts skyIntensity 0..1000. Ray options require transport=ray. Legacy disabled sky may ignore skyColor; enabled sky accepts finite stored-float components. Disabled bounce retains numeric inactive range admission. Light limits require floor<=cap; resource capture, winner identity, emission and occlusion remain runtime checks.";
    }
    if ( name == "shadowCuts" )
    {
        runtime += " selectedReceivers requires distinct non-adjoined world faces with light mode 3, geometry mode 3/4, a named material (not blank/none), no sky/explicit translucency and valid simple convex geometry. It checks the span of every selected descendant in the reopened output against maxEdge. The patch shares a 250000-record geometry work budget across receiver operations. A required cut that exceeds a limit or fails geometry checks refuses the patch. Neighbour edge corners may be inserted. MAT alpha and runtime appearance are not inspected. All modes retain the placed-COG guard.";
    }
    result.set("x-runtimeConstraints", Json::makeString(std::move(runtime)));
    return result;
}
Json operationShape(const std::string_view name)
{
    if ( name == "addLight" || name == "setLight" )
    {
        Json result = object({ { "light", index() }, { "position", coordinate() },
            { "rgb", vector(0, 1) }, { "intensity", numeric(0, 1000) }, { "range", numeric(0.0001, 100000) },
            { "rgbIntensity", nullable(numeric(0, 1000)) },
            { "legacyRgbRange", nullable(numeric(-100000, 100000)) }, { "flags", uint32() }, { "layer", index() } },
            name == "addLight" ? Names{ "position", "rgb", "intensity", "range" } : Names{ "light" });
        if ( name == "addLight" )
        {
            result.object["properties"].object.erase("light");
        }
        else allOf(result, atLeastOne({ "position", "rgb", "intensity", "range", "rgbIntensity", "legacyRgbRange", "flags", "layer" }));
        return result;
    }
    if ( name == "setThingPosition" )
        return object({ { "thing", index() }, { "position", coordinate() }, { "sector", index() } },
            { "thing", "position", "sector" });
    if ( name == "setThingOrientation" )
        return object({ { "thing", index() }, { "orientation", coordinate() } }, { "thing", "orientation" });
    if ( name == "setThingName" )
        return object({ { "thing", index() }, { "name", token() } }, { "thing", "name" });
    if ( name == "setThingTemplate" )
        return object({ { "thing", index() }, { "template", token() } }, { "thing", "template" });
    if ( name == "setThingValue" )
    {
        Json key = pattern("^[a-zA-Z0-9_]+$", 1, 127);
        key.set("not", pattern("^(?:" + foldedPattern("frame") + "|" + foldedPattern("numframes") + ")$"));
        return object({ { "thing", index() }, { "key", std::move(key) },
            { "value", token() } }, { "thing", "key", "value" });
    }
    if ( name == "clearThingArchitecture" ) return object({ { "thing", index() } }, { "thing" });
    if ( name == "addThing" )
        return object({ { "sector", index() }, { "template", token() }, { "name", token() },
            { "position", coordinate() }, { "propIntent", enumeration({ "jkForceThrow", "motsSetDressing" }) } },
            { "sector", "template", "name", "position" });
    if ( name == "addPrism" )
    {
        Json result = object({ { "center", coordinate() }, { "radius", numeric(0.0002, 100000) },
            { "wallDistance", numeric(0.0002, 100000) }, { "height", numeric(0.0002, 200000) },
            { "sides", numeric(3, 24, true) }, { "rotationDegrees", numeric(-36000, 36000) } }, { "center", "height", "sides" });
        Json toCorners = required({ "radius" });
        allOf(toCorners, absent({ "wallDistance" }));
        Json toWalls = required({ "wallDistance" });
        allOf(toWalls, absent({ "radius" }));
        allOf(result, choice("oneOf", { toCorners, toWalls }));
        return result;
    }
    if ( name == "addBox" )
    {
        Json result = object({ { "center", coordinate() },
            { "halfSize", choice("oneOf", { numeric(0.0001, 100000), vector(0.0001, 100000) }) },
            { "min", coordinate() }, { "max", coordinate() } });
        Json centered = required({ "center", "halfSize" });
        allOf(centered, absent({ "min", "max" }));
        Json corners = required({ "min", "max" });
        allOf(corners, absent({ "center", "halfSize" }));
        allOf(result, choice("oneOf", { centered, corners }));
        return result;
    }
    if ( name == "extrudeSurface" )
        return object({ { "sector", index() }, { "surface", index() }, { "distance", numeric(0.0001, 100000) } },
            { "sector", "surface", "distance" });
    if ( name == "adjoinSurfaces" || name == "alignSurfaceTexture" || name == "connectSurfaces" )
        return object({ { "sector", index() }, { "surface", index() }, { "otherSector", index() },
            { "otherSurface", index() } }, { "sector", "surface", "otherSector", "otherSurface" });
    if ( name == "cleaveSurface" || name == "cleaveSector" )
    {
        Json result = object({ { "sector", index() }, { "surface", index() },
            { "normal", nonzero(coordinate()) }, { "point", coordinate() } },
            name == "cleaveSurface" ? Names{ "sector", "surface", "normal", "point" } : Names{ "sector", "normal", "point" });
        if ( name == "cleaveSector" ) result.object["properties"].object.erase("surface");
        return result;
    }
    if ( name == "carveSurfaceRect" )
    {
        Json axis = type("string");
        Json values = Json::makeArray();
        for ( const char* a : { "x", "y", "z" } ) values.array.push_back(Json::makeString(a));
        axis.set("enum", std::move(values));
        return object({ { "sector", index() }, { "axis", axis }, { "at", numeric() },
            { "min", tuple(numeric(), 2) }, { "max", tuple(numeric(), 2) }, { "materialIndex", index() },
            { "uvSize", tuple(numeric(1e-3, 65536), 2) }, { "lightMode", numeric(0, 3, true) } },
            { "sector", "axis", "at", "min", "max" });
    }
    if ( name == "deleteThings" || name == "deleteLights" || name == "deleteCogs" || name == "placeSectorLights"
        || name == "removeRedundantVertices" || name == "setSectorProperties" || name == "makeUnderwater" )
    {
        const char* list = name == "deleteThings" ? "things" : name == "deleteLights" ? "lights"
            : name == "deleteCogs" ? "cogs" : "sectors";
        Json indices = array(index(), 1, 4096);
        indices.set("uniqueItems", Json::makeBool(true));
        Json light = choice("oneOf", { numeric(0, 1), tuple(numeric(0, 1), 3) });
        if ( name == "placeSectorLights" )
            return object({ { list, indices }, { "intensity", numeric(0.01, 1000) } }, { list, "intensity" });
        if ( name == "setSectorProperties" )
            return object({ { list, indices }, { "extraLight", light }, { "tint", light }, { "sound", type("string") },
                { "soundVolume", numeric(0, 1) } }, { list });
        if ( name == "makeUnderwater" )
            return object({ { list, indices }, { "tint", light }, { "sound", type("string") }, { "soundVolume", numeric(0, 1) },
                { "waterSurfaces", type("boolean") }, { "waterMaterialIndex", index() } }, { list });
        return object({ { list, indices } }, { list });
    }
    if ( name == "setSurfaceProperties" || name == "unadjoinSurfaces" )
    {
        Json surfaces = array(tuple(index(), 2), 1, 4096);
        if ( name == "unadjoinSurfaces" )
            return object({ { "surfaces", surfaces }, { "materialIndex", index() } }, { "surfaces" });
        return object({ { "surfaces", surfaces }, { "extraLight", choice("oneOf", { numeric(0, 1), tuple(numeric(0, 1), 3) }) },
            { "uvScale", tuple(numeric(0.001, 1000), 2) } }, { "surfaces" });
    }
    if ( name == "shadowCuts" )
    {
        Json surfaces = array(tuple(index(), 2), 1, 256);
        surfaces.set("uniqueItems", Json::makeBool(true));
        Json result = object({ { "mode", enumeration({ "shadowEdges", "sizeLimit", "selectedReceivers" }) },
            { "surfaces", std::move(surfaces) },
            { "lights", array(index(), 1, 4096) }, { "maxEdge", numeric(0.001, 1000) },
            { "minPiece", numeric(0, 10) }, { "maxNewSurfaces", numeric(0, 100000, true) },
            { "maxDepth", numeric(0, 64, true) },
            { "skipCogBoundSurfaces", type("boolean") },
            { "allowCogBindings", type("boolean") } });
        Json receiver = required({ "surfaces" });
        allOf(receiver, absent({ "lights", "minPiece", "maxDepth" }));
        Json rule = condition(hasProperty("mode", constant("selectedReceivers")), std::move(receiver));
        rule.set("else", absent({ "surfaces" }));
        allOf(result, std::move(rule));
        return result;
    }
    if ( name == "removeShadowCuts" )
    {
        return object({ { "sectors", array(index(), 1, 65536) } });
    }
    if ( name == "flipSurfaces" || name == "mergeSurfaces" || name == "subdivideSurfaces"
        || name == "planarizeSurfaces" || name == "repairSurfaces" )
    {
        Json surfaces = array(tuple(index(), 2), 1, 4096);
        if ( name == "repairSurfaces" )
            return object({ { "surfaces", surfaces }, { "solid", type("boolean") }, { "passable", type("boolean") } },
                { "surfaces" });
        return object({ { "surfaces", surfaces } }, { "surfaces" });
    }
    if ( name == "mirrorSectors" || name == "mirrorThings" || name == "mirrorLights"
        || name == "rotateThings" || name == "rotateLights" )
    {
        const char* list = name == "mirrorSectors" ? "sectors"
            : (name == "mirrorThings" || name == "rotateThings") ? "things" : "lights";
        Json indices = array(index(), 1, 4096);
        indices.set("uniqueItems", Json::makeBool(true));
        if ( name == "rotateThings" )
            return object({ { list, indices }, { "pivot", coordinate() }, { "angleDegrees", numeric(-36000, 36000) },
                { "axis", nonzero(coordinate()) }, { "orientation", type("boolean") } }, { list, "pivot", "angleDegrees" });
        if ( name == "rotateLights" )
            return object({ { list, indices }, { "pivot", coordinate() }, { "angleDegrees", numeric(-36000, 36000) },
                { "axis", nonzero(coordinate()) } }, { list, "pivot", "angleDegrees" });
        return object({ { list, indices }, { "normal", nonzero(coordinate()) }, { "point", coordinate() } },
            { list, "normal", "point" });
    }
    if ( name == "duplicateSector" )
        return object({ { "sector", index() }, { "offset", coordinate() } }, { "sector", "offset" });
    if ( name == "snapCorners" )
    {
        Json indices = array(index(), 1, 4096);
        indices.set("uniqueItems", Json::makeBool(true));
        return object({ { "sectors", indices }, { "tolerance", positive(0.01) }, { "toSectors", indices } },
            { "sectors" });
    }
    if ( name == "remapAxis" )
    {
        Json indices = array(index(), 1);
        indices.set("uniqueItems", Json::makeBool(true));
        return object({ { "sectors", indices }, { "axis", nonzero(coordinate()) },
            { "knots", array(tuple(numeric(-1000000, 1000000), 2), 2, 64) },
            { "keepTextureScale", type("boolean") } }, { "sectors", "knots" });
    }
    if ( name == "stitchConnected" )
        return object({ { "reference", tuple(index(), 2) }, { "surfaces", array(tuple(index(), 2), 1, 4096) },
            { "allowPartial", type("boolean") } }, { "reference", "surfaces" });
    if ( name == "fitAndAdjoin" || name == "stitchSurfaces" )
        return object({ { "sector", index() }, { "surface", index() }, { "otherSector", index() },
            { "otherSurface", index() } }, { "sector", "surface", "otherSector", "otherSurface" });
    if ( name == "mergeSectors" )
        return object({ { "sector", index() }, { "otherSector", index() } }, { "sector", "otherSector" });
    if ( name == "insetSurface" )
        return object({ { "sector", index() }, { "surface", index() }, { "factor", numeric(1e-6, 1 - 1e-6) },
            { "adjoinPair", type("boolean") } }, { "sector", "surface", "factor" });
    if ( name == "mirrorFloor" )
        return object({ { "sector", index() }, { "surface", index() }, { "reflectivity", numeric(0, 1) },
            { "openingMaterialIndex", index() }, { "allowOverlap", type("boolean") } }, { "sector", "surface" });
    if ( name == "deleteSectors" )
    {
        Json result = object({ { "sectors", array(index(), 1) }, { "materialIndex", index() } }, { "sectors" });
        result.object["properties"].object["sectors"].set("uniqueItems", Json::makeBool(true));
        return result;
    }
    if ( name == "translateSectors" )
        return object({ { "sectors", array(index(), 1) }, { "delta", coordinate() } }, { "sectors", "delta" });
    if ( name == "scaleSectors" )
    {
        const Json factor = positive(1000);
        Json result = object({ { "sectors", array(index(), 1) }, { "pivot", coordinate() },
            { "factor", factor }, { "factors", tuple(factor, 3) }, { "scaleTextures", type("boolean") } },
            { "sectors", "pivot" });
        allOf(result, exactlyOne("factor", "factors"));
        return result;
    }
    if ( name == "rotateSectors" )
        return object({ { "sectors", array(index(), 1) }, { "pivot", coordinate() },
            { "axis", nonzero(coordinate()) }, { "angleDegrees", numeric(-36000, 36000) } },
            { "sectors", "pivot", "axis", "angleDegrees" });
    if ( name == "translateThings" )
        return object({ { "things", array(index(), 1) }, { "delta", coordinate() },
            { "moveFrames", type("boolean") } }, { "things", "delta" });
    if ( name == "translateLights" )
        return object({ { "lights", array(index(), 1) }, { "delta", coordinate() } }, { "lights", "delta" });
    if ( name == "registerMaterial" || name == "registerColormap" )
        return object({ { "name", resourceName(name == "registerMaterial") } }, { "name" });
    if ( name == "renameMaterial" )
        return object({ { "materialIndex", index() }, { "name", resourceName(true) } }, { "materialIndex", "name" });
    if ( name == "renameColormap" )
        return object({ { "colormapIndex", index() }, { "name", resourceName(false) } }, { "colormapIndex", "name" });
    if ( name == "setSurfaceMaterial" )
        return object({ { "sector", index() }, { "surface", index() }, { "materialIndex", index() } },
            { "sector", "surface", "materialIndex" });
    if ( name == "setSectorColormap" )
        return object({ { "sector", index() }, { "colormapIndex", index() } }, { "sector", "colormapIndex" });
    if ( name == "setSurfaceRenderModes" )
        return object({ { "sector", index() }, { "surface", index() }, { "geometryMode", numeric(0, 4, true) },
            { "lightMode", numeric(0, 3, true) }, { "textureMode", numeric(0, 3, true) } },
            { "sector", "surface", "geometryMode", "lightMode", "textureMode" });
    if ( name == "setSurfaceUv" )
        return object({ { "sector", index() }, { "surface", index() },
            { "uvCoordinateSpace", enumeration({ "texturePixels", "normalized" }) },
            { "uv", array(tuple(numeric(-1000000, 1000000), 2), 3, 64) } }, { "sector", "surface", "uv" });
    if ( name == "makeMotsGeometryCopy" || name == "removeIndyPvs" )
        return object({}, {});
    if ( name == "setVertexLight" )
        return object({ { "sector", index() }, { "vertex", index() },
            { "channel", enumeration({ "mono", "red", "green", "blue" }) }, { "value", numeric(0, 1000) } },
            { "sector", "vertex", "channel", "value" });
    if ( name == "setVertexPosition" )
        return object({ { "sector", index() }, { "vertex", index() }, { "position", coordinate() } },
            { "sector", "vertex", "position" });
    if ( name == "fitSurfaceTexture" )
    {
        const auto dimension = numeric(1, 16384, true);
        Json result = object({ { "sector", index() }, { "surface", index() },
            { "width", dimension }, { "height", dimension }, { "uvCoordinateSpace", constant("normalized") } },
            { "sector", "surface" });
        Json pixels = required({ "width", "height" });
        allOf(pixels, absent({ "uvCoordinateSpace" }));
        Json repeats = required({ "uvCoordinateSpace" });
        allOf(repeats, absent({ "width", "height" }));
        allOf(result, choice("oneOf", { pixels, repeats }));
        return result;
    }
    if ( name == "bindThingArchitecture" )
        return object({ { "thing", index() }, { "lightingIndex", index() } }, { "thing", "lightingIndex" });
    if ( name == "rebindThingArchitecture" )
        return object({ { "thing", index() }, { "policy", constant("reset") } }, { "thing", "policy" });
    if ( name == "bakeThingArchitecture" )
        return object({ { "thing", index() }, { "profile", enumeration({ "source-points-v1", "source-points-world-occluded-v1" }) } },
            { "thing", "profile" });
    if ( name == "setGravity" ) return object({ { "value", numeric() } }, { "value" }, false);
    if ( name == "setLevelHeader" )
    {
        Json result = object({ { "gravity", numeric(-1000, 1000) }, { "ceilingSkyHeight", numeric(-1000000, 1000000) },
            { "ceilingSkyOffset", tuple(numeric(-1000000, 1000000), 2) },
            { "horizonDistance", numeric(0, 1000000) }, { "horizonPixelsPerRev", numeric(0, 1000000) },
            { "horizonSkyOffset", tuple(numeric(-1000000, 1000000), 2) },
            { "mipmapDistances", tuple(numeric(0, 1000000), 4) }, { "lodDistances", tuple(numeric(0, 1000000), 4) },
            { "perspectiveDistance", numeric(0, 1000000) }, { "gouraudDistance", numeric(0, 1000000) } });
        allOf(result, atLeastOne({ "gravity", "ceilingSkyHeight", "ceilingSkyOffset", "horizonDistance", "horizonPixelsPerRev",
            "horizonSkyOffset", "mipmapDistances", "lodDistances", "perspectiveDistance", "gouraudDistance" }));
        return result;
    }
    if ( name == "setExtraBuffers" )
    {
        const Json spare = numeric(0, 1000000, true);
        Json result = object({ { "sounds", spare }, { "materials", spare }, { "aiClasses", spare }, { "models", spare },
            { "sprites", spare }, { "keyframes", spare }, { "puppets", spare }, { "soundClasses", spare },
            { "cogScripts", spare }, { "cogs", spare }, { "templates", spare }, { "things", spare } });
        allOf(result, atLeastOne({ "sounds", "materials", "aiClasses", "models", "sprites", "keyframes", "puppets",
            "soundClasses", "cogScripts", "cogs", "templates", "things" }));
        return result;
    }
    if ( name == "importTemplates" )
        return object({ { "templates", array(token(), 1, 256) }, { "templateSource", boundFile(true) } }, { "templates" });
    if ( name == "defineTemplate" )
    {
        Json values = type("object");
        values.set("minProperties", Json::makeNumber(1));
        values.set("maxProperties", Json::makeNumber(64));
        const Json parameterToken = pattern(R"(^(?!.*["#=,\\])[!-~]+$)", 1, 31);
        values.set("propertyNames", parameterToken);
        values.set("additionalProperties", choice("anyOf", {
            pattern(R"(^(?!.*["#=,\\])[!-~]+$)", 1, 127), numeric() }));
        return object({ { "name", pattern(R"(^(?!;)(?!.*["#=,\\])[!-~]+$)", 1, 31) },
            { "parent", parameterToken }, { "values", std::move(values) } }, { "name", "parent", "values" });
    }
    if ( name == "setThingFrames" )
        return object({ { "thing", index() }, { "frames", frameList() } }, { "thing", "frames" }, false);
    if ( name == "buildThingPath" )
    {
        Json result = object({ { "thing", index() }, { "waypoints", frameList() },
            { "frames", Json::makeBool(true) } }, { "thing" }, false);
        allOf(result, atLeastOne({ "waypoints", "frames" }));
        allOf(result, condition(absent({ "waypoints" }), propertyRule({ { "frames", frameList() } })));
        return result;
    }
    if ( name == "setSectorAmbient" )
        return object({ { "sector", index() }, { "value", numeric(-kFloat, kFloat) } }, { "sector", "value" }, false);
    if ( name == "setSectorFlags" )
    {
        Json result = object({ { "sector", index() }, { "flags", numeric(kInt32Minimum, kUint32Maximum, true) },
            { "value", numeric(kInt32Minimum, kUint32Maximum, true) } }, { "sector" }, false);
        allOf(result, exactlyOne("flags", "value"));
        return result;
    }
    if ( name == "setLightRgb" )
    {
        Json result = object({ { "light", index() }, { "rgbIntensity", nullable(numeric()) },
            { "legacyRgbRange", nullable(numeric()) } }, { "light" }, false);
        allOf(result, atLeastOne({ "rgbIntensity", "legacyRgbRange" }));
        return result;
    }
    if ( name == "addCog" )
        return object({ { "script", authoredCogScriptName() }, { "scriptSha256", hash() }, { "expectedScriptSha256", hash() },
            { "cogSchemaSha256Hex", hash() }, { "defaults", type("boolean") }, { "bindings", array(cogBinding(), 0, 256) },
            { "resourceArchives", archives() } }, { "script", "bindings" }, false);
    if ( name == "rebindCogReference" )
    {
        Json result = object({ { "cog", index() }, { "parameter", index() }, { "symbol", text() },
            { "symbolName", text() }, { "kind", kinds(true) }, { "type", Json::makeBool(true) },
            { "targetIndex", numeric(-1, kInt32Maximum, true) }, { "sector", index() }, { "surface", index() },
            { "scriptSha256", hash() }, { "expectedScriptSha256", hash() }, { "cogSchemaSha256Hex", hash() },
            { "resourceArchives", archives() } }, { "cog", "parameter" }, false);
        allOf(result, atLeastOne({ "symbol", "symbolName" }));
        allOf(result, atLeastOne({ "kind", "type" }));
        allOf(result, condition(absent({ "kind" }), propertyRule({ { "type", kinds(true) } })));
        allOf(result, cogTarget());
        cogTargetRules(result, true);
        return result;
    }
    if ( name == "setCogValue" )
    {
        Json result = object({ { "cog", index() }, { "symbol", text(1) }, { "value", cogValue() },
            { "default", parseJson(R"({"type":"boolean","const":true})") }, { "scriptSha256", hash() },
            { "expectedScriptSha256", hash() }, { "resourceArchives", archives() } }, { "cog", "symbol" });
        allOf(result, exactlyOne("value", "default"));
        return result;
    }
    if ( name == "makeDoor" )
        return object({ { "thing", index() }, { "height", positive(100000) }, { "resourceArchives", archives() },
            { "scriptSha256", hash() }, { "expectedScriptSha256", hash() }, { "cogSchemaSha256Hex", hash() } },
            { "thing" }, false);
    if ( name == "doorAssistant" )
    {
        Json result = object({ { "pieces", array(index(), 1, 4) }, { "openOffset", vector(-200, 200) },
            { "opposingLeaves", type("boolean") },
            { "speed", positive(100) }, { "wait", numeric(0, 600) }, { "light", numeric(0, 2) },
            { "resourceArchives", archives() }, { "scriptSha256", hash() }, { "expectedScriptSha256", hash() } },
            { "pieces", "openOffset" }, false);
        allOf(result, condition(hasProperty("opposingLeaves", parseJson(R"({"const":true})")),
            propertyRule({ { "pieces", array(index(), 2, 2) } })));
        return result;
    }
    if ( name == "panelSwitch" )
        return object({ { "owner", index() }, { "mesh", index() }, { "face", index() },
            { "cog", index() }, { "symbol", type("string") }, { "u", numeric() }, { "v", numeric() },
            { "radius", numeric(0.005, 0.1) } }, { "owner", "mesh", "face", "cog", "symbol" });
    if ( name == "switchAssistant" )
        return object({ { "pieces", array(index(), 1, 4) }, { "openOffset", vector(-200, 200) },
            { "switches", array(surfacePair(), 1, 2) }, { "speed", positive(100) }, { "wait", numeric(0, 600) },
            { "light", numeric(0, 2) }, { "resourceArchives", archives() }, { "scriptSha256", hash() },
            { "expectedScriptSha256", hash() } }, { "pieces", "openOffset", "switches" }, false);
    if ( name == "elevatorAssistant" )
        return object({ { "elevator", index() }, { "travel", vector(-200, 200) }, { "button", surfacePair() },
            { "callAdjoins", array(surfacePair(), 0, 3) }, { "speed", positive(100) }, { "wait", numeric(0, 600) },
            { "startWait", numeric(0, 60) }, { "resourceArchives", archives() }, { "scriptSha256", hash() },
            { "expectedScriptSha256", hash() } }, { "elevator", "travel" }, false);
    if ( name == "objectivesAssistant" )
        return object({ { "goals", array(object({ { "trigger", enumeration({ "reach", "use", "kill" }) }, { "target", index() } },
                            { "trigger", "target" }), 1, 8) },
            { "goalBase", numeric(0, 99000, true) }, { "exit", surfacePair() }, { "endWhenDone", type("boolean") } },
            { "goals" }, false);
    if ( name == "pursuitAssistant" )
        return object({ { "enemy", index() }, { "route", array(index(), 0, 4) }, { "wakeSector", index() },
            { "wakeDistance", numeric(0.1, 100) }, { "moveSpeed", numeric(0.01, 20) }, { "ramDamage", numeric(0, 1000) },
            { "fireInterval", numeric(0.05, 60) }, { "survivalChance", numeric(0, 1) } }, { "enemy" }, false);
    if ( name == "cutsceneAssistant" )
        return object({ { "camera", index() }, { "trigger", index() }, { "speed", positive(100) }, { "hold", numeric(0, 600) },
            { "once", type("boolean") } }, { "camera" }, false);
    if ( name == "batchUvProject" )
        return object({ { "surfaces", surfaces(true) }, { "direction", enumeration({ "+x", "-x", "+y", "-y", "+z", "-z" }) },
            { "origin", coordinate() }, { "texelsPerUnit", positive(1000000) } },
            { "surfaces", "direction", "origin", "texelsPerUnit" }, false);
    if ( name == "batchUvCylindrical" )
        return object({ { "surfaces", surfaces(true) }, { "axisOrigin", coordinate() },
            { "axisDirection", nonzero(vector()) }, { "texelsPerUnit", positive(1000000) } },
            { "surfaces", "axisOrigin", "axisDirection", "texelsPerUnit" }, false);
    if ( name == "batchUvSpherical" )
        return object({ { "surfaces", surfaces(true) }, { "center", coordinate() },
            { "poleDirection", nonzero(vector()) }, { "texelsPerUnit", positive(1000000) } },
            { "surfaces", "center", "poleDirection", "texelsPerUnit" }, false);
    if ( name == "batchUvTransform" )
        return object({ { "surfaces", surfaces(true) }, { "pivot", tuple(numeric(), 2) },
            { "scale", tuple(nonzeroNumber(numeric()), 2) }, { "rotationDegrees", numeric() },
            { "offset", tuple(numeric(), 2) } }, { "surfaces", "pivot", "scale" }, false);
    if ( name == "placeThingArray" )
        return object({ { "layout", placementLayout() }, { "template", token() }, { "namePrefix", token(123) },
            { "orientation", coordinate() }, { "layer", index() }, { "sector", index() } },
            { "layout", "template", "namePrefix" }, false);
    if ( name == "placeLightArray" )
        return object({ { "layout", placementLayout() }, { "color", color() }, { "intensity", numeric(0, 1000) },
            { "rgbIntensity", nullable(numeric(0, 1000)) },
            { "range", numeric(0.0001, 100000) }, { "flags", numeric(0, kInt32Maximum, true) }, { "layer", index() } },
            { "layout" }, false);
    if ( name == "applyMaskedSurfaceRecipe" )
    {
        Json result = object({ { "surfaces", surfaces(false) }, { "surfaceFlags", flagMask() },
            { "faceFlags", flagMask() }, { "adjoinFlags", flagMask() },
            { "minSlopeDegrees", numeric(0, 90) }, { "maxSlopeDegrees", numeric(0, 90) },
            { "copyFrom", surfacePair(false) }, { "copyFields", array(enumeration({ "material", "geometry", "extraLight",
                "surfaceFlags", "faceFlags", "adjoinFlags", "uvScale" })) },
            { "setSurfaceFlags", uint32() }, { "clearSurfaceFlags", uint32() },
            { "setFaceFlags", uint32() }, { "clearFaceFlags", uint32() },
            { "setAdjoinFlags", uint32() }, { "clearAdjoinFlags", uint32() }, { "material", text() } }, { "surfaces" }, false);
        allOf(result, condition(hasProperty("copyFields", array(text(), 1)), required({ "copyFrom" })));
        return result;
    }
    if ( name == "bakeLighting" )
    {
        Json result = object({ { "transport", enumeration({ "legacy", "ray" }) },
            { "raySamples", numeric(1, 128, true) }, { "rayBounces", numeric(0, 4, true) },
            { "rayReflectivity", numeric(0, 1) }, { "cast3doDirectShadows", type("boolean") },
            { "resourceRoots", array(text()) }, { "gobs", array(text()) },
            { "intensity", positive() }, { "range", positive() },
            { "bounceStrength", numeric() }, { "bounceRange", numeric() },
            { "skyIntensity", numeric() }, { "skyRange", numeric() }, { "skyColor", Json::makeBool(true) },
            { "lightFloor", numeric(0, 1) }, { "lightCap", numeric(0, 1) },
            { "mirrorReflectivity", numeric(0, 1) },
            { "angleShading", type("boolean") }, { "waterAbsorption", type("boolean") } }, {}, false);
        auto rayRule = propertyRule({ { "skyColor", array(numeric(0, 1), 3, 4) },
            { "skyIntensity", numeric(0, 1000) } });
        allOf(rayRule, absent({ "intensity", "range", "skyRange", "bounceStrength", "bounceRange", "mirrorReflectivity" }));
        auto transportRule = condition(hasProperty("transport", enumeration({ "ray" })), std::move(rayRule));
        transportRule.set("else", absent({ "raySamples", "rayBounces", "rayReflectivity", "cast3doDirectShadows" }));
        allOf(result, std::move(transportRule));
        allOf(result, condition(hasProperty("skyIntensity", positive()), propertyRule({
            { "skyRange", positive() }, { "skyColor", color(false) } })));
        allOf(result, condition(hasProperty("bounceStrength", positive()), propertyRule({ { "bounceRange", positive() } })));
        return result;
    }
    if ( name == "buildHeightmapTerrain" )
        return object({ { "origin", coordinate() }, { "cellSize", numeric(0.001, 100) }, { "headroom", numeric(0.001, 100) },
            { "columns", numeric(1, 128, true) }, { "rows", numeric(1, 128, true) },
            { "heights", array(numeric(-1000, 1000), 1, 4096) } },
            { "origin", "cellSize", "headroom", "columns", "rows", "heights" }, false);
    if ( name == "buildSpiralStairs" )
    {
        Json angle = nonzeroNumber(numeric(-180, 180));
        angle.set("exclusiveMinimum", Json::makeNumber(-180));
        angle.set("exclusiveMaximum", Json::makeNumber(180));
        return object({ { "center", coordinate() }, { "innerRadius", numeric(0.001, 100) },
            { "outerRadius", numeric(0.001, 100) }, { "startAngleDegrees", numeric() },
            { "stepAngleDegrees", std::move(angle) }, { "rise", numeric(0.001, 100) },
            { "headroom", numeric(0.001, 100) }, { "steps", numeric(1, 256, true) } },
            { "center", "innerRadius", "outerRadius", "startAngleDegrees", "stepAngleDegrees", "rise", "headroom", "steps" }, false);
    }
    if ( name == "buildRamp" )
        return object({ { "origin", coordinate() }, { "direction", enumeration({ "+x", "-x", "+y", "-y" }) },
            { "width", numeric(0.001, 100) }, { "run", numeric(0.001, 100) }, { "rise", numeric(-100, 100) },
            { "headroom", numeric(0.001, 100) },
            { "walkability", enumeration({ "warn", "refuse", "off" }) } },
            { "origin", "direction", "width", "run", "rise", "headroom" });
    if ( name == "buildStairs" || name == "buildSwitchbackStairs" )
    {
        Json result = object({ { "origin", coordinate() }, { "direction", enumeration({ "+x", "-x", "+y", "-y" }) },
            { "width", numeric(0.001, 100) }, { "run", numeric(0.001, 100) }, { "rise", numeric(0.001, 100) },
            { "headroom", numeric(0.001, 100) } }, { "origin", "direction", "width", "run", "rise", "headroom" });
        Json properties = *result.find("properties");
        properties.set("walkability", object({ { "maxStepRise", positive(100) } }, { "maxStepRise" }));
        Json names = *result.find("required");
        if ( name == "buildStairs" )
        {
            properties.set("steps", numeric(1, 256, true));
            names.array.push_back(Json::makeString("steps"));
        }
        else
        {
            properties.set("landingRun", numeric(0.001, 100));
            properties.set("stepsPerFlight", numeric(1, 128, true));
            names.array.push_back(Json::makeString("landingRun"));
            names.array.push_back(Json::makeString("stepsPerFlight"));
        }
        result.set("properties", std::move(properties));
        result.set("required", std::move(names));
        return result;
    }
    if ( name == "buildSectorArray" )
        return object({ { "sectors", array(index(), 1) }, { "layout", placementLayout() } }, { "sectors", "layout" }, false);
    if ( name == "buildDome" )
        return object({ { "center", coordinate() }, { "radius", numeric(0.001, 100) }, { "headroom", numeric(0.001, 100) },
            { "segments", numeric(3, 64, true) }, { "rings", numeric(1, 64, true) } },
            { "center", "radius", "headroom", "segments", "rings" }, false);
    if ( name == "buildSweptCorridor" )
        return object({ { "center", coordinate() }, { "innerRadius", numeric(0.001, 100) },
            { "outerRadius", numeric(0.001, 100) }, { "startAngleDegrees", numeric() },
            { "sweepDegrees", nonzeroNumber(numeric()) }, { "segments", numeric(1, 256, true) },
            { "risePerSegment", numeric() }, { "headroom", numeric(0.001, 100) } },
            { "center", "innerRadius", "outerRadius", "startAngleDegrees", "sweepDegrees", "segments", "risePerSegment", "headroom" }, false);
    if ( name == "conformSeams" )
    {
        Json limits = object({ { "maxSectorPairs", numeric(0, 1000000000, true) },
            { "maxSurfacePairs", numeric(0, 32000000, true) }, { "maxEdgePairs", numeric(0, 256000000, true) } }, {});
        return object({ { "maxInsertions", numeric(1, 100000, true) }, { "allowApproximate", type("boolean") },
            { "allowRemaining", type("boolean") }, { "seamLimits", std::move(limits) } }, {});
    }
    if ( name == "insertPrefab" )
        return object({ { "prefabFile", text() }, { "target", vector() } }, { "prefabFile" }, false);
    if ( name == "ensureLogicalCogBindings" )
        return object({});
    if ( name == "setCogSplitPolicy" )
        return object({ { "cog", index() }, { "parameter", index() },
            { "policy", enumeration({ "auto", "fanOut", "routerProxy", "primaryOnly", "protect" }) } },
            { "cog", "parameter", "policy" });
    if ( name == "setSpotlight" )
        return object({ { "light", index() }, { "direction", nonzero(coordinate()) },
            { "innerConeDeg", numeric(0, 179) }, { "outerConeDeg", numeric(0.1, 180) },
            { "clear", type("boolean") } }, { "light" });
    if ( name == "setLightingAdjustment" )
        return object({ { "sector", index() }, { "surface", index() }, { "corner", index() },
            { "rgb", choice("oneOf", { numeric(-10, 10), tuple(numeric(-10, 10), 3) }) },
            { "override", type("boolean") } }, { "sector", "surface", "corner", "rgb" });
    if ( name == "clearLightingAdjustments" )
        return object({ { "sectors", array(index(), 1, 65536) } });
    if ( name == "relightSurfaces" || name == "relightLayers" )
    {
        const bool byLayers = name == "relightLayers";
        return object({
            { byLayers ? "layers" : "surfaces", byLayers ? array(index(), 1, 4096) : array(tuple(index(), 2), 1, 4096) },
            { "transport", enumeration({ "legacy", "ray" }) },
            { "raySamples", numeric(1, sed::level::kRayLightingMaxSamples, true) },
            { "rayBounces", numeric(0, sed::level::kRayLightingMaxBounces, true) },
            { "rayReflectivity", numeric(0, 1) },
            { "intensity", positive(1000) },
            { "range", positive(10000) },
            { "bounceStrength", numeric(0, 100) },
            { "bounceRange", positive(10000) },
            { "skyIntensity", numeric(0, 1000) },
            { "skyRange", positive(10000) },
            { "skyColor", tuple(numeric(0, 1), 3) },
            { "lightFloor", numeric(0, 1) },
            { "lightCap", numeric(0, 1) },
            { "angleShading", type("boolean") },
            { "waterAbsorption", type("boolean") } }, { byLayers ? "layers" : "surfaces" });
    }
    if ( name == "setEmissiveOverride" )
        return object({ { "material", text(1, 63) }, { "enabled", type("boolean") },
            { "rgb", tuple(numeric(0, 1), 3) }, { "intensity", numeric(0, 100) },
            { "range", numeric(0.001, 1000) }, { "remove", type("boolean") } }, { "material" });
    if ( name == "setExtendedRgbLightingForJk" )
        return object({ { "enabled", type("boolean") } }, { "enabled" });
    if ( name == "registerLinkedPrefab" )
        return object({ { "name", text(1, 64) }, { "sectors", array(index(), 1, 4096) },
            { "primarySector", index() } }, { "name", "sectors" });
    if ( name == "placeLinkedPrefab" )
        return object({ { "definitionId", text(1, 128) }, { "origin", coordinate() },
            { "rotation", coordinate() },
            { "materialOverrides", array(object({ { "from", text(1, 63) }, { "to", text(1, 63) } },
                { "from", "to" }), 0, 256) } }, { "definitionId", "origin" });
    if ( name == "detachLinkedPrefab" )
        return object({ { "instanceId", text(1, 128) } }, { "instanceId" });
    if ( name == "compileCsgBrushes" )
    {
        Json brush = object({ { "op", enumeration({ "add", "subtract" }) },
            { "min", coordinate() }, { "max", coordinate() },
            { "material", text(1, 63) },
            { "logicalSectorId", numeric(0, 9007199254740991.0, true) },
            { "logicalFaceId", numeric(0, 9007199254740991.0, true) } }, { "op", "min", "max" });
        return object({ { "brushes", array(std::move(brush), 1, 256) },
            { "autoAdjoin", type("boolean") } }, { "brushes" });
    }
    if ( name == "importConvexMeshSector" )
        return object({ { "modelFile", text(1) }, { "meshIndex", index() },
            { "material", text(1, 63) }, { "autoAdjoin", type("boolean") } }, { "modelFile" });
    if ( name == "upsertSelectionSet" )
        return object({ { "name", text(1, 64) }, { "sectors", array(index(), 0, 4096) },
            { "surfaces", array(tuple(index(), 2), 0, 4096) },
            { "things", array(index(), 0, 4096) }, { "lights", array(index(), 0, 4096) } }, { "name" });
    if ( name == "removeSelectionSet" )
        return object({ { "name", text(1, 64) } }, { "name" });
    if ( name == "setEditorFlags" )
        return object({ { "sectors", array(index(), 1, 4096) }, { "things", array(index(), 1, 4096) },
            { "pinned", type("boolean") }, { "ghost", type("boolean") },
            { "doNotExport", type("boolean") } });
    if ( name == "buildOptimizedTerrain" )
        return object({ { "origin", coordinate() }, { "cellSize", numeric(0.001, 100) },
            { "headroom", numeric(0.001, 100) }, { "columns", numeric(1, 128, true) },
            { "rows", numeric(1, 128, true) }, { "heights", array(numeric(-1000, 1000), 1, 16384) },
            { "heightTolerance", numeric(0, 10) } },
            { "origin", "cellSize", "headroom", "columns", "rows", "heights" });
    if ( name == "addOutdoorSector" )
    {
        Json result = object({ { "min", coordinate() }, { "max", coordinate() },
            { "margin", choice("oneOf", { numeric(0, 100000), tuple(numeric(0, 100000), 3) }) },
            { "sectors", array(index(), 1, 4096) }, { "sideMaterial", text(1, 63) }, { "topMaterial", text(1, 63) },
            { "groundMaterial", text(1, 63) }, { "sky", type("boolean") },
            { "ambient", choice("oneOf", { numeric(0, 1), tuple(numeric(0, 1), 3) }) } });
        Json corners = required({ "min", "max" });
        allOf(corners, absent({ "margin", "sectors" }));
        Json around = required({ "margin" });
        allOf(around, absent({ "min", "max" }));
        allOf(result, choice("oneOf", { corners, around }));
        return result;
    }
    if ( name == "openOutdoorWindows" )
    {
        Json result = object({ { "outdoorSector", index() }, { "surfaces", array(tuple(index(), 2), 1, 4096) },
            { "sectors", array(index(), 1, 4096) }, { "sides", type("boolean") }, { "top", type("boolean") },
            { "glassMaterial", text(1, 63) }, { "passShots", type("boolean") }, { "backSurface", index() } },
            { "outdoorSector" });
        Json faces = required({ "surfaces" });
        allOf(faces, absent({ "sectors", "sides", "top" }));
        Json rooms = required({ "sectors" });
        allOf(rooms, absent({ "surfaces" }));
        allOf(result, choice("oneOf", { faces, rooms }));
        return result;
    }
    if ( name == "buildRoad" )
    {
        const sed::level::RoadOptions standard{};
        const sed::level::RoadStyle plain{};
        const auto withDefault = [](Json rule, const double value)
        {
            rule.set("default", Json::makeNumber(value));
            return rule;
        };
        const auto size = [] { return numeric(0.05, 1000); };
        const auto place = [] { return vector(-100000, 100000); };
        const auto texture = [] { return choice("oneOf", { text(1, 63), object({ { "material", text(1, 63) },
            { "pixelsPerUnit", described(numeric(0, 100000), "Texture pixels on one unit of road. 0 uses the level's density.") },
            { "size", described(tuple(numeric(1, 100000), 2),
                "[width, height] of the texture in pixels, for fitFloor and to close a loop without a seam. Default [64, 64].") } },
            { "material" }) }); };
        Json sides = array(enumeration({ "left", "right", "top" }), 1, 3);
        sides.set("uniqueItems", Json::makeBool(true));
        Json style = object({ { "profile", described(enumeration({ "box", "canyon", "arch", "tube" }),
                "Cross-section: upright walls, walls leaning outward, walls under a vault, or walls bulging out beside the road.") },
            { "flare", withDefault(numeric(1, 4), plain.flare) }, { "floor", texture() }, { "walls", texture() },
            { "ceiling", texture() }, { "curb", texture() }, { "curbHeight", withDefault(numeric(0, 1000), plain.curbHeight) },
            { "fitFloor", described(type("boolean"), "Lay the floor texture once from edge to edge.") },
            { "open", described(std::move(sides), "Sides that are windows onto outdoorSector, above the curb.") },
            { "glass", described(text(1, 63), "Texture of a pane in the open sides. Without it they are clear.") } });
        Json knot = object({ { "at", place() }, { "width", size() }, { "height", size() },
            { "bankDegrees", described(numeric(-45, 45), "Positive lifts the right edge, which suits a left bend.") },
            { "style", index() },
            { "straight", described(type("boolean"), "The road runs straight to the next knot. Without it, every stretch is part of a bend.") } },
            { "at" });
        const auto along = [] { return numeric(-100000, 100000); };
        Json thing = object({ { "template", described(token(), "Must be defined in the level.") }, { "name", token() },
            { "distance", described(along(), "Along the middle of the road, from its beginning or from knot.") }, { "knot", index() },
            { "side", described(along(), "To the right of the middle; negative is left.") },
            { "above", described(along(), "Above the road surface; negative is under it.") },
            { "turn", described(along(), "Degrees counterclockwise from the direction of the road.") },
            { "count", numeric(1, kMaxRoadThings, true) }, { "every", described(along(), "Distance from one of a row to the next.") } },
            { "template" });
        return object({ { "knots", array(choice("oneOf", { place(), std::move(knot) }), 2, kMaxRoadKnots) },
            { "closed", type("boolean") }, { "width", withDefault(size(), standard.width) },
            { "height", withDefault(size(), standard.height) },
            { "styles", array(std::move(style), 1, kMaxRoadStyles) },
            { "maxTurnDegrees", withDefault(numeric(1, 60), standard.maxTurnDegrees) },
            { "maxSlopeChange", withDefault(numeric(0.01, 2), standard.maxSlopeChange) },
            { "minLength", withDefault(numeric(0.05, 1000), standard.minLength) },
            { "maxLength", withDefault(numeric(0.05, 1000), standard.maxLength) },
            { "outdoorSector", index() }, { "startAt", tuple(index(), 2) }, { "endAt", tuple(index(), 2) }, { "listStations", type("boolean") },
            { "things", array(std::move(thing), 1, kMaxRoadThings) } },
            { "knots" });
    }
    if ( name == "swoopAssistant" )
        return object({ { "bikes", described(array(index(), 1, sed::level::kMaxLevelSwoops), "Parked swp_classic Things.") } }, { "bikes" });
    if ( name == "raceAssistant" )
    {
        using namespace sed::level;
        const RaceAssistantRequest standard{};
        const auto withDefault = [](Json rule, const double value)
        {
            rule.set("default", Json::makeNumber(value));
            return rule;
        };
        Json courses = array(enumeration({ "main", "sprint", "free" }), 1, 3);
        courses.set("uniqueItems", Json::makeBool(true));
        return object({ { "line", described(index(), "Start and finish. This and every place below is a marker Thing.") },
            { "gates", described(array(index(), 1, kMaxRaceGates), "In lap order, without the line.") },
            { "sprintGates", described(array(index(), 1, kMaxRaceSprintGates), "Gates of a second, shorter course.") },
            { "plates", described(array(index(), 1, kMaxRacePlates), "Boost plates.") },
            { "grid", described(array(index(), 1, kMaxRaceGrid), "Starting places, best first.") },
            { "waters", described(array(index(), 1, kMaxRaceWaters), "Places near which nobody is set down again after a wreck.") },
            { "waterSize", withDefault(numeric(0.1, 100), standard.waterSize) },
            { "goPost", described(index(), "The Thing that riders use to start a race.") },
            { "coursePost", described(index(), "The Thing that switches between the main course, the sprint and free roam.") },
            { "barriers", array(object({ { "thing", described(index(), "Stands at its first path frame and is out of the way at its second.") },
                { "standsOn", std::move(courses) } }, { "thing", "standsOn" }), 1, kMaxRaceBarriers) },
            { "laps", withDefault(numeric(1, 99, true), standard.laps) }, { "sprintLaps", withDefault(numeric(1, 99, true), standard.sprintLaps) },
            { "reach", withDefault(numeric(0.1, 50), standard.reach) },
            { "names", described(numeric(0, 99999, true), "Number of the first gate's name in cogStrings.uni. Without it gates have numbers.") },
            { "lights", described(text(1, 31), "Texture of the starting lights with seven cels: dark, five of the countdown, go.") } },
            { "line" });
    }
    if ( name == "buildFlowingWater" )
        return object({ { "sectors", array(index(), 1, 256) }, { "thrustSpeed", numeric(0, 100) },
            { "surfaceScrollSpeed", numeric(0, 100) },
            { "tint", choice("oneOf", { numeric(0, 1), tuple(numeric(0, 1), 3) }) },
            { "waterMaterial", text(1, 63) }, { "floodgateDoorThing", index() } }, { "sectors" });
    if ( name == "cleaveSectorByThreeVertices" )
        return object({ { "sector", index() }, { "a", tuple(index(), 2) },
            { "b", tuple(index(), 2) }, { "c", tuple(index(), 2) } }, { "sector", "a", "b", "c" });
    if ( name == "extrudeSurfaceDirectional" )
        return object({ { "sector", index() }, { "surface", index() },
            { "offset", nonzero(coordinate()) }, { "capScale", numeric(0.01, 100) } },
            { "sector", "surface", "offset" });
    if ( name == "scatterThings" )
        return object({ { "surfaces", array(tuple(index(), 2), 1, 4096) },
            { "templates", array(text(1, 63), 1, 64) },
            { "seed", numeric(0, 9007199254740991.0, true) },
            { "count", numeric(1, 1024, true) }, { "minSpacing", numeric(0, 100) },
            { "maxSlopeDegrees", numeric(0, 90) }, { "wallClearance", numeric(0, 100) },
            { "heightOffset", numeric(-100, 100) }, { "randomYaw", type("boolean") },
            { "layer", index() } }, { "surfaces", "templates" });
    if ( name == "buildArchitecturalRelief" )
    {
        auto archSchema = object({ { "halfWidth", numeric(0.05, 100) }, { "bandWidth", numeric(0.01, 20) },
            { "springHeight", numeric(0.05, 100) }, { "chamfer", numeric(0, 50) }, { "depth", numeric(0.005, 5) },
            { "centerY", numeric(-100, 100) }, { "includeField", type("boolean") },
            { "includeImposts", type("boolean") }, { "includeKeystone", type("boolean") } }, {});
        auto portalSchema = object({ { "y0", numeric(-100, 100) }, { "y1", numeric(-100, 100) },
            { "height", numeric(0.1, 100) }, { "jambLeft", type("boolean") }, { "jambRight", type("boolean") },
            { "litMaterial", text(1, 63) } }, {});
        auto panelSchema = object({ { "y0", numeric(-100, 100) }, { "y1", numeric(-100, 100) },
            { "z0", numeric(0, 100) }, { "z1", numeric(0, 100) }, { "bandWidth", numeric(0.01, 10) },
            { "depth", numeric(0.005, 5) }, { "includeGrille", type("boolean") },
            { "grilleMaterial", text(1, 63) }, { "grilleFullbright", type("boolean") } }, {});
        return object({ { "sector", index() }, { "surface", index() }, { "mitreAngleDeg", numeric(0, 60) },
            { "stoneMaterial", text(1, 63) }, { "darkMaterial", text(1, 63) }, { "fieldMaterial", text(1, 63) },
            { "trimMaterial", text(1, 63) }, { "texelsPerUnit", numeric(1, 4096) },
            { "lightGain", numeric(0.05, 3) }, { "pilasters", type("boolean") },
            { "pilasterLeft", type("boolean") }, { "pilasterRight", type("boolean") },
            { "plinth", type("boolean") }, { "cornice", type("boolean") },
            { "arch", std::move(archSchema) }, { "portal", std::move(portalSchema) },
            { "panels", array(std::move(panelSchema), 0, 32) }, { "namePrefix", text(1, 63) },
            { "placeThing", type("boolean") } }, { "sector", "surface" });
    }
    if ( name == "carveWallFixture" )
        return object({ { "sector", index() }, { "surface", index() }, { "width", numeric(1e-4, 1000) },
            { "height", numeric(1e-4, 1000) }, { "offsetAlong", numeric(-1000, 1000) },
            { "centerZ", numeric(-1000, 1000) }, { "materialIndex", index() },
            { "uvSize", tuple(numeric(1e-3, 65536), 2) }, { "lightMode", numeric(0, 3, true) },
            { "fixtureExtraLight", choice("oneOf", { numeric(0, 2), tuple(numeric(0, 2), 3) }) },
            { "addPointLight", type("boolean") }, { "lightOffsetFromWall", numeric(0.005, 10) },
            { "lightIntensity", numeric(0, 100) }, { "lightRange", numeric(0.01, 100) },
            { "lightColor", choice("oneOf", { numeric(0, 1), tuple(numeric(0, 1), 3) }) } },
            { "sector", "surface", "width", "height" });
    if ( name == "repairCoopReadiness" )
        return object({ { "tagLethalPits", type("boolean") }, { "widenStart0Clearance", type("boolean") },
            { "minWalkableLedgeClearance", numeric(0.05, 4.0) },
            { "lethalFallDamageThreshold", numeric(1.0, 1000.0) } }, {}, false);
    throw std::logic_error("Missing schema for registered operation: " + std::string(name));
}
struct StoredOperation
{
    AgentOperationDescriptor descriptor;
    Json schema;
};
const std::vector<StoredOperation>& operations()
{
    static const std::vector<StoredOperation> entries = []
    {
        // First 57 strings and their order are copied verbatim from the pinned
        // published cmdSchema inventory; the six restored shapes are appended,
        // and operations added since follow them.
        constexpr std::string_view descriptors[]{
            "addLight{position,rgb,intensity,range,rgbIntensity?,legacyRgbRange?,flags?,layer?}",
            "setLight{light,position?,rgb?,intensity?,range?,rgbIntensity?,legacyRgbRange?,flags?,layer?}",
            "setThingPosition{thing,position,sector}",
            "setThingOrientation{thing,orientation}",
            "setThingName{thing,name}",
            "setThingTemplate{thing,template}",
            "setThingValue{thing,key,value}",
            "clearThingArchitecture{thing}",
            "addBox{center,halfSize|min,max}",
            "addPrism{center,radius|wallDistance,height,sides,rotationDegrees?}",
            "extrudeSurface{sector,surface,distance}",
            "cleaveSurface{sector,surface,normal,point}",
            "cleaveSector{sector,normal,point}",
            "translateSectors{sectors,delta}",
            "scaleSectors{sectors,pivot,factor|factors,scaleTextures?}",
            "rotateSectors{sectors,pivot,axis,angleDegrees}",
            "translateThings{things,delta,moveFrames?}",
            "translateLights{lights,delta}",
            "adjoinSurfaces{sector,surface,otherSector,otherSurface}",
            "registerMaterial{name}",
            "registerColormap{name}",
            "renameMaterial{materialIndex,name}",
            "renameColormap{colormapIndex,name}",
            "setSurfaceMaterial{sector,surface,materialIndex}",
            "setSectorColormap{sector,colormapIndex}",
            "setSurfaceRenderModes{sector,surface,geometryMode,lightMode,textureMode}",
            "setSurfaceUv{sector,surface,uv,uvCoordinateSpace?}",
            "setVertexLight{sector,vertex,channel,value}",
            "makeMotsGeometryCopy{}",
            "removeIndyPvs{}",
            "setGravity{value}",
            "setLevelHeader{gravity?,ceilingSkyHeight?,ceilingSkyOffset?,horizonDistance?,horizonPixelsPerRev?,horizonSkyOffset?,mipmapDistances?,lodDistances?,perspectiveDistance?,gouraudDistance?}",
            "setExtraBuffers{sounds?,materials?,aiClasses?,models?,sprites?,keyframes?,puppets?,soundClasses?,cogScripts?,cogs?,templates?,things?}",
            "importTemplates{templates,templateSource?}",
            "defineTemplate{name,parent,values{}}",
            "addThing{sector,template,name,position,propIntent?}",
            "setThingFrames{thing,frames}",
            "setSectorAmbient{sector,value}",
            "setSectorFlags{sector,flags|value}",
            "setLightRgb{light,rgbIntensity,legacyRgbRange}",
            "addCog{script,scriptSha256,defaults?,bindings[{symbol,kind,targetIndex|sector+surface|value|default}]}",
            "makeDoor{thing,height?}",
            "panelSwitch{owner,mesh,face,cog,symbol,u?,v?,radius?}",
            "doorAssistant{pieces,openOffset,opposingLeaves?,speed?,wait?,light?}",
            "elevatorAssistant{elevator,travel,button?,callAdjoins?,speed?,wait?,startWait?}",
            "switchAssistant{pieces,openOffset,switches,speed?,wait?,light?}",
            "objectivesAssistant{goals[{trigger,target}],goalBase?,exit?,endWhenDone?}",
            "cutsceneAssistant{camera,trigger?,speed?,hold?,once?}",
            "pursuitAssistant{enemy,route?,wakeSector?,wakeDistance?,moveSpeed?,ramDamage?,fireInterval?,survivalChance?}",
            "batchUvProject{surfaces,direction,origin,texelsPerUnit}",
            "batchUvCylindrical{surfaces,axisOrigin,axisDirection,texelsPerUnit}",
            "batchUvSpherical{surfaces,center,poleDirection,texelsPerUnit}",
            "batchUvTransform{surfaces,pivot,scale,rotationDegrees,offset}",
            "placeThingArray{layout,template,namePrefix}",
            "placeLightArray{layout,color?,intensity?,rgbIntensity?,range?,flags?,layer?}",
            "applyMaskedSurfaceRecipe{surfaces,surfaceFlags,faceFlags,adjoinFlags,minSlopeDegrees,maxSlopeDegrees,copyFrom,copyFields,setSurfaceFlags,clearSurfaceFlags,setFaceFlags,clearFaceFlags,setAdjoinFlags,clearAdjoinFlags,material}",
            "bakeLighting{transport?,raySamples?,rayBounces?,rayReflectivity?,cast3doDirectShadows?,resourceRoots,gobs,intensity,range,bounceStrength,bounceRange,skyIntensity,skyRange,skyColor,lightFloor?,lightCap?,mirrorReflectivity?,angleShading?,waterAbsorption?}",
            "buildHeightmapTerrain{origin,cellSize,headroom,columns,rows,heights}",
            "buildSpiralStairs{center,innerRadius,outerRadius,startAngleDegrees,stepAngleDegrees,rise,headroom,steps}",
            "buildStairs{origin,direction,width,run,rise,headroom,steps,walkability?}",
            "buildSwitchbackStairs{origin,direction,width,run,rise,headroom,landingRun,stepsPerFlight,walkability?}",
            "buildRamp{origin,direction,width,run,rise,headroom}",
            "buildSectorArray{sectors,layout}",
            "buildDome{center,radius,headroom,segments,rings}",
            "buildSweptCorridor{center,innerRadius,outerRadius,startAngleDegrees,sweepDegrees,segments,risePerSegment,headroom}",
            "buildThingPath{thing,waypoints}",
            "insertPrefab{prefabFile,target}",
            "rebindCogReference{cog,parameter,symbol,kind,targetIndex|sector+surface,scriptSha256}",
            "setCogValue{cog,symbol,value|default,scriptSha256?}",
            "setVertexPosition{sector,vertex,position}",
            "fitSurfaceTexture{sector,surface,width+height|uvCoordinateSpace}",
            "alignSurfaceTexture{sector,surface,otherSector,otherSurface}",
            "bindThingArchitecture{thing,lightingIndex}",
            "rebindThingArchitecture{thing,policy}",
            "bakeThingArchitecture{thing,profile}",
            "conformSeams{maxInsertions?,allowApproximate?,allowRemaining?,seamLimits?}",
            "connectSurfaces{sector,surface,otherSector,otherSurface}",
            "deleteSectors{sectors,materialIndex?}",
            "carveSurfaceRect{sector,axis,at,min,max,materialIndex?,uvSize?,lightMode?}",
            "mirrorFloor{sector,surface,reflectivity?,openingMaterialIndex?,allowOverlap?}",
            "deleteThings{things}",
            "deleteLights{lights}",
            "deleteCogs{cogs}",
            "setSectorProperties{sectors,extraLight?,tint?,sound?,soundVolume?}",
            "setSurfaceProperties{surfaces,extraLight?,uvScale?}",
            "unadjoinSurfaces{surfaces,materialIndex?}",
            "makeUnderwater{sectors,tint?,sound?,soundVolume?,waterSurfaces?,waterMaterialIndex?}",
            "placeSectorLights{sectors,intensity}",
            "removeRedundantVertices{sectors}",
            "snapCorners{sectors,tolerance?,toSectors?}",
            "remapAxis{sectors,knots,axis?,keepTextureScale?}",
            "flipSurfaces{surfaces}",
            "mirrorSectors{sectors,normal,point}",
            "duplicateSector{sector,offset}",
            "fitAndAdjoin{sector,surface,otherSector,otherSurface}",
            "stitchSurfaces{sector,surface,otherSector,otherSurface}",
            "stitchConnected{reference,surfaces,allowPartial?}",
            "mergeSurfaces{surfaces}",
            "mergeSectors{sector,otherSector}",
            "subdivideSurfaces{surfaces}",
            "insetSurface{sector,surface,factor,adjoinPair?}",
            "planarizeSurfaces{surfaces}",
            "repairSurfaces{surfaces,solid?,passable?}",
            "rotateThings{things,pivot,angleDegrees,axis?,orientation?}",
            "rotateLights{lights,pivot,angleDegrees,axis?}",
            "mirrorThings{things,normal,point}",
            "mirrorLights{lights,normal,point}",
            "shadowCuts{mode?,lights?,surfaces?,maxEdge?,minPiece?,maxNewSurfaces?,maxDepth?,skipCogBoundSurfaces?,allowCogBindings?}",
            "removeShadowCuts{sectors?}",
            "ensureLogicalCogBindings{}",
            "setCogSplitPolicy{cog,parameter,policy}",
            "setSpotlight{light,direction?,innerConeDeg?,outerConeDeg?,clear?}",
            "setLightingAdjustment{sector,surface,corner,rgb,override?}",
            "clearLightingAdjustments{sectors?}",
            "relightSurfaces{surfaces,angleShading?,waterAbsorption?}",
            "relightLayers{layers,angleShading?,waterAbsorption?}",
            "setEmissiveOverride{material,enabled?,rgb?,intensity?,range?,remove?}",
            "setExtendedRgbLightingForJk{enabled}",
            "registerLinkedPrefab{name,sectors,primarySector?}",
            "placeLinkedPrefab{definitionId,origin,rotation?,materialOverrides?}",
            "detachLinkedPrefab{instanceId}",
            "compileCsgBrushes{brushes,autoAdjoin?}",
            "importConvexMeshSector{modelFile,meshIndex?,material?,autoAdjoin?}",
            "upsertSelectionSet{name,sectors?,surfaces?,things?,lights?}",
            "removeSelectionSet{name}",
            "setEditorFlags{sectors?,things?,pinned?,ghost?,doNotExport?}",
            "buildOptimizedTerrain{origin,cellSize,headroom,columns,rows,heights,heightTolerance?}",
            "buildFlowingWater{sectors,thrustSpeed?,surfaceScrollSpeed?,tint?,waterMaterial?,floodgateDoorThing?}",
            "cleaveSectorByThreeVertices{sector,a,b,c}",
            "extrudeSurfaceDirectional{sector,surface,offset,capScale?}",
            "scatterThings{surfaces,templates,seed?,count?,minSpacing?,maxSlopeDegrees?,wallClearance?,heightOffset?,randomYaw?,layer?}",
            "buildArchitecturalRelief{sector,surface,mitreAngleDeg?,stoneMaterial?,darkMaterial?,fieldMaterial?,trimMaterial?,texelsPerUnit?,lightGain?,pilasters?,pilasterLeft?,pilasterRight?,plinth?,cornice?,arch?,portal?,panels?,namePrefix?,placeThing?}",
            "carveWallFixture{sector,surface,width,height,offsetAlong?,centerZ?,materialIndex?,uvSize?,lightMode?,fixtureExtraLight?,addPointLight?,lightOffsetFromWall?,lightIntensity?,lightRange?,lightColor?}",
            "addOutdoorSector{min+max|margin,sectors?,sideMaterial?,topMaterial?,groundMaterial?,sky?,ambient?}",
            "openOutdoorWindows{outdoorSector,surfaces|sectors,sides?,top?,glassMaterial?,passShots?,backSurface?}",
            "buildRoad{knots,closed?,width?,height?,styles?,maxTurnDegrees?,maxSlopeChange?,minLength?,maxLength?,outdoorSector?,startAt?,endAt?,things?,listStations?}",
            "swoopAssistant{bikes}",
            "raceAssistant{line,gates?,sprintGates?,plates?,grid?,waters?,waterSize?,goPost?,coursePost?,barriers?,laps?,sprintLaps?,reach?,names?,lights?}",
            "repairCoopReadiness{tagLethalPits?,widenStart0Clearance?,minWalkableLedgeClearance?,lethalFallDamageThreshold?}",
        };
        std::vector<StoredOperation> result;
        result.reserve(std::size(descriptors));
        for ( const auto descriptor : descriptors )
        {
            const auto name = descriptor.substr(0, descriptor.find('{'));
            result.push_back({ { name, descriptor }, operation(std::string(name), operationShape(name)) });
        }
        return result;
    }();
    return entries;
}
} // namespace

const std::vector<AgentCommandDescriptor>& agentCommandDescriptors()
{
    static const std::vector<AgentCommandDescriptor> commands{
        { "help", "red-agent help", "List principal CLI invocation forms and exit codes." },
        { "schema", "red-agent schema [commands|patch|campaign-check|dependencies|cog-links|map-requirements|package-plan|package-apply|jo-ja-inspect|jo-ja-plan|jo-ja-apply|mat-create|cmp-create|model-native|model-native-inspect|model-import|archive-create|snapshot|overview|fog-author|jkgm-pbr|<operation>]", "Discover command names or standalone request/operation JSON Schemas without a level; no topic retains the legacy inventory." },
        { "inspect", "red-agent inspect <level> [--mots-pickups]", "Read identity and counts, or inspect candidate MotS Force pickup mappings." },
        { "query", "red-agent query <level> <query.json|-> [--runtime-profile retail|openjedaii|openjkdf2-mots-fixes|jkweb]", "Read bounded record pages, JK/MotS thingCensus groups, thingModelSector extents, renderBudget frame and map capacity (retail by default, optional openjedaii or jkweb), thingLights places in the engine's 32-light frame list, structural portalRoutes or declared progressionRoutes from one saved revision." },
        { "select", "red-agent select <level> <select.json|->", "Resolve a spatial target or revision-bound selection token." },
        { "validate", "red-agent validate <level> [validate.json|-] [--strict]", "Inspect level structure and seams without changing the document. Supply resourceArchives to check COG bindings and compile placed JK/MotS scripts." },
        { "map-requirements", "red-agent map-requirements <level> <checks.json|->", "Check named authored-record counts against saved Workbench predicates." },
        { "workbench-query", "red-agent workbench-query <level> <query.json|->", "Run exact typed filters over the supported workbench collections." },
        { "mots-jk-light", "red-agent mots-jk-light <level.jkl> <mono|luma|peak> [expected-output-sha256 new-output.jkl]", "Reduce a MotS world's four-channel surface light to one Jedi Knight scalar per corner, keeping every other byte; plan, then create-only publish." },
        { "model-arch-bake", "red-agent model-arch-bake <level.jkl> <thing-row> <input.3do> <mono|luma|peak> [expected-output-sha256 new-output.3do]", "Store a MotS Thing's ARCHLIGHTING record as its model's scalar vertex light for engines without ARCH support; plan, then create-only publish." },
        { "mots-bake-delta", "red-agent mots-bake-delta <day.jkl> <night.jkl> [change-offset [storage-offset]]", "Compare two matching version-one MotS world-corner bakes and infer serialized RGB storage; read only." },
        { "arch-validate", "red-agent arch-validate <level> <request.json|->", "Inspect MotS ARCH binding and resource compatibility." },
        { "plan", "red-agent plan <level> <patch.json|->", "Prepare a patch and return the proposed output hash; publish nothing." },
        { "apply", "red-agent apply <level> <patch.json|-> <new-output> [expected-output-sha256]", "Recompute a patch, check an optional reviewed output hash and publish a new level." },
        { "new", "red-agent new <new-output.jkl|new-output.ndy|new-output.sed> [mots|jk|droidworks|ijim|new.json|-]", "Create an asset-free closed-room scaffold with placeholder resources." },
        { "convert", "red-agent convert <input> <new-output> [expected-output-sha256] [--strip-do-not-export]", "Convert a supported document container through preservation admission; project identity is retained and --strip-do-not-export omits EF_DoNotExport guide entities on JKL export." },
        { "archive", "red-agent archive <archive.gob|archive.goo>", "List archive entry identities and hashes." },
        { "extract", "red-agent extract <archive> <exact-entry-name> <new-output>", "Extract one exact archive entry into a fresh output." },
        { "launch-plan", "red-agent launch-plan <launch-request.json|->", "Prepare an engine launch plan without exporting a level or starting a process." },
        { "item-placement-check", "red-agent item-placement-check <level> <request.json|->",
          "Inspect exact static pickup model vertices against nearby horizontal sector floors without writing or checking gameplay." },
        { "snapshot", "red-agent snapshot <level> <snapshot.json|-> <new-output.png>", "Render world surfaces with software-v1; optional thingMode=static adds bounded LOD0/rest-pose models and classic cel0 sprites, not runtime lighting or animation." },
        { "cog-links", "red-agent cog-links <level.jkl|level.ndy> <request.json|->", "Audit all placed COG instances and their authored bindings against ordered hash-bound archives." },
        { "bindings", "red-agent bindings <level> <bindings.json|->", "Inspect typed placed-COG references using captured script resources." },
        { "addCog", "red-agent addCog <level> <addCog.json|-> [new-output [expected-output-sha256]]", "Plan or apply one typed COG append under the normal preservation/publication boundary." },
        { "rebindCogReference", "red-agent rebindCogReference <level> <rebind.json|-> [new-output [expected-output-sha256]]", "Plan or apply one typed placed-COG reference change." },
        { "overview", "red-agent overview <level> <overview.json|->", "Compute deterministic world-surface framing and optionally publish a snapshot using request.output; thingMode=static adds bounded static Thing geometry." },
        { "projectile-audit", "red-agent projectile-audit <level.jkl> <jk|mots>", "Read-only stock projectile binding checks on a serialized JKL; no runtime firing verification." },
        { "dependencies", "red-agent dependencies <level.jkl> <request.json|->", "Inspect captured lexical dependencies, exact archive provenance and bounded graph completeness without publication." },
        { "package-plan", "red-agent package-plan <level.jkl> <package.json|->", "Plan explicit resolved package entries, hashes and unresolved dependency scopes." },
        { "package-apply", "red-agent package-apply <level.jkl> <package.json|-> <new-output.gob|.goo> <expected-output-sha256> <expected-manifest-sha256>", "Publish a fresh archive only after both reviewed hashes match the recomputed package." },
        { "native-inspect", "red-agent native-inspect <input> <jk|mots|ijim|droidworks> <jkl|native-sed> <worker-config.json>", "Use the declared bounded inspection worker; this is not a live GUI editing bridge." },
        { "prefab-capture", "red-agent prefab-capture <level> <request.json|-> <new-output.prefab>", "Capture selected sectors as an internally hash-checked prefab." },
        { "export-dxf", "red-agent export-dxf <level> <new-output.dxf>", "Write world geometry to a fresh DXF output." },
        { "export-sectors-model", "red-agent export-sectors-model <level> <request.json|-> <new-output.3do|.obj>", "Export selected sectors (or all sectors) as a deterministic 3DO or Wavefront OBJ model without Qt." },
        { "model-clip-sectors", "red-agent model-clip-sectors <level> <input.3do> <request.json|-> <output-dir> [new-level-output]", "Clip a world-space 3DO against convex sector boundary planes, auto-split meshes within retail limits, optionally sort walkable faces first, and place per-sector Things." },
        { "dxf-inspect", "red-agent dxf-inspect <file.dxf>", "Inspect supported DXF faces and bounds." },
        { "dxf-import", "red-agent dxf-import <input.dxf> <height> <new-output.jkl>", "Extrude supported horizontal DXF footprints into a new JK level." },
        { "cog-check", "red-agent cog-check <file.cog> <jk|mots|ijim|droidworks> [--strict]", "Run bounded COG preflight for the declared game; this is not a compiler or runtime." },
        { "cog-compile", "red-agent cog-compile <file.cog> <jk|mots|ijim|droidworks> [--strict] [--listing]", "Review a COG using the selected registry. JK and MotS include retail loader and signature checks. Indy and DroidWorks use the shared grammar and measured message IDs. Nothing is run." },
        { "assistant-check", "red-agent assistant-check <request.json|->", "Run a placed assistant COG (door, elevator, switch, objectives or cutscene) in the COG runtime with its kind's scenario: press the door, call the lift, try the locked door and then its switch, complete each goal and take the exit, play the cutscene. Reports each expectation and the timeline; strict exits 5 when one fails." },
        { "assistant-script", "red-agent assistant-script <red_goals.cog|red_cutscene.cog> <new-output.cog>", "Write one of the scripts RED's objectives and cutscene assistants place, for the level's project or GOB." },
        { "cog-templates", "red-agent cog-templates [set|-] [library-folder]", "List RED's COG template library (vehicles and enemies: the player swoop, enemy swoop pursuit, bowcaster Tusken on a Kell, rideable Kell), or one set: its scripts and roles, the placed-COG bindings in order, its template rows, and the models, keys and sounds the user supplies." },
        { "cog-template-write", "red-agent cog-template-write <set> <project-folder> [library-folder]", "Copy a template set into a project: scripts into cog/, template rows and notes into templates/. Never overwrites a different file; with any conflict nothing is written." },
        { "cog-run", "red-agent cog-run <request.json|->", "Run compiled COGs on a simulated clock against a stand-in world built from a level: activate, enter, cross, damage and message events in, a timed log of messages, verbs, prints and arrivals out, with the things that moved. Over a hundred common verbs are simulated; the rest are logged as not simulated. Nothing is written." },
        { "mat-inspect", "red-agent mat-inspect <file.mat>", "Inspect MAT format, cels and mipmap metadata, with a notice for a mip chain the retail engine cannot hold." },
        { "mat-export-png", "red-agent mat-export-png <file.mat> <new-output.png> [cel] [palette.cmp]", "Decode one MAT cel to PNG using an optional palette." },
        { "mat-create", "red-agent mat-create <request.json|-> <new-output.mat>", "Create a MAT up to 2048x2048 from 1 to 16 captured PNG/JPEG cels: indexed8 with optional color key and CMP, opaque rgb565, or 1-bit alpha-cutout argb1555." },
        { "fog-author", "red-agent fog-author <request.json|-> [new-output.json]", "Validate, level-aware scaffold, and evaluate OpenJedaii per-level depth fog (misc/fog.json, schemaVersion 1)." },
        { "jkgm-pbr", "red-agent jkgm-pbr <request.json|-> [output-dir]", "Validate JKGM PBR metadata.json + OpenGL +Y normal maps, compute exact jkgm.cpp replaces_signatures MD5s, audit levels for Modern Graphics Phases 1-3, and scaffold 8-bit MAT+CMP PBR PNG packs." },
        { "cmp-create", "red-agent cmp-create <request.json|-> <new-output.cmp>", "Create a tinted colormap from a captured master CMP and an RGB tint, for a sector's colormap in both renderers." },
        { "campaign-check", "red-agent campaign-check <request.json|->", "Check declared campaign handoffs and compare source receipts with a previous audit." },
        { "cmp-master-create", "red-agent cmp-master-create <request.json|-> <new-output.cmp>", "Create a level master colormap with new colours in the per-level palette slots, light and transparency tables made by the stock rules, every other entry kept." },
        { "archive-create", "red-agent archive-create <request.json|-> <new-output.gob|.goo>", "Pack captured loose resource entries and read supported asset types back before publication." },
        { "model-import", "red-agent model-import <request.json|-> <new-output.3do>", "Import supported OBJ/GLB geometry to 3DO 2.1 with explicit material mapping and preserved normals by default." },
        { "jo-ja-inspect", "red-agent jo-ja-inspect <source.bsp> [--brush index [side-offset] | --visibility cluster [surface-offset] | --lightmap surface [patch-subdivisions]] | <archive> --target <jkl-entry> <sector> <thing|@template> [surface-offset [face-offset]]", "Inspect a Raven BSP, source lightmap fidelity, visibility or collision, or captured target geometry." },
        { "jo-ja-plan", "red-agent jo-ja-plan <request.json|->", "Prepare a hash-bound JK or MotS scene scaffold without publishing an archive." },
        { "jo-ja-apply", "red-agent jo-ja-apply <request.json|-> <new.gob|new.goo> <expected-output-sha256> <expected-manifest-sha256>", "Revalidate captured inputs and the reviewed archive and manifest hashes, then publish one new archive." },
        { "model-native-inspect", "red-agent model-native-inspect <input.3do> [query.json|-]", "Page raw all-LOD source meshes, positions and texture vertices." },
        { "model-collision-compare", "red-agent model-collision-compare <source.3do> <candidate.3do>", "Compare raw first-geoset oriented faces, stored normals and duplicate counts without modifying either model or certifying runtime collision." },
        { "model-native-plan", "red-agent model-native-plan <input.3do> <request.json|->", "Review existing UV row edits or whole-mesh scale and translation." },
        { "model-native-apply", "red-agent model-native-apply <input.3do> <request.json|-> <expected-request-sha256> <expected-output-sha256> <new-output.3do>", "Publish a fresh native model bound to both reviewed hashes." },
        { "model-lighting-inspect", "red-agent model-lighting-inspect <input.3do>", "Inspect all-LOD stored lighting, normals and render modes." },
        { "model-lighting-plan", "red-agent model-lighting-plan <input.3do> <request.json|->", "Plan a source-preserving all-LOD bind-pose model-lighting variant." },
        { "model-lighting-apply", "red-agent model-lighting-apply <input.3do> <request.json|-> <expected-output-sha256> <new-output.3do>", "Publish the source- and reviewed-output-hash-bound model-lighting variant." },
        { "terrain-3do", "red-agent terrain-3do <request.json|-> <new-output.3do>", "Build a standalone heightmap terrain model from typed cells." },
        { "statistics", "red-agent statistics <level>", "Read level statistics and per-project limits." },
        { "key-inspect", "red-agent key-inspect <file.key> [file.3do]", "Inspect KEY timeline data and optionally compare model hierarchy compatibility; with a model, modelIssues lists joints the model lacks, renamed parts, entries past the end and stale deltas." },
        { "key-plan", "red-agent key-plan <input.key> <request.json|->", "Plan supported standalone KEY timeline edits without publication: insertEntry, eraseEntry and computeDeltas (every entry's deltas from the next one, angles the short way)." },
        { "model-lint", "red-agent model-lint [--check-materials] [--parsec] <model.3do> [...] [material.mat ...]", "Read-only batch audit of selected native models (including optional deep Parsec geometry/UV/normal/hierarchy checks) and loose material dependencies." },
        { "model-hierarchy", "red-agent model-hierarchy <model.3do>", "List a 3DO's hierarchy as a tree (name, parent, mesh, position, rotation, pivot) and what the engine would trip over: parents, cycles, meshes, the root and names." },
        { "model-hierarchy-edit", "red-agent model-hierarchy-edit <model.3do> <request.json|-> <new-output.3do>", "Rename, reparent, move, add and remove 3DO hierarchy nodes ({inputSha256, operations}); writes a fresh 3DO with the geometry unchanged, or refuses." },
        { "key-from-model", "red-agent key-from-model <model.3do> <new-output.key> [frames] [fps]", "Start a KEY for a model: one track per hierarchy node, named after it, at its rest pose." },
        { "key-apply", "red-agent key-apply <input.key> <request.json|-> <expected-output-sha256> <new-output.key>", "Publish a fresh KEY after recomputing and matching the reviewed hash." },
        { "level-metrics", "red-agent level-metrics <level>", "Compute read-only structural level health metrics (lighting contrast, shadow coverage, verticality, sector graph loops, asset variety, and spawn/pickup density)." },
        { "craft-audit", "red-agent craft-audit <level> [request.json|-]", "Run the quantitative Anti-1997 Craft Critic combining Massassi 3,680-level benchmarks with Lumen Cistern traps (lighting contrast, interpolation loss, ambient floor, 3DO seams, double-tint, texel density, T-junctions, 24-corner proximity, sky mips, ramp/stair physics, MP TYPE 2 & spare slots)." },
        { "player-view-audit", "red-agent player-view-audit <level> [request.json|-]", "Walk a JK or MotS level from its player starts and report what a player meets there: models they can see through or get inside, walls that do not stop them, pickups sharing a spot, stored model light lost with distance and, for MotS, light the original game shows differently." },
        { "ride-audit", "red-agent ride-audit <level> [request.json|-]", "Check whether a JK or MotS level can be ridden with RED's swoop: openings the swoop takes for walls, faces that let players fall out, ground without its flags, starts and parked bikes. With route {points|things|sectors, closed?} it also rides the lap in short steps and reports ledges, low ceilings, narrow places and missing ways. resourceRoots, gobs or templateSource supply the game's own thing templates. Findings carry a code, a weight, a count and places; notChecked says what was left out. Read only; not a runtime test." },
        { "fog-check", "red-agent fog-check <level> <fog.json> [request.json|-]", "Read a fog.json the way the OpenJedaii engine reads it and check it against a JK or MotS level: what the engine drops without a message, sector entries past the level's last sector, the fog each sector gets, portals where fog changes, and the fog at chosen places. Read only." },
        { "fog-profile", "red-agent fog-profile <level> <request.json|-> [expected-output-sha256 new-output.json]", "Build a level's fog for the OpenJedaii engine from typed fields, sector lists or editor layers, into a new fog.json or merged into an existing one; plan, then create-only with the reviewed hash. Refuses any value the engine would clamp, drop or read differently." },
        { "coop-audit", "red-agent coop-audit <level> [request.json|-]", "Audit a JK or MotS level against OpenJKDF2 Online SP Co-op rules (episode TYPE 1, NOEASY/NOMED/NOHARD hygiene, sithThing_AddSharedStarts 32p ring, jkCoop_FindSafeRespawnSpot 0.22u ring + 0.20u floor ray, boss HP scaling, quest/goal bins & MotS 120..140 collision, stranding softlocks, and friendly -1 kill hazards)." },
        { "mp-flow-audit", "red-agent mp-flow-audit <level> [request.json|-]", "Audit a JK or MotS multiplayer map for 16-32 player JKWeb lobbies: distinct walkplayer starts & separation, exact N x N spawn-to-spawn raycast LOS matrix, portal-hop connectivity, pickup reachability & spatial parity, CTF route symmetry, and episode.jk HOST_TYPES + cogstrings.uni." },
        { "openjkdf2-verify-plan", "red-agent openjkdf2-verify-plan <level> [request.json|-]", "Build deterministic sed-engine-capture-v1 shot manifests and paired OpenJKDF2 MCP 1.3.0 verification plans across --gfx-preset classic|modern|ultra|pathtrace, with optional C++ receipt grading." },
        { "lower-split-cogs", "red-agent lower-split-cogs <level> <request.json|-> [new-output.jkl]", "Lower split logical COG bindings into retail-valid JK/MotS placed COGs and generated .cog scripts; optionally publish a fresh lowered JKL." },
        { "play-from-here", "red-agent play-from-here <level> <x> <y> <z> <yawDeg> <new-output.jkl>", "Export a test-ready JKL copy with walkplayer positioned at (x, y, z, yawDeg) and EF_DoNotExport guides stripped, without mutating the source level." },
        { "cog-trace-parse", "red-agent cog-trace-parse <trace.txt> [expected-revision]", "Parse bounded OpenJKDF2/OpenMotS runtime cogtrace/cogstatus captures into structured breakpoint and status JSON." },
        { "model-dissolve", "red-agent model-dissolve <input.3do> <new-output.3do>", "Dissolve edge-connected coplanar triangle pairs in a 3DO into convex quads when material, flags, lighting, and affine UVs match." },
        { "model-transplant-hierarchy", "red-agent model-transplant-hierarchy <target.3do> <donor.3do> <request.json|-> <new-output.3do>", "Transplant a donor 3DO's node hierarchy and pivots onto a target 3DO using explicit donor-node-to-target-mesh mappings." },
        { "mat-recipe-compile", "red-agent mat-recipe-compile <request.json|-> <new-output.mat>", "Compile a reversible .redmat.json material recipe from captured image cels and an optional CMP palette into a fresh MAT." },
        { "mat-batch-cmp", "red-agent mat-batch-cmp <request.json|->", "Move indexed8 MAT files from a captured source CMP to a target CMP, writing fresh output MATs. By default each palette index maps to one index (lit stays lit, fullbright stays fullbright, the file's own mips are kept); \"method\":\"requantize\" rebuilds from colour and can dither." },
        { "mat-fullbright", "red-agent mat-fullbright <colormap.cmp> <material.mat> [...]", "Read-only: list which indexed8 MATs draw palette entries the colormap shows at full brightness, with texel counts per entry." },
        { "terrain-3do-tiles", "red-agent terrain-3do-tiles <request.json|-> <output-dir>", "Apply optional radial sculpt strokes and export per-sector 3DO heightmap terrain tiles sharing seamless boundary vertices." },
        { "cutscene-dialogue-script", "red-agent cutscene-dialogue-script <request.json|-> <new-output.cog>", "Generate and retail-compile a skip-safe cutscene dialogue COG script with timed jkPrintUNIString cues." },
        { "uv-align-edge", "red-agent uv-align-edge <level> <request.json|-> <new-output>", "Align surface UVs at true 1:1 3D face-plane scale pinned to the lowest world-Z edge (mode=bottom) or a shared edge vertex pair (mode=edge)." },
        { "carve-polygon", "red-agent carve-polygon <level> <request.json|-> <new-output>", "Atomically carve a 3..24-sided convex prism/block across overlapping rooms, texturing newly exposed walls/caps and nudging interior Things outside." },
        { "hollow-block", "red-agent hollow-block <level> <request.json|-> <new-output>", "Hollow a closed convex void bounded by selected surrounding walls via 3D half-space intersection, closing floor/ceiling caps and adjoining all walls." },
        { "split-oversized-faces", "red-agent split-oversized-faces <level> [request.json|-] <new-output>", "Split any surface exceeding maxCorners (default 24) along balanced convex diagonals while preserving UVs, corner lights, flags, logicalId, and reciprocal adjoins." },
        { "light-loss-cuts", "red-agent light-loss-cuts <level> [request.json|-] [new-output]", "Analyze interior Gouraud lighting interpolation loss and optionally subdivide high-error walls (respecting the 24-corner limit) with optional FULLYLIT bounce." },
        { "cog-wiring-graph", "red-agent cog-wiring-graph <level> [request.json|-]", "Build the spatial 3D/2D hub-and-spoke COG wiring graph across placed COGs and Things/Sectors/Surfaces, with optional reverse entity lookup." },
        { "template-provenance", "red-agent template-provenance <level> <request.json|->", "Resolve root-to-leaf template inheritance chain, per-field defining source and override history, plus optional placed Thing instance overrides." },
        { "mat-convert-16bit", "red-agent mat-convert-16bit <request.json|-> [new-output.mat]", "Check 8-bit indexed MAT palette mismatch against a level CMP and promote all cels and mips to 16-bit RGB565/ARGB1555, losslessly or with an optional per-channel tint; reports the fullbright texel share." },
        { "export-floorplan", "red-agent export-floorplan <level> [request.json|-] <new-output.png>", "Export a clean China-ink 2D top-down floorplan PNG (with coplanar adjoin suppression and Z slicing) or a 16-bit grayscale floor heightmap PNG." },
        { "thing-resize", "red-agent thing-resize <level> <request.json|-> [new-output]", "Plan or apply a deep resource-family scaled variant for a placed Thing (template, 3DO, PUP/KEY, SND/WAV, AI, projectiles, capped explosions, grounded floor contact)." },
        { "surface-stamp-decal", "red-agent surface-stamp-decal <level> <request.json|-> <new-output>", "Composite projected decals and radial brush strokes onto a face's base MAT into a deduplicated 16-bit RGB565 MAT with mipmaps and remapped texel UVs (zero z-fighting)." },
        { "terrain-bake-atlas", "red-agent terrain-bake-atlas <request.json|-> <new-output.mat>", "Barycentrically splat multi-layer terrain vertex weights into a <= 2048x2048 16-bit RGB565 MAT with mipmaps." },
        { "destructible-wall", "red-agent destructible-wall <level> <request.json|-> <new-output>", "Convert selected sectors into a Voronoi-fractured destructible _walkstruct 3DO wall with convex debris shards and saber/explosion-gated red_destructible.cog." },
        { "slash-grate", "red-agent slash-grate <level> <request.json|-> <new-output>", "Configure an impassable two-sided grate adjoin and wire stock 00_slashgrate.cog for saber-cuttable vents." },
        { "conveyor", "red-agent conveyor <level> <request.json|-> <new-output>", "Project a world belt vector onto selected surfaces and idempotently wire 00_conveyor.cog / SlideWall." },
        { "wind-tunnel", "red-agent wind-tunnel <level> <request.json|-> <new-output>", "Configure 3D SectorThrust across selected sectors and wire startup-persistent red_wind.cog." },
        { "hazard-sector", "red-agent hazard-sector <level> <request.json|-> <new-output>", "Configure lava, underwater acid, or electricity hazard sectors with tint, FX, and periodic DamageThing red_hazard.cog." },
        { "teleporter", "red-agent teleporter <level> <request.json|-> <new-output>", "Configure a one-way or two-way ghost teleporter pair wired to red_teleport.cog with exit-radius hysteresis anti-ping-pong." },
        { "preset-capture", "red-agent preset-capture <level> <request.json|-> <new-output.redpreset>", "Capture selected sectors, Things, PlacedCogs, templates, and custom assets into a SHA-256-verified mounting-face .redpreset assembly." },
        { "preset-mount", "red-agent preset-mount <level> <request.json|-> <new-output>", "Align and mount a .redpreset assembly onto a target wall surface, carving and adjoining the portal, remapping COG/Thing indices, and provisioning custom assets." },
        { "spline-corridor", "red-agent spline-corridor <level> <request.json|-> <new-output>", "Sweep a Rotation-Minimizing Bishop-frame 3D spline corridor (open/closed sectors, bent sector chain, or per-sector clipped walkstruct 3DO tube)." },
        { "bevel", "red-agent bevel <level> <request.json|-> <new-output>", "Apply symmetric inward dihedral chamfer on solid sector edges (mode=edges) or tapered convex frustum collar bevels on adjoin openings (mode=portals)." },
        { "cleave-beam", "red-agent cleave-beam <level> <request.json|-> <new-output>", "Cleave an Oriented Bounding Prism enclosed 3D beam/pillar/duct connecting two wall/floor/ceiling faces without fragmenting the outer room." },
        { "cut-sector-stairs", "red-agent cut-sector-stairs <level> <request.json|-> <new-output>", "Cut smooth non-snagging invisible-ramp stairs inside an existing sector (mode=smooth-ramp) or build enclosed spiral stairs with riser gaps and center post (mode=spiral)." },
        { "water-fill", "red-agent water-fill <level> <request.json|-> <new-output>", "Flood-solve hydrostatic pools and sloped spillways across passable portals (<=1 cleave/sector), baking underwater flags, 3-band wade footsteps, and SectorThrust/SlideWall COG." },
        { "model-topology-op", "red-agent model-topology-op [input.3do] <request.json|-> <new-output.3do>", "Run native 3DO modeling operations: appendPrimitive (Box/Cylinder/Sphere/Pyramid with LODs), crack-free cleaveFaces, extrudeFaces, <=24-corner dissolve, or outward-wound mirror." },
        { "simplify-wall-patches", "red-agent simplify-wall-patches <level> [request.json|-] <new-output>", "Simplify fragmented coplanar solid wall triangles/shards around portals and UV seams into minimal strictly convex polygons while remapping PlacedCog references." },
        { "surface-shell-op", "red-agent surface-shell-op <level> <request.json|-> <new-output>", "Run coplanar surface/shell geometry operations: inset-plane (ring-quad inset & adjoin framing), extrude-to-point (convex pyramid/spire), build-shell (mitered Transsectoral shell), or revolve-profile (2D convex lathe)." },
        { "uv-stitch-chain", "red-agent uv-stitch-chain <level> <request.json|-> <new-output>", "Unfold and stitch UVs across a multi-hop BFS spanning tree of connected surfaces at 1:1 texel scale while preserving corner lights and reporting closed-loop seam delta." },
        { "uv-transfer-congruent", "red-agent uv-transfer-congruent <level> <request.json|-> <new-output>", "Transfer per-corner UVs (Copy_SF) from a source polygon onto congruent N-gons via optimal cyclic shift or reflection while preserving target corner lights." },
        { "model-uv-project", "red-agent model-uv-project <input.3do> <request.json|-> <new-output.3do>", "Project ForceRemap-compatible 6-way ortho, BoxAuto, Cylindrical, or Spherical UVs onto 3DO faces in mesh-local or hierarchy model space within <=768 TVs/mesh." },
        { "scatter-things", "red-agent scatter-things <level> <request.json|-> <new-output>", "Deterministically scatter Things across surfaces via SplitMix64 + Poisson-disk spacing, slope/edge-margin guards, and surface normal alignment." },
        { "thing-align-surface", "red-agent thing-align-surface <level> <request.json|-> <new-output>", "Align placed Things to a sector center (Move2SC) or surface plane/normal (Move2SF/Rotate2SF) with quadrant-safe Sith PYR extraction and support clearance." },
        { "array-sectors", "red-agent array-sectors <level> <request.json|-> <new-output>", "Duplicate multi-sector groups along linear, 2D grid, or radial arrays with coincident portal auto-adjoining, or spawn oriented radial Thing arrays." },
        { "parity-sector-op", "red-agent parity-sector-op <level> <request.json|-> <new-output>", "Run convexity-preserving sector builders and dissolve ops: add-cone, add-sphere, sector-from-points (3D Quickhull), dissolve-vertex, or delete-surface-merge." },
        { "merge-static-things", "red-agent merge-static-things <level> <request.json|-> [new-output]", "Plan or apply SAH/k-means merging of static move=none 3DO Things per (sector, collide, thingflags) with schema-typed COG Thing renumbering and retail 639-slot clamping." },
        { "audit-runtime-headroom", "red-agent audit-runtime-headroom <level> [request.json|-] [new-output]", "Audit retail 640-slot World-Things ceiling, per-difficulty/MP active Thing counts, dynamic spawn headroom, COG spawner calls, and template drift; optionally clamp exportBufferExtras.things." },
        { "prepare-dynamic-rgb", "red-agent prepare-dynamic-rgb <level> <request.json|-> <new-output>", "Prepare explicitly selected MotS surfaces for 4N dynamic vertex-color storage (LIGHT-04) via reversible non-destructive LightingAdjustmentEntry." },
        { "compile-lighting-states", "red-agent compile-lighting-states <request.json|-> [asset-output-dir]", "Compile S>=2 topology-matched level lighting states into symbol-budget-chunked master + SendMessageEx worker crossfade COGs (verified with compileCog)." },
        { "mission-script-assistant", "red-agent mission-script-assistant <level> <request.json|-> <new-output>", "Author mission objectives + cogstrings.uni (goals-uni), AI waypoint patrols (actor-patrol), or multi-camera timed cutscenes with skip handler (timeline-cutscene)." },
        { "retail-portal-hygiene", "red-agent retail-portal-hygiene <level> [request.json|-] [new-output]", "Audit unreachable Use switches, COG label-shadow/int32/pulse perf hazards, zero-ambient playable sectors, MotS palette clashes, and portal/HOM/sky/fog hygiene; optionally lift ambients, purge hidden portal MATs, or apply sky profiles." },
        { "model-articulation-op", "red-agent model-articulation-op <input.3do> <request.json|-> [new-output]", "Run articulated 3DO rigging ops: audit-seams (azimuthal sightline gaps + HNode links), insert-plug (convex socket cap), stance-reanchor (floor insertOffset.z), or companion-split (>64-HNode primary + companion bundle)." },
        { "sky-panorama-op", "red-agent sky-panorama-op [level] <request.json|-> [new-output]", "Validate Sith 0x200/0x400 sky configuration (validate), render per-pixel sky ray preview PNG (preview), or box-filter resample a panorama to 256x256 RGB565/8-bit MAT (resample)." },
        { "gameplay-sight-jump", "red-agent gameplay-sight-jump <level> <request.json|->", "Evaluate retail sithAI sightlines (ai-sight), sphere-swept ballistic jump/Force-leap parabolas (jump-arc), Snell/TIR water optical rays (water-optical-ray), or static LEVELGEO 3DO ray blockers." },
        { "par-audio-op", "red-agent par-audio-op [level] <request.json|-> [new-output]", "Build Sith ASCII .par particle clouds (par-build), audit 3D sound coverage & underwater audio transitions (audit-sound-reach), or wire Doppler/underwater muffled red_spatial_sound.cog (spatial-sound-emitter)." },
        { "level-structural-diff", "red-agent level-structural-diff <before-level> <after-level> [request.json|-]", "Compute compaction-immune structural level diff matching sectors by persistent editor ID + 3D AABB/vertex IoU (>= 0.85)." },
        { "export-level-glb", "red-agent export-level-glb <level> [request.json|-] <new-output.glb>", "Export a level to a self-contained binary glTF 2.0 (.glb) scene with Y-up conversion, deduplicated PNG textures, hardware-matched COLOR_0 lighting, 3DO hierarchies, and overview cameras. Request fields engineProfile and droidWorksEnhanced set the size of MATs over 256 pixels, as in snapshot." },
        { "engine-budget-audit", "red-agent engine-budget-audit <level> [request.json|-] [new-heatmap.png]", "Audit target engine budgets (retail / openjedaii / jkweb): STD3D_MAX_TEXTURES = 4096 mip slots, WebGL2/WASM VRAM + RAM, 8,192-tri GL flush splits, unique-MAT drawcalls, and optional top-down 2D diagnostic heatmap PNG." },
        { "jkweb-bundle", "red-agent jkweb-bundle [level.jkl] <request.json|-> [new-output.gob|.goo]", "Validate and build JKWeb/JKZone or OpenJedaii episode archives (.gob/.goo) and -path mod packs (reserved retail names, HOST_TYPES, cogstrings.uni, MOD_RESOURCE_DIRS, fog.json/jkgm target handling, models.dat/sabers.dat merge, 1 MiB deflate P2P estimates)." },
        { "bake-lightmap-mat", "red-agent bake-lightmap-mat <level> <request.json|-> [new-output] [--restore]", "Bake per-surface ray-traced irradiance (direct lights with 3DO blocker shadows, sky, emissive, diffuse GI) multiplied by base MAT albedo into content-addressed 16-bit RGB565 MATs (with 1-mip 256-UV domain guard for >256px MATs, STD3D_MAX_TEXTURES slot budget, optional PNG sidecar, and lossless sbak restore)." },
        { "arch-bake", "red-agent arch-bake <level> <request.json|-> [new-output]", "Bake per-vertex RGB ARCHLIGHTING onto 0x8 LEVELGEO 3DO Things in MotS or JKDF2 extended-RGB levels using ray-gi-v1 (multi-bounce GI + sky + emissive + 3DO blockers), source-points-world-occluded-v1, or source-points-v1." }
    };
    return commands;
}

const std::vector<AgentOperationDescriptor>& agentOperationDescriptors()
{
    static const std::vector<AgentOperationDescriptor> descriptors = []
    {
        std::vector<AgentOperationDescriptor> result;
        for ( const auto& entry : operations() )
        {
            result.push_back(entry.descriptor);
        }
        return result;
    }();
    return descriptors;
}

Json patchOperationSchema(const std::string& name)
{
    const auto& entries = operations();
    const auto found = std::find_if(entries.begin(), entries.end(), [&](const StoredOperation& entry)
    {
        return entry.descriptor.name == name;
    });
    if ( found == entries.end() )
    {
        throw AgentError{ kExitUsage, "Unknown schema topic '" + name
            + "'; use commands, patch, or an exact patch operation name", "schemaTopicUnknown" };
    }
    return found->schema;
}

Json matCreateRequestSchema()
{
    // Match readBoundFile rather than the permissive package archive objects.
    // Its optional name is ignored at every JSON type; it is not a path alias.
    const Json file = object({
        { "path", described(text(1), "Nonempty filesystem path to the captured source file.") },
        { "sha256", described(hash(), "Required raw-file SHA-256; hexadecimal case is ignored and equality is checked at runtime.") },
        { "name", described(Json::makeObject(), "Legacy ignored metadata; any JSON value remains accepted.") }
    }, { "path", "sha256" });
    const sed::assets::IndexedMatOptions defaults;
    Json format = enumeration({ "indexed8", "rgb565", "argb1555" });
    format.set("default", Json::makeString("indexed8"));
    Json mipmaps = numeric(1, 4, true);
    mipmaps.set("default", Json::makeNumber(defaults.mipmaps));
    Json dither = type("boolean");
    dither.set("default", Json::makeBool(defaults.dither));
    Json reserveIndexZero = type("boolean");
    reserveIndexZero.set("default", Json::makeBool(!defaults.allowed[0]));
    Json guardEdges = array(enumeration({ "left", "right", "top", "bottom" }), 0, 4);
    guardEdges.set("uniqueItems", Json::makeBool(true));
    Json side = parseJson(R"({"type":"integer","enum":[8,16,32,64,128,256,512,1024,2048]})");
    Json alphaThreshold = numeric(1, 255, true);
    alphaThreshold.set("default", Json::makeNumber(128));
    Json allowOversized = type("boolean");
    allowOversized.set("default", Json::makeBool(false));
    Json result = object({
        { "schemaVersion", parseJson(R"({"type":"integer","const":1})") },
        { "cels", described(array(file, 1, 16), "Ordered captured PNG or baseline/extended-sequential JPEG images.") },
        { "format", std::move(format) },
        { "palette", described(file, "Captured CMP palette, required for indexed8 (including omitted format) and forbidden for rgb565/argb1555.") },
        { "mipmaps", std::move(mipmaps) },
        { "dither", described(std::move(dither), "Indexed8 only; Floyd-Steinberg error diffusion.") },
        { "reserveIndexZero", described(std::move(reserveIndexZero), "Indexed8 only; reserving palette index zero does not create transparency.") },
        { "colorKey", described(type("boolean"), "Indexed8 only. Use palette index zero for source alpha below 128; default false.") },
        { "alphaThreshold", described(std::move(alphaThreshold), "ARGB1555 only. Source alpha strictly below alphaThreshold becomes transparent; default 128.") },
        { "guardEdges", described(std::move(guardEdges), "With indexed8 colorKey true or format argb1555, clear one texel along each chosen edge of every stored mip.") },
        { "allowOversizedMipChain", described(std::move(allowOversized), "Oversized MATs (max(width, height) > 256) default to 1 stored mip to satisfy OpenJKDF2 std3D_GetValidDimension 256-unit UV normalization; set true to keep requested mips with an advisory.") },
        { "resize", described(tuple(std::move(side), 2), "Optional common output width and height (8..2048 power of two); area-filter each cel before MAT conversion.") },
        { "neutralGreys", described([] { Json n = type("boolean"); n.set("default", Json::makeBool(false)); return n; }(),
            "RGB565 only. Store every neutral source grey (R = G = B) as the nearest value that decodes neutral; "
            "independent rounding stores grey 87 as (90, 85, 90).") },
        { "paint", described([] {
            const Json rgb = described(tuple(numeric(0, 255, true), 3), "Red, green and blue, 0 to 255; default [255, 171, 0].");
            Json glowList = type("array");
            glowList.set("items", object({ { "center", tuple(numeric(), 2) }, { "radius", tuple(numeric(1e-6, 65536), 2) },
                { "rgb", rgb }, { "strength", numeric(0, 1) } }, { "center", "radius" }));
            glowList.set("maxItems", Json::makeNumber(256));
            Json fillList = type("array");
            fillList.set("items", object({ { "min", tuple(numeric(), 2) }, { "max", tuple(numeric(), 2) }, { "rgb", rgb } }, { "min", "max" }));
            fillList.set("maxItems", Json::makeNumber(256));
            return object({ { "glows", glowList }, { "fills", fillList },
                { "wrap", [] { Json w = type("boolean"); w.set("default", Json::makeBool(true));
                    return described(std::move(w), "Glows and fills continue across the cel's edges, as the texture repeats."); }() } }, {});
        }(), "Lamp glows and lens fills painted into every cel after resize, in texels of the final cel: each glow screens its "
             "colour over its ellipse weighted strength*(1-d^2)^2; each fill sets its texels. Make the 16-bit MAT and an 8-bit "
             "twin of one name from the same request.") }
    }, { "cels" });
    Json formatRule = condition(hasProperty("format", enumeration({ "rgb565", "argb1555" })),
        absent({ "palette", "dither", "reserveIndexZero", "colorKey" }));
    formatRule.set("else", required({ "palette" }));
    allOf(result, std::move(formatRule));
    allOf(result, condition(hasProperty("format", constant("rgb565")), absent({ "guardEdges", "alphaThreshold" })));
    allOf(result, condition(required({ "neutralGreys" }), hasProperty("format", constant("rgb565"))));
    allOf(result, condition(required({ "alphaThreshold" }), hasProperty("format", constant("argb1555"))));
    Json guardAllowed = choice("anyOf", {
        hasProperty("format", constant("argb1555")),
        hasProperty("colorKey", parseJson(R"({"const":true})"))
    });
    allOf(result, condition(required({ "guardEdges" }), std::move(guardAllowed)));
    result.set("$schema", Json::makeString(std::string(kDialect)));
    result.set("title", Json::makeString("RED MAT creation request"));
    result.set("description", Json::makeString(
        "Shared mat-create and sed_mat_create request for a new indexed8, opaque RGB565, or 1-bit alpha-cutout ARGB1555 MAT. "
        "schemaVersion remains optional; omitted format selects indexed8. Root and captured-file unknown fields "
        "are refused. RGB565/ARGB1555 refuse indexed options by presence, even false or null. "
        "Oversized MATs (512..2048px) default to 1 stored mip for std3D_GetValidDimension 256-unit UV stability. "
        "Output path and optional MCP operationId are outside this request."));
    result.set("x-runtimeConstraints", Json::makeString(
        "The CLI caps request JSON at 1 MiB, each captured cel at 64 MiB and CMP input at 1 MiB; "
        "the GUI has separate admission budgets. File readability, actual source hash equality, supported image "
        "decoding and compatible cel dimensions are runtime checks. Without resize, all cels must already share "
        "power-of-two dimensions from 8 through 2048. Oversized MATs (> 256px) default to 1 stored mip unless "
        "allowOversizedMipChain is true. Actual mip count is clamped by the smallest 8-pixel side. "
        "The CLI currently reports a nonempty malformed digest as a runtime hash conflict, not a schema error. "
        "CLI paths retain ordinary filesystem semantics; MCP admits sources only inside its workspace or "
        "declared resource roots and restricts output to its workspace. The destination must be a fresh .mat; "
        "source revalidation and create-only publication remain runtime checks. A schema-valid request neither "
        "proves image validity nor qualifies target-engine or retail compatibility."));
    return result;
}

static Json joJaVisibilitySchema()
{
    return object({ { "viewCluster", numeric(-1, 1048575, true) }, { "offset", numeric(0, 2147483647, true) } },
                  { "viewCluster" });
}

Json joJaInspectSchema()
{
    auto result = object({ { "path", text(1) }, { "brush", numeric(0, 2147483647, true) },
        { "sourceVisibility", joJaVisibilitySchema() },
        { "sourceLightmap", object({ { "surface", numeric(0, 2147483647, true) },
                                     { "patchSubdivisions", numeric(1, 16, true) } }, { "surface" }) },
        { "sourceLightmapRanking", object({ { "top", numeric(1, 64, true) }, { "patchSubdivisions", numeric(1, 16, true) } }) },
        { "sideOffset", numeric(0, 2147483647, true) }, { "target", object({
            { "level", text(1,127) }, { "sector", numeric(0,2147483647,true) }, { "subject", text(1,64) },
            { "surfaceOffset", numeric(0,2147483647,true) }, { "faceOffset", numeric(0,2147483647,true) }
        }, { "level","sector","subject" }) } }, { "path" });
    allOf(result, condition(required({ "sourceLightmap" }), absent({ "sourceVisibility", "brush", "sideOffset", "target" })));
    allOf(result, condition(required({ "sourceLightmapRanking" }), absent({ "sourceLightmap", "sourceVisibility", "brush", "sideOffset", "target" })));
    result.set("$schema", Json::makeString(std::string(kDialect)));
    result.set("title", Json::makeString("RED Raven source lightmap, visibility, brush and captured JK/MotS geometry inspection"));
    return result;
}
Json joJaLightmapRefinementSchema()
{
    auto tolerance = numeric(0, 1);
    tolerance.set("exclusiveMinimum", Json::makeNumber(0));
    tolerance.set("exclusiveMaximum", Json::makeNumber(1));
    auto minimumEdge = numeric(1, sed::assets::kJoJaLightmapRefinementMaximumMinimumEdge);
    minimumEdge.set("default", Json::makeNumber(sed::assets::kJoJaLightmapRefinementDefaultMinimumEdge));
    auto result = object({
        { "tolerance", described(std::move(tolerance), "Largest admitted difference, on the 0-1 corner light scale, between the first-atlas luminance and the interpolated corner luminance at any of the 28 grid probes of a triangle.") },
        { "minimumEdge", described(std::move(minimumEdge), "Source units. A triangle whose longest edge is shorter than this does not start a split.") }
    }, { "tolerance" });
    return described(std::move(result), "Model scene only. Splits lightmapped triangles across their longest edge until interior light is within the tolerance. Triangles sharing a split edge split it too, so no T-junction is created. Splits count against maxTriangles; an over-budget refinement is refused. Absent reproduces existing recipes.");
}
Json joJaRequestSchema()
{
    const auto file = boundFile(true);
    auto skips = array(text(1, 63), 0, 256);
    skips.set("uniqueItems", Json::makeBool(true));
    auto nonColliding = array(pattern(R"(^[^\u0000]+$)", 1, 63), 0, 256);
    nonColliding.set("uniqueItems", Json::makeBool(true));
    const auto mat = object({ { "shader", text(1, 63) }, { "name", pattern(R"(^[a-z0-9_-]{1,27}\.mat$)", 5, 31) }, { "source", file } },
        { "shader", "name", "source" });
    auto result = object({
        { "source", file }, { "schemaVersion", numeric(1, 1, true) }, { "target", enumeration({"jk", "mots"}) },
        { "levelName", pattern("^[a-z0-9_-]{1,24}$", 1, 24) }, { "scale", positive(1) }, { "patchSubdivisions", numeric(1, 16, true) },
        { "geometryMode", enumeration({"model-scene", "hybrid-sectors"}) },
        { "worldModelRenderPass", enumeration({"levelGeometry", "ordinaryThing"}) },
        { "sourcePlayerClip", enumeration({"omit", "standable", "movementBarrier"}) },
        { "movementBarrierBrushes", array(numeric(0, 1048575, true), 0, 512) },
        { "trianglesPerModel", numeric(1, 479, true) }, { "maxTriangles", numeric(1, 250000, true) },
        { "maxSectors", numeric(1, 96, true) }, { "maxFragments", numeric(1, 1000000, true) },
        { "maxModels", numeric(1, 512, true) }, { "allowPlaceholders", type("boolean") },
        { "stockPickups", type("boolean") }, { "renderMeshCollision", type("boolean") }, { "materials", array(mat, 0, 256) }, { "palette", file },
        { "audioPolicy", enumeration({"stock-equivalents", "source-import"}) },
        { "sourceProfile", enumeration({"jo-mp", "ja-mp", "legacy"}) }, { "skipShaders", std::move(skips) },
        { "nonCollidingShaders", described(std::move(nonColliding),
            "Exact source shader names of 1 to 63 UTF-8 bytes each, kept visible in separate collide=0 Things. Nonempty selections require model-scene geometry and renderMeshCollision=true; source names and actual emitted geometry are checked during import. This does not establish gameplay intent or runtime collision.") },
        { "sourceVisibility", joJaVisibilitySchema() }, { "meshOptimization", enumeration({"off", "strict", "loose"}) },
        { "lightmapRefinement", joJaLightmapRefinementSchema() }
    }, { "source" });
    auto& props = result.object.at("properties").object;
    props.at("geometryMode").set("default", Json::makeString("model-scene"));
    props.at("sourcePlayerClip").set("default", Json::makeString("omit"));
    props.at("sourcePlayerClip").set("description", Json::makeString("JK model-scene only. Standable hulls support floors and can intercept shots. Movement barriers pass ordinary projectiles without floor attachment."));
    props.at("movementBarrierBrushes").set("uniqueItems", Json::makeBool(true));
    props.at("movementBarrierBrushes").set("description", Json::makeString("With standable, treat these eligible world brush IDs as movement barriers."));
    props.at("worldModelRenderPass").set("default", Json::makeString("levelGeometry"));
    props.at("worldModelRenderPass").set("description", Json::makeString("JK only: ordinaryThing renders generated static world 3DOs, including hybrid residuals, as ordinary Things and keeps Gouraud shading at distance. Existing recipes and MotS use levelGeometry."));
    props.at("maxSectors").set("default", Json::makeNumber(64));
    props.at("maxFragments").set("default", Json::makeNumber(500000));
    props.at("target").set("default", Json::makeString("jk"));
    props.at("levelName").set("default", Json::makeString("joja_scene"));
    props.at("scale").set("default", Json::makeNumber(1.0 / 320));
    props.at("schemaVersion").set("default", Json::makeNumber(1));
    props.at("patchSubdivisions").set("default", Json::makeNumber(4));
    props.at("trianglesPerModel").set("default", Json::makeNumber(140));
    props.at("trianglesPerModel").set("description", Json::makeString("Maximum faces per 3DO. Model scene emits triangles. Hybrid sectors retain convex clipped polygons, so one quad occupies one face."));
    props.at("maxTriangles").set("default", Json::makeNumber(100000));
    props.at("maxModels").set("default", Json::makeNumber(512));
    props.at("allowPlaceholders").set("default", Json::makeBool(false));
    props.at("renderMeshCollision").set("default", Json::makeBool(false));
    props.at("audioPolicy").set("default", Json::makeString("stock-equivalents"));
    props.at("sourceProfile").set("default", Json::makeString("legacy"));
    props.at("sourceProfile").set("description", Json::makeString("Source multiplayer game for footstep flags. Legacy reproduces existing recipes. RBSP v1 does not identify which game authored a map."));
    props.at("meshOptimization").set("default", Json::makeString("off"));
    props.at("meshOptimization").set("description", Json::makeString("Weld and merge each generated 3DO mesh. Both levels weld vertices whose normals differ by at most 0.5 degrees and merge coplanar faces up to 8 corners only where light and texture coordinates stay linear across the merged face: strict within half an 8-bit light step and 1/32 texel, loose within 4/255 and half a texel. Corners keep their positions, light values and UVs. Loose also removes corners on straight edges wherever no face of any generated model keeps that corner, so no T-junction appears; dynamic light is then sampled at fewer vertices. Off reproduces existing recipes."));
    allOf(result, condition(hasProperty("target", constant("mots")),
        propertyRule({ { "worldModelRenderPass", constant("levelGeometry") } })));
    allOf(result, condition(hasProperty("target", constant("mots")),
        propertyRule({ { "sourcePlayerClip", constant("omit") } })));
    allOf(result, condition(hasProperty("geometryMode", constant("hybrid-sectors")),
        propertyRule({ { "sourcePlayerClip", constant("omit") } })));
    allOf(result, condition(hasProperty("geometryMode", constant("hybrid-sectors")),
        absent({ "lightmapRefinement" })));
    allOf(result, condition(hasProperty("nonCollidingShaders", array(text(1, 63), 1, 256)),
        object({ { "renderMeshCollision", parseJson(R"({"const":true})") }, { "geometryMode", constant("model-scene") } },
            { "renderMeshCollision" }, false)));
    // A missing geometryMode also selects the original model-scene budgets.
    allOf(result, condition(propertyRule({ { "geometryMode", constant("model-scene") } }),
        propertyRule({ { "trianglesPerModel", numeric(1, 170, true) }, { "maxTriangles", numeric(1, 100000, true) } })));
    result.set("$schema", Json::makeString(std::string(kDialect)));
    result.set("title", Json::makeString("RED JO/JA scene import request"));
    result.set("description", Json::makeString("World model 0 only. Every input binds its raw SHA-256. Indexed MAT inputs require a CMP. The stock-equivalents audio policy maps stock footstep cues. Source-import currently refuses with joJaSourceAudioUnavailable."));
    result.set("x-runtimeConstraints", Json::makeString("Total captured input 256 MiB. BSP 128 MiB, each MAT 16 MiB and all MATs 128 MiB, CMP 1 MiB. Apply also requires both reviewed digests and a fresh target archive path."));
    const Json baselineRecipe = result;
    props["reimport"] = object(
        { { "baselineRecipe", baselineRecipe }, { "baselineOutputSha256", hash() }, { "authoredArchive", file },
            { "overrides",
                array(object({ { "entry", text(1, 127) },
                                 { "role",
                                     enumeration({ "sky", "ambience", "palette", "starts", "throwables", "script",
                                         "authoredLighting", "collision", "gameplay", "visual" }) } },
                          { "entry", "role" }),
                    0, 4096) } },
        { "baselineRecipe", "baselineOutputSha256", "authoredArchive", "overrides" });
    return result;
}

Json modelImportRequestSchema()
{
    // Captured files follow readBoundFile: the optional name is ignored at
    // every JSON type and other fields are refused.
    const Json file = object({
        { "path", described(text(1), "Nonempty filesystem path to the captured source file.") },
        { "sha256", described(hash(), "Required raw-file SHA-256; hexadecimal case is ignored and equality is checked at runtime.") },
        { "name", described(Json::makeObject(), "Legacy ignored metadata; any JSON value remains accepted.") }
    }, { "path", "sha256" });
    const sed::assets::ObjImportOptions defaults;
    Json material = object({
        { "name", described(text(1, 255),
            "Exact, case-sensitive OBJ usemtl name or glTF material name; an unnamed glTF material is \"#<index>\". "
            "Printable characters only; each source material is mapped at most once.") },
        { "mat", described(pattern(R"(^[A-Za-z0-9_.-]+\.[mM][aA][tT]$)", 5, 31),
            "MAT file name the 3DO lists, such as crate.mat: at most 31 letters, digits, '_', '-' or '.', no folder.") },
        { "size", described(tuple(numeric(1, 4096, true), 2), "Texture width and height in texels.") },
        { "matFile", described(file, "Captured texture MAT whose first cel supplies the texel size; a colour MAT is refused.") }
    }, { "name", "mat" });
    allOf(material, exactlyOne("size", "matFile"));
    Json scale = positive(1000000);
    scale.set("default", Json::makeNumber(defaults.scale));
    Json upAxis = enumeration({ "y", "z" });
    upAxis.set("default", Json::makeString(defaults.upAxis == sed::assets::ObjUpAxis::Z ? "z" : "y"));
    Json origin = enumeration({ "base", "center", "none" });
    origin.set("default", Json::makeString(defaults.origin == sed::assets::ObjOrigin::Center ? "center"
        : defaults.origin == sed::assets::ObjOrigin::None ? "none" : "base"));
    Json normalPolicy = enumeration({ "preserve", "recalculate" });
    normalPolicy.set("default", Json::makeString(
        defaults.normalPolicy == sed::assets::ObjNormalPolicy::Recalculate ? "recalculate" : "preserve"));
    Json allowUntextured = type("boolean");
    allowUntextured.set("default", Json::makeBool(defaults.allowUntextured));
    Json split = type("boolean");
    split.set("default", Json::makeBool(defaults.split));
    Json result = object({
        { "schemaVersion", parseJson(R"({"type":"integer","const":1})") },
        { "source", described(file, "Captured Wavefront OBJ text or binary glTF 2.0 (.glb); the format is recognised from the bytes, not the file name.") },
        { "materials", described(array(std::move(material), 0, 256),
            "One mapping for every material the source uses on textured faces. The list may be empty for a source without materials when allowUntextured is set.") },
        { "scale", described(std::move(scale), "Uniform scale applied after the axis change.") },
        { "upAxis", described(std::move(upAxis), "Source up axis: y maps (x, y, z) to JK (x, -z, y); z keeps the axes.") },
        { "origin", described(std::move(origin), "base puts the bottom centre of the bounds at the model origin, center the centre; none keeps the transformed coordinates.") },
        { "meshName", described(pattern(R"(^[A-Za-z0-9_.-]+$)", 1, 24), "Optional prefix of every mesh and hierarchy node name.") },
        { "allowUntextured", described(std::move(allowUntextured), "Write faces without a material with no material and geometry mode 0; JK does not draw them.") },
        { "split", described(std::move(split), "Split a source mesh over a JK mesh limit into meshes that fit; false refuses it instead.") },
        { "normalPolicy", described(std::move(normalPolicy), "preserve keeps authored normals and hard edges; recalculate replaces them with smooth geometric normals.") },
        { "exportBaseColor", described(text(1), "Path of a new .jpg, .jpeg or .png file that receives, unchanged, the one base colour image the used glTF materials share. Binary glTF sources only.") }
    }, { "source", "materials" });
    result.set("$schema", Json::makeString(std::string(kDialect)));
    result.set("title", Json::makeString("RED model import request"));
    result.set("description", Json::makeString(
        "Shared model-import and sed_model_import request that turns a game-ready OBJ or GLB mesh into a new "
        "JK 3DO 2.1. schemaVersion remains optional. Root, material and captured-file unknown fields are refused. "
        "Each material gives exactly one of size or matFile. Output path and optional MCP operationId are outside "
        "this request."));
    result.set("x-runtimeConstraints", Json::makeString(
        "The CLI caps request JSON at 1 MiB, an OBJ source at 16 MiB and 1,048,576 lines, a GLB source at 64 MiB "
        "and each matFile at 64 MiB. File readability, source hash equality and the source grammar are runtime "
        "checks. A material name mapped twice, one MAT name given two different sizes, a non-printable material "
        "name, an unmapped source material, faces without texture coordinates, vertex colours, curves, lines and "
        "non-finite numbers are refused when the source is read. JK limits apply to the result: 64 meshes; 512 "
        "faces, 512 vertices and 768 texture vertices per mesh; 24 corners per face. exportBaseColor is refused "
        "for an OBJ source, for a model whose used materials show no or several base colour images, for an "
        "extension that does not match the image type and for an existing file. Material-name length is counted "
        "in bytes. CLI paths retain ordinary filesystem semantics; MCP admits sources only inside its workspace or "
        "declared resource roots and restricts outputs to its workspace. The CLI currently reports a nonempty "
        "malformed digest as a runtime hash conflict, not a schema error. The destination must be a fresh .3do; "
        "create-only publication remains a runtime check. A schema-valid request does not prove the model imports "
        "or qualifies its appearance in any engine."));
    return result;
}

Json archiveCreateRequestSchema()
{
    // canonicalRuntimeGobEntryName: 1..127 printable ASCII bytes without
    // spaces or '"', ':', '*', '?', '<', '>', '|'; '/' and '\\' separate
    // components, none of which is empty, "." or "..".
    Json name = pattern(
        R"(^(?!.*["*:<>?|])(?!\.{1,2}(?:[/\\]|(?![\s\S])))[!-.0-\[\]-~]+(?:[/\\](?!\.{1,2}(?:[/\\]|(?![\s\S])))[!-.0-\[\]-~]+)*$)",
        1, 127);
    // The entry reader copies only path and sha256 into its captured-file
    // check, so other entry fields are ignored rather than refused.
    Json entry = object({
        { "name", described(std::move(name),
            "Destination inside the archive, such as mat/wall.mat or 3do\\crate.3do. Stored lowercase with backslashes; "
            "names that differ only by case or slash direction are duplicates.") },
        { "path", described(text(1), "Nonempty filesystem path to the captured source file.") },
        { "sha256", described(hash(), "Required raw-file SHA-256; hexadecimal case is ignored and equality is checked at runtime.") }
    }, { "name", "path", "sha256" }, false);
    Json result = object({
        { "schemaVersion", parseJson(R"({"type":"integer","const":1})") },
        { "entries", described(array(std::move(entry), 1, sed::assets::kRuntimeArchiveMaxEntries),
            "Loose files in the physical order the archive stores them.") }
    }, { "entries" });
    result.set("$schema", Json::makeString(std::string(kDialect)));
    result.set("title", Json::makeString("RED archive creation request"));
    result.set("description", Json::makeString(
        "Shared archive-create and sed_archive_create request that packs captured loose files into a new GOB or "
        "GOO. schemaVersion remains optional. Unknown root fields are refused; fields of an entry other than "
        "name, path and sha256 are ignored. Output path and optional MCP operationId are outside this request."));
    result.set("x-runtimeConstraints", Json::makeString(
        "The CLI caps request JSON at 1 MiB, each source at 256 MiB and the archive, with its header and index, "
        "at 512 MiB (the most the agent reads back as a resource archive). File readability and source hash "
        "equality are runtime checks. Duplicate destinations after canonicalisation are refused. MAT, 3DO, COG "
        "and template entries are read back by type before publication, and an entry that does not read as its "
        "type refuses the archive. An entry at the archive root (other than episode.jk) or in an unusual top "
        "folder is reported as a warning, not refused. A source that is the output file is refused. CLI paths "
        "retain ordinary filesystem semantics; MCP admits sources only inside its workspace or declared resource "
        "roots and restricts output to its workspace. The CLI currently reports a nonempty malformed digest as "
        "a runtime hash conflict, not a schema error. The destination must be a fresh .gob or .goo; create-only "
        "publication remains a runtime check. A schema-valid request does not establish that the game finds or "
        "loads the packed resources."));
    return result;
}

namespace
{
// snapshotStaticThings: two exact, case-sensitive values.
Json thingModeSchema()
{
    Json result = enumeration({ "none", "static" });
    result.set("default", Json::makeString("none"));
    return described(std::move(result),
        "none draws world surfaces only. static adds placed 3DO models (LOD 0, rest pose) and classic sprites "
        "found in resourceArchives; a Thing whose resource is not found is reported in thingPreview, not drawn.");
}
Json playerStartsSchema()
{
    Json result = enumeration({ "omit", "draw" });
    result.set("default", Json::makeString("omit"));
    return described(std::move(result),
        "With thingMode static: omit leaves out Things whose effective type is player, which the game never draws from "
        "the player's view (reported as omitted-player-start); draw shows them, to see where spawns are. Refused "
        "without thingMode static.");
}
Json flag(const bool value, const char* description)
{
    Json result = type("boolean");
    result.set("default", Json::makeBool(value));
    return described(std::move(result), description);
}
Json renderProfileSchema()
{
    return described(enumeration({"software-v1", "indexed8bit"}),
        "indexed8bit requires JKDF2 world-only Solid/Textured opaque or keyed surfaces, light modes 0/3, "
        "indexed MATs and complete CMPs. Baked scalar lighting is the indexed default. Verify appliedProfile on the render receipt.");
}

Json snapshotEngineSchema()
{
    return described(enumeration({ "retail-jk", "retail-mots", "retail", "openjedaii", "openjkdf2-mots-fixes",
        "openjkdf2", "mots-fixes", "jkweb" }),
        "Engine whose picture sizes the image shows. It matters for MATs over 256 pixels: the original games cover one "
        "texture unit per pixel, while OpenJKDF2, OpenJedaii and JKWeb cover a side with at most 256 units and then "
        "repeat the picture. Omitted draws the original size, and the receipt lists such MATs in largeMaterials. "
        "DroidWorks levels keep one unit per pixel unless droidWorksEnhanced is true. Refused for Infernal Machine "
        "levels; indexed8bit takes retail profiles only.");
}

Json droidWorksEnhancedSchema()
{
    return flag(false,
        "DroidWorks levels only. true shows OpenJedaii's enhanced mode, which draws the missions with OpenGL and covers "
        "a side of a MAT with at most 256 texture units. false keeps the original game's size, as OpenJedaii's software "
        "renderer does. Only MATs over 256 pixels look different.");
}

// The mode belongs to OpenJedaii, so naming another engine beside it contradicts it.
Json droidWorksEnhancedRules()
{
    Json on = type("boolean");
    on.set("const", Json::makeBool(true));
    return condition(hasProperty("droidWorksEnhanced", std::move(on)), propertyRule({{ "engineProfile",
        enumeration({ "openjedaii", "openjkdf2-mots-fixes", "openjkdf2", "mots-fixes" }) }}));
}

Json indexedProfileRules()
{
    auto off = type("boolean");
    off.set("const", Json::makeBool(false));
    auto rules = propertyRule({{"thingMode", constant("none")}, {"lighting", constant("baked")},
        {"engineProfile", enumeration({ "retail-jk", "retail-mots", "retail" })},
        {"droidWorksEnhanced", std::move(off)}});
    // A fullbright request deliberately omits lighting; supplying baked would contradict it.
    auto on = type("boolean");
    on.set("const", Json::makeBool(true));
    auto indexedLighting = constant("baked");
    indexedLighting.set("default", Json::makeString("baked"));
    auto withFullbright = condition(hasProperty("fullbright", std::move(on)), absent({"lighting"}));
    withFullbright.set("else", propertyRule({{"lighting", std::move(indexedLighting)}}));
    allOf(rules, std::move(withFullbright));
    auto choice = condition(hasProperty("renderProfile", constant("indexed8bit")), std::move(rules));
    auto legacyLighting = enumeration({"ambient", "baked"});
    legacyLighting.set("default", Json::makeString("ambient"));
    choice.set("else", propertyRule({{"lighting", std::move(legacyLighting)}}));
    return choice;
}

Json lightingSchema(const char* description)
{
    return described(enumeration({"ambient", "baked"}), description);
}
// Baked lighting and fullbright contradict each other; both commands refuse
// the pair as a usage error.
Json bakedRefusesFullbright()
{
    Json off = type("boolean");
    off.set("const", Json::makeBool(false));
    return condition(hasProperty("lighting", constant("baked")), propertyRule({ { "fullbright", std::move(off) } }));
}
// The limits cmdSnapshot applies before it opens the level, which a
// rendered overview shares.
constexpr double kSnapshotMinimumSide = 64;
constexpr double kSnapshotMaximumSide = 2048;
constexpr char kSnapshotPixelBudget[] = "2097152";
} // namespace

Json snapshotRequestSchema()
{
    // cmdSnapshot compares projection after lower-casing it.
    const char* const orthographic = "^[oO][rR][tT][hH][oO][gG][rR][aA][pP][hH][iI][cC]$";
    Json projection = pattern(
        "^(?:[pP][eE][rR][sS][pP][eE][cC][tT][iI][vV][eE]|[oO][rR][tT][hH][oO][gG][rR][aA][pP][hH][iI][cC])$");
    projection.set("default", Json::makeString("perspective"));
    const sed::render::SnapshotCamera defaults;
    Json fieldOfView = type("number");
    fieldOfView.set("exclusiveMinimum", Json::makeNumber(0));
    fieldOfView.set("exclusiveMaximum", Json::makeNumber(180));
    fieldOfView.set("default", Json::makeNumber(defaults.fieldOfViewDegrees));
    const Json point = tuple(type("number"), 3);
    Json nearPlane = type("number");
    nearPlane.set("default", Json::makeNumber(defaults.nearPlane));
    // The camera reader requires position and target and ignores other fields.
    const Json camera = object({
        { "position", described(point, "Eye position [x, y, z] in level units.") },
        { "target", described(point, "Point the camera looks at; it must differ from position.") },
        { "nearPlane", described(std::move(nearPlane),
            "Near clip distance in level units; a value below 0.000001 is raised to it.") },
        { "farPlane", described(type("number"),
            "Accepted so that an overview's snapshotRequest replays unchanged; the software renderer does not clip at it.") }
    }, { "position", "target" }, false);
    Json result = object({
        { "schemaVersion", parseJson(R"({"type":"integer","const":1})") },
        { "width", described(numeric(kSnapshotMinimumSide, kSnapshotMaximumSide, true), "Image width in pixels.") },
        { "height", described(numeric(kSnapshotMinimumSide, kSnapshotMaximumSide, true), "Image height in pixels.") },
        { "projection", described(std::move(projection),
            "perspective or orthographic; letter case is ignored. Without camera, perspective frames the level "
            "from three quarters and orthographic from overhead.") },
        { "fieldOfViewDegrees", described(std::move(fieldOfView),
            "Vertical field of view of a perspective image. With an automatically framed camera the default is the framed value.") },
        { "orthographicHeight", described(numeric(0.001, 1000000),
            "Height in level units that an orthographic image covers; required for orthographic and refused for perspective.") },
        { "camera", described(camera,
            "Explicit camera. Omit it to frame the level's drawn world surfaces automatically.") },
        { "fullbright", flag(false, "true draws textures at full brightness; false shades them as lighting says.") },
        { "uvDiagnostic", described(choice("oneOf", { type("boolean"), enumeration({ "none", "ruler", "asymmetric-f" }) }),
            "Draw a read-only UV diagnostic overlay on textured world surfaces: true/\"ruler\" draws the oriented ruler, "
            "\"asymmetric-f\" draws Cogking's 128x128 asymmetric 'F' + texel graduation overlay without mutating material bindings. Unavailable with indexed8bit.") },
        { "lighting", lightingSchema(
            "For software-v1, ambient (default) shades each sector by its ambient light. baked shades each corner by its stored light as the game "
            "combines it: max(sector extra light, min(1, corner light + face extra light)), interpolated across the face, "
            "light mode 0 at full light, JK reading one value per corner and MotS/IJIM RGB. A sector on a colormap other "
            "than the master is multiplied by that colormap's header tint, as the hardware renderer does; the tints are "
            "read from resourceArchives and reported in colormapTints. Things keep sector ambient light. For indexed8bit, baked is the default and the sector CMP maps source indices; fullbright alone bypasses mapping.") },
        { "cullBackFaces", flag(false, "true skips world faces whose normal points away from the camera.") },
        { "renderProfile", renderProfileSchema() },
        { "engineProfile", snapshotEngineSchema() },
        { "droidWorksEnhanced", droidWorksEnhancedSchema() },
        { "thingMode", thingModeSchema() },
        { "playerStarts", playerStartsSchema() },
        { "resourceArchives", archives() },
        { "fogJson", described(choice("oneOf", { text(1), type("object") }),
            "Optional OpenJedaii misc/fog.json path or inline document object to composite per-pixel depth fog over the software snapshot.") },
        { "fogLevelKey", described(text(1), "Optional JKL basename key inside fogJson.levels (defaults to level basename or sole entry).") },
        { "fogSector", described(numeric(-1, 2147483647, true), "Optional camera sector ID override for fogJson sector rules (defaults to containing sector).") },
        { "fogUnderwater", described(type("boolean"), "Optional underwater override for fogJson evaluation (defaults to camera sector SECF_Underwater flag).") }
    }, { "width", "height" }, false);
    allOf(result, bakedRefusesFullbright());
    allOf(result, indexedProfileRules());
    allOf(result, droidWorksEnhancedRules());
    auto diagnosticBoolOff = type("boolean");
    diagnosticBoolOff.set("const", Json::makeBool(false));
    auto diagnosticOff = choice("oneOf", { std::move(diagnosticBoolOff), constant("none") });
    allOf(result, condition(hasProperty("renderProfile", constant("indexed8bit")),
        propertyRule({{"uvDiagnostic", std::move(diagnosticOff)}})));
    Json orthographicRules = absent({ "fieldOfViewDegrees" });
    orthographicRules.set("required", strings({ "orthographicHeight" }));
    Json lens = condition(hasProperty("projection", pattern(orthographic)), std::move(orthographicRules));
    lens.set("else", absent({ "orthographicHeight" }));
    allOf(result, std::move(lens));
    result.set("$schema", Json::makeString(std::string(kDialect)));
    result.set("title", Json::makeString("RED snapshot request"));
    result.set("description", Json::makeString(
        "Shared snapshot and sed_snapshot request that renders a level to a new PNG with the built-in software "
        "renderer. schemaVersion remains optional. Unknown root and camera fields are ignored. Materials and the "
        "master colormap come from resourceArchives. Under software-v1 a face whose material is not found is drawn flat grey and "
        "counted in materialsMissing. indexed8bit refuses a missing MAT or CMP. The level path, output path and optional MCP operationId are outside this "
        "request."));
    result.set("x-runtimeConstraints", Json::makeString(std::string(
        "The CLI caps request JSON at 1 MiB. width x height may not exceed ") + kSnapshotPixelBudget
        + " pixels, and the camera position and target must differ; both are refused as usage errors. Without "
        "camera, a level with no drawn world surfaces is refused. At most 16 archives share a 512 MiB and "
        "100,000-entry budget; file readability and hash equality are runtime checks, and the CLI currently "
        "reports a nonempty malformed digest as a runtime hash conflict, not a schema error. static thingMode is "
        "limited to 512 distinct model/sprite references and 256,000,000 raster samples. Textures are drawn with the game's handedness: as stored where "
        "U x V points away from the viewer and mirrored left to right where it points at the viewer. The image "
        "shows world surfaces (and static Things when asked) under sector ambient or baked light; it is not engine "
        "evidence for dynamic lights, the 8-bit light tables, animation or gameplay. CLI paths retain ordinary filesystem semantics; "
        "MCP admits archives only inside its workspace or declared resource roots and restricts the output to "
        "its workspace. The destination must be a fresh file; create-only publication remains a runtime check."));
    return result;
}

Json overviewRequestSchema()
{
    Json framing = enumeration({ sed::level::kOverviewWren.data(), sed::level::kOverviewContain.data() });
    framing.set("default", Json::makeString(std::string(sed::level::kOverviewWren)));
    Json margin = numeric(0, sed::level::kOverviewMaximumMargin);
    margin.set("default", Json::makeNumber(sed::level::kOverviewDefaultMargin));
    Json result = object({
        { "schemaVersion", parseJson(R"({"type":"integer","const":1})") },
        { "view", described(enumeration({ sed::level::kOverviewOverhead.data(), sed::level::kOverviewThreeQuarter.data() }),
            "overhead is an orthographic plan with north (+Y) up and east (+X) right; threequarter is a perspective view from the south-east, above.") },
        { "cutHeight", described(type("number"),
            "Overhead only. Show geometry at or below this world Z coordinate, within the drawn world surface bounds. The replay camera carries the resulting nearPlane.") },
        { "framing", described(std::move(framing),
            "wren places the camera at a fixed distance, three quarters of the bounding-box diagonal, and may crop near corners; contain backs off until every corner of the bounding box is inside the margin. Both give the same overhead plan.") },
        { "width", described(numeric(1, kInt32Maximum, true), "Image width in pixels the camera is fitted to.") },
        { "height", described(numeric(1, kInt32Maximum, true), "Image height in pixels the camera is fitted to.") },
        { "margin", described(std::move(margin), "Empty border on each side as a fraction of the image.") },
        { "fullbright", flag(false, "Copied into snapshotRequest and used when output is rendered.") },
        { "lighting", lightingSchema("software-v1 defaults to ambient; indexed8bit defaults to baked. With indexed8bit fullbright, omit lighting.") },
        { "cullBackFaces", flag(true, "Copied into snapshotRequest and used when output is rendered.") },
        { "renderProfile", renderProfileSchema() },
        { "engineProfile", snapshotEngineSchema() },
        { "droidWorksEnhanced", droidWorksEnhancedSchema() },
        { "thingMode", thingModeSchema() },
        { "playerStarts", playerStartsSchema() },
        { "resourceArchives", described(Json::makeObject(),
            "Captured archives for materials and static Things. Read, and held to the archive-list rules, only when output is given.") },
        { "output", described(type("string"),
            "Path of a new PNG. When present the framed camera is rendered as snapshot would render snapshotRequest; without it nothing is drawn or written.") }
    }, { "view", "width", "height" }, false);
    allOf(result, condition(required({ "cutHeight" }), propertyRule({ { "view", constant("overhead") } })));
    // A rendered overview allocates the image, so it takes snapshot's upper
    // limits; framing alone does not.
    Json side = type("integer");
    side.set("maximum", Json::makeNumber(kSnapshotMaximumSide));
    allOf(result, condition(required({ "output" }),
        propertyRule({ { "width", side }, { "height", side }, { "resourceArchives", archives() } })));
    const auto replaySide = numeric(kSnapshotMinimumSide, kSnapshotMaximumSide, true);
    auto replayLimits = propertyRule({{"width", replaySide}, {"height", replaySide}});
    replayLimits.set("x-maxPixels", Json::makeNumber(2097152));
    allOf(result, condition(hasProperty("renderProfile", constant("indexed8bit")), std::move(replayLimits)));
    allOf(result, bakedRefusesFullbright());
    allOf(result, indexedProfileRules());
    allOf(result, droidWorksEnhancedRules());
    result.set("$schema", Json::makeString(std::string(kDialect)));
    result.set("title", Json::makeString("RED overview request"));
    result.set("description", Json::makeString(
        "Shared overview and sed_overview request that fits a camera to the level's drawn world surfaces and "
        "returns it with a snapshotRequest for exact replay. schemaVersion remains optional. Unknown root fields "
        "are ignored. The level path and optional MCP operationId are outside this request."));
    result.set("x-runtimeConstraints", Json::makeString(std::string(
        "The CLI caps request JSON at 1 MiB. A level with no drawn world surfaces is refused. With output, "
        "width and height are at most 2048 and width x height at most ") + kSnapshotPixelBudget
        + " pixels (a usage error otherwise), the archive-list rules of the snapshot request apply, and the "
        "destination must be a fresh file. Indexed8bit requires replayable dimensions with or without output: 64..2048 per side and width x height <= 2097152. With software-v1 an image narrower or lower than 64 pixels can be rendered here, but "
        "its snapshotRequest is then outside what snapshot accepts. Without output software-v1 frames any positive size "
        "and resourceArchives is copied, unread, into snapshotRequest for static Things, baked light, indexed previews or cutHeight. CLI paths retain "
        "ordinary filesystem semantics; MCP restricts output to its workspace and admits archives only inside "
        "its workspace or declared resource roots. The framing uses world surfaces only, not Thing bounds."));
    return result;
}

Json packageRequestSchema()
{
    // These are the legacy package parser's request shapes, not the newer
    // dependency inspector or the GUI's narrower admission policy. In
    // particular the primary key shadows fileName without reading it.
    const auto aliasRules = [](Json& result, const char* primary)
    {
        allOf(result, atLeastOne({ primary, "fileName" }));
        allOf(result, condition(absent({ primary }), propertyRule({ { "fileName", text() } })));
    };
    Json archive = object({
        { "path", described(text(), "Filesystem archive path; takes precedence over fileName in the CLI parser.") },
        { "fileName", described(Json::makeObject(), "Legacy filesystem-path alias, read as a string only when path is absent. MCP admits both supplied path fields independently.") },
        { "sha256", described(hash(), "Required SHA-256 of the raw captured archive file; hexadecimal case is ignored.") }
    }, { "sha256" }, false);
    aliasRules(archive, "path");
    Json extra = object({
        { "name", described(text(), "Logical resource name; takes precedence over fileName. This is not a filesystem path.") },
        { "fileName", described(Json::makeObject(), "Legacy logical-name alias, read as a string only when name is absent.") },
        { "folder", described(text(1), "Nonempty logical destination folder, such as mat or cog; not a loose filesystem search directory.") }
    }, { "folder" }, false);
    aliasRules(extra, "name");

    const sed::level::PackageOptions defaults;
    const auto sizeOption = [](std::size_t fallback, const char* description)
    {
        Json result = type("integer");
        result.set("minimum", Json::makeNumber(0));
        // packageOptSize checks the decoded number against 2^size_t_bits
        // before narrowing. A rounded SIZE_MAX double is not an inclusive bound.
        result.set("exclusiveMaximum", Json::makeNumber(std::ldexp(1.0, std::numeric_limits<std::size_t>::digits)));
        result.set("default", Json::makeNumber(static_cast<double>(fallback)));
        return described(std::move(result), description);
    };
    Json allow = type("boolean");
    allow.set("default", Json::makeBool(defaults.allowUnverifiedReferences));
    Json options = object({
        { "maxNodes", sizeOption(defaults.maxNodes, "Counts the generated episode, level and distinct resources, including stock omissions. Values below two yield a blocked plan.") },
        { "maxEdges", sizeOption(defaults.maxEdges, "Maximum examined reference occurrences; zero admits no resource edge.") },
        { "maxDepth", sizeOption(defaults.maxDepth, "Maximum resource depth; zero adds no depth restriction.") },
        { "maxPackageBytes", sizeOption(defaults.maxPackageBytes, "Maximum output archive bytes; zero cannot produce a buildable package.") },
        { "allowUnverifiedReferences", described(std::move(allow), "Downgrades supported missing-reference errors to warnings; does not waive invalid paths, collisions or work budgets and never certifies runtime closure.") }
    }, {}, false);
    Json episodeType = signedIndex();
    episodeType.set("default", Json::makeNumber(1));
    Json episode = object({
        { "episodeTitle", described(pattern(R"(^(?!.*["#])[ -~]+$)", 1, 80), "1 to 80 printable ASCII characters, excluding quote and #.") },
        { "levelFileName", described(pattern(R"(^[^/\\]*\.[jJ][kK][lL]$)"), "Plain JKL filename inside the package; defaults to the source file basename. Physical GOB entry admission is checked at runtime.") },
        { "episodeType", std::move(episodeType) }
    }, { "episodeTitle" }, false);
    Json extension = pattern(R"(^\.[gG](?:[oO][bB]|[oO][oO])$)");
    extension.set("default", Json::makeString(".gob"));
    Json result = object({
        { "schemaVersion", parseJson(R"({"type":"integer","const":1})") },
        { "inputSha256", described(hash(), "Optional raw JKL SHA-256. Supply it to bind the request to the reviewed source bytes; hexadecimal case is ignored.") },
        { "archives", described(array(std::move(archive)), "Ordered hash-bound resource archives; an omitted or empty array is valid. Searched before stockArchives.") },
        { "stockArchives", described(array(text()), "Ordered filesystem path strings, not hash-bound objects. Resolved stock entries are omitted from output while their dependencies are inspected.") },
        { "extraResources", array(std::move(extra)) },
        { "options", std::move(options) },
        { "episode", std::move(episode) },
        { "archiveExtension", std::move(extension) },
        { "engineProfile", described(enumeration({ "retail-jk", "retail-mots", "retail", "openjedaii", "openjkdf2-mots-fixes", "openjkdf2", "mots-fixes", "jkweb" }), "Optional target engine profile for profile-aware packaging checks; omitted keeps retail defaults.") },
        { "outputBasename", described(text(), "Optional intended archive basename (without extension) validated against target profile naming rules.") }
    }, { "episode" }, false);
    result.set("$schema", Json::makeString(std::string(kDialect)));
    result.set("title", Json::makeString("RED package plan/apply request"));
    result.set("description", Json::makeString(
        "Shared JSON request for package-plan and package-apply over an explicit saved .jkl. Planning writes nothing. "
        "Apply additionally requires a new output path, expected output SHA-256 and expected manifest SHA-256 as CLI arguments "
        "or MCP wrapper fields. Legacy unknown fields and optional source hashes remain accepted."));
    result.set("x-runtimeConstraints", Json::makeString(
        "Requests are capped at 1 MiB and JKL source files at 128 MiB. Captured archives share 512 MiB of raw bytes "
        "and 100000 physical entries; materialized archive payloads share a further 512 MiB cap. These byte/entry "
        "budgets do not impose the GUI's archive-count limit. Options must be finite representable size_t integers "
        "after JSON number decoding; the exclusive schema bound reflects this build's size_t width. Source/archive "
        "hash equality, file readability, physical runtime entry names, resource resolution, destination collisions, "
        "source revalidation and graph/output budgets remain runtime checks. MCP requires nonempty path "
        "strings inside its workspace or declared resource roots, checks every supplied path/fileName alias and stock "
        "path independently (including shadowed aliases), and restricts output to its workspace. CLI paths retain "
        "ordinary filesystem semantics. Apply refuses existing outputs and mismatched reviewed output/manifest "
        "hashes. A schema-valid request can produce a blocked plan; inspect canBuild, issues, stockOmissions and "
        "unverifiedScopes. Manifest hashes identify normalized inputs/decisions, not raw archive file hashes. "
        "runtimeClosureVerified remains false; successful packaging does not prove JKL validity or gameplay."));
    return result;
}

Json patchRequestSchema()
{
    Json choices = Json::makeArray();
    for ( const auto& entry : operations() )
    {
        choices.array.push_back(entry.schema);
    }
    Json item = Json::makeObject();
    item.set("oneOf", std::move(choices));
    Json result = object({
        { "schemaVersion", parseJson(R"({"type":"integer","const":1})") },
        { "inputSha256", hash() }, { "sourceRevision", hash() },
        { "operations", array(std::move(item), 1, 1000) },
        { "resourceArchives", archives() }, { "templateSource", boundFile(true) },
        { "resolveExportDependencies", type("boolean") }, { "dropUnplacedTemplates", type("boolean") },
        { "outputFormat", enumeration({ "jkl", "jed" }) },
        { "expectedScriptSha256", hash() }, { "scriptSha256", hash() }, { "cogSchemaSha256Hex", hash() }
    }, { "operations" }, false);
    result.set("$schema", Json::makeString(std::string(kDialect)));
    result.set("title", Json::makeString("RED level patch request"));
    result.set("description", Json::makeString(
        "Request for plan/apply. Source hashes and schemaVersion remain optional for legacy compatibility; supply source bindings for reviewed edits. Unknown root fields remain accepted. This schema describes supported field shapes; geometry, resources, script types, source identity and cross-field arithmetic remain runtime checks."));
    const auto needsRootField = [&](const Names operationNames, const char* fieldName,
        const bool allowOperationOverride)
    {
        Json operation = propertyRule({ { "op", enumeration(operationNames) } });
        operation.set("required", strings({ "op" }));
        if ( allowOperationOverride )
        {
            allOf(operation, absent({ fieldName }));
        }
        Json list = type("array");
        list.set("contains", std::move(operation));
        allOf(result, condition(propertyRule({ { "operations", std::move(list) } }), required({ fieldName })));
    };
    needsRootField({ "importTemplates" }, "templateSource", true);
    needsRootField({ "panelSwitch" }, "resourceArchives", false);
    needsRootField({ "addCog", "rebindCogReference", "setCogValue", "makeDoor", "doorAssistant", "elevatorAssistant",
                       "switchAssistant" }, "resourceArchives", true);
    needsRootField({ "bindThingArchitecture", "rebindThingArchitecture", "bakeThingArchitecture" },
        "resourceArchives", false);
    Json exportEnabled = propertyRule({ { "resolveExportDependencies",
        parseJson(R"({"type":"boolean","const":true})") } });
    exportEnabled.set("required", strings({ "resolveExportDependencies" }));
    allOf(result, condition(std::move(exportEnabled), required({ "resourceArchives" })));
    result.set("x-operationCount", Json::makeNumber(static_cast<double>(operations().size())));
    result.set("x-runtimeConstraints", Json::makeString(
        "resourceArchives/templateSource and script hashes are consumed only by operations/export paths that need them; resource closure, precedence aliases and exact digest matches are checked then. importTemplates needs operation/root templateSource. COG operations and makeDoor need operation/root resourceArchives; ARCH uses patch-root archives. resolveExportDependencies defaults true for non-native output with root archives; explicit true requires archives and a text output container."));
    return result;
}

Json cmpCreateRequestSchema()
{
    const Json file = object({
        { "path", described(text(1), "Nonempty filesystem path to the captured master CMP.") },
        { "sha256", described(hash(), "Required raw-file SHA-256; hexadecimal case is ignored and equality is checked at runtime.") },
        { "name", described(Json::makeObject(), "Legacy ignored metadata; any JSON value remains accepted.") }
    }, { "path", "sha256" });
    Json result = object({
        { "schemaVersion", parseJson(R"({"type":"integer","const":1})") },
        { "master", described(file, "The level's master colormap (World Colormap 0, usually dflt.cmp): its palette is kept and its light tables are tinted.") },
        { "tint", described(tuple(numeric(0, 4), 3),
            "Red, green and blue multipliers. Each lit master colour is multiplied by them and mapped to the nearest palette colour; "
            "the header keeps them for the hardware renderer. The stock red maps use [1, 0.2, 0.2].") }
    }, { "master", "tint" });
    result.set("$schema", Json::makeString(std::string(kDialect)));
    result.set("title", Json::makeString("RED tinted colormap request"));
    result.set("description", Json::makeString(
        "Shared cmp-create and sed_cmp_create request for a new tinted CMP made from a master, for a sector's colormap. "
        "schemaVersion remains optional. Root and captured-file unknown fields are refused. The output path and "
        "optional MCP operationId are outside this request."));
    result.set("x-runtimeConstraints", Json::makeString(
        "The CLI caps request JSON at 1 MiB and the master at 1 MiB. File readability, actual hash equality and a "
        "complete master (header, palette and 64 light tables) are runtime checks; a master without light tables is "
        "an input error. The output carries the master's transparency table when the master has one. CLI paths retain ordinary "
        "filesystem semantics; MCP admits the master only inside its workspace or declared resource roots and restricts "
        "output to its workspace. The destination must be a fresh .cmp. A schema-valid request does not qualify how "
        "either renderer will look; compare in the game."));
    return result;
}

Json cmpMasterCreateRequestSchema()
{
    const Json file = object({
        { "path", described(text(1), "Nonempty filesystem path to the captured file.") },
        { "sha256", described(hash(), "Required raw-file SHA-256; hexadecimal case is ignored and equality is checked at runtime.") },
        { "name", described(Json::makeObject(), "Legacy ignored metadata; any JSON value remains accepted.") }
    }, { "path", "sha256" });
    const Json rgb = described(tuple(numeric(0, 255, true), 3), "Red, green and blue, 0 to 255.");
    const Json fullbright = flag(false, "true keeps the colour at full brightness at every light level, like the stock emissive entries (8-bit lamps).");
    Json filesList = type("array");
    filesList.set("items", file);
    filesList.set("maxItems", Json::makeNumber(64));
    Json archiveList = type("array");
    archiveList.set("items", file);
    archiveList.set("maxItems", Json::makeNumber(16));
    Json colorList = type("array");
    colorList.set("items", object({ { "rgb", rgb }, { "fullbright", fullbright } }, { "rgb" }));
    colorList.set("maxItems", Json::makeNumber(255));
    Json rampList = type("array");
    rampList.set("items", object({ { "rgb", described(tuple(numeric(0, 255, true), 3), "The brightest colour of the ramp.") },
        { "steps", described(numeric(2, 63, true), "Colours from rgb/steps to rgb, evenly spaced in brightness.") },
        { "fullbright", fullbright } }, { "rgb", "steps" }));
    rampList.set("maxItems", Json::makeNumber(63));
    Json result = object({
        { "schemaVersion", parseJson(R"({"type":"integer","const":1})") },
        { "master", described(file, "The master colormap to start from (usually dflt.cmp). Its shared slots, header and every untouched table entry are kept.") },
        { "colors", described(colorList, "Colours to add, in slot order.") },
        { "ramps", described(rampList, "Brightness ramps to add after colors, each darkest first.") },
        { "slots", described(tuple(numeric(0, 255, true), 2),
            "First and last candidate slot, inclusive. Default [192, 254]: the slots the stock level masters give each level its own colours in, and dflt.cmp leaves magenta.") },
        { "protectMaterials", described(filesList, "Captured MATs whose palette indices must keep their colour: the level's own 8-bit MATs.") },
        { "protectArchives", described(archiveList, "Captured archives; every MAT inside is protected as above.") }
    }, { "master" });
    result.set("$schema", Json::makeString(std::string(kDialect)));
    result.set("title", Json::makeString("RED master colormap request"));
    result.set("description", Json::makeString(
        "Shared cmp-master-create and sed_cmp_master_create request for a level master colormap with new colours. "
        "At least one colour or ramp is required. schemaVersion remains optional. Root and captured-file unknown fields are "
        "refused. The output path and optional MCP operationId are outside this request."));
    result.set("x-runtimeConstraints", Json::makeString(
        "The CLI caps request JSON at 1 MiB, the master at 1 MiB and each protected MAT at 16 MiB. File readability, hash "
        "equality, a complete master and readable protected MATs are runtime checks. A slot a protected MAT draws, or one the "
        "master keeps fullbright, is passed over and reported; fewer usable slots than colours is an input error. Stock "
        "static.jkl resources draw none of 192-254; textures borrowed from a stock level were made for that level's own "
        "master and should be protected if the level uses them. 8-bit MATs must be made against the new master to use its "
        "colours. The destination must be a fresh .cmp. Compare both renderers in the game."));
    return result;
}

Json cogLinksRequestSchema()
{
    const auto archive = object({ { "path", dependencyPathSchema() }, { "sha256", hash() } }, { "path", "sha256" });
    auto result = object({ { "schemaVersion", numeric(1, 1, true) }, { "inputSha256", hash() },
        { "resourceArchives", array(archive, 1, 16) }, { "offset", index() },
        { "limit", numeric(1, 256, true) } }, { "schemaVersion", "inputSha256", "resourceArchives" });
    result.set("$schema", Json::makeString(std::string(kDialect)));
    result.set("title", Json::makeString("RED placed COG link audit"));
    auto& properties = result.object.at("properties");
    properties.object.at("offset").set("default", Json::makeNumber(0));
    properties.object.at("limit").set("default", Json::makeNumber(128));
    result.set("x-runtimeConstraints", Json::makeString(
        "All captures must match their SHA-256. Supply a saved JKL or an Indy NDY (VERSION 2 or 3). "
        "Limits apply to the complete decoded placement list. Offset and limit select detail only. "
        "Runtime message delivery remains unverified."));
    return result;
}

Json cogRunRequestSchema()
{
    const Json file = object({
        { "path", described(text(1), "Nonempty filesystem path.") },
        { "sha256", described(hash(), "Required raw-file SHA-256; checked at runtime.") }
    }, { "path", "sha256" });
    Json bindingValue = Json::makeObject();
    {
        Json any = Json::makeArray();
        any.array.push_back(type("number"));
        any.array.push_back(type("string"));
        bindingValue.set("anyOf", std::move(any));
    }
    Json bindings = type("object");
    bindings.set("additionalProperties", described(std::move(bindingValue),
        "A thing, sector or surface index (surfaces numbered sector by sector), a number, \"(x/y/z)\" for a vector, or a resource name."));
    const Json cog = object({
        { "script", described(file, "The .cog script.") },
        { "placedCog", described(numeric(0, 1.0e6, true), "Take the bindings of this placed COG in 'level'.") },
        { "bindings", described(std::move(bindings), "Symbol values; these override placedCog's.") }
    }, { "script" });
    const Json ref = object({
        { "thing", numeric(0, 1.0e6, true) },
        { "sector", numeric(0, 1.0e6, true) },
        { "surface", numeric(0, 1.0e7, true) }
    });
    const Json damage = object({
        { "thing", numeric(0, 1.0e6, true) },
        { "amount", numeric() },
        { "type", described(numeric(0, 1.0e6, true), "Damage type flags; 1 (impact) when omitted.") }
    }, { "thing", "amount" });
    const Json event = object({
        { "at", described(numeric(0, 3600), "Seconds on the simulated clock.") },
        { "activate", described(ref, "The player activates a thing or surface: 'activated' to the scripts linked to it.") },
        { "enter", described(ref, "The player enters a sector or touches a surface: 'entered'.") },
        { "cross", described(ref, "The player crosses an adjoin surface: 'crossed'.") },
        { "damage", described(damage, "The player damages a thing: 'damaged', then 'killed' if its health runs out.") },
        { "message", described(text(1), "A message name sent to one script.") },
        { "cog", described(numeric(0, 1.0e6, true), "With 'message': the script, by its position in 'cogs'.") },
        { "params", described(array(type("number"), 0, 4), "With 'message': GetParam(0..3).") }
    }, { "at" });
    Json target = enumeration({ "jk", "mots" });
    target.set("default", Json::makeString("jk"));
    Json duration = numeric(0, 3600);
    duration.set("default", Json::makeNumber(10));
    Json step = numeric(0.001, 1);
    step.set("default", Json::makeNumber(0.01));
    Json budget = numeric(100, 1.0e8, true);
    budget.set("default", Json::makeNumber(200000));
    Json result = object({
        { "schemaVersion", parseJson(R"({"type":"integer","const":1})") },
        { "target", std::move(target) },
        { "level", described(file, "A .jkl whose things, path frames, sectors and surfaces make the world; optional.") },
        { "cogs", described(array(cog, 1, 256), "Scripts in the order they start; a cog symbol's value is a position here.") },
        { "events", array(event, 0, 10000) },
        { "duration", described(std::move(duration), "Seconds to run in all.") },
        { "step", described(std::move(step), "Clock step in seconds.") },
        { "instructionBudget", described(std::move(budget), "Instructions a script may run without sleeping before it is stopped as a runaway.") }
    }, { "cogs" });
    result.set("$schema", Json::makeString(std::string(kDialect)));
    result.set("title", Json::makeString("RED COG run request"));
    result.set("description", Json::makeString(
        "Shared cog-run and sed_cog_run request. Each script is compiled for the target first; one that the game wouldn't "
        "load is reported and not run. Each event needs exactly one of activate, enter, cross, damage or message."));
    result.set("x-runtimeConstraints", Json::makeString(
        "A stand-in, not the engine: no physics, collision, AI, weapons or multiplayer. Things move along their path frames "
        "at the speed a script asks and send 'arrived'. Unsimulated verbs take their arguments, leave 0 and are logged."));
    return result;
}

Json modelNativeInspectQuerySchema()
{
    auto offset = numeric(0, 262144, true);
    offset.set("default", Json::makeNumber(0));
    auto limit = numeric(1, 128, true);
    limit.set("default", Json::makeNumber(64));
    auto result = choice("oneOf", {
        object({ { "collection", enumeration({ "meshes", "materials" }) }, { "offset", offset }, { "limit", limit } }, { "collection" }),
        object({ { "collection", enumeration({ "vertices", "textureVertices" }) }, { "offset", offset }, { "limit", limit },
            { "geoset", numeric(0, 31, true) }, { "sourceMesh", numeric(0, 4095, true) } },
            { "collection", "geoset", "sourceMesh" }) });
    result.set("$schema", Json::makeString(std::string(kDialect)));
    return result;
}

Json modelNativeRequestSchema()
{
    const auto geoset = numeric(0, 31, true);
    const auto mesh = numeric(0, 4095, true);
    // Half the smallest subnormal rounds to zero (ties to even).
    const double halfUnit = static_cast<double>(std::numeric_limits<float>::denorm_min()) / 2;
    auto positiveUv = numeric(0, kFloat);
    positiveUv.set("exclusiveMinimum", Json::makeNumber(halfUnit));
    auto negativeUv = numeric(-kFloat, 0);
    negativeUv.set("exclusiveMaximum", Json::makeNumber(-halfUnit));
    const auto uv = choice("anyOf", { numeric(0, 0), positiveUv, negativeUv });
    const auto setUv = object({ { "op", constant("setTextureVertex") }, { "geoset", geoset }, { "sourceMesh", mesh },
        { "textureVertex", numeric(0, 262143, true) }, { "u", uv }, { "v", uv } },
        { "op", "geoset", "sourceMesh", "textureVertex", "u", "v" });
    const auto transform = object({ { "op", constant("transformMesh") }, { "geoset", geoset }, { "sourceMesh", mesh },
        { "scale", numeric(1e-6, 1e6) }, { "translation", coordinate() }, { "radiusPolicy", constant("preserve") } },
        { "op", "geoset", "sourceMesh", "scale", "translation", "radiusPolicy" });
    auto materialName = text(1);
    materialName.set("maxLength", Json::makeNumber(31));
    materialName.set("pattern", Json::makeString("^[!-\\x7e]*\\.[mM][aA][tT]$"));
    const auto rename = object({ { "op", constant("renameMaterial") }, { "material", numeric(0, 4095, true) },
        { "name", described(std::move(materialName), "The new MAT name: printable ASCII without spaces, ':' or '#', ending in .mat. "
            "Every face naming that table entry draws it; it may not repeat another entry's name.") } },
        { "op", "material", "name" });
    auto uvBatch = array(setUv, 1, 256);
    auto transformBatch = array(transform, 1, 256);
    auto renameBatch = array(rename, 1, 256);
    uvBatch.set("uniqueItems", Json::makeBool(true));
    transformBatch.set("uniqueItems", Json::makeBool(true));
    renameBatch.set("uniqueItems", Json::makeBool(true));
    auto result = object({ { "schemaVersion", numeric(1, 1, true) }, { "inputSha256", hash() },
        { "profile", constant("classic2.1") },
        { "operations", choice("oneOf", { uvBatch, transformBatch, renameBatch }) } },
        { "schemaVersion", "inputSha256", "profile", "operations" });
    result.set("$schema", Json::makeString(std::string(kDialect)));
    result.set("x-runtimeConstraints", Json::makeString(
        "The captured source must match inputSha256 and contain every addressed row or mesh. Addresses must be unique "
        "even when their operation values differ. Core geometry, preservation and output budgets apply."));
    return result;
}

Json mapRequirementsSchema()
{
    const auto nonempty = [](Json properties)
    {
        properties.set("minProperties", Json::makeNumber(1));
        return properties;
    };
    const auto mask = nonempty(object({ { "any", uint32() }, { "all", uint32() }, { "none", uint32() } }));
    const auto thingFilter = nonempty(object({ { "name", text(1, 127) }, { "templateName", text(1, 127) },
        { "layer", index() } }));
    const auto flagFilter = nonempty(object({ { "flags", mask }, { "layer", index() } }));
    const auto surfaceFilter = nonempty(object({ { "materialIndex", numeric(-1, kInt32Maximum, true) },
        { "layer", index() }, { "surfFlags", mask }, { "faceFlags", mask }, { "adjoinFlags", mask } }));
    const auto query = choice("oneOf", {
        object({ { "collection", constant("things") }, { "filter", thingFilter }, { "search", text(0, 127) } }, { "collection" }),
        object({ { "collection", enumeration({ "sectors", "lights" }) }, { "filter", flagFilter } }, { "collection" }),
        object({ { "collection", constant("surfaces") }, { "filter", surfaceFilter }, { "sector", index() } },
            { "collection", "sector" })
    });
    const auto expectation = choice("oneOf", {
        object({ { "exactly", index() } }, { "exactly" }),
        nonempty(object({ { "min", index() }, { "max", index() } }))
    });
    const auto check = object({ { "name", text(1, kMaxRequirementNameBytes) }, { "query", query },
        { "expect", expectation } }, { "name", "query", "expect" });
    Json result = object({ { "schemaVersion", parseJson(R"({"type":"integer","const":1})") },
        { "checks", array(check, 1, kMaxMapRequirements) }, { "maxWorkUnits", numeric(0, kMaxRequirementWorkUnits, true) } },
        { "schemaVersion", "checks" });
    result.set("$schema", Json::makeString(std::string(kDialect)));
    result.set("x-runtimeConstraints", Json::makeString(
        "Names are nonblank and unique by UTF-8 bytes. Text length limits are measured in bytes. "
        "min must not exceed max. Workbench checks collection predicates and the explicit sector against the level. "
        "The shared scan budget defaults to 4000000 candidate rows including reserved material lookups."));
    return result;
}

Json playerViewAuditRequestSchema()
{
    const auto templates = choice("oneOf", { text(1),
        object({ { "path", text(1) }, { "sha256", hash() } }, { "path", "sha256" }) });
    Json result = object({ { "schemaVersion", numeric(1, 1, true) }, { "inputSha256", hash() },
        { "resourceRoots", described(array(text(1)), "Folders with the level's 3DO models and MAT textures.") },
        { "gobs", described(array(text(1)),
            "GOB or GOO archives. The last one wins, so name the level's own after the stock ones.") },
        { "templateSource", described(templates, "Templates for a project that does not hold its own.") },
        { "alsoFrom", described(array(index(), 0, kMaxPlayerViewStarts),
            "Things to start from besides player starts, such as a teleporter's exit.") } });
    for ( const PlayerViewNumber& number : playerViewNumbers() )
    {
        Json rule = described(numeric(number.minimum, number.maximum, number.whole), number.description);
        if ( number.standard > 0.0 )
        {
            rule.set("default", Json::makeNumber(number.standard));
        }
        result.object.at("properties").set(number.name, std::move(rule));
    }
    result.set("$schema", Json::makeString(std::string(kDialect)));
    result.set("title", Json::makeString("RED player view audit request"));
    result.set("x-runtimeConstraints", Json::makeString(
        "alsoFrom entries must exist in the level. Without resourceRoots or gobs only rooms and pickups are checked. "
        "The check reads the stored level and never runs the game."));
    return result;
}

Json rideAuditRequestSchema()
{
    const auto list = [](const char* const description)
    {
        return described(array(index(), 1, kMaxRideRoutePoints), description);
    };
    const auto route = [](const char* const name, Json places)
    {
        return object({ { name, std::move(places) }, { "closed", described(type("boolean"),
            "Return from the last place to the first. Default true.") } }, { name });
    };
    const auto size = [](const double standard, const char* const description)
    {
        Json rule = described(numeric(kMinRideVehicleSize, kMaxRideVehicleSize), description);
        rule.set("default", Json::makeNumber(standard));
        return rule;
    };
    const sed::level::RideVehicle bike{};
    const auto templates = choice("oneOf", { text(1),
        object({ { "path", text(1) }, { "sha256", hash() } }, { "path", "sha256" }) });
    Json examples = described(numeric(1, kMaxRideExamples, true), "The most places listed for each finding.");
    examples.set("default", Json::makeNumber(static_cast<double>(sed::level::RideAuditOptions{}.maxExamples)));
    Json result = object({ { "schemaVersion", numeric(1, 1, true) }, { "inputSha256", hash() },
        { "route", described(choice("oneOf", {
            route("points", described(array(vector(-1.0e6, 1.0e6), 1, kMaxRideRoutePoints),
                "[x, y, z] a little above the road, in lap order.")),
            route("things", list("Things the lap passes, such as checkpoints.")),
            route("sectors", list("Rooms the lap passes. The ride aims for their centres.")) }),
            "The lap to ride. Without it the level is checked as a whole.") },
        { "vehicles", list("Things that are parked bikes. Without them, placed swp_ride.cog scripts name them.") },
        { "vehicle", described(object({
            { "halfWidth", size(bike.halfWidth, "Half the bike's width.") },
            { "nose", size(bike.nose, "Length ahead of the bike's centre.") },
            { "tail", size(bike.tail, "Length behind the bike's centre.") },
            { "headroom", size(bike.headroom, "Free height above the ground for the seated rider.") },
            { "stepUp", size(bike.stepUp, "The highest ledge the bike climbs.") },
            { "mountTolerance", size(bike.mountTolerance, "How much higher or lower than its rider a parked bike may be.") } }),
            "Sizes in game units. The defaults are those of RED's bikes.") },
        { "maxExamples", std::move(examples) },
        { "resourceRoots", described(array(text(1)), "Folders with the game's files, for jkl/static.jkl.") },
        { "gobs", described(array(text(1)), "GOB or GOO archives with the game's files. The last one wins.") },
        { "templateSource", described(templates, "A template file for Things that the level does not describe.") } });
    result.set("$schema", Json::makeString(std::string(kDialect)));
    result.set("title", Json::makeString("RED ride check request"));
    result.set("x-runtimeConstraints", Json::makeString(
        "Things and rooms must exist in the level. Without resourceRoots, gobs or templateSource, templates that the level "
        "does not describe are listed as not checked. The check reads the stored level and never runs the game."));
    return result;
}

Json levelFogFieldsSchema(std::initializer_list<std::pair<const char*, Json>> more = {})
{
    Json result = object({
        { "enabled", described(type("boolean"), "False turns fog off here. True is needed to bring fog back where the level's own fog is off.") },
        { "mode", described(enumeration({ "linear", "exp2", "off" }), "linear rises evenly from start to end; exp2 thickens by density.") },
        { "radial", described(type("boolean"), "True measures distance from the eye; false measures depth along the view.") },
        { "color", described(tuple(numeric(0, 255), 3),
            "Three numbers. One above 1 puts all three on the 0 to 255 scale, as in the engine; otherwise each is 0 to 1.") },
        { "start", described(numeric(-10000, 10000), "Distance where fog begins, in JKU. Negative gives haze at the eye.") },
        { "end", described(numeric(0.001, 10000), "Distance where linear fog is complete. Must be past start.") },
        { "density", described(numeric(0, 10), "Thickness of exp2 fog.") },
        { "maxOpacity", described(numeric(0, 1), "Most of a surface's colour the fog may replace.") },
        { "skyFogFactor", described(numeric(0, 1), "Share of the fog colour blended into sky surfaces and sky materials.") },
        { "emissiveAttenuation", described(numeric(0, 1), "Share of glow removed at full fog.") },
        { "transitionSec", described(numeric(0, 10), "Seconds to blend most of the way to this fog. 0 jumps.") } });
    for ( const auto& [name, schema] : more )
    {
        result.object.at("properties").set(name, schema);
    }
    return result;
}

Json levelFogNameSchema()
{
    return described(pattern(R"(^(?!.*[/\\])[!-~]+\.[jJ][kK][lL]$)", 5, 127),
        "The JKL file name the engine loads the level as. Leave it out to use the input file's name with .jkl.");
}

Json levelFogCheckRequestSchema()
{
    Json probe = object({ { "sector", index() }, { "z", numeric(-1000000, 1000000) }, { "position", coordinate() },
        { "underwater", type("boolean") } });
    probe.set("oneOf", choice("oneOf", { required({ "sector" }), required({ "position" }) }).object.at("oneOf"));
    Json result = object({ { "schemaVersion", numeric(1, 1, true) }, { "inputSha256", hash() },
        { "sourceRevision", hash() }, { "levelName", levelFogNameSchema() },
        { "probes", described(array(std::move(probe), 0, kMaxLevelFogProbes),
            "Places to report the fog at: a sector (at the height of its middle, or at z) or a position.") },
        { "distances", described(array(numeric(0, 10000), 1, 32), "Distances for each probe's fog curve, in JKU.") },
        { "limit", described(numeric(1, 1000, true), "Most rows in any one list. Counts are always complete.") } });
    result.object.at("properties").object.at("limit").set("default", Json::makeNumber(20));
    result.set("$schema", Json::makeString(std::string(kDialect)));
    result.set("title", Json::makeString("RED fog-check request"));
    result.set("x-runtimeConstraints", Json::makeString(
        "A probe needs a sector of the level or a position inside one, and the file must give the level fog. "
        "The check reads the level and the file by the engine's rules and never runs the game."));
    return result;
}

Json levelFogProfileRequestSchema()
{
    Json zone = levelFogFieldsSchema({ { "minZ", numeric(-1000000, 1000000) }, { "maxZ", numeric(-1000000, 1000000) } });
    zone.set("anyOf", choice("anyOf", { required({ "minZ" }), required({ "maxZ" }) }).object.at("anyOf"));
    Json group = levelFogFieldsSchema({ { "sectors", described(array(index(), 1), "Sector numbers, from 0.") },
        { "layer", described(text(1), "An editor layer: every sector on it.") } });
    group.set("oneOf", choice("oneOf", { required({ "sectors" }), required({ "layer" }) }).object.at("oneOf"));
    Json result = object({ { "schemaVersion", numeric(1, 1, true) }, { "inputSha256", hash() },
        { "sourceRevision", hash() }, { "levelName", levelFogNameSchema() },
        { "fog", described(levelFogFieldsSchema(), "The level's own fog. Fields left out take the engine's defaults.") },
        { "underwater", described(levelFogFieldsSchema(), "Fields applied while the camera is in an underwater sector.") },
        { "heightZones", described(array(std::move(zone), 0, kMaxLevelFogGroups),
            "Fields applied while the camera's Z is from minZ to maxZ, in order.") },
        { "sectorGroups", described(array(std::move(group), 0, kMaxLevelFogGroups),
            "Fields applied while the camera is in one of the group's sectors.") },
        { "skyMaterials", described(array(resourceName(true), 0, kMaxLevelFogGroups),
            "MAT files of model skies: they take skyFogFactor instead of distance fog.") },
        { "excludeMaterials", described(array(resourceName(true), 0, kMaxLevelFogGroups), "MAT files the fog leaves alone.") },
        { "mergeFrom", described(text(1), "An existing fog.json to keep the other levels of.") },
        { "mergeFromSha256", hash() },
        { "limit", described(numeric(1, 1000, true), "Most rows in any one list of the plan. Counts are always complete.") } },
        { "fog" });
    result.object.at("properties").object.at("limit").set("default", Json::makeNumber(20));
    result.set("$schema", Json::makeString(std::string(kDialect)));
    result.set("title", Json::makeString("RED fog-profile request"));
    result.set("x-runtimeConstraints", Json::makeString(
        "end must be past start for linear fog, also after an override; exp2 fog needs a density above 0; a sector "
        "belongs to one group at most and must exist; an override cannot bring fog on where the level's own fog is "
        "off without enabled true and a mode; a material is in one list only; mergeFromSha256 needs mergeFrom. "
        "The plan is a reading by the engine's rules and never runs the game."));
    return result;
}

Json focusedSchema(const std::string& topic)
{
    if ( topic == "campaign-check" )
    {
        return campaignCheckSchema();
    }
    if ( topic == "map-requirements" )
    {
        return mapRequirementsSchema();
    }
    if ( topic == "player-view-audit" )
    {
        return playerViewAuditRequestSchema();
    }
    if ( topic == "ride-audit" )
    {
        return rideAuditRequestSchema();
    }
    if ( topic == "fog-check" )
    {
        return levelFogCheckRequestSchema();
    }
    if ( topic == "fog-profile" )
    {
        return levelFogProfileRequestSchema();
    }
    if ( topic == "engine-budget-audit" )
    {
        return engineBudgetRequestSchema();
    }
    if ( topic == "jkweb-bundle" )
    {
        return jkWebBundleRequestSchema();
    }
    if ( topic == "coop-audit" )
    {
        return coopAuditRequestSchema();
    }
    if ( topic == "mp-flow-audit" )
    {
        return mpFlowAuditRequestSchema();
    }
    if ( topic == "openjkdf2-verify-plan" )
    {
        return openJkdf2VerifyPlanRequestSchema();
    }
    if ( topic == "bake-lightmap-mat" )
    {
        return bakeLightmapMatRequestSchema();
    }
    if ( topic == "arch-bake" )
    {
        return archBakeRequestSchema();
    }
    if ( topic == "model-native" )
    {
        return modelNativeRequestSchema();
    }
    if ( topic == "model-native-inspect" )
    {
        return modelNativeInspectQuerySchema();
    }
    if ( topic == "mat-create" )
    {
        return matCreateRequestSchema();
    }
    if ( topic == "fog-author" )
    {
        return fogAuthorRequestSchema();
    }
    if ( topic == "jkgm-pbr" )
    {
        return jkgmPbrRequestSchema();
    }
    if ( topic == "cmp-create" )
    {
        return cmpCreateRequestSchema();
    }
    if ( topic == "cmp-master-create" )
    {
        return cmpMasterCreateRequestSchema();
    }
    if ( topic == "jo-ja-inspect" ) return joJaInspectSchema();
    if ( topic == "jo-ja-plan" || topic == "jo-ja-apply" ) return joJaRequestSchema();
    if ( topic == "model-import" )
    {
        return modelImportRequestSchema();
    }
    if ( topic == "archive-create" )
    {
        return archiveCreateRequestSchema();
    }
    if ( topic == "snapshot" )
    {
        return snapshotRequestSchema();
    }
    if ( topic == "overview" )
    {
        return overviewRequestSchema();
    }
    if ( topic == "package-plan" || topic == "package-apply" )
    {
        return packageRequestSchema();
    }
    if ( topic == "cog-links" )
    {
        return cogLinksRequestSchema();
    }
    if ( topic == "dependencies" )
    {
        return dependencyRequestSchema();
    }
    if ( topic == "cog-run" )
    {
        return cogRunRequestSchema();
    }
    if ( topic == "patch" )
    {
        return patchRequestSchema();
    }
    if ( topic == "commands" )
    {
        Json result = type("string");
        Json names = Json::makeArray();
        Json catalog = Json::makeArray();
        for ( const auto& command : agentCommandDescriptors() )
        {
            names.array.push_back(Json::makeString(std::string(command.name)));
            Json row = Json::makeObject();
            row.set("name", Json::makeString(std::string(command.name)));
            row.set("usage", Json::makeString(std::string(command.usage)));
            row.set("description", Json::makeString(std::string(command.description)));
            catalog.array.push_back(std::move(row));
        }
        result.set("$schema", Json::makeString(std::string(kDialect)));
        result.set("title", Json::makeString("RED CLI command name"));
        result.set("enum", std::move(names));
        result.set("x-commandCount", Json::makeNumber(static_cast<double>(agentCommandDescriptors().size())));
        result.set("x-commands", std::move(catalog));
        result.set("description", Json::makeString("CLI command names with exact positional usage. Command body domains retain their individual runtime contracts."));
        return result;
    }
    return patchOperationSchema(topic);
}
} // namespace sed_agent
