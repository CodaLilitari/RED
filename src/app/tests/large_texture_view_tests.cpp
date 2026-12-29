// MATs over 256 pixels in the editor. OpenJKDF2, OpenJedaii and JKWeb cover a side with at most 256 texture
// units, the original game with one unit per pixel. The views show the first by default and the second on
// request. DroidWorks projects show the second, and the first on request as OpenJedaii's enhanced mode. No choice
// may reach the level.

#include "test_common.hpp"
#include "test_file_dialog.hpp"

#include "app_settings.hpp"
#include "gl_view.hpp"
#include "main_window/main_window.hpp"
#include "sed/assets/3do.hpp"
#include "sed/assets/gltf_level_export.hpp"
#include "sed/assets/jkl.hpp"
#include "sed/assets/mat_write.hpp"
#include "sed/assets/spr.hpp"
#include "ui/uv/uv_island_geometry_utils.hpp"
#include "ui/viewport/shown_mat_units.hpp"
#include "viewport/saved_camera.hpp"

#include <QAction>
#include <QApplication>
#include <QFileDialog>
#include <QImage>
#include <QMenu>
#include <QMessageBox>
#include <QMetaObject>
#include <QPainter>
#include <QPushButton>
#include <QSettings>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <numbers>
#include <optional>
#include <sstream>
#include <string>
#include <utility>

namespace sed::app_tests
{
namespace
{

using assets::MatUnitRule;

const QString kSetting = QStringLiteral("viewport/large_textures_original");
const QString kActionName = QStringLiteral("viewport.render.large_textures_original");
const QString kEnhancedSetting = QStringLiteral("viewport/droidworks_enhanced");
const QString kEnhancedActionName = QStringLiteral("viewport.render.droidworks_enhanced");

// Four plain quarters read R G over B W. Two copies each way repeat that.
const std::string kOneCopy = "RRGG/RRGG/BBWW/BBWW";
const std::string kFourCopies = "RGRG/BWBW/RGRG/BWBW";
const std::string kTwoAcross = "RGRG/RGRG/BWBW/BWBW";

/** Puts the saved choices and the sizes in use back when the tests are done. */
class ChoiceRestore final
{
public:
    ChoiceRestore() = default;
    ~ChoiceRestore()
    {
        QSettings settings = settingsStore();
        for ( const auto& [name, saved] : { std::pair(kSetting, saved_), std::pair(kEnhancedSetting, savedEnhanced_) } )
        {
            if ( saved.isValid() )
            {
                settings.setValue(name, saved);
            }
            else
            {
                settings.remove(name);
            }
        }
        settings.sync();
        ui::viewport::setShownMatUnitRule(rule_);
        ui::viewport::setDroidWorksEnhancedShown(enhanced_);
    }
    ChoiceRestore(const ChoiceRestore&) = delete;
    ChoiceRestore& operator=(const ChoiceRestore&) = delete;

private:
    QVariant saved_{ settingsStore().value(kSetting) };
    QVariant savedEnhanced_{ settingsStore().value(kEnhancedSetting) };
    MatUnitRule rule_{ ui::viewport::shownMatUnitRule() };
    bool enhanced_{ ui::viewport::droidWorksEnhancedShown() };
};

/** Counts paints that a widget receives without being asked by the test. */
class PaintCount final : public QObject
{
public:
    explicit PaintCount(QWidget& widget) { widget.installEventFilter(this); }
    int count{};

protected:
    bool eventFilter(QObject*, QEvent* event) override
    {
        count += event->type() == QEvent::Paint ? 1 : 0;
        return false;
    }
};

/** Runs the event loop for up to `turns` hundredths of a second, or until `done`. */
template <typename Done>
void runEvents(const int turns, const Done& done)
{
    for ( int turn = 0; turn < turns && !done(); ++turn )
    {
        QThread::msleep(10);
        QApplication::processEvents();
    }
}

assets::RgbaImage quarters(const int width, const int height)
{
    assets::RgbaImage image{ width, height, {} };
    image.rgba.reserve(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4u);
    const auto on = [](const bool lit) { return static_cast<std::uint8_t>(lit ? 255 : 0); };
    for ( int y = 0; y < height; ++y )
    {
        for ( int x = 0; x < width; ++x )
        {
            const bool right = x >= width / 2;
            const bool low = y >= height / 2;
            image.rgba.insert(image.rgba.end(), { on(right == low), on(right), on(low), 255 });
        }
    }
    return image;
}

bool writeFile(const std::filesystem::path& path, const std::string& bytes)
{
    std::ofstream file(path, std::ios::binary);
    file.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    return static_cast<bool>(file);
}

bool writePictures(const std::filesystem::path& root)
{
    assets::SprFile card{};
    card.material = "big.mat";
    card.width = 2.0f;
    card.height = 2.0f;
    card.geometryMode = static_cast<int>(TGeoMode::Texture);
    std::ofstream sprite(root / "card.spr");
    assets::saveToSPRText(sprite, card, assets::SprProfile::classic);
    return static_cast<bool>(sprite)
        && writeFile(root / "big.mat", assets::buildRgb565Mat({ quarters(512, 512) }).bytes)
        && writeFile(root / "wide.mat", assets::buildRgb565Mat({ quarters(512, 256) }).bytes)
        && writeFile(root / "strip.mat", assets::buildRgb565Mat({ quarters(2048, 8) }).bytes)
        && writeFile(root / "usual.mat", assets::buildRgb565Mat({ quarters(256, 256) }).bytes);
}

char colourName(const QColor& colour)
{
    const int r = colour.red();
    const int g = colour.green();
    const int b = colour.blue();
    const int high = std::max({ r, g, b });
    const int low = std::min({ r, g, b });
    if ( high < 60 ) return '.';
    if ( low * 10 > high * 7 ) return 'W';
    if ( r == high && std::max(g, b) * 10 < high * 6 ) return 'R';
    if ( g == high && std::max(r, b) * 10 < high * 6 ) return 'G';
    if ( b == high && std::max(r, g) * 10 < high * 6 ) return 'B';
    return '?';
}

/** Letters of a 4x4 grid; `at` maps 0..1 across and down to a point of the widget. */
template <typename Map>
std::string letters(const QImage& frame, const QSize widget, const Map& at)
{
    std::string out;
    for ( int row = 0; row < 4; ++row )
    {
        out += row == 0 ? "" : "/";
        for ( int column = 0; column < 4; ++column )
        {
            const std::optional<QPointF> point = at((column + 0.5) / 4.0, (row + 0.5) / 4.0);
            const QPoint pixel = point
                ? QPoint(static_cast<int>(point->x() * frame.width() / widget.width()),
                    static_cast<int>(point->y() * frame.height() / widget.height()))
                : QPoint(-1, -1);
            out += frame.rect().contains(pixel) ? colourName(frame.pixelColor(pixel)) : '!';
        }
    }
    return out;
}

QImage photograph(GlView& view)
{
    view.repaint();
    QApplication::processEvents();
    return view.grabFramebuffer();
}

/** The 2x2 floor around the origin as the view shows it, north up. */
std::string floorLetters(GlView& view)
{
    const QImage frame = photograph(view);
    return letters(frame, view.size(), [&view](const double across, const double down)
        {
            return view.projectWorldToViewport(QVector3D(static_cast<float>(across * 2.0 - 1.0),
                static_cast<float>(1.0 - down * 2.0), 0.0f));
        });
}

/** Where the UV editor shows a coordinate. */
QPointF onCanvas(const QWidget& canvas, const double u, const double v)
{
    return ui::uv::uvViewScreenFromUv({ u, v },
        { canvas.property("sed.uvPanX").toDouble(), canvas.property("sed.uvPanY").toDouble() },
        canvas.property("sed.uvZoom").toDouble(),
        canvas.property("sed.uvViewMirrorX").toBool(),
        canvas.property("sed.uvViewRotationDegrees").toDouble() * std::numbers::pi / 180.0);
}

/** The first whole unit of the UV editor's texture space, U to the right and V down. Dots lie off the picture. */
std::string canvasLetters(QWidget& canvas)
{
    std::string shown = letters(canvas.grab().toImage(), canvas.size(), [&canvas](const double u, const double v)
        {
            return std::optional<QPointF>(onCanvas(canvas, u, v));
        });
    // The selected face tints the bare canvas.
    std::ranges::replace(shown, '?', '.');
    return shown;
}

Surface floorSurface(const std::string& material, const float u, const float v)
{
    Surface floor{};
    floor.geo = static_cast<std::int32_t>(TGeoMode::Texture);
    floor.light = static_cast<std::int32_t>(TLightMode::None);
    floor.material = material;
    floor.normal = TVector{ 0.0, 0.0, 1.0 };
    floor.vertices = { 0, 1, 2, 3 };
    floor.texVertices = { TexVertex{ 0.0f, v, ColorWhite }, TexVertex{ u, v, ColorWhite },
        TexVertex{ u, 0.0f, ColorWhite }, TexVertex{ 0.0f, 0.0f, ColorWhite } };
    return floor;
}

editor::DocumentState floorDocument(const ProjectType kind, const std::string& material)
{
    editor::DocumentState state{};
    state.level.kind = kind;
    state.level.header.version = kind == ProjectType::IJIM ? 3 : 1;
    state.level.layers.emplace_back("Layer0");
    state.level.uvCoordinateSpace = UvCoordinateSpace::Normalized;
    Sector& room = state.level.newSector();
    room.layer = 0;
    room.ambient = ColorF{ 1.0f, 1.0f, 1.0f, 1.0f };
    room.vertices = { Vertex{ -1.0, -1.0, 0.0, 0 }, Vertex{ 1.0, -1.0, 0.0, 1 }, Vertex{ 1.0, 1.0, 0.0, 2 },
        Vertex{ -1.0, 1.0, 0.0, 3 } };
    room.surfaces.push_back(floorSurface(material, 1.0f, 1.0f));
    return state;
}

/** The floor as a model. `corner` is the far UV corner in the file's own units. */
std::shared_ptr<const assets::Model3do> floorModel(const double version, const std::string& material,
    const float corner, const std::uint32_t flags = 0)
{
    auto model = std::make_shared<assets::Model3do>();
    model->version = version;
    model->radius = 2.0;
    model->materials = { material };
    assets::Model3doMesh mesh{};
    mesh.name = "floor";
    mesh.geo = static_cast<std::int32_t>(TGeoMode::Texture);
    mesh.light = static_cast<std::int32_t>(TLightMode::None);
    mesh.vertices = { { -1.0, -1.0, 0.0, ColorWhite }, { 1.0, -1.0, 0.0, ColorWhite }, { 1.0, 1.0, 0.0, ColorWhite },
        { -1.0, 1.0, 0.0, ColorWhite } };
    mesh.texVertices = { { 0.0f, corner }, { corner, corner }, { corner, 0.0f }, { 0.0f, 0.0f } };
    assets::Model3doFace face{};
    face.material = 0;
    face.geo = mesh.geo;
    face.light = mesh.light;
    face.faceFlags = FF_DoubleSided | flags;
    face.extraLight = ColorBlack;
    face.vertices = { 0, 1, 2, 3 };
    face.texVertices = { 0, 1, 2, 3 };
    mesh.faces.push_back(std::move(face));
    model->meshes.push_back(std::move(mesh));
    return model;
}

Thing thingWith(const std::string& parameter, const std::string& resource, const double height = 0.0)
{
    Thing thing{};
    thing.name = "large-texture-thing";
    thing.templateName = thing.name;
    thing.layer = 0;
    thing.sector = 0;
    thing.z = height;
    thing.bbox.x1 = -1.0;
    thing.bbox.y1 = -1.0;
    thing.bbox.x2 = 1.0;
    thing.bbox.y2 = 1.0;
    TplValue value{};
    value.name = parameter;
    value.type = ValueType::str;
    value.stringValue = resource;
    thing.values.push_back(std::move(value));
    return thing;
}

struct Fixture
{
    QTemporaryDir directory;
    std::filesystem::path root{ directory.path().toStdString() };
    MainWindow window;
    GlView* view{ window.glViewForTest() };
    QAction* original{ window.findChild<QAction*>(kActionName) };
    QAction* enhanced{ window.findChild<QAction*>(kEnhancedActionName) };

    Fixture()
    {
        window.setAttribute(Qt::WA_DontShowOnScreen);
        window.resize(900, 700);
        check(directory.isValid() && writePictures(root), "large texture pictures are ready");
        window.setResourcePathsForTest({ root }, {}, root / "large_textures.sed");
    }

    void open(editor::DocumentState state)
    {
        window.setDocumentStateForTest(std::move(state));
        view->setLevel(&window.documentStateForTest().level);
        view->setLightingMode(GlView::LightingMode::FullyLit);
        view->setRenderPipeline(GlView::RenderPipeline::Editor);
        view->setThingViewMode(GlView::ThingViewMode::Shaded);
        view->setShowGrid(false);
        view->setShowWireframe(false);
        view->setShowVertices(false);
        view->setShowSolid(true);
        view->setShowTextures(true);
        view->setShowThings(true);
        view->setShowThingGizmos(false);
        view->setShowAxisWidget(false);
        view->setShowToastOverlays(false);
        view->setShowEditorCubes(false);
        view->setBackgroundClearColor(Qt::black);
        view->resetEditorTopDownView();
        view->frameWorldBounds(QVector3D(-1.0f, -1.0f, 0.0f), QVector3D(1.0f, 1.0f, 0.0f), false);
        window.show();
        QApplication::processEvents();
        (void)view->grabFramebuffer();
    }

    void showOriginal(const bool on)
    {
        if ( original )
        {
            original->setChecked(on);
        }
    }

    void showEnhanced(const bool on)
    {
        if ( enhanced )
        {
            enhanced->setChecked(on);
        }
    }

    /** Letters at the default size and at the original game's, separated by a blank. */
    std::string bothFloors()
    {
        showOriginal(false);
        const std::string usual = floorLetters(*view);
        showOriginal(true);
        const std::string first = floorLetters(*view);
        showOriginal(false);
        return usual + ' ' + first;
    }
};

void expectLetters(const std::string& actual, const std::string& expected, const char* message)
{
    check(actual == expected, message);
    if ( actual != expected )
    {
        std::cerr << "  expected " << expected << "\n  shown    " << actual << '\n';
    }
}

/** Qt draws a plain tooltip on one line, so a long one would run across the whole window. */
bool explainedInOneLine(const QAction& action)
{
    return !action.toolTip().isEmpty() && action.toolTip().size() <= 110 && action.statusTip() == action.toolTip();
}

void testChoice(Fixture& fixture)
{
    check(fixture.original && fixture.original->isCheckable() && !fixture.original->isChecked()
            && ui::viewport::shownMatUnitRule() == MatUnitRule::atMost256,
        "large textures start at the size of OpenJKDF2, OpenJedaii and JKWeb");
    auto* const renderModes = fixture.window.findChild<QMenu*>(QStringLiteral("view.render_modes"));
    check(renderModes && renderModes->actions().contains(fixture.original),
        "the original game's size is offered in View > Render Mode");
    if ( !fixture.original || !renderModes )
    {
        return;
    }
    check(explainedInOneLine(*fixture.original), "the original game's size is explained in one line");
    fixture.showOriginal(true);
    check(ui::viewport::shownMatUnitRule() == MatUnitRule::perPixel && settingsStore().value(kSetting).toBool(),
        "the choice takes effect and is saved");
    {
        // As in a fresh start, where nothing has set the rule yet.
        ui::viewport::setShownMatUnitRule(MatUnitRule::atMost256);
        MainWindow later;
        const auto* const action = later.findChild<QAction*>(kActionName);
        check(action && action->isChecked() && ui::viewport::shownMatUnitRule() == MatUnitRule::perPixel,
            "a new window starts with the saved choice");
    }
    fixture.showOriginal(false);
    check(ui::viewport::shownMatUnitRule() == MatUnitRule::atMost256
            && settingsStore().contains(kSetting) && !settingsStore().value(kSetting).toBool(),
        "switching back takes effect and is saved");

    for ( const ProjectType fixed : { ProjectType::IJIM, ProjectType::DroidWorks } )
    {
        fixture.window.setProjectTypeForTest(fixed);
        (void)QMetaObject::invokeMethod(renderModes, "aboutToShow", Qt::DirectConnection);
        check(!fixture.original->isEnabled() && ui::viewport::shownMatUnitRule(fixed) == MatUnitRule::perPixel,
            "Infernal Machine and DroidWorks have one size, so the choice is off there");
    }
    fixture.window.setProjectTypeForTest(ProjectType::MOTS);
    (void)QMetaObject::invokeMethod(renderModes, "aboutToShow", Qt::DirectConnection);
    check(fixture.original->isEnabled()
            && ui::viewport::shownMatUnitRule(ProjectType::MOTS) == MatUnitRule::atMost256,
        "MotS projects have the choice");
}

void testDroidWorksChoice(Fixture& fixture)
{
    check(fixture.enhanced && fixture.enhanced->isCheckable() && !fixture.enhanced->isChecked()
            && !ui::viewport::droidWorksEnhancedShown()
            && ui::viewport::shownMatUnitRule(ProjectType::DroidWorks) == MatUnitRule::perPixel,
        "DroidWorks starts at the original game's size");
    auto* const renderModes = fixture.window.findChild<QMenu*>(QStringLiteral("view.render_modes"));
    check(renderModes && renderModes->actions().contains(fixture.enhanced),
        "OpenJedaii's enhanced mode is offered in View > Render Mode");
    if ( !fixture.enhanced || !renderModes )
    {
        return;
    }
    check(explainedInOneLine(*fixture.enhanced), "the enhanced mode is explained in one line");
    for ( const ProjectType project :
        { ProjectType::JKDF2, ProjectType::MOTS, ProjectType::IJIM, ProjectType::DroidWorks } )
    {
        fixture.window.setProjectTypeForTest(project);
        (void)QMetaObject::invokeMethod(renderModes, "aboutToShow", Qt::DirectConnection);
        check(fixture.enhanced->isEnabled() == (project == ProjectType::DroidWorks),
            "the enhanced mode is offered for DroidWorks projects only");
    }
    const auto shown = []
    {
        return std::array{ ui::viewport::shownMatUnitRule(ProjectType::JKDF2),
            ui::viewport::shownMatUnitRule(ProjectType::MOTS), ui::viewport::shownMatUnitRule(ProjectType::IJIM) };
    };
    const auto others = shown();
    fixture.showEnhanced(true);
    check(ui::viewport::shownMatUnitRule(ProjectType::DroidWorks) == MatUnitRule::atMost256 && shown() == others
            && settingsStore().value(kEnhancedSetting).toBool(),
        "the enhanced mode takes effect in DroidWorks alone and is saved");
    fixture.showOriginal(true);
    check(ui::viewport::shownMatUnitRule(ProjectType::DroidWorks) == MatUnitRule::atMost256,
        "the choice for JK and MotS leaves it alone");
    fixture.showOriginal(false);
    {
        // As in a fresh start, where nothing has set the mode yet.
        ui::viewport::setDroidWorksEnhancedShown(false);
        MainWindow later;
        const auto* const action = later.findChild<QAction*>(kEnhancedActionName);
        check(action && action->isChecked() && ui::viewport::droidWorksEnhancedShown(),
            "a new window starts with the saved mode");
    }
    fixture.showEnhanced(false);
    check(ui::viewport::shownMatUnitRule(ProjectType::DroidWorks) == MatUnitRule::perPixel
            && settingsStore().contains(kEnhancedSetting) && !settingsStore().value(kEnhancedSetting).toBool(),
        "switching back takes effect and is saved");
}

void testLevelSurfaces(Fixture& fixture)
{
    fixture.open(floorDocument(ProjectType::JKDF2, "big.mat"));
    expectLetters(fixture.bothFloors(), kFourCopies + ' ' + kOneCopy,
        "one whole UV of a 512 MAT is two copies each way, or one copy in the original game");
    fixture.open(floorDocument(ProjectType::JKDF2, "wide.mat"));
    expectLetters(fixture.bothFloors(), kTwoAcross + ' ' + kOneCopy, "a 512x256 MAT repeats across only");
    fixture.open(floorDocument(ProjectType::JKDF2, "usual.mat"));
    expectLetters(fixture.bothFloors(), kOneCopy + ' ' + kOneCopy, "a 256 MAT has one size in every engine");
    fixture.open(floorDocument(ProjectType::IJIM, "big.mat"));
    expectLetters(fixture.bothFloors(), kOneCopy + ' ' + kOneCopy, "Infernal Machine levels show whole pictures");
    fixture.open(floorDocument(ProjectType::DroidWorks, "big.mat"));
    expectLetters(fixture.bothFloors(), kOneCopy + ' ' + kOneCopy,
        "DroidWorks shows a 512 MAT at the original size, which OpenJedaii draws in software");
    fixture.showEnhanced(true);
    expectLetters(fixture.bothFloors(), kFourCopies + ' ' + kFourCopies,
        "OpenJedaii's enhanced mode repeats it after 256 units, whatever JK and MotS show");
    fixture.open(floorDocument(ProjectType::DroidWorks, "usual.mat"));
    expectLetters(fixture.bothFloors(), kOneCopy + ' ' + kOneCopy, "a 256 MAT looks the same in both modes");
    fixture.open(floorDocument(ProjectType::JKDF2, "big.mat"));
    expectLetters(fixture.bothFloors(), kFourCopies + ' ' + kOneCopy, "the enhanced mode changes no JK view");
    fixture.showEnhanced(false);

    auto pixels = floorDocument(ProjectType::JKDF2, "big.mat");
    pixels.level.uvCoordinateSpace = UvCoordinateSpace::TexturePixels;
    pixels.level.sectors[0].surfaces[0] = floorSurface("big.mat", 512.0f, 512.0f);
    fixture.open(std::move(pixels));
    expectLetters(fixture.bothFloors(), kFourCopies + ' ' + kOneCopy, "stored texture units follow the same sizes");
}

void testThings(Fixture& fixture)
{
    const auto shown = [&fixture](Thing thing, const std::shared_ptr<const assets::Model3do>& model)
    {
        auto state = floorDocument(ProjectType::JKDF2, "");
        state.level.sectors[0].surfaces.clear();
        state.level.things.push_back(std::move(thing));
        if ( model )
        {
            fixture.view->primeModel3do("floor_model.3do", model);
        }
        fixture.open(std::move(state));
        return fixture.bothFloors();
    };
    const Thing model = thingWith("model3d", "floor_model.3do");
    expectLetters(shown(model, floorModel(2.1, "big.mat", 512.0f)), kFourCopies + ' ' + kOneCopy,
        "a classic model's skin follows the choice");
    expectLetters(shown(model, floorModel(2.1, "big.mat", 512.0f, FF_Transluent)), kFourCopies + ' ' + kOneCopy,
        "a see-through classic model follows it too");
    expectLetters(shown(model, floorModel(2.3, "big.mat", 1.0f)), kOneCopy + ' ' + kOneCopy,
        "a 3DO 2.3 stores whole pictures");
    Thing card = thingWith("sprite", "card.spr");
    card.pch = 90.0;
    expectLetters(shown(card, nullptr), kOneCopy + ' ' + kOneCopy,
        "a sprite shows its whole picture under both choices");
}

void testSeeThroughSkin(Fixture& fixture)
{
    // Solid texels of a skin with soft alpha hide a see-through Thing behind them; clear texels do not. That
    // depth is drawn in a pass of its own and has to use the size at which the skin itself is drawn.
    auto state = floorDocument(ProjectType::JKDF2, "");
    state.level.sectors[0].surfaces.clear();
    state.level.things = { thingWith("model3d", "front.3do"), thingWith("model3d", "behind.3do", -1.0) };
    const auto front = floorModel(2.1, "bars.mat", 512.0f);
    auto behind = std::make_shared<assets::Model3do>(*floorModel(2.1, "usual.mat", 0.0f, FF_Transluent));
    for ( auto& corner : behind->meshes[0].texVertices )
    {
        corner = { 32.0f, 224.0f }; // blue
    }
    fixture.view->primeModel3do("front.3do", front);
    fixture.view->primeModel3do("behind.3do", behind);
    QImage bars(512, 512, QImage::Format_RGBA8888);
    bars.fill(Qt::transparent);
    QPainter(&bars).fillRect(0, 0, 256, 512, Qt::red);
    fixture.view->primeMaterialTexture("bars.mat", state.level.getMasterCMP(), bars, 8);
    fixture.open(std::move(state));
    expectLetters(fixture.bothFloors(), "RBRB/RBRB/RBRB/RBRB RRBB/RRBB/RRBB/RRBB",
        "a Thing behind a large skin shows through its holes where the skin is drawn");
}

void testCeilingSky(Fixture& fixture)
{
    const auto look = [&fixture](const std::string& material, const bool original)
    {
        auto state = floorDocument(ProjectType::JKDF2, material);
        state.level.header.ceilingSky.height = 64.0;
        Sector& room = state.level.sectors[0];
        for ( Vertex& corner : room.vertices )
        {
            corner.z = 2.0;
        }
        Surface& roof = room.surfaces[0];
        roof.surfaceFlags = SF_SkyCeiling;
        roof.normal = TVector{ 0.0, 0.0, -1.0 };
        std::reverse(roof.vertices.begin(), roof.vertices.end());
        std::reverse(roof.texVertices.begin(), roof.texVertices.end());
        fixture.showOriginal(original);
        fixture.open(std::move(state));
        fixture.view->setRenderPipeline(GlView::RenderPipeline::GamePreview);
        app::CameraPose pose{};
        pose.orbit.center = QVector3D(0.0f, 0.0f, 2.0f);
        pose.orbit.distance = 2.0f;
        pose.orbit.yawDeg = 0.0f;
        pose.orbit.pitchDeg = -89.0f;
        pose.fovXDeg = 50.0f;
        pose.logicalSize = fixture.view->size();
        check(fixture.view->applyCameraPose(pose), "the preview camera looks up at the sky");
        const QImage frame = photograph(*fixture.view);
        fixture.showOriginal(false);
        return letters(frame, fixture.view->size(),
            [&](const double across, const double down)
            {
                return std::optional<QPointF>(QPointF((0.3 + 0.4 * across) * fixture.view->width(),
                    (0.3 + 0.4 * down) * fixture.view->height()));
            });
    };
    const std::string usual = look("usual.mat", false);
    check(usual.find('R') != std::string::npos && usual.find('W') != std::string::npos, "the sky picture is in view");
    expectLetters(look("big.mat", false), usual, "a 512 ceiling sky covers what a 256 one covers");
    check(look("big.mat", true) != usual, "the original game spreads a 512 ceiling sky over 512 units");
}

QWidget* openUvEditor(Fixture& fixture, const ProjectType kind, const std::string& material)
{
    fixture.open(floorDocument(kind, material));
    fixture.window.activateSurfaceEditModeForTest();
    fixture.window.mutableDocumentStateForTest().selection.surfaces = { SurfaceRef{ 0, 0 } };
    fixture.window.updateEditActionsForTest();
    QApplication::processEvents();
    auto* const canvas = fixture.window.findChild<QWidget*>(QStringLiteral("uvEditorCanvas"));
    check(canvas && canvas->isVisible(), "the UV editor shows the floor");
    return canvas;
}

void testUvEditor(Fixture& fixture)
{
    if ( QWidget* const canvas = openUvEditor(fixture, ProjectType::JKDF2, "big.mat") )
    {
        expectLetters(canvasLetters(*canvas), kFourCopies, "the UV editor repeats a 512 MAT after 256 units");
        const auto exported = [&fixture]
        {
            std::ostringstream out;
            assets::JklSaveOptions options;
            options.resources = &fixture.window.resourceLocatorForTest();
            assets::saveToJKL(fixture.window.documentStateForTest().level, out, options);
            return out.str();
        };
        const std::string before = exported();
        PaintCount canvasPaints(*canvas);
        PaintCount viewPaints(*fixture.view);
        // A freshly opened UV editor still repaints by itself for a moment.
        int quiet = 0;
        runEvents(300, [&]
            {
                quiet = canvasPaints.count + viewPaints.count == 0 ? quiet + 1 : 0;
                canvasPaints.count = 0;
                viewPaints.count = 0;
                return quiet > 20;
            });
        fixture.showOriginal(true);
        runEvents(50, [&] { return canvasPaints.count > 0 && viewPaints.count > 0; });
        check(canvasPaints.count > 0, "the open UV editor repaints when the choice changes");
        check(viewPaints.count > 0, "the open 3D view repaints when the choice changes");
        expectLetters(canvasLetters(*canvas), kOneCopy, "the original game's size fills one whole UV");
        if ( auto* const repeat = fixture.window.findChild<QAbstractButton*>(QStringLiteral("uvEditorRepeatButton")) )
        {
            const bool repeated = repeat->isChecked();
            repeat->setChecked(false);
            expectLetters(canvasLetters(*canvas), kOneCopy, "one unrepeated copy fills one whole UV there");
            fixture.showOriginal(false);
            expectLetters(canvasLetters(*canvas), "RG../BW../..../....", "one unrepeated copy ends after 256 units");
            repeat->setChecked(repeated);
        }
        else
        {
            check(false, "the UV editor has its repeat button");
        }
        fixture.showOriginal(false);
        check(!fixture.window.isWindowModified() && exported() == before,
            "the choice changes no coordinate and no export");
    }
    for ( const ProjectType fixed : { ProjectType::IJIM, ProjectType::DroidWorks } )
    {
        if ( QWidget* const canvas = openUvEditor(fixture, fixed, "big.mat") )
        {
            expectLetters(canvasLetters(*canvas), kOneCopy, "Infernal Machine and DroidWorks UVs keep whole pictures");
            if ( fixed == ProjectType::DroidWorks )
            {
                // Only a repaint of its own shows the new size here: the test asks for none.
                PaintCount canvasPaints(*canvas);
                runEvents(30, [] { return false; });
                canvasPaints.count = 0;
                fixture.showEnhanced(true);
                runEvents(50, [&] { return canvasPaints.count > 0; });
                check(canvasPaints.count > 0, "the open UV editor repaints when the enhanced mode is chosen");
                expectLetters(canvasLetters(*canvas), kFourCopies, "the UV editor follows DroidWorks' enhanced mode");
                fixture.showEnhanced(false);
                check(!fixture.window.isWindowModified(), "the enhanced mode changes nothing in the level");
            }
        }
    }
}

void testUvEditorBorders(Fixture& fixture)
{
    QWidget* const canvas = openUvEditor(fixture, ProjectType::JKDF2, "strip.mat");
    auto* const borders = fixture.window.findChild<QAbstractButton*>(QStringLiteral("uvEditorRepeatTileGridCheck"));
    check(borders, "the UV editor has its tile grid option");
    if ( !canvas || !borders )
    {
        return;
    }
    // Steps of a sixteenth across one unit; quarters are left out because the main grid is drawn there.
    const auto bordersAt = [&]
    {
        borders->setChecked(false);
        const QImage plain = canvas->grab().toImage();
        borders->setChecked(true);
        const QImage lined = canvas->grab().toImage();
        borders->setChecked(false);
        std::string found;
        for ( int step = 1; step < 16; ++step )
        {
            if ( step % 4 == 0 )
            {
                continue;
            }
            const QPointF point = onCanvas(*canvas, step / 16.0, 0.6);
            bool changed = false;
            for ( int dx = -1; dx <= 1; ++dx )
            {
                const QPoint pixel(static_cast<int>(point.x() * plain.width() / canvas->width()) + dx,
                    static_cast<int>(point.y() * plain.height() / canvas->height()));
                changed = changed || plain.pixel(pixel) != lined.pixel(pixel);
            }
            found += changed ? '|' : '.';
        }
        return found;
    };
    expectLetters(bordersAt(), ".|..|..|..|.", "borders lie between the copies of a 2048 pixel side");
    fixture.showOriginal(true);
    expectLetters(bordersAt(), "............", "one whole copy has no border inside");
    fixture.showOriginal(false);
}

/** Saves the scene through its menu entry and returns the file's contents. */
std::string savedScene(Fixture& fixture, const char* name)
{
    auto* const save = fixture.window.findChild<QAction*>(QStringLiteral("map.export_level_glb"));
    check(save, "the Map menu exports the scene");
    if ( !save )
    {
        return {};
    }
    const std::filesystem::path file = fixture.root / name;
    QTimer answers{};
    QObject::connect(&answers, &QTimer::timeout, [&file]
        {
            QWidget* const open = QApplication::activeModalWidget();
            if ( auto* const chooser = qobject_cast<QFileDialog*>(open) )
            {
                selectTestDialogFile(*chooser, QString::fromStdString(file.string()));
                (void)QMetaObject::invokeMethod(chooser, "accept", Qt::DirectConnection);
            }
            else if ( auto* const report = qobject_cast<QMessageBox*>(open) )
            {
                report->accept();
            }
        });
    const bool nativeDialogsDisabled = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    answers.start(5);
    save->trigger();
    answers.stop();
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, nativeDialogsDisabled);
    std::ifstream saved(file, std::ios::binary);
    return { std::istreambuf_iterator<char>(saved), std::istreambuf_iterator<char>() };
}

void testSceneExport(Fixture& fixture)
{
    fixture.open(floorDocument(ProjectType::JKDF2, "big.mat"));
    const auto scene = [&fixture](const MatUnitRule rule, const bool droidWorksEnhanced = false)
    {
        assets::GlbLevelExportOptions options{};
        options.matUnitRule = rule;
        options.droidWorksEnhanced = droidWorksEnhanced;
        const auto glb = assets::exportLevelSceneToGlb(fixture.window.documentStateForTest().level, nullptr,
            &fixture.window.resourceLocatorForTest(), options);
        return glb ? std::string(glb.value().begin(), glb.value().end()) : std::string();
    };
    const std::string repeated = scene(MatUnitRule::atMost256);
    const std::string whole = scene(MatUnitRule::perPixel);
    check(!repeated.empty() && !whole.empty() && repeated != whole, "a scene with a 512 MAT differs between the sizes");
    fixture.showOriginal(false);
    check(savedScene(fixture, "shown.glb") == repeated, "the exported scene has the large textures of the views");
    fixture.showOriginal(true);
    check(savedScene(fixture, "original.glb") == whole, "the exported scene follows the choice");
    fixture.showOriginal(false);

    fixture.open(floorDocument(ProjectType::DroidWorks, "big.mat"));
    const std::string software = scene(MatUnitRule::perPixel);
    const std::string enhanced = scene(MatUnitRule::perPixel, true);
    check(!software.empty() && !enhanced.empty() && software != enhanced,
        "a DroidWorks scene with a 512 MAT differs between OpenJedaii's two modes");
    check(savedScene(fixture, "droid.glb") == software, "the exported DroidWorks scene has the original size");
    fixture.showEnhanced(true);
    check(savedScene(fixture, "droid-enhanced.glb") == enhanced, "the exported DroidWorks scene follows its mode");
    fixture.showEnhanced(false);
}

} // namespace

void runLargeTextureViewTests()
{
    const ChoiceRestore restore;
    settingsStore().remove(kSetting);
    settingsStore().remove(kEnhancedSetting);
    ui::viewport::setShownMatUnitRule(MatUnitRule::atMost256);
    ui::viewport::setDroidWorksEnhancedShown(false);
    Fixture fixture;
    if ( !fixture.view )
    {
        check(false, "the main window has its 3D view");
        return;
    }
    testLevelSurfaces(fixture);
    testThings(fixture);
    testSeeThroughSkin(fixture);
    testCeilingSky(fixture);
    testUvEditor(fixture);
    testUvEditorBorders(fixture);
    testSceneExport(fixture);
    testChoice(fixture);
    testDroidWorksChoice(fixture);
}

} // namespace sed::app_tests
