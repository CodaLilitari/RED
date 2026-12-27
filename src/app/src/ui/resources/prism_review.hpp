#pragma once

#include "ui/resources/model_uv_material.hpp"
#include "sed/level.hpp"

#include <QByteArray>
#include <QStringList>

#include <functional>
#include <optional>
#include <utility>

class QWidget;

namespace sed::ui::resources
{

struct PrismSelection
{
    std::shared_ptr<const assets::ResourceLocator> resources;
    std::string name;
    std::string palette;
    std::optional<std::filesystem::path> root{};
    std::optional<std::size_t> archive{};
    std::optional<std::filesystem::path> preferred{};
    std::optional<ProjectType> project{};
};

// Model Studio reuses the exact reviewed swatch. The picker can additionally
// capture a DroidWorks paint pair and its separate light table.
struct PrismCapture : ModelUvMaterialCapture
{
    PrismCapture(ModelUvMaterialCapture source) : ModelUvMaterialCapture(std::move(source)) {}

    std::optional<ProjectType> project{};
    QString droidFolder;
    QString peerName;
    ModelUvMaterialSource peer;
    ModelUvMaterialSource texturePalette;
    QStringList notes;
};

PrismCapture capturePrismSelection(const PrismSelection& selection);

// Local review copy. No source paths, project content or commands are stored in the GOB.
struct PrismReview
{
    QByteArray gob;
    QString material;
    bool hasPalette{};
    QString details;
};

PrismReview preparePrismReview(const PrismCapture& capture, const QString& name, bool model);
void savePrismReview(const PrismReview& review, const QString& destination);
QStringList prismArguments(const QString& destination);
void checkPrismExecutable(const QString& path);

// capture runs in the preview pool. isCurrent runs on the GUI thread, including after any file dialog.
void reviewInPrism(QWidget* parent, const QString& name, bool model,
    std::function<PrismCapture()> capture, std::function<bool()> isCurrent);

}
