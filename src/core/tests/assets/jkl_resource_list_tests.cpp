#include "test_common.hpp"

#include "sed/assets/jkl.hpp"
#include "sed/assets/resource_locator.hpp"
#include "sed/level.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace sed::tests
{
namespace
{

/** One resource list as a JKL declares it. */
struct ResourceList
{
    std::uint64_t slots{};
    std::vector<std::string> names{};

    bool has(const std::string_view name) const
    {
        return std::find(names.begin(), names.end(), name) != names.end();
    }
};

ResourceList resourceList(const std::string& text, const std::string_view section)
{
    std::istringstream input(text);
    std::string line{};
    ResourceList list{};
    bool inside = false;
    bool counted = false;
    while ( std::getline(input, line) )
    {
        std::istringstream words(line);
        std::string first{};
        std::string second{};
        words >> first >> second;
        if ( first == "SECTION:" || first == "Section:" )
        {
            std::transform(second.begin(), second.end(), second.begin(),
                [](const unsigned char c) { return static_cast<char>(c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c); });
            inside = second == section;
            counted = false;
        }
        else if ( inside && first == "END" )
        {
            break;
        }
        else if ( inside && !counted && !first.empty() )
        {
            words >> list.slots;
            counted = true;
        }
        else if ( inside && !second.empty() )
        {
            list.names.push_back(second);
        }
    }
    std::sort(list.names.begin(), list.names.end());
    return list;
}

/** A finished level: every list has a row that only a script or a puppet needs, and some have spare slots.
 * The template names a sprite which the file leaves out of SPRITES, because no such sprite exists. */
std::string finishedLevel(const std::string_view spriteSlots = "3")
{
    return "SECTION: HEADER\nVERSION 1\nEND\n"
           "SECTION: AICLASS\nWorld AIClasses 3\n0: guard.ai\n1: pilot.ai\nEND\n"
           "SECTION: MODELS\nWorld models 4\n0: crate.3do\n1: rubble.3do\nEND\n"
           "SECTION: SPRITES\nWorld sprites " + std::string(spriteSlots) + "\n0: spark.spr\n1: flare.spr\nEND\n"
           "SECTION: KEYFRAMES\nWorld keyframes 5\n0: sit.key\n1: stand.key\n2: wave.key\nEND\n"
           "SECTION: ANIMCLASS\nWorld puppets 2\n0: guard.pup\nEND\n"
           "SECTION: SOUNDCLASS\nWorld soundclasses 2\n0: guard.snd\nEND\n"
           "SECTION: COGSCRIPTS\nWorld scripts 3\n0: alarm.cog\nEND\n"
           "SECTION: TEMPLATES\nWorld templates 1\ncrate none model3d=crate.3do sprite=ghost.spr\nEND\n";
}

Level loadText(const std::string& text)
{
    std::istringstream input(text);
    return assets::loadFromJKL(input);
}

assets::JklSaveOptions keepTemplates()
{
    assets::JklSaveOptions options{};
    options.preserveDocumentTemplates = true;
    return options;
}

/** The capacity report has to name the counts that are written. */
bool reportMatches(const assets::JklBuiltExport& built)
{
    const auto same = [&built](const std::string_view section, const assets::JklExportBufferUsage& usage)
    {
        return resourceList(built.text, section).slots == usage.total;
    };
    return same("AICLASS", built.buffers.aiClasses) && same("MODELS", built.buffers.models)
        && same("SPRITES", built.buffers.sprites) && same("KEYFRAMES", built.buffers.keyframes)
        && same("ANIMCLASS", built.buffers.puppets) && same("SOUNDCLASS", built.buffers.soundClasses)
        && same("COGSCRIPTS", built.buffers.cogScripts);
}

void checkExportWithoutResources()
{
    const std::string source = finishedLevel();
    const Level level = loadText(source);
    const auto built = assets::buildJklExport(level, keepTemplates());
    for ( const std::string_view section
        : { "AICLASS", "MODELS", "SPRITES", "KEYFRAMES", "ANIMCLASS", "SOUNDCLASS", "COGSCRIPTS" } )
    {
        const ResourceList before = resourceList(source, section);
        const ResourceList after = resourceList(built.text, section);
        check(after.names == before.names,
            ("resource lists: an export without resources keeps the imported rows of " + std::string(section)).c_str());
        check(after.slots == before.slots,
            ("resource lists: an export without resources keeps the declared slots of " + std::string(section)).c_str());
    }
    check(reportMatches(built), "resource lists: the capacity report names the counts of an export without resources");
}

void checkSpriteTheFileLeftOut()
{
    // No spare slot: the sprite that stays out of the list still gets one, once.
    const Level level = loadText(finishedLevel("2"));
    const auto first = assets::buildJklExport(level, keepTemplates());
    const ResourceList sprites = resourceList(first.text, "SPRITES");
    check(!sprites.has("ghost.spr") && sprites.names.size() == 2,
        "resource lists: a sprite the imported file names but does not list stays out of SPRITES");
    check(sprites.slots == 3, "resource lists: a sprite left out of SPRITES keeps a free slot");
    check(reportMatches(first), "resource lists: the capacity report counts the slot of a sprite left out");
    const auto second = assets::buildJklExport(loadText(first.text), keepTemplates());
    check(resourceList(second.text, "SPRITES").slots == 3 && resourceList(second.text, "SPRITES").names == sprites.names,
        "resource lists: saving again adds no further slots");

    std::string listed = finishedLevel("2");
    listed.replace(listed.find("ghost.spr"), std::string_view("ghost.spr").size(), "spark.spr");
    const ResourceList known = resourceList(assets::buildJklExport(loadText(listed), keepTemplates()).text, "SPRITES");
    check(known.has("spark.spr") && known.slots == 2, "resource lists: a sprite the imported file names and lists stays listed");

    Level edited = loadText(finishedLevel("2"));
    ThingTemplate added{};
    added.name = "torch";
    added.parent = "none";
    TplValue sprite{};
    sprite.name = "sprite";
    sprite.type = ValueType::str;
    sprite.adjType = AdjType::spr;
    sprite.stringValue = "torch.spr";
    added.values.push_back(sprite);
    edited.templates.push_back(added);
    const auto withNew = assets::buildJklExport(edited, keepTemplates());
    check(resourceList(withNew.text, "SPRITES").has("torch.spr") && resourceList(withNew.text, "SPRITES").slots == 4,
        "resource lists: a sprite the imported file does not know is new and is listed");

    // Nothing is known about a level that was never a file: it lists what it names.
    Level fresh{};
    fresh.clear();
    fresh.kind = ProjectType::JKDF2;
    fresh.header.version = 1;
    fresh.templates.push_back(added);
    check(resourceList(assets::buildJklExport(fresh, keepTemplates()).text, "SPRITES").has("torch.spr"),
        "resource lists: a new level lists the sprites it names");
}

void writeText(const std::filesystem::path& path, const std::string_view text)
{
    std::error_code error{};
    std::filesystem::create_directories(path.parent_path(), error);
    std::ofstream out(path, std::ios::binary);
    out << text;
}

void checkExportWithResources()
{
    const std::filesystem::path root = "tmp_jkl_resource_lists_"
        + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    writeText(root / "3do" / "crate.3do",
        "SECTION: HEADER\n3DO 2.3\nEND\nSECTION: MODELRESOURCE\nMATERIALS 1\n0: crate.mat\nEND\n");
    writeText(root / "misc" / "spr" / "spark.spr", "spark.mat\n");
    writeText(root / "misc" / "pup" / "guard.pup", "walk wave.key\nrun gone.key\n");
    writeText(root / "3do" / "key" / "wave.key", "KEY\n");
    assets::ResourceLocator locator{};
    locator.addRoot(root);
    std::vector<std::string> warnings{};
    assets::JklSaveOptions options = keepTemplates();
    options.resources = &locator;
    options.onDiagnostic = [&warnings](const DiagnosticSeverity severity, const std::string_view message)
    {
        if ( severity == DiagnosticSeverity::warning )
        {
            warnings.emplace_back(message);
        }
    };
    const auto warned = [&warnings](const std::string_view list, const std::string_view name)
    {
        return std::any_of(warnings.begin(), warnings.end(), [&](const std::string& message)
            { return message.find(list) != std::string::npos && message.find(name) != std::string::npos; });
    };
    const auto withTemplate = [](const std::string_view row)
    {
        std::string text = finishedLevel();
        const std::string_view old = "crate none model3d=crate.3do sprite=ghost.spr";
        return text.replace(text.find(old), old.size(), row);
    };

    // Everything the level names can be read, so the scan alone decides.
    {
        warnings.clear();
        const Level level = loadText(withTemplate("crate none model3d=crate.3do sprite=spark.spr"));
        const auto built = assets::buildJklExport(level, options);
        check(built.buffers.dependencyScanComplete && warnings.empty(), "resource lists: the first fixture scans completely");
        check(resourceList(built.text, "MODELS").names == std::vector<std::string>{ "crate.3do" }
                && resourceList(built.text, "SPRITES").names == std::vector<std::string>{ "spark.spr" }
                && resourceList(built.text, "KEYFRAMES").names.empty() && resourceList(built.text, "AICLASS").names.empty(),
            "resource lists: a complete scan drops the rows nothing uses");
        check(reportMatches(built), "resource lists: the capacity report names the counts of a complete scan");
    }

    // The engine refuses a level that lists a sprite or a keyframe it cannot load.
    {
        warnings.clear();
        const Level level = loadText(withTemplate("crate none model3d=crate.3do sprite=ghost.spr puppet=guard.pup"));
        const auto built = assets::buildJklExport(level, options);
        const ResourceList sprites = resourceList(built.text, "SPRITES");
        const ResourceList keys = resourceList(built.text, "KEYFRAMES");
        check(!sprites.has("ghost.spr") && warned("SPRITES", "ghost.spr"),
            "resource lists: a sprite the resources do not have stays out of SPRITES and is reported");
        check(keys.has("wave.key") && !keys.has("gone.key") && warned("KEYFRAMES", "gone.key"),
            "resource lists: a puppet's keyframe the resources do not have stays out of KEYFRAMES and is reported");
        check(!built.buffers.dependencyScanComplete, "resource lists: a missing sprite leaves the scan incomplete");
        check(sprites.slots >= sprites.names.size() + 1 && keys.slots >= keys.names.size() + 1,
            "resource lists: names left out keep a free slot");
        check(resourceList(built.text, "MODELS").has("rubble.3do") && resourceList(built.text, "AICLASS").has("pilot.ai")
                && resourceList(built.text, "COGSCRIPTS").has("alarm.cog"),
            "resource lists: an incomplete scan keeps the imported rows");
        check(resourceList(built.text, "KEYFRAMES").slots >= 5 && sprites.slots >= 3,
            "resource lists: imported rows the resources do not have keep their slots");
        check(reportMatches(built), "resource lists: the capacity report names the counts of an incomplete scan");
        const auto again = assets::buildJklExport(loadText(built.text), options);
        check(resourceList(again.text, "KEYFRAMES").slots == keys.slots
                && resourceList(again.text, "SPRITES").slots == sprites.slots,
            "resource lists: saving an incomplete scan again adds no further slots");
    }

    std::error_code error{};
    std::filesystem::remove_all(root, error);
}

} // namespace

void runJklResourceListTests()
{
    checkExportWithoutResources();
    checkSpriteTheFileLeftOut();
    checkExportWithResources();
}

} // namespace sed::tests
