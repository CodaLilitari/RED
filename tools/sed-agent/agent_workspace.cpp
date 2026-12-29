#include "agent_model_native.hpp"
#include "agent_workspace.hpp"
#include "agent_campaign.hpp"
#include "agent_map_requirements.hpp"
#include "atomic_output.hpp"
#include "agent_basic_operations.hpp"
#include "agent_parity_operations.hpp"
#include "agent_player_view.hpp"
#include "agent_coop_mp_verify.hpp"
#include "agent_engine_bundle.hpp"
#include "agent_level_fog.hpp"
#include "agent_modern_gfx.hpp"
#include "agent_race_operations.hpp"
#include "agent_ride_audit.hpp"
#include "agent_road_operations.hpp"
#include "agent_entity_operations.hpp"
#include "agent_query_details.hpp"
#include "agent_model_lighting.hpp"
#include "agent_mots_jk.hpp"
#include "agent_jo_ja.hpp"
#include "agent_schema.hpp"
#include "agent_edit_operations.hpp"
#include "agent_arch_operations.hpp"
#include "agent_lightmap_bake.hpp"
#include "agent_semantic_preview.hpp"
#include "agent_dependencies.hpp"
#include "agent_cog_links.hpp"
#include "sed/assets/jo_ja_projectile_audit.hpp"
#include "bounded_input.hpp"
#include "source_read_set.hpp"
#include "utf8_path.hpp"
#include "bake_resource_snapshot.hpp"
#include "archive_admission.hpp"

#include "sed/assets/cog_schema.hpp"
#include "sed/assets/cog_script.hpp"
#include "sed/level/door.hpp"
#include "sed/assets/gob.hpp"
#include "sed/assets/runtime_archive.hpp"
#include "sed/assets/asc.hpp"
#include "sed/assets/jed.hpp"
#include "sed/assets/lev.hpp"
#include "sed/assets/jkl.hpp"
#include "sed/assets/jkl_structure.hpp"
#include "sed/assets/tpl.hpp"
#include "sed/assets/mat.hpp"
#include "sed/assets/mat_write.hpp"
#include "sed/assets/material_dimensions.hpp"
#include "sed/level/sector_import_export.hpp"
#include "sed/level/model_sector_clip.hpp"
#include "sed/level/craft_audit.hpp"
#include "sed/level/surface_validation.hpp"
#include "sed/level/uv_edge_align.hpp"
#include "sed/level/sector_carve_tools.hpp"
#include "sed/level/lighting_loss_cuts.hpp"
#include "sed/level/cog_wiring_overlay.hpp"
#include "sed/assets/template_provenance.hpp"
#include "sed/assets/mat_palette_check.hpp"
#include "sed/assets/thing_resize_variant.hpp"
#include "sed/assets/model_builder_ops.hpp"
#include "sed/assets/model_uv_projection.hpp"
#include "sed/assets/model_articulation_tools.hpp"
#include "sed/assets/par_authoring.hpp"
#include "sed/assets/gltf_level_export.hpp"
#include "sed/assets/string_table.hpp"
#include "sed/assets/pup.hpp"
#include "sed/level/surface_texture_bake.hpp"
#include "sed/level/geosith_gameplay_assistants.hpp"
#include "sed/level/assembly_preset.hpp"
#include "sed/level/spline_corridor.hpp"
#include "sed/level/sector_bevel.hpp"
#include "sed/level/enclosed_structure_cuts.hpp"
#include "sed/level/water_fill_solver.hpp"
#include "sed/level/wall_patch_simplify.hpp"
#include "sed/level/surface_shell_tools.hpp"
#include "sed/level/uv_chain_stitch.hpp"
#include "sed/level/scatter_and_arrays.hpp"
#include "sed/level/parity_gap_builders.hpp"
#include "sed/level/static_thing_and_headroom.hpp"
#include "sed/level/finite_lighting_states.hpp"
#include "sed/level/mission_script_recipes.hpp"
#include "sed/level/retail_and_portal_hygiene.hpp"
#include "sed/level/sky_panorama_tools.hpp"
#include "sed/level/gameplay_sight_and_water_rays.hpp"
#include "sed/level/spatial_audio_tools.hpp"
#include "sed/level/structural_diff.hpp"
#include "sed/render/floorplan_export.hpp"
#include "sed/assets/episode.hpp"
#include "sed/assets/jpeg.hpp"
#include "sed/assets/obj_import.hpp"
#include "sed/assets/png.hpp"
#include "sed/level/overview.hpp"
#include "sed/assets/cmp.hpp"
#include "sed/text.hpp"
#include "sed/render/software_snapshot.hpp"
#include "sed/render/snapshot_things.hpp"

#include <array>
#include <bit>
#include <cstring>  // RED: std::memcpy; MSVC pulled it in transitively
#include <map>
#include <optional>
#include <set>
#include <unordered_set>
#include <limits>
#include <memory>
#include <span>
#include "sed/assets/sed.hpp"
#include "sed/assets/sed_extensions.hpp"
#include "sed/level.hpp"
#include "sed/level/build.hpp"
#include "sed/level/fall_damage.hpp"
#include "sed/level/geometry.hpp"
#include "sed/level/cog_bindings.hpp"
#include "sed/level/gameplay_assistants.hpp"
#include "sed/level/panel_switch.hpp"
#include "sed/level/dynamic_vertex_colors.hpp"
#include "sed/level/spatial_selection.hpp"
#include "sed/level/sealed_seams.hpp"
#include "sed/level/thing.hpp"
#include "sed/level/thing_frames.hpp"
#include "sed/level/workbench.hpp"
#include "sed/level/recipe_requests.hpp"
#include "sed/level/recipes.hpp"
#include "sed/level/arch_validation.hpp"
#include "sed/level/package.hpp"
#include "sed/level/fan_degeneracies.hpp"
#include "sed/level/transform.hpp"
#include "sed/level/game_launch.hpp"
#include "sed/assets/resource_locator.hpp"
#include "sed/level/emissive_resolution.hpp"
#include "sed/level/lighting.hpp"
#include "sed/level/mirror.hpp"
#include "sed/level/light_limits.hpp"
#include "sed/level/ray_lighting_resources.hpp"
#include "sed/level/project_defaults.hpp"
#include "sed/level/prefab.hpp"
#include "sed/level/statistics.hpp"
#include "sed/level/level_health_metrics.hpp"
#include "sed/assets/dxf.hpp"
#include "sed/level/dxf_import.hpp"
#include "sed/assets/key.hpp"
#include "sed/assets/cog_compiler.hpp"
#include "sed/assets/cog_runtime.hpp"
#include "sed/assets/model_hierarchy.hpp"
#include "sed/assets/model_parsec_lint.hpp"
#include "sed/assets/cog_template_library.hpp"
#include "sed/assets/cog_preflight.hpp"
#include "sed/assets/cog_target.hpp"
#include "sed/assets/mat_recipe.hpp"
#include "sed/assets/model_topology_tools.hpp"
#include "sed/assets/runtime_cog_trace.hpp"
#include "sed/level/cog_lowering.hpp"
#include "sed/level/cog_retail_lints.hpp"
#include "sed/level/terrain_water_tools.hpp"
#include "sed/level/workspace_sets.hpp"
#include "sed/assets/3do.hpp"
#include "sed/assets/model_lighting.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iostream>
#include <iomanip>
#include <locale>
#include <sstream>
#include <stdexcept>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace sed_agent
{
namespace fs = std::filesystem;

namespace
{

[[noreturn]] void fail(int code, std::string message) { throw AgentError{ code, std::move(message) }; }

[[noreturn]] void failCoded(int code, std::string errorCode, std::string message)
{
    throw AgentError{ code, std::move(message), std::move(errorCode) };
}

thread_local detail::SourceReadSet* activeSourceReads = nullptr;
thread_local std::vector<std::function<void()>>* activeResourceChecks = nullptr;
thread_local const CommandOptions* activeCommandOptions = nullptr;
constexpr std::size_t kMaxArchiveBytes = 512u * 1024u * 1024u;
constexpr std::size_t kMaxExpandedArchiveBytes = 512u * 1024u * 1024u;

struct LoadedTemplateSource;

struct CommandResourceBudget
{
    std::size_t archiveBytes{ kMaxArchiveBytes };
    std::size_t archiveEntries{ 100000 };
    std::shared_ptr<detail::BakeResourceBudget> bake{ std::make_shared<detail::BakeResourceBudget>() };
    // Hash-bound resourceArchives captured by this command, keyed by path
    // and sha256: every later use shares the capture and is not charged to
    // the budget again (each op, the placement resolver and the export
    // scan name the same archives).
    std::map<std::string, sed::assets::GobArchive> capturedArchives{};
    // Retain every payload validated by a mutation/append guard. Different
    // operation-local archives must not overwrite an earlier schema choice.
    std::set<std::pair<std::string, std::string>> cogSchemaChoices{};
    // Template sources (path and sha256 -> parsed database), read and
    // charged once per command however many operations name them.
    std::map<std::string, std::shared_ptr<const LoadedTemplateSource>> templateSources{};
};
thread_local CommandResourceBudget* activeResourceBudget = nullptr;

std::string readArchiveBytes(const fs::path& path)
{
    return readFileBytes(path, activeResourceBudget ? activeResourceBudget->archiveBytes : kMaxArchiveBytes);
}

void admitCapturedArchive(const std::string_view bytes, const fs::path& path)
{
    const auto availableEntries = activeResourceBudget ? activeResourceBudget->archiveEntries : 100000u;
    const auto availableBytes = activeResourceBudget ? activeResourceBudget->archiveBytes : kMaxArchiveBytes;
    if (bytes.size() > availableBytes)
        failCoded(kExitInput, "archiveCaptureLimit", "Captured archives exceed the command byte budget");
    std::uint32_t entries{};
    try { entries = detail::admitArchiveIndex(bytes, availableEntries); }
    catch (const detail::InputReadError& error)
    {
        if (error.kind == detail::InputReadError::Kind::LimitExceeded)
            failCoded(kExitInput, "archiveIndexLimit", error.what());
        failCoded(kExitUsage, "invalid_request",
            "Resource archive is not a readable GOB/GOO archive: " + path.string() + ". " + error.what());
    }
    if (activeResourceBudget)
    {
        activeResourceBudget->archiveBytes -= bytes.size();
        activeResourceBudget->archiveEntries -= entries;
    }
}

void admitArchiveEntries(const sed::assets::GobArchive& archive,
    std::size_t& remainingBytes, std::size_t& remainingEntries)
{
    try
    {
        detail::admitArchivePayloads(archive, remainingBytes, remainingEntries);
    }
    catch (const detail::InputReadError& error)
    {
        failCoded(kExitInput, "archiveExpansionLimit", error.what());
    }
}

class CommandSourceScope
{
public:
    CommandSourceScope(const CommandOptions& options, detail::PathFormatter formatPath)
        : sources_(formatPath), previous_(activeSourceReads), previousResources_(activeResourceChecks),
        previousBudget_(activeResourceBudget), previousOptions_(activeCommandOptions)
    {
        activeSourceReads = &sources_;
        activeResourceChecks = &resourceChecks_;
        activeResourceBudget = &budget_;
        activeCommandOptions = &options;
    }
    ~CommandSourceScope()
    {
        activeSourceReads = previous_;
        activeResourceChecks = previousResources_;
        activeResourceBudget = previousBudget_;
        activeCommandOptions = previousOptions_;
    }
    CommandSourceScope(const CommandSourceScope&) = delete;
    CommandSourceScope& operator=(const CommandSourceScope&) = delete;
private:
    detail::SourceReadSet sources_;
    detail::SourceReadSet* previous_;
    std::vector<std::function<void()>> resourceChecks_;
    std::vector<std::function<void()>>* previousResources_;
    CommandResourceBudget budget_;
    CommandResourceBudget* previousBudget_;
    const CommandOptions* previousOptions_;
};

std::string lower(std::string s)
{
    std::transform(s.begin(), s.end(), s.begin(),
        [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

std::string extensionOf(const fs::path& p) { return lower(p.extension().string()); }

struct OpenedDocument
{
    sed::Level level;
    std::string inputSha256;
    std::string sourceRevision;
    std::vector<sed::assets::SedOptionalSection> nativeSections{};
    std::int64_t nativeTimestamp{};
    bool isJkl{};
    bool isSed{};
    bool isJed{};
    bool hasJkSourceFormat{};
};

std::vector<std::byte> toBytes(std::string_view s)
{
    std::vector<std::byte> out(s.size());
    std::memcpy(out.data(), s.data(), s.size());
    return out;
}

struct DocumentReadOptions
{
    bool requireLevelIdentity{};
    bool requireCompleteCollections{};
    bool preserveDuplicateTemplates{};
    bool allowJkWebArchLabels{};
};

// Opens a JKL/NDY (text) or native SED (binary) document. Any unreadable
// or unparseable input is an input error (exit 3), never a guess.
OpenedDocument openDocumentBytes(const fs::path& path, const std::string& bytes,
    detail::PathFormatter formatExtension = detail::legacyPathBytes,
    DocumentReadOptions read = {})
{
    OpenedDocument doc;
    doc.inputSha256 = sha256Hex(bytes);
    doc.sourceRevision = doc.inputSha256; // JKL contract: revision == input hash.
    const std::string ext = lower(formatExtension(path.extension()));
    doc.hasJkSourceFormat = ext == ".jkl" || ext == ".sed" || ext == ".jed" || ext == ".ned";
    try
    {
        if (ext == ".sed")
        {
            doc.isSed = true;
            sed::assets::SedFile file = sed::assets::loadSedFileBytes(toBytes(bytes));
            doc.level = std::move(file.level);
            (void)sed::assets::applySedLightRgbSection(doc.level, file.optionalSections);
            (void)sed::assets::applySedArchAuthoringSection(doc.level, file.optionalSections);
            sed::assets::applySedExtendedSections(doc.level, file.optionalSections);
            doc.nativeSections = std::move(file.optionalSections);
            doc.nativeTimestamp = file.timestamp;
        }
        else if (ext == ".jed" || ext == ".ned")
        {
            std::istringstream in(bytes);
            doc.level = sed::assets::loadFromJED(in, { .requireCompleteCollections = read.requireCompleteCollections });
            doc.isJkl = false;
            doc.isJed = true;
        }
        else if (ext == ".asc")
        {
            // The legacy editor's ASCII tri-mesh import, as RED's Open does.
            std::istringstream in(bytes);
            doc.level = sed::assets::loadFromASC(in, { .requireCompleteCollections = read.requireCompleteCollections });
        }
        else if (ext == ".lev")
        {
            // A Dark Forces level imported as JK geometry, as RED's Open does
            // with its default options. Only the .LEV bytes bound by the input
            // hash are read: the objects of a same-name .O file are not.
            std::istringstream in(bytes);
            sed::assets::LevLoadOptions options{};
            options.loadObjects = false;
            options.requireCompleteCollections = read.requireCompleteCollections;
            doc.level = sed::assets::loadFromLEV(in, options);
        }
        else // .jkl / .ndy and extension-less text levels
        {
            std::istringstream in(bytes);
            sed::assets::JklLoadOptions options;
            options.requireSectionHeader = true;
            options.requireLevelIdentity = read.requireLevelIdentity;
            options.requireCompleteCollections = read.requireCompleteCollections;
            options.preserveDuplicateTemplates = read.preserveDuplicateTemplates;
            options.allowJkWebArchLabels = read.allowJkWebArchLabels;
            doc.level = sed::assets::loadFromJKL(in, options);
            doc.isJkl = true;
        }
    }
    catch (const std::exception& e)
    {
        fail(kExitInput, std::string("cannot open document: ") + e.what());
    }
    return doc;
}

OpenedDocument openDocument(const fs::path& path, detail::PathFormatter formatExtension = detail::legacyPathBytes,
    DocumentReadOptions read = {})
{
    return openDocumentBytes(path, readFileBytes(path), formatExtension, read);
}

std::vector<sed::assets::SedOptionalSection> nativeAuthoringSections(const sed::Level& level)
{
    std::vector<sed::assets::SedOptionalSection> sections{};
    if ( const auto rgb = sed::assets::makeSedLightRgbSection(level) )
    {
        sections.push_back(*rgb);
    }
    if ( const auto arch = sed::assets::makeSedArchAuthoringSection(level) )
    {
        sections.push_back(*arch);
    }
    sed::assets::appendSedExtendedSections(level, sections);
    return sections;
}

// EDIT can contain the only copy of an unsaved script/resource buffer; HIST
// binds an undo timeline to the current Level. Retaining either unchanged
// after a model edit can also make its references or baseline stale. The
// Qt-free agent cannot safely rewrite these application-owned payloads.
std::string buildNativeOutput(const OpenedDocument& doc, const sed::Level& level,
    sed::Level* reopenedLevel = nullptr)
{
    auto sections = nativeAuthoringSections(level);
    if ( doc.isSed )
    {
        const auto baseline = sed::assets::saveToSedBytes(doc.level,
            nativeAuthoringSections(doc.level),
            sed::assets::SedSerializationProfile::ProtectedV1);
        const auto proposed = sed::assets::saveToSedBytes(level, sections,
            sed::assets::SedSerializationProfile::ProtectedV1);
        if ( baseline == proposed )
        {
            // Preserve even future optional sections byte-for-byte, including
            // their original ordering, for native copies and true no-op edits.
            sections = doc.nativeSections;
        }
        else if ( std::any_of(doc.nativeSections.begin(), doc.nativeSections.end(),
            [](const sed::assets::SedOptionalSection& section)
            {
                // These known sections are rebuilt from the current Level.
                // Workspace and history still require GUI transactions.
                return section.type != sed::assets::SedLightRgbSectionType
                    && section.type != sed::assets::SedArchAuthoringSectionType
                    && section.type != sed::assets::SedLogicalCogSectionType
                    && section.type != sed::assets::SedLightingMetaSectionType
                    && section.type != sed::assets::SedWorkspaceMetaSectionType
                    && section.type != sed::assets::SedDroidWorksImportSectionType
                    && section.type != sed::assets::SedIjimImportSectionType;
            }) )
        {
            failCoded(kExitRefusal, "nativeWorkspaceEditUnsupported",
                "Cannot edit this native SED document through the agent: "
                "its workspace, history or unknown optional sections require "
                "a document-aware transaction. Edit it in RED, or explicitly "
                "convert a separate working copy to an engine format first.");
        }
    }
    const auto bytes = sed::assets::saveToSedBytes(level, sections,
        sed::assets::SedSerializationProfile::ProtectedV1, doc.nativeTimestamp);
    auto reopened = sed::assets::loadSedFileBytes(bytes);
    (void)sed::assets::applySedLightRgbSection(reopened.level, reopened.optionalSections);
    (void)sed::assets::applySedArchAuthoringSection(reopened.level, reopened.optionalSections);
    sed::assets::applySedExtendedSections(reopened.level, reopened.optionalSections);
    if ( reopenedLevel )
    {
        *reopenedLevel = std::move(reopened.level);
    }
    std::string output(bytes.size(), '\0');
    std::memcpy(output.data(), bytes.data(), bytes.size());
    return output;
}

void checkApplyOutputFormat(const OpenedDocument& doc, const fs::path& path, const bool writeJed = false,
    detail::PathFormatter formatExtension = detail::legacyPathBytes)
{
    const std::string expected = doc.isSed ? ".sed" : writeJed ? ".jed"
        : doc.level.kind == sed::ProjectType::IJIM ? ".ndy" : ".jkl";
    if ( lower(formatExtension(path.extension())) != expected )
    {
        failCoded(kExitRefusal, "outputFormatMismatch",
            "Apply output must end in " + expected
            + " to match the reviewed serialization; use convert for a format change.");
    }
}

// Optional resource evidence for the JKL writer's dependency scan. Without
// it the writer can only count what the document names directly, so the
// declared SOUNDS, MATERIALS and KEYFRAMES capacities omit everything a
// model, puppet, sound class or script pulls in.
struct ExportDependencyScan
{
    static constexpr std::size_t kMaxWarnings = 64;
    const sed::assets::ResourceLocator* resources{};
    const sed::assets::Templates* templates{};
    sed::assets::JklExportBufferReport* buffers{};
    std::vector<std::string>* warnings{};
    bool* warningsTruncated{};
    bool preserveDocumentTemplates{};
};

void requireMatchingExportCogSources(const sed::assets::ResourceLocator& resources)
{
    if ( !activeResourceBudget )
    {
        return;
    }
    std::map<std::string, std::string> exportHashes;
    for ( const auto& [name, schemaHash] : activeResourceBudget->cogSchemaChoices )
    {
        auto found = exportHashes.find(name);
        if ( found == exportHashes.end() )
        {
            const auto payload = resources.tryReadTextWithExt(name, ".cog");
            found = exportHashes.emplace(name, payload ? sha256Hex(*payload) : std::string{}).first;
        }
        if ( found->second != schemaHash )
        {
            failCoded(kExitRefusal, "exportCogResourceAmbiguous",
                "COG schema and export resource payloads differ for '" + name
                    + "'; supply unambiguous hash-bound archives for both the operation and export.");
        }
    }
}

// JED, the editor format JED, NJED and RED's own Save read and write, holds JK
// and MotS levels. The bytes are read back before they are reported: a reload
// that changes the project or loses sectors, faces, corners, Things (or their
// templates), lights or COGs is refused outright. What the format itself
// cannot hold is listed in `losses` (each {what, count, examples}): JED keeps
// no level templates (JED keeps them in the project's template file) and no
// Thing instance names (a JED Thing row names only its template) or authored
// JKL sound preload rows. Callers
// write a lossy JED only against the reviewed outputSha256.
std::string buildJedOutput(const sed::Level& level, sed::Level* reopenedLevel = nullptr, Json* losses = nullptr)
{
    if ( level.kind != sed::ProjectType::JKDF2 && level.kind != sed::ProjectType::MOTS )
    {
        failCoded(kExitRefusal, "outputFormatMismatch", "JED holds JK and MotS levels; write this project as .jkl, .ndy or .sed");
    }
    std::string text;
    sed::Level back;
    try
    {
        std::ostringstream out;
        sed::assets::saveToJED(level, out);
        text = out.str();
        std::istringstream in(text);
        back = sed::assets::loadFromJED(in);
    }
    catch ( const std::exception& error )
    {
        failCoded(kExitRefusal, "jedWriteFailed", std::string("cannot write this level as JED: ") + error.what());
    }
    const auto corners = [](const sed::Level& l) {
        std::size_t surfaces = 0, total = 0;
        for ( const auto& sector : l.sectors )
        {
            surfaces += sector.surfaces.size();
            for ( const auto& surface : sector.surfaces ) total += surface.vertices.size();
        }
        return std::pair<std::size_t, std::size_t>{ surfaces, total };
    };
    const auto templateOf = [](const sed::Thing& thing) -> const std::string& {
        return thing.templateName.empty() ? thing.name : thing.templateName;
    };
    std::string lost;
    const auto note = [&](const bool same, const char* what) { if ( !same ) lost += (lost.empty() ? "" : ", ") + std::string(what); };
    note(back.kind == level.kind, "project type");
    note(back.sectors.size() == level.sectors.size(), "sectors");
    note(corners(back) == corners(level), "faces or corners");
    note(back.things.size() == level.things.size(), "Things");
    bool templatesKept = back.things.size() == level.things.size();
    for ( std::size_t i = 0; templatesKept && i < level.things.size(); ++i )
    {
        templatesKept = sed::text::iequalsAscii(templateOf(back.things[i]), templateOf(level.things[i]));
    }
    note(templatesKept, "Thing templates");
    note(back.lights.size() == level.lights.size(), "lights");
    note(back.cogs.size() == level.cogs.size(), "COGs");
    if ( !lost.empty() )
    {
        failCoded(kExitRefusal, "jedRoundTripLoss", "Reading the JED back changes the " + lost + "; it was not written");
    }
    if ( losses )
    {
        *losses = Json::makeArray();
        const auto add = [&](const char* what, const std::size_t count, Json examples) {
            Json row = Json::makeObject();
            row.set("what", Json::makeString(what));
            row.set("count", Json::makeNumber(static_cast<double>(count)));
            row.set("examples", std::move(examples));
            losses->array.push_back(std::move(row));
        };
        if ( back.templates.size() < level.templates.size() )
        {
            Json names = Json::makeArray();
            for ( std::size_t i = 0; i < level.templates.size() && names.array.size() < 8; ++i )
                names.array.push_back(Json::makeString(level.templates[i].name));
            add("levelTemplates", level.templates.size() - back.templates.size(), std::move(names));
        }
        if ( !level.jklSoundPreloads.rows.empty() )
        {
            add("jklSoundPreloadRows", level.jklSoundPreloads.rows.size(), Json::makeArray());
        }
        std::size_t renamed = 0;
        Json examples = Json::makeArray();
        for ( const auto& thing : level.things )
        {
            if ( thing.templateName.empty() || sed::text::iequalsAscii(thing.templateName, thing.name) ) continue;
            ++renamed;
            if ( examples.array.size() < 8 ) examples.array.push_back(Json::makeString(thing.templateName + " " + thing.name));
        }
        if ( renamed ) add("thingNames", renamed, std::move(examples));
    }
    if ( reopenedLevel ) *reopenedLevel = std::move(back);
    return text;
}

// Serializes an isolated document copy and reopens it, so a plan can
// never report bytes the reader would reject. Returns the output bytes.
std::string buildOutput(const OpenedDocument& doc, const sed::Level& level,
    const ExportDependencyScan* scan = nullptr, sed::Level* reopenedLevel = nullptr)
{
    try
    {
        if (doc.isSed)
        {
            return buildNativeOutput(doc, level, reopenedLevel);
        }
        sed::assets::JklSaveOptions options{};
        std::optional<sed::Level> hydrated;
        if (scan)
        {
            options.resources = scan->resources;
            options.templatesDb = scan->templates;
            options.preserveDocumentTemplates = scan->preserveDocumentTemplates;
            if ( scan->resources )
            {
                requireMatchingExportCogSources(*scan->resources);
                if ( !level.cogs.empty() )
                {
                    hydrated.emplace(level);
                    if ( !sed::assets::finalizeJklImportCogValues(*hydrated, *scan->resources, true) )
                    {
                        failCoded(kExitRefusal, "exportCogReferenceUnresolved",
                            "Cannot hydrate imported COG values/defaults without repairing a target; repair it explicitly first.");
                    }
                }
            }
            if (scan->warnings)
            {
                options.onDiagnostic = [scan](const sed::DiagnosticSeverity severity, const std::string_view message)
                {
                    if (severity != sed::DiagnosticSeverity::warning) return;
                    if (scan->warnings->size() < ExportDependencyScan::kMaxWarnings)
                        scan->warnings->emplace_back(message);
                    else if (scan->warningsTruncated)
                        *scan->warningsTruncated = true;
                };
            }
        }
        const sed::Level& exportLevel = hydrated ? *hydrated : level;
        const auto built = sed::assets::buildJklExport(exportLevel, options);
        if ( scan && scan->buffers )
        {
            *scan->buffers = built.buffers;
            // Reading any JKL COGS section sets the flag, and hydration clears it. Hydration runs
            // only when the level places COGs, so a level without rows has nothing left unresolved.
            if ( scan->resources && exportLevel.importedJklCogRowsPresent && !exportLevel.cogs.empty() )
            {
                scan->buffers->dependencyScanComplete = false;
                sed::diagnosticEmit(options.onDiagnostic, sed::DiagnosticSeverity::warning,
                    "Imported COG arguments remain unresolved; export dependencies may be incomplete.");
            }
        }
        std::istringstream in(built.text);
        auto reopened = sed::assets::loadFromJKL(in);
        if ( reopenedLevel )
        {
            *reopenedLevel = std::move(reopened);
        }
        return built.text;
    }
    catch (const std::exception& e)
    {
        fail(kExitInput, std::string("cannot serialize document: ") + e.what());
    }
}

void checkRevision(const OpenedDocument& doc, const Json& request)
{
    if (const Json* v = request.find("inputSha256"))
    {
        if (v->type != Json::Type::String) fail(kExitUsage, "inputSha256 must be a string");
        if (lower(v->str) != doc.inputSha256)
            fail(kExitConflict, "inputSha256 does not match the current input (stale request)");
    }
    if (const Json* v = request.find("sourceRevision"))
    {
        if (v->type != Json::Type::String) fail(kExitUsage, "sourceRevision must be a string");
        if (lower(v->str) != doc.sourceRevision)
            fail(kExitConflict, "sourceRevision does not match the current input (stale request)");
    }
}

void checkSchemaVersion(const Json& request)
{
    if (const Json* v = request.find("schemaVersion"))
    {
        if (v->type != Json::Type::Number || v->number != 1)
            fail(kExitUsage, "unsupported schemaVersion (expected 1)");
    }
}

std::string requiredString(const Json& obj, const char* key, const char* what)
{
    const Json* v = obj.find(key);
    if (!v || v->type != Json::Type::String || v->str.empty())
        fail(kExitUsage, std::string(what) + " requires string '" + key + "'");
    return v->str;
}

std::optional<std::string> optionalString(const Json& obj, const char* key)
{
    const Json* v = obj.find(key);
    if (!v) return std::nullopt;
    if (v->type != Json::Type::String) fail(kExitUsage, std::string("'") + key + "' must be a string");
    return v->str;
}

long long requiredInt(const Json& obj, const char* key, const char* what)
{
    const Json* v = obj.find(key);
    if (!v || v->type != Json::Type::Number || !std::isfinite(v->number)
        || v->number != std::floor(v->number)
        || v->number < std::numeric_limits<std::int32_t>::min()
        || v->number > std::numeric_limits<std::int32_t>::max())
        fail(kExitUsage, std::string(what) + " requires integer '" + key + "'");
    return static_cast<long long>(v->number);
}

// --- COG script archives (A-23) -------------------------------------------
// Explicit, hash-bound GOB/GOO archives only; nothing is discovered.

struct CogArchiveSet
{
    std::vector<sed::assets::CogScriptArchive> archives{};
    std::string revision{}; // sha256 over ordered archive hashes + entries read
};

// D-07 receipt plumbing: retail mip notes (a short chain, or more levels than
// the retail texture record holds) from every MAT in the supplied archives,
// surfaced as assetNotices on validation outcomes.
Json matAssetNotices(const CogArchiveSet& set)
{
    Json notices = Json::makeArray();
    for (std::size_t a = 0; a < set.archives.size(); ++a)
    {
        for (const sed::assets::CogScriptCandidate& candidate : set.archives[a])
        {
            if (!lower(candidate.entryName).ends_with(".mat"))
            {
                continue;
            }
            try
            {
                std::vector<std::byte> raw(candidate.text.size());
                for (std::size_t i = 0; i < raw.size(); ++i)
                {
                    raw[i] = static_cast<std::byte>(candidate.text[i]);
                }
                const sed::assets::MatFile mat =
                    sed::assets::MatFile::parse(std::move(raw));
                for (const std::string* note : { &mat.mipFallbackNote(), &mat.mipLimitNote() })
                {
                    if (note->empty())
                    {
                        continue;
                    }
                    Json row = Json::makeObject();
                    row.set("archive", Json::makeNumber(static_cast<double>(a)));
                    row.set("entry", Json::makeString(candidate.entryName));
                    row.set("note", Json::makeString(*note));
                    notices.array.push_back(std::move(row));
                }
            }
            catch (const std::exception&)
            {
                // An unparsable MAT is a validation finding elsewhere,
                // never a mip notice.
            }
        }
    }
    return notices;
}

// Reads, hash-checks, admits and opens one resourceArchives entry once per
// command; a repeated path and hash returns the same capture.
sed::assets::GobArchive captureResourceArchive(const std::string& path, const std::string& expectedSha,
    bool utf8Path = false)
{
    const std::string key = path + '\n' + expectedSha;
    if (activeResourceBudget)
    {
        const auto found = activeResourceBudget->capturedArchives.find(key);
        if (found != activeResourceBudget->capturedArchives.end()) return found->second;
    }
    const fs::path nativePath = utf8Path ? pathFromUtf8(path) : fs::path(path);
    const std::string bytes = readArchiveBytes(nativePath);
    if (sha256Hex(bytes) != expectedSha)
        fail(kExitConflict, "resource archive sha256 does not match (stale archive): " + path);
    admitCapturedArchive(bytes, nativePath);
    sed::assets::GobArchive gob;
    try { gob = sed::assets::GobArchive::fromBytes(toBytes(bytes), nativePath); }
    catch (const std::exception& e) {
        failCoded(kExitUsage, "invalid_request",
                  "Resource archive is not a readable GOB/GOO archive: " + path + ". " + e.what());
    }
    if (activeResourceBudget) activeResourceBudget->capturedArchives.emplace(key, gob);
    return gob;
}

CogArchiveSet loadCogArchives(const Json& request, bool utf8Paths = false)
{
    const Json* list = request.find("resourceArchives");
    if (!list || list->type != Json::Type::Array || list->array.empty())
        fail(kExitUsage, "request requires non-empty 'resourceArchives' (explicit hash-bound archives)");
    if (list->array.size() > 16) fail(kExitUsage, "too many resourceArchives (max 16)");
    CogArchiveSet set;
    std::string revisionInput;
    std::size_t remainingBytes = kMaxExpandedArchiveBytes;
    std::size_t remainingEntries = 100000;
    for (const Json& item : list->array)
    {
        if (!item.isObject()) fail(kExitUsage, "resourceArchives entries must be objects");
        const std::string path = requiredString(item, "path", "resourceArchives entry");
        const std::string expected = lower(requiredString(item, "sha256", "resourceArchives entry"));
        const sed::assets::GobArchive gob = captureResourceArchive(path, expected, utf8Paths);
        sed::assets::CogScriptArchive archive;
        admitArchiveEntries(gob, remainingBytes, remainingEntries);
        for (const auto& entry : gob.entries())
        {
            std::string text;
            try
            {
                const auto raw = gob.read(entry.name);
                text.assign(reinterpret_cast<const char*>(raw.data()), raw.size());
            }
            catch (const std::exception& e) { fail(kExitInput, std::string("cannot read archive entry: ") + e.what()); }
            revisionInput += expected + "|" + entry.name + "|" + sha256Hex(text) + "\n";
            archive.push_back(sed::assets::CogScriptCandidate{ entry.name, std::move(text) });
        }
        set.archives.push_back(std::move(archive));
    }
    set.revision = sha256Hex(revisionInput);

    return set;
}

// Mounts the patch's hash-bound resourceArchives for the JKL writer. The
// list is ordered like COG and package resolution (an earlier archive wins),
// while a locator gives the last mount priority, so mount in reverse. The
// locator is archive-only: a name in the level (an absolute path, say) can
// never open a file on disk, and reads as a missing resource instead, which
// marks the scan incomplete. Each archive's payloads are admitted against
// the expansion budget first, as COG resolution does, so index rows that
// alias one payload cannot multiply the scan's work without bound.
sed::assets::ResourceLocator exportResourceLocator(const Json& request, sed::ProjectType kind, bool utf8Paths = false)
{
    const Json* list = request.find("resourceArchives");
    if (!list || list->type != Json::Type::Array || list->array.empty())
        fail(kExitUsage, "expected non-empty 'resourceArchives' (explicit hash-bound archives)");
    if (list->array.size() > 16) fail(kExitUsage, "too many resourceArchives (max 16)");
    std::vector<sed::assets::GobArchive> archives;
    std::size_t remainingBytes = kMaxExpandedArchiveBytes;
    std::size_t remainingEntries = 100000;
    for (const Json& item : list->array)
    {
        if (!item.isObject()) fail(kExitUsage, "resourceArchives entries must be objects");
        const std::string path = requiredString(item, "path", "resourceArchives entry");
        const std::string expected = lower(requiredString(item, "sha256", "resourceArchives entry"));
        archives.push_back(captureResourceArchive(path, expected, utf8Paths));
        admitArchiveEntries(archives.back(), remainingBytes, remainingEntries);
    }
    sed::assets::ResourceLocator locator;
    locator.setArchivesOnly(true);
    locator.setDroidWorksLayout(kind == sed::ProjectType::DroidWorks);
    for (auto it = archives.rbegin(); it != archives.rend(); ++it) locator.mountGob(std::move(*it));
    return locator;
}

std::optional<sed::assets::CogSchema> resolveCommandCogSchema(
    const std::string_view name, const CogArchiveSet& set)
{
    auto schema = sed::assets::resolveCogSchema(name, set.archives);
    if ( schema && activeResourceBudget )
    {
        activeResourceBudget->cogSchemaChoices.emplace(
            std::string(name), sed::level::cogSchemaSha256Hex(*schema));
    }
    return schema;
}

sed::level::CogSchemaResolver cogResolver(CogArchiveSet set)
{
    const auto captured = std::make_shared<const CogArchiveSet>(std::move(set));
    return [captured](std::string_view name) -> std::optional<sed::assets::CogSchema> {
        return resolveCommandCogSchema(name, *captured);
    };
}

std::string_view symbolKindName(sed::assets::CogSchemaSymbolKind kind)
{
    using K = sed::assets::CogSchemaSymbolKind;
    switch (kind)
    {
    case K::message: return "message"; case K::int_: return "int";
    case K::flex: return "flex"; case K::float_: return "float";
    case K::vector: return "vector"; case K::thing: return "thing";
    case K::sector: return "sector"; case K::surface: return "surface";
    case K::sound: return "sound"; case K::material: return "material";
    case K::model: return "model"; case K::template_: return "template";
    case K::keyframe: return "keyframe"; case K::ai: return "ai";
    case K::cog: return "cog"; default: return "unknown";
    }
}

sed::assets::CogSchemaSymbolKind parseSymbolKind(const std::string& text)
{
    using K = sed::assets::CogSchemaSymbolKind;
    const std::string s = lower(text);
    if (s == "message") return K::message; if (s == "int" || s == "integer") return K::int_;
    if (s == "flex") return K::flex; if (s == "float") return K::float_;
    if (s == "vector" || s == "vect") return K::vector; if (s == "thing" || s == "thg") return K::thing;
    if (s == "sector" || s == "sec") return K::sector; if (s == "surface" || s == "srf") return K::surface;
    if (s == "sound" || s == "wav") return K::sound; if (s == "material" || s == "mat") return K::material;
    if (s == "model" || s == "3do") return K::model; if (s == "template" || s == "tpl") return K::template_;
    if (s == "keyframe" || s == "key") return K::keyframe; if (s == "ai") return K::ai;
    if (s == "cog") return K::cog;
    return K::unknown;
}

sed::level::CogReferenceKind parseReferenceKind(const std::string& text)
{
    const std::string s = lower(text);
    if (s == "thing") return sed::level::CogReferenceKind::thing;
    if (s == "sector") return sed::level::CogReferenceKind::sector;
    if (s == "surface") return sed::level::CogReferenceKind::surface;
    if (s == "cog") return sed::level::CogReferenceKind::cog;
    return sed::level::CogReferenceKind::other;
}

std::optional<std::string> expectedScriptHash(const Json& obj)
{
    if (auto v = optionalString(obj, "expectedScriptSha256")) return v;
    if (auto v = optionalString(obj, "scriptSha256")) return v;
    if (auto v = optionalString(obj, "cogSchemaSha256Hex")) return v;
    return std::nullopt;
}

// Stale script bytes are a conflict (exit 4), never a typed refusal.
void checkScriptHash(const sed::assets::CogSchema* schema, const std::optional<std::string>& expected)
{
    if (!expected) return;
    if (!schema) fail(kExitConflict, "expectedScriptSha256 supplied but the script cannot be resolved (stale request)");
    const std::string actual = sed::level::cogSchemaSha256Hex(*schema);
    if (lower(*expected) != lower(actual))
        fail(kExitConflict, "expectedScriptSha256 does not match the resolved script (stale script hash)");
}

[[noreturn]] void failCogRefusal(const sed::level::CogMutationFailure& failure)
{
    failCoded(kExitRefusal, failure.code, failure.code + ": " + failure.message);
}

// JSON numbers for typed COG values: integral values exactly (so an int of
// 2000000000 stays an int), others in shortest round-trip form; the typed
// parser then decides whether the symbol's kind accepts them.
std::string cogNumberText(const double number)
{
    if (number == std::floor(number) && std::fabs(number) < 9.0e15)
        return std::to_string(static_cast<long long>(number));
    // Shortest fixed or scientific spelling that reads back exactly.
    for (int digits = 6; digits <= 17; ++digits)
    {
        std::ostringstream shorter;
        shorter.imbue(std::locale::classic());
        shorter << std::setprecision(digits) << number;
        double back = 0.0;
        std::istringstream in(shorter.str());
        in.imbue(std::locale::classic());
        if ((in >> back) && back == number) return shorter.str();
    }
    std::ostringstream text;
    text.imbue(std::locale::classic());
    text << std::setprecision(17) << number;
    return text.str();
}

// A COG surface target may be named as {sector, surface} instead of the
// level's surface number, which an agent would otherwise have to count.
std::int32_t cogTargetIndex(const sed::Level& level, const Json& obj, const std::string& kind,
    const char* context)
{
    const bool hasPair = obj.find("sector") != nullptr || obj.find("surface") != nullptr;
    if (hasPair)
    {
        if (lower(kind) != "surface")
            fail(kExitUsage, std::string(context) + ": 'sector'/'surface' name a surface target; use targetIndex for other kinds");
        if (obj.find("targetIndex"))
            fail(kExitUsage, std::string(context) + ": give either targetIndex or sector/surface, not both");
        const long long sector = requiredInt(obj, "sector", context);
        const long long surface = requiredInt(obj, "surface", context);
        const auto index = (sector < 0 || surface < 0 || sector > std::numeric_limits<std::int32_t>::max()
                || surface > std::numeric_limits<std::int32_t>::max())
            ? std::nullopt
            : sed::level::cogSurfaceTargetIndex(level, static_cast<std::int32_t>(sector),
                static_cast<std::int32_t>(surface));
        if (!index)
            failCoded(kExitRefusal, "cogTargetOutOfRange", "cogTargetOutOfRange: sector "
                + std::to_string(sector) + " surface " + std::to_string(surface)
                + " is not a surface with a provable COG surface number");
        return *index;
    }
    return static_cast<std::int32_t>(requiredInt(obj, "targetIndex", context));
}

void applyAddCogOp(sed::Level& level, const Json& op, const Json& request, int opIndex)
{
    (void)opIndex;
    const std::string script = requiredString(op, "script", "addCog operation");
    const auto expected = expectedScriptHash(op).has_value() ? expectedScriptHash(op) : expectedScriptHash(request);
    const CogArchiveSet set = [&] {
        // Archives may live on the patch root or on the operation.
        if (op.find("resourceArchives")) { Json tmp = Json::makeObject(); tmp.set("resourceArchives", *op.find("resourceArchives")); return loadCogArchives(tmp); }
        return loadCogArchives(request);
    }();
    auto schema = resolveCommandCogSchema(script, set);
    checkScriptHash(schema ? &*schema : nullptr, expected);
    const Json* bindingsJson = op.find("bindings");
    if (!bindingsJson || bindingsJson->type != Json::Type::Array)
        fail(kExitUsage, "addCog operation requires a 'bindings' array");
    // Refuse an oversized request before resolving any target.
    if (bindingsJson->array.size() > 256)
        failCoded(kExitRefusal, "cogBindingBudget", "cogBindingBudget: a new COG accepts at most 256 bindings");
    std::vector<sed::level::CogNamedBinding> bindings;
    for (const Json& b : bindingsJson->array)
    {
        if (!b.isObject()) fail(kExitUsage, "addCog bindings entries must be objects");
        std::string symbol;
        if (auto s = optionalString(b, "symbol")) symbol = *s;
        else if (auto s = optionalString(b, "symbolName")) symbol = *s;
        else if (auto s = optionalString(b, "name")) symbol = *s;
        else fail(kExitUsage, "addCog binding requires 'symbol'");
        const std::string kind = requiredString(b, "kind", "addCog binding");
        sed::level::CogNamedBinding binding{ symbol, parseReferenceKind(kind), -1 };
        // Non-reference symbols (flex, float, int, sound, ...) take a typed
        // value or the script's declared default instead of a target.
        const Json* value = b.find("value");
        const Json* useDefault = b.find("default");
        if (value || useDefault)
        {
            if (b.find("targetIndex") || b.find("sector") || b.find("surface"))
                fail(kExitUsage, "addCog binding '" + symbol + "': a value binding has no target");
            if (useDefault && (useDefault->type != Json::Type::Bool || !useDefault->boolean))
                fail(kExitUsage, "addCog binding '" + symbol + "': 'default' must be true when given");
            if (value)
            {
                if (value->type == Json::Type::String) binding.valueText = value->str;
                else if (value->type == Json::Type::Number && std::isfinite(value->number))
                    binding.valueText = cogNumberText(value->number);
                else fail(kExitUsage, "addCog binding '" + symbol + "': 'value' must be a string or a finite number");
            }
            binding.useDefault = useDefault != nullptr;
        }
        else if (binding.kind != sed::level::CogReferenceKind::other)
        {
            binding.targetIndex = cogTargetIndex(level, b, kind, "addCog binding");
        }
        if (binding.kind == sed::level::CogReferenceKind::other)
        {
            const auto declared = parseSymbolKind(kind);
            if (declared == sed::assets::CogSchemaSymbolKind::unknown)
                fail(kExitUsage, "addCog binding '" + symbol + "': unknown kind '" + kind + "'");
            binding.declaredKind = declared;
        }
        // A typed symbol with neither value nor default is refused by the
        // core with its own code, naming the symbol.
        bindings.push_back(std::move(binding));
    }
    // `defaults: true` gives every non-reference symbol the caller did not
    // bind its declared default. References (thing, sector, surface, cog)
    // are never filled in: each one is bound explicitly, -1 for none.
    if (const Json* defaults = op.find("defaults"))
    {
        if (defaults->type != Json::Type::Bool)
            fail(kExitUsage, "addCog 'defaults' must be a boolean");
        if (defaults->boolean && schema)
        {
            for (const sed::assets::CogSymbol* symbol : schema->levelValues())
            {
                if (sed::level::cogReferenceKindForSymbol(symbol->kind) != sed::level::CogReferenceKind::other)
                    continue;
                const bool bound = std::any_of(bindings.begin(), bindings.end(),
                    [&](const sed::level::CogNamedBinding& item)
                    { return sed::text::iequalsAscii(item.symbolName, symbol->name); });
                if (bound) continue;
                sed::level::CogNamedBinding binding{ symbol->name, sed::level::CogReferenceKind::other, -1 };
                binding.useDefault = true;
                bindings.push_back(std::move(binding));
            }
        }
    }
    auto prepared = sed::level::prepareAddCog(level, script, schema ? &*schema : nullptr,
        bindings, cogResolver(set), expected);
    if (!prepared.ok()) failCogRefusal(*prepared.failure);
    if (!prepared.apply(level)) fail(kExitConflict, "addCog prepared step is stale for this document");
}

// Headless counterpart of the GUI's Make Door: same core conversion, same
// fixed stock script, symbols loaded with defaults from the patch
// resources. Height defaults to the core bounding-box resolution over
// embedded level templates (no project template database headlessly);
// an explicit 'height' overrides it.
// Headless counterpart of the editor's project template database. A new
// document carries no templates, so nothing can be placed until the templates
// a design needs (and everything they inherit from or name) are copied in.
// The source is an explicit hash-bound .tpl file; the bundled data/master.tpl
// and data/mots.tpl are the usual choices. Templates the document already
// defines are kept exactly as authored and are never overwritten.
// defineTemplate: a new template for this level, e.g. a prop whose model
// lives in a custom archive. The definition is parsed by the same template
// reader that loads master.tpl, so it is typed exactly as an imported one.
void applyDefineTemplateOp(sed::Level& level, const Json& op, Json& reports, const std::size_t opIndex)
{
    for (const auto& [key, value] : op.object)
    {
        (void)value;
        if (key != "op" && key != "name" && key != "parent" && key != "values")
            fail(kExitUsage, "Unknown field '" + key + "' in defineTemplate");
    }
    // The game reads template lines with its own tokenizer: commas separate
    // arguments like spaces, a trailing backslash joins the next line, and a
    // line starting with ';' is a comment. A token must read back as exactly
    // one argument there, so none of those characters are accepted, and
    // parentheses (frames) must balance.
    const auto token = [](const std::string& text, const std::size_t maxLength)
    {
        if (text.empty() || text.size() > maxLength) return false;
        int depth = 0;
        for (const unsigned char c : text)
        {
            if (c <= 32 || c >= 127 || c == '"' || c == '#' || c == '=' || c == ',' || c == '\\') return false;
            if (c == '(') ++depth;
            if (c == ')' && --depth < 0) return false;
        }
        return depth == 0;
    };
    const std::string name = requiredString(op, "name", "defineTemplate");
    const std::string parent = requiredString(op, "parent", "defineTemplate");
    if (!token(name, 31) || name.front() == ';')
        fail(kExitUsage, "defineTemplate 'name' must be an ASCII token of at most 31 characters "
                         "(no commas, backslashes or quotes, not starting with ';')");
    if (!token(parent, 31)) fail(kExitUsage, "defineTemplate 'parent' must be a template name or \"none\"");
    const auto present = [&level](const std::string_view wanted)
    {
        return std::any_of(level.templates.begin(), level.templates.end(),
            [&](const sed::ThingTemplate& item) { return sed::text::iequalsAscii(item.name, wanted); });
    };
    if (present(name))
        failCoded(kExitRefusal, "templateExists", "templateExists: the level already defines '" + name + "'");
    if (!sed::text::iequalsAscii(parent, "none") && !present(parent))
        failCoded(kExitRefusal, "templateParentMissing", "templateParentMissing: '" + parent
            + "' is not defined in the level; import it first (importTemplates)");
    const Json* values = op.find("values");
    if (!values || !values->isObject() || values->object.empty() || values->object.size() > 64)
        fail(kExitUsage, "defineTemplate requires 'values': an object of 1..64 template parameters");
    std::string line = name + " " + parent;
    for (const auto& [key, value] : values->object)
    {
        if (!token(key, 31)) fail(kExitUsage, "defineTemplate parameter names must be ASCII tokens");
        std::string text;
        if (value.type == Json::Type::String) text = value.str;
        else if (value.type == Json::Type::Number && std::isfinite(value.number))
            text = cogNumberText(value.number); // an integral value stays an integer the game's atoi reads
        else fail(kExitUsage, "defineTemplate parameter '" + key + "' must be a string or a finite number");
        if (!token(text, 127))
            fail(kExitUsage, "defineTemplate parameter '" + key + "' has an invalid value (a single token without "
                             "spaces, commas, backslashes, quotes, '#' or '=', with balanced parentheses)");
        line += " " + key + "=" + text;
    }
    sed::assets::Templates parsed;
    try
    {
        std::istringstream in(line + "\n");
        parsed = sed::assets::loadTemplates(in);
    }
    catch (const std::exception& e)
    {
        failCoded(kExitUsage, "invalid_request", std::string("defineTemplate does not parse as a template: ") + e.what());
    }
    const sed::ThingTemplate* made = parsed.find(name);
    if (!made || made->values.size() != values->object.size())
        failCoded(kExitUsage, "invalid_request", "defineTemplate does not parse as a template: " + line);
    level.templates.push_back(*made);
    Json report = Json::makeObject();
    report.set("operation", Json::makeNumber(static_cast<double>(opIndex)));
    report.set("defined", Json::makeString(name));
    report.set("line", Json::makeString(line));
    reports.array.push_back(std::move(report));
}

// A hash-bound template file ({path, sha256}), as named by an importTemplates
// operation or by the patch root.
struct LoadedTemplateSource
{
    sed::assets::Templates database;
    std::string sha256;
};

std::shared_ptr<const LoadedTemplateSource> loadTemplateSource(const Json& source)
{
    constexpr std::size_t kMaxTemplateSourceBytes = 16u * 1024u * 1024u;
    if (!source.isObject())
        fail(kExitUsage, "'templateSource' must be an object {path, sha256}");
    for (const auto& [key, value] : source.object)
    {
        (void)value;
        if (key != "path" && key != "sha256")
            fail(kExitUsage, "Unknown field '" + key + "' in templateSource");
    }
    const std::string path = requiredString(source, "path", "templateSource");
    const std::string expected = lower(requiredString(source, "sha256", "templateSource"));
    const std::string cacheKey = path + '\n' + expected;
    if (activeResourceBudget)
    {
        const auto found = activeResourceBudget->templateSources.find(cacheKey);
        if (found != activeResourceBudget->templateSources.end())
            return found->second;
    }
    auto loaded = std::make_shared<LoadedTemplateSource>();
    loaded->sha256 = expected;
    const std::size_t available = activeResourceBudget ? activeResourceBudget->archiveBytes : kMaxArchiveBytes;
    const std::string bytes = readFileBytes(path, std::min(kMaxTemplateSourceBytes, available));
    if (sha256Hex(bytes) != loaded->sha256)
        fail(kExitConflict, "template source sha256 does not match (stale template file): " + path);
    try
    {
        std::istringstream in(bytes);
        loaded->database = sed::assets::loadTemplates(in);
    }
    catch (const std::exception& e)
    {
        failCoded(kExitUsage, "invalid_request",
            std::string("templateSource is not a readable template file: ") + e.what());
    }
    if (activeResourceBudget)
    {
        // Each distinct source is charged once, like a captured archive.
        activeResourceBudget->archiveBytes -= std::min(bytes.size(), activeResourceBudget->archiveBytes);
        activeResourceBudget->templateSources.emplace(cacheKey, loaded);
    }
    return loaded;
}

void applyImportTemplatesOp(sed::Level& level, const Json& op, const Json& request,
    const std::size_t opIndex, Json& reports)
{
    constexpr std::size_t kMaxRequestedTemplates = 256;
    constexpr std::size_t kMaxImportedTemplates = 4096;
    for (const auto& [key, value] : op.object)
    {
        (void)value;
        if (key != "op" && key != "templates" && key != "templateSource")
            fail(kExitUsage, "Unknown field '" + key + "' in importTemplates");
    }
    const Json* names = op.find("templates");
    if (!names || names->type != Json::Type::Array || names->array.empty()
        || names->array.size() > kMaxRequestedTemplates)
        fail(kExitUsage, "importTemplates requires 'templates': 1..256 template names");
    const Json* source = op.find("templateSource");
    if (!source) source = request.find("templateSource");
    if (!source || !source->isObject())
        fail(kExitUsage, "importTemplates requires 'templateSource' {path, sha256} on the operation or the patch");
    const std::shared_ptr<const LoadedTemplateSource> loaded = loadTemplateSource(*source);
    const sed::assets::Templates& database = loaded->database;
    const std::string& expected = loaded->sha256;

    // Every name the walk meets (imported, already present or unresolved)
    // counts against this cap, so one template naming a million distinct
    // templates is refused rather than walked.
    constexpr std::size_t kMaxVisitedNames = 65536;
    std::unordered_set<std::string> documentNames;    // lowercase, trimmed
    documentNames.reserve(level.templates.size());
    for (const sed::ThingTemplate& item : level.templates)
        documentNames.insert(lower(std::string(sed::text::trimView(item.name))));
    const auto isNone = [](const std::string_view name)
    {
        const auto trimmed = sed::text::trimView(name);
        return trimmed.empty() || sed::text::iequalsAscii(trimmed, "none");
    };

    // Depth-first over parents and template-typed values with an explicit
    // stack (a deep inheritance chain must not exhaust the call stack);
    // dependencies are emitted before the templates that name them.
    struct Frame
    {
        const sed::ThingTemplate* tpl{};
        std::string key{};
        std::size_t next{}; // 0: parent not yet visited; n > 0: values[n - 1] is next
    };
    std::vector<const sed::ThingTemplate*> ordered;   // dependencies first
    std::vector<Frame> stack;
    std::unordered_set<std::string> visiting;         // keys on the stack
    std::unordered_set<std::string> finished;
    Json alreadyPresent = Json::makeArray();
    Json unresolved = Json::makeArray();
    const auto enter = [&](const std::string_view rawName, const bool requested)
    {
        const std::string name{ sed::text::trimView(rawName) };
        const std::string key = lower(name);
        if (finished.contains(key)) return;
        if (visiting.contains(key))
            failCoded(kExitRefusal, "templateDependencyCycle",
                "Template '" + name + "' takes part in a dependency cycle in the template source");
        if (finished.size() + visiting.size() >= kMaxVisitedNames)
            failCoded(kExitRefusal, "templateImportLimit",
                "importTemplates would follow more than 65536 template names in one operation");
        if (documentNames.contains(key))
        {
            // The document's own definition wins, including for inherited
            // and referenced templates of an imported one.
            finished.insert(key);
            alreadyPresent.array.push_back(Json::makeString(name));
            return;
        }
        const sed::ThingTemplate* found = database.find(name);
        if (!found)
        {
            if (requested)
                failCoded(kExitRefusal, "templateNotFound",
                    "Template '" + name + "' is not defined in the template source");
            // A value may name a template the source never defines (stock
            // files contain a few). It is reported, not invented.
            finished.insert(key);
            unresolved.array.push_back(Json::makeString(name));
            return;
        }
        if (ordered.size() + stack.size() >= kMaxImportedTemplates)
            failCoded(kExitRefusal, "templateImportLimit",
                "importTemplates would add more than 4096 templates in one operation");
        if (!isNone(found->parent))
        {
            const std::string parent{ sed::text::trimView(found->parent) };
            if (!documentNames.contains(lower(parent)) && !database.find(parent))
                failCoded(kExitRefusal, "templateParentMissing",
                    "Template '" + found->name + "' inherits from '" + found->parent
                        + "', which neither the document nor the template source defines");
        }
        visiting.insert(key);
        stack.push_back(Frame{ found, key, 0 });
    };
    for (const Json& entry : names->array)
    {
        if (entry.type != Json::Type::String || entry.str.empty() || entry.str.size() > 127
            || std::any_of(entry.str.begin(), entry.str.end(), [](const unsigned char c)
                { return c < 33 || c > 126 || c == '"' || c == '#'; }))
            fail(kExitUsage, "importTemplates names must be ASCII tokens of at most 127 characters");
        enter(entry.str, true);
        while (!stack.empty())
        {
            // `enter` may grow the stack, so the top is re-read after each call.
            if (stack.back().next == 0)
            {
                stack.back().next = 1;
                const sed::ThingTemplate* tpl = stack.back().tpl;
                if (!isNone(tpl->parent))
                {
                    enter(tpl->parent, false);
                    continue;
                }
            }
            bool descended = false;
            while (stack.back().next - 1 < stack.back().tpl->values.size())
            {
                const sed::TplValue& value = stack.back().tpl->values[stack.back().next - 1];
                ++stack.back().next;
                if (value.adjType != sed::AdjType::tpl || isNone(value.stringValue)) continue;
                const std::size_t depth = stack.size();
                enter(value.stringValue, false);
                if (stack.size() != depth)
                {
                    descended = true;
                    break;
                }
            }
            if (descended) continue;
            const Frame done = std::move(stack.back());
            stack.pop_back();
            visiting.erase(done.key);
            finished.insert(done.key);
            ordered.push_back(done.tpl);
        }
    }
    if (level.templates.size() > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max()) - ordered.size())
        failCoded(kExitRefusal, "templateImportLimit", "The document's template table is full");

    Json added = Json::makeArray();
    for (const sed::ThingTemplate* item : ordered)
    {
        level.templates.push_back(*item);
        added.array.push_back(Json::makeString(item->name));
    }
    Json report = Json::makeObject();
    report.set("operation", Json::makeNumber(static_cast<double>(opIndex)));
    report.set("templateSourceSha256", Json::makeString(expected));
    report.set("added", std::move(added));
    report.set("alreadyPresent", std::move(alreadyPresent));
    report.set("unresolvedReferences", std::move(unresolved));
    reports.array.push_back(std::move(report));
}

void applyMakeDoorOp(sed::Level& level, const Json& op, const Json& request, int opIndex)
{
    const long long thing = requiredInt(op, "thing", "makeDoor operation");
    if (thing < 0 || static_cast<std::size_t>(thing) >= level.things.size())
        fail(kExitInput, "thing selector out of range for this input");
    const std::size_t thingIndex = static_cast<std::size_t>(thing);
    if (level.things[thingIndex].archLightingIndex >= 0
        || std::any_of(level.motsArchAuthoring.begin(), level.motsArchAuthoring.end(),
            [thing](const auto& entry) { return entry.thingIndex == static_cast<std::int32_t>(thing); }))
        failCoded(kExitRefusal, "entityArchBound",
            "Clear this Thing's ARCH binding explicitly before changing its pose, template, or parameters; stored sample arrays will be retained");
    const std::string script{ sed::level::kMakeDoorScript };
    const auto expected = expectedScriptHash(op).has_value() ? expectedScriptHash(op) : expectedScriptHash(request);
    const CogArchiveSet set = [&] {
        // Archives may live on the patch root or on the operation.
        if (op.find("resourceArchives")) { Json tmp = Json::makeObject(); tmp.set("resourceArchives", *op.find("resourceArchives")); return loadCogArchives(tmp); }
        return loadCogArchives(request);
    }();
    auto schema = resolveCommandCogSchema(script, set);
    checkScriptHash(schema ? &*schema : nullptr, expected);
    if (!schema)
        failCoded(kExitRefusal, "doorScriptUnavailable",
            "makeDoor requires the stock door script " + script + " in the patch resources");
    const auto symbols = sed::assets::loadCogSymbolsFromTextResult(schema->sourceText, false);
    if (!symbols.loaded())
        failCoded(kExitRefusal, "doorScriptUnavailable",
            "makeDoor could not load symbols from " + script + ": " + symbols.diagnostic);
    double height = 0.0;
    if (const Json* heightJson = op.find("height"))
    {
        (void)opIndex;
        if (heightJson->type != Json::Type::Number)
            fail(kExitUsage, "makeDoor 'height' must be a number");
        height = heightJson->number;
        if (!std::isfinite(height) || height <= 0.0 || height > 100000.0)
            fail(kExitUsage, "makeDoor 'height' must be finite and in (0, 100000]");
    }
    else
    {
        height = sed::level::makeDoorHeight(level, nullptr, thingIndex);
    }
    const auto result = sed::level::levelMakeDoor(level, thingIndex, height, script, symbols.symbols);
    switch (result.error)
    {
    case sed::level::MakeDoorError::None:
        return;
    case sed::level::MakeDoorError::InvalidThing:
        fail(kExitInput, "thing selector out of range for this input");
    case sed::level::MakeDoorError::AlreadyDoor:
        failCoded(kExitRefusal, "entityAlreadyDoor", "The Thing already declares numframes (already a door)");
    case sed::level::MakeDoorError::FlatBoundingBox:
        failCoded(kExitRefusal, "entityDoorNoHeight",
            "makeDoor could not resolve a positive door height; supply 'height' or a template bounding box");
    case sed::level::MakeDoorError::IdSpaceExhausted:
        failCoded(kExitRefusal, "entityOperationUnsupported", "Entity identity capacity is exhausted");
    }
}

// The gameplay assistants: doors, elevators, switches, objectives and cutscenes.
std::filesystem::path cogTemplateLibraryOrFail(const std::vector<std::string>& args, std::size_t libraryArg);

std::vector<sed::CogValue> stockAssistantSymbols(const Json& op, const Json& request, std::string_view script, const std::string& opName)
{
    const auto expected = expectedScriptHash(op).has_value() ? expectedScriptHash(op) : expectedScriptHash(request);
    const CogArchiveSet set = [&] {
        if (op.find("resourceArchives")) { Json tmp = Json::makeObject(); tmp.set("resourceArchives", *op.find("resourceArchives")); return loadCogArchives(tmp); }
        return loadCogArchives(request);
    }();
    auto schema = resolveCommandCogSchema(std::string(script), set);
    checkScriptHash(schema ? &*schema : nullptr, expected);
    if (!schema)
        failCoded(kExitRefusal, "assistantScriptUnavailable",
            opName + " requires the stock script " + std::string(script) + " in the patch resources");
    const auto symbols = sed::assets::loadCogSymbolsFromTextResult(schema->sourceText, false);
    if (!symbols.loaded())
        failCoded(kExitRefusal, "assistantScriptUnavailable",
            opName + " could not load symbols from " + std::string(script) + ": " + symbols.diagnostic);
    return symbols.symbols;
}

void applyPanelSwitchOp(sed::Level& level, const Json& op, const Json& request)
{
    sed::level::PanelSwitchRequest panel;
    panel.owner = static_cast<std::int32_t>(requiredInt(op, "owner", "panelSwitch"));
    panel.mesh = static_cast<std::size_t>(requiredInt(op, "mesh", "panelSwitch"));
    panel.face = static_cast<std::size_t>(requiredInt(op, "face", "panelSwitch"));
    panel.cog = static_cast<std::int32_t>(requiredInt(op, "cog", "panelSwitch"));
    panel.symbol = requiredString(op, "symbol", "panelSwitch");
    const auto number = [&](const char* field, double defaultValue) {
        const auto* value = op.find(field);
        if ( !value ) return defaultValue;
        if ( value->type != Json::Type::Number || !std::isfinite(value->number) )
            fail(kExitUsage, std::string("panelSwitch requires a finite number for ") + field);
        return value->number;
    };
    panel.radius = number("radius", panel.radius);
    panel.u = number("u", 0);
    panel.v = number("v", 0);
    const auto name = sed::level::panelOwnerModel(level, nullptr, panel.owner);
    if ( name.empty() ) failCoded(kExitRefusal, "panelOwner", "The selected Thing has no 3DO model.");
    const auto locator = exportResourceLocator(request, level.kind);
    const auto bytes = locator.tryReadBinary(name, 16 * 1024 * 1024);
    if ( !bytes ) failCoded(kExitRefusal, "panelModel", "The owner's 3DO is missing or exceeds 16 MiB.");
    sed::assets::Model3do model;
    try { model = sed::assets::loadCheckedModel3doCollision(*bytes); }
    catch (const std::exception& e) { failCoded(kExitRefusal, "panelModel", e.what()); }
    const auto placement = sed::level::placePanelSwitch(level, nullptr, model, panel, cogResolver(loadCogArchives(request)));
    if ( !placement.ok() ) failCoded(kExitRefusal, placement.failure->code, placement.failure->message);
}

void applyAssistantOp(sed::Level& level, const Json& op, const Json& request, const std::string& opName)
{
    const auto number = [&](const char* key, const double fallback) {
        const Json* j = op.find(key);
        if (!j) return fallback;
        if (j->type != Json::Type::Number) fail(kExitUsage, opName + " '" + key + "' must be a number");
        return j->number;
    };
    const auto integer = [&](const Json& j, const char* what) {
        if (j.type != Json::Type::Number || std::floor(j.number) != j.number || std::abs(j.number) > 2147483647.0)
            fail(kExitUsage, opName + " " + what + " must be an integer");
        return static_cast<std::int32_t>(j.number);
    };
    const auto vector3 = [&](const char* key, const std::array<double, 3> fallback) {
        const Json* j = op.find(key);
        if (!j) return fallback;
        if (j->type != Json::Type::Array || j->array.size() != 3) fail(kExitUsage, opName + " '" + key + "' must be [x, y, z]");
        std::array<double, 3> v{};
        for (std::size_t i = 0; i < 3; ++i)
        {
            if (j->array[i].type != Json::Type::Number) fail(kExitUsage, opName + " '" + key + "' must be [x, y, z]");
            v[i] = j->array[i].number;
        }
        return v;
    };
    const auto surfaceOf = [&](const Json& j, const char* what) {
        if (j.type != Json::Type::Array || j.array.size() != 2) fail(kExitUsage, opName + " " + what + " must be [sector, surface]");
        return sed::SurfaceRef{ integer(j.array[0], what), integer(j.array[1], what) };
    };
    const auto surfaceList = [&](const char* key) {
        std::vector<sed::SurfaceRef> out;
        if (const Json* j = op.find(key))
        {
            if (j->type != Json::Type::Array) fail(kExitUsage, opName + " '" + key + "' must be a list of [sector, surface]");
            for (const Json& item : j->array) out.push_back(surfaceOf(item, key));
        }
        return out;
    };
    const auto intList = [&](const char* key) {
        std::vector<std::int32_t> out;
        const Json* j = op.find(key);
        if (!j || j->type != Json::Type::Array) fail(kExitUsage, opName + " requires '" + key + "' (a list of Thing indices)");
        for (const Json& item : j->array) out.push_back(integer(item, key));
        return out;
    };
    const auto boolean = [&](const char* key, const bool fallback) {
        const Json* j = op.find(key);
        if (!j) return fallback;
        if (j->type != Json::Type::Bool) fail(kExitUsage, opName + " '" + key + "' must be true or false");
        return j->boolean;
    };
    sed::level::AssistantResult result;
    if (opName == "doorAssistant")
    {
        sed::level::DoorAssistantRequest r;
        r.pieces = intList("pieces");
        r.openOffset = vector3("openOffset", r.openOffset);
        r.opposingLeaves = boolean("opposingLeaves", false);
        r.speed = number("speed", r.speed);
        r.wait = number("wait", r.wait);
        r.light = number("light", r.light);
        const auto symbols = stockAssistantSymbols(op, request, sed::level::kDoorAssistantScript, opName);
        result = sed::level::levelDoorAssistant(level, nullptr, r, symbols);
    }
    else if (opName == "elevatorAssistant")
    {
        sed::level::ElevatorAssistantRequest r;
        r.elevator = static_cast<std::int32_t>(requiredInt(op, "elevator", "elevatorAssistant operation"));
        r.travel = vector3("travel", r.travel);
        if (const Json* button = op.find("button")) r.button = surfaceOf(*button, "button");
        r.callAdjoins = surfaceList("callAdjoins");
        r.speed = number("speed", r.speed);
        r.wait = number("wait", r.wait);
        r.startWait = number("startWait", r.startWait);
        const auto symbols = stockAssistantSymbols(op, request, sed::level::kElevatorAssistantScript, opName);
        result = sed::level::levelElevatorAssistant(level, nullptr, r, symbols);
    }
    else if (opName == "switchAssistant")
    {
        sed::level::SwitchAssistantRequest r;
        r.pieces = intList("pieces");
        r.openOffset = vector3("openOffset", r.openOffset);
        r.switches = surfaceList("switches");
        r.speed = number("speed", r.speed);
        r.wait = number("wait", r.wait);
        r.light = number("light", r.light);
        const auto symbols = stockAssistantSymbols(op, request, sed::level::kSwitchAssistantScript, opName);
        result = sed::level::levelSwitchAssistant(level, nullptr, r, symbols);
    }
    else if (opName == "objectivesAssistant")
    {
        sed::level::ObjectivesAssistantRequest r;
        if (const Json* base = op.find("goalBase")) r.goalBase = integer(*base, "goalBase");
        const Json* goals = op.find("goals");
        if (!goals || goals->type != Json::Type::Array) fail(kExitUsage, "objectivesAssistant requires 'goals' [{trigger, target}]");
        for (const Json& goal : goals->array)
        {
            if (!goal.isObject()) fail(kExitUsage, "objectivesAssistant goals must be objects {trigger, target}");
            const auto trigger = sed::level::parseGoalTrigger(requiredString(goal, "trigger", "objectivesAssistant goal"));
            if (!trigger) fail(kExitUsage, "objectivesAssistant goal trigger must be reach, use or kill");
            r.goals.push_back({ *trigger, static_cast<std::int32_t>(requiredInt(goal, "target", "objectivesAssistant goal")) });
        }
        if (const Json* exit = op.find("exit")) r.exit = surfaceOf(*exit, "exit");
        r.endWhenDone = boolean("endWhenDone", true);
        result = sed::level::levelObjectivesAssistant(level, r);
    }
    else if (opName == "pursuitAssistant")
    {
        sed::level::PursuitAssistantRequest r;
        r.enemy = static_cast<std::int32_t>(requiredInt(op, "enemy", "pursuitAssistant operation"));
        if (op.find("route")) r.route = intList("route");
        if (const Json* sector = op.find("wakeSector")) r.wakeSector = integer(*sector, "wakeSector");
        r.wakeDistance = number("wakeDistance", r.wakeDistance);
        r.moveSpeed = number("moveSpeed", r.moveSpeed);
        r.ramDamage = number("ramDamage", r.ramDamage);
        r.fireInterval = number("fireInterval", r.fireInterval);
        r.survivalChance = number("survivalChance", r.survivalChance);
        const fs::path library = cogTemplateLibraryOrFail({}, 0);
        std::ifstream in(library / std::string(sed::level::kPursuitAssistantScript), std::ios::binary);
        std::ostringstream text;
        text << in.rdbuf();
        result = sed::level::levelPursuitAssistant(level, r, sed::assets::loadCogSymbolsFromTextResult(text.str(), false).symbols);
    }
    else
    {
        sed::level::CutsceneAssistantRequest r;
        r.camera = static_cast<std::int32_t>(requiredInt(op, "camera", "cutsceneAssistant operation"));
        if (const Json* trigger = op.find("trigger")) r.trigger = integer(*trigger, "trigger");
        r.speed = number("speed", r.speed);
        r.hold = number("hold", r.hold);
        r.once = boolean("once", true);
        result = sed::level::levelCutsceneAssistant(level, nullptr, r);
    }
    if (!result.ok()) failCoded(kExitRefusal, result.failure->code, result.failure->code + ": " + result.failure->message);
}

void applyRebindOp(sed::Level& level, const Json& op, const Json& request, int opIndex)
{
    (void)opIndex;
    const long long cog = requiredInt(op, "cog", "rebindCogReference operation");
    const long long parameter = requiredInt(op, "parameter", "rebindCogReference operation");
    std::string symbol;
    if (auto s = optionalString(op, "symbol")) symbol = *s;
    else if (auto s = optionalString(op, "symbolName")) symbol = *s;
    else fail(kExitUsage, "rebindCogReference requires 'symbol'");
    std::string kindText;
    if (auto s = optionalString(op, "kind")) kindText = *s;
    else if (auto s = optionalString(op, "type")) kindText = *s;
    else fail(kExitUsage, "rebindCogReference requires 'kind'");
    const long long target = cogTargetIndex(level, op, kindText, "rebindCogReference operation");
    if (cog < 0 || static_cast<std::size_t>(cog) >= level.cogs.size())
        failCoded(kExitRefusal, "cogParameterOutOfRange", "cogParameterOutOfRange: COG index is outside the placed COG list");
    const CogArchiveSet set = [&] {
        if (op.find("resourceArchives")) { Json tmp = Json::makeObject(); tmp.set("resourceArchives", *op.find("resourceArchives")); return loadCogArchives(tmp); }
        return loadCogArchives(request);
    }();
    const std::string& scriptName = level.cogs[static_cast<std::size_t>(cog)].name;
    auto schema = resolveCommandCogSchema(scriptName, set);
    const auto expected = expectedScriptHash(op).has_value() ? expectedScriptHash(op) : expectedScriptHash(request);
    checkScriptHash(schema ? &*schema : nullptr, expected);
    auto prepared = sed::level::prepareRebindCogReference(level,
        static_cast<std::int32_t>(cog), static_cast<std::int32_t>(parameter),
        symbol, parseSymbolKind(kindText), static_cast<std::int32_t>(target),
        schema ? &*schema : nullptr, expected);
    if (!prepared.ok()) failCogRefusal(*prepared.failure);
    if (!prepared.apply(level)) fail(kExitConflict, "rebindCogReference prepared step is stale for this document");
}

// setCogValue: change one typed value (flex, float, int, sound, ...) of a
// placed COG, e.g. a door's sleep time, without rebuilding the level.
void applySetCogValueOp(sed::Level& level, const Json& op, const Json& request)
{
    for (const auto& [key, value] : op.object)
    {
        (void)value;
        if (key != "op" && key != "cog" && key != "symbol" && key != "value" && key != "default"
            && key != "scriptSha256" && key != "expectedScriptSha256" && key != "resourceArchives")
            fail(kExitUsage, "Unknown field '" + key + "' in setCogValue");
    }
    const long long cog = requiredInt(op, "cog", "setCogValue operation");
    const std::string symbol = requiredString(op, "symbol", "setCogValue operation");
    std::optional<std::string> valueText;
    bool useDefault = false;
    if (const Json* value = op.find("value"))
    {
        if (value->type == Json::Type::String) valueText = value->str;
        else if (value->type == Json::Type::Number && std::isfinite(value->number))
            valueText = cogNumberText(value->number);
        else fail(kExitUsage, "setCogValue 'value' must be a string or a finite number");
    }
    if (const Json* flag = op.find("default"))
    {
        if (flag->type != Json::Type::Bool || !flag->boolean)
            fail(kExitUsage, "setCogValue 'default' must be true when given");
        useDefault = true;
    }
    if (valueText.has_value() == useDefault)
        fail(kExitUsage, "setCogValue requires exactly one of 'value' or 'default': true");
    if (cog < 0 || static_cast<std::size_t>(cog) >= level.cogs.size())
        failCoded(kExitRefusal, "cogParameterOutOfRange", "cogParameterOutOfRange: COG index is outside the placed COG list");
    const CogArchiveSet set = [&] {
        if (op.find("resourceArchives")) { Json tmp = Json::makeObject(); tmp.set("resourceArchives", *op.find("resourceArchives")); return loadCogArchives(tmp); }
        return loadCogArchives(request);
    }();
    const std::string& scriptName = level.cogs[static_cast<std::size_t>(cog)].name;
    auto schema = resolveCommandCogSchema(scriptName, set);
    const auto expected = expectedScriptHash(op).has_value() ? expectedScriptHash(op) : expectedScriptHash(request);
    checkScriptHash(schema ? &*schema : nullptr, expected);
    const auto prepared = sed::level::prepareSetCogValue(level, static_cast<std::int32_t>(cog), symbol,
        valueText, useDefault, schema ? &*schema : nullptr, expected);
    if (!prepared.ok()) failCogRefusal(*prepared.failure);
    if (!prepared.apply(level)) fail(kExitConflict, "setCogValue prepared step is stale for this document");
}

double numberField(const Json& obj, const char* key, int opIndex)
{
    const Json* v = obj.find(key);
    if (!v || v->type != Json::Type::Number)
        fail(kExitUsage, "operation " + std::to_string(opIndex) + " requires numeric '" + key + "'");
    return v->number;
}

float checkedFloat(const double value, const char* field)
{
    if (!std::isfinite(value) || std::abs(value) > std::numeric_limits<float>::max())
        fail(kExitUsage, std::string(field) + " must fit a finite stored float");
    return static_cast<float>(value);
}

std::int32_t checkedInt32(const double value, const char* field)
{
    if (!std::isfinite(value) || value != std::floor(value)
        || value < std::numeric_limits<std::int32_t>::min()
        || value > std::numeric_limits<std::int32_t>::max())
        fail(kExitUsage, std::string(field) + " must be a signed 32-bit integer");
    return static_cast<std::int32_t>(value);
}

std::int32_t int32Field(const Json& obj, const char* key, int opIndex)
{
    return checkedInt32(numberField(obj, key, opIndex), key);
}

std::uint32_t checkedUint32(const double value, const char* field)
{
    if (!std::isfinite(value) || value != std::floor(value) || value < 0
        || value > std::numeric_limits<std::uint32_t>::max())
        fail(kExitUsage, std::string(field) + " must be an unsigned 32-bit integer");
    return static_cast<std::uint32_t>(value);
}

long long intField(const Json& obj, const char* key, int opIndex)
{
    const double v = numberField(obj, key, opIndex);
    // LLONG_MAX rounds up when represented as double. Use an exclusive
    // power-of-two upper bound so conversion never enters undefined range.
    if (!std::isfinite(v) || v != std::floor(v) || v < -0x1p63 || v >= 0x1p63)
        fail(kExitUsage, "operation requires a representable integer '" + std::string(key) + "'");
    return static_cast<long long>(v);
}

sed::TVector pointField(const Json& obj, const char* key);

std::string stringField(const Json& obj, const char* key, int opIndex)
{
    const Json* v = obj.find(key);
    if (!v || v->type != Json::Type::String)
        fail(kExitUsage, "operation " + std::to_string(opIndex) + " requires string '" + key + "'");
    return v->str;
}

sed::level::WorkbenchUvPoint uvPointField(const Json& obj, const char* key, int opIndex)
{
    const Json* v = obj.find(key);
    if (!v || v->type != Json::Type::Array || v->array.size() != 2
        || v->array[0].type != Json::Type::Number || v->array[1].type != Json::Type::Number)
        fail(kExitUsage, "operation " + std::to_string(opIndex) + " requires '" + key + "' as [u, v]");
    return sed::level::WorkbenchUvPoint{ v->array[0].number, v->array[1].number };
}

std::vector<sed::SurfaceRef> surfacesField(const Json& obj, const char* key, int opIndex)
{
    const Json* v = obj.find(key);
    if (!v || v->type != Json::Type::Array || v->array.empty())
        fail(kExitUsage, "operation " + std::to_string(opIndex) + " requires a non-empty '" + key + "' array");
    std::vector<sed::SurfaceRef> out{};
    for (const Json& row : v->array)
    {
        if (row.type != Json::Type::Array || row.array.size() != 2
            || row.array[0].type != Json::Type::Number || row.array[1].type != Json::Type::Number)
            fail(kExitUsage, "surfaces entries must be [sector, surface]");
        out.push_back(sed::SurfaceRef{ checkedInt32(row.array[0].number, "sector"),
                                       checkedInt32(row.array[1].number, "surface") });
    }
    return out;
}

sed::level::PlacementLayout layoutField(const Json& obj, int opIndex)
{
    sed::level::PlacementLayout layout{};
    if (const Json* v = obj.find("kind"))
    {
        if (v->type != Json::Type::String) fail(kExitUsage, "layout kind must be a string");
        if (v->str == "linear") layout.kind = sed::level::PlacementLayoutKind::linear;
        else if (v->str == "grid") layout.kind = sed::level::PlacementLayoutKind::grid;
        else if (v->str == "radial") layout.kind = sed::level::PlacementLayoutKind::radial;
        else fail(kExitUsage, "layout kind must be linear, grid or radial");
    }
    auto point = [&](const char* key, sed::TVector& target) {
        if (obj.find(key)) target = pointField(obj, key);
    };
    auto num = [&](const char* key, double& target) {
        if (const Json* v = obj.find(key))
        {
            if (v->type != Json::Type::Number) fail(kExitUsage, std::string("layout '") + key + "' must be a number");
            target = v->number;
        }
    };
    auto count = [&](const char* key, std::int32_t& target) {
        if (obj.find(key)) target = int32Field(obj, key, opIndex);
    };
    point("origin", layout.origin); point("step", layout.step);
    point("stepU", layout.stepU); point("stepV", layout.stepV); point("axis", layout.axis);
    count("count", layout.count); count("countU", layout.countU); count("countV", layout.countV);
    num("radius", layout.radius); num("startDegrees", layout.startDegrees); num("sweepDegrees", layout.sweepDegrees);
    return layout;
}

std::optional<sed::level::FlagMaskPredicate> maskField(const Json& obj, const char* key)
{
    const Json* v = obj.find(key);
    if (!v) return std::nullopt;
    if (!v->isObject()) fail(kExitUsage, std::string("'") + key + "' must be an object {any,all,none}");
    sed::level::FlagMaskPredicate mask{};
    auto part = [&](const char* name, std::optional<std::uint32_t>& target) {
        if (const Json* p = v->find(name))
        {
            if (p->type != Json::Type::Number) fail(kExitUsage, std::string("mask '") + name + "' must be a number");
            target = checkedUint32(p->number, name);
        }
    };
    part("any", mask.any); part("all", mask.all); part("none", mask.none);
    return mask;
}

// A caller-supplied advisory, not a game profile or a geometry constraint.
// Keep this outside the core builders: it describes recipe parameters only.
std::optional<double> stairWalkabilityLimit(const Json& op, const int opIndex)
{
    const Json* policy = op.find("walkability");
    if ( !policy )
    {
        return std::nullopt;
    }
    if ( !policy->isObject() )
    {
        fail(kExitUsage, "stair walkability must be an object with maxStepRise");
    }
    for ( const auto& [key, value] : policy->object )
    {
        (void)value;
        if ( key != "maxStepRise" )
        {
            fail(kExitUsage, "Unknown field in stair walkability; only maxStepRise is supported");
        }
    }
    const double maximum = numberField(*policy, "maxStepRise", opIndex);
    if ( !std::isfinite(maximum) || maximum <= 0.0 || maximum > 100.0 )
    {
        fail(kExitUsage, "stair walkability maxStepRise must be finite and in (0,100]");
    }
    return maximum;
}

Json stairWalkabilityReport(const std::string& operation, const std::size_t operationIndex,
    const double requestedRise, const std::int32_t internalRisers, const double maximum)
{
    const double comparedRise = internalRisers > 0 ? requestedRise : 0.0;
    const bool exceeds = comparedRise > maximum;
    Json report = Json::makeObject();
    report.set("operationIndex", Json::makeNumber(static_cast<double>(operationIndex)));
    report.set("operation", Json::makeString(operation));
    report.set("scope", Json::makeString("recipe-internal-risers-at-creation"));
    report.set("measurementBasis", Json::makeString("recipe-parameters"));
    report.set("requestedRise", Json::makeNumber(requestedRise));
    report.set("comparedRise", Json::makeNumber(comparedRise));
    report.set("internalRiserCount", Json::makeNumber(internalRisers));
    report.set("maxStepRise", Json::makeNumber(maximum));
    report.set("exceedsConfiguredLimit", Json::makeBool(exceeds));
    report.set("gameplayVerified", Json::makeBool(false));
    Json warnings = Json::makeArray();
    if ( exceeds )
    {
        Json warning = Json::makeObject();
        warning.set("code", Json::makeString("stairRiseExceedsConfiguredLimit"));
        warning.set("severity", Json::makeString("warning"));
        warning.set("message", Json::makeString(
            "Requested internal stair rise exceeds caller-supplied maxStepRise. "
            "Geometry was not clamped; test movement in the target game."));
        warnings.array.push_back(std::move(warning));
    }
    report.set("warnings", std::move(warnings));
    return report;
}

// Applies the supported edit operations to an isolated copy. Numeric
// selectors are indices into the document they were read from; callers
// bind them with inputSha256/sourceRevision (checked before this runs).
sed::Level applyOperations(const OpenedDocument& doc, const Json& request, Json& bakeReports,
    Json& templateReports, Json& seamReports, Json& connectReports, Json& stairReports, Json& deleteReports,
    Json& carveReports, Json& mirrorReports, Json& editReports, ReceiverPatchState& receivers)
{
    const Json* ops = request.find("operations");
    if (!ops || ops->type != Json::Type::Array || ops->array.empty())
        fail(kExitUsage, "request requires a non-empty 'operations' array");
    if (ops->array.size() > 1000) fail(kExitUsage, "too many operations (max 1000)");
    sed::Level level = doc.level;
    std::size_t patchOutputs = 0;
    std::size_t remainingLightDiagnostics = 256;
    bool appendIdentityChecked = false;
    ArchOperationBudget archBudget;
    std::optional<sed::assets::ResourceLocator> patchResources;
    std::shared_ptr<const LoadedTemplateSource> archTemplates;
    const ArchModelResolver archResolver = [&](const std::string_view modelName) -> std::optional<ArchModelResource>
    {
        if ( !request.find("resourceArchives") )
        {
            return std::nullopt;
        }
        if ( !patchResources )
        {
            patchResources = exportResourceLocator(request, level.kind);
        }
        bool exceededBudget{};
        // Reuse the shared candidate order (including explicit 3do/ names),
        // with the size limit enforced before copying an archive payload.
        const auto bytes = patchResources->tryReadBinary(modelName,
            sed::assets::ModelLightingLimits{}.sourceBytes, exceededBudget);
        if ( exceededBudget )
        {
            failCoded(kExitRefusal, "archModelBudgetExceeded", "ARCH model exceeds the 16 MiB source limit");
        }
        if ( !bytes ) return std::nullopt;
        std::string text(reinterpret_cast<const char*>(bytes->data()), bytes->size());
        const auto digest = sha256Hex(text);
        return ArchModelResource{ std::move(text), digest };
    };
    std::optional<sed::level::CogSchemaResolver> placementSchemas;
    bool placementSchemasLoaded = false;
    const auto placementResolver = [&]() -> const std::optional<sed::level::CogSchemaResolver>& {
        if (!placementSchemasLoaded)
        {
            if (request.find("resourceArchives")) placementSchemas = cogResolver(loadCogArchives(request));
            placementSchemasLoaded = true;
        }
        return placementSchemas;
    };
    for (std::size_t i = 0; i < ops->array.size(); ++i)
    {
        const Json& op = ops->array[i];
        if (!op.isObject()) fail(kExitUsage, "operation " + std::to_string(i) + " must be an object");
        const Json* name = op.find("op");
        if (!name || name->type != Json::Type::String)
            fail(kExitUsage, "operation " + std::to_string(i) + " requires string 'op'");
        if ( name->str == "makeMotsGeometryCopy" )
        {
            if ( ops->array.size() != 1 )
            {
                failCoded(kExitRefusal, "motsGeometryCopyStandalone", "MotS geometry copy must be the only patch operation.");
            }
            if ( !doc.hasJkSourceFormat )
            {
                failCoded(kExitRefusal, "motsGeometryCopySource", "MotS geometry copy requires a JK .jkl, .jed, .ned or .sed document.");
            }
        }
        const int idx = static_cast<int>(i);
        constexpr std::string_view geometryRecipes[] = { "buildSweptCorridor", "buildDome",
            "buildSectorArray", "buildSpiralStairs", "buildStairs", "buildSwitchbackStairs", "buildRamp",
            "buildHeightmapTerrain", "insertPrefab" };
        std::optional<sed::Level> geometryBefore;
        if ( std::find(std::begin(geometryRecipes), std::end(geometryRecipes),
                name->str) != std::end(geometryRecipes) )
        {
            validateGeometryAppendSource(level);
            if ( !level.cogs.empty() )
            {
                geometryBefore = level;
            }
        }
        constexpr std::string_view allocatingOperations[] = { "addBox", "addPrism", "extrudeSurface", "addThing", "panelSwitch",
            "addLight", "placeThingArray", "placeLightArray", "buildSweptCorridor", "buildDome",
            "buildSectorArray", "buildSpiralStairs", "buildStairs", "buildSwitchbackStairs", "buildRamp",
            "buildHeightmapTerrain", "insertPrefab", "addCog", "makeDoor", "doorAssistant", "elevatorAssistant", "switchAssistant", "objectivesAssistant",
            "cutsceneAssistant", "pursuitAssistant", "cleaveSector", "mirrorFloor", "placeSectorLights",
            "duplicateSector", "placeLinkedPrefab", "compileCsgBrushes", "importConvexMeshSector",
            "buildOptimizedTerrain", "buildFlowingWater", "cleaveSectorByThreeVertices",
            "extrudeSurfaceDirectional", "scatterThings", "buildArchitecturalRelief", "carveWallFixture", "addOutdoorSector", "buildRoad", "swoopAssistant",
            "raceAssistant" };
        if (!appendIdentityChecked && std::find(std::begin(allocatingOperations),
                std::end(allocatingOperations), name->str) != std::end(allocatingOperations))
        {
            validateAppendIdentitySource(level);
            appendIdentityChecked = true;
        }
        if ( name->str == "bindThingArchitecture" || name->str == "rebindThingArchitecture"
            || name->str == "bakeThingArchitecture" )
        {
            if ( const auto* source = request.find("templateSource"); source && !archTemplates )
            {
                archTemplates = loadTemplateSource(*source);
            }
            (void)tryApplyArchOperation(level, op, archResolver,
                archTemplates ? &archTemplates->database : nullptr, &archBudget);
            continue;
        }
        if ( tryApplyEditOperation(level, op) )
        {
            continue;
        }
        if ( name->str == "conformSeams" )
        {
            Json report = applyConformSeams(level, op);
            report.set("operation", Json::makeNumber(static_cast<double>(i)));
            seamReports.array.push_back(std::move(report));
            continue;
        }
        if ( name->str == "connectSurfaces" )
        {
            Json report = applyConnectSurfaces(level, op);
            report.set("operation", Json::makeNumber(static_cast<double>(i)));
            connectReports.array.push_back(std::move(report));
            continue;
        }
        if ( name->str == "carveSurfaceRect" )
        {
            Json report = applyCarveSurfaceRect(level, op);
            report.set("operation", Json::makeNumber(static_cast<double>(i)));
            carveReports.array.push_back(std::move(report));
            continue;
        }
        if ( name->str == "buildRoad" )
        {
            Json report = applyBuildRoad(level, op, op.find("things") ? placementResolver() : std::nullopt);
            report.set("op", Json::makeString(name->str));
            report.set("operation", Json::makeNumber(static_cast<double>(i)));
            editReports.array.push_back(std::move(report));
            continue;
        }
        if ( isRaceOperation(name->str) )
        {
            Json report = applyRaceOperation(level, op, cogTemplateLibraryOrFail({}, 0));
            report.set("op", Json::makeString(name->str));
            report.set("operation", Json::makeNumber(static_cast<double>(i)));
            editReports.array.push_back(std::move(report));
            continue;
        }
        {
            Json report;
            if ( tryApplyParityOperation(level, op, report, receivers, editReports.array.size()) )
            {
                report.set("operation", Json::makeNumber(static_cast<double>(i)));
                editReports.array.push_back(std::move(report));
                continue;
            }
        }
        if ( name->str == "mirrorFloor" )
        {
            Json report = applyMirrorFloor(level, op);
            report.set("operation", Json::makeNumber(static_cast<double>(i)));
            mirrorReports.array.push_back(std::move(report));
            continue;
        }
        if ( name->str == "deleteSectors" )
        {
            Json report = applyDeleteSectors(level, op);
            report.set("operation", Json::makeNumber(static_cast<double>(i)));
            deleteReports.array.push_back(std::move(report));
            continue;
        }
        const sed::assets::ResourceLocator* scripts = nullptr;
        if ((level.kind == sed::ProjectType::DroidWorks || level.kind == sed::ProjectType::IJIM)
            && (name->str == "addBox" || name->str == "addPrism" || name->str == "extrudeSurface")
            && !level.cogs.empty() && request.find("resourceArchives"))
        {
            if (!patchResources)
                patchResources = exportResourceLocator(request, level.kind);
            requireMatchingExportCogSources(*patchResources);
            scripts = &*patchResources;
        }
        Json basicReport;
        if (tryApplyBasicOperation(level, op, basicReport, scripts))
        {
            if (basicReport.isObject())
            {
                basicReport.set("operation", Json::makeNumber(static_cast<double>(i)));
                editReports.array.push_back(std::move(basicReport));
            }
            continue;
        }
        const bool appendsEntity = name->str == "addThing" || name->str == "addLight";
        if (appendsEntity && patchOutputs >= 1024)
            failCoded(kExitRefusal, "placementPatchLimit", "Entity creation exceeds the 1024-per-patch budget");
        if (tryApplyEntityOperation(level, op,
                name->str == "addThing" ? placementResolver() : std::nullopt))
        {
            if (appendsEntity) ++patchOutputs;
            continue;
        }
        if (name->str == "setGravity")
        {
            level.header.gravity = numberField(op, "value", idx);
        }
        else if (name->str == "setLevelHeader")
        {
            // The JKL HEADER values that the engines read for sky placement
            // and for texture, model and shading detail by distance. Every
            // field is optional; omitted fields keep their stored values.
            bool any = false;
            const auto scalar = [&](const char* key, double& target, const double minimum, const double maximum)
            {
                if (!op.find(key)) return;
                const double value = numberField(op, key, idx);
                if (!std::isfinite(value) || value < minimum || value > maximum)
                    fail(kExitUsage, std::string("setLevelHeader '") + key + "' is outside its supported range");
                target = value;
                any = true;
            };
            const auto pair = [&](const char* key, sed::TPoint2& target)
            {
                const Json* value = op.find(key);
                if (!value) return;
                if (value->type != Json::Type::Array || value->array.size() != 2
                    || value->array[0].type != Json::Type::Number || value->array[1].type != Json::Type::Number
                    || !std::isfinite(value->array[0].number) || !std::isfinite(value->array[1].number)
                    || std::abs(value->array[0].number) > 1000000.0 || std::abs(value->array[1].number) > 1000000.0)
                    fail(kExitUsage, std::string("setLevelHeader '") + key + "' must be two finite numbers");
                target.x = value->array[0].number;
                target.y = value->array[1].number;
                any = true;
            };
            const auto ladder = [&](const char* key, std::array<double, 4>& target)
            {
                const Json* value = op.find(key);
                if (!value) return;
                if (value->type != Json::Type::Array || value->array.size() != 4)
                    fail(kExitUsage, std::string("setLevelHeader '") + key + "' must be four numbers");
                std::array<double, 4> parsed{};
                for (std::size_t n = 0; n < 4; ++n)
                {
                    const Json& entry = value->array[n];
                    if (entry.type != Json::Type::Number || !std::isfinite(entry.number)
                        || entry.number < 0.0 || entry.number > 1000000.0
                        || (n > 0 && entry.number < parsed[n - 1]))
                        fail(kExitUsage, std::string("setLevelHeader '") + key
                            + "' must be four finite non-decreasing distances in 0..1000000");
                    parsed[n] = entry.number;
                }
                target = parsed;
                any = true;
            };
            for (const auto& [key, value] : op.object)
            {
                (void)value;
                constexpr std::string_view allowed[] = { "op", "gravity", "ceilingSkyHeight", "ceilingSkyOffset",
                    "horizonDistance", "horizonPixelsPerRev", "horizonSkyOffset", "mipmapDistances",
                    "lodDistances", "perspectiveDistance", "gouraudDistance" };
                if (std::find(std::begin(allowed), std::end(allowed), key) == std::end(allowed))
                    fail(kExitUsage, "Unknown field '" + key + "' in setLevelHeader");
            }
            scalar("gravity", level.header.gravity, -1000.0, 1000.0);
            scalar("ceilingSkyHeight", level.header.ceilingSky.height, -1000000.0, 1000000.0);
            pair("ceilingSkyOffset", level.header.ceilingSky.offset);
            scalar("horizonDistance", level.header.horizonSky.distance, 0.0, 1000000.0);
            scalar("horizonPixelsPerRev", level.header.horizonSky.pixelsPerRev, 0.0, 1000000.0);
            pair("horizonSkyOffset", level.header.horizonSky.offset);
            ladder("mipmapDistances", level.header.mipmapDistances);
            ladder("lodDistances", level.header.lodDistances);
            scalar("perspectiveDistance", level.header.perspectiveDistance, 0.0, 1000000.0);
            scalar("gouraudDistance", level.header.gouraudDistance, 0.0, 1000000.0);
            if (!any) fail(kExitUsage, "setLevelHeader requires at least one header field");
        }
        else if (name->str == "setExtraBuffers")
        {
            // Level Settings > Extra Buffers: spare capacity the JKL declares beyond what the
            // level itself needs. The game allocates each world table once at load, so resources
            // that only arrive at runtime, such as a joining player's model and saber, need spare
            // slots. Omitted fields keep their stored values.
            struct Field
            {
                const char* key;
                std::uint32_t sed::LevelExportBufferExtras::* member;
            };
            constexpr Field fields[] = {
                { "sounds", &sed::LevelExportBufferExtras::sounds },
                { "materials", &sed::LevelExportBufferExtras::materials },
                { "aiClasses", &sed::LevelExportBufferExtras::aiClasses },
                { "models", &sed::LevelExportBufferExtras::models },
                { "sprites", &sed::LevelExportBufferExtras::sprites },
                { "keyframes", &sed::LevelExportBufferExtras::keyframes },
                { "puppets", &sed::LevelExportBufferExtras::puppets },
                { "soundClasses", &sed::LevelExportBufferExtras::soundClasses },
                { "cogScripts", &sed::LevelExportBufferExtras::cogScripts },
                { "cogs", &sed::LevelExportBufferExtras::cogs },
                { "templates", &sed::LevelExportBufferExtras::templates },
                { "things", &sed::LevelExportBufferExtras::things },
            };
            bool any = false;
            for (const auto& [key, value] : op.object)
            {
                (void)value;
                if (key == "op") continue;
                const auto field = std::find_if(std::begin(fields), std::end(fields),
                    [&](const Field& candidate) { return key == candidate.key; });
                if (field == std::end(fields))
                    fail(kExitUsage, "Unknown field '" + key + "' in setExtraBuffers");
                const long long extra = intField(op, field->key, idx);
                if (extra < 0 || extra > 1000000)
                    fail(kExitUsage, std::string("setExtraBuffers '") + field->key + "' must be an integer in 0..1000000");
                level.exportBufferExtras.*(field->member) = static_cast<std::uint32_t>(extra);
                any = true;
            }
            if (!any) fail(kExitUsage, "setExtraBuffers requires at least one buffer field");
        }
        else if (name->str == "setThingFrames" || name->str == "buildThingPath")
        {
            // E-09: buildThingPath is the Pathfinder spelling of the same
            // validated frame replacement; both share prepareSetThingFrames.
            const bool isPathRecipe = name->str == "buildThingPath";
            const long long thing = intField(op, "thing", idx);
            const Json* rows = op.find(isPathRecipe ? "waypoints" : "frames");
            if (!rows && isPathRecipe) rows = op.find("frames");
            if (!rows || rows->type != Json::Type::Array || rows->array.empty()
                || rows->array.size() > sed::level::kMaxThingFrames)
            {
                fail(kExitUsage, "setThingFrames frames must contain 1 through 256 absolute position/orientation pairs");
            }
            std::vector<sed::FrameValue> frames{};
            frames.reserve(rows->array.size());
            for (const Json& row : rows->array)
            {
                if (!row.isObject()) fail(kExitUsage, "setThingFrames frame entries must be objects");
                const sed::TVector position = pointField(row, "position");
                const sed::TVector orientation = pointField(row, "orientation");
                frames.push_back(sed::FrameValue{ position.x, position.y, position.z,
                    orientation.x, orientation.y, orientation.z });
            }
            auto prepared = sed::level::prepareSetThingFrames(level, nullptr,
                static_cast<std::size_t>(thing), frames);
            if (!prepared.ok())
                failCoded(kExitRefusal, prepared.failure->code,
                    prepared.failure->code + ": " + prepared.failure->message);
            if (level.kind != sed::ProjectType::JKDF2 && level.kind != sed::ProjectType::MOTS)
                failCoded(kExitRefusal, "thingFrameProjectUnsupported",
                    "thingFrameProjectUnsupported: setThingFrames supports JK and MotS path movers");
            if (!prepared.pathMove)
                failCoded(kExitRefusal, "thingFrameRequiresPath",
                    "thingFrameRequiresPath: setThingFrames requires an explicit or inherited move=path Thing");
            if (level.things[static_cast<std::size_t>(thing)].archLightingIndex >= 0)
                failCoded(kExitRefusal, "thingFrameArchBound",
                    "thingFrameArchBound: clear the architectural-lighting binding before authoring a moving path");
            if (!prepared.apply(level))
                failCoded(kExitConflict, "staleThingFrames",
                    "staleThingFrames: prepared Thing frames no longer match the document");
        }
        else if (name->str == "setSectorAmbient")
        {
            const long long sector = intField(op, "sector", idx);
            if (sector < 0 || static_cast<std::size_t>(sector) >= level.sectors.size())
                fail(kExitInput, "sector selector out of range for this input");
            const double v = numberField(op, "value", idx);
            auto& s = level.sectors[static_cast<std::size_t>(sector)];
            const float color = checkedFloat(v, "ambient");
            s.ambient = sed::ColorF{ color, color, color, 1.0f };
        }
        else if (name->str == "setSectorFlags")
        {
            const long long sector = intField(op, "sector", idx);
            if (sector < 0 || static_cast<std::size_t>(sector) >= level.sectors.size())
                fail(kExitInput, "sector selector out of range for this input");
            if (op.find("flags") && op.find("value"))
                fail(kExitUsage, "setSectorFlags accepts flags or value, not both");
            const auto flags = intField(op, op.find("flags") ? "flags" : "value", idx);
            if (flags < std::numeric_limits<std::int32_t>::min()
                || flags > std::numeric_limits<std::uint32_t>::max())
                fail(kExitUsage, "sector flags must fit 32 bits");
            level.sectors[static_cast<std::size_t>(sector)].flags =
                static_cast<std::int32_t>(static_cast<std::uint32_t>(flags));
        }
        else if (name->str == "setLightRgb")
        {
            const long long lightIndex = intField(op, "light", idx);
            if (lightIndex < 0 || static_cast<std::size_t>(lightIndex) >= level.lights.size())
                fail(kExitInput, "light selector out of range for this input");
            const Json* rgb = op.find("rgbIntensity");
            const Json* legacy = op.find("legacyRgbRange");
            if (!rgb && !legacy)
                fail(kExitUsage, "setLightRgb requires rgbIntensity and/or legacyRgbRange");
            auto applyField = [&](const Json* v, std::optional<double>& target, const char* key) {
                if (!v) return;
                if (v->type == Json::Type::Null) { target.reset(); return; }
                if (v->type != Json::Type::Number || !std::isfinite(v->number))
                    fail(kExitUsage, std::string("setLightRgb '") + key + "' must be a finite number or null");
                target = v->number;
            };
            auto& light = level.lights[static_cast<std::size_t>(lightIndex)];
            applyField(rgb, light.rgbIntensity, "rgbIntensity");
            applyField(legacy, light.legacyRgbRange, "legacyRgbRange");
        }
        else if (name->str == "batchUvCylindrical")
        {
            // E-08: cylindrical UV unwrap around an arbitrary axis, with
            // the planar projection's preflight/staleness contract.
            const auto surfaces = surfacesField(op, "surfaces", idx);
            auto prepared = sed::level::prepareCylindricalSurfaceUv(level, surfaces,
                pointField(op, "axisOrigin"), pointField(op, "axisDirection"),
                numberField(op, "texelsPerUnit", idx));
            if (!prepared.ok())
                failCoded(kExitRefusal, prepared.failure->code,
                    prepared.failure->code + ": " + prepared.failure->message);
            if (!prepared.apply(level))
                failCoded(kExitRefusal, "staleWorkbenchPlan",
                    "staleWorkbenchPlan: prepared UV edit no longer matches the document");
        }
        else if (name->str == "batchUvSpherical")
        {
            // E-08: spherical UV unwrap around a centre with a pole axis,
            // with the cylindrical projection's preflight contract.
            const auto surfaces = surfacesField(op, "surfaces", idx);
            auto prepared = sed::level::prepareSphericalSurfaceUv(level, surfaces,
                pointField(op, "center"), pointField(op, "poleDirection"),
                numberField(op, "texelsPerUnit", idx));
            if (!prepared.ok())
                failCoded(kExitRefusal, prepared.failure->code,
                    prepared.failure->code + ": " + prepared.failure->message);
            if (!prepared.apply(level))
                failCoded(kExitRefusal, "staleWorkbenchPlan",
                    "staleWorkbenchPlan: prepared UV edit no longer matches the document");
        }
        else if (name->str == "batchUvProject" || name->str == "batchUvTransform")
        {
            const auto surfaces = surfacesField(op, "surfaces", idx);
            sed::level::PreparedBatchUv prepared;
            if (name->str == "batchUvProject")
            {
                const std::string direction = stringField(op, "direction", idx);
                sed::level::UvProjectionDirection dir{};
                if (direction == "+x") dir = sed::level::UvProjectionDirection::positiveX;
                else if (direction == "-x") dir = sed::level::UvProjectionDirection::negativeX;
                else if (direction == "+y") dir = sed::level::UvProjectionDirection::positiveY;
                else if (direction == "-y") dir = sed::level::UvProjectionDirection::negativeY;
                else if (direction == "+z") dir = sed::level::UvProjectionDirection::positiveZ;
                else if (direction == "-z") dir = sed::level::UvProjectionDirection::negativeZ;
                else fail(kExitUsage, "batchUvProject direction must be one of +x,-x,+y,-y,+z,-z");
                prepared = sed::level::prepareProjectSurfaceUv(level, surfaces, dir,
                    pointField(op, "origin"), numberField(op, "texelsPerUnit", idx));
            }
            else
            {
                double rotation = 0.0;
                if (const Json* v = op.find("rotationDegrees"))
                {
                    if (v->type != Json::Type::Number) fail(kExitUsage, "rotationDegrees must be a number");
                    rotation = v->number;
                }
                sed::level::WorkbenchUvPoint offset{};
                if (op.find("offset")) offset = uvPointField(op, "offset", idx);
                prepared = sed::level::prepareTransformSurfaceUv(level, surfaces,
                    uvPointField(op, "pivot", idx), uvPointField(op, "scale", idx), rotation, offset);
            }
            if (!prepared.ok())
                failCoded(kExitRefusal, prepared.failure->code,
                    prepared.failure->code + ": " + prepared.failure->message);
            if (!prepared.apply(level))
                failCoded(kExitRefusal, "staleWorkbenchPlan",
                    "staleWorkbenchPlan: prepared UV edit no longer matches the document");
        }
        else if (name->str == "placeThingArray" || name->str == "placeLightArray")
        {
            const Json* layoutJson = op.find("layout");
            if (!layoutJson || !layoutJson->isObject())
                fail(kExitUsage, "placement operation requires a 'layout' object");
            const auto positions = sed::level::computePlacementPositions(layoutField(*layoutJson, idx));
            if (!positions.ok())
                failCoded(kExitRefusal, positions.failure->code,
                    positions.failure->code + ": " + positions.failure->message);
            if (name->str == "placeThingArray")
            {
                validateEntityAppendSource(level);
                const std::string templateName = stringField(op, "template", idx);
                const std::string namePrefix = stringField(op, "namePrefix", idx);
                sed::TVector orientation{};
                if (op.find("orientation")) orientation = pointField(op, "orientation");
                std::int32_t layer = 0;
                if (op.find("layer")) layer = int32Field(op, "layer", idx);
                std::optional<std::int32_t> sector{};
                if (op.find("sector")) sector = int32Field(op, "sector", idx);
                auto prepared = sed::level::prepareThingArray(level, positions.positions,
                    templateName, namePrefix, orientation, layer, sector, patchOutputs, placementResolver());
                if (!prepared.ok())
                    failCoded(kExitRefusal, prepared.failure->code,
                        prepared.failure->code + ": " + prepared.failure->message);
                if (!prepared.apply(level))
                    failCoded(kExitRefusal, "staleWorkbenchPlan",
                        "staleWorkbenchPlan: prepared thing array no longer matches the document");
                patchOutputs += prepared.positions.size();
            }
            else
            {
                sed::ColorF color = sed::ColorWhite;
                if (const Json* v = op.find("color"))
                {
                    if (v->type != Json::Type::Array || (v->array.size() != 3 && v->array.size() != 4))
                        fail(kExitUsage, "color must be [r,g,b] or [r,g,b,a]");
                    for (const Json& c : v->array)
                        if (c.type != Json::Type::Number) fail(kExitUsage, "color components must be numbers");
                    color = sed::ColorF{ checkedFloat(v->array[0].number, "color"),
                        checkedFloat(v->array[1].number, "color"), checkedFloat(v->array[2].number, "color"),
                        v->array.size() == 4 ? checkedFloat(v->array[3].number, "color") : 1.0f };
                }
                double intensity = 10.0, range = 2.0;
                std::int32_t flags = 0, layer = 0;
                if (op.find("intensity")) intensity = numberField(op, "intensity", idx);
                if (op.find("range")) range = numberField(op, "range", idx);
                if (op.find("flags")) flags = static_cast<std::int32_t>(checkedUint32(numberField(op, "flags", idx), "flags"));
                if (op.find("layer")) layer = int32Field(op, "layer", idx);
                std::optional<double> rgbIntensity;
                if ( const Json* rgb = op.find("rgbIntensity"); rgb && rgb->type != Json::Type::Null )
                {
                    rgbIntensity = numberField(op, "rgbIntensity", idx);
                }
                auto prepared = sed::level::prepareLightArray(level, positions.positions,
                    color, intensity, range, flags, layer, patchOutputs, rgbIntensity);
                if (!prepared.ok())
                    failCoded(kExitRefusal, prepared.failure->code,
                        prepared.failure->code + ": " + prepared.failure->message);
                if (!prepared.apply(level))
                    failCoded(kExitRefusal, "staleWorkbenchPlan",
                        "staleWorkbenchPlan: prepared light array no longer matches the document");
                patchOutputs += prepared.positions.size();
            }
        }
        else if (name->str == "buildSweptCorridor")
        {
            // E-05: swept bent corridor/ramp of adjoined wedge segments,
            // validated by the shared core domain before the build.
            sed::level::SweptCorridorParameters parameters{};
            parameters.center = pointField(op, "center");
            parameters.innerRadius = numberField(op, "innerRadius", idx);
            parameters.outerRadius = numberField(op, "outerRadius", idx);
            parameters.startAngleDegrees = numberField(op, "startAngleDegrees", idx);
            parameters.sweepDegrees = numberField(op, "sweepDegrees", idx);
            parameters.segments = int32Field(op, "segments", idx);
            parameters.risePerSegment = numberField(op, "risePerSegment", idx);
            parameters.headroom = numberField(op, "headroom", idx);
            if (const auto refusal = sed::level::validateSweptCorridorParameters(parameters))
                failCoded(kExitRefusal, refusal->code, refusal->code + ": " + refusal->message);
            if (!sed::level::levelBuildSweptCorridor(level, parameters))
                failCoded(kExitRefusal, "invalidSweptCorridorParameters",
                    "invalidSweptCorridorParameters: the corridor could not be built with these parameters");
        }
        else if (name->str == "buildDome")
        {
            // E-05: stepped-hemisphere dome of adjoined wedge rings,
            // validated by the shared core domain before the build.
            sed::level::DomeParameters parameters{};
            parameters.center = pointField(op, "center");
            parameters.radius = numberField(op, "radius", idx);
            parameters.headroom = numberField(op, "headroom", idx);
            parameters.segments = int32Field(op, "segments", idx);
            parameters.rings = int32Field(op, "rings", idx);
            if (const auto refusal = sed::level::validateDomeParameters(parameters))
                failCoded(kExitRefusal, refusal->code, refusal->code + ": " + refusal->message);
            if (!sed::level::levelBuildDome(level, parameters))
                failCoded(kExitRefusal, "invalidDomeParameters",
                    "invalidDomeParameters: the dome could not be built with these parameters");
        }
        else if (name->str == "buildSectorArray")
        {
            // E-03: geometry array â€” one prefab copy of the named sectors
            // per placement-layout position, failure-atomic in core.
            const Json* sectorsJson = op.find("sectors");
            if (!sectorsJson || sectorsJson->type != Json::Type::Array || sectorsJson->array.empty())
                fail(kExitUsage, "buildSectorArray requires a non-empty 'sectors' array");
            std::vector<std::int32_t> sectors{};
            for (const Json& value : sectorsJson->array)
            {
                if (value.type != Json::Type::Number || value.number != std::floor(value.number))
                    fail(kExitUsage, "buildSectorArray 'sectors' entries must be integers");
                sectors.push_back(checkedInt32(value.number, "sector"));
            }
            const Json* layoutJson = op.find("layout");
            if (!layoutJson || !layoutJson->isObject())
                fail(kExitUsage, "buildSectorArray requires a 'layout' object");
            const auto layout = layoutField(*layoutJson, idx);
            const auto positions = sed::level::computePlacementPositions(layout);
            if (!positions.ok())
                failCoded(kExitRefusal, positions.failure->code,
                    positions.failure->code + ": " + positions.failure->message);
            if (!sed::level::levelBuildSectorArray(level, sectors, layout))
                failCoded(kExitRefusal, "sectorArrayRefused",
                    "sectorArrayRefused: the sector selection cannot be arrayed with this layout");
        }
        else if (name->str == "buildSpiralStairs")
        {
            // E-05: one adjoined wedge sector per spiral step, validated
            // by the shared core domain before the failure-atomic build.
            sed::level::SpiralStairParameters parameters{};
            parameters.center = pointField(op, "center");
            parameters.innerRadius = numberField(op, "innerRadius", idx);
            parameters.outerRadius = numberField(op, "outerRadius", idx);
            parameters.startAngleDegrees = numberField(op, "startAngleDegrees", idx);
            parameters.stepAngleDegrees = numberField(op, "stepAngleDegrees", idx);
            parameters.rise = numberField(op, "rise", idx);
            parameters.headroom = numberField(op, "headroom", idx);
            parameters.steps = int32Field(op, "steps", idx);
            if (const auto refusal = sed::level::validateSpiralStairParameters(parameters))
                failCoded(kExitRefusal, refusal->code, refusal->code + ": " + refusal->message);
            if (!sed::level::levelBuildSpiralStairs(level, parameters))
                failCoded(kExitRefusal, "invalidSpiralStairParameters",
                    "invalidSpiralStairParameters: spiral stairs could not be built with these parameters");
        }
        else if (name->str == "buildRamp")
        {
            // One room whose floor climbs: a flight's rise without a room for every step.
            for (const auto& [key, value] : op.object)
            {
                (void)value;
                if (key != "op" && key != "origin" && key != "direction" && key != "width" && key != "run"
                    && key != "rise" && key != "headroom" && key != "walkability")
                    fail(kExitUsage, "Unknown field '" + key + "' in buildRamp");
            }
            std::string walkability = "warn";
            bool explicitWalkability = false;
            if ( const Json* w = op.find("walkability") )
            {
                if ( w->type != Json::Type::String
                    || (w->str != "warn" && w->str != "refuse" && w->str != "off") )
                    fail(kExitUsage, "buildRamp 'walkability' must be \"warn\", \"refuse\" or \"off\"");
                walkability = w->str;
                explicitWalkability = true;
            }
            const std::string directionText = stringField(op, "direction", idx);
            sed::level::RampParameters parameters{};
            if (directionText == "+x") parameters.direction = sed::level::StairDirection::PositiveX;
            else if (directionText == "-x") parameters.direction = sed::level::StairDirection::NegativeX;
            else if (directionText == "+y") parameters.direction = sed::level::StairDirection::PositiveY;
            else if (directionText == "-y") parameters.direction = sed::level::StairDirection::NegativeY;
            else fail(kExitUsage, "buildRamp 'direction' must be \"+x\", \"-x\", \"+y\" or \"-y\"");
            parameters.origin = pointField(op, "origin");
            parameters.width = numberField(op, "width", idx);
            parameters.run = numberField(op, "run", idx);
            parameters.rise = numberField(op, "rise", idx);
            parameters.headroom = numberField(op, "headroom", idx);
            const double slope = parameters.run > 0.0 ? std::abs(parameters.rise) / parameters.run : 0.0;
            const double normalZ = sed::level::rampSlopeNormalZ(parameters.run, parameters.rise);
            const bool steep = slope > sed::level::kRampWalkableSlopeWarn
                || normalZ <= sed::level::kRampWalkableNormalZWarn;
            if ( steep && walkability == "refuse" )
            {
                failCoded(kExitRefusal, "rampSlideSlopeExceeded",
                    "rampSlideSlopeExceeded: ramp slope exceeds walkable rise/run <= 0.72 (normal.z > 0.81); "
                    "retail JK/MotS slides standing players at rise/run >= 0.75 (normal.z <= 0.80)");
            }
            const auto createdSector = sed::level::levelBuildRamp(level, parameters);
            if (!createdSector)
                failCoded(kExitRefusal, "invalidRampParameters",
                    "invalidRampParameters: width, run and headroom must be within 0.001..100 and the rise no "
                    "larger than the run in magnitude");
            if ( walkability != "off" && (steep || explicitWalkability) )
            {
                Json report = Json::makeObject();
                report.set("operation", Json::makeNumber(static_cast<double>(i)));
                report.set("op", Json::makeString("buildRamp"));
                report.set("sector", Json::makeNumber(static_cast<double>(*createdSector)));
                report.set("rise", Json::makeNumber(parameters.rise));
                report.set("run", Json::makeNumber(parameters.run));
                report.set("slope", Json::makeNumber(slope));
                report.set("normalZ", Json::makeNumber(normalZ));
                report.set("walkable", Json::makeBool(!steep));
                report.set("retailSlideThresholdSlope", Json::makeNumber(sed::level::kRampRetailSlideSlope));
                report.set("retailSlideThresholdNormalZ", Json::makeNumber(sed::level::kRampRetailSlideNormalZ));
                if ( steep )
                {
                    report.set("warning", Json::makeString(
                        "Ramp slope rise/run exceeds 0.72 (normal.z <= 0.81). Retail JK/MotS slides standing "
                        "players at rise/run >= 0.75 (normal.z <= 0.80); lengthen run or reduce rise."));
                }
                editReports.array.push_back(std::move(report));
            }
        }
        else if (name->str == "buildStairs" || name->str == "buildSwitchbackStairs")
        {
            // E-05: the straight and landing flights the editor's Build
            // Stairs commands produce, through the same core builders.
            const bool switchback = name->str == "buildSwitchbackStairs";
            for (const auto& [key, value] : op.object)
            {
                (void)value;
                const bool common = key == "op" || key == "origin" || key == "direction" || key == "width"
                    || key == "run" || key == "rise" || key == "headroom" || key == "walkability";
                const bool own = switchback ? (key == "landingRun" || key == "stepsPerFlight") : key == "steps";
                if (!common && !own)
                    fail(kExitUsage, "Unknown field '" + key + "' in " + name->str
                        + (switchback && key == "steps" ? " (a switchback counts steps per flight: stepsPerFlight)" : ""));
            }
            const auto walkabilityLimit = stairWalkabilityLimit(op, idx);
            const std::string directionText = stringField(op, "direction", idx);
            sed::level::StairDirection direction{};
            if (directionText == "+x") direction = sed::level::StairDirection::PositiveX;
            else if (directionText == "-x") direction = sed::level::StairDirection::NegativeX;
            else if (directionText == "+y") direction = sed::level::StairDirection::PositiveY;
            else if (directionText == "-y") direction = sed::level::StairDirection::NegativeY;
            else fail(kExitUsage, name->str + " 'direction' must be \"+x\", \"-x\", \"+y\" or \"-y\"");
            if (switchback)
            {
                sed::level::SwitchbackStairParameters parameters{};
                parameters.origin = pointField(op, "origin");
                parameters.direction = direction;
                parameters.width = numberField(op, "width", idx);
                parameters.run = numberField(op, "run", idx);
                parameters.rise = numberField(op, "rise", idx);
                parameters.headroom = numberField(op, "headroom", idx);
                parameters.landingRun = numberField(op, "landingRun", idx);
                parameters.stepsPerFlight = int32Field(op, "stepsPerFlight", idx);
                if (const auto refusal = sed::level::validateSwitchbackStairParameters(parameters))
                    failCoded(kExitRefusal, refusal->code, refusal->code + ": " + refusal->message);
                if (!sed::level::levelBuildSwitchbackStairs(level, parameters))
                    failCoded(kExitRefusal, "invalidSwitchbackStairParameters",
                        "invalidSwitchbackStairParameters: switchback stairs could not be built with these parameters");
                if ( walkabilityLimit )
                {
                    stairReports.array.push_back(stairWalkabilityReport(name->str, i,
                        parameters.rise, parameters.stepsPerFlight * 2, *walkabilityLimit));
                }
            }
            else
            {
                sed::level::StairParameters parameters{};
                parameters.origin = pointField(op, "origin");
                parameters.direction = direction;
                parameters.width = numberField(op, "width", idx);
                parameters.run = numberField(op, "run", idx);
                parameters.rise = numberField(op, "rise", idx);
                parameters.headroom = numberField(op, "headroom", idx);
                parameters.steps = int32Field(op, "steps", idx);
                if (const auto refusal = sed::level::validateStairParameters(parameters))
                    failCoded(kExitRefusal, refusal->code, refusal->code + ": " + refusal->message);
                if (!sed::level::levelBuildStairs(level, parameters))
                    failCoded(kExitRefusal, "invalidStairParameters",
                        "invalidStairParameters: stairs could not be built with these parameters");
                if ( walkabilityLimit )
                {
                    stairReports.array.push_back(stairWalkabilityReport(name->str, i,
                        parameters.rise, parameters.steps - 1, *walkabilityLimit));
                }
            }
        }
        else if (name->str == "buildHeightmapTerrain")
        {
            // E-14: one box sector per heightmap cell, validated by the
            // shared core domain before the failure-atomic build.
            sed::level::TerrainParameters parameters{};
            parameters.origin = pointField(op, "origin");
            parameters.cellSize = numberField(op, "cellSize", idx);
            parameters.headroom = numberField(op, "headroom", idx);
            parameters.columns = int32Field(op, "columns", idx);
            parameters.rows = int32Field(op, "rows", idx);
            const Json* heights = op.find("heights");
            if (!heights || heights->type != Json::Type::Array)
                fail(kExitUsage, "buildHeightmapTerrain requires a 'heights' array of numbers");
            parameters.heights.reserve(heights->array.size());
            for (const Json& value : heights->array)
            {
                if (value.type != Json::Type::Number)
                    fail(kExitUsage, "buildHeightmapTerrain 'heights' entries must be numbers");
                parameters.heights.push_back(value.number);
            }
            if (const auto refusal = sed::level::validateTerrainParameters(parameters))
                failCoded(kExitRefusal, refusal->code, refusal->code + ": " + refusal->message);
            if (!sed::level::levelBuildHeightmapTerrain(level, parameters))
                failCoded(kExitRefusal, "invalidTerrainParameters",
                    "invalidTerrainParameters: terrain could not be built with these parameters");
        }
        else if (name->str == "applyMaskedSurfaceRecipe")
        {
            const auto surfaces = surfacesField(op, "surfaces", idx);
            sed::level::MaskedSurfaceRecipe recipe{};
            recipe.surfaceFlags = maskField(op, "surfaceFlags");
            recipe.faceFlags = maskField(op, "faceFlags");
            recipe.adjoinFlags = maskField(op, "adjoinFlags");
            if (op.find("minSlopeDegrees")) recipe.minSlopeDegrees = numberField(op, "minSlopeDegrees", idx);
            if (op.find("maxSlopeDegrees")) recipe.maxSlopeDegrees = numberField(op, "maxSlopeDegrees", idx);
            if (const Json* v = op.find("copyFrom"))
            {
                if (v->type != Json::Type::Array || v->array.size() != 2
                    || v->array[0].type != Json::Type::Number || v->array[1].type != Json::Type::Number)
                    fail(kExitUsage, "copyFrom must be [sector, surface]");
                recipe.copyFrom = sed::SurfaceRef{ checkedInt32(v->array[0].number, "sector"),
                                                   checkedInt32(v->array[1].number, "surface") };
            }
            if (const Json* v = op.find("copyFields"))
            {
                if (v->type != Json::Type::Array) fail(kExitUsage, "copyFields must be an array of field names");
                for (const Json& field : v->array)
                {
                    if (field.type != Json::Type::String) fail(kExitUsage, "copyFields entries must be strings");
                    if (field.str == "material") recipe.copyFields |= static_cast<std::uint32_t>(sed::level::MaskedCopyField::Material);
                    else if (field.str == "geometry") recipe.copyFields |= static_cast<std::uint32_t>(sed::level::MaskedCopyField::Geometry);
                    else if (field.str == "extraLight") recipe.copyFields |= static_cast<std::uint32_t>(sed::level::MaskedCopyField::ExtraLight);
                    else if (field.str == "surfaceFlags") recipe.copyFields |= static_cast<std::uint32_t>(sed::level::MaskedCopyField::SurfaceFlags);
                    else if (field.str == "faceFlags") recipe.copyFields |= static_cast<std::uint32_t>(sed::level::MaskedCopyField::FaceFlags);
                    else if (field.str == "adjoinFlags") recipe.copyFields |= static_cast<std::uint32_t>(sed::level::MaskedCopyField::AdjoinFlags);
                    else if (field.str == "uvScale") recipe.copyFields |= static_cast<std::uint32_t>(sed::level::MaskedCopyField::UvScale);
                    else fail(kExitUsage, "unknown copyFields entry '" + field.str + "'");
                }
            }
            const auto bits = [&](const char* key, std::uint32_t& target) {
                if (op.find(key)) target = checkedUint32(numberField(op, key, idx), key);
            };
            bits("setSurfaceFlags", recipe.setSurfaceFlags);
            bits("clearSurfaceFlags", recipe.clearSurfaceFlags);
            bits("setFaceFlags", recipe.setFaceFlags);
            bits("clearFaceFlags", recipe.clearFaceFlags);
            bits("setAdjoinFlags", recipe.setAdjoinFlags);
            bits("clearAdjoinFlags", recipe.clearAdjoinFlags);
            if (op.find("material")) recipe.material = stringField(op, "material", idx);
            if (const auto refusal = sed::level::validateMaskedSurfaceRecipe(recipe))
                failCoded(kExitRefusal, refusal->code, refusal->code + ": " + refusal->message);
            (void)sed::level::levelApplyMaskedSurfaceRecipe(level, surfaces, recipe);
        }
        else if (name->str == "bakeLighting")
        {
            const auto transport = op.find("transport") ? stringField(op, "transport", idx) : "legacy";
            if ( transport != "legacy" && transport != "ray" )
            {
                fail(kExitUsage, "bakeLighting transport must be legacy or ray");
            }
            const bool ray = transport == "ray";
            sed::level::RayLightingOptions rayOptions;
            if ( ray )
            {
                for ( const auto* key : {"intensity", "range", "skyRange", "bounceStrength", "bounceRange", "mirrorReflectivity"} )
                {
                    if ( op.find(key) )
                    {
                        fail(kExitUsage, std::string("bakeLighting ray transport does not support ") + key);
                    }
                }
                auto count = [&](const char* key, unsigned minimum, unsigned maximum, std::uint32_t& value)
                {
                    if ( op.find(key) )
                    {
                        const auto n = intField(op, key, idx);
                        if ( n < minimum || n > maximum )
                        {
                            fail(kExitUsage, std::string("bakeLighting ray option outside limits: ") + key);
                        }
                        value = static_cast<std::uint32_t>(n);
                    }
                };
                count("raySamples", 1, sed::level::kRayLightingMaxSamples, rayOptions.samples);
                count("rayBounces", 0, sed::level::kRayLightingMaxBounces, rayOptions.bounces);
                if ( op.find("rayReflectivity") )
                {
                    rayOptions.reflectivity = numberField(op, "rayReflectivity", idx);
                }
                if ( const Json* cast3do = op.find("cast3doDirectShadows") )
                {
                    if ( cast3do->type != Json::Type::Bool )
                    {
                        fail(kExitUsage, "bakeLighting cast3doDirectShadows must be a boolean");
                    }
                    rayOptions.cast3doDirectShadows = cast3do->boolean;
                }
                if ( op.find("skyIntensity") )
                {
                    rayOptions.skyIntensity = numberField(op, "skyIntensity", idx);
                }
                if ( !(rayOptions.reflectivity >= 0 && rayOptions.reflectivity <= 1 &&
                       rayOptions.skyIntensity >= 0 && rayOptions.skyIntensity <= 1000) )
                {
                    fail(kExitUsage, "rayReflectivity requires 0..1 and ray skyIntensity requires 0..1000");
                }
                if ( const Json* sky = op.find("skyColor") )
                {
                    if ( sky->type != Json::Type::Array || (sky->array.size() != 3 && sky->array.size() != 4) )
                    {
                        fail(kExitUsage, "ray skyColor requires three or four components in 0..1");
                    }
                    for ( const auto& c : sky->array )
                    {
                        if ( c.type != Json::Type::Number || !(c.number >= 0 && c.number <= 1) )
                        {
                            fail(kExitUsage, "ray skyColor requires three or four components in 0..1");
                        }
                    }
                    rayOptions.skyColor = {static_cast<float>(sky->array[0].number),
                        static_cast<float>(sky->array[1].number), static_cast<float>(sky->array[2].number), 1};
                }
            }
            else if ( op.find("raySamples") || op.find("rayBounces") || op.find("rayReflectivity")
                || op.find("cast3doDirectShadows") )
            {
                fail(kExitUsage, "raySamples, rayBounces, rayReflectivity and cast3doDirectShadows require ray transport");
            }
            sed::level::LightLimits limits;
            const bool applyLimits = op.find("lightFloor") || op.find("lightCap");
            if ( applyLimits && level.kind == sed::ProjectType::DroidWorks )
                fail(kExitUsage, "bakeLighting light limits are not supported for DroidWorks");
            if ( op.find("lightFloor") ) limits.floor = numberField(op, "lightFloor", idx);
            if ( op.find("lightCap") ) limits.cap = numberField(op, "lightCap", idx);
            if ( !std::isfinite(limits.floor) || !std::isfinite(limits.cap)
                || limits.floor < 0.0 || limits.floor > limits.cap || limits.cap > 1.0 )
                fail(kExitUsage, "bakeLighting requires 0 <= lightFloor <= lightCap <= 1");
            // E-17: resolve FULLYLIT emission from MAT bytes under the
            // explicit resource roots/GOBs, then run the core bake over all
            // sectors. Unresolvable MATs omit only that surface.
            double intensity = sed::level::kDefaultEmissiveIntensity;
            double range = sed::level::kDefaultEmissiveRange;
            if (op.find("intensity")) intensity = numberField(op, "intensity", idx);
            if (op.find("range")) range = numberField(op, "range", idx);
            if (!sed::level::emissiveProfileValid(intensity, range))
                fail(kExitUsage, "bakeLighting intensity/range must be finite and positive");
            sed::assets::ResourceLocator locator;
            locator.setDroidWorksLayout(level.kind == sed::ProjectType::DroidWorks);
            if (const Json* roots = op.find("resourceRoots"))
            {
                if (roots->type != Json::Type::Array)
                    fail(kExitUsage, "bakeLighting 'resourceRoots' must be an array of paths");
                for (const Json& root : roots->array)
                {
                    if (root.type != Json::Type::String)
                        fail(kExitUsage, "bakeLighting 'resourceRoots' entries must be strings");
                    locator.addRoot(fs::path(root.str));
                }
            }
            if (const Json* gobs = op.find("gobs"))
            {
                if (gobs->type != Json::Type::Array)
                    fail(kExitUsage, "bakeLighting 'gobs' must be an array of paths");
                for (const Json& gob : gobs->array)
                {
                    if (gob.type != Json::Type::String)
                        fail(kExitUsage, "bakeLighting 'gobs' entries must be strings");
                    const auto archivePath = fs::path(gob.str);
                    const auto bytes = readArchiveBytes(archivePath);
                    admitCapturedArchive(bytes, archivePath);
                    locator.mountGob(sed::assets::GobArchive::fromBytes(toBytes(bytes), archivePath));
                }
            }
            auto captured = std::make_shared<detail::BakeResourceSnapshot>(std::move(locator),
                activeResourceBudget ? activeResourceBudget->bake : std::make_shared<detail::BakeResourceBudget>(),
                activeCommandOptions ? activeCommandOptions->resourceReadPolicy : std::function<void(const fs::path&)>{});
            const sed::level::EmissiveResourceReader reader = [captured](std::string_view resource, std::string_view extension) {
                return captured->read(resource, extension);
            };
            sed::level::RayLightingResources rayResources;
            sed::level::EmissiveResolution emissive;
            std::string resourceError;
            if ( ray )
            {
                if ( const Json* source = request.find("templateSource"); source && !archTemplates )
                {
                    archTemplates = loadTemplateSource(*source);
                }
                try
                {
                    rayResources = sed::level::resolveRayLightingResources(level, reader, {},
                        archTemplates ? &archTemplates->database : nullptr);
                }
                catch ( const std::exception& error )
                {
                    resourceError = error.what();
                }
            }
            else
            {
                emissive = sed::level::resolveEmissiveSurfaces(level, reader, intensity, range);
            }
            try { captured->throwIfReadFailed(); }
            catch (const detail::ResourceRevisionError& error) { fail(kExitConflict, error.what()); }
            catch (const std::exception& error) { fail(kExitInput, error.what()); }
            if ( !resourceError.empty() )
            {
                failCoded(kExitRefusal, "rayLightingResourceRefused", resourceError);
            }
            if (activeResourceChecks)
                activeResourceChecks->push_back([captured] { captured->requireUnchanged(); });
            std::vector<sed::level::LightingEmissiveSurface> emissiveSurfaces = emissive.surfaces;
            // E-17 sun/sky profile: FULLYLIT sky-flagged surfaces emit the
            // uniform sky colour alongside MAT-resolved emissives.
            double skyIntensity = 0.0;
            double skyRange = sed::level::kDefaultEmissiveRange;
            if (op.find("skyIntensity")) skyIntensity = numberField(op, "skyIntensity", idx);
            if (op.find("skyRange")) skyRange = numberField(op, "skyRange", idx);
            sed::ColorF recordedSkyColor = sed::ColorWhite;
            if (!ray && skyIntensity > 0.0)
            {
                if (!sed::level::emissiveProfileValid(skyIntensity, skyRange))
                    fail(kExitUsage, "bakeLighting skyIntensity/skyRange must be finite and positive");
                sed::ColorF skyColor = sed::ColorWhite;
                if (const Json* v = op.find("skyColor"))
                {
                    if (v->type != Json::Type::Array || (v->array.size() != 3 && v->array.size() != 4))
                        fail(kExitUsage, "skyColor must be [r,g,b] or [r,g,b,a]");
                    for (const Json& c : v->array)
                        if (c.type != Json::Type::Number) fail(kExitUsage, "skyColor components must be numbers");
                    skyColor = sed::ColorF{ checkedFloat(v->array[0].number, "skyColor"),
                        checkedFloat(v->array[1].number, "skyColor"), checkedFloat(v->array[2].number, "skyColor"),
                        v->array.size() == 4 ? checkedFloat(v->array[3].number, "skyColor") : 1.0f };
                }
                recordedSkyColor = skyColor;
                const auto sky = sed::level::resolveSkyEmissiveSurfaces(
                    level, skyColor, skyIntensity, skyRange);
                emissiveSurfaces.insert(emissiveSurfaces.end(),
                    sky.surfaces.begin(), sky.surfaces.end());
            }
            std::vector<std::int32_t> allSectors(level.sectors.size());
            for (std::size_t s = 0; s < allSectors.size(); ++s)
                allSectors[s] = static_cast<std::int32_t>(s);
            // Mirror floors: during the bake the floor portal blocks light both
            // ways, as the solid floor it stands for (the reflection's lamps
            // must not light the room from below, nor the room's lights the
            // reflection); afterwards the flags are restored and each
            // reflection takes the room's new light at mirrorReflectivity.
            double mirrorReflectivity = sed::level::kDefaultMirrorReflectivity;
            if (op.find("mirrorReflectivity")) mirrorReflectivity = numberField(op, "mirrorReflectivity", idx);
            if (!std::isfinite(mirrorReflectivity) || mirrorReflectivity < 0.0 || mirrorReflectivity > 1.0)
                fail(kExitUsage, "bakeLighting mirrorReflectivity must be within 0..1");
            const auto mirrors = sed::level::levelFindMirrorFloors(level);
            if ( ray && !mirrors.empty() )
            {
                failCoded(kExitRefusal, "rayLightingMirrorUnsupported", "Ray transport does not support mirror floors.");
            }
            std::vector<std::pair<sed::SurfaceRef, std::int32_t>> mirrorFlags;
            for (const auto& portal : mirrors)
            {
                for (const sed::SurfaceRef ref : { portal.floor, portal.mirror })
                {
                    auto& face = level.sectors[static_cast<std::size_t>(ref.sector)].surfaces[static_cast<std::size_t>(ref.surface)];
                    mirrorFlags.emplace_back(ref, face.adjoinFlags);
                    face.adjoinFlags |= sed::SAF_BlockLight;
                }
            }
            // Shading adopted from LadyEebs' JED Light Baker: angle (N.L) and
            // water absorption are opt-in; suns, anchors and multiply lights
            // follow their light flags.
            sed::level::LightingBakeOptions bakeOptions;
            const auto boolOption = [&](const char* key, bool& target) {
                if (const Json* v = op.find(key))
                {
                    if (v->type != Json::Type::Bool)
                        fail(kExitUsage, std::string("bakeLighting ") + key + " must be a boolean");
                    target = v->boolean;
                }
            };
            boolOption("angleShading", bakeOptions.angleShading);
            boolOption("waterAbsorption", bakeOptions.waterAbsorption);
            std::size_t sunLights = 0;
            std::size_t multiplyLights = 0;
            for (const sed::SedLight& light : level.lights)
            {
                if ((light.flags & sed::LF_Sun) != 0) ++sunLights;
                else if ((light.flags & sed::LF_Multiply) != 0 && (light.flags & sed::LF_SunAnchor) == 0
                    && level.kind != sed::ProjectType::MOTS) ++multiplyLights;
            }
            // E-17 bounce profile: optional one-bounce diffuse pass.
            double bounceStrength = 0.0;
            double bounceRange = sed::level::kDefaultEmissiveRange;
            if (op.find("bounceStrength")) bounceStrength = numberField(op, "bounceStrength", idx);
            if (op.find("bounceRange")) bounceRange = numberField(op, "bounceRange", idx);
            sed::level::RayLightingResult rayResult;
            if ( ray )
            {
                rayOptions.direct = bakeOptions;
                rayResult = sed::level::bakeRayLighting(level, allSectors, rayOptions,
                    rayResources.materials, rayResources.blockers);
                if ( !rayResult.succeeded )
                {
                    failCoded(kExitRefusal, "rayLightingRefused", rayResult.message);
                }
            }
            else if (bounceStrength > 0.0)
            {
                if (!sed::level::emissiveProfileValid(bounceStrength, bounceRange))
                    fail(kExitUsage, "bakeLighting bounceStrength/bounceRange must be finite and positive");
                (void)sed::level::levelCalcLightingNewWithBounce(
                    level, allSectors, emissiveSurfaces, bounceStrength, bounceRange, bakeOptions);
            }
            else
            {
                sed::level::levelCalcLightingNew(level, allSectors, emissiveSurfaces, bakeOptions);
            }
            for (const auto& [ref, flags] : mirrorFlags)
                level.sectors[static_cast<std::size_t>(ref.sector)].surfaces[static_cast<std::size_t>(ref.surface)].adjoinFlags = flags;
            const std::size_t mirrorsRefreshed = ray ? 0 : sed::level::levelRefreshMirrorFloors(level, mirrorReflectivity);
            if ( applyLimits && sed::level::applyLightLimits(level, limits)
                != sed::level::LightLimitsStatus::Ok )
                failCoded(kExitRefusal, "nonFiniteBakedLighting",
                    "bakeLighting cannot apply limits to nonfinite stored RGB");
            {
                sed::LastLightingBakeParameters lastBake{};
                lastBake.rayTransport = ray;
                lastBake.angleShading = bakeOptions.angleShading;
                lastBake.waterAbsorption = bakeOptions.waterAbsorption;
                lastBake.emissiveIntensity = intensity;
                lastBake.emissiveRange = range;
                lastBake.bounceStrength = bounceStrength;
                lastBake.bounceRange = bounceRange;
                lastBake.skyIntensity = ray ? rayOptions.skyIntensity : skyIntensity;
                lastBake.skyRange = skyRange;
                lastBake.skyColor = ray ? rayOptions.skyColor : recordedSkyColor;
                lastBake.mirrorReflectivity = mirrorReflectivity;
                lastBake.hasLightLimits = applyLimits;
                lastBake.lightFloor = limits.floor;
                lastBake.lightCap = limits.cap;
                lastBake.raySamples = rayOptions.samples;
                lastBake.rayBounces = rayOptions.bounces;
                lastBake.rayReflectivity = rayOptions.reflectivity;
                level.lastLightingBake = lastBake;
            }
            sed::level::LightDiagnosticOptions diagnosticOptions;
            diagnosticOptions.cap = limits.cap;
            diagnosticOptions.nearBlack = std::min(0.01, limits.cap);
            diagnosticOptions.maxDiagnostics = remainingLightDiagnostics;
            const auto report = sed::level::inspectLightLimits(level, diagnosticOptions);
            if ( report.status != sed::level::LightLimitsStatus::Ok )
                failCoded(kExitRefusal, "nonFiniteBakedLighting",
                    "bakeLighting produced nonfinite stored RGB");
            remainingLightDiagnostics -= report.diagnostics.size();
            Json summary = Json::makeObject();
            summary.set("operation", Json::makeNumber(static_cast<double>(i)));
            if ( ray )
            {
                summary.set("transport", Json::makeString("ray"));
                summary.set("backend", Json::makeString("cpu"));
                summary.set("raySamples", Json::makeNumber(rayOptions.samples));
                summary.set("rayBounces", Json::makeNumber(rayOptions.bounces));
                summary.set("rayReflectivity", Json::makeNumber(rayOptions.reflectivity));
                summary.set("cast3doDirectShadows", Json::makeBool(rayOptions.cast3doDirectShadows));
                summary.set("rays", Json::makeNumber(static_cast<double>(rayResult.rays)));
                summary.set("maxRayQueries", Json::makeNumber(sed::level::kRayLightingMaxQueries));
                summary.set("maxRaySamples", Json::makeNumber(sed::level::kRayLightingMaxSamples));
                summary.set("maxRayBounces", Json::makeNumber(sed::level::kRayLightingMaxBounces));
                summary.set("maxTriangles", Json::makeNumber(sed::level::kRayLightingMaxTriangles));
                summary.set("maxCorners", Json::makeNumber(sed::level::kRayLightingMaxCorners));
                summary.set("maxTraversalWork", Json::makeNumber(sed::level::kRayLightingMaxTraversalWork));
                summary.set("modelInstances", Json::makeNumber(static_cast<double>(rayResources.modelInstances)));
                summary.set("blockerTriangles", Json::makeNumber(static_cast<double>(rayResources.blockers.size())));
                summary.set("resourceDependencies", Json::makeNumber(static_cast<double>(rayResources.dependencies.size())));
            }
            summary.set("scope", Json::makeString("stored-corner-rgb"));
            summary.set("policyApplied", Json::makeBool(applyLimits));
            summary.set("lightFloor", Json::makeNumber(limits.floor));
            summary.set("lightCap", Json::makeNumber(limits.cap));
            summary.set("mirrorFloors", Json::makeNumber(static_cast<double>(mirrorsRefreshed)));
            summary.set("angleShading", Json::makeBool(bakeOptions.angleShading));
            summary.set("waterAbsorption", Json::makeBool(bakeOptions.waterAbsorption));
            summary.set("sunLights", Json::makeNumber(static_cast<double>(sunLights)));
            summary.set("multiplyLights", Json::makeNumber(static_cast<double>(multiplyLights)));
            summary.set("corners", Json::makeNumber(static_cast<double>(report.corners)));
            summary.set("minimum", Json::makeNumber(report.minimum));
            summary.set("maximum", Json::makeNumber(report.maximum));
            summary.set("nearBlackCorners", Json::makeNumber(static_cast<double>(report.nearBlackCorners)));
            summary.set("cappedCorners", Json::makeNumber(static_cast<double>(report.cappedCorners)));
            summary.set("overUnitCorners", Json::makeNumber(static_cast<double>(report.overUnitCorners)));
            summary.set("diagnosticsTruncated", Json::makeBool(report.truncated));
            Json diagnostics = Json::makeArray();
            for ( const auto& diagnostic : report.diagnostics )
            {
                Json row = Json::makeObject();
                row.set("sector", Json::makeNumber(static_cast<double>(diagnostic.sectorIndex)));
                row.set("sectorId", Json::makeNumber(diagnostic.sectorId));
                row.set("surface", Json::makeNumber(static_cast<double>(diagnostic.surfaceIndex)));
                row.set("surfaceNum", Json::makeNumber(diagnostic.surfaceNum));
                row.set("corner", Json::makeNumber(static_cast<double>(diagnostic.cornerIndex)));
                row.set("nearBlack", Json::makeBool(diagnostic.nearBlack));
                row.set("atOrAboveCap", Json::makeBool(diagnostic.atOrAboveCap));
                row.set("overUnit", Json::makeBool(diagnostic.overUnit));
                diagnostics.array.push_back(std::move(row));
            }
            summary.set("diagnostics", std::move(diagnostics));
            bakeReports.array.push_back(std::move(summary));
        }
        else if (name->str == "insertPrefab")
        {
            // E-04: insert a hash-bound prefab file captured by
            // prefab-capture (or the editor's Save Sectors as Prefab).
            const std::string prefabPath = stringField(op, "prefabFile", idx);
            const std::string prefabText = readFileBytes(fs::path(prefabPath));
            const auto prefab = sed::level::loadPrefabFromText(prefabText);
            if (!prefab)
                failCoded(kExitRefusal, "prefabInvalidHash",
                    "prefabInvalidHash: prefab file is malformed or its content hash does not verify");
            std::optional<sed::TVector> target{};
            if (op.find("target")) target = pointField(op, "target");
            if (!sed::level::insertPrefab(level, *prefab, target))
                failCoded(kExitRefusal, "prefabProjectMismatch",
                    "prefabProjectMismatch: prefab source project differs from this level");
        }
        else if (name->str == "addCog")
        {
            applyAddCogOp(level, op, request, idx);
        }
        else if (name->str == "rebindCogReference")
        {
            applyRebindOp(level, op, request, idx);
        }
        else if (name->str == "setCogValue")
        {
            applySetCogValueOp(level, op, request);
        }
        else if (name->str == "makeDoor")
        {
            applyMakeDoorOp(level, op, request, idx);
        }
        else if ( name->str == "panelSwitch" )
        {
            applyPanelSwitchOp(level, op, request);
        }
        else if (name->str == "doorAssistant" || name->str == "elevatorAssistant" || name->str == "switchAssistant"
            || name->str == "objectivesAssistant" || name->str == "cutsceneAssistant" || name->str == "pursuitAssistant")
        {
            applyAssistantOp(level, op, request, name->str);
        }
        else if (name->str == "defineTemplate")
        {
            applyDefineTemplateOp(level, op, templateReports, i);
        }
        else if (name->str == "importTemplates")
        {
            applyImportTemplatesOp(level, op, request, i, templateReports);
        }
        else if ( name->str == "repairCoopReadiness" )
        {
            const auto repairOpts = parseRepairCoopReadinessOp(op);
            (void)sed::level::repairCoopReadiness(level, repairOpts);
        }
        else
        {
            fail(kExitUsage, "unsupported operation '" + name->str + "'");
        }
        if (geometryBefore) validateGeometryAppendReferences(*geometryBefore, level);
    }
    return level;
}

Json paginate(Json items, const Json& request, std::size_t total)
{
    long long offset = 0, limit = 50;
    if (const Json* v = request.find("offset"))
    {
        if (v->type != Json::Type::Number) fail(kExitUsage, "offset must be a number");
        offset = intField(request, "offset", 0);
    }
    if (const Json* v = request.find("limit"))
    {
        if (v->type != Json::Type::Number) fail(kExitUsage, "limit must be a number");
        limit = intField(request, "limit", 0);
    }
    if (offset < 0 || limit < 1) fail(kExitUsage, "offset/limit out of range");
    if (limit > 200) limit = 200;
    Json page = Json::makeArray();
    const auto& all = items.array;
    for (long long i = offset; i < static_cast<long long>(all.size())
         && static_cast<long long>(page.array.size()) < limit; ++i)
        page.array.push_back(all[static_cast<std::size_t>(i)]);
    const long long next = offset + static_cast<long long>(page.array.size());
    Json out = Json::makeObject();
    out.set("items", std::move(page));
    out.set("total", Json::makeNumber(static_cast<double>(total)));
    out.set("offset", Json::makeNumber(static_cast<double>(offset)));
    if (next < static_cast<long long>(total))
        out.set("nextOffset", Json::makeNumber(static_cast<double>(next)));
    else
        out.set("nextOffset", Json{});
    return out;
}

bool matchesSearch(const std::string& haystack, const std::string& needle)
{
    return needle.empty() || lower(haystack).find(lower(needle)) != std::string::npos;
}

fs::path levelPath(std::string_view text)
{
#ifdef _WIN32
    // Windows arguments arrive as UTF-16 and are handed over as UTF-8.
    if ( !isUtf8PathText(text) )
    {
        fail(kExitUsage, "Level command paths must be valid UTF-8 without NUL bytes");
    }
    return pathFromUtf8(text);
#else
    // A POSIX filename is any byte string. Levels unpacked from old archives
    // often keep Latin-1 or CP437 names; open them by their exact bytes.
    if ( text.find('\0') != std::string_view::npos )
    {
        fail(kExitUsage, "Level command paths must not contain NUL bytes");
    }
    return fs::path(std::string(text));
#endif
}

Json cmdMotsBakeDelta(const std::vector<std::string>& args)
{
    if ( args.size() < 2 || args.size() > 4 )
    {
        fail(kExitUsage, "mots-bake-delta requires day.jkl night.jkl [change-offset [storage-offset]]");
    }
    const auto readOffset = [&](const std::size_t index) {
        if ( index >= args.size() )
        {
            return 0;
        }
        const auto value = sed::text::parseInt<int>(args[index]);
        if ( !value || *value < 0 )
        {
            fail(kExitUsage, "Page offsets must be nonnegative integers");
        }
        return *value;
    };
    const int offset = readOffset(2);
    const int storageOffset = readOffset(3);
    using namespace sed::level;
    SerializedBakeCapture day{}, night{};
    const auto load = [&](const std::string& path, SerializedBakeCapture& capture) {
        // The command name explicitly declares MotS; scalar rows alone cannot.
        const auto source = levelPath(path);
        if ( !sed::text::iequalsAscii(pathToUtf8(source.extension()), ".jkl") )
        {
            fail(kExitUsage, "Only exported MotS .jkl files are supported");
        }
        const auto bytes = readFileBytes(source, 8u * 1024u * 1024u);
        auto report = evaluateDynamicVertexColorsSerialized(bytes, true, &capture);
        if ( report.status != "assessed" )
        {
            fail(kExitInput, report.detail);
        }
        return report;
    };
    const auto a = load(args[0], day);
    const auto b = load(args[1], night);
    if ( day.identityLines != night.identityLines || day.samples.size() != night.samples.size() )
    {
        fail(kExitInput, "Bakes differ outside corner lighting; cannot certify matching surface/corner identities");
    }
    const auto addStorage = [](Json& row, const std::string& key, const SurfaceVertexColorReadiness& state) {
        row.set(key + "Retail", Json::makeString(std::string(vertexRgbStorageName(state.retail))));
        row.set(key + "OpenMots", Json::makeString(std::string(vertexRgbStorageName(state.openMots))));
    };
    Json changes = Json::makeArray();
    Json storageChanges = Json::makeArray();
    int storageChanged = 0;
    int changed = 0;
    int layouts = 0;
    for ( std::size_t s = 0; s < day.samples.size(); ++s )
    {
        const auto& first = a.surfaces[s];
        const auto& last = b.surfaces[s];
        if ( first.cornerCount != last.cornerCount )
        {
            fail(kExitInput, "Bakes have different corner counts");
        }
        const bool layoutChange = first.componentsPerCorner != last.componentsPerCorner;
        layouts += layoutChange ? 1 : 0;
        if ( first.retail != last.retail || first.openMots != last.openMots )
        {
            if ( storageChanged >= storageOffset && storageChanges.array.size() < 128 )
            {
                Json row = Json::makeObject();
                row.set("surface", Json::makeNumber(static_cast<double>(s)));
                addStorage(row, "day", first);
                addStorage(row, "night", last);
                storageChanges.array.push_back(std::move(row));
            }
            ++storageChanged;
        }
        for ( std::size_t c = 0; c < day.samples[s].size(); ++c )
        {
            const auto& from = day.samples[s][c];
            const auto& to = night.samples[s][c];
            if ( !layoutChange && from == to ) continue;
            if ( changed++ < offset || changes.array.size() >= 128 ) continue;
            Json row = Json::makeObject();
            row.set("surface", Json::makeNumber(static_cast<double>(s)));
            row.set("corner", Json::makeNumber(static_cast<double>(c)));
            const auto add = [&](const std::string& key, const SurfaceVertexColorReadiness& state,
                                 const DynamicVertexColorSample& sample) {
                row.set(key + "Layout", Json::makeString(state.layout));
                addStorage(row, key, state);
                Json values = Json::makeArray();
                values.array.push_back(Json::makeNumber(sample.white));
                if ( state.componentsPerCorner == 4 )
                {
                    for ( const float channel : { sample.red, sample.green, sample.blue } )
                        values.array.push_back(Json::makeNumber(channel));
                }
                row.set(key, std::move(values));
            };
            add("day", first, from);
            add("night", last, to);
            changes.array.push_back(std::move(row));
        }
    }
    Json result = Json::makeObject();
    result.set("ok", Json::makeBool(true));
    result.set("daySha256", Json::makeString(a.proposedOutputSha256));
    result.set("nightSha256", Json::makeString(b.proposedOutputSha256));
    result.set("changedCorners", Json::makeNumber(changed));
    result.set("layoutChangedSurfaces", Json::makeNumber(layouts));
    result.set("offset", Json::makeNumber(offset));
    result.set("changes", std::move(changes));
    result.set("storageChangedSurfaces", Json::makeNumber(storageChanged));
    result.set("storageOffset", Json::makeNumber(storageOffset));
    result.set("storageChanges", std::move(storageChanges));
    result.set("scope", Json::makeString(std::string(kDynamicVertexColorScope)));
    return result;
}

struct PickupFields
{
    const sed::TplValue* type{};
    const sed::TplValue* cog{};
};

PickupFields localPickupFields(const std::vector<sed::TplValue>& values)
{
    PickupFields fields;
    for ( const auto& value : values )
    {
        // Each scalar is last-authored-wins, including an explicitly empty value.
        if ( sed::text::iequalsAscii(value.name, "type") )
        {
            fields.type = &value;
        }
        else if ( sed::text::iequalsAscii(value.name, "cog") )
        {
            fields.cog = &value;
        }
    }
    return fields;
}

class PickupTemplateIndex
{
    struct Entry
    {
        const sed::ThingTemplate* source{};
        PickupFields fields;
        std::vector<Entry*> children;
    };
    std::map<std::string, Entry> entries_;
    std::size_t edgesExamined_{};

    void inherit(const sed::TplValue* PickupFields::*field)
    {
        std::vector<Entry*> resolved;
        for ( auto& [name, entry] : entries_ )
        {
            if ( entry.fields.*field )
            {
                resolved.push_back(&entry);
            }
        }
        // Propagate only from known values. A cycle with no declaration and a
        // missing parent both leave a null field. Each child is resolved once.
        for ( std::size_t i = 0; i < resolved.size(); ++i )
        {
            for ( Entry* child : resolved[i]->children )
            {
                ++edgesExamined_;
                if ( !(child->fields.*field) )
                {
                    child->fields.*field = resolved[i]->fields.*field;
                    resolved.push_back(child);
                }
            }
        }
    }

public:
    explicit PickupTemplateIndex(const sed::Level& level)
    {
        for ( const auto& row : level.templates )
        {
            auto [it, inserted] = entries_.try_emplace(sed::text::lowerAscii(row.name));
            if ( inserted )
            {
                it->second.source = &row;
                it->second.fields = localPickupFields(row.values);
            }
        }
        for ( auto& [name, entry] : entries_ )
        {
            const auto parent = sed::text::lowerAscii(entry.source->parent);
            if ( !parent.empty() && parent != "none" )
            {
                if ( auto it = entries_.find(parent); it != entries_.end() )
                {
                    it->second.children.push_back(&entry);
                }
            }
        }
        inherit(&PickupFields::type);
        inherit(&PickupFields::cog);
    }

    PickupFields fieldsFor(const sed::Thing& thing) const
    {
        auto fields = localPickupFields(thing.values);
        const auto& name = thing.templateName.empty() ? thing.name : thing.templateName;
        if ( auto it = entries_.find(sed::text::lowerAscii(name)); it != entries_.end() )
        {
            if ( !fields.type )
            {
                fields.type = it->second.fields.type;
            }
            if ( !fields.cog )
            {
                fields.cog = it->second.fields.cog;
            }
        }
        return fields;
    }

    std::size_t edgesExamined() const { return edgesExamined_; }
};

Json inspectMotsPickupCandidates(const OpenedDocument& doc)
{
    if ( !doc.hasJkSourceFormat || doc.level.kind != sed::ProjectType::JKDF2 || doc.level.header.version != 1 )
    {
        failCoded(kExitRefusal, "motsPickupReviewSource", "Pickup review requires a Version 1 JK .jkl, .jed, .ned or .sed document.");
    }
    constexpr std::size_t limit = 1000;
    Json out = Json::makeObject();
    Json rows = Json::makeArray();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("inspect"));
    out.set("view", Json::makeString("mots-pickups"));
    out.set("inputSha256", Json::makeString(doc.inputSha256));
    out.set("readOnly", Json::makeBool(true));
    out.set("knownTargetTemplateWorldSha256",
        Json::makeString("6ff496d6aa2434fc392da0bf1a160e3f48b312cd54c3da677bf5669ff6cfb681"));
    out.set("scope", Json::makeString("WBW Force pickup candidates only. No mounted target or script bytes verified; not a conversion."));
    std::size_t items = 0;
    std::size_t unresolvedTypes = 0;
    const PickupTemplateIndex templates(doc.level);
    const auto fieldText = [](const sed::TplValue* value)
    {
        return value ? (value->stringValue.empty() ? value->asString() : value->stringValue)
                     : std::string{};
    };
    for ( std::size_t index = 0; index < doc.level.things.size(); ++index )
    {
        const auto& thing = doc.level.things[index];
        const auto fields = templates.fieldsFor(thing);
        const std::string type = fieldText(fields.type);
        if ( type.empty() )
            ++unresolvedTypes;
        if ( !sed::text::iequalsAscii(sed::text::trimView(type), "item") )
            continue;
        if ( ++items > limit )
            continue;
        Json row = Json::makeObject();
        row.set("thing", Json::makeNumber(static_cast<double>(index)));
        row.set("id", Json::makeNumber(thing.id));
        row.set("sourceTemplate", Json::makeString(thing.templateName.empty() ? thing.name : thing.templateName));
        const std::string cog = fieldText(fields.cog);
        const auto cogName = sed::text::trimView(cog);
        row.set("sourceCog", Json::makeString(cog));
        row.set("targetVerified", Json::makeBool(false));
        const bool boost = sed::text::iequalsAscii(cogName, "pow_mana.cog");
        const bool surge = sed::text::iequalsAscii(cogName, "pow_lightside.cog")
            || sed::text::iequalsAscii(cogName, "pow_darkside.cog");
        if ( boost || surge )
        {
            row.set("status", Json::makeString("candidate"));
            row.set("targetTemplate", Json::makeString(boost ? "manaboost" : "darkside"));
            row.set("targetCog", Json::makeString(boost ? "pow_mana.cog" : "pow_darkside.cog"));
            row.set("targetModel", Json::makeString(boost ? "dark.3do" : "mana1.3do"));
        }
        else
        {
            row.set("status", Json::makeString(cogName.empty() ? "unresolvedCog" : "unmapped"));
        }
        rows.array.push_back(std::move(row));
    }
    out.set("placements", std::move(rows));
    out.set("itemCount", Json::makeNumber(static_cast<double>(items)));
    out.set("unknownTypeCount", Json::makeNumber(static_cast<double>(unresolvedTypes)));
    out.set("templateEdgesExamined", Json::makeNumber(static_cast<double>(templates.edgesExamined())));
    out.set("truncated", Json::makeBool(items > limit));
    return out;
}
Json cmdInspect(const std::vector<std::string>& args)
{
    if (args.empty() || args.size() > 2 || (args.size() == 2 && args[1] != "--mots-pickups"))
        fail(kExitUsage, "inspect requires a level path, optionally followed by --mots-pickups");
    const auto path = levelPath(args[0]);
    const bool reviewPickups = args.size() == 2;
    const auto doc = openDocument(path, pathToUtf8, {.requireLevelIdentity = reviewPickups});
    if ( reviewPickups )
        return inspectMotsPickupCandidates(doc);
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("inspect"));
    out.set("inputSha256", Json::makeString(doc.inputSha256));
    out.set("sourceRevision", Json::makeString(doc.sourceRevision));
    out.set("kind", Json::makeNumber(static_cast<double>(static_cast<int>(doc.level.kind))));
    Json counts = Json::makeObject();
    counts.set("sectors", Json::makeNumber(static_cast<double>(doc.level.sectors.size())));
    counts.set("things", Json::makeNumber(static_cast<double>(doc.level.things.size())));
    counts.set("cogs", Json::makeNumber(static_cast<double>(doc.level.cogs.size())));
    counts.set("lights", Json::makeNumber(static_cast<double>(doc.level.lights.size())));
    counts.set("templates", Json::makeNumber(static_cast<double>(doc.level.templates.size())));
    counts.set("materials", Json::makeNumber(static_cast<double>(doc.level.materials.size())));
    counts.set("colormaps", Json::makeNumber(static_cast<double>(doc.level.colormaps.size())));
    out.set("counts", std::move(counts));
    out.set("gravity", Json::makeNumber(doc.level.header.gravity));
    return out;
}

Json cmdQuery(const std::vector<std::string>& args)
{
    if (args.size() != 2 && (args.size() != 4 || args[2] != "--runtime-profile"))
        fail(kExitUsage, "query requires <level> <request.json|-> [--runtime-profile retail|openjedaii|openjkdf2-mots-fixes|jkweb]");
    Json request = readRequestFile(levelPath(args[1]));
    if (!request.isObject()) fail(kExitUsage, "query request must be a JSON object");
    const Json* coll = request.find("collection");
    if (!coll || coll->type != Json::Type::String) fail(kExitUsage, "query requires 'collection'");
    if (args.size() == 4)
    {
        if (const auto* previous = request.find("runtimeProfile");
            previous && (previous->type != Json::Type::String || previous->str != args[3]))
            fail(kExitUsage, "Conflicting runtimeProfile and --runtime-profile");
        request.set("runtimeProfile", Json::makeString(args[3]));
    }
    const bool jkWeb = queryTargetsJkWeb(request);
    const auto doc = openDocument(levelPath(args[0]), pathToUtf8,
        {.preserveDuplicateTemplates = coll->str == "thingModelSector",
         .allowJkWebArchLabels = jkWeb});
    checkRevision(doc, request);
    if (coll->str == "thingModelSector")
    {
        checkSchemaVersion(request);
        for (const auto& [key, unused] : request.object)
            if (key != "collection" && key != "schemaVersion" && key != "sourceRevision"
                && key != "inputSha256" && key != "thing" && key != "resourceArchives")
                fail(kExitUsage, "unknown thingModelSector field: " + key);
        const auto thing = requiredInt(request, "thing", "thingModelSector");
        if (thing < 0 || static_cast<std::size_t>(thing) >= doc.level.things.size())
            fail(kExitUsage, "thingModelSector requires a valid Thing index");
        if (doc.level.kind != sed::ProjectType::JKDF2 && doc.level.kind != sed::ProjectType::MOTS)
            fail(kExitUsage, "thingModelSector requires a JK or MotS level");
        auto out = queryThingModelSector(doc.level, static_cast<std::size_t>(thing), exportResourceLocator(request, doc.level.kind, true));
        out.set("inputSha256", Json::makeString(doc.inputSha256));
        out.set("sourceRevision", Json::makeString(doc.sourceRevision));
        return out;
    }
    if ( auto detailed = queryRecordDetails(doc.level, request) )
    {
        detailed->set("inputSha256", Json::makeString(doc.inputSha256));
        detailed->set("sourceRevision", Json::makeString(doc.sourceRevision));
        return *detailed;
    }
    if ( coll->str == "surfaces" || coll->str == "vertices" || coll->str == "portalRoutes" || coll->str == "progressionRoutes" )
    {
        Json out;
        if ( coll->str == "progressionRoutes" ) out = queryProgressionRoutes(doc.level, request);
        else if ( coll->str == "portalRoutes" ) out = queryPortalRoutes(doc.level, request);
        else out = queryGeometryDetails(doc.level, request);
        out.set("inputSha256", Json::makeString(doc.inputSha256));
        out.set("sourceRevision", Json::makeString(doc.sourceRevision));
        return out;
    }
    std::string search;
    if (const Json* s = request.find("search"))
    {
        if (s->type != Json::Type::String) fail(kExitUsage, "search must be a string");
        search = s->str;
    }
    Json items = Json::makeArray();
    const auto& level = doc.level;
    auto row = [](std::initializer_list<std::pair<std::string, Json>> fields) {
        Json o = Json::makeObject();
        for (auto& f : fields) o.set(f.first, std::move(f.second));
        return o;
    };
    if (coll->str == "summary")
    {
        Json s = Json::makeObject();
        s.set("sectors", Json::makeNumber(static_cast<double>(level.sectors.size())));
        s.set("things", Json::makeNumber(static_cast<double>(level.things.size())));
        s.set("cogs", Json::makeNumber(static_cast<double>(level.cogs.size())));
        s.set("lights", Json::makeNumber(static_cast<double>(level.lights.size())));
        s.set("gravity", Json::makeNumber(level.header.gravity));
        s.set("inputSha256", Json::makeString(doc.inputSha256));
        s.set("sourceRevision", Json::makeString(doc.sourceRevision));
        items.array.push_back(std::move(s));
    }
    else if (coll->str == "things")
    {
        for (std::size_t i = 0; i < level.things.size(); ++i)
        {
            const auto& t = level.things[i];
            if (!matchesSearch(t.name, search) && !matchesSearch(t.templateName, search)) continue;
            items.array.push_back(describeThingDetails(level, i));
        }
    }
    else if (coll->str == "lights")
    {
        for (std::size_t i = 0; i < level.lights.size(); ++i)
        {
            items.array.push_back(describeLightDetails(level, i));
        }
    }
    else if (coll->str == "materials" || coll->str == "colormaps")
    {
        const auto& table = coll->str == "materials" ? level.materials : level.colormaps;
        for (std::size_t i = 0; i < table.size(); ++i)
        {
            if (!matchesSearch(table[i], search)) continue;
            items.array.push_back(row({
                { "index", Json::makeNumber(static_cast<double>(i)) },
                { "name", Json::makeString(table[i]) },
            }));
        }
    }
    else if (coll->str == "adjoinHops")
    {
        const Json* seedsJson = request.find("seedSectors");
        if (!seedsJson || seedsJson->type != Json::Type::Array || seedsJson->array.empty())
            fail(kExitUsage, "query adjoinHops requires a non-empty 'seedSectors' array");
        std::vector<std::int32_t> seeds;
        for (const Json& v : seedsJson->array)
        {
            if (v.type != Json::Type::Number || std::floor(v.number) != v.number
                || v.number < 0 || v.number >= static_cast<double>(level.sectors.size()))
                fail(kExitUsage, "adjoinHops seedSectors entries must be valid sector indices");
            seeds.push_back(static_cast<std::int32_t>(v.number));
        }
        std::int32_t maxHops = 1;
        if (const Json* h = request.find("maxHops"))
        {
            if (h->type != Json::Type::Number || std::floor(h->number) != h->number || h->number < 0 || h->number > 64)
                fail(kExitUsage, "adjoinHops maxHops must be an integer 0..64");
            maxHops = static_cast<std::int32_t>(h->number);
        }
        for (const std::int32_t s : sed::level::levelCollectAdjoinHopSectors(level, seeds, maxHops))
            items.array.push_back(Json::makeNumber(static_cast<double>(s)));
    }
    else if (coll->str == "selectionSets")
    {
        for (const auto& set : level.selectionSets)
        {
            if (!matchesSearch(set.name, search)) continue;
            Json sectors = Json::makeArray();
            for (const auto s : set.sectors) sectors.array.push_back(Json::makeNumber(static_cast<double>(s)));
            Json surfaces = Json::makeArray();
            for (const auto& f : set.surfaces)
            {
                Json p = Json::makeArray();
                p.array = { Json::makeNumber(static_cast<double>(f.sector)), Json::makeNumber(static_cast<double>(f.surface)) };
                surfaces.array.push_back(std::move(p));
            }
            Json things = Json::makeArray();
            for (const auto t : set.things) things.array.push_back(Json::makeNumber(static_cast<double>(t)));
            Json lights = Json::makeArray();
            for (const auto l : set.lights) lights.array.push_back(Json::makeNumber(static_cast<double>(l)));
            items.array.push_back(row({
                { "name", Json::makeString(set.name) },
                { "sectors", std::move(sectors) },
                { "surfaces", std::move(surfaces) },
                { "things", std::move(things) },
                { "lights", std::move(lights) },
            }));
        }
    }
    else if (coll->str == "linkedPrefabs")
    {
        for (const auto& def : level.linkedPrefabDefinitions)
        {
            if (!matchesSearch(def.name, search) && !matchesSearch(def.id, search)) continue;
            Json instances = Json::makeArray();
            for (const auto& inst : level.linkedPrefabInstances)
            {
                if (inst.definitionId != def.id) continue;
                Json sids = Json::makeArray();
                for (const auto s : inst.sectorIds) sids.array.push_back(Json::makeNumber(static_cast<double>(s)));
                Json instObj = Json::makeObject();
                instObj.set("instanceId", Json::makeString(inst.instanceId));
                instObj.set("sectorIds", std::move(sids));
                instances.array.push_back(std::move(instObj));
            }
            Json defObj = Json::makeObject();
            defObj.set("id", Json::makeString(def.id));
            defObj.set("name", Json::makeString(def.name));
            defObj.set("contentSha256Hex", Json::makeString(def.contentSha256Hex));
            defObj.set("instances", std::move(instances));
            items.array.push_back(std::move(defObj));
        }
    }
    else if (coll->str == "logicalCogBindings")
    {
        for (const auto& b : level.cogLogicalBindings)
        {
            const char* policy = b.policy == sed::CogSplitPolicy::Protect ? "protect"
                : b.policy == sed::CogSplitPolicy::FanOut ? "fanOut"
                : b.policy == sed::CogSplitPolicy::RouterProxy ? "routerProxy"
                : b.policy == sed::CogSplitPolicy::PrimaryOnly ? "primaryOnly" : "auto";
            Json bObj = Json::makeObject();
            bObj.set("cogId", Json::makeNumber(static_cast<double>(b.cogId)));
            bObj.set("parameterIndex", Json::makeNumber(static_cast<double>(b.parameterIndex)));
            bObj.set("logicalId", Json::makeNumber(static_cast<double>(b.logicalId)));
            bObj.set("policy", Json::makeString(policy));
            items.array.push_back(std::move(bObj));
        }
    }
    else if (coll->str == "emissiveOverrides")
    {
        for (const auto& e : level.emissiveMaterialOverrides)
        {
            if (!matchesSearch(e.material, search)) continue;
            Json rgb = Json::makeArray();
            rgb.array.push_back(Json::makeNumber(e.emission.r));
            rgb.array.push_back(Json::makeNumber(e.emission.g));
            rgb.array.push_back(Json::makeNumber(e.emission.b));
            Json eObj = Json::makeObject();
            eObj.set("material", Json::makeString(e.material));
            eObj.set("enabled", Json::makeBool(e.enabled));
            eObj.set("rgb", std::move(rgb));
            eObj.set("intensity", Json::makeNumber(e.intensity));
            eObj.set("range", Json::makeNumber(e.range));
            items.array.push_back(std::move(eObj));
        }
    }
    else if (coll->str == "lightingAdjustments")
    {
        for (const auto& a : level.lightingAdjustments)
        {
            Json rgb = Json::makeArray();
            rgb.array.push_back(Json::makeNumber(a.delta.r));
            rgb.array.push_back(Json::makeNumber(a.delta.g));
            rgb.array.push_back(Json::makeNumber(a.delta.b));
            Json aObj = Json::makeObject();
            aObj.set("sector", Json::makeNumber(static_cast<double>(a.sector)));
            aObj.set("surface", Json::makeNumber(static_cast<double>(a.surface)));
            aObj.set("corner", Json::makeNumber(static_cast<double>(a.corner)));
            aObj.set("rgb", std::move(rgb));
            aObj.set("override", Json::makeBool(a.overrideMode));
            items.array.push_back(std::move(aObj));
        }
    }
    else if (coll->str == "fallDamage")
    {
        // What a drop costs a player in this level, by the engine's own landing rule and free-fall
        // step, with the level's gravity and the player template's airdrag and health.
        if (level.kind != sed::ProjectType::JKDF2 && level.kind != sed::ProjectType::MOTS)
            fail(kExitUsage, "fallDamage requires a JK or MotS level");
        std::string templateName;
        if (const Json* t = request.find("template"))
        {
            if (t->type != Json::Type::String || t->str.empty()) fail(kExitUsage, "fallDamage 'template' must be a template name");
            templateName = t->str;
        }
        else
        {
            for (const auto& thing : level.things)
            {
                const auto* type = sed::level::thingFindValue(level, thing, "type");
                const std::string typeText = type ? (type->stringValue.empty() ? type->asString() : type->stringValue) : std::string{};
                if (sed::text::iequalsAscii(typeText, "player")) { templateName = thing.templateName; break; }
            }
            if (templateName.empty()) templateName = "walkplayer";
        }
        sed::Thing probe;
        probe.templateName = templateName;
        const bool known = std::any_of(level.templates.begin(), level.templates.end(),
            [&](const sed::ThingTemplate& tpl) { return sed::text::iequalsAscii(tpl.name, templateName); });
        if (request.find("template") && !known) fail(kExitUsage, "fallDamage template '" + templateName + "' is not defined in this level");
        const auto templateNumber = [&](const char* key, const double fallback)
        {
            const auto* value = known ? sed::level::thingFindValue(level, probe, key) : nullptr;
            if (!value) return fallback;
            const std::string text = value->stringValue.empty() ? value->asString() : value->stringValue;
            char* end = nullptr;
            const double parsed = std::strtod(text.c_str(), &end);
            return end != text.c_str() && std::isfinite(parsed) ? parsed : fallback;
        };
        sed::level::FallParameters fall{};
        fall.gravity = level.header.gravity > 0.0 ? level.header.gravity : 4.0;
        fall.airDrag = templateNumber("airdrag", 0.5);
        const double health = templateNumber("health", 100.0);
        std::vector<double> heights;
        if (const Json* list = request.find("heights"))
        {
            if (list->type != Json::Type::Array || list->array.size() > 64) fail(kExitUsage, "fallDamage 'heights' must list at most 64 numbers");
            for (const Json& h : list->array)
            {
                if (h.type != Json::Type::Number || !(h.number > 0.0) || h.number > 100000.0)
                    fail(kExitUsage, "fallDamage heights must be numbers above 0, at most 100000");
                heights.push_back(h.number);
            }
        }
        const auto base = [&](const char* kind)
        {
            Json r = Json::makeObject();
            r.set("kind", Json::makeString(kind));
            r.set("template", Json::makeString(templateName));
            r.set("templateDefined", Json::makeBool(known));
            r.set("gravity", Json::makeNumber(fall.gravity));
            r.set("airDrag", Json::makeNumber(fall.airDrag));
            r.set("health", Json::makeNumber(health));
            return r;
        };
        // The two heights a designer asks for first: the highest free drop, and the drop that kills.
        for (const auto& [kind, damage] : { std::pair<const char*, double>{ "firstDamage", 1.0000001 },
                                            std::pair<const char*, double>{ "lethal", health } })
        {
            Json r = base(kind);
            if (const auto height = sed::level::fallHeightForDamage(damage, fall))
            {
                const double speed = sed::level::fallImpactSpeed(*height, fall);
                r.set("height", Json::makeNumber(*height));
                r.set("impactSpeed", Json::makeNumber(speed));
                r.set("damage", Json::makeNumber(sed::level::fallDamageAtSpeed(speed)));
            }
            else
            {
                r.set("height", Json{});
                r.set("note", Json::makeString("No fall in this gravity gets that fast: air drag holds a falling Thing under gravity / airDrag."));
            }
            items.array.push_back(std::move(r));
        }
        for (const double height : heights)
        {
            Json r = base("drop");
            const double speed = sed::level::fallImpactSpeed(height, fall);
            const double damage = sed::level::fallDamageAtSpeed(speed);
            r.set("height", Json::makeNumber(height));
            r.set("impactSpeed", Json::makeNumber(speed));
            r.set("damage", Json::makeNumber(damage));
            r.set("healthLeft", Json::makeNumber(std::max(0.0, health - damage)));
            r.set("lethal", Json::makeBool(damage >= health));
            items.array.push_back(std::move(r));
        }
    }
    else fail(kExitUsage, "unknown query collection '" + coll->str + "'");

    Json out = paginate(items, request, items.array.size());
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("query"));
    out.set("inputSha256", Json::makeString(doc.inputSha256));
    out.set("sourceRevision", Json::makeString(doc.sourceRevision));
    return out;
}

sed::TVector pointField(const Json& obj, const char* key)
{
    const Json* v = obj.find(key);
    if (!v || v->type != Json::Type::Array || v->array.size() != 3)
        fail(kExitUsage, std::string("'") + key + "' must be an [x, y, z] array");
    for (const Json& component : v->array)
        if (component.type != Json::Type::Number)
            fail(kExitUsage, std::string("'") + key + "' components must be numbers");
    return sed::TVector{ v->array[0].number, v->array[1].number, v->array[2].number };
}

Json targetJson(const sed::level::SelectionTarget& target)
{
    Json out = Json::makeObject();
    out.set("kind", Json::makeString(std::string(
        sed::level::selectionTargetKindName(target.kind))));
    if (target.sector >= 0)
        out.set("sector", Json::makeNumber(static_cast<double>(target.sector)));
    if (target.surface >= 0)
        out.set("surface", Json::makeNumber(static_cast<double>(target.surface)));
    if (target.vertex >= 0)
        out.set("vertex", Json::makeNumber(static_cast<double>(target.vertex)));
    if (target.thing >= 0)
        out.set("thing", Json::makeNumber(static_cast<double>(target.thing)));
    return out;
}

// Geometry-bound spatial selection (F-07). Minting is read-only: `none`
// and `ambiguous` succeed with a null token. Replaying a token against a
// changed document reports the stale code with exit 4, never a re-match.
Json cmdSelect(const std::vector<std::string>& args)
{
    if (args.size() < 2) fail(kExitUsage, "select requires <level> <request.json|->");
    const auto doc = openDocument(levelPath(args[0]), pathToUtf8);
    const Json request = readRequestFile(levelPath(args[1]));
    if (!request.isObject()) fail(kExitUsage, "select request must be a JSON object");
    checkRevision(doc, request);
    const sed::level::SelectionContext context{ doc.inputSha256, doc.sourceRevision };

    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("select"));
    out.set("inputSha256", Json::makeString(doc.inputSha256));
    out.set("sourceRevision", Json::makeString(doc.sourceRevision));

    if (const Json* token = request.find("resolve"))
    {
        if (token->type != Json::Type::String) fail(kExitUsage, "resolve must be a token string");
        const auto resolution = sed::level::resolveSelectionToken(doc.level, context, token->str);
        if (resolution.status == sed::level::SelectionTokenStatus::malformed)
            fail(kExitUsage, std::string(sed::level::kMalformedSelectionTokenCode)
                + ": selection token cannot be read");
        if (resolution.status == sed::level::SelectionTokenStatus::stale)
            fail(kExitConflict, std::string(sed::level::kStaleSelectionTokenCode)
                + ": selection token no longer matches this document");
        out.set("resolved", Json::makeBool(true));
        out.set("target", targetJson(resolution.target));
        return out;
    }

    const Json* target = request.find("target");
    if (!target || target->type != Json::Type::String)
        fail(kExitUsage, "select requires 'target' (or 'resolve')");
    const sed::TVector point = pointField(request, "point");
    sed::level::SpatialSelection selection;
    if (target->str == "sector")
        selection = sed::level::selectSectorAtPoint(doc.level, context, point);
    else if (target->str == "surface")
        selection = sed::level::selectSurfaceByPointAndDirection(
            doc.level, context, point, pointField(request, "direction"));
    else if (target->str == "vertex")
        selection = sed::level::selectVertexAtPoint(doc.level, context, point);
    else if (target->str == "thing")
        selection = sed::level::selectThingAtPoint(doc.level, context, point);
    else
        fail(kExitUsage, "unknown select target '" + target->str + "'");

    out.set("match", Json::makeString(std::string(
        sed::level::spatialMatchName(selection.match))));
    out.set("candidates", Json::makeNumber(static_cast<double>(selection.candidateCount)));
    if (selection.token)
        out.set("token", Json::makeString(selection.token->text));
    else
        out.set("token", Json{});
    if (selection.match == sed::level::SpatialMatch::unique)
        out.set("target", targetJson(selection.target));
    else
        out.set("target", Json{});
    if (selection.match == sed::level::SpatialMatch::cannotClassify)
    {
        out.set("code", Json::makeString(selection.code));
        out.set("error", Json::makeString(selection.diagnostic));
    }
    return out;
}

// The export dependency scan shared by plan/apply and the standalone COG
// commands. The writer can only declare the SOUNDS, MATERIALS, KEYFRAMES and
// COG capacities a level needs when it can read what its models, puppets,
// sound classes and scripts pull in. A JKL written without that scan
// declares too little room and the game fails while loading the player's own
// resources, so the scan runs by default for every JKL/NDY output (JKL, NDY,
// JED or NED input) whose request has patch-root resourceArchives.
// `resolveExportDependencies: false` keeps the document-only counts for
// callers that need the earlier bytes. Archives given on one operation are
// that operation's own and do not enable the scan.
struct ExportScanSetup
{
    bool resolve{};
    bool explicitChoice{};
    bool operationArchivesOnly{};
    std::optional<sed::assets::ResourceLocator> resources{};
    std::shared_ptr<const LoadedTemplateSource> templates{};
    sed::assets::JklExportBufferReport buffers{};
    std::vector<std::string> warnings{};
    bool warningsTruncated{};

    ExportScanSetup() = default;
    ExportScanSetup(const ExportScanSetup&) = delete;
    ExportScanSetup& operator=(const ExportScanSetup&) = delete;

    ExportDependencyScan scan()
    {
        return ExportDependencyScan{ resources ? &*resources : nullptr, templates ? &templates->database : nullptr,
            &buffers, &warnings, &warningsTruncated };
    }
};

void prepareExportScan(const OpenedDocument& doc, const Json& request, ExportScanSetup& setup)
{
    const Json* exportArchives = request.find("resourceArchives");
    const bool hasExportArchives = exportArchives && exportArchives->type == Json::Type::Array
        && !exportArchives->array.empty();
    setup.resolve = !doc.isSed && hasExportArchives;
    if (const Json* flag = request.find("resolveExportDependencies"))
    {
        if (flag->type != Json::Type::Bool)
            fail(kExitUsage, "resolveExportDependencies must be a boolean");
        setup.resolve = flag->boolean;
        setup.explicitChoice = true;
    }
    if (setup.resolve && doc.isSed)
        fail(kExitUsage, "resolveExportDependencies applies to JKL and NDY output only; a native .sed document "
                         "stores no export capacities");
    if (!hasExportArchives)
    {
        if (const Json* ops = request.find("operations"); ops && ops->type == Json::Type::Array)
            setup.operationArchivesOnly = std::any_of(ops->array.begin(), ops->array.end(),
                [](const Json& op) { return op.isObject() && op.find("resourceArchives") != nullptr; });
    }
    if (!setup.resolve) return;
    setup.resources = exportResourceLocator(request, doc.level.kind);
    // A patch-root templateSource is the master template file. With it the
    // writer emits the static templates every level carries and resolves
    // templates that only scripts name, as the editor does on save.
    if (const Json* source = request.find("templateSource"))
        setup.templates = loadTemplateSource(*source);
}

// Declared runtime capacities of the exact output bytes. A scan that was
// not requested, or that could not read a named resource, is never
// presented as a complete one.
void setExportBuffersReceipt(Json& out, const ExportScanSetup& setup)
{
    Json buffers = Json::makeObject();
    buffers.set("dependencyScan", Json::makeString(!setup.resolve
        ? (setup.explicitChoice ? "disabled" : "not-requested")
        : setup.buffers.dependencyScanComplete ? "complete" : "incomplete"));
    if (!setup.resolve)
        buffers.set("note", Json::makeString(std::string(
            "Capacities count only what the document names. Supply patch-root resourceArchives (and the master "
            "templateSource) so the writer can count what models, puppets, sound classes and scripts load; a "
            "level exported without that scan can fail to load in the game.")
            + (setup.operationArchivesOnly
                ? " Archives given on a single operation serve that operation only and do not enable the scan."
                : "")));
    else if (!setup.templates)
        buffers.set("templateNote", Json::makeString(
            "No templateSource was given: static templates and templates that only scripts name are not "
            "written, and a stock level reports missing templates. Give the master template file "
            "(templateSource) for a complete scan."));
    if (setup.templates)
        buffers.set("templateSourceSha256", Json::makeString(setup.templates->sha256));
    const auto usage = [&buffers](const char* name, const sed::assets::JklExportBufferUsage& value)
    {
        Json row = Json::makeObject();
        row.set("collected", Json::makeNumber(static_cast<double>(value.collected)));
        row.set("additional", Json::makeNumber(static_cast<double>(value.additional)));
        row.set("total", Json::makeNumber(static_cast<double>(value.total)));
        buffers.set(name, std::move(row));
    };
    const sed::assets::JklExportBufferReport& report = setup.buffers;
    usage("sounds", report.sounds);
    usage("materials", report.materials);
    usage("aiClasses", report.aiClasses);
    usage("models", report.models);
    usage("sprites", report.sprites);
    usage("keyframes", report.keyframes);
    usage("puppets", report.puppets);
    usage("soundClasses", report.soundClasses);
    usage("cogScripts", report.cogScripts);
    usage("cogs", report.cogs);
    usage("templates", report.templates);
    usage("things", report.things);
    if (setup.resolve)
    {
        Json warnings = Json::makeArray();
        for (const std::string& warning : setup.warnings)
            warnings.array.push_back(Json::makeString(warning));
        buffers.set("warnings", std::move(warnings));
        buffers.set("warningsTruncated", Json::makeBool(setup.warningsTruncated));
    }
    out.set("exportBuffers", std::move(buffers));
}

// A patch consisting entirely of edits to lights or stored lighting has no
// reason to discard dormant authored templates. Keep other export modes and
// mixed operations on their established dependency-filtered path.
bool isLightingOnlyPatch(const Json& operations)
{
    static constexpr std::string_view names[] = {
        "bakeLighting", "addLight", "setLight", "setLightRgb", "deleteLights",
        "translateLights", "rotateLights", "mirrorLights", "placeLightArray",
        "placeSectorLights", "setVertexLight", "setSectorAmbient"
    };
    return std::ranges::all_of(operations.array, [](const Json& op)
    {
        const auto& name = op.object.at("op").str;
        if ( name == "setSectorProperties" || name == "setSurfaceProperties" )
        {
            // applyOperations already validated the selector and values. Limit
            // this exception to lighting fields, including when a value is zero.
            return std::ranges::all_of(op.object, [](const auto& property)
            {
                const auto& field = property.first;
                return field == "op" || field == "sectors" || field == "surfaces"
                    || field == "extraLight" || field == "tint";
            });
        }
        return std::ranges::find(names, name) != std::end(names);
    });
}

OpenedDocument openPatchDocument(const fs::path& inputPath, const fs::path& requestPath, Json& request)
{
    // Capture the source before a streamed request can mutate or remove it.
    const std::string bytes = readFileBytes(inputPath);
    request = readRequestFile(requestPath);
    if (!request.isObject()) fail(kExitUsage, "patch request must be a JSON object");
    DocumentReadOptions read;
    if ( const auto* operations = request.find("operations") )
    {
        for ( const Json& operation : operations->array )
        {
            const auto* name = operation.find("op");
            if ( !name ) continue;
            if ( name->str == "makeMotsGeometryCopy" ) read.requireLevelIdentity = true;
            if ( name->str == "addThing" && operation.find("propIntent") ) read.preserveDuplicateTemplates = true;
        }
    }
    return openDocumentBytes(inputPath, bytes, pathToUtf8, read);
}

// What a level carries that only a .sed project can store: one row per kind with its count.
Json projectMetadataNotInOutput(const sed::Level& level)
{
    Json rows = Json::makeArray();
    const auto row = [&rows](const char* kind, const std::size_t count)
    {
        if ( count == 0 ) return;
        Json entry = Json::makeObject();
        entry.set("kind", Json::makeString(kind));
        entry.set("count", Json::makeNumber(static_cast<double>(count)));
        rows.array.push_back(std::move(entry));
    };
    row("spotlights", static_cast<std::size_t>(std::count_if(level.lights.begin(), level.lights.end(),
        [](const sed::SedLight& light) { return light.spotDirection.has_value(); })));
    row("lightingAdjustments", level.lightingAdjustments.size());
    row("emissiveOverrides", level.emissiveMaterialOverrides.size());
    row("extendedRgbLightingForJk", level.extendedRgbLightingForJk ? 1u : 0u);
    row("selectionSets", level.selectionSets.size());
    row("linkedPrefabDefinitions", level.linkedPrefabDefinitions.size());
    row("linkedPrefabInstances", level.linkedPrefabInstances.size());
    row("cogLogicalBindings", level.cogLogicalBindings.size());
    std::size_t flagged = 0;
    for ( const sed::Sector& sector : level.sectors ) flagged += sector.editorFlags != 0 ? 1u : 0u;
    for ( const sed::Thing& thing : level.things ) flagged += thing.editorFlags != 0 ? 1u : 0u;
    row("editorFlags", flagged);
    return rows;
}

Json planOrApply(const std::vector<std::string>& args, bool isApply)
{
    if (args.size() < (isApply ? 3u : 2u))
        fail(kExitUsage, isApply ? "apply requires <level> <patch.json|-> <new-output>"
                                 : "plan requires <level> <patch.json|->");
    const fs::path inputPath = levelPath(args[0]);
    Json request;
    const auto doc = openPatchDocument(inputPath, levelPath(args[1]), request);
    if (const Json* v = request.find("schemaVersion"))
    {
        if (v->type != Json::Type::Number || v->number != 1)
            fail(kExitUsage, "unsupported schemaVersion (expected 1)");
    }
    checkRevision(doc, request);
    Json bakeReports = Json::makeArray();
    Json templateReports = Json::makeArray();
    Json seamReports = Json::makeArray();
    Json connectReports = Json::makeArray();
    Json stairReports = Json::makeArray();
    Json deleteReports = Json::makeArray();
    Json carveReports = Json::makeArray();
    Json mirrorReports = Json::makeArray();
    Json editReports = Json::makeArray();
    ReceiverPatchState receivers;
    const sed::Level edited = applyOperations(doc, request, bakeReports, templateReports, seamReports,
        connectReports, stairReports, deleteReports, carveReports, mirrorReports, editReports, receivers);
    // outputFormat "jed" writes the edited level as JED (JK and MotS, from a
    // JKL or JED input); "jkl" or omitted keeps the engine text format, and a
    // native .sed stays native (convert changes a document's format).
    bool writeJed = false;
    if (const Json* format = request.find("outputFormat"))
    {
        if (format->type != Json::Type::String || (format->str != "jkl" && format->str != "jed"))
            fail(kExitUsage, "outputFormat must be \"jkl\" or \"jed\"");
        writeJed = format->str == "jed";
        if (doc.isSed)
            failCoded(kExitRefusal, "outputFormatMismatch",
                "A native .sed document is written as .sed; use convert for a format change");
        if (format->str == "jkl" && doc.level.kind == sed::ProjectType::IJIM)
            failCoded(kExitRefusal, "outputFormatMismatch", "IJIM levels are written as .ndy");
        if (writeJed)
        {
            if (const Json* flag = request.find("resolveExportDependencies"); flag && flag->type == Json::Type::Bool && flag->boolean)
                fail(kExitUsage, "resolveExportDependencies applies to JKL and NDY output; JED stores no export capacities");
        }
    }
    ExportScanSetup exportScan;
    if (!writeJed) prepareExportScan(doc, request, exportScan);
    ExportDependencyScan scan = exportScan.scan();
    // Without a dependency scan nothing can tell which unplaced templates the level's scripts create
    // during play (weapon bolts, explosions, splashes): Lily's texture-pass export of Lumen kept 54 of
    // its 140 and the game would have lost the rest. So an unscanned export keeps every authored
    // template unless the request asks for the old filter with dropUnplacedTemplates.
    bool dropUnplaced = false;
    if (const Json* flag = request.find("dropUnplacedTemplates"))
    {
        if (flag->type != Json::Type::Bool)
            fail(kExitUsage, "dropUnplacedTemplates must be a boolean");
        dropUnplaced = flag->boolean;
    }
    scan.preserveDocumentTemplates = isLightingOnlyPatch(*request.find("operations"))
        || (!exportScan.resolve && !dropUnplaced);
    sed::Level persisted;
    Json jedLosses = Json::makeArray();
    const std::string output = writeJed ? buildJedOutput(edited, &persisted, &jedLosses) : buildOutput(doc, edited, &scan, &persisted);
    verifyReceiverOutput(receivers, edited, persisted, editReports);
    if ( doc.level.kind == sed::ProjectType::JKDF2 && edited.kind == sed::ProjectType::MOTS &&
         (persisted.kind != sed::ProjectType::MOTS || !persisted.templates.empty()) )
    {
        failCoded(kExitRefusal, "motsGeometryCopyOutput",
            "The reopened geometry copy must be MotS and contain no templates. Check the export template source.");
    }
    const std::string outputSha = sha256Hex(output);
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString(isApply ? "apply" : "plan"));
    out.set("inputSha256", Json::makeString(doc.inputSha256));
    out.set("sourceRevision", Json::makeString(doc.sourceRevision));
    out.set("outputSha256", Json::makeString(outputSha));
    out.set("semanticPreview", buildSemanticPreview(doc.level, edited, persisted,
        doc.inputSha256, outputSha));
    appendMissionPlacementReview(out, doc.level, persisted);
    if ( !bakeReports.array.empty() ) out.set("bakeLightingReports", std::move(bakeReports));
    if ( !templateReports.array.empty() ) out.set("templateImportReports", std::move(templateReports));
    if ( !seamReports.array.empty() ) out.set("seamConformReports", std::move(seamReports));
    if ( !connectReports.array.empty() ) out.set("connectSurfacesReports", std::move(connectReports));
    if ( !deleteReports.array.empty() ) out.set("deleteSectorsReports", std::move(deleteReports));
    if ( !carveReports.array.empty() ) out.set("carveSurfaceRectReports", std::move(carveReports));
    if ( !mirrorReports.array.empty() ) out.set("mirrorFloorReports", std::move(mirrorReports));
    if ( !editReports.array.empty() ) out.set("editReports", std::move(editReports));
    if ( !stairReports.array.empty() )
    {
        out.set("stairWalkabilityReports", std::move(stairReports));
    }
    if (writeJed)
    {
        out.set("outputFormat", Json::makeString("jed"));
        out.set("jedLosses", jedLosses);
    }
    if (!doc.isSed && !writeJed)
    {
        setExportBuffersReceipt(out, exportScan);
        // A JKL has no place for RED's project metadata. An operation that stores some still
        // reports success, and a bake later in the same patch does use a spotlight or an emissive
        // override, but nothing of it is in the file this plan writes. Name the loss so it is
        // never silent.
        if ( Json dropped = projectMetadataNotInOutput(edited); !dropped.array.empty() )
        {
            Json loss = Json::makeObject();
            loss.set("kinds", std::move(dropped));
            loss.set("note", Json::makeString(
                "This level is a JKL, which cannot store these. They took part in this patch and are not in its "
                "output. To keep them between patches, convert the level to a .sed project and patch that."));
            out.set("projectMetadataDropped", std::move(loss));
        }
        // A patch that is not lighting-only writes just the templates its dependency scan can
        // reach. Without the scan, that drops templates an earlier scanned export added for what
        // item and weapon scripts create. Name the loss so it is never silent.
        {
            std::unordered_set<std::string> kept;
            for ( const auto& tpl : persisted.templates ) kept.insert(lower(tpl.name));
            Json names = Json::makeArray();
            std::size_t dropped = 0;
            for ( const auto& tpl : edited.templates )
            {
                if ( kept.contains(lower(tpl.name)) ) continue;
                if ( ++dropped <= 16 ) names.array.push_back(Json::makeString(tpl.name));
            }
            if ( dropped != 0 )
            {
                Json loss = Json::makeObject();
                loss.set("count", Json::makeNumber(static_cast<double>(dropped)));
                loss.set("names", std::move(names));
                loss.set("namesTruncated", Json::makeBool(dropped > 16));
                loss.set("note", Json::makeString(exportScan.resolve
                    ? "The dependency scan found no use for these document templates, so the output omits them."
                    : "The output omits these document templates because the request set dropUnplacedTemplates, "
                      "nothing placed names them and no dependency scan ran. If scripts create them, supply "
                      "patch-root resourceArchives and the master templateSource so the scan keeps them."));
                if ( Json* buffers = out.object.contains("exportBuffers") ? &out.object["exportBuffers"] : nullptr )
                {
                    buffers->set("droppedTemplates", std::move(loss));
                }
            }
        }
        // F-13: assess the exact bytes this plan would write, so the
        // aggregate stays bound to outputSha256. Read-only; no edits.
        const auto colors = sed::level::evaluateDynamicVertexColorsSerialized(
            output, edited.kind == sed::ProjectType::MOTS);
        Json summary = Json::makeObject();
        summary.set("status", Json::makeString(colors.status));
        summary.set("proposedOutputSha256", Json::makeString(colors.proposedOutputSha256));
        summary.set("surfaces", Json::makeNumber(static_cast<double>(colors.surfaces.size())));
        summary.set("ready", Json::makeNumber(static_cast<double>(
            sed::level::countVertexColorReadiness(colors, sed::level::VertexColorReadiness::Ready))));
        summary.set("notReady", Json::makeNumber(static_cast<double>(
            sed::level::countVertexColorReadiness(colors, sed::level::VertexColorReadiness::NotReady))));
        summary.set("unknown", Json::makeNumber(static_cast<double>(
            sed::level::countVertexColorReadiness(colors, sed::level::VertexColorReadiness::Unknown))));
        out.set("dynamicVertexColors", std::move(summary));
    }
    if (!isApply) return out; // plan writes NOTHING.

    const fs::path outputPath = levelPath(args[2]);
    checkApplyOutputFormat(doc, outputPath, writeJed, pathToUtf8);
    if (writeJed && !jedLosses.array.empty() && args.size() <= 3)
        failCoded(kExitRefusal, "jedLossUnacknowledged",
            "This JED drops what the format cannot hold (see the plan's jedLosses); apply it with the planned outputSha256");
    if (args.size() > 3)
    {
        if (lower(args[3]) != outputSha)
            fail(kExitConflict, "expected outputSha256 does not match the recomputed plan");
    }
    std::error_code ec;
    const auto absIn = fs::absolute(inputPath, ec);
    const auto absOut = fs::absolute(outputPath, ec);
    if (!ec && absIn == absOut) fail(kExitRefusal, "output must differ from the input file");
    if (fs::exists(outputPath)) fail(kExitRefusal, "output already exists; refusing to overwrite");
    if (!outputPath.parent_path().empty() && !fs::is_directory(outputPath.parent_path()))
        fail(kExitRefusal, "output directory does not exist");
    out.set("output", Json::makeString(pathForDiagnostic(outputPath)));
    writeNewFileAtomic(outputPath, output);
    return out;
}

// --- F-01 completion commands ---------------------------------------------

void checkNewOutputTarget(const fs::path& inputPath, const fs::path& outputPath, bool hasInput)
{
    std::error_code ec;
    if (hasInput)
    {
        const auto absIn = fs::absolute(inputPath, ec);
        const auto absOut = fs::absolute(outputPath, ec);
        if (!ec && absIn == absOut) fail(kExitRefusal, "output must differ from the input file");
    }
    if (fs::exists(outputPath)) fail(kExitRefusal, "output already exists; refusing to overwrite");
    if (!outputPath.parent_path().empty() && !fs::is_directory(outputPath.parent_path()))
        fail(kExitRefusal, "output directory does not exist");
}

Json cogReportText(std::string_view text)
{
    return Json::makeString(isValidJsonUtf8(text) ? std::string(text) : encodeDependencyText(text));
}

Json cogDiagnosticRow(const sed::assets::CogDiagnostic& diagnostic)
{
    Json row = Json::makeObject();
    row.set("severity", Json::makeString(std::string(sed::assets::cogDiagnosticSeverityName(diagnostic.severity))));
    row.set("code", Json::makeString(diagnostic.code));
    row.set("line", Json::makeNumber(diagnostic.line));
    row.set("message", cogReportText(diagnostic.message));
    return row;
}

void appendCogRegistry(Json& out, const sed::assets::CogPreflightTarget target)
{
    const auto registry = sed::assets::cogRegistryInfo(target);
    out.set("target", Json::makeString(std::string(sed::assets::cogPreflightTargetName(target))));
    out.set("retailBinarySha256", Json::makeString(std::string(registry.retailBinarySha256)));
    out.set("registrySourceJsonSha256", Json::makeString(std::string(registry.registrySourceJsonSha256)));
    out.set("registryVerbs", Json::makeNumber(static_cast<double>(registry.verbCount)));
    out.set("registryMessages", Json::makeNumber(static_cast<double>(registry.messageCount)));
}

std::string cogAnalysisProfile(const sed::assets::CogPreflightTarget target)
{
    return sed::assets::cogHasClassicProfile(target) ? "classic-retail" : "shared-grammar";
}

struct PlacedCogCompilation
{
    std::string status;
    Json scripts = Json::makeArray();
    std::size_t remainingBytes = 8u * 1024u * 1024u;
    std::size_t remainingSummaryBytes = 256u * 1024u;
    std::size_t remainingFindingBytes = 512u * 1024u;
    std::size_t scriptsTotal{};
    std::size_t compiled{};
    std::size_t unresolved{};
    std::size_t errors{};
    std::size_t warnings{};
    std::size_t diagnosticsTotal{};
    std::size_t diagnosticsReturned{};

    static Json count(std::size_t value)
    {
        return Json::makeNumber(static_cast<double>(value));
    }

    // Include the comma between rows. Each budget retains a prefix of the scan.
    static bool admitRow(const Json& row, std::size_t& remaining)
    {
        const auto cost = toJsonString(row).size() + 1;
        if ( cost > remaining )
        {
            remaining = 0;
            return false;
        }
        remaining -= cost;
        return true;
    }

    Json summary() const
    {
        Json out = Json::makeObject();
        out.set("scriptsTotal", count(scriptsTotal));
        out.set("scriptsReturned", count(scripts.array.size()));
        out.set("compiled", count(compiled));
        out.set("unresolved", count(unresolved));
        out.set("budgetExceeded", count(scriptsTotal - compiled - unresolved));
        out.set("errors", count(errors));
        out.set("warnings", count(warnings));
        out.set("diagnosticsTotal", count(diagnosticsTotal));
        out.set("diagnosticsReturned", count(diagnosticsReturned));
        return out;
    }

    std::size_t appendFindings(const sed::assets::CogCompileResult& result, std::size_t id,
        const Json& script, Json& issues)
    {
        const auto before = diagnosticsReturned;
        for ( const auto& diagnostic : result.diagnostics )
        {
            if ( diagnosticsReturned == 4096 || remainingFindingBytes == 0 )
            {
                break;
            }
            if ( diagnostic.message.size() > remainingFindingBytes )
            {
                remainingFindingBytes = 0;
                break;
            }
            Json finding = cogDiagnosticRow(diagnostic);
            finding.set("code", Json::makeString("cog-compile"));
            finding.set("diagnosticCode", Json::makeString(diagnostic.code));
            finding.set("scriptId", count(id));
            finding.set("script", script);
            if ( !admitRow(finding, remainingFindingBytes) )
            {
                break;
            }
            issues.array.push_back(std::move(finding));
            ++diagnosticsReturned;
        }
        return diagnosticsReturned - before;
    }

    void inspect(std::string_view name, const sed::assets::CogScriptCandidate* source, sed::assets::CogPreflightTarget target,
        Json& issues, bool& hasErrors)
    {
        const auto id = scriptsTotal++;
        constexpr std::size_t kDisplayBytes = 128;
        const auto display = name.substr(name.size() - std::min(name.size(), kDisplayBytes));
        std::optional<sed::assets::CogCompileResult> result;
        // Even an empty source constructs the compiler's target registry.
        const auto charge = source ? std::max(source->text.size(), std::size_t{1024}) : 0u;
        if ( source && source->text.size() <= sed::assets::kMaxCogValidationSourceBytes && charge <= remainingBytes )
        {
            remainingBytes -= charge;
            result = sed::assets::compileCogForValidation(display, source->text, target);
        }
        const auto scriptErrors = result ? result->count(sed::assets::CogDiagnosticSeverity::error) : 0u;
        const auto scriptWarnings = result ? result->count(sed::assets::CogDiagnosticSeverity::warning) : 0u;
        if ( result )
        {
            ++compiled;
            errors += scriptErrors;
            warnings += scriptWarnings;
            diagnosticsTotal += result->diagnostics.size();
            hasErrors = hasErrors || !result->loads || scriptErrors > 0;
        }
        else
        {
            status = "incomplete";
            unresolved += source ? 0u : 1u;
        }
        if ( scripts.array.size() >= 512 || remainingSummaryBytes == 0 )
        {
            return;
        }

        const auto script = Json::makeString(encodeDependencyText(display));
        Json row = Json::makeObject();
        row.set("scriptId", count(id));
        row.set("script", script);
        row.set("scriptTruncated", Json::makeBool(display.size() != name.size()));
        if ( display.size() != name.size() )
        {
            row.set("scriptNameSha256", Json::makeString(sha256Hex(name)));
        }
        row.set("target", Json::makeString(std::string(sed::assets::cogPreflightTargetName(target))));
        row.set("analysisProfile", Json::makeString(cogAnalysisProfile(target)));
        row.set("status", Json::makeString(result ? "compiled" : source ? "budget-exceeded" : "unresolved"));
        if ( result )
        {
            row.set("sourceSha256", Json::makeString(result->sourceSha256));
            row.set("loads", Json::makeBool(result->loads));
            row.set("errors", count(scriptErrors));
            row.set("warnings", count(scriptWarnings));
            row.set("diagnosticsTotal", count(result->diagnostics.size()));
            // Reserve space for the largest possible returned count before adding its findings.
            row.set("diagnosticsReturned", count(result->diagnostics.size()));
        }
        if ( !admitRow(row, remainingSummaryBytes) )
        {
            return;
        }
        if ( result )
        {
            row.set("diagnosticsReturned", count(appendFindings(*result, id, script, issues)));
        }
        scripts.array.push_back(std::move(row));
    }
};

Json cmdValidate(const std::vector<std::string>& args)
{
    bool strict = false;
    std::vector<std::string> positional;
    for ( const auto& argument : args )
    {
        if ( argument == "--strict" )
        {
            if ( strict ) fail(kExitUsage, "validate --strict cannot be repeated");
            strict = true;
        }
        else positional.push_back(argument);
    }
    if ( positional.empty() || positional.size() > 2 )
        fail(kExitUsage, "validate requires <level> [validate.json|-] [--strict]");
    const auto inputPath = levelPath(positional[0]);
    Json request = Json::makeObject();
    if ( positional.size() == 2 )
    {
        request = readRequestFile(levelPath(positional[1]));
        if ( !request.isObject() ) fail(kExitUsage, "validate request must be a JSON object");
        checkSchemaVersion(request);
        if ( const auto* value = request.find("strict") )
        {
            if ( value->type != Json::Type::Bool )
                fail(kExitUsage, "validate strict must be boolean");
            strict = strict || value->boolean;
        }
    }
    std::string strictBytes;
    sed::level::SealedSeamLimits seamLimits;
    if ( const auto* limits = request.find("seamLimits") )
    {
        applySeamLimits(*limits, seamLimits, "validate");
    }
    if ( strict )
    {
        const auto extension = lower(pathToUtf8(inputPath.extension()));
        if ( !extension.empty() && extension != ".jkl" )
            fail(kExitUsage, "validate --strict supports raw JKL text only");
        strictBytes = readFileBytes(inputPath);
        OpenedDocument identity;
        identity.inputSha256 = sha256Hex(strictBytes);
        identity.sourceRevision = identity.inputSha256;
        checkRevision(identity, request);
        auto structure = sed::assets::inspectJklStructure(strictBytes);
        if ( !structure.inspectedMaterials )
            structure.diagnostics.push_back({"missing-section", "MATERIALS", 1,
                "Strict JKL inspection requires SECTION: MATERIALS"});
        if ( !structure.inspectedGeoResource )
            structure.diagnostics.push_back({"missing-section", "GEORESOURCE", 1,
                "Strict JKL inspection requires SECTION: GEORESOURCE"});
        if ( !structure.ok() )
        {
            Json rawIssues = Json::makeArray();
            for ( const auto& diagnostic : structure.diagnostics )
            {
                Json row = Json::makeObject();
                row.set("severity", Json::makeString("error"));
                row.set("code", Json::makeString(diagnostic.code));
                row.set("section", Json::makeString(diagnostic.section));
                row.set("line", Json::makeNumber(static_cast<double>(diagnostic.line)));
                row.set("message", Json::makeString(diagnostic.message));
                rawIssues.array.push_back(std::move(row));
            }
            Json out = Json::makeObject();
            out.set("ok", Json::makeBool(true));
            out.set("command", Json::makeString("validate"));
            out.set("valid", Json::makeBool(false));
            out.set("inputSha256", Json::makeString(identity.inputSha256));
            out.set("sourceRevision", Json::makeString(identity.sourceRevision));
            out.set("rawStructureStatus", Json::makeString(structure.complete ? "checked" : "incomplete"));
            out.set("rawStructureScope", Json::makeString("materials-georesource-and-entity-tables"));
            out.set("cogReferenceStatus", Json::makeString("not-run-raw-structure"));
            out.set("cogCompileStatus", Json::makeString("not-run-raw-structure"));
            out.set("seamStatus", Json::makeString("not-run-raw-structure"));
            out.set("issues", std::move(rawIssues));
            return out;
        }
    }
    const auto doc = strict ? openDocumentBytes(inputPath, strictBytes, pathToUtf8)
                            : openDocument(inputPath, pathToUtf8);
    Json issues = Json::makeArray();
    bool hasErrors = false;
    std::string cogStatus = "unverified-no-resources";
    const auto cogTarget = sed::assets::cogTargetForProject(doc.level.kind);
    const bool compilerSupported = sed::assets::cogRegistryInfo(cogTarget).measured;
    PlacedCogCompilation compilation;
    compilation.status = doc.level.cogs.empty() ? "no-placed-cogs"
        : compilerSupported ? "unverified-no-resources" : "unsupported-target";
    Json assetNotices = Json::makeArray();
    sed::level::FanDegeneracyLimits fanLimits;
    if (positional.size() > 1)
    {
        checkRevision(doc, request);
        if (const auto* limits = request.find("fanDegeneracyLimits"))
        {
            if (!limits->isObject()) fail(kExitUsage, "validate fanDegeneracyLimits must be an object");
            for (const auto& [name, value] : limits->object)
            {
                const double maximum = name == "maxFanTriangles" ? 64000000.0
                    : name == "maxIssues" ? 1000000.0 : -1.0;
                if (maximum < 0.0) fail(kExitUsage, "unknown fanDegeneracyLimits field: " + name);
                if (value.type != Json::Type::Number || !std::isfinite(value.number)
                    || value.number < 0.0 || value.number > maximum || value.number != std::floor(value.number))
                    fail(kExitUsage, "fanDegeneracyLimits field must be an integer within its documented work bound: " + name);
                auto& target = name == "maxFanTriangles" ? fanLimits.maxFanTriangles : fanLimits.maxIssues;
                target = static_cast<std::size_t>(value.number);
            }
        }
        if (request.find("resourceArchives"))
        {
            const CogArchiveSet set = loadCogArchives(request);
            cogStatus = "checked";
            assetNotices = matAssetNotices(set);
            if ( compilerSupported && !doc.level.cogs.empty() )
            {
                compilation.status = "checked";
            }
            // The reference pass resolves once per distinct placed name, including unresolved names.
            std::size_t remainingSchemaWork = 32u * 1024u * 1024u;
            std::set<std::string> skippedSchemas;
            const auto resolve = [&](std::string_view name) -> std::optional<sed::assets::CogSchema>
            {
                const auto match = sed::assets::findCogScript(name, set.archives);
                if ( compilerSupported )
                {
                    compilation.inspect(name, match ? match->source : nullptr, cogTarget, issues, hasErrors);
                }
                if ( !match ) return std::nullopt;
                const auto cost = sed::assets::cogSchemaInspectionCost(match->source->text);
                if ( !cost || *cost > remainingSchemaWork )
                {
                    skippedSchemas.insert(sed::text::lowerAscii(name));
                    cogStatus = "incomplete-schema-budget";
                    return std::nullopt;
                }
                remainingSchemaWork -= *cost;
                return sed::assets::parseCogSchema(name, match->source->text);
            };
            for ( const auto& issue : sed::level::checkCogReferences(doc.level, resolve) )
            {
                Json row = Json::makeObject();
                row.set("severity", Json::makeString(issue.severity == sed::level::CogReferenceIssueSeverity::error ? "error" : "warning"));
                row.set("cog", Json::makeNumber(static_cast<double>(issue.cogIndex)));
                row.set("parameter", Json::makeNumber(static_cast<double>(issue.parameterIndex)));
                if ( issue.code == "missingScript"
                    && skippedSchemas.contains(sed::text::lowerAscii(doc.level.cogs.at(issue.cogIndex).name)) )
                {
                    row.set("code", Json::makeString("cogSchemaBudgetExceeded"));
                    row.set("message", Json::makeString("Resolved COG exceeds the positional schema inspection budget. Positional references were not checked."));
                }
                else
                {
                    row.set("message", cogReportText(issue.message));
                    if ( !issue.code.empty() ) row.set("code", Json::makeString(issue.code));
                }
                if (issue.severity == sed::level::CogReferenceIssueSeverity::error) hasErrors = true;
                issues.array.push_back(std::move(row));
            }
        }
    }
    const auto seams = sed::level::inspectSealedSeams(doc.level, seamLimits);
    const char* const seamStatus = sealedSeamStatusName(seams.status);
    for ( const auto& seam : seams.issues )
    {
        Json row = Json::makeObject();
        row.set("severity", Json::makeString("error"));
        row.set("code", Json::makeString("sealed-seam"));
        row.set("sector", Json::makeNumber(seam.first.sector));
        row.set("surface", Json::makeNumber(seam.first.surface));
        row.set("otherSector", Json::makeNumber(seam.second.sector));
        row.set("otherSurface", Json::makeNumber(seam.second.surface));
        row.set("message", Json::makeString(
            "A surface edge overlaps another sector's coplanar edge without matching endpoints"));
        row.set("repairAuthorized", Json::makeBool(false));
        Json contacts = Json::makeArray();
        for ( const auto& contact : seam.contacts )
        {
            Json item = Json::makeObject();
            item.set("edge", Json::makeNumber(static_cast<double>(contact.first.edge)));
            item.set("otherEdge", Json::makeNumber(static_cast<double>(contact.second.edge)));
            contacts.array.push_back(std::move(item));
        }
        row.set("edgeContacts", std::move(contacts));
        Json insertions = Json::makeArray();
        for ( const auto& candidate : seam.insertions )
        {
            Json item = Json::makeObject();
            item.set("sector", Json::makeNumber(candidate.target.surface.sector));
            item.set("surface", Json::makeNumber(candidate.target.surface.surface));
            item.set("edge", Json::makeNumber(static_cast<double>(candidate.target.edge)));
            item.set("donorSector", Json::makeNumber(candidate.donor.sector));
            item.set("donorVertex", Json::makeNumber(candidate.donor.vertex));
            const char* classification = "approximate-only";
            if ( candidate.kind == sed::level::SealedSeamCandidateKind::ExactOnEdge )
                classification = "exact-on-edge";
            else if ( candidate.kind == sed::level::SealedSeamCandidateKind::Ambiguous )
                classification = "ambiguous";
            item.set("classification", Json::makeString(classification));
            Json point = Json::makeArray();
            point.array = {Json::makeNumber(candidate.point.x), Json::makeNumber(candidate.point.y),
                Json::makeNumber(candidate.point.z)};
            item.set("point", std::move(point));
            insertions.array.push_back(std::move(item));
        }
        row.set("insertionCandidates", std::move(insertions));
        issues.array.push_back(std::move(row));
        hasErrors = true;
    }
    if ( seams.status != sed::level::SealedSeamStatus::Complete )
    {
        Json row = Json::makeObject();
        row.set("severity", Json::makeString("error"));
        row.set("code", Json::makeString("sealed-seam-scan-incomplete"));
        row.set("message", Json::makeString(
            "Seam inspection did not complete; findings and candidate classifications are provisional"));
        row.set("status", Json::makeString(seamStatus));
        issues.array.push_back(std::move(row));
        hasErrors = true;
    }
    const auto fans = sed::level::inspectFanDegeneracies(doc.level, fanLimits);
    const auto fanStatus = [&]() -> const char*
    {
        using Status = sed::level::FanDegeneracyStatus;
        switch (fans.status)
        {
        case Status::Complete: return "complete";
        case Status::BudgetExceeded: return "budget-exceeded";
        case Status::InvalidGeometry: return "invalid-geometry";
        case Status::AllocationFailure: return "allocation-failure";
        case Status::NotImplemented: return "not-implemented";
        }
        return "unknown";
    }();
    for (const auto& finding : fans.issues)
    {
        const bool coincident = finding.kind == sed::level::FanDegeneracyKind::CoincidentCorners;
        Json row = Json::makeObject();
        // A repeated corner is a defect. An exactly collinear fan triangle
        // is what every edge vertex next to the fan origin produces: the
        // shipped JK levels carry hundreds each, and cleaving a wall for a
        // doorway adds more, because the neighbouring faces receive the cut
        // points that keep the room closed. It is reported, as a warning,
        // and does not make a level invalid.
        row.set("severity", Json::makeString(coincident ? "error" : "warning"));
        row.set("code", Json::makeString("fan-degeneracy"));
        row.set("sector", Json::makeNumber(finding.surface.sector));
        row.set("surface", Json::makeNumber(finding.surface.surface));
        row.set("fanIndex", Json::makeNumber(static_cast<double>(finding.fanIndex)));
        row.set("kind", Json::makeString(coincident ? "coincident-corners" : "collinear-corners"));
        row.set("message", Json::makeString(coincident
            ? "A surface fan triangle has coincident corners and zero area"
            : "A surface fan triangle is exactly collinear and has zero area"));
        row.set("repairAuthorized", Json::makeBool(false));
        issues.array.push_back(std::move(row));
        if (coincident) hasErrors = true;
    }
    {
        // A surface whose every fan triangle is degenerate has no area and no
        // plane at all; it renders as a hole. That is an error, unlike a
        // collinear triangle beside the fan origin of a surface with area.
        std::map<std::pair<std::int32_t, std::int32_t>, std::set<std::size_t>> degenerateFans;
        for (const auto& finding : fans.issues)
            degenerateFans[{ finding.surface.sector, finding.surface.surface }].insert(finding.fanIndex);
        for (const auto& [ref, fanIndices] : degenerateFans)
        {
            if (ref.first < 0 || static_cast<std::size_t>(ref.first) >= doc.level.sectors.size()) continue;
            const sed::Sector& sector = doc.level.sectors[static_cast<std::size_t>(ref.first)];
            if (ref.second < 0 || static_cast<std::size_t>(ref.second) >= sector.surfaces.size()) continue;
            const std::size_t corners = sector.surfaces[static_cast<std::size_t>(ref.second)].vertices.size();
            if (corners < 3 || fanIndices.size() < corners - 2) continue;
            Json row = Json::makeObject();
            row.set("severity", Json::makeString("error"));
            row.set("code", Json::makeString("zero-area-surface"));
            row.set("sector", Json::makeNumber(ref.first));
            row.set("surface", Json::makeNumber(ref.second));
            row.set("message", Json::makeString(
                "Every fan triangle of this surface is degenerate: the surface has no area and no plane"));
            row.set("repairAuthorized", Json::makeBool(false));
            issues.array.push_back(std::move(row));
            hasErrors = true;
        }
    }
    for (const auto& retailIssue : sed::level::levelValidateSurfaceRetailLimits(doc.level))
    {
        Json row = Json::makeObject();
        const bool isError = retailIssue.severity == sed::level::SurfaceValidationSeverity::Error;
        row.set("severity", Json::makeString(isError ? "error" : "warning"));
        row.set("code", Json::makeString(retailIssue.code));
        row.set("sector", Json::makeNumber(retailIssue.surface.sector));
        row.set("surface", Json::makeNumber(retailIssue.surface.surface));
        if (retailIssue.vertexCount > 0)
        {
            row.set("vertexCount", Json::makeNumber(static_cast<double>(retailIssue.vertexCount)));
            row.set("maxVertices", Json::makeNumber(static_cast<double>(retailIssue.maxVertices)));
        }
        if (retailIssue.offendingFlags != 0)
        {
            row.set("offendingFlags", Json::makeNumber(static_cast<double>(retailIssue.offendingFlags)));
        }
        row.set("message", Json::makeString(retailIssue.message));
        row.set("repairAuthorized", Json::makeBool(false));
        issues.array.push_back(std::move(row));
        if (isError) hasErrors = true;
    }
    if (doc.level.kind == sed::ProjectType::JKDF2 || doc.level.kind == sed::ProjectType::MOTS)
    {
        // A level declares its world-material capacity, and the game refuses a new material once the
        // table is full. Joining players bring model and saber materials at runtime: Sith Council
        // declared exactly its 519 listed materials, played alone, and made the host exit when a
        // second player joined. LucasArts' six FFA maps each keep 32 spare.
        constexpr std::uint32_t kRecommendedSpareMaterials = 32;
        std::size_t playerStarts = 0;
        std::map<std::int32_t, std::size_t> startsBySector;
        for (const auto& thing : doc.level.things)
        {
            const auto* type = sed::level::thingFindValue(doc.level, thing, "type");
            const std::string typeText = type ? (type->stringValue.empty() ? type->asString() : type->stringValue)
                                              : std::string{};
            if (sed::text::iequalsAscii(typeText, "player") || sed::text::iequalsAscii(thing.templateName, "walkplayer"))
            {
                ++playerStarts;
                if (thing.sector >= 0 && static_cast<std::size_t>(thing.sector) < doc.level.sectors.size())
                    ++startsBySector[thing.sector];
            }
        }
        {
            // The engine lights a player, and the weapon in the player's hand, by the ambient light of the
            // room they stand in plus its extra light: the baked light on the walls does not reach them.
            // A start in a room left near zero by a bake spawns a black figure holding a black weapon.
            constexpr double kUnlitStart = 0.1;
            Json rooms = Json::makeArray();
            std::size_t unlitStarts = 0, unlitRooms = 0;
            for (const auto& [sectorIndex, count] : startsBySector)
            {
                const sed::Sector& sector = doc.level.sectors[static_cast<std::size_t>(sectorIndex)];
                const double light = static_cast<double>(sector.ambient.r) + static_cast<double>(sector.extraLight.r);
                if (light >= kUnlitStart) continue;
                unlitStarts += count;
                if (++unlitRooms > 32) continue;
                Json room = Json::makeObject();
                room.set("sector", Json::makeNumber(sectorIndex));
                room.set("ambient", Json::makeNumber(sector.ambient.r));
                room.set("extraLight", Json::makeNumber(sector.extraLight.r));
                room.set("starts", Json::makeNumber(static_cast<double>(count)));
                rooms.array.push_back(std::move(room));
            }
            if (unlitStarts != 0)
            {
                Json row = Json::makeObject();
                row.set("severity", Json::makeString("warning"));
                row.set("code", Json::makeString("player-start-unlit"));
                row.set("starts", Json::makeNumber(static_cast<double>(unlitStarts)));
                row.set("sectorCount", Json::makeNumber(static_cast<double>(unlitRooms)));
                row.set("threshold", Json::makeNumber(kUnlitStart));
                row.set("sectors", std::move(rooms));
                row.set("message", Json::makeString(
                    std::to_string(unlitStarts) + " player start(s) stand in " + std::to_string(unlitRooms)
                    + " room(s) whose ambient light plus extra light is under 0.1. The engine lights a player and the "
                    "weapon in hand by the room's ambient light, not by the light baked on its walls, so they are drawn "
                    "black there. Raise those rooms with setSectorAmbient; the walls keep their baked light."));
                row.set("repairAuthorized", Json::makeBool(false));
                issues.array.push_back(std::move(row));
            }
            // Steep walkable ramp slide guard: retail JK/MotS slides standing players on floors
            // with normal.z <= 0.80 (rise/run >= 0.75); warn once normal.z <= 0.81 (rise/run > 0.72).
            Json steepRamps = Json::makeArray();
            std::size_t steepRampCount = 0;
            for (std::size_t s = 0; s < doc.level.sectors.size(); ++s)
            {
                const sed::Sector& sector = doc.level.sectors[s];
                double secMinZ = std::numeric_limits<double>::infinity();
                double secMaxZ = -std::numeric_limits<double>::infinity();
                for (const sed::Vertex& v : sector.vertices)
                {
                    secMinZ = std::min(secMinZ, v.z);
                    secMaxZ = std::max(secMaxZ, v.z);
                }
                for (std::size_t f = 0; f < sector.surfaces.size(); ++f)
                {
                    const sed::Surface& surf = sector.surfaces[f];
                    if (surf.adjoin || surf.geo == 0
                        || (surf.surfaceFlags & (sed::SF_SkyHorizon | sed::SF_SkyCeiling)) != 0)
                        continue;
                    if (surf.normal.z <= 0.50 || surf.normal.z > sed::level::kRampWalkableNormalZWarn)
                        continue;
                    const bool flaggedFloor = (surf.surfaceFlags & sed::SF_Floor) != 0;
                    bool touchesBottom = false;
                    if (!flaggedFloor && !surf.vertices.empty() && std::isfinite(secMinZ))
                    {
                        double surfMinZ = std::numeric_limits<double>::infinity();
                        for (const std::int32_t vi : surf.vertices)
                        {
                            if (vi >= 0 && static_cast<std::size_t>(vi) < sector.vertices.size())
                                surfMinZ = std::min(surfMinZ, sector.vertices[static_cast<std::size_t>(vi)].z);
                        }
                        touchesBottom = std::abs(surfMinZ - secMinZ) <= 0.05;
                    }
                    if (!flaggedFloor && !touchesBottom)
                        continue;
                    {
                        ++steepRampCount;
                        if (steepRamps.array.size() < 32)
                        {
                            Json entry = Json::makeObject();
                            entry.set("sector", Json::makeNumber(static_cast<double>(s)));
                            entry.set("surface", Json::makeNumber(static_cast<double>(f)));
                            entry.set("normalZ", Json::makeNumber(surf.normal.z));
                            const double horiz = std::hypot(surf.normal.x, surf.normal.y);
                            entry.set("slope", Json::makeNumber(surf.normal.z > 1e-9 ? horiz / surf.normal.z : 0.0));
                            steepRamps.array.push_back(std::move(entry));
                        }
                    }
                }
            }
            if (steepRampCount != 0)
            {
                Json row = Json::makeObject();
                row.set("severity", Json::makeString("warning"));
                row.set("code", Json::makeString("ramp-steep-slope"));
                row.set("surfaceCount", Json::makeNumber(static_cast<double>(steepRampCount)));
                row.set("thresholdNormalZ", Json::makeNumber(sed::level::kRampWalkableNormalZWarn));
                row.set("retailSlideNormalZ", Json::makeNumber(sed::level::kRampRetailSlideNormalZ));
                row.set("surfaces", std::move(steepRamps));
                row.set("message", Json::makeString(
                    std::to_string(steepRampCount) + " floor-flagged ramp surface(s) have normal.z <= 0.81 "
                    "(rise/run > 0.72). Retail JK/MotS slides standing players at normal.z <= 0.80 (rise/run >= 0.75)."));
                row.set("repairAuthorized", Json::makeBool(false));
                issues.array.push_back(std::move(row));
            }
        }
        const std::uint32_t spare = doc.level.exportBufferExtras.materials;
        if (playerStarts >= 2 && spare < kRecommendedSpareMaterials)
        {
            Json row = Json::makeObject();
            row.set("severity", Json::makeString("warning"));
            row.set("code", Json::makeString("multiplayer-material-headroom"));
            row.set("playerStarts", Json::makeNumber(static_cast<double>(playerStarts)));
            row.set("spareMaterials", Json::makeNumber(static_cast<double>(spare)));
            row.set("recommended", Json::makeNumber(static_cast<double>(kRecommendedSpareMaterials)));
            row.set("message", Json::makeString(
                "This multiplayer level declares " + std::to_string(spare) + " spare world-material slots. A joining "
                "player's model and saber need slots at runtime, and with none spare the host can exit when a second "
                "player joins. Raise Materials in Level Settings > Extra Buffers, or with the setExtraBuffers patch "
                "operation; LucasArts' FFA maps keep 32."));
            row.set("evidence", Json::makeString("docs/jo_ja_import.md#qualifying-a-playable-conversion"));
            row.set("repairAuthorized", Json::makeBool(false));
            issues.array.push_back(std::move(row));
        }
        for (const auto& recycling : sed::level::lintCogDifficultySlotRecycling(doc.level))
        {
            Json row = Json::makeObject();
            row.set("severity", Json::makeString("warning"));
            row.set("code", Json::makeString("cog-difficulty-recycling"));
            row.set("cog", Json::makeNumber(static_cast<double>(recycling.cogIndex)));
            row.set("parameter", Json::makeNumber(static_cast<double>(recycling.parameterIndex)));
            row.set("thing", Json::makeNumber(static_cast<double>(recycling.thingIndex)));
            row.set("message", Json::makeString(recycling.message));
            row.set("repairAuthorized", Json::makeBool(false));
            issues.array.push_back(std::move(row));
        }
        if (doc.level.kind == sed::ProjectType::JKDF2 && doc.level.extendedRgbLightingForJk)
        {
            Json row = Json::makeObject();
            row.set("severity", Json::makeString("warning"));
            row.set("code", Json::makeString("jk-extended-rgb-non-retail"));
            row.set("message", Json::makeString(
                "Extended RGB lighting is enabled on a JK level; retail JK ignores colored light RGB and targets OpenJKDF2."));
            row.set("repairAuthorized", Json::makeBool(false));
            issues.array.push_back(std::move(row));
        }
    }
    if (doc.level.kind == sed::ProjectType::JKDF2 || doc.level.kind == sed::ProjectType::MOTS
        || doc.level.kind == sed::ProjectType::DroidWorks)
    {
        // The Sith engine's surface loader refuses a face with more than 24
        // corners, and a refused face fails the whole level load. Cleaving a
        // room hands its cut points to the neighbouring faces, so a busy wall
        // can pass the limit without anyone drawing a 25-sided face.
        constexpr std::size_t kSithMaxSurfaceCorners = 24;
        for (std::size_t s = 0; s < doc.level.sectors.size(); ++s)
        {
            const auto& surfaces = doc.level.sectors[s].surfaces;
            for (std::size_t f = 0; f < surfaces.size(); ++f)
            {
                const std::size_t corners = surfaces[f].vertices.size();
                if (corners <= kSithMaxSurfaceCorners) continue;
                Json row = Json::makeObject();
                row.set("severity", Json::makeString("error"));
                row.set("code", Json::makeString("surface-corner-limit"));
                row.set("sector", Json::makeNumber(static_cast<double>(s)));
                row.set("surface", Json::makeNumber(static_cast<double>(f)));
                row.set("corners", Json::makeNumber(static_cast<double>(corners)));
                row.set("limit", Json::makeNumber(static_cast<double>(kSithMaxSurfaceCorners)));
                row.set("message", Json::makeString(
                    "The engine refuses to load a level with a surface of more than 24 corners"));
                row.set("repairAuthorized", Json::makeBool(false));
                issues.array.push_back(std::move(row));
                hasErrors = true;
            }
        }
    }
    if (fans.status != sed::level::FanDegeneracyStatus::Complete)
    {
        Json row = Json::makeObject();
        row.set("severity", Json::makeString("error"));
        row.set("code", Json::makeString("fan-degeneracy-scan-incomplete"));
        row.set("message", Json::makeString(
            "Fan inspection did not complete; any fan findings are a prefix, not a clean bill"));
        row.set("status", Json::makeString(fanStatus));
        issues.array.push_back(std::move(row));
        hasErrors = true;
    }
    // Serializability is part of structural validity: exact bytes checked.
    (void)buildOutput(doc, doc.level);
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("validate"));
    out.set("valid", Json::makeBool(!hasErrors));
    if ( strict )
    {
        out.set("rawStructureStatus", Json::makeString("checked"));
        out.set("rawStructureScope", Json::makeString("materials-georesource-and-entity-tables"));
    }
    out.set("inputSha256", Json::makeString(doc.inputSha256));
    out.set("sourceRevision", Json::makeString(doc.sourceRevision));
    out.set("seamStatus", Json::makeString(seamStatus));
    Json seamWorkLimits = Json::makeObject();
    seamWorkLimits.set("maxSectorPairs", Json::makeNumber(static_cast<double>(seamLimits.maxSectorPairs)));
    seamWorkLimits.set("maxSurfacePairs", Json::makeNumber(static_cast<double>(seamLimits.maxSurfacePairs)));
    seamWorkLimits.set("maxEdgePairs", Json::makeNumber(static_cast<double>(seamLimits.maxEdgePairs)));
    out.set("seamLimits", std::move(seamWorkLimits));
    out.set("fanDegeneracyStatus", Json::makeString(fanStatus));
    Json fanWorkLimits = Json::makeObject();
    fanWorkLimits.set("maxFanTriangles", Json::makeNumber(static_cast<double>(fanLimits.maxFanTriangles)));
    fanWorkLimits.set("maxIssues", Json::makeNumber(static_cast<double>(fanLimits.maxIssues)));
    out.set("fanDegeneracyLimits", std::move(fanWorkLimits));
    out.set("cogReferenceStatus", Json::makeString(cogStatus));
    out.set("cogCompileStatus", Json::makeString(compilation.status));
    out.set("cogCompileSummary", compilation.summary());
    out.set("cogScriptNameEncoding", Json::makeString("ascii-byte-escape-v1"));
    out.set("cogScripts", std::move(compilation.scripts));
    out.set("assetNotices", std::move(assetNotices));
    out.set("issues", std::move(issues));
    Json counts = Json::makeObject();
    counts.set("sectors", Json::makeNumber(static_cast<double>(doc.level.sectors.size())));
    counts.set("things", Json::makeNumber(static_cast<double>(doc.level.things.size())));
    counts.set("cogs", Json::makeNumber(static_cast<double>(doc.level.cogs.size())));
    out.set("counts", std::move(counts));
    return out;
}

Json cmdNew(const std::vector<std::string>& args)
{
    if (args.empty()) fail(kExitUsage, "new requires <new-output.jkl|new-output.ndy|new-output.sed|new-output.jed> [mots|jk|droidworks|ijim|new.json|-]");
    const auto outputPath = levelPath(args[0]);
    const std::string outExt = lower(pathToUtf8(outputPath.extension()));
    if (outExt != ".jkl" && outExt != ".ndy" && outExt != ".sed" && outExt != ".jed")
        fail(kExitUsage, "new output must end in .jkl, .ndy, .sed or .jed");
    std::string kindText = outExt == ".ndy" ? "ijim" : "mots";
    // Optional starter-room geometry. Omitted fields keep the legacy
    // scaffold exactly; either field opts into the configured build.
    bool roomConfigured = false;
    sed::TVector roomOrigin{ -1.0, -1.0, -1.0 };
    sed::TVector roomSize{ 2.0, 2.0, 2.0 };
    if (args.size() > 1)
    {
        const auto requestPath = levelPath(args[1]);
        if (requestPath == "-" || lower(pathToUtf8(requestPath.extension())) == ".json")
        {
            const Json request = readRequestFile(requestPath);
            if (!request.isObject()) fail(kExitUsage, "new request must be a JSON object");
            checkSchemaVersion(request);
            if (auto k = optionalString(request, "kind")) kindText = lower(*k);
            else if (auto k = optionalString(request, "project")) kindText = lower(*k);
            else if (auto k = optionalString(request, "game")) kindText = lower(*k);
            if (request.find("origin"))
            {
                roomOrigin = pointField(request, "origin");
                roomConfigured = true;
            }
            if (request.find("size"))
            {
                roomSize = pointField(request, "size");
                roomConfigured = true;
            }
            if (roomConfigured)
            {
                const auto finite = [](const sed::TVector& v) {
                    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
                };
                if (!finite(roomOrigin))
                    fail(kExitUsage, "new 'origin' components must be finite");
                if (!finite(roomSize) || roomSize.x <= 0.0 || roomSize.y <= 0.0 || roomSize.z <= 0.0
                    || roomSize.x > 100000.0 || roomSize.y > 100000.0 || roomSize.z > 100000.0)
                    fail(kExitUsage, "new 'size' components must be finite and in (0, 100000]");
            }
        }
        else kindText = lower(args[1]);
    }
    if ( !isNewLevelKind(kindText) )
        fail(kExitUsage, "new kind must be 'mots', 'jk', 'ijim' or 'droidworks'");
    const bool isDroidWorks = kindText == "droidworks";
    const bool isIndy = kindText == "ijim" || kindText == "indy";
    if ( isIndy ? outExt != ".ndy" && outExt != ".sed" : outExt == ".ndy" )
        failCoded(kExitRefusal, "outputFormatMismatch", "Indy uses .ndy or .sed. JK, MotS and DroidWorks cannot write NDY");
    checkNewOutputTarget(outputPath, outputPath, false);
    // Reuse the GUI/core primitive builder: a usable new level needs a closed,
    // convex volume so spatial selection and connected extrusion can work.
    sed::Level level;
    level.kind = isIndy ? sed::ProjectType::IJIM
        : isDroidWorks ? sed::ProjectType::DroidWorks
        : kindText == "mots" ? sed::ProjectType::MOTS : sed::ProjectType::JKDF2;
    // Start from the editor's new-project header and spare resource slots.
    // A zeroed header exports MIPMAP/LOD/PERSPECTIVE/GOURAUD distances of 0,
    // which makes the engines use the coarsest texture and model detail.
    sed::level::applyNewProjectHeaderDefaults(level, level.kind);
    level.exportBufferExtras = sed::level::defaultNewProjectExportBufferExtras(level.kind);
    // Use each game's wire units so the scaffold needs no MAT dimensions.
    // NDY stores normalized UV repeats and has no sector palette table.
    level.uvCoordinateSpace = isIndy ? sed::UvCoordinateSpace::Normalized : sed::UvCoordinateSpace::TexturePixels;
    if ( !isIndy )
    {
        level.masterCMP = "scaffold.cmp";
        level.colormaps = { level.masterCMP };
    }
    level.materials = { "scaffold.mat" };
    try
    {
        if (!roomConfigured)
        {
            (void)sed::level::levelCreateCube(
                level, -1.0, -1.0, -1.0, { 0.0, 0.0, 1.0 }, { 2.0, 0.0, 0.0 });
        }
        else
        {
            // Compose the requested box from checked core operations only:
            // a unit cube at the world origin, one checked scale per axis
            // (unit factors keep the far corner at exactly the requested
            // size), then a checked translation to the requested origin.
            (void)sed::level::levelCreateCube(
                level, 0.0, 0.0, 0.0, { 0.0, 0.0, 1.0 }, { 1.0, 0.0, 0.0 });
            const std::array<std::int32_t, 1> onlySector{ 0 };
            const auto scaleAxis = [&level, &onlySector](sed::ScaleHow how, double factor) {
                if (factor == 1.0) return;
                sed::ScaleData scale;
                scale.sfactor = factor;
                scale.how = how;
                // The room is being sized, not retextured: keep its density
                // factor at 1 and map it once it has its final corners.
                if (!sed::level::levelScaleSectorsChecked(level, std::span(onlySector), scale, false))
                    throw std::runtime_error("checked starter-room scale was refused");
            };
            scaleAxis(sed::ScaleHow::x, roomSize.x);
            scaleAxis(sed::ScaleHow::y, roomSize.y);
            scaleAxis(sed::ScaleHow::z, roomSize.z);
            if (roomOrigin.x != 0.0 || roomOrigin.y != 0.0 || roomOrigin.z != 0.0)
            {
                if (!sed::level::levelTranslateSectorsChecked(
                        level, std::span(onlySector), roomOrigin.x, roomOrigin.y, roomOrigin.z))
                    throw std::runtime_error("checked starter-room translation was refused");
            }
        }
        auto& room = level.sectors.front();
        // levelCreateCube keeps the classic per-face CreateCubeSec mapping for
        // JED parity, and scaling moves corners but not texture coordinates.
        // Give the room the new-face mapping every RED builder uses, instead
        // of one 320-texel tile stretched across each configured face.
        if ( isIndy )
            mapNormalizedRoom(level, room);
        else
        {
            for (auto& surface : room.surfaces)
            {
                if (!sed::level::surfaceApplyNewFaceUv(sed::level::levelPixelPerUnit(level), room, surface))
                    throw std::runtime_error("starter-room texture mapping was refused");
            }
        }
        room.ambient = { 0.25f, 0.25f, 0.25f, 0.25f };
        room.colormap = level.masterCMP;
        for (auto& surface : room.surfaces)
        {
            surface.material = "scaffold.mat";
            surface.nMat = 0;
        }
    }
    catch (const std::exception& e) { fail(kExitInput, std::string("cannot build scaffold: ") + e.what()); }
    if (isDroidWorks)
    {
        // This scaffold is model-created, not an imported retail map. Clear its
        // import baseline before applying DroidWorks-specific creation defaults.
        level.retainedJklSourceText.clear();
        level.retainedJklSourceHash.clear();
        level.retainedJklUnknownSections.clear();
        level.masterCMP = "mission.cmp";
        level.colormaps = { "mission.cmp" };
        level.materials = { "dflt.mat" };
        level.sectors.front().colormap = level.masterCMP;
        for (auto& surface : level.sectors.front().surfaces)
        {
            surface.material = "dflt.mat";
            surface.nMat = 0;
        }
        sed::Thing& player = level.newThing();
        player.sector = 0;
        if (roomConfigured)
        {
            player.x = roomOrigin.x + roomSize.x / 2.0;
            player.y = roomOrigin.y + roomSize.y / 2.0;
            player.z = roomOrigin.z + roomSize.z / 2.0;
        }
        player.templateName = "walkplayer";
        player.name = "walkplayer";
    }
    std::string output;
    try
    {
        if (outExt == ".sed")
        {
            const auto bytes = sed::assets::saveToSedBytes(level);
            output.assign(reinterpret_cast<const char*>(bytes.data()), bytes.size());
            (void)sed::assets::loadFromSedBytes(bytes);
        }
        else if (outExt == ".jed")
        {
            output = buildJedOutput(level);
        }
        else
        {
            const auto built = sed::assets::buildJklExport(level);
            std::istringstream in(built.text);
            sed::assets::JklLoadOptions validationOptions{};
            validationOptions.projectType = level.kind;
            (void)sed::assets::loadFromJKL(in, validationOptions);
            output = built.text;
        }
    }
    catch (const std::exception& e) { fail(kExitInput, std::string("cannot serialize new level: ") + e.what()); }
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("new"));
    out.set("output", Json::makeString(pathForDiagnostic(outputPath)));
    out.set("outputSha256", Json::makeString(sha256Hex(output)));
    out.set("kind", Json::makeString(isIndy ? "ijim"
        : isDroidWorks ? "droidworks" : kindText == "mots" ? "mots" : "jk"));
    Json originJson = Json::makeArray();
    originJson.array = { Json::makeNumber(roomOrigin.x), Json::makeNumber(roomOrigin.y),
        Json::makeNumber(roomOrigin.z) };
    out.set("origin", std::move(originJson));
    Json sizeJson = Json::makeArray();
    sizeJson.array = { Json::makeNumber(roomSize.x), Json::makeNumber(roomSize.y),
        Json::makeNumber(roomSize.z) };
    out.set("size", std::move(sizeJson));
    writeNewFileAtomic(outputPath, output);
    return out;
}

Json cmdConvert(const std::vector<std::string>& args)
{
    bool stripDoNotExport = false;
    std::vector<std::string> positional;
    for (const auto& arg : args)
    {
        if (arg == "--strip-do-not-export") stripDoNotExport = true;
        else positional.push_back(arg);
    }
    if (positional.size() < 2 || positional.size() > 3)
        fail(kExitUsage, "convert requires <input> <new-output> [expected-output-sha256] [--strip-do-not-export]");
    const fs::path inputPath = positional[0];
    const fs::path outputPath = positional[1];
    const std::string outExt = extensionOf(outputPath);
    if (outExt != ".jkl" && outExt != ".ndy" && outExt != ".sed" && outExt != ".jed")
        fail(kExitUsage, "convert output must end in .jkl, .ndy, .sed or .jed");
    if (stripDoNotExport && (outExt == ".sed" || outExt == ".jed"))
        fail(kExitUsage, "--strip-do-not-export applies to a JKL or NDY output; a project keeps its guides");
    const auto doc = openDocument(inputPath);
    std::string output;
    Json jedLosses = Json::makeArray();
    std::size_t strippedThings = 0, strippedSectors = 0;
    if (outExt != ".sed" && outExt != ".jed")
    {
        const std::string expected = doc.level.kind == sed::ProjectType::IJIM ? ".ndy" : ".jkl";
        if (outExt != expected)
            failCoded(kExitRefusal, "outputFormatMismatch", "Conversion output must end in " + expected + " for this project's text grammar");
    }
    try
    {
        if (outExt == ".sed")
        {
            output = buildNativeOutput(doc, doc.level);
        }
        else if (outExt == ".jed")
        {
            output = buildJedOutput(doc.level, nullptr, &jedLosses);
        }
        else
        {
            // Filter before building so the receipt can count the omitted Things and rooms.
            sed::assets::JklSaveOptions saveOptions{};
            const sed::Level exported = stripDoNotExport ? sed::level::levelStripDoNotExportEntities(doc.level) : doc.level;
            strippedThings = doc.level.things.size() - exported.things.size();
            strippedSectors = doc.level.sectors.size() - exported.sectors.size();
            const auto built = sed::assets::buildJklExport(exported, saveOptions);
            std::istringstream in(built.text);
            (void)sed::assets::loadFromJKL(in);
            output = built.text;
        }
    }
    catch (const std::exception& e) { fail(kExitInput, std::string("cannot convert document: ") + e.what()); }
    const std::string outputSha = sha256Hex(output);
    if (positional.size() > 2 && lower(positional[2]) != outputSha)
        fail(kExitConflict, "expected outputSha256 does not match the converted output");
    if (!jedLosses.array.empty() && positional.size() <= 2)
    {
        std::string what;
        for (const Json& row : jedLosses.array)
            what += (what.empty() ? "" : ", ") + std::to_string(static_cast<long long>(row.find("count")->number)) + " "
                + row.find("what")->str;
        failCoded(kExitRefusal, "jedLossUnacknowledged", "JED cannot hold this level's " + what
            + "; convert again with expected outputSha256 " + outputSha + " to write it anyway");
    }
    checkNewOutputTarget(inputPath, outputPath, true);
    writeNewFileAtomic(outputPath, output);
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("convert"));
    if (outExt == ".jed") out.set("jedLosses", jedLosses);
    if (stripDoNotExport)
    {
        out.set("strippedDoNotExport", Json::makeBool(true));
        out.set("strippedThings", Json::makeNumber(static_cast<double>(strippedThings)));
        out.set("strippedSectors", Json::makeNumber(static_cast<double>(strippedSectors)));
    }
    if ( outExt != ".sed" )
    {
        // Spotlights, lighting adjustments, selection sets, linked prefabs and the rest of a
        // project's own metadata live only in a .sed. Converting away from one leaves them behind.
        if ( Json dropped = projectMetadataNotInOutput(doc.level); !dropped.array.empty() )
        {
            Json loss = Json::makeObject();
            loss.set("kinds", std::move(dropped));
            loss.set("note", Json::makeString(
                "Only a .sed project stores these. They are not in the converted file; the .sed still has them."));
            out.set("projectMetadataDropped", std::move(loss));
        }
    }
    out.set("inputSha256", Json::makeString(doc.inputSha256));
    out.set("sourceRevision", Json::makeString(doc.sourceRevision));
    out.set("output", Json::makeString(outputPath.string()));
    out.set("outputSha256", Json::makeString(outputSha));
    return out;
}

sed::assets::GobArchive openCapturedGobOrFail(const fs::path& path, const std::string& bytes)
{
    admitCapturedArchive(bytes, path);
    try { return sed::assets::GobArchive::fromBytes(toBytes(bytes), path); }
    catch (const std::exception& e) {
        failCoded(kExitUsage, "invalid_request",
                  "Resource archive is not a readable GOB/GOO archive: " + path.string() + ". " + e.what());
    }
}

sed::assets::GobArchive openGobOrFail(const fs::path& path)
{
    return openCapturedGobOrFail(path, readArchiveBytes(path));
}

Json cmdArchive(const std::vector<std::string>& args)
{
    if (args.empty()) fail(kExitUsage, "archive requires <archive.gob|archive.goo>");
    const fs::path path = args[0];
    const std::string bytes = readArchiveBytes(path);
    const auto gob = openCapturedGobOrFail(path, bytes);
    std::size_t remainingBytes = kMaxExpandedArchiveBytes;
    for (const auto& entry : gob.entries())
    {
        if (entry.size > remainingBytes)
            failCoded(kExitInput, "archiveExpansionLimit", "Archive row hashes exceed the aggregate payload budget");
        remainingBytes -= entry.size;
    }
    Json entries = Json::makeArray();
    for (const auto& entry : gob.entries())
    {
        Json row = Json::makeObject();
        row.set("name", Json::makeString(entry.name));
        row.set("size", Json::makeNumber(static_cast<double>(entry.size)));
        row.set("offset", Json::makeNumber(static_cast<double>(entry.offset)));
        const auto sha = sha256Hex(std::string_view(bytes).substr(entry.offset, entry.size));
        row.set("sha256", Json::makeString(sha));
        entries.array.push_back(std::move(row));
    }
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("archive"));
    out.set("archive", Json::makeString(path.string()));
    out.set("archiveSha256", Json::makeString(sha256Hex(bytes)));
    out.set("count", Json::makeNumber(static_cast<double>(gob.entries().size())));
    out.set("entries", std::move(entries));
    return out;
}

Json cmdExtract(const std::vector<std::string>& args)
{
    if (args.size() < 3) fail(kExitUsage, "extract requires <archive> <exact-entry-name> <new-output>");
    const fs::path archivePath = args[0];
    const auto gob = openGobOrFail(archivePath);
    std::vector<std::byte> raw;
    try { raw = gob.read(args[1]); }
    catch (const std::exception& e) { fail(kExitInput, std::string("cannot extract entry: ") + e.what()); }
    std::string bytes(reinterpret_cast<const char*>(raw.data()), raw.size());
    const fs::path outputPath = args[2];
    checkNewOutputTarget(archivePath, outputPath, true);
    writeNewFileAtomic(outputPath, bytes);
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("extract"));
    out.set("entry", Json::makeString(args[1]));
    out.set("output", Json::makeString(outputPath.string()));
    out.set("size", Json::makeNumber(static_cast<double>(bytes.size())));
    out.set("outputSha256", Json::makeString(sha256Hex(bytes)));
    out.set("entrySha256", Json::makeString(sha256Hex(bytes)));
    return out;
}

Json cmdLaunchPlan(const std::vector<std::string>& args)
{
    if (args.empty()) fail(kExitUsage, "launch-plan requires <launch-request.json|->");
    const Json request = readRequest(args[0]);
    if (!request.isObject()) fail(kExitUsage, "launch-plan request must be a JSON object");
    checkSchemaVersion(request);
    const std::string game = requiredString(request, "game", "launch-plan request");
    if (game != "JediKnight" && game != "MysteriesOfTheSith")
        fail(kExitUsage, "launch-plan game must be JediKnight or MysteriesOfTheSith");
    const std::string gameDir = requiredString(request, "gameDirectory", "launch-plan request");
    const std::string projectDir = requiredString(request, "projectDirectory", "launch-plan request");
    const std::string levelName = requiredString(request, "levelFileName", "launch-plan request");
    const std::string executable = requiredString(request, "executable", "launch-plan request");
    std::string engine = "Auto";
    if (auto e = optionalString(request, "engine")) engine = *e;
    if (engine != "Auto" && engine != "OpenJKDF2" && engine != "Retail")
        fail(kExitUsage, "launch-plan engine must be Auto, OpenJKDF2 or Retail");
    sed::level::GameLaunchRequest input{};
    input.game = game == "MysteriesOfTheSith" ? sed::ProjectType::MOTS : sed::ProjectType::JKDF2;
    input.engine = engine == "Retail" ? sed::level::GameTestEngine::Retail
        : engine == "OpenJKDF2" ? sed::level::GameTestEngine::OpenJKDF2
        : sed::level::GameTestEngine::Auto;
    input.gameDirectory = fs::path(gameDir);
    input.projectDirectory = fs::path(projectDir);
    input.executable = fs::path(executable);
    input.levelFileName = levelName;
#ifdef _WIN32
    std::wstring shortPath(32768, L'\0');
    const DWORD count = GetShortPathNameW(input.projectDirectory.c_str(),
        shortPath.data(), static_cast<DWORD>(shortPath.size()));
    if ( count > 0 && count < shortPath.size() )
    {
        shortPath.resize(count);
        input.shortProjectPath = fs::path(shortPath).string();
    }
#endif
    sed::level::GameLaunchPlan plan;
    try
    {
        plan = sed::level::prepareGameLaunch(input);
    }
    catch ( const std::invalid_argument& error )
    {
        fail(kExitUsage, error.what());
    }
    Json requiredFiles = Json::makeArray();
    for ( const auto& path : plan.requiredFiles )
    {
        requiredFiles.array.push_back(Json::makeString(path.string()));
    }
    Json checks = Json::makeObject();
    checks.set("gameDirectoryExists", Json::makeBool(plan.gameDirectoryExists));
    checks.set("executableExists", Json::makeBool(plan.executableExists));
    checks.set("levelExists", Json::makeBool(plan.levelExists));
    checks.set("episodeExists", Json::makeBool(plan.episodeExists));
    checks.set("installMarkerExists", Json::makeBool(plan.installMarkerExists));
    Json arguments = Json::makeArray();
    for ( const auto& argument : plan.arguments )
    {
        arguments.array.push_back(Json::makeString(argument));
    }
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("launch-plan"));
    out.set("game", Json::makeString(game));
    out.set("engine", Json::makeString(plan.engine == sed::level::GameTestEngine::OpenJKDF2
        ? "OpenJKDF2" : "Retail"));
    out.set("executable", Json::makeString(plan.executable.string()));
    out.set("workingDirectory", Json::makeString(plan.workingDirectory.string()));
    out.set("projectPathToken", Json::makeString(plan.projectPathToken));
    out.set("arguments", std::move(arguments));
    out.set("requiredFiles", std::move(requiredFiles));
    out.set("checks", std::move(checks));
    out.set("ready", Json::makeBool(plan.ready));
    out.set("directMapStart", Json::makeBool(plan.directMapStart));
    out.set("launches", Json::makeBool(false));
    out.set("note", Json::makeString(plan.directMapStart
        ? "Read-only plan for OpenJKDF2 v0.9.9-compatible direct map start; no process was launched and nothing was written."
        : "Read-only retail plan; start a new game and select the test episode in the game menu. No process was launched and nothing was written."));
    return out;
}

struct SnapshotRenderOutcome
{
    sed::render::SoftwareSnapshotResult result{};
    int materialsResolved{};
    int materialsMissing{};
    Json thingPreview{};
    // Baked lighting only: one row per non-master colormap slot.
    Json colormapTints{};
    Json indexedResources{};
    // Loaded MATs over 256 pixels, in view or not. Their size depends on the engine.
    Json largeMaterials{ Json::makeArray() };
};

// The engine and mode whose picture sizes an image or scene shows. Without either, the original game's are kept.
struct PictureSizes
{
    std::optional<sed::level::EngineProfileId> engineProfile{};
    // OpenJedaii's enhanced mode for DroidWorks, which draws the missions with OpenGL.
    bool droidWorksEnhanced{ false };

    [[nodiscard]] bool chosen() const { return engineProfile || droidWorksEnhanced; }

    [[nodiscard]] sed::assets::MatUnitRule rule() const
    {
        return engineProfile ? sed::level::engineProfileSpec(*engineProfile).matUnitRule
                             : sed::assets::MatUnitRule::perPixel;
    }

    // The same choice in a receipt or in an overview's request for replay.
    void describe(Json& out) const
    {
        if ( engineProfile )
        {
            out.set("engineProfile", Json::makeString(std::string(sed::level::engineProfileName(*engineProfile))));
        }
        if ( droidWorksEnhanced )
        {
            out.set("droidWorksEnhanced", Json::makeBool(true));
        }
    }
};

PictureSizes pictureSizes(const Json& request, const sed::Level& level, const bool indexed, const std::string& command)
{
    PictureSizes sizes{};
    if ( const Json* value = request.find("engineProfile") )
    {
        if ( level.kind == sed::ProjectType::IJIM )
        {
            fail(kExitUsage, command + " 'engineProfile' names JK and MotS engines; this is an Infernal Machine level");
        }
        sizes.engineProfile = parseEngineProfileField(*value, level.kind, command.c_str());
        if ( indexed && sizes.rule() != sed::assets::MatUnitRule::perPixel )
        {
            fail(kExitUsage, "indexed8bit draws the original 8-bit renderer; choose a retail engineProfile or omit it");
        }
    }
    if ( const Json* value = request.find("droidWorksEnhanced") )
    {
        if ( value->type != Json::Type::Bool )
        {
            fail(kExitUsage, command + " 'droidWorksEnhanced' must be a boolean");
        }
        sizes.droidWorksEnhanced = value->boolean;
    }
    if ( sizes.droidWorksEnhanced && level.kind != sed::ProjectType::DroidWorks )
    {
        fail(kExitUsage, command + " 'droidWorksEnhanced' needs a DroidWorks level");
    }
    if ( sizes.droidWorksEnhanced
        && sizes.engineProfile.value_or(sed::level::EngineProfileId::OpenJkdf2MotsFixes)
            != sed::level::EngineProfileId::OpenJkdf2MotsFixes )
    {
        fail(kExitUsage, command + " 'droidWorksEnhanced' is a mode of OpenJedaii; set engineProfile to openjedaii or "
            "omit it");
    }
    return sizes;
}

void reportPictureSizes(Json& out, const sed::ProjectType project, const SnapshotRenderOutcome& render,
    const PictureSizes& sizes)
{
    sizes.describe(out);
    if ( render.largeMaterials.array.empty() )
    {
        return;
    }
    out.set("largeMaterials", render.largeMaterials);
    if ( project == sed::ProjectType::DroidWorks )
    {
        if ( !sizes.droidWorksEnhanced )
        {
            out.set("largeMaterialsNote", Json::makeString("MATs over 256 pixels are drawn at the original game's size, "
                "one texture unit per pixel, as OpenJedaii does by default. Its enhanced mode (OpenGL) covers a side "
                "with at most 256 units and then repeats the picture. Set droidWorksEnhanced to see that, or keep the "
                "MATs at 256 pixels."));
        }
    }
    else if ( !sizes.engineProfile )
    {
        out.set("largeMaterialsNote", Json::makeString("MATs over 256 pixels are drawn at the original game's size, one "
            "texture unit per pixel. OpenJKDF2, OpenJedaii and JKWeb cover a side with at most 256 units and then "
            "repeat the picture. Set engineProfile to the engine the level is made for."));
    }
}

void reportIndexedSnapshot(Json& out, const SnapshotRenderOutcome& render, const bool fullbright)
{
    out.set("appliedProfile", Json::makeString("indexed8bit"));
    out.set("renderer", Json::makeString("software-indexed8bit-v1"));
    out.set("target", Json::makeString("JKDF2"));
    out.set("lightingSource", Json::makeString(fullbright ? "fullbright" : "baked-scalar"));
    out.set("indexedResources", render.indexedResources);
}

std::string entryBasename(const std::string& name)
{
    const std::size_t at = name.find_last_of("\\/");
    return lower(at == std::string::npos ? name : name.substr(at + 1));
}

// The indexed profile resolves every selected resource from captured bytes.
SnapshotRenderOutcome renderIndexedSnapshot(const OpenedDocument& doc, const CogArchiveSet& set,
                                             sed::render::SoftwareSnapshotOptions options)
{
    if (doc.level.kind != sed::ProjectType::JKDF2)
        throw std::runtime_error("indexed8bit requires a JKDF2 level");
    constexpr std::size_t maxResourceBytes = 16u * 1024u * 1024u;
    constexpr std::size_t totalBudget = 64u * 1024u * 1024u;
    std::size_t sourceBytes{}, retainedBytes{};
    SnapshotRenderOutcome outcome{};
    outcome.indexedResources = Json::makeArray();
    const auto capture = [&](const std::string& name, const int cmpSlot) -> std::string_view
    {
        const std::string key = entryBasename(name);
        for (std::size_t a = 0; a < set.archives.size(); ++a)
        {
            for (const auto& entry : set.archives[a])
            {
                if (entryBasename(entry.entryName) != key) continue;
                if (entry.text.size() > maxResourceBytes || entry.text.size() > totalBudget - sourceBytes)
                    throw std::runtime_error("indexed8bit source budget exceeded: " + name);
                sourceBytes += entry.text.size();
                Json row = Json::makeObject();
                row.set("archiveIndex", Json::makeNumber(static_cast<double>(a)));
                row.set("entry", Json::makeString(entry.entryName));
                row.set("sha256", Json::makeString(sha256Hex(entry.text)));
                if (cmpSlot >= 0) row.set("colormapSlot", Json::makeNumber(cmpSlot));
                outcome.indexedResources.array.push_back(std::move(row));
                return entry.text;
            }
        }
        throw std::runtime_error("indexed8bit missing resource: " + name);
    };
    auto& slots = options.indexedColormapNames;
    slots = doc.level.colormaps;
    if (slots.empty()) slots.push_back(doc.level.getMasterCMP());
    if (slots.size() > 256) throw std::runtime_error("indexed8bit CMP slot budget exceeded");
    for (const auto& sector : doc.level.sectors)
    {
        if (sector.colormapIndex != -1 || sector.colormap.empty() || lower(sector.colormap) == "none") continue;
        const auto found = std::find_if(slots.begin(), slots.end(), [&](const std::string& slot) {
            return sed::text::iequalsAscii(slot, sector.colormap);
        });
        if (found != slots.end()) continue;
        if (slots.size() >= 256) throw std::runtime_error("indexed8bit CMP slot budget exceeded: " + sector.colormap);
        slots.push_back(sector.colormap);
    }
    for (std::size_t slot = 0; slot < slots.size(); ++slot)
    {
        const auto& name = slots[slot];
        const auto bytes = capture(name, static_cast<int>(slot));
        const auto cmp = sed::assets::parseCmp(std::as_bytes(std::span(bytes)));
        if (!cmp) throw std::runtime_error("indexed8bit invalid or incomplete CMP: " + name);
        options.indexedColormaps.push_back(*cmp);
    }
    std::map<std::string, sed::render::SnapshotMaterial> cache;
    const sed::render::SnapshotMaterialResolver resolve = [&](const std::string_view name)
        -> const sed::render::SnapshotMaterial*
    {
        const auto key = entryBasename(std::string(name));
        if (const auto it = cache.find(key); it != cache.end()) return &it->second;
        if (cache.size() >= 512) throw std::runtime_error("indexed8bit MAT count budget exceeded: " + key);
        const auto bytes = std::as_bytes(std::span(capture(key, -1)));
        sed::render::SnapshotMaterial material;
        try
        {
            material.indexed = sed::assets::MatFile::parseIndexedSnapshotCel({bytes.begin(), bytes.end()});
        }
        catch (const std::runtime_error& error)
        {
            throw std::runtime_error("indexed8bit MAT '" + key + "': " + error.what());
        }
        if (material.indexed->indices.size() > totalBudget - retainedBytes)
            throw std::runtime_error("indexed8bit texture plane budget exceeded: " + key);
        retainedBytes += material.indexed->indices.size();
        return &cache.emplace(key, std::move(material)).first->second;
    };
    options.indexed8bit = true;
    options.maxRasterSamples = 256000000;
    outcome.result = sed::render::renderSoftwareSnapshot(doc.level, resolve, options);
    outcome.materialsResolved = outcome.result.materialsUsed;
    return outcome;
}

// Renders one snapshot PNG in memory. Materials resolve from the
// supplied archives by entry basename; the master palette (level
// World Colormap 0 else dflt.cmp, per getMasterCMP) decodes indexed
// MATs. Unresolvable materials flat-shade and are counted.
SnapshotRenderOutcome renderSnapshotPng(const OpenedDocument& doc, const CogArchiveSet& set,
                                        const sed::render::SnapshotCamera& camera,
                                        const int width, const int height,
                                        const bool fullbright, const bool cullBackFaces,
                                        const bool staticThings,
                                        const sed::render::SnapshotLighting lighting,
                                        const bool drawPlayerStarts, const bool indexed,
                                        const sed::render::UvDiagnosticMode uvDiagnosticMode = sed::render::UvDiagnosticMode::none,
                                        const std::optional<sed::level::LevelFogEntry>& levelFog = std::nullopt,
                                        const std::int32_t levelFogSector = -1,
                                        const bool levelFogUnderwater = false,
                                        const PictureSizes& sizes = {})
{
    if (indexed)
    {
        sed::render::SoftwareSnapshotOptions options{};
        options.width = width;
        options.height = height;
        options.camera = camera;
        options.lighting = lighting;
        options.cullBackFaces = cullBackFaces;
        options.fullbright = fullbright;
        options.levelFog = levelFog;
        options.levelFogSector = levelFogSector;
        options.levelFogUnderwater = levelFogUnderwater;
        return renderIndexedSnapshot(doc, set, std::move(options));
    }
    std::optional<sed::assets::CmpPalette> palette{};
    Json resourceUses = Json::makeArray();
    const auto recordResource = [&](const std::size_t archiveIndex,
                                    const sed::assets::CogScriptCandidate& entry)
    {
        if ( !staticThings ) return;
        Json row = Json::makeObject();
        row.set("archiveIndex", Json::makeNumber(static_cast<double>(archiveIndex)));
        row.set("entry", Json::makeString(entry.entryName));
        row.set("sha256", Json::makeString(sha256Hex(entry.text)));
        resourceUses.array.push_back(std::move(row));
    };
    const std::string master = entryBasename(doc.level.getMasterCMP());
    const sed::assets::CogScriptCandidate* paletteSource = nullptr;
    std::size_t paletteArchive{};
    for ( std::size_t a = 0; a < set.archives.size(); ++a )
    {
        for (const auto& e : set.archives[a])
        {
            if (entryBasename(e.entryName) == master)
            {
                std::vector<std::byte> raw(e.text.size());
                for (std::size_t i = 0; i < raw.size(); ++i) raw[i] = static_cast<std::byte>(e.text[i]);
                palette = sed::assets::parseCmpPalette(raw);
                paletteSource = &e;
                paletteArchive = a;
            }
        }
    }
    if ( paletteSource ) recordResource(paletteArchive, *paletteSource);
    std::map<std::string, sed::render::SnapshotMaterial> cache{};
    std::size_t textureSourceBytes{};
    std::size_t textureDecodedBytes{};
    constexpr std::size_t maxTextureBytes = 64u * 1024u * 1024u;
    Json materialIssues = Json::makeArray();
    std::map<std::string, bool> tried{};
    const sed::render::SnapshotMaterialResolver resolver =
        [&](const std::string_view name) -> const sed::render::SnapshotMaterial* {
        const std::string key = entryBasename(std::string(name));
        if (auto it = cache.find(key); it != cache.end()) return &it->second;
        if ( tried.contains(key) ) return nullptr;
        if ( staticThings && tried.size() >= 512 )
            throw std::runtime_error("snapshot: texture lookup budget exceeded");
        tried[key] = true;
        for ( std::size_t a = 0; a < set.archives.size(); ++a )
        {
            for (const auto& e : set.archives[a])
            {
                if (entryBasename(e.entryName) != key) continue;
                if ( staticThings )
                {
                    if ( e.text.size() > 16u * 1024u * 1024u
                        || e.text.size() > maxTextureBytes - textureSourceBytes )
                        throw std::runtime_error("snapshot: texture source budget exceeded");
                    textureSourceBytes += e.text.size();
                    recordResource(a, e);
                }
                try
                {
                    std::vector<std::byte> raw(e.text.size());
                    for (std::size_t i = 0; i < raw.size(); ++i) raw[i] = static_cast<std::byte>(e.text[i]);
                    const sed::assets::MatFile mat = sed::assets::MatFile::parse(
                        std::move(raw), palette ? &*palette : nullptr);
                    sed::render::SnapshotMaterial material{};
                    if ( staticThings )
                    {
                        const auto& cel = mat.cel(0);
                        const auto decoded = static_cast<std::uint64_t>(cel.width)
                            * static_cast<std::uint64_t>(cel.height) * 4u;
                        if ( cel.width <= 0 || cel.height <= 0 || decoded > maxTextureBytes - textureDecodedBytes )
                            fail(kExitInput, "snapshot: decoded texture cache budget exceeded");
                        textureDecodedBytes += static_cast<std::size_t>(decoded);
                    }
                    material.image = mat.decodeCelRgba8(0);
                    material.trueColor = mat.isTrueColor();
                    material.alphaBpp = static_cast<std::int32_t>(mat.colorInfo().alphaBPP);
                    auto [it, inserted] = cache.emplace(key, std::move(material));
                    return &it->second;
                }
                catch (const std::exception& error)
                {
                    if ( staticThings )
                    {
                        Json issue = Json::makeObject();
                        issue.set("resource", Json::makeString(key));
                        issue.set("status", Json::makeString("invalid-material"));
                        issue.set("message", Json::makeString(error.what()));
                        materialIssues.array.push_back(std::move(issue));
                    }
                    return nullptr;
                }
            }
        }
        if ( staticThings )
        {
            Json issue = Json::makeObject();
            issue.set("resource", Json::makeString(key));
            issue.set("status", Json::makeString("missing-material"));
            materialIssues.array.push_back(std::move(issue));
        }
        return nullptr;
    };
    sed::render::SoftwareSnapshotOptions options{};
    options.width = width;
    options.height = height;
    options.camera = camera;
    options.fullbright = fullbright;
    options.cullBackFaces = cullBackFaces;
    options.lighting = lighting;
    options.uvDiagnostic = (uvDiagnosticMode != sed::render::UvDiagnosticMode::none);
    options.uvDiagnosticMode = uvDiagnosticMode;
    options.levelFog = levelFog;
    options.levelFogSector = levelFogSector;
    options.levelFogUnderwater = levelFogUnderwater;
    options.matUnitRule = sizes.rule();
    options.droidWorksEnhanced = sizes.droidWorksEnhanced;
    SnapshotRenderOutcome outcome{};
    if ( lighting == sed::render::SnapshotLighting::baked )
    {
        // The hardware renderer multiplies a sector on any colormap but the
        // master (slot 0) by that colormap's header tint. Each slot's CMP
        // resolves like a material: first archive/entry basename match.
        outcome.colormapTints = Json::makeArray();
        options.colormapTints.assign(doc.level.colormaps.size(), sed::ColorF{ 1.0f, 1.0f, 1.0f });
        for ( std::size_t slot = 1; slot < doc.level.colormaps.size(); ++slot )
        {
            const std::string key = entryBasename(doc.level.colormaps[slot]);
            Json row = Json::makeObject();
            row.set("colormap", Json::makeNumber(static_cast<double>(slot)));
            row.set("name", Json::makeString(doc.level.colormaps[slot]));
            std::string status = "missing";
            for ( std::size_t a = 0; a < set.archives.size() && status == "missing"; ++a )
            {
                for ( const auto& e : set.archives[a] )
                {
                    if ( entryBasename(e.entryName) != key ) continue;
                    recordResource(a, e);
                    const auto tint = sed::assets::parseCmpTint(std::as_bytes(std::span(e.text.data(), e.text.size())));
                    if ( !tint )
                    {
                        status = "invalid";
                        break;
                    }
                    status = "resolved";
                    options.colormapTints[slot] = sed::ColorF{ tint->r, tint->g, tint->b };
                    Json rgb = Json::makeArray();
                    rgb.array.push_back(Json::makeNumber(tint->r));
                    rgb.array.push_back(Json::makeNumber(tint->g));
                    rgb.array.push_back(Json::makeNumber(tint->b));
                    row.set("tint", std::move(rgb));
                    break;
                }
            }
            row.set("status", Json::makeString(status));
            outcome.colormapTints.array.push_back(std::move(row));
        }
    }
    sed::render::SnapshotThingScene things;
    if ( staticThings )
    {
        // A converted level may have hundreds of small, independently named
        // architecture models. Index only visual assets, once per archive set.
        // try_emplace preserves the old first-archive, first-entry precedence.
        using VisualEntry = std::pair<std::size_t, const sed::assets::CogScriptCandidate*>;
        std::map<std::string, VisualEntry> visuals;
        for ( std::size_t a = 0; a < set.archives.size(); ++a )
        {
            for ( const auto& entry : set.archives[a] )
            {
                auto key = entryBasename(entry.entryName);
                if ( key.ends_with(".3do") || key.ends_with(".spr") )
                {
                    visuals.try_emplace(std::move(key), a, &entry);
                }
            }
        }
        const sed::render::SnapshotThingResourceResolver resources = [&](const std::string_view name)
            -> std::optional<std::string_view>
        {
            const auto found = visuals.find(entryBasename(std::string(name)));
            if ( found == visuals.end() ) return std::nullopt;
            const auto& [archive, entry] = found->second;
            recordResource(archive, *entry);
            return entry->text;
        };
        sed::render::SnapshotThingOptions thingOptions;
        thingOptions.drawPlayerStarts = drawPlayerStarts;
        things = sed::render::prepareSnapshotThings(doc.level, camera, resources,
            sed::render::SnapshotThingLimits::forIndexedArchives(), thingOptions);
        options.maxRasterSamples = 256000000;
    }
    outcome.result = sed::render::renderSoftwareSnapshot(doc.level, resolver, options, things.geometry);
    // IJIM stores whole pictures. In the other games the size of a large MAT depends on where the level is played.
    if ( doc.level.kind != sed::ProjectType::IJIM )
    {
        const auto matUnitRule =
            sed::level::matUnitRuleFor(doc.level.kind, options.matUnitRule, options.droidWorksEnhanced);
        for ( const auto& [name, material] : cache )
        {
            const auto& picture = material.image;
            if ( std::max(picture.width, picture.height) <= sed::assets::kStd3DValidDimensionClamp )
            {
                continue;
            }
            Json row = Json::makeObject();
            row.set("material", Json::makeString(name));
            row.set("width", Json::makeNumber(picture.width));
            row.set("height", Json::makeNumber(picture.height));
            Json units = Json::makeArray();
            units.array = { Json::makeNumber(sed::assets::matUnits(picture.width, matUnitRule)),
                Json::makeNumber(sed::assets::matUnits(picture.height, matUnitRule)) };
            row.set("units", std::move(units));
            outcome.largeMaterials.array.push_back(std::move(row));
        }
    }
    if ( staticThings )
    {
        Json report = Json::makeObject();
        report.set("profile", Json::makeString("static-lod0-cel0-sector-ambient"));
        report.set("playerStarts", Json::makeString(drawPlayerStarts ? "draw" : "omit"));
        report.set("modelsPrepared", Json::makeNumber(static_cast<double>(things.models)));
        report.set("spritesPrepared", Json::makeNumber(static_cast<double>(things.sprites)));
        report.set("surfacesSubmitted", Json::makeNumber(outcome.result.thingSurfacesSubmitted));
        report.set("trianglesSubmitted", Json::makeNumber(outcome.result.thingTrianglesSubmitted));
        report.set("rasterSamples", Json::makeNumber(static_cast<double>(outcome.result.rasterSamples)));
        report.set("gameplayVerified", Json::makeBool(false));
        report.set("engineRenderingParity", Json::makeBool(false));
        report.set("resourceSelection", Json::makeString("first archive/entry basename match; master CMP last match (legacy policy)"));
        report.set("resolvedResources", std::move(resourceUses));
        report.set("materialIssues", std::move(materialIssues));
        Json rows = Json::makeArray();
        for ( const auto& item : things.diagnostics )
        {
            Json row = Json::makeObject();
            row.set("thingIndex", Json::makeNumber(static_cast<double>(item.thingIndex)));
            row.set("resource", Json::makeString(item.resource));
            row.set("status", Json::makeString(item.status));
            row.set("message", Json::makeString(item.message));
            rows.array.push_back(std::move(row));
        }
        report.set("diagnostics", std::move(rows));
        outcome.thingPreview = std::move(report);
    }
    outcome.materialsResolved = outcome.result.materialsUsed;
    outcome.materialsMissing = outcome.result.materialsMissing;
    return outcome;
}

// "ambient" (default): each surface by its sector's ambient light.
// "baked": each corner by its stored light, as the game combines it.
bool snapshotIndexedProfile(const Json& request, const bool staticThings)
{
    const auto* value = request.find("renderProfile");
    if (!value) return false;
    if (value->type != Json::Type::String || (value->str != "indexed8bit" && value->str != "software-v1"))
        fail(kExitUsage, "renderProfile must be indexed8bit or software-v1");
    if (value->str == "indexed8bit" && staticThings)
        fail(kExitUsage, "indexed8bit supports world surfaces only");
    return value->str == "indexed8bit";
}

sed::render::SnapshotLighting snapshotLighting(const Json& request, const std::string& command, const bool indexed)
{
    const Json* value = request.find("lighting");
    const bool fullbright = request.find("fullbright") && request.find("fullbright")->boolean;
    if (indexed && value && value->str == "ambient")
        fail(kExitUsage, "indexed8bit requires baked light or fullbright");
    if (!value) return indexed && !fullbright ? sed::render::SnapshotLighting::baked
                                              : sed::render::SnapshotLighting::sectorAmbient;
    if ( value->type != Json::Type::String || (value->str != "ambient" && value->str != "baked") )
        fail(kExitUsage, command + " 'lighting' must be ambient or baked");
    return value->str == "baked" ? sed::render::SnapshotLighting::baked
                                 : sed::render::SnapshotLighting::sectorAmbient;
}

const char* snapshotLightingName(const sed::render::SnapshotLighting lighting)
{
    return lighting == sed::render::SnapshotLighting::baked ? "baked" : "ambient";
}

bool snapshotStaticThings(const Json& request)
{
    const Json* mode = request.find("thingMode");
    if ( !mode ) return false;
    if ( mode->type != Json::Type::String || (mode->str != "none" && mode->str != "static") )
        fail(kExitUsage, "thingMode must be none or static");
    return mode->str == "static";
}

// Player starts are spawn points; the game never draws one in front of the
// player's eyes. Omitted unless the request asks to see where spawns are.
bool snapshotDrawPlayerStarts(const Json& request, const bool staticThings)
{
    const Json* value = request.find("playerStarts");
    if ( !value ) return false;
    if ( value->type != Json::Type::String || (value->str != "omit" && value->str != "draw") )
        fail(kExitUsage, "playerStarts must be omit or draw");
    if ( !staticThings ) fail(kExitUsage, "playerStarts requires thingMode static");
    return value->str == "draw";
}

Json cmdItemPlacementCheck(const std::vector<std::string>& args)
{
    if (args.size() != 2) fail(kExitUsage, "item-placement-check requires <level> <request.json|->");
    const auto request = readRequest(args[1]);
    if (!request.isObject()) fail(kExitUsage, "item-placement-check request must be an object");
    checkSchemaVersion(request);
    const auto* slots = request.find("things");
    if (!slots || slots->type != Json::Type::Array || slots->array.empty() || slots->array.size() > 128)
        fail(kExitUsage, "item-placement-check requires 1..128 Thing indices");
    const auto* support = request.find("supportThings");
    const auto doc = openDocument(args[0], detail::legacyPathBytes,
        { .preserveDuplicateTemplates = support && !support->array.empty() });
    checkRevision(doc, request);
    if (doc.level.kind != sed::ProjectType::JKDF2 && doc.level.kind != sed::ProjectType::MOTS)
        fail(kExitUsage, "item-placement-check requires a JK or MotS level");
    if (doc.level.templates.size() > 1024) fail(kExitUsage, "item-placement-check template budget exceeded");
    std::set<std::size_t> selected;
    for (const auto& slot : slots->array)
        if (slot.type != Json::Type::Number || !std::isfinite(slot.number) || slot.number < 0
            || slot.number >= static_cast<double>(doc.level.things.size()) || std::floor(slot.number) != slot.number
            || !selected.insert(static_cast<std::size_t>(slot.number)).second)
            fail(kExitUsage, "item-placement-check requires distinct valid integer Thing indices");
    std::set<std::size_t> supportSlots;
    if (support)
    {
        if (support->type != Json::Type::Array || support->array.size() > 128)
            fail(kExitUsage, "supportThings must be an array of at most 128 Thing indices");
        for (const auto& slot : support->array)
            if (slot.type != Json::Type::Number || !std::isfinite(slot.number) || slot.number < 0
                || slot.number >= static_cast<double>(doc.level.things.size()) || std::floor(slot.number) != slot.number
                || selected.contains(static_cast<std::size_t>(slot.number))
                || !supportSlots.insert(static_cast<std::size_t>(slot.number)).second)
                fail(kExitUsage, "supportThings require distinct valid Thing indices outside things");
    }
    const auto resources = loadCogArchives(request);
    std::map<std::string, const sed::assets::CogScriptCandidate*> models;
    for (const auto& archive : resources.archives)
        for (const auto& entry : archive)
            if (const auto name = entryBasename(entry.entryName); name.ends_with(".3do"))
                models.try_emplace(name, &entry);
    Json items = Json::makeArray();
    std::size_t work = 0, bytes = 0;
    const auto charge = [&](const std::size_t count) {
        if (count > 1000000 - work) fail(kExitUsage, "item-placement-check geometry budget exceeded");
        work += count;
    };
    const auto capture = [&](const sed::assets::CogScriptCandidate& entry, const bool nativeCollision) {
        if (entry.text.size() > 8 * 1024 * 1024 || (bytes += entry.text.size()) > 64 * 1024 * 1024)
            fail(kExitUsage, "item-placement-check model byte budget exceeded");
        const auto source = std::as_bytes(std::span(entry.text));
        return nativeCollision ? sed::assets::loadCheckedModel3doCollision(source)
                               : sed::assets::loadCheckedModel3doBindPose(source);
    };
    struct SupportTriangle
    {
        std::size_t thing;
        std::int32_t sector;
        std::array<sed::TVector, 3> vertices;
        std::string_view sha256;
    };
    std::vector<SupportTriangle> triangles;
    std::map<std::size_t, std::string> supportHashes;
    const sed::level::TemplateChainIndex templateIndex(doc.level);
    std::set<std::int32_t> unresolvedSectors;
    for (const auto index : supportSlots)
    {
        const auto& thing = doc.level.things[index];
        if (thing.sector < 0 || static_cast<std::size_t>(thing.sector) >= doc.level.sectors.size())
            fail(kExitUsage, "supportThings contains a Thing with an invalid sector");
        const auto& leaf = thing.templateName.empty() ? thing.name : thing.templateName;
        const auto chain = templateIndex.resolve(leaf);
        if (!leaf.empty() && !chain)
        {
            unresolvedSectors.insert(thing.sector);
            continue;
        }
        const auto value = [&](const std::string_view field) -> const sed::TplValue* {
            for (auto it = thing.values.rbegin(); it != thing.values.rend(); ++it)
                if (sed::text::iequalsAscii(it->name, field)) return &*it;
            return chain ? sed::level::findTemplateChainField(*chain, field) : nullptr;
        };
        const auto text = [&](const std::string_view field) {
            const auto* v = value(field);
            return v ? (v->stringValue.empty() ? v->asString() : v->stringValue) : std::string{};
        };
        const auto movement = lower(text("move"));
        const auto* flags = value("thingflags");
        const auto collide = parseThingCollisionMode(text("collide"));
        auto modelName = lower(text("model3d"));
        if (modelName.empty()) modelName = lower(text("model3do"));
        if (!modelName.empty() && !modelName.ends_with(".3do")) modelName += ".3do";
        const auto found = models.find(entryBasename(modelName));
        const auto* asset = found == models.end() ? nullptr : found->second;
        const auto cog = text("cog");
        if (lower(text("type")) != "cog" || !flags || (flags->intValue & 0x40) == 0
            || collide != 3
            || (movement != "none" && movement != "path")
            || (movement == "path" && (value("frame") || value("numframes")))
            || (!cog.empty() && lower(cog) != "none")
            || value("vel") || value("angvel") || value("puppet") || !asset
            || !std::isfinite(thing.x) || !std::isfinite(thing.y) || !std::isfinite(thing.z)
            || !std::isfinite(thing.pch) || !std::isfinite(thing.yaw) || !std::isfinite(thing.rol))
        { unresolvedSectors.insert(thing.sector); continue; }
        sed::assets::Model3do model;
        try { model = capture(*asset, true); }
        catch (const AgentError&) { throw; }
        catch (const std::runtime_error&) { unresolvedSectors.insert(thing.sector); continue; }
        if (model.insertOffset.x != 0 || model.insertOffset.y != 0 || model.insertOffset.z != 0
            || model.geosetCount != 1)
        { unresolvedSectors.insert(thing.sector); continue; }
        const auto& hash = supportHashes.emplace(index, sha256Hex(asset->text)).first->second;
        const auto transform = sed::TMatrix43::Create({thing.x, thing.y, thing.z}, {thing.pch, thing.yaw, thing.rol});
        charge(model.meshes.size());
        for (const auto& mesh : model.meshes)
        {
            charge(mesh.faces.size());
            if (mesh.faceNormals.size() != mesh.faces.size()) { unresolvedSectors.insert(thing.sector); continue; }
            for (std::size_t faceIndex = 0; faceIndex < mesh.faces.size(); ++faceIndex)
            {
                // An invisible authored face still supplies geometry for collide=3.
                const auto& face = mesh.faces[faceIndex];
                if (face.vertices.size() != 3) { unresolvedSectors.insert(thing.sector); continue; }
                std::array<sed::TVector, 3> vertices{};
                bool valid = true;
                for (std::size_t i = 0; i < vertices.size(); ++i)
                {
                    const auto v = face.vertices[i];
                    if (v < 0 || static_cast<std::size_t>(v) >= mesh.vertices.size()) { valid = false; break; }
                    const auto& p = mesh.vertices[static_cast<std::size_t>(v)];
                    vertices[i] = transform.TransformPoint({p.x, p.y, p.z});
                    valid &= std::isfinite(vertices[i].x) && std::isfinite(vertices[i].y) && std::isfinite(vertices[i].z);
                }
                if (!valid) { unresolvedSectors.insert(thing.sector); continue; }
                const auto winding = (vertices[1] - vertices[0]).cross(vertices[2] - vertices[0]);
                const auto length = std::hypot(winding.x, winding.y, winding.z);
                if (length == 0 || !std::isfinite(length)) { unresolvedSectors.insert(thing.sector); continue; }
                const auto normal = transform.TransformVector(mesh.faceNormals[faceIndex]);
                // Native contact uses the authored normal. Allow decimal rounding
                // of a unit vector while refusing contradictory or unusable planes.
                const auto normalError = std::hypot(winding.x / length - normal.x, winding.y / length - normal.y,
                    winding.z / length - normal.z);
                if (!std::isfinite(normalError) || normalError > 0.001)
                { unresolvedSectors.insert(thing.sector); continue; }
                if (std::abs(vertices[1].z - vertices[0].z) > 1e-6
                    || std::abs(vertices[2].z - vertices[0].z) > 1e-6) continue;
                if (winding.z > 1e-6) triangles.push_back({index, thing.sector, vertices, hash});
                if (triangles.size() > 65536) fail(kExitUsage, "supportThings triangle budget exceeded");
            }
        }
    }
    for (const auto index : selected)
    {
        const auto& thing = doc.level.things[index];
        Json row = Json::makeObject();
        row.set("thing", Json::makeNumber(static_cast<double>(index)));
        const auto finish = [&](const char* status) {
            row.set("status", Json::makeString(status));
            items.array.push_back(std::move(row));
        };
        const auto get = [&](const std::string_view field) {
            const auto* v = sed::level::thingFindValue(doc.level, thing, field);
            return v ? (v->stringValue.empty() ? v->asString() : v->stringValue) : std::string{};
        };
        const auto type = lower(get("type"));
        if (type != "item") { finish(type.empty() ? "typeUnresolved" : "notAnItem"); continue; }
        if (thing.sector < 0 || static_cast<std::size_t>(thing.sector) >= doc.level.sectors.size()
            || !std::isfinite(thing.x) || !std::isfinite(thing.y) || !std::isfinite(thing.z)
            || !std::isfinite(thing.pch) || !std::isfinite(thing.yaw) || !std::isfinite(thing.rol))
        { finish("invalidPlacement"); continue; }
        auto name = lower(get("model3d"));
        if (name.empty()) name = lower(get("model3do"));
        if (!name.empty() && !name.ends_with(".3do")) name += ".3do";
        const auto found = models.find(entryBasename(name));
        if (found == models.end()) { finish("modelUnresolved"); continue; }
        const auto& entry = *found->second;
        row.set("model", Json::makeString(entry.entryName));
        row.set("modelSha256", Json::makeString(sha256Hex(entry.text)));
        sed::assets::Model3do model;
        try
        {
            model = capture(entry, false);
        }
        catch ( const AgentError& )
        {
            throw;
        }
        catch ( const std::runtime_error& )
        {
            finish("modelUnresolved");
            continue;
        }
        const auto transform = sed::TMatrix43::Create({thing.x, thing.y, thing.z}, {thing.pch, thing.yaw, thing.rol});
        std::optional<sed::TVector> low;
        bool invalid = false;
        charge(model.meshes.size());
        for (const auto& mesh : model.meshes)
        {
            if (!mesh.geo) continue;
            charge(mesh.faces.size());
            for (const auto& face : mesh.faces)
            {
                if (!face.geo || face.vertices.size() < 3) continue;
                charge(face.vertices.size());
                for (const auto i : face.vertices)
                {
                    if (i < 0 || static_cast<std::size_t>(i) >= mesh.vertices.size()) { invalid = true; continue; }
                    const auto& v = mesh.vertices[static_cast<std::size_t>(i)];
                    const auto p = transform.TransformPoint({v.x, v.y, v.z});
                    if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z)) invalid = true;
                    else if (!low || p.z < low->z) low = p;
                }
            }
        }
        if (invalid || !low) { finish("modelUnresolved"); continue; }
        Json lowestVertex = Json::makeArray();
        for (const auto component : {low->x, low->y, low->z})
            lowestVertex.array.push_back(Json::makeNumber(component));
        row.set("lowestVertex", std::move(lowestVertex));
        const auto& sector = doc.level.sectors[static_cast<std::size_t>(thing.sector)];
        std::optional<double> floor;
        bool ambiguous = false;
        constexpr double eps = 1e-6;
        charge(sector.surfaces.size());
        std::size_t floorIndex = 0;
        for (std::size_t faceIndex = 0; faceIndex < sector.surfaces.size(); ++faceIndex)
        {
            const auto& face = sector.surfaces[faceIndex];
            if (!(face.surfaceFlags & sed::SF_Floor) || face.adjoin || !(face.normal.z > 0.999)
                || face.vertices.size() < 3 || face.vertices.size() > 24) continue;
            bool valid = true, positive = false, negative = false;
            double height = 0, area = 0;
            charge(face.vertices.size());
            for (std::size_t i = 0; i < face.vertices.size(); ++i)
            {
                const auto a = face.vertices[i], b = face.vertices[(i+1) % face.vertices.size()];
                if (a < 0 || b < 0 || static_cast<std::size_t>(std::max(a,b)) >= sector.vertices.size())
                { valid = false; break; }
                const auto& p = sector.vertices[static_cast<std::size_t>(a)];
                const auto& q = sector.vertices[static_cast<std::size_t>(b)];
                if (i == 0) height = p.z;
                if (!std::isfinite(p.z) || std::abs(p.z - height) > eps || std::abs(height - thing.z) > 0.5)
                { valid = false; break; }
                const double e = (q.x-p.x)*(low->y-p.y) - (q.y-p.y)*(low->x-p.x);
                positive |= e > eps;
                negative |= e < -eps;
                area += p.x*q.y - q.x*p.y;
            }
            if (!valid || (positive && negative) || !std::isfinite(area) || std::abs(area) < eps) continue;
            ambiguous |= floor && std::abs(*floor - height) > eps;
            if (!floor) { floor = height; floorIndex = faceIndex; }
        }
        if (unresolvedSectors.contains(thing.sector)) { finish("supportThingUnresolved"); continue; }
        const SupportTriangle* support = nullptr;
        charge(triangles.size());
        for (const auto& tri : triangles)
        {
            const double z = tri.vertices[0].z;
            if (tri.sector != thing.sector || std::abs(thing.z - z) > 0.5) continue;
            bool inside = true;
            for (std::size_t edge = 0; edge < 3; ++edge)
            {
                const auto& p = tri.vertices[edge];
                const auto& q = tri.vertices[(edge + 1) % 3];
                const double value = (q.x-p.x)*(low->y-p.y) - (q.y-p.y)*(low->x-p.x);
                if (!std::isfinite(value) || value < -eps) { inside = false; break; }
            }
            if (!inside) continue;
            ambiguous |= floor && std::abs(*floor - z) > eps;
            ambiguous |= support && support->thing != tri.thing;
            if (!floor) { floor = z; support = &tri; }
        }
        if (ambiguous) { finish("floorAmbiguous"); continue; }
        if (!floor) { finish("floorUnresolved"); continue; }
        row.set("sector", Json::makeNumber(thing.sector));
        if (support)
        {
            row.set("supportThing", Json::makeNumber(static_cast<double>(support->thing)));
            row.set("supportModelSha256", Json::makeString(std::string(support->sha256)));
            row.set("supportGeometryBasis", Json::makeString("rawGeoset0"));
        }
        else row.set("surface", Json::makeNumber(static_cast<double>(floorIndex)));
        row.set("floorZ", Json::makeNumber(*floor));
        row.set("clearance", Json::makeNumber(low->z - *floor));
        const bool below = low->z < *floor - 1e-4;
        finish(support ? (below ? "belowColliderAtSample" : "notBelowColliderAtSample")
                       : (below ? "belowSectorFloor" : "notBelowSectorFloorAtSample"));
    }
    Json report = Json::makeObject();
    report.set("command", Json::makeString("item-placement-check"));
    report.set("inputSha256", Json::makeString(doc.inputSha256));
    report.set("resourceRevision", Json::makeString(resources.revision));
    report.set("profile", Json::makeString("static-lod0-lowest-vertex-horizontal-sector-floor"));
    report.set("collisionThingsEvaluated", Json::makeBool(!triangles.empty()));
    report.set("supportThingsRequested", Json::makeNumber(static_cast<double>(supportSlots.size())));
    report.set("gameplayVerified", Json::makeBool(false));
    report.set("items", std::move(items));
    return report;
}


Json cmdSnapshot(const std::vector<std::string>& args)
{
    if (args.size() < 3) fail(kExitUsage, "snapshot requires <level> <snapshot.json|-> <new-output.png>");
    // D-08 request contract is validated before the renderer refusal:
    // projection selects exactly one of fieldOfViewDegrees /
    // orthographicHeight, and image dimensions are bounded.
    const Json request = readRequest(args[1]);
    if (!request.isObject()) fail(kExitUsage, "snapshot request must be a JSON object");
    checkSchemaVersion(request);
    const bool staticThings = snapshotStaticThings(request);
    const bool indexed = snapshotIndexedProfile(request, staticThings);
    const bool drawPlayerStarts = snapshotDrawPlayerStarts(request, staticThings);
    long long width = 0, height = 0;
    if (request.find("width")) width = requiredInt(request, "width", "snapshot request");
    if (request.find("height")) height = requiredInt(request, "height", "snapshot request");
    if ((width && (width < 64 || width > 2048)) || (height && (height < 64 || height > 2048)))
        fail(kExitUsage, "snapshot width/height must be within 64..2048");
    if (width && height && width * height > 2097152)
        fail(kExitUsage, "snapshot pixel budget exceeded (max 2097152)");
    std::string projection = "perspective";
    if (auto p = optionalString(request, "projection")) projection = lower(*p);
    if (projection != "perspective" && projection != "orthographic")
        fail(kExitUsage, "snapshot 'projection' must be perspective or orthographic");
    const Json* fov = request.find("fieldOfViewDegrees");
    const Json* ortho = request.find("orthographicHeight");
    if (fov && fov->type != Json::Type::Number) fail(kExitUsage, "snapshot 'fieldOfViewDegrees' must be a number");
    if (fov && (fov->number <= 0.0 || fov->number >= 180.0))
        fail(kExitUsage, "snapshot 'fieldOfViewDegrees' must be within (0, 180)");
    if (ortho && ortho->type != Json::Type::Number) fail(kExitUsage, "snapshot 'orthographicHeight' must be a number");
    if (ortho && (ortho->number < 0.001 || ortho->number > 1000000.0))
        fail(kExitUsage, "snapshot 'orthographicHeight' must be within 0.001..1000000");
    if (projection == "orthographic" && !ortho)
        fail(kExitUsage, "snapshot orthographic projection requires 'orthographicHeight'");
    if (projection == "orthographic" && fov)
        fail(kExitUsage, "snapshot orthographic projection refuses 'fieldOfViewDegrees'");
    if (projection == "perspective" && ortho)
        fail(kExitUsage, "snapshot perspective projection refuses 'orthographicHeight'");
    for (const char* key : { "fullbright", "cullBackFaces" })
    {
        if (const Json* b = request.find(key); b && b->type != Json::Type::Bool)
            fail(kExitUsage, std::string("snapshot '") + key + "' must be a boolean");
    }
    sed::render::UvDiagnosticMode uvDiagMode = sed::render::UvDiagnosticMode::none;
    if ( const Json* diagnostic = request.find("uvDiagnostic") )
    {
        if ( diagnostic->type == Json::Type::Bool )
        {
            uvDiagMode = diagnostic->boolean
                ? sed::render::UvDiagnosticMode::ruler
                : sed::render::UvDiagnosticMode::none;
        }
        else if ( diagnostic->type == Json::Type::String )
        {
            const std::string modeStr = lower(diagnostic->str);
            if ( modeStr == "none" ) uvDiagMode = sed::render::UvDiagnosticMode::none;
            else if ( modeStr == "ruler" ) uvDiagMode = sed::render::UvDiagnosticMode::ruler;
            else if ( modeStr == "asymmetric-f" ) uvDiagMode = sed::render::UvDiagnosticMode::asymmetricF;
            else fail(kExitUsage, "snapshot 'uvDiagnostic' string must be \"none\", \"ruler\" or \"asymmetric-f\"");
        }
        else
        {
            fail(kExitUsage, "snapshot 'uvDiagnostic' must be a boolean or \"none\"|\"ruler\"|\"asymmetric-f\"");
        }
    }
    if ( indexed && uvDiagMode != sed::render::UvDiagnosticMode::none )
    {
        fail(kExitUsage, "uvDiagnostic is not an indexed8bit render");
    }
    const sed::render::SnapshotLighting lighting = snapshotLighting(request, "snapshot", indexed);
    // Render with the built-in software renderer (world surfaces
    // only; the outcome reports the scope). A PNG is written only
    // when rasterization actually happened.
    const auto doc = openDocument(args[0]);
    const auto sizes = pictureSizes(request, doc.level, indexed, "snapshot");
    CogArchiveSet set;
    if (request.find("resourceArchives")) set = loadCogArchives(request);
    if (!width || !height) fail(kExitUsage, "snapshot requires integer 'width' and 'height'");
    bool fullbright = false;
    if (const Json* b = request.find("fullbright")) fullbright = b->boolean;
    bool cullBackFaces = false;
    if (const Json* b = request.find("cullBackFaces")) cullBackFaces = b->boolean;
    if ( fullbright && lighting == sed::render::SnapshotLighting::baked )
        fail(kExitUsage, "snapshot 'fullbright' and baked 'lighting' contradict each other; choose one");

    sed::render::SnapshotCamera camera{};
    camera.orthographic = (projection == "orthographic");
    if (fov) camera.fieldOfViewDegrees = fov->number;
    if (ortho) camera.orthographicHeight = ortho->number;
    const Json* camObj = request.find("camera");
    if (camObj)
    {
        if (!camObj->isObject()) fail(kExitUsage, "snapshot 'camera' must be an object");
        auto vec3Field = [&](const char* key, sed::TVector& outVec) {
            const Json* v = camObj->find(key);
            if (!v || v->type != Json::Type::Array || v->array.size() != 3)
                fail(kExitUsage, std::string("snapshot camera requires '") + key + "' [x,y,z]");
            for (int i = 0; i < 3; ++i)
            {
                if (v->array[i].type != Json::Type::Number)
                    fail(kExitUsage, std::string("snapshot camera '") + key + "' must be numbers");
            }
            outVec = sed::TVector{ v->array[0].number, v->array[1].number, v->array[2].number };
        };
        vec3Field("position", camera.position);
        vec3Field("target", camera.target);
        if (const Json* n = camObj->find("nearPlane"))
        {
            if (n->type != Json::Type::Number) fail(kExitUsage, "snapshot camera 'nearPlane' must be a number");
            camera.nearPlane = n->number;
        }
        if (const Json* fr = camObj->find("farPlane"))
        {
            if (fr->type != Json::Type::Number) fail(kExitUsage, "snapshot camera 'farPlane' must be a number");
            camera.farPlane = fr->number;
        }
    }
    else
    {
        // No explicit camera: auto-frame like overview (wren fit).
        try
        {
            const auto bounds = sed::level::worldSurfaceBounds(doc.level);
            if (!bounds) fail(kExitInput, "snapshot: level has no drawn world surfaces to frame");
            const auto framed = sed::level::computeOverviewCamera(
                *bounds,
                camera.orthographic ? sed::level::kOverviewOverhead : sed::level::kOverviewThreeQuarter,
                sed::level::kOverviewWren, static_cast<int>(width), static_cast<int>(height),
                sed::level::kOverviewDefaultMargin);
            camera.position = framed.position;
            camera.target = framed.target;
            camera.nearPlane = framed.nearPlane;
            camera.farPlane = framed.farPlane;
            if (camera.orthographic && !ortho) camera.orthographicHeight = framed.orthographicHeight;
            if (!camera.orthographic && !fov) camera.fieldOfViewDegrees = framed.fieldOfViewDegrees;
        }
        catch (const std::invalid_argument& e) { fail(kExitUsage, std::string("snapshot: ") + e.what()); }
        catch (const std::runtime_error& e) { fail(kExitInput, std::string("snapshot: ") + e.what()); }
    }

    std::int32_t fogSector = -1;
    bool fogUnderwater = false;
    std::string fogLevelKey{};
    const auto levelFog = resolveSnapshotFogOption(
        request, doc.level, fs::path(args[0]), camera.position, fogSector, fogUnderwater, fogLevelKey);

    SnapshotRenderOutcome rendered;
    try
    {
        rendered = renderSnapshotPng(doc, set, camera, static_cast<int>(width),
                                     static_cast<int>(height), fullbright, cullBackFaces, staticThings, lighting,
                                     drawPlayerStarts, indexed, uvDiagMode, levelFog, fogSector, fogUnderwater,
                                     sizes);
    }
    catch (const std::invalid_argument& e) { fail(kExitUsage, std::string("snapshot: ") + e.what()); }
    catch (const std::runtime_error& e) { fail(kExitInput, std::string("snapshot: ") + e.what()); }

    const fs::path outputPath = args[2];
    if (fs::exists(outputPath)) fail(kExitRefusal, "snapshot output already exists; refusing to overwrite");
    const std::string pngBytes(
        reinterpret_cast<const char*>(rendered.result.png.data()), rendered.result.png.size());
    writeNewFileAtomic(outputPath, pngBytes);
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("snapshot"));
    if ( uvDiagMode == sed::render::UvDiagnosticMode::ruler ) out.set("uvDiagnostic", Json::makeBool(true));
    else if ( uvDiagMode == sed::render::UvDiagnosticMode::asymmetricF ) out.set("uvDiagnostic", Json::makeString("asymmetric-f"));
    out.set("inputSha256", Json::makeString(doc.inputSha256));
    out.set("sourceRevision", Json::makeString(doc.sourceRevision));
    out.set("output", Json::makeString(outputPath.string()));
    out.set("width", Json::makeNumber(static_cast<double>(width)));
    out.set("height", Json::makeNumber(static_cast<double>(height)));
    out.set("projection", Json::makeString(projection));
    out.set("imageSha256", Json::makeString(sha256Hex(pngBytes)));
    out.set("imageBytes", Json::makeNumber(static_cast<double>(pngBytes.size())));
    out.set("surfacesDrawn", Json::makeNumber(static_cast<double>(rendered.result.surfacesDrawn)));
    out.set("trianglesDrawn", Json::makeNumber(static_cast<double>(rendered.result.trianglesDrawn)));
    out.set("materialsResolved", Json::makeNumber(static_cast<double>(rendered.materialsResolved)));
    out.set("materialsMissing", Json::makeNumber(static_cast<double>(rendered.materialsMissing)));
    out.set("portalsSkipped", Json::makeNumber(static_cast<double>(rendered.result.portalsSkipped)));
    out.set("renderer", Json::makeString(staticThings ? "software-v1-static-things" : "software-v1"));
    out.set("renderScope", Json::makeString(staticThings ? "world-surfaces-and-static-things" : "world-surfaces"));
    if (indexed) reportIndexedSnapshot(out, rendered, fullbright);
    reportPictureSizes(out, doc.level.kind, rendered, sizes);
    if ( staticThings ) out.set("thingPreview", std::move(rendered.thingPreview));
    out.set("fullbright", Json::makeBool(fullbright));
    out.set("cullBackFaces", Json::makeBool(cullBackFaces));
    if (!indexed || !fullbright) out.set("lighting", Json::makeString(snapshotLightingName(lighting)));
    if ( !indexed && lighting == sed::render::SnapshotLighting::baked )
        out.set("colormapTints", std::move(rendered.colormapTints));
    if ( levelFog )
    {
        const auto evaluatedFog = sed::level::evaluateLevelFog(
            *levelFog, fogSector, fogUnderwater, static_cast<float>(camera.position.z));
        out.set("fogApplied", Json::makeBool(true));
        out.set("fogLevelKey", Json::makeString(fogLevelKey));
        out.set("fogMode", Json::makeString(std::string(sed::level::levelFogModeName(evaluatedFog.mode))));
        out.set("fogSector", Json::makeNumber(fogSector));
        out.set("fogUnderwater", Json::makeBool(fogUnderwater));
    }
    return out;
}

Json cmdOverview(const std::vector<std::string>& args)
{
    // Compute world-surface framing and a replayable snapshot request.
    // Rendering is optional and retains the selected static-Thing profile.
    if (args.size() < 2) fail(kExitUsage, "overview requires <level> <overview.json|->");
    const auto doc = openDocument(args[0]);
    const Json request = readRequest(args[1]);
    if (!request.isObject()) fail(kExitUsage, "overview request must be a JSON object");
    checkSchemaVersion(request);
    const bool staticThings = snapshotStaticThings(request);
    const bool indexed = snapshotIndexedProfile(request, staticThings);
    const auto sizes = pictureSizes(request, doc.level, indexed, "overview");
    if (indexed && doc.level.kind != sed::ProjectType::JKDF2)
        fail(kExitInput, "indexed8bit requires a JKDF2 level");
    const bool drawPlayerStarts = snapshotDrawPlayerStarts(request, staticThings);
    const std::string view = requiredString(request, "view", "overview request");
    const Json* cutHeight = request.find("cutHeight");
    if ( cutHeight && (view != sed::level::kOverviewOverhead || cutHeight->type != Json::Type::Number
        || !std::isfinite(cutHeight->number)) )
    {
        fail(kExitUsage, "overview 'cutHeight' requires an overhead view and a finite world Z coordinate");
    }
    std::string framing{ sed::level::kOverviewWren };
    if (auto f = optionalString(request, "framing")) framing = *f;
    const long long width = requiredInt(request, "width", "overview request");
    const long long height = requiredInt(request, "height", "overview request");
    if (indexed)
    {
        if (width < 64 || width > 2048 || height < 64 || height > 2048)
            fail(kExitUsage, "indexed overview replay requires width/height within 64..2048");
        if (width * height > 2097152)
            fail(kExitUsage, "indexed overview replay pixel budget exceeded (max 2097152)");
    }
    double margin = sed::level::kOverviewDefaultMargin;
    if (const Json* m = request.find("margin"))
    {
        if (m->type != Json::Type::Number) fail(kExitUsage, "overview 'margin' must be a number");
        margin = m->number;
    }
    bool fullbright = false;
    if (const Json* b = request.find("fullbright"))
    {
        if (b->type != Json::Type::Bool) fail(kExitUsage, "overview 'fullbright' must be a boolean");
        fullbright = b->boolean;
    }
    bool cullBackFaces = true;
    if (const Json* b = request.find("cullBackFaces"))
    {
        if (b->type != Json::Type::Bool) fail(kExitUsage, "overview 'cullBackFaces' must be a boolean");
        cullBackFaces = b->boolean;
    }
    const sed::render::SnapshotLighting lighting = snapshotLighting(request, "overview", indexed);
    const bool baked = lighting == sed::render::SnapshotLighting::baked;
    if ( fullbright && baked )
        fail(kExitUsage, "overview 'fullbright' and baked 'lighting' contradict each other; choose one");
    std::optional<sed::TBox> bounds;
    sed::level::OverviewCamera camera{};
    try
    {
        bounds = sed::level::worldSurfaceBounds(doc.level);
        if (!bounds) fail(kExitInput, "overview: level has no drawn world surfaces to frame");
        camera = sed::level::computeOverviewCamera(
            *bounds, view, framing, static_cast<int>(width), static_cast<int>(height), margin);
    }
    catch (const std::invalid_argument& e) { fail(kExitUsage, std::string("overview: ") + e.what()); }
    catch (const std::runtime_error& e) { fail(kExitInput, std::string("overview: ") + e.what()); }

    if ( cutHeight )
    {
        if ( cutHeight->number < bounds->z1 || cutHeight->number > bounds->z2 )
        {
            fail(kExitUsage, "overview 'cutHeight' must lie within the drawn world surfaces' Z bounds");
        }
        // The overhead view looks straight down: a world Z section maps
        // exactly to the existing view-space near plane used by snapshot.
        camera.nearPlane = camera.position.z - cutHeight->number;
    }

    auto vec3 = [](const sed::TVector& v) {
        Json a = Json::makeArray();
        a.array.push_back(Json::makeNumber(v.x));
        a.array.push_back(Json::makeNumber(v.y));
        a.array.push_back(Json::makeNumber(v.z));
        return a;
    };
    Json cam = Json::makeObject();
    cam.set("position", vec3(camera.position));
    cam.set("target", vec3(camera.target));
    cam.set("projection", Json::makeString(camera.orthographic ? "orthographic" : "perspective"));
    cam.set("fieldOfViewDegrees", Json::makeNumber(camera.fieldOfViewDegrees));
    cam.set("orthographicHeight", Json::makeNumber(camera.orthographicHeight));
    cam.set("near", Json::makeNumber(camera.nearPlane));
    cam.set("far", Json::makeNumber(camera.farPlane));

    // The embedded request must replay through `snapshot` as the same
    // camera: projection and its one lens parameter sit at the top level
    // and the clip planes are camera nearPlane/farPlane, as snapshot reads them.
    Json snapCam = Json::makeObject();
    snapCam.set("position", vec3(camera.position));
    snapCam.set("target", vec3(camera.target));
    snapCam.set("nearPlane", Json::makeNumber(camera.nearPlane));
    snapCam.set("farPlane", Json::makeNumber(camera.farPlane));
    Json snapshotRequest = Json::makeObject();
    snapshotRequest.set("schemaVersion", Json::makeNumber(1));
    snapshotRequest.set("width", Json::makeNumber(static_cast<double>(width)));
    snapshotRequest.set("height", Json::makeNumber(static_cast<double>(height)));
    snapshotRequest.set("projection", Json::makeString(camera.orthographic ? "orthographic" : "perspective"));
    if (camera.orthographic)
        snapshotRequest.set("orthographicHeight", Json::makeNumber(camera.orthographicHeight));
    else
        snapshotRequest.set("fieldOfViewDegrees", Json::makeNumber(camera.fieldOfViewDegrees));
    snapshotRequest.set("camera", std::move(snapCam));
    snapshotRequest.set("fullbright", Json::makeBool(fullbright));
    snapshotRequest.set("cullBackFaces", Json::makeBool(cullBackFaces));
    if (!indexed || !fullbright) snapshotRequest.set("lighting", Json::makeString(snapshotLightingName(lighting)));
    if ( request.find("renderProfile") ) snapshotRequest.set("renderProfile", *request.find("renderProfile"));
    if ( request.find("thingMode") ) snapshotRequest.set("thingMode", *request.find("thingMode"));
    if ( request.find("playerStarts") ) snapshotRequest.set("playerStarts", *request.find("playerStarts"));
    sizes.describe(snapshotRequest);
    // Baked lighting reads colormap tints from the archives, so the replay
    // needs them as static Things do. The picture sizes concern their MATs.
    if ( (staticThings || baked || indexed || cutHeight || sizes.chosen()) && request.find("resourceArchives") )
        snapshotRequest.set("resourceArchives", *request.find("resourceArchives"));

    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("overview"));
    out.set("inputSha256", Json::makeString(doc.inputSha256));
    out.set("sourceRevision", Json::makeString(doc.sourceRevision));
    out.set("view", Json::makeString(view));
    out.set("framing", Json::makeString(framing));
    if ( cutHeight )
    {
        out.set("cutHeight", *cutHeight);
    }
    out.set("margin", Json::makeNumber(margin));
    out.set("width", Json::makeNumber(static_cast<double>(width)));
    out.set("height", Json::makeNumber(static_cast<double>(height)));
    out.set("camera", std::move(cam));
    out.set("snapshotRequest", std::move(snapshotRequest));
    out.set("renderStatus", Json::makeString("snapshotRequiresRenderer"));
    bool imageCreated = false;
    if (auto outputPath = optionalString(request, "output"))
    {
        // With an output path, overview renders its framed camera
        // with the software renderer (world surfaces only). Rendering
        // allocates the image and a depth buffer, so it takes no larger
        // an image than snapshot does; framing alone has no such limit.
        if (width > 2048 || height > 2048)
            fail(kExitUsage, "overview output requires width/height of at most 2048");
        if (width * height > 2097152)
            fail(kExitUsage, "overview output pixel budget exceeded (max 2097152)");
        CogArchiveSet set;
        if (request.find("resourceArchives")) set = loadCogArchives(request);
        sed::render::SnapshotCamera snapCam{};
        snapCam.position = camera.position;
        snapCam.target = camera.target;
        snapCam.orthographic = camera.orthographic;
        snapCam.fieldOfViewDegrees = camera.fieldOfViewDegrees;
        snapCam.orthographicHeight = camera.orthographicHeight;
        snapCam.nearPlane = camera.nearPlane;
        snapCam.farPlane = camera.farPlane;
        try
        {
            const SnapshotRenderOutcome rendered = renderSnapshotPng(
                doc, set, snapCam, static_cast<int>(width), static_cast<int>(height),
                fullbright, cullBackFaces, staticThings, lighting, drawPlayerStarts, indexed,
                sed::render::UvDiagnosticMode::none, std::nullopt, -1, false, sizes);
            const std::string pngBytes(
                reinterpret_cast<const char*>(rendered.result.png.data()),
                rendered.result.png.size());
            writeNewFileAtomic(fs::path(*outputPath), pngBytes);
            out.set("renderStatus", Json::makeString("rendered"));
            imageCreated = true;
            out.set("output", Json::makeString(*outputPath));
            out.set("imageSha256", Json::makeString(sha256Hex(pngBytes)));
            out.set("imageBytes", Json::makeNumber(static_cast<double>(pngBytes.size())));
            out.set("renderer", Json::makeString(staticThings ? "software-v1-static-things" : "software-v1"));
            out.set("renderScope", Json::makeString(staticThings ? "world-surfaces-and-static-things" : "world-surfaces"));
            if ( staticThings ) out.set("thingPreview", rendered.thingPreview);
            if (indexed) reportIndexedSnapshot(out, rendered, fullbright);
            reportPictureSizes(out, doc.level.kind, rendered, sizes);
            if ( baked && !indexed ) out.set("colormapTints", rendered.colormapTints);
        }
        catch (const std::invalid_argument& e) { fail(kExitUsage, std::string("overview: ") + e.what()); }
        catch (const std::runtime_error& e) { fail(kExitInput, std::string("overview: ") + e.what()); }
    }
    out.set("imageCreated", Json::makeBool(imageCreated));
    return out;
}

Json cmdCogLinks(const std::vector<std::string>& args)
{
    if ( args.size() != 2 )
    {
        fail(kExitUsage, "cog-links requires <level.jkl|level.ndy> <request.json|->");
    }
    validateDependencyPath(args[0]);
    const auto input = levelPath(args[0]);
    const auto extension = lower(pathToUtf8(input.extension()));
    if ( extension != ".jkl" && extension != ".ndy" )
    {
        fail(kExitUsage, "cog-links requires a .jkl or .ndy source");
    }
    const auto request = readRequestFile(levelPath(args[1]));
    const auto query = parseCogLinksRequest(request);
    const auto bytes = readFileBytes(input);
    if ( sha256Hex(bytes) != query.inputSha256 )
    {
        fail(kExitConflict, "COG link level hash does not match the captured input");
    }
    const auto doc = openDocumentBytes(input, bytes, pathToUtf8, { .requireLevelIdentity = true });
    if ( extension == ".ndy" && (doc.level.kind != sed::ProjectType::IJIM
        || (doc.level.header.version != 2 && doc.level.header.version != 3)) )
    {
        fail(kExitInput, "COG links requires an Indy NDY with VERSION 2 or 3");
    }
    const auto resources = loadCogArchives(request, true);
    try
    {
        const auto graph = sed::level::inspectPlacedCogLinks(doc.level, resources.archives, query.offset, query.limit);
        auto result = cogLinksReceipt(graph, query);
        result.set("bindingResourceRevision", Json::makeString(resources.revision));
        Json mounts = Json::makeArray();
        for ( const auto& archive : request.object.at("resourceArchives").array )
        {
            mounts.array.push_back(Json::makeString(lower(archive.object.at("sha256").str)));
        }
        result.set("archiveSha256", std::move(mounts));
        return result;
    }
    catch ( const std::length_error& error )
    {
        failCoded(kExitRefusal, "cogLinksLimit", error.what());
    }
}

Json cmdBindings(const std::vector<std::string>& args)
{
    if (args.size() < 2) fail(kExitUsage, "bindings requires <level> <bindings.json|->");
    const auto doc = openDocument(args[0]);
    const Json request = readRequest(args[1]);
    if (!request.isObject()) fail(kExitUsage, "bindings request must be a JSON object");
    checkSchemaVersion(request);
    checkRevision(doc, request);
    const long long cog = requiredInt(request, "cog", "bindings request");
    if (cog < 0 || static_cast<std::size_t>(cog) >= doc.level.cogs.size())
        fail(kExitInput, "cog selector out of range for this input");
    const CogArchiveSet set = loadCogArchives(request);
    const std::string& scriptName = doc.level.cogs[static_cast<std::size_t>(cog)].name;
    auto schema = resolveCommandCogSchema(scriptName, set);
    checkScriptHash(schema ? &*schema : nullptr, expectedScriptHash(request));
    sed::level::CogBindingDescription description;
    try { description = sed::level::describeBindings(doc.level, static_cast<std::int32_t>(cog), schema ? &*schema : nullptr); }
    catch (const std::out_of_range&) { fail(kExitInput, "cog selector out of range for this input"); }
    Json items = Json::makeArray();
    for (const auto& row : description.rows)
    {
        Json r = Json::makeObject();
        r.set("parameterIndex", Json::makeNumber(static_cast<double>(row.parameterIndex)));
        if (row.symbolName) r.set("symbol", Json::makeString(*row.symbolName)); else r.set("symbol", Json{});
        r.set("kind", Json::makeString(std::string(symbolKindName(row.symbolKind))));
        r.set("type", Json::makeString(std::string(symbolKindName(row.symbolKind))));
        if (row.rawValue) r.set("rawValue", Json::makeString(*row.rawValue)); else r.set("rawValue", Json{});
        Json target = Json::makeObject();
        target.set("kind", Json::makeString(std::string(sed::level::cogReferenceKindName(row.target.kind))));
        target.set("status", Json::makeString(std::string(sed::level::cogBindingTargetStatusName(row.target.status))));
        if (row.target.index) target.set("index", Json::makeNumber(static_cast<double>(*row.target.index)));
        if (row.target.sectorIndex) target.set("sector", Json::makeNumber(static_cast<double>(*row.target.sectorIndex)));
        if (row.target.surfaceIndex) target.set("surface", Json::makeNumber(static_cast<double>(*row.target.surfaceIndex)));
        target.set("detail", Json::makeString(row.target.detail));
        r.set("target", std::move(target));
        if (row.eventLinkCandidate) r.set("eventLinkCandidate", Json::makeBool(*row.eventLinkCandidate));
        else r.set("eventLinkCandidate", Json{});
        if (row.symbol)
        {
            if (description.positionalOnly) r.set("line", Json::makeNumber(static_cast<double>(row.symbol->lineNumber)));
            Json mods = Json::makeObject();
            mods.set("noLink", Json::makeBool(row.symbol->noLink));
            if (row.symbol->explicitLinkId) mods.set("explicitLinkId", Json::makeNumber(static_cast<double>(*row.symbol->explicitLinkId)));
            else mods.set("explicitLinkId", Json{});
            if (row.symbol->explicitMask) mods.set("explicitMask", Json::makeNumber(static_cast<double>(*row.symbol->explicitMask)));
            else mods.set("explicitMask", Json{});
            mods.set("effectiveLinkId", Json::makeNumber(static_cast<double>(row.symbol->effectiveLinkId)));
            mods.set("effectiveMask", Json::makeNumber(static_cast<double>(row.symbol->effectiveMask)));
            mods.set("local", Json::makeBool(row.symbol->local));
            r.set("modifiers", std::move(mods));
        }
        items.array.push_back(std::move(r));
    }
    const std::size_t total = items.array.size();
    Json out = paginate(std::move(items), request, total);
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("bindings"));
    out.set("inputSha256", Json::makeString(doc.inputSha256));
    out.set("sourceRevision", Json::makeString(doc.sourceRevision));
    out.set("cog", Json::makeNumber(static_cast<double>(cog)));
    out.set("script", Json::makeString(description.scriptName));
    out.set("scriptStatus", Json::makeString(std::string(sed::level::cogScriptStatusName(description.scriptStatus))));
    out.set("schemaComplete", Json::makeBool(description.schemaComplete));
    if (description.positionalOnly) out.set("positionalOnly", Json::makeBool(true));
    out.set("assetNotices", matAssetNotices(set));
    if (schema)
    {
        const std::string hash = sed::level::cogSchemaSha256Hex(*schema);
        out.set("scriptSha256", Json::makeString(hash));
        out.set("cogSchemaSha256Hex", Json::makeString(hash));
    }
    else { out.set("scriptSha256", Json{}); out.set("cogSchemaSha256Hex", Json{}); }
    out.set("actualParameterCount", Json::makeNumber(static_cast<double>(description.actualParameterCount)));
    if (description.expectedParameterCount) out.set("expectedParameterCount", Json::makeNumber(static_cast<double>(*description.expectedParameterCount)));
    else out.set("expectedParameterCount", Json{});
    if (description.parameterCountMatches) out.set("parameterCountMatches", Json::makeBool(*description.parameterCountMatches));
    else out.set("parameterCountMatches", Json{});
    Json diags = Json::makeArray();
    for (const auto& d : description.diagnostics)
    {
        Json row = Json::makeObject();
        row.set("code", Json::makeString(d.code));
        row.set("line", d.lineNumber ? Json::makeNumber(*d.lineNumber) : Json{});
        row.set("message", Json::makeString(d.message));
        diags.array.push_back(std::move(row));
    }
    out.set("diagnostics", std::move(diags));
    out.set("eventLinkSemantics", Json::makeString(std::string(sed::level::kCogEventLinkSemantics)));
    out.set("bindingResourceRevision", Json::makeString(set.revision));
    return out;
}

// Shared plan/apply tail for the COG commands: plan writes nothing and
// returns outputSha256; apply creates a new file and never overwrites.
Json cogPlanOrApply(const std::vector<std::string>& args, bool isAdd)
{
    const char* commandName = isAdd ? "addCog" : "rebindCogReference";
    if (args.size() < 2) fail(kExitUsage, std::string(commandName) + " requires <level> <request.json|-> [new-output [expected-output-sha256]]");
    const fs::path inputPath = args[0];
    const auto doc = openDocument(inputPath);
    const Json request = readRequest(args[1]);
    if (!request.isObject()) fail(kExitUsage, std::string(commandName) + " request must be a JSON object");
    checkSchemaVersion(request);
    checkRevision(doc, request);
    sed::Level edited = doc.level;
    Json syntheticOp = request;
    syntheticOp.set("op", Json::makeString(commandName));
    if (isAdd)
    {
        validateAppendIdentitySource(edited);
        applyAddCogOp(edited, syntheticOp, request, 0);
    }
    else applyRebindOp(edited, syntheticOp, request, 0);
    // Same export dependency scan as plan/apply: these requests always carry
    // resourceArchives, so the default scan runs unless the caller opts out.
    ExportScanSetup exportScan;
    prepareExportScan(doc, request, exportScan);
    const ExportDependencyScan scan = exportScan.scan();
    std::string cogScriptSha;
    if (const auto expected = expectedScriptHash(request))
    {
        // The hash was already verified against the resolved schema above.
        cogScriptSha = lower(*expected);
    }
    const std::string output = buildOutput(doc, edited, &scan);
    const std::string outputSha = sha256Hex(output);
    const bool isApply = args.size() > 2;
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString(commandName));
    out.set("mode", Json::makeString(isApply ? "apply" : "plan"));
    out.set("inputSha256", Json::makeString(doc.inputSha256));
    out.set("sourceRevision", Json::makeString(doc.sourceRevision));
    out.set("outputSha256", Json::makeString(outputSha));
    if (!cogScriptSha.empty())
    {
        out.set("scriptSha256", Json::makeString(cogScriptSha));
        out.set("cogSchemaSha256Hex", Json::makeString(cogScriptSha));
    }
    if (isAdd) out.set("newCogIndex", Json::makeNumber(static_cast<double>(doc.level.cogs.size())));
    if (!doc.isSed) setExportBuffersReceipt(out, exportScan);
    if (!isApply) return out; // plan writes NOTHING.
    const fs::path outputPath = args[2];
    checkApplyOutputFormat(doc, outputPath);
    if (args.size() > 3 && lower(args[3]) != outputSha)
        fail(kExitConflict, "expected outputSha256 does not match the recomputed plan");
    checkNewOutputTarget(inputPath, outputPath, true);
    writeNewFileAtomic(outputPath, output);
    out.set("output", Json::makeString(outputPath.string()));
    return out;
}


// Exact workbench query (F-12 core) over one collection.
Json cmdWorkbenchQuery(const std::vector<std::string>& args)
{
    if (args.size() < 2) fail(kExitUsage, "workbench-query requires <level> <request.json|->");
    const auto doc = openDocument(args[0]);
    const Json request = readRequest(args[1]);
    if (!request.isObject()) fail(kExitUsage, "workbench-query request must be a JSON object");
    checkSchemaVersion(request);
    checkRevision(doc, request);
    const auto query = parseWorkbenchQuery(request);
    sed::level::QueryPageRequest page{};
    if (request.find("offset"))
    {
        const auto offset = intField(request, "offset", 0);
        if (offset < 0) fail(kExitUsage, "offset must be nonnegative");
        page.offset = static_cast<std::size_t>(offset);
    }
    if (request.find("limit"))
    {
        const auto limit = intField(request, "limit", 0);
        if (limit < 1) fail(kExitUsage, "limit must be positive");
        page.limit = static_cast<std::size_t>(limit);
    }
    const auto result = sed::level::queryWorkbench(doc.level, query.collection, query.sector, query.filter,
        query.search, page);
    if (!result.ok())
        failCoded(kExitRefusal, result.failure->code,
            result.failure->code + ": " + result.failure->message);
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("workbench-query"));
    out.set("inputSha256", Json::makeString(doc.inputSha256));
    out.set("sourceRevision", Json::makeString(doc.sourceRevision));
    Json indices = Json::makeArray();
    for (const std::int32_t i : result.indices) indices.array.push_back(Json::makeNumber(static_cast<double>(i)));
    out.set("indices", std::move(indices));
    out.set("total", Json::makeNumber(static_cast<double>(result.totalMatches)));
    if (result.nextOffset) out.set("nextOffset", Json::makeNumber(static_cast<double>(*result.nextOffset)));
    else out.set("nextOffset", Json{});
    return out;
}

Json cmdMapRequirements(const std::vector<std::string>& args)
{
    if ( args.size() != 2 )
    {
        fail(kExitUsage, "map-requirements requires <level> <checks.json|->");
    }
    const auto request = readRequestFile(levelPath(args[1]));
    const auto path = levelPath(args[0]);
    const auto doc = openDocument(path, pathToUtf8, { .requireCompleteCollections = true });
    auto out = evaluateMapRequirements(doc.level, request);
    out.set("inputSha256", Json::makeString(doc.inputSha256));
    out.set("sourceRevision", Json::makeString(doc.sourceRevision));
    return out;
}

// ARCH binding validation (F-05 core) against explicitly supplied 3DO models.
Json cmdArchValidate(const std::vector<std::string>& args)
{
    if (args.size() < 2) fail(kExitUsage, "arch-validate requires <level> <request.json|->");
    const auto doc = openDocument(args[0]);
    const Json request = readRequest(args[1]);
    if (!request.isObject()) fail(kExitUsage, "arch-validate request must be a JSON object");
    checkSchemaVersion(request);
    checkRevision(doc, request);
    const Json* models = request.find("models");
    if (!models || models->type != Json::Type::Array || models->array.empty())
        fail(kExitUsage, "arch-validate requires a non-empty 'models' array");
    std::vector<sed::level::ArchBindingExpectation> expectations{};
    for (const Json& m : models->array)
    {
        if (!m.isObject()) fail(kExitUsage, "models entries must be objects");
        sed::level::ArchBindingExpectation exp{};
        exp.thingIndex = int32Field(m, "thing", 0);
        exp.modelName = stringField(m, "name", 0);
        const std::string modelPath = stringField(m, "path", 0);
        const std::string text = readFileBytes(modelPath);
        if (const Json* v = m.find("sha256"))
        {
            if (v->type != Json::Type::String) fail(kExitUsage, "model sha256 must be a string");
            if (lower(v->str) != sha256Hex(text))
                fail(kExitConflict, "model sha256 does not match the current model file (stale request)");
        }
        std::string error;
        const auto topology = sed::level::readArchModelTopology(text, &error);
        if (!topology)
            fail(kExitInput, "cannot read ARCH model topology from " + modelPath + ": " + error);
        exp.topology = *topology;
        exp.resolvedFingerprintHex = sed::level::archModelFingerprintHex(*topology);
        expectations.push_back(std::move(exp));
    }
    std::vector<sed::level::ArchStoredFingerprint> stored{};
    if (const Json* s = request.find("storedFingerprints"))
    {
        if (s->type != Json::Type::Array) fail(kExitUsage, "'storedFingerprints' must be an array");
        for (const Json& row : s->array)
        {
            if (!row.isObject()) fail(kExitUsage, "storedFingerprints entries must be objects");
            stored.push_back(sed::level::ArchStoredFingerprint{
                int32Field(row, "thing", 0), stringField(row, "fingerprint", 0) });
        }
    }
    const auto report = sed::level::validateArchBindings(doc.level, expectations, stored, nullptr);
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("arch-validate"));
    out.set("inputSha256", Json::makeString(doc.inputSha256));
    out.set("sourceRevision", Json::makeString(doc.sourceRevision));
    out.set("usable", Json::makeBool(report.usable()));
    Json bindings = Json::makeArray();
    for (const auto& b : report.bindings)
    {
        Json row = Json::makeObject();
        row.set("thing", Json::makeNumber(static_cast<double>(b.thingIndex)));
        row.set("usable", Json::makeBool(b.usable));
        row.set("fingerprintChecked", Json::makeBool(b.fingerprintChecked));
        Json issues = Json::makeArray();
        for (const auto& issue : b.issues)
        {
            Json item = Json::makeObject();
            item.set("code", Json::makeString(issue.code));
            item.set("message", Json::makeString(issue.message));
            item.set("blocking", Json::makeBool(issue.blocking));
            item.set("thing", Json::makeNumber(static_cast<double>(issue.thingIndex)));
            item.set("geoset", Json::makeNumber(static_cast<double>(issue.geosetIndex)));
            issues.array.push_back(std::move(item));
        }
        row.set("issues", std::move(issues));
        bindings.array.push_back(std::move(row));
    }
    out.set("bindings", std::move(bindings));
    return out;
}

bool isSha256Hex(const std::string& text)
{
    if (text.size() != 64) return false;
    return std::all_of(text.begin(), text.end(), [](const char c)
    {
        return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
    });
}

#ifdef _WIN32
struct WorkerResult
{
    bool timedOut{ false };
    unsigned long exitCode{ 0 };
    std::string stdOut{};
};

WorkerResult runBridgeWorker(
    const fs::path& exe, const std::string& arguments,
    const std::string& input, const int timeoutSeconds)
{
    WorkerResult result{};
    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;
    HANDLE stdinRead = nullptr, stdinWrite = nullptr;
    HANDLE stdoutRead = nullptr, stdoutWrite = nullptr;
    if (!CreatePipe(&stdinRead, &stdinWrite, &sa, 0)
        || !CreatePipe(&stdoutRead, &stdoutWrite, &sa, 0))
    {
        fail(kExitRefusal, "cannot create native worker pipes");
    }
    SetHandleInformation(stdinWrite, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(stdoutRead, HANDLE_FLAG_INHERIT, 0);
    HANDLE nullFile = CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_WRITE,
        &sa, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = stdinRead;
    si.hStdOutput = stdoutWrite;
    si.hStdError = nullFile;
    PROCESS_INFORMATION pi{};
    const std::wstring commandLine =
        (L"\"" + exe.wstring() + L"\" " + std::wstring(arguments.begin(), arguments.end()));
    std::vector<wchar_t> mutableLine(commandLine.begin(), commandLine.end());
    mutableLine.push_back(L'\0');
    if (!CreateProcessW(exe.c_str(), mutableLine.data(), nullptr, nullptr,
            TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi))
    {
        fail(kExitRefusal, "cannot start the native inspection worker");
    }
    CloseHandle(stdinRead);
    CloseHandle(stdoutWrite);
    if (nullFile) CloseHandle(nullFile);

    // Feed stdin fully (the worker drains continuously), then close it.
    std::size_t written = 0;
    while (written < input.size())
    {
        DWORD chunk = 0;
        if (!WriteFile(stdinWrite, input.data() + written,
                static_cast<DWORD>(input.size() - written), &chunk, nullptr))
        {
            break;
        }
        written += chunk;
    }
    CloseHandle(stdinWrite);

    const auto deadline = std::chrono::steady_clock::now()
        + std::chrono::seconds(timeoutSeconds);
    bool exited = false;
    while (true)
    {
        DWORD avail = 0;
        if (PeekNamedPipe(stdoutRead, nullptr, 0, nullptr, &avail, nullptr)
            && avail > 0)
        {
            char buffer[8192];
            DWORD read = 0;
            const DWORD want = std::min<DWORD>(avail, sizeof(buffer));
            if (ReadFile(stdoutRead, buffer, want, &read, nullptr) && read > 0)
            {
                if (result.stdOut.size() <= 65537)
                {
                    result.stdOut.append(buffer, read);
                }
            }
        }
        if (WaitForSingleObject(pi.hProcess, 0) == WAIT_OBJECT_0)
        {
            exited = true;
            // Drain what remains.
            DWORD avail = 0;
            while (PeekNamedPipe(stdoutRead, nullptr, 0, nullptr, &avail, nullptr)
                && avail > 0)
            {
                char buffer[8192];
                DWORD read = 0;
                if (!ReadFile(stdoutRead, buffer,
                        std::min<DWORD>(avail, sizeof(buffer)), &read, nullptr)
                    || read == 0)
                {
                    break;
                }
                if (result.stdOut.size() <= 65537)
                {
                    result.stdOut.append(buffer, read);
                }
            }
            break;
        }
        if (std::chrono::steady_clock::now() > deadline)
        {
            TerminateProcess(pi.hProcess, 1);
            WaitForSingleObject(pi.hProcess, 5000);
            result.timedOut = true;
            break;
        }
        Sleep(1);
    }
    if (exited)
    {
        DWORD code = 0;
        GetExitCodeProcess(pi.hProcess, &code);
        result.exitCode = code;
    }
    CloseHandle(stdoutRead);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return result;
}
#endif

Json cmdNativeInspect(const std::vector<std::string>& args)
{
    if (args.size() != 4)
        fail(kExitUsage, "native-inspect requires <input> <jk|mots|ijim|droidworks> <jkl|native-sed> <worker-config.json>");
    const fs::path inputPath = args[0];
    const std::string kind = lower(args[1]);
    const std::string format = lower(args[2]);
    if (kind != "jk" && kind != "mots" && kind != "ijim" && kind != "droidworks")
        fail(kExitUsage, "native inspection project kind must be jk, mots, ijim or droidworks");
    if (format != "jkl" && format != "native-sed")
        fail(kExitUsage, "native inspection format must be jkl or native-sed");

    const fs::path configPath = fs::absolute(fs::path(args[3]));
    const std::string configBytes = readFileBytes(configPath);
    if (configBytes.size() > 16 * 1024)
        fail(kExitUsage, "worker-config.json exceeds the 16 KiB limit");
    Json config;
    try
    {
        config = parseJson(configBytes);
    }
    catch (const std::exception& e)
    {
        fail(kExitUsage, std::string("worker-config.json is not valid JSON: ") + e.what());
    }
    if (!config.isObject()) fail(kExitUsage, "worker-config.json must be a JSON object");
    const Json* schemaVersion = config.find("schemaVersion");
    if (!schemaVersion || schemaVersion->type != Json::Type::Number
        || schemaVersion->number != 1)
    {
        fail(kExitUsage, "native worker configuration needs schemaVersion 1");
    }
    const std::string expectedExeSha =
        lower(requiredString(config, "executableSha256", "worker-config"));
    const std::string expectedManifestSha =
        lower(requiredString(config, "sourceManifestSha256", "worker-config"));
    if (!isSha256Hex(expectedExeSha) || !isSha256Hex(expectedManifestSha))
        fail(kExitUsage, "worker-config requires sha256 identities for the executable and source manifest");
    int timeoutSeconds = 20;
    if (const Json* timeout = config.find("timeoutSeconds"))
    {
        if (timeout->type != Json::Type::Number)
            fail(kExitUsage, "timeoutSeconds must be a number");
        timeoutSeconds = checkedInt32(timeout->number, "timeoutSeconds");
    }
    if (timeoutSeconds < 1 || timeoutSeconds > 60)
        fail(kExitUsage, "timeoutSeconds must be between 1 and 60");

    const fs::path exe = configPath.parent_path() / "sed-cpp-bridge.exe";
    if (!fs::exists(exe))
        fail(kExitInput, "The configured native inspection component is not installed beside worker-config.json: " + exe.string());
    const std::string exeSha = sha256Hex(readFileBytes(exe));
    if (exeSha != expectedExeSha)
        fail(kExitConflict, "native worker executable sha256 does not match worker-config.json");

    std::error_code sizeEc;
    const auto inputSize = fs::file_size(inputPath, sizeEc);
    if (sizeEc || inputSize == 0 || inputSize > 16777216)
        fail(kExitUsage, "native inspection requires a nonempty file no larger than 16777216 bytes");
    const std::string inputBytes = readFileBytes(inputPath);
    const std::string inputSha256 = sha256Hex(inputBytes);
    const std::string requestId = inputSha256.substr(0, 32);

#ifndef _WIN32
    fail(kExitRefusal, "native inspection worker hosting is Windows-only in this build");
#else
    const std::string arguments = "--protocol 1 "
        + std::string(format == "jkl" ? "inspect-jkl" : "inspect-native-sed")
        + " --project-kind " + kind + " --request-id " + requestId;
    const WorkerResult worker = runBridgeWorker(exe, arguments, inputBytes, timeoutSeconds);
    if (worker.timedOut)
        failCoded(kExitRefusal, "deadlineExceeded",
            "Native inspection worker exceeded its configured deadline and was terminated.");

    Json observation;
    bool valid = false;
    if (!worker.stdOut.empty() && worker.stdOut.size() <= 65536
        && worker.stdOut.back() == '\n')
    {
        try
        {
            observation = parseJson(worker.stdOut);
            valid = observation.isObject()
                && observation.find("status")
                && observation.find("sourceManifestSha256");
        }
        catch (const std::exception&)
        {
            valid = false;
        }
    }
    Json out = Json::makeObject();
    out.set("schemaVersion", Json::makeNumber(1));
    out.set("command", Json::makeString("native-inspect"));
    out.set("inputSha256", Json::makeString(inputSha256));
    out.set("executableSha256", Json::makeString(exeSha));
    out.set("note", Json::makeString(
        "Read-only upstream core observation. Resources are not validated; no source, document or undo state was changed."));
    if (!valid)
    {
        out.set("ok", Json::makeBool(false));
        out.set("status", Json::makeString("ProcessFailed"));
        throw AgentError{ kExitRefusal,
            "native inspection worker did not produce a complete protocol response",
            "process_error", std::move(out), true };
    }
    const std::string manifestSha =
        lower(observation.find("sourceManifestSha256")->str);
    if (manifestSha != expectedManifestSha)
    {
        out.set("ok", Json::makeBool(false));
        out.set("status", Json::makeString("ProcessFailed"));
        throw AgentError{ kExitRefusal,
            "native worker source manifest does not match worker-config.json",
            "process_error", std::move(out), true };
    }
    const std::string workerStatus = observation.find("status")->str;
    const std::string outcome = workerStatus == "ok" ? "Inspected"
        : workerStatus == "rejected" ? "DocumentRejected" : "ProcessFailed";
    out.set("ok", Json::makeBool(outcome == "Inspected"));
    out.set("status", Json::makeString(outcome));
    out.set("observation", std::move(observation));
    if (outcome == "Inspected")
    {
        return out;
    }
    const int exitCode = outcome == "DocumentRejected" ? 3 : kExitRefusal;
    out.set("exitCode", Json::makeNumber(exitCode));
    throw AgentError{ exitCode, "native inspection " + outcome, {}, std::move(out), true };
#endif
}

Json cmdProjectileAudit(const std::vector<std::string>& args)
{
    if ( args.size() != 2 || (args[1] != "jk" && args[1] != "mots") )
    {
        fail(kExitUsage, "projectile-audit requires <level.jkl> <jk|mots>");
    }
    validateDependencyPath(args[0]);
    const fs::path path = args[0];
    if ( extensionOf(path) != ".jkl" )
    {
        fail(kExitUsage, "projectile-audit requires a .jkl input");
    }
    const std::string bytes = readFileBytes(path);
    std::istringstream in(bytes);
    const auto target = args[1] == "jk" ? sed::ProjectType::JKDF2 : sed::ProjectType::MOTS;
    const auto level = sed::assets::loadFromJKL(in, {.projectType = target, .requireSectionHeader = true,
        .requireLevelIdentity = true, .preserveDuplicateTemplates = true});
    Json rows = Json::makeArray();
    for ( const auto& finding : sed::assets::auditJoJaProjectiles(level, target) )
    {
        Json row = Json::makeObject();
        row.set("weapon", Json::makeString(finding.weapon));
        row.set("projectile", Json::makeString(finding.projectile));
        row.set("status", Json::makeString(finding.status));
        row.set("detail", Json::makeString(encodeDependencyText(finding.detail)));
        rows.array.push_back(std::move(row));
    }
    Json result = Json::makeObject();
    result.set("ok", Json::makeBool(true));
    result.set("command", Json::makeString("projectile-audit"));
    result.set("inputSha256", Json::makeString(sha256Hex(bytes)));
    result.set("target", Json::makeString(args[1]));
    result.set("runtimeFiringVerified", Json::makeBool(false));
    result.set("findings", std::move(rows));
    return result;
}

Json cmdDependencies(const std::vector<std::string>& args)
{
    try
    {
        if ( args.size() != 2 )
        {
            fail(kExitUsage, "dependencies requires <level.jkl> <request.json|->");
        }
        validateDependencyPath(args[0]);
        const fs::path levelPath = args[0];
        const std::string levelName = levelPath.filename().string();
        if ( extensionOf(levelPath) != ".jkl" || levelName.size() > 255
            || levelName.find_first_of("/\\") != std::string::npos )
        {
            failCoded(kExitUsage, "dependencyRequestInvalid", "Dependency source requires a plain .jkl basename of at most 255 bytes");
        }
        const ParsedDependencyRequest request = parseDependencyRequest(readRequest(args[1]));
        const std::string levelBytes = readFileBytes(levelPath);
        if ( sha256Hex(levelBytes) != request.inputSha256 )
        {
            failCoded(kExitConflict, "dependencyInputHashMismatch", "Dependency inputSha256 does not match the captured source");
        }
        std::vector<sed::level::DependencyArchiveInput> archives;
        archives.reserve(request.archives.size());
        for ( const auto& source : request.archives )
        {
            archives.push_back({ captureResourceArchive(source.path, source.sha256),
                fs::path(source.path).filename().string(), source.stock });
        }
        return inspectDependencyRequest(levelBytes, levelName, request, archives);
    }
    catch ( AgentError& error )
    {
        // Archive diagnostics and request-file errors may contain arbitrary bytes.
        // Keep the shared exit/code/payload contract while encoding dependency text once.
        error.message = encodeDependencyText(error.message);
        throw;
    }
}

std::size_t packageOptSize(const Json& obj, const char* key, const std::size_t fallback)
{
    const Json* v = obj.find(key);
    if (!v) return fallback;
    if (v->type != Json::Type::Number || !std::isfinite(v->number)
        || v->number < 0 || v->number != std::floor(v->number)
        || v->number >= std::ldexp(1.0, std::numeric_limits<std::size_t>::digits))
        fail(kExitUsage, std::string(key) + " must be a representable non-negative integer");
    return static_cast<std::size_t>(v->number);
}

sed::level::PackageArchiveInput loadPackageArchive(
    const std::string& pathText, const bool stock, const std::string& bytes,
    std::size_t& remainingBytes, std::size_t& remainingEntries)
{
    const fs::path path = pathText;
    admitCapturedArchive(bytes, path);
    sed::assets::GobArchive archive;
    try
    {
        archive = sed::assets::GobArchive::fromBytes(toBytes(bytes), path);
    }
    catch (const std::exception& e)
    {
        failCoded(kExitUsage, "invalid_request",
            "Resource archive is not a readable GOB/GOO archive: "
                + path.filename().string() + ". " + e.what());
    }
    sed::level::PackageArchiveInput input{};
    input.label = path.filename().string();
    input.stock = stock;
    admitArchiveEntries(archive, remainingBytes, remainingEntries);
    for (const sed::assets::GobEntry& entry : archive.entries())
    {
        const std::vector<std::byte> raw = archive.read(entry.name);
        input.entries.emplace_back(entry.name,
            std::string(reinterpret_cast<const char*>(raw.data()), raw.size()));
    }
    return input;
}

sed::level::PackageRequest parsePackageRequest(
    const Json& req, const std::string& levelBytes, const fs::path& levelPath)
{
    if (const Json* sha = req.find("inputSha256"))
    {
        if (sha->type != Json::Type::String)
            fail(kExitUsage, "inputSha256 must be a string");
        if (lower(sha->str) != sha256Hex(levelBytes))
            fail(kExitConflict, "inputSha256 does not match the level file");
    }

    sed::level::PackageRequest core{};
    core.inputBytes = levelBytes;
    core.levelFileName = levelPath.filename().string();
    std::size_t remainingBytes = kMaxExpandedArchiveBytes;
    std::size_t remainingEntries = 100000;

    if (const Json* archives = req.find("archives"))
    {
        if (archives->type != Json::Type::Array)
            fail(kExitUsage, "archives must be an array");
        for (const Json& item : archives->array)
        {
            if (!item.isObject())
                fail(kExitUsage, "archives entries must be objects");
            std::string pathText;
            if (auto p = optionalString(item, "path")) pathText = *p;
            else if (auto p = optionalString(item, "fileName")) pathText = *p;
            else fail(kExitUsage, "archives entry requires path (fileName)");
            const std::string expected =
                lower(requiredString(item, "sha256", "archives entry"));
            const std::string bytes = readArchiveBytes(fs::path(pathText));
            if (sha256Hex(bytes) != expected)
                fail(kExitConflict, "archive sha256 mismatch: " + pathText);
            core.archives.push_back(loadPackageArchive(pathText, false, bytes, remainingBytes, remainingEntries));
        }
    }
    if (const Json* stock = req.find("stockArchives"))
    {
        if (stock->type != Json::Type::Array)
            fail(kExitUsage, "stockArchives must be an array of paths");
        for (const Json& item : stock->array)
        {
            if (item.type != Json::Type::String)
                fail(kExitUsage, "stockArchives must be an array of paths");
            const std::string bytes = readArchiveBytes(fs::path(item.str));
            core.archives.push_back(loadPackageArchive(item.str, true, bytes, remainingBytes, remainingEntries));
        }
    }
    if (const Json* extras = req.find("extraResources"))
    {
        if (extras->type != Json::Type::Array)
            fail(kExitUsage, "extraResources must be an array");
        for (const Json& item : extras->array)
        {
            if (!item.isObject())
                fail(kExitUsage, "extraResources entries must be objects");
            std::string name;
            if (auto n = optionalString(item, "name")) name = *n;
            else if (auto n = optionalString(item, "fileName")) name = *n;
            else fail(kExitUsage, "extraResources entry requires name (fileName)");
            core.extraResources.push_back(sed::level::PackageExtraResource{
                name, requiredString(item, "folder", "extraResources entry") });
        }
    }
    if (const Json* options = req.find("options"))
    {
        if (!options->isObject()) fail(kExitUsage, "options must be an object");
        core.options.maxNodes = packageOptSize(*options, "maxNodes", core.options.maxNodes);
        core.options.maxEdges = packageOptSize(*options, "maxEdges", core.options.maxEdges);
        core.options.maxDepth = packageOptSize(*options, "maxDepth", core.options.maxDepth);
        core.options.maxPackageBytes = packageOptSize(*options, "maxPackageBytes", core.options.maxPackageBytes);
        if (const Json* allow = options->find("allowUnverifiedReferences"))
        {
            if (allow->type != Json::Type::Bool)
                fail(kExitUsage, "allowUnverifiedReferences must be a bool");
            core.options.allowUnverifiedReferences = allow->boolean;
        }
    }
    const Json* episode = req.find("episode");
    if (!episode || !episode->isObject())
        fail(kExitUsage, "package request requires an episode object");
    core.episodeTitle = requiredString(*episode, "episodeTitle", "episode");
    if (auto name = optionalString(*episode, "levelFileName"))
        core.levelFileName = *name;
    if (const Json* type = episode->find("episodeType"))
    {
        if (type->type != Json::Type::Number)
            fail(kExitUsage, "episodeType must be a number");
        core.episodeType = checkedInt32(type->number, "episodeType");
    }
    if (auto ext = optionalString(req, "archiveExtension"))
        core.archiveExtension = lower(*ext);
    if (const Json* ep = req.find("engineProfile"))
    {
        const sed::ProjectType inferredGame = (core.archiveExtension == ".goo")
            ? sed::ProjectType::MOTS : sed::ProjectType::JKDF2;
        core.engineProfile = parseEngineProfileField(*ep, inferredGame, "package-plan");
    }
    if (auto bn = optionalString(req, "outputBasename"))
        core.outputBasename = *bn;
    return core;
}

Json packagePlanJson(
    const sed::level::PackagePlan& plan, const std::string& inputSha256,
    const char* command)
{
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(plan.canBuild));
    out.set("command", Json::makeString(command));
    out.set("canBuild", Json::makeBool(plan.canBuild));
    out.set("runtimeClosureVerified", Json::makeBool(false));
    out.set("inputSha256", Json::makeString(inputSha256));
    out.set("archiveExtension", Json::makeString(plan.archiveExtension));
    if (plan.canBuild)
        out.set("outputSha256", Json::makeString(plan.outputSha256));
    else
        out.set("outputSha256", Json{});
    out.set("manifestSha256", Json::makeString(plan.manifestSha256));
    out.set("outputBytes", Json::makeNumber(static_cast<double>(plan.outputBytes)));
    out.set("nodes", Json::makeNumber(static_cast<double>(plan.nodes)));
    out.set("edges", Json::makeNumber(static_cast<double>(plan.edges)));
    Json entries = Json::makeArray();
    for (const sed::level::PackageEntry& entry : plan.entries)
    {
        Json row = Json::makeObject();
        row.set("path", Json::makeString(entry.path));
        row.set("source", Json::makeString(entry.source));
        row.set("bytes", Json::makeNumber(static_cast<double>(entry.bytes)));
        row.set("sha256", Json::makeString(entry.sha256));
        entries.array.push_back(std::move(row));
    }
    out.set("entries", std::move(entries));
    Json omissions = Json::makeArray();
    for (const sed::level::PackageEntry& entry : plan.stockOmissions)
    {
        Json row = Json::makeObject();
        row.set("path", Json::makeString(entry.path));
        row.set("source", Json::makeString(entry.source));
        row.set("bytes", Json::makeNumber(static_cast<double>(entry.bytes)));
        row.set("sha256", Json::makeString(entry.sha256));
        omissions.array.push_back(std::move(row));
    }
    out.set("stockOmissions", std::move(omissions));
    Json issues = Json::makeArray();
    for (const sed::level::PackageIssue& issue : plan.issues)
    {
        Json row = Json::makeObject();
        row.set("severity", Json::makeString(issue.severity));
        row.set("code", Json::makeString(issue.code));
        row.set("reference", Json::makeString(issue.reference));
        row.set("message", Json::makeString(issue.message));
        issues.array.push_back(std::move(row));
    }
    out.set("issues", std::move(issues));
    Json scopes = Json::makeArray();
    for (const std::string& scope : plan.unverifiedScopes)
        scopes.array.push_back(Json::makeString(scope));
    out.set("unverifiedScopes", std::move(scopes));
    return out;
}

sed::level::PackagePlan runPackagePlan(
    const std::vector<std::string>& args, const bool forApply,
    std::string& inputSha256, fs::path& levelPath)
{
    if (args.size() < (forApply ? 5u : 2u))
        fail(kExitUsage, forApply
            ? "package-apply requires <level.jkl> <package.json|-> <new-output.gob|.goo> <expected-output-sha256> <expected-manifest-sha256>"
            : "package-plan requires <level.jkl> <package.json|->");
    levelPath = args[0];
    if (extensionOf(levelPath) != ".jkl")
        fail(kExitUsage, "package input must be a .jkl level (JED/SED/NDY inputs are refused)");
    const std::string levelBytes = readFileBytes(levelPath);
    inputSha256 = sha256Hex(levelBytes);
    const Json req = readRequest(args[1]);
    if (!req.isObject()) fail(kExitUsage, "package request must be a JSON object");
    checkSchemaVersion(req);
    sed::level::PackageRequest core = parsePackageRequest(req, levelBytes, levelPath);
    try
    {
        return sed::level::planLevelPackage(core);
    }
    catch ( const sed::assets::JklSoundTableError& error )
    {
        failCoded(kExitInput, "invalidJklSoundTable", error.what());
    }
    catch (const std::invalid_argument& e)
    {
        fail(kExitUsage, e.what());
    }
}

Json cmdPackagePlan(const std::vector<std::string>& args)
{
    std::string inputSha256;
    fs::path levelPath;
    const sed::level::PackagePlan plan =
        runPackagePlan(args, false, inputSha256, levelPath);
    Json out = packagePlanJson(plan, inputSha256, "package-plan");
    if (!plan.canBuild)
    {
        out.set("exitCode", Json::makeNumber(3));
        throw AgentError{ 3, "package plan is blocked", {}, std::move(out), true };
    }
    return out;
}

Json cmdPackageApply(const std::vector<std::string>& args)
{
    std::string inputSha256;
    fs::path levelPath;
    const sed::level::PackagePlan plan =
        runPackagePlan(args, true, inputSha256, levelPath);
    const fs::path outputPath = args[2];
    if (extensionOf(outputPath) != plan.archiveExtension)
        fail(kExitUsage, "package output must end in " + plan.archiveExtension);
    checkNewOutputTarget(levelPath, outputPath, true);
    Json out = packagePlanJson(plan, inputSha256, "package-apply");
    if (!plan.canBuild)
    {
        out.set("exitCode", Json::makeNumber(3));
        throw AgentError{ 3, "package plan is blocked", {}, std::move(out), true };
    }
    if (lower(args[3]) != plan.outputSha256)
        fail(kExitConflict, "expected output sha256 does not match the current plan; re-run package-plan");
    if (lower(args[4]) != plan.manifestSha256)
        fail(kExitConflict, "expected manifest sha256 does not match the current plan; re-run package-plan");
    writeNewFileAtomic(outputPath, plan.outputData);
    out.set("output", Json::makeString(outputPath.string()));
    out.set("written", Json::makeBool(true));
    out.set("bytesWritten", Json::makeNumber(static_cast<double>(plan.outputBytes)));
    return out;
}

Json cmdPrefabCapture(const std::vector<std::string>& args)
{
    if (args.size() < 3)
        fail(kExitUsage, "prefab-capture requires <level> <request.json|-> <new-out.prefab>");
    const fs::path inputPath = args[0];
    const auto doc = openDocument(inputPath);
    const Json request = readRequest(args[1]);
    if (!request.isObject()) fail(kExitUsage, "prefab-capture request must be a JSON object");
    checkSchemaVersion(request);
    checkRevision(doc, request);
    const Json* sectorsJson = request.find("sectors");
    if (!sectorsJson || sectorsJson->type != Json::Type::Array || sectorsJson->array.empty())
        fail(kExitUsage, "prefab-capture requires a non-empty 'sectors' array");
    std::vector<std::int32_t> sectors{};
    for (const Json& value : sectorsJson->array)
    {
        if (value.type != Json::Type::Number || value.number != std::floor(value.number))
            fail(kExitUsage, "prefab-capture 'sectors' entries must be integers");
        sectors.push_back(checkedInt32(value.number, "sector"));
    }
    std::sort(sectors.begin(), sectors.end());
    sectors.erase(std::unique(sectors.begin(), sectors.end()), sectors.end());
    std::int32_t primary = sectors.front();
    if (const Json* v = request.find("primary"))
    {
        if (v->type != Json::Type::Number) fail(kExitUsage, "prefab-capture 'primary' must be a number");
        primary = checkedInt32(v->number, "primary");
    }
    const auto prefab = sed::level::makePrefab(doc.level, sectors, primary);
    if (!prefab)
        failCoded(kExitRefusal, "prefabCaptureRefused",
            "prefabCaptureRefused: the sector selection cannot be captured");
    const auto text = sed::level::savePrefabText(*prefab);
    if (!text)
        failCoded(kExitRefusal, "prefabCaptureRefused",
            "prefabCaptureRefused: the prefab could not be serialized");
    const fs::path outputPath = args[2];
    checkNewOutputTarget(inputPath, outputPath, true);
    writeNewFileAtomic(outputPath, *text);
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("prefab-capture"));
    out.set("inputSha256", Json::makeString(doc.inputSha256));
    out.set("sourceRevision", Json::makeString(doc.sourceRevision));
    out.set("contentSha256Hex", Json::makeString(prefab->contentSha256Hex));
    out.set("sectors", Json::makeNumber(static_cast<double>(prefab->payload.sectors.size())));
    out.set("attachments", Json::makeNumber(static_cast<double>(prefab->attachments.size())));
    out.set("output", Json::makeString(outputPath.string()));
    out.set("outputSha256", Json::makeString(sha256Hex(*text)));
    return out;
}

Json cmdExportSectorsModel(const std::vector<std::string>& args)
{
    if ( args.size() != 3 )
        fail(kExitUsage, "export-sectors-model requires <level> <request.json|-> <new-output.3do|.obj>");
    const fs::path inputPath = args[0];
    const Json request = readRequest(args[1]);
    if ( !request.isObject() ) fail(kExitUsage, "export-sectors-model request must be a JSON object");
    checkSchemaVersion(request);
    for ( const auto& [key, value] : request.object )
    {
        (void)value;
        if ( key != "schemaVersion" && key != "inputSha256" && key != "sectors" && key != "format"
            && key != "resourceRoots" && key != "gobs" && key != "defaultMaterialSize" )
            fail(kExitUsage, "Unknown field '" + key + "' in export-sectors-model request");
    }
    const fs::path outputPath = args[2];
    const std::string ext = lower(outputPath.extension().string());
    if ( ext != ".3do" && ext != ".obj" )
        fail(kExitUsage, "export-sectors-model output must end in .3do or .obj");
    std::string format = (ext == ".3do") ? "3do" : "obj";
    if ( const Json* f = request.find("format") )
    {
        if ( f->type != Json::Type::String || (f->str != "3do" && f->str != "obj") )
            fail(kExitUsage, "export-sectors-model 'format' must be \"3do\" or \"obj\"");
        if ( f->str != format )
            fail(kExitUsage, "export-sectors-model 'format' disagrees with output extension");
    }
    const auto doc = openDocument(inputPath);
    checkRevision(doc, request);
    std::vector<std::int32_t> sectors;
    if ( const Json* sList = request.find("sectors") )
    {
        if ( sList->type != Json::Type::Array || sList->array.empty() || sList->array.size() > 4096 )
            fail(kExitUsage, "export-sectors-model 'sectors' must list 1..4096 sector indices");
        for ( const Json& item : sList->array )
        {
            if ( item.type != Json::Type::Number || !std::isfinite(item.number)
                || std::floor(item.number) != item.number || item.number < 0
                || item.number >= static_cast<double>(doc.level.sectors.size()) )
                fail(kExitUsage, "export-sectors-model sector index out of range");
            sectors.push_back(static_cast<std::int32_t>(item.number));
        }
    }
    else
    {
        sectors.reserve(doc.level.sectors.size());
        for ( std::size_t i = 0; i < doc.level.sectors.size(); ++i )
            sectors.push_back(static_cast<std::int32_t>(i));
    }
    sed::assets::ResourceLocator locator;
    locator.setDroidWorksLayout(doc.level.kind == sed::ProjectType::DroidWorks);
    bool hasResources = false;
    if ( const Json* roots = request.find("resourceRoots") )
    {
        if ( roots->type != Json::Type::Array ) fail(kExitUsage, "'resourceRoots' must be an array of paths");
        for ( const Json& r : roots->array )
        {
            if ( r.type != Json::Type::String ) fail(kExitUsage, "'resourceRoots' entries must be strings");
            locator.addRoot(fs::path(r.str));
            hasResources = true;
        }
    }
    if ( const Json* gobs = request.find("gobs") )
    {
        if ( gobs->type != Json::Type::Array ) fail(kExitUsage, "'gobs' must be an array of paths");
        for ( const Json& g : gobs->array )
        {
            if ( g.type != Json::Type::String ) fail(kExitUsage, "'gobs' entries must be strings");
            const auto archivePath = fs::path(g.str);
            const auto bytes = readArchiveBytes(archivePath);
            admitCapturedArchive(bytes, archivePath);
            locator.mountGob(sed::assets::GobArchive::fromBytes(toBytes(bytes), archivePath));
            hasResources = true;
        }
    }
    sed::level::UvTextureDimensions fallbackDims{ 64.0f, 64.0f };
    if ( const Json* dms = request.find("defaultMaterialSize") )
    {
        if ( dms->type != Json::Type::Array || dms->array.size() != 2
            || dms->array[0].type != Json::Type::Number || dms->array[1].type != Json::Type::Number
            || !std::isfinite(dms->array[0].number) || !std::isfinite(dms->array[1].number)
            || dms->array[0].number <= 0.0 || dms->array[1].number <= 0.0 )
            fail(kExitUsage, "defaultMaterialSize must be [width, height] with positive numbers");
        fallbackDims = { static_cast<float>(dms->array[0].number), static_cast<float>(dms->array[1].number) };
    }
    std::size_t fallbackCount = 0;
    sed::level::SectorExportOptions exportOpts{};
    exportOpts.materialTextureDimensions = [&](const std::string_view material)
        -> std::optional<sed::level::UvTextureDimensions>
    {
        if ( hasResources )
        {
            if ( const auto resolved = sed::assets::resolveMaterialTextureDimensions(locator, material) )
                return resolved;
        }
        ++fallbackCount;
        return fallbackDims;
    };
    const sed::level::ExportedSectorTextResult exported = (format == "3do")
        ? sed::level::exportSectorsTo3do(doc.level, sectors, exportOpts)
        : sed::level::exportSectorsToObj(doc.level, sectors, exportOpts);
    if ( !exported )
        failCoded(kExitRefusal, "sectorExportFailed", exported.error.empty() ? "Sector export failed" : exported.error);
    checkNewOutputTarget(inputPath, outputPath, true);
    writeNewFileAtomic(outputPath, exported.text);
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("export-sectors-model"));
    out.set("format", Json::makeString(format));
    out.set("inputSha256", Json::makeString(doc.inputSha256));
    out.set("outputSha256", Json::makeString(sha256Hex(exported.text)));
    out.set("sectorsExported", Json::makeNumber(static_cast<double>(sectors.size())));
    out.set("fallbackMaterialDimensionsUsed", Json::makeNumber(static_cast<double>(fallbackCount)));
    out.set("output", Json::makeString(outputPath.string()));
    return out;
}

Json cmdModelClipSectors(const std::vector<std::string>& args)
{
    if ( args.size() != 4 && args.size() != 5 )
        fail(kExitUsage, "model-clip-sectors requires <level> <input.3do> <request.json|-> <output-dir> [new-level-output]");
    const fs::path inputLevelPath = args[0];
    const fs::path inputModelPath = args[1];
    const Json request = readRequest(args[2]);
    if ( !request.isObject() ) fail(kExitUsage, "model-clip-sectors request must be a JSON object");
    checkSchemaVersion(request);
    for ( const auto& [key, value] : request.object )
    {
        (void)value;
        if ( key != "schemaVersion" && key != "inputSha256" && key != "origin" && key != "yawDeg"
            && key != "sectors" && key != "maxVerticesPerMesh" && key != "maxTexVerticesPerMesh"
            && key != "maxFacesPerMesh" && key != "sortWalkableFacesFirst" && key != "namePrefix"
            && key != "placeThings" && key != "templateParent" && key != "collide" && key != "thingFlags" )
        {
            fail(kExitUsage, "Unknown field '" + key + "' in model-clip-sectors request");
        }
    }

    auto doc = openDocument(inputLevelPath);
    checkRevision(doc, request);

    const std::string modelBytes = sed_agent::detail::readBoundedFile(inputModelPath, 64u * 1024u * 1024u);
    const std::string modelSha = sha256Hex(modelBytes);
    sed::assets::Model3doLoadOptions loadOpts{};
    loadOpts.applyHierarchyTransforms = true;
    sed::assets::Model3do sourceModel;
    try
    {
        sourceModel = sed::assets::loadFrom3DO(toBytes(modelBytes), loadOpts);
    }
    catch ( const std::exception& ex )
    {
        failCoded(kExitRefusal, "invalidModel3do", std::string("Failed to load 3DO model: ") + ex.what());
    }

    sed::level::ModelSectorClipOptions opts{};
    if ( const Json* origin = request.find("origin") )
    {
        if ( origin->type != Json::Type::Array || origin->array.size() != 3 )
            fail(kExitUsage, "'origin' must be [x, y, z]");
        for ( std::size_t i = 0; i < 3; ++i )
        {
            if ( origin->array[i].type != Json::Type::Number || !std::isfinite(origin->array[i].number) )
                fail(kExitUsage, "'origin' coordinates must be finite numbers");
        }
        opts.origin = { origin->array[0].number, origin->array[1].number, origin->array[2].number };
    }
    if ( const Json* yaw = request.find("yawDeg") )
    {
        if ( yaw->type != Json::Type::Number || !std::isfinite(yaw->number) )
            fail(kExitUsage, "'yawDeg' must be a finite number");
        opts.yawDeg = yaw->number;
    }
    if ( const Json* secs = request.find("sectors") )
    {
        if ( secs->type != Json::Type::Array || secs->array.size() > 4096 )
            fail(kExitUsage, "'sectors' must be an array of at most 4096 sector indices");
        for ( const Json& item : secs->array )
        {
            if ( item.type != Json::Type::Number || !std::isfinite(item.number)
                || std::floor(item.number) != item.number || item.number < 0
                || item.number >= static_cast<double>(doc.level.sectors.size()) )
                fail(kExitUsage, "model-clip-sectors sector index out of range");
            opts.sectors.push_back(static_cast<std::int32_t>(item.number));
        }
    }
    auto readLimit = [&](const char* key, std::size_t& dst, const std::size_t hi) {
        if ( const Json* v = request.find(key) )
        {
            if ( v->type != Json::Type::Number || !std::isfinite(v->number)
                || std::floor(v->number) != v->number || v->number < 3 || v->number > static_cast<double>(hi) )
                fail(kExitUsage, std::string("'") + key + "' must be an integer in 3.." + std::to_string(hi));
            dst = static_cast<std::size_t>(v->number);
        }
    };
    readLimit("maxVerticesPerMesh", opts.maxVerticesPerMesh, 512);
    readLimit("maxTexVerticesPerMesh", opts.maxTexVerticesPerMesh, 768);
    readLimit("maxFacesPerMesh", opts.maxFacesPerMesh, 512);
    if ( const Json* sw = request.find("sortWalkableFacesFirst") )
    {
        if ( sw->type != Json::Type::Bool ) fail(kExitUsage, "'sortWalkableFacesFirst' must be a boolean");
        opts.sortWalkableFacesFirst = sw->boolean;
    }
    if ( const Json* np = request.find("namePrefix") )
    {
        if ( np->type != Json::Type::String || np->str.empty() || np->str.size() > 32 )
            fail(kExitUsage, "'namePrefix' must be a 1..32 character string");
        opts.namePrefix = np->str;
    }
    if ( const Json* pt = request.find("placeThings") )
    {
        if ( pt->type != Json::Type::Bool ) fail(kExitUsage, "'placeThings' must be a boolean");
        opts.placeThings = pt->boolean;
    }
    else
    {
        opts.placeThings = (args.size() == 5);
    }
    if ( const Json* tp = request.find("templateParent") )
    {
        if ( tp->type != Json::Type::String || tp->str.empty() || tp->str.size() > 63 )
            fail(kExitUsage, "'templateParent' must be a 1..63 character string");
        opts.templateParent = tp->str;
    }
    if ( const Json* col = request.find("collide") )
    {
        if ( col->type != Json::Type::Number || !std::isfinite(col->number)
            || std::floor(col->number) != col->number || col->number < 0 || col->number > 3 )
            fail(kExitUsage, "'collide' must be an integer in 0..3");
        opts.collide = static_cast<std::int32_t>(col->number);
    }
    if ( const Json* tf = request.find("thingFlags") )
    {
        if ( tf->type != Json::Type::Number || !std::isfinite(tf->number)
            || std::floor(tf->number) != tf->number || tf->number < 0 || tf->number > 4294967295.0 )
            fail(kExitUsage, "'thingFlags' must be a uint32");
        opts.thingFlags = static_cast<std::uint32_t>(tf->number);
    }

    sed::Level edited = doc.level;
    const sed::level::ModelSectorClipResult clipped = sed::level::clipModelToSectorPlanes(edited, sourceModel, opts);
    if ( !clipped.ok )
        failCoded(kExitRefusal, "modelClipSectorsFailed", clipped.error.empty() ? "Model clip failed" : clipped.error);

    const fs::path outDir = args[3];
    std::error_code ec;
    fs::create_directories(outDir, ec);
    Json partsJson = Json::makeArray();
    for ( const auto& part : clipped.parts )
    {
        const fs::path partPath = outDir / part.modelFileName;
        checkNewOutputTarget(inputModelPath, partPath, true);
        writeNewFileAtomic(partPath, part.model3doText);
        Json row = Json::makeObject();
        row.set("sector", Json::makeNumber(static_cast<double>(part.sector)));
        Json originArr = Json::makeArray();
        originArr.array = { Json::makeNumber(part.origin.x), Json::makeNumber(part.origin.y), Json::makeNumber(part.origin.z) };
        row.set("origin", std::move(originArr));
        row.set("modelFileName", Json::makeString(part.modelFileName));
        row.set("output", Json::makeString(partPath.string()));
        row.set("outputSha256", Json::makeString(sha256Hex(part.model3doText)));
        row.set("templateName", Json::makeString(part.templateName));
        row.set("thingIndex", Json::makeNumber(static_cast<double>(part.thingIndex)));
        row.set("radius", Json::makeNumber(part.radius));
        row.set("vertices", Json::makeNumber(static_cast<double>(part.totalVertices)));
        row.set("texVertices", Json::makeNumber(static_cast<double>(part.totalTexVertices)));
        row.set("faces", Json::makeNumber(static_cast<double>(part.totalFaces)));
        row.set("meshes", Json::makeNumber(static_cast<double>(part.model.meshes.size())));
        row.set("walkableFacesFirst", Json::makeNumber(static_cast<double>(part.walkableFacesFirst)));
        partsJson.array.push_back(std::move(row));
    }

    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("model-clip-sectors"));
    out.set("inputSha256", Json::makeString(doc.inputSha256));
    out.set("modelSha256", Json::makeString(modelSha));
    out.set("sectorsTested", Json::makeNumber(static_cast<double>(clipped.sectorsTested)));
    out.set("partCount", Json::makeNumber(static_cast<double>(clipped.parts.size())));
    out.set("totalFaces", Json::makeNumber(static_cast<double>(clipped.totalFaces)));
    out.set("totalMeshes", Json::makeNumber(static_cast<double>(clipped.totalMeshes)));
    out.set("parts", std::move(partsJson));

    if ( args.size() == 5 )
    {
        const fs::path levelOutPath = levelPath(args[4]);
        ExportDependencyScan scan{};
        scan.preserveDocumentTemplates = true;
        sed::Level persisted{};
        const std::string levelOutText = buildOutput(doc, edited, &scan, &persisted);
        checkNewOutputTarget(inputLevelPath, levelOutPath, true);
        writeNewFileAtomic(levelOutPath, levelOutText);
        out.set("levelOutput", Json::makeString(pathForDiagnostic(levelOutPath)));
        out.set("levelOutputSha256", Json::makeString(sha256Hex(levelOutText)));
    }
    return out;
}

Json cmdExportDxf(const std::vector<std::string>& args)
{
    if (args.size() < 2)
        fail(kExitUsage, "export-dxf requires <level> <new-out.dxf>");
    const fs::path inputPath = args[0];
    const auto doc = openDocument(inputPath);
    const std::string text = sed::assets::saveLevelToDxfText(doc.level);
    const fs::path outputPath = args[1];
    checkNewOutputTarget(inputPath, outputPath, true);
    writeNewFileAtomic(outputPath, text);
    std::istringstream in(text);
    const auto faces = sed::assets::loadDxfFaces(in);
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("export-dxf"));
    out.set("inputSha256", Json::makeString(doc.inputSha256));
    out.set("outputSha256", Json::makeString(sha256Hex(text)));
    out.set("faces", Json::makeNumber(static_cast<double>(faces.size())));
    out.set("output", Json::makeString(outputPath.string()));
    return out;
}

Json cmdStatistics(const std::vector<std::string>& args)
{
    if (args.empty()) fail(kExitUsage, "statistics requires <level>");
    const auto doc = openDocument(args[0]);
    // E-01: read-only Statter/Statman aggregation over the whole level.
    const auto stats = sed::level::levelComputeStatistics(doc.level);
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("statistics"));
    out.set("sectors", Json::makeNumber(static_cast<double>(stats.sectors)));
    out.set("surfaces", Json::makeNumber(static_cast<double>(stats.surfaces)));
    out.set("vertices", Json::makeNumber(static_cast<double>(stats.vertices)));
    out.set("texVertices", Json::makeNumber(static_cast<double>(stats.texVertices)));
    out.set("things", Json::makeNumber(static_cast<double>(stats.things)));
    out.set("lights", Json::makeNumber(static_cast<double>(stats.lights)));
    out.set("cogs", Json::makeNumber(static_cast<double>(stats.cogs)));
    out.set("adjoinedSurfaces", Json::makeNumber(static_cast<double>(stats.adjoinedSurfaces)));
    out.set("skySurfaces", Json::makeNumber(static_cast<double>(stats.skySurfaces)));
    out.set("fullyLitSurfaces", Json::makeNumber(static_cast<double>(stats.fullyLitSurfaces)));
    out.set("surfaceArea", Json::makeNumber(stats.surfaceArea));
    if (stats.hasBounds)
    {
        Json bounds = Json::makeArray();
        for (const double v : { stats.bounds.x1, stats.bounds.y1, stats.bounds.z1,
                 stats.bounds.x2, stats.bounds.y2, stats.bounds.z2 })
            bounds.array.push_back(Json::makeNumber(v));
        out.set("bounds", bounds);
    }
    Json byLayer = Json::makeObject();
    for (const auto& [layer, count] : stats.sectorsByLayer)
        byLayer.set(std::to_string(layer), Json::makeNumber(static_cast<double>(count)));
    out.set("sectorsByLayer", byLayer);
    return out;
}

Json cmdLevelMetrics(const std::vector<std::string>& args)
{
    if ( args.empty() ) fail(kExitUsage, "level-metrics requires <level>");
    const auto doc = openDocument(args[0]);
    const auto m = sed::level::levelComputeHealthMetrics(doc.level);
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("level-metrics"));
    out.set("sectors", Json::makeNumber(static_cast<double>(m.sectors)));
    out.set("surfaces", Json::makeNumber(static_cast<double>(m.surfaces)));
    out.set("floorAreaJku2", Json::makeNumber(m.floorAreaJku2));
    out.set("visibleSurfacesPer100Jku2", Json::makeNumber(m.visibleSurfacesPer100Jku2));
    out.set("distinctMaterials", Json::makeNumber(static_cast<double>(m.distinctMaterials)));
    out.set("topMaterialShare", Json::makeNumber(m.topMaterialShare));
    out.set("distinctPropModels", Json::makeNumber(static_cast<double>(m.distinctPropModels)));
    out.set("distinctFloorHeights", Json::makeNumber(static_cast<double>(m.distinctFloorHeights)));
    out.set("shadowSurfaceShare", Json::makeNumber(m.shadowSurfaceShare));
    out.set("medianCornerLight", Json::makeNumber(m.medianCornerLight));
    out.set("lightContrastP90MinusP10", Json::makeNumber(m.lightContrastP90MinusP10));
    out.set("meanWithinSurfaceLightFalloff", Json::makeNumber(m.meanWithinSurfaceLightFalloff));
    out.set("sectorLoopCount", Json::makeNumber(static_cast<double>(m.sectorLoopCount)));
    out.set("sectorLoopsPer100Sectors", Json::makeNumber(m.sectorLoopsPer100Sectors));
    out.set("deadEndSectors", Json::makeNumber(static_cast<double>(m.deadEndSectors)));
    out.set("cogInstances", Json::makeNumber(static_cast<double>(m.cogInstances)));
    out.set("ambientSoundSectorShare", Json::makeNumber(m.ambientSoundSectorShare));
    out.set("playerStarts", Json::makeNumber(static_cast<double>(m.playerStarts)));
    out.set("floorAreaPerStart", Json::makeNumber(m.floorAreaPerStart));
    out.set("medianStartSpacing", Json::makeNumber(m.medianStartSpacing));
    out.set("weaponPickups", Json::makeNumber(static_cast<double>(m.weaponPickups)));
    out.set("distinctWeaponKinds", Json::makeNumber(static_cast<double>(m.distinctWeaponKinds)));
    out.set("weaponsPer100Jku2", Json::makeNumber(m.weaponsPer100Jku2));
    out.set("medianStartToWeaponDistance", Json::makeNumber(m.medianStartToWeaponDistance));
    return out;
}

Json cmdCraftAudit(const std::vector<std::string>& args)
{
    if ( args.empty() || args.size() > 2 )
        fail(kExitUsage, "craft-audit requires <level> [request.json|-]");
    const fs::path inputPath = args[0];
    Json request = Json::makeObject();
    if ( args.size() == 2 )
    {
        request = readRequest(args[1]);
        if ( !request.isObject() ) fail(kExitUsage, "craft-audit request must be a JSON object");
        checkSchemaVersion(request);
        for ( const auto& [key, value] : request.object )
        {
            (void)value;
            if ( key != "schemaVersion" && key != "inputSha256" && key != "mode"
                && key != "resourceRoots" && key != "gobs" && key != "episodePath"
                && key != "maxLightTargets" && key != "engineProfile" )
            {
                fail(kExitUsage, "Unknown field '" + key + "' in craft-audit request");
            }
        }
    }
    const auto doc = openDocument(inputPath);
    if ( args.size() == 2 ) checkRevision(doc, request);

    sed::level::CraftAuditOptions opts{};
    if ( const Json* mode = request.find("mode") )
    {
        if ( mode->type != Json::Type::String ) fail(kExitUsage, "'mode' must be \"auto\", \"sp\" or \"mp\"");
        const std::string ms = lower(mode->str);
        if ( ms == "auto" ) opts.mode = sed::level::CraftAuditMode::Auto;
        else if ( ms == "sp" || ms == "singleplayer" ) opts.mode = sed::level::CraftAuditMode::SinglePlayer;
        else if ( ms == "mp" || ms == "multiplayer" ) opts.mode = sed::level::CraftAuditMode::Multiplayer;
        else fail(kExitUsage, "'mode' must be \"auto\", \"sp\" or \"mp\"");
    }
    if ( const Json* mlt = request.find("maxLightTargets") )
    {
        if ( mlt->type != Json::Type::Number || !std::isfinite(mlt->number)
            || std::floor(mlt->number) != mlt->number || mlt->number < 1 || mlt->number > 64 )
            fail(kExitUsage, "'maxLightTargets' must be an integer in 1..64");
        opts.maxLightTargets = static_cast<std::size_t>(mlt->number);
    }
    if ( const Json* ep = request.find("engineProfile") )
    {
        opts.engineProfile = parseEngineProfileField(*ep, doc.level.kind, "craft-audit");
    }

    sed::assets::ResourceLocator locator;
    locator.setDroidWorksLayout(doc.level.kind == sed::ProjectType::DroidWorks);
    bool hasResources = false;
    if ( const Json* roots = request.find("resourceRoots") )
    {
        if ( roots->type != Json::Type::Array ) fail(kExitUsage, "'resourceRoots' must be an array of paths");
        for ( const Json& r : roots->array )
        {
            if ( r.type != Json::Type::String ) fail(kExitUsage, "'resourceRoots' entries must be strings");
            locator.addRoot(fs::path(r.str));
            hasResources = true;
        }
    }
    if ( const Json* gobs = request.find("gobs") )
    {
        if ( gobs->type != Json::Type::Array ) fail(kExitUsage, "'gobs' must be an array of paths");
        for ( const Json& g : gobs->array )
        {
            if ( g.type != Json::Type::String ) fail(kExitUsage, "'gobs' entries must be strings");
            const auto archivePath = fs::path(g.str);
            const auto bytes = readArchiveBytes(archivePath);
            admitCapturedArchive(bytes, archivePath);
            locator.mountGob(sed::assets::GobArchive::fromBytes(toBytes(bytes), archivePath));
            hasResources = true;
        }
    }
    if ( hasResources )
    {
        opts.resources = &locator;
    }

    auto tryParseEpisode = [&](const fs::path& epPath) {
        std::error_code ec;
        if ( !fs::is_regular_file(epPath, ec) ) return;
        try
        {
            const std::string epText = readFileBytes(epPath, 1024u * 1024u);
            std::istringstream epIn(epText);
            const sed::assets::EpisodeFile ep = sed::assets::loadFromEpisodeJk(epIn);
            opts.episodeType = ep.type;
        }
        catch ( ... ) {}
    };
    if ( const Json* ep = request.find("episodePath") )
    {
        if ( ep->type != Json::Type::String || ep->str.empty() )
            fail(kExitUsage, "'episodePath' must be a non-empty path string");
        const std::string epText = readFileBytes(fs::path(ep->str), 1024u * 1024u);
        std::istringstream epIn(epText);
        try
        {
            opts.episodeType = sed::assets::loadFromEpisodeJk(epIn).type;
        }
        catch ( const std::exception& ex )
        {
            failCoded(kExitInput, "invalidEpisodeJk", std::string("Failed to parse episode.jk: ") + ex.what());
        }
    }
    else if ( !hasResources || !locator.tryReadBinary("episode.jk", 1024u * 1024u).has_value() )
    {
        // Best-effort read-only check for sibling or parent episode.jk when present.
        const fs::path parent = inputPath.parent_path();
        if ( !parent.empty() )
        {
            tryParseEpisode(parent / "episode.jk");
            if ( !opts.episodeType.has_value() && !parent.parent_path().empty() )
                tryParseEpisode(parent.parent_path() / "episode.jk");
        }
    }

    const sed::level::CraftAuditReport audit = sed::level::levelRunCraftAudit(doc.level, opts);

    Json metrics = Json::makeObject();
    const auto& h = audit.health;
    metrics.set("sectors", Json::makeNumber(static_cast<double>(h.sectors)));
    metrics.set("surfaces", Json::makeNumber(static_cast<double>(h.surfaces)));
    metrics.set("floorAreaJku2", Json::makeNumber(h.floorAreaJku2));
    metrics.set("distinctMaterials", Json::makeNumber(static_cast<double>(h.distinctMaterials)));
    metrics.set("dominantMaterialShare", Json::makeNumber(h.topMaterialShare));
    metrics.set("visibleDefaultMatSurfaces", Json::makeNumber(static_cast<double>(audit.visibleDefaultMatSurfaces)));
    metrics.set("distinctPropModels", Json::makeNumber(static_cast<double>(h.distinctPropModels)));
    metrics.set("distinctFloorHeights", Json::makeNumber(static_cast<double>(h.distinctFloorHeights)));
    metrics.set("medianCornerLight", Json::makeNumber(h.medianCornerLight));
    metrics.set("shadowSurfaceShare", Json::makeNumber(h.shadowSurfaceShare));
    metrics.set("lightContrastP90MinusP10", Json::makeNumber(h.lightContrastP90MinusP10));
    metrics.set("meanWithinSurfaceLightFalloff", Json::makeNumber(h.meanWithinSurfaceLightFalloff));
    metrics.set("maxLightInterpolationLoss", Json::makeNumber(audit.maxLightInterpolationLoss));
    metrics.set("meanLightInterpolationLoss", Json::makeNumber(audit.meanLightInterpolationLoss));
    metrics.set("minPlayableSectorAmbient", Json::makeNumber(audit.minPlayableSectorAmbient));
    metrics.set("playableSectorsChecked", Json::makeNumber(static_cast<double>(audit.playableSectorsChecked)));
    metrics.set("sectorsBelowAmbient025", Json::makeNumber(static_cast<double>(audit.sectorsBelowAmbient025)));
    metrics.set("sectorsBelowAmbient030", Json::makeNumber(static_cast<double>(audit.sectorsBelowAmbient030)));
    metrics.set("crossSector3doAmbientSeams", Json::makeNumber(static_cast<double>(audit.crossSector3doAmbientSeams)));
    metrics.set("doubleTintSurfaces", Json::makeNumber(static_cast<double>(audit.doubleTintSurfaces)));
    metrics.set("medianTexelsPerUnit", Json::makeNumber(audit.medianTexelsPerUnit));
    metrics.set("texelDensityOutliers", Json::makeNumber(static_cast<double>(audit.texelDensityOutliers)));
    metrics.set("texelDensityOutlierShare", Json::makeNumber(audit.texelDensityOutlierShare));
    metrics.set("tJunctionCount", Json::makeNumber(static_cast<double>(audit.tJunctionCount)));
    metrics.set("tJunctionScanComplete", Json::makeBool(audit.tJunctionScanComplete));
    metrics.set("maxSurfaceCorners", Json::makeNumber(static_cast<double>(audit.maxSurfaceCorners)));
    metrics.set("surfacesNearCornerLimit", Json::makeNumber(static_cast<double>(audit.surfacesNearCornerLimit)));
    metrics.set("surfacesOverCornerLimit", Json::makeNumber(static_cast<double>(audit.surfacesOverCornerLimit)));
    metrics.set("skyMatsChecked", Json::makeNumber(static_cast<double>(audit.skyMatsChecked)));
    metrics.set("skyMatsWithExtraMips", Json::makeNumber(static_cast<double>(audit.skyMatsWithExtraMips)));
    metrics.set("matsOverRetailMipLimit", Json::makeNumber(static_cast<double>(audit.matsOverRetailMipLimit)));
    metrics.set("steepRampSurfaces", Json::makeNumber(static_cast<double>(audit.steepRampSurfaces)));
    metrics.set("steepestWalkableNormalZ", Json::makeNumber(audit.steepestWalkableNormalZ));
    metrics.set("narrowStairTreads", Json::makeNumber(static_cast<double>(audit.narrowStairTreads)));
    metrics.set("minStairTreadDepth", Json::makeNumber(audit.minStairTreadDepth));
    metrics.set("sectorLoopCount", Json::makeNumber(static_cast<double>(h.sectorLoopCount)));
    metrics.set("sectorLoopsPer100Sectors", Json::makeNumber(h.sectorLoopsPer100Sectors));
    metrics.set("deadEndSectors", Json::makeNumber(static_cast<double>(h.deadEndSectors)));
    metrics.set("playerStarts", Json::makeNumber(static_cast<double>(h.playerStarts)));
    metrics.set("floorAreaPerStart", Json::makeNumber(h.floorAreaPerStart));
    metrics.set("weaponPickups", Json::makeNumber(static_cast<double>(h.weaponPickups)));
    metrics.set("distinctWeaponKinds", Json::makeNumber(static_cast<double>(h.distinctWeaponKinds)));
    metrics.set("weaponsPer100Jku2", Json::makeNumber(h.weaponsPer100Jku2));
    metrics.set("episodeTypeChecked", Json::makeBool(audit.episodeTypeChecked));
    metrics.set("episodeType", Json::makeNumber(static_cast<double>(audit.episodeType)));
    metrics.set("spareMaterialSlots", Json::makeNumber(static_cast<double>(audit.spareMaterialSlots)));

    Json findingsJson = Json::makeArray();
    for ( const auto& f : audit.findings )
    {
        Json row = Json::makeObject();
        row.set("code", Json::makeString(f.code));
        row.set("severity", Json::makeString(
            f.severity == sed::level::CraftFindingSeverity::Error ? "error"
            : f.severity == sed::level::CraftFindingSeverity::Warning ? "warning" : "advisory"));
        row.set("category", Json::makeString(f.category));
        row.set("metric", Json::makeString(f.metric));
        row.set("value", Json::makeNumber(f.value));
        row.set("target", Json::makeString(f.target));
        row.set("message", Json::makeString(f.message));
        if ( !f.surfaces.empty() )
        {
            Json arr = Json::makeArray();
            for ( const auto& sr : f.surfaces )
            {
                Json p = Json::makeArray();
                p.array = { Json::makeNumber(sr.sector), Json::makeNumber(sr.surface) };
                arr.array.push_back(std::move(p));
            }
            row.set("surfaces", std::move(arr));
        }
        if ( !f.sectors.empty() )
        {
            Json arr = Json::makeArray();
            for ( const auto s : f.sectors ) arr.array.push_back(Json::makeNumber(s));
            row.set("sectors", std::move(arr));
        }
        if ( !f.things.empty() )
        {
            Json arr = Json::makeArray();
            for ( const auto t : f.things ) arr.array.push_back(Json::makeNumber(t));
            row.set("things", std::move(arr));
        }
        findingsJson.array.push_back(std::move(row));
    }

    Json targetsJson = Json::makeArray();
    for ( const auto& t : audit.lightSubdivisionTargets )
    {
        Json row = Json::makeObject();
        Json sr = Json::makeArray();
        sr.array = { Json::makeNumber(t.surface.sector), Json::makeNumber(t.surface.surface) };
        row.set("surface", std::move(sr));
        row.set("cornerMeanLight", Json::makeNumber(t.cornerMeanLight));
        row.set("centroidExpectedLight", Json::makeNumber(t.centroidExpectedLight));
        row.set("interpolationLoss", Json::makeNumber(t.interpolationLoss));
        row.set("surfaceArea", Json::makeNumber(t.surfaceArea));
        targetsJson.array.push_back(std::move(row));
    }

    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("craft-audit"));
    out.set("inputSha256", Json::makeString(doc.inputSha256));
    out.set("engineProfile", Json::makeString(std::string(sed::level::engineProfileName(audit.effectiveEngineProfile))));
    out.set("craftScore", Json::makeNumber(static_cast<double>(audit.craftScore)));
    out.set("grade", Json::makeString(audit.grade));
    out.set("multiplayer", Json::makeBool(audit.multiplayer));
    out.set("errorCount", Json::makeNumber(static_cast<double>(audit.errorCount)));
    out.set("warningCount", Json::makeNumber(static_cast<double>(audit.warningCount)));
    out.set("advisoryCount", Json::makeNumber(static_cast<double>(audit.advisoryCount)));
    out.set("metrics", std::move(metrics));
    out.set("findings", std::move(findingsJson));
    out.set("lightSubdivisionTargets", std::move(targetsJson));
    return out;
}

namespace
{

std::vector<sed::SurfaceRef> parseSurfaceRefArray(const Json& arr, const char* context)
{
    if ( arr.type != Json::Type::Array )
        fail(kExitUsage, std::string(context) + " must be an array of {sector, surface} objects");
    std::vector<sed::SurfaceRef> refs;
    refs.reserve(arr.array.size());
    for ( const Json& item : arr.array )
    {
        if ( !item.isObject() )
            fail(kExitUsage, std::string(context) + " entries must be {sector, surface} objects");
        const Json* sec = item.find("sector");
        const Json* surf = item.find("surface");
        if ( !sec || sec->type != Json::Type::Number || !std::isfinite(sec->number) || std::floor(sec->number) != sec->number
            || !surf || surf->type != Json::Type::Number || !std::isfinite(surf->number) || std::floor(surf->number) != surf->number )
            fail(kExitUsage, std::string(context) + " entries require integer 'sector' and 'surface'");
        refs.push_back(sed::SurfaceRef{ static_cast<std::int32_t>(sec->number), static_cast<std::int32_t>(surf->number) });
    }
    return refs;
}

std::string writeEditedLevelAndHash(
    const OpenedDocument& doc,
    const sed::Level& edited,
    const fs::path& inputPath,
    const fs::path& outputPath)
{
    ExportDependencyScan scan{};
    scan.preserveDocumentTemplates = true;
    sed::Level persisted{};
    const std::string outText = buildOutput(doc, edited, &scan, &persisted);
    checkNewOutputTarget(inputPath, outputPath, true);
    writeNewFileAtomic(outputPath, outText);
    return sha256Hex(outText);
}

} // namespace

Json cmdUvAlignEdge(const std::vector<std::string>& args)
{
    if ( args.size() != 3 )
        fail(kExitUsage, "uv-align-edge requires <level> <request.json|-> <new-output>");
    const fs::path inputPath = levelPath(args[0]);
    const Json request = readRequest(args[1]);
    if ( !request.isObject() ) fail(kExitUsage, "uv-align-edge request must be a JSON object");
    checkSchemaVersion(request);
    const fs::path outputPath = levelPath(args[2]);

    const auto doc = openDocument(inputPath);
    sed::Level edited = doc.level;

    std::string mode = "bottom";
    if ( const Json* m = request.find("mode") )
    {
        if ( m->type != Json::Type::String ) fail(kExitUsage, "uv-align-edge 'mode' must be a string");
        mode = lower(m->str);
    }
    double tpu = sed::level::levelPixelPerUnit(edited);
    if ( const Json* v = request.find("texelsPerUnit") )
    {
        if ( v->type != Json::Type::Number || !std::isfinite(v->number) || !(v->number > 0.0) )
            fail(kExitUsage, "uv-align-edge 'texelsPerUnit' must be a positive finite number");
        tpu = v->number;
    }

    sed::level::UvEdgeAlignResult res{};
    if ( mode == "bottom" )
    {
        std::vector<sed::SurfaceRef> refs;
        if ( const Json* s = request.find("surfaces") )
        {
            refs = parseSurfaceRefArray(*s, "uv-align-edge 'surfaces'");
        }
        else
        {
            for ( std::size_t si = 0; si < edited.sectors.size(); ++si )
            {
                for ( std::size_t fi = 0; fi < edited.sectors[si].surfaces.size(); ++fi )
                {
                    if ( !edited.sectors[si].surfaces[fi].adjoin.has_value() )
                        refs.push_back(sed::SurfaceRef{ static_cast<std::int32_t>(si), static_cast<std::int32_t>(fi) });
                }
            }
        }
        res = sed::level::levelAlignUvToBottomEdge(edited, refs, tpu);
    }
    else if ( mode == "edge" )
    {
        const Json* sec = request.find("sector");
        const Json* va = request.find("vertexA");
        const Json* vb = request.find("vertexB");
        if ( !sec || sec->type != Json::Type::Number || std::floor(sec->number) != sec->number
            || !va || va->type != Json::Type::Number || std::floor(va->number) != va->number
            || !vb || vb->type != Json::Type::Number || std::floor(vb->number) != vb->number )
            fail(kExitUsage, "uv-align-edge mode='edge' requires integer 'sector', 'vertexA', and 'vertexB'");
        bool across = true;
        if ( const Json* a = request.find("acrossConnectedSectors") )
        {
            if ( a->type != Json::Type::Bool ) fail(kExitUsage, "'acrossConnectedSectors' must be boolean");
            across = a->boolean;
        }
        res = sed::level::levelAlignUvToEdge(
            edited, static_cast<std::int32_t>(sec->number),
            static_cast<std::int32_t>(va->number), static_cast<std::int32_t>(vb->number),
            tpu, across);
    }
    else
    {
        fail(kExitUsage, "uv-align-edge 'mode' must be 'bottom' or 'edge'");
    }

    if ( !res.valid )
        fail(kExitRefusal, res.error.empty() ? "uv-align-edge refused" : res.error);

    const std::string outSha = writeEditedLevelAndHash(doc, edited, inputPath, outputPath);
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("uv-align-edge"));
    out.set("mode", Json::makeString(mode));
    out.set("inputSha256", Json::makeString(doc.inputSha256));
    out.set("surfacesAligned", Json::makeNumber(static_cast<double>(res.surfacesAligned)));
    out.set("surfacesSkipped", Json::makeNumber(static_cast<double>(res.surfacesSkipped)));
    out.set("output", Json::makeString(pathForDiagnostic(outputPath)));
    out.set("outputSha256", Json::makeString(outSha));
    return out;
}

Json cmdCarvePolygon(const std::vector<std::string>& args)
{
    if ( args.size() != 3 )
        fail(kExitUsage, "carve-polygon requires <level> <request.json|-> <new-output>");
    const fs::path inputPath = levelPath(args[0]);
    const Json request = readRequest(args[1]);
    if ( !request.isObject() ) fail(kExitUsage, "carve-polygon request must be a JSON object");
    checkSchemaVersion(request);
    const fs::path outputPath = levelPath(args[2]);

    const auto doc = openDocument(inputPath);
    sed::Level edited = doc.level;
    sed::level::CarvePolygonBlockOptions opts{};

    if ( const Json* fp = request.find("footprint") )
    {
        if ( fp->type != Json::Type::Array ) fail(kExitUsage, "carve-polygon 'footprint' must be an array");
        for ( const Json& pt : fp->array )
        {
            if ( pt.type == Json::Type::Array && pt.array.size() == 2
                && pt.array[0].type == Json::Type::Number && pt.array[1].type == Json::Type::Number )
            {
                opts.footprint.push_back(sed::TPoint2{ pt.array[0].number, pt.array[1].number });
            }
            else if ( pt.isObject() )
            {
                const Json* x = pt.find("x");
                const Json* y = pt.find("y");
                if ( !x || x->type != Json::Type::Number || !y || y->type != Json::Type::Number )
                    fail(kExitUsage, "carve-polygon footprint point object requires numeric 'x' and 'y'");
                opts.footprint.push_back(sed::TPoint2{ x->number, y->number });
            }
            else
            {
                fail(kExitUsage, "carve-polygon footprint entries must be [x, y] or {x, y}");
            }
        }
    }
    else if ( const Json* center = request.find("center") )
    {
        if ( center->type != Json::Type::Array || center->array.size() != 2
            || center->array[0].type != Json::Type::Number || center->array[1].type != Json::Type::Number )
            fail(kExitUsage, "carve-polygon 'center' must be [x, y]");
        const Json* rad = request.find("radius");
        const Json* sides = request.find("sides");
        if ( !rad || rad->type != Json::Type::Number || !sides || sides->type != Json::Type::Number
            || std::floor(sides->number) != sides->number )
            fail(kExitUsage, "carve-polygon regular polygon requires numeric 'radius' and integer 'sides'");
        double rotDeg = 0.0;
        if ( const Json* r = request.find("rotationDeg") )
        {
            if ( r->type != Json::Type::Number ) fail(kExitUsage, "'rotationDeg' must be a number");
            rotDeg = r->number;
        }
        opts.footprint = sed::level::makeRegularPolygonFootprint(
            sed::TPoint2{ center->array[0].number, center->array[1].number },
            rad->number, static_cast<int>(sides->number), rotDeg);
    }
    else
    {
        fail(kExitUsage, "carve-polygon requires 'footprint' or ('center', 'radius', 'sides')");
    }

    const Json* zMin = request.find("zMin");
    const Json* zMax = request.find("zMax");
    if ( !zMin || zMin->type != Json::Type::Number || !zMax || zMax->type != Json::Type::Number )
        fail(kExitUsage, "carve-polygon requires numeric 'zMin' and 'zMax'");
    opts.zMin = zMin->number;
    opts.zMax = zMax->number;
    if ( const Json* wm = request.find("wallMaterial") )
    {
        if ( wm->type != Json::Type::String ) fail(kExitUsage, "'wallMaterial' must be a string");
        opts.wallMaterial = wm->str;
    }
    if ( const Json* cm = request.find("capMaterial") )
    {
        if ( cm->type != Json::Type::String ) fail(kExitUsage, "'capMaterial' must be a string");
        opts.capMaterial = cm->str;
    }
    if ( const Json* nt = request.find("nudgeInteriorThings") )
    {
        if ( nt->type != Json::Type::Bool ) fail(kExitUsage, "'nudgeInteriorThings' must be a boolean");
        opts.nudgeInteriorThings = nt->boolean;
    }

    const auto res = sed::level::levelCarvePolygonBlock(edited, opts);
    if ( !res.valid )
        fail(kExitRefusal, res.error.empty() ? "carve-polygon refused" : res.error);

    const std::string outSha = writeEditedLevelAndHash(doc, edited, inputPath, outputPath);
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("carve-polygon"));
    out.set("inputSha256", Json::makeString(doc.inputSha256));
    out.set("sectorsCleaved", Json::makeNumber(static_cast<double>(res.sectorsCleaved)));
    out.set("interiorPiecesDeleted", Json::makeNumber(static_cast<double>(res.interiorPiecesDeleted)));
    out.set("exposedSurfacesTextured", Json::makeNumber(static_cast<double>(res.exposedSurfacesTextured)));
    out.set("thingsNudged", Json::makeNumber(static_cast<double>(res.thingsNudged)));
    out.set("sectorCount", Json::makeNumber(static_cast<double>(edited.sectors.size())));
    out.set("output", Json::makeString(pathForDiagnostic(outputPath)));
    out.set("outputSha256", Json::makeString(outSha));
    return out;
}

Json cmdHollowBlock(const std::vector<std::string>& args)
{
    if ( args.size() != 3 )
        fail(kExitUsage, "hollow-block requires <level> <request.json|-> <new-output>");
    const fs::path inputPath = levelPath(args[0]);
    const Json request = readRequest(args[1]);
    if ( !request.isObject() ) fail(kExitUsage, "hollow-block request must be a JSON object");
    checkSchemaVersion(request);
    const fs::path outputPath = levelPath(args[2]);

    const Json* walls = request.find("boundaryWalls");
    if ( !walls ) fail(kExitUsage, "hollow-block requires 'boundaryWalls'");

    const auto doc = openDocument(inputPath);
    sed::Level edited = doc.level;
    sed::level::HollowEnclosedBlockOptions opts{};
    opts.boundaryWalls = parseSurfaceRefArray(*walls, "hollow-block 'boundaryWalls'");
    if ( const Json* fm = request.find("floorMaterial") )
    {
        if ( fm->type != Json::Type::String ) fail(kExitUsage, "'floorMaterial' must be a string");
        opts.floorMaterial = fm->str;
    }
    if ( const Json* cm = request.find("ceilingMaterial") )
    {
        if ( cm->type != Json::Type::String ) fail(kExitUsage, "'ceilingMaterial' must be a string");
        opts.ceilingMaterial = cm->str;
    }
    if ( const Json* cmp = request.find("colormap") )
    {
        if ( cmp->type != Json::Type::String ) fail(kExitUsage, "'colormap' must be a string");
        opts.colormap = cmp->str;
    }
    if ( const Json* fz = request.find("floorZ") )
    {
        if ( fz->type != Json::Type::Number || !std::isfinite(fz->number) ) fail(kExitUsage, "'floorZ' must be a finite number");
        opts.floorZ = fz->number;
    }
    if ( const Json* cz = request.find("ceilingZ") )
    {
        if ( cz->type != Json::Type::Number || !std::isfinite(cz->number) ) fail(kExitUsage, "'ceilingZ' must be a finite number");
        opts.ceilingZ = cz->number;
    }

    const auto res = sed::level::levelHollowEnclosedBlock(edited, opts);
    if ( !res.valid )
        fail(kExitRefusal, res.error.empty() ? "hollow-block refused" : res.error);

    const std::string outSha = writeEditedLevelAndHash(doc, edited, inputPath, outputPath);
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("hollow-block"));
    out.set("inputSha256", Json::makeString(doc.inputSha256));
    out.set("newSectorIndex", Json::makeNumber(static_cast<double>(res.newSectorIndex)));
    out.set("adjoinsCreated", Json::makeNumber(static_cast<double>(res.adjoinsCreated)));
    out.set("capsCreated", Json::makeNumber(static_cast<double>(res.capsCreated)));
    out.set("sectorCount", Json::makeNumber(static_cast<double>(edited.sectors.size())));
    out.set("output", Json::makeString(pathForDiagnostic(outputPath)));
    out.set("outputSha256", Json::makeString(outSha));
    return out;
}

Json cmdSplitOversizedFaces(const std::vector<std::string>& args)
{
    if ( args.size() < 2 || args.size() > 3 )
        fail(kExitUsage, "split-oversized-faces requires <level> [request.json|-] <new-output>");
    const fs::path inputPath = levelPath(args[0]);
    Json request = Json::makeObject();
    fs::path outputPath{};
    if ( args.size() == 2 )
    {
        outputPath = levelPath(args[1]);
    }
    else
    {
        request = readRequest(args[1]);
        if ( !request.isObject() ) fail(kExitUsage, "split-oversized-faces request must be a JSON object");
        checkSchemaVersion(request);
        outputPath = levelPath(args[2]);
    }

    std::size_t maxCorners = sed::level::kMaxRetailSurfaceVertices;
    if ( const Json* mc = request.find("maxCorners") )
    {
        if ( mc->type != Json::Type::Number || !std::isfinite(mc->number)
            || std::floor(mc->number) != mc->number || mc->number < 3 || mc->number > 64 )
            fail(kExitUsage, "split-oversized-faces 'maxCorners' must be an integer in 3..64");
        maxCorners = static_cast<std::size_t>(mc->number);
    }

    const auto doc = openDocument(inputPath);
    sed::Level edited = doc.level;
    const auto res = sed::level::levelSplitOversizedFaces(edited, maxCorners);

    const std::string outSha = writeEditedLevelAndHash(doc, edited, inputPath, outputPath);
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("split-oversized-faces"));
    out.set("inputSha256", Json::makeString(doc.inputSha256));
    out.set("maxCorners", Json::makeNumber(static_cast<double>(maxCorners)));
    out.set("facesExamined", Json::makeNumber(static_cast<double>(res.facesExamined)));
    out.set("facesSplit", Json::makeNumber(static_cast<double>(res.facesSplit)));
    out.set("polygonsCreated", Json::makeNumber(static_cast<double>(res.polygonsCreated)));
    out.set("adjoinsRebound", Json::makeNumber(static_cast<double>(res.adjoinsRebound)));
    out.set("skippedDegenerate", Json::makeNumber(static_cast<double>(res.skippedDegenerate)));
    out.set("output", Json::makeString(pathForDiagnostic(outputPath)));
    out.set("outputSha256", Json::makeString(outSha));
    return out;
}

Json cmdLightLossCuts(const std::vector<std::string>& args)
{
    if ( args.empty() || args.size() > 3 )
        fail(kExitUsage, "light-loss-cuts requires <level> [request.json|-] [new-output]");
    const fs::path inputPath = levelPath(args[0]);
    Json request = Json::makeObject();
    if ( args.size() >= 2 )
    {
        request = readRequest(args[1]);
        if ( !request.isObject() ) fail(kExitUsage, "light-loss-cuts request must be a JSON object");
        checkSchemaVersion(request);
    }
    const bool hasOutput = args.size() == 3;
    bool apply = hasOutput;
    if ( const Json* a = request.find("apply") )
    {
        if ( a->type != Json::Type::Bool ) fail(kExitUsage, "'apply' must be a boolean");
        apply = a->boolean;
    }
    if ( apply && !hasOutput )
        fail(kExitUsage, "light-loss-cuts with apply=true requires <new-output>");

    sed::level::LightingDetailCutOptions opts{};
    if ( const Json* v = request.find("errorThreshold") )
    {
        if ( v->type != Json::Type::Number || !std::isfinite(v->number) || v->number <= 0.0 )
            fail(kExitUsage, "'errorThreshold' must be a positive number");
        opts.errorThreshold = v->number;
    }
    if ( const Json* v = request.find("maxPiecesPerSurface") )
    {
        if ( v->type != Json::Type::Number || std::floor(v->number) != v->number || v->number < 2 || v->number > 64 )
            fail(kExitUsage, "'maxPiecesPerSurface' must be an integer in 2..64");
        opts.maxPiecesPerSurface = static_cast<std::int32_t>(v->number);
    }
    if ( const Json* v = request.find("minPieceSpan") )
    {
        if ( v->type != Json::Type::Number || !std::isfinite(v->number) || v->number <= 0.0 )
            fail(kExitUsage, "'minPieceSpan' must be a positive number");
        opts.minPieceSpan = v->number;
    }
    if ( const Json* v = request.find("gridSnapStep") )
    {
        if ( v->type != Json::Type::Number || !std::isfinite(v->number) || v->number < 0.0 )
            fail(kExitUsage, "'gridSnapStep' must be a non-negative number");
        opts.gridSnapStep = v->number;
    }
    if ( const Json* v = request.find("sampleSpacing") )
    {
        if ( v->type != Json::Type::Number || !std::isfinite(v->number) || v->number <= 0.0 )
            fail(kExitUsage, "'sampleSpacing' must be a positive number");
        opts.analysis.sampleSpacing = v->number;
    }
    if ( const Json* v = request.find("angleShading") )
    {
        if ( v->type != Json::Type::Bool ) fail(kExitUsage, "'angleShading' must be boolean");
        opts.analysis.angleShading = v->boolean;
    }
    if ( const Json* v = request.find("raycastShadows") )
    {
        if ( v->type != Json::Type::Bool ) fail(kExitUsage, "'raycastShadows' must be boolean");
        opts.analysis.raycastShadows = v->boolean;
    }
    if ( const Json* v = request.find("skipSky") )
    {
        if ( v->type != Json::Type::Bool ) fail(kExitUsage, "'skipSky' must be boolean");
        opts.analysis.skipSky = v->boolean;
    }
    if ( const Json* v = request.find("recomputeCornerLights") )
    {
        if ( v->type != Json::Type::Bool ) fail(kExitUsage, "'recomputeCornerLights' must be boolean");
        opts.recomputeCornerLights = v->boolean;
    }
    if ( const Json* v = request.find("skipCogProtectedSurfaces") )
    {
        if ( v->type != Json::Type::Bool ) fail(kExitUsage, "'skipCogProtectedSurfaces' must be boolean");
        opts.skipCogProtectedSurfaces = v->boolean;
    }
    if ( const Json* ts = request.find("targetSurfaces") )
    {
        opts.targetSurfaces = parseSurfaceRefArray(*ts, "light-loss-cuts 'targetSurfaces'");
        opts.analysis.targetSurfaces = opts.targetSurfaces;
    }
    bool applyBounce = false;
    if ( const Json* v = request.find("applyFullyLitBounce") )
    {
        if ( v->type != Json::Type::Bool ) fail(kExitUsage, "'applyFullyLitBounce' must be boolean");
        applyBounce = v->boolean;
    }
    sed::level::FullyLitEmitterOptions bounceOpts{};
    if ( const Json* v = request.find("fullyLitBounceScale") )
    {
        if ( v->type != Json::Type::Number || !std::isfinite(v->number) || v->number < 0.0 )
            fail(kExitUsage, "'fullyLitBounceScale' must be a non-negative number");
        bounceOpts.fullyLitBounceScale = v->number;
    }
    if ( const Json* v = request.find("fullyLitRange") )
    {
        if ( v->type != Json::Type::Number || !std::isfinite(v->number) || v->number <= 0.0 )
            fail(kExitUsage, "'fullyLitRange' must be a positive number");
        bounceOpts.range = v->number;
    }

    const auto doc = openDocument(inputPath);
    const auto ranked = sed::level::analyzeSurfaceLightingLoss(doc.level, opts.analysis);

    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("light-loss-cuts"));
    out.set("inputSha256", Json::makeString(doc.inputSha256));
    out.set("apply", Json::makeBool(apply));
    out.set("analyzedCount", Json::makeNumber(static_cast<double>(ranked.size())));
    out.set("worstMaxError", Json::makeNumber(ranked.empty() ? 0.0 : ranked.front().maxError));

    Json topArr = Json::makeArray();
    for ( std::size_t i = 0; i < std::min<std::size_t>(ranked.size(), 32u); ++i )
    {
        const auto& e = ranked[i];
        Json row = Json::makeObject();
        row.set("sector", Json::makeNumber(static_cast<double>(e.surface.sector)));
        row.set("surface", Json::makeNumber(static_cast<double>(e.surface.surface)));
        row.set("maxError", Json::makeNumber(e.maxError));
        row.set("rmsError", Json::makeNumber(e.rmsError));
        row.set("sampleCount", Json::makeNumber(static_cast<double>(e.sampleCount)));
        Json pt = Json::makeArray();
        pt.array.push_back(Json::makeNumber(e.peakWorldPoint.x));
        pt.array.push_back(Json::makeNumber(e.peakWorldPoint.y));
        pt.array.push_back(Json::makeNumber(e.peakWorldPoint.z));
        row.set("peakWorldPoint", std::move(pt));
        topArr.array.push_back(std::move(row));
    }
    out.set("surfaces", std::move(topArr));

    if ( apply )
    {
        sed::Level edited = doc.level;
        const auto cutRes = sed::level::levelCutSurfacesForLightingDetail(edited, opts);
        if ( !cutRes.ok )
            fail(kExitRefusal, cutRes.refusal.empty() ? "light-loss-cuts refused" : cutRes.refusal);
        std::size_t emittersCount = 0;
        std::size_t cornersBounced = 0;
        if ( applyBounce )
        {
            const auto defaultColor = [](std::string_view) -> std::optional<sed::ColorF>
            {
                return sed::ColorF{ 1.0f, 1.0f, 1.0f, 1.0f };
            };
            const auto emitters = sed::level::collectFullyLitSurfaceEmitters(edited, defaultColor, bounceOpts);
            emittersCount = emitters.size();
            cornersBounced = sed::level::applyFullyLitSurfaceBounce(
                edited, emitters, bounceOpts.raycastOcclusion, bounceOpts.maxPortalDepth);
        }
        const fs::path outputPath = levelPath(args[2]);
        const std::string outSha = writeEditedLevelAndHash(doc, edited, inputPath, outputPath);
        out.set("surfacesSubdivided", Json::makeNumber(static_cast<double>(cutRes.surfacesSubdivided)));
        out.set("newSurfacesCreated", Json::makeNumber(static_cast<double>(cutRes.newSurfacesCreated)));
        out.set("cornerLimitSkips", Json::makeNumber(static_cast<double>(cutRes.cornerLimitSkips)));
        out.set("cogProtectedSkips", Json::makeNumber(static_cast<double>(cutRes.cogProtectedSkips)));
        out.set("maxErrorBefore", Json::makeNumber(cutRes.maxErrorBefore));
        out.set("maxErrorAfter", Json::makeNumber(cutRes.maxErrorAfter));
        out.set("fullyLitEmitters", Json::makeNumber(static_cast<double>(emittersCount)));
        out.set("fullyLitCornersModified", Json::makeNumber(static_cast<double>(cornersBounced)));
        out.set("output", Json::makeString(pathForDiagnostic(outputPath)));
        out.set("outputSha256", Json::makeString(outSha));
    }
    return out;
}

Json cmdCogWiringGraph(const std::vector<std::string>& args)
{
    if ( args.empty() || args.size() > 2 )
        fail(kExitUsage, "cog-wiring-graph requires <level> [request.json|-]");
    const fs::path inputPath = levelPath(args[0]);
    Json request = Json::makeObject();
    if ( args.size() == 2 )
    {
        request = readRequest(args[1]);
        if ( !request.isObject() ) fail(kExitUsage, "cog-wiring-graph request must be a JSON object");
        checkSchemaVersion(request);
    }

    sed::level::CogWiringOptions opts{};
    if ( const Json* v = request.find("includeNullParameters") )
    {
        if ( v->type != Json::Type::Bool ) fail(kExitUsage, "'includeNullParameters' must be boolean");
        opts.includeNullParameters = v->boolean;
    }
    if ( const Json* v = request.find("fallbackToTypedCogValues") )
    {
        if ( v->type != Json::Type::Bool ) fail(kExitUsage, "'fallbackToTypedCogValues' must be boolean");
        opts.fallbackToTypedCogValues = v->boolean;
    }

    const auto doc = openDocument(inputPath);
    const auto graph = sed::level::buildCogWiringGraph(doc.level, {}, opts);

    auto kindToStr = [](const sed::level::CogReferenceKind k) -> const char*
    {
        switch ( k )
        {
            case sed::level::CogReferenceKind::thing: return "thing";
            case sed::level::CogReferenceKind::sector: return "sector";
            case sed::level::CogReferenceKind::surface: return "surface";
            default: return "other";
        }
    };

    auto serializeTether = [&](const sed::level::CogWiringTether& t) -> Json
    {
        Json row = Json::makeObject();
        row.set("cogIndex", Json::makeNumber(static_cast<double>(t.cogIndex)));
        row.set("parameterIndex", Json::makeNumber(static_cast<double>(t.parameterIndex)));
        row.set("symbolName", Json::makeString(t.symbolName));
        row.set("targetKind", Json::makeString(kindToStr(t.targetKind)));
        row.set("targetIndex", Json::makeNumber(static_cast<double>(t.targetIndex)));
        if ( t.surfaceRef )
        {
            Json sr = Json::makeObject();
            sr.set("sector", Json::makeNumber(static_cast<double>(t.surfaceRef->sector)));
            sr.set("surface", Json::makeNumber(static_cast<double>(t.surfaceRef->surface)));
            row.set("surfaceRef", std::move(sr));
        }
        Json sp = Json::makeArray();
        sp.array.push_back(Json::makeNumber(t.startPos.x));
        sp.array.push_back(Json::makeNumber(t.startPos.y));
        sp.array.push_back(Json::makeNumber(t.startPos.z));
        row.set("startPos", std::move(sp));
        Json ep = Json::makeArray();
        ep.array.push_back(Json::makeNumber(t.endPos.x));
        ep.array.push_back(Json::makeNumber(t.endPos.y));
        ep.array.push_back(Json::makeNumber(t.endPos.z));
        row.set("endPos", std::move(ep));
        row.set("valid", Json::makeBool(t.valid));
        row.set("eventCandidate", Json::makeBool(t.eventCandidate));
        row.set("linkId", Json::makeNumber(static_cast<double>(t.linkId)));
        row.set("mask", Json::makeNumber(static_cast<double>(t.mask)));
        return row;
    };

    std::vector<sed::level::CogWiringTether> selectedTethers = graph.tethers;
    if ( const Json* sf = request.find("surface") )
    {
        if ( !sf->isObject() ) fail(kExitUsage, "'surface' filter must be {sector, surface}");
        const Json* s = sf->find("sector");
        const Json* f = sf->find("surface");
        if ( !s || s->type != Json::Type::Number || !f || f->type != Json::Type::Number )
            fail(kExitUsage, "'surface' filter requires integer 'sector' and 'surface'");
        selectedTethers = sed::level::findCogTethersForEntity(
            graph, sed::SurfaceRef{ static_cast<std::int32_t>(s->number), static_cast<std::int32_t>(f->number) });
    }
    else if ( const Json* ek = request.find("entityKind") )
    {
        if ( ek->type != Json::Type::String ) fail(kExitUsage, "'entityKind' must be a string");
        const Json* ei = request.find("entityIndex");
        if ( !ei || ei->type != Json::Type::Number || std::floor(ei->number) != ei->number )
            fail(kExitUsage, "'entityKind' filter requires integer 'entityIndex'");
        const std::string k = lower(ek->str);
        sed::level::CogReferenceKind kind = sed::level::CogReferenceKind::other;
        if ( k == "thing" ) kind = sed::level::CogReferenceKind::thing;
        else if ( k == "sector" ) kind = sed::level::CogReferenceKind::sector;
        else if ( k == "surface" ) kind = sed::level::CogReferenceKind::surface;
        else fail(kExitUsage, "'entityKind' must be 'thing', 'sector', or 'surface'");
        selectedTethers = sed::level::findCogTethersForEntity(graph, kind, static_cast<std::int32_t>(ei->number));
    }

    Json nodesArr = Json::makeArray();
    std::size_t invalidCount = 0;
    for ( const auto& n : graph.nodes )
    {
        invalidCount += n.invalidReferenceCount;
        Json row = Json::makeObject();
        row.set("cogIndex", Json::makeNumber(static_cast<double>(n.cogIndex)));
        row.set("scriptName", Json::makeString(n.scriptName));
        row.set("hasSpatialTargets", Json::makeBool(n.hasSpatialTargets));
        row.set("invalidReferenceCount", Json::makeNumber(static_cast<double>(n.invalidReferenceCount)));
        Json hp = Json::makeArray();
        hp.array.push_back(Json::makeNumber(n.hubPosition.x));
        hp.array.push_back(Json::makeNumber(n.hubPosition.y));
        hp.array.push_back(Json::makeNumber(n.hubPosition.z));
        row.set("hubPosition", std::move(hp));
        nodesArr.array.push_back(std::move(row));
    }

    Json tethersArr = Json::makeArray();
    for ( const auto& t : selectedTethers )
        tethersArr.array.push_back(serializeTether(t));

    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("cog-wiring-graph"));
    out.set("inputSha256", Json::makeString(doc.inputSha256));
    out.set("nodeCount", Json::makeNumber(static_cast<double>(graph.nodes.size())));
    out.set("tetherCount", Json::makeNumber(static_cast<double>(selectedTethers.size())));
    out.set("invalidCount", Json::makeNumber(static_cast<double>(invalidCount)));
    out.set("nodes", std::move(nodesArr));
    out.set("tethers", std::move(tethersArr));
    return out;
}

Json cmdTemplateProvenance(const std::vector<std::string>& args)
{
    if ( args.size() != 2 )
        fail(kExitUsage, "template-provenance requires <level> <request.json|->");
    const fs::path inputPath = levelPath(args[0]);
    const Json request = readRequest(args[1]);
    if ( !request.isObject() ) fail(kExitUsage, "template-provenance request must be a JSON object");
    checkSchemaVersion(request);

    const auto doc = openDocument(inputPath);
    const sed::Thing* instance = nullptr;
    std::string templateName{};

    if ( const Json* ti = request.find("thing") )
    {
        if ( ti->type != Json::Type::Number || std::floor(ti->number) != ti->number
            || ti->number < 0 || static_cast<std::size_t>(ti->number) >= doc.level.things.size() )
            fail(kExitUsage, "template-provenance 'thing' index out of range");
        instance = &doc.level.things[static_cast<std::size_t>(ti->number)];
        templateName = !instance->templateName.empty() ? instance->templateName : instance->name;
    }
    if ( const Json* tn = request.find("templateName") )
    {
        if ( tn->type != Json::Type::String || tn->str.empty() )
            fail(kExitUsage, "template-provenance 'templateName' must be a non-empty string");
        templateName = tn->str;
    }
    if ( templateName.empty() )
        fail(kExitUsage, "template-provenance requires 'templateName' or valid 'thing' index");

    sed::assets::Templates baseTemplates{};
    if ( const Json* ts = request.find("templateSource") )
    {
        fs::path tplPath{};
        if ( ts->type == Json::Type::String ) tplPath = levelPath(ts->str);
        else if ( ts->isObject() && ts->find("path") && ts->find("path")->type == Json::Type::String )
            tplPath = levelPath(ts->find("path")->str);
        else fail(kExitUsage, "template-provenance 'templateSource' must be a path string or {path}");
        const std::string bytes = readFileBytes(tplPath);
        std::istringstream iss(bytes);
        baseTemplates = sed::assets::loadTemplates(iss);
    }

    const auto report = sed::assets::resolveTemplateProvenance(
        baseTemplates, doc.level.templates, templateName, instance);

    auto serializeFields = [](const std::vector<sed::assets::TemplateFieldProvenance>& list) -> Json
    {
        Json arr = Json::makeArray();
        for ( const auto& f : list )
        {
            Json row = Json::makeObject();
            row.set("name", Json::makeString(f.name));
            row.set("effectiveValue", Json::makeString(f.effectiveValue));
            row.set("definingSource", Json::makeString(f.definingSource));
            if ( f.overriddenFrom )
                row.set("overriddenFrom", Json::makeString(*f.overriddenFrom));
            arr.array.push_back(std::move(row));
        }
        return arr;
    };

    Json chainArr = Json::makeArray();
    for ( const std::string& step : report.chain )
        chainArr.array.push_back(Json::makeString(step));

    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("template-provenance"));
    out.set("inputSha256", Json::makeString(doc.inputSha256));
    out.set("templateName", Json::makeString(templateName));
    out.set("chain", std::move(chainArr));
    if ( report.missingParent )
        out.set("missingParent", Json::makeString(*report.missingParent));
    out.set("hasCycle", Json::makeBool(report.hasCycle));
    out.set("fieldCount", Json::makeNumber(static_cast<double>(report.fields.size())));
    out.set("fields", serializeFields(report.fields));
    out.set("instanceOverrides", serializeFields(report.instanceOverrides));
    return out;
}

Json cmdMatConvert16Bit(const std::vector<std::string>& args)
{
    if ( args.empty() || args.size() > 2 )
        fail(kExitUsage, "mat-convert-16bit requires <request.json|-> [new-output.mat]");
    const Json request = readRequest(args[0]);
    if ( !request.isObject() ) fail(kExitUsage, "mat-convert-16bit request must be a JSON object");
    checkSchemaVersion(request);

    const Json* mp = request.find("matPath");
    const Json* cp = request.find("cmpPath");
    if ( !mp || mp->type != Json::Type::String || mp->str.empty() )
        fail(kExitUsage, "mat-convert-16bit requires non-empty string 'matPath'");
    if ( !cp || cp->type != Json::Type::String || cp->str.empty() )
        fail(kExitUsage, "mat-convert-16bit requires non-empty string 'cmpPath'");
    bool preserveKey = true;
    if ( const Json* pk = request.find("preserveTransparencyKey") )
    {
        if ( pk->type != Json::Type::Bool ) fail(kExitUsage, "'preserveTransparencyKey' must be boolean");
        preserveKey = pk->boolean;
    }

    const fs::path matPath = levelPath(mp->str);
    const fs::path cmpPath = levelPath(cp->str);
    const std::string matBytes = readFileBytes(matPath);
    const std::string cmpBytes = readFileBytes(cmpPath);

    const auto chosenCmpOpt = sed::assets::parseCmp(
        std::as_bytes(std::span<const char>(cmpBytes.data(), cmpBytes.size())));
    if ( !chosenCmpOpt )
        fail(kExitInput, "mat-convert-16bit could not parse CMP file");
    const sed::assets::CmpFile& chosenCmp = *chosenCmpOpt;

    std::vector<std::byte> matByteVec(matBytes.size());
    if ( !matBytes.empty() )
        std::memcpy(matByteVec.data(), matBytes.data(), matBytes.size());
    const auto mat = sed::assets::MatFile::parse(std::move(matByteVec), &chosenCmp.palette);

    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("mat-convert-16bit"));
    out.set("inputSha256", Json::makeString(sha256Hex(matBytes)));

    if ( const Json* lcp = request.find("levelCmpPath") )
    {
        if ( lcp->type != Json::Type::String || lcp->str.empty() )
            fail(kExitUsage, "'levelCmpPath' must be a non-empty string");
        const std::string lvlCmpBytes = readFileBytes(levelPath(lcp->str));
        const auto levelCmpOpt = sed::assets::parseCmp(
            std::as_bytes(std::span<const char>(lvlCmpBytes.data(), lvlCmpBytes.size())));
        if ( !levelCmpOpt )
            fail(kExitInput, "mat-convert-16bit could not parse levelCmpPath CMP file");
        const auto rep = sed::assets::assessIndexedMatPaletteMismatch(
            std::as_bytes(std::span<const char>(matBytes.data(), matBytes.size())), chosenCmp, *levelCmpOpt);
        Json mismatch = Json::makeObject();
        mismatch.set("isIndexed", Json::makeBool(rep.isIndexed));
        mismatch.set("usesTransparencyKey", Json::makeBool(rep.usesTransparencyKey));
        mismatch.set("totalTexelCount", Json::makeNumber(static_cast<double>(rep.totalTexelCount)));
        mismatch.set("evaluatedTexelCount", Json::makeNumber(static_cast<double>(rep.evaluatedTexelCount)));
        mismatch.set("usedIndexCount", Json::makeNumber(static_cast<double>(rep.usedIndexCount)));
        mismatch.set("mismatchedPixelFraction", Json::makeNumber(rep.mismatchedPixelFraction));
        mismatch.set("maxChannelDiff", Json::makeNumber(static_cast<double>(rep.maxChannelDiff)));
        mismatch.set("meanRgbDistance", Json::makeNumber(rep.meanRgbDistance));
        mismatch.set("mismatchWarning", Json::makeBool(rep.mismatchWarning));
        out.set("paletteMismatch", std::move(mismatch));
    }

    sed::assets::MatTint tint{};
    if ( const Json* t = request.find("tint") )
    {
        if ( t->type != Json::Type::Array || t->array.size() != 3 )
            fail(kExitUsage, "'tint' must be an array of three numbers in [0, 1]");
        double channels[3]{};
        for ( std::size_t c = 0; c < 3; ++c )
        {
            const Json& v = t->array[c];
            if ( v.type != Json::Type::Number || !std::isfinite(v.number) || v.number < 0.0 || v.number > 1.0 )
                fail(kExitUsage, "'tint' must be an array of three numbers in [0, 1]");
            channels[c] = v.number;
        }
        tint = { channels[0], channels[1], channels[2] };
        Json echo = Json::makeArray();
        for ( const double c : channels ) echo.array.push_back(Json::makeNumber(c));
        out.set("tint", std::move(echo));
    }
    const double fullbrightShare = sed::assets::indexedMatFullbrightShare(mat, chosenCmp);
    if ( fullbrightShare >= 0.0 )
        out.set("fullbrightTexelShare", Json::makeNumber(fullbrightShare));

    const auto converted = sed::assets::convertIndexedMatToRgb565Bytes(mat, chosenCmp, preserveKey, tint);
    if ( !converted )
        fail(kExitRefusal, converted.error());

    const std::string_view outView(reinterpret_cast<const char*>(converted->data()), converted->size());
    out.set("outputBytes", Json::makeNumber(static_cast<double>(converted->size())));
    out.set("outputSha256", Json::makeString(sha256Hex(outView)));

    if ( args.size() == 2 )
    {
        const fs::path outputPath = levelPath(args[1]);
        checkNewOutputTarget(matPath, outputPath, true);
        writeNewFileAtomic(outputPath, outView);
        out.set("output", Json::makeString(pathForDiagnostic(outputPath)));
    }
    return out;
}

Json cmdExportFloorplan(const std::vector<std::string>& args)
{
    if ( args.size() < 2 || args.size() > 3 )
        fail(kExitUsage, "export-floorplan requires <level> [request.json|-] <new-output.png>");
    const fs::path inputPath = levelPath(args[0]);
    Json request = Json::makeObject();
    fs::path outputPath{};
    if ( args.size() == 2 )
    {
        outputPath = levelPath(args[1]);
    }
    else
    {
        request = readRequest(args[1]);
        if ( !request.isObject() ) fail(kExitUsage, "export-floorplan request must be a JSON object");
        checkSchemaVersion(request);
        outputPath = levelPath(args[2]);
    }

    std::string mode = "floorplan";
    if ( const Json* m = request.find("mode") )
    {
        if ( m->type != Json::Type::String ) fail(kExitUsage, "'mode' must be a string");
        mode = lower(m->str);
    }

    sed::render::FloorplanExportOptions opts{};
    if ( const Json* v = request.find("width") )
    {
        if ( v->type != Json::Type::Number || std::floor(v->number) != v->number || v->number < 16 || v->number > 4096 )
            fail(kExitUsage, "'width' must be an integer in 16..4096");
        opts.width = static_cast<std::int32_t>(v->number);
    }
    if ( const Json* v = request.find("height") )
    {
        if ( v->type != Json::Type::Number || std::floor(v->number) != v->number || v->number < 16 || v->number > 4096 )
            fail(kExitUsage, "'height' must be an integer in 16..4096");
        opts.height = static_cast<std::int32_t>(v->number);
    }
    if ( const Json* v = request.find("marginPx") )
    {
        if ( v->type != Json::Type::Number || !std::isfinite(v->number) || v->number < 0.0 )
            fail(kExitUsage, "'marginPx' must be a non-negative number");
        opts.marginPx = v->number;
    }
    if ( const Json* v = request.find("minZ") )
    {
        if ( v->type != Json::Type::Number || !std::isfinite(v->number) ) fail(kExitUsage, "'minZ' must be finite");
        opts.minZ = v->number;
    }
    if ( const Json* v = request.find("maxZ") )
    {
        if ( v->type != Json::Type::Number || !std::isfinite(v->number) ) fail(kExitUsage, "'maxZ' must be finite");
        opts.maxZ = v->number;
    }
    if ( const Json* v = request.find("theme") )
    {
        if ( v->type != Json::Type::String ) fail(kExitUsage, "'theme' must be a string");
        const std::string t = lower(v->str);
        if ( t == "black-on-white" || t == "blackonwhite" ) opts.theme = sed::render::FloorplanTheme::BlackOnWhite;
        else if ( t == "white-on-black" || t == "whiteonblack" ) opts.theme = sed::render::FloorplanTheme::WhiteOnBlack;
        else if ( t == "transparent-ink" || t == "transparentink" ) opts.theme = sed::render::FloorplanTheme::TransparentInk;
        else fail(kExitUsage, "'theme' must be 'black-on-white', 'white-on-black', or 'transparent-ink'");
    }
    if ( const Json* v = request.find("fillStyle") )
    {
        if ( v->type != Json::Type::String ) fail(kExitUsage, "'fillStyle' must be a string");
        const std::string fsStr = lower(v->str);
        if ( fsStr == "flat" ) opts.fillStyle = sed::render::FloorplanFillStyle::Flat;
        else if ( fsStr == "dithered" ) opts.fillStyle = sed::render::FloorplanFillStyle::Dithered;
        else if ( fsStr == "none" ) opts.fillStyle = sed::render::FloorplanFillStyle::None;
        else fail(kExitUsage, "'fillStyle' must be 'flat', 'dithered', or 'none'");
    }
    if ( const Json* v = request.find("suppressCoplanarAdjoins") )
    {
        if ( v->type != Json::Type::Bool ) fail(kExitUsage, "'suppressCoplanarAdjoins' must be boolean");
        opts.suppressCoplanarAdjoins = v->boolean;
    }
    if ( const Json* v = request.find("respectAutomapFlags") )
    {
        if ( v->type != Json::Type::Bool ) fail(kExitUsage, "'respectAutomapFlags' must be boolean");
        opts.respectAutomapFlags = v->boolean;
    }
    if ( const Json* v = request.find("tintWaterSectors") )
    {
        if ( v->type != Json::Type::Bool ) fail(kExitUsage, "'tintWaterSectors' must be boolean");
        opts.tintWaterSectors = v->boolean;
    }
    if ( const Json* v = request.find("lineScale") )
    {
        if ( v->type != Json::Type::Number || !std::isfinite(v->number) || v->number <= 0.0 )
            fail(kExitUsage, "'lineScale' must be a positive number");
        opts.lineScale = v->number;
    }

    const auto doc = openDocument(inputPath);
    sed::render::FloorplanExportResult res{};
    if ( mode == "floorplan" )
        res = sed::render::renderCleanFloorplanPng(doc.level, opts);
    else if ( mode == "heightmap16" )
        res = sed::render::renderFloorHeightmap16Png(doc.level, opts);
    else
        fail(kExitUsage, "export-floorplan 'mode' must be 'floorplan' or 'heightmap16'");

    if ( res.png.empty() )
        fail(kExitRefusal, "export-floorplan rendered zero sectors into PNG");

    const std::string_view pngView(reinterpret_cast<const char*>(res.png.data()), res.png.size());
    checkNewOutputTarget(inputPath, outputPath, true);
    writeNewFileAtomic(outputPath, pngView);

    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("export-floorplan"));
    out.set("mode", Json::makeString(mode));
    out.set("inputSha256", Json::makeString(doc.inputSha256));
    out.set("width", Json::makeNumber(static_cast<double>(res.width)));
    out.set("height", Json::makeNumber(static_cast<double>(res.height)));
    out.set("renderedSectorCount", Json::makeNumber(static_cast<double>(res.renderedSectorCount)));
    out.set("skippedSectorCount", Json::makeNumber(static_cast<double>(res.skippedSectorCount)));
    out.set("suppressedCoplanarAdjoinCount", Json::makeNumber(static_cast<double>(res.suppressedCoplanarAdjoinCount)));
    out.set("exteriorEdgeCount", Json::makeNumber(static_cast<double>(res.exteriorEdgeCount)));
    out.set("interiorEdgeCount", Json::makeNumber(static_cast<double>(res.interiorEdgeCount)));
    out.set("minElevation", Json::makeNumber(res.minElevation));
    out.set("maxElevation", Json::makeNumber(res.maxElevation));
    out.set("output", Json::makeString(pathForDiagnostic(outputPath)));
    out.set("outputBytes", Json::makeNumber(static_cast<double>(res.png.size())));
    out.set("outputSha256", Json::makeString(sha256Hex(pngView)));
    return out;
}

namespace
{

std::vector<std::int32_t> parseInt32Array(const Json& arr, const char* context)
{
    if ( arr.type != Json::Type::Array )
        fail(kExitUsage, std::string(context) + " must be an array of integers");
    std::vector<std::int32_t> out;
    out.reserve(arr.array.size());
    for ( const Json& v : arr.array )
    {
        if ( v.type != Json::Type::Number || !std::isfinite(v.number) || std::floor(v.number) != v.number )
            fail(kExitUsage, std::string(context) + " entries must be integers");
        out.push_back(static_cast<std::int32_t>(v.number));
    }
    return out;
}

sed::SurfaceRef parseSurfaceRefObject(const Json& obj, const char* context)
{
    if ( !obj.isObject() )
        fail(kExitUsage, std::string(context) + " must be a {sector, surface} object");
    const Json* sec = obj.find("sector");
    const Json* surf = obj.find("surface");
    if ( !sec || sec->type != Json::Type::Number || !std::isfinite(sec->number) || std::floor(sec->number) != sec->number
        || !surf || surf->type != Json::Type::Number || !std::isfinite(surf->number) || std::floor(surf->number) != surf->number )
        fail(kExitUsage, std::string(context) + " requires integer 'sector' and 'surface'");
    return sed::SurfaceRef{ static_cast<std::int32_t>(sec->number), static_cast<std::int32_t>(surf->number) };
}

sed::assets::ResourceLocator buildOptionalResourceLocator(const Json& request, bool& hasSources, sed::ProjectType kind)
{
    sed::assets::ResourceLocator locator;
    locator.setDroidWorksLayout(kind == sed::ProjectType::DroidWorks);
    hasSources = false;
    if ( const Json* roots = request.find("resourceRoots") )
    {
        if ( roots->type != Json::Type::Array )
            fail(kExitUsage, "'resourceRoots' must be an array of paths");
        for ( const Json& r : roots->array )
        {
            if ( r.type != Json::Type::String || r.str.empty() )
                fail(kExitUsage, "'resourceRoots' entries must be non-empty strings");
            locator.addRoot(fs::path(r.str));
            hasSources = true;
        }
    }
    if ( const Json* gobs = request.find("gobs") )
    {
        if ( gobs->type != Json::Type::Array )
            fail(kExitUsage, "'gobs' must be an array of archive paths");
        for ( const Json& g : gobs->array )
        {
            if ( g.type != Json::Type::String || g.str.empty() )
                fail(kExitUsage, "'gobs' entries must be non-empty strings");
            const fs::path archivePath(g.str);
            const std::string bytes = readArchiveBytes(archivePath);
            admitCapturedArchive(bytes, archivePath);
            locator.mountGob(sed::assets::GobArchive::fromBytes(toBytes(bytes), archivePath));
            hasSources = true;
        }
    }
    return locator;
}

sed::assets::Templates loadOptionalTemplatesFromRequest(const Json& request)
{
    sed::assets::Templates templates;
    if ( const Json* ts = request.find("templateSource") )
    {
        if ( ts->type == Json::Type::String && !ts->str.empty() )
        {
            const std::string tplText = readFileBytes(fs::path(ts->str), 16u << 20);
            std::istringstream iss(tplText);
            templates = sed::assets::loadTemplates(iss);
        }
        else if ( ts->isObject() )
        {
            templates = loadTemplateSource(*ts)->database;
        }
        else
        {
            fail(kExitUsage, "'templateSource' must be a path string or bound file object");
        }
    }
    return templates;
}

Json cmdRideAudit(const std::vector<std::string>& args)
{
    if ( args.empty() || args.size() > 2 )
        fail(kExitUsage, "ride-audit requires <level> [request.json|-]");
    Json request = Json::makeObject();
    if ( args.size() == 2 )
    {
        request = readRequest(args[1]);
        if ( !request.isObject() ) fail(kExitUsage, "ride-audit request must be a JSON object");
        checkSchemaVersion(request);
    }
    const auto doc = openDocument(args[0]);
    checkRevision(doc, request);

    // What the game knows besides the level: its static.jkl, and a template file when one is named.
    sed::assets::Templates known;
    bool isKnown = false;
    const auto learn = [&known, &isKnown](const sed::assets::Templates& templates)
    {
        for ( std::size_t i = 0; i < templates.size(); ++i )
        {
            (void)known.addOrUpdate(*templates.get(i));
        }
        // JK's own static.jkl lists none, which is an answer too.
        isKnown = true;
    };
    sed::assets::ResourceLocator locator;
    locator.setDroidWorksLayout(doc.level.kind == sed::ProjectType::DroidWorks);
    const auto paths = [&request](const char* const name)
    {
        std::vector<fs::path> out;
        const Json* list = request.find(name);
        if ( list && list->type != Json::Type::Array )
            fail(kExitUsage, "'" + std::string(name) + "' must be an array of paths");
        for ( std::size_t i = 0; list && i < list->array.size(); ++i )
        {
            if ( list->array[i].type != Json::Type::String )
                fail(kExitUsage, "'" + std::string(name) + "' entries must be strings");
            out.emplace_back(list->array[i].str);
        }
        return out;
    };
    for ( const auto& root : paths("resourceRoots") ) locator.addRoot(root);
    for ( const auto& archivePath : paths("gobs") )
    {
        const auto bytes = readArchiveBytes(archivePath);
        admitCapturedArchive(bytes, archivePath);
        locator.mountGob(sed::assets::GobArchive::fromBytes(toBytes(bytes), archivePath));
    }
    constexpr std::size_t kMaxStaticBytes = 16u * 1024u * 1024u;
    if ( const auto text = locator.tryReadBinary("jkl/static.jkl", kMaxStaticBytes) )
        learn(templatesInJkl({ reinterpret_cast<const char*>(text->data()), text->size() }));
    if ( request.find("templateSource") )
        learn(loadOptionalTemplatesFromRequest(request));

    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("ride-audit"));
    out.set("inputSha256", Json::makeString(doc.inputSha256));
    for ( auto& [name, value] : rideAuditReport(doc.level, request, isKnown ? &known : nullptr).object )
    {
        out.set(name, std::move(value));
    }
    return out;
}

Json cmdPlayerViewAudit(const std::vector<std::string>& args)
{
    if ( args.empty() || args.size() > 2 )
        fail(kExitUsage, "player-view-audit requires <level> [request.json|-]");
    const Json request = args.size() == 2 ? readRequest(args[1]) : Json::makeObject();
    if ( !request.isObject() ) fail(kExitUsage, "player-view-audit request must be a JSON object");
    checkSchemaVersion(request);
    const auto doc = openDocument(args[0]);
    checkRevision(doc, request);
    if ( doc.level.kind != sed::ProjectType::JKDF2 && doc.level.kind != sed::ProjectType::MOTS )
        failCoded(kExitRefusal, "playerViewUnsupportedGame",
            "player-view-audit knows the movement and drawing rules of Jedi Knight and Mysteries of the Sith only");

    auto parsed = parsePlayerViewRequest(request, doc.level);
    const auto templates = loadOptionalTemplatesFromRequest(request);
    bool hasResources = false;
    const auto resources = buildOptionalResourceLocator(request, hasResources, doc.level.kind);
    parsed.options.templates = &templates;
    parsed.options.resources = hasResources ? &resources : nullptr;
    Json out = playerViewReportJson(sed::level::auditPlayerView(doc.level, parsed.options), doc.level, parsed);
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("player-view-audit"));
    out.set("inputSha256", Json::makeString(doc.inputSha256));
    out.set("game", Json::makeString(doc.level.kind == sed::ProjectType::MOTS ? "mots" : "jk"));
    return out;
}

// The engine ignores a fog.json over 4 MiB. Twice that is read, so the check can say so instead of failing to open it.
constexpr std::size_t kMaxLevelFogReadBytes = 8u * 1024u * 1024u;

void requireLevelFogGame(const OpenedDocument& doc, const char* command)
{
    if ( doc.level.kind != sed::ProjectType::JKDF2 && doc.level.kind != sed::ProjectType::MOTS )
        failCoded(kExitRefusal, "levelFogUnsupportedGame",
            std::string(command) + " is for Jedi Knight and Mysteries of the Sith levels: only their OpenJKDF2 engine reads fog.json");
}

Json cmdFogCheck(const std::vector<std::string>& args)
{
    if ( args.size() < 2 || args.size() > 3 )
        fail(kExitUsage, "fog-check requires <level> <fog.json> [request.json|-]");
    const Json request = args.size() == 3 ? readRequest(args[2]) : Json::makeObject();
    if ( !request.isObject() ) fail(kExitUsage, "fog-check request must be a JSON object");
    checkSchemaVersion(request);
    const auto doc = openDocument(args[0]);
    checkRevision(doc, request);
    requireLevelFogGame(doc, "fog-check");
    const std::string fogText = readFileBytes(args[1], kMaxLevelFogReadBytes);
    Json out = levelFogCheckJson(doc.level, fs::path(args[0]).filename().string(), fogText, request);
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("fog-check"));
    out.set("inputSha256", Json::makeString(doc.inputSha256));
    out.set("fogSha256", Json::makeString(sha256Hex(fogText)));
    out.set("game", Json::makeString(doc.level.kind == sed::ProjectType::MOTS ? "mots" : "jk"));
    return out;
}

Json cmdFogProfile(const std::vector<std::string>& args)
{
    if ( args.size() != 2 && args.size() != 4 )
        fail(kExitUsage, "fog-profile requires <level> <request.json|-> [expected-output-sha256 new-output.json]");
    const bool apply = args.size() == 4;
    std::string expected;
    if ( apply )
    {
        expected = lower(args[2]);
        if ( expected.size() != 64 || !std::all_of(expected.begin(), expected.end(),
                [](const char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); }) )
            fail(kExitUsage, "fog-profile expected output SHA-256 must be 64 hexadecimal characters");
        if ( extensionOf(args[3]) != ".json" )
            fail(kExitUsage, "fog-profile output must end in .json");
    }
    const Json request = readRequest(args[1]);
    if ( !request.isObject() ) fail(kExitUsage, "fog-profile request must be a JSON object");
    checkSchemaVersion(request);
    const auto doc = openDocument(args[0]);
    checkRevision(doc, request);
    requireLevelFogGame(doc, "fog-profile");

    std::optional<std::string> existing{};
    const Json* mergeHash = request.find("mergeFromSha256");
    if ( const auto source = levelFogMergeSource(request) )
    {
        existing = readFileBytes(*source, kMaxLevelFogReadBytes);
        if ( mergeHash )
        {
            if ( mergeHash->type != Json::Type::String ) fail(kExitUsage, "mergeFromSha256 must be a string");
            if ( lower(mergeHash->str) != sha256Hex(*existing) )
                failCoded(kExitConflict, "levelFogMergeSourceChanged",
                    "mergeFromSha256 does not match the existing fog.json (stale request)");
        }
    }
    else if ( mergeHash )
    {
        fail(kExitUsage, "mergeFromSha256 needs mergeFrom");
    }

    LevelFogProfilePlan plan = levelFogProfilePlan(doc.level, fs::path(args[0]).filename().string(), request, existing);
    const std::string outputHash = sha256Hex(plan.text);
    if ( apply && expected != outputHash )
        failCoded(kExitConflict, "levelFogPlanMismatch", "Reviewed fog.json does not match; plan again");
    Json out = std::move(plan.report);
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("fog-profile"));
    out.set("inputSha256", Json::makeString(doc.inputSha256));
    out.set("game", Json::makeString(doc.level.kind == sed::ProjectType::MOTS ? "mots" : "jk"));
    if ( existing ) out.set("mergeFromSha256", Json::makeString(sha256Hex(*existing)));
    out.set("outputSha256", Json::makeString(outputHash));
    if ( apply )
    {
        checkNewOutputTarget(args[0], args[3], true);
        writeNewFileAtomic(args[3], plan.text);
        out.set("output", Json::makeString(pathForDiagnostic(fs::path(args[3]))));
    }
    out.set("published", Json::makeBool(apply));
    return out;
}

Json cmdCoopAudit(const std::vector<std::string>& args)
{
    if ( args.empty() || args.size() > 2 )
        fail(kExitUsage, "coop-audit requires <level> [request.json|-]");
    const Json request = args.size() == 2 ? readRequest(args[1]) : Json::makeObject();
    if ( !request.isObject() ) fail(kExitUsage, "coop-audit request must be a JSON object");
    checkSchemaVersion(request);
    const auto doc = openDocument(args[0]);
    checkRevision(doc, request);
    if ( doc.level.kind != sed::ProjectType::JKDF2 && doc.level.kind != sed::ProjectType::MOTS )
        failCoded(kExitRefusal, "coopAuditUnsupportedGame",
            "coop-audit supports Jedi Knight and Mysteries of the Sith levels only");

    auto parsed = parseCoopAuditRequest(request);
    const auto templates = loadOptionalTemplatesFromRequest(request);
    bool hasResources = false;
    const auto resources = buildOptionalResourceLocator(request, hasResources, doc.level.kind);
    parsed.options.templates = &templates;
    parsed.options.resources = hasResources ? &resources : nullptr;
    Json out = coopAuditReportJson(sed::level::auditCoopReadiness(doc.level, parsed.options), parsed.limit);
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("coop-audit"));
    out.set("inputSha256", Json::makeString(doc.inputSha256));
    out.set("game", Json::makeString(doc.level.kind == sed::ProjectType::MOTS ? "mots" : "jk"));
    return out;
}

Json cmdMpFlowAudit(const std::vector<std::string>& args)
{
    if ( args.empty() || args.size() > 2 )
        fail(kExitUsage, "mp-flow-audit requires <level> [request.json|-]");
    const Json request = args.size() == 2 ? readRequest(args[1]) : Json::makeObject();
    if ( !request.isObject() ) fail(kExitUsage, "mp-flow-audit request must be a JSON object");
    checkSchemaVersion(request);
    const auto doc = openDocument(args[0]);
    checkRevision(doc, request);
    if ( doc.level.kind != sed::ProjectType::JKDF2 && doc.level.kind != sed::ProjectType::MOTS )
        failCoded(kExitRefusal, "mpFlowUnsupportedGame",
            "mp-flow-audit supports Jedi Knight and Mysteries of the Sith levels only");

    auto parsed = parseMpFlowAuditRequest(request);
    const auto templates = loadOptionalTemplatesFromRequest(request);
    parsed.options.templates = &templates;
    Json out = mpFlowAuditReportJson(sed::level::auditMpFlow(doc.level, parsed.options), parsed.limit);
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("mp-flow-audit"));
    out.set("inputSha256", Json::makeString(doc.inputSha256));
    out.set("game", Json::makeString(doc.level.kind == sed::ProjectType::MOTS ? "mots" : "jk"));
    return out;
}

Json cmdOpenJkdf2VerifyPlan(const std::vector<std::string>& args)
{
    if ( args.empty() || args.size() > 2 )
        fail(kExitUsage, "openjkdf2-verify-plan requires <level> [request.json|-]");
    const Json request = args.size() == 2 ? readRequest(args[1]) : Json::makeObject();
    if ( !request.isObject() ) fail(kExitUsage, "openjkdf2-verify-plan request must be a JSON object");
    checkSchemaVersion(request);
    const auto doc = openDocument(args[0]);
    checkRevision(doc, request);
    if ( doc.level.kind != sed::ProjectType::JKDF2 && doc.level.kind != sed::ProjectType::MOTS )
        failCoded(kExitRefusal, "openjkdf2VerifyUnsupportedGame",
            "openjkdf2-verify-plan supports Jedi Knight and Mysteries of the Sith levels only");

    const auto parsed = parseOpenJkdf2VerifyRequest(request);
    const auto plan = sed::level::buildOpenJkdf2VerifyPlan(doc.level, parsed.options);
    Json out = openJkdf2VerifyPlanJson(plan, parsed);
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("openjkdf2-verify-plan"));
    out.set("inputSha256", Json::makeString(doc.inputSha256));
    out.set("game", Json::makeString(doc.level.kind == sed::ProjectType::MOTS ? "mots" : "jk"));
    return out;
}

sed::assets::RgbaImage makeSolidRgbaImage(std::int32_t width, std::int32_t height, std::array<std::uint8_t, 4> rgba)
{
    sed::assets::RgbaImage img{};
    img.width = width;
    img.height = height;
    img.rgba.resize(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4u);
    for ( std::size_t i = 0; i < static_cast<std::size_t>(width) * static_cast<std::size_t>(height); ++i )
    {
        img.rgba[i * 4 + 0] = rgba[0];
        img.rgba[i * 4 + 1] = rgba[1];
        img.rgba[i * 4 + 2] = rgba[2];
        img.rgba[i * 4 + 3] = rgba[3];
    }
    return img;
}

std::array<std::uint8_t, 3> parseRgbArray(const Json& arr, const char* context)
{
    if ( arr.type != Json::Type::Array || arr.array.size() != 3 )
        fail(kExitUsage, std::string(context) + " must be an [r, g, b] array of 3 integers in 0..255");
    std::array<std::uint8_t, 3> out{};
    for ( std::size_t i = 0; i < 3; ++i )
    {
        const Json& v = arr.array[i];
        if ( v.type != Json::Type::Number || !std::isfinite(v.number) || v.number < 0.0 || v.number > 255.0 )
            fail(kExitUsage, std::string(context) + " channel must be in 0..255");
        out[i] = static_cast<std::uint8_t>(std::lround(v.number));
    }
    return out;
}

Json vec3ToJson(const sed::TVector& v)
{
    Json arr = Json::makeArray();
    arr.array = { Json::makeNumber(v.x), Json::makeNumber(v.y), Json::makeNumber(v.z) };
    return arr;
}

Json surfaceRefToJson(const sed::SurfaceRef& ref)
{
    Json o = Json::makeObject();
    o.set("sector", Json::makeNumber(static_cast<double>(ref.sector)));
    o.set("surface", Json::makeNumber(static_cast<double>(ref.surface)));
    return o;
}

void maybeWriteAssistantCog(
    const Json& request,
    const std::string& scriptName,
    const std::string& scriptText,
    Json& writtenAssets)
{
    if ( scriptName.empty() || scriptText.empty() ) return;
    if ( const Json* dir = request.find("assetOutputDir") )
    {
        if ( dir->type != Json::Type::String || dir->str.empty() )
            fail(kExitUsage, "'assetOutputDir' must be a non-empty directory path string");
        const fs::path cogDir = fs::path(dir->str) / "cog";
        std::error_code ec;
        fs::create_directories(cogDir, ec);
        const fs::path dst = cogDir / scriptName;
        checkNewOutputTarget(dst, dst, false);
        writeNewFileAtomic(dst, scriptText);
        writtenAssets.array.push_back(Json::makeString(pathForDiagnostic(dst)));
    }
}

Json finishGeosithAssistant(
    const char* commandName,
    const OpenedDocument& doc,
    const sed::Level& edited,
    const fs::path& inputPath,
    const fs::path& outputPath,
    const Json& request,
    const sed::level::GeosithAssistantResult& res)
{
    if ( !res.ok )
        failCoded(kExitRefusal, "geosithAssistantRefused", res.error.empty() ? "GeoSith assistant refused" : res.error);
    Json writtenAssets = Json::makeArray();
    maybeWriteAssistantCog(request, res.generatedScriptName, res.generatedScriptText, writtenAssets);
    const std::string outSha = writeEditedLevelAndHash(doc, edited, inputPath, outputPath);
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString(commandName));
    out.set("inputSha256", Json::makeString(doc.inputSha256));
    out.set("placedCogIndex", Json::makeNumber(static_cast<double>(res.placedCogIndex)));
    Json replaced = Json::makeArray();
    for ( const std::int32_t idx : res.replacedCogIndices )
        replaced.array.push_back(Json::makeNumber(static_cast<double>(idx)));
    out.set("replacedCogIndices", std::move(replaced));
    out.set("generatedScriptName", Json::makeString(res.generatedScriptName));
    out.set("generatedScriptText", Json::makeString(res.generatedScriptText));
    if ( !res.projectedDirections.empty() )
    {
        Json dirs = Json::makeArray();
        for ( const auto& d : res.projectedDirections ) dirs.array.push_back(vec3ToJson(d));
        out.set("projectedDirections", std::move(dirs));
    }
    if ( res.padAThing >= 0 ) out.set("padAThing", Json::makeNumber(static_cast<double>(res.padAThing)));
    if ( res.padBThing >= 0 ) out.set("padBThing", Json::makeNumber(static_cast<double>(res.padBThing)));
    out.set("writtenAssets", std::move(writtenAssets));
    out.set("output", Json::makeString(pathForDiagnostic(outputPath)));
    out.set("outputSha256", Json::makeString(outSha));
    return out;
}

} // namespace

Json cmdThingResize(const std::vector<std::string>& args)
{
    if ( args.size() < 2 || args.size() > 3 )
        fail(kExitUsage, "thing-resize requires <level> <request.json|-> [new-output]");
    const fs::path inputPath = levelPath(args[0]);
    const Json request = readRequest(args[1]);
    if ( !request.isObject() ) fail(kExitUsage, "thing-resize request must be a JSON object");
    checkSchemaVersion(request);

    const std::int32_t thingIndex = int32Field(request, "thing", 0);
    sed::assets::ThingResizeOptions opts{};
    if ( request.find("scale") ) opts.scale = numberField(request, "scale", 0);
    auto optBool = [&](const char* key, bool& dst) {
        if ( const Json* v = request.find(key) )
        {
            if ( v->type != Json::Type::Bool ) fail(kExitUsage, std::string("thing-resize '") + key + "' must be boolean");
            dst = v->boolean;
        }
    };
    optBool("scaleHealth", opts.scaleHealth);
    optBool("collapseToLod0", opts.collapseToLod0);
    optBool("collapseToLod0WhenEnlarged", opts.collapseToLod0WhenEnlarged);
    optBool("scaleAnimations", opts.scaleAnimations);
    optBool("scaleSoundAndAudio", opts.scaleSoundAndAudio);
    optBool("scaleAi", opts.scaleAi);
    optBool("scaleProjectilesAndExplosions", opts.scaleProjectilesAndExplosions);
    optBool("scaleActorDropCogs", opts.scaleActorDropCogs);
    if ( const Json* s = request.find("customSuffix") )
    {
        if ( s->type != Json::Type::String ) fail(kExitUsage, "thing-resize 'customSuffix' must be a string");
        opts.customSuffix = s->str;
    }

    const auto doc = openDocument(inputPath);
    sed::Level edited = doc.level;
    sed::assets::Templates templates = loadOptionalTemplatesFromRequest(request);
    bool hasLocator = false;
    sed::assets::ResourceLocator locator = buildOptionalResourceLocator(request, hasLocator, doc.level.kind);
    (void)hasLocator;

    const auto plan = sed::assets::planScaledThingFamily(edited, templates, locator, thingIndex, opts);
    if ( !plan.ok )
        failCoded(kExitRefusal, plan.errorCode.empty() ? "thingResizePlanFailed" : plan.errorCode,
            plan.error.empty() ? "Thing resize plan refused" : plan.error);

    bool doApply = (args.size() == 3);
    if ( const Json* a = request.find("apply") )
    {
        if ( a->type != Json::Type::Bool ) fail(kExitUsage, "thing-resize 'apply' must be boolean");
        doApply = a->boolean;
    }

    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("thing-resize"));
    out.set("applied", Json::makeBool(doApply));
    out.set("inputSha256", Json::makeString(doc.inputSha256));
    out.set("thingIndex", Json::makeNumber(static_cast<double>(plan.thingIndex)));
    out.set("scale", Json::makeNumber(plan.scale));
    out.set("clampedPlaybackScale", Json::makeNumber(plan.clampedPlaybackScale));
    out.set("explosionCapScale", Json::makeNumber(plan.explosionCapScale));
    out.set("sourceTemplateName", Json::makeString(plan.sourceTemplateName));
    out.set("derivedTemplateName", Json::makeString(plan.derivedTemplateName));
    out.set("supportHeight", Json::makeNumber(plan.supportHeight));
    out.set("originalPosition", vec3ToJson(plan.originalPosition));
    out.set("groundedPosition", vec3ToJson(plan.groundedPosition));
    out.set("deltaZ", Json::makeNumber(plan.deltaZ));
    out.set("derivedTemplateCount", Json::makeNumber(static_cast<double>(plan.derivedTemplates.size())));
    out.set("stagedFileCount", Json::makeNumber(static_cast<double>(plan.stagedFiles.size())));

    Json stagedJson = Json::makeArray();
    for ( const auto& f : plan.stagedFiles )
    {
        Json row = Json::makeObject();
        row.set("relativePath", Json::makeString(pathForDiagnostic(f.relativePath)));
        row.set("assetName", Json::makeString(f.assetName));
        row.set("bytes", Json::makeNumber(static_cast<double>(f.bytes.size())));
        stagedJson.array.push_back(std::move(row));
    }
    out.set("stagedFiles", std::move(stagedJson));

    Json warningsJson = Json::makeArray();
    for ( const auto& w : plan.warnings ) warningsJson.array.push_back(Json::makeString(w));
    out.set("warnings", std::move(warningsJson));

    if ( doApply )
    {
        if ( args.size() != 3 )
            fail(kExitUsage, "thing-resize with apply=true requires <new-output>");
        const fs::path outputPath = levelPath(args[2]);
        fs::path projectDir = outputPath.parent_path();
        if ( const Json* pd = request.find("projectDir") )
        {
            if ( pd->type != Json::Type::String || pd->str.empty() )
                fail(kExitUsage, "thing-resize 'projectDir' must be a non-empty directory path");
            projectDir = fs::path(pd->str);
        }
        const auto receipt = sed::assets::applyScaledThingFamily(edited, templates, plan, projectDir);
        if ( !receipt.ok )
            failCoded(kExitRefusal, receipt.errorCode.empty() ? "thingResizeApplyFailed" : receipt.errorCode,
                receipt.error.empty() ? "Thing resize apply refused" : receipt.error);
        const std::string outSha = writeEditedLevelAndHash(doc, edited, inputPath, outputPath);
        out.set("appliedTemplateName", Json::makeString(receipt.appliedTemplateName));
        out.set("appliedPosition", vec3ToJson(receipt.appliedPosition));
        out.set("templatesAdded", Json::makeNumber(static_cast<double>(receipt.templatesAdded)));
        Json written = Json::makeArray();
        for ( const auto& p : receipt.writtenFiles ) written.array.push_back(Json::makeString(pathForDiagnostic(p)));
        out.set("writtenFiles", std::move(written));
        out.set("output", Json::makeString(pathForDiagnostic(outputPath)));
        out.set("outputSha256", Json::makeString(outSha));
    }
    return out;
}

Json cmdSurfaceStampDecal(const std::vector<std::string>& args)
{
    if ( args.size() != 3 )
        fail(kExitUsage, "surface-stamp-decal requires <level> <request.json|-> <new-output>");
    const fs::path inputPath = levelPath(args[0]);
    const Json request = readRequest(args[1]);
    if ( !request.isObject() ) fail(kExitUsage, "surface-stamp-decal request must be a JSON object");
    checkSchemaVersion(request);
    const fs::path outputPath = levelPath(args[2]);

    const sed::SurfaceRef target{
        int32Field(request, "sector", 0),
        int32Field(request, "surface", 0)
    };

    const auto doc = openDocument(inputPath);
    sed::Level edited = doc.level;

    sed::level::DecalStampOptions opts{};
    if ( request.find("maxResolution") ) opts.maxResolution = int32Field(request, "maxResolution", 0);
    if ( request.find("overrideWidth") ) opts.overrideWidth = int32Field(request, "overrideWidth", 0);
    if ( request.find("overrideHeight") ) opts.overrideHeight = int32Field(request, "overrideHeight", 0);
    if ( request.find("mipmaps") ) opts.mipmaps = int32Field(request, "mipmaps", 0);
    if ( const Json* v = request.find("neutralGreys") )
    {
        if ( v->type != Json::Type::Bool ) fail(kExitUsage, "'neutralGreys' must be boolean");
        opts.neutralGreys = v->boolean;
    }
    if ( const Json* v = request.find("outputMaterialPrefix") )
    {
        if ( v->type != Json::Type::String || v->str.empty() )
            fail(kExitUsage, "'outputMaterialPrefix' must be a non-empty string");
        opts.outputMaterialPrefix = v->str;
    }

    if ( const Json* decalsJson = request.find("decals") )
    {
        if ( decalsJson->type != Json::Type::Array ) fail(kExitUsage, "'decals' must be an array");
        for ( const Json& d : decalsJson->array )
        {
            if ( !d.isObject() ) fail(kExitUsage, "decal entries must be objects");
            sed::level::ProjectedSurfaceDecal decal{};
            if ( const Json* imgPath = d.find("imagePath") )
            {
                if ( imgPath->type != Json::Type::String || imgPath->str.empty() )
                    fail(kExitUsage, "decal 'imagePath' must be a non-empty string");
                const std::string bytes = readFileBytes(fs::path(imgPath->str), 32u << 20);
                const auto span = std::as_bytes(std::span(bytes.data(), bytes.size()));
                const bool isJpeg = bytes.size() >= 2
                    && static_cast<unsigned char>(bytes[0]) == 0xFFu
                    && static_cast<unsigned char>(bytes[1]) == 0xD8u;
                decal.image = isJpeg ? sed::assets::decodeJpeg(span) : sed::assets::decodePng(span);
            }
            else if ( const Json* rgbJson = d.find("solidRgb") )
            {
                const auto rgb = parseRgbArray(*rgbJson, "decal 'solidRgb'");
                const std::int32_t w = d.find("width") ? int32Field(d, "width", 0) : 16;
                const std::int32_t h = d.find("height") ? int32Field(d, "height", 0) : 16;
                if ( w <= 0 || h <= 0 || w > 1024 || h > 1024 )
                    fail(kExitUsage, "decal solid width/height must be in 1..1024");
                decal.image = makeSolidRgbaImage(w, h, { rgb[0], rgb[1], rgb[2], 255 });
            }
            else
            {
                fail(kExitUsage, "decal entry requires 'imagePath' or 'solidRgb'");
            }
            decal.worldCenter = pointField(d, "worldCenter");
            if ( d.find("widthJku") ) decal.widthJku = numberField(d, "widthJku", 0);
            if ( d.find("heightJku") ) decal.heightJku = numberField(d, "heightJku", 0);
            if ( d.find("rotationDeg") ) decal.rotationDeg = numberField(d, "rotationDeg", 0);
            if ( d.find("opacity") ) decal.opacity = numberField(d, "opacity", 0);
            if ( const Json* ck = d.find("colorKeyBlack") )
            {
                if ( ck->type != Json::Type::Bool ) fail(kExitUsage, "decal 'colorKeyBlack' must be boolean");
                decal.colorKeyBlack = ck->boolean;
            }
            opts.decals.push_back(std::move(decal));
        }
    }

    if ( const Json* strokesJson = request.find("strokes") )
    {
        if ( strokesJson->type != Json::Type::Array ) fail(kExitUsage, "'strokes' must be an array");
        for ( const Json& s : strokesJson->array )
        {
            if ( !s.isObject() ) fail(kExitUsage, "stroke entries must be objects");
            sed::level::RadialBrushStroke stroke{};
            stroke.worldCenter = pointField(s, "worldCenter");
            if ( s.find("radiusJku") ) stroke.radiusJku = numberField(s, "radiusJku", 0);
            if ( const Json* rgb = s.find("rgb") ) stroke.rgb = parseRgbArray(*rgb, "stroke 'rgb'");
            if ( const Json* bm = s.find("brushMaterial") )
            {
                if ( bm->type != Json::Type::String ) fail(kExitUsage, "stroke 'brushMaterial' must be a string");
                stroke.brushMaterial = bm->str;
            }
            if ( s.find("brushPixelsPerJku") ) stroke.brushPixelsPerJku = numberField(s, "brushPixelsPerJku", 0);
            if ( s.find("strength") ) stroke.strength = numberField(s, "strength", 0);
            opts.strokes.push_back(std::move(stroke));
        }
    }

    bool hasLocator = false;
    sed::assets::ResourceLocator locator = buildOptionalResourceLocator(request, hasLocator, doc.level.kind);
    std::optional<sed::assets::CmpPalette> palette;
    if ( const Json* cp = request.find("cmpPath") )
    {
        if ( cp->type != Json::Type::String || cp->str.empty() )
            fail(kExitUsage, "'cmpPath' must be a non-empty string");
        const std::string cbytes = readFileBytes(fs::path(cp->str), 1u << 20);
        palette = sed::assets::parseCmpPalette(std::as_bytes(std::span(cbytes.data(), cbytes.size())));
    }

    const sed::level::MaterialImageResolver resolver = [&](std::string_view matName) -> std::optional<sed::assets::RgbaImage>
    {
        if ( hasLocator )
        {
            if ( const auto bytes = locator.tryReadBinary(matName, 16u << 20) )
            {
                try
                {
                    const auto mat = sed::assets::MatFile::parse(*bytes, palette ? &*palette : nullptr);
                    const auto decoded = mat.decodeCelRgba8(0);
                    if ( !decoded.empty() )
                        return sed::assets::RgbaImage{ decoded.width, decoded.height, decoded.rgba };
                }
                catch ( ... )
                {
                }
            }
        }
        return makeSolidRgbaImage(64, 64, { 128, 128, 128, 255 });
    };

    const auto baked = sed::level::levelStampSurfaceDecal(edited, target, opts, resolver);
    if ( !baked.ok )
        failCoded(kExitRefusal, "surfaceStampDecalFailed", baked.error.empty() ? "Surface decal bake refused" : baked.error);

    const std::string_view matView(reinterpret_cast<const char*>(baked.matBytes.data()), baked.matBytes.size());
    std::string writtenMatPath;
    if ( const Json* mp = request.find("matOutputPath") )
    {
        if ( mp->type != Json::Type::String || mp->str.empty() )
            fail(kExitUsage, "'matOutputPath' must be a non-empty path string");
        const fs::path dst(mp->str);
        checkNewOutputTarget(dst, dst, false);
        writeNewFileAtomic(dst, matView);
        writtenMatPath = pathForDiagnostic(dst);
    }
    else if ( const Json* pd = request.find("projectDir") )
    {
        if ( pd->type != Json::Type::String || pd->str.empty() )
            fail(kExitUsage, "'projectDir' must be a non-empty path string");
        const fs::path matDir = fs::path(pd->str) / "mat";
        std::error_code ec;
        fs::create_directories(matDir, ec);
        const fs::path dst = matDir / baked.bakedMaterialName;
        checkNewOutputTarget(dst, dst, false);
        writeNewFileAtomic(dst, matView);
        writtenMatPath = pathForDiagnostic(dst);
    }

    const std::string outSha = writeEditedLevelAndHash(doc, edited, inputPath, outputPath);
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("surface-stamp-decal"));
    out.set("inputSha256", Json::makeString(doc.inputSha256));
    out.set("target", surfaceRefToJson(target));
    out.set("bakedMaterialName", Json::makeString(baked.bakedMaterialName));
    out.set("width", Json::makeNumber(static_cast<double>(baked.width)));
    out.set("height", Json::makeNumber(static_cast<double>(baked.height)));
    out.set("mipmaps", Json::makeNumber(static_cast<double>(baked.mipmaps)));
    out.set("matBytes", Json::makeNumber(static_cast<double>(baked.matBytes.size())));
    out.set("matSha256", Json::makeString(sha256Hex(matView)));
    if ( !writtenMatPath.empty() ) out.set("matOutput", Json::makeString(writtenMatPath));
    out.set("originalMaterial", Json::makeString(baked.uvBackup.originalMaterial));
    out.set("output", Json::makeString(pathForDiagnostic(outputPath)));
    out.set("outputSha256", Json::makeString(outSha));
    return out;
}

Json cmdTerrainBakeAtlas(const std::vector<std::string>& args)
{
    if ( args.size() != 2 )
        fail(kExitUsage, "terrain-bake-atlas requires <request.json|-> <new-output.mat>");
    const Json request = readRequest(args[0]);
    if ( !request.isObject() ) fail(kExitUsage, "terrain-bake-atlas request must be a JSON object");
    checkSchemaVersion(request);
    const fs::path outputPath = args[1];

    sed::level::TerrainParameters params{};
    params.origin = pointField(request, "origin");
    params.cellSize = numberField(request, "cellSize", 0);
    params.headroom = numberField(request, "headroom", 0);
    params.columns = int32Field(request, "columns", 0);
    params.rows = int32Field(request, "rows", 0);
    const Json* heights = request.find("heights");
    if ( !heights || heights->type != Json::Type::Array )
        fail(kExitUsage, "terrain-bake-atlas requires 'heights' array");
    for ( const Json& h : heights->array )
    {
        if ( h.type != Json::Type::Number || !std::isfinite(h.number) )
            fail(kExitUsage, "terrain-bake-atlas 'heights' entries must be finite numbers");
        params.heights.push_back(h.number);
    }

    std::int32_t resolution = 1024;
    if ( request.find("resolution") ) resolution = int32Field(request, "resolution", 0);

    const Json* layersJson = request.find("layers");
    if ( !layersJson || layersJson->type != Json::Type::Array || layersJson->array.empty() )
        fail(kExitUsage, "terrain-bake-atlas requires non-empty 'layers' array");

    std::vector<sed::level::TerrainPaintLayer> layers;
    layers.reserve(layersJson->array.size());
    for ( const Json& l : layersJson->array )
    {
        if ( !l.isObject() ) fail(kExitUsage, "terrain-bake-atlas layer entries must be objects");
        sed::level::TerrainPaintLayer layer{};
        if ( const Json* n = l.find("name") )
        {
            if ( n->type != Json::Type::String ) fail(kExitUsage, "layer 'name' must be a string");
            layer.name = n->str;
        }
        if ( l.find("tilesPerCell") ) layer.tilesPerCell = numberField(l, "tilesPerCell", 0);
        if ( const Json* p = l.find("pngPath") )
        {
            if ( p->type != Json::Type::String || p->str.empty() )
                fail(kExitUsage, "layer 'pngPath' must be a non-empty string");
            const std::string bytes = readFileBytes(fs::path(p->str), 32u << 20);
            const auto span = std::as_bytes(std::span(bytes.data(), bytes.size()));
            const bool isJpeg = bytes.size() >= 2
                && static_cast<unsigned char>(bytes[0]) == 0xFFu
                && static_cast<unsigned char>(bytes[1]) == 0xD8u;
            layer.texture = isJpeg ? sed::assets::decodeJpeg(span) : sed::assets::decodePng(span);
        }
        else if ( const Json* rgb = l.find("solidRgb") )
        {
            const auto c = parseRgbArray(*rgb, "layer 'solidRgb'");
            const std::int32_t sz = l.find("textureSize") ? int32Field(l, "textureSize", 0) : 16;
            if ( sz <= 0 || sz > 1024 ) fail(kExitUsage, "layer 'textureSize' must be in 1..1024");
            layer.texture = makeSolidRgbaImage(sz, sz, { c[0], c[1], c[2], 255 });
        }
        else
        {
            fail(kExitUsage, "layer requires 'pngPath' or 'solidRgb'");
        }
        const Json* wJson = l.find("vertexWeights");
        if ( !wJson || wJson->type != Json::Type::Array )
            fail(kExitUsage, "layer requires 'vertexWeights' array");
        layer.vertexWeights.reserve(wJson->array.size());
        for ( const Json& w : wJson->array )
        {
            if ( w.type != Json::Type::Number || !std::isfinite(w.number) )
                fail(kExitUsage, "layer 'vertexWeights' entries must be finite numbers");
            layer.vertexWeights.push_back(w.number);
        }
        layers.push_back(std::move(layer));
    }

    const auto baked = sed::level::bakeMultiLayerTerrainAtlas(params, layers, resolution);
    if ( !baked.ok )
        failCoded(kExitRefusal, "terrainBakeAtlasFailed", baked.error.empty() ? "Terrain atlas bake refused" : baked.error);

    checkNewOutputTarget(outputPath, outputPath, false);
    const std::string_view matView(reinterpret_cast<const char*>(baked.matBytes.data()), baked.matBytes.size());
    writeNewFileAtomic(outputPath, matView);

    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("terrain-bake-atlas"));
    out.set("width", Json::makeNumber(static_cast<double>(baked.width)));
    out.set("height", Json::makeNumber(static_cast<double>(baked.height)));
    out.set("mipmaps", Json::makeNumber(static_cast<double>(baked.mipmaps)));
    out.set("layerCount", Json::makeNumber(static_cast<double>(layers.size())));
    out.set("output", Json::makeString(pathForDiagnostic(outputPath)));
    out.set("outputBytes", Json::makeNumber(static_cast<double>(baked.matBytes.size())));
    out.set("outputSha256", Json::makeString(sha256Hex(matView)));
    return out;
}

Json cmdDestructibleWall(const std::vector<std::string>& args)
{
    if ( args.size() != 3 )
        fail(kExitUsage, "destructible-wall requires <level> <request.json|-> <new-output>");
    const fs::path inputPath = levelPath(args[0]);
    const Json request = readRequest(args[1]);
    if ( !request.isObject() ) fail(kExitUsage, "destructible-wall request must be a JSON object");
    checkSchemaVersion(request);
    const fs::path outputPath = levelPath(args[2]);

    const Json* secJson = request.find("sectors");
    if ( !secJson ) fail(kExitUsage, "destructible-wall requires 'sectors' array");
    const std::vector<std::int32_t> sectors = parseInt32Array(*secJson, "destructible-wall 'sectors'");

    sed::level::DestructibleWallOptions opts{};
    if ( request.find("shardCount") ) opts.shardCount = int32Field(request, "shardCount", 0);
    if ( const Json* seed = request.find("randomSeed") )
    {
        if ( seed->type != Json::Type::Number || !std::isfinite(seed->number) || seed->number < 0.0 )
            fail(kExitUsage, "'randomSeed' must be a non-negative integer");
        opts.randomSeed = static_cast<std::uint32_t>(seed->number);
    }
    if ( request.find("hitPoints") ) opts.hitPoints = numberField(request, "hitPoints", 0);
    if ( request.find("shardLifetimeSec") ) opts.shardLifetimeSec = numberField(request, "shardLifetimeSec", 0);
    if ( request.find("shardOutwardSpeed") ) opts.shardOutwardSpeed = numberField(request, "shardOutwardSpeed", 0);
    if ( request.find("damageClassMask") ) opts.damageClassMask = int32Field(request, "damageClassMask", 0);
    if ( const Json* s = request.find("namePrefix"); s && s->type == Json::Type::String && !s->str.empty() ) opts.namePrefix = s->str;
    if ( const Json* s = request.find("interiorShardMaterial"); s && s->type == Json::Type::String && !s->str.empty() ) opts.interiorShardMaterial = s->str;
    if ( const Json* s = request.find("breakSound"); s && s->type == Json::Type::String && !s->str.empty() ) opts.breakSound = s->str;

    const auto doc = openDocument(inputPath);
    sed::Level edited = doc.level;
    const auto res = sed::level::levelMakeDestructibleWall(edited, sectors, opts);
    if ( !res.ok )
        failCoded(kExitRefusal, "destructibleWallFailed", res.error.empty() ? "Destructible wall refused" : res.error);

    Json writtenAssets = Json::makeArray();
    if ( const Json* dir = request.find("assetOutputDir") )
    {
        if ( dir->type != Json::Type::String || dir->str.empty() )
            fail(kExitUsage, "'assetOutputDir' must be a non-empty directory path");
        const fs::path base(dir->str);
        const fs::path modelDir = base / "3do";
        std::error_code ec;
        fs::create_directories(modelDir, ec);
        if ( !res.intactModelFileName.empty() && !res.intactModel3doText.empty() )
        {
            const fs::path dst = modelDir / res.intactModelFileName;
            checkNewOutputTarget(dst, dst, false);
            writeNewFileAtomic(dst, res.intactModel3doText);
            writtenAssets.array.push_back(Json::makeString(pathForDiagnostic(dst)));
        }
        for ( const auto& shard : res.shards )
        {
            const fs::path dst = modelDir / shard.modelFileName;
            checkNewOutputTarget(dst, dst, false);
            writeNewFileAtomic(dst, shard.model3doText);
            writtenAssets.array.push_back(Json::makeString(pathForDiagnostic(dst)));
        }
        maybeWriteAssistantCog(request, res.generatedScriptName, res.generatedScriptText, writtenAssets);
    }

    const std::string outSha = writeEditedLevelAndHash(doc, edited, inputPath, outputPath);
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("destructible-wall"));
    out.set("inputSha256", Json::makeString(doc.inputSha256));
    out.set("wallThingIndex", Json::makeNumber(static_cast<double>(res.wallThingIndex)));
    out.set("placedCogIndex", Json::makeNumber(static_cast<double>(res.placedCogIndex)));
    out.set("intactModelFileName", Json::makeString(res.intactModelFileName));
    out.set("intactTemplateName", Json::makeString(res.intactTemplateName));
    out.set("shardCount", Json::makeNumber(static_cast<double>(res.shards.size())));
    out.set("openedPortalCount", Json::makeNumber(static_cast<double>(res.openedPortals.size())));
    out.set("generatedScriptName", Json::makeString(res.generatedScriptName));
    out.set("generatedScriptText", Json::makeString(res.generatedScriptText));
    out.set("writtenAssets", std::move(writtenAssets));
    out.set("output", Json::makeString(pathForDiagnostic(outputPath)));
    out.set("outputSha256", Json::makeString(outSha));
    return out;
}

Json cmdSlashGrate(const std::vector<std::string>& args)
{
    if ( args.size() != 3 )
        fail(kExitUsage, "slash-grate requires <level> <request.json|-> <new-output>");
    const fs::path inputPath = levelPath(args[0]);
    const Json request = readRequest(args[1]);
    if ( !request.isObject() ) fail(kExitUsage, "slash-grate request must be a JSON object");
    checkSchemaVersion(request);
    const fs::path outputPath = levelPath(args[2]);

    const sed::SurfaceRef target{ int32Field(request, "sector", 0), int32Field(request, "surface", 0) };
    sed::level::SlashGrateOptions opts{};
    if ( const Json* m = request.find("grateMaterial"); m && m->type == Json::Type::String && !m->str.empty() )
        opts.grateMaterial = m->str;
    if ( const Json* s = request.find("slashSound"); s && s->type == Json::Type::String && !s->str.empty() )
        opts.slashSound = s->str;
    if ( const Json* e = request.find("allowExplosion") )
    {
        if ( e->type != Json::Type::Bool ) fail(kExitUsage, "'allowExplosion' must be boolean");
        opts.allowExplosion = e->boolean;
    }

    const auto doc = openDocument(inputPath);
    sed::Level edited = doc.level;
    const auto res = sed::level::levelSlashGrateAssistant(edited, target, opts);
    return finishGeosithAssistant("slash-grate", doc, edited, inputPath, outputPath, request, res);
}

Json cmdConveyor(const std::vector<std::string>& args)
{
    if ( args.size() != 3 )
        fail(kExitUsage, "conveyor requires <level> <request.json|-> <new-output>");
    const fs::path inputPath = levelPath(args[0]);
    const Json request = readRequest(args[1]);
    if ( !request.isObject() ) fail(kExitUsage, "conveyor request must be a JSON object");
    checkSchemaVersion(request);
    const fs::path outputPath = levelPath(args[2]);

    const Json* surfsJson = request.find("surfaces");
    if ( !surfsJson ) fail(kExitUsage, "conveyor requires 'surfaces' array");
    const std::vector<sed::SurfaceRef> surfaces = parseSurfaceRefArray(*surfsJson, "conveyor 'surfaces'");

    sed::level::ConveyorAssistantOptions opts{};
    if ( request.find("worldDirection") ) opts.worldDirection = pointField(request, "worldDirection");
    if ( request.find("speed") ) opts.speed = numberField(request, "speed", 0);

    const auto doc = openDocument(inputPath);
    sed::Level edited = doc.level;
    const auto res = sed::level::levelConveyorAssistant(edited, surfaces, opts);
    return finishGeosithAssistant("conveyor", doc, edited, inputPath, outputPath, request, res);
}

Json cmdWindTunnel(const std::vector<std::string>& args)
{
    if ( args.size() != 3 )
        fail(kExitUsage, "wind-tunnel requires <level> <request.json|-> <new-output>");
    const fs::path inputPath = levelPath(args[0]);
    const Json request = readRequest(args[1]);
    if ( !request.isObject() ) fail(kExitUsage, "wind-tunnel request must be a JSON object");
    checkSchemaVersion(request);
    const fs::path outputPath = levelPath(args[2]);

    const Json* secJson = request.find("sectors");
    if ( !secJson ) fail(kExitUsage, "wind-tunnel requires 'sectors' array");
    const std::vector<std::int32_t> sectors = parseInt32Array(*secJson, "wind-tunnel 'sectors'");

    sed::level::WindTunnelOptions opts{};
    if ( request.find("direction") ) opts.direction = pointField(request, "direction");
    if ( request.find("speed") ) opts.speed = numberField(request, "speed", 0);
    if ( const Json* s = request.find("ambientSound"); s && s->type == Json::Type::String )
        opts.ambientSound = s->str;

    const auto doc = openDocument(inputPath);
    sed::Level edited = doc.level;
    const auto res = sed::level::levelWindTunnelAssistant(edited, sectors, opts);
    return finishGeosithAssistant("wind-tunnel", doc, edited, inputPath, outputPath, request, res);
}

Json cmdHazardSector(const std::vector<std::string>& args)
{
    if ( args.size() != 3 )
        fail(kExitUsage, "hazard-sector requires <level> <request.json|-> <new-output>");
    const fs::path inputPath = levelPath(args[0]);
    const Json request = readRequest(args[1]);
    if ( !request.isObject() ) fail(kExitUsage, "hazard-sector request must be a JSON object");
    checkSchemaVersion(request);
    const fs::path outputPath = levelPath(args[2]);

    const Json* secJson = request.find("sectors");
    if ( !secJson ) fail(kExitUsage, "hazard-sector requires 'sectors' array");
    const std::vector<std::int32_t> sectors = parseInt32Array(*secJson, "hazard-sector 'sectors'");

    sed::level::HazardSectorOptions opts{};
    if ( const Json* k = request.find("kind") )
    {
        if ( k->type != Json::Type::String ) fail(kExitUsage, "hazard-sector 'kind' must be a string");
        const std::string ks = lower(k->str);
        if ( ks == "lava" ) opts.kind = sed::level::HazardKind::Lava;
        else if ( ks == "acid" ) opts.kind = sed::level::HazardKind::Acid;
        else if ( ks == "electricity" ) opts.kind = sed::level::HazardKind::Electricity;
        else fail(kExitUsage, "hazard-sector 'kind' must be 'lava', 'acid', or 'electricity'");
    }
    if ( request.find("damagePerTick") ) opts.damagePerTick = numberField(request, "damagePerTick", 0);
    if ( request.find("tickIntervalSec") ) opts.tickIntervalSec = numberField(request, "tickIntervalSec", 0);
    if ( const Json* m = request.find("overrideFloorMaterial"); m && m->type == Json::Type::String )
        opts.overrideFloorMaterial = m->str;
    if ( const Json* sp = request.find("sparkTemplate"); sp && sp->type == Json::Type::String && !sp->str.empty() )
        opts.sparkTemplate = sp->str;
    if ( const Json* z = request.find("zapSound"); z && z->type == Json::Type::String && !z->str.empty() )
        opts.zapSound = z->str;

    const auto doc = openDocument(inputPath);
    sed::Level edited = doc.level;
    const auto res = sed::level::levelHazardSectorAssistant(edited, sectors, opts);
    return finishGeosithAssistant("hazard-sector", doc, edited, inputPath, outputPath, request, res);
}

Json cmdTeleporter(const std::vector<std::string>& args)
{
    if ( args.size() != 3 )
        fail(kExitUsage, "teleporter requires <level> <request.json|-> <new-output>");
    const fs::path inputPath = levelPath(args[0]);
    const Json request = readRequest(args[1]);
    if ( !request.isObject() ) fail(kExitUsage, "teleporter request must be a JSON object");
    checkSchemaVersion(request);
    const fs::path outputPath = levelPath(args[2]);

    sed::level::TeleporterAssistantOptions opts{};
    if ( request.find("padAThing") ) opts.padAThing = int32Field(request, "padAThing", 0);
    if ( request.find("padBThing") ) opts.padBThing = int32Field(request, "padBThing", 0);
    if ( request.find("sectorA") ) opts.sectorA = int32Field(request, "sectorA", 0);
    if ( request.find("sectorB") ) opts.sectorB = int32Field(request, "sectorB", 0);
    if ( request.find("positionA") ) opts.positionA = pointField(request, "positionA");
    if ( request.find("positionB") ) opts.positionB = pointField(request, "positionB");
    if ( request.find("yawA") ) opts.yawA = numberField(request, "yawA", 0);
    if ( request.find("yawB") ) opts.yawB = numberField(request, "yawB", 0);
    if ( const Json* tw = request.find("twoWay") )
    {
        if ( tw->type != Json::Type::Bool ) fail(kExitUsage, "teleporter 'twoWay' must be boolean");
        opts.twoWay = tw->boolean;
    }
    if ( request.find("triggerRadius") ) opts.triggerRadius = numberField(request, "triggerRadius", 0);
    if ( request.find("exitHysteresisRadius") ) opts.exitHysteresisRadius = numberField(request, "exitHysteresisRadius", 0);
    if ( const Json* sp = request.find("sparkTemplate"); sp && sp->type == Json::Type::String && !sp->str.empty() )
        opts.sparkTemplate = sp->str;
    if ( const Json* snd = request.find("teleportSound"); snd && snd->type == Json::Type::String && !snd->str.empty() )
        opts.teleportSound = snd->str;

    const auto doc = openDocument(inputPath);
    sed::Level edited = doc.level;
    const auto res = sed::level::levelTeleporterAssistant(edited, opts);
    return finishGeosithAssistant("teleporter", doc, edited, inputPath, outputPath, request, res);
}

Json cmdPresetCapture(const std::vector<std::string>& args)
{
    if ( args.size() != 3 )
        fail(kExitUsage, "preset-capture requires <level> <request.json|-> <new-output.redpreset>");
    const fs::path inputPath = levelPath(args[0]);
    const Json request = readRequest(args[1]);
    if ( !request.isObject() ) fail(kExitUsage, "preset-capture request must be a JSON object");
    checkSchemaVersion(request);
    const fs::path outputPath = args[2];

    const Json* secJson = request.find("sectors");
    if ( !secJson ) fail(kExitUsage, "preset-capture requires 'sectors' array");
    const std::vector<std::int32_t> sectors = parseInt32Array(*secJson, "preset-capture 'sectors'");
    const Json* mfJson = request.find("mountingFace");
    if ( !mfJson ) fail(kExitUsage, "preset-capture requires 'mountingFace' {sector, surface}");
    const sed::SurfaceRef mountingFace = parseSurfaceRefObject(*mfJson, "preset-capture 'mountingFace'");

    std::vector<std::int32_t> things;
    if ( const Json* th = request.find("things") )
        things = parseInt32Array(*th, "preset-capture 'things'");

    sed::level::AssemblyCaptureOptions opts{};
    if ( const Json* n = request.find("name"); n && n->type == Json::Type::String && !n->str.empty() )
        opts.name = n->str;
    if ( const Json* b = request.find("autoIncludeSectorThings") )
    {
        if ( b->type != Json::Type::Bool ) fail(kExitUsage, "'autoIncludeSectorThings' must be boolean");
        opts.autoIncludeSectorThings = b->boolean;
    }
    if ( const Json* b = request.find("refuseExternalCogLinks") )
    {
        if ( b->type != Json::Type::Bool ) fail(kExitUsage, "'refuseExternalCogLinks' must be boolean");
        opts.refuseExternalCogLinks = b->boolean;
    }
    if ( const Json* b = request.find("bundleLooseLocatorAssets") )
    {
        if ( b->type != Json::Type::Bool ) fail(kExitUsage, "'bundleLooseLocatorAssets' must be boolean");
        opts.bundleLooseLocatorAssets = b->boolean;
    }

    std::string format = "json";
    if ( const Json* f = request.find("format") )
    {
        if ( f->type != Json::Type::String ) fail(kExitUsage, "preset-capture 'format' must be a string");
        format = lower(f->str);
        if ( format != "json" && format != "binary" )
            fail(kExitUsage, "preset-capture 'format' must be 'json' or 'binary'");
    }

    const auto doc = openDocument(inputPath);
    bool hasLocator = false;
    sed::assets::ResourceLocator locator = buildOptionalResourceLocator(request, hasLocator, doc.level.kind);

    const auto cap = sed::level::captureAssemblyPreset(
        doc.level, hasLocator ? &locator : nullptr, sectors, mountingFace, things, opts);
    if ( !cap.ok )
        failCoded(kExitRefusal, cap.errorCode.empty() ? "presetCaptureFailed" : cap.errorCode,
            cap.error.empty() ? "Assembly preset capture refused" : cap.error);

    std::string payload;
    if ( format == "binary" )
    {
        const auto bin = sed::level::serializeAssemblyPresetBinary(cap.preset);
        payload.assign(reinterpret_cast<const char*>(bin.data()), bin.size());
    }
    else
    {
        payload = sed::level::serializeAssemblyPresetJson(cap.preset);
    }

    checkNewOutputTarget(inputPath, outputPath, false);
    writeNewFileAtomic(outputPath, payload);

    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("preset-capture"));
    out.set("inputSha256", Json::makeString(doc.inputSha256));
    out.set("format", Json::makeString(format));
    out.set("name", Json::makeString(cap.preset.name));
    out.set("manifestSha256Hex", Json::makeString(cap.preset.manifestSha256Hex));
    out.set("sectorCount", Json::makeNumber(static_cast<double>(cap.preset.sectors.size())));
    out.set("thingCount", Json::makeNumber(static_cast<double>(cap.preset.things.size())));
    out.set("cogCount", Json::makeNumber(static_cast<double>(cap.preset.cogs.size())));
    out.set("templateCount", Json::makeNumber(static_cast<double>(cap.preset.templates.size())));
    out.set("bundledAssetCount", Json::makeNumber(static_cast<double>(cap.preset.bundledAssets.size())));
    Json warningsJson = Json::makeArray();
    for ( const auto& w : cap.warnings ) warningsJson.array.push_back(Json::makeString(w));
    out.set("warnings", std::move(warningsJson));
    out.set("output", Json::makeString(pathForDiagnostic(outputPath)));
    out.set("outputBytes", Json::makeNumber(static_cast<double>(payload.size())));
    out.set("outputSha256", Json::makeString(sha256Hex(payload)));
    return out;
}

Json cmdPresetMount(const std::vector<std::string>& args)
{
    if ( args.size() != 3 )
        fail(kExitUsage, "preset-mount requires <level> <request.json|-> <new-output>");
    const fs::path inputPath = levelPath(args[0]);
    const Json request = readRequest(args[1]);
    if ( !request.isObject() ) fail(kExitUsage, "preset-mount request must be a JSON object");
    checkSchemaVersion(request);
    const fs::path outputPath = levelPath(args[2]);

    const std::string presetPathStr = requiredString(request, "presetPath", "preset-mount");
    const Json* wallJson = request.find("targetWall");
    if ( !wallJson ) fail(kExitUsage, "preset-mount requires 'targetWall' {sector, surface}");
    const sed::SurfaceRef targetWall = parseSurfaceRefObject(*wallJson, "preset-mount 'targetWall'");

    sed::TVector2 tangentOffset{};
    if ( const Json* off = request.find("tangentOffset") )
    {
        if ( off->type != Json::Type::Array || off->array.size() != 2
            || off->array[0].type != Json::Type::Number || off->array[1].type != Json::Type::Number
            || !std::isfinite(off->array[0].number) || !std::isfinite(off->array[1].number) )
            fail(kExitUsage, "preset-mount 'tangentOffset' must be a [u, v] pair of finite numbers");
        tangentOffset.x = off->array[0].number;
        tangentOffset.y = off->array[1].number;
    }

    const std::string presetBytes = readFileBytes(fs::path(presetPathStr), 64u << 20);
    std::size_t firstNonWs = 0;
    while ( firstNonWs < presetBytes.size() && std::isspace(static_cast<unsigned char>(presetBytes[firstNonWs])) )
        ++firstNonWs;
    const bool looksJson = (firstNonWs < presetBytes.size() && presetBytes[firstNonWs] == '{');
    const auto parsed = looksJson
        ? sed::level::deserializeAssemblyPresetJson(presetBytes)
        : sed::level::deserializeAssemblyPresetBinary(std::as_bytes(std::span(presetBytes.data(), presetBytes.size())));
    if ( !parsed.ok )
        fail(kExitInput, parsed.error.empty() ? "Invalid .redpreset archive" : parsed.error);

    sed::level::AssemblyMountOptions opts{};
    if ( const Json* pd = request.find("projectDir") )
    {
        if ( pd->type != Json::Type::String || pd->str.empty() )
            fail(kExitUsage, "preset-mount 'projectDir' must be a non-empty directory path");
        opts.projectDir = fs::path(pd->str);
    }

    const auto doc = openDocument(inputPath);
    sed::Level edited = doc.level;
    sed::assets::Templates templates = loadOptionalTemplatesFromRequest(request);

    const auto receipt = sed::level::mountAssemblyPresetOnSurface(
        edited, templates, parsed.preset, targetWall, tangentOffset, opts);
    if ( !receipt.ok )
        failCoded(kExitRefusal, receipt.errorCode.empty() ? "presetMountFailed" : receipt.errorCode,
            receipt.error.empty() ? "Assembly preset mount refused" : receipt.error);

    const std::string outSha = writeEditedLevelAndHash(doc, edited, inputPath, outputPath);
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("preset-mount"));
    out.set("inputSha256", Json::makeString(doc.inputSha256));
    out.set("presetName", Json::makeString(parsed.preset.name));
    out.set("manifestSha256Hex", Json::makeString(parsed.preset.manifestSha256Hex));
    out.set("targetPortal", surfaceRefToJson(receipt.targetPortal));
    out.set("mountedPortal", surfaceRefToJson(receipt.mountedPortal));
    auto intVec = [](const std::vector<std::int32_t>& vec) {
        Json a = Json::makeArray();
        for ( std::int32_t v : vec ) a.array.push_back(Json::makeNumber(static_cast<double>(v)));
        return a;
    };
    out.set("mountedSectors", intVec(receipt.mountedSectors));
    out.set("mountedThings", intVec(receipt.mountedThings));
    out.set("mountedCogs", intVec(receipt.mountedCogs));
    Json prov = Json::makeArray();
    for ( const auto& p : receipt.provisionedFiles ) prov.array.push_back(Json::makeString(pathForDiagnostic(p)));
    out.set("provisionedFiles", std::move(prov));
    Json warningsJson = Json::makeArray();
    for ( const auto& w : receipt.warnings ) warningsJson.array.push_back(Json::makeString(w));
    out.set("warnings", std::move(warningsJson));
    out.set("output", Json::makeString(pathForDiagnostic(outputPath)));
    out.set("outputSha256", Json::makeString(outSha));
    return out;
}

namespace
{

sed::level::SplineCurve3D parseSplineCurve(const Json& request)
{
    const Json* knotsJson = request.find("knots");
    if ( !knotsJson || knotsJson->type != Json::Type::Array || knotsJson->array.size() < 2 )
        fail(kExitUsage, "spline-corridor requires 'knots' array with >= 2 control points");
    sed::level::SplineCurve3D curve{};
    if ( const Json* cl = request.find("closedLoop") )
    {
        if ( cl->type != Json::Type::Bool ) fail(kExitUsage, "'closedLoop' must be boolean");
        curve.closedLoop = cl->boolean;
    }
    curve.knots.reserve(knotsJson->array.size());
    for ( const Json& k : knotsJson->array )
    {
        if ( !k.isObject() ) fail(kExitUsage, "spline knot entries must be objects");
        sed::level::SplineKnot3D knot{};
        knot.position = pointField(k, "position");
        if ( k.find("handleIn") ) knot.handleIn = pointField(k, "handleIn");
        if ( k.find("handleOut") ) knot.handleOut = pointField(k, "handleOut");
        if ( k.find("bankDegrees") ) knot.bankDegrees = numberField(k, "bankDegrees", 0);
        curve.knots.push_back(knot);
    }
    return curve;
}

std::vector<sed::level::EdgeRef> parseEdgeRefArray(const Json& arr, const char* context)
{
    if ( arr.type != Json::Type::Array )
        fail(kExitUsage, std::string(context) + " must be an array of {sector, surface, edge} objects");
    std::vector<sed::level::EdgeRef> refs;
    refs.reserve(arr.array.size());
    for ( const Json& item : arr.array )
    {
        if ( !item.isObject() )
            fail(kExitUsage, std::string(context) + " entries must be {sector, surface, edge} objects");
        refs.push_back(sed::level::EdgeRef{
            int32Field(item, "sector", 0),
            int32Field(item, "surface", 0),
            int32Field(item, "edge", 0)
        });
    }
    return refs;
}

} // namespace

Json cmdSplineCorridor(const std::vector<std::string>& args)
{
    if ( args.size() != 3 )
        fail(kExitUsage, "spline-corridor requires <level> <request.json|-> <new-output>");
    const fs::path inputPath = levelPath(args[0]);
    const Json request = readRequest(args[1]);
    if ( !request.isObject() ) fail(kExitUsage, "spline-corridor request must be a JSON object");
    checkSchemaVersion(request);
    const fs::path outputPath = levelPath(args[2]);

    std::string mode = "sector";
    if ( const Json* m = request.find("mode") )
    {
        if ( m->type != Json::Type::String ) fail(kExitUsage, "spline-corridor 'mode' must be a string");
        mode = lower(m->str);
    }

    sed::level::SplineCorridorOptions opts{};
    opts.curve = parseSplineCurve(request);
    if ( request.find("segments") ) opts.segments = int32Field(request, "segments", 0);
    if ( request.find("crossSectionSides") ) opts.crossSectionSides = int32Field(request, "crossSectionSides", 0);
    if ( request.find("width") ) opts.width = numberField(request, "width", 0);
    if ( request.find("height") ) opts.height = numberField(request, "height", 0);
    if ( request.find("crossSectionPhaseDegrees") ) opts.crossSectionPhaseDegrees = numberField(request, "crossSectionPhaseDegrees", 0);
    if ( const Json* s = request.find("wallMaterial"); s && s->type == Json::Type::String && !s->str.empty() )
        opts.wallMaterial = s->str;
    if ( const Json* s = request.find("floorMaterial"); s && s->type == Json::Type::String )
        opts.floorMaterial = s->str;
    if ( request.find("windThrustSpeed") ) opts.windThrustSpeed = numberField(request, "windThrustSpeed", 0);
    if ( request.find("walkstructWallThickness") ) opts.walkstructWallThickness = numberField(request, "walkstructWallThickness", 0);
    if ( const Json* s = request.find("walkstructNamePrefix"); s && s->type == Json::Type::String && !s->str.empty() )
        opts.walkstructNamePrefix = s->str;
    if ( const Json* cs = request.find("clipSectors") )
        opts.clipSectors = parseInt32Array(*cs, "spline-corridor 'clipSectors'");
    if ( const Json* b = request.find("placeWalkstructThings") )
    {
        if ( b->type != Json::Type::Bool ) fail(kExitUsage, "'placeWalkstructThings' must be boolean");
        opts.placeWalkstructThings = b->boolean;
    }

    const auto doc = openDocument(inputPath);
    sed::Level edited = doc.level;
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("spline-corridor"));
    out.set("mode", Json::makeString(mode));
    out.set("inputSha256", Json::makeString(doc.inputSha256));

    if ( mode == "walkstruct" )
    {
        const auto clipRes = sed::level::levelBuildSplineWalkstructTube(edited, opts);
        if ( !clipRes.ok )
            failCoded(kExitRefusal, "splineWalkstructFailed", clipRes.error.empty() ? "Spline walkstruct refused" : clipRes.error);
        Json writtenAssets = Json::makeArray();
        if ( const Json* dir = request.find("assetOutputDir") )
        {
            if ( dir->type != Json::Type::String || dir->str.empty() )
                fail(kExitUsage, "'assetOutputDir' must be a non-empty directory path");
            const fs::path modelDir = fs::path(dir->str) / "3do";
            std::error_code ec;
            fs::create_directories(modelDir, ec);
            for ( const auto& part : clipRes.parts )
            {
                const fs::path dst = modelDir / part.modelFileName;
                checkNewOutputTarget(dst, dst, false);
                writeNewFileAtomic(dst, part.model3doText);
                writtenAssets.array.push_back(Json::makeString(pathForDiagnostic(dst)));
            }
        }
        const std::string outSha = writeEditedLevelAndHash(doc, edited, inputPath, outputPath);
        out.set("partCount", Json::makeNumber(static_cast<double>(clipRes.parts.size())));
        out.set("totalFaces", Json::makeNumber(static_cast<double>(clipRes.totalFaces)));
        out.set("totalMeshes", Json::makeNumber(static_cast<double>(clipRes.totalMeshes)));
        out.set("writtenAssets", std::move(writtenAssets));
        out.set("output", Json::makeString(pathForDiagnostic(outputPath)));
        out.set("outputSha256", Json::makeString(outSha));
        return out;
    }

    sed::level::SplineCorridorResult res{};
    if ( mode == "sector" )
    {
        res = sed::level::levelBuildSplineCorridor(edited, opts);
    }
    else if ( mode == "bend-sectors" )
    {
        const Json* src = request.find("sourceSectors");
        if ( !src ) fail(kExitUsage, "spline-corridor mode='bend-sectors' requires 'sourceSectors'");
        const auto srcSectors = parseInt32Array(*src, "spline-corridor 'sourceSectors'");
        sed::level::SplinePrefabBendOptions bendOpts{};
        if ( request.find("forwardAxis") ) bendOpts.forwardAxis = int32Field(request, "forwardAxis", 0);
        if ( request.find("tileCount") ) bendOpts.tileCount = int32Field(request, "tileCount", 0);
        if ( const Json* b = request.find("stretchToSplineLength") )
        {
            if ( b->type != Json::Type::Bool ) fail(kExitUsage, "'stretchToSplineLength' must be boolean");
            bendOpts.stretchToSplineLength = b->boolean;
        }
        res = sed::level::levelBendPrefabAlongSpline(edited, srcSectors, opts.curve, bendOpts);
    }
    else
    {
        fail(kExitUsage, "spline-corridor 'mode' must be 'sector', 'bend-sectors', or 'walkstruct'");
    }

    if ( !res.ok )
        failCoded(kExitRefusal, "splineCorridorFailed", res.error.empty() ? "Spline corridor refused" : res.error);

    Json writtenAssets = Json::makeArray();
    maybeWriteAssistantCog(request, res.windScriptName, res.windScriptText, writtenAssets);
    const std::string outSha = writeEditedLevelAndHash(doc, edited, inputPath, outputPath);
    Json secsJson = Json::makeArray();
    for ( std::int32_t s : res.createdSectors ) secsJson.array.push_back(Json::makeNumber(static_cast<double>(s)));
    out.set("createdSectors", std::move(secsJson));
    out.set("createdSectorCount", Json::makeNumber(static_cast<double>(res.createdSectors.size())));
    out.set("totalArcLength", Json::makeNumber(res.totalArcLength));
    out.set("minRadiusOfCurvature", Json::makeNumber(res.minRadiusOfCurvature));
    out.set("perimeterUvRepeats", Json::makeNumber(static_cast<double>(res.perimeterUvRepeats)));
    out.set("triangulatedSideQuads", Json::makeNumber(static_cast<double>(res.triangulatedSideQuads)));
    out.set("adjoinCount", Json::makeNumber(static_cast<double>(res.adjoinCount)));
    if ( res.windCogIndex >= 0 )
    {
        out.set("windCogIndex", Json::makeNumber(static_cast<double>(res.windCogIndex)));
        out.set("windScriptName", Json::makeString(res.windScriptName));
        out.set("windScriptText", Json::makeString(res.windScriptText));
    }
    out.set("writtenAssets", std::move(writtenAssets));
    out.set("output", Json::makeString(pathForDiagnostic(outputPath)));
    out.set("outputSha256", Json::makeString(outSha));
    return out;
}

Json cmdBevel(const std::vector<std::string>& args)
{
    if ( args.size() != 3 )
        fail(kExitUsage, "bevel requires <level> <request.json|-> <new-output>");
    const fs::path inputPath = levelPath(args[0]);
    const Json request = readRequest(args[1]);
    if ( !request.isObject() ) fail(kExitUsage, "bevel request must be a JSON object");
    checkSchemaVersion(request);
    const fs::path outputPath = levelPath(args[2]);

    const double width = numberField(request, "width", 0);
    std::string mode = request.find("portals") ? "portals" : "edges";
    if ( const Json* m = request.find("mode") )
    {
        if ( m->type != Json::Type::String ) fail(kExitUsage, "bevel 'mode' must be a string");
        mode = lower(m->str);
    }

    const auto doc = openDocument(inputPath);
    sed::Level edited = doc.level;
    sed::level::SectorBevelResult res{};
    if ( mode == "edges" )
    {
        const Json* eJson = request.find("edges");
        if ( !eJson ) fail(kExitUsage, "bevel mode='edges' requires 'edges' array");
        const auto edges = parseEdgeRefArray(*eJson, "bevel 'edges'");
        res = sed::level::levelBevelSectorEdges(edited, edges, width);
    }
    else if ( mode == "portals" )
    {
        const double collarDepth = numberField(request, "collarDepth", 0);
        if ( const Json* pJson = request.find("portals") )
        {
            const auto portals = parseSurfaceRefArray(*pJson, "bevel 'portals'");
            res = sed::level::levelBevelAdjoinOpenings(edited, portals, width, collarDepth);
        }
        else if ( const Json* eJson = request.find("edges") )
        {
            const auto edges = parseEdgeRefArray(*eJson, "bevel 'edges'");
            res = sed::level::levelBevelAdjoinOpenings(edited, edges, width, collarDepth);
        }
        else
        {
            fail(kExitUsage, "bevel mode='portals' requires 'portals' or 'edges'");
        }
    }
    else
    {
        fail(kExitUsage, "bevel 'mode' must be 'edges' or 'portals'");
    }

    if ( !res.ok )
        failCoded(kExitRefusal, "bevelRefused", res.error.empty() ? "Bevel refused" : res.error);

    const std::string outSha = writeEditedLevelAndHash(doc, edited, inputPath, outputPath);
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("bevel"));
    out.set("mode", Json::makeString(mode));
    out.set("inputSha256", Json::makeString(doc.inputSha256));
    out.set("edgesBeveled", Json::makeNumber(static_cast<double>(res.edgesBeveled)));
    out.set("portalsBeveled", Json::makeNumber(static_cast<double>(res.portalsBeveled)));
    Json mod = Json::makeArray();
    for ( std::int32_t s : res.modifiedSectors ) mod.array.push_back(Json::makeNumber(static_cast<double>(s)));
    out.set("modifiedSectors", std::move(mod));
    Json collars = Json::makeArray();
    for ( std::int32_t s : res.createdCollarSectors ) collars.array.push_back(Json::makeNumber(static_cast<double>(s)));
    out.set("createdCollarSectors", std::move(collars));
    Json surfs = Json::makeArray();
    for ( const auto& sr : res.createdBevelSurfaces ) surfs.array.push_back(surfaceRefToJson(sr));
    out.set("createdBevelSurfaces", std::move(surfs));
    out.set("output", Json::makeString(pathForDiagnostic(outputPath)));
    out.set("outputSha256", Json::makeString(outSha));
    return out;
}

Json cmdCleaveBeam(const std::vector<std::string>& args)
{
    if ( args.size() != 3 )
        fail(kExitUsage, "cleave-beam requires <level> <request.json|-> <new-output>");
    const fs::path inputPath = levelPath(args[0]);
    const Json request = readRequest(args[1]);
    if ( !request.isObject() ) fail(kExitUsage, "cleave-beam request must be a JSON object");
    checkSchemaVersion(request);
    const fs::path outputPath = levelPath(args[2]);

    const Json* aJson = request.find("faceA");
    const Json* bJson = request.find("faceB");
    if ( !aJson || !bJson ) fail(kExitUsage, "cleave-beam requires 'faceA' and 'faceB' {sector, surface}");
    const sed::SurfaceRef faceA = parseSurfaceRefObject(*aJson, "cleave-beam 'faceA'");
    const sed::SurfaceRef faceB = parseSurfaceRefObject(*bJson, "cleave-beam 'faceB'");
    bool removeSolidInterior = false;
    if ( const Json* b = request.find("removeSolidInterior") )
    {
        if ( b->type != Json::Type::Bool ) fail(kExitUsage, "'removeSolidInterior' must be boolean");
        removeSolidInterior = b->boolean;
    }

    const auto doc = openDocument(inputPath);
    sed::Level edited = doc.level;
    const auto res = sed::level::levelCleaveEnclosedBeam(edited, faceA, faceB, removeSolidInterior);
    if ( !res.ok )
        failCoded(kExitRefusal, "cleaveBeamRefused", res.error.empty() ? "Enclosed beam cleave refused" : res.error);

    const std::string outSha = writeEditedLevelAndHash(doc, edited, inputPath, outputPath);
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("cleave-beam"));
    out.set("inputSha256", Json::makeString(doc.inputSha256));
    out.set("beamSector", Json::makeNumber(static_cast<double>(res.beamSector)));
    out.set("outerRoomSectorCount", Json::makeNumber(static_cast<double>(res.outerRoomSectors.size())));
    out.set("enclosureSectorCount", Json::makeNumber(static_cast<double>(res.enclosureSectors.size())));
    out.set("lateralPrismCutsApplied", Json::makeNumber(static_cast<double>(res.lateralPrismCutsApplied)));
    out.set("hullCutsApplied", Json::makeNumber(static_cast<double>(res.hullCutsApplied)));
    out.set("output", Json::makeString(pathForDiagnostic(outputPath)));
    out.set("outputSha256", Json::makeString(outSha));
    return out;
}

Json cmdCutSectorStairs(const std::vector<std::string>& args)
{
    if ( args.size() != 3 )
        fail(kExitUsage, "cut-sector-stairs requires <level> <request.json|-> <new-output>");
    const fs::path inputPath = levelPath(args[0]);
    const Json request = readRequest(args[1]);
    if ( !request.isObject() ) fail(kExitUsage, "cut-sector-stairs request must be a JSON object");
    checkSchemaVersion(request);
    const fs::path outputPath = levelPath(args[2]);

    std::string mode = "smooth-ramp";
    if ( const Json* m = request.find("mode") )
    {
        if ( m->type != Json::Type::String ) fail(kExitUsage, "cut-sector-stairs 'mode' must be a string");
        mode = lower(m->str);
    }

    const auto doc = openDocument(inputPath);
    sed::Level edited = doc.level;
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("cut-sector-stairs"));
    out.set("mode", Json::makeString(mode));
    out.set("inputSha256", Json::makeString(doc.inputSha256));

    if ( mode == "smooth-ramp" )
    {
        const std::int32_t sector = int32Field(request, "sector", 0);
        const Json* hw = request.find("highWall");
        const Json* lw = request.find("lowWall");
        if ( !hw || !lw ) fail(kExitUsage, "cut-sector-stairs mode='smooth-ramp' requires 'highWall' and 'lowWall'");
        const sed::SurfaceRef highWall = parseSurfaceRefObject(*hw, "'highWall'");
        const sed::SurfaceRef lowWall = parseSurfaceRefObject(*lw, "'lowWall'");
        const std::int32_t steps = int32Field(request, "steps", 0);
        sed::level::SmoothStairCutOptions opts{};
        if ( request.find("bottomZ") ) opts.bottomZ = numberField(request, "bottomZ", 0);
        if ( request.find("topZ") ) opts.topZ = numberField(request, "topZ", 0);
        if ( const Json* s = request.find("treadMaterial"); s && s->type == Json::Type::String ) opts.treadMaterial = s->str;
        if ( const Json* s = request.find("riserMaterial"); s && s->type == Json::Type::String ) opts.riserMaterial = s->str;
        const auto res = sed::level::levelCutSmoothRampStairsInSector(edited, sector, highWall, lowWall, steps, opts);
        if ( !res.ok )
            failCoded(kExitRefusal, "cutSectorStairsRefused", res.error.empty() ? "Smooth ramp stair cut refused" : res.error);
        const std::string outSha = writeEditedLevelAndHash(doc, edited, inputPath, outputPath);
        out.set("upperWalkableSectorCount", Json::makeNumber(static_cast<double>(res.upperWalkableSectors.size())));
        out.set("stepWedgeSectorCount", Json::makeNumber(static_cast<double>(res.stepWedgeSectors.size())));
        out.set("rampSurfaceCount", Json::makeNumber(static_cast<double>(res.rampSurfaces.size())));
        out.set("rampNormal", vec3ToJson(res.rampNormal));
        out.set("removedUnderStepSectors", Json::makeNumber(static_cast<double>(res.removedUnderStepSectors)));
        out.set("output", Json::makeString(pathForDiagnostic(outputPath)));
        out.set("outputSha256", Json::makeString(outSha));
        return out;
    }
    if ( mode == "spiral" )
    {
        sed::level::EnclosedSpiralStairOptions opts{};
        if ( request.find("center") ) opts.center = pointField(request, "center");
        if ( request.find("innerRadius") ) opts.innerRadius = numberField(request, "innerRadius", 0);
        if ( request.find("outerRadius") ) opts.outerRadius = numberField(request, "outerRadius", 0);
        if ( request.find("startAngleDegrees") ) opts.startAngleDegrees = numberField(request, "startAngleDegrees", 0);
        if ( request.find("stepAngleDegrees") ) opts.stepAngleDegrees = numberField(request, "stepAngleDegrees", 0);
        if ( request.find("rise") ) opts.rise = numberField(request, "rise", 0);
        if ( request.find("headroom") ) opts.headroom = numberField(request, "headroom", 0);
        if ( request.find("steps") ) opts.steps = int32Field(request, "steps", 0);
        if ( request.find("riserGap") ) opts.riserGap = numberField(request, "riserGap", 0);
        if ( const Json* b = request.find("solidCenterPost") )
        {
            if ( b->type != Json::Type::Bool ) fail(kExitUsage, "'solidCenterPost' must be boolean");
            opts.solidCenterPost = b->boolean;
        }
        if ( const Json* b = request.find("smoothRampAdjoins") )
        {
            if ( b->type != Json::Type::Bool ) fail(kExitUsage, "'smoothRampAdjoins' must be boolean");
            opts.smoothRampAdjoins = b->boolean;
        }
        const auto res = sed::level::levelBuildEnclosedSpiralStairs(edited, opts);
        if ( !res.ok )
            failCoded(kExitRefusal, "spiralStairsRefused", res.error.empty() ? "Enclosed spiral stairs refused" : res.error);
        const std::string outSha = writeEditedLevelAndHash(doc, edited, inputPath, outputPath);
        out.set("stepSectorCount", Json::makeNumber(static_cast<double>(res.stepSectors.size())));
        out.set("centerPostCapCount", Json::makeNumber(static_cast<double>(res.centerPostCapSectors.size())));
        out.set("output", Json::makeString(pathForDiagnostic(outputPath)));
        out.set("outputSha256", Json::makeString(outSha));
        return out;
    }
    fail(kExitUsage, "cut-sector-stairs 'mode' must be 'smooth-ramp' or 'spiral'");
}

Json cmdWaterFill(const std::vector<std::string>& args)
{
    if ( args.size() != 3 )
        fail(kExitUsage, "water-fill requires <level> <request.json|-> <new-output>");
    const fs::path inputPath = levelPath(args[0]);
    const Json request = readRequest(args[1]);
    if ( !request.isObject() ) fail(kExitUsage, "water-fill request must be a JSON object");
    checkSchemaVersion(request);
    const fs::path outputPath = levelPath(args[2]);

    sed::level::WaterFillSolveOptions opts{};
    opts.sourceSector = int32Field(request, "sourceSector", 0);
    opts.targetSurfaceZ = numberField(request, "targetSurfaceZ", 0);
    if ( request.find("maxVolumeBudget") ) opts.maxVolumeBudget = numberField(request, "maxVolumeBudget", 0);
    if ( request.find("columnGridStep") ) opts.columnGridStep = numberField(request, "columnGridStep", 0);
    if ( request.find("spillwaySheetDepth") ) opts.spillwaySheetDepth = numberField(request, "spillwaySheetDepth", 0);
    if ( request.find("slopedFloorGradientThreshold") ) opts.slopedFloorGradientThreshold = numberField(request, "slopedFloorGradientThreshold", 0);
    if ( request.find("standingDepthThreshold") ) opts.standingDepthThreshold = numberField(request, "standingDepthThreshold", 0);
    if ( const Json* t = request.find("tint") )
    {
        if ( t->type != Json::Type::Array || (t->array.size() != 3 && t->array.size() != 4) )
            fail(kExitUsage, "water-fill 'tint' must be [r,g,b] or [r,g,b,a]");
        opts.tint.r = static_cast<float>(t->array[0].number);
        opts.tint.g = static_cast<float>(t->array[1].number);
        opts.tint.b = static_cast<float>(t->array[2].number);
        if ( t->array.size() == 4 ) opts.tint.a = static_cast<float>(t->array[3].number);
    }
    if ( const Json* s = request.find("underwaterSound"); s && s->type == Json::Type::String ) opts.underwaterSound = s->str;
    if ( request.find("underwaterSoundVolume") ) opts.underwaterSoundVolume = numberField(request, "underwaterSoundVolume", 0);
    if ( const Json* s = request.find("waterSurfaceMaterial"); s && s->type == Json::Type::String && !s->str.empty() )
        opts.waterSurfaceMaterial = s->str;
    if ( request.find("thrustSpeed") ) opts.thrustSpeed = numberField(request, "thrustSpeed", 0);
    if ( request.find("surfaceScrollSpeed") ) opts.surfaceScrollSpeed = numberField(request, "surfaceScrollSpeed", 0);

    const auto doc = openDocument(inputPath);
    sed::Level edited = doc.level;
    const auto res = sed::level::levelSolveAndBakeWaterFill(edited, opts);
    if ( !res.ok )
        failCoded(kExitRefusal, "waterFillRefused", res.error.empty() ? "Water fill solver refused" : res.error);

    Json writtenAssets = Json::makeArray();
    maybeWriteAssistantCog(request, res.generatedScriptName, res.generatedScriptText, writtenAssets);
    const std::string outSha = writeEditedLevelAndHash(doc, edited, inputPath, outputPath);
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("water-fill"));
    out.set("inputSha256", Json::makeString(doc.inputSha256));
    out.set("solvedPlaneCount", Json::makeNumber(static_cast<double>(res.solvedPlanes.size())));
    out.set("submergedSectorCount", Json::makeNumber(static_cast<double>(res.submergedSectors.size())));
    out.set("waterSurfaceCount", Json::makeNumber(static_cast<double>(res.waterSurfaces.size())));
    out.set("sectorsCleaved", Json::makeNumber(static_cast<double>(res.sectorsCleaved)));
    out.set("maxCleavesOnSingleSector", Json::makeNumber(static_cast<double>(res.maxCleavesOnSingleSector)));
    out.set("puddleFloors", Json::makeNumber(static_cast<double>(res.puddleFloors)));
    out.set("shallowWaterFloors", Json::makeNumber(static_cast<double>(res.shallowWaterFloors)));
    out.set("deepWadeFloors", Json::makeNumber(static_cast<double>(res.deepWadeFloors)));
    out.set("solvedTotalVolume", Json::makeNumber(res.solvedTotalVolume));
    out.set("placedCogIndex", Json::makeNumber(static_cast<double>(res.placedCogIndex)));
    out.set("generatedScriptName", Json::makeString(res.generatedScriptName));
    out.set("generatedScriptText", Json::makeString(res.generatedScriptText));
    out.set("writtenAssets", std::move(writtenAssets));
    out.set("output", Json::makeString(pathForDiagnostic(outputPath)));
    out.set("outputSha256", Json::makeString(outSha));
    return out;
}

Json cmdModelTopologyOp(const std::vector<std::string>& args)
{
    if ( args.size() < 2 || args.size() > 3 )
        fail(kExitUsage, "model-topology-op requires [input.3do] <request.json|-> <new-output.3do>");
    fs::path inputModelPath{};
    Json request{};
    fs::path outputPath{};
    if ( args.size() == 2 )
    {
        request = readRequest(args[0]);
        outputPath = args[1];
    }
    else
    {
        inputModelPath = args[0];
        request = readRequest(args[1]);
        outputPath = args[2];
    }
    if ( !request.isObject() ) fail(kExitUsage, "model-topology-op request must be a JSON object");
    checkSchemaVersion(request);
    if ( inputModelPath.empty() )
    {
        if ( const Json* ip = request.find("inputPath"); ip && ip->type == Json::Type::String && !ip->str.empty() )
            inputModelPath = fs::path(ip->str);
    }

    const std::string op = lower(requiredString(request, "op", "model-topology-op"));
    sed::assets::Model3do model{};
    if ( !inputModelPath.empty() )
    {
        const std::string bytes = readFileBytes(inputModelPath, 32u << 20);
        try
        {
            model = sed::assets::loadFrom3DO(std::as_bytes(std::span(bytes.data(), bytes.size())),
                { .lod = 0, .applyHierarchyTransforms = false });
        }
        catch ( const std::exception& e )
        {
            fail(kExitInput, std::string("cannot parse 3DO: ") + e.what());
        }
    }

    std::string outText;
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("model-topology-op"));
    out.set("op", Json::makeString(op));

    if ( op == "appendprimitive" || op == "append-primitive" )
    {
        sed::assets::PrimitiveMesh3doOptions opts{};
        if ( const Json* k = request.find("kind") )
        {
            if ( k->type != Json::Type::String ) fail(kExitUsage, "'kind' must be a string");
            const std::string ks = lower(k->str);
            if ( ks == "box" ) opts.kind = sed::assets::PrimitiveMesh3doKind::Box;
            else if ( ks == "cylinder" ) opts.kind = sed::assets::PrimitiveMesh3doKind::Cylinder;
            else if ( ks == "sphere" ) opts.kind = sed::assets::PrimitiveMesh3doKind::Sphere;
            else if ( ks == "pyramid" ) opts.kind = sed::assets::PrimitiveMesh3doKind::Pyramid;
            else fail(kExitUsage, "'kind' must be box, cylinder, sphere, or pyramid");
        }
        if ( const Json* s = request.find("meshName"); s && s->type == Json::Type::String && !s->str.empty() ) opts.meshName = s->str;
        if ( const Json* s = request.find("materialName"); s && s->type == Json::Type::String && !s->str.empty() ) opts.materialName = s->str;
        if ( request.find("center") ) opts.center = pointField(request, "center");
        if ( request.find("extents") ) opts.extents = pointField(request, "extents");
        if ( request.find("radialSegments") ) opts.radialSegments = int32Field(request, "radialSegments", 0);
        if ( request.find("latitudeRings") ) opts.latitudeRings = int32Field(request, "latitudeRings", 0);
        if ( request.find("lodCount") ) opts.lodCount = int32Field(request, "lodCount", 0);
        const auto res = sed::assets::appendPrimitiveMesh3do(model, opts);
        if ( !res.ok )
            failCoded(kExitRefusal, "modelTopologyOpFailed", res.error.empty() ? "appendPrimitive refused" : res.error);
        outText = !res.serialized3doText.empty() ? res.serialized3doText : sed::assets::saveTo3DO(model);
        out.set("appendedMeshIndex", Json::makeNumber(static_cast<double>(res.appendedMeshIndex)));
        out.set("appendedNodeIndex", Json::makeNumber(static_cast<double>(res.appendedNodeIndex)));
        out.set("lodCount", Json::makeNumber(static_cast<double>(res.lodModels.size())));
    }
    else
    {
        if ( inputModelPath.empty() )
            fail(kExitUsage, "model-topology-op op='" + op + "' requires an input .3do");
        sed::assets::ModelBuilderOpResult res{};
        if ( op == "cleavefaces" || op == "cleave-faces" )
        {
            const std::int32_t meshIndex = request.find("meshIndex") ? int32Field(request, "meshIndex", 0) : 0;
            std::vector<std::int32_t> faces;
            if ( const Json* f = request.find("faces") ) faces = parseInt32Array(*f, "'faces'");
            res = sed::assets::cleaveModel3doFacesByPlane(model, meshIndex, faces,
                pointField(request, "planeNormal"), pointField(request, "planePoint"));
        }
        else if ( op == "extrudefaces" || op == "extrude-faces" )
        {
            const std::int32_t meshIndex = request.find("meshIndex") ? int32Field(request, "meshIndex", 0) : 0;
            const Json* f = request.find("faces");
            if ( !f ) fail(kExitUsage, "extrudeFaces requires 'faces' array");
            const auto faces = parseInt32Array(*f, "'faces'");
            const double distance = numberField(request, "distance", 0);
            const double inset = request.find("inset") ? numberField(request, "inset", 0) : 0.0;
            res = sed::assets::extrudeModel3doFaces(model, meshIndex, faces, distance, inset);
        }
        else if ( op == "dissolve" )
        {
            const std::int32_t meshIndex = request.find("meshIndex") ? int32Field(request, "meshIndex", 0) : 0;
            sed::assets::ModelDissolveTarget target{};
            target.firstVertex = int32Field(request, "firstVertex", 0);
            if ( request.find("secondVertex") ) target.secondVertex = int32Field(request, "secondVertex", 0);
            if ( request.find("planarityTolerance") ) target.planarityTolerance = numberField(request, "planarityTolerance", 0);
            if ( request.find("collinearTolerance") ) target.collinearTolerance = numberField(request, "collinearTolerance", 0);
            res = sed::assets::dissolveModel3doEdgeOrVertex(model, meshIndex, target);
        }
        else if ( op == "mirror" )
        {
            const std::string axisStr = lower(requiredString(request, "axis", "mirror"));
            sed::assets::MirrorAxis3do axis = sed::assets::MirrorAxis3do::X;
            if ( axisStr == "x" ) axis = sed::assets::MirrorAxis3do::X;
            else if ( axisStr == "y" ) axis = sed::assets::MirrorAxis3do::Y;
            else if ( axisStr == "z" ) axis = sed::assets::MirrorAxis3do::Z;
            else fail(kExitUsage, "mirror 'axis' must be 'x', 'y', or 'z'");
            std::vector<std::int32_t> meshes;
            if ( const Json* m = request.find("meshes") ) meshes = parseInt32Array(*m, "'meshes'");
            res = sed::assets::mirrorModel3doMeshes(model, axis, meshes);
        }
        else
        {
            fail(kExitUsage, "model-topology-op 'op' must be appendPrimitive, cleaveFaces, extrudeFaces, dissolve, or mirror");
        }
        if ( !res.ok )
            failCoded(kExitRefusal, "modelTopologyOpFailed", res.error.empty() ? "Model topology op refused" : res.error);
        try
        {
            outText = sed::assets::saveTo3DO(model);
        }
        catch ( const std::exception& e )
        {
            failCoded(kExitRefusal, "modelTopologyOpSaveRefused", e.what());
        }
        out.set("facesBefore", Json::makeNumber(static_cast<double>(res.facesBefore)));
        out.set("facesAfter", Json::makeNumber(static_cast<double>(res.facesAfter)));
        out.set("verticesAdded", Json::makeNumber(static_cast<double>(res.verticesAdded)));
    }

    checkNewOutputTarget(inputModelPath.empty() ? outputPath : inputModelPath, outputPath, false);
    writeNewFileAtomic(outputPath, outText);
    out.set("output", Json::makeString(pathForDiagnostic(outputPath)));
    out.set("outputSha256", Json::makeString(sha256Hex(outText)));
    return out;
}

Json cmdSimplifyWallPatches(const std::vector<std::string>& args)
{
    if ( args.size() < 2 || args.size() > 3 )
        fail(kExitUsage, "simplify-wall-patches requires <level> [request.json|-] <new-output>");
    const fs::path inputPath = levelPath(args[0]);
    Json request = Json::makeObject();
    fs::path outputPath{};
    if ( args.size() == 2 )
    {
        outputPath = levelPath(args[1]);
    }
    else
    {
        request = readRequest(args[1]);
        if ( !request.isObject() ) fail(kExitUsage, "simplify-wall-patches request must be a JSON object");
        checkSchemaVersion(request);
        outputPath = levelPath(args[2]);
    }

    std::vector<std::int32_t> sectors;
    if ( const Json* s = request.find("sectors") ) sectors = parseInt32Array(*s, "simplify-wall-patches 'sectors'");
    sed::level::WallPatchSimplifyOptions opts{};
    if ( request.find("normalAngleToleranceDeg") ) opts.normalAngleToleranceDeg = numberField(request, "normalAngleToleranceDeg", 0);
    if ( request.find("planeDistanceTolerance") ) opts.planeDistanceTolerance = numberField(request, "planeDistanceTolerance", 0);
    if ( request.find("uvAffineTolerance") ) opts.uvAffineTolerance = numberField(request, "uvAffineTolerance", 0);
    if ( const Json* b = request.find("isolateCogBoundSolidSurfaces") )
    {
        if ( b->type != Json::Type::Bool ) fail(kExitUsage, "'isolateCogBoundSolidSurfaces' must be boolean");
        opts.isolateCogBoundSolidSurfaces = b->boolean;
    }

    const auto doc = openDocument(inputPath);
    sed::Level edited = doc.level;
    const auto res = sed::level::levelSimplifyCoplanarWallPatches(edited, sectors, opts);
    if ( !res.ok )
        failCoded(kExitRefusal, "simplifyWallPatchesFailed", res.error.empty() ? "Wall patch simplification refused" : res.error);

    const std::string outSha = writeEditedLevelAndHash(doc, edited, inputPath, outputPath);
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("simplify-wall-patches"));
    out.set("inputSha256", Json::makeString(doc.inputSha256));
    out.set("sectorsProcessed", Json::makeNumber(static_cast<double>(res.sectorsProcessed)));
    out.set("surfacesBefore", Json::makeNumber(static_cast<double>(res.surfacesBefore)));
    out.set("surfacesAfter", Json::makeNumber(static_cast<double>(res.surfacesAfter)));
    out.set("wallPlanesSimplified", Json::makeNumber(static_cast<double>(res.wallPlanesSimplified)));
    out.set("remappedCogBindings", Json::makeNumber(static_cast<double>(res.remappedCogBindings)));
    out.set("output", Json::makeString(pathForDiagnostic(outputPath)));
    out.set("outputSha256", Json::makeString(outSha));
    return out;
}

Json cmdSurfaceShellOp(const std::vector<std::string>& args)
{
    if ( args.size() != 3 )
        fail(kExitUsage, "surface-shell-op requires <level> <request.json|-> <new-output>");
    const fs::path inputPath = levelPath(args[0]);
    const Json request = readRequest(args[1]);
    if ( !request.isObject() ) fail(kExitUsage, "surface-shell-op request must be a JSON object");
    checkSchemaVersion(request);
    const fs::path outputPath = levelPath(args[2]);

    const std::string op = lower(requiredString(request, "op", "surface-shell-op"));
    const auto doc = openDocument(inputPath);
    sed::Level edited = doc.level;
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("surface-shell-op"));
    out.set("op", Json::makeString(op));
    out.set("inputSha256", Json::makeString(doc.inputSha256));

    if ( op == "inset-plane" || op == "insetplane" )
    {
        const Json* tJson = request.find("target");
        if ( !tJson ) fail(kExitUsage, "inset-plane requires 'target' {sector, surface}");
        const sed::SurfaceRef target = parseSurfaceRefObject(*tJson, "'target'");
        sed::level::InPlaneInsetOptions opts{};
        if ( const Json* m = request.find("mode") )
        {
            if ( m->type != Json::Type::String ) fail(kExitUsage, "inset-plane 'mode' must be a string");
            const std::string ms = lower(m->str);
            if ( ms == "edge-setback" || ms == "edgesetback" ) opts.mode = sed::level::InPlaneInsetMode::EdgeSetback;
            else if ( ms == "centroid-scale" || ms == "centroidscale" ) opts.mode = sed::level::InPlaneInsetMode::CentroidScale;
            else fail(kExitUsage, "inset-plane 'mode' must be 'edge-setback' or 'centroid-scale'");
        }
        if ( request.find("setback") ) opts.setback = numberField(request, "setback", 0);
        if ( request.find("scaleFactor") ) opts.scaleFactor = numberField(request, "scaleFactor", 0);
        if ( const Json* b = request.find("insetAdjoinPair") )
        {
            if ( b->type != Json::Type::Bool ) fail(kExitUsage, "'insetAdjoinPair' must be boolean");
            opts.insetAdjoinPair = b->boolean;
        }
        if ( const Json* fm = request.find("frameMaterial"); fm && fm->type == Json::Type::String ) opts.frameMaterial = fm->str;
        const auto res = sed::level::levelInsetSurfaceInPlane(edited, target, opts);
        if ( !res.ok ) failCoded(kExitRefusal, "insetPlaneFailed", res.error.empty() ? "In-plane inset refused" : res.error);
        out.set("innerSurface", surfaceRefToJson(res.innerSurface));
        if ( res.pairedInnerSurface ) out.set("pairedInnerSurface", surfaceRefToJson(*res.pairedInnerSurface));
        out.set("borderQuadCount", Json::makeNumber(static_cast<double>(res.borderQuads.size())));
    }
    else if ( op == "extrude-to-point" || op == "extrudetopoint" )
    {
        const Json* sJson = request.find("source");
        if ( !sJson ) fail(kExitUsage, "extrude-to-point requires 'source' {sector, surface}");
        const sed::SurfaceRef source = parseSurfaceRefObject(*sJson, "'source'");
        sed::level::PointExtrudeOptions opts{};
        if ( request.find("length") ) opts.length = numberField(request, "length", 0);
        if ( request.find("tangentOffset") ) opts.tangentOffset = pointField(request, "tangentOffset");
        if ( request.find("explicitApex") ) opts.explicitApex = pointField(request, "explicitApex");
        if ( const Json* sm = request.find("sideMaterial"); sm && sm->type == Json::Type::String ) opts.sideMaterial = sm->str;
        const auto res = sed::level::levelExtrudeSurfaceToPoint(edited, source, opts);
        if ( !res.ok ) failCoded(kExitRefusal, "extrudeToPointFailed", res.error.empty() ? "Point extrude refused" : res.error);
        out.set("createdSector", Json::makeNumber(static_cast<double>(res.createdSector)));
        out.set("basePortal", surfaceRefToJson(res.basePortal));
        out.set("sideSurfaceCount", Json::makeNumber(static_cast<double>(res.sideSurfaces.size())));
    }
    else if ( op == "build-shell" || op == "buildshell" )
    {
        const Json* secJson = request.find("sectors");
        if ( !secJson ) fail(kExitUsage, "build-shell requires 'sectors' array");
        const auto sectors = parseInt32Array(*secJson, "'sectors'");
        sed::level::TranssectoralShellOptions opts{};
        if ( request.find("thickness") ) opts.thickness = numberField(request, "thickness", 0);
        if ( request.find("maxMiterMultiple") ) opts.maxMiterMultiple = numberField(request, "maxMiterMultiple", 0);
        if ( const Json* es = request.find("explicitSurfaces") ) opts.explicitSurfaces = parseSurfaceRefArray(*es, "'explicitSurfaces'");
        if ( const Json* tc = request.find("translucentCanopy") )
        {
            if ( tc->type != Json::Type::Bool ) fail(kExitUsage, "'translucentCanopy' must be boolean");
            opts.translucentCanopy = tc->boolean;
        }
        if ( const Json* sm = request.find("shellMaterial"); sm && sm->type == Json::Type::String ) opts.shellMaterial = sm->str;
        const auto res = sed::level::levelBuildTranssectoralShell(edited, sectors, opts);
        if ( !res.ok ) failCoded(kExitRefusal, "buildShellFailed", res.error.empty() ? "Transsectoral shell refused" : res.error);
        out.set("shellSectorCount", Json::makeNumber(static_cast<double>(res.shellSectors.size())));
        out.set("inwardAdjoinsCreated", Json::makeNumber(static_cast<double>(res.inwardAdjoinsCreated)));
        out.set("lateralAdjoinsCreated", Json::makeNumber(static_cast<double>(res.lateralAdjoinsCreated)));
        out.set("warpedQuadsSplit", Json::makeNumber(static_cast<double>(res.warpedQuadsSplit)));
    }
    else if ( op == "revolve-profile" || op == "revolveprofile" )
    {
        const Json* profJson = request.find("profile");
        if ( !profJson || profJson->type != Json::Type::Array || profJson->array.size() < 3 )
            fail(kExitUsage, "revolve-profile requires 'profile' array with >= 3 points");
        sed::level::ProfileRevolveOptions opts{};
        for ( const Json& pt : profJson->array )
        {
            sed::level::ProfileVertex2D v{};
            if ( pt.type == Json::Type::Array && pt.array.size() == 2
                && pt.array[0].type == Json::Type::Number && pt.array[1].type == Json::Type::Number )
            {
                v.radius = pt.array[0].number;
                v.z = pt.array[1].number;
            }
            else if ( pt.isObject() )
            {
                v.radius = numberField(pt, "radius", 0);
                v.z = numberField(pt, "z", 0);
            }
            else
            {
                fail(kExitUsage, "profile points must be [radius, z] or {radius, z}");
            }
            opts.profile.push_back(v);
        }
        if ( request.find("axisOrigin") ) opts.axisOrigin = pointField(request, "axisOrigin");
        if ( request.find("axisDir") ) opts.axisDir = pointField(request, "axisDir");
        if ( request.find("sweepDegrees") ) opts.sweepDegrees = numberField(request, "sweepDegrees", 0);
        if ( request.find("segments") ) opts.segments = int32Field(request, "segments", 0);
        if ( const Json* mat = request.find("material"); mat && mat->type == Json::Type::String && !mat->str.empty() )
            opts.material = mat->str;
        if ( request.find("layer") ) opts.layer = int32Field(request, "layer", 0);
        const auto res = sed::level::levelRevolveProfile(edited, opts);
        if ( !res.ok ) failCoded(kExitRefusal, "revolveProfileFailed", res.error.empty() ? "Profile revolve refused" : res.error);
        out.set("createdSectorCount", Json::makeNumber(static_cast<double>(res.createdSectors.size())));
        out.set("adjoinsCreated", Json::makeNumber(static_cast<double>(res.adjoinsCreated)));
        out.set("weldedPoleVertices", Json::makeNumber(static_cast<double>(res.weldedPoleVertices)));
    }
    else
    {
        fail(kExitUsage, "surface-shell-op 'op' must be inset-plane, extrude-to-point, build-shell, or revolve-profile");
    }

    const std::string outSha = writeEditedLevelAndHash(doc, edited, inputPath, outputPath);
    out.set("output", Json::makeString(pathForDiagnostic(outputPath)));
    out.set("outputSha256", Json::makeString(outSha));
    return out;
}

Json cmdUvStitchChain(const std::vector<std::string>& args)
{
    if ( args.size() != 3 )
        fail(kExitUsage, "uv-stitch-chain requires <level> <request.json|-> <new-output>");
    const fs::path inputPath = levelPath(args[0]);
    const Json request = readRequest(args[1]);
    if ( !request.isObject() ) fail(kExitUsage, "uv-stitch-chain request must be a JSON object");
    checkSchemaVersion(request);
    const fs::path outputPath = levelPath(args[2]);

    const Json* aJson = request.find("anchor");
    const Json* tJson = request.find("targets");
    if ( !aJson || !tJson ) fail(kExitUsage, "uv-stitch-chain requires 'anchor' and 'targets'");
    const sed::SurfaceRef anchor = parseSurfaceRefObject(*aJson, "'anchor'");
    const auto targets = parseSurfaceRefArray(*tJson, "'targets'");

    sed::level::UvStitchChainOptions opts{};
    if ( request.find("edgeMatchTolerance") ) opts.edgeMatchTolerance = numberField(request, "edgeMatchTolerance", 0);
    if ( const Json* b = request.find("propagateUvScale") )
    {
        if ( b->type != Json::Type::Bool ) fail(kExitUsage, "'propagateUvScale' must be boolean");
        opts.propagateUvScale = b->boolean;
    }
    if ( const Json* b = request.find("copyMaterial") )
    {
        if ( b->type != Json::Type::Bool ) fail(kExitUsage, "'copyMaterial' must be boolean");
        opts.copyMaterial = b->boolean;
    }

    const auto doc = openDocument(inputPath);
    sed::Level edited = doc.level;
    const auto res = sed::level::levelStitchUvChain(edited, anchor, targets, opts);
    if ( !res.ok ) failCoded(kExitRefusal, "uvStitchChainFailed", res.error.empty() ? "UV chain stitch refused" : res.error);

    const std::string outSha = writeEditedLevelAndHash(doc, edited, inputPath, outputPath);
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("uv-stitch-chain"));
    out.set("inputSha256", Json::makeString(doc.inputSha256));
    out.set("stitchedCount", Json::makeNumber(static_cast<double>(res.stitchedSurfaces.size())));
    out.set("unreachableCount", Json::makeNumber(static_cast<double>(res.unreachableSurfaces.size())));
    out.set("closedLoopEdgeCount", Json::makeNumber(static_cast<double>(res.closedLoopEdgeCount)));
    out.set("closedLoopSeamDelta", Json::makeNumber(res.closedLoopSeamDelta));
    out.set("output", Json::makeString(pathForDiagnostic(outputPath)));
    out.set("outputSha256", Json::makeString(outSha));
    return out;
}

Json cmdUvTransferCongruent(const std::vector<std::string>& args)
{
    if ( args.size() != 3 )
        fail(kExitUsage, "uv-transfer-congruent requires <level> <request.json|-> <new-output>");
    const fs::path inputPath = levelPath(args[0]);
    const Json request = readRequest(args[1]);
    if ( !request.isObject() ) fail(kExitUsage, "uv-transfer-congruent request must be a JSON object");
    checkSchemaVersion(request);
    const fs::path outputPath = levelPath(args[2]);

    const Json* sJson = request.find("source");
    const Json* tJson = request.find("targets");
    if ( !sJson || !tJson ) fail(kExitUsage, "uv-transfer-congruent requires 'source' and 'targets'");
    const sed::SurfaceRef source = parseSurfaceRefObject(*sJson, "'source'");
    const auto targets = parseSurfaceRefArray(*tJson, "'targets'");

    std::uint32_t mask = sed::level::CongruentCopyField::UvScale;
    if ( const Json* cf = request.find("copyFields") )
    {
        if ( cf->type == Json::Type::Number )
        {
            mask = static_cast<std::uint32_t>(cf->number);
        }
        else if ( cf->type == Json::Type::Array )
        {
            mask = sed::level::CongruentCopyField::None;
            for ( const Json& f : cf->array )
            {
                if ( f.type != Json::Type::String ) fail(kExitUsage, "'copyFields' array entries must be strings");
                const std::string fn = lower(f.str);
                if ( fn == "material" ) mask |= sed::level::CongruentCopyField::Material;
                else if ( fn == "surfaceflags" ) mask |= sed::level::CongruentCopyField::SurfaceFlags;
                else if ( fn == "faceflags" ) mask |= sed::level::CongruentCopyField::FaceFlags;
                else if ( fn == "extralight" ) mask |= sed::level::CongruentCopyField::ExtraLight;
                else if ( fn == "geolighttex" ) mask |= sed::level::CongruentCopyField::GeoLightTex;
                else if ( fn == "uvscale" ) mask |= sed::level::CongruentCopyField::UvScale;
                else fail(kExitUsage, "unknown copyFields entry '" + f.str + "'");
            }
        }
        else
        {
            fail(kExitUsage, "'copyFields' must be an integer bitmask or array of field names");
        }
    }
    const double tol = request.find("congruenceTolerance") ? numberField(request, "congruenceTolerance", 0) : 1e-3;

    const auto doc = openDocument(inputPath);
    sed::Level edited = doc.level;
    const auto res = sed::level::levelTransferCongruentSurfaceUv(edited, source, targets, mask, tol);
    if ( !res.ok ) failCoded(kExitRefusal, "uvTransferCongruentFailed", res.error.empty() ? "Congruent UV transfer refused" : res.error);

    const std::string outSha = writeEditedLevelAndHash(doc, edited, inputPath, outputPath);
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("uv-transfer-congruent"));
    out.set("inputSha256", Json::makeString(doc.inputSha256));
    out.set("transferredCount", Json::makeNumber(static_cast<double>(res.transferredSurfaces.size())));
    out.set("rejectedCount", Json::makeNumber(static_cast<double>(res.rejectedSurfaces.size())));
    out.set("maxResidual", Json::makeNumber(res.maxResidual));
    out.set("output", Json::makeString(pathForDiagnostic(outputPath)));
    out.set("outputSha256", Json::makeString(outSha));
    return out;
}

Json cmdModelUvProject(const std::vector<std::string>& args)
{
    if ( args.size() != 3 )
        fail(kExitUsage, "model-uv-project requires <input.3do> <request.json|-> <new-output.3do>");
    const fs::path inputPath = args[0];
    const Json request = readRequest(args[1]);
    if ( !request.isObject() ) fail(kExitUsage, "model-uv-project request must be a JSON object");
    checkSchemaVersion(request);
    const fs::path outputPath = args[2];

    const std::string bytes = readFileBytes(inputPath, 32u << 20);
    sed::assets::Model3do model{};
    try
    {
        model = sed::assets::loadFrom3DO(std::as_bytes(std::span(bytes.data(), bytes.size())),
            { .lod = 0, .applyHierarchyTransforms = false });
    }
    catch ( const std::exception& e )
    {
        fail(kExitInput, std::string("cannot parse 3DO: ") + e.what());
    }

    std::vector<sed::assets::ModelFaceRef> faces;
    if ( const Json* fJson = request.find("faces") )
    {
        if ( fJson->type != Json::Type::Array ) fail(kExitUsage, "model-uv-project 'faces' must be an array");
        for ( const Json& item : fJson->array )
        {
            if ( !item.isObject() ) fail(kExitUsage, "face entries must be {meshIndex, faceIndex} objects");
            faces.push_back(sed::assets::ModelFaceRef{ int32Field(item, "meshIndex", 0), int32Field(item, "faceIndex", 0) });
        }
    }

    sed::assets::ModelUvProjectionOptions opts{};
    if ( const Json* m = request.find("mode") )
    {
        if ( m->type != Json::Type::String ) fail(kExitUsage, "model-uv-project 'mode' must be a string");
        const std::string ms = lower(m->str);
        if ( ms == "+x" || ms == "plusx" || ms == "plus-x" ) opts.mode = sed::assets::ModelUvProjectionMode::PlusX;
        else if ( ms == "-x" || ms == "minusx" || ms == "minus-x" ) opts.mode = sed::assets::ModelUvProjectionMode::MinusX;
        else if ( ms == "+y" || ms == "plusy" || ms == "plus-y" ) opts.mode = sed::assets::ModelUvProjectionMode::PlusY;
        else if ( ms == "-y" || ms == "minusy" || ms == "minus-y" ) opts.mode = sed::assets::ModelUvProjectionMode::MinusY;
        else if ( ms == "+z" || ms == "plusz" || ms == "plus-z" ) opts.mode = sed::assets::ModelUvProjectionMode::PlusZ;
        else if ( ms == "-z" || ms == "minusz" || ms == "minus-z" ) opts.mode = sed::assets::ModelUvProjectionMode::MinusZ;
        else if ( ms == "box-auto" || ms == "boxauto" || ms == "box" ) opts.mode = sed::assets::ModelUvProjectionMode::BoxAuto;
        else if ( ms == "cylindrical" ) opts.mode = sed::assets::ModelUvProjectionMode::Cylindrical;
        else if ( ms == "spherical" ) opts.mode = sed::assets::ModelUvProjectionMode::Spherical;
        else fail(kExitUsage, "unknown model-uv-project mode '" + m->str + "'");
    }
    if ( const Json* sp = request.find("space") )
    {
        if ( sp->type != Json::Type::String ) fail(kExitUsage, "model-uv-project 'space' must be a string");
        const std::string ss = lower(sp->str);
        if ( ss == "hierarchy" || ss == "hierarchymodelspace" ) opts.space = sed::assets::ModelUvSpace::HierarchyModelSpace;
        else if ( ss == "mesh-local" || ss == "meshlocal" || ss == "local" ) opts.space = sed::assets::ModelUvSpace::MeshLocal;
        else fail(kExitUsage, "model-uv-project 'space' must be 'hierarchy' or 'mesh-local'");
    }
    if ( request.find("origin") ) opts.origin = pointField(request, "origin");
    if ( request.find("axis") ) opts.axis = pointField(request, "axis");
    if ( request.find("texelsPerUnit") ) opts.texelsPerUnit = numberField(request, "texelsPerUnit", 0);
    if ( request.find("scaleU") ) opts.scaleU = numberField(request, "scaleU", 0);
    if ( request.find("scaleV") ) opts.scaleV = numberField(request, "scaleV", 0);
    if ( request.find("rotationDegrees") ) opts.rotationDegrees = numberField(request, "rotationDegrees", 0);
    if ( request.find("pivotU") ) opts.pivotU = numberField(request, "pivotU", 0);
    if ( request.find("pivotV") ) opts.pivotV = numberField(request, "pivotV", 0);
    if ( request.find("offsetU") ) opts.offsetU = numberField(request, "offsetU", 0);
    if ( request.find("offsetV") ) opts.offsetV = numberField(request, "offsetV", 0);

    const auto res = sed::assets::projectModel3doFacesUv(model, faces, opts);
    if ( !res.ok ) failCoded(kExitRefusal, "modelUvProjectFailed", res.error.empty() ? "3DO UV projection refused" : res.error);

    std::string outText;
    try { outText = sed::assets::saveTo3DO(model); }
    catch ( const std::exception& e ) { failCoded(kExitRefusal, "modelUvProjectSaveRefused", e.what()); }

    checkNewOutputTarget(inputPath, outputPath, false);
    writeNewFileAtomic(outputPath, outText);
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("model-uv-project"));
    out.set("facesProjected", Json::makeNumber(static_cast<double>(res.facesProjected)));
    out.set("meshesUpdated", Json::makeNumber(static_cast<double>(res.meshesUpdated)));
    out.set("maxMeshTexVertices", Json::makeNumber(static_cast<double>(res.maxMeshTexVertices)));
    out.set("output", Json::makeString(pathForDiagnostic(outputPath)));
    out.set("outputSha256", Json::makeString(sha256Hex(outText)));
    return out;
}

Json cmdScatterThings(const std::vector<std::string>& args)
{
    if ( args.size() != 3 )
        fail(kExitUsage, "scatter-things requires <level> <request.json|-> <new-output>");
    const fs::path inputPath = levelPath(args[0]);
    const Json request = readRequest(args[1]);
    if ( !request.isObject() ) fail(kExitUsage, "scatter-things request must be a JSON object");
    checkSchemaVersion(request);
    const fs::path outputPath = levelPath(args[2]);

    sed::level::SurfaceScatterOptions opts{};
    if ( const Json* seed = request.find("seed") )
    {
        if ( seed->type != Json::Type::Number || !std::isfinite(seed->number) || seed->number < 0.0 )
            fail(kExitUsage, "'seed' must be a non-negative integer");
        opts.seed = static_cast<std::uint64_t>(seed->number);
    }
    const Json* surfs = request.find("surfaces");
    if ( !surfs ) fail(kExitUsage, "scatter-things requires 'surfaces' array");
    opts.surfaces = parseSurfaceRefArray(*surfs, "scatter-things 'surfaces'");
    const Json* tpls = request.find("templateNames");
    if ( !tpls || tpls->type != Json::Type::Array || tpls->array.empty() )
        fail(kExitUsage, "scatter-things requires non-empty 'templateNames' array");
    for ( const Json& tn : tpls->array )
    {
        if ( tn.type != Json::Type::String || tn.str.empty() )
            fail(kExitUsage, "'templateNames' entries must be non-empty strings");
        opts.templateNames.push_back(tn.str);
    }
    if ( const Json* np = request.find("namePrefix"); np && np->type == Json::Type::String && !np->str.empty() )
        opts.namePrefix = np->str;
    if ( request.find("targetCount") ) opts.targetCount = static_cast<std::size_t>(std::max<std::int32_t>(0, int32Field(request, "targetCount", 0)));
    if ( request.find("maxAttemptsPerSample") ) opts.maxAttemptsPerSample = static_cast<std::size_t>(std::max<std::int32_t>(1, int32Field(request, "maxAttemptsPerSample", 0)));
    if ( request.find("brushCenter") ) opts.brushCenter = pointField(request, "brushCenter");
    if ( request.find("brushRadius") ) opts.brushRadius = numberField(request, "brushRadius", 0);
    if ( request.find("maxSlopeDegrees") ) opts.maxSlopeDegrees = numberField(request, "maxSlopeDegrees", 0);
    if ( request.find("wallMargin") ) opts.wallMargin = numberField(request, "wallMargin", 0);
    if ( request.find("minSpacing") ) opts.minSpacing = numberField(request, "minSpacing", 0);
    if ( request.find("defaultMoveRadius") ) opts.defaultMoveRadius = numberField(request, "defaultMoveRadius", 0);
    if ( request.find("supportOffset") ) opts.supportOffset = numberField(request, "supportOffset", 0);
    if ( const Json* b = request.find("alignToSurfaceNormal") )
    {
        if ( b->type != Json::Type::Bool ) fail(kExitUsage, "'alignToSurfaceNormal' must be boolean");
        opts.alignToSurfaceNormal = b->boolean;
    }
    if ( request.find("minYawDegrees") ) opts.minYawDegrees = numberField(request, "minYawDegrees", 0);
    if ( request.find("maxYawDegrees") ) opts.maxYawDegrees = numberField(request, "maxYawDegrees", 0);
    if ( request.find("layer") ) opts.layer = int32Field(request, "layer", 0);

    const auto doc = openDocument(inputPath);
    sed::Level edited = doc.level;
    const bool hasTpls = request.find("templateSource") != nullptr;
    sed::assets::Templates templates = loadOptionalTemplatesFromRequest(request);

    const auto plan = sed::level::planSurfaceScatterBrush(edited, hasTpls ? &templates : nullptr, opts);
    if ( !plan.ok() )
        failCoded(kExitRefusal, "scatterThingsRefused",
            plan.failure ? plan.failure->message : "Surface scatter plan refused");
    if ( !sed::level::applySurfaceScatterBrush(edited, plan) )
        failCoded(kExitRefusal, "scatterThingsApplyFailed", "Surface scatter apply refused");

    const std::string outSha = writeEditedLevelAndHash(doc, edited, inputPath, outputPath);
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("scatter-things"));
    out.set("inputSha256", Json::makeString(doc.inputSha256));
    out.set("placedCount", Json::makeNumber(static_cast<double>(plan.placements.size())));
    out.set("rejectedSlope", Json::makeNumber(static_cast<double>(plan.rejectedSlope)));
    out.set("rejectedEdgeMargin", Json::makeNumber(static_cast<double>(plan.rejectedEdgeMargin)));
    out.set("rejectedOverlap", Json::makeNumber(static_cast<double>(plan.rejectedOverlap)));
    out.set("rejectedContainment", Json::makeNumber(static_cast<double>(plan.rejectedContainment)));
    out.set("output", Json::makeString(pathForDiagnostic(outputPath)));
    out.set("outputSha256", Json::makeString(outSha));
    return out;
}

Json cmdThingAlignSurface(const std::vector<std::string>& args)
{
    if ( args.size() != 3 )
        fail(kExitUsage, "thing-align-surface requires <level> <request.json|-> <new-output>");
    const fs::path inputPath = levelPath(args[0]);
    const Json request = readRequest(args[1]);
    if ( !request.isObject() ) fail(kExitUsage, "thing-align-surface request must be a JSON object");
    checkSchemaVersion(request);
    const fs::path outputPath = levelPath(args[2]);

    const Json* tJson = request.find("things");
    if ( !tJson ) fail(kExitUsage, "thing-align-surface requires 'things' array");
    const auto things = parseInt32Array(*tJson, "thing-align-surface 'things'");

    sed::level::ThingSurfaceAlignTarget target{};
    if ( const Json* m = request.find("mode") )
    {
        if ( m->type != Json::Type::String ) fail(kExitUsage, "thing-align-surface 'mode' must be a string");
        const std::string ms = lower(m->str);
        if ( ms == "move-to-sector-center" || ms == "move2sc" ) target.mode = sed::level::ThingAlignMode::MoveToSectorCenter;
        else if ( ms == "move-to-surface" || ms == "move2sf" ) target.mode = sed::level::ThingAlignMode::MoveToSurface;
        else if ( ms == "rotate-and-move-to-surface" || ms == "rotate2sf" ) target.mode = sed::level::ThingAlignMode::RotateAndMoveToSurface;
        else if ( ms == "rotate-only-to-surface" || ms == "rotateonly" ) target.mode = sed::level::ThingAlignMode::RotateOnlyToSurface;
        else fail(kExitUsage, "unknown thing-align-surface mode '" + m->str + "'");
    }
    if ( const Json* s = request.find("surface") ) target.surface = parseSurfaceRefObject(*s, "'surface'");
    if ( request.find("sectorIndex") ) target.sectorIndex = int32Field(request, "sectorIndex", 0);
    if ( request.find("supportClearance") ) target.supportClearance = numberField(request, "supportClearance", 0);
    if ( const Json* b = request.find("snapToSurfaceCentroid") )
    {
        if ( b->type != Json::Type::Bool ) fail(kExitUsage, "'snapToSurfaceCentroid' must be boolean");
        target.snapToSurfaceCentroid = b->boolean;
    }

    const auto doc = openDocument(inputPath);
    sed::Level edited = doc.level;
    const bool hasTpls = request.find("templateSource") != nullptr;
    sed::assets::Templates templates = loadOptionalTemplatesFromRequest(request);

    const auto res = sed::level::levelAlignThingsToSurfaceOrSector(edited, hasTpls ? &templates : nullptr, things, target);
    if ( !res.ok ) failCoded(kExitRefusal, "thingAlignSurfaceFailed", res.error.empty() ? "Thing align refused" : res.error);

    const std::string outSha = writeEditedLevelAndHash(doc, edited, inputPath, outputPath);
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("thing-align-surface"));
    out.set("inputSha256", Json::makeString(doc.inputSha256));
    out.set("alignedCount", Json::makeNumber(static_cast<double>(res.alignedCount)));
    out.set("output", Json::makeString(pathForDiagnostic(outputPath)));
    out.set("outputSha256", Json::makeString(outSha));
    return out;
}

Json cmdArraySectors(const std::vector<std::string>& args)
{
    if ( args.size() != 3 )
        fail(kExitUsage, "array-sectors requires <level> <request.json|-> <new-output>");
    const fs::path inputPath = levelPath(args[0]);
    const Json request = readRequest(args[1]);
    if ( !request.isObject() ) fail(kExitUsage, "array-sectors request must be a JSON object");
    checkSchemaVersion(request);
    const fs::path outputPath = levelPath(args[2]);

    std::string mode = "linear";
    if ( const Json* m = request.find("mode") )
    {
        if ( m->type != Json::Type::String ) fail(kExitUsage, "array-sectors 'mode' must be a string");
        mode = lower(m->str);
    }
    else if ( const Json* k = request.find("kind") )
    {
        if ( k->type != Json::Type::String ) fail(kExitUsage, "array-sectors 'kind' must be a string");
        mode = lower(k->str);
    }

    const auto doc = openDocument(inputPath);
    sed::Level edited = doc.level;
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("array-sectors"));
    out.set("mode", Json::makeString(mode));
    out.set("inputSha256", Json::makeString(doc.inputSha256));

    if ( mode == "radial-things" || mode == "radialthings" )
    {
        sed::level::OrientedRadialArrayOptions opts{};
        if ( request.find("center") ) opts.center = pointField(request, "center");
        if ( request.find("axis") ) opts.axis = pointField(request, "axis");
        if ( request.find("radius") ) opts.radius = numberField(request, "radius", 0);
        if ( request.find("count") ) opts.count = int32Field(request, "count", 0);
        if ( request.find("startDegrees") ) opts.startDegrees = numberField(request, "startDegrees", 0);
        if ( request.find("sweepDegrees") ) opts.sweepDegrees = numberField(request, "sweepDegrees", 0);
        if ( const Json* om = request.find("orientationMode") )
        {
            if ( om->type != Json::Type::String ) fail(kExitUsage, "'orientationMode' must be a string");
            const std::string os = lower(om->str);
            if ( os == "face-center" || os == "facecenter" ) opts.orientationMode = sed::level::RadialOrientationMode::FaceCenter;
            else if ( os == "face-outward" || os == "faceoutward" ) opts.orientationMode = sed::level::RadialOrientationMode::FaceOutward;
            else if ( os == "tangent" ) opts.orientationMode = sed::level::RadialOrientationMode::Tangent;
            else fail(kExitUsage, "'orientationMode' must be face-center, face-outward, or tangent");
        }
        if ( request.find("localPyrOffset") ) opts.localPyrOffset = pointField(request, "localPyrOffset");
        opts.templateName = requiredString(request, "templateName", "array-sectors radial-things");
        if ( const Json* np = request.find("namePrefix"); np && np->type == Json::Type::String && !np->str.empty() )
            opts.namePrefix = np->str;
        if ( request.find("layer") ) opts.layer = int32Field(request, "layer", 0);
        if ( request.find("explicitSector") ) opts.explicitSector = int32Field(request, "explicitSector", 0);

        const auto prepared = sed::level::prepareOrientedRadialThingArray(edited, opts);
        if ( !prepared.ok() )
            failCoded(kExitRefusal, "radialThingArrayRefused", prepared.failure ? prepared.failure->message : "Radial Thing array refused");
        if ( !prepared.apply(edited) )
            failCoded(kExitRefusal, "radialThingArrayApplyFailed", "Radial Thing array apply refused");
        const std::string outSha = writeEditedLevelAndHash(doc, edited, inputPath, outputPath);
        out.set("createdThingCount", Json::makeNumber(static_cast<double>(prepared.positions.size())));
        out.set("output", Json::makeString(pathForDiagnostic(outputPath)));
        out.set("outputSha256", Json::makeString(outSha));
        return out;
    }

    const Json* secJson = request.find("sectors");
    if ( !secJson ) fail(kExitUsage, "array-sectors requires 'sectors' array");
    const auto sectors = parseInt32Array(*secJson, "array-sectors 'sectors'");
    sed::level::SectorArrayOptions opts{};
    if ( mode == "linear" ) opts.kind = sed::level::SectorArrayKind::Linear;
    else if ( mode == "grid" ) opts.kind = sed::level::SectorArrayKind::Grid;
    else if ( mode == "radial" ) opts.kind = sed::level::SectorArrayKind::Radial;
    else fail(kExitUsage, "array-sectors 'mode' must be linear, grid, radial, or radial-things");

    if ( request.find("count") ) opts.count = int32Field(request, "count", 0);
    if ( request.find("step") ) opts.step = pointField(request, "step");
    if ( request.find("countU") ) opts.countU = int32Field(request, "countU", 0);
    if ( request.find("countV") ) opts.countV = int32Field(request, "countV", 0);
    if ( request.find("stepU") ) opts.stepU = pointField(request, "stepU");
    if ( request.find("stepV") ) opts.stepV = pointField(request, "stepV");
    if ( request.find("radialOrigin") ) opts.radialOrigin = pointField(request, "radialOrigin");
    if ( request.find("radialAxis") ) opts.radialAxis = pointField(request, "radialAxis");
    if ( request.find("sweepDegrees") ) opts.sweepDegrees = numberField(request, "sweepDegrees", 0);
    auto optBool = [&](const char* key, bool& dst) {
        if ( const Json* v = request.find(key) )
        {
            if ( v->type != Json::Type::Bool ) fail(kExitUsage, std::string("array-sectors '") + key + "' must be boolean");
            dst = v->boolean;
        }
    };
    optBool("cloneInteriorThings", opts.cloneInteriorThings);
    optBool("cloneInteriorLights", opts.cloneInteriorLights);
    optBool("autoAdjoinCoincidentPortals", opts.autoAdjoinCoincidentPortals);
    optBool("refuseIfCogBound", opts.refuseIfCogBound);

    const auto res = sed::level::levelBuildSectorPatternArray(edited, sectors, opts);
    if ( !res.ok ) failCoded(kExitRefusal, "arraySectorsFailed", res.error.empty() ? "Sector array refused" : res.error);

    const std::string outSha = writeEditedLevelAndHash(doc, edited, inputPath, outputPath);
    out.set("createdSectorCount", Json::makeNumber(static_cast<double>(res.createdSectors.size())));
    out.set("createdThingCount", Json::makeNumber(static_cast<double>(res.createdThings.size())));
    out.set("createdLightCount", Json::makeNumber(static_cast<double>(res.createdLights.size())));
    out.set("interCopyAdjoinsCreated", Json::makeNumber(static_cast<double>(res.interCopyAdjoinsCreated)));
    out.set("output", Json::makeString(pathForDiagnostic(outputPath)));
    out.set("outputSha256", Json::makeString(outSha));
    return out;
}

Json cmdParitySectorOp(const std::vector<std::string>& args)
{
    if ( args.size() != 3 )
        fail(kExitUsage, "parity-sector-op requires <level> <request.json|-> <new-output>");
    const fs::path inputPath = levelPath(args[0]);
    const Json request = readRequest(args[1]);
    if ( !request.isObject() ) fail(kExitUsage, "parity-sector-op request must be a JSON object");
    checkSchemaVersion(request);
    const fs::path outputPath = levelPath(args[2]);

    const std::string op = lower(requiredString(request, "op", "parity-sector-op"));
    const auto doc = openDocument(inputPath);
    sed::Level edited = doc.level;
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("parity-sector-op"));
    out.set("op", Json::makeString(op));
    out.set("inputSha256", Json::makeString(doc.inputSha256));

    if ( op == "add-cone" || op == "addcone" )
    {
        sed::level::ConeSectorOptions opts{};
        if ( request.find("baseCenter") ) opts.baseCenter = pointField(request, "baseCenter");
        if ( request.find("axisDir") ) opts.axisDir = pointField(request, "axisDir");
        if ( request.find("baseRadius") ) opts.baseRadius = numberField(request, "baseRadius", 0);
        if ( request.find("topRadius") ) opts.topRadius = numberField(request, "topRadius", 0);
        if ( request.find("height") ) opts.height = numberField(request, "height", 0);
        if ( request.find("sides") ) opts.sides = int32Field(request, "sides", 0);
        if ( const Json* m = request.find("material"); m && m->type == Json::Type::String && !m->str.empty() ) opts.material = m->str;
        if ( request.find("layer") ) opts.layer = int32Field(request, "layer", 0);
        const auto res = sed::level::levelBuildConeSector(edited, opts);
        if ( !res ) failCoded(kExitRefusal, "addConeFailed", res.error());
        out.set("createdSector", Json::makeNumber(static_cast<double>(*res)));
    }
    else if ( op == "add-sphere" || op == "addsphere" )
    {
        sed::level::SphereSectorOptions opts{};
        if ( request.find("center") ) opts.center = pointField(request, "center");
        if ( request.find("axisDir") ) opts.axisDir = pointField(request, "axisDir");
        if ( request.find("radius") ) opts.radius = numberField(request, "radius", 0);
        if ( request.find("slices") ) opts.slices = int32Field(request, "slices", 0);
        if ( request.find("stacks") ) opts.stacks = int32Field(request, "stacks", 0);
        if ( const Json* m = request.find("material"); m && m->type == Json::Type::String && !m->str.empty() ) opts.material = m->str;
        if ( request.find("layer") ) opts.layer = int32Field(request, "layer", 0);
        const auto res = sed::level::levelBuildSphereSector(edited, opts);
        if ( !res ) failCoded(kExitRefusal, "addSphereFailed", res.error());
        out.set("createdSector", Json::makeNumber(static_cast<double>(*res)));
    }
    else if ( op == "sector-from-points" || op == "sectorfrompoints" )
    {
        const Json* ptsJson = request.find("points");
        if ( !ptsJson || ptsJson->type != Json::Type::Array || ptsJson->array.size() < 4 )
            fail(kExitUsage, "sector-from-points requires 'points' array with >= 4 3D points");
        std::vector<sed::TVector> points;
        points.reserve(ptsJson->array.size());
        for ( const Json& p : ptsJson->array )
        {
            if ( p.type != Json::Type::Array || p.array.size() != 3
                || p.array[0].type != Json::Type::Number || p.array[1].type != Json::Type::Number || p.array[2].type != Json::Type::Number )
                fail(kExitUsage, "'points' entries must be [x, y, z] arrays");
            points.push_back(sed::TVector{ p.array[0].number, p.array[1].number, p.array[2].number });
        }
        const double tol = request.find("coplanarMergeTol") ? numberField(request, "coplanarMergeTol", 0) : 1e-4;
        const auto res = sed::level::levelBuildSectorFromPointCloud(edited, points, tol);
        if ( !res ) failCoded(kExitRefusal, "sectorFromPointsFailed", res.error());
        out.set("createdSector", Json::makeNumber(static_cast<double>(*res)));
    }
    else if ( op == "dissolve-vertex" || op == "dissolvevertex" )
    {
        const std::int32_t sector = int32Field(request, "sector", 0);
        const std::int32_t vertex = int32Field(request, "vertex", 0);
        sed::level::VertexDeleteOptions opts{};
        if ( const Json* f = request.find("force") )
        {
            if ( f->type != Json::Type::Bool ) fail(kExitUsage, "'force' must be boolean");
            opts.force = f->boolean;
        }
        if ( request.find("coplanarMergeTol") ) opts.coplanarMergeTol = numberField(request, "coplanarMergeTol", 0);
        const auto res = sed::level::levelDeleteSectorVertex(edited, sector, vertex, opts);
        if ( !res ) failCoded(kExitRefusal, "dissolveVertexFailed", res.error());
        out.set("sectorIndex", Json::makeNumber(static_cast<double>(res->sectorIndex)));
        out.set("verticesRemaining", Json::makeNumber(static_cast<double>(res->verticesRemaining)));
        out.set("surfacesRemaining", Json::makeNumber(static_cast<double>(res->surfacesRemaining)));
        out.set("wasRedundantCollinear", Json::makeBool(res->wasRedundantCollinear));
    }
    else if ( op == "delete-surface-merge" || op == "deletesurfacemerge" )
    {
        sed::SurfaceRef target{};
        if ( const Json* t = request.find("target") ) target = parseSurfaceRefObject(*t, "'target'");
        else target = sed::SurfaceRef{ int32Field(request, "sector", 0), int32Field(request, "surface", 0) };
        bool force = false;
        if ( const Json* f = request.find("force") )
        {
            if ( f->type != Json::Type::Bool ) fail(kExitUsage, "'force' must be boolean");
            force = f->boolean;
        }
        const auto res = sed::level::levelDeleteSurfaceAndMerge(edited, target, force);
        if ( !res ) failCoded(kExitRefusal, "deleteSurfaceMergeFailed", res.error());
        out.set("survivingSector", Json::makeNumber(static_cast<double>(res->survivingSector)));
        out.set("mergedAdjoinedSector", Json::makeBool(res->mergedAdjoinedSector));
        out.set("mergedCoplanarNeighbor", Json::makeBool(res->mergedCoplanarNeighbor));
        out.set("dissolvedBoundingPlane", Json::makeBool(res->dissolvedBoundingPlane));
        out.set("surfacesRemaining", Json::makeNumber(static_cast<double>(res->surfacesRemaining)));
    }
    else
    {
        fail(kExitUsage, "parity-sector-op 'op' must be add-cone, add-sphere, sector-from-points, dissolve-vertex, or delete-surface-merge");
    }

    const std::string outSha = writeEditedLevelAndHash(doc, edited, inputPath, outputPath);
    out.set("output", Json::makeString(pathForDiagnostic(outputPath)));
    out.set("outputSha256", Json::makeString(outSha));
    return out;
}

Json cmdMergeStaticThings(const std::vector<std::string>& args)
{
    if ( args.size() < 2 || args.size() > 3 )
        fail(kExitUsage, "merge-static-things requires <level> <request.json|-> [new-output]");
    const fs::path inputPath = levelPath(args[0]);
    const Json request = readRequest(args[1]);
    if ( !request.isObject() ) fail(kExitUsage, "merge-static-things request must be a JSON object");
    checkSchemaVersion(request);

    sed::level::StaticThingMergeOptions opts{};
    if ( const Json* ex = request.find("explicitCandidateThings") )
        opts.explicitCandidateThings = parseInt32Array(*ex, "'explicitCandidateThings'");
    if ( request.find("maxClusterRadius") ) opts.maxClusterRadius = numberField(request, "maxClusterRadius", 0);
    if ( request.find("maxVisualMembersPerCluster") )
        opts.maxVisualMembersPerCluster = static_cast<std::size_t>(std::max<std::int32_t>(1, int32Field(request, "maxVisualMembersPerCluster", 0)));
    if ( const Json* np = request.find("namePrefix"); np && np->type == Json::Type::String && !np->str.empty() )
        opts.namePrefix = np->str;
    if ( const Json* cl = request.find("clampRetailWorldThingsHeader") )
    {
        if ( cl->type != Json::Type::Bool ) fail(kExitUsage, "'clampRetailWorldThingsHeader' must be boolean");
        opts.clampRetailWorldThingsHeader = cl->boolean;
    }

    const auto doc = openDocument(inputPath);
    sed::Level edited = doc.level;
    sed::assets::Templates templates = loadOptionalTemplatesFromRequest(request);
    bool hasLocator = false;
    sed::assets::ResourceLocator locator = buildOptionalResourceLocator(request, hasLocator, doc.level.kind);

    const auto plan = sed::level::planStaticWorldThingMerge(edited, templates, locator, opts);
    if ( !plan.ok )
        failCoded(kExitRefusal, plan.errorCode.empty() ? "mergeStaticThingsFailed" : plan.errorCode,
            plan.error.empty() ? "Static Thing merge plan refused" : plan.error);

    bool doApply = (args.size() == 3);
    if ( const Json* a = request.find("apply") )
    {
        if ( a->type != Json::Type::Bool ) fail(kExitUsage, "'apply' must be boolean");
        doApply = a->boolean;
    }

    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("merge-static-things"));
    out.set("applied", Json::makeBool(doApply));
    out.set("inputSha256", Json::makeString(doc.inputSha256));
    out.set("originalThingCount", Json::makeNumber(static_cast<double>(plan.originalThingCount)));
    out.set("projectedThingCount", Json::makeNumber(static_cast<double>(plan.projectedThingCount)));
    out.set("mergedInputThingCount", Json::makeNumber(static_cast<double>(plan.mergedInputThingCount)));
    out.set("clusterCount", Json::makeNumber(static_cast<double>(plan.clusters.size())));
    Json warningsJson = Json::makeArray();
    for ( const auto& w : plan.warnings ) warningsJson.array.push_back(Json::makeString(w));
    out.set("warnings", std::move(warningsJson));

    if ( doApply )
    {
        if ( args.size() != 3 ) fail(kExitUsage, "merge-static-things apply requires <new-output>");
        const fs::path outputPath = levelPath(args[2]);
        fs::path modelOutDir = outputPath.parent_path() / "3do";
        if ( const Json* md = request.find("modelOutDir") )
        {
            if ( md->type != Json::Type::String || md->str.empty() )
                fail(kExitUsage, "'modelOutDir' must be a non-empty path string");
            modelOutDir = fs::path(md->str);
        }
        std::error_code ec;
        fs::create_directories(modelOutDir, ec);
        const auto receipt = sed::level::applyStaticWorldThingMerge(
            edited, templates, plan, modelOutDir, hasLocator ? &locator : nullptr);
        if ( !receipt.ok )
            failCoded(kExitRefusal, receipt.errorCode.empty() ? "mergeStaticThingsApplyFailed" : receipt.errorCode,
                receipt.error.empty() ? "Static Thing merge apply refused" : receipt.error);
        const std::string outSha = writeEditedLevelAndHash(doc, edited, inputPath, outputPath);
        out.set("afterThingCount", Json::makeNumber(static_cast<double>(receipt.afterThingCount)));
        out.set("clustersCreated", Json::makeNumber(static_cast<double>(receipt.clustersCreated)));
        out.set("cogThingSlotsRemapped", Json::makeNumber(static_cast<double>(receipt.cogThingSlotsRemapped)));
        Json written = Json::makeArray();
        for ( const auto& p : receipt.writtenModelFiles ) written.array.push_back(Json::makeString(pathForDiagnostic(p)));
        out.set("writtenModelFiles", std::move(written));
        out.set("output", Json::makeString(pathForDiagnostic(outputPath)));
        out.set("outputSha256", Json::makeString(outSha));
    }
    return out;
}

Json cmdAuditRuntimeHeadroom(const std::vector<std::string>& args)
{
    if ( args.size() < 1 || args.size() > 3 )
        fail(kExitUsage, "audit-runtime-headroom requires <level> [request.json|-] [new-output]");
    const fs::path inputPath = levelPath(args[0]);
    Json request = Json::makeObject();
    fs::path outputPath{};
    if ( args.size() >= 2 )
    {
        request = readRequest(args[1]);
        if ( !request.isObject() ) fail(kExitUsage, "audit-runtime-headroom request must be a JSON object");
        checkSchemaVersion(request);
    }
    if ( args.size() == 3 ) outputPath = levelPath(args[2]);

    sed::level::RuntimeHeadroomOptions opts{};
    if ( const Json* rp = request.find("retailProfile") )
    {
        if ( rp->type != Json::Type::Bool ) fail(kExitUsage, "'retailProfile' must be boolean");
        opts.retailProfile = rp->boolean;
    }
    if ( request.find("maxRetailSlots") ) opts.maxRetailSlots = static_cast<std::uint32_t>(std::max<std::int32_t>(1, int32Field(request, "maxRetailSlots", 0)));
    if ( request.find("minDynamicHeadroom") ) opts.minDynamicHeadroom = static_cast<std::size_t>(std::max<std::int32_t>(0, int32Field(request, "minDynamicHeadroom", 0)));

    const auto doc = openDocument(inputPath);
    if ( const Json* ep = request.find("engineProfile") )
    {
        opts.engineProfile = parseEngineProfileField(*ep, doc.level.kind, "audit-runtime-headroom");
    }
    sed::Level edited = doc.level;
    const bool hasTpls = request.find("templateSource") != nullptr;
    sed::assets::Templates templates = loadOptionalTemplatesFromRequest(request);
    bool hasLocator = false;
    sed::assets::ResourceLocator locator = buildOptionalResourceLocator(request, hasLocator, doc.level.kind);
    opts.resources = hasLocator ? &locator : nullptr;

    bool clamped = false;
    if ( const Json* cb = request.find("clampBuffer"); cb && cb->type == Json::Type::Bool && cb->boolean )
    {
        if ( outputPath.empty() ) fail(kExitUsage, "audit-runtime-headroom clampBuffer=true requires <new-output>");
        clamped = sed::level::levelClampRetailWorldThingsBuffer(edited, opts.maxRetailSlots);
        if ( !clamped ) failCoded(kExitRefusal, "clampBufferFailed", "Placed Things already exceed maxRetailSlots");
    }

    const auto report = sed::level::auditRuntimeThingAndPoolHeadroom(edited, hasTpls ? &templates : nullptr, opts);

    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("audit-runtime-headroom"));
    out.set("inputSha256", Json::makeString(doc.inputSha256));
    out.set("engineProfile", Json::makeString(std::string(sed::level::engineProfileName(report.effectiveEngineProfile))));
    out.set("profileThingSlotLimit", Json::makeNumber(static_cast<double>(report.profileThingSlotLimit)));
    out.set("placedThingCount", Json::makeNumber(static_cast<double>(report.placedThingCount)));
    out.set("exportedWorldThingsHeader", Json::makeNumber(static_cast<double>(report.exportedWorldThingsHeader)));
    out.set("activeEasy", Json::makeNumber(static_cast<double>(report.activeEasy)));
    out.set("activeMedium", Json::makeNumber(static_cast<double>(report.activeMedium)));
    out.set("activeHard", Json::makeNumber(static_cast<double>(report.activeHard)));
    out.set("activeMultiplayer", Json::makeNumber(static_cast<double>(report.activeMultiplayer)));
    out.set("maxActiveThings", Json::makeNumber(static_cast<double>(report.maxActiveThings)));
    out.set("effectiveDynamicHeadroom", Json::makeNumber(static_cast<double>(report.effectiveDynamicHeadroom)));
    out.set("cogDynamicSpawnerCalls", Json::makeNumber(static_cast<double>(report.cogDynamicSpawnerCalls)));
    out.set("hasErrors", Json::makeBool(report.hasErrors()));
    out.set("bufferClamped", Json::makeBool(clamped));
    Json findings = Json::makeArray();
    for ( const auto& f : report.findings )
    {
        Json row = Json::makeObject();
        row.set("severity", Json::makeString(
            f.severity == sed::level::HeadroomFindingSeverity::Error ? "error"
            : f.severity == sed::level::HeadroomFindingSeverity::Warning ? "warning" : "info"));
        row.set("code", Json::makeString(f.code));
        row.set("message", Json::makeString(f.message));
        if ( !f.templateName.empty() ) row.set("templateName", Json::makeString(f.templateName));
        if ( !f.fieldName.empty() ) row.set("fieldName", Json::makeString(f.fieldName));
        findings.array.push_back(std::move(row));
    }
    out.set("findings", std::move(findings));

    if ( clamped )
    {
        const std::string outSha = writeEditedLevelAndHash(doc, edited, inputPath, outputPath);
        out.set("output", Json::makeString(pathForDiagnostic(outputPath)));
        out.set("outputSha256", Json::makeString(outSha));
    }
    return out;
}

Json cmdPrepareDynamicRgb(const std::vector<std::string>& args)
{
    if ( args.size() != 3 )
        fail(kExitUsage, "prepare-dynamic-rgb requires <level> <request.json|-> <new-output>");
    const fs::path inputPath = levelPath(args[0]);
    const Json request = readRequest(args[1]);
    if ( !request.isObject() ) fail(kExitUsage, "prepare-dynamic-rgb request must be a JSON object");
    checkSchemaVersion(request);
    const fs::path outputPath = levelPath(args[2]);

    const Json* sJson = request.find("surfaces");
    if ( !sJson ) fail(kExitUsage, "prepare-dynamic-rgb requires 'surfaces' array");
    const auto surfaces = parseSurfaceRefArray(*sJson, "prepare-dynamic-rgb 'surfaces'");
    const float greenDelta = request.find("greenDelta")
        ? static_cast<float>(numberField(request, "greenDelta", 0))
        : (1.0f / 4096.0f);

    const auto doc = openDocument(inputPath);
    sed::Level edited = doc.level;
    const auto res = sed::level::levelPrepareSurfacesForDynamicRgb(edited, surfaces, greenDelta);
    if ( !res.ok )
        failCoded(kExitRefusal, res.errorCode.empty() ? "prepareDynamicRgbFailed" : res.errorCode,
            res.error.empty() ? "Dynamic RGB preparation refused" : res.error);

    const std::string outSha = writeEditedLevelAndHash(doc, edited, inputPath, outputPath);
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("prepare-dynamic-rgb"));
    out.set("inputSha256", Json::makeString(doc.inputSha256));
    out.set("selectedCount", Json::makeNumber(static_cast<double>(res.selectedCount)));
    out.set("alreadyReadyCount", Json::makeNumber(static_cast<double>(res.alreadyReadyCount)));
    out.set("preparedCount", Json::makeNumber(static_cast<double>(res.preparedCount)));
    out.set("skippedModeCount", Json::makeNumber(static_cast<double>(res.skippedModeCount)));
    out.set("output", Json::makeString(pathForDiagnostic(outputPath)));
    out.set("outputSha256", Json::makeString(outSha));
    return out;
}

Json cmdCompileLightingStates(const std::vector<std::string>& args)
{
    if ( args.size() < 1 || args.size() > 2 )
        fail(kExitUsage, "compile-lighting-states requires <request.json|-> [asset-output-dir]");
    const Json request = readRequest(args[0]);
    if ( !request.isObject() ) fail(kExitUsage, "compile-lighting-states request must be a JSON object");
    checkSchemaVersion(request);

    const Json* statesJson = request.find("states");
    if ( !statesJson || statesJson->type != Json::Type::Array || statesJson->array.size() < 2 )
        fail(kExitUsage, "compile-lighting-states requires 'states' array with >= 2 state entries");

    std::vector<OpenedDocument> openedDocs;
    openedDocs.reserve(statesJson->array.size());
    std::vector<sed::level::NamedLightingState> namedStates;
    namedStates.reserve(statesJson->array.size());
    for ( const Json& st : statesJson->array )
    {
        if ( !st.isObject() ) fail(kExitUsage, "state entries must be objects");
        const std::string name = requiredString(st, "name", "lighting state");
        const std::string pathStr = requiredString(st, "levelPath", "lighting state");
        openedDocs.push_back(openDocument(levelPath(pathStr)));
        sed::level::NamedLightingState ns{};
        ns.name = name;
        if ( const Json* wc = st.find("wallCels") )
        {
            if ( wc->type != Json::Type::Array ) fail(kExitUsage, "'wallCels' must be an array");
            for ( const Json& entry : wc->array )
            {
                if ( !entry.isObject() ) fail(kExitUsage, "wallCels entries must be objects");
                sed::level::SurfaceCelOverride ov{};
                ov.surface = parseSurfaceRefObject(entry, "wallCels entry");
                ov.cel = int32Field(entry, "cel", 0);
                ns.wallCels.push_back(ov);
            }
        }
        namedStates.push_back(std::move(ns));
    }
    for ( std::size_t i = 0; i < namedStates.size(); ++i )
        namedStates[i].level = &openedDocs[i].level;

    sed::level::FiniteLightingCompileOptions opts{};
    if ( request.find("maxSymbolsPerCog") ) opts.maxSymbolsPerCog = static_cast<std::size_t>(std::max<std::int32_t>(16, int32Field(request, "maxSymbolsPerCog", 0)));
    if ( request.find("defaultTransitionSeconds") ) opts.defaultTransitionSeconds = numberField(request, "defaultTransitionSeconds", 0);
    if ( request.find("pulseIntervalSeconds") ) opts.pulseIntervalSeconds = numberField(request, "pulseIntervalSeconds", 0);
    if ( const Json* p = request.find("cogNamePrefix"); p && p->type == Json::Type::String && !p->str.empty() )
        opts.cogNamePrefix = p->str;
    if ( const Json* sw = request.find("triggerSwitchSurface") )
        opts.triggerSwitchSurface = parseSurfaceRefObject(*sw, "'triggerSwitchSurface'");
    if ( request.find("triggerSector") ) opts.triggerSector = int32Field(request, "triggerSector", 0);
    if ( const Json* iv = request.find("includeVertexColors") )
    {
        if ( iv->type != Json::Type::Bool ) fail(kExitUsage, "'includeVertexColors' must be boolean");
        opts.includeVertexColors = iv->boolean;
    }

    const auto compiled = sed::level::compileFiniteLightingStates(namedStates, opts);
    if ( !compiled.ok )
        failCoded(kExitRefusal, compiled.errorCode.empty() ? "compileLightingStatesFailed" : compiled.errorCode,
            compiled.error.empty() ? "Lighting state compilation refused" : compiled.error);

    fs::path outDir{};
    if ( args.size() == 2 ) outDir = fs::path(args[1]);
    else if ( const Json* d = request.find("assetOutputDir"); d && d->type == Json::Type::String && !d->str.empty() )
        outDir = fs::path(d->str);

    Json writtenAssets = Json::makeArray();
    Json cogsJson = Json::makeArray();
    if ( !outDir.empty() )
    {
        std::error_code ec;
        fs::create_directories(outDir, ec);
    }
    for ( const auto& c : compiled.cogs )
    {
        Json row = Json::makeObject();
        row.set("fileName", Json::makeString(c.fileName));
        row.set("isMaster", Json::makeBool(c.isMaster));
        row.set("symbolCount", Json::makeNumber(static_cast<double>(c.symbolCount)));
        row.set("sourceText", Json::makeString(c.sourceText));
        cogsJson.array.push_back(std::move(row));
        if ( !outDir.empty() )
        {
            const fs::path dst = outDir / c.fileName;
            checkNewOutputTarget(dst, dst, false);
            writeNewFileAtomic(dst, c.sourceText);
            writtenAssets.array.push_back(Json::makeString(pathForDiagnostic(dst)));
        }
    }

    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("compile-lighting-states"));
    out.set("stateCount", Json::makeNumber(static_cast<double>(compiled.stateCount)));
    out.set("sectorLightTargets", Json::makeNumber(static_cast<double>(compiled.sectorLightTargets)));
    out.set("surfaceLightTargets", Json::makeNumber(static_cast<double>(compiled.surfaceLightTargets)));
    out.set("wallCelTargets", Json::makeNumber(static_cast<double>(compiled.wallCelTargets)));
    out.set("vertexColorTargets", Json::makeNumber(static_cast<double>(compiled.vertexColorTargets)));
    out.set("cogCount", Json::makeNumber(static_cast<double>(compiled.cogs.size())));
    out.set("cogs", std::move(cogsJson));
    out.set("writtenAssets", std::move(writtenAssets));
    return out;
}

Json cmdMissionScriptAssistant(const std::vector<std::string>& args)
{
    if ( args.size() != 3 )
        fail(kExitUsage, "mission-script-assistant requires <level> <request.json|-> <new-output>");
    const fs::path inputPath = levelPath(args[0]);
    const Json request = readRequest(args[1]);
    if ( !request.isObject() ) fail(kExitUsage, "mission-script-assistant request must be a JSON object");
    checkSchemaVersion(request);
    const fs::path outputPath = levelPath(args[2]);

    const std::string op = lower(requiredString(request, "op", "mission-script-assistant"));
    const auto doc = openDocument(inputPath);
    sed::Level edited = doc.level;
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("mission-script-assistant"));
    out.set("op", Json::makeString(op));
    out.set("inputSha256", Json::makeString(doc.inputSha256));
    Json writtenAssets = Json::makeArray();

    auto loadUni = [&]() -> sed::assets::StringTableFile {
        if ( const Json* up = request.find("uniInputPath"); up && up->type == Json::Type::String && !up->str.empty() )
            return sed::assets::loadFromStringTableUni(fs::path(up->str), sed::assets::UniProfile::classic);
        return sed::assets::StringTableFile{};
    };
    auto maybeSaveUni = [&](const sed::assets::StringTableFile& uni) {
        if ( const Json* uo = request.find("uniOutputPath"); uo && uo->type == Json::Type::String && !uo->str.empty() )
        {
            const std::string text = sed::assets::saveToStringTableUniText(uni, sed::assets::UniProfile::classic);
            const fs::path dst(uo->str);
            checkNewOutputTarget(dst, dst, false);
            writeNewFileAtomic(dst, text);
            writtenAssets.array.push_back(Json::makeString(pathForDiagnostic(dst)));
        }
    };

    if ( op == "goals-uni" || op == "goalsuni" )
    {
        sed::level::MissionGoalsRequest req{};
        if ( request.find("goalBase") ) req.goalBase = int32Field(request, "goalBase", 0);
        if ( const Json* es = request.find("exitSurface") ) req.exitSurface = parseSurfaceRefObject(*es, "'exitSurface'");
        if ( const Json* b = request.find("endWhenMandatoryDone") )
        {
            if ( b->type != Json::Type::Bool ) fail(kExitUsage, "'endWhenMandatoryDone' must be boolean");
            req.endWhenMandatoryDone = b->boolean;
        }
        if ( const Json* s = request.find("scriptFileName"); s && s->type == Json::Type::String && !s->str.empty() )
            req.scriptFileName = s->str;
        if ( const Json* s = request.find("accomplishSound"); s && s->type == Json::Type::String && !s->str.empty() )
            req.accomplishSound = s->str;
        const Json* gJson = request.find("goals");
        if ( !gJson || gJson->type != Json::Type::Array || gJson->array.empty() )
            fail(kExitUsage, "goals-uni requires non-empty 'goals' array");
        for ( const Json& g : gJson->array )
        {
            if ( !g.isObject() ) fail(kExitUsage, "goal entries must be objects");
            sed::level::MissionGoalSpec spec{};
            spec.text = requiredString(g, "text", "goal");
            if ( const Json* tk = g.find("triggerKind"); tk && tk->type == Json::Type::String )
            {
                const std::string ks = lower(tk->str);
                if ( ks == "reach-sector" || ks == "reachsector" ) spec.triggerKind = sed::level::MissionGoalTriggerKind::ReachSector;
                else if ( ks == "activate-thing" || ks == "activatething" ) spec.triggerKind = sed::level::MissionGoalTriggerKind::ActivateThing;
                else if ( ks == "activate-surface" || ks == "activatesurface" ) spec.triggerKind = sed::level::MissionGoalTriggerKind::ActivateSurface;
                else if ( ks == "kill-actors" || ks == "killactors" ) spec.triggerKind = sed::level::MissionGoalTriggerKind::KillActors;
                else if ( ks == "pickup-item" || ks == "pickupitem" ) spec.triggerKind = sed::level::MissionGoalTriggerKind::PickupItem;
                else fail(kExitUsage, "unknown goal triggerKind '" + tk->str + "'");
            }
            if ( g.find("targetIndex") ) spec.targetIndex = int32Field(g, "targetIndex", 0);
            if ( const Json* ts = g.find("targetSurface") ) spec.targetSurface = parseSurfaceRefObject(*ts, "'targetSurface'");
            if ( const Json* at = g.find("actorTargets") ) spec.actorTargets = parseInt32Array(*at, "'actorTargets'");
            if ( g.find("prerequisiteGoalMask") ) spec.prerequisiteGoalMask = static_cast<std::uint32_t>(std::max<std::int32_t>(0, int32Field(g, "prerequisiteGoalMask", 0)));
            if ( g.find("initialFlags") ) spec.initialFlags = static_cast<std::uint32_t>(std::max<std::int32_t>(0, int32Field(g, "initialFlags", 0)));
            if ( const Json* sc = g.find("secret"); sc && sc->type == Json::Type::Bool ) spec.secret = sc->boolean;
            req.goals.push_back(std::move(spec));
        }
        auto uni = loadUni();
        const auto rec = sed::level::authorMissionGoalsWithStrings(edited, uni, req);
        if ( !rec.ok ) failCoded(kExitRefusal, rec.errorCode.empty() ? "missionGoalsFailed" : rec.errorCode, rec.error);
        maybeWriteAssistantCog(request, rec.scriptFileName, rec.scriptSource, writtenAssets);
        maybeSaveUni(uni);
        out.set("cogIndex", Json::makeNumber(static_cast<double>(rec.cogIndex)));
        out.set("mandatoryGoalMask", Json::makeNumber(static_cast<double>(rec.mandatoryGoalMask)));
        out.set("scriptFileName", Json::makeString(rec.scriptFileName));
        out.set("scriptSource", Json::makeString(rec.scriptSource));
        Json keys = Json::makeArray();
        for ( const auto& k : rec.upsertedUniKeys ) keys.array.push_back(Json::makeString(k));
        out.set("upsertedUniKeys", std::move(keys));
    }
    else if ( op == "actor-patrol" || op == "actorpatrol" )
    {
        sed::level::ActorPatrolRequest req{};
        req.actorThing = int32Field(request, "actorThing", 0);
        const Json* wJson = request.find("waypoints");
        if ( !wJson || wJson->type != Json::Type::Array || wJson->array.size() < 2 )
            fail(kExitUsage, "actor-patrol requires 'waypoints' array with >= 2 entries");
        for ( const Json& w : wJson->array )
        {
            if ( !w.isObject() ) fail(kExitUsage, "waypoint entries must be objects");
            sed::level::PatrolWaypointNode node{};
            node.ghostThing = int32Field(w, "ghostThing", 0);
            if ( w.find("dwellSeconds") ) node.dwellSeconds = numberField(w, "dwellSeconds", 0);
            req.waypoints.push_back(node);
        }
        if ( const Json* m = request.find("mode"); m && m->type == Json::Type::String )
        {
            const std::string ms = lower(m->str);
            if ( ms == "loop" ) req.mode = sed::level::PatrolRouteMode::Loop;
            else if ( ms == "ping-pong" || ms == "pingpong" ) req.mode = sed::level::PatrolRouteMode::PingPong;
            else if ( ms == "one-shot" || ms == "oneshot" ) req.mode = sed::level::PatrolRouteMode::OneShot;
            else fail(kExitUsage, "actor-patrol 'mode' must be loop, ping-pong, or one-shot");
        }
        if ( request.find("moveSpeed") ) req.moveSpeed = numberField(request, "moveSpeed", 0);
        if ( request.find("arrivalRadius") ) req.arrivalRadius = numberField(request, "arrivalRadius", 0);
        if ( request.find("resumeAfterCombatSeconds") ) req.resumeAfterCombatSeconds = numberField(request, "resumeAfterCombatSeconds", 0);
        if ( const Json* s = request.find("scriptFileName"); s && s->type == Json::Type::String && !s->str.empty() )
            req.scriptFileName = s->str;

        const bool hasTpls = request.find("templateSource") != nullptr;
        sed::assets::Templates templates = loadOptionalTemplatesFromRequest(request);
        sed::level::PatrolScriptOutput scriptOut{};
        const auto res = sed::level::levelActorPatrolAssistant(edited, hasTpls ? &templates : nullptr, req, &scriptOut);
        if ( !res.ok() ) failCoded(kExitRefusal, "actorPatrolFailed", res.failure ? res.failure->message : "Actor patrol refused");
        maybeWriteAssistantCog(request, scriptOut.scriptFileName, scriptOut.scriptSource, writtenAssets);
        out.set("cogIndex", Json::makeNumber(static_cast<double>(res.cog)));
        out.set("scriptFileName", Json::makeString(scriptOut.scriptFileName));
        out.set("scriptSource", Json::makeString(scriptOut.scriptSource));
    }
    else if ( op == "timeline-cutscene" || op == "timelinecutscene" )
    {
        sed::level::TimelineCutsceneRequest req{};
        const Json* shJson = request.find("shots");
        if ( !shJson || shJson->type != Json::Type::Array || shJson->array.empty() )
            fail(kExitUsage, "timeline-cutscene requires non-empty 'shots' array");
        for ( const Json& sh : shJson->array )
        {
            if ( !sh.isObject() ) fail(kExitUsage, "shot entries must be objects");
            sed::level::CutsceneShot shot{};
            shot.cameraThing = int32Field(sh, "cameraThing", 0);
            if ( sh.find("focusThing") ) shot.focusThing = int32Field(sh, "focusThing", 0);
            if ( sh.find("startFrame") ) shot.startFrame = int32Field(sh, "startFrame", 0);
            if ( sh.find("endFrame") ) shot.endFrame = int32Field(sh, "endFrame", 0);
            if ( sh.find("duration") ) shot.duration = numberField(sh, "duration", 0);
            if ( sh.find("fov") ) shot.fov = numberField(sh, "fov", 0);
            req.shots.push_back(shot);
        }
        if ( const Json* kc = request.find("keyCues"); kc && kc->type == Json::Type::Array )
            for ( const Json& c : kc->array )
            {
                sed::level::ActorKeyCue cue{};
                cue.time = numberField(c, "time", 0);
                cue.actorThing = int32Field(c, "actorThing", 0);
                cue.keyName = requiredString(c, "keyName", "keyCue");
                if ( c.find("priority") ) cue.priority = int32Field(c, "priority", 0);
                if ( c.find("flags") ) cue.flags = int32Field(c, "flags", 0);
                req.keyCues.push_back(std::move(cue));
            }
        if ( const Json* ac = request.find("audioCues"); ac && ac->type == Json::Type::Array )
            for ( const Json& c : ac->array )
            {
                sed::level::AudioCue cue{};
                cue.time = numberField(c, "time", 0);
                cue.wavName = requiredString(c, "wavName", "audioCue");
                if ( c.find("worldPos") ) cue.worldPos = pointField(c, "worldPos");
                if ( c.find("volume") ) cue.volume = numberField(c, "volume", 0);
                req.audioCues.push_back(std::move(cue));
            }
        if ( const Json* sc = request.find("surfaceCelCues"); sc && sc->type == Json::Type::Array )
            for ( const Json& c : sc->array )
            {
                sed::level::SurfaceCelCue cue{};
                cue.time = numberField(c, "time", 0);
                cue.surface = parseSurfaceRefObject(*c.find("surface"), "surfaceCelCue 'surface'");
                if ( c.find("cel") ) cue.cel = int32Field(c, "cel", 0);
                if ( const Json* a = c.find("applyOnSkip"); a && a->type == Json::Type::Bool ) cue.applyOnSkip = a->boolean;
                req.surfaceCelCues.push_back(cue);
            }
        if ( const Json* stc = request.find("subtitleCues"); stc && stc->type == Json::Type::Array )
            for ( const Json& c : stc->array )
            {
                sed::level::SubtitleCue cue{};
                cue.time = numberField(c, "time", 0);
                cue.uniId = int32Field(c, "uniId", 0);
                cue.text = requiredString(c, "text", "subtitleCue");
                req.subtitleCues.push_back(std::move(cue));
            }
        if ( request.find("triggerSector") ) req.triggerSector = int32Field(request, "triggerSector", 0);
        if ( const Json* ss = request.find("skipSwitchSurface") ) req.skipSwitchSurface = parseSurfaceRefObject(*ss, "'skipSwitchSurface'");
        if ( const Json* b = request.find("playOnStartup"); b && b->type == Json::Type::Bool ) req.playOnStartup = b->boolean;
        if ( const Json* b = request.find("playOnce"); b && b->type == Json::Type::Bool ) req.playOnce = b->boolean;
        if ( const Json* s = request.find("scriptFileName"); s && s->type == Json::Type::String && !s->str.empty() )
            req.scriptFileName = s->str;

        auto uni = loadUni();
        const auto rec = sed::level::levelTimelineCutsceneAssistant(edited, &uni, req);
        if ( !rec.ok ) failCoded(kExitRefusal, rec.errorCode.empty() ? "timelineCutsceneFailed" : rec.errorCode, rec.error);
        maybeWriteAssistantCog(request, rec.scriptFileName, rec.scriptSource, writtenAssets);
        maybeSaveUni(uni);
        out.set("cogIndex", Json::makeNumber(static_cast<double>(rec.cogIndex)));
        out.set("scriptFileName", Json::makeString(rec.scriptFileName));
        out.set("scriptSource", Json::makeString(rec.scriptSource));
    }
    else
    {
        fail(kExitUsage, "mission-script-assistant 'op' must be goals-uni, actor-patrol, or timeline-cutscene");
    }

    const std::string outSha = writeEditedLevelAndHash(doc, edited, inputPath, outputPath);
    out.set("writtenAssets", std::move(writtenAssets));
    out.set("output", Json::makeString(pathForDiagnostic(outputPath)));
    out.set("outputSha256", Json::makeString(outSha));
    return out;
}

Json cmdRetailPortalHygiene(const std::vector<std::string>& args)
{
    if ( args.size() < 1 || args.size() > 3 )
        fail(kExitUsage, "retail-portal-hygiene requires <level> [request.json|-] [new-output]");
    const fs::path inputPath = levelPath(args[0]);
    Json request = Json::makeObject();
    fs::path outputPath{};
    if ( args.size() >= 2 )
    {
        request = readRequest(args[1]);
        if ( !request.isObject() ) fail(kExitUsage, "retail-portal-hygiene request must be a JSON object");
        checkSchemaVersion(request);
    }
    if ( args.size() == 3 ) outputPath = levelPath(args[2]);

    const auto doc = openDocument(inputPath);
    sed::Level edited = doc.level;
    bool hasLocator = false;
    sed::assets::ResourceLocator locator = buildOptionalResourceLocator(request, hasLocator, doc.level.kind);

    const double maxUseReach = request.find("maxUseReach") ? numberField(request, "maxUseReach", 0) : 0.165;
    const double eyeHeight = request.find("eyeHeightAboveFloor") ? numberField(request, "eyeHeightAboveFloor", 0) : 0.102;

    std::size_t liftedAmbients = 0;
    sed::level::HiddenAdjoinMaterialPurgeResult purgeRes{};
    std::size_t skyUpdated = 0;
    bool mutated = false;

    if ( const Json* b = request.find("liftZeroAmbients"); b && b->type == Json::Type::Bool && b->boolean )
    {
        liftedAmbients = sed::level::levelLiftZeroSectorAmbientsToCornerFloor(edited);
        mutated = true;
    }
    if ( const Json* b = request.find("purgeHiddenAdjoinMaterials"); b && b->type == Json::Type::Bool && b->boolean )
    {
        bool preserveCog = true;
        if ( const Json* p = request.find("preserveCogReferenced"); p && p->type == Json::Type::Bool ) preserveCog = p->boolean;
        purgeRes = sed::level::levelPurgeHiddenAdjoinMaterials(edited, preserveCog);
        mutated = true;
    }
    if ( const Json* skySurfs = request.find("applySkySurfaces") )
    {
        const auto refs = parseSurfaceRefArray(*skySurfs, "'applySkySurfaces'");
        sed::level::SkySurfaceKind kind = sed::level::SkySurfaceKind::Horizon;
        if ( const Json* k = request.find("skyKind"); k && k->type == Json::Type::String )
        {
            const std::string ks = lower(k->str);
            if ( ks == "horizon" ) kind = sed::level::SkySurfaceKind::Horizon;
            else if ( ks == "ceiling" ) kind = sed::level::SkySurfaceKind::Ceiling;
            else if ( ks == "clear" ) kind = sed::level::SkySurfaceKind::ClearSky;
            else fail(kExitUsage, "'skyKind' must be horizon, ceiling, or clear");
        }
        skyUpdated = sed::level::levelApplySkySurfaceProfile(edited, refs, kind);
        mutated = true;
    }

    const auto unreachable = sed::level::lintUnreachableActivatedSurfaces(edited, maxUseReach, eyeHeight, hasLocator ? &locator : nullptr);
    const auto zeroAmbients = sed::level::lintZeroAmbientPlayableSectors(edited);
    const auto portalReport = sed::level::auditPortalAndSkyHygiene(edited);

    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("retail-portal-hygiene"));
    out.set("inputSha256", Json::makeString(doc.inputSha256));
    out.set("unreachableSwitchCount", Json::makeNumber(static_cast<double>(unreachable.size())));
    out.set("zeroAmbientSectorCount", Json::makeNumber(static_cast<double>(zeroAmbients.size())));
    out.set("portalFindingCount", Json::makeNumber(static_cast<double>(portalReport.findings.size())));
    out.set("portalHasErrors", Json::makeBool(portalReport.hasErrors()));
    out.set("liftedAmbients", Json::makeNumber(static_cast<double>(liftedAmbients)));
    out.set("purgedHiddenAdjoinMaterials", Json::makeNumber(static_cast<double>(purgeRes.purgedSurfaceCount)));
    out.set("skySurfacesUpdated", Json::makeNumber(static_cast<double>(skyUpdated)));

    if ( const Json* cp = request.find("cogPath"); cp && cp->type == Json::Type::String && !cp->str.empty() )
    {
        const fs::path cogFile(cp->str);
        const std::string text = readFileBytes(cogFile, 4u << 20);
        auto target = sed::assets::cogTargetForProject(doc.level.kind);
        if (request.find("cogTarget"))
        {
            const auto parsed = sed::assets::parseCogPreflightTarget(requiredString(request, "cogTarget", "cogTarget"));
            if (!parsed) fail(kExitUsage, "cogTarget must be jk, mots, ijim or droidworks");
            target = *parsed;
        }
        const auto cogIssues = sed::level::lintCogBytecodeAndPerfHazards(cogFile.filename().string(), text, target);
        Json arr = Json::makeArray();
        for ( const auto& ci : cogIssues )
        {
            Json r = Json::makeObject();
            r.set("code", Json::makeString(ci.code));
            r.set("line", Json::makeNumber(static_cast<double>(ci.line)));
            r.set("symbolOrLabel", Json::makeString(ci.symbolOrLabel));
            r.set("message", Json::makeString(ci.message));
            arr.array.push_back(std::move(r));
        }
        out.set("cogPerfIssueCount", Json::makeNumber(static_cast<double>(cogIssues.size())));
        out.set("cogPerfIssues", std::move(arr));
    }
    if ( hasLocator )
    {
        const auto motsPal = sed::level::lintMotsHighPaletteInJkMats(edited, locator);
        out.set("motsHighPaletteMatCount", Json::makeNumber(static_cast<double>(motsPal.size())));
    }

    if ( mutated )
    {
        if ( outputPath.empty() ) fail(kExitUsage, "retail-portal-hygiene mutations require <new-output>");
        const std::string outSha = writeEditedLevelAndHash(doc, edited, inputPath, outputPath);
        out.set("output", Json::makeString(pathForDiagnostic(outputPath)));
        out.set("outputSha256", Json::makeString(outSha));
    }
    return out;
}

Json cmdModelArticulationOp(const std::vector<std::string>& args)
{
    if ( args.size() < 2 || args.size() > 3 )
        fail(kExitUsage, "model-articulation-op requires <input.3do> <request.json|-> [new-output]");
    const fs::path inputPath = args[0];
    const Json request = readRequest(args[1]);
    if ( !request.isObject() ) fail(kExitUsage, "model-articulation-op request must be a JSON object");
    checkSchemaVersion(request);
    const std::string op = lower(requiredString(request, "op", "model-articulation-op"));

    const std::string modelBytes = readFileBytes(inputPath, 32u << 20);
    sed::assets::Model3do model{};
    try
    {
        model = sed::assets::loadFrom3DO(std::as_bytes(std::span(modelBytes.data(), modelBytes.size())),
            { .lod = 0, .applyHierarchyTransforms = false });
    }
    catch ( const std::exception& e )
    {
        fail(kExitInput, std::string("cannot parse 3DO: ") + e.what());
    }

    std::vector<sed::assets::NamedKeyFile> namedKeys;
    if ( const Json* kp = request.find("keyPaths") )
    {
        if ( kp->type != Json::Type::Array ) fail(kExitUsage, "'keyPaths' must be an array of paths");
        for ( const Json& k : kp->array )
        {
            if ( k.type != Json::Type::String || k.str.empty() ) fail(kExitUsage, "'keyPaths' entries must be non-empty strings");
            const fs::path p(k.str);
            namedKeys.push_back(sed::assets::NamedKeyFile{ p.filename().string(), sed::assets::loadFromKEY(p) });
        }
    }

    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("model-articulation-op"));
    out.set("op", Json::makeString(op));

    if ( op == "audit-seams" || op == "auditseams" )
    {
        sed::assets::JointSeamAuditOptions opts{};
        if ( request.find("azimuthalRayCount") ) opts.azimuthalRayCount = int32Field(request, "azimuthalRayCount", 0);
        if ( request.find("axialSampleCount") ) opts.axialSampleCount = int32Field(request, "axialSampleCount", 0);
        if ( request.find("lateralColumnCount") ) opts.lateralColumnCount = int32Field(request, "lateralColumnCount", 0);
        if ( request.find("frameStep") ) opts.frameStep = numberField(request, "frameStep", 0);
        if ( const Json* b = request.find("toEnd"); b && b->type == Json::Type::Bool ) opts.toEnd = b->boolean;
        if ( const Json* b = request.find("includeBindPose"); b && b->type == Json::Type::Bool ) opts.includeBindPose = b->boolean;
        if ( request.find("minGapWidth") ) opts.minGapWidth = numberField(request, "minGapWidth", 0);

        const auto report = sed::assets::auditModelJointSeams(model, namedKeys, opts);
        const auto links = sed::assets::auditModel3doHierarchyLinks(model);
        out.set("jointsInspected", Json::makeNumber(static_cast<double>(report.jointsInspected)));
        out.set("posesEvaluated", Json::makeNumber(static_cast<double>(report.posesEvaluated)));
        out.set("hasGaps", Json::makeBool(report.hasGaps()));
        out.set("seamFindingCount", Json::makeNumber(static_cast<double>(report.findings.size())));
        out.set("hierarchyLinkIssueCount", Json::makeNumber(static_cast<double>(links.size())));
        return out;
    }

    if ( args.size() != 3 )
        fail(kExitUsage, "model-articulation-op op='" + op + "' requires <new-output>");
    const fs::path outputPath = args[2];

    if ( op == "insert-plug" || op == "insertplug" )
    {
        const std::int32_t parentNode = int32Field(request, "parentNode", 0);
        const std::int32_t childNode = int32Field(request, "childNode", 0);
        sed::assets::JointPlugOptions opts{};
        if ( request.find("sides") ) opts.sides = int32Field(request, "sides", 0);
        if ( request.find("radius") ) opts.radius = numberField(request, "radius", 0);
        if ( request.find("halfDepth") ) opts.halfDepth = numberField(request, "halfDepth", 0);
        if ( request.find("materialIndex") ) opts.materialIndex = int32Field(request, "materialIndex", 0);
        const auto rec = sed::assets::insertJointSeatFillerPlug(model, parentNode, childNode, opts);
        if ( !rec ) failCoded(kExitRefusal, "insertJointPlugFailed", rec.error());
        std::string text;
        try { text = sed::assets::saveTo3DO(model); }
        catch ( const std::exception& e ) { failCoded(kExitRefusal, "insertJointPlugSaveFailed", e.what()); }
        checkNewOutputTarget(inputPath, outputPath, false);
        writeNewFileAtomic(outputPath, text);
        out.set("addedVertices", Json::makeNumber(static_cast<double>(rec->addedVertices)));
        out.set("addedFaces", Json::makeNumber(static_cast<double>(rec->addedFaces)));
        out.set("output", Json::makeString(pathForDiagnostic(outputPath)));
        out.set("outputSha256", Json::makeString(sha256Hex(text)));
        return out;
    }
    if ( op == "stance-reanchor" || op == "stancereanchor" )
    {
        const double standHeight = numberField(request, "standHeight", 0);
        std::vector<sed::assets::KeyFile> keyFiles;
        keyFiles.reserve(namedKeys.size());
        for ( const auto& nk : namedKeys ) keyFiles.push_back(nk.key);
        const auto rec = sed::assets::reanchorActorOriginToFloor(model, keyFiles, standHeight);
        if ( !rec ) failCoded(kExitRefusal, "stanceReanchorFailed", rec.error());
        std::string text;
        try { text = sed::assets::saveTo3DO(model); }
        catch ( const std::exception& e ) { failCoded(kExitRefusal, "stanceReanchorSaveFailed", e.what()); }
        checkNewOutputTarget(inputPath, outputPath, false);
        writeNewFileAtomic(outputPath, text);
        out.set("previousInsertOffsetZ", Json::makeNumber(rec->previousInsertOffsetZ));
        out.set("newInsertOffsetZ", Json::makeNumber(rec->newInsertOffsetZ));
        out.set("rootShiftZ", Json::makeNumber(rec->rootShiftZ));
        out.set("shiftedRootNodes", Json::makeNumber(static_cast<double>(rec->shiftedRootNodes)));
        out.set("output", Json::makeString(pathForDiagnostic(outputPath)));
        out.set("outputSha256", Json::makeString(sha256Hex(text)));
        return out;
    }
    if ( op == "companion-split" || op == "companionsplit" )
    {
        std::optional<sed::assets::PupFile> pup;
        if ( const Json* pp = request.find("pupPath"); pp && pp->type == Json::Type::String && !pp->str.empty() )
            pup = sed::assets::loadFromPUP(fs::path(pp->str));
        sed::assets::CompanionSplitOptions opts{};
        if ( request.find("maxNodesPerPart") ) opts.maxNodesPerPart = static_cast<std::size_t>(std::max<std::int32_t>(4, int32Field(request, "maxNodesPerPart", 0)));
        if ( const Json* s = request.find("baseName"); s && s->type == Json::Type::String && !s->str.empty() ) opts.baseName = s->str;
        if ( const Json* b = request.find("stabilizeGimbalLock"); b && b->type == Json::Type::Bool ) opts.stabilizeGimbalLock = b->boolean;
        const auto bundle = sed::assets::splitCompanionModel3do(model, pup ? &*pup : nullptr, namedKeys, opts);
        if ( !bundle ) failCoded(kExitRefusal, "companionSplitFailed", bundle.error());

        std::error_code ec;
        fs::create_directories(outputPath, ec);
        Json written = Json::makeArray();
        auto writePart = [&](const sed::assets::CompanionModelPart& part) {
            const fs::path dst3do = outputPath / part.modelName;
            checkNewOutputTarget(dst3do, dst3do, false);
            writeNewFileAtomic(dst3do, part.model3doText);
            written.array.push_back(Json::makeString(pathForDiagnostic(dst3do)));
            if ( !part.pupName.empty() && !part.pupText.empty() )
            {
                const fs::path dstPup = outputPath / part.pupName;
                checkNewOutputTarget(dstPup, dstPup, false);
                writeNewFileAtomic(dstPup, part.pupText);
                written.array.push_back(Json::makeString(pathForDiagnostic(dstPup)));
            }
            for ( const auto& k : part.keys )
            {
                const fs::path dstKey = outputPath / k.name;
                checkNewOutputTarget(dstKey, dstKey, false);
                writeNewFileAtomic(dstKey, k.keyText);
                written.array.push_back(Json::makeString(pathForDiagnostic(dstKey)));
            }
        };
        writePart(bundle->primary);
        for ( const auto& comp : bundle->companions ) writePart(comp);
        if ( !bundle->syncCogName.empty() && !bundle->syncCogText.empty() )
        {
            const fs::path dstCog = outputPath / bundle->syncCogName;
            checkNewOutputTarget(dstCog, dstCog, false);
            writeNewFileAtomic(dstCog, bundle->syncCogText);
            written.array.push_back(Json::makeString(pathForDiagnostic(dstCog)));
        }
        out.set("companionCount", Json::makeNumber(static_cast<double>(bundle->companions.size())));
        out.set("syncCogName", Json::makeString(bundle->syncCogName));
        out.set("writtenFiles", std::move(written));
        return out;
    }
    fail(kExitUsage, "model-articulation-op 'op' must be audit-seams, insert-plug, stance-reanchor, or companion-split");
}

Json cmdSkyPanoramaOp(const std::vector<std::string>& args)
{
    if ( args.size() < 1 || args.size() > 3 )
        fail(kExitUsage, "sky-panorama-op requires [level] <request.json|-> [new-output]");
    fs::path levelArg{};
    Json request{};
    fs::path outputPath{};
    if ( args.size() == 1 )
    {
        request = readRequest(args[0]);
    }
    else if ( args.size() == 2 )
    {
        // Either <request.json|-> <new-output> OR <level> <request.json|->
        const std::string ext0 = lower(fs::path(args[0]).extension().string());
        if ( ext0 == ".jkl" || ext0 == ".ndy" || ext0 == ".sed" || ext0 == ".jed" )
        {
            levelArg = levelPath(args[0]);
            request = readRequest(args[1]);
        }
        else
        {
            request = readRequest(args[0]);
            outputPath = args[1];
        }
    }
    else
    {
        levelArg = levelPath(args[0]);
        request = readRequest(args[1]);
        outputPath = args[2];
    }
    if ( !request.isObject() ) fail(kExitUsage, "sky-panorama-op request must be a JSON object");
    checkSchemaVersion(request);
    if ( levelArg.empty() )
        if ( const Json* lp = request.find("levelPath"); lp && lp->type == Json::Type::String && !lp->str.empty() )
            levelArg = levelPath(lp->str);

    const std::string op = lower(requiredString(request, "op", "sky-panorama-op"));
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("sky-panorama-op"));
    out.set("op", Json::makeString(op));

    if ( op == "validate" )
    {
        if ( levelArg.empty() ) fail(kExitUsage, "sky-panorama-op op='validate' requires a level path");
        const auto doc = openDocument(levelArg);
        bool hasLocator = false;
        sed::assets::ResourceLocator locator = buildOptionalResourceLocator(request, hasLocator, doc.level.kind);
        std::optional<sed::level::EngineProfileId> skyProfile{};
        if ( const Json* ep = request.find("engineProfile") )
        {
            skyProfile = parseEngineProfileField(*ep, doc.level.kind, "sky-panorama-op");
        }
        const auto issues = sed::level::levelValidateSkyConfiguration(
            doc.level, hasLocator ? &locator : nullptr, skyProfile);
        Json arr = Json::makeArray();
        for ( const auto& iss : issues )
        {
            Json r = Json::makeObject();
            r.set("severity", Json::makeString(
                iss.severity == sed::level::SkyIssueSeverity::Error ? "error"
                : iss.severity == sed::level::SkyIssueSeverity::Warning ? "warning" : "info"));
            r.set("code", Json::makeString(iss.code));
            r.set("message", Json::makeString(iss.message));
            arr.array.push_back(std::move(r));
        }
        out.set("issueCount", Json::makeNumber(static_cast<double>(issues.size())));
        out.set("issues", std::move(arr));
        return out;
    }
    if ( op == "preview" )
    {
        if ( levelArg.empty() || outputPath.empty() )
            fail(kExitUsage, "sky-panorama-op op='preview' requires <level> and <new-output.png>");
        const auto doc = openDocument(levelArg);
        sed::render::SoftwareSnapshotOptions opts{};
        opts.width = request.find("width") ? int32Field(request, "width", 0) : 256;
        opts.height = request.find("height") ? int32Field(request, "height", 0) : 192;
        if ( request.find("cameraPos") ) opts.camera.position = pointField(request, "cameraPos");
        if ( request.find("cameraTarget") ) opts.camera.target = pointField(request, "cameraTarget");
        else opts.camera.target = opts.camera.position + sed::TVector{ 0.0, 1.0, 0.0 };
        if ( request.find("fovDeg") ) opts.camera.fieldOfViewDegrees = numberField(request, "fovDeg", 0);
        const sed::render::SnapshotMaterialResolver emptyResolver = [](std::string_view) -> const sed::render::SnapshotMaterial* { return nullptr; };
        const auto rendered = sed::level::renderSkyPreviewImage(doc.level, emptyResolver, opts);
        if ( rendered.png.empty() ) failCoded(kExitRefusal, "skyPreviewFailed", "Sky preview produced empty PNG");
        const std::string_view pngView(reinterpret_cast<const char*>(rendered.png.data()), rendered.png.size());
        checkNewOutputTarget(levelArg, outputPath, false);
        writeNewFileAtomic(outputPath, pngView);
        out.set("surfacesDrawn", Json::makeNumber(static_cast<double>(rendered.surfacesDrawn)));
        out.set("skySurfacesProjected", Json::makeNumber(static_cast<double>(rendered.skySurfacesProjected)));
        out.set("skyPixelsShaded", Json::makeNumber(static_cast<double>(rendered.skyPixelsShaded)));
        out.set("output", Json::makeString(pathForDiagnostic(outputPath)));
        out.set("outputSha256", Json::makeString(sha256Hex(pngView)));
        return out;
    }
    if ( op == "resample" )
    {
        if ( outputPath.empty() ) fail(kExitUsage, "sky-panorama-op op='resample' requires <new-output.mat>");
        sed::Rgba8Image src{};
        if ( const Json* ip = request.find("imagePath"); ip && ip->type == Json::Type::String && !ip->str.empty() )
        {
            const std::string bytes = readFileBytes(fs::path(ip->str), 32u << 20);
            const auto span = std::as_bytes(std::span(bytes.data(), bytes.size()));
            const bool isJpeg = bytes.size() >= 2
                && static_cast<unsigned char>(bytes[0]) == 0xFFu
                && static_cast<unsigned char>(bytes[1]) == 0xD8u;
            const auto dec = isJpeg ? sed::assets::decodeJpeg(span) : sed::assets::decodePng(span);
            src.width = dec.width;
            src.height = dec.height;
            src.rgba = dec.rgba;
        }
        else if ( const Json* rgb = request.find("solidRgb") )
        {
            const auto c = parseRgbArray(*rgb, "'solidRgb'");
            const std::int32_t sz = request.find("sourceSize") ? int32Field(request, "sourceSize", 0) : 64;
            const auto solid = makeSolidRgbaImage(sz, sz, { c[0], c[1], c[2], 255 });
            src.width = solid.width;
            src.height = solid.height;
            src.rgba = solid.rgba;
        }
        else
        {
            fail(kExitUsage, "sky-panorama-op op='resample' requires 'imagePath' or 'solidRgb'");
        }
        const std::int32_t targetSize = request.find("targetSize") ? int32Field(request, "targetSize", 0) : 256;
        std::optional<sed::assets::CmpFile> cmp;
        if ( const Json* cp = request.find("cmpPath"); cp && cp->type == Json::Type::String && !cp->str.empty() )
        {
            const std::string cbytes = readFileBytes(fs::path(cp->str), 1u << 20);
            cmp = sed::assets::parseCmp(std::as_bytes(std::span(cbytes.data(), cbytes.size())));
        }
        const auto pair = sed::level::resampleHorizonSkyPanorama(src, targetSize, cmp ? &*cmp : nullptr);
        if ( !pair ) failCoded(kExitRefusal, "skyResampleFailed", pair.error());
        const std::string_view matView(reinterpret_cast<const char*>(pair->rgb565MatBytes.data()), pair->rgb565MatBytes.size());
        checkNewOutputTarget(outputPath, outputPath, false);
        writeNewFileAtomic(outputPath, matView);
        out.set("targetSize", Json::makeNumber(static_cast<double>(targetSize)));
        out.set("output", Json::makeString(pathForDiagnostic(outputPath)));
        out.set("outputBytes", Json::makeNumber(static_cast<double>(pair->rgb565MatBytes.size())));
        out.set("outputSha256", Json::makeString(sha256Hex(matView)));
        if ( pair->indexed8BitMatBytes )
        {
            if ( const Json* io = request.find("indexedOutputPath"); io && io->type == Json::Type::String && !io->str.empty() )
            {
                const std::string_view iView(reinterpret_cast<const char*>(pair->indexed8BitMatBytes->data()), pair->indexed8BitMatBytes->size());
                const fs::path dst(io->str);
                checkNewOutputTarget(dst, dst, false);
                writeNewFileAtomic(dst, iView);
                out.set("indexedOutput", Json::makeString(pathForDiagnostic(dst)));
            }
        }
        return out;
    }
    fail(kExitUsage, "sky-panorama-op 'op' must be validate, preview, or resample");
}

Json cmdGameplaySightJump(const std::vector<std::string>& args)
{
    if ( args.size() != 2 )
        fail(kExitUsage, "gameplay-sight-jump requires <level> <request.json|->");
    const fs::path inputPath = levelPath(args[0]);
    const Json request = readRequest(args[1]);
    if ( !request.isObject() ) fail(kExitUsage, "gameplay-sight-jump request must be a JSON object");
    checkSchemaVersion(request);

    const std::string op = lower(requiredString(request, "op", "gameplay-sight-jump"));
    const auto doc = openDocument(inputPath);
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("gameplay-sight-jump"));
    out.set("op", Json::makeString(op));
    out.set("inputSha256", Json::makeString(doc.inputSha256));

    if ( op == "ai-sight" || op == "aisight" )
    {
        const std::int32_t aiThing = int32Field(request, "aiThingIndex", 0);
        const Json* tpJson = request.find("targetPath");
        if ( !tpJson || tpJson->type != Json::Type::Array || tpJson->array.empty() )
            fail(kExitUsage, "ai-sight requires non-empty 'targetPath' array of [x,y,z] points");
        std::vector<sed::TVector> path;
        for ( const Json& p : tpJson->array )
        {
            if ( p.type != Json::Type::Array || p.array.size() != 3 )
                fail(kExitUsage, "'targetPath' entries must be [x,y,z]");
            path.push_back(sed::TVector{ p.array[0].number, p.array[1].number, p.array[2].number });
        }
        sed::level::AiSightOptions opts{};
        if ( request.find("defaultSightDist") ) opts.defaultSightDist = numberField(request, "defaultSightDist", 0);
        if ( request.find("defaultFovCos") ) opts.defaultFovCos = numberField(request, "defaultFovCos", 0);
        if ( request.find("overrideSightDist") ) opts.overrideSightDist = numberField(request, "overrideSightDist", 0);
        if ( request.find("overrideFovCos") ) opts.overrideFovCos = numberField(request, "overrideFovCos", 0);
        if ( request.find("overrideFovDegrees") ) opts.overrideFovDegrees = numberField(request, "overrideFovDegrees", 0);
        if ( const Json* b = request.find("targetStationary"); b && b->type == Json::Type::Bool ) opts.targetStationary = b->boolean;
        if ( const Json* b = request.find("aiInactive"); b && b->type == Json::Type::Bool ) opts.aiInactive = b->boolean;
        const bool hasTpls = request.find("templateSource") != nullptr;
        sed::assets::Templates templates = loadOptionalTemplatesFromRequest(request);
        bool hasLocator = false;
        sed::assets::ResourceLocator locator = buildOptionalResourceLocator(request, hasLocator, doc.level.kind);

        const auto rep = sed::level::evaluateAiSightAlongSamples(
            doc.level, hasTpls ? &templates : nullptr, hasLocator ? &locator : nullptr, aiThing, path, opts);
        out.set("validAiThing", Json::makeBool(rep.validAiThing));
        out.set("visibleSampleCount", Json::makeNumber(static_cast<double>(rep.visibleSampleCount)));
        out.set("floorLipOccludedCount", Json::makeNumber(static_cast<double>(rep.floorLipOccludedCount)));
        out.set("effectiveSightDist", Json::makeNumber(rep.effectiveSightDist));
        return out;
    }
    if ( op == "jump-arc" || op == "jumparc" )
    {
        sed::level::JumpArcRequest req{};
        req.startPos = pointField(request, "startPos");
        if ( request.find("horizontalDir") ) req.horizontalDir = pointField(request, "horizontalDir");
        if ( request.find("startSector") ) req.startSector = int32Field(request, "startSector", 0);
        if ( const Json* p = request.find("preset"); p && p->type == Json::Type::String )
        {
            const std::string ps = lower(p->str);
            if ( ps == "walk-jump" || ps == "walkjump" ) req.preset = sed::level::JumpPreset::WalkJump;
            else if ( ps == "run-jump" || ps == "runjump" ) req.preset = sed::level::JumpPreset::RunJump;
            else if ( ps == "force-jump-1" || ps == "forcejump1" ) req.preset = sed::level::JumpPreset::ForceJump1;
            else if ( ps == "force-jump-2" || ps == "forcejump2" ) req.preset = sed::level::JumpPreset::ForceJump2;
            else if ( ps == "force-jump-3" || ps == "forcejump3" ) req.preset = sed::level::JumpPreset::ForceJump3;
            else if ( ps == "force-jump-4" || ps == "forcejump4" ) req.preset = sed::level::JumpPreset::ForceJump4;
            else if ( ps == "kell-leap" || ps == "kellleap" ) req.preset = sed::level::JumpPreset::KellLeap;
            else if ( ps == "custom" ) req.preset = sed::level::JumpPreset::Custom;
            else fail(kExitUsage, "unknown jump preset '" + p->str + "'");
        }
        if ( request.find("customSpeedXY") ) req.customSpeedXY = numberField(request, "customSpeedXY", 0);
        if ( request.find("customVelZ") ) req.customVelZ = numberField(request, "customVelZ", 0);
        if ( request.find("actorRadius") ) req.actorRadius = numberField(request, "actorRadius", 0);
        if ( request.find("gravityOverride") ) req.gravityOverride = numberField(request, "gravityOverride", 0);
        if ( request.find("maxDuration") ) req.maxDuration = numberField(request, "maxDuration", 0);

        const auto res = sed::level::traceBallisticJumpArc(doc.level, req);
        out.set("landed", Json::makeBool(res.landed));
        out.set("clippedCeiling", Json::makeBool(res.clippedCeiling));
        out.set("walkableLanding", Json::makeBool(res.walkableLanding));
        out.set("slideOffHazard", Json::makeBool(res.slideOffHazard));
        out.set("apexPos", vec3ToJson(res.apexPos));
        out.set("apexTime", Json::makeNumber(res.apexTime));
        out.set("landingPos", vec3ToJson(res.landingPos));
        out.set("landingSector", Json::makeNumber(static_cast<double>(res.landingSector)));
        out.set("flightTime", Json::makeNumber(res.flightTime));
        out.set("impactSpeed", Json::makeNumber(res.impactSpeed));
        out.set("landingFallDamage", Json::makeNumber(res.landingFallDamage));
        return out;
    }
    if ( op == "water-optical-ray" || op == "wateropticalray" )
    {
        const std::int32_t startSector = int32Field(request, "startSector", 0);
        const sed::TVector origin = pointField(request, "origin");
        const sed::TVector direction = pointField(request, "direction");
        const double maxDist = request.find("maxDistance") ? numberField(request, "maxDistance", 0) : 100.0;
        bool refract = true;
        if ( const Json* b = request.find("refractWater"); b && b->type == Json::Type::Bool ) refract = b->boolean;
        const auto res = sed::level::traceWaterOpticalRay(doc.level, startSector, origin, direction, maxDist, refract);
        out.set("hitSolid", Json::makeBool(res.hitSolid));
        out.set("refracted", Json::makeBool(res.refracted));
        out.set("totalInternalReflection", Json::makeBool(res.totalInternalReflection));
        out.set("finalSector", Json::makeNumber(static_cast<double>(res.finalSector)));
        out.set("hitPos", vec3ToJson(res.hitPos));
        out.set("finalDirection", vec3ToJson(res.finalDirection));
        out.set("totalDistance", Json::makeNumber(res.totalDistance));
        out.set("underwaterDistance", Json::makeNumber(res.underwaterDistance));
        return out;
    }
    if ( op == "static-levelgeo-blockers" || op == "staticlevelgeoblockers" )
    {
        sed::assets::Templates templates = loadOptionalTemplatesFromRequest(request);
        bool hasLocator = false;
        sed::assets::ResourceLocator locator = buildOptionalResourceLocator(request, hasLocator, doc.level.kind);
        const auto blockers = sed::level::collectStaticLevelGeoBlockers(doc.level, templates, locator);
        out.set("blockerCount", Json::makeNumber(static_cast<double>(blockers.size())));
        out.set("triangleCount", Json::makeNumber(static_cast<double>(blockers.size())));
        return out;
    }
    fail(kExitUsage, "gameplay-sight-jump 'op' must be ai-sight, jump-arc, water-optical-ray, or static-levelgeo-blockers");
}

Json cmdParAudioOp(const std::vector<std::string>& args)
{
    if ( args.size() < 1 || args.size() > 3 )
        fail(kExitUsage, "par-audio-op requires [level] <request.json|-> [new-output]");
    fs::path levelArg{};
    Json request{};
    fs::path outputPath{};
    if ( args.size() == 1 )
    {
        request = readRequest(args[0]);
    }
    else if ( args.size() == 2 )
    {
        const std::string ext0 = lower(fs::path(args[0]).extension().string());
        if ( ext0 == ".jkl" || ext0 == ".ndy" || ext0 == ".sed" || ext0 == ".jed" )
        {
            levelArg = levelPath(args[0]);
            request = readRequest(args[1]);
        }
        else
        {
            request = readRequest(args[0]);
            outputPath = args[1];
        }
    }
    else
    {
        levelArg = levelPath(args[0]);
        request = readRequest(args[1]);
        outputPath = args[2];
    }
    if ( !request.isObject() ) fail(kExitUsage, "par-audio-op request must be a JSON object");
    checkSchemaVersion(request);
    if ( levelArg.empty() )
        if ( const Json* lp = request.find("levelPath"); lp && lp->type == Json::Type::String && !lp->str.empty() )
            levelArg = levelPath(lp->str);

    const std::string op = lower(requiredString(request, "op", "par-audio-op"));
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("par-audio-op"));
    out.set("op", Json::makeString(op));

    if ( op == "par-build" || op == "parbuild" )
    {
        std::vector<sed::TVector> worldPoints;
        if ( const Json* wp = request.find("worldPoints"); wp && wp->type == Json::Type::Array )
            for ( const Json& p : wp->array )
            {
                if ( p.type != Json::Type::Array || p.array.size() != 3 ) fail(kExitUsage, "'worldPoints' entries must be [x,y,z]");
                worldPoints.push_back(sed::TVector{ p.array[0].number, p.array[1].number, p.array[2].number });
            }
        sed::assets::ParCloudBuildOptions opts{};
        if ( const Json* s = request.find("assetStem"); s && s->type == Json::Type::String && !s->str.empty() ) opts.assetStem = s->str;
        if ( const Json* s = request.find("material"); s && s->type == Json::Type::String && !s->str.empty() ) opts.material = s->str;
        if ( request.find("particleSize") ) opts.particleSize = numberField(request, "particleSize", 0);
        if ( request.find("insertOffset") ) opts.insertOffset = pointField(request, "insertOffset");
        if ( request.find("customPivot") ) opts.customPivot = pointField(request, "customPivot");
        if ( const Json* sh = request.find("shape"); sh && sh->type == Json::Type::String )
        {
            const std::string ss = lower(sh->str);
            if ( ss == "vertex-set" || ss == "vertexset" ) opts.shape = sed::assets::ParCloudShape::VertexSet;
            else if ( ss == "sphere" ) opts.shape = sed::assets::ParCloudShape::Sphere;
            else if ( ss == "ring" ) opts.shape = sed::assets::ParCloudShape::Ring;
            else if ( ss == "cone" ) opts.shape = sed::assets::ParCloudShape::Cone;
            else fail(kExitUsage, "'shape' must be vertex-set, sphere, ring, or cone");
        }
        if ( request.find("generatedCount") ) opts.generatedCount = static_cast<std::size_t>(std::max<std::int32_t>(1, int32Field(request, "generatedCount", 0)));
        if ( request.find("shapeRadius") ) opts.shapeRadius = numberField(request, "shapeRadius", 0);
        if ( request.find("coneHeight") ) opts.coneHeight = numberField(request, "coneHeight", 0);
        if ( request.find("celCount") ) opts.celCount = int32Field(request, "celCount", 0);

        const auto bundle = sed::assets::buildParticleCloudFromPoints(worldPoints, opts);
        if ( !bundle ) failCoded(kExitRefusal, "parBuildFailed", bundle.error());
        out.set("parFileName", Json::makeString(bundle->parFileName));
        out.set("radius", Json::makeNumber(bundle->par.radius));
        out.set("vertexCount", Json::makeNumber(static_cast<double>(bundle->par.vertices.size())));
        out.set("parText", Json::makeString(bundle->parText));
        out.set("templateText", Json::makeString(bundle->templateText));
        if ( !outputPath.empty() )
        {
            checkNewOutputTarget(outputPath, outputPath, false);
            writeNewFileAtomic(outputPath, bundle->parText);
            out.set("output", Json::makeString(pathForDiagnostic(outputPath)));
            out.set("outputSha256", Json::makeString(sha256Hex(bundle->parText)));
        }
        return out;
    }
    if ( op == "audit-sound-reach" || op == "auditsoundreach" )
    {
        if ( levelArg.empty() ) fail(kExitUsage, "par-audio-op op='audit-sound-reach' requires a level path");
        const auto doc = openDocument(levelArg);
        const bool hasTpls = request.find("templateSource") != nullptr;
        sed::assets::Templates templates = loadOptionalTemplatesFromRequest(request);
        const auto rep = sed::level::auditLevelSoundCoverage(doc.level, hasTpls ? &templates : nullptr);
        out.set("coveredSectorCount", Json::makeNumber(static_cast<double>(rep.coveredSectorCount)));
        out.set("silentSectorCount", Json::makeNumber(static_cast<double>(rep.silentSectors.size())));
        out.set("dryToUnderwaterMissingCount", Json::makeNumber(static_cast<double>(rep.dryToUnderwaterMissingAmbientPortals.size())));
        out.set("unpreloadedWavCount", Json::makeNumber(static_cast<double>(rep.unpreloadedWavs.size())));
        out.set("issueCount", Json::makeNumber(static_cast<double>(rep.issues.size())));
        return out;
    }
    if ( op == "spatial-sound-emitter" || op == "spatialsoundemitter" )
    {
        if ( levelArg.empty() || outputPath.empty() )
            fail(kExitUsage, "par-audio-op op='spatial-sound-emitter' requires <level> and <new-output>");
        const auto doc = openDocument(levelArg);
        sed::Level edited = doc.level;
        sed::level::SpatialSoundEmitterRequest req{};
        if ( request.find("existingEmitterThing") ) req.existingEmitterThing = int32Field(request, "existingEmitterThing", 0);
        if ( request.find("sector") ) req.sector = int32Field(request, "sector", 0);
        if ( request.find("position") ) req.position = pointField(request, "position");
        if ( const Json* s = request.find("wavName"); s && s->type == Json::Type::String && !s->str.empty() ) req.wavName = s->str;
        if ( request.find("triggerSector") ) req.triggerSector = int32Field(request, "triggerSector", 0);
        if ( request.find("baseVolume") ) req.baseVolume = numberField(request, "baseVolume", 0);
        if ( request.find("basePitch") ) req.basePitch = numberField(request, "basePitch", 0);
        if ( request.find("minDistance") ) req.minDistance = numberField(request, "minDistance", 0);
        if ( request.find("maxDistance") ) req.maxDistance = numberField(request, "maxDistance", 0);
        if ( request.find("speedOfSoundJku") ) req.speedOfSoundJku = numberField(request, "speedOfSoundJku", 0);
        if ( const Json* b = request.find("loopOnStartup"); b && b->type == Json::Type::Bool ) req.loopOnStartup = b->boolean;
        if ( const Json* b = request.find("ensureWavPreloaded"); b && b->type == Json::Type::Bool ) req.ensureWavPreloaded = b->boolean;

        const auto res = sed::level::levelSpatialSoundEmitterAssistant(edited, req);
        if ( !res.ok() ) failCoded(kExitRefusal, "spatialSoundEmitterFailed", res.failure ? res.failure->message : "Spatial sound emitter refused");
        Json writtenAssets = Json::makeArray();
        maybeWriteAssistantCog(request, std::string(sed::level::kSpatialSoundAssistantScript),
            std::string(sed::level::spatialSoundAssistantScriptText()), writtenAssets);
        const std::string outSha = writeEditedLevelAndHash(doc, edited, levelArg, outputPath);
        out.set("cogIndex", Json::makeNumber(static_cast<double>(res.cog)));
        out.set("writtenAssets", std::move(writtenAssets));
        out.set("output", Json::makeString(pathForDiagnostic(outputPath)));
        out.set("outputSha256", Json::makeString(outSha));
        return out;
    }
    fail(kExitUsage, "par-audio-op 'op' must be par-build, audit-sound-reach, or spatial-sound-emitter");
}

Json cmdLevelStructuralDiff(const std::vector<std::string>& args)
{
    if ( args.size() < 2 || args.size() > 3 )
        fail(kExitUsage, "level-structural-diff requires <before-level> <after-level> [request.json|-]");
    const fs::path beforePath = levelPath(args[0]);
    const fs::path afterPath = levelPath(args[1]);
    Json request = Json::makeObject();
    if ( args.size() == 3 )
    {
        request = readRequest(args[2]);
        if ( !request.isObject() ) fail(kExitUsage, "level-structural-diff request must be a JSON object");
        checkSchemaVersion(request);
    }

    sed::level::StructuralDiffOptions opts{};
    if ( const Json* b = request.find("preferPersistentEditorIds"); b && b->type == Json::Type::Bool )
        opts.preferPersistentEditorIds = b->boolean;
    if ( request.find("minSectorMatchIou") ) opts.minSectorMatchIou = numberField(request, "minSectorMatchIou", 0);
    if ( request.find("geometryEpsilon") ) opts.geometryEpsilon = numberField(request, "geometryEpsilon", 0);
    if ( request.find("lightingEpsilon") ) opts.lightingEpsilon = numberField(request, "lightingEpsilon", 0);
    if ( const Json* b = request.find("suppressCascadedPortalUnlinkOnRemovedSector"); b && b->type == Json::Type::Bool )
        opts.suppressCascadedPortalUnlinkOnRemovedSector = b->boolean;

    const auto beforeDoc = openDocument(beforePath);
    const auto afterDoc = openDocument(afterPath);
    const auto diff = sed::level::computeStructuralLevelDiff(beforeDoc.level, afterDoc.level, opts);

    Json records = Json::makeArray();
    for ( const auto& rec : diff.records )
    {
        Json r = Json::makeObject();
        r.set("kind", Json::makeString(std::string(sed::level::structuralDiffKindName(rec.kind))));
        r.set("beforeIndex", Json::makeNumber(static_cast<double>(rec.beforeIndex)));
        r.set("afterIndex", Json::makeNumber(static_cast<double>(rec.afterIndex)));
        if ( rec.beforeSurface ) r.set("beforeSurface", surfaceRefToJson(*rec.beforeSurface));
        if ( rec.afterSurface ) r.set("afterSurface", surfaceRefToJson(*rec.afterSurface));
        r.set("summary", Json::makeString(rec.summary));
        records.array.push_back(std::move(r));
    }

    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("level-structural-diff"));
    out.set("beforeSha256", Json::makeString(beforeDoc.inputSha256));
    out.set("afterSha256", Json::makeString(afterDoc.inputSha256));
    out.set("matchedSectorCount", Json::makeNumber(static_cast<double>(diff.matchedSectorCount)));
    out.set("recordCount", Json::makeNumber(static_cast<double>(diff.records.size())));
    out.set("empty", Json::makeBool(diff.empty()));
    out.set("records", std::move(records));
    return out;
}

Json cmdExportLevelGlb(const std::vector<std::string>& args)
{
    if ( args.size() < 2 || args.size() > 3 )
        fail(kExitUsage, "export-level-glb requires <level> [request.json|-] <new-output.glb>");
    const fs::path inputPath = levelPath(args[0]);
    Json request = Json::makeObject();
    fs::path outputPath{};
    if ( args.size() == 2 )
    {
        outputPath = args[1];
    }
    else
    {
        request = readRequest(args[1]);
        if ( !request.isObject() ) fail(kExitUsage, "export-level-glb request must be a JSON object");
        checkSchemaVersion(request);
        outputPath = args[2];
    }

    sed::assets::GlbLevelExportOptions opts{};
    if ( const Json* b = request.find("includePlacedModels"); b && b->type == Json::Type::Bool ) opts.includePlacedModels = b->boolean;
    if ( const Json* b = request.find("skipHiddenThings"); b && b->type == Json::Type::Bool ) opts.skipHiddenThings = b->boolean;
    if ( const Json* b = request.find("includePlayerStarts"); b && b->type == Json::Type::Bool ) opts.includePlayerStarts = b->boolean;
    if ( const Json* b = request.find("includeOverviewCameras"); b && b->type == Json::Type::Bool ) opts.includeOverviewCameras = b->boolean;
    if ( request.find("cameraViewportWidth") ) opts.cameraViewportWidth = int32Field(request, "cameraViewportWidth", 0);
    if ( request.find("cameraViewportHeight") ) opts.cameraViewportHeight = int32Field(request, "cameraViewportHeight", 0);

    const auto doc = openDocument(inputPath);
    const auto sizes = pictureSizes(request, doc.level, false, "export-level-glb");
    opts.matUnitRule = sizes.rule();
    opts.droidWorksEnhanced = sizes.droidWorksEnhanced;
    const bool hasTpls = request.find("templateSource") != nullptr;
    sed::assets::Templates templates = loadOptionalTemplatesFromRequest(request);
    bool hasLocator = false;
    sed::assets::ResourceLocator locator = buildOptionalResourceLocator(request, hasLocator, doc.level.kind);

    const auto glb = sed::assets::exportLevelSceneToGlb(
        doc.level, hasTpls ? &templates : nullptr, hasLocator ? &locator : nullptr, opts);
    if ( !glb ) failCoded(kExitRefusal, "exportLevelGlbFailed", glb.error());

    const std::string_view glbView(reinterpret_cast<const char*>(glb->data()), glb->size());
    checkNewOutputTarget(inputPath, outputPath, false);
    writeNewFileAtomic(outputPath, glbView);

    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("export-level-glb"));
    sizes.describe(out);
    out.set("inputSha256", Json::makeString(doc.inputSha256));
    out.set("output", Json::makeString(pathForDiagnostic(outputPath)));
    out.set("outputBytes", Json::makeNumber(static_cast<double>(glb->size())));
    out.set("outputSha256", Json::makeString(sha256Hex(glbView)));
    return out;
}

Json cmdTerrain3do(const std::vector<std::string>& args)
{
    if (args.size() < 2)
        fail(kExitUsage, "terrain-3do requires <request.json|-> <new-out.3do>");
    const Json request = readRequest(args[0]);
    if (!request.isObject()) fail(kExitUsage, "terrain-3do request must be a JSON object");
    checkSchemaVersion(request);
    // E-14: the sector heightmap's model (3DO) output. The request mirrors
    // the buildHeightmapTerrain operation fields, plus an optional material.
    sed::level::TerrainParameters parameters{};
    parameters.origin = pointField(request, "origin");
    parameters.cellSize = numberField(request, "cellSize", 0);
    parameters.headroom = numberField(request, "headroom", 0);
    parameters.columns = int32Field(request, "columns", 0);
    parameters.rows = int32Field(request, "rows", 0);
    const Json* heights = request.find("heights");
    if (!heights || heights->type != Json::Type::Array)
        fail(kExitUsage, "terrain-3do requires a 'heights' array of numbers");
    parameters.heights.reserve(heights->array.size());
    for (const Json& value : heights->array)
    {
        if (value.type != Json::Type::Number)
            fail(kExitUsage, "terrain-3do 'heights' entries must be numbers");
        parameters.heights.push_back(value.number);
    }
    std::string material{};
    if (const Json* v = request.find("material"))
    {
        if (v->type != Json::Type::String) fail(kExitUsage, "terrain-3do 'material' must be a string");
        material = v->str;
    }
    if (const auto refusal = sed::level::validateTerrainParameters(parameters))
        failCoded(kExitRefusal, refusal->code, refusal->code + ": " + refusal->message);
    const auto model = sed::level::levelBuildHeightmapModel(parameters, material);
    if (!model)
        failCoded(kExitRefusal, "invalidTerrainParameters",
            "invalidTerrainParameters: the terrain model could not be built (check the material name)");
    std::string text;
    try
    {
        text = sed::assets::saveTo3DO(*model);
    }
    catch (const std::runtime_error& error)
    {
        failCoded(kExitRefusal, "terrainModelRefused",
            std::string("terrainModelRefused: ") + error.what());
    }
    const fs::path outputPath = args[1];
    checkNewOutputTarget(outputPath, outputPath, false);
    writeNewFileAtomic(outputPath, text);
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("terrain-3do"));
    out.set("outputSha256", Json::makeString(sha256Hex(text)));
    out.set("vertices", Json::makeNumber(static_cast<double>(model->meshes[0].vertices.size())));
    out.set("faces", Json::makeNumber(static_cast<double>(model->meshes[0].faces.size())));
    out.set("material", Json::makeString(model->materials[0]));
    out.set("output", Json::makeString(outputPath.string()));
    return out;
}

sed::assets::MatFile loadMatFile(const fs::path& path, const sed::assets::CmpPalette* palette = nullptr)
{
    const std::string bytes = readFileBytes(path);
    std::vector<std::byte> data(bytes.size());
    std::memcpy(data.data(), bytes.data(), bytes.size());
    try
    {
        return sed::assets::MatFile::parse(std::move(data), palette);
    }
    catch (const std::exception& e)
    {
        fail(kExitInput, std::string("cannot parse MAT file: ") + e.what());
    }
}

Json cmdMatInspect(const std::vector<std::string>& args)
{
    if (args.empty())
        fail(kExitUsage, "mat-inspect requires <file.mat>");
    // E-18: MAT bridge inventory. No CMP palette is supplied, so indexed
    // MATs report their stored layout without palette-resolved colours.
    const sed::assets::MatFile mat = loadMatFile(fs::path(args[0]));
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("mat-inspect"));
    out.set("isColor", Json::makeBool(mat.isColor()));
    out.set("isAnimated", Json::makeBool(mat.isAnimated()));
    out.set("isTrueColor", Json::makeBool(mat.isTrueColor()));
    out.set("bitsPerPixel", Json::makeNumber(static_cast<double>(mat.bitsPerPixel())));
    out.set("celCount", Json::makeNumber(static_cast<double>(mat.celCount())));
    Json cels = Json::makeArray();
    for (const sed::assets::MatFile::Cel& cel : mat.cels())
    {
        Json entry = Json::makeObject();
        entry.set("width", Json::makeNumber(static_cast<double>(cel.width)));
        entry.set("height", Json::makeNumber(static_cast<double>(cel.height)));
        entry.set("mipmaps", Json::makeNumber(static_cast<double>(cel.mipmaps.size())));
        cels.array.push_back(std::move(entry));
    }
    out.set("cels", std::move(cels));
    // What the retail engine does with this file that its own layout does not show.
    out.set("storedMipLevels", Json::makeNumber(static_cast<double>(mat.storedMipLevels())));
    out.set("retailMipLevels", Json::makeNumber(static_cast<double>(sed::assets::kRetailMatMipLevels)));
    Json notices = Json::makeArray();
    for (const std::string* note : { &mat.mipFallbackNote(), &mat.mipLimitNote() })
        if (!note->empty()) notices.array.push_back(Json::makeString(*note));
    out.set("notices", std::move(notices));
    return out;
}

Json cmdMatExportPng(const std::vector<std::string>& args)
{
    if (args.size() < 2 || args.size() > 4)
        fail(kExitUsage, "mat-export-png requires <file.mat> <new-out.png> [cel] [palette.cmp]");
    std::int32_t celIndex = 0;
    // An indexed MAT stores palette indices, not colours. Without a colormap
    // the export is a grey index map; with one it shows the texture as the
    // engine draws it under that colormap.
    std::optional<sed::assets::CmpPalette> palette;
    if (args.size() > 3)
    {
        const std::string cmpBytes = readFileBytes(fs::path(args[3]));
        palette = sed::assets::parseCmpPalette(std::as_bytes(std::span(cmpBytes.data(), cmpBytes.size())));
        if (!palette)
            fail(kExitInput, "cannot parse CMP palette: " + args[3]);
    }
    if (args.size() > 2)
    {
        bool ok = true;
        try
        {
            std::size_t consumed = 0;
            celIndex = static_cast<std::int32_t>(std::stoi(args[2], &consumed));
            ok = consumed == args[2].size();
        }
        catch (const std::exception&)
        {
            ok = false;
        }
        if (!ok) fail(kExitUsage, "mat-export-png cel must be an integer");
    }
    const fs::path inputPath = args[0];
    const sed::assets::MatFile mat = loadMatFile(inputPath, palette ? &*palette : nullptr);
    if (celIndex < 0 || celIndex >= mat.celCount())
        failCoded(kExitRefusal, "matCelOutOfRange",
            "matCelOutOfRange: cel index is outside the MAT cel list");
    sed::Rgba8Image image{};
    try
    {
        image = mat.decodeCelRgba8(celIndex);
    }
    catch (const std::exception& e)
    {
        fail(kExitInput, std::string("cannot decode MAT cel: ") + e.what());
    }
    if (image.width <= 0 || image.height <= 0 || image.rgba.empty())
        failCoded(kExitRefusal, "matCelEmpty",
            "matCelEmpty: the MAT cel decodes to an empty image");
    const std::vector<std::uint8_t> png =
        sed::render::encodePngRgba8(image.width, image.height, image.rgba);
    const fs::path outputPath = args[1];
    checkNewOutputTarget(inputPath, outputPath, true);
    writeNewFileAtomic(outputPath,
        std::string_view(reinterpret_cast<const char*>(png.data()), png.size()));
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("mat-export-png"));
    out.set("cel", Json::makeNumber(static_cast<double>(celIndex)));
    out.set("width", Json::makeNumber(static_cast<double>(image.width)));
    out.set("height", Json::makeNumber(static_cast<double>(image.height)));
    out.set("bitsPerPixel", Json::makeNumber(static_cast<double>(mat.bitsPerPixel())));
    out.set("outputSha256", Json::makeString(sha256Hex(
        std::string_view(reinterpret_cast<const char*>(png.data()), png.size()))));
    out.set("output", Json::makeString(outputPath.string()));
    return out;
}

// A hash-bound input file named in a request: {path, sha256}.
struct BoundFile
{
    fs::path path;
    std::string bytes;
    std::string sha256;
};

BoundFile readBoundFile(const Json& item, const char* context, const std::size_t maxBytes)
{
    if (!item.isObject()) fail(kExitUsage, std::string(context) + " must be an object {path, sha256}");
    for (const auto& [key, value] : item.object)
    {
        (void)value;
        if (key != "path" && key != "sha256" && key != "name")
            fail(kExitUsage, std::string("Unknown field '") + key + "' in " + context);
    }
    BoundFile file;
    file.path = requiredString(item, "path", context);
    const std::string expected = lower(requiredString(item, "sha256", context));
    file.bytes = readFileBytes(file.path, maxBytes);
    file.sha256 = sha256Hex(file.bytes);
    if (file.sha256 != expected)
        fail(kExitConflict, std::string(context) + " sha256 does not match (stale file): " + file.path.string());
    return file;
}

// The pixel size an image file's header gives (PNG IHDR or JPEG frame),
// without decoding it; nullopt when the header cannot be read.
std::optional<std::pair<std::int32_t, std::int32_t>> imageHeaderSize(const std::span<const std::byte> bytes)
{
    static constexpr unsigned char kPng[8]{ 137, 80, 78, 71, 13, 10, 26, 10 };
    if (bytes.size() >= 24 && std::memcmp(bytes.data(), kPng, 8) == 0)
    {
        const auto be32 = [&bytes](const std::size_t at) {
            return (std::to_integer<std::uint32_t>(bytes[at]) << 24) | (std::to_integer<std::uint32_t>(bytes[at + 1]) << 16)
                | (std::to_integer<std::uint32_t>(bytes[at + 2]) << 8) | std::to_integer<std::uint32_t>(bytes[at + 3]);
        };
        const std::uint32_t width = be32(16);
        const std::uint32_t height = be32(20);
        if (width == 0 || height == 0 || width > 0x7FFFFFFFu || height > 0x7FFFFFFFu) return std::nullopt;
        return std::make_pair(static_cast<std::int32_t>(width), static_cast<std::int32_t>(height));
    }
    if (sed::assets::isJpeg(bytes))
    {
        try
        {
            const sed::assets::JpegInfo info = sed::assets::readJpegInfo(bytes);
            return std::make_pair(info.width, info.height);
        }
        catch (const std::exception&)
        {
            return std::nullopt;
        }
    }
    return std::nullopt;
}

// A texture side a MAT cel can have: a power of two from 8 to 2048.
bool isMatCelSide(const std::int32_t side)
{
    return side >= 8 && side <= sed::assets::kMaxMatDimension
        && std::has_single_bit(static_cast<std::uint32_t>(side));
}

// mat-create: PNG or JPEG cels + a CMP palette -> an 8-bit indexed texture MAT with
// mipmaps, opaque RGB565, or 1-bit alpha-cutout ARGB1555 without a CMP.
Json cmdMatCreate(const std::vector<std::string>& args)
{
    if (args.size() != 2)
        fail(kExitUsage, "mat-create requires <request.json|-> <new-output.mat>");
    const Json request = readRequest(args[0]);
    if (!request.isObject()) fail(kExitUsage, "mat-create request must be a JSON object");
    for (const auto& [key, value] : request.object)
    {
        (void)value;
        if (key != "schemaVersion" && key != "cels" && key != "palette" && key != "mipmaps" && key != "format"
            && key != "dither" && key != "reserveIndexZero" && key != "colorKey" && key != "guardEdges"
            && key != "resize" && key != "paint" && key != "neutralGreys"
            && key != "alphaThreshold" && key != "allowOversizedMipChain")
            fail(kExitUsage, "Unknown field '" + key + "' in mat-create request");
    }
    if (const Json* v = request.find("schemaVersion"))
        if (v->type != Json::Type::Number || v->number != 1) fail(kExitUsage, "unsupported schemaVersion (expected 1)");
    const Json* cels = request.find("cels");
    if ( !cels || cels->type != Json::Type::Array || cels->array.empty() || cels->array.size() > 16 )
    {
        fail(kExitUsage, "mat-create requires 'cels': 1..16 PNG or JPEG files {path, sha256}");
    }
    bool rgb565 = false;
    bool argb1555 = false;
    if ( const Json* format = request.find("format") )
    {
        if ( format->type != Json::Type::String
             || (format->str != "indexed8" && format->str != "rgb565" && format->str != "argb1555") )
        {
            fail(kExitUsage, "'format' must be indexed8, rgb565 or argb1555");
        }
        rgb565 = format->str == "rgb565";
        argb1555 = format->str == "argb1555";
    }
    const bool trueColor16 = rgb565 || argb1555;
    bool neutralGreys = false;
    if ( const Json* neutral = request.find("neutralGreys") )
    {
        if ( neutral->type != Json::Type::Bool )
        {
            fail(kExitUsage, "'neutralGreys' must be a boolean");
        }
        if ( !rgb565 )
        {
            fail(kExitUsage, "'neutralGreys' is only supported for rgb565 (an indexed MAT stores palette entries)");
        }
        neutralGreys = neutral->boolean;
    }
    std::uint8_t alphaThreshold = 128u;
    if ( const Json* at = request.find("alphaThreshold") )
    {
        if ( at->type != Json::Type::Number || !at->isInteger() || at->number < 1.0 || at->number > 255.0 )
        {
            fail(kExitUsage, "'alphaThreshold' must be an integer from 1 to 255");
        }
        if ( !argb1555 )
        {
            fail(kExitUsage, "'alphaThreshold' is only supported for argb1555");
        }
        alphaThreshold = static_cast<std::uint8_t>(at->number);
    }
    bool allowOversizedMipChain = false;
    if ( const Json* aom = request.find("allowOversizedMipChain") )
    {
        if ( aom->type != Json::Type::Bool )
        {
            fail(kExitUsage, "'allowOversizedMipChain' must be a boolean");
        }
        allowOversizedMipChain = aom->boolean;
    }
    std::optional<BoundFile> paletteFile;
    std::optional<sed::assets::CmpPalette> palette;
    if ( trueColor16 )
    {
        for ( const auto* key : { "palette", "dither", "reserveIndexZero", "colorKey" } )
        {
            if ( request.find(key) )
            {
                fail(kExitUsage, std::string("'") + key + "' is only supported for indexed8");
            }
        }
        if ( rgb565 && request.find("guardEdges") )
        {
            fail(kExitUsage, "'guardEdges' is only supported for indexed8 (with colorKey) or argb1555");
        }
    }
    else
    {
        const Json* paletteJson = request.find("palette");
        if (!paletteJson) fail(kExitUsage, "mat-create requires 'palette' {path, sha256} (a CMP colormap)");
        paletteFile = readBoundFile(*paletteJson, "palette", 1u << 20);
        palette = sed::assets::parseCmpPalette(
            std::as_bytes(std::span(paletteFile->bytes.data(), paletteFile->bytes.size())));
        if (!palette) fail(kExitInput, "cannot parse CMP palette: " + paletteFile->path.string());
    }

    sed::assets::IndexedMatOptions options;
    options.allowOversizedMipChain = allowOversizedMipChain;
    if (const Json* v = request.find("mipmaps"))
    {
        if (v->type != Json::Type::Number || v->number != std::floor(v->number) || v->number < 1 || v->number > 4)
            fail(kExitUsage, "'mipmaps' must be an integer from 1 to 4");
        options.mipmaps = static_cast<std::int32_t>(v->number);
    }
    if (const Json* v = request.find("dither"))
    {
        if (v->type != Json::Type::Bool) fail(kExitUsage, "'dither' must be a boolean");
        options.dither = v->boolean;
    }
    if (const Json* v = request.find("reserveIndexZero"))
    {
        if (v->type != Json::Type::Bool) fail(kExitUsage, "'reserveIndexZero' must be a boolean");
        options.allowed[0] = !v->boolean;
    }
    if ( const Json* key = request.find("colorKey") )
    {
        if ( key->type != Json::Type::Bool ) fail(kExitUsage, "'colorKey' must be a boolean");
        options.colorKey = key->boolean;
    }
    const Json* guards = request.find("guardEdges");
    if ( guards )
    {
        if ( (!argb1555 && !options.colorKey) || guards->type != Json::Type::Array || guards->array.size() > 4 )
            fail(kExitUsage, "'guardEdges' requires colorKey true (or format argb1555) and an array of up to four unique edges");
        for ( const auto& edge : guards->array )
        {
            bool* chosen = nullptr;
            if ( edge.type == Json::Type::String )
            {
                if ( edge.str == "left" ) chosen = &options.guardEdges.left;
                else if ( edge.str == "right" ) chosen = &options.guardEdges.right;
                else if ( edge.str == "top" ) chosen = &options.guardEdges.top;
                else if ( edge.str == "bottom" ) chosen = &options.guardEdges.bottom;
            }
            if ( !chosen || *chosen ) fail(kExitUsage, "'guardEdges' expects unique left, right, top or bottom edges");
            *chosen = true;
        }
    }
    // resize: scale every cel to a MAT size with an area filter, so a large
    // source (a 4096x4096 model texture) can become a 256x256..2048x2048 MAT.
    std::optional<std::pair<std::int32_t, std::int32_t>> resize;
    if (const Json* v = request.find("resize"))
    {
        const auto side = [v](const std::size_t i) {
            const Json* n = v->type == Json::Type::Array && v->array.size() == 2 ? &v->array[i] : nullptr;
            if (!n || n->type != Json::Type::Number || n->number != std::floor(n->number) || n->number < 0
                || n->number > sed::assets::kMaxMatDimension || !isMatCelSide(static_cast<std::int32_t>(n->number)))
                fail(kExitUsage, "'resize' must be [width, height], each a power of two from 8 to 2048 (a MAT cel size)");
            return static_cast<std::int32_t>(n->number);
        };
        resize = std::make_pair(side(0), side(1));
    }

    // paint: lamp glows and lens fills painted into every cel (after resize),
    // in texels of the final cel, before the MAT is built.
    std::vector<sed::assets::GlowSpot> glows;
    std::vector<sed::assets::FillRect> fills;
    bool paintWrap = true;
    const Json* paintJson = request.find("paint");
    if (paintJson)
    {
        if (!paintJson->isObject()) fail(kExitUsage, "'paint' must be an object {glows?, fills?, wrap?}");
        for (const auto& [key, value] : paintJson->object)
        {
            (void)value;
            if (key != "glows" && key != "fills" && key != "wrap") fail(kExitUsage, "Unknown field '" + key + "' in paint");
        }
        const auto num = [](const Json& v, const char* what) {
            if (v.type != Json::Type::Number || !std::isfinite(v.number)) fail(kExitUsage, std::string("paint ") + what + " must be a finite number");
            return v.number;
        };
        const auto pair = [&](const Json& item, const char* key) {
            const Json* v = item.find(key);
            if (!v || v->type != Json::Type::Array || v->array.size() != 2) fail(kExitUsage, std::string("paint '") + key + "' must be [u, v]");
            return std::array<double, 2>{ num(v->array[0], key), num(v->array[1], key) };
        };
        const auto rgbOf = [&](const Json& item) {
            std::array<std::uint8_t, 3> rgb{ 255, 171, 0 };
            if (const Json* v = item.find("rgb"))
            {
                if (v->type != Json::Type::Array || v->array.size() != 3) fail(kExitUsage, "paint 'rgb' must be [r, g, b]");
                for (std::size_t c = 0; c < 3; ++c)
                {
                    const double x = num(v->array[c], "rgb");
                    if (x < 0 || x > 255 || x != std::floor(x)) fail(kExitUsage, "paint 'rgb' channels must be integers from 0 to 255");
                    rgb[c] = static_cast<std::uint8_t>(x);
                }
            }
            return rgb;
        };
        if (const Json* list = paintJson->find("glows"))
        {
            if (list->type != Json::Type::Array || list->array.size() > 256) fail(kExitUsage, "paint 'glows' must be an array of at most 256");
            for (const Json& item : list->array)
            {
                if (!item.isObject()) fail(kExitUsage, "each glow must be an object {center, radius, rgb?, strength?}");
                for (const auto& [key, value] : item.object)
                {
                    (void)value;
                    if (key != "center" && key != "radius" && key != "rgb" && key != "strength") fail(kExitUsage, "Unknown field '" + key + "' in a glow");
                }
                sed::assets::GlowSpot g;
                const auto c = pair(item, "center"); const auto r = pair(item, "radius");
                g.centerU = c[0]; g.centerV = c[1]; g.radiusU = r[0]; g.radiusV = r[1]; g.rgb = rgbOf(item);
                if (const Json* s = item.find("strength")) g.strength = num(*s, "strength");
                if (!(g.radiusU > 0) || !(g.radiusV > 0) || g.strength < 0 || g.strength > 1)
                    fail(kExitUsage, "a glow needs positive radii and a strength from 0 to 1");
                glows.push_back(g);
            }
        }
        if (const Json* list = paintJson->find("fills"))
        {
            if (list->type != Json::Type::Array || list->array.size() > 256) fail(kExitUsage, "paint 'fills' must be an array of at most 256");
            for (const Json& item : list->array)
            {
                if (!item.isObject()) fail(kExitUsage, "each fill must be an object {min, max, rgb?}");
                for (const auto& [key, value] : item.object)
                {
                    (void)value;
                    if (key != "min" && key != "max" && key != "rgb") fail(kExitUsage, "Unknown field '" + key + "' in a fill");
                }
                sed::assets::FillRect f;
                const auto a = pair(item, "min"); const auto b = pair(item, "max");
                f.minU = a[0]; f.minV = a[1]; f.maxU = b[0]; f.maxV = b[1]; f.rgb = rgbOf(item);
                fills.push_back(f);
            }
        }
        if (const Json* v = paintJson->find("wrap"))
        {
            if (v->type != Json::Type::Bool) fail(kExitUsage, "paint 'wrap' must be a boolean");
            paintWrap = v->boolean;
        }
        if (glows.empty() && fills.empty()) fail(kExitUsage, "'paint' needs at least one glow or fill");
    }
    std::vector<sed::assets::RgbaImage> images;
    Json sources = Json::makeArray();
    for (const Json& item : cels->array)
    {
        const BoundFile cel = readBoundFile(item, "cels entry", 64u << 20);
        const auto bytes = std::as_bytes(std::span(cel.bytes.data(), cel.bytes.size()));
        const bool jpeg = sed::assets::isJpeg(bytes);
        // Without resize a cel must already be a MAT size: refuse a larger
        // image from its header, before it is decoded.
        if (const auto size = imageHeaderSize(bytes);
            size && !resize && (!isMatCelSide(size->first) || !isMatCelSide(size->second)))
            failCoded(kExitRefusal, "matCreateRefused", "matCreateRefused: " + cel.path.string() + " is "
                + std::to_string(size->first) + "x" + std::to_string(size->second)
                + "; a MAT cel must be a power of two from 8 to 2048 each way - add 'resize': [width, height] "
                  "(for example [256, 256]) to scale the cels with an area filter");
        sed::assets::RgbaImage image;
        try
        {
            image = jpeg ? sed::assets::decodeJpeg(bytes) : sed::assets::decodePng(bytes);
        }
        catch (const std::exception& e)
        {
            if (jpeg) failCoded(kExitInput, "invalidJpeg", "invalidJpeg: " + cel.path.string() + ": " + e.what());
            failCoded(kExitInput, "invalidPng", "invalidPng: " + cel.path.string() + ": " + e.what()
                + " (cels must be PNG or baseline JPEG files)");
        }
        Json row = Json::makeObject();
        row.set("path", Json::makeString(cel.path.string()));
        row.set("sha256", Json::makeString(cel.sha256));
        row.set("format", Json::makeString(jpeg ? "jpeg" : "png"));
        row.set("width", Json::makeNumber(image.width));
        row.set("height", Json::makeNumber(image.height));
        sources.array.push_back(std::move(row));
        if (resize)
        {
            try
            {
                image = sed::assets::resizeRgbaArea(image, resize->first, resize->second, options.colorKey || argb1555);
            }
            catch (const std::invalid_argument& e)
            {
                failCoded(kExitRefusal, "matCreateRefused", std::string("matCreateRefused: ") + e.what());
            }
        }
        if (paintJson)
        {
            try { sed::assets::paintGlows(image, glows, fills, paintWrap); }
            catch (const std::invalid_argument& e) { fail(kExitUsage, std::string("mat-create paint: ") + e.what()); }
        }
        images.push_back(std::move(image));
    }
    sed::assets::IndexedMatResult built;
    try
    {
        if ( rgb565 )
        {
            sed::assets::Rgb565MatOptions rgbOpts{};
            rgbOpts.mipmaps = options.mipmaps;
            rgbOpts.neutralGreys = neutralGreys;
            rgbOpts.allowOversizedMipChain = allowOversizedMipChain;
            built = sed::assets::buildRgb565Mat(images, rgbOpts);
        }
        else if ( argb1555 )
        {
            sed::assets::Argb1555MatOptions argbOpts{};
            argbOpts.mipmaps = options.mipmaps;
            argbOpts.alphaThreshold = alphaThreshold;
            argbOpts.guardEdges = options.guardEdges;
            argbOpts.allowOversizedMipChain = allowOversizedMipChain;
            built = sed::assets::buildArgb1555Mat(images, argbOpts);
        }
        else
        {
            built = sed::assets::buildIndexedMat(images, *palette, options);
        }
    }
    catch (const std::invalid_argument& e)
    {
        failCoded(kExitRefusal, "matCreateRefused", std::string("matCreateRefused: ") + e.what());
    }
    // Read back through the MAT reader before publishing.
    try
    {
        std::vector<std::byte> raw(built.bytes.size());
        std::memcpy(raw.data(), built.bytes.data(), built.bytes.size());
        const auto check = sed::assets::MatFile::parse(std::move(raw), palette ? &*palette : nullptr);
        if (check.celCount() != built.report.cels)
            fail(kExitInput, "mat-create readback cel count differs");
        if ( check.hasColorKey() != (options.colorKey || argb1555) ) fail(kExitInput, "mat-create readback color key differs");
        if ( rgb565 && (!check.isTrueColor() || check.bitsPerPixel() != 16) )
        {
            fail(kExitInput, "mat-create readback is not RGB565");
        }
        if ( argb1555 && (!check.isTrueColor() || check.bitsPerPixel() != 16 || check.colorInfo().alphaBPP != 1) )
        {
            fail(kExitInput, "mat-create readback is not ARGB1555");
        }
    }
    catch (const std::exception& e)
    {
        fail(kExitInput, std::string("mat-create output does not read back: ") + e.what());
    }
    const fs::path outputPath = args[1];
    if (lower(outputPath.extension().string()) != ".mat")
        fail(kExitUsage, "mat-create output must end in .mat");
    if ( paletteFile )
    {
        checkNewOutputTarget(paletteFile->path, outputPath, true);
    }
    else
    {
        for ( const Json& source : sources.array )
        {
            checkNewOutputTarget(source.find("path")->str, outputPath, true);
        }
    }
    writeNewFileAtomic(outputPath, built.bytes);
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("mat-create"));
    out.set("output", Json::makeString(outputPath.string()));
    out.set("outputSha256", Json::makeString(sha256Hex(built.bytes)));
    out.set("bytes", Json::makeNumber(static_cast<double>(built.bytes.size())));
    out.set("width", Json::makeNumber(built.report.width));
    out.set("height", Json::makeNumber(built.report.height));
    out.set("mipmaps", Json::makeNumber(built.report.mipmaps));
    out.set("cels", Json::makeNumber(built.report.cels));
    out.set("coloursUsed", Json::makeNumber(built.report.coloursUsed));
    out.set("meanColourError", Json::makeNumber(std::round(built.report.meanError * 1000.0) / 1000.0));
    if ( rgb565 )
    {
        out.set("format", Json::makeString("rgb565"));
        out.set("bitsPerPixel", Json::makeNumber(16));
        out.set("neutralGreys", Json::makeBool(neutralGreys));
        out.set("tintedGreys", Json::makeNumber(built.report.tintedGreys));
        if ( built.report.tintedGreys > 0 )
        {
            const auto& stored = built.report.tintedGreyOutput;
            Json example = Json::makeObject();
            example.set("source", Json::makeNumber(built.report.tintedGreyExample));
            Json rgb = Json::makeArray();
            rgb.array = { Json::makeNumber(stored[0]), Json::makeNumber(stored[1]), Json::makeNumber(stored[2]) };
            example.set("stored", std::move(rgb));
            out.set("tintedGreyExample", std::move(example));
            out.set("tintedGreysNote", Json::makeString("RGB565 rounds green (6 bits) apart from red and blue (5 bits), so "
                "some neutral greys are stored with a green or magenta cast. Set neutralGreys: true to store each grey "
                "as the nearest value that decodes neutral."));
        }
    }
    else if ( argb1555 )
    {
        out.set("format", Json::makeString("argb1555"));
        out.set("bitsPerPixel", Json::makeNumber(16));
        out.set("colorKey", Json::makeBool(true));
        out.set("alphaThreshold", Json::makeNumber(alphaThreshold));
        out.set("transparentTexels", Json::makeNumber(static_cast<double>(built.report.transparentTexels)));
        if ( guards ) out.set("guardEdges", *guards);
    }
    else
    {
        out.set("dither", Json::makeBool(options.dither));
        if ( options.colorKey )
        {
            out.set("colorKey", Json::makeBool(true));
            if ( guards ) out.set("guardEdges", *guards);
        }
    }
    if ( built.report.oversizedDimension )
    {
        out.set("oversizedDimension", Json::makeBool(true));
        Json uvDom = Json::makeArray();
        uvDom.array = { Json::makeNumber(built.report.uvDomainWidth), Json::makeNumber(built.report.uvDomainHeight) };
        out.set("uvDomain", std::move(uvDom));
        out.set("uvDomainAdvisory", Json::makeString(built.report.uvDomainAdvisory));
    }
    if (paintJson)
    {
        Json painted = Json::makeObject();
        painted.set("glows", Json::makeNumber(static_cast<double>(glows.size())));
        painted.set("fills", Json::makeNumber(static_cast<double>(fills.size())));
        painted.set("wrap", Json::makeBool(paintWrap));
        out.set("paint", std::move(painted));
    }
    if (resize)
    {
        Json resized = Json::makeObject();
        resized.set("width", Json::makeNumber(resize->first));
        resized.set("height", Json::makeNumber(resize->second));
        resized.set("filter", Json::makeString("area"));
        out.set("resize", std::move(resized));
    }
    if ( paletteFile )
    {
        out.set("paletteSha256", Json::makeString(paletteFile->sha256));
    }
    out.set("sources", std::move(sources));
    const auto coveredJku = [](const std::int32_t units) { return std::to_string(units / 320.0).substr(0, 5) + " JKU"; };
    std::string note = "Texture density is the level's choice: at JK's usual 320 texels per JKU a "
        + std::to_string(built.report.width) + "-pixel-wide texture covers " + coveredJku(built.report.width);
    if ( built.report.uvDomainWidth != built.report.width )
    {
        note += " in the original game and " + coveredJku(built.report.uvDomainWidth)
            + " in OpenJKDF2, OpenJedaii and JKWeb, which cover a side with at most 256 units";
    }
    out.set("note", Json::makeString(note + "."));
    return out;
}

// cmp-create: a master CMP + an RGB tint -> a tinted colormap for a sector,
// the way the stock red maps are made. Its light tables give the colour in
// the 8-bit renderer; its header tint gives it in the hardware renderer.
Json cmdCmpCreate(const std::vector<std::string>& args)
{
    if (args.size() != 2)
        fail(kExitUsage, "cmp-create requires <request.json|-> <new-output.cmp>");
    const Json request = readRequest(args[0]);
    if (!request.isObject()) fail(kExitUsage, "cmp-create request must be a JSON object");
    for (const auto& [key, value] : request.object)
    {
        (void)value;
        if (key != "schemaVersion" && key != "master" && key != "tint")
            fail(kExitUsage, "Unknown field '" + key + "' in cmp-create request");
    }
    checkSchemaVersion(request);
    const Json* tintJson = request.find("tint");
    if ( !tintJson || tintJson->type != Json::Type::Array || tintJson->array.size() != 3 )
        fail(kExitUsage, "cmp-create requires 'tint': [red, green, blue], each from 0 to 4");
    std::array<float, 3> tint{};
    for ( std::size_t c = 0; c < 3; ++c )
    {
        const Json& channel = tintJson->array[c];
        if ( channel.type != Json::Type::Number || !std::isfinite(channel.number) || channel.number < 0.0
            || channel.number > 4.0 )
            fail(kExitUsage, "cmp-create 'tint' channels must be numbers from 0 to 4");
        tint[c] = static_cast<float>(channel.number);
    }
    const Json* masterJson = request.find("master");
    if (!masterJson) fail(kExitUsage, "cmp-create requires 'master' {path, sha256} (the level's master CMP)");
    const BoundFile master = readBoundFile(*masterJson, "master", 1u << 20);
    const fs::path outputPath = args[1];
    if (lower(outputPath.extension().string()) != ".cmp")
        fail(kExitUsage, "cmp-create output must end in .cmp");
    std::vector<std::byte> built;
    try
    {
        built = sed::assets::makeTintedCmp(std::as_bytes(std::span(master.bytes.data(), master.bytes.size())),
                                           sed::assets::CmpTint{ tint[0], tint[1], tint[2] });
    }
    catch (const std::invalid_argument& e)
    {
        fail(kExitInput, std::string("cmp-create: ") + e.what() + ": " + master.path.string());
    }
    // Read back before publishing.
    const auto readTint = sed::assets::parseCmpTint(built);
    if ( !sed::assets::parseCmp(built) || !readTint || readTint->r != tint[0] || readTint->g != tint[1]
        || readTint->b != tint[2] )
        fail(kExitInput, "cmp-create output does not read back");
    checkNewOutputTarget(master.path, outputPath, true);
    const std::string bytes(reinterpret_cast<const char*>(built.data()), built.size());
    writeNewFileAtomic(outputPath, bytes);
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("cmp-create"));
    out.set("output", Json::makeString(outputPath.string()));
    out.set("outputSha256", Json::makeString(sha256Hex(bytes)));
    out.set("bytes", Json::makeNumber(static_cast<double>(bytes.size())));
    out.set("masterSha256", Json::makeString(master.sha256));
    Json rgb = Json::makeArray();
    for ( const float channel : tint ) rgb.array.push_back(Json::makeNumber(channel));
    out.set("tint", std::move(rgb));
    out.set("lightLevels", Json::makeNumber(64));
    out.set("transparencyTable", Json::makeBool(bytes.size() > 832u + 64u * 256u));
    out.set("note", Json::makeString("Register the CMP with registerColormap and give a sector it with setSectorColormap; "
        "pack it in the level's GOB under misc\\cmp. The 8-bit renderer draws the sector through these light tables, "
        "the hardware renderer multiplies it by the header tint, and a snapshot with \"lighting\": \"baked\" "
        "previews the hardware tint. It carries the master's transparency table when the master has one, so a "
        "translucent face in the sector has a table to blend through in the 8-bit renderer."));
    return out;
}

// cmp-master-create: a level master colormap with new colours placed the way
// the stock level masters place theirs, in the per-level slots 192-254.
Json cmpMasterRgb(const Json& value, const char* context)
{
    if ( value.type != Json::Type::Array || value.array.size() != 3 )
        fail(kExitUsage, std::string(context) + " must be [red, green, blue], each an integer from 0 to 255");
    std::array<std::uint8_t, 3> rgb{};
    for ( std::size_t c = 0; c < 3; ++c )
    {
        const Json& channel = value.array[c];
        if ( channel.type != Json::Type::Number || !std::isfinite(channel.number) || channel.number < 0.0
            || channel.number > 255.0 || channel.number != std::floor(channel.number) )
            fail(kExitUsage, std::string(context) + " channels must be integers from 0 to 255");
        rgb[c] = static_cast<std::uint8_t>(channel.number);
    }
    return Json::makeNumber(rgb[0] * 65536.0 + rgb[1] * 256.0 + rgb[2]);
}

Json cmdCmpMasterCreate(const std::vector<std::string>& args)
{
    if (args.size() != 2)
        fail(kExitUsage, "cmp-master-create requires <request.json|-> <new-output.cmp>");
    const Json request = readRequest(args[0]);
    if (!request.isObject()) fail(kExitUsage, "cmp-master-create request must be a JSON object");
    for (const auto& [key, value] : request.object)
    {
        (void)value;
        if (key != "schemaVersion" && key != "master" && key != "colors" && key != "ramps" && key != "slots"
            && key != "protectMaterials" && key != "protectArchives")
            fail(kExitUsage, "Unknown field '" + key + "' in cmp-master-create request");
    }
    checkSchemaVersion(request);
    std::vector<sed::assets::CmpPaletteAddition> additions;
    const auto addition = [&](const std::uint32_t packed, const bool fullbright) {
        sed::assets::CmpPaletteAddition a;
        a.color = sed::assets::CmpColor{ static_cast<std::uint8_t>(packed >> 16), static_cast<std::uint8_t>((packed >> 8) & 0xFFu),
                                         static_cast<std::uint8_t>(packed & 0xFFu) };
        a.fullbright = fullbright;
        additions.push_back(a);
    };
    const auto fullbrightOf = [](const Json& item, const char* context) {
        const Json* f = item.find("fullbright");
        if ( !f ) return false;
        if ( f->type != Json::Type::Bool ) fail(kExitUsage, std::string(context) + " fullbright must be boolean");
        return f->boolean;
    };
    if ( const Json* colors = request.find("colors") )
    {
        if ( colors->type != Json::Type::Array || colors->array.size() > 255 )
            fail(kExitUsage, "cmp-master-create 'colors' must be an array of at most 255 colours");
        for ( const Json& item : colors->array )
        {
            if ( !item.isObject() ) fail(kExitUsage, "each colour must be an object {rgb, fullbright?}");
            for ( const auto& [key, value] : item.object )
            {
                (void)value;
                if ( key != "rgb" && key != "fullbright" ) fail(kExitUsage, "Unknown field '" + key + "' in a colour");
            }
            const Json* rgb = item.find("rgb");
            if ( !rgb ) fail(kExitUsage, "each colour requires 'rgb'");
            addition(static_cast<std::uint32_t>(cmpMasterRgb(*rgb, "colour rgb").number), fullbrightOf(item, "colour"));
        }
    }
    if ( const Json* ramps = request.find("ramps") )
    {
        if ( ramps->type != Json::Type::Array || ramps->array.size() > 63 )
            fail(kExitUsage, "cmp-master-create 'ramps' must be an array of at most 63 ramps");
        for ( const Json& item : ramps->array )
        {
            if ( !item.isObject() ) fail(kExitUsage, "each ramp must be an object {rgb, steps, fullbright?}");
            for ( const auto& [key, value] : item.object )
            {
                (void)value;
                if ( key != "rgb" && key != "steps" && key != "fullbright" ) fail(kExitUsage, "Unknown field '" + key + "' in a ramp");
            }
            const Json* rgb = item.find("rgb");
            const Json* steps = item.find("steps");
            if ( !rgb || !steps ) fail(kExitUsage, "each ramp requires 'rgb' and 'steps'");
            if ( steps->type != Json::Type::Number || steps->number != std::floor(steps->number) || steps->number < 2
                || steps->number > 63 )
                fail(kExitUsage, "ramp 'steps' must be an integer from 2 to 63");
            const auto top = static_cast<std::uint32_t>(cmpMasterRgb(*rgb, "ramp rgb").number);
            const int n = static_cast<int>(steps->number);
            const bool fb = fullbrightOf(item, "ramp");
            for ( int k = 1; k <= n; ++k )
            {
                const auto channel = [&](const std::uint32_t c) {
                    return static_cast<std::uint32_t>(std::lround(static_cast<double>(c) * k / n));
                };
                addition((channel(top >> 16) << 16) | (channel((top >> 8) & 0xFFu) << 8) | channel(top & 0xFFu), fb);
            }
        }
    }
    if ( additions.empty() ) fail(kExitUsage, "cmp-master-create requires at least one colour or ramp");
    if ( additions.size() > 255 ) fail(kExitUsage, "cmp-master-create: at most 255 colours in all");
    int first = 192, last = 254;
    if ( const Json* slots = request.find("slots") )
    {
        if ( slots->type != Json::Type::Array || slots->array.size() != 2 )
            fail(kExitUsage, "cmp-master-create 'slots' must be [first, last]");
        for ( const Json& v : slots->array )
            if ( v.type != Json::Type::Number || v.number != std::floor(v.number) || v.number < 0 || v.number > 255 )
                fail(kExitUsage, "cmp-master-create 'slots' entries must be integers from 0 to 255");
        first = static_cast<int>(slots->array[0].number);
        last = static_cast<int>(slots->array[1].number);
        if ( first > last ) fail(kExitUsage, "cmp-master-create 'slots' first must not exceed last");
    }
    const Json* masterJson = request.find("master");
    if (!masterJson) fail(kExitUsage, "cmp-master-create requires 'master' {path, sha256}");
    const BoundFile master = readBoundFile(*masterJson, "master", 1u << 20);
    const fs::path outputPath = args[1];
    if (lower(outputPath.extension().string()) != ".cmp")
        fail(kExitUsage, "cmp-master-create output must end in .cmp");

    std::array<bool, 256> protectedIdx{};
    std::array<std::string, 256> usedBy{};
    std::size_t protectedMaterials = 0;
    const auto protect = [&](const std::string& label, const std::span<const std::byte> bytes) {
        std::array<bool, 256> used{};
        try { used = sed::assets::matPaletteIndices(bytes); }
        catch (const std::exception& e) { fail(kExitInput, "cmp-master-create: protected MAT " + label + " is unreadable: " + e.what()); }
        for ( std::size_t i = 0; i < 256; ++i )
        {
            if ( used[i] && !protectedIdx[i] ) { protectedIdx[i] = true; usedBy[i] = label; }
        }
        ++protectedMaterials;
    };
    if ( const Json* mats = request.find("protectMaterials") )
    {
        if ( mats->type != Json::Type::Array || mats->array.size() > 64 )
            fail(kExitUsage, "cmp-master-create 'protectMaterials' must be an array of at most 64 captured MATs");
        for ( const Json& item : mats->array )
        {
            const BoundFile mat = readBoundFile(item, "protectMaterials", 16u << 20);
            protect(mat.path.filename().string(), std::as_bytes(std::span(mat.bytes.data(), mat.bytes.size())));
        }
    }
    if ( const Json* archives = request.find("protectArchives") )
    {
        Json sub = Json::makeObject();
        sub.set("resourceArchives", *archives);
        const CogArchiveSet set = loadCogArchives(sub);
        for ( const auto& archive : set.archives )
            for ( const auto& entry : archive )
                if ( lower(entry.entryName).ends_with(".mat") )
                    protect(entry.entryName, std::as_bytes(std::span(entry.text.data(), entry.text.size())));
    }
    std::vector<std::uint8_t> candidates;
    for ( int s = first; s <= last; ++s ) candidates.push_back(static_cast<std::uint8_t>(s));
    sed::assets::CmpMasterBuild built;
    try
    {
        built = sed::assets::makeMasterCmp(std::as_bytes(std::span(master.bytes.data(), master.bytes.size())), additions,
                                           candidates, protectedIdx);
    }
    catch (const std::invalid_argument& e)
    {
        fail(kExitInput, std::string("cmp-master-create: ") + e.what());
    }
    const auto readBack = sed::assets::parseCmp(built.bytes);
    if ( !readBack ) fail(kExitInput, "cmp-master-create output does not read back");
    for ( std::size_t a = 0; a < additions.size(); ++a )
    {
        const auto& c = readBack->palette[built.assignedSlots[a]];
        if ( c.r != additions[a].color.r || c.g != additions[a].color.g || c.b != additions[a].color.b )
            fail(kExitInput, "cmp-master-create output does not read back");
    }
    checkNewOutputTarget(master.path, outputPath, true);
    const std::string bytes(reinterpret_cast<const char*>(built.bytes.data()), built.bytes.size());
    writeNewFileAtomic(outputPath, bytes);
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("cmp-master-create"));
    out.set("output", Json::makeString(outputPath.string()));
    out.set("outputSha256", Json::makeString(sha256Hex(bytes)));
    out.set("bytes", Json::makeNumber(static_cast<double>(bytes.size())));
    out.set("masterSha256", Json::makeString(master.sha256));
    Json placed = Json::makeArray();
    for ( std::size_t a = 0; a < additions.size(); ++a )
    {
        Json row = Json::makeObject();
        row.set("slot", Json::makeNumber(built.assignedSlots[a]));
        Json rgb = Json::makeArray();
        for ( const std::uint8_t c : { additions[a].color.r, additions[a].color.g, additions[a].color.b } )
            rgb.array.push_back(Json::makeNumber(c));
        row.set("rgb", std::move(rgb));
        row.set("fullbright", Json::makeBool(additions[a].fullbright));
        placed.array.push_back(std::move(row));
    }
    out.set("colors", std::move(placed));
    Json skipped = Json::makeArray();
    for ( const std::uint8_t slot : built.skippedSlots )
    {
        Json row = Json::makeObject();
        row.set("slot", Json::makeNumber(slot));
        row.set("reason", Json::makeString(protectedIdx[slot] ? "protected" : "fullbright"));
        if ( protectedIdx[slot] ) row.set("usedBy", Json::makeString(usedBy[slot]));
        skipped.array.push_back(std::move(row));
    }
    out.set("skippedSlots", std::move(skipped));
    out.set("protectedMaterials", Json::makeNumber(static_cast<double>(protectedMaterials)));
    out.set("lightEntriesComputed", Json::makeNumber(static_cast<double>(built.lightEntriesComputed)));
    out.set("transparencyEntriesComputed", Json::makeNumber(static_cast<double>(built.transparencyEntriesComputed)));
    out.set("transparencyTable", Json::makeBool(bytes.size() > 832u + 64u * 256u));
    out.set("note", Json::makeString("Use it as the level's master colormap (World Colormap 0) and pack it in the level's GOB "
        "under misc\\cmp. Make the level's 8-bit MATs against it (mat-create with this file as palette) so they can use "
        "the new colours; tinted sector colormaps (cmp-create) should take it as their master too. Textures that do not "
        "use the replaced slots look exactly as they did. Compare both renderers in the game."));
    return out;
}

// model-import: a game-ready mesh (Wavefront OBJ or binary glTF) -> a JK 3DO
// 2.1 model. The core importer converts axes, texels, normals and polygons,
// splits meshes over JK's limits and refuses what JK cannot hold; the core
// writer's text is read back before it is published.
Json cmdModelImport(const std::vector<std::string>& args)
{
    if (args.size() != 2)
        fail(kExitUsage, "model-import requires <request.json|-> <new-output.3do>");
    const Json request = readRequest(args[0]);
    if (!request.isObject()) fail(kExitUsage, "model-import request must be a JSON object");
    for (const auto& [key, value] : request.object)
    {
        (void)value;
        if (key != "schemaVersion" && key != "source" && key != "materials" && key != "scale" && key != "upAxis"
            && key != "origin" && key != "meshName" && key != "allowUntextured" && key != "split"
            && key != "exportBaseColor" && key != "normalPolicy")
            fail(kExitUsage, "Unknown field '" + key + "' in model-import request");
    }
    checkSchemaVersion(request);
    const fs::path outputPath = args[1];
    if (lower(outputPath.extension().string()) != ".3do")
        fail(kExitUsage, "model-import output must end in .3do");
    const Json* sourceJson = request.find("source");
    if (!sourceJson)
        fail(kExitUsage, "model-import requires 'source' {path, sha256} (a Wavefront OBJ or binary glTF .glb file)");
    const Json* materialsJson = request.find("materials");
    if (!materialsJson || materialsJson->type != Json::Type::Array || materialsJson->array.size() > 256)
        fail(kExitUsage, "model-import requires 'materials': 0..256 {name, mat, size [width, height] | matFile {path, sha256}}");

    sed::assets::ObjImportOptions options;
    if ( const Json* value = request.find("normalPolicy") )
    {
        if ( value->type != Json::Type::String || (value->str != "preserve" && value->str != "recalculate") )
        {
            fail(kExitUsage, "'normalPolicy' must be 'preserve' or 'recalculate'");
        }
        options.normalPolicy = value->str == "recalculate" ? sed::assets::ObjNormalPolicy::Recalculate
            : sed::assets::ObjNormalPolicy::Preserve;
    }
    if (const Json* v = request.find("scale"))
    {
        if (v->type != Json::Type::Number || !std::isfinite(v->number) || v->number <= 0 || v->number > 1000000)
            fail(kExitUsage, "'scale' must be a number greater than 0 and at most 1000000");
        options.scale = v->number;
    }
    if (const Json* v = request.find("upAxis"))
    {
        if (v->type != Json::Type::String || (v->str != "y" && v->str != "z"))
            fail(kExitUsage, "'upAxis' must be \"y\" (the OBJ and glTF convention) or \"z\"");
        options.upAxis = v->str == "z" ? sed::assets::ObjUpAxis::Z : sed::assets::ObjUpAxis::Y;
    }
    if (const Json* v = request.find("origin"))
    {
        if (v->type != Json::Type::String || (v->str != "base" && v->str != "center" && v->str != "none"))
            fail(kExitUsage, "'origin' must be \"base\", \"center\" or \"none\"");
        options.origin = v->str == "center" ? sed::assets::ObjOrigin::Center
            : v->str == "none" ? sed::assets::ObjOrigin::None : sed::assets::ObjOrigin::Base;
    }
    if (const Json* v = request.find("meshName"))
    {
        if (v->type != Json::Type::String || v->str.empty())
            fail(kExitUsage, "'meshName' must be a non-empty string (the prefix of every mesh name)");
        options.meshNamePrefix = v->str;
    }
    if (const Json* v = request.find("allowUntextured"))
    {
        if (v->type != Json::Type::Bool) fail(kExitUsage, "'allowUntextured' must be a boolean");
        options.allowUntextured = v->boolean;
    }
    if (const Json* v = request.find("split"))
    {
        if (v->type != Json::Type::Bool) fail(kExitUsage, "'split' must be a boolean");
        options.split = v->boolean;
    }
    std::optional<fs::path> baseColorPath;
    if (const Json* v = request.find("exportBaseColor"))
    {
        if (v->type != Json::Type::String || v->str.empty())
            fail(kExitUsage, "'exportBaseColor' must be the path of a new .jpg or .png file");
        baseColorPath = fs::path(v->str);
    }
    const BoundFile source = readBoundFile(*sourceJson, "source", sed::assets::kGlbImportMaxSourceBytes);
    const auto sourceBytes = std::as_bytes(std::span(source.bytes.data(), source.bytes.size()));
    const bool glb = sed::assets::isGlbModel(sourceBytes);
    if (baseColorPath && !glb)
        fail(kExitUsage, "'exportBaseColor' needs a binary glTF source (an OBJ names its textures in its .mtl file)");
    std::map<std::string, Json> sizeSources; // material name -> where its texel size came from
    for (const Json& item : materialsJson->array)
    {
        if (!item.isObject()) fail(kExitUsage, "model-import materials must be objects {name, mat, size|matFile}");
        for (const auto& [key, value] : item.object)
        {
            (void)value;
            if (key != "name" && key != "mat" && key != "size" && key != "matFile")
                fail(kExitUsage, "Unknown field '" + key + "' in model-import material");
        }
        sed::assets::ObjImportMaterial material;
        material.name = requiredString(item, "name", "model-import material");
        material.mat = requiredString(item, "mat", "model-import material");
        const Json* size = item.find("size");
        const Json* matFile = item.find("matFile");
        if ((size == nullptr) == (matFile == nullptr))
            fail(kExitUsage, "model-import material '" + material.name
                + "' needs exactly one of 'size' [width, height] or 'matFile' {path, sha256}");
        Json from = Json::makeObject();
        if (size)
        {
            const auto texels = [&](const std::size_t i) {
                const Json* n = size->type == Json::Type::Array && size->array.size() == 2 ? &size->array[i] : nullptr;
                if (!n || n->type != Json::Type::Number || n->number != std::floor(n->number) || n->number < 1
                    || n->number > 4096)
                    fail(kExitUsage, "model-import material '" + material.name
                        + "' size must be [width, height], integers from 1 to 4096 (texels)");
                return static_cast<std::int32_t>(n->number);
            };
            material.width = texels(0);
            material.height = texels(1);
            from.set("from", Json::makeString("size"));
        }
        else
        {
            const BoundFile mat = readBoundFile(*matFile, "matFile", 64u << 20);
            std::optional<sed::assets::MatFile> parsed;
            try
            {
                std::vector<std::byte> raw(mat.bytes.size());
                std::memcpy(raw.data(), mat.bytes.data(), mat.bytes.size());
                parsed = sed::assets::MatFile::parse(std::move(raw));
            }
            catch (const std::exception& e)
            {
                failCoded(kExitInput, "invalidMat", "invalidMat: " + mat.path.string() + ": " + e.what());
            }
            if (parsed->isColor() || parsed->cels().empty())
                failCoded(kExitRefusal, "matFileHasNoTexture", "matFileHasNoTexture: " + mat.path.string()
                    + " is a colour MAT without a texture size; give 'size' for material '" + material.name + "'");
            material.width = parsed->cels().front().width;
            material.height = parsed->cels().front().height;
            from.set("from", Json::makeString("matFile"));
            from.set("path", Json::makeString(mat.path.string()));
            from.set("sha256", Json::makeString(mat.sha256));
        }
        sizeSources[material.name] = std::move(from);
        options.materials.push_back(std::move(material));
    }

    sed::assets::ObjImportResult imported;
    try
    {
        imported = sed::assets::importModel(source.bytes, options);
    }
    catch (const sed::assets::ObjImportError& e)
    {
        const int exitCode = e.kind() == sed::assets::ObjImportErrorKind::InvalidOptions ? kExitUsage
            : e.kind() == sed::assets::ObjImportErrorKind::Malformed ? kExitInput : kExitRefusal;
        failCoded(exitCode, e.code(), e.code() + ": " + e.what());
    }
    // exportBaseColor: the one base colour image the used materials show.
    const sed::assets::GltfBaseColorImage* baseColor = nullptr;
    if (baseColorPath)
    {
        const auto& images = imported.gltf.baseColorImages;
        if (images.empty())
            failCoded(kExitRefusal, "gltfNoBaseColorImage",
                "gltfNoBaseColorImage: no material the model uses has a base colour texture to export");
        if (images.size() > 1)
        {
            std::string list;
            for (const auto& image : images)
            {
                std::string materials;
                for (const std::string& name : image.materials) materials += (materials.empty() ? "'" : ", '") + name + "'";
                list += (list.empty() ? "" : "; ") + std::string("image ") + std::to_string(image.image) + " for " + materials;
            }
            failCoded(kExitRefusal, "gltfBaseColorAmbiguous", "gltfBaseColorAmbiguous: the used materials show "
                + std::to_string(images.size()) + " different base colour images (" + list
                + "); exportBaseColor writes one, so it needs a model whose materials share one image");
        }
        baseColor = &images.front();
        if (!baseColor->problem.empty())
            failCoded(kExitRefusal, "gltfBaseColorUnavailable", "gltfBaseColorUnavailable: the base colour image of material '"
                + baseColor->materials.front() + "' cannot be exported: " + baseColor->problem);
        const bool jpeg = baseColor->mimeType == "image/jpeg";
        const std::string extension = lower(baseColorPath->extension().string());
        if (jpeg ? (extension != ".jpg" && extension != ".jpeg") : extension != ".png")
            fail(kExitUsage, std::string("'exportBaseColor' must end in ") + (jpeg ? ".jpg or .jpeg" : ".png")
                + ": the base colour image is stored as " + (jpeg ? "JPEG" : "PNG") + " and is written unchanged");
    }
    std::string text;
    try
    {
        text = sed::assets::saveTo3DO(imported.model);
    }
    catch (const std::exception& e)
    {
        failCoded(kExitRefusal, "modelImportRefused", std::string("modelImportRefused: ") + e.what());
    }
    // Read the written text back through the 3DO reader before publishing.
    std::string readBackProblem;
    try
    {
        sed::assets::Model3doLoadOptions raw;
        raw.applyHierarchyTransforms = false;
        const auto back = sed::assets::loadFrom3DO(std::as_bytes(std::span(text.data(), text.size())), raw);
        const sed::assets::Model3do& model = imported.model;
        bool same = std::fabs(back.version - 2.1) < 1e-9 && back.materials == model.materials
            && back.meshes.size() == model.meshes.size() && back.nodes.size() == model.nodes.size();
        for (std::size_t n = 0; same && n < model.nodes.size(); ++n)
            same = back.nodes[n].parent == model.nodes[n].parent && back.nodes[n].mesh == model.nodes[n].mesh;
        for (std::size_t m = 0; same && m < model.meshes.size(); ++m)
        {
            const auto& a = model.meshes[m];
            const auto& b = back.meshes[m];
            same = a.name == b.name && a.vertices.size() == b.vertices.size()
                && a.texVertices.size() == b.texVertices.size() && a.faces.size() == b.faces.size()
                && b.vertexNormals.size() == a.vertices.size() && b.faceNormals.size() == a.faces.size();
            for (std::size_t f = 0; same && f < a.faces.size(); ++f)
                same = a.faces[f].material == b.faces[f].material && a.faces[f].vertices == b.faces[f].vertices
                    && a.faces[f].texVertices == b.faces[f].texVertices;
            for (std::size_t t = 0; same && t < a.texVertices.size(); ++t)
                same = a.texVertices[t].u == b.texVertices[t].u && a.texVertices[t].v == b.texVertices[t].v;
        }
        if (!same) readBackProblem = "the reloaded meshes, faces, texels or materials differ";
    }
    catch (const std::exception& e)
    {
        readBackProblem = e.what();
    }
    if (!readBackProblem.empty()) fail(kExitInput, "model-import output does not read back: " + readBackProblem);
    checkNewOutputTarget(source.path, outputPath, true);
    if (baseColorPath)
    {
        std::error_code ec;
        const auto absModel = fs::absolute(outputPath, ec);
        const auto absImage = fs::absolute(*baseColorPath, ec);
        if (!ec && absModel == absImage) fail(kExitUsage, "'exportBaseColor' must differ from the 3DO output");
        checkNewOutputTarget(source.path, *baseColorPath, true);
    }
    writeNewFileAtomic(outputPath, text);
    if (baseColor)
        writeNewFileAtomic(*baseColorPath, std::string_view(reinterpret_cast<const char*>(baseColor->bytes.data()),
            baseColor->bytes.size()));

    const auto vector3 = [](const sed::TVector& v) {
        Json a = Json::makeArray();
        for (const double c : { v.x, v.y, v.z }) a.array.push_back(Json::makeNumber(c));
        return a;
    };
    const auto count = [](const std::size_t n) { return Json::makeNumber(static_cast<double>(n)); };
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("model-import"));
    out.set("output", Json::makeString(outputPath.string()));
    out.set("outputSha256", Json::makeString(sha256Hex(text)));
    out.set("bytes", count(text.size()));
    out.set("version", Json::makeString("2.1"));
    out.set("format", Json::makeString(glb ? "glb" : "obj"));
    Json sourceRow = Json::makeObject();
    sourceRow.set("path", Json::makeString(source.path.string()));
    sourceRow.set("sha256", Json::makeString(source.sha256));
    sourceRow.set("polygons", count(imported.polygons));
    out.set("source", std::move(sourceRow));
    out.set("scale", Json::makeNumber(options.scale));
    out.set("upAxis", Json::makeString(options.upAxis == sed::assets::ObjUpAxis::Z ? "z" : "y"));
    out.set("origin", Json::makeString(options.origin == sed::assets::ObjOrigin::Center ? "center"
        : options.origin == sed::assets::ObjOrigin::None ? "none" : "base"));
    out.set("split", Json::makeBool(options.split));
    out.set("normalPolicy", Json::makeString(options.normalPolicy == sed::assets::ObjNormalPolicy::Recalculate
        ? "recalculate" : "preserve"));
    out.set("normalSplitVertices", count(imported.normalSplitVertices));
    Json meshes = Json::makeArray();
    for (const sed::assets::ObjImportMeshReport& mesh : imported.meshes)
    {
        Json row = Json::makeObject();
        row.set("name", Json::makeString(mesh.name));
        row.set("source", Json::makeString(mesh.source));
        row.set("part", count(mesh.part));
        row.set("parts", count(mesh.parts));
        row.set("vertices", count(mesh.vertices));
        row.set("textureVertices", count(mesh.textureVertices));
        row.set("faces", count(mesh.faces));
        row.set("triangulatedPolygons", count(mesh.triangulatedPolygons));
        row.set("radius", Json::makeNumber(mesh.radius));
        meshes.array.push_back(std::move(row));
    }
    out.set("meshes", std::move(meshes));
    Json splits = Json::makeArray();
    for (const sed::assets::ObjImportSplitReport& split : imported.splits)
    {
        Json row = Json::makeObject();
        row.set("source", Json::makeString(split.source));
        row.set("faces", count(split.faces));
        row.set("vertices", count(split.vertices));
        row.set("textureVertices", count(split.textureVertices));
        Json names = Json::makeArray();
        for (const std::string& name : split.meshes) names.array.push_back(Json::makeString(name));
        row.set("meshes", std::move(names));
        splits.array.push_back(std::move(row));
    }
    out.set("splits", std::move(splits));
    out.set("faces", count(imported.faces));
    out.set("vertices", count(imported.vertices));
    out.set("textureVertices", count(imported.textureVertices));
    out.set("triangulatedPolygons", count(imported.triangulatedPolygons));
    out.set("untexturedFaces", count(imported.untexturedFaces));
    out.set("degenerateTriangles", count(imported.degenerateTriangles));
    out.set("retailTestedFaces", count(sed::assets::kJkRetailTestedModelFaces));
    out.set("overRetailTestedSize", Json::makeBool(imported.overRetailTestedSize));
    out.set("radius", Json::makeNumber(imported.model.radius));
    Json bounds = Json::makeObject();
    bounds.set("min", vector3(imported.boundsMin));
    bounds.set("max", vector3(imported.boundsMax));
    out.set("bounds", std::move(bounds));
    out.set("insertOffset", vector3(imported.model.insertOffset));
    Json materials = Json::makeArray();
    for (const sed::assets::ObjImportMaterialReport& material : imported.materials)
    {
        Json row = Json::makeObject();
        row.set("name", Json::makeString(material.name));
        row.set("mat", Json::makeString(material.mat));
        row.set("index", Json::makeNumber(material.index));
        row.set("width", Json::makeNumber(material.width));
        row.set("height", Json::makeNumber(material.height));
        row.set("faces", count(material.faces));
        row.set("size", sizeSources[material.name]);
        materials.array.push_back(std::move(row));
    }
    out.set("materials", std::move(materials));
    Json unused = Json::makeArray();
    for (const std::string& name : imported.unusedMaterials) unused.array.push_back(Json::makeString(name));
    out.set("unusedMaterials", std::move(unused));
    Json ignored = Json::makeObject();
    for (const auto& [keyword, n] : imported.ignoredStatements) ignored.set(keyword, count(n));
    out.set("ignoredStatements", std::move(ignored));
    const auto imageRow = [&](const sed::assets::GltfBaseColorImage& image) {
        Json row = Json::makeObject();
        row.set("image", count(image.image));
        row.set("name", Json::makeString(image.name));
        Json names = Json::makeArray();
        for (const std::string& name : image.materials) names.array.push_back(Json::makeString(name));
        row.set("materials", std::move(names));
        if (image.problem.empty())
        {
            row.set("mimeType", Json::makeString(image.mimeType));
            row.set("bytes", count(image.bytes.size()));
            if (const auto size = imageHeaderSize(std::as_bytes(std::span(image.bytes.data(), image.bytes.size()))))
            {
                row.set("width", Json::makeNumber(size->first));
                row.set("height", Json::makeNumber(size->second));
            }
        }
        else
        {
            row.set("problem", Json::makeString(image.problem));
        }
        return row;
    };
    if (glb)
    {
        const sed::assets::GltfImportReport& gltf = imported.gltf;
        Json report = Json::makeObject();
        report.set("nodes", count(gltf.nodes));
        report.set("primitives", count(gltf.primitives));
        report.set("sourceVertices", count(gltf.sourceVertices));
        report.set("uniquePositions", count(gltf.uniquePositions));
        report.set("sourceTriangles", count(gltf.sourceTriangles));
        report.set("mirroredNodes", count(gltf.mirroredNodes));
        Json notImported = Json::makeObject();
        for (const auto& [what, n] : gltf.ignored) notImported.set(what, count(n));
        report.set("ignored", std::move(notImported));
        Json images = Json::makeArray();
        for (const auto& image : gltf.baseColorImages) images.array.push_back(imageRow(image));
        report.set("baseColorImages", std::move(images));
        out.set("gltf", std::move(report));
    }
    if (baseColor)
    {
        const std::string_view bytes(reinterpret_cast<const char*>(baseColor->bytes.data()), baseColor->bytes.size());
        Json row = imageRow(*baseColor);
        row.set("output", Json::makeString(baseColorPath->string()));
        row.set("sha256", Json::makeString(sha256Hex(bytes)));
        const Json* width = row.find("width");
        const Json* height = row.find("height");
        if (width && height
            && (!isMatCelSide(static_cast<std::int32_t>(width->number))
                || !isMatCelSide(static_cast<std::int32_t>(height->number))))
            row.set("note", Json::makeString("a MAT cel must be a power of two from 8 to 2048 each way: give mat-create "
                "'resize': [w, h] (for example [256, 256]) to scale this image with an area filter"));
        out.set("baseColor", std::move(row));
    }
    out.set("note", Json::makeString("JK loads a model's materials by name from mat\\ and 3do\\mat\\: pack each listed MAT "
        "there with archive-create beside 3do\\<name>.3do, and name the 3DO in a template's model3d."));
    return out;
}

// archive-create: loose resource files -> one GOB/GOO, so custom MATs, 3DOs,
// COGs and templates can be mounted as hash-bound resourceArchives and
// packaged. Entries are read back by type where RED has a reader.
Json cmdArchiveCreate(const std::vector<std::string>& args)
{
    if ( args.size() != 2 )
    {
        fail(kExitUsage, "archive-create requires <request.json|-> <new-output.gob|.goo>");
    }
    const Json request = readRequest(args[0]);
    if ( !request.isObject() )
    {
        fail(kExitUsage, "archive-create request must be a JSON object");
    }
    for ( const auto& [key, value] : request.object )
    {
        (void)value;
        if ( key != "schemaVersion" && key != "entries" )
        {
            fail(kExitUsage, "Unknown field '" + key + "' in archive-create request");
        }
    }
    if ( const Json* v = request.find("schemaVersion") )
    {
        if ( v->type != Json::Type::Number || v->number != 1 )
        {
            fail(kExitUsage, "unsupported schemaVersion (expected 1)");
        }
    }
    const Json* entries = request.find("entries");
    if ( !entries || entries->type != Json::Type::Array || entries->array.empty() || entries->array.size() > 4096 )
    {
        fail(kExitUsage, "archive-create requires 'entries': 1..4096 {name, path, sha256}");
    }
    const fs::path outputPath = args[1];
    const std::string ext = lower(outputPath.extension().string());
    if ( ext != ".gob" && ext != ".goo" )
    {
        fail(kExitUsage, "archive-create output must end in .gob or .goo");
    }
    checkNewOutputTarget(fs::path(), outputPath, false);
    sed::assets::RuntimeArchiveResult built;
    try
    {
        sed::assets::RuntimeArchiveBuilder builder(entries->array.size());
        std::vector<std::string> seen;
        for ( const Json& item : entries->array )
        {
            if ( !item.isObject() )
            {
                fail(kExitUsage, "archive-create entries must be objects");
            }
            std::string name = requiredString(item, "name", "archive-create entry");
            // Retain protocol precedence: each destination is admitted before
            // reading its source; payload validation precedes the next row.
            try
            {
                name = sed::assets::canonicalRuntimeGobEntryName(name);
            }
            catch ( const std::invalid_argument& error )
            {
                failCoded(kExitUsage, "invalidArchiveEntryName", error.what());
            }
            if ( std::find(seen.begin(), seen.end(), name) != seen.end() )
            {
                failCoded(kExitRefusal, "duplicateArchiveEntry", "duplicateArchiveEntry: '" + name
                    + "' is named twice (names are case-insensitive)");
            }
            seen.push_back(name);
            Json bound = Json::makeObject();
            if ( const Json* p = item.find("path") )
            {
                bound.set("path", *p);
            }
            if ( const Json* s = item.find("sha256") )
            {
                bound.set("sha256", *s);
            }
            if ( const Json* p = item.find("path"); p && p->type == Json::Type::String )
            {
                std::error_code ec;
                const auto absEntry = fs::absolute(fs::path(p->str), ec);
                const auto absOut = fs::absolute(outputPath, ec);
                if ( !ec && absEntry == absOut )
                {
                    fail(kExitRefusal, "output must differ from every entry's source file");
                }
            }
            BoundFile file = readBoundFile(bound, "archive-create entry", 256u << 20);
            builder.add({std::move(name), std::move(file.bytes)});
        }
        built = builder.finish();
    }
    catch ( const sed::assets::RuntimeArchiveError& error )
    {
        using Code = sed::assets::RuntimeArchiveErrorCode;
        switch ( error.code() )
        {
        case Code::InvalidEntryName:
            failCoded(kExitUsage, "invalidArchiveEntryName", error.what());
        case Code::DuplicateEntry:
            failCoded(kExitRefusal, "duplicateArchiveEntry", error.what());
        case Code::ArchiveTooLarge:
            failCoded(kExitRefusal, "archiveTooLarge", error.what());
        case Code::InvalidEntry:
            failCoded(kExitInput, "invalidArchiveEntry", error.what());
        case Code::InvalidRequest:
            fail(kExitUsage, error.what());
        case Code::SourceTooLarge:
        case Code::Readback:
            fail(kExitInput, error.what());
        }
        fail(kExitInput, error.what());
    }
    Json rows = Json::makeArray();
    for ( const auto& entry : built.entries )
    {
        Json row = Json::makeObject();
        row.set("name", Json::makeString(entry.name));
        row.set("bytes", Json::makeNumber(static_cast<double>(entry.bytes)));
        row.set("sha256", Json::makeString(entry.sha256));
        row.set("readBack", Json::makeString(entry.readBack));
        rows.array.push_back(std::move(row));
    }
    Json warnings = Json::makeArray();
    for ( const auto& warning : built.warnings )
    {
        warnings.array.push_back(Json::makeString(warning));
    }
    const auto& bytes = built.outputData;
    checkNewOutputTarget(fs::path(), outputPath, false);
    writeNewFileAtomic(outputPath, bytes);
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("archive-create"));
    out.set("output", Json::makeString(outputPath.string()));
    out.set("outputSha256", Json::makeString(sha256Hex(bytes)));
    out.set("archiveSha256", Json::makeString(sha256Hex(bytes)));
    out.set("bytes", Json::makeNumber(static_cast<double>(bytes.size())));
    out.set("entries", std::move(rows));
    out.set("warnings", std::move(warnings));
    return out;
}

Json cmdCogCheck(const std::vector<std::string>& args)
{
    if (args.size() < 2)
        fail(kExitUsage, "cog-check requires <file.cog> <jk|mots|ijim|droidworks> [--strict]");
    bool strict = false;
    for (std::size_t i = 2; i < args.size(); ++i)
    {
        if (args[i] == "--strict") strict = true;
        else fail(kExitUsage, "cog-check unknown option: " + args[i]);
    }
    const auto target = sed::assets::parseCogPreflightTarget(args[1]);
    if (!target)
        fail(kExitUsage, "cog-check target must be jk, mots, ijim or droidworks");
    const std::string text = readFileBytes(fs::path(args[0]));
    // E-11: lexical COG preflight against the measured verb/message
    // registries. This is not a compiler: it reports availability and
    // inventory findings, never rewrites or executes the script.
    const sed::assets::CogPreflightResult result = sed::assets::runCogPreflight(
        fs::path(args[0]).filename().string(), text, *target,
        sed::assets::CogPreflightOptions{ strict });
    const auto stringArray = [](const std::vector<std::string>& values) {
        Json array = Json::makeArray();
        for (const std::string& value : values) array.array.push_back(Json::makeString(value));
        return array;
    };
    const auto callArray = [](const auto& calls) {
        Json array = Json::makeArray();
        for (const auto& call : calls)
        {
            Json entry = Json::makeObject();
            entry.set("name", Json::makeString(call.name));
            Json lines = Json::makeArray();
            for (const std::int32_t line : call.lines)
                lines.array.push_back(Json::makeNumber(static_cast<double>(line)));
            entry.set("lines", std::move(lines));
            array.array.push_back(std::move(entry));
        }
        return array;
    };
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("cog-check"));
    appendCogRegistry(out, *target);
    out.set("measured", Json::makeBool(result.measured));
    out.set("method", Json::makeString(result.method));
    out.set("sourceSha256", Json::makeString(result.sourceSha256));
    out.set("calls", Json::makeNumber(static_cast<double>(result.calls.size())));
    out.set("absentCalls", callArray(result.absentCalls));
    out.set("absentMessages", stringArray(result.absentMessages));
    out.set("duplicateLabels", callArray(result.duplicateLabels));
    out.set("missingMessageHandlers", stringArray(result.missingMessageHandlers));
    out.set("undeclaredIdentifiers", stringArray(result.undeclaredIdentifiers));
    out.set("warnings", stringArray(result.warnings));
    out.set("availabilityFindings",
        Json::makeNumber(static_cast<double>(result.availabilityFindings)));
    Json hazards = Json::makeArray();
    for (const auto& h : sed::level::lintCogSourceHazards(fs::path(args[0]).filename().string(), text, *target))
    {
        Json row = Json::makeObject();
        row.set("severity", Json::makeString(
            h.severity == sed::assets::CogDiagnosticSeverity::error ? "error"
            : h.severity == sed::assets::CogDiagnosticSeverity::warning ? "warning" : "note"));
        row.set("code", Json::makeString(h.code));
        row.set("line", Json::makeNumber(static_cast<double>(h.line)));
        row.set("message", cogReportText(h.message));
        hazards.array.push_back(std::move(row));
    }
    out.set("hazards", std::move(hazards));
    out.set("strictFailure", Json::makeBool(result.strictFailure));
    if (result.strictFailure)
    {
        const std::string message = "cogPreflightFindings: strict preflight found absent verbs or messages";
        out.set("ok", Json::makeBool(false));
        out.set("exitCode", Json::makeNumber(kExitRefusal));
        out.set("code", Json::makeString("cogPreflightFindings"));
        out.set("errorCode", Json::makeString("cogPreflightFindings"));
        out.set("error", Json::makeString(message));
        throw AgentError{ kExitRefusal, message, "cogPreflightFindings", std::move(out), true };
    }
    return out;
}

Json cmdCogCompile(const std::vector<std::string>& args)
{
    if (args.size() < 2)
        fail(kExitUsage, "cog-compile requires <file.cog> <jk|mots|ijim|droidworks> [--strict] [--listing]");
    bool strict = false;
    bool listing = false;
    for (std::size_t i = 2; i < args.size(); ++i)
    {
        if (args[i] == "--strict") strict = true;
        else if (args[i] == "--listing") listing = true;
        else fail(kExitUsage, "cog-compile unknown option: " + args[i]);
    }
    const auto target = sed::assets::parseCogPreflightTarget(args[1]);
    if (!target)
        fail(kExitUsage, "cog-compile target must be jk, mots, ijim or droidworks");
    const std::string text = readFileBytes(fs::path(args[0]));
    // Compile against the declared profile without running any code.
    const sed::assets::CogCompileResult result =
        sed::assets::compileCog(fs::path(args[0]).filename().string(), text, *target);
    Json diagnostics = Json::makeArray();
    for (const auto& d : result.diagnostics)
    {
        diagnostics.array.push_back(cogDiagnosticRow(d));
    }
    Json handlers = Json::makeArray();
    for (const auto& h : result.handlers)
    {
        Json entry = Json::makeObject();
        entry.set("message", cogReportText(h.message));
        entry.set("messageId", Json::makeNumber(static_cast<double>(h.messageId)));
        entry.set("address", Json::makeNumber(static_cast<double>(h.address)));
        handlers.array.push_back(std::move(entry));
    }
    const auto limit = [](const std::size_t used, const std::size_t max) {
        Json entry = Json::makeObject();
        entry.set("used", Json::makeNumber(static_cast<double>(used)));
        entry.set("limit", Json::makeNumber(static_cast<double>(max)));
        return entry;
    };
    Json limits = Json::makeObject();
    limits.set("symbols", limit(result.limits.symbols, result.limits.symbolLimit));
    limits.set("links", limit(result.limits.links, result.limits.linkLimit));
    limits.set("handlers", limit(result.limits.handlers, result.limits.handlerLimit));
    limits.set("labels", limit(result.limits.labels, result.limits.labelLimit));
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("cog-compile"));
    appendCogRegistry(out, *target);
    out.set("analysisProfile", Json::makeString(cogAnalysisProfile(*target)));
    out.set("signatureChecks", Json::makeBool(sed::assets::cogHasClassicProfile(*target)));
    if (!sed::assets::cogHasClassicProfile(*target))
        out.set("scope", Json::makeString("Measured registrations and RED's shared grammar. "
            "Loads means parsed by RED. Native loader and execution are unverified."));
    out.set("sourceSha256", Json::makeString(result.sourceSha256));
    out.set("loads", Json::makeBool(result.loads));
    out.set("flags", Json::makeNumber(static_cast<double>(result.flags)));
    out.set("errors", Json::makeNumber(static_cast<double>(result.count(sed::assets::CogDiagnosticSeverity::error))));
    out.set("warnings", Json::makeNumber(static_cast<double>(result.count(sed::assets::CogDiagnosticSeverity::warning))));
    out.set("diagnostics", std::move(diagnostics));
    out.set("handlers", std::move(handlers));
    out.set("limits", std::move(limits));
    out.set("codeWords", Json::makeNumber(static_cast<double>(result.code.size())));
    if (listing) out.set("listing", cogReportText(result.disassembly));
    if ( strict && (!result.loads || result.count(sed::assets::CogDiagnosticSeverity::error) > 0) )
    {
        const std::string message = "cogCompileErrors: the script has compile errors (see report)";
        out.set("ok", Json::makeBool(false));
        out.set("exitCode", Json::makeNumber(kExitRefusal));
        out.set("code", Json::makeString("cogCompileErrors"));
        out.set("errorCode", Json::makeString("cogCompileErrors"));
        out.set("error", Json::makeString(message));
        throw AgentError{ kExitRefusal, message, "cogCompileErrors", std::move(out), true };
    }
    return out;
}

std::filesystem::path& agentExecutable()
{
    static std::filesystem::path path;
    return path;
}

std::filesystem::path cogTemplateLibraryOrFail(const std::vector<std::string>& args, const std::size_t libraryArg)
{
    std::vector<fs::path> candidates;
    if (args.size() > libraryArg) candidates.push_back(args[libraryArg]);
    if (const char* env = std::getenv("RED_DATA_DIR")) candidates.push_back(fs::path(env) / "cog_templates");
    std::error_code ec;
    if (!agentExecutable().empty())
    {
        const fs::path exe = fs::weakly_canonical(agentExecutable(), ec);
        if (!ec) candidates.push_back(exe.parent_path() / "data" / "cog_templates");
    }
    candidates.push_back(fs::current_path(ec) / "data" / "cog_templates");
#ifdef RED_SOURCE_DATA_DIR
    candidates.push_back(fs::path(RED_SOURCE_DATA_DIR) / "cog_templates");
#endif
    const auto found = sed::assets::findCogTemplateLibrary(candidates);
    if (!found)
        fail(kExitInput, "RED's COG template library (data/cog_templates) isn't beside red-agent; pass its folder or set RED_DATA_DIR");
    return *found;
}

// cog-templates: the template library, or one set in detail.
Json cmdCogTemplates(const std::vector<std::string>& args)
{
    const fs::path library = cogTemplateLibraryOrFail(args, 1);
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("cog-templates"));
    out.set("library", Json::makeString(library.string()));
    const auto describe = [&](const sed::assets::CogTemplateSet& set, const bool detail) {
        Json row = Json::makeObject();
        row.set("id", Json::makeString(set.id));
        row.set("title", Json::makeString(set.title));
        row.set("kind", Json::makeString(set.kind));
        row.set("modes", Json::makeString(set.modes));
        row.set("summary", Json::makeString(set.summary));
        Json scripts = Json::makeArray();
        for (const auto& script : set.scripts)
        {
            Json s = Json::makeObject();
            s.set("file", Json::makeString(script.file));
            s.set("role", Json::makeString(script.role));
            s.set("bindings", Json::makeString(sed::assets::cogTemplateBindings(library, script)));
            scripts.array.push_back(std::move(s));
        }
        row.set("scripts", std::move(scripts));
        Json templates = Json::makeArray();
        for (const auto& name : set.templates) templates.array.push_back(Json::makeString(name));
        row.set("templates", std::move(templates));
        if (detail)
        {
            Json files = Json::makeArray();
            for (const auto& file : sed::assets::cogTemplateUserFiles(library, set)) files.array.push_back(Json::makeString(file));
            row.set("userFiles", std::move(files));
            Json rows = Json::makeArray();
            for (const auto& r : sed::assets::cogTemplateRows(library, set)) rows.array.push_back(Json::makeString(r));
            row.set("templateRows", std::move(rows));
            Json named = Json::makeArray();
            for (const auto& n : sed::assets::cogTemplateNamedTemplates(library, set)) named.array.push_back(Json::makeString(n));
            row.set("namedTemplates", std::move(named));
            row.set("credits", Json::makeString(set.credits));
        }
        return row;
    };
    if (!args.empty() && !args[0].empty() && args[0] != "-")
    {
        const auto* set = sed::assets::findCogTemplateSet(args[0]);
        if (!set) fail(kExitUsage, "cog-templates: unknown set; run cog-templates for the list");
        out.set("set", describe(*set, true));
        return out;
    }
    Json sets = Json::makeArray();
    for (const auto& set : sed::assets::cogTemplateCatalog()) sets.array.push_back(describe(set, false));
    out.set("sets", std::move(sets));
    return out;
}

// cog-template-write: copies a set's scripts, template rows and notes into a project.
Json cmdCogTemplateWrite(const std::vector<std::string>& args)
{
    if (args.size() < 2) fail(kExitUsage, "cog-template-write requires <set> <project-folder> [library-folder]");
    const auto* set = sed::assets::findCogTemplateSet(args[0]);
    if (!set) fail(kExitUsage, "cog-template-write: unknown set; run cog-templates for the list");
    const fs::path library = cogTemplateLibraryOrFail(args, 2);
    const auto copy = sed::assets::copyCogTemplateSet(library, *set, args[1]);
    if (!copy.error.empty()) fail(kExitInput, copy.error);
    const auto list = [](const std::vector<fs::path>& paths) {
        Json out = Json::makeArray();
        for (const auto& p : paths) out.array.push_back(Json::makeString(p.string()));
        return out;
    };
    if (!copy.conflicts.empty())
        failCoded(kExitRefusal, "cogTemplateConflict", "cogTemplateConflict: these files already exist with different contents, so nothing was written: "
            + toJsonString(list(copy.conflicts)));
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("cog-template-write"));
    out.set("set", Json::makeString(set->id));
    out.set("written", list(copy.written));
    out.set("unchanged", list(copy.unchanged));
    return out;
}

Json hierarchyIssuesJson(const std::vector<sed::assets::HierarchyIssue>& issues)
{
    Json out = Json::makeArray();
    for (const auto& issue : issues)
    {
        Json row = Json::makeObject();
        row.set("severity", Json::makeString(issue.severity));
        row.set("code", Json::makeString(issue.code));
        row.set("message", Json::makeString(issue.message));
        if (issue.node >= 0) row.set("node", Json::makeNumber(static_cast<double>(issue.node)));
        out.array.push_back(std::move(row));
    }
    return out;
}

sed::assets::Model3do loadRawModel(const fs::path& path, std::string* bytesOut = nullptr)
{
    const std::string bytes = readFileBytes(path);
    if (bytesOut) *bytesOut = bytes;
    try
    {
        std::istringstream in(bytes);
        sed::assets::Model3doLoadOptions raw;
        raw.applyHierarchyTransforms = false;
        return sed::assets::loadFrom3DO(in, raw);
    }
    catch (const std::exception& e)
    {
        fail(kExitInput, std::string("cannot open 3DO file: ") + e.what());
    }
}

Json vectorJson(const sed::TVector& v)
{
    Json out = Json::makeArray();
    for (const double c : { v.x, v.y, v.z }) out.array.push_back(Json::makeNumber(c));
    return out;
}

// Read-only family audit. Paths are explicit so a report never assumes archive
// precedence or pairs unrelated animations with every selected model.
Json cmdModelLint(const std::vector<std::string>& args)
{
    if (args.empty() || args.size() > 34)
        fail(kExitUsage, "model-lint requires [--check-materials] [--parsec] and 1 to 32 .3do/.mat paths");
    bool checkMaterials = false;
    bool parsecAudit = false;
    std::size_t argIndex = 0;
    while ( argIndex < args.size() && args[argIndex].starts_with("--") )
    {
        if ( args[argIndex] == "--check-materials" ) checkMaterials = true;
        else if ( args[argIndex] == "--parsec" ) parsecAudit = true;
        else fail(kExitUsage, "Unknown model-lint option: " + args[argIndex]);
        ++argIndex;
    }
    if ( argIndex >= args.size() || (args.size() - argIndex) > 32 )
        fail(kExitUsage, "model-lint requires 1 to 32 .3do/.mat paths");
    std::set<std::string> paths(args.begin() + static_cast<std::ptrdiff_t>(argIndex), args.end());
    std::set<std::string> materials, duplicateMaterials;
    Json assets = Json::makeArray();
    bool hasModel = false;
    bool clean = true;
    bool truncated = false;
    std::size_t remaining = 1024;
    const auto pathFromArg = [](const std::string& path) {
        if (!isUtf8PathText(path)) fail(kExitUsage, "model-lint paths must be valid UTF-8 without NUL bytes");
        return pathFromUtf8(path);
    };
    for (const auto& path : paths)
    {
        const auto ext = lower(pathForDiagnostic(pathFromArg(path).extension()));
        if (ext != ".mat" && ext != ".3do") fail(kExitUsage, "model-lint accepts only .3do and .mat paths");
        hasModel |= ext == ".3do";
        if (ext == ".mat")
        {
            const auto name = lower(pathForDiagnostic(pathFromArg(path).filename()));
            if (!materials.insert(name).second) duplicateMaterials.insert(name);
        }
    }
    if (!hasModel) fail(kExitUsage, "model-lint requires at least one .3do");
    std::set<std::string> validMaterials;
    const auto runAsset = [&](const std::string& path, bool isModel) {
        Json asset = Json::makeObject();
        asset.set("path", Json::makeString(path));
        Json issues = Json::makeArray();
        const auto emit = [&](Json row, bool error) {
            if (error) clean = false;
            if (remaining == 0) { truncated = true; return; }
            --remaining;
            issues.array.push_back(std::move(row));
        };
        const auto issue = [&](const char* code, const std::string& message,
                               std::initializer_list<std::pair<const char*, std::size_t>> location = {}) {
            Json row = Json::makeObject();
            row.set("severity", Json::makeString("error"));
            row.set("code", Json::makeString(code));
            row.set("message", Json::makeString(isValidJsonUtf8(message) ? message : "Invalid resource data"));
            for (auto [field, value] : location) row.set(field, Json::makeNumber(static_cast<double>(value)));
            emit(std::move(row), true);
        };
        std::optional<std::size_t> geoset;
        try
        {
            const auto bytes = readFileBytes(pathFromArg(path), 8u * 1024u * 1024u);
            asset.set("inputSha256", Json::makeString(sha256Hex(bytes)));
            const auto data = std::as_bytes(std::span(bytes.data(), bytes.size()));
            if (!isModel)
            {
                // Source bytes already bound the number of stored mip-zero pixels.
                const auto cel = sed::assets::MatFile::inspectPreviewCel(data, data.size());
                validMaterials.insert(lower(pathForDiagnostic(pathFromArg(path).filename())));
                if (cel.storedMipLevels > sed::assets::kRetailMatMipLevels)
                    issue("retailMipLimit", "mipLevels: " + std::to_string(cel.storedMipLevels) + " > "
                        + std::to_string(sed::assets::kRetailMatMipLevels));
            }
            else
            {
                std::size_t lodCount = 1;
                for (std::size_t lod = 0; lod < lodCount; ++lod)
                {
                    geoset = lod;
                    const auto model = sed::assets::loadFrom3DO(data, {
                        .lod = static_cast<std::int32_t>(lod),
                        .applyHierarchyTransforms = false,
                        .auditSourceRecords = true
                    });
                    if (lod == 0)
                    {
                        if (model.version != 2.1 && model.version != 2.3)
                            issue("modelVersion", "Expected native 3DO version 2.1 or 2.3");
                        if (model.meshes.empty())
                            issue("missingMeshes", "No mesh records were loaded", {{"geoset", lod}});
                        if (model.geosetCount > 8)
                            issue("geosetAuditLimit", "This audit checks at most eight geosets");
                        lodCount = std::clamp(model.geosetCount, std::size_t{1}, std::size_t{8});
                        if (checkMaterials || !materials.empty())
                        {
                            for (std::size_t m = 0; m < model.materials.size(); ++m)
                            {
                                const auto name = lower(model.materials[m]);
                                if (duplicateMaterials.contains(name))
                                    issue("ambiguousMaterial", model.materials[m], {{"material", m}});
                                else if (!validMaterials.contains(name))
                                    issue(materials.contains(name) ? "invalidMaterial" : "missingSelectedMaterial",
                                        model.materials[m], {{"material", m}});
                            }
                        }
                    }
                    for (const auto& entry : sed::assets::validateModelHierarchy(model))
                    {
                        Json row = Json::makeObject();
                        row.set("severity", Json::makeString(entry.severity));
                        row.set("code", Json::makeString(entry.code));
                        row.set("message", Json::makeString(isValidJsonUtf8(entry.message) ? entry.message : "Invalid hierarchy data"));
                        row.set("geoset", Json::makeNumber(static_cast<double>(lod)));
                        if (entry.node >= 0) row.set("node", Json::makeNumber(entry.node));
                        emit(std::move(row), entry.severity == "error");
                    }
                    for (const auto& limit : sed::assets::model3doEngineLimitIssues(model))
                    {
                        if (limit.what != "faceVertices")
                            issue("retailMeshLimit", limit.what + ": " + std::to_string(limit.count)
                                + " > " + std::to_string(limit.limit), {{"geoset", lod}, {"sourceMesh", limit.mesh}});
                    }
                    for (std::size_t mesh = 0; mesh < model.meshes.size(); ++mesh)
                    {
                        const auto& src = model.meshes[mesh];
                        for (std::size_t face = 0; face < src.faces.size(); ++face)
                        {
                            const auto& polygon = src.faces[face];
                            const std::initializer_list<std::pair<const char*, std::size_t>> where = {{"geoset", lod},
                                {"sourceMesh", mesh}, {"face", face}};
                            if (polygon.vertices.size() > sed::assets::kModel3doMaxFaceVertices)
                                issue("retailFaceLimit", "Face exceeds the retail corner limit", where);
                            if (polygon.vertices.size() < 3)
                                issue("tooFewCorners", "Face has fewer than three corners", where);
                            if (polygon.material < -1 || (polygon.material >= 0
                                && static_cast<std::size_t>(polygon.material) >= model.materials.size()))
                                issue("badMaterialIndex", "Face material slot is out of range", where);
                            for (std::size_t c = 0; c < polygon.vertices.size(); ++c)
                            {
                                const auto v = polygon.vertices[c];
                                if (v < 0 || static_cast<std::size_t>(v) >= src.vertices.size())
                                    issue("badVertexIndex", "Position index " + std::to_string(v) + " is out of range",
                                        {{"geoset", lod}, {"sourceMesh", mesh}, {"face", face}, {"corner", c}});
                            }
                            const bool checkUv = !src.texVertices.empty()
                                || polygon.geo >= static_cast<std::int32_t>(sed::TGeoMode::Texture);
                            for (std::size_t c = 0; c < polygon.texVertices.size(); ++c)
                            {
                                const auto uv = polygon.texVertices[c];
                                if ( checkUv && (uv < 0 || static_cast<std::size_t>(uv) >= src.texVertices.size()) )
                                    issue("badTextureVertexIndex", "UV index " + std::to_string(uv) + " is out of range",
                                        {{"geoset", lod}, {"sourceMesh", mesh}, {"face", face}, {"corner", c}});
                            }
                        }
                    }
                    if ( parsecAudit )
                    {
                        sed::assets::ModelParsecOptions parsecOpts{};
                        const auto parsecRep = sed::assets::auditModel3doParsec(
                            model, parsecOpts, static_cast<std::int32_t>(lod));
                        for ( const auto& pIssue : parsecRep.issues )
                        {
                            Json row = Json::makeObject();
                            const char* sev = pIssue.severity == sed::assets::ModelLintSeverity::Error ? "error"
                                : (pIssue.severity == sed::assets::ModelLintSeverity::Warning ? "warning" : "note");
                            row.set("severity", Json::makeString(sev));
                            row.set("code", Json::makeString("parsec." + pIssue.code));
                            row.set("message", Json::makeString(
                                isValidJsonUtf8(pIssue.message) ? pIssue.message : "Parsec model diagnostic"));
                            row.set("geoset", Json::makeNumber(static_cast<double>(lod)));
                            if ( pIssue.mesh >= 0 ) row.set("sourceMesh", Json::makeNumber(pIssue.mesh));
                            if ( pIssue.face >= 0 ) row.set("face", Json::makeNumber(pIssue.face));
                            if ( pIssue.node >= 0 ) row.set("node", Json::makeNumber(pIssue.node));
                            emit(std::move(row), pIssue.severity == sed::assets::ModelLintSeverity::Error);
                        }
                    }
                }
            }
        }
        catch (const AgentError& e) { issue("assetReadFailed", e.message); }
        catch (const std::exception& e)
        {
            if (geoset) issue("assetParseFailed", e.what(), {{"geoset", *geoset}});
            else issue("assetParseFailed", e.what());
        }
        asset.set("issues", std::move(issues));
        assets.array.push_back(std::move(asset));
    };
    // Check candidates before resolving references; order remains stable within each type.
    for (const auto& path : paths) if (lower(pathForDiagnostic(pathFromArg(path).extension())) == ".mat") runAsset(path, false);
    for (const auto& path : paths) if (lower(pathForDiagnostic(pathFromArg(path).extension())) == ".3do") runAsset(path, true);
    Json result = Json::makeObject();
    result.set("ok", Json::makeBool(true));
    result.set("command", Json::makeString("model-lint"));
    result.set("passed", Json::makeBool(clean));
    result.set("truncated", Json::makeBool(truncated));
    result.set("runtimeVerified", Json::makeBool(false));
    result.set("assets", std::move(assets));
    return result;
}



// model-hierarchy: a 3DO's node tree and what's wrong with it.
Json cmdModelHierarchy(const std::vector<std::string>& args)
{
    if (args.empty()) fail(kExitUsage, "model-hierarchy requires <model.3do>");
    std::string bytes;
    const auto model = loadRawModel(args[0], &bytes);
    Json nodes = Json::makeArray();
    for (const auto& row : sed::assets::modelHierarchyRows(model))
    {
        const auto& node = model.nodes[static_cast<std::size_t>(row.node)];
        Json n = Json::makeObject();
        n.set("node", Json::makeNumber(static_cast<double>(row.node)));
        n.set("depth", Json::makeNumber(static_cast<double>(row.depth)));
        n.set("name", Json::makeString(node.name));
        n.set("parent", Json::makeNumber(static_cast<double>(node.parent)));
        n.set("mesh", Json::makeNumber(static_cast<double>(node.mesh)));
        if (node.mesh >= 0 && static_cast<std::size_t>(node.mesh) < model.meshes.size())
            n.set("meshName", Json::makeString(model.meshes[static_cast<std::size_t>(node.mesh)].name));
        n.set("position", vectorJson(node.position));
        n.set("rotation", vectorJson(node.rotation));
        n.set("pivot", vectorJson(node.pivot));
        nodes.array.push_back(std::move(n));
    }
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("model-hierarchy"));
    out.set("inputSha256", Json::makeString(sha256Hex(bytes)));
    out.set("meshes", Json::makeNumber(static_cast<double>(model.meshes.size())));
    out.set("nodes", std::move(nodes));
    out.set("issues", hierarchyIssuesJson(sed::assets::validateModelHierarchy(model)));
    return out;
}

// model-hierarchy-edit: rename, reparent, move, add and remove hierarchy nodes; writes a fresh 3DO.
Json cmdModelHierarchyEdit(const std::vector<std::string>& args)
{
    if (args.size() < 3) fail(kExitUsage, "model-hierarchy-edit requires <model.3do> <request.json|-> <new-output.3do>");
    std::string bytes;
    auto model = loadRawModel(args[0], &bytes);
    const Json request = readRequest(args[1]);
    if (!request.isObject()) fail(kExitUsage, "model-hierarchy-edit request must be a JSON object");
    checkSchemaVersion(request);
    if (lower(requiredString(request, "inputSha256", "model-hierarchy-edit request")) != sha256Hex(bytes))
        fail(kExitConflict, "model-hierarchy-edit inputSha256 does not match (stale file): " + args[0]);
    const Json* ops = request.find("operations");
    if (!ops || ops->type != Json::Type::Array || ops->array.empty())
        fail(kExitUsage, "model-hierarchy-edit requires 'operations'");
    const auto vec = [](const Json& op, const char* key) -> std::optional<sed::TVector> {
        const Json* j = op.find(key);
        if (!j) return std::nullopt;
        if (j->type != Json::Type::Array || j->array.size() != 3 || std::any_of(j->array.begin(), j->array.end(),
                [](const Json& c) { return c.type != Json::Type::Number; }))
            fail(kExitUsage, std::string("'") + key + "' must be [x, y, z]");
        return sed::TVector{ j->array[0].number, j->array[1].number, j->array[2].number };
    };
    for (const Json& op : ops->array)
    {
        if (!op.isObject()) fail(kExitUsage, "model-hierarchy-edit operations must be objects");
        const std::string name = requiredString(op, "op", "model-hierarchy-edit operation");
        const auto node = [&] { return static_cast<std::int32_t>(requiredInt(op, "node", "model-hierarchy-edit operation")); };
        std::optional<sed::assets::HierarchyIssue> problem;
        if (name == "rename") problem = sed::assets::renameModelNode(model, node(), requiredString(op, "name", "rename"));
        else if (name == "reparent")
            problem = sed::assets::reparentModelNode(model, node(), static_cast<std::int32_t>(requiredInt(op, "parent", "reparent")));
        else if (name == "setTransform")
            problem = sed::assets::setModelNodeTransform(model, node(), vec(op, "position"), vec(op, "rotation"), vec(op, "pivot"));
        else if (name == "addNode")
            problem = sed::assets::addModelNode(model, static_cast<std::int32_t>(requiredInt(op, "parent", "addNode")),
                op.find("mesh") ? static_cast<std::int32_t>(requiredInt(op, "mesh", "addNode")) : -1, requiredString(op, "name", "addNode"));
        else if (name == "removeNode") problem = sed::assets::removeModelNode(model, node());
        else fail(kExitUsage, "model-hierarchy-edit op must be rename, reparent, setTransform, addNode or removeNode");
        if (problem) failCoded(kExitRefusal, problem->code, problem->code + ": " + problem->message);
    }
    const auto issues = sed::assets::validateModelHierarchy(model);
    for (const auto& issue : issues)
    {
        if (issue.severity == "error") failCoded(kExitRefusal, issue.code, issue.code + ": " + issue.message);
    }
    std::string text;
    try
    {
        text = sed::assets::saveTo3DO(model);
    }
    catch (const std::exception& e)
    {
        failCoded(kExitRefusal, "modelNotWritable", std::string("modelNotWritable: ") + e.what());
    }
    const fs::path outputPath = args[2];
    checkNewOutputTarget(args[0], outputPath, true);
    writeNewFileAtomic(outputPath, text);
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("model-hierarchy-edit"));
    out.set("nodes", Json::makeNumber(static_cast<double>(model.nodes.size())));
    out.set("issues", hierarchyIssuesJson(issues));
    out.set("outputSha256", Json::makeString(sha256Hex(text)));
    out.set("output", Json::makeString(outputPath.string()));
    return out;
}

// key-from-model: a KEY with a rest-pose track for every hierarchy node.
Json cmdKeyFromModel(const std::vector<std::string>& args)
{
    if (args.size() < 2) fail(kExitUsage, "key-from-model requires <model.3do> <new-output.key> [frames] [fps]");
    const auto model = loadRawModel(args[0]);
    if (model.nodes.empty()) failCoded(kExitRefusal, "noHierarchy", "noHierarchy: the model has no hierarchy to animate");
    const auto number = [&](const std::size_t i, const double fallback, const double low, const double high) {
        if (args.size() <= i) return fallback;
        char* end = nullptr;
        const double v = std::strtod(args[i].c_str(), &end);
        if (!end || *end || !std::isfinite(v) || v < low || v > high)
            fail(kExitUsage, "key-from-model frames must be 1 to 100000 and fps 1 to 1000");
        return v;
    };
    const auto frames = static_cast<std::int32_t>(number(2, 30, 1, 100000));
    const double fps = number(3, 15, 1, 1000);
    const auto key = sed::assets::keyFromModel(model, frames, fps);
    const std::string text = sed::assets::saveToKEYText(key);
    const fs::path outputPath = args[1];
    checkNewOutputTarget(args[0], outputPath, true);
    writeNewFileAtomic(outputPath, text);
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("key-from-model"));
    out.set("tracks", Json::makeNumber(static_cast<double>(key.nodes.size())));
    out.set("frames", Json::makeNumber(frames));
    out.set("fps", Json::makeNumber(fps));
    out.set("outputSha256", Json::makeString(sha256Hex(text)));
    out.set("output", Json::makeString(outputPath.string()));
    return out;
}

// assistant-script: writes one of the scripts RED's assistants place (red_goals.cog, red_cutscene.cog).
Json cmdAssistantScript(const std::vector<std::string>& args)
{
    if (args.size() < 2) fail(kExitUsage, "assistant-script requires <red_goals.cog|red_cutscene.cog> <new-output.cog>");
    const std::string_view text = sed::level::assistantScriptText(args[0]);
    if (text.empty()) fail(kExitUsage, "assistant-script knows red_goals.cog and red_cutscene.cog");
    const fs::path outputPath = args[1];
    checkNewOutputTarget(fs::path{}, outputPath, false);
    writeNewFileAtomic(outputPath, text);
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("assistant-script"));
    out.set("script", Json::makeString(lower(args[0])));
    out.set("outputSha256", Json::makeString(sha256Hex(std::string(text))));
    out.set("output", Json::makeString(outputPath.string()));
    return out;
}

// assistant-check: runs a placed assistant COG in the COG runtime with its kind's scenario.
Json cmdAssistantCheck(const std::vector<std::string>& args)
{
    if (args.empty()) fail(kExitUsage, "assistant-check requires <request.json|->");
    const Json request = readRequest(args[0]);
    if (!request.isObject()) fail(kExitUsage, "assistant-check request must be a JSON object");
    for (const auto& [key, value] : request.object)
    {
        (void)value;
        if (key != "schemaVersion" && key != "level" && key != "kind" && key != "cog" && key != "script" && key != "target"
            && key != "strict")
            fail(kExitUsage, "Unknown field '" + key + "' in assistant-check request");
    }
    checkSchemaVersion(request);
    const auto kind = sed::level::parseAssistantKind(requiredString(request, "kind", "assistant-check request"));
    if (!kind) fail(kExitUsage, "assistant-check kind must be door, elevator, switch, objectives or cutscene");
    const auto target = sed::assets::parseCogPreflightTarget(
        request.find("target") ? requiredString(request, "target", "assistant-check request") : "jk");
    if (!target || !sed::assets::cogHasClassicProfile(*target)) fail(kExitUsage, "assistant-check target must be jk or mots");
    const Json* levelJson = request.find("level");
    if (!levelJson) fail(kExitUsage, "assistant-check requires 'level' {path, sha256}");
    const std::string path = requiredString(*levelJson, "path", "assistant-check level");
    const OpenedDocument doc = openDocument(path);
    if (doc.inputSha256 != lower(requiredString(*levelJson, "sha256", "assistant-check level")))
        fail(kExitConflict, "assistant-check level sha256 does not match (stale file): " + path);
    const long long cog = requiredInt(request, "cog", "assistant-check request");
    if (cog < 0 || static_cast<std::size_t>(cog) >= doc.level.cogs.size()) fail(kExitInput, "assistant-check cog is out of range");
    std::string text;
    if (const Json* script = request.find("script")) text = readBoundFile(*script, "assistant-check script", 4u << 20).bytes;
    else text = std::string(sed::level::assistantScriptText(doc.level.cogs[static_cast<std::size_t>(cog)].name));
    if (text.empty()) fail(kExitUsage, "assistant-check needs 'script' {path, sha256} for a stock script");
    const auto check = sed::level::checkAssistant(doc.level, *kind, static_cast<std::int32_t>(cog), text, *target);
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("assistant-check"));
    out.set("kind", Json::makeString(std::string(sed::level::assistantKindName(*kind))));
    out.set("passed", Json::makeBool(check.passed));
    Json expectations = Json::makeArray();
    for (const auto& line : check.expectations) expectations.array.push_back(Json::makeString(line));
    out.set("expectations", std::move(expectations));
    Json timeline = Json::makeArray();
    for (const auto& line : check.timeline) timeline.array.push_back(Json::makeString(line));
    out.set("timeline", std::move(timeline));
    Json unsimulated = Json::makeArray();
    for (const auto& line : check.unsimulated) unsimulated.array.push_back(Json::makeString(line));
    out.set("unsimulated", std::move(unsimulated));
    Json breakpoints = Json::makeArray();
    for (const auto& event : check.breakpoints)
    {
        Json item = Json::makeObject();
        item.set("time", Json::makeNumber(event.time));
        item.set("message", Json::makeString(event.message));
        item.set("cog", Json::makeNumber(event.cog));
        item.set("senderType", Json::makeNumber(event.senderType));
        item.set("senderRef", Json::makeNumber(event.senderRef));
        item.set("sourceType", Json::makeNumber(event.sourceType));
        item.set("sourceRef", Json::makeNumber(event.sourceRef));
        Json watches = Json::makeObject();
        for (const auto& [name, value] : event.watches) watches.set(name, Json::makeString(value));
        item.set("watches", std::move(watches));
        Json timers = Json::makeArray();
        for (const auto& [name, due] : event.due)
        {
            Json timer = Json::makeObject();
            timer.set("name", Json::makeString(name));
            timer.set("due", Json::makeNumber(due));
            timers.array.push_back(std::move(timer));
        }
        item.set("timers", std::move(timers));
        breakpoints.array.push_back(std::move(item));
    }
    out.set("breakpoints", std::move(breakpoints));
    if (!check.passed)
    {
        if (const Json* strict = request.find("strict"); strict && strict->type == Json::Type::Bool && strict->boolean)
            failCoded(kExitRefusal, "assistantCheckFailed", "assistantCheckFailed: " + toJsonString(out));
    }
    return out;
}

// cog-run: compiles scripts and runs them against RED's stand-in world.
Json cmdCogRun(const std::vector<std::string>& args)
{
    if (args.empty()) fail(kExitUsage, "cog-run requires <request.json|->");
    const Json request = readRequest(args[0]);
    if (!request.isObject()) fail(kExitUsage, "cog-run request must be a JSON object");
    for (const auto& [key, value] : request.object)
    {
        (void)value;
        if (key != "schemaVersion" && key != "target" && key != "level" && key != "cogs" && key != "events"
            && key != "duration" && key != "step" && key != "instructionBudget")
            fail(kExitUsage, "Unknown field '" + key + "' in cog-run request");
    }
    checkSchemaVersion(request);
    const std::string targetName = request.find("target") ? requiredString(request, "target", "cog-run request") : "jk";
    const auto target = sed::assets::parseCogPreflightTarget(targetName);
    if (!target || !sed::assets::cogHasClassicProfile(*target)) fail(kExitUsage, "cog-run target must be jk or mots");
    const auto number = [&](const char* key, const double fallback, const double low, const double high) {
        const Json* j = request.find(key);
        if (!j) return fallback;
        if (j->type != Json::Type::Number || !std::isfinite(j->number) || j->number < low || j->number > high)
            fail(kExitUsage, std::string("cog-run ") + key + " must be a number from " + std::to_string(low) + " to "
                + std::to_string(high));
        return j->number;
    };
    const double duration = number("duration", 10.0, 0.0, 3600.0);
    const double step = number("step", 0.01, 0.001, 1.0);
    sed::assets::CogRuntimeOptions options;
    options.instructionBudget = static_cast<std::size_t>(number("instructionBudget", 200000.0, 100.0, 1.0e8));

    std::optional<OpenedDocument> doc;
    if (const Json* level = request.find("level"))
    {
        const std::string path = requiredString(*level, "path", "cog-run level");
        const std::string expected = lower(requiredString(*level, "sha256", "cog-run level"));
        doc = openDocument(path);
        if (doc->inputSha256 != expected) fail(kExitConflict, "cog-run level sha256 does not match (stale file): " + path);
    }
    const sed::assets::CogWorld initial = doc ? sed::assets::cogWorldFromLevel(doc->level) : sed::assets::CogWorld{};
    sed::assets::CogRuntime runtime(initial, *target, options);

    const Json* cogs = request.find("cogs");
    if (!cogs || cogs->type != Json::Type::Array || cogs->array.empty())
        fail(kExitUsage, "cog-run requires 'cogs': [{script {path, sha256}, placedCog?, bindings?}]");
    Json cogRows = Json::makeArray();
    for (const Json& entry : cogs->array)
    {
        if (!entry.isObject()) fail(kExitUsage, "cog-run cogs entries must be objects");
        for (const auto& [key, value] : entry.object)
        {
            (void)value;
            if (key != "script" && key != "placedCog" && key != "bindings")
                fail(kExitUsage, "Unknown field '" + key + "' in cog-run cogs entry");
        }
        const Json* scriptJson = entry.find("script");
        if (!scriptJson) fail(kExitUsage, "cog-run cogs entry requires 'script' {path, sha256}");
        const BoundFile script = readBoundFile(*scriptJson, "cog-run script", 4u << 20);
        const std::string name = script.path.filename().string();
        const sed::assets::CogCompileResult compiled = sed::assets::compileCog(name, script.bytes, *target);
        std::vector<sed::assets::CogRuntimeBinding> bindings;
        if (const Json* placed = entry.find("placedCog"))
        {
            if (!doc) fail(kExitUsage, "cog-run placedCog needs a 'level'");
            if (placed->type != Json::Type::Number || placed->number < 0
                || placed->number >= static_cast<double>(doc->level.cogs.size()))
                fail(kExitInput, "cog-run placedCog is out of range for this level");
            const sed::assets::CogSchema schema = sed::assets::parseCogSchema(name, script.bytes);
            bindings = sed::level::placedCogRuntimeBindings(
                doc->level, static_cast<std::int32_t>(placed->number), schema);
        }
        if (const Json* explicitBindings = entry.find("bindings"))
        {
            if (!explicitBindings->isObject()) fail(kExitUsage, "cog-run bindings must be an object {symbol: value}");
            for (const auto& [symbol, value] : explicitBindings->object)
            {
                sed::assets::CogRuntimeBinding b;
                b.symbol = lower(symbol);
                if (value.type == Json::Type::Number) b.value = sed::assets::CogRuntimeValue::ofInt(static_cast<std::int32_t>(value.number));
                else if (value.type == Json::Type::String)
                {
                    b.value.type = sed::assets::CogRuntimeValue::Type::String;
                    b.value.text = lower(value.str);
                }
                else fail(kExitUsage, "cog-run binding '" + symbol + "' must be a number or a resource name");
                std::erase_if(bindings, [&](const auto& existing) { return existing.symbol == b.symbol; });
                bindings.push_back(std::move(b));
            }
        }
        std::string error;
        const std::int32_t index = runtime.addCog(compiled, name, bindings, error);
        Json row = Json::makeObject();
        row.set("script", Json::makeString(name));
        row.set("cog", Json::makeNumber(static_cast<double>(index)));
        row.set("loads", Json::makeBool(compiled.loads));
        row.set("errors", Json::makeNumber(static_cast<double>(compiled.count(sed::assets::CogDiagnosticSeverity::error))));
        if (index < 0) row.set("error", Json::makeString(error));
        cogRows.array.push_back(std::move(row));
    }

    struct Scheduled
    {
        double at;
        const Json* event;
    };
    std::vector<Scheduled> schedule;
    if (const Json* events = request.find("events"))
    {
        if (events->type != Json::Type::Array) fail(kExitUsage, "cog-run events must be an array");
        for (const Json& e : events->array)
        {
            if (!e.isObject()) fail(kExitUsage, "cog-run events entries must be objects");
            int actions = 0;
            for (const auto& [key, value] : e.object)
            {
                (void)value;
                if (key == "activate" || key == "enter" || key == "cross" || key == "damage" || key == "message") ++actions;
                else if (key != "at" && key != "cog" && key != "params")
                    fail(kExitUsage, "Unknown field '" + key + "' in cog-run event");
            }
            if (actions != 1) fail(kExitUsage, "cog-run event needs exactly one of activate, enter, cross, damage or message");
            const Json* at = e.find("at");
            if (!at || at->type != Json::Type::Number || at->number < 0) fail(kExitUsage, "cog-run event needs 'at' (seconds)");
            schedule.push_back(Scheduled{ at->number, &e });
        }
    }
    std::stable_sort(schedule.begin(), schedule.end(), [](const Scheduled& a, const Scheduled& b) { return a.at < b.at; });
    const auto objectRef = [](const Json& j, std::int32_t& kind) -> std::int32_t {
        for (const auto& [name, code] : { std::pair{ "thing", 3 }, std::pair{ "sector", 5 }, std::pair{ "surface", 6 } })
        {
            if (const Json* v = j.find(name); v && v->type == Json::Type::Number)
            {
                kind = code;
                return static_cast<std::int32_t>(v->number);
            }
        }
        fail(kExitUsage, "cog-run event object needs thing, sector or surface");
    };
    const std::int32_t player = runtime.world().player;
    runtime.startup();
    for (const Scheduled& s : schedule)
    {
        if (s.at > runtime.time()) runtime.advance(s.at - runtime.time(), step);
        const Json& e = *s.event;
        std::int32_t kind = 0;
        if (const Json* a = e.find("activate"))
        {
            const std::int32_t index = objectRef(*a, kind);
            runtime.sendLinked("activated", kind, index, 3, player);
        }
        else if (const Json* en = e.find("enter"))
        {
            const std::int32_t index = objectRef(*en, kind);
            runtime.sendLinked("entered", kind, index, 3, player);
        }
        else if (const Json* cr = e.find("cross"))
        {
            const std::int32_t index = objectRef(*cr, kind);
            if (kind != 6) fail(kExitUsage, "cog-run cross needs a surface");
            runtime.sendLinked("crossed", kind, index, 3, player);
        }
        else if (const Json* d = e.find("damage"))
        {
            const std::int32_t index = objectRef(*d, kind);
            if (kind != 3) fail(kExitUsage, "cog-run damage needs a thing");
            const Json* amount = d->find("amount");
            if (!amount || amount->type != Json::Type::Number) fail(kExitUsage, "cog-run damage needs 'amount'");
            const Json* type = d->find("type");
            runtime.damageThing(index, static_cast<float>(amount->number),
                type && type->type == Json::Type::Number ? static_cast<std::int32_t>(type->number) : 1, player);
        }
        else if (const Json* m = e.find("message"))
        {
            if (m->type != Json::Type::String) fail(kExitUsage, "cog-run event 'message' must be a message name");
            const long long cog = requiredInt(e, "cog", "cog-run message event");
            std::array<float, 4> params{};
            if (const Json* p = e.find("params"); p && p->type == Json::Type::Array)
            {
                for (std::size_t k = 0; k < p->array.size() && k < 4; ++k) params[k] = static_cast<float>(p->array[k].number);
            }
            runtime.sendMessage(static_cast<std::int32_t>(cog), lower(m->str), 0, -1, 3, player, params);
        }
        else fail(kExitUsage, "cog-run event needs activate, enter, cross, damage or message");
    }
    if (duration > runtime.time()) runtime.advance(duration - runtime.time(), step);

    Json events = Json::makeArray();
    for (const auto& ev : runtime.events())
    {
        Json row = Json::makeObject();
        row.set("time", Json::makeNumber(std::round(ev.time * 1000.0) / 1000.0));
        row.set("cog", Json::makeNumber(static_cast<double>(ev.cog)));
        row.set("kind", Json::makeString(ev.kind));
        row.set("text", Json::makeString(ev.text));
        events.array.push_back(std::move(row));
    }
    const auto& world = runtime.world();
    const auto rounded = [](const double v) { return Json::makeNumber(std::round(v * 10000.0) / 10000.0); };
    Json things = Json::makeArray();
    for (std::size_t i = 0; i < world.things.size(); ++i)
    {
        const auto& t = world.things[i];
        const bool changed = i >= initial.things.size() || t.position != initial.things[i].position
            || t.health != initial.things[i].health || t.destroyed != initial.things[i].destroyed
            || t.flags != initial.things[i].flags || t.light != initial.things[i].light;
        if (t.frames.empty() && !changed) continue;
        Json row = Json::makeObject();
        row.set("thing", Json::makeNumber(static_cast<double>(i)));
        row.set("name", Json::makeString(t.name));
        Json position = Json::makeArray();
        for (const double c : t.position) position.array.push_back(rounded(c));
        row.set("position", std::move(position));
        row.set("frame", Json::makeNumber(static_cast<double>(t.frame)));
        row.set("moving", Json::makeBool(t.moving));
        row.set("health", Json::makeNumber(t.health));
        row.set("destroyed", Json::makeBool(t.destroyed));
        row.set("flags", Json::makeNumber(static_cast<double>(t.flags)));
        things.array.push_back(std::move(row));
    }
    Json surfaces = Json::makeArray();
    for (std::size_t i = 0; i < world.surfaces.size() && i < initial.surfaces.size(); ++i)
    {
        const auto& s = world.surfaces[i];
        const auto& was = initial.surfaces[i];
        if (s.cel == was.cel && s.flags == was.flags && s.adjoinFlags == was.adjoinFlags && s.light == was.light) continue;
        Json row = Json::makeObject();
        row.set("surface", Json::makeNumber(static_cast<double>(i)));
        row.set("sector", Json::makeNumber(static_cast<double>(s.sector)));
        row.set("sectorSurface", Json::makeNumber(static_cast<double>(s.surface)));
        row.set("cel", Json::makeNumber(static_cast<double>(s.cel)));
        row.set("flags", Json::makeNumber(static_cast<double>(s.flags)));
        row.set("adjoinFlags", Json::makeNumber(static_cast<double>(s.adjoinFlags)));
        row.set("light", rounded(s.light));
        surfaces.array.push_back(std::move(row));
    }
    Json sectors = Json::makeArray();
    for (std::size_t i = 0; i < world.sectors.size() && i < initial.sectors.size(); ++i)
    {
        const auto& s = world.sectors[i];
        const auto& was = initial.sectors[i];
        if (s.light == was.light && s.flags == was.flags && s.adjoinsShown == was.adjoinsShown && s.colormap == was.colormap
            && s.tint == was.tint)
            continue;
        Json row = Json::makeObject();
        row.set("sector", Json::makeNumber(static_cast<double>(i)));
        row.set("light", rounded(s.light));
        row.set("flags", Json::makeNumber(static_cast<double>(s.flags)));
        row.set("adjoinsShown", Json::makeBool(s.adjoinsShown));
        Json tint = Json::makeArray();
        for (const double c : s.tint) tint.array.push_back(rounded(c));
        row.set("tint", std::move(tint));
        sectors.array.push_back(std::move(row));
    }
    Json inventory = Json::makeObject();
    for (const auto& [bin, amount] : world.inventory) inventory.set(std::to_string(bin), rounded(amount));
    Json goals = Json::makeObject();
    for (const auto& [goal, flags] : world.goals) goals.set(std::to_string(goal), Json::makeNumber(static_cast<double>(flags)));
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("cog-run"));
    out.set("target", Json::makeString(std::string(sed::assets::cogPreflightTargetName(*target))));
    out.set("time", Json::makeNumber(std::round(runtime.time() * 1000.0) / 1000.0));
    out.set("cogs", std::move(cogRows));
    out.set("events", std::move(events));
    out.set("things", std::move(things));
    out.set("surfaces", std::move(surfaces));
    out.set("sectors", std::move(sectors));
    out.set("inventory", std::move(inventory));
    out.set("goals", std::move(goals));
    out.set("levelEnded", Json::makeBool(world.levelEnded));
    return out;
}

Json cmdDxfImport(const std::vector<std::string>& args)
{
    if (args.size() < 3)
        fail(kExitUsage, "dxf-import requires <input.dxf> <height> <new-out.jkl>");
    double height = 0.0;
    bool heightOk = true;
    try
    {
        std::size_t consumed = 0;
        height = std::stod(args[1], &consumed);
        heightOk = consumed == args[1].size();
    }
    catch (const std::exception&)
    {
        heightOk = false;
    }
    if (!heightOk) fail(kExitUsage, "dxf-import height must be a number");
    std::vector<sed::assets::DxfFace> faces{};
    try
    {
        faces = sed::assets::loadDxfFaces(fs::path(args[0]));
    }
    catch (const std::exception& e)
    {
        fail(kExitInput, std::string("cannot read DXF: ") + e.what());
    }
    // E-13: horizontal DXF footprints become extruded sectors in a new level.
    sed::Level level{};
    level.header.version = 1; // JKDF2 new-project header, as in the editor.
    // The prism builder authors pixel-space UVs (ppunit scaling), so the
    // fresh level carries the legacy pixel UV space JKL writes verbatim.
    level.uvCoordinateSpace = sed::UvCoordinateSpace::TexturePixels;
    const auto result = sed::level::levelImportDxfFaces(level, faces, height);
    if (!result)
        failCoded(kExitRefusal, "invalidDxfImportHeight",
            "invalidDxfImportHeight: height must be finite, positive and at most 1000");
    if (result->sectors.empty())
        failCoded(kExitRefusal, "dxfImportNoSectors",
            "dxfImportNoSectors: no horizontal DXF face could be compiled into a sector");
    std::string output;
    try
    {
        const auto built = sed::assets::buildJklExport(level);
        std::istringstream in(built.text);
        (void)sed::assets::loadFromJKL(in);
        output = built.text;
    }
    catch (const std::exception& e)
    {
        fail(kExitInput, std::string("cannot serialize imported level: ") + e.what());
    }
    const fs::path outputPath = args[2];
    checkNewOutputTarget(fs::path(args[0]), outputPath, true);
    writeNewFileAtomic(outputPath, output);
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("dxf-import"));
    out.set("sectors", Json::makeNumber(static_cast<double>(result->sectors.size())));
    out.set("skippedFaces", Json::makeNumber(static_cast<double>(result->skippedFaces)));
    out.set("outputSha256", Json::makeString(sha256Hex(output)));
    out.set("output", Json::makeString(outputPath.string()));
    return out;
}

Json cmdDxfInspect(const std::vector<std::string>& args)
{
    if (args.empty())
        fail(kExitUsage, "dxf-inspect requires a .dxf path");
    std::vector<sed::assets::DxfFace> faces{};
    try
    {
        faces = sed::assets::loadDxfFaces(fs::path(args[0]));
    }
    catch (const std::exception& e)
    {
        fail(kExitInput, std::string("cannot read DXF: ") + e.what());
    }
    std::size_t triangles = 0;
    std::size_t quads = 0;
    std::vector<std::string> layers{};
    for (const sed::assets::DxfFace& face : faces)
    {
        if (face.cornerCount == 4) ++quads; else ++triangles;
        if (std::find(layers.begin(), layers.end(), face.layer) == layers.end())
            layers.push_back(face.layer);
    }
    std::sort(layers.begin(), layers.end());
    Json layerJson = Json::makeArray();
    for (const std::string& layer : layers) layerJson.array.push_back(Json::makeString(layer));
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("dxf-inspect"));
    out.set("faces", Json::makeNumber(static_cast<double>(faces.size())));
    out.set("triangles", Json::makeNumber(static_cast<double>(triangles)));
    out.set("quads", Json::makeNumber(static_cast<double>(quads)));
    out.set("layers", std::move(layerJson));
    return out;
}

sed::TVector keyVectorField(const Json& obj, const char* key, bool required)
{
    const Json* v = obj.find(key);
    if (!v)
    {
        if (required) fail(kExitUsage, std::string("KEY entry requires '") + key + "' as [x, y, z]");
        return sed::TVector{};
    }
    if (v->type != Json::Type::Array || v->array.size() != 3)
        fail(kExitUsage, std::string("KEY '") + key + "' must be an [x, y, z] array");
    for (const Json& component : v->array)
        if (component.type != Json::Type::Number)
            fail(kExitUsage, std::string("KEY '") + key + "' components must be numbers");
    return sed::TVector{ v->array[0].number, v->array[1].number, v->array[2].number };
}

void applyKeyOperations(sed::assets::KeyFile& key, const Json& request)
{
    const Json* ops = request.find("operations");
    if (!ops || ops->type != Json::Type::Array || ops->array.empty())
        fail(kExitUsage, "KEY request requires a non-empty 'operations' array");
    for (std::size_t i = 0; i < ops->array.size(); ++i)
    {
        const Json& op = ops->array[i];
        if (!op.isObject()) fail(kExitUsage, "KEY operation must be an object");
        const Json* name = op.find("op");
        if (!name || name->type != Json::Type::String)
            fail(kExitUsage, "KEY operation requires string 'op'");
        const int idx = static_cast<int>(i);
        if (name->str == "computeDeltas")
        {
            // Every entry's deltas and flags from the next entry (Blender-Sith's rule; retail angles turn the short way).
            (void)sed::assets::keyComputeDeltas(key);
            continue;
        }
        const long long nodeValue = intField(op, "node", idx);
        if (nodeValue < 0 || static_cast<std::size_t>(nodeValue) >= key.nodes.size())
            failCoded(kExitRefusal, "keyNodeOutOfRange",
                "keyNodeOutOfRange: KEY node index is outside the file");
        const std::size_t node = static_cast<std::size_t>(nodeValue);
        if (name->str == "insertEntry")
        {
            const Json* entryJson = op.find("entry");
            if (!entryJson || !entryJson->isObject())
                fail(kExitUsage, "insertEntry requires an 'entry' object");
            sed::assets::KeyEntry entry{};
            if (const Json* v = entryJson->find("label"))
            {
                if (v->type != Json::Type::String) fail(kExitUsage, "KEY entry 'label' must be a string");
                entry.label = v->str;
            }
            const Json* frame = entryJson->find("frame");
            if (!frame || frame->type != Json::Type::Number || !std::isfinite(frame->number))
                fail(kExitUsage, "KEY entry 'frame' must be a finite number");
            entry.frame = frame->number;
            if (const Json* v = entryJson->find("flags"))
            {
                if (v->type != Json::Type::Number || !std::isfinite(v->number)
                    || v->number != std::floor(v->number) || v->number < 0
                    || v->number > static_cast<double>(std::numeric_limits<std::uint32_t>::max()))
                    fail(kExitUsage, "KEY entry 'flags' must be an unsigned 32-bit integer");
                entry.flags = static_cast<std::uint32_t>(v->number);
            }
            entry.position = keyVectorField(*entryJson, "position", true);
            entry.rotation = keyVectorField(*entryJson, "rotation", true);
            entry.dPosition = keyVectorField(*entryJson, "dPosition", false);
            entry.dRotation = keyVectorField(*entryJson, "dRotation", false);
            const auto finite = [](const sed::TVector& value) {
                return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
            };
            if (!finite(entry.position) || !finite(entry.rotation)
                || !finite(entry.dPosition) || !finite(entry.dRotation))
                failCoded(kExitRefusal, "invalidKeyEntry",
                    "invalidKeyEntry: KEY entry components must be finite");
            if (entry.frame < 0 || (key.frames > 0 && entry.frame > key.frames))
                failCoded(kExitRefusal, "keyFrameOutOfRange",
                    "keyFrameOutOfRange: KEY entry frame is outside the declared frame count");
            if (!sed::assets::keyInsertEntry(key, node, entry))
                failCoded(kExitRefusal, "keyFrameOutOfRange",
                    "keyFrameOutOfRange: KEY entry could not be inserted");
        }
        else if (name->str == "eraseEntry")
        {
            const long long entryValue = intField(op, "entry", idx);
            if (entryValue < 0
                || static_cast<std::size_t>(entryValue) >= key.nodes[node].entries.size())
                failCoded(kExitRefusal, "keyEntryOutOfRange",
                    "keyEntryOutOfRange: KEY entry index is outside the node");
            if (!sed::assets::keyEraseEntry(key, node, static_cast<std::size_t>(entryValue)))
                failCoded(kExitRefusal, "keyEntryOutOfRange",
                    "keyEntryOutOfRange: KEY entry could not be erased");
        }
        else if (name->str == "sortNode")
        {
            sed::assets::keySortNodeEntries(key, node);
        }
        else
        {
            fail(kExitUsage, "unsupported KEY operation '" + name->str + "'");
        }
    }
}

Json cmdKeyInspect(const std::vector<std::string>& args)
{
    if (args.empty())
        fail(kExitUsage, "key-inspect requires <file.key> [file.3do]");
    const fs::path inputPath = args[0];
    const std::string inputBytes = readFileBytes(inputPath);
    sed::assets::KeyFile key{};
    try
    {
        std::istringstream input(inputBytes);
        key = sed::assets::loadFromKEY(input);
    }
    catch (const std::exception& e)
    {
        fail(kExitInput, std::string("cannot open KEY file: ") + e.what());
    }
    // E-12: headless KEY timeline inventory; with a 3DO, also checks the
    // KEY node mesh names against the model hierarchy/mesh names. This
    // reports stored data only; it does not sample or interpolate.
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("key-inspect"));
    out.set("frames", Json::makeNumber(static_cast<double>(key.frames)));
    out.set("fps", Json::makeNumber(static_cast<double>(key.fps)));
    out.set("joints", Json::makeNumber(static_cast<double>(key.joints)));
    out.set("type", Json::makeNumber(static_cast<double>(key.type)));
    out.set("markers", Json::makeNumber(static_cast<double>(key.markers.size())));
    out.set("serializationSafe", Json::makeBool(key.serializationSafe));
    Json nodesJson = Json::makeArray();
    std::size_t entries = 0;
    for (const sed::assets::KeyNode& node : key.nodes)
    {
        entries += node.entries.size();
        Json entry = Json::makeObject();
        entry.set("meshName", Json::makeString(node.meshName));
        entry.set("nodeIndex", Json::makeNumber(static_cast<double>(node.nodeIndex)));
        entry.set("entries", Json::makeNumber(static_cast<double>(node.entries.size())));
        if (!node.entries.empty())
        {
            double first = node.entries.front().frame;
            double last = node.entries.front().frame;
            for (const sed::assets::KeyEntry& e : node.entries)
            {
                first = std::min(first, e.frame);
                last = std::max(last, e.frame);
            }
            entry.set("firstFrame", Json::makeNumber(static_cast<double>(first)));
            entry.set("lastFrame", Json::makeNumber(static_cast<double>(last)));
        }
        nodesJson.array.push_back(std::move(entry));
    }
    out.set("nodes", std::move(nodesJson));
    out.set("nodeCount", Json::makeNumber(static_cast<double>(key.nodes.size())));
    out.set("entries", Json::makeNumber(static_cast<double>(entries)));
    if (args.size() > 1)
    {
        sed::assets::Model3do model{};
        try
        {
            model = sed::assets::loadFrom3DO(fs::path(args[1]));
        }
        catch (const std::exception& e)
        {
            fail(kExitInput, std::string("cannot open 3DO file: ") + e.what());
        }
        std::vector<std::string> modelNames{};
        for (const sed::assets::Model3doNode& node : model.nodes)
            modelNames.push_back(lower(node.name));
        for (const sed::assets::Model3doMesh& mesh : model.meshes)
            modelNames.push_back(lower(mesh.name));
        Json unmatched = Json::makeArray();
        for (const sed::assets::KeyNode& node : key.nodes)
        {
            const std::string wanted = lower(node.meshName);
            if (std::find(modelNames.begin(), modelNames.end(), wanted) == modelNames.end())
                unmatched.array.push_back(Json::makeString(node.meshName));
        }
        out.set("modelNodes", Json::makeNumber(static_cast<double>(model.nodes.size())));
        out.set("modelMeshes", Json::makeNumber(static_cast<double>(model.meshes.size())));
        out.set("unmatchedKeyNodes", std::move(unmatched));
        sed::assets::Model3doLoadOptions raw;
        raw.applyHierarchyTransforms = false;
        out.set("modelIssues", hierarchyIssuesJson(sed::assets::validateKeyForModel(key, sed::assets::loadFrom3DO(fs::path(args[1]), raw))));
    }
    return out;
}

Json keyPlanOrApply(const std::vector<std::string>& args, bool isApply)
{
    const char* commandName = isApply ? "key-apply" : "key-plan";
    if (args.size() < (isApply ? 4u : 2u))
        fail(kExitUsage, std::string(commandName)
            + (isApply ? " requires <in.key> <request.json|-> <expected-output-sha256> <new-out.key>"
                       : " requires <in.key> <request.json|->"));
    const fs::path inputPath = args[0];
    const std::string inputBytes = readFileBytes(inputPath);
    const std::string inputSha256 = sha256Hex(inputBytes);
    sed::assets::KeyFile key{};
    try
    {
        std::istringstream input(inputBytes);
        key = sed::assets::loadFromKEY(input);
    }
    catch (const std::exception& e)
    {
        fail(kExitInput, std::string("cannot open KEY file: ") + e.what());
    }
    const Json request = readRequest(args[1]);
    if (!request.isObject()) fail(kExitUsage, "KEY request must be a JSON object");
    checkSchemaVersion(request);
    if (!key.serializationSafe)
        failCoded(kExitRefusal, "keySerializationUnsupported",
            "KEY contains malformed or unsupported data; editing would discard it");
    if (const Json* expected = request.find("inputSha256"))
    {
        if (expected->type != Json::Type::String) fail(kExitUsage, "inputSha256 must be a string");
        if (lower(expected->str) != inputSha256)
            fail(kExitConflict, "inputSha256 does not match the current KEY input");
    }
    applyKeyOperations(key, request);
    std::string output;
    try { output = sed::assets::saveToKEYText(key); }
    catch (const std::exception& error)
    {
        failCoded(kExitRefusal, "keySerializationUnsupported", error.what());
    }
    const std::string outputSha256 = sha256Hex(output);
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString(commandName));
    out.set("inputSha256", Json::makeString(inputSha256));
    out.set("outputSha256", Json::makeString(outputSha256));
    std::size_t entries = 0;
    for (const sed::assets::KeyNode& node : key.nodes) entries += node.entries.size();
    out.set("nodes", Json::makeNumber(static_cast<double>(key.nodes.size())));
    out.set("entries", Json::makeNumber(static_cast<double>(entries)));
    if (!isApply) return out; // key-plan writes NOTHING.
    if (lower(args[2]) != outputSha256)
        fail(kExitConflict, "expected output sha256 does not match the recomputed plan; re-run key-plan");
    const fs::path outputPath = args[3];
    checkNewOutputTarget(inputPath, outputPath, true);
    if (sha256Hex(readFileBytes(inputPath)) != inputSha256)
        fail(kExitConflict, "KEY source changed during preparation; re-run key-plan");
    writeNewFileAtomic(outputPath, output);
    out.set("output", Json::makeString(outputPath.string()));
    out.set("written", Json::makeBool(true));
    return out;
}

Json cmdSchema(const std::vector<std::string>& args)
{
    if ( args.size() > 1 )
    {
        failCoded(kExitUsage, "schemaTopicInvalid", "schema accepts at most one topic");
    }
    if ( !args.empty() )
    {
        return focusedSchema(args[0]);
    }
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("protocol", Json::makeString("sed-agent"));
    out.set("schemaVersion", Json::makeNumber(1));
    out.set("note", Json::makeString(
        "This is a tool-neutral CLI and does not claim to implement MCP."));
    out.set("materialCompanion", Json::makeString(kMaterialCompanion));
    Json cmds = Json::makeArray();
    for ( const auto& command : agentCommandDescriptors() )
    {
        cmds.array.push_back(Json::makeString(std::string(command.name)));
    }
    out.set("commandCount", Json::makeNumber(static_cast<double>(cmds.array.size())));
    out.set("commands", std::move(cmds));
    out.set("joJaRequestSchema", joJaRequestSchema());
    out.set("modelNativeRequestSchema", modelNativeRequestSchema());
    out.set("modelNativeInspectQuerySchema", modelNativeInspectQuerySchema());
    out.set("modelLightingRequestSchema", modelLightingRequestSchema());
    out.set("cogLinksRequestSchema", cogLinksRequestSchema());
    out.set("dependencyRequestSchema", dependencyRequestSchema());
    out.set("semanticPreview", semanticPreviewCapabilities());
    Json importNormals = Json::makeObject();
    importNormals.set("normalPolicy", Json::makeString("preserve (default) | recalculate"));
    importNormals.set("normalSplitVertices", Json::makeString("extra geometric vertices required by normal/hard-edge boundaries before mesh partitioning"));
    out.set("modelImportNormals", std::move(importNormals));
    Json exits = Json::makeObject();
    exits.set("0", Json::makeString("ok"));
    exits.set("2", Json::makeString("usage / invalid request"));
    exits.set("3", Json::makeString("input error"));
    exits.set("4", Json::makeString("stale input or conflict"));
    exits.set("5", Json::makeString("refusal (existing output or unsafe target)"));
    out.set("exitCodes", std::move(exits));
    out.set("maxRequestBytes", Json::makeNumber(static_cast<double>(kMaxRequestBytes)));
    out.set("maxSourceBytes", Json::makeNumber(static_cast<double>(detail::kMaxSourceBytes)));
    out.set("maxArchiveBytes", Json::makeNumber(static_cast<double>(kMaxArchiveBytes)));
    Json ops = Json::makeArray();
    for ( const auto& operation : agentOperationDescriptors() )
    {
        ops.array.push_back(Json::makeString(std::string(operation.legacyDescriptor)));
    }
    out.set("operationCount", Json::makeNumber(static_cast<double>(ops.array.size())));
    out.set("focusedSchema", Json::makeString("schema commands | schema patch | schema campaign-check | schema map-requirements | schema cog-links | schema dependencies | schema package-plan | schema package-apply | schema jo-ja-inspect | schema jo-ja-plan | schema jo-ja-apply | schema mat-create | schema cmp-create | schema model-import | schema model-native | schema model-native-inspect | schema archive-create | schema snapshot | schema overview | schema engine-budget-audit | schema jkweb-bundle | schema fog-author | schema jkgm-pbr | schema <operation>"));
    out.set("operations", std::move(ops));
    Json patchFields = Json::makeArray();
    for (const char* f : { "schemaVersion", "inputSha256", "sourceRevision", "operations",
                           "resourceArchives[{path,sha256}] (COG schemas, makeDoor script, export dependency scan)",
                           "templateSource{path,sha256} (importTemplates; master template file for the export scan)",
                           "resolveExportDependencies (default true when resourceArchives are given; false keeps document-only capacities)",
                           "dropUnplacedTemplates (default false: an export without the dependency scan keeps every authored template; true drops those nothing places)",
                           "outputFormat (\"jkl\" default, or \"jed\": the edited JK/MotS level written as JED; apply output then ends in .jed)" })
        patchFields.array.push_back(Json::makeString(f));
    out.set("patchFields", std::move(patchFields));
    out.set("snapshotNote", Json::makeString(
        "snapshot and overview default to world surfaces (software-v1); optional thingMode=static adds bounded LOD0/rest-pose models and classic cel0 sprites. Animation, dynamic lighting and runtime state remain out of scope"));
    return out;
}

Json cmdEngineBudgetAudit(const std::vector<std::string>& args)
{
    if ( args.empty() || args.size() > 3u )
    {
        fail(kExitUsage, "engine-budget-audit requires <level> [request.json|-] [new-heatmap.png]");
    }
    const fs::path inputPath = levelPath(args[0]);
    Json request = Json::makeObject();
    fs::path heatmapPath{};
    if ( args.size() == 2u )
    {
        if ( extensionOf(fs::path(args[1])) == ".png" )
        {
            heatmapPath = levelPath(args[1]);
        }
        else
        {
            request = readRequest(args[1]);
        }
    }
    else if ( args.size() == 3u )
    {
        request = readRequest(args[1]);
        heatmapPath = levelPath(args[2]);
    }
    if ( !request.isObject() )
    {
        fail(kExitUsage, "engine-budget-audit request must be a JSON object");
    }
    checkSchemaVersion(request);
    if ( !heatmapPath.empty() && extensionOf(heatmapPath) != ".png" )
    {
        fail(kExitUsage, "engine-budget-audit heatmap output must end in .png");
    }

    const auto doc = openDocument(inputPath);
    checkRevision(doc, request);

    auto parsed = parseEngineBudgetRequest(request, doc.level.kind, !heatmapPath.empty());
    const bool hasTpls = request.find("templateSource") != nullptr;
    sed::assets::Templates templates = loadOptionalTemplatesFromRequest(request);
    bool hasLocator = false;
    sed::assets::ResourceLocator locator = buildOptionalResourceLocator(request, hasLocator, doc.level.kind);
    parsed.options.resources = hasLocator ? &locator : nullptr;
    parsed.options.catalogTemplates = hasTpls ? &templates : nullptr;

    const sed::level::EngineBudgetAuditReport report = sed::level::auditEngineBudget(doc.level, parsed.options);
    Json out = engineBudgetReportJson(report, doc.inputSha256);

    if ( !heatmapPath.empty() )
    {
        checkNewOutputTarget(inputPath, heatmapPath, true);
        const std::string pngStr(reinterpret_cast<const char*>(report.heatmapPng.data()), report.heatmapPng.size());
        writeNewFileAtomic(heatmapPath, pngStr);
        out.set("heatmapOutput", Json::makeString(pathForDiagnostic(heatmapPath)));
        out.set("heatmapSha256", Json::makeString(sha256Hex(pngStr)));
        out.set("heatmapBytes", Json::makeNumber(static_cast<double>(pngStr.size())));
        out.set("heatmapWidth", Json::makeNumber(report.heatmapImage.width));
        out.set("heatmapHeight", Json::makeNumber(report.heatmapImage.height));
    }
    return out;
}

Json cmdJkWebBundle(const std::vector<std::string>& args)
{
    if ( args.empty() || args.size() > 3u )
    {
        fail(kExitUsage, "jkweb-bundle requires [level.jkl] <request.json|-> [new-output.gob|.goo]");
    }
    std::optional<fs::path> lvlPath{};
    std::string reqArg{};
    std::optional<fs::path> outPath{};

    const auto isJkl = [](const std::string& arg)
    {
        return arg != "-" && extensionOf(fs::path(arg)) == ".jkl";
    };
    const auto isArchiveOut = [](const std::string& arg)
    {
        const std::string ext = extensionOf(fs::path(arg));
        return arg != "-" && (ext == ".gob" || ext == ".goo");
    };

    if ( args.size() == 1u )
    {
        reqArg = args[0];
    }
    else if ( args.size() == 2u )
    {
        if ( isJkl(args[0]) )
        {
            lvlPath = fs::path(args[0]);
            reqArg = args[1];
        }
        else if ( isArchiveOut(args[1]) )
        {
            reqArg = args[0];
            outPath = fs::path(args[1]);
        }
        else
        {
            fail(kExitUsage, "jkweb-bundle requires [level.jkl] <request.json|-> [new-output.gob|.goo]");
        }
    }
    else
    {
        if ( !isJkl(args[0]) )
        {
            fail(kExitUsage, "jkweb-bundle with 3 arguments requires a .jkl level as the first argument");
        }
        lvlPath = fs::path(args[0]);
        reqArg = args[1];
        outPath = fs::path(args[2]);
    }

    const Json request = readRequest(reqArg);
    if ( !request.isObject() )
    {
        fail(kExitUsage, "jkweb-bundle request must be a JSON object");
    }
    checkSchemaVersion(request);

    std::optional<std::string> levelBytes{};
    std::string inputSha256{};
    if ( lvlPath.has_value() )
    {
        levelBytes = readFileBytes(*lvlPath);
        inputSha256 = sha256Hex(*levelBytes);
        if ( const Json* sha = request.find("inputSha256") )
        {
            if ( sha->type != Json::Type::String )
            {
                fail(kExitUsage, "jkweb-bundle 'inputSha256' must be a string");
            }
            if ( lower(sha->str) != inputSha256 )
            {
                fail(kExitConflict, "jkweb-bundle inputSha256 does not match the level file");
            }
        }
    }

    std::size_t remainingBytes = kMaxExpandedArchiveBytes;
    std::size_t remainingEntries = 100000u;
    JkWebBundleIoCallbacks io{};
    io.loadArchive = [&](const fs::path& archPath, const bool stock, const std::optional<std::string>& expectedSha)
    {
        const std::string bytes = readArchiveBytes(archPath);
        if ( expectedSha.has_value() && !expectedSha->empty() && sha256Hex(bytes) != lower(*expectedSha) )
        {
            fail(kExitConflict, "archive sha256 mismatch: " + pathForDiagnostic(archPath));
        }
        return loadPackageArchive(archPath.string(), stock, bytes, remainingBytes, remainingEntries);
    };
    io.readFile = [](const fs::path& filePath, const std::size_t maxBytes)
    {
        return readFileBytes(filePath, maxBytes);
    };

    const auto parsed = parseJkWebBundleRequest(request, lvlPath, levelBytes, outPath, io);
    const sed::level::JkWebBundlePlan plan = sed::level::planJkWebBundle(parsed.core);
    Json out = jkWebBundlePlanJson(plan, inputSha256);

    if ( !plan.canBuild )
    {
        out.set("exitCode", Json::makeNumber(kExitInput));
        throw AgentError{ kExitInput, "jkweb-bundle plan is blocked", "jkwebBundleBlocked", std::move(out), true };
    }

    if ( outPath.has_value() )
    {
        const std::string ext = extensionOf(*outPath);
        if ( ext != plan.archiveExtension )
        {
            fail(kExitUsage, "jkweb-bundle output must end in " + plan.archiveExtension);
        }
        if ( parsed.expectedOutputSha256.has_value() && lower(*parsed.expectedOutputSha256) != plan.outputSha256 )
        {
            fail(kExitConflict, "expectedOutputSha256 does not match the current jkweb-bundle plan");
        }
        if ( parsed.expectedManifestSha256.has_value() && lower(*parsed.expectedManifestSha256) != plan.manifestSha256 )
        {
            fail(kExitConflict, "expectedManifestSha256 does not match the current jkweb-bundle plan");
        }
        const fs::path srcRef = lvlPath.value_or(fs::path{});
        checkNewOutputTarget(srcRef, *outPath, true);
        writeNewFileAtomic(*outPath, plan.outputData);
        out.set("output", Json::makeString(pathForDiagnostic(*outPath)));
        out.set("written", Json::makeBool(true));
        out.set("bytesWritten", Json::makeNumber(static_cast<double>(plan.outputBytes)));
    }
    return out;
}

std::string captureInputFile(const fs::path& path, const std::size_t maxBytes)
{
    return activeSourceReads ? activeSourceReads->capture(path, maxBytes) : detail::readBoundedFile(path, maxBytes);
}

} // namespace

ParsedWorkbenchQuery parseWorkbenchQuery(const Json& request)
{
    using Collection = sed::level::WorkbenchCollection;
    static constexpr std::pair<std::string_view, Collection> collections[]{
        { "surfaces", Collection::surfaces }, { "things", Collection::things },
        { "thingContainment", Collection::thingContainment }, { "sectors", Collection::sectors },
        { "lights", Collection::lights }
    };
    const auto* collection = request.find("collection");
    if ( !collection || collection->type != Json::Type::String )
    {
        fail(kExitUsage, "request requires string 'collection'");
    }
    const auto found = std::find_if(std::begin(collections), std::end(collections),
        [&](const auto& entry) { return entry.first == collection->str; });
    if ( found == std::end(collections) )
    {
        fail(kExitUsage, "unknown workbench collection '" + collection->str + "'");
    }
    ParsedWorkbenchQuery query;
    query.collection = found->second;
    if ( request.find("sector") )
    {
        query.sector = int32Field(request, "sector", 0);
    }
    if ( const auto* filter = request.find("filter") )
    {
        if ( !filter->isObject() )
        {
            fail(kExitUsage, "'filter' must be an object");
        }
        auto& parsed = query.filter.emplace();
        if ( filter->find("materialIndex") )
        {
            parsed.materialIndex = int32Field(*filter, "materialIndex", 0);
        }
        if ( filter->find("layer") )
        {
            parsed.layer = int32Field(*filter, "layer", 0);
        }
        parsed.name = optionalString(*filter, "name");
        parsed.templateName = optionalString(*filter, "templateName");
        parsed.flags = maskField(*filter, "flags");
        parsed.surfFlags = maskField(*filter, "surfFlags");
        parsed.faceFlags = maskField(*filter, "faceFlags");
        parsed.adjoinFlags = maskField(*filter, "adjoinFlags");
    }
    query.search = optionalString(request, "search").value_or("");
    return query;
}

std::string readFileBytes(const fs::path& path, const std::size_t maxBytes)
{
    try
    {
        return captureInputFile(path, maxBytes);
    }
    catch (const detail::SourceRevisionError& error) { fail(kExitConflict, error.what()); }
    catch (const detail::InputReadError& error)
    {
        failCoded(kExitInput, error.kind == detail::InputReadError::Kind::LimitExceeded
            ? "inputTooLarge" : "inputReadFailed", error.what());
    }
}

std::size_t nativeReceiptLimit()
{
    return activeCommandOptions ? std::min(kMaxRequestBytes, activeCommandOptions->nativeReceiptLimit) : kMaxRequestBytes;
}

void writeNewFileAtomic(const fs::path& path, std::string_view bytes)
{
    try
    {
        detail::createNewOutputFile(path, bytes, [] {
            if (activeResourceChecks)
                for (const auto& check : *activeResourceChecks) check();
            if (activeSourceReads) activeSourceReads->requireUnchanged();
        });
    }
    catch (const detail::ResourceRevisionError& error) { fail(kExitConflict, error.what()); }
    catch (const detail::SourceRevisionError& error) { fail(kExitConflict, error.what()); }
    catch (const std::exception& error)
    {
        fail(kExitRefusal, "cannot publish new output file: " + std::string(error.what()));
    }
}

Json readRequest(const std::string& path)
{
    return readRequestFile(fs::path(path));
}

Json readRequestFile(const fs::path& path)
{
    std::string bytes;
    try
    {
        auto& input = activeCommandOptions && activeCommandOptions->requestInput
            ? *activeCommandOptions->requestInput : std::cin;
        bytes = path == "-" ? detail::readBoundedStream(input, kMaxRequestBytes)
            : captureInputFile(path, kMaxRequestBytes);
    }
    catch ( const detail::SourceRevisionError& error )
    {
        fail(kExitConflict, error.what());
    }
    catch ( const detail::InputReadError& error )
    {
        if ( error.kind == detail::InputReadError::Kind::LimitExceeded )
        {
            fail(kExitUsage, "request exceeds the 1 MiB cap");
        }
        fail(kExitInput, error.what());
    }
    if ( bytes.size() >= 3 && bytes.compare(0, 3, "\xEF\xBB\xBF") == 0 )
    {
        bytes.erase(0, 3);
    }
    try
    {
        return parseJson(bytes);
    }
    catch ( const std::exception& error )
    {
        fail(kExitUsage, std::string("malformed request JSON: ") + error.what());
    }
}

Json cmdLowerSplitCogs(const std::vector<std::string>& args)
{
    if (args.size() < 2 || args.size() > 3)
        fail(kExitUsage, "lower-split-cogs requires <level> <request.json|-> [new-output.jkl]");
    const fs::path inputPath = args[0];
    const auto doc = openDocument(inputPath);
    const Json request = readRequest(args[1]);
    if (!request.isObject()) fail(kExitUsage, "lower-split-cogs request must be a JSON object");
    checkRevision(doc, request);

    sed::level::CogLoweringOptions options{};
    options.target = sed::assets::cogTargetForProject(doc.level.kind);
    if (const Json* fallback = request.find("allowRouterProxyFallback"))
    {
        if (fallback->type != Json::Type::Bool) fail(kExitUsage, "allowRouterProxyFallback must be boolean");
        options.allowRouterProxyFallback = fallback->boolean;
    }
    if (const Json* prefix = request.find("generatedPrefix"))
    {
        if (prefix->type != Json::Type::String || prefix->str.empty() || prefix->str.size() > 16)
            fail(kExitUsage, "generatedPrefix must be 1..16 ASCII characters");
        options.generatedPrefix = prefix->str;
    }
    std::map<std::string, std::string> inlineScripts;
    if (const Json* scripts = request.find("scripts"))
    {
        if (!scripts->isObject()) fail(kExitUsage, "scripts must be an object mapping script filename to source text");
        for (const auto& [k, v] : scripts->object)
        {
            if (v.type != Json::Type::String) fail(kExitUsage, "scripts values must be strings");
            inlineScripts[lower(k)] = v.str;
        }
    }
    std::optional<CogArchiveSet> archiveSet;
    if (request.find("resourceArchives")) archiveSet = loadCogArchives(request);

    const sed::level::CogSourceResolver resolver = [&](const std::string_view name) -> std::optional<std::string>
    {
        const std::string key = lower(std::string(name));
        if (const auto it = inlineScripts.find(key); it != inlineScripts.end()) return it->second;
        if (archiveSet)
        {
            if (const auto match = sed::assets::findCogScript(name, archiveSet->archives); match && match->source)
                return match->source->text;
        }
        return std::nullopt;
    };

    const auto result = sed::level::lowerSplitCogBindings(doc.level, resolver, options);
    Json diagnostics = Json::makeArray();
    for (const auto& d : result.diagnostics)
    {
        Json row = Json::makeObject();
        row.set("severity", Json::makeString(
            d.severity == sed::assets::CogDiagnosticSeverity::error ? "error"
            : d.severity == sed::assets::CogDiagnosticSeverity::warning ? "warning" : "note"));
        row.set("code", Json::makeString(d.code));
        row.set("cogIndex", Json::makeNumber(static_cast<double>(d.cogIndex)));
        row.set("scriptName", Json::makeString(d.scriptName));
        row.set("symbolName", Json::makeString(d.symbolName));
        row.set("line", Json::makeNumber(static_cast<double>(d.line)));
        row.set("message", cogReportText(d.message));
        diagnostics.array.push_back(std::move(row));
    }
    Json scriptsOut = Json::makeArray();
    for (const auto& s : result.generatedScripts)
    {
        Json row = Json::makeObject();
        row.set("fileName", Json::makeString(s.fileName));
        row.set("sourceText", Json::makeString(s.sourceText));
        row.set("sourceSha256Hex", Json::makeString(s.sourceSha256Hex));
        row.set("sourceCogIndex", Json::makeNumber(static_cast<double>(s.sourceCogIndex)));
        row.set("originalScriptName", Json::makeString(s.originalScriptName));
        row.set("strategy", Json::makeString(s.strategy));
        scriptsOut.array.push_back(std::move(row));
    }
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(result.ok));
    out.set("command", Json::makeString("lower-split-cogs"));
    out.set("inputSha256", Json::makeString(doc.inputSha256));
    out.set("sourceRevision", Json::makeString(doc.sourceRevision));
    out.set("bindingsInspected", Json::makeNumber(static_cast<double>(result.bindingsInspected)));
    out.set("bindingsExpanded", Json::makeNumber(static_cast<double>(result.bindingsExpanded)));
    out.set("bindingsRouted", Json::makeNumber(static_cast<double>(result.bindingsRouted)));
    out.set("bindingsPrimaryOnly", Json::makeNumber(static_cast<double>(result.bindingsPrimaryOnly)));
    out.set("generatedScripts", std::move(scriptsOut));
    out.set("diagnostics", std::move(diagnostics));
    if (!result.ok)
    {
        throw AgentError{ kExitRefusal, "lowerSplitCogBindings failed (see diagnostics)", "cogLoweringRefused", std::move(out), true };
    }
    const auto built = sed::assets::buildJklExport(result.loweredLevel);
    const std::string outputSha = sha256Hex(built.text);
    out.set("outputSha256", Json::makeString(outputSha));
    if (args.size() == 3)
    {
        const fs::path outputPath = args[2];
        checkNewOutputTarget(inputPath, outputPath, true);
        writeNewFileAtomic(outputPath, built.text);
        out.set("output", Json::makeString(outputPath.string()));
    }
    return out;
}

Json cmdPlayFromHere(const std::vector<std::string>& args)
{
    if (args.size() != 6)
        fail(kExitUsage, "play-from-here requires <level> <x> <y> <z> <yawDeg> <new-output.jkl>");
    const fs::path inputPath = args[0];
    const auto parseDoubleArg = [](const std::string& raw, const char* label) -> double
    {
        double val = 0.0;
        const auto res = sed::text::fromChars(raw.data(), raw.data() + raw.size(), val);
        if (res.ec != std::errc{} || res.ptr != raw.data() + raw.size() || !std::isfinite(val))
            fail(kExitUsage, std::string("play-from-here '") + label + "' must be a finite number");
        return val;
    };
    const sed::TVector cameraPos{
        parseDoubleArg(args[1], "x"),
        parseDoubleArg(args[2], "y"),
        parseDoubleArg(args[3], "z")
    };
    const double yawDeg = parseDoubleArg(args[4], "yawDeg");
    const fs::path outputPath = args[5];
    if (extensionOf(outputPath) != ".jkl")
        fail(kExitUsage, "play-from-here output must end in .jkl");
    const auto doc = openDocument(inputPath);
    const auto prepared = sed::level::levelCreatePlayFromHereCopy(doc.level, cameraPos, yawDeg, true);
    if (!prepared.ok)
        failCoded(kExitRefusal, "playFromHereRefused", prepared.error.empty() ? "Could not build Play From Here copy" : prepared.error);
    const auto built = sed::assets::buildJklExport(prepared.level);
    checkNewOutputTarget(inputPath, outputPath, true);
    writeNewFileAtomic(outputPath, built.text);
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("play-from-here"));
    out.set("inputSha256", Json::makeString(doc.inputSha256));
    out.set("spawnSector", Json::makeNumber(static_cast<double>(prepared.spawnSector)));
    out.set("spawnThingIndex", Json::makeNumber(static_cast<double>(prepared.spawnThingIndex)));
    out.set("output", Json::makeString(outputPath.string()));
    out.set("outputSha256", Json::makeString(sha256Hex(built.text)));
    return out;
}

Json cmdCogTraceParse(const std::vector<std::string>& args)
{
    if (args.empty() || args.size() > 2)
        fail(kExitUsage, "cog-trace-parse requires <trace.txt> [expected-revision]");
    const std::string bytes = readFileBytes(fs::path(args[0]), 4u * 1024u * 1024u);
    const std::string expectedRev = args.size() == 2 ? args[1] : std::string{};
    const auto parsed = sed::assets::parseRuntimeCogTrace(bytes, expectedRev);
    if (!parsed.ok)
        failCoded(kExitRefusal, "cogTraceParseFailed", parsed.error.empty() ? "Could not parse runtime COG trace" : parsed.error);
    Json breakpoints = Json::makeArray();
    for (const auto& bp : parsed.breakpoints)
    {
        Json row = Json::makeObject();
        row.set("time", Json::makeNumber(bp.time));
        row.set("cog", Json::makeNumber(static_cast<double>(bp.cog)));
        row.set("message", Json::makeString(bp.message));
        row.set("senderType", Json::makeNumber(static_cast<double>(bp.senderType)));
        row.set("senderRef", Json::makeNumber(static_cast<double>(bp.senderRef)));
        row.set("sourceType", Json::makeNumber(static_cast<double>(bp.sourceType)));
        row.set("sourceRef", Json::makeNumber(static_cast<double>(bp.sourceRef)));
        breakpoints.array.push_back(std::move(row));
    }
    Json statuses = Json::makeArray();
    for (const auto& st : parsed.cogStatuses)
    {
        Json row = Json::makeObject();
        row.set("cogIndex", Json::makeNumber(static_cast<double>(st.cogIndex)));
        row.set("scriptName", Json::makeString(st.scriptName));
        row.set("state", Json::makeString(st.state));
        row.set("nextPulseTime", Json::makeNumber(st.nextPulseTime));
        statuses.array.push_back(std::move(row));
    }
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("cog-trace-parse"));
    out.set("engineId", Json::makeString(parsed.engineId));
    out.set("appliedRevision", Json::makeString(parsed.appliedRevision));
    out.set("breakpoints", std::move(breakpoints));
    out.set("cogStatuses", std::move(statuses));
    out.set("skippedLines", Json::makeNumber(static_cast<double>(parsed.skippedLines)));
    out.set("truncated", Json::makeBool(parsed.truncated));
    return out;
}

Json cmdModelDissolve(const std::vector<std::string>& args)
{
    if (args.size() != 2)
        fail(kExitUsage, "model-dissolve requires <input.3do> <new-output.3do>");
    const fs::path inputPath = args[0];
    const fs::path outputPath = args[1];
    const std::string bytes = readFileBytes(inputPath, 16u * 1024u * 1024u);
    sed::assets::Model3do model;
    try
    {
        model = sed::assets::loadFrom3DO(
            std::as_bytes(std::span(bytes.data(), bytes.size())),
            { .lod = 0, .applyHierarchyTransforms = false });
    }
    catch (const std::exception& e)
    {
        fail(kExitInput, std::string("cannot parse 3DO: ") + e.what());
    }
    const auto dissolved = sed::assets::dissolveCoplanarTriangles3do(model);
    if (!dissolved.ok)
        failCoded(kExitRefusal, "modelDissolveFailed", dissolved.error.empty() ? "Coplanar dissolve failed" : dissolved.error);
    std::string text;
    try
    {
        text = sed::assets::saveTo3DO(model);
    }
    catch (const std::exception& e)
    {
        failCoded(kExitRefusal, "modelDissolveSaveRefused", e.what());
    }
    checkNewOutputTarget(inputPath, outputPath, false);
    writeNewFileAtomic(outputPath, text);
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("model-dissolve"));
    out.set("inputSha256", Json::makeString(sha256Hex(bytes)));
    out.set("pairsDissolved", Json::makeNumber(static_cast<double>(dissolved.pairsDissolved)));
    out.set("facesBefore", Json::makeNumber(static_cast<double>(dissolved.facesBefore)));
    out.set("facesAfter", Json::makeNumber(static_cast<double>(dissolved.facesAfter)));
    out.set("output", Json::makeString(outputPath.string()));
    out.set("outputSha256", Json::makeString(sha256Hex(text)));
    return out;
}

Json cmdModelTransplantHierarchy(const std::vector<std::string>& args)
{
    if (args.size() != 4)
        fail(kExitUsage, "model-transplant-hierarchy requires <target.3do> <donor.3do> <request.json|-> <new-output.3do>");
    const fs::path targetPath = args[0];
    const fs::path donorPath = args[1];
    const fs::path outputPath = args[3];
    const std::string targetBytes = readFileBytes(targetPath, 16u * 1024u * 1024u);
    const std::string donorBytes = readFileBytes(donorPath, 16u * 1024u * 1024u);
    const Json request = readRequest(args[2]);
    if (!request.isObject()) fail(kExitUsage, "model-transplant-hierarchy request must be a JSON object");
    const Json* mappingsJson = request.find("mappings");
    if (!mappingsJson || mappingsJson->type != Json::Type::Array || mappingsJson->array.empty())
        fail(kExitUsage, "model-transplant-hierarchy request requires a non-empty 'mappings' array");
    std::vector<sed::assets::HierarchyNodeMapping> mappings;
    for (const Json& entry : mappingsJson->array)
    {
        if (!entry.isObject()) fail(kExitUsage, "mapping entries must be objects");
        sed::assets::HierarchyNodeMapping m{};
        m.donorNodeName = requiredString(entry, "donorNodeName", "mapping");
        if (const Json* mesh = entry.find("targetMeshIndex"))
        {
            if (mesh->type != Json::Type::Number || std::floor(mesh->number) != mesh->number)
                fail(kExitUsage, "targetMeshIndex must be an integer");
            m.targetMeshIndex = static_cast<std::int32_t>(mesh->number);
        }
        if (entry.find("pivotOffset")) m.pivotOffset = pointField(entry, "pivotOffset");
        mappings.push_back(std::move(m));
    }
    sed::assets::Model3do targetModel, donorModel;
    try
    {
        targetModel = sed::assets::loadFrom3DO(std::as_bytes(std::span(targetBytes.data(), targetBytes.size())),
            { .lod = 0, .applyHierarchyTransforms = false });
        donorModel = sed::assets::loadFrom3DO(std::as_bytes(std::span(donorBytes.data(), donorBytes.size())),
            { .lod = 0, .applyHierarchyTransforms = false });
    }
    catch (const std::exception& e)
    {
        fail(kExitInput, std::string("cannot parse 3DO: ") + e.what());
    }
    const auto transplanted = sed::assets::transplantModelHierarchy(targetModel, donorModel, mappings);
    if (!transplanted.ok)
        failCoded(kExitRefusal, "modelTransplantFailed", transplanted.error.empty() ? "Hierarchy transplant failed" : transplanted.error);
    std::string text;
    try
    {
        text = sed::assets::saveTo3DO(targetModel);
    }
    catch (const std::exception& e)
    {
        failCoded(kExitRefusal, "modelTransplantSaveRefused", e.what());
    }
    checkNewOutputTarget(targetPath, outputPath, false);
    writeNewFileAtomic(outputPath, text);
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("model-transplant-hierarchy"));
    out.set("nodesTransplanted", Json::makeNumber(static_cast<double>(transplanted.nodesTransplanted)));
    out.set("output", Json::makeString(outputPath.string()));
    out.set("outputSha256", Json::makeString(sha256Hex(text)));
    return out;
}

Json cmdMatRecipeCompile(const std::vector<std::string>& args)
{
    if (args.size() != 2)
        fail(kExitUsage, "mat-recipe-compile requires <request.json|-> <new-output.mat>");
    const Json request = readRequest(args[0]);
    if (!request.isObject()) fail(kExitUsage, "mat-recipe-compile request must be a JSON object");
    std::string recipeText;
    if (const Json* recipeFile = request.find("recipe"))
    {
        if (recipeFile->isObject())
            recipeText = readBoundFile(*recipeFile, "recipe", 1u << 20).bytes;
        else if (recipeFile->type == Json::Type::String)
            recipeText = recipeFile->str;
        else
            fail(kExitUsage, "'recipe' must be a bound file object {path, sha256} or JSON string");
    }
    else
    {
        fail(kExitUsage, "mat-recipe-compile requires 'recipe'");
    }
    const auto parsedRecipe = sed::assets::parseMatRecipeJson(recipeText);
    if (!parsedRecipe) fail(kExitInput, "cannot parse .redmat.json recipe");

    const Json* celsJson = request.find("cels");
    if (!celsJson || celsJson->type != Json::Type::Array || celsJson->array.empty() || celsJson->array.size() > 16)
        fail(kExitUsage, "mat-recipe-compile requires 1..16 'cels' entries");
    std::vector<sed::assets::RgbaImage> celImages;
    for (const Json& item : celsJson->array)
    {
        const BoundFile cel = readBoundFile(item, "cels entry", 64u << 20);
        const auto bytes = std::as_bytes(std::span(cel.bytes.data(), cel.bytes.size()));
        const bool jpeg = cel.bytes.size() >= 2
            && static_cast<unsigned char>(cel.bytes[0]) == 0xFFu
            && static_cast<unsigned char>(cel.bytes[1]) == 0xD8u;
        celImages.push_back(jpeg ? sed::assets::decodeJpeg(bytes) : sed::assets::decodePng(bytes));
    }
    std::optional<sed::assets::CmpPalette> palette;
    if (const Json* palJson = request.find("palette"))
    {
        const BoundFile palFile = readBoundFile(*palJson, "palette", 1u << 20);
        palette = sed::assets::parseCmpPalette(std::as_bytes(std::span(palFile.bytes.data(), palFile.bytes.size())));
        if (!palette) fail(kExitInput, "cannot parse CMP palette: " + palFile.path.string());
    }
    const auto compiled = sed::assets::compileMatRecipe(*parsedRecipe, celImages, palette ? &*palette : nullptr);
    if (!compiled.ok)
        failCoded(kExitRefusal, "matRecipeCompileFailed", compiled.error.empty() ? "MAT recipe compilation failed" : compiled.error);
    const fs::path outputPath = args[1];
    checkNewOutputTarget(outputPath, outputPath, false);
    const std::string matBytes(reinterpret_cast<const char*>(compiled.mat.bytes.data()), compiled.mat.bytes.size());
    writeNewFileAtomic(outputPath, matBytes);
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("mat-recipe-compile"));
    out.set("name", Json::makeString(parsedRecipe->name));
    out.set("output", Json::makeString(outputPath.string()));
    out.set("outputSha256", Json::makeString(sha256Hex(matBytes)));
    return out;
}

// A colormap for palette work. A whole CMP gives its light tables, which say which entries are
// fullbright; a file with only a palette gives none, so no entry counts as fullbright.
sed::assets::CmpFile colormapOrPalette(const BoundFile& file, const char* what)
{
    const auto bytes = std::as_bytes(std::span(file.bytes.data(), file.bytes.size()));
    if ( const auto whole = sed::assets::parseCmp(bytes) ) return *whole;
    const auto palette = sed::assets::parseCmpPalette(bytes);
    if ( !palette ) fail(kExitInput, std::string("cannot parse ") + what + " CMP palette: " + file.path.string());
    sed::assets::CmpFile out{};
    out.palette = *palette;
    return out;
}

Json cmdMatBatchCmp(const std::vector<std::string>& args)
{
    if (args.size() != 1)
        fail(kExitUsage, "mat-batch-cmp requires <request.json|->");
    const Json request = readRequest(args[0]);
    if (!request.isObject()) fail(kExitUsage, "mat-batch-cmp request must be a JSON object");
    for (const auto& [key, value] : request.object)
    {
        (void)value;
        if (key != "schemaVersion" && key != "sourcePalette" && key != "targetPalette" && key != "inputs"
            && key != "method" && key != "dither")
            fail(kExitUsage, "Unknown field '" + key + "' in mat-batch-cmp request");
    }
    const Json* srcPalJson = request.find("sourcePalette");
    const Json* dstPalJson = request.find("targetPalette");
    const Json* inputsJson = request.find("inputs");
    if (!srcPalJson || !dstPalJson || !inputsJson || inputsJson->type != Json::Type::Array || inputsJson->array.empty())
        fail(kExitUsage, "mat-batch-cmp requires sourcePalette, targetPalette, and non-empty inputs");
    // indexTable moves each palette index to one index and keeps the file's own mips; requantize
    // decodes to colour and builds the MAT again, which is the only way to dither.
    bool requantize = false;
    if (const Json* method = request.find("method"))
    {
        if (method->type != Json::Type::String || (method->str != "indexTable" && method->str != "requantize"))
            fail(kExitUsage, "mat-batch-cmp 'method' must be \"indexTable\" or \"requantize\"");
        requantize = method->str == "requantize";
    }
    sed::assets::IndexedMatOptions options{};
    if (const Json* d = request.find("dither"))
    {
        if (d->type != Json::Type::Bool) fail(kExitUsage, "mat-batch-cmp 'dither' must be boolean");
        if (!requantize && d->boolean)
            fail(kExitUsage, "mat-batch-cmp 'dither' needs \"method\":\"requantize\"; an index table cannot dither");
        options.dither = d->boolean;
    }
    const BoundFile srcPalFile = readBoundFile(*srcPalJson, "sourcePalette", 1u << 20);
    const BoundFile dstPalFile = readBoundFile(*dstPalJson, "targetPalette", 1u << 20);
    const sed::assets::CmpFile srcCmp = colormapOrPalette(srcPalFile, "source");
    const sed::assets::CmpFile dstCmp = colormapOrPalette(dstPalFile, "target");

    std::vector<std::pair<std::string, std::vector<std::byte>>> inputs;
    std::vector<fs::path> outputs;
    for (const Json& entry : inputsJson->array)
    {
        if (!entry.isObject()) fail(kExitUsage, "mat-batch-cmp input entry must be an object");
        // An entry is a bound file {path, sha256} plus where its converted copy goes. The bound-file
        // reader admits only its own fields, so 'output' is taken off before the entry reaches it.
        const fs::path outPath = requiredString(entry, "output", "inputs entry");
        Json source = entry;
        source.object.erase("output");
        const BoundFile matFile = readBoundFile(source, "inputs entry", 16u << 20);
        if ( std::find(outputs.begin(), outputs.end(), outPath) != outputs.end() )
            fail(kExitUsage, "mat-batch-cmp inputs name the output " + outPath.string() + " more than once");
        checkNewOutputTarget(matFile.path, outPath, false);
        std::vector<std::byte> raw(matFile.bytes.size());
        std::memcpy(raw.data(), matFile.bytes.data(), matFile.bytes.size());
        inputs.emplace_back(matFile.path.filename().string(), std::move(raw));
        outputs.push_back(outPath);
    }
    Json items = Json::makeArray();
    const auto publish = [&](Json& row, const std::size_t i, const std::string& matBytes, const double meanError)
    {
        writeNewFileAtomic(outputs[i], matBytes);
        row.set("output", Json::makeString(outputs[i].string()));
        row.set("outputSha256", Json::makeString(sha256Hex(matBytes)));
        row.set("meanError", Json::makeNumber(meanError));
    };
    if (requantize)
    {
        const auto results = sed::assets::batchConvertMatsToColormap(inputs, srcCmp, dstCmp, options);
        for (std::size_t i = 0; i < results.size(); ++i)
        {
            const auto& r = results[i];
            Json row = Json::makeObject();
            row.set("name", Json::makeString(r.name));
            row.set("ok", Json::makeBool(r.ok));
            if (r.ok)
            {
                publish(row, i, r.matBytes, r.meanError);
                row.set("fullbrightTexelsBefore", Json::makeNumber(static_cast<double>(r.fullbrightTexelsBefore)));
                row.set("fullbrightTexelsAfter", Json::makeNumber(static_cast<double>(r.fullbrightTexelsAfter)));
            }
            else row.set("error", Json::makeString(r.error));
            items.array.push_back(std::move(row));
        }
    }
    else
    {
        for (std::size_t i = 0; i < inputs.size(); ++i)
        {
            const auto r = sed::assets::remapMatToColormap(inputs[i].second, srcCmp, dstCmp);
            Json row = Json::makeObject();
            row.set("name", Json::makeString(inputs[i].first));
            row.set("ok", Json::makeBool(r.ok));
            if (r.ok)
            {
                publish(row, i, r.matBytes, r.meanError);
                row.set("texels", Json::makeNumber(static_cast<double>(r.texels)));
                row.set("changedTexels", Json::makeNumber(static_cast<double>(r.changedTexels)));
                row.set("fullbrightTexelsBefore", Json::makeNumber(static_cast<double>(r.fullbrightTexelsBefore)));
                row.set("fullbrightTexelsAfter", Json::makeNumber(static_cast<double>(r.fullbrightTexelsAfter)));
            }
            else row.set("error", Json::makeString(r.error));
            items.array.push_back(std::move(row));
        }
    }
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("mat-batch-cmp"));
    out.set("method", Json::makeString(requantize ? "requantize" : "indexTable"));
    out.set("results", std::move(items));
    return out;
}

// Which 8-bit textures draw palette entries the colormap shows at full brightness, and how much
// of each. Those texels glow in a dark room in the software renderer and are flat-lit in the
// hardware one; a texture made from an image often lands on them by accident.
Json cmdMatFullbright(const std::vector<std::string>& args)
{
    if (args.size() < 2 || args.size() > 257)
        fail(kExitUsage, "mat-fullbright requires <colormap.cmp> and 1 to 256 .mat paths");
    const auto pathFromArg = [](const std::string& path) {
        if (!isUtf8PathText(path)) fail(kExitUsage, "mat-fullbright paths must be valid UTF-8 without NUL bytes");
        return pathFromUtf8(path);
    };
    const fs::path cmpPath = pathFromArg(args[0]);
    const std::string cmpBytes = readFileBytes(cmpPath, 1u << 20);
    const auto cmp = sed::assets::parseCmp(std::as_bytes(std::span(cmpBytes.data(), cmpBytes.size())));
    if (!cmp) fail(kExitInput, "cannot parse CMP with its light tables: " + args[0]);
    const std::array<bool, 256> glows = sed::assets::cmpFullbrightIndices(*cmp);
    Json glowing = Json::makeArray();
    for (std::size_t i = 0; i < glows.size(); ++i)
        if (glows[i]) glowing.array.push_back(Json::makeNumber(static_cast<double>(i)));

    Json materials = Json::makeArray();
    std::size_t withFullbright = 0;
    const std::set<std::string> paths(args.begin() + 1, args.end());
    for (const std::string& arg : paths)
    {
        const fs::path path = pathFromArg(arg);
        if (lower(pathForDiagnostic(path.extension())) != ".mat") fail(kExitUsage, "mat-fullbright accepts only .mat paths after the colormap");
        const std::string bytes = readFileBytes(path, 16u << 20);
        Json row = Json::makeObject();
        row.set("path", Json::makeString(arg));
        row.set("inputSha256", Json::makeString(sha256Hex(bytes)));
        std::array<std::size_t, 256> counts{};
        try { counts = sed::assets::matPaletteHistogram(std::as_bytes(std::span(bytes.data(), bytes.size()))); }
        catch (const std::exception& e) { fail(kExitInput, "mat-fullbright: " + arg + " is unreadable: " + e.what()); }
        std::size_t texels = 0, fullbright = 0;
        Json indices = Json::makeArray();
        for (std::size_t i = 0; i < counts.size(); ++i)
        {
            texels += counts[i];
            if (!glows[i] || counts[i] == 0) continue;
            fullbright += counts[i];
            Json entry = Json::makeObject();
            entry.set("index", Json::makeNumber(static_cast<double>(i)));
            Json rgb = Json::makeArray();
            rgb.array.push_back(Json::makeNumber(cmp->palette[i].r));
            rgb.array.push_back(Json::makeNumber(cmp->palette[i].g));
            rgb.array.push_back(Json::makeNumber(cmp->palette[i].b));
            entry.set("rgb", std::move(rgb));
            entry.set("texels", Json::makeNumber(static_cast<double>(counts[i])));
            indices.array.push_back(std::move(entry));
        }
        row.set("palettized", Json::makeBool(texels != 0));
        row.set("texels", Json::makeNumber(static_cast<double>(texels)));
        row.set("fullbrightTexels", Json::makeNumber(static_cast<double>(fullbright)));
        row.set("fullbrightShare", Json::makeNumber(texels != 0 ? static_cast<double>(fullbright) / static_cast<double>(texels) : 0.0));
        row.set("fullbrightIndices", std::move(indices));
        withFullbright += fullbright != 0 ? 1u : 0u;
        materials.array.push_back(std::move(row));
    }
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("mat-fullbright"));
    out.set("colormapSha256", Json::makeString(sha256Hex(cmpBytes)));
    out.set("colormapFullbrightIndices", std::move(glowing));
    out.set("materials", std::move(materials));
    out.set("materialsWithFullbright", Json::makeNumber(static_cast<double>(withFullbright)));
    return out;
}

Json cmdTerrain3doTiles(const std::vector<std::string>& args)
{
    if (args.size() != 2)
        fail(kExitUsage, "terrain-3do-tiles requires <request.json|-> <output-dir>");
    const Json request = readRequest(args[0]);
    if (!request.isObject()) fail(kExitUsage, "terrain-3do-tiles request must be a JSON object");
    sed::level::TerrainParameters params{};
    params.origin = pointField(request, "origin");
    params.cellSize = numberField(request, "cellSize", 0);
    params.headroom = numberField(request, "headroom", 0);
    params.columns = int32Field(request, "columns", 0);
    params.rows = int32Field(request, "rows", 0);
    const Json* heights = request.find("heights");
    if (!heights || heights->type != Json::Type::Array)
        fail(kExitUsage, "terrain-3do-tiles requires 'heights' array");
    for (const Json& v : heights->array)
    {
        if (v.type != Json::Type::Number) fail(kExitUsage, "terrain-3do-tiles heights entries must be numbers");
        params.heights.push_back(v.number);
    }
    if (const Json* strokes = request.find("sculptStrokes"))
    {
        if (strokes->type != Json::Type::Array) fail(kExitUsage, "sculptStrokes must be an array");
        for (const Json& s : strokes->array)
        {
            if (!s.isObject()) fail(kExitUsage, "sculptStrokes entries must be objects");
            const std::string opStr = requiredString(s, "op", "sculptStroke");
            sed::level::TerrainSculptOp op = sed::level::TerrainSculptOp::Raise;
            if (opStr == "raise") op = sed::level::TerrainSculptOp::Raise;
            else if (opStr == "lower") op = sed::level::TerrainSculptOp::Lower;
            else if (opStr == "smooth") op = sed::level::TerrainSculptOp::Smooth;
            else if (opStr == "flatten") op = sed::level::TerrainSculptOp::Flatten;
            else fail(kExitUsage, "sculptStroke op must be raise, lower, smooth or flatten");
            const double flattenHeight = s.find("flattenHeight") ? numberField(s, "flattenHeight", 0) : 0.0;
            sed::level::terrainSculptHeights(params, numberField(s, "centerX", 0), numberField(s, "centerY", 0),
                numberField(s, "radius", 0), numberField(s, "strength", 0), op, flattenHeight);
        }
    }
    std::string material = "dflt.mat";
    if (const Json* m = request.find("material"); m && m->type == Json::Type::String && !m->str.empty())
        material = m->str;
    std::int32_t tileCells = 1;
    if (request.find("tileCells")) tileCells = int32Field(request, "tileCells", 0);
    const auto tiles = sed::level::levelBuildPerSectorTerrainModels(params, material, tileCells);
    if (!tiles || tiles->empty())
        failCoded(kExitRefusal, "terrain3doTilesFailed", "Could not build per-sector terrain 3DO tiles");
    const fs::path outDir = args[1];
    std::error_code ec;
    fs::create_directories(outDir, ec);
    Json tilesJson = Json::makeArray();
    for (const auto& tile : *tiles)
    {
        const fs::path tilePath = outDir / ("tile_r" + std::to_string(tile.row) + "_c" + std::to_string(tile.column) + ".3do");
        checkNewOutputTarget(tilePath, tilePath, false);
        const std::string text = sed::assets::saveTo3DO(tile.model);
        writeNewFileAtomic(tilePath, text);
        Json row = Json::makeObject();
        row.set("row", Json::makeNumber(static_cast<double>(tile.row)));
        row.set("column", Json::makeNumber(static_cast<double>(tile.column)));
        Json origin = Json::makeArray();
        origin.array = { Json::makeNumber(tile.origin.x), Json::makeNumber(tile.origin.y), Json::makeNumber(tile.origin.z) };
        row.set("origin", std::move(origin));
        row.set("output", Json::makeString(tilePath.string()));
        row.set("outputSha256", Json::makeString(sha256Hex(text)));
        tilesJson.array.push_back(std::move(row));
    }
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("terrain-3do-tiles"));
    out.set("tileCount", Json::makeNumber(static_cast<double>(tiles->size())));
    out.set("tiles", std::move(tilesJson));
    return out;
}

Json cmdCutsceneDialogueScript(const std::vector<std::string>& args)
{
    if (args.size() != 2)
        fail(kExitUsage, "cutscene-dialogue-script requires <request.json|-> <new-output.cog>");
    const Json request = readRequest(args[0]);
    if (!request.isObject()) fail(kExitUsage, "cutscene-dialogue-script request must be a JSON object");
    sed::level::CutsceneAssistantRequest req{};
    if (request.find("speed")) req.speed = numberField(request, "speed", 0);
    if (request.find("hold")) req.hold = numberField(request, "hold", 0);
    if (const Json* once = request.find("once"); once && once->type == Json::Type::Bool) req.once = once->boolean;
    const Json* cuesJson = request.find("dialogueCues");
    if (!cuesJson || cuesJson->type != Json::Type::Array || cuesJson->array.empty() || cuesJson->array.size() > 32)
        fail(kExitUsage, "cutscene-dialogue-script requires 1..32 'dialogueCues'");
    for (const Json& c : cuesJson->array)
    {
        if (!c.isObject()) fail(kExitUsage, "dialogueCues entries must be objects");
        sed::level::CutsceneDialogueCue cue{};
        cue.uniStringKey = int32Field(c, "uniStringKey", 0);
        if (c.find("duration")) cue.duration = numberField(c, "duration", 0);
        if (const Json* sk = c.find("skippable"); sk && sk->type == Json::Type::Bool) cue.skippable = sk->boolean;
        req.dialogueCues.push_back(cue);
    }
    const std::string text = sed::level::buildCutsceneDialogueScriptText(req);
    const auto compiled = sed::assets::compileCog("red_cutscene_dialogue.cog", text, sed::assets::CogPreflightTarget::jk);
    if (!compiled.loads)
        failCoded(kExitRefusal, "cutsceneDialogueCompileFailed", "Generated cutscene dialogue script failed retail COG compilation");
    const fs::path outputPath = args[1];
    checkNewOutputTarget(outputPath, outputPath, false);
    writeNewFileAtomic(outputPath, text);
    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("cutscene-dialogue-script"));
    out.set("cues", Json::makeNumber(static_cast<double>(req.dialogueCues.size())));
    out.set("output", Json::makeString(outputPath.string()));
    out.set("outputSha256", Json::makeString(sha256Hex(text)));
    return out;
}

Json runCommand(const std::string& command, const std::vector<std::string>& args)
{
    return runCommand(command, args, CommandOptions{});
}

Json runCommand(const std::string& command, const std::vector<std::string>& args, const CommandOptions& options)
{
    // Preserve native diagnostic bytes for legacy callers such as dependencies.
    const bool nativeAuthoring = isModelNativeCommand(command);
    const bool levelCommand = isLevelPathCommand(command);
    CommandSourceScope sourceScope(options, command == "model-lint" || nativeAuthoring || levelCommand
        || command == "campaign-check" ? pathForDiagnostic : detail::legacyPathBytes);
    if ( nativeAuthoring )
    {
        if ( command == "model-collision-compare" )
        {
            return modelCollisionCompare(args);
        }
        if ( command == "model-native-inspect" )
        {
            return modelNativeInspect(args);
        }
        return modelNativePlanOrApply(args, command == "model-native-apply");
    }
    if ( command == "campaign-check" )
    {
        return campaignCheck(args);
    }
    if (command == "schema") return cmdSchema(args);
    if ( levelCommand )
    {
        try
        {
            if ( command == "mots-bake-delta" ) return cmdMotsBakeDelta(args);
            if ( command == "inspect" ) return cmdInspect(args);
            if ( command == "new" ) return cmdNew(args);
            if ( command == "query" ) return cmdQuery(args);
            if ( command == "select" ) return cmdSelect(args);
            if ( command == "map-requirements" ) return cmdMapRequirements(args);
            if ( command == "validate" ) return cmdValidate(args);
            if ( command == "cog-links" ) return cmdCogLinks(args);
            if ( command == "plan" ) return planOrApply(args, false);
            if ( command == "apply" ) return planOrApply(args, true);
            fail(kExitUsage, "Unknown level command");
        }
        catch ( const AgentError& error )
        {
            if ( !isValidJsonUtf8(error.message) )
            {
                throw AgentError{ error.code, "Level command failed with an unrepresentable diagnostic", error.errorCode };
            }
            throw;
        }
        catch ( const fs::filesystem_error& )
        {
            fail(kExitInput, "Cannot access the native filesystem path");
        }
    }
    if (command == "mots-jk-light") return motsJkLight(args);
    if (command == "model-arch-bake") return modelArchBake(args);
    if (command == "convert") return cmdConvert(args);
    if (command == "archive") return cmdArchive(args);
    if (command == "extract") return cmdExtract(args);
    if (command == "launch-plan") return cmdLaunchPlan(args);
    if (command == "item-placement-check") return cmdItemPlacementCheck(args);
    if (command == "snapshot") return cmdSnapshot(args);
    if (command == "overview") return cmdOverview(args);
    if (command == "bindings") return cmdBindings(args);
    if (command == "workbench-query") return cmdWorkbenchQuery(args);
    if (command == "arch-validate") return cmdArchValidate(args);
    if (command == "package-plan") return cmdPackagePlan(args);
    if (command == "dependencies") return cmdDependencies(args);
    if (command == "projectile-audit") return cmdProjectileAudit(args);
    if (command == "native-inspect") return cmdNativeInspect(args);
    if (command == "package-apply") return cmdPackageApply(args);
    if (command == "addCog") return cogPlanOrApply(args, true);
    if (command == "rebindCogReference") return cogPlanOrApply(args, false);
    if (command == "prefab-capture") return cmdPrefabCapture(args);
    if (command == "export-dxf") return cmdExportDxf(args);
    if (command == "export-sectors-model") return cmdExportSectorsModel(args);
    if (command == "model-clip-sectors") return cmdModelClipSectors(args);
    if (command == "terrain-3do") return cmdTerrain3do(args);
    if (command == "statistics") return cmdStatistics(args);
    if (command == "level-metrics") return cmdLevelMetrics(args);
    if (command == "craft-audit") return cmdCraftAudit(args);
    if (command == "player-view-audit") return cmdPlayerViewAudit(args);
    if (command == "ride-audit") return cmdRideAudit(args);
    if (command == "fog-check") return cmdFogCheck(args);
    if (command == "fog-profile") return cmdFogProfile(args);
    if (command == "coop-audit") return cmdCoopAudit(args);
    if (command == "mp-flow-audit") return cmdMpFlowAudit(args);
    if (command == "openjkdf2-verify-plan") return cmdOpenJkdf2VerifyPlan(args);
    if (command == "uv-align-edge") return cmdUvAlignEdge(args);
    if (command == "carve-polygon") return cmdCarvePolygon(args);
    if (command == "hollow-block") return cmdHollowBlock(args);
    if (command == "split-oversized-faces") return cmdSplitOversizedFaces(args);
    if (command == "light-loss-cuts") return cmdLightLossCuts(args);
    if (command == "cog-wiring-graph") return cmdCogWiringGraph(args);
    if (command == "template-provenance") return cmdTemplateProvenance(args);
    if (command == "mat-convert-16bit") return cmdMatConvert16Bit(args);
    if (command == "export-floorplan") return cmdExportFloorplan(args);
    if (command == "thing-resize") return cmdThingResize(args);
    if (command == "surface-stamp-decal") return cmdSurfaceStampDecal(args);
    if (command == "terrain-bake-atlas") return cmdTerrainBakeAtlas(args);
    if (command == "destructible-wall") return cmdDestructibleWall(args);
    if (command == "slash-grate") return cmdSlashGrate(args);
    if (command == "conveyor") return cmdConveyor(args);
    if (command == "wind-tunnel") return cmdWindTunnel(args);
    if (command == "hazard-sector") return cmdHazardSector(args);
    if (command == "teleporter") return cmdTeleporter(args);
    if (command == "preset-capture") return cmdPresetCapture(args);
    if (command == "preset-mount") return cmdPresetMount(args);
    if (command == "spline-corridor") return cmdSplineCorridor(args);
    if (command == "bevel") return cmdBevel(args);
    if (command == "cleave-beam") return cmdCleaveBeam(args);
    if (command == "cut-sector-stairs") return cmdCutSectorStairs(args);
    if (command == "water-fill") return cmdWaterFill(args);
    if (command == "model-topology-op") return cmdModelTopologyOp(args);
    if (command == "simplify-wall-patches") return cmdSimplifyWallPatches(args);
    if (command == "surface-shell-op") return cmdSurfaceShellOp(args);
    if (command == "uv-stitch-chain") return cmdUvStitchChain(args);
    if (command == "uv-transfer-congruent") return cmdUvTransferCongruent(args);
    if (command == "model-uv-project") return cmdModelUvProject(args);
    if (command == "scatter-things") return cmdScatterThings(args);
    if (command == "thing-align-surface") return cmdThingAlignSurface(args);
    if (command == "array-sectors") return cmdArraySectors(args);
    if (command == "parity-sector-op") return cmdParitySectorOp(args);
    if (command == "merge-static-things") return cmdMergeStaticThings(args);
    if (command == "audit-runtime-headroom") return cmdAuditRuntimeHeadroom(args);
    if (command == "prepare-dynamic-rgb") return cmdPrepareDynamicRgb(args);
    if (command == "compile-lighting-states") return cmdCompileLightingStates(args);
    if (command == "mission-script-assistant") return cmdMissionScriptAssistant(args);
    if (command == "retail-portal-hygiene") return cmdRetailPortalHygiene(args);
    if (command == "model-articulation-op") return cmdModelArticulationOp(args);
    if (command == "sky-panorama-op") return cmdSkyPanoramaOp(args);
    if (command == "gameplay-sight-jump") return cmdGameplaySightJump(args);
    if (command == "par-audio-op") return cmdParAudioOp(args);
    if (command == "level-structural-diff") return cmdLevelStructuralDiff(args);
    if (command == "export-level-glb") return cmdExportLevelGlb(args);
    if (command == "engine-budget-audit") return cmdEngineBudgetAudit(args);
    if (command == "jkweb-bundle") return cmdJkWebBundle(args);
    if (command == "bake-lightmap-mat")
    {
        return runBakeLightmapMatCommand(args,
            activeCommandOptions ? activeCommandOptions->resourceReadPolicy : std::function<void(const fs::path&)>{});
    }
    if (command == "arch-bake")
    {
        return runArchBakeCommand(args,
            activeCommandOptions ? activeCommandOptions->resourceReadPolicy : std::function<void(const fs::path&)>{});
    }
    if (command == "lower-split-cogs") return cmdLowerSplitCogs(args);
    if (command == "play-from-here") return cmdPlayFromHere(args);
    if (command == "cog-trace-parse") return cmdCogTraceParse(args);
    if (command == "model-dissolve") return cmdModelDissolve(args);
    if (command == "model-transplant-hierarchy") return cmdModelTransplantHierarchy(args);
    if (command == "mat-recipe-compile") return cmdMatRecipeCompile(args);
    if (command == "mat-batch-cmp") return cmdMatBatchCmp(args);
    if (command == "mat-fullbright") return cmdMatFullbright(args);
    if (command == "terrain-3do-tiles") return cmdTerrain3doTiles(args);
    if (command == "cutscene-dialogue-script") return cmdCutsceneDialogueScript(args);
    if (command == "dxf-inspect") return cmdDxfInspect(args);
    if (command == "dxf-import") return cmdDxfImport(args);
    if (command == "cog-check") return cmdCogCheck(args);
    if (command == "cog-compile") return cmdCogCompile(args);
    if (command == "cog-run") return cmdCogRun(args);
    if (command == "assistant-check") return cmdAssistantCheck(args);
    if (command == "model-lint") return cmdModelLint(args);
    if (command == "model-hierarchy") return cmdModelHierarchy(args);
    if (command == "cog-templates") return cmdCogTemplates(args);
    if (command == "cog-template-write") return cmdCogTemplateWrite(args);
    if (command == "model-hierarchy-edit") return cmdModelHierarchyEdit(args);
    if (command == "key-from-model") return cmdKeyFromModel(args);
    if (command == "assistant-script") return cmdAssistantScript(args);
    if (command == "mat-inspect") return cmdMatInspect(args);
    if (command == "mat-export-png") return cmdMatExportPng(args);
    if (command == "mat-create") return cmdMatCreate(args);
    if (command == "fog-author") return cmdFogAuthor(args);
    if (command == "jkgm-pbr") return cmdJkgmPbr(args);
    if (command == "cmp-create") return cmdCmpCreate(args);
    if (command == "cmp-master-create") return cmdCmpMasterCreate(args);
    if (command == "archive-create") return cmdArchiveCreate(args);
    if (command == "model-import") return cmdModelImport(args);
    if (command == "jo-ja-inspect") return joJaInspect(args);
    if (command == "jo-ja-plan") return joJaPlanOrApply(args, false);
    if (command == "jo-ja-apply") return joJaPlanOrApply(args, true);
    if (command == "model-lighting-inspect") return modelLightingInspect(args);
    if (command == "model-lighting-plan") return modelLightingPlanOrApply(args, false);
    if (command == "model-lighting-apply") return modelLightingPlanOrApply(args, true);
    if (command == "key-inspect") return cmdKeyInspect(args);
    if (command == "key-plan") return keyPlanOrApply(args, false);
    if (command == "key-apply") return keyPlanOrApply(args, true);
    fail(kExitUsage, "unknown command '" + command + "'");
}

void setAgentExecutable(const fs::path& path)
{
    agentExecutable() = path;
}

void setAgentExecutable(const char* argv0)
{
    if (argv0) agentExecutable() = argv0;
}

} // namespace sed_agent
