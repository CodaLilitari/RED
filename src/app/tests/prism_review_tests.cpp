#include "ui/resources/prism_review.hpp"
#include "sed/assets/gob.hpp"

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
