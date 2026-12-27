#include "ui/resources/prism_review.hpp"
#include "sed/assets/gob.hpp"
#include "ui/resources/project_resource_settings.hpp"

#include <QApplication>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDeadlineTimer>
#include <QDialog>
#include <QDir>
#include <QFileInfo>
#include <QFile>
#include <QLabel>
#include <QPushButton>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>

#include <filesystem>
#include <iostream>
#include <stdexcept>

namespace
{
using namespace sed::ui::resources;
namespace fs = std::filesystem;

void expect(bool condition, const char* message)
{
    if ( !condition ) throw std::runtime_error(message);
}

template<typename Function>
void refuses(Function attempt, const char* message)
{
    try
    {
        attempt();
    }
    catch ( const std::exception& )
    {
        return;
    }
    throw std::runtime_error(message);
}

void write(const QString& path, const QByteArray& bytes)
{
    QFile file(path);
    expect(file.open(QIODevice::WriteOnly | QIODevice::NewOnly) && file.write(bytes) == bytes.size(), "fixture");
}

void expectProfile(const PrismReview& review, const QByteArray& expected)
{
    const auto* data = reinterpret_cast<const std::byte*>(review.gob.constData());
    const auto archive = sed::assets::GobArchive::fromBytes(
        std::vector<std::byte>(data, data + review.gob.size()));
    constexpr auto path = "misc/prism/profile.txt";
    expect(archive.contains(path) && archive.entrySha256Hex(path)
            == QCryptographicHash::hash(expected + '\n', QCryptographicHash::Sha256).toHex().toStdString(),
        "review carries the project profile without local file paths");
}

void checkDroidWorks(const QByteArray& mat, const QByteArray& cmp)
{
    using Locator = sed::assets::ResourceLocator;
    using Kind = sed::ProjectType;
    QTemporaryDir temp;
    expect(temp.isValid(), "isolated mission resources");
    const auto root = QFileInfo(temp.path()).filesystemFilePath();
    const auto arm = mat.toStdString();
    const auto paint = cmp.toStdString();
    write(temp.filePath("dwCD.gob"), QByteArray::fromStdString(sed::assets::buildGobBytes({
        {"mission/mat/hall.mat", arm}, {"mission/3do/mat/hatch.mat", arm},
        {"misc/mission.cmp", paint}, {"misc/textures.cmp", paint},
        {"mission/cog/ship.cog", "script"}, {"mission/3do/ship.3do", "ship"},
        {"mission/ai/unit.ai", "unit"}, {"mission/key/loop.key", "loop"},
        {"mission/pup/base.pup", "puppet"}, {"mission/snd/wheel.snd", "snd"},
        {"mission/spr/glow.spr", "spr"}, {"mission/voice/speaker.wav", "voice"},
        {"mission/sound/on.wav", "sound"}, {"mission/test.jkl", "map"},
        {"parts/mat/bodycolor.mat", arm},
    })));
    write(temp.filePath("dwHD.gob"), QByteArray::fromStdString(sed::assets::buildGobBytes({
        {"parts/mat/Arm.mat", arm}, {"parts/mat/ArmCOLOR.MAT", arm},
        {"parts/mat/Body.mat", arm}, {"parts/3do/head.3do", "head"},
        {"parts/sound/gear.wav", "gear"}, {"parts/key/move.key", "move"},
    })));
    auto all = std::make_shared<Locator>();
    all->mountGob(root / "dwHD.gob");
    all->mountGob(root / "dwCD.gob");
    const Locator classic = *all;
    configureResourceLocator(*all, {}, Kind::DroidWorks);
    expect(all->tryReadText("hall.mat") == arm && all->tryReadText("hatch.mat") == arm
        && all->tryReadText("arm.mat") == arm && all->tryReadText("mission.cmp") == paint
        && all->tryReadText("ship.cog") == "script" && all->tryReadText("ship.3do") == "ship"
        && all->tryReadText("unit.ai") == "unit" && all->tryReadText("loop.key") == "loop"
        && all->tryReadText("base.pup") == "puppet" && all->tryReadText("wheel.snd") == "snd"
        && all->tryReadText("glow.spr") == "spr" && all->tryReadText("speaker.wav") == "voice"
        && all->tryReadText("on.wav") == "sound" && all->tryReadText("test.jkl") == "map"
        && all->tryReadText("head.3do") == "head" && all->tryReadText("gear.wav") == "gear"
        && all->tryReadText("move.key") == "move", "DroidWorks mission and parts lookups use retail folders");
    expect(all->previewCacheIdentity() != classic.previewCacheIdentity()
        && !classic.tryReadText("arm.mat") && !classic.tryReadText("mission.cmp"),
        "DroidWorks lookup detaches without changing other project snapshots");
    auto switched = *all;
    configureResourceLocator(switched, {}, Kind::IJIM);
    expect(!switched.tryReadText("hall.mat") && switched.tryReadText("mission/mat/hall.mat") == arm,
        "Switching games clears inferred DroidWorks names, explicit paths still work");

    PrismSelection item{all, "hall.mat", "mission.cmp"};
    const auto mission = preparePrismReview(capturePrismSelection(item), "hall.mat", false);
    expect(mission.material == "mission/mat/hall.mat" && mission.hasPalette, "All keeps the mission path");
    item.name = "hatch.mat";
    item.archive = 1;
    const auto door = preparePrismReview(capturePrismSelection(item), "hatch.mat", false);
    expect(door.material == "mission/3do/mat/hatch.mat" && door.hasPalette, "archive keeps mission model path");
    item.archive = 0;
    refuses([&] { capturePrismSelection(item); }, "no substitution for another archive's mission MAT");

    for ( const auto& name : { "Arm.mat", "ArmCOLOR.MAT", "Body.mat" } )
    {
        item.name = name;
        const auto review = preparePrismReview(capturePrismSelection(item), name, false);
        const auto output = temp.filePath(QString::fromLatin1(name) + ".gob");
        savePrismReview(review, output);
        const auto package = sed::assets::GobArchive::open(QFileInfo(output).filesystemFilePath());
        expect(package.contains("parts/mat/" + item.name) && package.contains("misc/textures.cmp")
            && package.contains("misc/cmp/preview.cmp"), "part includes the paint and project palettes under separate names");
        if ( item.name == "Body.mat" )
        {
            expect(!package.contains("parts/mat/bodycolor.mat") && package.entries().size() == 3,
                "missing mask must never be imported from a different archive");
        }
        else
        {
            expect(package.contains("parts/mat/arm.mat") && package.contains("parts/mat/armcolor.mat")
                && package.entries().size() == 4, "part and COLOR mask pair both ways in the same archive");
        }
    }
    expect(QDir(temp.path()).mkpath("parts/mat"), "loose parts directory");
    write(temp.filePath("parts/mat/kit.mat"), mat);
    write(temp.filePath("parts/mat/kitCOLOR.MAT"), mat);
    item.root = root;
    item.archive.reset();
    item.name = "kit.mat";
    auto part = capturePrismSelection(item);
    expect(QFile::remove(temp.filePath("parts/mat/kitCOLOR.MAT")), "remove after capture");
    const auto kit = preparePrismReview(part, "kit.mat", false);
    const auto output = temp.filePath("kit.gob");
    savePrismReview(kit, output);
    const auto loose = sed::assets::GobArchive::open(QFileInfo(output).filesystemFilePath());
    expect(loose.contains("parts/mat/kitcolor.mat") && loose.contains("misc/textures.cmp"),
        "loose case-insensitive pair is captured before any review");
    auto changed = part;
    changed.peer.payload.append('x');
    refuses([&] { preparePrismReview(changed, "kit.mat", false); }, "verify the frozen paint sibling");
    changed = part;
    changed.texturePalette.payload.append('x');
    refuses([&] { preparePrismReview(changed, "kit.mat", false); }, "verify the frozen paint palette");
    refuses([&] { preparePrismReview(part, "wrong.mat", false); }, "a stale name cannot split a paint pair");
    write(temp.filePath("parts/mat/kitcolor.mat"), "broken");
    const auto missing = capturePrismSelection(item);
    expect(missing.peer.payload.isEmpty() && !missing.notes.empty() && !missing.texturePalette.payload.isEmpty(),
        "a broken mask leaves the selected MAT and palette available");
    item.name = "hall.mat";
    refuses([&] { capturePrismSelection(item); }, "no substitution for a missing loose mission MAT");

    // The retail Indy menu uses internal spaces in several MAT filenames.
    const auto indy = temp.filePath("indy/Resource/JONES3D.GOB");
    expect(QDir().mkpath(QFileInfo(indy).path()), "isolated Indy install");
    write(indy, QByteArray::fromStdString(sed::assets::buildGobBytes({
        { "mat/Book Serif 24.mat", arm },
    })));
    auto menus = std::make_shared<Locator>();
    const auto install = root / "indy";
    const auto found = findDefaultProjectResources(Kind::IJIM, install);
    const auto validation = validateProjectInstallPath(Kind::IJIM, install);
    expect(found.gobs.size() == 1 && found.gobs.front() == QFileInfo(indy).filesystemFilePath()
            && validation.detectedKind == Kind::IJIM && validation.canUse(),
        "Indy resource discovery includes the menu and font archive without either CD bank");
    menus->mountGob(found.gobs.front());
    expect(QDir().mkpath(temp.filePath("indy/mat")) && QDir().mkpath(temp.filePath("indy/ndy")),
        "isolated converted project");
    write(temp.filePath("indy/mat/secret wall.mat"), mat);
    Locator indyLoose;
    configureResourceLocator(indyLoose, install / "ndy" / "room.ndy", Kind::IJIM);
    expect(indyLoose.tryReadText("secret wall.mat") == arm,
        "Indy NDY in a converted project finds the sibling materials");
    Locator other;
    configureResourceLocator(other, install / "ndy" / "room.jkl", Kind::JKDF2);
    expect(!other.tryReadText("secret wall.mat"), "the Indy project root convention stays local to that profile");
    configureResourceLocator(*menus, {}, Kind::IJIM);
    PrismSelection font{menus, "Book Serif 24.mat", ""};
    font.archive = 0;
    font.project = Kind::IJIM;
    const auto atlas = preparePrismReview(capturePrismSelection(font), "Book Serif 24.mat", false);
    expectProfile(atlas, "ijim");
    expect(atlas.material == "mat/book serif 24.mat", "Indy review GOB retains spaces inside font atlas names");
    for ( const auto name : { " leading.mat", "bad\tname.mat", "old*.mat", "..\\bad.mat", "a:bad.mat" } )
    {
        refuses([&] { preparePrismReview(part, name, false); }, "review keeps strict path and control checks");
    }

    Locator files;
    configureResourceLocator(files, root / "mission" / "test.jkl", Kind::DroidWorks);
    expect(files.tryReadText("kit.mat") == arm, "opening a loose mission adds its game root below the level folder");
    Locator pinned;
    pinned.setArchivesOnly(true);
    pinned.mountGob(root / "dwCD.gob");
    configureResourceLocator(pinned, {}, Kind::DroidWorks);
    expect(pinned.tryReadText("unit.ai") == "unit" && !pinned.tryReadText("kit.mat")
        && pinned.roots().empty(), "DroidWorks aliases do not bypass archive-only reads");
}

void checkReview()
{
    QTemporaryDir temp;
    expect(temp.isValid(), "isolated test folder");
    const auto fixture = fs::path(__FILE__).parent_path().parent_path().parent_path().parent_path()
        / "tests/fixtures/relay-sentry";
    auto locator = std::make_shared<sed::assets::ResourceLocator>();
    locator->addRoot(fixture);
    const auto cmpPath = temp.filePath("custom.cmp");
    QByteArray cmp(832 + 64 * 256, '\0');
    cmp.replace(0, 4, "CMP ");
    cmp[4] = char(30);
    cmp[64 + 25 * 3] = char(255);
    write(cmpPath, cmp);
    const auto capture = captureModelUvMaterial({locator, "relay_skin.mat", {}, {}, QFileInfo(cmpPath).filesystemFilePath()});
    expect(capture.palette.payload == cmp && !capture.material.payload.isEmpty(), "exact captured bytes");
    checkDroidWorks(capture.material.payload, cmp);
    PrismCapture labelled(capture);
    for ( const auto& [kind, name] : {
        std::pair{sed::ProjectType::JKDF2, "jkdf2"}, std::pair{sed::ProjectType::MOTS, "mots"},
        std::pair{sed::ProjectType::DroidWorks, "droidworks"}, std::pair{sed::ProjectType::IJIM, "ijim"} } )
    {
        labelled.project = kind;
        expectProfile(preparePrismReview(labelled, "relay_skin.mat", true), name);
    }
    const auto review = preparePrismReview(capture, "relay_skin.mat", true);
    expect(review.material == "3do/mat/relay_skin.mat" && review.hasPalette, "3DO namespace and valid palette");
    expect(QFile::remove(cmpPath), "remove private fixture after capture");
    const auto path = temp.filePath("two words & a quote's.gob");
    savePrismReview(review, path);
    const auto saved = sed::assets::GobArchive::open(QFileInfo(path).filesystemFilePath());
    expect(saved.entries().size() == 2, "no adjacent assets included");
    expect(saved.entrySha256Hex("3do/mat/relay_skin.mat") == capture.material.sha256.toStdString()
        && saved.entrySha256Hex("misc/cmp/preview.cmp") == capture.palette.sha256.toStdString(),
        "review retains the captured pixels and entire colormap after source drift");
    refuses([&] { savePrismReview(review, path); }, "existing file must never change");
    refuses([&] { savePrismReview(review, temp.filePath("bad.mat")); }, "refuse extension confusion");
    refuses([&] { preparePrismReview(capture, "../other.mat", false); }, "no traversal");
    auto changed = capture;
    changed.material.payload.append('x');
    refuses([&] { preparePrismReview(changed, "panel.mat", false); }, "require the reviewed digest");
    const auto noPalette = captureModelUvMaterial({locator, "relay_skin.mat", {}, {}, {}});
    const auto bare = preparePrismReview(noPalette, "mat/panel.mat", false);
    expect(!bare.hasPalette && bare.material == "mat/panel.mat", "missing CMP stays absent");
    expect(prismArguments(path) == QStringList{QStringLiteral("gui"), path}, "path is one argument");
    refuses([] { prismArguments("relative.gob"); }, "no argument relative to the working directory");
    refuses([] { checkPrismExecutable("prism"); }, "never resolve an executable on PATH");
    refuses([&] { checkPrismExecutable(path); }, "never launch the data package");
    checkPrismExecutable(QCoreApplication::applicationFilePath());

    // Same name in the project, a chosen loose root and a chosen GOB.
    auto selected = std::make_shared<sed::assets::ResourceLocator>();
    selected->addRoot(fixture);
    selected->mountGob(saved);
    PrismSelection selection{selected, "relay_skin.mat", "preview.cmp"};
    selection.archive = 0;
    const auto archived = capturePrismSelection(selection);
    expect(archived.material.origin.kind == sed::assets::ResourceReadOrigin::Kind::Archive
        && archived.palette.payload == cmp, "explicit archive wins without changing the project CMP lookup");
    selection.archive = 5;
    refuses([&] { capturePrismSelection(selection); }, "no fallback from a stale archive");
    selection.archive.reset();
    selection.root = QFileInfo(temp.path()).filesystemFilePath();
    refuses([&] { capturePrismSelection(selection); }, "no fallback from a missing explicit root entry");
    expect(QDir(temp.path()).mkdir("mat"), "create root material folder");
    write(temp.filePath("mat/relay_skin.mat"), capture.material.payload);
    const auto loose = capturePrismSelection(selection);
    expect(loose.material.origin.kind == sed::assets::ResourceReadOrigin::Kind::LooseFile
        && loose.palette.payload == cmp, "explicit disk material with mounted CMP");
    expect(QDir(temp.path()).mkpath("3do/mat"), "create model material folder");
    write(temp.filePath("3do/mat/skin.mat"), capture.material.payload);
    selection.name = "skin.mat";
    const auto modelMat = preparePrismReview(capturePrismSelection(selection), "skin.mat", false);
    expect(modelMat.material == "3do/mat/skin.mat", "a loose 3DO picker row retains its runtime namespace");
    selection.name = "../relay_skin.mat";
    refuses([&] { capturePrismSelection(selection); }, "no relative traversal from a picker row");
    bool ready = false;
    bool canceled = false;
    QTimer observer;
    QDeadlineTimer deadline(5000);
    QObject::connect(&observer, &QTimer::timeout, [&]
    {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if ( !dialog ) return;
        auto* save = dialog->findChild<QPushButton*>("prismSave");
        if ( save && save->isEnabled() )
        {
            auto* label = dialog->findChild<QLabel*>("prismStatus");
            ready = label && label->text().contains(capture.material.sha256)
                && label->text().contains(capture.palette.sha256);
            dialog->reject();
            canceled = true;
        }
        else if ( deadline.hasExpired() ) dialog->reject();
    });
    observer.start(5);
    reviewInPrism(nullptr, "relay_skin.mat", true, [capture] { return capture; }, [] { return true; });
    observer.stop();
    expect(ready && canceled, "a cancelable review shows both captured hashes before saving");
    expect(QDir(temp.path()).entryList(QDir::Files).size() == 1, "cancel writes no artifacts");
}
}

int main(int argc, char** argv)
{
    QApplication app(argc, argv);
    try
    {
        checkReview();
        return 0;
    }
    catch ( const std::exception& error )
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
