#pragma once

#include "ui/resources/model_uv_material.hpp"

#include <QByteArray>
#include <QStringList>

#include <functional>
#include <optional>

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
};

ModelUvMaterialCapture capturePrismSelection(const PrismSelection& selection);

// Local review copy. No source paths, project content or commands are stored alongside the MAT and optional CMP.
struct PrismReview
{
    QByteArray gob;
    QString material;
    bool hasPalette{};
    QString details;
};

PrismReview preparePrismReview(const ModelUvMaterialCapture& capture, const QString& name, bool model);
void savePrismReview(const PrismReview& review, const QString& destination);
QStringList prismArguments(const QString& destination);
void checkPrismExecutable(const QString& path);

// capture runs in the preview pool. isCurrent runs on the GUI thread, including after any file dialog.
void reviewInPrism(QWidget* parent, const QString& name, bool model,
    std::function<ModelUvMaterialCapture()> capture, std::function<bool()> isCurrent);

}
