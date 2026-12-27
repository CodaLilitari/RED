#pragma once

#include "sed/assets/mat.hpp"
#include "sed/assets/resource_locator.hpp"

#include <QByteArray>
#include <QColor>
#include <QImage>
#include <QSize>
#include <QString>

#include <filesystem>
#include <memory>
#include <string>

namespace sed::ui::resources
{

struct ModelUvMaterialRequest
{
    std::shared_ptr<const assets::ResourceLocator> resources;
    std::string materialName;
    std::string paletteName;
    std::filesystem::path materialPath;
    std::filesystem::path palettePath;
    std::shared_ptr<const assets::ResourceLocator> paletteResources{}; // Optional independent picker dependency lookup.
};

struct ModelUvMaterialSource
{
    assets::ResourceReadOrigin origin;
    QString sha256;
    QString description;
    QByteArray payload; // Original bounded capture, shared by value with a Prism review.
};

struct ModelUvMaterialCapture
{
    QImage image;
    QSize sourceSize{0, 0};
    assets::MatPreviewKind kind{};
    std::uint8_t solidColorIndex{};
    QColor solidColor;
    ModelUvMaterialSource material;
    ModelUvMaterialSource palette;
    QString colorsUnavailable;
};

// Capture a full project CMP with the same byte budget and origin reporting.
ModelUvMaterialSource captureProjectPalette(const assets::ResourceLocator& resources, const std::string& name);

// Nonempty native paths explicitly override the corresponding project resource.
// Bad MAT input throws. A missing or invalid CMP leaves the decoded source geometry available.
ModelUvMaterialCapture captureModelUvMaterial(const ModelUvMaterialRequest& request);

}
