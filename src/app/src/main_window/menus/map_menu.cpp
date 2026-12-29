#include "main_window/common.hpp"
#include "ui/shortcuts/key_sequence_display.hpp"
#include "ui/episode/episode_editor.hpp"
#include "ui/episode/gameplay_publication.hpp"
#include "ui/layers/layer_color_utils.hpp"
#include "ui/lighting/light_bake_utils.hpp"

#include "sed/assets/3do.hpp"
#include "sed/assets/cmp.hpp"
#include "sed/assets/gob.hpp"
#include "sed/assets/mat.hpp"
#include "sed/assets/mat_palette_check.hpp"
#include "sed/assets/mat_recipe.hpp"
#include "sed/assets/model_parsec_lint.hpp"
#include "sed/assets/model_topology_tools.hpp"
#include "sed/assets/png.hpp"
#include "sed/assets/cog_target.hpp"
#include "sed/assets/runtime_cog_trace.hpp"
#include "sed/assets/template_provenance.hpp"
#include "sed/assets/thing_resize_variant.hpp"
#include "sed/assets/model_builder_ops.hpp"
#include "sed/assets/model_uv_projection.hpp"
#include "sed/assets/gltf_level_export.hpp"
#include "sed/level/assembly_preset.hpp"
#include "sed/level/cog_logical_bindings.hpp"
#include "sed/level/cog_lowering.hpp"
#include "sed/level/enclosed_structure_cuts.hpp"
#include "sed/level/gameplay_assistants.hpp"
#include "sed/level/geosith_gameplay_assistants.hpp"
#include "sed/level/level_health_metrics.hpp"
#include "sed/level/lighting_loss_cuts.hpp"
#include "sed/level/parity_gap_builders.hpp"
#include "sed/level/retail_and_portal_hygiene.hpp"
#include "sed/level/scatter_and_arrays.hpp"
#include "sed/level/seam_conform.hpp"
#include "sed/level/sector_bevel.hpp"
#include "sed/level/sky_panorama_tools.hpp"
#include "sed/level/spatial_audio_tools.hpp"
#include "sed/level/spline_corridor.hpp"
#include "sed/level/static_thing_and_headroom.hpp"
#include "sed/level/statistics.hpp"
#include "sed/level/surface_shell_tools.hpp"
#include "sed/level/surface_texture_bake.hpp"
#include "sed/level/uv_chain_stitch.hpp"
#include "sed/level/wall_patch_simplify.hpp"
#include "sed/level/water_fill_solver.hpp"
#include "sed/render/floorplan_export.hpp"
#include "ui/assistants/cog_trace_review.hpp"
#include "ui/audio/app_sound_player.hpp"
#include "ui/viewport/shown_mat_units.hpp"

#include <QApplication>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QTreeWidget>
#include <QTreeWidgetItem>

#include <cctype>
#include <fstream>
#include <iterator>
#include <cstring>
#include <map>
#include <set>
#include <utility>

namespace sed {

void MainWindow::setupMapMenu(QMenu *mapMenu, QMenu *editMenu) {
  if (!mapMenu || !editMenu) {
    return;
  }

  // Step 1: prepare the layer editor dialog workflow shared by the menu action.
  auto openLayerManager = [this]() {
    if (!documentEditingAllowed()) {
      return;
    }
    const Level &level = document_.level();
    const bool levelHadNoLayers = level.layers.empty();

    // Build a normalized draft without mutating the document. Imported
    // files may contain sparse or malformed authored layer indices; those
    // repairs are committed later as part of the same Undo transaction as
    // the user's layout changes.
    Level normalizedLevel = level;
    if (normalizedLevel.layers.empty()) {
      normalizedLevel.layers.push_back("Main");
    }
    normalizedLevel.addMissingLayers();

    const std::vector<std::string> currentNames = normalizedLevel.layers;
    const std::vector<std::size_t> currentUsage =
        normalizedLevel.layerUsageCounts();

    std::vector<bool> currentVisible(currentNames.size(), true);
    std::vector<bool> currentLocked(currentNames.size(), false);
    std::vector<QColor> currentColors(currentNames.size());
    for (std::size_t i = 0; i < currentNames.size(); ++i) {
      if (i < layerVisible_.size()) {
        currentVisible[i] = layerVisible_[i];
      }
      if (i < layerLocked_.size()) {
        currentLocked[i] = layerLocked_[i];
      }
      if (i < layerColors_.size() && layerColors_[i].isValid()) {
        currentColors[i] = layerColors_[i];
      } else {
        currentColors[i] = ui::layers::defaultLayerColor(i);
      }
      currentColors[i].setAlpha(255);
    }

    QDialog dialog(this);
    dialog.setWindowTitle("Layers");
    dialog.setModal(true);
    dialog.resize(560, 420);
    dialog.setMinimumSize(460, 320);

    auto *root = new QVBoxLayout(&dialog);
    root->setContentsMargins(10, 10, 10, 10);
    root->setSpacing(8);

    auto *table = new QTreeWidget(&dialog);
    table->setObjectName("layer_editor_table");
    table->setColumnCount(4);
    table->setHeaderLabels({"Layer", "Visible", "Locked", "Color"});
    table->setRootIsDecorated(false);
    table->setUniformRowHeights(true);
    table->setAlternatingRowColors(true);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setEditTriggers(QAbstractItemView::DoubleClicked |
                           QAbstractItemView::EditKeyPressed);
    table->setDragDropMode(QAbstractItemView::InternalMove);
    table->setDefaultDropAction(Qt::MoveAction);
    table->setDragDropOverwriteMode(false);
    table->setDropIndicatorShown(true);
    table->setStyleSheet(
        "QTreeWidget#layer_editor_table {"
        " background-color: #2b2b2b;"
        " alternate-background-color: #303030;"
        " border: 1px solid #202020;"
        " border-radius: 6px;"
        "}"
        "QTreeWidget#layer_editor_table::item {"
        " border-bottom: 1px solid rgba(214, 218, 224, 36);"
        "}"
        "QTreeWidget#layer_editor_table::item:selected {"
        " background-color: rgba(150, 156, 164, 104);"
        " color: #ffffff;"
        "}"
        "QTreeWidget#layer_editor_table::item:selected:active {"
        " background-color: rgba(150, 156, 164, 104);"
        " color: #ffffff;"
        "}"
        "QTreeWidget#layer_editor_table::item:selected:!active {"
        " background-color: rgba(150, 156, 164, 72);"
        " color: #ffffff;"
        "}");
    class LayerTableDelegate final : public QStyledItemDelegate {
    public:
      using QStyledItemDelegate::QStyledItemDelegate;

      QWidget *createEditor(QWidget *parent, const QStyleOptionViewItem &option,
                            const QModelIndex &index) const override {
        if (index.column() != 0) {
          return nullptr;
        }
        return QStyledItemDelegate::createEditor(parent, option, index);
      }
    };
    table->setItemDelegate(new LayerTableDelegate(table));
    table->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    table->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    table->header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    table->header()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    root->addWidget(table, 1);

    auto makeDefaultLayerName = [](const std::size_t index) -> QString {
      return QString("Layer%1").arg(static_cast<int>(index));
    };

    auto refreshColorCell = [](QTreeWidgetItem *item,
                               const QColor &color) -> void {
      if (!item) {
        return;
      }

      QColor c = color;
      if (!c.isValid()) {
        c = QColor(180, 180, 180);
      }
      c.setAlpha(255);

      constexpr int swatchW = 22;
      constexpr int swatchH = 14;
      const qreal dpr =
          std::max<qreal>(1.0, qApp ? qApp->devicePixelRatio() : 1.0);

      QPixmap swatch(static_cast<int>(std::ceil(swatchW * dpr)),
                     static_cast<int>(std::ceil(swatchH * dpr)));
      swatch.setDevicePixelRatio(dpr);
      swatch.fill(Qt::transparent);
      {
        QPainter painter(&swatch);
        painter.setRenderHint(QPainter::Antialiasing, true);
        painter.setPen(QPen(QColor(6, 8, 10, 210), 1.0));
        painter.setBrush(c);
        painter.drawRoundedRect(QRectF(1.0, 1.0, swatchW - 2.0, swatchH - 2.0),
                                2.5, 2.5);
      }

      item->setData(3, Qt::UserRole, c);
      item->setText(3, QString{});
      item->setData(3, Qt::DecorationRole, swatch);
      item->setToolTip(3, c.name(QColor::HexRgb).toUpper());
      item->setTextAlignment(3, Qt::AlignCenter);
      item->setSizeHint(3, QSize(42, 20));
      item->setBackground(3, QBrush());
      item->setForeground(3, QBrush());
    };

    constexpr int kOriginalLayerRole = Qt::UserRole + 1;
    constexpr int kLayerUsageRole = Qt::UserRole + 2;

    auto addRow = [table,
                   refreshColorCell](const QString &name, const bool visible,
                                     const bool locked, const QColor &color,
                                     const std::int32_t originalLayer,
                                     const std::size_t usage) -> void {
      auto *item = new QTreeWidgetItem();
      item->setText(0, name);
      item->setFlags((item->flags() | Qt::ItemIsEditable |
                      Qt::ItemIsUserCheckable | Qt::ItemIsDragEnabled) &
                     ~Qt::ItemIsDropEnabled);
      item->setData(0, kOriginalLayerRole, originalLayer);
      item->setData(0, kLayerUsageRole, static_cast<qulonglong>(usage));
      item->setCheckState(1, visible ? Qt::Checked : Qt::Unchecked);
      item->setCheckState(2, locked ? Qt::Checked : Qt::Unchecked);
      const QString ownerText =
          usage == 1
              ? QStringLiteral("1 Sector, Thing, or light uses this layer.")
              : QStringLiteral("%1 Sectors, Things, or lights use this layer.")
                    .arg(static_cast<qulonglong>(usage));
      item->setToolTip(0, ownerText);
      refreshColorCell(item, color);
      table->addTopLevelItem(item);
    };

    for (std::size_t i = 0; i < currentNames.size(); ++i) {
      const QString name = QString::fromStdString(
          currentNames[i].empty() ? ("Layer" + std::to_string(i))
                                  : currentNames[i]);
      addRow(name, currentVisible[i], currentLocked[i], currentColors[i],
             static_cast<std::int32_t>(i),
             i < currentUsage.size() ? currentUsage[i] : 0);
    }

    connect(table, &QTreeWidget::itemClicked, &dialog,
            [table, refreshColorCell](QTreeWidgetItem *item, const int column) {
              if (!item || column != 3) {
                return;
              }

              QColor current = item->data(3, Qt::UserRole).value<QColor>();
              if (!current.isValid()) {
                current =
                    ui::layers::defaultLayerColor(static_cast<std::size_t>(
                        std::max(0, table->indexOfTopLevelItem(item))));
              }

              QColor chosen =
                  QColorDialog::getColor(current, table, "Select layer color");
              if (!chosen.isValid()) {
                return;
              }

              chosen.setAlpha(255);
              refreshColorCell(item, chosen);
            });

    auto *buttonRow = new QWidget(&dialog);
    auto *buttonLayout = new QHBoxLayout(buttonRow);
    buttonLayout->setContentsMargins(0, 0, 0, 0);
    buttonLayout->setSpacing(6);

    auto *addBtn = new QPushButton("Add Layer", buttonRow);
    addBtn->setObjectName("layer_editor_add");
    connect(addBtn, &QPushButton::clicked, &dialog,
            [table, addRow, makeDefaultLayerName]() {
              const std::size_t row = static_cast<std::size_t>(
                  std::max(0, table->topLevelItemCount()));
              addRow(makeDefaultLayerName(row), true, false,
                     ui::layers::defaultLayerColor(row), -1, 0);
              if (QTreeWidgetItem *item =
                      table->topLevelItem(static_cast<int>(row))) {
                table->setCurrentItem(item);
                table->editItem(item, 0);
              }
            });
    buttonLayout->addWidget(addBtn);

    auto *deleteBtn = new QPushButton("Delete Layer", buttonRow);
    deleteBtn->setObjectName("layer_editor_delete");
    deleteBtn->setToolTip("Delete the selected layer. Layers containing "
                          "Sectors, Things, or lights cannot be deleted.");
    connect(deleteBtn, &QPushButton::clicked, &dialog, [table, &dialog]() {
      QTreeWidgetItem *item = table->currentItem();
      if (!item) {
        return;
      }
      if (table->topLevelItemCount() <= 1) {
        QMessageBox::information(&dialog, "Keep one layer",
                                 "A level must retain at least one layer.");
        return;
      }

      const qulonglong usage = item->data(0, kLayerUsageRole).toULongLong();
      if (usage != 0) {
        QMessageBox::information(
            &dialog, "Layer is in use",
            QString("This layer contains %1 Sector(s), Thing(s), or light(s). "
                    "Move those objects to another layer before deleting it.")
                .arg(usage));
        return;
      }

      const int row = table->indexOfTopLevelItem(item);
      delete table->takeTopLevelItem(row);
      if (table->topLevelItemCount() > 0) {
        table->setCurrentItem(
            table->topLevelItem(std::min(row, table->topLevelItemCount() - 1)));
      }
    });
    buttonLayout->addWidget(deleteBtn);

    auto *compactBtn = new QPushButton("Compact Unused", buttonRow);
    compactBtn->setObjectName("layer_editor_compact");
    compactBtn->setToolTip(
        "Remove every unused layer and compact the remaining layer indices. At "
        "least one layer is always retained.");
    connect(compactBtn, &QPushButton::clicked, &dialog, [table]() {
      int retained = table->topLevelItemCount();
      for (int row = table->topLevelItemCount() - 1; row >= 0; --row) {
        QTreeWidgetItem *item = table->topLevelItem(row);
        if (!item || item->data(0, kLayerUsageRole).toULongLong() != 0 ||
            retained <= 1) {
          continue;
        }
        delete table->takeTopLevelItem(row);
        --retained;
      }
      if (table->topLevelItemCount() > 0 && !table->currentItem()) {
        table->setCurrentItem(table->topLevelItem(0));
      }
    });
    buttonLayout->addWidget(compactBtn);

    auto moveCurrentRow = [table](const int delta) {
      QTreeWidgetItem *item = table->currentItem();
      if (!item) {
        return;
      }
      const int source = table->indexOfTopLevelItem(item);
      const int destination = source + delta;
      if (source < 0 || destination < 0 ||
          destination >= table->topLevelItemCount()) {
        return;
      }
      item = table->takeTopLevelItem(source);
      table->insertTopLevelItem(destination, item);
      table->setCurrentItem(item);
    };

    auto *moveUpBtn = new QPushButton("Up", buttonRow);
    moveUpBtn->setObjectName("layer_editor_move_up");
    moveUpBtn->setToolTip("Move the selected layer earlier. You can also drag "
                          "rows to reorder layers.");
    connect(moveUpBtn, &QPushButton::clicked, &dialog,
            [moveCurrentRow]() { moveCurrentRow(-1); });
    buttonLayout->addWidget(moveUpBtn);

    auto *moveDownBtn = new QPushButton("Down", buttonRow);
    moveDownBtn->setObjectName("layer_editor_move_down");
    moveDownBtn->setToolTip("Move the selected layer later. You can also drag "
                            "rows to reorder layers.");
    connect(moveDownBtn, &QPushButton::clicked, &dialog,
            [moveCurrentRow]() { moveCurrentRow(1); });
    buttonLayout->addWidget(moveDownBtn);
    buttonLayout->addStretch(1);
    root->addWidget(buttonRow);

    auto *dialogButtons = new QDialogButtonBox(
        QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    connect(dialogButtons, &QDialogButtonBox::accepted, &dialog,
            &QDialog::accept);
    connect(dialogButtons, &QDialogButtonBox::rejected, &dialog,
            &QDialog::reject);
    root->addWidget(dialogButtons);

    if (dialog.exec() != QDialog::Accepted) {
      return;
    }

    std::vector<std::string> nextNames{};
    std::vector<QTreeWidgetItem *> orderedItems{};
    std::vector<std::int32_t> oldToNew(currentNames.size(), -1);
    nextNames.reserve(static_cast<std::size_t>(table->topLevelItemCount()));
    orderedItems.reserve(static_cast<std::size_t>(table->topLevelItemCount()));

    for (int row = 0; row < table->topLevelItemCount(); ++row) {
      QTreeWidgetItem *item = table->topLevelItem(row);
      if (!item) {
        continue;
      }

      QString name = item->text(0).trimmed();
      if (name.isEmpty()) {
        name = makeDefaultLayerName(static_cast<std::size_t>(row));
      }

      nextNames.push_back(name.toStdString());
      orderedItems.push_back(item);

      const std::int32_t original = item->data(0, kOriginalLayerRole).toInt();
      if (original >= 0 &&
          static_cast<std::size_t>(original) < oldToNew.size()) {
        oldToNew[static_cast<std::size_t>(original)] =
            static_cast<std::int32_t>(nextNames.size() - 1);
      }
    }

    if (nextNames.empty()) {
      nextNames.push_back("Main");
    }

    ui::layers::LayerVisualState nextVisual = ui::layers::remapLayerVisualState(
        oldToNew, nextNames.size(), currentVisible, currentLocked,
        currentColors);
    for (std::size_t row = 0; row < orderedItems.size(); ++row) {
      QTreeWidgetItem *item = orderedItems[row];
      nextVisual.visible[row] = item->checkState(1) != Qt::Unchecked;
      nextVisual.locked[row] = item->checkState(2) == Qt::Checked;

      QColor color = item->data(3, Qt::UserRole).value<QColor>();
      if (!color.isValid()) {
        color = nextVisual.colors[row];
      }
      color.setAlpha(255);
      nextVisual.colors[row] = color;
    }

    const auto originalLayerMalformed =
        [&level](const std::int32_t layerIndex) noexcept {
          return layerIndex < 0 ||
                 static_cast<std::size_t>(layerIndex) >= level.layers.size();
        };
    const bool normalizationRequired =
        levelHadNoLayers ||
        std::ranges::any_of(level.sectors,
                            [&](const Sector &sector) {
                              return originalLayerMalformed(sector.layer);
                            }) ||
        std::ranges::any_of(level.things,
                            [&](const Thing &thing) {
                              return originalLayerMalformed(thing.layer);
                            }) ||
        std::ranges::any_of(level.lights, [&](const SedLight &light) {
          return originalLayerMalformed(light.layer);
        });
    const bool indexLayoutChanged = std::ranges::any_of(
        oldToNew,
        [index = std::size_t{0}](const std::int32_t destination) mutable {
          return destination != static_cast<std::int32_t>(index++);
        });
    const bool layoutChanged = normalizationRequired ||
                               nextNames != currentNames || indexLayoutChanged;

    const std::unordered_set<std::int32_t> oldHiddenLayers =
        ui::layers::hiddenLayersFromVisibility(currentVisible);
    const std::unordered_set<std::int32_t> nextHiddenLayers =
        ui::layers::hiddenLayersFromVisibility(nextVisual.visible);
    const std::uint64_t layerHistoryBeforeSignature = document_.undoSignature();
    LayerVisualHistoryState layerHistoryBefore{
        currentVisible,
        currentLocked,
        currentColors,
    };
    LayerVisualHistoryByAfter stagedLayerHistoryByAfter{};
    LayerVisualHistoryAfterByBefore stagedLayerHistoryAfterByBefore{};

    if (layoutChanged)
    {
      const std::uint64_t layerAttachmentBytes =
          layerVisualHistoryTransitionOwnedBytes(layerHistoryBefore, nextVisual);
      if (!canFitCleaveWorkspaceAttachmentBudget(layerAttachmentBytes, true))
      {
        QMessageBox::warning(
            this, "Layer history limit reached",
            "The Layer change was not applied because its undo presentation would exceed the bounded workspace-history limit.");
        return;
      }
      try
      {
        layerVisualHistoryByAfterSignature_.reserve(
            layerVisualHistoryByAfterSignature_.size() + 1u);
        layerVisualHistoryAfterByBeforeSignature_.reserve(
            layerVisualHistoryAfterByBeforeSignature_.size() + 1u);
        stagedLayerHistoryByAfter.reserve(1u);
        stagedLayerHistoryAfterByBefore.reserve(1u);
        LayerVisualHistoryTransition stagedTransition{};
        stagedTransition.beforeSignature = layerHistoryBeforeSignature;
        stagedTransition.before = std::move(layerHistoryBefore);
        stagedTransition.after = nextVisual;
        stagedLayerHistoryByAfter.emplace(0u, std::move(stagedTransition));
        stagedLayerHistoryAfterByBefore.emplace(0u, 0u);
      }
      catch (const std::exception&)
      {
        QMessageBox::warning(
            this, "Layer update failed",
            "The Layer change was not applied because its undo presentation could not be reserved.");
        return;
      }
    }

    if (layoutChanged) {
      const std::string nextVisibility = ui::layers::buildLayerVisibilityString(
          nextNames.size(), nextVisual.visible);
      const bool applied = document_.applyUndoable(
          "Layers: Changed", editor::DocumentDirty::All,
          [nextNames, oldToNew,
           nextVisibility](editor::DocumentState &state) -> bool {
            if (state.level.layers.empty()) {
              state.level.layers.push_back("Main");
            }
            state.level.addMissingLayers();
            if (!state.level.remapLayers(nextNames, oldToNew)) {
              return false;
            }
            state.level.lvisstring = nextVisibility;
            return true;
          });
      if (!applied) {
        QMessageBox::warning(
            this, "Layer update failed",
            "Could not apply the layer layout. A referenced layer may have "
            "changed while the dialog was open.");
        return;
      }

      scheduleRebuildChecks(editor::DocumentDirty::All);
      refreshWindowTitle();
    }

    layerVisible_ = std::move(nextVisual.visible);
    layerLocked_ = std::move(nextVisual.locked);
    layerColors_ = std::move(nextVisual.colors);

    if (layoutChanged) {
      if (thingPlacementLayerOverride_ >= 0) {
        const std::size_t oldPlacementLayer =
            static_cast<std::size_t>(thingPlacementLayerOverride_);
        thingPlacementLayerOverride_ = oldPlacementLayer < oldToNew.size()
                                           ? oldToNew[oldPlacementLayer]
                                           : -1;
      }
      if (const auto identity = document_.historyTransitionIdentityAtDepth(
              document_.undoDepth()))
      {
        publishPreallocatedLayerVisualHistoryTransition(
            layerHistoryBeforeSignature,
            document_.undoSignature(),
            identity->recordId,
            stagedLayerHistoryByAfter,
            stagedLayerHistoryAfterByBefore);
      }
    }
    persistLayerColors();

    syncLayerViewState();
    if (layoutChanged && glView_ && oldHiddenLayers == nextHiddenLayers) {
      // setHiddenLayers() rebuilds when the hidden index set changes.
      // An all-visible reorder still needs fresh per-entity layer IDs in
      // the render meshes and pick metadata.
      glView_->notifyAllMeshesChanged();
    }
    rebuildOutliner();
    rebuildProperties();
    updateEditActions();
  };

  // Step 2: translate the requested lighting scope into a unique unlocked
  // sector list.
  auto collectLightingSectorTargets =
      [this](const int mode) -> std::vector<std::int32_t> {
    // mode: 0 = selected sectors context, 1 = visible layers, 2 = all sectors
    const Level &level = document_.level();
    std::vector<std::int32_t> sectors{};
    sectors.reserve(level.sectors.size());

    auto addSector = [&](const std::int32_t sectorIndex) -> void {
      if (sectorIndex < 0 ||
          static_cast<std::size_t>(sectorIndex) >= level.sectors.size()) {
        return;
      }

      const Sector &sector =
          level.sectors[static_cast<std::size_t>(sectorIndex)];
      if (isLayerLocked(sector.layer)) {
        return;
      }
      sectors.push_back(sectorIndex);
    };

    if (mode == 0) {
      const editor::Selection &sel = document_.selection();
      for (const std::int32_t sectorIndex : sel.sectors) {
        addSector(sectorIndex);
      }
      for (const SurfaceRef &ref : sel.surfaces) {
        addSector(ref.sector);
      }
      for (const editor::SurfaceVertexRef &ref : sel.surfaceVertices) {
        addSector(ref.surface.sector);
      }
    } else if (mode == 1) {
      normalizeLayerVisualState();
      for (std::size_t i = 0; i < level.sectors.size(); ++i) {
        const Sector &sector = level.sectors[i];
        bool visible = true;
        if (sector.layer >= 0 &&
            static_cast<std::size_t>(sector.layer) < layerVisible_.size()) {
          visible = layerVisible_[static_cast<std::size_t>(sector.layer)];
        }
        if (!visible) {
          continue;
        }
        addSector(static_cast<std::int32_t>(i));
      }
    } else {
      for (std::size_t i = 0; i < level.sectors.size(); ++i) {
        addSector(static_cast<std::int32_t>(i));
      }
    }

    std::sort(sectors.begin(), sectors.end());
    sectors.erase(std::unique(sectors.begin(), sectors.end()), sectors.end());
    return sectors;
  };

  // Step 3: ask for the safest recalculation scope and apply it as one undoable
  // edit.
  auto recalcLightingWithScope = [this, collectLightingSectorTargets]() {
    if (!documentEditingAllowed()) {
      return;
    }
    if (editMode_ != EditMode::light) {
      QMessageBox::information(
          this, "Recalculate lighting",
          "Switch to Light edit mode to recalculate baked lighting.");
      return;
    }

    const Level &level = document_.level();
    if (level.sectors.empty()) {
      QMessageBox::information(this, "Recalculate lighting",
                               "No sectors available.");
      return;
    }

    const std::vector<std::int32_t> selectedTargets =
        collectLightingSectorTargets(0);
    const std::vector<std::int32_t> visibleTargets =
        collectLightingSectorTargets(1);
    const std::vector<std::int32_t> allTargets =
        collectLightingSectorTargets(2);

    if (allTargets.empty()) {
      QMessageBox::information(
          this, "Recalculate lighting",
          "No unlocked sectors available for recalculation.");
      return;
    }

    enum class Scope : std::uint8_t { Selected, Visible, All };

    Scope scope = !selectedTargets.empty() ? Scope::Selected : Scope::Visible;

    QMessageBox scopeDialog(this);
    scopeDialog.setWindowTitle("Recalculate lighting");
    scopeDialog.setIcon(QMessageBox::Question);
    scopeDialog.setText(
        "Choose sectors to recalculate with the new lighting algorithm.");
    scopeDialog.setInformativeText("Locked layers are skipped.");

    QPushButton *selectedButton = nullptr;
    if (!selectedTargets.empty()) {
      selectedButton =
          scopeDialog.addButton("Selected sectors", QMessageBox::AcceptRole);
    }
    QPushButton *visibleButton = nullptr;
    if (!visibleTargets.empty()) {
      visibleButton =
          scopeDialog.addButton("Visible layers", QMessageBox::AcceptRole);
    }
    QPushButton *allButton =
        scopeDialog.addButton("All unlocked sectors", QMessageBox::AcceptRole);
    scopeDialog.addButton(QMessageBox::Cancel);

    scopeDialog.exec();

    QAbstractButton *clicked = scopeDialog.clickedButton();
    if (!clicked) {
      return;
    }
    if (clicked == selectedButton) {
      scope = Scope::Selected;
    } else if (clicked == visibleButton) {
      scope = Scope::Visible;
    } else if (clicked == allButton) {
      scope = Scope::All;
    } else {
      return;
    }

    std::vector<std::int32_t> targets{};
    std::string undoLabel{};
    switch (scope) {
    case Scope::Selected:
      targets = selectedTargets;
      undoLabel = ui::lighting::lightBakeUndoLabel(
          ui::lighting::ManualLightBakeScope::selectedSectors);
      break;
    case Scope::Visible:
      targets = visibleTargets;
      undoLabel = ui::lighting::lightBakeUndoLabel(
          ui::lighting::ManualLightBakeScope::visibleSectors);
      break;
    case Scope::All:
      targets = allTargets;
      undoLabel = ui::lighting::lightBakeUndoLabel(
          ui::lighting::ManualLightBakeScope::allSectors);
      break;
    }

    if (targets.empty()) {
      QMessageBox::information(this, "Recalculate lighting",
                               "No unlocked sectors match the chosen scope.");
      return;
    }

    startLightBake(
        std::move(targets), false, {}, {}, std::move(undoLabel));
  };

  // Step 4: wire the visible Map menu actions and refreshable layer submenus.
  auto *layersAction = new QAction("Manage &Layers...", this);
  layersAction->setObjectName("edit.layers");
  connect(layersAction, &QAction::triggered, this,
          [openLayerManager]() { openLayerManager(); });
  mapMenu->addAction(layersAction);

  // E-01: read-only level/selection statistics (Statter/Statman).
  auto *statisticsAction = new QAction("Level &Statistics...", this);
  statisticsAction->setObjectName("map.level_statistics");
  statisticsAction->setToolTip("Show aggregated counts, surface area and bounds for the level and the selected sectors");
  connect(statisticsAction, &QAction::triggered, this, [this]() {
    const Level &level = document_.level();
    const auto summarize = [](const level::LevelStatistics &stats) {
      QString text = QStringLiteral(
          "Sectors: %1\nSurfaces: %2 (adjoined %3, sky %4, fullbright %5)\n"
          "Vertices: %6 (texture %7)\nThings: %8\nLights: %9\nCOGs: %10\n"
          "Surface area: %11")
          .arg(stats.sectors).arg(stats.surfaces).arg(stats.adjoinedSurfaces)
          .arg(stats.skySurfaces).arg(stats.fullyLitSurfaces)
          .arg(stats.vertices).arg(stats.texVertices)
          .arg(stats.things).arg(stats.lights).arg(stats.cogs)
          .arg(stats.surfaceArea, 0, 'f', 3);
      if (stats.hasBounds) {
        text += QStringLiteral("\nBounds: (%1, %2, %3) - (%4, %5, %6)")
            .arg(stats.bounds.x1, 0, 'f', 3).arg(stats.bounds.y1, 0, 'f', 3)
            .arg(stats.bounds.z1, 0, 'f', 3).arg(stats.bounds.x2, 0, 'f', 3)
            .arg(stats.bounds.y2, 0, 'f', 3).arg(stats.bounds.z2, 0, 'f', 3);
      } else {
        text += QStringLiteral("\nBounds: (none)");
      }
      return text;
    };
    QDialog dialog(this);
    dialog.setObjectName("map.level_statistics.dialog");
    dialog.setWindowTitle(QStringLiteral("Level Statistics"));
    auto *layout = new QVBoxLayout(&dialog);
    auto *levelLabel = new QLabel(summarize(level::levelComputeStatistics(level)), &dialog);
    levelLabel->setObjectName("statistics_level");
    layout->addWidget(new QLabel(QStringLiteral("Whole level:"), &dialog));
    layout->addWidget(levelLabel);
    const editor::Selection &selection = document_.selection();
    std::vector<std::int32_t> selected(selection.sectors.begin(), selection.sectors.end());
    auto *selectionLabel = new QLabel(
        selected.empty() ? QStringLiteral("(no sectors selected)")
                         : summarize(level::levelComputeStatistics(level, selected)),
        &dialog);
    selectionLabel->setObjectName("statistics_selection");
    layout->addWidget(new QLabel(QStringLiteral("Selected sectors:"), &dialog));
    layout->addWidget(selectionLabel);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    layout->addWidget(buttons);
    dialog.exec();
  });
  mapMenu->addAction(statisticsAction);

  auto *healthMetricsAction = new QAction("Level &Health Metrics...", this);
  healthMetricsAction->setObjectName("map.level_health_metrics");
  healthMetricsAction->setToolTip(
      "Show structural level-design health metrics (graph loops, shadow coverage, lighting contrast, verticality, MP spawn/weapon spacing).");
  connect(healthMetricsAction, &QAction::triggered, this, [this]() {
    const level::LevelHealthMetrics m = level::levelComputeHealthMetrics(document_.level());
    const QString text = QStringLiteral(
        "Sectors: %1  |  Surfaces: %2\n"
        "Floor area: %3 JKU^2  |  Visible surfaces / 100 JKU^2: %4\n"
        "Distinct materials: %5 (top material share: %6%)\n"
        "Distinct prop templates: %7  |  Distinct floor heights: %8\n"
        "Shadow surface share: %9%  |  Median corner light: %10  |  P90-P10 contrast: %11\n"
        "Within-surface falloff: %12  |  Ambient sound sector share: %13%\n"
        "Sector loops: %14 (%15 / 100 sectors)  |  Dead-end sectors: %16\n"
        "COGs: %17  |  Player starts: %18 (area/start: %19, median spacing: %20 JKU)\n"
        "Weapons: %21 (%22 kinds, %23 / 100 JKU^2, median start->weapon: %24 JKU)")
        .arg(m.sectors).arg(m.surfaces)
        .arg(m.floorAreaJku2, 0, 'f', 2).arg(m.visibleSurfacesPer100Jku2, 0, 'f', 2)
        .arg(m.distinctMaterials).arg(m.topMaterialShare * 100.0, 0, 'f', 1)
        .arg(m.distinctPropModels).arg(m.distinctFloorHeights)
        .arg(m.shadowSurfaceShare * 100.0, 0, 'f', 1).arg(m.medianCornerLight, 0, 'f', 3)
        .arg(m.lightContrastP90MinusP10, 0, 'f', 3)
        .arg(m.meanWithinSurfaceLightFalloff, 0, 'f', 3).arg(m.ambientSoundSectorShare * 100.0, 0, 'f', 1)
        .arg(m.sectorLoopCount).arg(m.sectorLoopsPer100Sectors, 0, 'f', 1).arg(m.deadEndSectors)
        .arg(m.cogInstances).arg(m.playerStarts).arg(m.floorAreaPerStart, 0, 'f', 2)
        .arg(m.medianStartSpacing, 0, 'f', 2)
        .arg(m.weaponPickups).arg(m.distinctWeaponKinds).arg(m.weaponsPer100Jku2, 0, 'f', 2)
        .arg(m.medianStartToWeaponDistance, 0, 'f', 2);
    QMessageBox::information(this, QStringLiteral("Level Health Metrics"), text);
  });
  mapMenu->addAction(healthMetricsAction);

  auto *importCogTraceAction = new QAction("Import Runtime COG &Trace...", this);
  importCogTraceAction->setObjectName("map.import_runtime_cog_trace");
  importCogTraceAction->setToolTip(
      "Load a captured OpenJKDF2/OpenMotS cogtrace log into RED's interactive COG Trace Review dialog.");
  connect(importCogTraceAction, &QAction::triggered, this, [this]() {
    const QString path = QFileDialog::getOpenFileName(
        this, QStringLiteral("Import Runtime COG Trace"), {},
        QStringLiteral("COG Traces (*.txt *.log);;All Files (*)"));
    if ( path.isEmpty() ) return;
    std::ifstream in(path.toStdString(), std::ios::binary);
    if ( !in )
    {
      QMessageBox::warning(this, QStringLiteral("Import Runtime COG Trace"),
          QStringLiteral("Could not open trace file."));
      return;
    }
    const std::string content((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    const assets::RuntimeCogTraceDocument doc = assets::parseRuntimeCogTrace(content);
    if ( !doc.ok )
    {
      QMessageBox::warning(this, QStringLiteral("Import Runtime COG Trace"),
          QString::fromStdString(doc.error));
      return;
    }
    QDialog *review = ui::assistants::createCogTraceReview(
        this, doc.breakpoints, content, {}, {});
    if ( review )
    {
      review->setAttribute(Qt::WA_DeleteOnClose);
      review->show();
    }
  });
  mapMenu->addAction(importCogTraceAction);

  auto *assignLogicalCogsAction = new QAction("Assign Logical COG &IDs", this);
  assignLogicalCogsAction->setObjectName("map.assign_logical_cog_ids");
  connect(assignLogicalCogsAction, &QAction::triggered, this, [this]() {
    if ( !documentEditingAllowed() ) return;
    std::size_t assigned = 0;
    document_.applyUndoable("COG: Assign logical COG IDs", editor::DocumentDirty::Cogs,
        [&](editor::DocumentState &state) -> bool {
          assigned = level::levelEnsureCogLogicalBindings(state.level);
          return assigned > 0;
        });
    statusBar()->showMessage(
        QStringLiteral("Logical COG IDs: %1 assigned (%2 total bindings).")
            .arg(assigned).arg(document_.level().cogLogicalBindings.size()),
        5000);
  });
  mapMenu->addAction(assignLogicalCogsAction);

  auto *lowerSplitCogsAction = new QAction("Lower Split Logical &COGs...", this);
  lowerSplitCogsAction->setObjectName("map.lower_split_cogs");
  connect(lowerSplitCogsAction, &QAction::triggered, this, [this]() {
    const level::CogSourceResolver resolver = [this](const std::string_view name) -> std::optional<std::string> {
      bool tooLarge = false;
      const auto bytes = resources_.tryReadBinary(name, 2u * 1024u * 1024u, tooLarge);
      if ( !bytes || tooLarge ) return std::nullopt;
      return std::string(reinterpret_cast<const char *>(bytes->data()), bytes->size());
    };
    level::CogLoweringOptions options{};
    options.target = assets::cogTargetForProject(document_.level().kind);
    const auto lowered = level::lowerSplitCogBindings(document_.level(), resolver, options);
    if ( !lowered.ok )
    {
      QString details;
      for ( const auto &d : lowered.diagnostics )
        details += QStringLiteral("[%1] %2\n").arg(QString::fromStdString(d.code), QString::fromStdString(d.message));
      QMessageBox::warning(this, QStringLiteral("Lower Split Logical COGs"),
          details.isEmpty() ? QStringLiteral("Lowering failed.") : details);
      return;
    }
    if ( !lowered.generatedScripts.empty() )
    {
      const QString dir = QFileDialog::getExistingDirectory(this, QStringLiteral("Save Generated Lowered COG Scripts"));
      if ( !dir.isEmpty() )
      {
        for ( const auto &s : lowered.generatedScripts )
        {
          std::ofstream out((std::filesystem::path(dir.toStdString()) / s.fileName), std::ios::binary);
          out.write(s.sourceText.data(), static_cast<std::streamsize>(s.sourceText.size()));
        }
      }
    }
    QMessageBox::information(this, QStringLiteral("Lower Split Logical COGs"),
        QStringLiteral("Inspected: %1 | Fan-Out: %2 | Router Proxy: %3 | Primary Only: %4 | Generated scripts: %5")
            .arg(lowered.bindingsInspected).arg(lowered.bindingsExpanded)
            .arg(lowered.bindingsRouted).arg(lowered.bindingsPrimaryOnly)
            .arg(lowered.generatedScripts.size()));
  });
  mapMenu->addAction(lowerSplitCogsAction);

  auto *parsecAuditAction = new QAction("3DO &Parsec Audit...", this);
  parsecAuditAction->setObjectName("map.model_parsec_audit");
  connect(parsecAuditAction, &QAction::triggered, this, [this]() {
    const QString path = QFileDialog::getOpenFileName(this, QStringLiteral("3DO Parsec Audit"), {},
        QStringLiteral("3DO Models (*.3do);;All Files (*)"));
    if ( path.isEmpty() ) return;
    std::ifstream in(path.toStdString(), std::ios::binary);
    const std::string bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    try
    {
      const auto model = assets::loadFrom3DO(std::as_bytes(std::span(bytes.data(), bytes.size())),
          { .lod = 0, .applyHierarchyTransforms = false, .auditSourceRecords = true });
      const auto report = assets::auditModel3doParsec(model);
      QString text = QStringLiteral("Passed: %1 | Errors: %2 | Warnings: %3 | Notes: %4\n")
          .arg(report.passed ? "Yes" : "No").arg(report.errorCount).arg(report.warningCount).arg(report.noteCount);
      for ( std::size_t i = 0; i < std::min<std::size_t>(report.issues.size(), 25u); ++i )
      {
        const auto &iss = report.issues[i];
        text += QStringLiteral("\n[%1] %2").arg(QString::fromStdString(iss.code), QString::fromStdString(iss.message));
      }
      QMessageBox::information(this, QStringLiteral("3DO Parsec Audit"), text);
    }
    catch ( const std::exception &e )
    {
      QMessageBox::warning(this, QStringLiteral("3DO Parsec Audit"), QString::fromUtf8(e.what()));
    }
  });
  mapMenu->addAction(parsecAuditAction);

  auto *modelDissolveAction = new QAction("3DO Coplanar &Dissolve...", this);
  modelDissolveAction->setObjectName("map.model_coplanar_dissolve");
  connect(modelDissolveAction, &QAction::triggered, this, [this]() {
    const QString inPath = QFileDialog::getOpenFileName(this, QStringLiteral("Select Input 3DO"), {},
        QStringLiteral("3DO Models (*.3do);;All Files (*)"));
    if ( inPath.isEmpty() ) return;
    const QString outPath = QFileDialog::getSaveFileName(this, QStringLiteral("Save Dissolved 3DO"), {},
        QStringLiteral("3DO Models (*.3do);;All Files (*)"));
    if ( outPath.isEmpty() ) return;
    std::ifstream in(inPath.toStdString(), std::ios::binary);
    const std::string bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    try
    {
      auto model = assets::loadFrom3DO(std::as_bytes(std::span(bytes.data(), bytes.size())),
          { .lod = 0, .applyHierarchyTransforms = false });
      const auto res = assets::dissolveCoplanarTriangles3do(model);
      if ( !res.ok ) { QMessageBox::warning(this, QStringLiteral("3DO Coplanar Dissolve"), QString::fromStdString(res.error)); return; }
      const std::string saved = assets::saveTo3DO(model);
      std::ofstream out(outPath.toStdString(), std::ios::binary);
      out.write(saved.data(), static_cast<std::streamsize>(saved.size()));
      QMessageBox::information(this, QStringLiteral("3DO Coplanar Dissolve"),
          QStringLiteral("Dissolved %1 triangle pair(s): %2 -> %3 faces.")
              .arg(res.pairsDissolved).arg(res.facesBefore).arg(res.facesAfter));
    }
    catch ( const std::exception &e )
    {
      QMessageBox::warning(this, QStringLiteral("3DO Coplanar Dissolve"), QString::fromUtf8(e.what()));
    }
  });
  mapMenu->addAction(modelDissolveAction);

  auto *modelTransplantAction = new QAction("3DO &Transplant Hierarchy...", this);
  modelTransplantAction->setObjectName("map.model_transplant_hierarchy");
  connect(modelTransplantAction, &QAction::triggered, this, [this]() {
    const QString targetPath = QFileDialog::getOpenFileName(this, QStringLiteral("Select Target 3DO"), {},
        QStringLiteral("3DO Models (*.3do);;All Files (*)"));
    if ( targetPath.isEmpty() ) return;
    const QString donorPath = QFileDialog::getOpenFileName(this, QStringLiteral("Select Donor 3DO"), {},
        QStringLiteral("3DO Models (*.3do);;All Files (*)"));
    if ( donorPath.isEmpty() ) return;
    const QString outPath = QFileDialog::getSaveFileName(this, QStringLiteral("Save Transplanted 3DO"), {},
        QStringLiteral("3DO Models (*.3do);;All Files (*)"));
    if ( outPath.isEmpty() ) return;
    try
    {
      std::ifstream tin(targetPath.toStdString(), std::ios::binary);
      std::ifstream din(donorPath.toStdString(), std::ios::binary);
      const std::string tbytes((std::istreambuf_iterator<char>(tin)), std::istreambuf_iterator<char>());
      const std::string dbytes((std::istreambuf_iterator<char>(din)), std::istreambuf_iterator<char>());
      auto target = assets::loadFrom3DO(std::as_bytes(std::span(tbytes.data(), tbytes.size())), { .lod = 0, .applyHierarchyTransforms = false });
      const auto donor = assets::loadFrom3DO(std::as_bytes(std::span(dbytes.data(), dbytes.size())), { .lod = 0, .applyHierarchyTransforms = false });
      std::vector<assets::HierarchyNodeMapping> mappings;
      for ( std::size_t i = 0; i < donor.nodes.size(); ++i )
      {
        const std::int32_t meshIdx = i < target.meshes.size() ? static_cast<std::int32_t>(i) : -1;
        mappings.push_back({ donor.nodes[i].name, meshIdx, {} });
      }
      const auto res = assets::transplantModelHierarchy(target, donor, mappings);
      if ( !res.ok ) { QMessageBox::warning(this, QStringLiteral("3DO Transplant Hierarchy"), QString::fromStdString(res.error)); return; }
      const std::string saved = assets::saveTo3DO(target);
      std::ofstream out(outPath.toStdString(), std::ios::binary);
      out.write(saved.data(), static_cast<std::streamsize>(saved.size()));
      QMessageBox::information(this, QStringLiteral("3DO Transplant Hierarchy"),
          QStringLiteral("Transplanted %1 hierarchy node(s).").arg(res.nodesTransplanted));
    }
    catch ( const std::exception &e )
    {
      QMessageBox::warning(this, QStringLiteral("3DO Transplant Hierarchy"), QString::fromUtf8(e.what()));
    }
  });
  mapMenu->addAction(modelTransplantAction);

  auto *lightLossCutsAction = new QAction("Adaptive &Lighting-Loss Cuts...", this);
  lightLossCutsAction->setObjectName("map.light_loss_cuts");
  connect(lightLossCutsAction, &QAction::triggered, this, [this]() {
    const auto lossBefore = level::analyzeSurfaceLightingLoss(document_.level());
    if ( lossBefore.empty() )
    {
      QMessageBox::information(this, QStringLiteral("Adaptive Lighting-Loss Cuts"),
          QStringLiteral("No Gouraud lighting-loss surfaces found."));
      return;
    }
    bool ok = false;
    const double threshold = QInputDialog::getDouble(this, QStringLiteral("Adaptive Lighting-Loss Cuts"),
        QStringLiteral("Worst surface maxError: %1 (across %2 faces).\nSubdivide surfaces above error threshold:")
            .arg(lossBefore.front().maxError, 0, 'f', 3).arg(lossBefore.size()),
        0.08, 0.005, 1.0, 3, &ok);
    if ( !ok ) return;
    level::LightingDetailCutResult cutResult{};
    const bool applied = document_.applyUndoable(
        "Map: Adaptive lighting-loss cuts",
        editor::DocumentDirty::LevelGeometry,
        [threshold, &cutResult](editor::DocumentState &state) -> bool {
          level::LightingDetailCutOptions opts{};
          opts.errorThreshold = threshold;
          cutResult = level::levelCutSurfacesForLightingDetail(state.level, opts);
          return cutResult.ok && cutResult.newSurfacesCreated > 0;
        });
    if ( applied )
    {
      glView_->notifyLevelGeometryChanged();
      rebuildOutliner();
      rebuildProperties();
      updateEditActions();
    }
    QMessageBox::information(this, QStringLiteral("Adaptive Lighting-Loss Cuts"),
        QStringLiteral("Subdivided %1 surface(s), created %2 new face(s).\nMax error: %3 -> %4")
            .arg(cutResult.surfacesSubdivided).arg(cutResult.newSurfacesCreated)
            .arg(cutResult.maxErrorBefore, 0, 'f', 4).arg(cutResult.maxErrorAfter, 0, 'f', 4));
  });
  mapMenu->addAction(lightLossCutsAction);

  auto *templateProvenanceAction = new QAction("Template &Provenance Inspector...", this);
  templateProvenanceAction->setObjectName("map.template_provenance");
  connect(templateProvenanceAction, &QAction::triggered, this, [this]() {
    const Thing *selectedThing = nullptr;
    QString initialName;
    if ( !document_.selection().things.empty() )
    {
      const std::int32_t ti = *document_.selection().things.begin();
      if ( ti >= 0 && static_cast<std::size_t>(ti) < document_.level().things.size() )
      {
        selectedThing = &document_.level().things[static_cast<std::size_t>(ti)];
        initialName = QString::fromStdString(
            !selectedThing->templateName.empty() ? selectedThing->templateName : selectedThing->name);
      }
    }
    bool ok = false;
    const QString tplName = QInputDialog::getText(this, QStringLiteral("Template Provenance Inspector"),
        QStringLiteral("Template name:"), QLineEdit::Normal, initialName, &ok).trimmed();
    if ( !ok || tplName.isEmpty() ) return;
    const auto report = assets::resolveTemplateProvenance(
        templates_, document_.level().templates, tplName.toStdString(), selectedThing);
    QStringList chainParts;
    for ( const std::string &step : report.chain ) chainParts.push_back(QString::fromStdString(step));
    QString text = QStringLiteral("Chain: %1\n").arg(chainParts.isEmpty() ? QStringLiteral("(unresolved)") : chainParts.join(" -> "));
    if ( report.missingParent ) text += QStringLiteral("Missing parent: %1\n").arg(QString::fromStdString(*report.missingParent));
    if ( report.hasCycle ) text += QStringLiteral("Warning: inheritance cycle detected and broken.\n");
    text += QStringLiteral("\nEffective Fields (%1):").arg(report.fields.size());
    for ( std::size_t i = 0; i < std::min<std::size_t>(report.fields.size(), 30u); ++i )
    {
      const auto &f = report.fields[i];
      QString line = QStringLiteral("\n  %1 = %2  [%3]")
          .arg(QString::fromStdString(f.name), QString::fromStdString(f.effectiveValue), QString::fromStdString(f.definingSource));
      if ( f.overriddenFrom ) line += QStringLiteral(" (was %1)").arg(QString::fromStdString(*f.overriddenFrom));
      text += line;
    }
    QMessageBox::information(this, QStringLiteral("Template Provenance Inspector"), text);
  });
  mapMenu->addAction(templateProvenanceAction);

  auto *exportFloorplanAction = new QAction("Export Clean &Floorplan / Heightmap PNG...", this);
  exportFloorplanAction->setObjectName("map.export_floorplan");
  connect(exportFloorplanAction, &QAction::triggered, this, [this]() {
    const QStringList modes = { QStringLiteral("China-Ink Floorplan PNG"), QStringLiteral("16-Bit Floor Heightmap PNG") };
    bool ok = false;
    const QString mode = QInputDialog::getItem(this, QStringLiteral("Export Floorplan / Heightmap"),
        QStringLiteral("Export mode:"), modes, 0, false, &ok);
    if ( !ok ) return;
    const QString outPath = QFileDialog::getSaveFileName(this, QStringLiteral("Save Floorplan PNG"), {},
        QStringLiteral("PNG Image (*.png);;All Files (*)"));
    if ( outPath.isEmpty() ) return;
    render::FloorplanExportOptions opts{};
    opts.width = 1024;
    opts.height = 1024;
    const auto res = (mode == modes[1])
        ? render::renderFloorHeightmap16Png(document_.level(), opts)
        : render::renderCleanFloorplanPng(document_.level(), opts);
    if ( res.png.empty() )
    {
      QMessageBox::warning(this, QStringLiteral("Export Floorplan"), QStringLiteral("No sectors rendered into floorplan PNG."));
      return;
    }
    std::ofstream out(outPath.toStdString(), std::ios::binary);
    out.write(reinterpret_cast<const char *>(res.png.data()), static_cast<std::streamsize>(res.png.size()));
    QMessageBox::information(this, QStringLiteral("Export Floorplan"),
        QStringLiteral("Exported %1x%2 PNG (%3 sectors, %4 coplanar adjoins suppressed).")
            .arg(res.width).arg(res.height).arg(res.renderedSectorCount).arg(res.suppressedCoplanarAdjoinCount));
  });
  mapMenu->addAction(exportFloorplanAction);

  auto *convertMat16Action = new QAction("Convert Indexed MAT to &16-bit RGB565...", this);
  convertMat16Action->setObjectName("map.convert_mat_16bit");
  connect(convertMat16Action, &QAction::triggered, this, [this]() {
    const QString matPath = QFileDialog::getOpenFileName(this, QStringLiteral("Select Indexed 8-bit MAT"), {},
        QStringLiteral("MAT Textures (*.mat);;All Files (*)"));
    if ( matPath.isEmpty() ) return;
    const QString cmpPath = QFileDialog::getOpenFileName(this, QStringLiteral("Select Source CMP Colormap"), {},
        QStringLiteral("CMP Colormaps (*.cmp);;All Files (*)"));
    if ( cmpPath.isEmpty() ) return;
    const QString outPath = QFileDialog::getSaveFileName(this, QStringLiteral("Save 16-bit RGB565 MAT"), {},
        QStringLiteral("MAT Textures (*.mat);;All Files (*)"));
    if ( outPath.isEmpty() ) return;
    try
    {
      std::ifstream minf(matPath.toStdString(), std::ios::binary);
      const std::string mbytes((std::istreambuf_iterator<char>(minf)), std::istreambuf_iterator<char>());
      std::ifstream cinf(cmpPath.toStdString(), std::ios::binary);
      const std::string cbytes((std::istreambuf_iterator<char>(cinf)), std::istreambuf_iterator<char>());
      const auto cmpOpt = assets::parseCmp(std::as_bytes(std::span(cbytes.data(), cbytes.size())));
      if ( !cmpOpt )
      {
        QMessageBox::warning(this, QStringLiteral("Convert MAT to 16-bit"), QStringLiteral("Invalid CMP colormap file."));
        return;
      }
      std::vector<std::byte> mvec(mbytes.size());
      if ( !mbytes.empty() ) std::memcpy(mvec.data(), mbytes.data(), mbytes.size());
      const auto mat = assets::MatFile::parse(std::move(mvec), &cmpOpt->palette);
      const auto conv = assets::convertIndexedMatToRgb565Bytes(mat, *cmpOpt, true);
      if ( !conv )
      {
        QMessageBox::warning(this, QStringLiteral("Convert MAT to 16-bit"), QString::fromStdString(conv.error()));
        return;
      }
      std::ofstream out(outPath.toStdString(), std::ios::binary);
      out.write(reinterpret_cast<const char *>(conv->data()), static_cast<std::streamsize>(conv->size()));
      QMessageBox::information(this, QStringLiteral("Convert MAT to 16-bit"),
          QStringLiteral("Promoted '%1' (%2 bytes) to 16-bit true-color MAT.").arg(matPath).arg(conv->size()));
    }
    catch ( const std::exception &e )
    {
      QMessageBox::warning(this, QStringLiteral("Convert MAT to 16-bit"), QString::fromUtf8(e.what()));
    }
  });
  mapMenu->addAction(convertMat16Action);

  auto *thingResizeAction = new QAction("Resize Selected &Thing Family...", this);
  thingResizeAction->setObjectName("map.thing_resize");
  connect(thingResizeAction, &QAction::triggered, this, [this]() {
    if ( !documentEditingAllowed() ) return;
    if ( document_.selection().things.size() != 1 )
    {
      QMessageBox::information(this, QStringLiteral("Resize Thing Family"),
          QStringLiteral("Select exactly one Thing first."));
      return;
    }
    const std::int32_t thingIdx = *document_.selection().things.begin();
    bool ok = false;
    const double scale = QInputDialog::getDouble(this, QStringLiteral("Resize Thing Family"),
        QStringLiteral("Uniform scale factor (0.1 .. 16.0):"), 1.5, 0.1, 16.0, 3, &ok);
    if ( !ok ) return;
    const QString projectDir = QFileDialog::getExistingDirectory(this, QStringLiteral("Select Project Output Directory"));
    if ( projectDir.isEmpty() ) return;
    assets::ThingResizeOptions opts{};
    opts.scale = scale;
    const auto plan = assets::planScaledThingFamily(document_.level(), templates_, resources_, thingIdx, opts);
    if ( !plan.ok )
    {
      QMessageBox::warning(this, QStringLiteral("Resize Thing Family"), QString::fromStdString(plan.error));
      return;
    }
    assets::ThingResizeReceipt receipt{};
    const bool applied = document_.applyUndoable(
        "Map: Resize Thing family",
        editor::DocumentDirty::Things | editor::DocumentDirty::Structure,
        [this, &plan, &projectDir, &receipt](editor::DocumentState &state) -> bool {
          receipt = assets::applyScaledThingFamily(state.level, templates_, plan, std::filesystem::path(projectDir.toStdString()));
          return receipt.ok;
        });
    if ( applied )
    {
      glView_->notifyLevelGeometryChanged();
      rebuildOutliner();
      rebuildProperties();
      updateEditActions();
      QMessageBox::information(this, QStringLiteral("Resize Thing Family"),
          QStringLiteral("Applied '%1' (%2 derived templates, %3 staged file(s)).")
              .arg(QString::fromStdString(receipt.appliedTemplateName))
              .arg(receipt.templatesAdded)
              .arg(receipt.writtenFiles.size()));
    }
    else if ( !receipt.error.empty() )
    {
      QMessageBox::warning(this, QStringLiteral("Resize Thing Family"), QString::fromStdString(receipt.error));
    }
  });
  mapMenu->addAction(thingResizeAction);

  auto *geosithMenu = mapMenu->addMenu("GeoSith &Gameplay Assistants");
  geosithMenu->setObjectName("map.geosith_assistants");

  auto *destructibleWallAction = new QAction("Make &Destructible Wall (Voronoi Shards)...", this);
  destructibleWallAction->setObjectName("map.geosith_destructible_wall");
  connect(destructibleWallAction, &QAction::triggered, this, [this]() {
    if ( !documentEditingAllowed() || document_.selection().sectors.empty() )
    {
      QMessageBox::information(this, QStringLiteral("Destructible Wall"), QStringLiteral("Select one or more wall sectors first."));
      return;
    }
    const auto title = tr("Destructible Wall");
    const auto path = currentPath_;
    if ( path.empty() )
    {
      QMessageBox::information(this, title, tr("Save the level first so RED can write the models and script to its project."));
      return;
    }
    const auto sectors = document_.selection().sectors;
    const auto context = resourceEditorDocumentContextGeneration_;
    const auto history = document_.undoSignature();
    bool ok = false;
    const int shards = QInputDialog::getInt(this, title,
        tr("Voronoi debris shard count (8–64)\nRED will save the models in 3do/ and the script in cog/."), 12, 8, 64, 1, &ok);
    if ( !ok ) return;
    if ( path != currentPath_ || context != resourceEditorDocumentContextGeneration_
        || history != document_.undoSignature() || sectors != document_.selection().sectors || !documentEditingAllowed() )
    {
      QMessageBox::warning(this, title, tr("The level or selection changed. Review the wall sectors again."));
      return;
    }

    const std::vector<std::int32_t> selected(sectors.begin(), sectors.end());
    const auto dirty = editor::DocumentDirty::LevelGeometry | editor::DocumentDirty::Things
        | editor::DocumentDirty::Cogs | editor::DocumentDirty::Structure;
    level::DestructibleWallResult res{};
    try
    {
      // A first Save As can assign the level path before the next resource reload.
      if ( std::ranges::find(resources_.roots(), path.parent_path()) == resources_.roots().end() )
      {
          rebuildResourceLocator(path);
      }
      const auto project = ui::episode::projectDirectoryForLevel(path);
      ui::episode::recoverGameplayFiles(project, recoveryDirectory());
      const bool applied = document_.applyUndoable("Assistant: Destructible Wall", dirty,
          [&](editor::DocumentState& state)
          {
            level::DestructibleWallOptions opts{};
            opts.shardCount = shards;
            res = level::levelMakeDestructibleWall(state.level, selected, opts);
            if ( !res.ok ) return false;
            for ( const auto& tpl : res.registeredTemplates )
            {
              if ( templates_.find(tpl.name) )
              {
                throw std::runtime_error("The project template library already defines " + tpl.name);
              }
            }
            std::vector<ui::episode::GameplayFileChange> files;
            files.push_back({std::filesystem::path("3do") / res.intactModelFileName, std::nullopt,
                std::move(res.intactModel3doText)});
            for ( auto& shard : res.shards )
            {
              files.push_back({std::filesystem::path("3do") / shard.modelFileName, std::nullopt,
                  std::move(shard.model3doText)});
            }
            files.push_back({std::filesystem::path("cog") / res.generatedScriptName, std::nullopt,
                std::move(res.generatedScriptText)});
            ui::episode::publishGeneratedGameplayFiles(project, recoveryDirectory(), resources_, files);
            return true;
          });
      if ( !applied )
      {
        QMessageBox::warning(this, title, QString::fromStdString(res.error));
        return;
      }
    }
    catch ( const std::exception& error )
    {
      QMessageBox::warning(this, title, tr("The wall was not placed.\n%1").arg(QString::fromUtf8(error.what())));
      return;
    }
    publishResourceLocatorSnapshot();
    syncCogScriptWatches();
    if ( glView_ ) glView_->notifyLevelGeometryChanged();
    rebuildOutliner();
    rebuildProperties();
    updateEditActions();
    scheduleRebuildChecks(dirty);
    refreshWindowTitle();
    QMessageBox::information(this, title,
        tr("Created wall Thing #%1 with %2 shards. Saved models in 3do/ and %3 in cog/.")
            .arg(res.wallThingIndex).arg(res.shards.size()).arg(QString::fromStdString(res.generatedScriptName)));
  });
  geosithMenu->addAction(destructibleWallAction);

  auto *slashGrateAction = new QAction("Wire &Slashable Grate Adjoin", this);
  slashGrateAction->setObjectName("map.geosith_slash_grate");
  connect(slashGrateAction, &QAction::triggered, this, [this]() {
    if ( !documentEditingAllowed() || document_.selection().surfaces.size() != 1 )
    {
      QMessageBox::information(this, QStringLiteral("Slashable Grate"), QStringLiteral("Select one adjoined surface first."));
      return;
    }
    const SurfaceRef ref = *document_.selection().surfaces.begin();
    level::GeosithAssistantResult res{};
    const bool applied = document_.applyUndoable(
        "Assistant: Slashable Grate",
        editor::DocumentDirty::LevelGeometry | editor::DocumentDirty::Cogs,
        [ref, &res](editor::DocumentState &state) -> bool {
          res = level::levelSlashGrateAssistant(state.level, ref, {});
          return res.ok;
        });
    if ( applied ) { glView_->notifyLevelGeometryChanged(); rebuildOutliner(); rebuildProperties(); updateEditActions(); }
    else { QMessageBox::warning(this, QStringLiteral("Slashable Grate"), QString::fromStdString(res.error)); }
  });
  geosithMenu->addAction(slashGrateAction);

  auto *conveyorAction = new QAction("Wire &Conveyor Belt...", this);
  conveyorAction->setObjectName("map.geosith_conveyor");
  connect(conveyorAction, &QAction::triggered, this, [this]() {
    if ( !documentEditingAllowed() || document_.selection().surfaces.empty() )
    {
      QMessageBox::information(this, QStringLiteral("Conveyor Belt"), QStringLiteral("Select one or more belt surfaces first."));
      return;
    }
    bool ok = false;
    const double speed = QInputDialog::getDouble(this, QStringLiteral("Conveyor Belt"), QStringLiteral("Belt speed (JKU/s):"), 1.5, 0.1, 20.0, 2, &ok);
    if ( !ok ) return;
    std::vector<SurfaceRef> refs(document_.selection().surfaces.begin(), document_.selection().surfaces.end());
    level::GeosithAssistantResult res{};
    const bool applied = document_.applyUndoable(
        "Assistant: Conveyor Belt",
        editor::DocumentDirty::Cogs,
        [&refs, speed, &res](editor::DocumentState &state) -> bool {
          level::ConveyorAssistantOptions opts{};
          opts.speed = speed;
          res = level::levelConveyorAssistant(state.level, refs, opts);
          return res.ok;
        });
    if ( applied ) { rebuildOutliner(); rebuildProperties(); updateEditActions(); }
    else { QMessageBox::warning(this, QStringLiteral("Conveyor Belt"), QString::fromStdString(res.error)); }
  });
  geosithMenu->addAction(conveyorAction);

  auto *windTunnelAction = new QAction("Wire &Wind Tunnel...", this);
  windTunnelAction->setObjectName("map.geosith_wind_tunnel");
  connect(windTunnelAction, &QAction::triggered, this, [this]() {
    if ( !documentEditingAllowed() || document_.selection().sectors.empty() )
    {
      QMessageBox::information(this, QStringLiteral("Wind Tunnel"), QStringLiteral("Select one or more sectors first."));
      return;
    }
    bool ok = false;
    const double speed = QInputDialog::getDouble(this, QStringLiteral("Wind Tunnel"), QStringLiteral("Updraft speed (0.25..100):"), 4.0, 0.25, 100.0, 2, &ok);
    if ( !ok ) return;
    std::vector<std::int32_t> secVec(document_.selection().sectors.begin(), document_.selection().sectors.end());
    level::GeosithAssistantResult res{};
    const bool applied = document_.applyUndoable(
        "Assistant: Wind Tunnel",
        editor::DocumentDirty::Structure | editor::DocumentDirty::Cogs,
        [&secVec, speed, &res](editor::DocumentState &state) -> bool {
          level::WindTunnelOptions opts{};
          opts.speed = speed;
          res = level::levelWindTunnelAssistant(state.level, secVec, opts);
          return res.ok;
        });
    if ( applied ) { rebuildOutliner(); rebuildProperties(); updateEditActions(); }
    else { QMessageBox::warning(this, QStringLiteral("Wind Tunnel"), QString::fromStdString(res.error)); }
  });
  geosithMenu->addAction(windTunnelAction);

  auto *hazardSectorAction = new QAction("Wire &Hazard Sector (Lava/Acid/Electricity)...", this);
  hazardSectorAction->setObjectName("map.geosith_hazard_sector");
  connect(hazardSectorAction, &QAction::triggered, this, [this]() {
    if ( !documentEditingAllowed() || document_.selection().sectors.empty() )
    {
      QMessageBox::information(this, QStringLiteral("Hazard Sector"), QStringLiteral("Select one or more sectors first."));
      return;
    }
    const QStringList kinds = { QStringLiteral("Lava"), QStringLiteral("Acid"), QStringLiteral("Electricity") };
    bool ok = false;
    const QString picked = QInputDialog::getItem(this, QStringLiteral("Hazard Sector"), QStringLiteral("Hazard type:"), kinds, 0, false, &ok);
    if ( !ok ) return;
    level::HazardSectorOptions opts{};
    if ( picked == kinds[1] ) opts.kind = level::HazardKind::Acid;
    else if ( picked == kinds[2] ) opts.kind = level::HazardKind::Electricity;
    std::vector<std::int32_t> secVec(document_.selection().sectors.begin(), document_.selection().sectors.end());
    level::GeosithAssistantResult res{};
    const bool applied = document_.applyUndoable(
        "Assistant: Hazard Sector",
        editor::DocumentDirty::LevelGeometry | editor::DocumentDirty::Cogs,
        [&secVec, opts, &res](editor::DocumentState &state) -> bool {
          res = level::levelHazardSectorAssistant(state.level, secVec, opts);
          return res.ok;
        });
    if ( applied ) { glView_->notifyLevelGeometryChanged(); rebuildOutliner(); rebuildProperties(); updateEditActions(); }
    else { QMessageBox::warning(this, QStringLiteral("Hazard Sector"), QString::fromStdString(res.error)); }
  });
  geosithMenu->addAction(hazardSectorAction);

  auto *teleporterAction = new QAction("Wire &Teleporter Pair (Selected Ghost Things)", this);
  teleporterAction->setObjectName("map.geosith_teleporter");
  connect(teleporterAction, &QAction::triggered, this, [this]() {
    if ( !documentEditingAllowed() || document_.selection().things.size() != 2 )
    {
      QMessageBox::information(this, QStringLiteral("Teleporter Pair"), QStringLiteral("Select exactly two Things (>= 0.5 JKU apart) first."));
      return;
    }
    auto it = document_.selection().things.begin();
    level::TeleporterAssistantOptions opts{};
    opts.padAThing = *it++;
    opts.padBThing = *it;
    level::GeosithAssistantResult res{};
    const bool applied = document_.applyUndoable(
        "Assistant: Teleporter Pair",
        editor::DocumentDirty::Cogs,
        [opts, &res](editor::DocumentState &state) -> bool {
          res = level::levelTeleporterAssistant(state.level, opts);
          return res.ok;
        });
    if ( applied ) { rebuildOutliner(); rebuildProperties(); updateEditActions(); }
    else { QMessageBox::warning(this, QStringLiteral("Teleporter Pair"), QString::fromStdString(res.error)); }
  });
  geosithMenu->addAction(teleporterAction);

  auto *presetCaptureAction = new QAction("Capture .&redpreset Assembly...", this);
  presetCaptureAction->setObjectName("map.preset_capture");
  connect(presetCaptureAction, &QAction::triggered, this, [this]() {
    if ( document_.selection().sectors.empty() || document_.selection().surfaces.size() != 1 )
    {
      QMessageBox::information(this, QStringLiteral("Capture .redpreset Assembly"),
          QStringLiteral("Select the assembly's sectors AND exactly one mounting-face surface."));
      return;
    }
    const QString outPath = QFileDialog::getSaveFileName(this, QStringLiteral("Save .redpreset Assembly"), {},
        QStringLiteral("RED Assembly Preset (*.redpreset);;All Files (*)"));
    if ( outPath.isEmpty() ) return;
    std::vector<std::int32_t> secs(document_.selection().sectors.begin(), document_.selection().sectors.end());
    std::vector<std::int32_t> ths(document_.selection().things.begin(), document_.selection().things.end());
    const SurfaceRef mountFace = *document_.selection().surfaces.begin();
    level::AssemblyCaptureOptions opts{};
    opts.name = std::filesystem::path(outPath.toStdString()).stem().string();
    const auto cap = level::captureAssemblyPreset(document_.level(), &resources_, secs, mountFace, ths, opts);
    if ( !cap.ok )
    {
      QMessageBox::warning(this, QStringLiteral("Capture .redpreset Assembly"), QString::fromStdString(cap.error));
      return;
    }
    const std::string json = level::serializeAssemblyPresetJson(cap.preset);
    std::ofstream out(outPath.toStdString(), std::ios::binary);
    out.write(json.data(), static_cast<std::streamsize>(json.size()));
    QMessageBox::information(this, QStringLiteral("Capture .redpreset Assembly"),
        QStringLiteral("Captured '%1' (%2 sector(s), %3 Thing(s), %4 COG(s)).")
            .arg(QString::fromStdString(cap.preset.name))
            .arg(cap.preset.sectors.size())
            .arg(cap.preset.things.size())
            .arg(cap.preset.cogs.size()));
  });
  mapMenu->addAction(presetCaptureAction);

  auto *presetMountAction = new QAction("&Mount .redpreset Assembly on Selected Surface...", this);
  presetMountAction->setObjectName("map.preset_mount");
  connect(presetMountAction, &QAction::triggered, this, [this]() {
    if ( !documentEditingAllowed() || document_.selection().surfaces.size() != 1 )
    {
      QMessageBox::information(this, QStringLiteral("Mount .redpreset Assembly"),
          QStringLiteral("Select one target wall surface first."));
      return;
    }
    const QString inPath = QFileDialog::getOpenFileName(this, QStringLiteral("Open .redpreset Assembly"), {},
        QStringLiteral("RED Assembly Preset (*.redpreset);;All Files (*)"));
    if ( inPath.isEmpty() ) return;
    std::ifstream in(inPath.toStdString(), std::ios::binary);
    const std::string bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    std::size_t ws = 0;
    while ( ws < bytes.size() && std::isspace(static_cast<unsigned char>(bytes[ws])) ) ++ws;
    const auto parsed = (ws < bytes.size() && bytes[ws] == '{')
        ? level::deserializeAssemblyPresetJson(bytes)
        : level::deserializeAssemblyPresetBinary(std::as_bytes(std::span(bytes.data(), bytes.size())));
    if ( !parsed.ok )
    {
      QMessageBox::warning(this, QStringLiteral("Mount .redpreset Assembly"), QString::fromStdString(parsed.error));
      return;
    }
    const SurfaceRef targetWall = *document_.selection().surfaces.begin();
    level::AssemblyMountReceipt receipt{};
    const bool applied = document_.applyUndoable(
        "Map: Mount .redpreset assembly",
        editor::DocumentDirty::LevelGeometry | editor::DocumentDirty::Things | editor::DocumentDirty::Cogs,
        [this, &parsed, targetWall, &receipt](editor::DocumentState &state) -> bool {
          level::AssemblyMountOptions opts{};
          if ( !currentPath_.empty() ) opts.projectDir = currentPath_.parent_path();
          receipt = level::mountAssemblyPresetOnSurface(state.level, templates_, parsed.preset, targetWall, {}, opts);
          return receipt.ok;
        });
    if ( applied )
    {
      glView_->notifyLevelGeometryChanged();
      rebuildOutliner();
      rebuildProperties();
      updateEditActions();
      QMessageBox::information(this, QStringLiteral("Mount .redpreset Assembly"),
          QStringLiteral("Mounted '%1' (%2 sector(s), %3 Thing(s), %4 COG(s)).")
              .arg(QString::fromStdString(parsed.preset.name))
              .arg(receipt.mountedSectors.size())
              .arg(receipt.mountedThings.size())
              .arg(receipt.mountedCogs.size()));
    }
    else
    {
      QMessageBox::warning(this, QStringLiteral("Mount .redpreset Assembly"), QString::fromStdString(receipt.error));
    }
  });
  mapMenu->addAction(presetMountAction);

  auto *geosithGeomMenu = mapMenu->addMenu("GeoSith Ge&ometry && Topology");
  geosithGeomMenu->setObjectName("map.geosith_geometry");

  auto *bevelPortalsAction = new QAction("&Bevel Selected Adjoin Opening(s)...", this);
  bevelPortalsAction->setObjectName("map.bevel_portals");
  connect(bevelPortalsAction, &QAction::triggered, this, [this]() {
    if ( !documentEditingAllowed() || document_.selection().surfaces.empty() )
    {
      QMessageBox::information(this, QStringLiteral("Bevel Adjoin Openings"), QStringLiteral("Select one or more adjoined portal surfaces first."));
      return;
    }
    bool ok = false;
    const double width = QInputDialog::getDouble(this, QStringLiteral("Bevel Adjoin Openings"), QStringLiteral("Bevel splay width (JKU):"), 0.15, 0.01, 4.0, 3, &ok);
    if ( !ok ) return;
    const double depth = QInputDialog::getDouble(this, QStringLiteral("Bevel Adjoin Openings"), QStringLiteral("Collar depth (JKU):"), 0.15, 0.01, 4.0, 3, &ok);
    if ( !ok ) return;
    std::vector<SurfaceRef> portals(document_.selection().surfaces.begin(), document_.selection().surfaces.end());
    level::SectorBevelResult res{};
    const bool applied = document_.applyUndoable(
        "Geometry: Bevel adjoin openings",
        editor::DocumentDirty::LevelGeometry,
        [&portals, width, depth, &res](editor::DocumentState &state) -> bool {
          res = level::levelBevelAdjoinOpenings(state.level, portals, width, depth);
          return res.ok;
        });
    if ( applied ) { glView_->notifyLevelGeometryChanged(); rebuildOutliner(); rebuildProperties(); updateEditActions(); }
    else { QMessageBox::warning(this, QStringLiteral("Bevel Adjoin Openings"), QString::fromStdString(res.error)); }
  });
  geosithGeomMenu->addAction(bevelPortalsAction);

  auto *cleaveBeamAction = new QAction("Cleave Enclosed &Beam Between 2 Surfaces...", this);
  cleaveBeamAction->setObjectName("map.cleave_beam");
  connect(cleaveBeamAction, &QAction::triggered, this, [this]() {
    if ( !documentEditingAllowed() || document_.selection().surfaces.size() != 2 )
    {
      QMessageBox::information(this, QStringLiteral("Cleave Enclosed Beam"), QStringLiteral("Select exactly two opposing faces in the same sector."));
      return;
    }
    auto it = document_.selection().surfaces.begin();
    const SurfaceRef a = *it++;
    const SurfaceRef b = *it;
    const auto choice = QMessageBox::question(this, QStringLiteral("Cleave Enclosed Beam"),
        QStringLiteral("Remove beam interior to create a solid pillar/brace? (No = keep hollow adjoined duct)"),
        QMessageBox::Yes | QMessageBox::No | QMessageBox::Cancel);
    if ( choice == QMessageBox::Cancel ) return;
    const bool removeInterior = (choice == QMessageBox::Yes);
    level::EnclosedBeamResult res{};
    const bool applied = document_.applyUndoable(
        "Geometry: Cleave enclosed beam",
        editor::DocumentDirty::LevelGeometry,
        [a, b, removeInterior, &res](editor::DocumentState &state) -> bool {
          res = level::levelCleaveEnclosedBeam(state.level, a, b, removeInterior);
          return res.ok;
        });
    if ( applied ) { glView_->notifyLevelGeometryChanged(); rebuildOutliner(); rebuildProperties(); updateEditActions(); }
    else { QMessageBox::warning(this, QStringLiteral("Cleave Enclosed Beam"), QString::fromStdString(res.error)); }
  });
  geosithGeomMenu->addAction(cleaveBeamAction);

  auto *waterFillAction = new QAction("&Water Fill Flood Solver...", this);
  waterFillAction->setObjectName("map.water_fill");
  connect(waterFillAction, &QAction::triggered, this, [this]() {
    if ( !documentEditingAllowed() || document_.selection().sectors.size() != 1 )
    {
      QMessageBox::information(this, QStringLiteral("Water Fill Solver"), QStringLiteral("Select one seed sector first."));
      return;
    }
    const std::int32_t seedSector = *document_.selection().sectors.begin();
    bool ok = false;
    const double targetZ = QInputDialog::getDouble(this, QStringLiteral("Water Fill Solver"), QStringLiteral("Target water surface Z (JKU):"), 0.0, -1000.0, 1000.0, 3, &ok);
    if ( !ok ) return;
    level::WaterFillSolveResult res{};
    const bool applied = document_.applyUndoable(
        "Geometry: Water fill flood solve",
        editor::DocumentDirty::LevelGeometry | editor::DocumentDirty::Cogs,
        [seedSector, targetZ, &res](editor::DocumentState &state) -> bool {
          level::WaterFillSolveOptions opts{};
          opts.sourceSector = seedSector;
          opts.targetSurfaceZ = targetZ;
          res = level::levelSolveAndBakeWaterFill(state.level, opts);
          return res.ok;
        });
    if ( applied )
    {
      glView_->notifyLevelGeometryChanged();
      rebuildOutliner();
      rebuildProperties();
      updateEditActions();
      QMessageBox::information(this, QStringLiteral("Water Fill Solver"),
          QStringLiteral("Submerged %1 sector(s), cleaved %2 sector(s), created %3 water surface(s).")
              .arg(res.submergedSectors.size()).arg(res.sectorsCleaved).arg(res.waterSurfaces.size()));
    }
    else
    {
      QMessageBox::warning(this, QStringLiteral("Water Fill Solver"), QString::fromStdString(res.error));
    }
  });
  geosithGeomMenu->addAction(waterFillAction);

  auto *simplifyWallsAction = new QAction("&Simplify Coplanar Wall Patches", this);
  simplifyWallsAction->setObjectName("map.simplify_wall_patches");
  connect(simplifyWallsAction, &QAction::triggered, this, [this]() {
    if ( !documentEditingAllowed() ) return;
    std::vector<std::int32_t> secs(document_.selection().sectors.begin(), document_.selection().sectors.end());
    level::WallPatchSimplifyResult res{};
    const bool applied = document_.applyUndoable(
        "Geometry: Simplify coplanar wall patches",
        editor::DocumentDirty::LevelGeometry | editor::DocumentDirty::Cogs,
        [&secs, &res](editor::DocumentState &state) -> bool {
          res = level::levelSimplifyCoplanarWallPatches(state.level, secs, {});
          return res.ok && res.surfacesAfter < res.surfacesBefore;
        });
    if ( applied )
    {
      glView_->notifyLevelGeometryChanged();
      rebuildOutliner();
      rebuildProperties();
      updateEditActions();
    }
    QMessageBox::information(this, QStringLiteral("Simplify Coplanar Wall Patches"),
        QStringLiteral("Processed %1 sector(s): %2 -> %3 surfaces (%4 wall plane(s) simplified).")
            .arg(res.sectorsProcessed).arg(res.surfacesBefore).arg(res.surfacesAfter).arg(res.wallPlanesSimplified));
  });
  geosithGeomMenu->addAction(simplifyWallsAction);

  auto *createPrimitive3doAction = new QAction("Create Multi-LOD &Primitive 3DO...", this);
  createPrimitive3doAction->setObjectName("map.create_primitive_3do");
  connect(createPrimitive3doAction, &QAction::triggered, this, [this]() {
    const QStringList kinds = { QStringLiteral("Box"), QStringLiteral("Cylinder"), QStringLiteral("Sphere"), QStringLiteral("Pyramid") };
    bool ok = false;
    const QString picked = QInputDialog::getItem(this, QStringLiteral("Create Primitive 3DO"), QStringLiteral("Primitive kind:"), kinds, 0, false, &ok);
    if ( !ok ) return;
    const QString outPath = QFileDialog::getSaveFileName(this, QStringLiteral("Save Primitive 3DO"), {},
        QStringLiteral("3DO Models (*.3do);;All Files (*)"));
    if ( outPath.isEmpty() ) return;
    assets::Model3do model{};
    assets::PrimitiveMesh3doOptions opts{};
    if ( picked == kinds[1] ) opts.kind = assets::PrimitiveMesh3doKind::Cylinder;
    else if ( picked == kinds[2] ) opts.kind = assets::PrimitiveMesh3doKind::Sphere;
    else if ( picked == kinds[3] ) opts.kind = assets::PrimitiveMesh3doKind::Pyramid;
    opts.lodCount = 2;
    const auto res = assets::appendPrimitiveMesh3do(model, opts);
    if ( !res.ok ) { QMessageBox::warning(this, QStringLiteral("Create Primitive 3DO"), QString::fromStdString(res.error)); return; }
    const std::string text = !res.serialized3doText.empty() ? res.serialized3doText : assets::saveTo3DO(model);
    std::ofstream out(outPath.toStdString(), std::ios::binary);
    out.write(text.data(), static_cast<std::streamsize>(text.size()));
    QMessageBox::information(this, QStringLiteral("Create Primitive 3DO"),
        QStringLiteral("Saved %1 primitive (%2 LOD tier(s)) to %3.").arg(picked).arg(res.lodModels.size()).arg(outPath));
  });
  geosithGeomMenu->addAction(createPrimitive3doAction);

  auto *communityGeomMenu = mapMenu->addMenu("Community Geometry && &UV Tools");
  communityGeomMenu->setObjectName("map.community_geom_uv");

  auto *insetSurfaceAction = new QAction("&Inset Selected Surface In-Plane...", this);
  insetSurfaceAction->setObjectName("map.surface_inset_plane");
  connect(insetSurfaceAction, &QAction::triggered, this, [this]() {
    if ( !documentEditingAllowed() || document_.selection().surfaces.size() != 1 )
    {
      QMessageBox::information(this, QStringLiteral("In-Plane Surface Inset"), QStringLiteral("Select one surface first."));
      return;
    }
    bool ok = false;
    const double setback = QInputDialog::getDouble(this, QStringLiteral("In-Plane Surface Inset"), QStringLiteral("Perpendicular edge setback (JKU):"), 0.1, 0.005, 8.0, 3, &ok);
    if ( !ok ) return;
    const SurfaceRef target = *document_.selection().surfaces.begin();
    level::InPlaneInsetResult res{};
    const bool applied = document_.applyUndoable(
        "Geometry: In-plane surface inset",
        editor::DocumentDirty::LevelGeometry,
        [target, setback, &res](editor::DocumentState &state) -> bool {
          level::InPlaneInsetOptions opts{};
          opts.setback = setback;
          opts.insetAdjoinPair = true;
          res = level::levelInsetSurfaceInPlane(state.level, target, opts);
          return res.ok;
        });
    if ( applied ) { glView_->notifyLevelGeometryChanged(); rebuildOutliner(); rebuildProperties(); updateEditActions(); }
    else { QMessageBox::warning(this, QStringLiteral("In-Plane Surface Inset"), QString::fromStdString(res.error)); }
  });
  communityGeomMenu->addAction(insetSurfaceAction);

  auto *extrudePointAction = new QAction("Extrude Surface to &Point (Pyramid/Spire)...", this);
  extrudePointAction->setObjectName("map.surface_extrude_point");
  connect(extrudePointAction, &QAction::triggered, this, [this]() {
    if ( !documentEditingAllowed() || document_.selection().surfaces.size() != 1 )
    {
      QMessageBox::information(this, QStringLiteral("Point Extruder"), QStringLiteral("Select one unadjoined surface first."));
      return;
    }
    bool ok = false;
    const double len = QInputDialog::getDouble(this, QStringLiteral("Point Extruder"), QStringLiteral("Extrusion apex height (JKU):"), 1.0, 0.02, 64.0, 3, &ok);
    if ( !ok ) return;
    const SurfaceRef src = *document_.selection().surfaces.begin();
    level::PointExtrudeResult res{};
    const bool applied = document_.applyUndoable(
        "Geometry: Extrude surface to point",
        editor::DocumentDirty::LevelGeometry,
        [src, len, &res](editor::DocumentState &state) -> bool {
          level::PointExtrudeOptions opts{};
          opts.length = len;
          res = level::levelExtrudeSurfaceToPoint(state.level, src, opts);
          return res.ok;
        });
    if ( applied ) { glView_->notifyLevelGeometryChanged(); rebuildOutliner(); rebuildProperties(); updateEditActions(); }
    else { QMessageBox::warning(this, QStringLiteral("Point Extruder"), QString::fromStdString(res.error)); }
  });
  communityGeomMenu->addAction(extrudePointAction);

  auto *buildShellAction = new QAction("Build Transsectoral &Shell...", this);
  buildShellAction->setObjectName("map.build_shell");
  connect(buildShellAction, &QAction::triggered, this, [this]() {
    if ( !documentEditingAllowed() || document_.selection().sectors.empty() )
    {
      QMessageBox::information(this, QStringLiteral("Transsectoral Shell"), QStringLiteral("Select one or more sectors first."));
      return;
    }
    bool ok = false;
    const double thick = QInputDialog::getDouble(this, QStringLiteral("Transsectoral Shell"), QStringLiteral("Outward shell thickness (JKU):"), 0.15, 0.01, 4.0, 3, &ok);
    if ( !ok ) return;
    std::vector<std::int32_t> secs(document_.selection().sectors.begin(), document_.selection().sectors.end());
    level::TranssectoralShellResult res{};
    const bool applied = document_.applyUndoable(
        "Geometry: Build transsectoral shell",
        editor::DocumentDirty::LevelGeometry,
        [&secs, thick, &res](editor::DocumentState &state) -> bool {
          level::TranssectoralShellOptions opts{};
          opts.thickness = thick;
          res = level::levelBuildTranssectoralShell(state.level, secs, opts);
          return res.ok;
        });
    if ( applied ) { glView_->notifyLevelGeometryChanged(); rebuildOutliner(); rebuildProperties(); updateEditActions(); }
    else { QMessageBox::warning(this, QStringLiteral("Transsectoral Shell"), QString::fromStdString(res.error)); }
  });
  communityGeomMenu->addAction(buildShellAction);

  auto *uvStitchAction = new QAction("UV &Chain Stitch (BFS Across Selected Surfaces)", this);
  uvStitchAction->setObjectName("map.uv_stitch_chain");
  connect(uvStitchAction, &QAction::triggered, this, [this]() {
    if ( !documentEditingAllowed() || document_.selection().surfaces.size() < 2 )
    {
      QMessageBox::information(this, QStringLiteral("UV Chain Stitch"), QStringLiteral("Select two or more connected surfaces first."));
      return;
    }
    std::vector<SurfaceRef> surfs(document_.selection().surfaces.begin(), document_.selection().surfaces.end());
    const SurfaceRef anchor = surfs.front();
    std::vector<SurfaceRef> targets(surfs.begin() + 1, surfs.end());
    level::UvStitchChainResult res{};
    const bool applied = document_.applyUndoable(
        "UV: BFS chain stitch",
        editor::DocumentDirty::LevelGeometry,
        [anchor, &targets, &res](editor::DocumentState &state) -> bool {
          res = level::levelStitchUvChain(state.level, anchor, targets, {});
          return res.ok && !res.stitchedSurfaces.empty();
        });
    if ( applied ) { glView_->notifyLevelGeometryChanged(); rebuildProperties(); updateEditActions(); }
    else if ( !res.error.empty() ) { QMessageBox::warning(this, QStringLiteral("UV Chain Stitch"), QString::fromStdString(res.error)); }
  });
  communityGeomMenu->addAction(uvStitchAction);

  auto *alignThingsAction = new QAction("Align Selected Things to Selected &Surface (Rotate2SF)", this);
  alignThingsAction->setObjectName("map.thing_align_surface");
  connect(alignThingsAction, &QAction::triggered, this, [this]() {
    if ( !documentEditingAllowed() || document_.selection().things.empty() || document_.selection().surfaces.size() != 1 )
    {
      QMessageBox::information(this, QStringLiteral("Align Things to Surface"), QStringLiteral("Select Things and one target surface first."));
      return;
    }
    std::vector<std::int32_t> things(document_.selection().things.begin(), document_.selection().things.end());
    level::ThingSurfaceAlignTarget tgt{};
    tgt.mode = level::ThingAlignMode::RotateAndMoveToSurface;
    tgt.surface = *document_.selection().surfaces.begin();
    level::ThingAlignResult res{};
    const bool applied = document_.applyUndoable(
        "Things: Align to surface",
        editor::DocumentDirty::Things,
        [this, &things, tgt, &res](editor::DocumentState &state) -> bool {
          res = level::levelAlignThingsToSurfaceOrSector(state.level, &templates_, things, tgt);
          return res.ok;
        });
    if ( applied ) { glView_->notifyLevelGeometryChanged(); rebuildProperties(); updateEditActions(); }
    else { QMessageBox::warning(this, QStringLiteral("Align Things to Surface"), QString::fromStdString(res.error)); }
  });
  communityGeomMenu->addAction(alignThingsAction);

  auto *arraySectorsAction = new QAction("Pattern &Array Selected Sectors (Linear)...", this);
  arraySectorsAction->setObjectName("map.array_sectors");
  connect(arraySectorsAction, &QAction::triggered, this, [this]() {
    if ( !documentEditingAllowed() || document_.selection().sectors.empty() )
    {
      QMessageBox::information(this, QStringLiteral("Sector Pattern Array"), QStringLiteral("Select one or more sectors first."));
      return;
    }
    bool ok = false;
    const int count = QInputDialog::getInt(this, QStringLiteral("Sector Pattern Array"), QStringLiteral("Total linear array copies (2..32):"), 3, 2, 32, 1, &ok);
    if ( !ok ) return;
    const double stepX = QInputDialog::getDouble(this, QStringLiteral("Sector Pattern Array"), QStringLiteral("X step offset (JKU):"), 2.0, -64.0, 64.0, 3, &ok);
    if ( !ok ) return;
    std::vector<std::int32_t> secs(document_.selection().sectors.begin(), document_.selection().sectors.end());
    level::SectorArrayResult res{};
    const bool applied = document_.applyUndoable(
        "Geometry: Sector pattern array",
        editor::DocumentDirty::LevelGeometry | editor::DocumentDirty::Things,
        [&secs, count, stepX, &res](editor::DocumentState &state) -> bool {
          level::SectorArrayOptions opts{};
          opts.kind = level::SectorArrayKind::Linear;
          opts.count = count;
          opts.step = TVector{ stepX, 0.0, 0.0 };
          res = level::levelBuildSectorPatternArray(state.level, secs, opts);
          return res.ok;
        });
    if ( applied ) { glView_->notifyLevelGeometryChanged(); rebuildOutliner(); rebuildProperties(); updateEditActions(); }
    else { QMessageBox::warning(this, QStringLiteral("Sector Pattern Array"), QString::fromStdString(res.error)); }
  });
  communityGeomMenu->addAction(arraySectorsAction);

  auto *addConeSphereAction = new QAction("Add Convex &Cone / UV-Sphere Sector...", this);
  addConeSphereAction->setObjectName("map.add_cone_sphere");
  connect(addConeSphereAction, &QAction::triggered, this, [this]() {
    if ( !documentEditingAllowed() ) return;
    const QStringList shapes = { QStringLiteral("Cone Sector"), QStringLiteral("UV-Sphere Sector") };
    bool ok = false;
    const QString picked = QInputDialog::getItem(this, QStringLiteral("Add Convex Primitive Sector"), QStringLiteral("Shape:"), shapes, 0, false, &ok);
    if ( !ok ) return;
    const bool isSphere = (picked == shapes[1]);
    std::string err;
    const bool applied = document_.applyUndoable(
        isSphere ? "Geometry: Add UV-sphere sector" : "Geometry: Add cone sector",
        editor::DocumentDirty::LevelGeometry,
        [isSphere, &err](editor::DocumentState &state) -> bool {
          if ( isSphere )
          {
            const auto r = level::levelBuildSphereSector(state.level, {});
            if ( !r ) { err = r.error(); return false; }
            return true;
          }
          const auto r = level::levelBuildConeSector(state.level, {});
          if ( !r ) { err = r.error(); return false; }
          return true;
        });
    if ( applied ) { glView_->notifyLevelGeometryChanged(); rebuildOutliner(); rebuildProperties(); updateEditActions(); }
    else if ( !err.empty() ) { QMessageBox::warning(this, QStringLiteral("Add Convex Sector"), QString::fromStdString(err)); }
  });
  communityGeomMenu->addAction(addConeSphereAction);

  auto *retailHygieneMenu = mapMenu->addMenu("Retail &Hygiene && Scene Exports");
  retailHygieneMenu->setObjectName("map.retail_hygiene");

  auto *headroomAuditAction = new QAction("Audit Retail &Thing Pool Headroom...", this);
  headroomAuditAction->setObjectName("map.audit_runtime_headroom");
  connect(headroomAuditAction, &QAction::triggered, this, [this]() {
    level::RuntimeHeadroomOptions opts{};
    opts.resources = &resources_;
    const auto rep = level::auditRuntimeThingAndPoolHeadroom(document_.level(), &templates_, opts);
    QMessageBox::information(this, QStringLiteral("Retail Thing Pool Headroom"),
        QStringLiteral("Placed Things: %1 (exported WORLD THINGS: %2)\nMax active (E/M/H/MP): %3\nEffective dynamic headroom: %4\nCOG spawner calls: %5\nFindings: %6 (%7)")
            .arg(rep.placedThingCount).arg(rep.exportedWorldThingsHeader)
            .arg(rep.maxActiveThings).arg(rep.effectiveDynamicHeadroom)
            .arg(rep.cogDynamicSpawnerCalls).arg(rep.findings.size())
            .arg(rep.hasErrors() ? QStringLiteral("ERRORS") : QStringLiteral("OK")));
  });
  retailHygieneMenu->addAction(headroomAuditAction);

  auto *portalHygieneAction = new QAction("Audit &Portal / Switch / Sky / Sound Hygiene...", this);
  portalHygieneAction->setObjectName("map.retail_portal_hygiene");
  connect(portalHygieneAction, &QAction::triggered, this, [this]() {
    const auto unreachable = level::lintUnreachableActivatedSurfaces(document_.level(), 0.165, 0.102, &resources_);
    const auto zeroAmb = level::lintZeroAmbientPlayableSectors(document_.level());
    const auto portal = level::auditPortalAndSkyHygiene(document_.level());
    const auto sky = level::levelValidateSkyConfiguration(document_.level(), &resources_);
    const auto sound = level::auditLevelSoundCoverage(document_.level(), &templates_);
    QMessageBox::information(this, QStringLiteral("Retail & Portal Hygiene Audit"),
        QStringLiteral("Unreachable Use switches: %1\nZero-ambient playable sectors: %2\nPortal/HOM/fog findings: %3\nSky configuration issues: %4\nSilent interior sectors: %5")
            .arg(unreachable.size()).arg(zeroAmb.size()).arg(portal.findings.size())
            .arg(sky.size()).arg(sound.silentSectors.size()));
  });
  retailHygieneMenu->addAction(portalHygieneAction);

  auto *liftZeroAmbientAction = new QAction("&Lift Zero-Ambient Sectors to Baked Corner Floor", this);
  liftZeroAmbientAction->setObjectName("map.lift_zero_ambients");
  connect(liftZeroAmbientAction, &QAction::triggered, this, [this]() {
    if ( !documentEditingAllowed() ) return;
    std::size_t lifted = 0;
    const bool applied = document_.applyUndoable(
        "Hygiene: Lift zero-ambient playable sectors",
        editor::DocumentDirty::Lights,
        [&lifted](editor::DocumentState &state) -> bool {
          lifted = level::levelLiftZeroSectorAmbientsToCornerFloor(state.level);
          return lifted > 0;
        });
    if ( applied ) { glView_->notifyLevelGeometryChanged(); rebuildProperties(); updateEditActions(); }
    QMessageBox::information(this, QStringLiteral("Lift Zero-Ambient Sectors"),
        QStringLiteral("Updated ambient floor on %1 sector(s).").arg(lifted));
  });
  retailHygieneMenu->addAction(liftZeroAmbientAction);

  auto *purgeHiddenMatsAction = new QAction("&Purge Hidden Adjoin Portal Materials", this);
  purgeHiddenMatsAction->setObjectName("map.purge_hidden_adjoin_mats");
  connect(purgeHiddenMatsAction, &QAction::triggered, this, [this]() {
    if ( !documentEditingAllowed() ) return;
    level::HiddenAdjoinMaterialPurgeResult res{};
    const bool applied = document_.applyUndoable(
        "Hygiene: Purge hidden adjoin materials",
        editor::DocumentDirty::LevelGeometry,
        [&res](editor::DocumentState &state) -> bool {
          res = level::levelPurgeHiddenAdjoinMaterials(state.level, true);
          return res.purgedSurfaceCount > 0;
        });
    if ( applied ) { glView_->notifyLevelGeometryChanged(); rebuildProperties(); updateEditActions(); }
    QMessageBox::information(this, QStringLiteral("Purge Hidden Adjoin Materials"),
        QStringLiteral("Purged %1 hidden portal surface(s) (%2 -> %3 materials).")
            .arg(res.purgedSurfaceCount).arg(res.materialsBefore).arg(res.materialsAfter));
  });
  retailHygieneMenu->addAction(purgeHiddenMatsAction);

  auto *exportGlbAction = new QAction("Export Level Scene to Binary &glTF 2.0 (.glb)...", this);
  exportGlbAction->setObjectName("map.export_level_glb");
  connect(exportGlbAction, &QAction::triggered, this, [this]() {
    const QString outPath = QFileDialog::getSaveFileName(this, QStringLiteral("Export Binary glTF 2.0 (.glb)"), {},
        QStringLiteral("glTF Binary (*.glb);;All Files (*)"));
    if ( outPath.isEmpty() ) return;
    assets::GlbLevelExportOptions options{};
    options.matUnitRule = ui::viewport::shownMatUnitRule();
    options.droidWorksEnhanced = ui::viewport::droidWorksEnhancedShown();
    const auto glb = assets::exportLevelSceneToGlb(document_.level(), &templates_, &resources_, options);
    if ( !glb )
    {
      QMessageBox::warning(this, QStringLiteral("Export Level GLB"), QString::fromStdString(glb.error()));
      return;
    }
    std::ofstream out(outPath.toStdString(), std::ios::binary);
    out.write(reinterpret_cast<const char *>(glb->data()), static_cast<std::streamsize>(glb->size()));
    QMessageBox::information(this, QStringLiteral("Export Level GLB"),
        QStringLiteral("Exported %1 bytes to %2.").arg(glb->size()).arg(outPath));
  });
  retailHygieneMenu->addAction(exportGlbAction);

  auto *compileMatRecipeAction = new QAction("Compile MAT &Recipe (.redmat.json)...", this);
  compileMatRecipeAction->setObjectName("map.compile_mat_recipe");
  connect(compileMatRecipeAction, &QAction::triggered, this, [this]() {
    const QString recipePath = QFileDialog::getOpenFileName(this, QStringLiteral("Open MAT Recipe"), {},
        QStringLiteral("MAT Recipes (*.redmat.json *.json);;All Files (*)"));
    if ( recipePath.isEmpty() ) return;
    std::ifstream rin(recipePath.toStdString(), std::ios::binary);
    const std::string rtext((std::istreambuf_iterator<char>(rin)), std::istreambuf_iterator<char>());
    const auto recipe = assets::parseMatRecipeJson(rtext);
    if ( !recipe ) { QMessageBox::warning(this, QStringLiteral("Compile MAT Recipe"), QStringLiteral("Invalid .redmat.json recipe.")); return; }
    const QStringList pngPaths = QFileDialog::getOpenFileNames(this, QStringLiteral("Select Source PNG Cels"), {},
        QStringLiteral("PNG Images (*.png);;All Files (*)"));
    if ( pngPaths.isEmpty() ) return;
    std::optional<assets::CmpPalette> pal;
    if ( recipe->format == assets::MatRecipeFormat::Indexed8 )
    {
      const QString cmpPath = QFileDialog::getOpenFileName(this, QStringLiteral("Select Target CMP Colormap"), {},
          QStringLiteral("Colormaps (*.cmp);;All Files (*)"));
      if ( cmpPath.isEmpty() ) return;
      std::ifstream cin(cmpPath.toStdString(), std::ios::binary);
      const std::string cbytes((std::istreambuf_iterator<char>(cin)), std::istreambuf_iterator<char>());
      pal = assets::parseCmpPalette(std::as_bytes(std::span(cbytes.data(), cbytes.size())));
      if ( !pal ) { QMessageBox::warning(this, QStringLiteral("Compile MAT Recipe"), QStringLiteral("Invalid CMP colormap.")); return; }
    }
    const QString outPath = QFileDialog::getSaveFileName(this, QStringLiteral("Save Compiled MAT"), {},
        QStringLiteral("MAT Textures (*.mat);;All Files (*)"));
    if ( outPath.isEmpty() ) return;
    try
    {
      std::vector<assets::RgbaImage> cels;
      for ( const QString &p : pngPaths )
      {
        std::ifstream pin(p.toStdString(), std::ios::binary);
        const std::string pbytes((std::istreambuf_iterator<char>(pin)), std::istreambuf_iterator<char>());
        cels.push_back(assets::decodePng(std::as_bytes(std::span(pbytes.data(), pbytes.size()))));
      }
      const auto res = assets::compileMatRecipe(*recipe, cels, pal ? &*pal : nullptr);
      if ( !res.ok ) { QMessageBox::warning(this, QStringLiteral("Compile MAT Recipe"), QString::fromStdString(res.error)); return; }
      std::ofstream out(outPath.toStdString(), std::ios::binary);
      out.write(reinterpret_cast<const char *>(res.mat.bytes.data()), static_cast<std::streamsize>(res.mat.bytes.size()));
      QMessageBox::information(this, QStringLiteral("Compile MAT Recipe"), QStringLiteral("Compiled MAT recipe successfully."));
    }
    catch ( const std::exception &e )
    {
      QMessageBox::warning(this, QStringLiteral("Compile MAT Recipe"), QString::fromUtf8(e.what()));
    }
  });
  mapMenu->addAction(compileMatRecipeAction);

  auto *dialogueCutsceneAction = new QAction("Generate Cutscene &Dialogue Script...", this);
  dialogueCutsceneAction->setObjectName("map.generate_cutscene_dialogue");
  connect(dialogueCutsceneAction, &QAction::triggered, this, [this]() {
    bool ok = false;
    const QString keysText = QInputDialog::getText(this, QStringLiteral("Cutscene Dialogue Script"),
        QStringLiteral("Comma-separated UNI string keys (e.g. 1001,1002):"),
        QLineEdit::Normal, QStringLiteral("1001,1002"), &ok);
    if ( !ok || keysText.trimmed().isEmpty() ) return;
    const double dur = QInputDialog::getDouble(this, QStringLiteral("Cutscene Dialogue Script"),
        QStringLiteral("Duration per cue (seconds):"), 2.5, 0.25, 60.0, 2, &ok);
    if ( !ok ) return;
    level::CutsceneAssistantRequest req{};
    for ( const QString &tok : keysText.split(',', Qt::SkipEmptyParts) )
    {
      bool numOk = false;
      const int key = tok.trimmed().toInt(&numOk);
      if ( numOk ) req.dialogueCues.push_back({ key, dur, true });
    }
    if ( req.dialogueCues.empty() ) return;
    const QString outPath = QFileDialog::getSaveFileName(this, QStringLiteral("Save Cutscene Dialogue COG"), {},
        QStringLiteral("COG Scripts (*.cog);;All Files (*)"));
    if ( outPath.isEmpty() ) return;
    const std::string text = level::buildCutsceneDialogueScriptText(req);
    std::ofstream out(outPath.toStdString(), std::ios::binary);
    out.write(text.data(), static_cast<std::streamsize>(text.size()));
    QMessageBox::information(this, QStringLiteral("Cutscene Dialogue Script"),
        QStringLiteral("Saved skip-safe dialogue cutscene script (%1 cues).").arg(req.dialogueCues.size()));
  });
  mapMenu->addAction(dialogueCutsceneAction);

  auto *browseGobsAction = new QAction("Browse Mounted &GOBs...", this);
  browseGobsAction->setObjectName("map.browse_mounted_gobs");
  browseGobsAction->setToolTip(
      "Browse entries inside mounted GOB/GOO archives with search filtering and inline WAV audio preview.");
  connect(browseGobsAction, &QAction::triggered, this, [this]() {
    QDialog dialog(this);
    dialog.setObjectName("map.browse_mounted_gobs.dialog");
    dialog.setWindowTitle(QStringLiteral("Mounted GOB / GOO Browser"));
    dialog.resize(620, 440);
    auto *layout = new QVBoxLayout(&dialog);
    auto *filterEdit = new QLineEdit(&dialog);
    filterEdit->setPlaceholderText(QStringLiteral("Filter entries (e.g. .wav, .mat, .3do, .cog)..."));
    layout->addWidget(filterEdit);
    auto *list = new QListWidget(&dialog);
    layout->addWidget(list);
    auto *btnRow = new QHBoxLayout();
    auto *playBtn = new QPushButton(QStringLiteral("Play WAV"), &dialog);
    auto *stopBtn = new QPushButton(QStringLiteral("Stop Audio"), &dialog);
    auto *closeBtn = new QPushButton(QStringLiteral("Close"), &dialog);
    btnRow->addWidget(playBtn);
    btnRow->addWidget(stopBtn);
    btnRow->addStretch();
    btnRow->addWidget(closeBtn);
    layout->addLayout(btnRow);

    struct RowRef { std::size_t gobIndex; std::string entryName; };
    std::vector<RowRef> rows{};
    const auto &gobs = resources_.gobs();
    for ( std::size_t gi = 0; gi < gobs.size(); ++gi )
    {
      const QString gobName = QString::fromStdString(gobs[gi].path().filename().string());
      for ( const assets::GobEntry &e : gobs[gi].entries() )
      {
        const std::size_t idx = rows.size();
        rows.push_back(RowRef{ gi, e.name });
        auto *item = new QListWidgetItem(
            QStringLiteral("[%1] %2 (%3 B)").arg(gobName, QString::fromStdString(e.name)).arg(e.size), list);
        item->setData(Qt::UserRole, static_cast<qulonglong>(idx));
      }
    }
    connect(filterEdit, &QLineEdit::textChanged, &dialog, [list](const QString &needle) {
      for ( int i = 0; i < list->count(); ++i )
      {
        QListWidgetItem *it = list->item(i);
        it->setHidden(!needle.isEmpty() && !it->text().contains(needle, Qt::CaseInsensitive));
      }
    });
    connect(playBtn, &QPushButton::clicked, &dialog, [this, list, &rows, &gobs]() {
      QListWidgetItem *cur = list->currentItem();
      if ( !cur ) return;
      const std::size_t idx = static_cast<std::size_t>(cur->data(Qt::UserRole).toULongLong());
      if ( idx >= rows.size() ) return;
      const RowRef &r = rows[idx];
      if ( r.gobIndex >= gobs.size() ) return;
      try
      {
        std::vector<std::byte> bytes = gobs[r.gobIndex].read(r.entryName);
        (void)ui::audio::AppSoundPlayer::instance().playBytes(
            ui::audio::SoundPlaybackOwner::resourcePicker, r.entryName, std::move(bytes), false, 0.8);
      }
      catch ( ... ) {}
    });
    connect(stopBtn, &QPushButton::clicked, &dialog, []() {
      ui::audio::AppSoundPlayer::instance().stop(ui::audio::SoundPlaybackOwner::resourcePicker);
    });
    connect(closeBtn, &QPushButton::clicked, &dialog, &QDialog::accept);
    dialog.exec();
    ui::audio::AppSoundPlayer::instance().stop(ui::audio::SoundPlaybackOwner::resourcePicker);
  });
  mapMenu->addAction(browseGobsAction);

  auto *templateTreeAction = new QAction("Template &Inheritance Tree...", this);
  templateTreeAction->setObjectName("map.template_inheritance_tree");
  templateTreeAction->setToolTip(
      "Inspect parent-child template inheritance across all loaded game and level Thing templates.");
  connect(templateTreeAction, &QAction::triggered, this, [this]() {
    QDialog dialog(this);
    dialog.setObjectName("map.template_inheritance_tree.dialog");
    dialog.setWindowTitle(QStringLiteral("Template Inheritance Tree"));
    dialog.resize(560, 460);
    auto *layout = new QVBoxLayout(&dialog);
    auto *tree = new QTreeWidget(&dialog);
    tree->setHeaderLabels({ QStringLiteral("Template"), QStringLiteral("Parent") });
    layout->addWidget(tree);

    std::map<std::string, QTreeWidgetItem*> itemsByLower{};
    std::vector<const ThingTemplate*> allTpls{};
    for ( std::size_t i = 0; i < templates_.size(); ++i )
    {
      if ( const ThingTemplate *t = templates_.get(i) ) allTpls.push_back(t);
    }
    for ( const ThingTemplate *t : allTpls )
    {
      auto *item = new QTreeWidgetItem({ QString::fromStdString(t->name), QString::fromStdString(t->parent) });
      itemsByLower.emplace(sed::text::lowerAscii(t->name), item);
    }
    for ( const ThingTemplate *t : allTpls )
    {
      QTreeWidgetItem *item = itemsByLower[sed::text::lowerAscii(t->name)];
      const std::string lowerParent = sed::text::lowerAscii(t->parent);
      const auto pit = (!lowerParent.empty() && lowerParent != "none")
          ? itemsByLower.find(lowerParent) : itemsByLower.end();
      if ( pit != itemsByLower.end() && pit->second != item )
      {
        pit->second->addChild(item);
      }
      else
      {
        tree->addTopLevelItem(item);
      }
    }
    tree->sortItems(0, Qt::AscendingOrder);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);
    dialog.exec();
  });
  mapMenu->addAction(templateTreeAction);

  // Sealed-seam T-junctions: the core pass behind the agent's conformSeams,
  // as one undoable edit. Exact corners are inserted without asking; corners
  // that can only be placed approximately, and seams with competing corners,
  // are explained first and left alone unless the designer agrees.
  auto *conformSeamsAction = new QAction("Con&form Sealed Seams", this);
  conformSeamsAction->setObjectName("map.conform_sealed_seams");
  conformSeamsAction->setToolTip(
      "Give every edge the corner its neighbouring room already has there, "
      "closing the T-junctions left where rooms of different sizes meet. "
      "Nothing is split or renumbered.");
  connect(conformSeamsAction, &QAction::triggered, this, [this]() {
    if (!documentEditingAllowed()) {
      return;
    }
    const auto plural = [](const std::size_t count, const char *noun) {
      return QStringLiteral("%1 %2%3")
          .arg(count)
          .arg(QString::fromLatin1(noun))
          .arg(count == 1 ? QString{} : QStringLiteral("s"));
    };
    // An outcome, not a failure: seams left over are part of the report.
    const auto toast = [this](const QString &text, const bool lingering) {
      if (glView_) {
        glView_->showToast(text, lingering ? 6000 : 4000,
                           GlView::ToastPlacement::BottomCenter,
                           GlView::ToastGroup::General);
      }
      statusBar()->showMessage(text, 7000);
    };
    const auto describeSurface = [](const SurfaceRef ref) {
      return ref.surface >= 0
                 ? QStringLiteral("sector %1, surface %2")
                       .arg(ref.sector)
                       .arg(ref.surface)
                 : QStringLiteral("sector %1").arg(ref.sector);
    };
    // Runs one pass inside an undoable edit. When it inserts corners and
    // leaves seams, the first one left becomes the selection.
    const auto conform = [this](const level::SeamConformOptions &options) {
      struct WaitCursor {
        WaitCursor() { QApplication::setOverrideCursor(Qt::WaitCursor); }
        ~WaitCursor() { QApplication::restoreOverrideCursor(); }
      } waitCursor;
      level::SeamConformResult result;
      const bool applied = document_.applyUndoable(
          "Map: Sealed seams conformed", editor::DocumentDirty::LevelGeometry,
          [&](editor::DocumentState &state) -> bool {
            result = level::levelConformSealedSeams(state.level, options);
            if (!result.succeeded() || result.insertions.empty()) {
              return false;
            }
            // Corner numbering changed on every surface that gained one.
            state.selection.surfaceVertices.clear();
            if (result.issuesRemaining > 0 && result.hasBlockingIssue) {
              state.selection.clear();
              for (const SurfaceRef ref :
                   {result.blockingFirst, result.blockingSecond}) {
                if (ref.surface >= 0) {
                  state.selection.surfaces.insert(ref);
                }
              }
            }
            return true;
          });
      return std::pair<bool, level::SeamConformResult>{applied, result};
    };

    level::SeamConformOptions options;
    options.maxInsertions = 100000;
    auto [applied, result] = conform(options);

    if (result.status == level::SeamConformStatus::Unconformable) {
      // Some issue has no corner that can be inserted exactly. Ask, then
      // insert what the designer allows and leave the rest.
      QMessageBox question(this);
      question.setIcon(QMessageBox::Question);
      question.setWindowTitle(QStringLiteral("Conform Sealed Seams"));
      question.setText(QStringLiteral(
          "Not every sealed seam can be closed with a corner exactly on its "
          "edge."));
      QStringList details;
      details << QStringLiteral("%1 found; the first is between %2 and %3.")
                     .arg(plural(result.issuesRemaining, "seam"))
                     .arg(describeSurface(result.blockingFirst))
                     .arg(describeSurface(result.blockingSecond));
      if (result.approximateCandidates > 0) {
        details << QStringLiteral(
                       "%1 lie on angled edges. Each can be placed at the "
                       "nearest point of its edge, within 0.002 units of the "
                       "neighbouring corner.")
                       .arg(plural(result.approximateCandidates, "corner"));
      }
      if (result.ambiguousCandidates > 0) {
        details << QStringLiteral(
                       "%1 compete with another corner close by on the same "
                       "edge; those are never inserted, so the seams they "
                       "belong to stay for you to fix.")
                       .arg(plural(result.ambiguousCandidates, "corner"));
      }
      question.setInformativeText(details.join(QStringLiteral("\n\n")));
      QMessageBox::StandardButtons buttons =
          QMessageBox::No | QMessageBox::Cancel;
      if (result.approximateCandidates > 0) {
        buttons |= QMessageBox::Yes;
      }
      question.setStandardButtons(buttons);
      if (QAbstractButton *approximate = question.button(QMessageBox::Yes)) {
        approximate->setText(QStringLiteral("Include Approximate Corners"));
      }
      question.button(QMessageBox::No)
          ->setText(result.approximateCandidates > 0
                        ? QStringLiteral("Exact Corners Only")
                        : QStringLiteral("Insert the Exact Corners"));
      question.setDefaultButton(QMessageBox::Cancel);
      const int answer = question.exec();
      if (answer != QMessageBox::Yes && answer != QMessageBox::No) {
        return;
      }
      options.allowRemaining = true;
      options.allowApproximate = answer == QMessageBox::Yes;
      std::tie(applied, result) = conform(options);
    }

    if (!result.succeeded()) {
      QString reason;
      switch (result.status) {
      case level::SeamConformStatus::InspectionIncomplete:
        reason = QStringLiteral(
            "The seam inspection ran out of its work budget on this level, "
            "so it cannot say which edges need corners.");
        break;
      case level::SeamConformStatus::BudgetExceeded:
        reason = QStringLiteral("The level needs more than %1 corners.")
                     .arg(options.maxInsertions);
        break;
      case level::SeamConformStatus::AllocationFailure:
        reason = QStringLiteral("There was not enough memory.");
        break;
      default:
        reason = QStringLiteral("A corner could not be inserted at %1.")
                     .arg(describeSurface(result.blockingFirst));
        break;
      }
      QMessageBox::warning(this, QStringLiteral("Conform Sealed Seams"),
                           reason + QStringLiteral(
                                        " The level was not changed."));
      return;
    }

    if (!applied) {
      if (result.issuesBefore == 0) {
        toast(QStringLiteral("No sealed-seam T-junctions found."), false);
        return;
      }
      // Nothing could be inserted under the chosen options: point at the
      // first seam left without recording an edit.
      editor::Selection &selection = document_.selection();
      if (result.hasBlockingIssue) {
        selection.clear();
        for (const SurfaceRef ref :
             {result.blockingFirst, result.blockingSecond}) {
          if (ref.surface >= 0) {
            selection.surfaces.insert(ref);
          }
        }
        if (glView_) {
          glView_->setHighlightedSelection(selection);
        }
        rebuildOutliner();
        rebuildProperties();
        updateEditActions();
      }
      toast(QStringLiteral("No corner could be inserted exactly; %1 remain%2. "
                           "The first is selected.")
                .arg(plural(result.issuesRemaining, "seam"))
                .arg(result.issuesRemaining == 1 ? QStringLiteral("s")
                                                 : QString{}),
            true);
      return;
    }

    std::set<std::pair<std::int32_t, std::int32_t>> surfaces;
    for (const level::SeamConformInsertion &insertion : result.insertions) {
      surfaces.emplace(insertion.target.surface.sector,
                       insertion.target.surface.surface);
    }
    QString message =
        QStringLiteral("Sealed seams: inserted %1 on %2; %3 closed")
            .arg(plural(result.insertions.size(), "corner"))
            .arg(plural(surfaces.size(), "surface"))
            .arg(plural(result.issuesBefore - result.issuesRemaining, "seam"));
    if (result.issuesRemaining > 0) {
      message += QStringLiteral(", %1 remain%2; the first is selected")
                     .arg(plural(result.issuesRemaining, "seam"))
                     .arg(result.issuesRemaining == 1 ? QStringLiteral("s")
                                                      : QString{});
    }
    message += QLatin1Char('.');

    invalidateSurfaceSelectionContextForTopologyEdit();
    if (glView_) {
      glView_->notifyLevelGeometryChanged();
      glView_->setHighlightedSelection(document_.selection());
    }
    rebuildOutliner();
    rebuildProperties();
    updateEditActions();
    scheduleRebuildChecks(editor::DocumentDirty::LevelGeometry);
    refreshWindowTitle();
    toast(message, result.issuesRemaining > 0);
  });
  mapMenu->addAction(conformSeamsAction);
  connect(mapMenu, &QMenu::aboutToShow, this, [this, conformSeamsAction]() {
    conformSeamsAction->setEnabled(documentEditingAllowed());
  });

  auto *layerVisibilityMenu = ui::shortcuts::addKeySequenceDisplayMenu(mapMenu, "Layer &Visibility");
  layerVisibilityMenu->setObjectName("map.layers.visibility");

  auto *layerLockMenu = ui::shortcuts::addKeySequenceDisplayMenu(mapMenu, "Layer &Locks");
  layerLockMenu->setObjectName("map.layers.locks");

  auto rebuildMapLayerMenus = [this, layerVisibilityMenu, layerLockMenu]() {
    if (!layerVisibilityMenu || !layerLockMenu) {
      return;
    }

    const Level &level = document_.level();
    const std::size_t layerCount =
        std::max<std::size_t>(1, level.layers.size());
    const bool editingAllowed = documentEditingAllowed();
    if (editingAllowed) {
      normalizeLayerVisualState();
    }
    layerVisibilityMenu->menuAction()->setEnabled(editingAllowed);
    layerLockMenu->menuAction()->setEnabled(editingAllowed);

    auto layerLabel = [&level](const std::size_t i) -> QString {
      QString layerName = QString("Layer%1").arg(static_cast<int>(i));
      if (i < level.layers.size() && !level.layers[i].empty()) {
        layerName = QString::fromStdString(level.layers[i]);
      }
      return QString("%1: %2").arg(static_cast<int>(i)).arg(layerName);
    };

    layerVisibilityMenu->clear();
    {
      auto *showAll = layerVisibilityMenu->addAction("Show All");
      showAll->setEnabled(editingAllowed);
      connect(showAll, &QAction::triggered, this, [this, layerCount]() {
        if (!documentEditingAllowed()) return;
        layerVisible_.assign(layerCount, true);
        syncLayerViewState();
        rebuildOutliner();
        rebuildProperties();
        updateEditActions();
      });

      auto *hideAll = layerVisibilityMenu->addAction("Hide All");
      hideAll->setEnabled(editingAllowed);
      connect(hideAll, &QAction::triggered, this, [this, layerCount]() {
        if (!documentEditingAllowed()) return;
        layerVisible_.assign(layerCount, false);
        syncLayerViewState();
        rebuildOutliner();
        rebuildProperties();
        updateEditActions();
      });
      layerVisibilityMenu->addSeparator();
    }

    layerLockMenu->clear();
    {
      auto *unlockAll = layerLockMenu->addAction("Unlock All");
      unlockAll->setEnabled(editingAllowed);
      connect(unlockAll, &QAction::triggered, this, [this, layerCount]() {
        if (!documentEditingAllowed()) return;
        layerLocked_.assign(layerCount, false);
        syncLayerViewState();
        rebuildOutliner();
        rebuildProperties();
        updateEditActions();
      });
      layerLockMenu->addSeparator();
    }

    for (std::size_t i = 0; i < layerCount; ++i) {
      const QString label = layerLabel(i);
      const QString keymapLayerName =
          i < level.layers.size() && !level.layers[i].empty()
              ? QString::fromStdString(level.layers[i])
              : QString("Layer%1").arg(static_cast<int>(i));

      auto *visAction = layerVisibilityMenu->addAction(label);
      // Keep any future user-visible layer bindings readable in Preferences;
      // dynamic action text also contains the numeric index and is not a
      // stable keymap label.
      visAction->setProperty("sed.layerName", keymapLayerName);
      visAction->setProperty("sed.layerAction", QStringLiteral("Visibility"));
      visAction->setProperty("sed_keymap_expose", true);
      visAction->setObjectName(
          QString("map.layer.%1.visibility").arg(static_cast<qulonglong>(i)));
      visAction->setCheckable(true);
      visAction->setChecked(i < layerVisible_.size() ? layerVisible_[i] : true);
      visAction->setEnabled(editingAllowed);
      connect(visAction, &QAction::toggled, this,
              [this, i](const bool checked) {
                if (!documentEditingAllowed()) return;
                if (i >= layerVisible_.size()) {
                  layerVisible_.resize(i + 1, true);
                }
                if (layerVisible_[i] == checked) {
                  return;
                }
                layerVisible_[i] = checked;
                syncLayerViewState();
                rebuildOutliner();
                rebuildProperties();
                updateEditActions();
              });

      auto *lockAction = layerLockMenu->addAction(label);
      lockAction->setProperty("sed.layerName", keymapLayerName);
      lockAction->setProperty("sed.layerAction", QStringLiteral("Lock"));
      lockAction->setProperty("sed_keymap_expose", true);
      lockAction->setObjectName(
          QString("map.layer.%1.lock").arg(static_cast<qulonglong>(i)));
      lockAction->setCheckable(true);
      lockAction->setChecked(i < layerLocked_.size() ? layerLocked_[i] : false);
      lockAction->setEnabled(editingAllowed);
      connect(lockAction, &QAction::toggled, this,
              [this, i](const bool checked) {
                if (!documentEditingAllowed()) return;
                if (i >= layerLocked_.size()) {
                  layerLocked_.resize(i + 1, false);
                }
                if (layerLocked_[i] == checked) {
                  return;
                }
                layerLocked_[i] = checked;
                syncLayerViewState();
                rebuildOutliner();
                rebuildProperties();
                updateEditActions();
              });
    }
  };

  connect(mapMenu, &QMenu::aboutToShow, this,
          [rebuildMapLayerMenus]() { rebuildMapLayerMenus(); });
  rebuildMapLayerMenus();

  auto *episodeEditorAction =
      new QAction("Episode / &Campaign Editor...", this);
  episodeEditorAction->setObjectName(
      QStringLiteral("edit.episode_campaign_editor"));
  episodeEditorAction->setShortcut(QKeySequence(Qt::Key_F8));
  episodeEditorAction->setShortcutContext(Qt::ApplicationShortcut);
  episodeEditorAction->setToolTip(
      QStringLiteral("Edit JK/MotS episode.jk sequences, cogstrings.uni text "
                     "and goals, and generate a startup COG."));
  connect(episodeEditorAction, &QAction::triggered, this, [this]() {
    if (!documentEditingAllowed()) {
      return;
    }
    if (document_.level().kind == ProjectType::IJIM) {
      QMessageBox::information(
          this, QStringLiteral("Episode / Campaign Editor"),
          QStringLiteral("IJIM projects do not use the JK/MotS episode.jk "
                         "campaign format."));
      return;
    }
    if (currentPath_.empty()) {
      QMessageBox::information(
          this, QStringLiteral("Episode / Campaign Editor"),
          QStringLiteral("Save the level first so SED can locate the campaign "
                         "directory."));
      return;
    }

    const std::filesystem::path projectDirectory =
        ui::episode::projectDirectoryForLevel(currentPath_);
    if (projectDirectory.empty()) {
      QMessageBox::warning(
          this, QStringLiteral("Episode / Campaign Editor"),
          QStringLiteral(
              "Could not resolve a campaign directory for the current level."));
      return;
    }

    const std::filesystem::path episodePath = projectDirectory / "episode.jk";
    const std::filesystem::path rootStringsPath =
        projectDirectory / "cogstrings.uni";
    const std::filesystem::path stringsPath =
        ui::episode::canonicalCogStringsPath(projectDirectory);
    const std::filesystem::path uiStringsPath =
        projectDirectory / "ui" / "cogstrings.uni";

    assets::EpisodeFile episode{};
    assets::CogStringsFile strings{};
    std::map<std::filesystem::path, std::optional<QByteArray>> reviewedFiles;
    const auto reviewedLifetime = documentLifetimeGeneration_;
    const auto reviewedPath = currentPath_;
    const auto reviewedHistory = document_.undoSignature();
    try {
      if (ui::episode::recoverGameplayFiles(projectDirectory, recoveryDirectory()))
        logMessage(MessageSeverity::info, tr("Recovered the approved campaign files."));
      for (const auto& path : {episodePath, rootStringsPath, stringsPath, uiStringsPath}) {
        const auto relative = path.lexically_relative(projectDirectory);
        reviewedFiles.emplace(relative, ui::episode::gameplayFileRevision(projectDirectory, relative));
      }
      const auto existsChecked = [](const std::filesystem::path &path) {
        std::error_code ec{};
        const bool exists = std::filesystem::exists(path, ec);
        if (ec) {
          throw std::runtime_error("Could not inspect " + path.string() + ": " +
                                   ec.message());
        }
        return exists;
      };

      if (existsChecked(episodePath)) {
        episode = assets::loadFromEpisodeJk(episodePath);
      } else {
        episode.name = currentPath_.stem().string();
        assets::EpisodeSequence sequence{};
        std::filesystem::path runtimeLevel = currentPath_.filename();
        runtimeLevel.replace_extension(".jkl");
        sequence.fileName = runtimeLevel.string();
        episode.sequences.push_back(std::move(sequence));
      }

      struct LocatedStrings {
        QString label{};
        assets::CogStringsFile strings{};
      };
      std::vector<LocatedStrings> sources{};
      const auto addStringsSource =
          [&sources, &existsChecked](const QString &label,
                                     const std::filesystem::path &path) {
            if (existsChecked(path)) {
              sources.push_back(
                  LocatedStrings{label, assets::loadFromCogStringsUni(path)});
            }
          };
      // Preserve the legacy search precedence while unioning unique
      // values instead of silently dropping lower-priority files.
      addStringsSource(QStringLiteral("root cogstrings.uni"), rootStringsPath);
      addStringsSource(QStringLiteral("misc/cogstrings.uni"), stringsPath);
      addStringsSource(QStringLiteral("ui/cogstrings.uni"), uiStringsPath);

      if (!sources.empty()) {
        strings = sources.front().strings;
        QString currentLabel = sources.front().label;
        for (std::size_t sourceIndex = 1; sourceIndex < sources.size();
             ++sourceIndex) {
          const LocatedStrings &source = sources[sourceIndex];
          const std::vector<std::string> conflicts =
              assets::conflictingCogStringKeys(strings, source.strings);

          bool preferCurrent = true;
          if (!conflicts.empty()) {
            QStringList examples{};
            const std::size_t exampleCount =
                std::min<std::size_t>(8, conflicts.size());
            for (std::size_t index = 0; index < exampleCount; ++index) {
              examples.push_back(
                  ui::episode::displayTextForGameBytes(conflicts[index]));
            }
            if (conflicts.size() > exampleCount) {
              examples.push_back(QStringLiteral("..."));
            }

            QMessageBox conflictBox(
                QMessageBox::Warning, QStringLiteral("Conflicting COG strings"),
                QStringLiteral(
                    "%1 and %2 contain %3 shared key(s) with different text. "
                    "Unique keys will still be merged.\n\n%4")
                    .arg(currentLabel)
                    .arg(source.label)
                    .arg(static_cast<qulonglong>(conflicts.size()))
                    .arg(examples.join(QStringLiteral(", "))),
                QMessageBox::NoButton, this);
            QPushButton *currentButton = conflictBox.addButton(
                QStringLiteral("Use current values"), QMessageBox::AcceptRole);
            QPushButton *sourceButton = conflictBox.addButton(
                QStringLiteral("Use %1 values").arg(source.label),
                QMessageBox::ActionRole);
            conflictBox.addButton(QMessageBox::Cancel);
            conflictBox.setDefaultButton(currentButton);
            conflictBox.exec();
            if (conflictBox.clickedButton() != currentButton &&
                conflictBox.clickedButton() != sourceButton) {
              return;
            }
            preferCurrent = conflictBox.clickedButton() == currentButton;
          }
          strings = preferCurrent
                        ? assets::mergeCogStrings(strings, source.strings)
                        : assets::mergeCogStrings(source.strings, strings);
          currentLabel = QStringLiteral("current merged values");
        }
      }
    } catch (const std::exception &error) {
      QMessageBox::critical(
          this, QStringLiteral("Episode / Campaign Editor"),
          QStringLiteral("The campaign files could not be parsed:\n%1")
              .arg(QString::fromUtf8(error.what())));
      return;
    }

    std::filesystem::path runtimeLevel = currentPath_.filename();
    runtimeLevel.replace_extension(".jkl");
    const std::optional<ui::episode::EpisodeEditorResult> edited =
        ui::episode::editEpisodeCampaign(
            this, std::move(episode), std::move(strings), runtimeLevel.string(),
            document_.level().kind);
    if (!edited) {
      return;
    }
    if (currentPath_ != reviewedPath || documentLifetimeGeneration_ != reviewedLifetime
        || document_.undoSignature() != reviewedHistory || !documentEditingAllowed()) {
      QMessageBox::warning(this, tr("Episode / Campaign Editor"), tr("The current document changed. Review the campaign again."));
      return;
    }

    std::string episodeText{};
    std::string stringsText{};
    try {
      episodeText = assets::saveToEpisodeJkText(edited->episode);
      stringsText = assets::saveToCogStringsUniText(edited->strings);
    } catch (const std::exception &error) {
      QMessageBox::critical(
          this, QStringLiteral("Episode / Campaign Editor"),
          QStringLiteral("The campaign could not be serialized:\n%1")
              .arg(QString::fromUtf8(error.what())));
      return;
    }

    QString completion = tr("Saved episode.jk and misc/cogstrings.uni.");
    try {
      std::vector<ui::episode::GameplayFileChange> files;
      std::string startupName;
      std::string startupText;
      bool targetsCurrentLevel = false;
      bool place = false;
      const auto checkStartupResource = [&](const bool mayBeMissing) {
        if (!targetsCurrentLevel) return;
        bool tooLarge = false;
        const auto effective = resources_.tryReadBinary(startupName, startupText.size(), tooLarge);
        if (!effective && mayBeMissing && !tooLarge) return;
        if (!effective || effective->size() != startupText.size()
            || std::memcmp(effective->data(), startupText.data(), startupText.size()) != 0)
          throw std::runtime_error("The project does not resolve to the reviewed startup COG: " + startupName);
      };
      if (edited->startupCog) {
        const auto& target = edited->episode.sequences.at(edited->startupCog->sequenceIndex);
        startupName = ui::episode::startupCogFileName(target);
        startupText = ui::episode::generateStartupCogText(target, *edited->startupCog);
        files.push_back({startupName, std::nullopt, startupText});
        targetsCurrentLevel = sed::text::iequalsAscii(
            std::filesystem::path(target.fileName).stem().string(), currentPath_.stem().string());
        place = targetsCurrentLevel && std::none_of(document_.level().cogs.begin(), document_.level().cogs.end(),
            [&](const Cog& cog) { return sed::text::iequalsAscii(cog.name, startupName); });
        if (place && !document_.level().canAllocateIds(1))
          throw std::runtime_error("The current level cannot allocate an ID for the startup COG.");
        checkStartupResource(true);
      }
      const auto addMetadata = [&](const std::filesystem::path& path, std::optional<std::string> bytes) {
        const auto relative = path.lexically_relative(projectDirectory);
        files.push_back({relative, reviewedFiles.at(relative), std::move(bytes)});
      };
      addMetadata(stringsPath, std::move(stringsText));
      addMetadata(episodePath, std::move(episodeText));
      addMetadata(rootStringsPath, std::nullopt);
      addMetadata(uiStringsPath, std::nullopt);

      const auto publishFiles = [&] {
        ui::episode::publishGameplayFiles(projectDirectory, recoveryDirectory(), files);
        checkStartupResource(false);
      };
      if (place) {
        document_.applyUndoable("COG: Startup placed", editor::DocumentDirty::Cogs | editor::DocumentDirty::Structure,
            [&](editor::DocumentState& state) {
              Cog& cog = state.level.newCog();
              cog.name = startupName;
              state.selection.clear();
              state.selection.cogs.insert(cog.num);
              publishFiles();
              return true;
            });
        rebuildResourceLocator(currentPath_);
        if (glView_) glView_->setHighlightedSelection(document_.selection());
        rebuildOutliner();
        rebuildProperties();
        updateEditActions();
        scheduleRebuildChecks(editor::DocumentDirty::Cogs | editor::DocumentDirty::Structure);
        refreshWindowTitle();
        completion += tr(" Placed %1 in the current level.").arg(QString::fromStdString(startupName));
      } else {
        publishFiles();
        if (!startupName.empty()) completion += tr(" Provisioned %1.").arg(QString::fromStdString(startupName));
      }
    } catch (const std::exception& error) {
      QMessageBox::warning(this, tr("Episode / Campaign Editor"),
          tr("The campaign operation could not finish. The level placement was not committed.\n%1")
              .arg(QString::fromUtf8(error.what())));
      return;
    }

    statusBar()->showMessage(completion, 7000);
  });
  const auto refreshEpisodeEditorAction = [this, episodeEditorAction]() {
    const bool supported = document_.level().kind != ProjectType::IJIM;
    episodeEditorAction->setVisible(supported);
    episodeEditorAction->setEnabled(supported && documentEditingAllowed());
  };
  connect(editMenu, &QMenu::aboutToShow, this, refreshEpisodeEditorAction);
  refreshEpisodeEditorAction();
  editMenu->addSeparator();
  editMenu->addAction(episodeEditorAction);

  recalcLightingAction_ = new QAction("Recalculate &Lighting", this);
  recalcLightingAction_->setObjectName("edit.recalculate_lighting");
  recalcLightingAction_->setToolTip(
      "Recalculate baked vertex lighting for selected/visible/all unlocked "
      "sectors in the background. "
      "The Light bake 'Ambient' option controls whether sector Ambient colors "
      "are derived too.");
  connect(recalcLightingAction_, &QAction::triggered, this,
          [recalcLightingWithScope]() { recalcLightingWithScope(); });
}

} // namespace sed
