#include "ui/resources/prism_review.hpp"

#include "sed/assets/gob.hpp"
#include "ui/components/preview_worker_pool.hpp"
#include "../../../../core/src/assets/atomic_file_write.hpp"

#include <QApplication>
#include <QCryptographicHash>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QProcess>
#include <QPushButton>
#include <QVBoxLayout>

#include <optional>
#include <span>
#include <stdexcept>
#include <utility>

namespace sed::ui::resources
{
namespace
{

struct Prepared
{
    std::optional<PrismReview> review;
    QString error;
};

void verify(const ModelUvMaterialSource& source, qsizetype limit)
{
    if ( source.payload.isEmpty() || source.payload.size() > limit
        || QCryptographicHash::hash(source.payload, QCryptographicHash::Sha256).toHex() != source.sha256.toLatin1() )
    {
        throw std::runtime_error("The material capture is incomplete or changed. Load it again.");
    }
}

QString physicalFolder(const ModelUvMaterialSource& source)
{
    using Kind = assets::ResourceReadOrigin::Kind;
    const auto& origin = source.origin;
    if ( origin.kind == Kind::Archive )
    {
        const auto name = QString::fromStdString(origin.archiveEntry).replace('\\', '/');
        return name.contains('/') ? name.section('/', 0, -2).toLower() : QString{};
    }
    if ( origin.kind == Kind::LooseFile )
    {
        const auto folder = QFileInfo(origin.path).absolutePath().toLower();
        for ( const auto* key : { "mission/3do/mat", "mission/mat", "parts/mat", "3do/mat", "mat" } )
        {
            if ( folder.endsWith("/" + QString::fromLatin1(key)) ) return QString::fromLatin1(key);
        }
    }
    return {};
}

// A private review archive also holds Indy font atlases. Their spaces
// belong to the filename. Keep runtime package validation unchanged.
QString reviewMember(const QString& prefix, const QString& leaf)
{
    if ( !leaf.endsWith(".mat", Qt::CaseInsensitive) || leaf.size() <= 4
        || leaf.startsWith(' ') || leaf.chopped(4).endsWith(' ')
        || leaf.contains('/') || leaf.contains('\\') )
    {
        throw std::invalid_argument("Select a MAT filename.");
    }
    auto checked = leaf;
    assets::canonicalRuntimeGobEntryName((prefix + checked.replace(' ', '_')).toStdString());
    return (prefix + leaf).toLower();
}

QString memberName(const PrismCapture& capture, QString name, bool model)
{
    name.replace('\\', '/');
    const QString leaf = name.section('/', -1);
    if ( !name.endsWith(".mat", Qt::CaseInsensitive) || name.contains(':') || name.startsWith('/')
        || name.split('/').contains("..") || leaf.size() <= 4 )
    {
        throw std::invalid_argument("Select a relative MAT resource.");
    }
    const auto prefix = !capture.droidFolder.isEmpty()
        ? capture.droidFolder + '/'
        : (model || physicalFolder(capture.material) == "3do/mat" || name.startsWith("3do/mat/", Qt::CaseInsensitive)
            ? QStringLiteral("3do/mat/") : QStringLiteral("mat/"));
    return reviewMember(prefix, leaf);
}

// Use the same case-aware file matching on Linux as a normal loose lookup.
// An alias in a child folder is not the named sibling.
std::optional<std::filesystem::path> sibling(const std::filesystem::path& directory, const std::string& name)
{
    assets::ResourceLocator local;
    local.addRoot(directory);
    const auto file = local.findOnDisk(name);
    if ( file && file->parent_path().lexically_normal() == directory.lexically_normal()
        && !std::filesystem::is_symlink(*file) )
    {
        return file;
    }
    return {};
}

QString paintSibling(const QString& name)
{
    return name.endsWith("color.mat", Qt::CaseInsensitive)
        ? name.chopped(9) + ".mat" : name.chopped(4) + "color.mat";
}

void capturePaint(PrismCapture& result, const ModelUvMaterialRequest& request, const QString& name)
{
    // The paint transform always needs textures.cmp. A mission CMP can
    // still supply scene colors but is not a substitute for the light rows.
    try
    {
        result.texturePalette = captureProjectPalette(*request.paletteResources, "textures.cmp");
    }
    catch ( const std::exception& e )
    {
        result.notes << QObject::tr("No usable textures.cmp for painting. %1").arg(QString::fromUtf8(e.what()));
    }
    try
    {
        const QString mate = paintSibling(name);
        if ( mate.size() <= 4 ) throw std::invalid_argument("Empty paint basename.");
        const auto member = memberName(result, mate, false);
        const auto& origin = result.material.origin;
        ModelUvMaterialRequest peer{};
        if ( origin.kind == assets::ResourceReadOrigin::Kind::Archive )
        {
            const auto& archive = request.resources->gobs().at(origin.archiveIndex);
            auto scoped = std::make_shared<assets::ResourceLocator>();
            scoped->setArchivesOnly(true);
            scoped->mountGob(archive);
            peer.resources = std::move(scoped);
            peer.materialName = member.toStdString();
        }
        else
        {
            const auto path = sibling(origin.path.parent_path(), mate.toStdString());
            if ( !path ) throw std::runtime_error("No matching loose file.");
            peer.materialPath = *path;
        }
        const auto other = captureModelUvMaterial(peer);
        if ( physicalFolder(other.material) != "parts/mat" || other.kind != assets::MatPreviewKind::Indexed
            || other.sourceSize != result.sourceSize )
        {
            throw std::runtime_error("Expected a matching indexed part in the same folder.");
        }
        result.peerName = member;
        result.peer = other.material;
    }
    catch ( const std::exception& e )
    {
        result.notes << QObject::tr("No matching base and COLOR pair. %1").arg(QString::fromUtf8(e.what()));
    }
}

}

PrismCapture capturePrismSelection(const PrismSelection& selection)
{
    const auto& locator = selection.resources;
    const auto& name = selection.name;
    if ( !locator || (selection.archive && selection.root) || name.find_first_of("/\\:") != std::string::npos
        || !QString::fromStdString(name).endsWith(".mat", Qt::CaseInsensitive) )
    {
        throw std::invalid_argument("Select a single MAT in the current resource section.");
    }
    reviewMember({}, QString::fromStdString(name));
    ModelUvMaterialRequest request{locator, name, selection.palette, {}, {}, locator};
    const auto candidates = locator->candidates(name);
    const auto resolveRoot = [&](const std::filesystem::path& root)
    {
        for ( const auto& candidate : candidates )
        {
            const auto folder = std::filesystem::path(candidate).parent_path();
            if ( folder.empty() ) continue;
            if ( const auto path = sibling(root / folder, name) )
            {
                request.materialPath = *path;
                return;
            }
        }
        throw std::runtime_error("The selected root no longer has this MAT.");
    };
    if ( selection.root )
    {
        resolveRoot(*selection.root);
    }
    else if ( selection.archive )
    {
        if ( *selection.archive >= locator->gobs().size() )
        {
            throw std::runtime_error("The selected archive is no longer mounted.");
        }
        const auto& archive = locator->gobs()[*selection.archive];
        auto scoped = std::make_shared<assets::ResourceLocator>();
        scoped->setArchivesOnly(true);
        scoped->mountGob(archive);
        request.resources = std::move(scoped);
        for ( const auto& candidate : candidates )
        {
            if ( candidate != name && archive.contains(candidate) )
            {
                request.materialName = candidate;
                break;
            }
        }
        if ( request.materialName == name )
        {
            throw std::runtime_error("The selected archive has no matching material.");
        }
    }
    else if ( selection.preferred && !locator->primaryResourceOverrideRevision(name)
        && !locator->findSelectedOnDisk(name) && !locator->findInGobs(name) )
    {
        resolveRoot(*selection.preferred);
    }
    PrismCapture result = captureModelUvMaterial(request);
    result.project = selection.project;
    if ( selection.archive && QString::fromStdString(result.material.origin.archiveEntry).replace('\\', '/')
        .compare(QString::fromStdString(request.materialName), Qt::CaseInsensitive) != 0 )
    {
        throw std::runtime_error("The selected entry changed. Refresh the resource picker.");
    }
    if ( locator->droidWorksLayout() )
    {
        const auto folder = physicalFolder(result.material);
        for ( const auto candidate : locator->additionalFolders(".mat") )
        {
            if ( folder == QString::fromLatin1(candidate.data(), static_cast<qsizetype>(candidate.size())) )
            {
                result.droidFolder = folder;
                break;
            }
        }
        if ( result.droidFolder == "parts/mat" && result.kind == assets::MatPreviewKind::Indexed )
        {
            capturePaint(result, request, QString::fromStdString(name));
        }
    }
    return result;
}

PrismReview preparePrismReview(const PrismCapture& capture, const QString& name, bool model)
{
    verify(capture.material, 16 * 1024 * 1024);
    PrismReview result;
    result.material = memberName(capture, name, model);
    std::vector<std::pair<std::string, std::string>> members{
        {result.material.toStdString(), capture.material.payload.toStdString()}};
    QStringList details{result.material, capture.material.description, capture.material.sha256};
    if ( !capture.palette.payload.isEmpty() && capture.colorsUnavailable.isEmpty() )
    {
        verify(capture.palette, 1024 * 1024);
        members.emplace_back("misc/cmp/preview.cmp", capture.palette.payload.toStdString());
        result.hasPalette = true;
        details << QObject::tr("Colormap") << capture.palette.description << capture.palette.sha256;
    }
    else if ( capture.kind != assets::MatPreviewKind::TrueColor && capture.texturePalette.payload.isEmpty() )
    {
        details << QObject::tr("No usable CMP. Prism will show external indices in grayscale.");
    }
    if ( !capture.peer.payload.isEmpty() )
    {
        verify(capture.peer, 16 * 1024 * 1024);
        if ( capture.droidFolder != "parts/mat" || paintSibling(result.material) != capture.peerName
            || memberName(capture, capture.peerName, false) != capture.peerName )
        {
            throw std::invalid_argument("Invalid DroidWorks peer name.");
        }
        members.emplace_back(capture.peerName.toStdString(), capture.peer.payload.toStdString());
        details << capture.peerName << capture.peer.description << capture.peer.sha256;
    }
    if ( !capture.texturePalette.payload.isEmpty() )
    {
        verify(capture.texturePalette, 1024 * 1024);
        members.emplace_back("misc/textures.cmp", capture.texturePalette.payload.toStdString());
        result.hasPalette = true;
        details << QObject::tr("Paint palette") << capture.texturePalette.description << capture.texturePalette.sha256;
    }
    if ( capture.project )
    {
        // Identical RGB565 bytes can belong to several games. A tiny
        // review-only hint preserves that choice across later reopenings.
        const char* key = nullptr;
        switch ( *capture.project )
        {
        case ProjectType::JKDF2: key = "jkdf2"; break;
        case ProjectType::MOTS: key = "mots"; break;
        case ProjectType::IJIM: key = "ijim"; break;
        case ProjectType::DroidWorks: key = "droidworks"; break;
        default: throw std::invalid_argument("Unknown Prism project type.");
        }
        members.emplace_back("misc/prism/profile.txt", std::string(key) + '\n');
        details << QObject::tr("Project profile: %1").arg(QString::fromLatin1(key));
    }
    details += capture.notes;
    result.details = details.join('\n');
    result.gob = QByteArray::fromStdString(assets::buildGobBytes(members));
    return result;
}

QStringList prismArguments(const QString& destination)
{
    if ( !QDir::isAbsolutePath(destination) || !destination.endsWith(".gob", Qt::CaseInsensitive)
        || destination.contains(QChar::Null) )
    {
        throw std::invalid_argument("Choose an absolute path for a new .gob review copy.");
    }
    return {QStringLiteral("gui"), destination};
}

void savePrismReview(const PrismReview& review, const QString& destination)
{
    prismArguments(destination);
    if ( review.gob.isEmpty() )
    {
        throw std::runtime_error("No Prism capture to save.");
    }
    const auto path = QFileInfo(destination).filesystemFilePath();
    assets::detail::StagedAssetFile file(path);
    file.writeAndClose(std::as_bytes(std::span(review.gob.constData(), static_cast<std::size_t>(review.gob.size()))));
    file.publishNew(path);
}

void checkPrismExecutable(const QString& path)
{
    const QFileInfo program(path);
    if ( path.contains(QChar::Null) || !program.isAbsolute() || !program.isFile() || !program.isExecutable()
#ifdef Q_OS_WIN
        || program.suffix().compare("exe", Qt::CaseInsensitive) != 0
#endif
        || program.suffix().compare("gob", Qt::CaseInsensitive) == 0 )
    {
        throw std::invalid_argument("Select the absolute path of a trusted Prism CLI executable.");
    }
}

void reviewInPrism(QWidget* parent, const QString& name, bool model,
    std::function<PrismCapture()> capture, std::function<bool()> isCurrent)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(QObject::tr("Review in Coda Prism"));
    dialog.setMinimumWidth(540);
    auto* layout = new QVBoxLayout(&dialog);
    auto* status = new QLabel(QObject::tr("Capturing the selected material…"));
    status->setObjectName("prismStatus");
    status->setTextFormat(Qt::PlainText);
    status->setTextInteractionFlags(Qt::TextSelectableByMouse);
    status->setWordWrap(true);
    layout->addWidget(status);
    auto* note = new QLabel(QObject::tr("Save the listed materials and colormaps to a new GOB. "
        "Review edits as a loose MAT before assigning them. The current project stays unchanged."));
    note->setWordWrap(true);
    layout->addWidget(note);

    auto* program = new QLineEdit;
    program->setReadOnly(true);
    program->setObjectName("prismExecutable");
    program->setPlaceholderText(QObject::tr("Optional • choose the trusted prism CLI"));
    program->setText(qApp->property("redPrismExecutable").toString());
    if ( program->text().isEmpty() )
    {
        program->setText(qEnvironmentVariable("RED_PRISM"));
    }
    auto* choose = new QPushButton(QObject::tr("Choose CLI…"));
    auto* executable = new QHBoxLayout;
    executable->addWidget(program);
    executable->addWidget(choose);
    layout->addLayout(executable);
    auto* outcome = new QLabel;
    outcome->setTextFormat(Qt::PlainText);
    outcome->setWordWrap(true);
    layout->addWidget(outcome);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Cancel);
    auto* save = buttons->addButton(QObject::tr("Save GOB…"), QDialogButtonBox::ActionRole);
    save->setObjectName("prismSave");
    auto* open = buttons->addButton(QObject::tr("Save and open…"), QDialogButtonBox::ActionRole);
    open->setObjectName("prismOpen");
    layout->addWidget(buttons);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    std::optional<PrismReview> review;
    const auto refresh = [&]
    {
        save->setEnabled(review.has_value());
        open->setEnabled(review.has_value() && !program->text().isEmpty());
    };
    refresh();
    QObject::connect(choose, &QPushButton::clicked, &dialog, [&]
    {
        const auto path = QFileDialog::getOpenFileName(&dialog, QObject::tr("Select the Prism CLI"), program->text());
        if ( path.isEmpty() ) return;
        try
        {
            checkPrismExecutable(path);
            // Keep an explicit local selection for this RED session only.
            qApp->setProperty("redPrismExecutable", path);
            program->setText(path);
            outcome->clear();
            refresh();
        }
        catch ( const std::exception& error )
        {
            outcome->setText(QString::fromUtf8(error.what()));
        }
    });
    const auto publish = [&](bool launch)
    {
        if ( !review ) return;
        try
        {
            const QString cli = program->text();
            if ( launch ) checkPrismExecutable(cli);
            const auto leaf = QFileInfo(review->material).completeBaseName() + "-prism.gob";
            const auto path = QFileDialog::getSaveFileName(&dialog, QObject::tr("Save a new review copy"),
                leaf, QObject::tr("Material review (*.gob)"), nullptr, QFileDialog::DontConfirmOverwrite);
            if ( path.isEmpty() ) return;
            if ( !isCurrent() )
            {
                throw std::runtime_error("Selection or project changed. Close this review and capture again.");
            }
            savePrismReview(*review, path);
            if ( launch && !QProcess::startDetached(cli, prismArguments(path), QFileInfo(cli).absolutePath()) )
            {
                outcome->setText(QObject::tr("Saved %1. Prism did not start. Open this GOB manually.").arg(path));
                return;
            }
            dialog.accept();
        }
        catch ( const std::exception& error )
        {
            outcome->setText(QString::fromUtf8(error.what()));
        }
    };
    QObject::connect(save, &QPushButton::clicked, &dialog, [&] { publish(false); });
    QObject::connect(open, &QPushButton::clicked, &dialog, [&] { publish(true); });

    QFutureWatcher<Prepared> watcher;
    QObject::connect(&watcher, &QFutureWatcher<Prepared>::finished, &dialog, [&]
    {
        auto result = watcher.future().takeResult();
        try
        {
            if ( !isCurrent() )
            {
                status->setText(QObject::tr("This selection changed. Close the review and capture it again."));
                return;
            }
            review = std::move(result.review);
            status->setText(review ? review->details : result.error);
            refresh();
        }
        catch ( const std::exception& error )
        {
            status->setText(QString::fromUtf8(error.what()));
        }
    });
    watcher.setFuture(detail::runPreviewWorkerTask([name, model, capture = std::move(capture)]
    {
        Prepared result;
        try
        {
            result.review = preparePrismReview(capture(), name, model);
        }
        catch ( const std::exception& error )
        {
            result.error = QString::fromUtf8(error.what());
        }
        catch ( ... )
        {
            result.error = QObject::tr("Material capture failed.");
        }
        return result;
    }));
    dialog.exec();
}

}
