// What a .sed project stores and a JKL cannot: spotlights, selection sets, linked prefabs and the
// rest of the lcog/lmet/wmet sections. These tests pin three promises the agent makes about them:
// a JKL patch that sets one says the output does not hold it; a .sed that holds one stays editable
// patch after patch; and a query shows what was set.
#include "../agent_workspace.hpp"

#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace
{
namespace fs = std::filesystem;
using sed_agent::Json;
int failures = 0;
int requestNumber = 0;

void check(const bool condition, const std::string& message)
{
    if ( !condition )
    {
        ++failures;
        std::cerr << "FAIL: " << message << '\n';
    }
}

fs::path writeJson(const fs::path& root, const std::string& text)
{
    const auto path = root / ("request-" + std::to_string(++requestNumber) + ".json");
    std::ofstream output(path, std::ios::binary);
    output << text;
    if ( !output )
    {
        throw std::runtime_error("cannot write a request");
    }
    return path;
}

// Plans and applies one patch; returns the plan receipt.
Json apply(const fs::path& root, const fs::path& source, const fs::path& output, const std::string& operations)
{
    const auto patch = writeJson(root, "{\"schemaVersion\":1,\"operations\":[" + operations + "]}");
    const Json planned = sed_agent::runCommand("plan", { source.string(), patch.string() });
    const Json* hash = planned.find("outputSha256");
    check(hash && hash->type == Json::Type::String, "plan provides an output hash");
    if ( hash )
    {
        (void)sed_agent::runCommand("apply", { source.string(), patch.string(), output.string(), hash->str });
        check(fs::exists(output), "apply wrote " + output.filename().string());
    }
    return planned;
}

Json query(const fs::path& root, const fs::path& source, const std::string& collection)
{
    const auto spec = writeJson(root, "{\"schemaVersion\":1,\"collection\":\"" + collection + "\"}");
    return sed_agent::runCommand("query", { source.string(), spec.string() });
}

std::size_t itemCount(const Json& receipt)
{
    const Json* items = receipt.find("items");
    return items && items->type == Json::Type::Array ? items->array.size() : 0u;
}

// The count a receipt's projectMetadataDropped gives for one kind; -1 when the kind is not named.
double droppedCount(const Json& receipt, const std::string& kind)
{
    const Json* dropped = receipt.find("projectMetadataDropped");
    const Json* kinds = dropped ? dropped->find("kinds") : nullptr;
    if ( !kinds )
    {
        return -1.0;
    }
    for ( const Json& row : kinds->array )
    {
        const Json* name = row.find("kind");
        const Json* count = row.find("count");
        if ( name && count && name->str == kind )
        {
            return count->number;
        }
    }
    return -1.0;
}

const char* kLight = R"({"op":"addLight","position":[0,0,0.5],"rgb":[1,1,1],"intensity":1,"range":4})";
const char* kSpot = R"({"op":"setSpotlight","light":0,"direction":[0,0,-1],"innerConeDeg":15,"outerConeDeg":25})";

// A JKL has nowhere to put a spotlight. The patch still succeeds, so the receipt has to say that
// the output does not carry it.
void jklPatchNamesWhatItCannotStore(const fs::path& root)
{
    const auto starter = root / "starter.jkl";
    (void)sed_agent::runCommand("new", { starter.string(), "jk" });
    const auto lit = root / "lit.jkl";
    const Json plain = apply(root, starter, lit, kLight);
    check(plain.find("projectMetadataDropped") == nullptr, "a JKL patch with nothing project-only reports no loss");

    const auto spot = root / "spot.jkl";
    const Json planned = apply(root, lit, spot, kSpot);
    check(droppedCount(planned, "spotlights") == 1, "a JKL patch that sets a spotlight says the output drops it");
    const Json* dropped = planned.find("projectMetadataDropped");
    check(dropped && dropped->find("note") && dropped->find("note")->str.find(".sed") != std::string::npos,
        "the loss note points at a .sed project");

    const Json lights = query(root, spot, "lights");
    check(itemCount(lights) == 1 && lights.find("items")->array[0].find("spotlight") == nullptr,
        "the JKL output has the light and no spotlight");

    const auto sets = root / "sets.jkl";
    const Json withSet = apply(root, lit, sets, R"({"op":"upsertSelectionSet","name":"rooms","sectors":[0]})");
    check(droppedCount(withSet, "selectionSets") == 1, "a JKL patch that saves a selection set says the output drops it");
}

// A .sed keeps them, and holding them must not lock the project against the next patch.
void sedProjectStaysEditable(const fs::path& root)
{
    const auto starter = root / "project-seed.jkl";
    (void)sed_agent::runCommand("new", { starter.string(), "jk" });
    const auto project = root / "project-0.sed";
    (void)sed_agent::runCommand("convert", { starter.string(), project.string() });

    const auto lit = root / "project-1.sed";
    (void)apply(root, project, lit, kLight);
    const auto spot = root / "project-2.sed";
    const Json planned = apply(root, lit, spot, kSpot);
    check(planned.find("projectMetadataDropped") == nullptr, "a .sed patch that sets a spotlight reports no loss");

    const auto readSpot = [&root](const fs::path& level)
    {
        const Json lights = query(root, level, "lights");
        if ( itemCount(lights) != 1 )
        {
            return false;
        }
        const Json* spotlight = lights.find("items")->array[0].find("spotlight");
        const Json* direction = spotlight ? spotlight->find("direction") : nullptr;
        const Json* inner = spotlight ? spotlight->find("innerConeDeg") : nullptr;
        const Json* outer = spotlight ? spotlight->find("outerConeDeg") : nullptr;
        return direction && direction->array.size() == 3 && direction->array[2].number == -1.0
            && inner && inner->number == 15.0 && outer && outer->number == 25.0;
    };
    check(readSpot(spot), "the lights query shows the spotlight's direction and cones");

    // The patch after the spotlight: the project now carries an lmet section.
    const auto room = root / "project-3.sed";
    (void)apply(root, spot, room, R"({"op":"addBox","min":[6,-1,-1],"max":[8,1,1]})");
    check(readSpot(room), "the spotlight is still there after a later patch");

    // Register a linked prefab in one patch and place it in the next.
    const auto registered = root / "project-4.sed";
    const Json registerPlan = apply(root, room, registered, R"({"op":"registerLinkedPrefab","name":"cell","sectors":[1]})");
    const Json* reports = registerPlan.find("editReports");
    const Json* id = reports && !reports->array.empty() ? reports->array[0].find("definitionId") : nullptr;
    check(id && id->type == Json::Type::String && !id->str.empty(), "registerLinkedPrefab reports its definition id");
    if ( !id )
    {
        return;
    }
    const auto placed = root / "project-5.sed";
    (void)apply(root, registered, placed,
        R"({"op":"placeLinkedPrefab","definitionId":")" + id->str + R"(","origin":[12,0,0]})");
    const Json prefabs = query(root, placed, "linkedPrefabs");
    const Json* instances = itemCount(prefabs) == 1 ? prefabs.find("items")->array[0].find("instances") : nullptr;
    check(instances && instances->array.size() == 1, "a linked prefab registered in one patch is placed in the next");

    const auto sets = root / "project-6.sed";
    (void)apply(root, placed, sets, R"({"op":"upsertSelectionSet","name":"cells","sectors":[1,2]})");
    const auto later = root / "project-7.sed";
    (void)apply(root, sets, later, R"({"op":"setSectorAmbient","sector":0,"value":0.5})");
    check(itemCount(query(root, later, "selectionSets")) == 1 && itemCount(query(root, later, "linkedPrefabs")) == 1
            && readSpot(later),
        "selection set, linked prefab and spotlight all survive an unrelated patch");

    // A guide Thing marked doNotExport stays in the project and is left out of a stripped export.
    const auto guided = root / "project-8.sed";
    (void)apply(root, later, guided,
        R"({"op":"defineTemplate","name":"guide","parent":"none","values":{"type":"ghost"}},)"
        R"({"op":"addThing","sector":0,"template":"guide","name":"keep","position":[0,0,0]},)"
        R"({"op":"addThing","sector":0,"template":"guide","name":"marker","position":[0.3,0,0]})");
    const auto flagged = root / "project-9.sed";
    (void)apply(root, guided, flagged, R"({"op":"setEditorFlags","things":[1],"doNotExport":true})");
    const auto whole = root / "exported-whole.jkl";
    (void)sed_agent::runCommand("convert", { flagged.string(), whole.string() });
    const auto stripped = root / "exported-stripped.jkl";
    const Json strip = sed_agent::runCommand("convert", { flagged.string(), stripped.string(), "--strip-do-not-export" });
    const Json* strippedThings = strip.find("strippedThings");
    check(itemCount(query(root, whole, "things")) == 2 && itemCount(query(root, stripped, "things")) == 1
            && strippedThings && strippedThings->number == 1 && itemCount(query(root, flagged, "things")) == 2,
        "convert --strip-do-not-export leaves the marked guide out of the JKL and in the project");
    bool refusedForProject = false;
    try
    {
        (void)sed_agent::runCommand("convert", { flagged.string(), (root / "never.sed").string(), "--strip-do-not-export" });
    }
    catch ( const sed_agent::AgentError& )
    {
        refusedForProject = true;
    }
    check(refusedForProject && !fs::exists(root / "never.sed"), "stripping guides from a project output is refused");

    // Leaving the project format says what stays behind.
    const auto exported = root / "exported.jkl";
    const Json converted = sed_agent::runCommand("convert", { later.string(), exported.string() });
    check(droppedCount(converted, "spotlights") == 1 && droppedCount(converted, "selectionSets") == 1
            && droppedCount(converted, "linkedPrefabDefinitions") == 1 && droppedCount(converted, "linkedPrefabInstances") == 1,
        "convert to JKL names the project metadata the JKL does not hold");
}
} // namespace

int main()
{
    const auto root = fs::temp_directory_path() / ("red-project-metadata-"
        + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directory(root);
    try
    {
        jklPatchNamesWhatItCannotStore(root);
        sedProjectStaysEditable(root);
    }
    catch ( const sed_agent::AgentError& error )
    {
        check(false, "unexpected agent error: " + error.message);
    }
    catch ( const std::exception& error )
    {
        check(false, std::string("unexpected error: ") + error.what());
    }
    fs::remove_all(root);
    std::cout << "project metadata failures=" << failures << '\n';
    return failures == 0 ? 0 : 1;
}
