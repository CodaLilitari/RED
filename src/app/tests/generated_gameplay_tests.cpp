#include "test_common.hpp"
#include "main_window/main_window.hpp"
#include "ui/resources/project_resource_settings.hpp"
#include "sed/assets/jkl.hpp"
#include "sed/assets/sed.hpp"
#include "sed/level/build.hpp"
#include "sed/level/cleave.hpp"
#include "sed/level/geosith_gameplay_assistants.hpp"
#include "sed/level/terrain_water_tools.hpp"

#include <QAction>
#include <QApplication>
#include <QInputDialog>
#include <QMessageBox>
#include <QTemporaryDir>
#include <QTimer>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <sstream>
#include <string>

namespace sed::app_tests
{
namespace
{
namespace fs = std::filesystem;

std::string readFile(const fs::path& path)
{
    std::ifstream in(path, std::ios::binary);
    return { std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>() };
}

void box(Level& level, double x, double width, double z = 0)
{
    (void)level::levelCreateSectorPrimitiveBox(level, level::SectorPrimitive::Cube,
        { x, 0, z }, { x + width, 2, z + 2 });
}

editor::DocumentState fixture(bool wall)
{
    editor::DocumentState state{};
    auto& map = state.level;
    map.kind = ProjectType::JKDF2;
    map.header.version = 1;
    map.uvCoordinateSpace = UvCoordinateSpace::TexturePixels;
    map.materials = { "dflt.mat", "stone.mat" };
    box(map, 0, 2);
    if ( wall )
    {
        box(map, 2, 0.5);
        box(map, 2.5, 2);
        check(level::levelConnectSectors(map, 0, 1) && level::levelConnectSectors(map, 1, 2),
            "wall fixture has both neighbors");
        state.selection.sectors.insert(1);
    }
    else
    {
        box(map, 4, 2);
        box(map, 2, 2);
        box(map, 0, 2, 2);
        check(level::levelConnectSectors(map, 0, 2) && level::levelConnectSectors(map, 2, 1)
                && level::levelConnectSectors(map, 0, 3),
            "water fixture is joined out of index order");
        state.selection.sectors = { 0, 1, 2 };
    }
    return state;
}

void trigger(MainWindow& window, bool wall, bool reverse = false, int shards = 12, bool cancel = false)
{
    QAction* action = window.findChild<QAction*>(
        wall ? "map.geosith_destructible_wall" : "sector.flowing_water_channel");
    check(action && action->isEnabled(), "generated gameplay menu action is available");
    if ( !action || !action->isEnabled() )
    {
        return;
    }
    QTimer answer;
    QObject::connect(&answer, &QTimer::timeout, [&]()
    {
        auto* modal = QApplication::activeModalWidget();
        if ( auto* input = qobject_cast<QInputDialog*>(modal) )
        {
            if ( cancel )
            {
                input->reject();
                return;
            }
            if ( wall )
            {
                input->setIntValue(shards);
            }
            else
            {
                const auto items = input->comboBoxItems();
                check(items.size() == 2, "water offers both directions");
                if ( items.size() == 2 )
                {
                    input->setTextValue(items.at(reverse ? 1 : 0));
                }
            }
            input->accept();
        }
        else if ( auto* message = qobject_cast<QMessageBox*>(modal) )
        {
            message->accept();
        }
    });
    answer.start(5);
    action->trigger();
}

void testPlacement(bool wall, bool reverse, bool conflict)
{
    QTemporaryDir temporary;
    check(temporary.isValid(), "generated asset test creates a project");
    if ( !temporary.isValid() )
    {
        return;
    }
    const fs::path root(temporary.path().toStdU16String());
    fs::create_directories(root / "jkl");
    const auto path = root / "jkl" / "synthetic.sed";
    auto state = fixture(wall);
    assets::saveToSED(state.level, path);
    auto expected = state.level;
    level::DestructibleWallResult model{};
    std::string script;
    std::string bytes;
    const int count = reverse && wall ? 64 : 12;
    if ( wall )
    {
        const std::vector<std::int32_t> sectors{ 1 };
        level::DestructibleWallOptions options{};
        options.shardCount = count;
        model = level::levelMakeDestructibleWall(expected, sectors, options);
        check(model.ok && model.shards.size() == static_cast<std::size_t>(count),
            "wall generates requested shard set");
        if ( !model.ok || model.shards.empty() )
        {
            return;
        }
        script = model.generatedScriptName;
        bytes = model.generatedScriptText;
    }
    else
    {
        level::FlowingWaterOptions options{};
        options.sectorChain = reverse ? std::vector<std::int32_t>{ 1, 2, 0 }
                                      : std::vector<std::int32_t>{ 0, 2, 1 };
        const auto result = level::levelBuildFlowingWaterChannel(expected, options);
        check(result.ok, "water channel control builds");
        script = result.generatedScriptName;
        bytes = result.generatedScriptText;
    }
    const auto cogPath = root / "cog" / script;
    const auto target = wall ? root / "3do" / model.shards.back().modelFileName : cogPath;
    const auto collision = reverse ? path.parent_path() / target.filename() : target;
    if ( conflict )
    {
        fs::create_directories(collision.parent_path());
        std::ofstream(collision) << "designer file";
    }

    auto window = std::make_unique<MainWindow>();
    window->setAttribute(Qt::WA_DontShowOnScreen);
    window->setDocumentStateForTest(std::move(state));
    window->setCurrentPathForTitleForTest(path);
    window->setRecoveryDirectoryForTest(root / "recovery");
    // Simulate both reopening a level and a first Save As with no configured root yet.
    window->setResourcePathsForTest({}, {}, reverse ? fs::path{} : path);
    const auto depth = window->undoDepthForTest();
    const auto selection = window->documentStateForTest().selection.sectors;
    if ( !conflict )
    {
        trigger(*window, wall, reverse, count, true);
        check(!fs::exists(cogPath) && window->documentStateForTest().level.cogs.empty()
                && window->undoDepthForTest() == depth, "cancel leaves files and document untouched");
    }
    trigger(*window, wall, reverse, count);
    const auto& edited = window->documentStateForTest();
    if ( conflict )
    {
        check(readFile(collision) == "designer file" && edited.level.cogs.empty()
                && edited.level.things.empty() && edited.selection.sectors == selection
                && window->undoDepthForTest() == depth,
            "conflicting generated file preserves user bytes, level, selection and history");
        if ( reverse ) check(!fs::exists(target), "a shadowing loose file prevents publication");
        if ( wall )
        {
            check(!fs::exists(cogPath) && !fs::exists(root / "3do" / model.intactModelFileName),
                "a conflict on the last shard publishes no other wall files");
        }
        return;
    }

    check(edited.level.cogs.size() == 1 && edited.level.cogs.front().name == script
            && window->undoDepthForTest() == depth + 1, "one placement with the expected script and history");
    check(readFile(cogPath) == bytes && !bytes.empty(), "the generated COG is in the project cog folder");
    if ( edited.level.cogs.empty() ) return;
    if ( wall )
    {
        check(readFile(root / "3do" / model.intactModelFileName) == model.intactModel3doText,
            "the intact wall is on disk");
        bool matches = true;
        for ( const auto& shard : model.shards )
        {
            matches = matches && readFile(root / "3do" / shard.modelFileName) == shard.model3doText;
        }
        check(matches, "every generated shard is on disk");
        assets::saveToSED(edited.level, path);
        const auto reopened = assets::loadFromSED(path);
        assets::JklSaveOptions options{};
        options.resources = &window->resourceLocatorForTest();
        std::ostringstream jkl;
        assets::saveToJKL(reopened, jkl, options);
        check(jkl.str().find(model.shards.front().modelFileName) != std::string::npos,
            "JKL export resolves the generated script and follows its shard dependencies");
    }
    else
    {
        check(close(edited.level.sectors[2].thrust.x, reverse ? -1.5 : 1.5),
            "water follows the chosen direction through the middle sector");
    }
    check(window->undoDocumentForTest() && window->documentStateForTest().level.cogs.empty()
            && readFile(cogPath) == bytes && window->redoDocumentForTest()
            && window->documentStateForTest().level.cogs.size() == 1,
        "Undo retains project files and Redo restores the placement");
    check(window->undoDocumentForTest(), "Undo before reusing identical files");
    trigger(*window, wall, reverse, count);
    check(window->documentStateForTest().level.cogs.size() == 1 && readFile(cogPath) == bytes,
        "placing again reuses identical generated files");
}
} // namespace

void runGeneratedGameplayTests()
{
    QTemporaryDir project;
    check(project.isValid(), "resource search order test creates a project");
    if ( project.isValid() )
    {
        const fs::path root(project.path().toStdU16String());
        const auto levelDir = root / "JKL";
        const auto configured = root / "configured";
        for ( const auto& folder : { root, levelDir, configured } )
        {
            fs::create_directories(folder / "cog");
            std::ofstream(folder / "cog/shared.cog") << "shared";
        }
        std::ofstream(root / "cog/override.cog") << "fallback";
        std::ofstream(configured / "cog/override.cog") << "configured";
        assets::ResourceLocator locator;
        locator.addRoot(configured);
        ui::resources::configureResourceLocator(locator, levelDir / "scene.sed", ProjectType::JKDF2);
        ui::resources::configureResourceLocator(locator, levelDir / "scene.sed", ProjectType::JKDF2);
        check(locator.roots().size() == 3
                && locator.findOnDisk("shared.cog") == levelDir / "cog/shared.cog"
                && locator.findOnDisk("override.cog") == configured / "cog/override.cog",
            "sibling project assets are fallbacks to existing level and configured roots");
    }

    for ( const bool wall : { true, false } )
    {
        testPlacement(wall, false, false);
        testPlacement(wall, true, false);
        testPlacement(wall, false, true);
        testPlacement(wall, true, true);
        auto window = std::make_unique<MainWindow>();
        window->setAttribute(Qt::WA_DontShowOnScreen);
        window->setDocumentStateForTest(fixture(wall));
        const auto depth = window->undoDepthForTest();
        trigger(*window, wall);
        check(window->documentStateForTest().level.cogs.empty() && window->undoDepthForTest() == depth,
            "an unsaved level cannot acquire unresolved generated assets");
    }
}
} // namespace sed::app_tests
