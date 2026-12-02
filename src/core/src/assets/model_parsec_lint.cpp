#include "sed/assets/model_parsec_lint.hpp"

#include "sed/geometry.hpp"
#include "sed/text.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <map>
#include <numbers>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace sed::assets
{
namespace
{

constexpr std::size_t kRetailMax3doMeshes = 256u;
constexpr std::size_t kRetailMax3doNodes = 256u;
constexpr std::size_t kRetailMax3doMeshFaces = 512u;
constexpr std::size_t kRetailMax3doMeshVertices = 512u;
constexpr double kRadiusReachTolerance = 1e-4;

bool isFinitePoint3(const double x, const double y, const double z) noexcept
{
    return std::isfinite(x) && std::isfinite(y) && std::isfinite(z);
}

bool isFiniteVec3(const TVector& v) noexcept
{
    return isFinitePoint3(v.x, v.y, v.z);
}

TVector transformVertexThroughNodeHierarchy(
    const Model3doVertex& v,
    const Model3doNode& node,
    const std::vector<Model3doNode>& nodes) noexcept
{
    TVector p{ v.x + node.pivot.x, v.y + node.pivot.y, v.z + node.pivot.z };
    p = TMatrix43::CreateRotate(node.rotation).TransformVector(p);
    p = p + node.position;

    std::int32_t parent = node.parent;
    std::size_t depth = 0;
    while ( parent != -1
        && parent >= 0
        && static_cast<std::size_t>(parent) < nodes.size()
        && depth < nodes.size() )
    {
        const Model3doNode& parentNode = nodes[static_cast<std::size_t>(parent)];
        p = TMatrix43::CreateRotate(parentNode.rotation).TransformVector(p);
        p = p + parentNode.position;
        parent = parentNode.parent;
        ++depth;
    }
    return p;
}

double declaredModelBoundingRadius(const Model3do& model) noexcept
{
    if ( model.authoredModelRadius.has_value() )
    {
        const double authored = *model.authoredModelRadius;
        if ( std::isfinite(model.radius) && model.radius > 0.0 && std::isfinite(authored) )
        {
            return std::min(authored, model.radius);
        }
        return authored;
    }
    return model.radius;
}

std::string formatRadiusValue(const double value)
{
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(6) << value;
    return oss.str();
}

TVector computeNewellNormal(const Model3doMesh& mesh, const Model3doFace& face) noexcept
{
    TVector n{};
    const std::size_t count = face.vertices.size();
    if ( count < 3 )
    {
        return n;
    }
    for ( std::size_t i = 0; i < count; ++i )
    {
        const std::int32_t i0 = face.vertices[i];
        const std::int32_t i1 = face.vertices[(i + 1) % count];
        if ( i0 < 0 || i1 < 0
            || static_cast<std::size_t>(i0) >= mesh.vertices.size()
            || static_cast<std::size_t>(i1) >= mesh.vertices.size() )
        {
            return {};
        }
        const auto& a = mesh.vertices[static_cast<std::size_t>(i0)];
        const auto& b = mesh.vertices[static_cast<std::size_t>(i1)];
        n.x += (a.y - b.y) * (a.z + b.z);
        n.y += (a.z - b.z) * (a.x + b.x);
        n.z += (a.x - b.x) * (a.y + b.y);
    }
    return n;
}

} // namespace

double computeModel3doVertexReach(
    const Model3do& model,
    const std::int32_t geosetIndex) noexcept
{
    (void)geosetIndex;
    double maxReachSq = 0.0;

    if ( model.hierarchyTransformsApplied )
    {
        for ( const Model3doMesh& mesh : model.meshes )
        {
            for ( const Model3doVertex& v : mesh.vertices )
            {
                if ( !isFinitePoint3(v.x, v.y, v.z) )
                {
                    continue;
                }
                const double distSq = v.x * v.x + v.y * v.y + v.z * v.z;
                if ( std::isfinite(distSq) && distSq > maxReachSq )
                {
                    maxReachSq = distSq;
                }
            }
        }
        return std::sqrt(maxReachSq);
    }

    std::vector<bool> meshVisited(model.meshes.size(), false);
    for ( const Model3doNode& node : model.nodes )
    {
        if ( node.mesh < 0 || static_cast<std::size_t>(node.mesh) >= model.meshes.size() )
        {
            continue;
        }
        const std::size_t mIdx = static_cast<std::size_t>(node.mesh);
        meshVisited[mIdx] = true;
        const Model3doMesh& mesh = model.meshes[mIdx];
        for ( const Model3doVertex& v : mesh.vertices )
        {
            if ( !isFinitePoint3(v.x, v.y, v.z) )
            {
                continue;
            }
            const TVector world = transformVertexThroughNodeHierarchy(v, node, model.nodes);
            if ( !isFiniteVec3(world) )
            {
                continue;
            }
            const double distSq = world.lengthSqr();
            if ( std::isfinite(distSq) && distSq > maxReachSq )
            {
                maxReachSq = distSq;
            }
        }
    }

    for ( std::size_t mIdx = 0; mIdx < model.meshes.size(); ++mIdx )
    {
        if ( meshVisited[mIdx] )
        {
            continue;
        }
        for ( const Model3doVertex& v : model.meshes[mIdx].vertices )
        {
            if ( !isFinitePoint3(v.x, v.y, v.z) )
            {
                continue;
            }
            const double distSq = v.x * v.x + v.y * v.y + v.z * v.z;
            if ( std::isfinite(distSq) && distSq > maxReachSq )
            {
                maxReachSq = distSq;
            }
        }
    }

    return std::sqrt(maxReachSq);
}

bool repairModel3doBoundingRadius(
    Model3do& model,
    const double safetyMargin) noexcept
{
    const double margin = (std::isfinite(safetyMargin) && safetyMargin >= 0.0) ? safetyMargin : 0.0;
    bool changed = false;

    for ( Model3doMesh& mesh : model.meshes )
    {
        double meshMaxSq = 0.0;
        for ( const Model3doVertex& v : mesh.vertices )
        {
            if ( !isFinitePoint3(v.x, v.y, v.z) )
            {
                continue;
            }
            const double d2 = v.x * v.x + v.y * v.y + v.z * v.z;
            if ( std::isfinite(d2) && d2 > meshMaxSq )
            {
                meshMaxSq = d2;
            }
        }
        const double meshReach = std::sqrt(meshMaxSq);
        if ( meshReach > 0.0 )
        {
            const double declaredMesh = (mesh.authoredRadius > 0.0) ? mesh.authoredRadius : mesh.radius;
            if ( !std::isfinite(declaredMesh) || declaredMesh + 1e-9 < meshReach
                || !std::isfinite(mesh.radius) || mesh.radius + 1e-9 < meshReach )
            {
                const double repaired = std::max(
                    std::isfinite(mesh.radius) ? mesh.radius : 0.0,
                    meshReach + margin);
                mesh.radius = repaired;
                mesh.authoredRadius = repaired;
                changed = true;
            }
        }
    }

    const double actualReach = computeModel3doVertexReach(model, 0);
    if ( actualReach > 0.0 )
    {
        const double declared = declaredModelBoundingRadius(model);
        if ( !std::isfinite(declared) || declared + 1e-9 < actualReach
            || !std::isfinite(model.radius) || model.radius + 1e-9 < actualReach )
        {
            const double repaired = std::max(
                std::isfinite(model.radius) ? model.radius : 0.0,
                actualReach + margin);
            model.radius = repaired;
            model.authoredModelRadius = repaired;
            changed = true;
        }
    }

    return changed;
}

ModelParsecReport auditModel3doParsec(
    const Model3do& model,
    const ModelParsecOptions& options,
    const std::int32_t geosetIndex)
{
    ModelParsecReport report{};
    auto addIssue = [&](const ModelLintSeverity sev, std::string code, std::string msg,
                        const std::int32_t meshIdx = -1, const std::int32_t faceIdx = -1,
                        const std::int32_t nodeIdx = -1)
    {
        if ( sev == ModelLintSeverity::Error )
        {
            ++report.errorCount;
            report.passed = false;
        }
        else if ( sev == ModelLintSeverity::Warning )
        {
            ++report.warningCount;
        }
        else
        {
            ++report.noteCount;
        }
        report.issues.push_back(ModelParsecIssue{
            sev, std::move(code), std::move(msg), geosetIndex, meshIdx, faceIdx, nodeIdx });
    };

    // 1. Model-level retail limits, bounding RADIUS vs hierarchy reach & material audits
    if ( model.meshes.size() > kRetailMax3doMeshes )
    {
        addIssue(ModelLintSeverity::Error, "retailMeshLimit",
            "3DO exceeds retail mesh limit (" + std::to_string(model.meshes.size()) + " > "
            + std::to_string(kRetailMax3doMeshes) + ").");
    }
    if ( model.nodes.size() > kRetailMax3doNodes )
    {
        addIssue(ModelLintSeverity::Error, "retailNodeLimit",
            "3DO exceeds retail hierarchy node limit (" + std::to_string(model.nodes.size()) + " > "
            + std::to_string(kRetailMax3doNodes) + ").");
    }

    const double actualReach = computeModel3doVertexReach(model, geosetIndex);
    const double declaredRadius = declaredModelBoundingRadius(model);
    if ( actualReach > 0.0
        && (!std::isfinite(declaredRadius) || declaredRadius + kRadiusReachTolerance < actualReach) )
    {
        addIssue(ModelLintSeverity::Warning, "radius_smaller_than_vertex_reach",
            "3DO header RADIUS (" + formatRadiusValue(std::isfinite(declaredRadius) ? declaredRadius : 0.0)
            + ") is smaller than actual hierarchy vertex reach (" + formatRadiusValue(actualReach)
            + "); retail Sith may clip or cull this model early.");
    }

    std::vector<bool> materialUsed(model.materials.size(), false);
    for ( std::size_t mi = 0; mi < model.materials.size(); ++mi )
    {
        const std::string& mat = model.materials[mi];
        if ( options.flagDefaultMaterial && sed::text::lowerAscii(mat) == "dflt.mat" )
        {
            addIssue(ModelLintSeverity::Warning, "defaultMaterialLeak",
                "Material slot " + std::to_string(mi) + " references placeholder 'dflt.mat'.");
        }
        if ( options.materialExists && !mat.empty() && !options.materialExists(mat) )
        {
            addIssue(ModelLintSeverity::Error, "missingMaterial",
                "Referenced material '" + mat + "' could not be resolved in mounted resources.");
        }
    }

    // 2. Per-mesh geometric, UV, vertex, and limit audits
    for ( std::size_t mIdx = 0; mIdx < model.meshes.size(); ++mIdx )
    {
        const Model3doMesh& mesh = model.meshes[mIdx];
        const std::int32_t m = static_cast<std::int32_t>(mIdx);

        if ( mesh.faces.size() > kRetailMax3doMeshFaces )
        {
            addIssue(ModelLintSeverity::Error, "retailMeshFaceLimit",
                "Mesh '" + mesh.name + "' exceeds retail face limit (" + std::to_string(mesh.faces.size()) + ").", m);
        }
        if ( mesh.vertices.size() > kRetailMax3doMeshVertices )
        {
            addIssue(ModelLintSeverity::Error, "retailMeshVertexLimit",
                "Mesh '" + mesh.name + "' exceeds retail vertex limit (" + std::to_string(mesh.vertices.size()) + ").", m);
        }

        // Vertices closer together than the threshold. A 3DO stores light and a normal per vertex,
        // so a hard edge or a face shaded on its own is drawn with vertices that share a place and
        // differ in light or normal: those are deliberate and are not counted. Two that share a
        // place, light and normal are one vertex stored twice. Two that are near but not on one
        // another are the real hazard, a crack or a sliver.
        if ( options.microVertexThreshold > 0.0 && mesh.vertices.size() <= 4096 )
        {
            const double thresh2 = options.microVertexThreshold * options.microVertexThreshold;
            const bool haveNormals = mesh.vertexNormals.size() == mesh.vertices.size();
            const auto sameShading = [&mesh, haveNormals](const std::size_t i, const std::size_t j)
            {
                const auto& a = mesh.vertices[i];
                const auto& b = mesh.vertices[j];
                if ( a.color.r != b.color.r || a.color.g != b.color.g || a.color.b != b.color.b || a.color.a != b.color.a )
                {
                    return false;
                }
                if ( !haveNormals )
                {
                    return true;
                }
                const TVector& n = mesh.vertexNormals[i];
                const TVector& m2 = mesh.vertexNormals[j];
                return std::abs(n.x - m2.x) <= 1e-6 && std::abs(n.y - m2.y) <= 1e-6 && std::abs(n.z - m2.z) <= 1e-6;
            };
            std::size_t microPairs = 0;
            std::size_t duplicatePairs = 0;
            for ( std::size_t i = 0; i < mesh.vertices.size(); ++i )
            {
                const auto& a = mesh.vertices[i];
                for ( std::size_t j = i + 1; j < mesh.vertices.size(); ++j )
                {
                    const auto& b = mesh.vertices[j];
                    const double dx = a.x - b.x;
                    const double dy = a.y - b.y;
                    const double dz = a.z - b.z;
                    if ( !(dx * dx + dy * dy + dz * dz < thresh2) )
                    {
                        continue;
                    }
                    if ( dx != 0.0 || dy != 0.0 || dz != 0.0 )
                    {
                        ++microPairs;
                    }
                    else if ( sameShading(i, j) )
                    {
                        ++duplicatePairs;
                    }
                }
            }
            if ( microPairs > 0 )
            {
                addIssue(ModelLintSeverity::Warning, "microDistanceVertices",
                    "Mesh '" + mesh.name + "' has " + std::to_string(microPairs)
                    + " near-coincident unmerged vertex pair(s).", m);
            }
            if ( duplicatePairs > 0 )
            {
                addIssue(ModelLintSeverity::Warning, "duplicateVertices",
                    "Mesh '" + mesh.name + "' stores " + std::to_string(duplicatePairs)
                    + " vertex pair(s) twice: same place, light and normal.", m);
            }
        }

        std::vector<bool> vertUsed(mesh.vertices.size(), false);
        std::vector<bool> tvUsed(mesh.texVertices.size(), false);
        std::vector<TVector> faceUnitNormals(mesh.faces.size());
        std::map<std::pair<std::int32_t, std::int32_t>, std::vector<std::size_t>> edgeFaces{};

        for ( std::size_t fIdx = 0; fIdx < mesh.faces.size(); ++fIdx )
        {
            const Model3doFace& face = mesh.faces[fIdx];
            const std::int32_t f = static_cast<std::int32_t>(fIdx);

            if ( face.material >= 0 && static_cast<std::size_t>(face.material) < model.materials.size() )
            {
                materialUsed[static_cast<std::size_t>(face.material)] = true;
            }
            else if ( face.material >= 0 )
            {
                addIssue(ModelLintSeverity::Error, "materialIndexOutOfRange",
                    "Face " + std::to_string(f) + " references out-of-range material index "
                    + std::to_string(face.material) + ".", m, f);
            }

            if ( face.vertices.size() < 3 )
            {
                addIssue(ModelLintSeverity::Error, "degenerateFace",
                    "Face " + std::to_string(f) + " has fewer than 3 vertices.", m, f);
                continue;
            }

            bool badVert = false;
            std::set<std::int32_t> uniqueFaceVerts{};
            for ( const std::int32_t vi : face.vertices )
            {
                if ( vi < 0 || static_cast<std::size_t>(vi) >= mesh.vertices.size() )
                {
                    badVert = true;
                    break;
                }
                vertUsed[static_cast<std::size_t>(vi)] = true;
                uniqueFaceVerts.insert(vi);
            }
            if ( badVert )
            {
                addIssue(ModelLintSeverity::Error, "vertexIndexOutOfRange",
                    "Face " + std::to_string(f) + " references an out-of-range vertex.", m, f);
                continue;
            }
            if ( uniqueFaceVerts.size() < 3 )
            {
                addIssue(ModelLintSeverity::Error, "degenerateFace",
                    "Face " + std::to_string(f) + " repeats vertices and has fewer than 3 unique corners.", m, f);
                continue;
            }

            for ( const std::int32_t tvi : face.texVertices )
            {
                if ( tvi >= 0 && static_cast<std::size_t>(tvi) < mesh.texVertices.size() )
                {
                    tvUsed[static_cast<std::size_t>(tvi)] = true;
                }
                else if ( tvi >= 0 )
                {
                    addIssue(ModelLintSeverity::Error, "texVertexIndexOutOfRange",
                        "Face " + std::to_string(f) + " references an out-of-range texture vertex.", m, f);
                }
            }

            const TVector rawNormal = computeNewellNormal(mesh, face);
            const double twiceArea = rawNormal.Length();
            if ( !(twiceArea > 2.0 * options.degenerateAreaThreshold) )
            {
                addIssue(ModelLintSeverity::Error, "zeroAreaFace",
                    "Face " + std::to_string(f) + " has near-zero area.", m, f);
                continue;
            }
            const TVector unitNormal{ rawNormal.x / twiceArea, rawNormal.y / twiceArea, rawNormal.z / twiceArea };
            faceUnitNormals[fIdx] = unitNormal;

            // Non-planarity check for quads / n-gons
            if ( face.vertices.size() > 3 )
            {
                const auto& v0 = mesh.vertices[static_cast<std::size_t>(face.vertices[0])];
                double maxDev = 0.0;
                for ( std::size_t c = 1; c < face.vertices.size(); ++c )
                {
                    const auto& vc = mesh.vertices[static_cast<std::size_t>(face.vertices[c])];
                    const double dev = std::abs(
                        (vc.x - v0.x) * unitNormal.x
                        + (vc.y - v0.y) * unitNormal.y
                        + (vc.z - v0.z) * unitNormal.z);
                    maxDev = std::max(maxDev, dev);
                }
                if ( maxDev > options.planarityTolerance )
                {
                    addIssue(ModelLintSeverity::Warning, "nonPlanarFace",
                        "Face " + std::to_string(f) + " deviates from planar by " + std::to_string(maxDev) + " JKU.", m, f);
                }
            }

            // Extreme UV skew check (ratio of max to min texel density across edges)
            if ( face.texVertices.size() == face.vertices.size() && options.maxUvSkewRatio > 1.0 )
            {
                double minDensity = 1e30;
                double maxDensity = 0.0;
                int validEdges = 0;
                for ( std::size_t c = 0; c < face.vertices.size(); ++c )
                {
                    const std::size_t next = (c + 1) % face.vertices.size();
                    const std::int32_t t0 = face.texVertices[c];
                    const std::int32_t t1 = face.texVertices[next];
                    if ( t0 < 0 || t1 < 0
                        || static_cast<std::size_t>(t0) >= mesh.texVertices.size()
                        || static_cast<std::size_t>(t1) >= mesh.texVertices.size() )
                    {
                        continue;
                    }
                    const auto& va = mesh.vertices[static_cast<std::size_t>(face.vertices[c])];
                    const auto& vb = mesh.vertices[static_cast<std::size_t>(face.vertices[next])];
                    const double worldLen = std::hypot(va.x - vb.x, va.y - vb.y, va.z - vb.z);
                    const auto& uva = mesh.texVertices[static_cast<std::size_t>(t0)];
                    const auto& uvb = mesh.texVertices[static_cast<std::size_t>(t1)];
                    const double uvLen = std::hypot(static_cast<double>(uva.u - uvb.u), static_cast<double>(uva.v - uvb.v));
                    if ( worldLen > 1e-6 && uvLen > 1e-6 )
                    {
                        const double density = uvLen / worldLen;
                        minDensity = std::min(minDensity, density);
                        maxDensity = std::max(maxDensity, density);
                        ++validEdges;
                    }
                }
                if ( validEdges >= 2 && minDensity > 1e-9 && (maxDensity / minDensity) > options.maxUvSkewRatio )
                {
                    addIssue(ModelLintSeverity::Warning, "extremeUvSkew",
                        "Face " + std::to_string(f) + " has extreme UV aspect skew ("
                        + std::to_string(maxDensity / minDensity) + "x).", m, f);
                }
            }

            // Record undirected edges for hard-edge normal split check
            for ( std::size_t c = 0; c < face.vertices.size(); ++c )
            {
                const std::int32_t a = face.vertices[c];
                const std::int32_t b = face.vertices[(c + 1) % face.vertices.size()];
                edgeFaces[{ std::min(a, b), std::max(a, b) }].push_back(fIdx);
            }
        }

        // Unused vertices / texture vertices
        const std::size_t unusedVerts = static_cast<std::size_t>(std::count(vertUsed.begin(), vertUsed.end(), false));
        if ( unusedVerts > 0 )
        {
            addIssue(ModelLintSeverity::Note, "unusedVertices",
                "Mesh '" + mesh.name + "' has " + std::to_string(unusedVerts) + " unreferenced vertex/vertices.", m);
        }
        const std::size_t unusedTvs = static_cast<std::size_t>(std::count(tvUsed.begin(), tvUsed.end(), false));
        if ( unusedTvs > 0 )
        {
            addIssue(ModelLintSeverity::Note, "unusedTexVertices",
                "Mesh '" + mesh.name + "' has " + std::to_string(unusedTvs) + " unreferenced texture vertex/vertices.", m);
        }

        // Hard-edge normal split note on smooth-shaded shared edges
        if ( options.hardEdgeAngleDeg > 0.0 && options.hardEdgeAngleDeg < 180.0 )
        {
            const double cosLimit = std::cos(options.hardEdgeAngleDeg * std::numbers::pi / 180.0);
            std::size_t sharpEdges = 0;
            for ( const auto& [edge, faces] : edgeFaces )
            {
                if ( faces.size() == 2 )
                {
                    const double dot = faceUnitNormals[faces[0]].Dot(faceUnitNormals[faces[1]]);
                    if ( dot < cosLimit )
                    {
                        ++sharpEdges;
                    }
                }
            }
            if ( sharpEdges > 0 )
            {
                addIssue(ModelLintSeverity::Note, "hardEdgeSharedVertices",
                    "Mesh '" + mesh.name + "' shares vertices across " + std::to_string(sharpEdges)
                    + " sharp edge(s) >= " + std::to_string(static_cast<int>(options.hardEdgeAngleDeg)) + " deg.", m);
            }
        }
    }

    // Unused materials
    for ( std::size_t mi = 0; mi < model.materials.size(); ++mi )
    {
        if ( !materialUsed[mi] )
        {
            addIssue(ModelLintSeverity::Note, "unusedMaterial",
                "Material '" + model.materials[mi] + "' (index " + std::to_string(mi) + ") is unused.");
        }
    }

    // 3. Node hierarchy integrity check (valid parents, no cycles, valid mesh refs)
    for ( std::size_t nIdx = 0; nIdx < model.nodes.size(); ++nIdx )
    {
        const Model3doNode& node = model.nodes[nIdx];
        const std::int32_t n = static_cast<std::int32_t>(nIdx);
        if ( node.mesh >= 0 && static_cast<std::size_t>(node.mesh) >= model.meshes.size() )
        {
            addIssue(ModelLintSeverity::Error, "nodeMeshOutOfRange",
                "Hierarchy node '" + node.name + "' references out-of-range mesh " + std::to_string(node.mesh) + ".",
                -1, -1, n);
        }
        if ( node.parent >= 0 && static_cast<std::size_t>(node.parent) >= model.nodes.size() )
        {
            addIssue(ModelLintSeverity::Error, "nodeParentOutOfRange",
                "Hierarchy node '" + node.name + "' references out-of-range parent " + std::to_string(node.parent) + ".",
                -1, -1, n);
            continue;
        }
        // Cycle detection
        std::int32_t cur = node.parent;
        std::size_t steps = 0;
        while ( cur >= 0 && static_cast<std::size_t>(cur) < model.nodes.size() )
        {
            if ( cur == n || ++steps > model.nodes.size() )
            {
                addIssue(ModelLintSeverity::Error, "nodeHierarchyCycle",
                    "Hierarchy node '" + node.name + "' participates in a parent cycle.", -1, -1, n);
                break;
            }
            cur = model.nodes[static_cast<std::size_t>(cur)].parent;
        }
    }

    return report;
}

} // namespace sed::assets
