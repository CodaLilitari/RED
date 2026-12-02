#pragma once

#include "sed/level/sector_import_export.hpp"

namespace sed::ui::sector
{

using sed::level::ExportedSectorTextResult;
using sed::level::ImportedSectorBuildOptions;
using sed::level::ImportedSectorBuildResult;
using sed::level::ImportedSectorDiagnostic;
using sed::level::ImportedSectorDiagnosticKind;
using sed::level::ImportedSectorFace;
using sed::level::ImportedSectorMesh;
using sed::level::ImportedSectorMeshResult;
using sed::level::ImportedSectorSourceFace;
using sed::level::ObjSectorImportOptions;
using sed::level::SectorExportOptions;
using sed::level::SectorTextureDimensionsResolver;
using sed::level::appendImportedSectors;
using sed::level::exportSectorsTo3do;
using sed::level::exportSectorsToObj;
using sed::level::importedSectorMeshesFrom3do;
using sed::level::loadObjSectorMeshes;

} // namespace sed::ui::sector
