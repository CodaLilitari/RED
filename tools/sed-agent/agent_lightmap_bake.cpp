#include "agent_lightmap_bake.hpp"

#include "agent_workspace.hpp"
#include "sed/assets/3do.hpp"
#include "sed/assets/cmp.hpp"
#include "sed/assets/gob.hpp"
#include "sed/assets/jkl.hpp"
#include "sed/assets/mat.hpp"
#include "sed/assets/mat_write.hpp"
#include "sed/assets/resource_locator.hpp"
#include "sed/assets/sed.hpp"
#include "sed/assets/sed_extensions.hpp"
#include "sed/assets/tpl.hpp"
#include "sed/level/arch_authoring.hpp"
#include "sed/level/arch_lighting.hpp"
#include "sed/level/arch_validation.hpp"
#include "sed/level/geometry.hpp"
#include "sed/level/lightmap_mat_bake.hpp"
#include "sed/level/ray_lighting.hpp"
#include "sed/level/ray_lighting_resources.hpp"
#include "sed/level/surface_texture_bake.hpp"
#include "sed/level/thing.hpp"
#include "sed/text.hpp"
#include "sed/update/updater.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <initializer_list>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace sed_agent
{
namespace
{

namespace fs = std::filesystem;

[[noreturn]] void fail(const int code, const std::string& message, const std::string& errorCode = {})
{
    throw AgentError{ code, message, errorCode };
}

std::string sha256Of(const std::string_view bytes)
{
    return sed::update::sha256Hex(bytes);
}

std::string sha256OfBytes(const std::span<const std::byte> bytes)
{
    return sed::update::sha256Hex(
        std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size()));
}

void checkVersion1(const Json& request)
{
    if ( const Json* v = request.find("schemaVersion") )
    {
        if ( v->type != Json::Type::Number || !std::isfinite(v->number) || v->number != 1.0 )
        {
            fail(kExitUsage, "unsupported schemaVersion (expected 1)");
        }
    }
}

void checkAllowedKeys(const Json& obj, const std::initializer_list<std::string_view> allowed, const char* context)
{
    for ( const auto& [key, val] : obj.object )
    {
        (void)val;
        if ( std::find(allowed.begin(), allowed.end(), key) == allowed.end() )
        {
            fail(kExitUsage, std::string(context) + " has unknown field '" + key + "'");
        }
    }
}

std::int32_t readInt32(const Json& obj, const char* key, const std::int32_t fallback, const bool required = false)
{
    const Json* v = obj.find(key);
    if ( !v )
    {
        if ( required )
        {
            fail(kExitUsage, std::string("missing required integer field '") + key + "'");
        }
        return fallback;
    }
    if ( v->type != Json::Type::Number || !std::isfinite(v->number)
        || std::floor(v->number) != v->number
        || v->number < static_cast<double>(std::numeric_limits<std::int32_t>::min())
        || v->number > static_cast<double>(std::numeric_limits<std::int32_t>::max()) )
    {
        fail(kExitUsage, std::string("field '") + key + "' must be a 32-bit integer");
    }
    return static_cast<std::int32_t>(v->number);
}

double readNumber(const Json& obj, const char* key, const double fallback)
{
    const Json* v = obj.find(key);
    if ( !v )
    {
        return fallback;
    }
    if ( v->type != Json::Type::Number || !std::isfinite(v->number) )
    {
        fail(kExitUsage, std::string("field '") + key + "' must be a finite number");
    }
    return v->number;
}

bool readBool(const Json& obj, const char* key, const bool fallback)
{
    const Json* v = obj.find(key);
    if ( !v )
    {
        return fallback;
    }
    if ( v->type != Json::Type::Bool )
    {
        fail(kExitUsage, std::string("field '") + key + "' must be a boolean");
    }
    return v->boolean;
}

std::string readString(const Json& obj, const char* key, const std::string& fallback = {})
{
    const Json* v = obj.find(key);
    if ( !v )
    {
        return fallback;
    }
    if ( v->type != Json::Type::String )
    {
        fail(kExitUsage, std::string("field '") + key + "' must be a string");
    }
    return v->str;
}

sed::ColorF readColorRgb(const Json& obj, const char* key, const sed::ColorF fallback)
{
    const Json* v = obj.find(key);
    if ( !v )
    {
        return fallback;
    }
    if ( v->type != Json::Type::Array || (v->array.size() != 3u && v->array.size() != 4u) )
    {
        fail(kExitUsage, std::string("field '") + key + "' must be [r, g, b] or [r, g, b, a]");
    }
    for ( const Json& c : v->array )
    {
        if ( c.type != Json::Type::Number || !std::isfinite(c.number) || c.number < 0.0 || c.number > 1.0 )
        {
            fail(kExitUsage, std::string("field '") + key + "' components must be numbers in [0, 1]");
        }
    }
    return sed::ColorF{
        static_cast<float>(v->array[0].number),
        static_cast<float>(v->array[1].number),
        static_cast<float>(v->array[2].number),
        v->array.size() == 4u ? static_cast<float>(v->array[3].number) : 1.0f };
}

struct LoadedLevelDoc
{
    sed::Level level{};
    bool isSed{ false };
    std::string inputSha256{};
    std::vector<sed::assets::SedOptionalSection> nativeSections{};
};

LoadedLevelDoc loadLevelDocument(const fs::path& path)
{
    LoadedLevelDoc doc{};
    const std::string bytes = readFileBytes(path);
    doc.inputSha256 = sha256Of(bytes);
    const std::string ext = sed::text::lowerAscii(path.extension().string());
    try
    {
        if ( ext == ".sed" )
        {
            doc.isSed = true;
            const auto span = std::as_bytes(std::span<const char>(bytes.data(), bytes.size()));
            sed::assets::SedFile file = sed::assets::loadSedFileBytes(span);
            doc.level = std::move(file.level);
            (void)sed::assets::applySedLightRgbSection(doc.level, file.optionalSections);
            (void)sed::assets::applySedArchAuthoringSection(doc.level, file.optionalSections);
            sed::assets::applySedExtendedSections(doc.level, file.optionalSections);
            doc.nativeSections = std::move(file.optionalSections);
        }
        else
        {
            std::istringstream in(bytes);
            sed::assets::JklLoadOptions opts{};
            opts.requireSectionHeader = true;
            doc.level = sed::assets::loadFromJKL(in, opts);
            doc.isSed = false;
        }
    }
    catch ( const std::exception& ex )
    {
        fail(kExitInput, std::string("cannot open document: ") + ex.what());
    }
    return doc;
}

std::string serializeLevelBytes(
    const LoadedLevelDoc& originalDoc,
    const sed::Level& edited,
    const fs::path& outputPath,
    const std::optional<sed::assets::SedOptionalSection>& updatedSbakSection)
{
    const std::string outExt = sed::text::lowerAscii(outputPath.extension().string());
    const bool writeSed = outExt == ".sed" || (outExt.empty() && originalDoc.isSed);
    try
    {
        if ( writeSed )
        {
            std::vector<sed::assets::SedOptionalSection> sections{};
            for ( const sed::assets::SedOptionalSection& sec : originalDoc.nativeSections )
            {
                if ( sec.type == sed::assets::SedLightRgbSectionType
                    || sec.type == sed::assets::SedArchAuthoringSectionType
                    || sec.type == sed::assets::SedLogicalCogSectionType
                    || sec.type == sed::assets::SedLightingMetaSectionType
                    || sec.type == sed::assets::SedWorkspaceMetaSectionType
                    || sec.type == sed::assets::SedDroidWorksImportSectionType
                    || sec.type == sed::assets::SedIjimImportSectionType
                    || sec.type == sed::level::SedSurfaceBakeSectionType )
                {
                    continue;
                }
                sections.push_back(sec);
            }
            if ( auto lrgb = sed::assets::makeSedLightRgbSection(edited) )
            {
                sections.push_back(std::move(*lrgb));
            }
            if ( auto arca = sed::assets::makeSedArchAuthoringSection(edited) )
            {
                sections.push_back(std::move(*arca));
            }
            sed::assets::appendSedExtendedSections(edited, sections);
            if ( updatedSbakSection.has_value() )
            {
                sections.push_back(*updatedSbakSection);
            }
            else
            {
                for ( const sed::assets::SedOptionalSection& sec : originalDoc.nativeSections )
                {
                    if ( sec.type == sed::level::SedSurfaceBakeSectionType )
                    {
                        sections.push_back(sec);
                    }
                }
            }
            const std::vector<std::byte> raw = sed::assets::saveToSedBytes(edited, sections);
            return std::string(reinterpret_cast<const char*>(raw.data()), raw.size());
        }

        sed::assets::JklSaveOptions saveOpts{};
        saveOpts.preserveDocumentTemplates = true;
        const sed::assets::JklBuiltExport built = sed::assets::buildJklExport(edited, saveOpts);
        std::istringstream verifyIn(built.text);
        sed::assets::JklLoadOptions verifyOpts{};
        verifyOpts.projectType = edited.kind;
        verifyOpts.preserveJkExtendedRgb = edited.kind == sed::ProjectType::JKDF2 && edited.extendedRgbLightingForJk;
        (void)sed::assets::loadFromJKL(verifyIn, verifyOpts);
        return built.text;
    }
    catch ( const std::exception& ex )
    {
        fail(kExitRefusal, std::string("failed to serialize level output: ") + ex.what(), "levelSerializeFailed");
    }
}

void ensureFreshOutputFile(const fs::path& inputPath, const fs::path& outputPath)
{
    std::error_code ec;
    if ( fs::exists(outputPath, ec) )
    {
        fail(kExitConflict, "output path already exists: " + outputPath.string(), "outputExists");
    }
    if ( !inputPath.empty() && fs::weakly_canonical(inputPath, ec) == fs::weakly_canonical(outputPath, ec) )
    {
        fail(kExitConflict, "output path must differ from input path", "outputEqualsInput");
    }
}

sed::assets::ResourceLocator buildResourceLocator(const Json& request, bool& hasAny)
{
    sed::assets::ResourceLocator locator{};
    hasAny = false;
    if ( const Json* pd = request.find("projectDir") )
    {
        if ( pd->type != Json::Type::String || pd->str.empty() )
        {
            fail(kExitUsage, "'projectDir' must be a non-empty path string");
        }
        locator.addRoot(fs::path(pd->str));
        hasAny = true;
    }
    if ( const Json* roots = request.find("resourceRoots") )
    {
        if ( roots->type != Json::Type::Array )
        {
            fail(kExitUsage, "'resourceRoots' must be an array of directory paths");
        }
        for ( const Json& entry : roots->array )
        {
            if ( entry.type != Json::Type::String || entry.str.empty() )
            {
                fail(kExitUsage, "'resourceRoots' entries must be non-empty strings");
            }
            locator.addRoot(fs::path(entry.str));
            hasAny = true;
        }
    }
    if ( const Json* gobs = request.find("gobs") )
    {
        if ( gobs->type != Json::Type::Array )
        {
            fail(kExitUsage, "'gobs' must be an array of GOB/GOO archive paths");
        }
        for ( const Json& entry : gobs->array )
        {
            if ( entry.type != Json::Type::String || entry.str.empty() )
            {
                fail(kExitUsage, "'gobs' entries must be non-empty strings");
            }
            try
            {
                const fs::path archivePath(entry.str);
                const std::string raw = readFileBytes(archivePath, 256u << 20);
                std::vector<std::byte> bytes(raw.size());
                if ( !raw.empty() )
                {
                    std::memcpy(bytes.data(), raw.data(), raw.size());
                }
                locator.mountGob(sed::assets::GobArchive::fromBytes(std::move(bytes), archivePath));
                hasAny = true;
            }
            catch ( const std::exception& ex )
            {
                fail(kExitInput, std::string("failed to mount archive '") + entry.str + "': " + ex.what());
            }
        }
    }
    return locator;
}

sed::assets::Templates buildCombinedTemplates(const sed::Level& level, const Json& request)
{
    sed::assets::Templates combined{};
    if ( const Json* ts = request.find("templateSource") )
    {
        if ( ts->type != Json::Type::String || ts->str.empty() )
        {
            fail(kExitUsage, "'templateSource' must be a non-empty path string");
        }
        const std::string bytes = readFileBytes(fs::path(ts->str));
        try
        {
            std::istringstream in(bytes);
            if ( sed::text::iendsWithAscii(ts->str, ".jkl") )
            {
                const sed::Level src = sed::assets::loadFromJKL(in);
                for ( const sed::ThingTemplate& t : src.templates )
                {
                    combined.addOrUpdate(t);
                }
            }
            else
            {
                combined = sed::assets::loadTemplates(in);
            }
        }
        catch ( const std::exception& ex )
        {
            fail(kExitInput, std::string("failed to load templateSource: ") + ex.what());
        }
    }
    for ( const sed::ThingTemplate& t : level.templates )
    {
        combined.addOrUpdate(t);
    }
    return combined;
}

sed::assets::RgbaImage makeNeutralImage(const int w, const int h, const std::uint8_t value = 128u)
{
    sed::assets::RgbaImage img{};
    img.width = w;
    img.height = h;
    img.rgba.assign(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4u, 255u);
    for ( std::size_t i = 0; i < static_cast<std::size_t>(w) * static_cast<std::size_t>(h); ++i )
    {
        img.rgba[i * 4u]      = value;
        img.rgba[i * 4u + 1u] = value;
        img.rgba[i * 4u + 2u] = value;
    }
    return img;
}

std::string resolveThingModelName(
    const sed::Level& level,
    const sed::assets::Templates& templates,
    const sed::Thing& thing)
{
    const sed::TplValue* val = sed::level::thingFindValue(level, &templates, thing, "model3d");
    if ( !val )
    {
        val = sed::level::thingFindValue(level, &templates, thing, "model3do");
    }
    if ( !val )
    {
        return {};
    }
    std::string name = sed::text::trim(val->asString());
    if ( name.empty() || sed::text::iequalsAscii(name, "none") )
    {
        return {};
    }
    if ( !sed::text::iendsWithAscii(name, ".3do") )
    {
        name += ".3do";
    }
    return name;
}

std::optional<std::vector<std::byte>> readResourceWithExt(
    const sed::assets::ResourceLocator& locator,
    const std::string& name,
    const std::string_view ext,
    const std::function<void(const fs::path&)>& resourceReadPolicy)
{
    auto tryRead = [&](const std::string_view candidate) -> std::optional<std::vector<std::byte>>
    {
        if ( resourceReadPolicy )
        {
            if ( const auto disk = locator.findSelectedOnDisk(candidate) )
            {
                resourceReadPolicy(*disk);
            }
        }
        return locator.tryReadBinary(candidate, 16u << 20);
    };
    auto bytes = tryRead(name);
    if ( !bytes && !sed::text::iendsWithAscii(name, ext) )
    {
        bytes = tryRead(name + std::string(ext));
    }
    return bytes;
}

sed::level::EmissiveResourceReader makePolicyCheckedReader(
    const sed::assets::ResourceLocator& locator,
    const std::function<void(const fs::path&)>& resourceReadPolicy)
{
    return [locator, resourceReadPolicy](const std::string_view resource, const std::string_view extension)
        -> std::optional<std::vector<std::byte>>
    {
        return readResourceWithExt(locator, std::string(resource), extension, resourceReadPolicy);
    };
}

// Extracts world-space triangles from placed static 0x8 / 0x04000000 3DO Things for blocker raycasts
// even when non-target placeholder world MATs are not present in loose resource roots.
std::vector<sed::level::RayLightingBlocker> extractStatic3doBlockersFallback(
    const sed::Level& level,
    const sed::assets::ResourceLocator& locator,
    const sed::assets::Templates& templates,
    const std::function<void(const fs::path&)>& resourceReadPolicy)
{
    std::vector<sed::level::RayLightingBlocker> blockers{};
    constexpr std::int32_t kLevelGeo = 0x8;
    constexpr std::int32_t kIgnoreGouraudDist = 0x04000000;

    std::unordered_map<std::string, std::optional<sed::assets::Model3do>> cache{};
    for ( const sed::Thing& thing : level.things )
    {
        if ( thing.sector < 0 || static_cast<std::size_t>(thing.sector) >= level.sectors.size() )
        {
            continue;
        }
        const std::int32_t flags = sed::level::thingFlags(level, &templates, thing);
        const bool isStaticArch = ((flags & kLevelGeo) != 0 || (flags & kIgnoreGouraudDist) != 0)
            && (flags & (sed::TF_INVISIBLE | sed::TF_DISABLED)) == 0;
        if ( !isStaticArch )
        {
            continue;
        }
        const std::string modelName = resolveThingModelName(level, templates, thing);
        if ( modelName.empty() )
        {
            continue;
        }
        const std::string key = sed::text::lowerAscii(modelName);
        if ( !cache.contains(key) )
        {
            std::optional<sed::assets::Model3do> parsed{};
            if ( const auto bytes = readResourceWithExt(locator, modelName, ".3do", resourceReadPolicy) )
            {
                try
                {
                    parsed = sed::assets::loadFrom3DO(*bytes);
                }
                catch ( ... )
                {
                }
            }
            cache.emplace(key, std::move(parsed));
        }
        const auto& modelOpt = cache.at(key);
        if ( !modelOpt.has_value() )
        {
            continue;
        }
        const auto xf = sed::TMatrix43::Create({ thing.x, thing.y, thing.z }, { thing.pch, thing.yaw, thing.rol });
        for ( const auto& mesh : modelOpt->meshes )
        {
            for ( const auto& face : mesh.faces )
            {
                if ( std::min(mesh.geo, face.geo) < 3 || (face.faceFlags & sed::FF_Transluent) != 0
                    || face.vertices.size() < 3u )
                {
                    continue;
                }
                const auto worldVert = [&](const std::int32_t idx) -> std::optional<sed::level::RayLightVec>
                {
                    if ( idx < 0 || static_cast<std::size_t>(idx) >= mesh.vertices.size() )
                    {
                        return std::nullopt;
                    }
                    const auto& v = mesh.vertices[static_cast<std::size_t>(idx)];
                    const sed::TVector p = xf.TransformPoint({ v.x, v.y, v.z });
                    if ( !std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z) )
                    {
                        return std::nullopt;
                    }
                    return sed::level::RayLightVec{
                        static_cast<float>(p.x), static_cast<float>(p.y), static_cast<float>(p.z) };
                };
                const auto a = worldVert(face.vertices[0]);
                auto b = worldVert(face.vertices[1]);
                if ( !a || !b )
                {
                    continue;
                }
                for ( std::size_t i = 2; i < face.vertices.size(); ++i )
                {
                    const auto c = worldVert(face.vertices[i]);
                    if ( !c )
                    {
                        continue;
                    }
                    blockers.push_back(sed::level::RayLightingBlocker{
                        thing.sector, sed::level::RayLightTriangle{ *a, *b, *c } });
                    b = c;
                }
            }
        }
    }
    return blockers;
}

sed::level::RayArchLightingTarget buildRayArchTargetFrom3do(
    const sed::Level& level,
    const std::int32_t thingIndex,
    const sed::assets::ResourceLocator& locator,
    const sed::assets::Templates& templates,
    const std::function<void(const fs::path&)>& resourceReadPolicy,
    std::vector<std::vector<sed::TVector>>& worldVertsOut)
{
    const sed::Thing& thing = level.things[static_cast<std::size_t>(thingIndex)];
    const std::string modelName = resolveThingModelName(level, templates, thing);
    if ( modelName.empty() )
    {
        fail(kExitRefusal, "ARCH Thing " + std::to_string(thingIndex) + " has no resolved 3DO model.", "archModelMissing");
    }
    const auto bytesOpt = readResourceWithExt(locator, modelName, ".3do", resourceReadPolicy);
    if ( !bytesOpt.has_value() )
    {
        fail(kExitRefusal, "Cannot find 3DO resource '" + modelName + "' for ARCH Thing " + std::to_string(thingIndex) + ".", "archModelMissing");
    }

    const std::string modelText(reinterpret_cast<const char*>(bytesOpt->data()), bytesOpt->size());
    std::string topoError{};
    const auto topologyOpt = sed::level::readArchModelTopology(modelText, &topoError);
    if ( !topologyOpt.has_value() )
    {
        fail(kExitRefusal, "Invalid 3DO topology for '" + modelName + "': " + topoError, "archTopologyInvalid");
    }

    sed::assets::Model3do expandedModel{};
    try
    {
        expandedModel = sed::assets::loadFrom3DO(*bytesOpt, sed::assets::Model3doLoadOptions{ 0, true });
    }
    catch ( const std::exception& ex )
    {
        fail(kExitRefusal, "Failed to parse 3DO '" + modelName + "': " + ex.what(), "archModelInvalid");
    }

    const auto xf = sed::TMatrix43::Create({ thing.x, thing.y, thing.z }, { thing.pch, thing.yaw, thing.rol });
    const auto& g0 = topologyOpt->geosets.front();

    sed::level::RayArchLightingTarget target{};
    target.thingIndex = thingIndex;
    target.topology = *topologyOpt;
    target.modelName = modelName;
    target.modelEntrySha256Hex = sha256OfBytes(*bytesOpt);
    target.meshes.resize(g0.size());
    worldVertsOut.assign(g0.size(), {});
    std::vector<bool> populated(g0.size(), false);

    for ( std::size_t renderMeshIdx = 0; renderMeshIdx < expandedModel.meshes.size(); ++renderMeshIdx )
    {
        const auto srcIdxOpt = sed::level::motsArchLightingSourceMeshIndex(expandedModel, renderMeshIdx);
        const std::size_t srcIdx = srcIdxOpt.value_or(renderMeshIdx);
        if ( srcIdx >= g0.size() )
        {
            continue;
        }
        const auto& mesh = expandedModel.meshes[renderMeshIdx];
        if ( mesh.vertices.size() != g0[srcIdx] || populated[srcIdx] )
        {
            continue;
        }
        std::vector<sed::TVector> worldVerts(mesh.vertices.size());
        for ( std::size_t v = 0; v < mesh.vertices.size(); ++v )
        {
            worldVerts[v] = xf.TransformPoint({ mesh.vertices[v].x, mesh.vertices[v].y, mesh.vertices[v].z });
        }
        // Compute area-weighted smooth world-space vertex normals from mesh faces.
        std::vector<sed::TVector> worldNormals(mesh.vertices.size(), sed::TVector{ 0.0, 0.0, 0.0 });
        for ( const auto& face : mesh.faces )
        {
            if ( face.vertices.size() < 3u )
            {
                continue;
            }
            const std::int32_t i0 = face.vertices[0];
            if ( i0 < 0 || static_cast<std::size_t>(i0) >= worldVerts.size() )
            {
                continue;
            }
            sed::TVector faceNormal{ 0.0, 0.0, 0.0 };
            for ( std::size_t k = 1; k + 1 < face.vertices.size(); ++k )
            {
                const std::int32_t ia = face.vertices[k];
                const std::int32_t ib = face.vertices[k + 1u];
                if ( ia < 0 || ib < 0
                    || static_cast<std::size_t>(ia) >= worldVerts.size()
                    || static_cast<std::size_t>(ib) >= worldVerts.size() )
                {
                    continue;
                }
                const sed::TVector e1 = worldVerts[static_cast<std::size_t>(ia)] - worldVerts[static_cast<std::size_t>(i0)];
                const sed::TVector e2 = worldVerts[static_cast<std::size_t>(ib)] - worldVerts[static_cast<std::size_t>(i0)];
                faceNormal = faceNormal + e1.Cross(e2);
            }
            for ( const std::int32_t vi : face.vertices )
            {
                if ( vi >= 0 && static_cast<std::size_t>(vi) < worldNormals.size() )
                {
                    worldNormals[static_cast<std::size_t>(vi)] = worldNormals[static_cast<std::size_t>(vi)] + faceNormal;
                }
            }
        }
        for ( sed::TVector& n : worldNormals )
        {
            if ( n.Length() > 1e-9 )
            {
                (void)n.Normalize();
            }
            else
            {
                n = sed::TVector{ 0.0, 0.0, 0.0 };
            }
        }
        target.meshes[srcIdx].worldVertices = worldVerts;
        target.meshes[srcIdx].worldNormals = std::move(worldNormals);
        worldVertsOut[srcIdx] = std::move(worldVerts);
        populated[srcIdx] = true;
    }

    // Fallback for any unpopulated source mesh using raw unexpanded geoset 0.
    if ( std::any_of(populated.begin(), populated.end(), [](const bool p) { return !p; }) )
    {
        const sed::assets::Model3do rawModel = sed::assets::loadFrom3DO(*bytesOpt, sed::assets::Model3doLoadOptions{ 0, false });
        for ( std::size_t m = 0; m < g0.size() && m < rawModel.meshes.size(); ++m )
        {
            if ( populated[m] || rawModel.meshes[m].vertices.size() != g0[m] )
            {
                continue;
            }
            std::vector<sed::TVector> worldVerts(g0[m]);
            for ( std::size_t v = 0; v < g0[m]; ++v )
            {
                worldVerts[v] = xf.TransformPoint({
                    rawModel.meshes[m].vertices[v].x,
                    rawModel.meshes[m].vertices[v].y,
                    rawModel.meshes[m].vertices[v].z });
            }
            target.meshes[m].worldVertices = worldVerts;
            target.meshes[m].worldNormals.assign(g0[m], sed::TVector{ 0.0, 0.0, 0.0 });
            worldVertsOut[m] = std::move(worldVerts);
            populated[m] = true;
        }
    }

    return target;
}

std::vector<sed::level::ArchOccluderTriangle> buildWorldOccluderTriangles(const sed::Level& level)
{
    std::vector<sed::level::ArchOccluderTriangle> out{};
    for ( const sed::Sector& sector : level.sectors )
    {
        for ( const sed::Surface& surf : sector.surfaces )
        {
            if ( surf.adjoin.has_value() && (surf.adjoinFlags & sed::SAF_BlockLight) == 0 )
            {
                continue;
            }
            if ( surf.vertices.size() < 3u )
            {
                continue;
            }
            const auto pt = [&](const std::int32_t idx) -> std::optional<sed::TVector>
            {
                if ( idx < 0 || static_cast<std::size_t>(idx) >= sector.vertices.size() )
                {
                    return std::nullopt;
                }
                const auto& v = sector.vertices[static_cast<std::size_t>(idx)];
                return sed::TVector{ v.x, v.y, v.z };
            };
            const auto a = pt(surf.vertices[0]);
            auto b = pt(surf.vertices[1]);
            if ( !a || !b )
            {
                continue;
            }
            for ( std::size_t i = 2; i < surf.vertices.size(); ++i )
            {
                const auto c = pt(surf.vertices[i]);
                if ( !c )
                {
                    continue;
                }
                out.push_back(sed::level::ArchOccluderTriangle{ *a, *b, *c });
                b = c;
            }
        }
    }
    return out;
}

std::int32_t estimateExistingTextureSlots(
    const sed::Level& level,
    const sed::assets::ResourceLocator& locator,
    const bool hasLocator,
    const std::function<void(const fs::path&)>& resourceReadPolicy)
{
    std::set<std::string> uniqueMats{};
    for ( const sed::Sector& sector : level.sectors )
    {
        for ( const sed::Surface& surf : sector.surfaces )
        {
            if ( !surf.material.empty() && surf.material != "-" )
            {
                uniqueMats.insert(sed::text::lowerAscii(surf.material));
            }
        }
    }
    std::int32_t total = 0;
    for ( const std::string& matName : uniqueMats )
    {
        std::int32_t slots = 4; // conservative default when MAT bytes are unavailable
        if ( hasLocator )
        {
            if ( const auto bytes = readResourceWithExt(locator, matName, ".mat", resourceReadPolicy) )
            {
                try
                {
                    const auto parsed = sed::assets::MatFile::parse(*bytes);
                    std::int32_t matSlots = 0;
                    for ( std::int32_t c = 0; c < parsed.celCount(); ++c )
                    {
                        matSlots += std::min<std::int32_t>(
                            static_cast<std::int32_t>(parsed.cel(c).mipmaps.size()),
                            sed::assets::kRetailMatMipLevels);
                    }
                    slots = std::max(1, matSlots);
                }
                catch ( ... )
                {
                }
            }
        }
        total += slots;
    }
    return total;
}

std::vector<sed::level::SurfaceTiledUvBackup> loadPriorBackups(
    const LoadedLevelDoc& doc,
    const Json& request,
    const bool isRestore)
{
    std::vector<sed::level::SurfaceTiledUvBackup> backups = sed::level::readSedSurfaceBakeBackups(doc.nativeSections);
    // In apply/plan mode, only read explicit read-only `priorBackupPath` (never `backupPath`,
    // which is a create-only output path). In restore mode, read `priorBackupPath` or `backupPath`.
    const Json* readBp = request.find("priorBackupPath");
    const char* readKey = "priorBackupPath";
    if ( !readBp && isRestore )
    {
        readBp = request.find("backupPath");
        readKey = "backupPath";
    }
    if ( readBp )
    {
        if ( readBp->type != Json::Type::String || readBp->str.empty() )
        {
            fail(kExitUsage, std::string("'") + readKey + "' must be a non-empty path string");
        }
        const fs::path bpPath(readBp->str);
        std::error_code ec;
        if ( !fs::exists(bpPath, ec) )
        {
            fail(kExitInput, std::string("'") + readKey + "' does not exist: " + bpPath.string());
        }
        const std::string bytes = readFileBytes(bpPath, 16u << 20);
        sed::assets::SedOptionalSection sec{};
        sec.type = sed::level::SedSurfaceBakeSectionType;
        const auto span = std::as_bytes(std::span<const char>(bytes.data(), bytes.size()));
        sec.payload.assign(span.begin(), span.end());
        const std::array<sed::assets::SedOptionalSection, 1> arr{ sec };
        auto fromFile = sed::level::readSedSurfaceBakeBackups(arr);
        if ( fromFile.empty() )
        {
            fail(kExitRefusal, std::string("'") + readKey + "' does not contain valid sbak backup records: "
                + bpPath.string(), "lightmapBackupInvalid");
        }
        backups = std::move(fromFile);
    }
    return backups;
}

} // namespace

Json runBakeLightmapMatCommand(
    const std::vector<std::string>& args,
    const std::function<void(const fs::path&)>& resourceReadPolicy)
{
    bool cliRestoreFlag = false;
    std::vector<std::string> positional{};
    for ( const std::string& arg : args )
    {
        if ( arg == "--restore" )
        {
            cliRestoreFlag = true;
        }
        else
        {
            positional.push_back(arg);
        }
    }
    if ( positional.size() < 2u || positional.size() > 3u )
    {
        fail(kExitUsage, "bake-lightmap-mat requires <level> <request.json|-> [new-output] [--restore]");
    }
    const fs::path inputPath(positional[0]);
    const Json request = readRequest(positional[1]);
    if ( !request.isObject() )
    {
        fail(kExitUsage, "bake-lightmap-mat request must be a JSON object");
    }
    checkVersion1(request);
    checkAllowedKeys(request,
        { "schemaVersion", "mode", "targets", "sectors", "maxResolution", "overrideWidth", "overrideHeight",
          "texelsPerJku", "mipmaps", "supersample", "edgeDilationPixels", "raySamples", "rayBounces",
          "rayReflectivity", "skyIntensity", "skyColor", "angleShading", "waterAbsorption",
          "cast3doDirectShadows", "exposure", "ambientFloor", "toneMap", "setFullyLit", "emitPngSidecar",
          "neutralGreys", "outputMaterialPrefix", "existingTextureSlotCount", "restoredLightMode",
          "resourceRoots", "gobs", "cmpPath", "templateSource", "projectDir", "matOutputDir",
          "pngOutputDir", "backupPath", "priorBackupPath" },
        "bake-lightmap-mat request");

    const bool hasOutput = positional.size() == 3u;
    const fs::path outputPath = hasOutput ? fs::path(positional[2]) : fs::path{};

    const bool explicitMode = request.find("mode") != nullptr;
    std::string mode = sed::text::lowerAscii(readString(request, "mode", hasOutput ? "apply" : "plan"));
    if ( cliRestoreFlag )
    {
        if ( explicitMode && mode != "restore" )
        {
            fail(kExitUsage, "bake-lightmap-mat '--restore' conflicts with request mode '" + mode + "'");
        }
        mode = "restore";
    }
    if ( mode != "plan" && mode != "apply" && mode != "restore" )
    {
        fail(kExitUsage, "bake-lightmap-mat 'mode' must be 'plan', 'apply', or 'restore'");
    }
    if ( mode == "plan" && hasOutput )
    {
        fail(kExitUsage, "bake-lightmap-mat mode 'plan' does not accept an output path");
    }
    if ( mode == "apply" && !hasOutput )
    {
        fail(kExitUsage, "bake-lightmap-mat mode 'apply' requires a fresh <new-output> path");
    }

    const LoadedLevelDoc doc = loadLevelDocument(inputPath);
    sed::Level edited = doc.level;

    std::vector<sed::SurfaceRef> explicitTargets{};
    if ( const Json* tArr = request.find("targets") )
    {
        if ( tArr->type != Json::Type::Array )
        {
            fail(kExitUsage, "'targets' must be an array of {sector, surface}");
        }
        for ( const Json& item : tArr->array )
        {
            if ( !item.isObject() )
            {
                fail(kExitUsage, "'targets' entries must be objects");
            }
            explicitTargets.push_back(sed::SurfaceRef{
                readInt32(item, "sector", -1, true),
                readInt32(item, "surface", -1, true) });
        }
    }
    else if ( const Json* sArr = request.find("sectors") )
    {
        if ( sArr->type != Json::Type::Array )
        {
            fail(kExitUsage, "'sectors' must be an array of sector indices");
        }
        for ( const Json& item : sArr->array )
        {
            if ( item.type != Json::Type::Number || !std::isfinite(item.number) || std::floor(item.number) != item.number )
            {
                fail(kExitUsage, "'sectors' entries must be integers");
            }
            const std::int32_t secIdx = static_cast<std::int32_t>(item.number);
            if ( secIdx < 0 || static_cast<std::size_t>(secIdx) >= edited.sectors.size() )
            {
                fail(kExitRefusal, "sector index out of range: " + std::to_string(secIdx), "sectorOutOfRange");
            }
            const sed::Sector& sec = edited.sectors[static_cast<std::size_t>(secIdx)];
            for ( std::size_t f = 0; f < sec.surfaces.size(); ++f )
            {
                const sed::Surface& surf = sec.surfaces[f];
                if ( !surf.adjoin.has_value()
                    && (surf.surfaceFlags & (sed::SF_SkyHorizon | sed::SF_SkyCeiling)) == 0 )
                {
                    explicitTargets.push_back(sed::SurfaceRef{ secIdx, static_cast<std::int32_t>(f) });
                }
            }
        }
    }

    // --- RESTORE MODE ---
    if ( mode == "restore" )
    {
        const auto backups = loadPriorBackups(doc, request, true);
        const std::int32_t restoredLightMode = readInt32(request, "restoredLightMode", 3);
        const auto restored = sed::level::restoreLightmapBakedSurfaces(
            edited, backups, explicitTargets, restoredLightMode);
        if ( !restored.ok )
        {
            fail(kExitRefusal, restored.error.empty() ? "lightmap restore refused" : restored.error, "lightmapRestoreFailed");
        }

        // Remove restored surfaces from remaining sbak backups.
        std::vector<sed::level::SurfaceTiledUvBackup> remainingBackups{};
        for ( const auto& b : backups )
        {
            const bool wasRestored = std::find(
                restored.restoredSurfaces.begin(), restored.restoredSurfaces.end(), b.target)
                != restored.restoredSurfaces.end();
            if ( !wasRestored )
            {
                remainingBackups.push_back(b);
            }
        }
        const auto remainingSection = sed::level::makeSedSurfaceBakeSection(remainingBackups);

        Json out = Json::makeObject();
        out.set("ok", Json::makeBool(true));
        out.set("command", Json::makeString("bake-lightmap-mat"));
        out.set("mode", Json::makeString("restore"));
        out.set("inputSha256", Json::makeString(doc.inputSha256));
        Json restoredArr = Json::makeArray();
        for ( const sed::SurfaceRef& ref : restored.restoredSurfaces )
        {
            Json item = Json::makeObject();
            item.set("sector", Json::makeNumber(ref.sector));
            item.set("surface", Json::makeNumber(ref.surface));
            restoredArr.array.push_back(std::move(item));
        }
        out.set("restoredSurfaces", std::move(restoredArr));
        out.set("restoredCount", Json::makeNumber(static_cast<double>(restored.restoredSurfaces.size())));
        out.set("skippedCount", Json::makeNumber(static_cast<double>(restored.skippedSurfaces.size())));

        if ( hasOutput )
        {
            ensureFreshOutputFile(inputPath, outputPath);
            const std::string outBytes = serializeLevelBytes(doc, edited, outputPath, remainingSection);
            writeNewFileAtomic(outputPath, outBytes);
            out.set("output", Json::makeString(outputPath.string()));
            out.set("outputSha256", Json::makeString(sha256Of(outBytes)));
        }
        return out;
    }

    // --- PLAN / APPLY MODE ---
    sed::level::LightmapMatBakeOptions opts{};
    opts.targets = std::move(explicitTargets);
    opts.maxResolution = readInt32(request, "maxResolution", opts.maxResolution);
    opts.overrideWidth = readInt32(request, "overrideWidth", opts.overrideWidth);
    opts.overrideHeight = readInt32(request, "overrideHeight", opts.overrideHeight);
    opts.texelsPerJku = readNumber(request, "texelsPerJku", opts.texelsPerJku);
    opts.mipmaps = readInt32(request, "mipmaps", opts.mipmaps);
    opts.supersample = readInt32(request, "supersample", opts.supersample);
    opts.edgeDilationPixels = readInt32(request, "edgeDilationPixels", opts.edgeDilationPixels);
    opts.rayOptions.samples = static_cast<std::uint32_t>(std::max(0, readInt32(request, "raySamples", static_cast<std::int32_t>(opts.rayOptions.samples))));
    opts.rayOptions.bounces = static_cast<std::uint32_t>(std::max(0, readInt32(request, "rayBounces", static_cast<std::int32_t>(opts.rayOptions.bounces))));
    opts.rayOptions.reflectivity = readNumber(request, "rayReflectivity", opts.rayOptions.reflectivity);
    opts.rayOptions.skyIntensity = readNumber(request, "skyIntensity", opts.rayOptions.skyIntensity);
    opts.rayOptions.skyColor = readColorRgb(request, "skyColor", opts.rayOptions.skyColor);
    opts.rayOptions.direct.angleShading = readBool(request, "angleShading", opts.rayOptions.direct.angleShading);
    opts.rayOptions.direct.waterAbsorption = readBool(request, "waterAbsorption", opts.rayOptions.direct.waterAbsorption);
    opts.rayOptions.cast3doDirectShadows = readBool(request, "cast3doDirectShadows", opts.rayOptions.cast3doDirectShadows);
    opts.exposure = readNumber(request, "exposure", opts.exposure);
    opts.ambientFloor = readNumber(request, "ambientFloor", opts.ambientFloor);
    opts.setFullyLit = readBool(request, "setFullyLit", opts.setFullyLit);
    opts.emitPngSidecar = readBool(request, "emitPngSidecar", opts.emitPngSidecar);
    opts.neutralGreys = readBool(request, "neutralGreys", opts.neutralGreys);
    opts.outputMaterialPrefix = readString(request, "outputMaterialPrefix", opts.outputMaterialPrefix);
    opts.planOnly = (mode == "plan") || !hasOutput;

    const std::string toneMapStr = sed::text::lowerAscii(readString(request, "toneMap", "clamp"));
    if ( toneMapStr == "clamp" )
    {
        opts.toneMap = sed::level::LightmapToneMap::Clamp;
    }
    else if ( toneMapStr == "reinhard" )
    {
        opts.toneMap = sed::level::LightmapToneMap::Reinhard;
    }
    else
    {
        fail(kExitUsage, "'toneMap' must be 'clamp' or 'reinhard'");
    }

    bool hasLocator = false;
    sed::assets::ResourceLocator locator = buildResourceLocator(request, hasLocator);
    const sed::assets::Templates combinedTemplates = buildCombinedTemplates(edited, request);

    std::optional<sed::assets::CmpPalette> palette{};
    if ( const Json* cp = request.find("cmpPath") )
    {
        if ( cp->type != Json::Type::String || cp->str.empty() )
        {
            fail(kExitUsage, "'cmpPath' must be a non-empty path string");
        }
        const std::string cbytes = readFileBytes(fs::path(cp->str), 1u << 20);
        palette = sed::assets::parseCmpPalette(std::as_bytes(std::span<const char>(cbytes.data(), cbytes.size())));
    }
    else if ( hasLocator )
    {
        const std::string masterCmp = edited.getMasterCMP();
        if ( !masterCmp.empty() && masterCmp != "-" )
        {
            if ( const auto cmpBytes = readResourceWithExt(locator, masterCmp, ".cmp", resourceReadPolicy) )
            {
                palette = sed::assets::parseCmpPalette(*cmpBytes);
            }
        }
    }

    if ( request.find("existingTextureSlotCount") )
    {
        opts.existingTextureSlotCount = readInt32(request, "existingTextureSlotCount", 0);
    }
    else
    {
        opts.existingTextureSlotCount = estimateExistingTextureSlots(edited, locator, hasLocator, resourceReadPolicy);
    }
    opts.priorBackups = loadPriorBackups(doc, request, false);

    // Pre-validate fresh output targets before running any expensive raytrace or writing files.
    const std::string backupPathStr = readString(request, "backupPath");
    if ( !opts.planOnly )
    {
        ensureFreshOutputFile(inputPath, outputPath);
        if ( !backupPathStr.empty() )
        {
            const fs::path backupDst(backupPathStr);
            ensureFreshOutputFile(inputPath, backupDst);
            std::error_code eqEc;
            const fs::path normOut = fs::absolute(outputPath, eqEc).lexically_normal();
            const fs::path normBak = fs::absolute(backupDst, eqEc).lexically_normal();
            if ( !eqEc && normOut == normBak )
            {
                fail(kExitConflict, "'backupPath' must not match the output level path", "outputExists");
            }
        }
    }

    // Resolve ray-lighting materials and static 3DO blockers.
    std::vector<sed::level::RayLightingMaterial> rayMaterials{};
    std::vector<sed::level::RayLightingBlocker> rayBlockers{};
    if ( hasLocator )
    {
        try
        {
            const auto reader = makePolicyCheckedReader(locator, resourceReadPolicy);
            const auto resolved = sed::level::resolveRayLightingResources(edited, reader, {}, &combinedTemplates);
            rayMaterials = resolved.materials;
            rayBlockers = resolved.blockers;
        }
        catch ( const AgentError& )
        {
            throw;
        }
        catch ( ... )
        {
            // Synthetic or partial-asset levels may lack placeholder world MATs; still extract
            // real static 0x8 3DO blockers so columns/arches cast crisp direct shadows.
            rayBlockers = extractStatic3doBlockersFallback(edited, locator, combinedTemplates, resourceReadPolicy);
        }
    }

    std::set<std::string> missingAlbedoMats{};
    std::set<std::string> grayscaleCmpFallbackMats{};
    const sed::level::MaterialImageResolver matResolver =
        [&](const std::string_view matName) -> std::optional<sed::assets::RgbaImage>
    {
        if ( hasLocator )
        {
            if ( const auto bytes = readResourceWithExt(locator, std::string(matName), ".mat", resourceReadPolicy) )
            {
                try
                {
                    const auto mat = sed::assets::MatFile::parse(*bytes, palette ? &*palette : nullptr);
                    const auto decoded = mat.decodeCelRgba8(0);
                    if ( decoded.empty() )
                    {
                        fail(kExitRefusal, "Base material '" + std::string(matName)
                            + "' decoded to an empty image.", "lightmapBaseMaterialDecodeFailed");
                    }
                    if ( !mat.isTrueColor() && !palette.has_value() )
                    {
                        grayscaleCmpFallbackMats.insert(std::string(matName));
                    }
                    return sed::assets::RgbaImage{ decoded.width, decoded.height, decoded.rgba };
                }
                catch ( const AgentError& )
                {
                    throw;
                }
                catch ( const std::exception& ex )
                {
                    fail(kExitRefusal, "Failed to decode base material '" + std::string(matName) + "'"
                        + (palette ? "" : " (no CMP palette loaded)") + ": " + ex.what(),
                        "lightmapBaseMaterialDecodeFailed");
                }
            }
        }
        missingAlbedoMats.insert(std::string(matName));
        return makeNeutralImage(64, 64, 192u);
    };

    const auto baked = sed::level::bakeSurfaceLightmapsToMat(
        edited, opts, matResolver, rayMaterials, rayBlockers);
    if ( !baked.ok )
    {
        fail(kExitRefusal, baked.error.empty() ? "lightmap MAT bake refused" : baked.error, "lightmapBakeFailed");
    }

    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("bake-lightmap-mat"));
    out.set("mode", Json::makeString(opts.planOnly ? "plan" : "apply"));
    out.set("inputSha256", Json::makeString(doc.inputSha256));
    out.set("uniqueBakedMaterials", Json::makeNumber(static_cast<double>(baked.materials.size())));
    out.set("bakedSurfaces", Json::makeNumber(static_cast<double>(baked.surfaces.size())));
    out.set("totalRays", Json::makeNumber(static_cast<double>(baked.totalRays)));
    out.set("blockerTriangles", Json::makeNumber(static_cast<double>(rayBlockers.size())));

    Json slotBudget = Json::makeObject();
    slotBudget.set("std3dMaxTextures", Json::makeNumber(sed::level::kStd3dMaxTextures));
    slotBudget.set("existingTextureSlots", Json::makeNumber(baked.existingTextureSlots));
    slotBudget.set("addedTextureSlots", Json::makeNumber(baked.addedTextureSlots));
    slotBudget.set("projectedTotalTextureSlots", Json::makeNumber(baked.projectedTotalTextureSlots));
    slotBudget.set("exceedsStd3dMaxTextures", Json::makeBool(baked.exceedsStd3dMaxTextures));
    out.set("slotBudget", std::move(slotBudget));

    Json warningsArr = Json::makeArray();
    for ( const std::string& w : baked.warnings )
    {
        warningsArr.array.push_back(Json::makeString(w));
    }
    for ( const std::string& m : missingAlbedoMats )
    {
        warningsArr.array.push_back(Json::makeString(
            "Base material '" + m + "' was not found in resourceRoots/gobs; baked with neutral grey (192,192,192) albedo."));
    }
    for ( const std::string& m : grayscaleCmpFallbackMats )
    {
        warningsArr.array.push_back(Json::makeString(
            "8-bit indexed base material '" + m + "' was decoded with grayscale fallback because no CMP palette was loaded."));
    }
    out.set("warnings", std::move(warningsArr));

    Json matsArr = Json::makeArray();
    for ( const auto& mat : baked.materials )
    {
        Json m = Json::makeObject();
        m.set("materialName", Json::makeString(mat.materialName));
        m.set("sha256", Json::makeString(mat.sha256Hex));
        m.set("width", Json::makeNumber(mat.width));
        m.set("height", Json::makeNumber(mat.height));
        m.set("mipmaps", Json::makeNumber(mat.mipmaps));
        m.set("uvDomainWidth", Json::makeNumber(mat.uvDomainWidth));
        m.set("uvDomainHeight", Json::makeNumber(mat.uvDomainHeight));
        m.set("oversizedSingleMipEnforced", Json::makeBool(mat.oversizedSingleMipEnforced));
        m.set("matBytes", Json::makeNumber(static_cast<double>(mat.matBytes.size())));
        if ( !mat.pngBytes.empty() )
        {
            m.set("pngBytes", Json::makeNumber(static_cast<double>(mat.pngBytes.size())));
        }
        matsArr.array.push_back(std::move(m));
    }
    out.set("materials", std::move(matsArr));

    Json surfsArr = Json::makeArray();
    for ( const auto& rep : baked.surfaces )
    {
        Json s = Json::makeObject();
        s.set("sector", Json::makeNumber(rep.target.sector));
        s.set("surface", Json::makeNumber(rep.target.surface));
        s.set("originalMaterial", Json::makeString(rep.originalMaterial));
        s.set("bakedMaterialName", Json::makeString(rep.bakedMaterialName));
        s.set("width", Json::makeNumber(rep.width));
        s.set("height", Json::makeNumber(rep.height));
        s.set("mipmaps", Json::makeNumber(rep.mipmaps));
        s.set("deduplicated", Json::makeBool(rep.deduplicated));
        s.set("shadowedTexelFraction", Json::makeNumber(rep.shadowedTexelFraction));
        s.set("meanIrradianceR", Json::makeNumber(rep.meanIrradianceR));
        s.set("meanIrradianceG", Json::makeNumber(rep.meanIrradianceG));
        s.set("meanIrradianceB", Json::makeNumber(rep.meanIrradianceB));
        s.set("minIrradiance", Json::makeNumber(rep.minIrradiance));
        s.set("maxIrradiance", Json::makeNumber(rep.maxIrradiance));
        surfsArr.array.push_back(std::move(s));
    }
    out.set("surfaces", std::move(surfsArr));

    if ( !opts.planOnly )
    {
        ensureFreshOutputFile(inputPath, outputPath);

        // Determine MAT & PNG output directories.
        fs::path matDir{};
        if ( const std::string md = readString(request, "matOutputDir"); !md.empty() )
        {
            matDir = fs::path(md);
        }
        else if ( const std::string pd = readString(request, "projectDir"); !pd.empty() )
        {
            matDir = fs::path(pd) / "mat";
        }
        fs::path pngDir{};
        if ( const std::string pg = readString(request, "pngOutputDir"); !pg.empty() )
        {
            pngDir = fs::path(pg);
        }
        else if ( !matDir.empty() )
        {
            pngDir = matDir;
        }

        Json writtenMats = Json::makeArray();
        Json writtenPngs = Json::makeArray();
        if ( !matDir.empty() )
        {
            std::error_code ec;
            fs::create_directories(matDir, ec);
            for ( const auto& mat : baked.materials )
            {
                const fs::path dst = matDir / mat.materialName;
                const std::string_view view(reinterpret_cast<const char*>(mat.matBytes.data()), mat.matBytes.size());
                if ( !fs::exists(dst, ec) )
                {
                    writeNewFileAtomic(dst, view);
                }
                writtenMats.array.push_back(Json::makeString(dst.string()));
                if ( !mat.pngBytes.empty() && !pngDir.empty() )
                {
                    fs::create_directories(pngDir, ec);
                    fs::path pngDst = pngDir / mat.materialName;
                    pngDst.replace_extension(".png");
                    const std::string_view pngView(reinterpret_cast<const char*>(mat.pngBytes.data()), mat.pngBytes.size());
                    if ( !fs::exists(pngDst, ec) )
                    {
                        writeNewFileAtomic(pngDst, pngView);
                    }
                    writtenPngs.array.push_back(Json::makeString(pngDst.string()));
                }
            }
        }
        if ( !writtenMats.array.empty() )
        {
            out.set("writtenMaterials", std::move(writtenMats));
        }
        if ( !writtenPngs.array.empty() )
        {
            out.set("writtenPngs", std::move(writtenPngs));
        }

        // Persist optional create-only external sbak backup file for .jkl workflows.
        if ( !backupPathStr.empty() && baked.sedMetadataSection.has_value() )
        {
            const fs::path backupDst(backupPathStr);
            ensureFreshOutputFile(inputPath, backupDst);
            std::error_code ec;
            if ( backupDst.has_parent_path() )
            {
                fs::create_directories(backupDst.parent_path(), ec);
            }
            const auto& payload = baked.sedMetadataSection->payload;
            const std::string_view payloadView(reinterpret_cast<const char*>(payload.data()), payload.size());
            writeNewFileAtomic(backupDst, payloadView);
            out.set("backupPath", Json::makeString(backupDst.string()));
        }

        const std::string outBytes = serializeLevelBytes(doc, edited, outputPath, baked.sedMetadataSection);
        writeNewFileAtomic(outputPath, outBytes);
        out.set("output", Json::makeString(outputPath.string()));
        out.set("outputSha256", Json::makeString(sha256Of(outBytes)));
    }

    return out;
}

Json runArchBakeCommand(
    const std::vector<std::string>& args,
    const std::function<void(const fs::path&)>& resourceReadPolicy)
{
    if ( args.size() < 2u || args.size() > 3u )
    {
        fail(kExitUsage, "arch-bake requires <level> <request.json|-> [new-output]");
    }
    const fs::path inputPath(args[0]);
    const Json request = readRequest(args[1]);
    if ( !request.isObject() )
    {
        fail(kExitUsage, "arch-bake request must be a JSON object");
    }
    checkVersion1(request);
    checkAllowedKeys(request,
        { "schemaVersion", "profile", "things", "raySamples", "rayBounces", "rayReflectivity",
          "skyIntensity", "skyColor", "angleShading", "waterAbsorption", "cast3doDirectShadows",
          "resourceRoots", "gobs", "projectDir", "templateSource" },
        "arch-bake request");

    const bool hasOutput = args.size() == 3u;
    const fs::path outputPath = hasOutput ? fs::path(args[2]) : fs::path{};

    const std::string profileStr = sed::text::lowerAscii(readString(request, "profile", "ray-gi-v1"));
    if ( profileStr != "ray-gi-v1"
        && profileStr != "source-points-v1"
        && profileStr != "source-points-world-occluded-v1" )
    {
        fail(kExitUsage, "arch-bake 'profile' must be 'ray-gi-v1', 'source-points-v1', or 'source-points-world-occluded-v1'");
    }

    const LoadedLevelDoc doc = loadLevelDocument(inputPath);
    sed::Level edited = doc.level;
    if ( !sed::level::supportsArchLighting(edited) )
    {
        fail(kExitRefusal, "arch-bake requires a MotS level or a JKDF2 level with extendedRgbLightingForJk enabled.", "archRequiresMots");
    }

    bool hasLocator = false;
    const sed::assets::ResourceLocator locator = buildResourceLocator(request, hasLocator);
    if ( !hasLocator )
    {
        fail(kExitUsage, "arch-bake requires 'resourceRoots', 'gobs', or 'projectDir' to resolve 3DO models");
    }
    const sed::assets::Templates combinedTemplates = buildCombinedTemplates(edited, request);

    std::vector<std::int32_t> targetThings{};
    if ( const Json* tArr = request.find("things") )
    {
        if ( tArr->type != Json::Type::Array || tArr->array.empty() )
        {
            fail(kExitUsage, "'things' must be a non-empty array of Thing indices");
        }
        for ( const Json& item : tArr->array )
        {
            if ( item.type != Json::Type::Number || !std::isfinite(item.number) || std::floor(item.number) != item.number )
            {
                fail(kExitUsage, "'things' entries must be integers");
            }
            const std::int32_t idx = static_cast<std::int32_t>(item.number);
            if ( idx < 0 || static_cast<std::size_t>(idx) >= edited.things.size() )
            {
                fail(kExitRefusal, "ARCH Thing index out of range: " + std::to_string(idx), "archThingIndexInvalid");
            }
            targetThings.push_back(idx);
        }
    }
    else
    {
        for ( std::size_t i = 0; i < edited.things.size(); ++i )
        {
            if ( sed::level::isMotsArchThing(edited, edited.things[i], &combinedTemplates) )
            {
                targetThings.push_back(static_cast<std::int32_t>(i));
            }
        }
    }
    if ( targetThings.empty() )
    {
        fail(kExitRefusal, "No eligible 0x8 Arch Things found to bake.", "archNoTargets");
    }

    std::vector<sed::level::RayArchLightingTarget> rayTargets{};
    std::vector<std::vector<std::vector<sed::TVector>>> rawVerticesPerTarget{};
    rayTargets.reserve(targetThings.size());
    rawVerticesPerTarget.reserve(targetThings.size());
    for ( const std::int32_t thingIdx : targetThings )
    {
        std::vector<std::vector<sed::TVector>> worldVerts{};
        rayTargets.push_back(buildRayArchTargetFrom3do(
            edited, thingIdx, locator, combinedTemplates, resourceReadPolicy, worldVerts));
        rawVerticesPerTarget.push_back(std::move(worldVerts));
    }

    std::uint64_t totalRays = 0u;
    if ( profileStr == "ray-gi-v1" )
    {
        sed::level::RayLightingOptions rayOpts{};
        rayOpts.samples = static_cast<std::uint32_t>(std::max(1, readInt32(request, "raySamples", 32)));
        rayOpts.bounces = static_cast<std::uint32_t>(std::max(0, readInt32(request, "rayBounces", 2)));
        rayOpts.reflectivity = readNumber(request, "rayReflectivity", 0.65);
        rayOpts.skyIntensity = readNumber(request, "skyIntensity", 0.0);
        rayOpts.skyColor = readColorRgb(request, "skyColor", sed::ColorWhite);
        rayOpts.direct.angleShading = readBool(request, "angleShading", true);
        rayOpts.direct.waterAbsorption = readBool(request, "waterAbsorption", false);
        rayOpts.cast3doDirectShadows = readBool(request, "cast3doDirectShadows", true);

        std::vector<sed::level::RayLightingMaterial> rayMaterials{};
        std::vector<sed::level::RayLightingBlocker> rayBlockers{};
        try
        {
            const auto reader = makePolicyCheckedReader(locator, resourceReadPolicy);
            const auto resolved = sed::level::resolveRayLightingResources(edited, reader, {}, &combinedTemplates);
            rayMaterials = resolved.materials;
            rayBlockers = resolved.blockers;
        }
        catch ( const AgentError& )
        {
            throw;
        }
        catch ( ... )
        {
            rayBlockers = extractStatic3doBlockersFallback(edited, locator, combinedTemplates, resourceReadPolicy);
        }

        const auto rayRes = sed::level::bakeRayArchLighting(
            edited, rayTargets, rayOpts, rayMaterials, rayBlockers, &combinedTemplates);
        if ( !rayRes.succeeded )
        {
            fail(kExitRefusal, rayRes.message.empty() ? "ray ARCH bake refused" : rayRes.message, "archRayBakeFailed");
        }
        totalRays = rayRes.rays;
    }
    else
    {
        const sed::level::ArchBakeProfile profile = profileStr == "source-points-world-occluded-v1"
            ? sed::level::ArchBakeProfile::SourcePointsWorldOccludedV1
            : sed::level::ArchBakeProfile::SourcePointsV1;
        const auto occluders = profile == sed::level::ArchBakeProfile::SourcePointsWorldOccludedV1
            ? buildWorldOccluderTriangles(edited)
            : std::vector<sed::level::ArchOccluderTriangle>{};
        for ( std::size_t i = 0; i < rayTargets.size(); ++i )
        {
            const auto prepared = sed::level::prepareBakeArchSamples(
                edited, rayTargets[i].thingIndex, rayTargets[i].topology,
                rawVerticesPerTarget[i], edited.lights, profile, occluders,
                rayTargets[i].modelName, rayTargets[i].modelEntrySha256Hex, &combinedTemplates);
            if ( !prepared.ok() || !prepared.apply(edited) )
            {
                fail(kExitRefusal,
                    prepared.failure ? prepared.failure->message : "ARCH bake failed to apply.",
                    prepared.failure ? prepared.failure->code : "archBakeFailed");
            }
        }
    }

    Json out = Json::makeObject();
    out.set("ok", Json::makeBool(true));
    out.set("command", Json::makeString("arch-bake"));
    out.set("mode", Json::makeString(hasOutput ? "apply" : "plan"));
    out.set("profile", Json::makeString(profileStr));
    out.set("inputSha256", Json::makeString(doc.inputSha256));
    out.set("bakedCount", Json::makeNumber(static_cast<double>(targetThings.size())));
    out.set("totalRays", Json::makeNumber(static_cast<double>(totalRays)));

    Json thingsSummary = Json::makeArray();
    for ( const std::int32_t thingIdx : targetThings )
    {
        const sed::Thing& thing = edited.things[static_cast<std::size_t>(thingIdx)];
        Json row = Json::makeObject();
        row.set("thing", Json::makeNumber(thingIdx));
        row.set("archLightingIndex", Json::makeNumber(thing.archLightingIndex));
        if ( thing.archLightingIndex >= 0
            && static_cast<std::size_t>(thing.archLightingIndex) < edited.motsArchLighting.size() )
        {
            const auto& obj = edited.motsArchLighting[static_cast<std::size_t>(thing.archLightingIndex)];
            double sr = 0.0, sg = 0.0, sb = 0.0;
            std::size_t nVerts = 0;
            for ( const auto& mesh : obj.meshes )
            {
                for ( const auto& v : mesh.vertices )
                {
                    sr += v.red;
                    sg += v.green;
                    sb += v.blue;
                    ++nVerts;
                }
            }
            row.set("vertices", Json::makeNumber(static_cast<double>(nVerts)));
            if ( nVerts > 0 )
            {
                const double inv = 1.0 / static_cast<double>(nVerts);
                row.set("meanR", Json::makeNumber(sr * inv));
                row.set("meanG", Json::makeNumber(sg * inv));
                row.set("meanB", Json::makeNumber(sb * inv));
            }
        }
        thingsSummary.array.push_back(std::move(row));
    }
    out.set("things", std::move(thingsSummary));

    if ( hasOutput )
    {
        ensureFreshOutputFile(inputPath, outputPath);
        const std::string outBytes = serializeLevelBytes(doc, edited, outputPath, std::nullopt);
        writeNewFileAtomic(outputPath, outBytes);
        out.set("output", Json::makeString(outputPath.string()));
        out.set("outputSha256", Json::makeString(sha256Of(outBytes)));
    }
    return out;
}

Json bakeLightmapMatRequestSchema()
{
    return parseJson(R"({
        "$schema": "https://json-schema.org/draft/2020-12/schema",
        "title": "bake-lightmap-mat request",
        "type": "object",
        "additionalProperties": false,
        "properties": {
            "schemaVersion": { "type": "integer", "const": 1 },
            "mode": { "type": "string", "enum": ["plan", "apply", "restore"] },
            "targets": {
                "type": "array",
                "items": {
                    "type": "object",
                    "required": ["sector", "surface"],
                    "additionalProperties": false,
                    "properties": {
                        "sector": { "type": "integer", "minimum": 0 },
                        "surface": { "type": "integer", "minimum": 0 }
                    }
                }
            },
            "sectors": { "type": "array", "items": { "type": "integer", "minimum": 0 } },
            "maxResolution": { "type": "integer", "enum": [16, 32, 64, 128, 256, 512, 1024, 2048] },
            "overrideWidth": { "type": "integer", "enum": [0, 16, 32, 64, 128, 256, 512, 1024, 2048] },
            "overrideHeight": { "type": "integer", "enum": [0, 16, 32, 64, 128, 256, 512, 1024, 2048] },
            "texelsPerJku": { "type": "number", "exclusiveMinimum": 0 },
            "mipmaps": { "type": "integer", "minimum": 1, "maximum": 4 },
            "supersample": { "type": "integer", "minimum": 1, "maximum": 4 },
            "edgeDilationPixels": { "type": "integer", "minimum": 0, "maximum": 8 },
            "raySamples": { "type": "integer", "minimum": 1, "maximum": 128 },
            "rayBounces": { "type": "integer", "minimum": 0, "maximum": 4 },
            "rayReflectivity": { "type": "number", "minimum": 0, "maximum": 1 },
            "skyIntensity": { "type": "number", "minimum": 0, "maximum": 1000 },
            "skyColor": { "type": "array", "items": { "type": "number", "minimum": 0, "maximum": 1 }, "minItems": 3, "maxItems": 4 },
            "angleShading": { "type": "boolean" },
            "waterAbsorption": { "type": "boolean" },
            "cast3doDirectShadows": { "type": "boolean" },
            "exposure": { "type": "number", "exclusiveMinimum": 0 },
            "ambientFloor": { "type": "number", "minimum": 0, "maximum": 1 },
            "toneMap": { "type": "string", "enum": ["clamp", "reinhard"] },
            "setFullyLit": { "type": "boolean" },
            "emitPngSidecar": { "type": "boolean" },
            "neutralGreys": { "type": "boolean" },
            "outputMaterialPrefix": { "type": "string", "minLength": 1, "maxLength": 14 },
            "existingTextureSlotCount": { "type": "integer", "minimum": 0 },
            "restoredLightMode": { "type": "integer", "minimum": 0, "maximum": 3 },
            "resourceRoots": { "type": "array", "items": { "type": "string", "minLength": 1 } },
            "gobs": { "type": "array", "items": { "type": "string", "minLength": 1 } },
            "cmpPath": { "type": "string", "minLength": 1 },
            "templateSource": { "type": "string", "minLength": 1 },
            "projectDir": { "type": "string", "minLength": 1 },
            "matOutputDir": { "type": "string", "minLength": 1 },
            "pngOutputDir": { "type": "string", "minLength": 1 },
            "backupPath": { "type": "string", "minLength": 1 },
            "priorBackupPath": { "type": "string", "minLength": 1 }
        }
    })");
}

Json archBakeRequestSchema()
{
    return parseJson(R"({
        "$schema": "https://json-schema.org/draft/2020-12/schema",
        "title": "arch-bake request",
        "type": "object",
        "additionalProperties": false,
        "properties": {
            "schemaVersion": { "type": "integer", "const": 1 },
            "profile": { "type": "string", "enum": ["ray-gi-v1", "source-points-v1", "source-points-world-occluded-v1"] },
            "things": { "type": "array", "items": { "type": "integer", "minimum": 0 }, "minItems": 1 },
            "raySamples": { "type": "integer", "minimum": 1, "maximum": 128 },
            "rayBounces": { "type": "integer", "minimum": 0, "maximum": 4 },
            "rayReflectivity": { "type": "number", "minimum": 0, "maximum": 1 },
            "skyIntensity": { "type": "number", "minimum": 0, "maximum": 1000 },
            "skyColor": { "type": "array", "items": { "type": "number", "minimum": 0, "maximum": 1 }, "minItems": 3, "maxItems": 4 },
            "angleShading": { "type": "boolean" },
            "waterAbsorption": { "type": "boolean" },
            "cast3doDirectShadows": { "type": "boolean" },
            "resourceRoots": { "type": "array", "items": { "type": "string", "minLength": 1 } },
            "gobs": { "type": "array", "items": { "type": "string", "minLength": 1 } },
            "projectDir": { "type": "string", "minLength": 1 },
            "templateSource": { "type": "string", "minLength": 1 }
        }
    })");
}

} // namespace sed_agent
