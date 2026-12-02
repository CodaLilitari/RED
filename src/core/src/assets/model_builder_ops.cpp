#include "sed/assets/model_builder_ops.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <numbers>
#include <optional>
#include <set>
#include <sstream>
#include <utility>
#include <vector>

namespace sed::assets
{
namespace
{

constexpr double kPi = std::numbers::pi;

TVector posOf(const Model3doVertex& v) noexcept
{
    return { v.x, v.y, v.z };
}

TVector computeFaceNewell(const Model3doMesh& mesh, const std::vector<std::int32_t>& verts) noexcept
{
    TVector n{};
    const std::size_t m = verts.size();
    for ( std::size_t i = 0; i < m; ++i )
    {
        const TVector a = posOf(mesh.vertices[static_cast<std::size_t>(verts[i])]);
        const TVector b = posOf(mesh.vertices[static_cast<std::size_t>(verts[(i + 1u) % m])]);
        n.x += (a.y - b.y) * (a.z + b.z);
        n.y += (a.z - b.z) * (a.x + b.x);
        n.z += (a.x - b.x) * (a.y + b.y);
    }
    return n;
}

bool faceIsPlanarAndConvex3do(
    const Model3doMesh& mesh,
    const std::vector<std::int32_t>& verts,
    const double planeTol = 1e-4) noexcept
{
    const std::size_t m = verts.size();
    if ( m < 3u || m > kModel3doMaxFaceVertices )
    {
        return false;
    }
    std::set<std::int32_t> uniq(verts.begin(), verts.end());
    if ( uniq.size() != m )
    {
        return false;
    }

    TVector n = computeFaceNewell(mesh, verts);
    const double twiceArea = n.Length();
    if ( !(twiceArea > 1e-7) )
    {
        return false;
    }
    n = n * (1.0 / twiceArea);

    const TVector p0 = posOf(mesh.vertices[static_cast<std::size_t>(verts[0])]);
    for ( std::size_t i = 1u; i < m; ++i )
    {
        const TVector pi = posOf(mesh.vertices[static_cast<std::size_t>(verts[i])]);
        if ( std::abs((pi - p0).Dot(n)) > planeTol )
        {
            return false;
        }
    }

    for ( std::size_t i = 0; i < m; ++i )
    {
        const TVector a = posOf(mesh.vertices[static_cast<std::size_t>(verts[i])]);
        const TVector b = posOf(mesh.vertices[static_cast<std::size_t>(verts[(i + 1u) % m])]);
        const TVector c = posOf(mesh.vertices[static_cast<std::size_t>(verts[(i + 2u) % m])]);
        const TVector e1 = b - a;
        const TVector e2 = c - b;
        if ( e1.Length() <= 1e-7 || e2.Length() <= 1e-7 )
        {
            return false;
        }
        // Allow collinear edges slightly above -1e-7, reject reflex turns
        if ( e1.Cross(e2).Dot(n) < -1e-7 )
        {
            return false;
        }
    }
    return true;
}

std::int32_t addOrReuseTexVertex(Model3doMesh& mesh, const float u, const float v, const float tol = 1e-5f)
{
    for ( std::size_t i = 0; i < mesh.texVertices.size(); ++i )
    {
        if ( std::abs(mesh.texVertices[i].u - u) <= tol && std::abs(mesh.texVertices[i].v - v) <= tol )
        {
            return static_cast<std::int32_t>(i);
        }
    }
    mesh.texVertices.push_back(Model3doTexVertex{ u, v });
    return static_cast<std::int32_t>(mesh.texVertices.size() - 1u);
}

void assignPlanarFaceUvs(Model3doMesh& mesh, Model3doFace& face)
{
    if ( face.vertices.size() < 3u )
    {
        return;
    }
    TVector n = computeFaceNewell(mesh, face.vertices);
    if ( n.Normalize() <= 1e-9 )
    {
        return;
    }
    const TVector ref = (std::abs(n.z) < 0.9) ? TVector{ 0.0, 0.0, 1.0 } : TVector{ 1.0, 0.0, 0.0 };
    TVector uAxis = ref.Cross(n);
    if ( uAxis.Normalize() <= 1e-9 )
    {
        uAxis = { 1.0, 0.0, 0.0 };
    }
    const TVector vAxis = n.Cross(uAxis);

    const TVector origin = posOf(mesh.vertices[static_cast<std::size_t>(face.vertices.front())]);
    face.texVertices.resize(face.vertices.size());
    for ( std::size_t i = 0; i < face.vertices.size(); ++i )
    {
        const TVector d = posOf(mesh.vertices[static_cast<std::size_t>(face.vertices[i])]) - origin;
        const float u = static_cast<float>(d.Dot(uAxis));
        const float v = static_cast<float>(d.Dot(vAxis));
        face.texVertices[i] = addOrReuseTexVertex(mesh, u, v);
    }
}

bool compactAndRefreshMesh(Model3doMesh& mesh, std::string* outError = nullptr)
{
    // Compact unused vertices
    std::vector<std::int32_t> vMap(mesh.vertices.size(), -1);
    std::vector<Model3doVertex> nextVerts{};
    for ( const Model3doFace& f : mesh.faces )
    {
        for ( const std::int32_t vi : f.vertices )
        {
            if ( vi < 0 || static_cast<std::size_t>(vi) >= mesh.vertices.size() )
            {
                if ( outError ) *outError = "Face vertex index out of range.";
                return false;
            }
            if ( vMap[static_cast<std::size_t>(vi)] < 0 )
            {
                vMap[static_cast<std::size_t>(vi)] = static_cast<std::int32_t>(nextVerts.size());
                nextVerts.push_back(mesh.vertices[static_cast<std::size_t>(vi)]);
            }
        }
    }
    mesh.vertices = std::move(nextVerts);

    // Compact & deduplicate texture vertices
    const std::vector<Model3doTexVertex> oldTvs = mesh.texVertices;
    mesh.texVertices.clear();
    for ( Model3doFace& f : mesh.faces )
    {
        for ( std::int32_t& vi : f.vertices )
        {
            vi = vMap[static_cast<std::size_t>(vi)];
        }
        if ( f.texVertices.size() != f.vertices.size() )
        {
            assignPlanarFaceUvs(mesh, f);
        }
        else
        {
            for ( std::int32_t& tvi : f.texVertices )
            {
                if ( tvi >= 0 && static_cast<std::size_t>(tvi) < oldTvs.size() )
                {
                    const auto& tv = oldTvs[static_cast<std::size_t>(tvi)];
                    tvi = addOrReuseTexVertex(mesh, tv.u, tv.v);
                }
                else
                {
                    tvi = addOrReuseTexVertex(mesh, 0.0f, 0.0f);
                }
            }
        }
    }

    if ( mesh.vertices.size() > kModel3doMaxMeshVertices
        || mesh.texVertices.size() > kModel3doMaxMeshTextureVertices
        || mesh.faces.size() > kModel3doMaxMeshFaces )
    {
        if ( outError ) *outError = "Mesh exceeds retail JK/MotS 3DO vertex/TV/face limits.";
        return false;
    }

    // Recompute faceNormals, vertexNormals, and bounding radius
    mesh.faceNormals.assign(mesh.faces.size(), TVector{});
    mesh.vertexNormals.assign(mesh.vertices.size(), TVector{});
    for ( std::size_t fi = 0; fi < mesh.faces.size(); ++fi )
    {
        const Model3doFace& f = mesh.faces[fi];
        if ( !faceIsPlanarAndConvex3do(mesh, f.vertices) )
        {
            if ( outError ) *outError = "Mesh face violated planarity, convexity, or <=24-corner guard.";
            return false;
        }
        TVector rawN = computeFaceNewell(mesh, f.vertices);
        for ( const std::int32_t vi : f.vertices )
        {
            mesh.vertexNormals[static_cast<std::size_t>(vi)] =
                mesh.vertexNormals[static_cast<std::size_t>(vi)] + rawN;
        }
        (void)rawN.Normalize();
        mesh.faceNormals[fi] = rawN;
    }
    for ( TVector& vn : mesh.vertexNormals )
    {
        if ( vn.Normalize() <= 1e-12 )
        {
            vn = { 0.0, 0.0, 1.0 };
        }
    }

    double maxR = 0.0;
    for ( const Model3doVertex& v : mesh.vertices )
    {
        maxR = std::max(maxR, std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z));
    }
    mesh.radius = maxR;
    mesh.authoredRadius = maxR;
    return true;
}

void refreshModelRadius(Model3do& model) noexcept
{
    double r = 0.0;
    for ( const Model3doMesh& m : model.meshes )
    {
        r = std::max(r, m.radius);
    }
    model.radius = r;
    model.authoredModelRadius = r;
}

std::int32_t ensureModelMaterial(Model3do& model, const std::string& matName)
{
    const std::string resolved = matName.empty() ? "stone.mat" : matName;
    for ( std::size_t i = 0; i < model.materials.size(); ++i )
    {
        if ( model.materials[i] == resolved )
        {
            return static_cast<std::int32_t>(i);
        }
    }
    model.materials.push_back(resolved);
    return static_cast<std::int32_t>(model.materials.size() - 1u);
}

Model3doMesh buildPrimitiveMeshForLod(
    const PrimitiveMesh3doOptions& options,
    const std::int32_t matIdx,
    const std::int32_t radialSegs,
    const std::int32_t latRings)
{
    Model3doMesh mesh{};
    mesh.name = options.meshName.empty() ? "primitive" : options.meshName;
    mesh.geo = 4;
    mesh.light = 3;
    mesh.tex = 1;

    const double hx = 0.5 * options.extents.x;
    const double hy = 0.5 * options.extents.y;
    const double hz = 0.5 * options.extents.z;
    const TVector ctr = options.center;

    const auto addVert = [&](const double x, const double y, const double z) -> std::int32_t
    {
        Model3doVertex v{};
        v.x = ctr.x + x;
        v.y = ctr.y + y;
        v.z = ctr.z + z;
        v.color = ColorWhite;
        mesh.vertices.push_back(v);
        return static_cast<std::int32_t>(mesh.vertices.size() - 1u);
    };

    const auto addOutwardFace = [&](std::vector<std::int32_t> verts)
    {
        TVector n = computeFaceNewell(mesh, verts);
        const TVector p0 = posOf(mesh.vertices[static_cast<std::size_t>(verts.front())]);
        if ( n.Dot(p0 - ctr) < 0.0 )
        {
            std::reverse(verts.begin(), verts.end());
        }
        Model3doFace f{};
        f.material = matIdx;
        f.geo = 4;
        f.light = 3;
        f.tex = 1;
        f.extraLight = ColorWhite;
        f.vertices = std::move(verts);
        assignPlanarFaceUvs(mesh, f);
        mesh.faces.push_back(std::move(f));
    };

    switch ( options.kind )
    {
        case PrimitiveMesh3doKind::Box:
        {
            const std::int32_t v000 = addVert(-hx, -hy, -hz);
            const std::int32_t v100 = addVert(+hx, -hy, -hz);
            const std::int32_t v110 = addVert(+hx, +hy, -hz);
            const std::int32_t v010 = addVert(-hx, +hy, -hz);
            const std::int32_t v001 = addVert(-hx, -hy, +hz);
            const std::int32_t v101 = addVert(+hx, -hy, +hz);
            const std::int32_t v111 = addVert(+hx, +hy, +hz);
            const std::int32_t v011 = addVert(-hx, +hy, +hz);

            addOutwardFace({ v000, v010, v110, v100 }); // bottom -Z
            addOutwardFace({ v001, v101, v111, v011 }); // top +Z
            addOutwardFace({ v000, v100, v101, v001 }); // front -Y
            addOutwardFace({ v100, v110, v111, v101 }); // right +X
            addOutwardFace({ v110, v010, v011, v111 }); // back +Y
            addOutwardFace({ v010, v000, v001, v011 }); // left -X
            break;
        }
        case PrimitiveMesh3doKind::Pyramid:
        {
            const std::int32_t b0 = addVert(-hx, -hy, -hz);
            const std::int32_t b1 = addVert(+hx, -hy, -hz);
            const std::int32_t b2 = addVert(+hx, +hy, -hz);
            const std::int32_t b3 = addVert(-hx, +hy, -hz);
            const std::int32_t apex = addVert(0.0, 0.0, +hz);

            addOutwardFace({ b0, b3, b2, b1 });
            addOutwardFace({ b0, b1, apex });
            addOutwardFace({ b1, b2, apex });
            addOutwardFace({ b2, b3, apex });
            addOutwardFace({ b3, b0, apex });
            break;
        }
        case PrimitiveMesh3doKind::Cylinder:
        {
            const std::int32_t S = std::clamp<std::int32_t>(radialSegs, 3, 24);
            std::vector<std::int32_t> bot(static_cast<std::size_t>(S));
            std::vector<std::int32_t> top(static_cast<std::size_t>(S));
            for ( std::int32_t i = 0; i < S; ++i )
            {
                const double ang = (2.0 * kPi * static_cast<double>(i)) / static_cast<double>(S);
                const double x = hx * std::cos(ang);
                const double y = hy * std::sin(ang);
                bot[static_cast<std::size_t>(i)] = addVert(x, y, -hz);
                top[static_cast<std::size_t>(i)] = addVert(x, y, +hz);
            }
            addOutwardFace(bot);
            addOutwardFace(top);
            for ( std::int32_t i = 0; i < S; ++i )
            {
                const std::size_t inext = static_cast<std::size_t>((i + 1) % S);
                addOutwardFace({
                    bot[static_cast<std::size_t>(i)],
                    bot[inext],
                    top[inext],
                    top[static_cast<std::size_t>(i)],
                });
            }
            break;
        }
        case PrimitiveMesh3doKind::Sphere:
        {
            const std::int32_t S = std::clamp<std::int32_t>(radialSegs, 4, 24);
            const std::int32_t R = std::clamp<std::int32_t>(latRings, 3, 16);
            const std::int32_t southPole = addVert(0.0, 0.0, -hz);
            std::vector<std::vector<std::int32_t>> rings{};
            for ( std::int32_t r = 1; r < R; ++r )
            {
                const double phi = -0.5 * kPi + (kPi * static_cast<double>(r)) / static_cast<double>(R);
                const double z = hz * std::sin(phi);
                const double cPhi = std::cos(phi);
                std::vector<std::int32_t> ring(static_cast<std::size_t>(S));
                for ( std::int32_t s = 0; s < S; ++s )
                {
                    const double theta = (2.0 * kPi * static_cast<double>(s)) / static_cast<double>(S);
                    ring[static_cast<std::size_t>(s)] = addVert(hx * cPhi * std::cos(theta), hy * cPhi * std::sin(theta), z);
                }
                rings.push_back(std::move(ring));
            }
            const std::int32_t northPole = addVert(0.0, 0.0, +hz);

            for ( std::int32_t s = 0; s < S; ++s )
            {
                const std::size_t sNext = static_cast<std::size_t>((s + 1) % S);
                addOutwardFace({ southPole, rings.front()[sNext], rings.front()[static_cast<std::size_t>(s)] });
                addOutwardFace({ rings.back()[static_cast<std::size_t>(s)], rings.back()[sNext], northPole });
            }
            for ( std::size_t r = 0; r + 1u < rings.size(); ++r )
            {
                for ( std::int32_t s = 0; s < S; ++s )
                {
                    const std::size_t sNext = static_cast<std::size_t>((s + 1) % S);
                    addOutwardFace({
                        rings[r][static_cast<std::size_t>(s)],
                        rings[r][sNext],
                        rings[r + 1u][sNext],
                        rings[r + 1u][static_cast<std::size_t>(s)],
                    });
                }
            }
            break;
        }
    }

    (void)compactAndRefreshMesh(mesh);
    return mesh;
}

// Removes a vertex `v` when every face referencing `v` has >= 4 corners and `v` is
// strictly collinear along its incident edges (with affine UV).
bool tryStripCollinearVertexEverywhere(Model3doMesh& mesh, const std::int32_t v, const double tol = 1e-4)
{
    std::vector<std::pair<std::size_t, std::size_t>> occurrences{};
    for ( std::size_t fi = 0; fi < mesh.faces.size(); ++fi )
    {
        const Model3doFace& f = mesh.faces[fi];
        for ( std::size_t ci = 0; ci < f.vertices.size(); ++ci )
        {
            if ( f.vertices[ci] == v )
            {
                if ( f.vertices.size() <= 3u )
                {
                    return false;
                }
                const std::size_t m = f.vertices.size();
                const TVector pPrev = posOf(mesh.vertices[static_cast<std::size_t>(f.vertices[(ci + m - 1u) % m])]);
                const TVector pCurr = posOf(mesh.vertices[static_cast<std::size_t>(v)]);
                const TVector pNext = posOf(mesh.vertices[static_cast<std::size_t>(f.vertices[(ci + 1u) % m])]);
                const TVector chord = pNext - pPrev;
                const double chordLen = chord.Length();
                if ( chordLen <= 1e-7 )
                {
                    return false;
                }
                const double perpDist = (pCurr - pPrev).Cross(chord).Length() / chordLen;
                const double proj = (pCurr - pPrev).Dot(chord) / (chordLen * chordLen);
                if ( perpDist > tol || proj <= 0.0 || proj >= 1.0 )
                {
                    return false;
                }
                occurrences.push_back({ fi, ci });
                break;
            }
        }
    }

    if ( occurrences.empty() )
    {
        return false;
    }

    for ( const auto& [fi, ci] : occurrences )
    {
        Model3doFace& f = mesh.faces[fi];
        f.vertices.erase(f.vertices.begin() + static_cast<std::ptrdiff_t>(ci));
        if ( ci < f.texVertices.size() )
        {
            f.texVertices.erase(f.texVertices.begin() + static_cast<std::ptrdiff_t>(ci));
        }
    }
    return true;
}

} // namespace

PrimitiveMesh3doResult appendPrimitiveMesh3do(
    Model3do& model,
    const PrimitiveMesh3doOptions& options)
{
    PrimitiveMesh3doResult out{};
    if ( !std::isfinite(options.extents.x) || !std::isfinite(options.extents.y) || !std::isfinite(options.extents.z)
        || !(options.extents.x > 1e-4) || !(options.extents.y > 1e-4) || !(options.extents.z > 1e-4)
        || !std::isfinite(options.center.x) || !std::isfinite(options.center.y) || !std::isfinite(options.center.z)
        || options.radialSegments < 3 || options.radialSegments > 24
        || options.latitudeRings < 3 || options.latitudeRings > 16
        || options.lodCount < 1 || options.lodCount > 3 )
    {
        out.error = "Invalid 3DO primitive options or LOD count outside [1, 3].";
        return out;
    }

    Model3do base = model;
    if ( base.version != 2.1 && base.version != 2.3 )
    {
        base.version = 2.3;
    }
    base.hierarchyTransformsApplied = false;
    base.geosetCount = 1;
    const std::int32_t matIdx = ensureModelMaterial(base, options.materialName);

    std::vector<Model3do> lodModels{};
    lodModels.reserve(static_cast<std::size_t>(options.lodCount));

    for ( std::int32_t lod = 0; lod < options.lodCount; ++lod )
    {
        const std::int32_t rSeg = (lod == 0)
            ? options.radialSegments
            : ((lod == 1) ? std::max(4, (options.radialSegments * 2) / 3) : std::max(3, options.radialSegments / 2));
        const std::int32_t lRing = (lod == 0)
            ? options.latitudeRings
            : ((lod == 1) ? std::max(3, (options.latitudeRings * 2) / 3) : std::max(3, options.latitudeRings / 2));

        Model3do lodModel = base;
        Model3doMesh mesh = buildPrimitiveMeshForLod(options, matIdx, rSeg, lRing);
        lodModel.meshes.push_back(std::move(mesh));
        const std::int32_t newMeshIdx = static_cast<std::int32_t>(lodModel.meshes.size() - 1u);

        Model3doNode node{};
        node.id = static_cast<std::int32_t>(lodModel.nodes.size());
        node.type = 1;
        node.mesh = newMeshIdx;
        node.parent = lodModel.nodes.empty() ? -1 : 0;
        node.name = options.meshName.empty()
            ? ("mesh_" + std::to_string(newMeshIdx))
            : options.meshName;
        lodModel.nodes.push_back(std::move(node));
        refreshModelRadius(lodModel);

        lodModels.push_back(std::move(lodModel));
    }

    try
    {
        if ( options.lodCount == 1 )
        {
            out.serialized3doText = saveTo3DO(lodModels.front());
        }
        else if ( lodModels.front().meshes.size() == 1u )
        {
            out.serialized3doText = assembleStaticModelLods(lodModels);
        }
        else
        {
            out.serialized3doText = saveTo3DO(lodModels.front());
        }
    }
    catch ( const std::exception& ex )
    {
        out.error = ex.what();
        return out;
    }

    model = lodModels.front();
    out.appendedMeshIndex = static_cast<std::int32_t>(model.meshes.size() - 1u);
    out.appendedNodeIndex = static_cast<std::int32_t>(model.nodes.size() - 1u);
    out.lodModels = std::move(lodModels);
    out.ok = true;
    return out;
}

ModelBuilderOpResult cleaveModel3doFacesByPlane(
    Model3do& model,
    const std::int32_t meshIndex,
    const std::span<const std::int32_t> faceIndices,
    const TVector& planeNormal,
    const TVector& planePoint)
{
    ModelBuilderOpResult out{};
    if ( meshIndex < 0 || static_cast<std::size_t>(meshIndex) >= model.meshes.size() )
    {
        out.error = "meshIndex is out of range.";
        return out;
    }
    TVector nrm = planeNormal;
    if ( !std::isfinite(nrm.x) || !std::isfinite(nrm.y) || !std::isfinite(nrm.z)
        || nrm.Normalize() <= 1e-9
        || !std::isfinite(planePoint.x) || !std::isfinite(planePoint.y) || !std::isfinite(planePoint.z) )
    {
        out.error = "Invalid cleave plane normal or point.";
        return out;
    }

    Model3do candidate = model;
    Model3doMesh& mesh = candidate.meshes[static_cast<std::size_t>(meshIndex)];
    out.facesBefore = mesh.faces.size();
    const std::size_t vertsBefore = mesh.vertices.size();

    std::set<std::size_t> selected{};
    if ( faceIndices.empty() )
    {
        for ( std::size_t i = 0; i < mesh.faces.size(); ++i ) selected.insert(i);
    }
    else
    {
        for ( const std::int32_t fi : faceIndices )
        {
            if ( fi < 0 || static_cast<std::size_t>(fi) >= mesh.faces.size() )
            {
                out.error = "faceIndices contains out-of-range face index.";
                return out;
            }
            selected.insert(static_cast<std::size_t>(fi));
        }
    }

    constexpr double kCutEps = 1e-6;
    std::vector<double> signedDist(mesh.vertices.size(), 0.0);
    for ( std::size_t i = 0; i < mesh.vertices.size(); ++i )
    {
        signedDist[i] = (posOf(mesh.vertices[i]) - planePoint).Dot(nrm);
    }

    // Create ONE shared split vertex in `mesh.vertices` per undirected edge crossed on any selected face!
    struct EdgeSplitInfo
    {
        std::int32_t sharedVertex{};
        double tFromLoToHi{};
    };
    std::map<std::pair<std::int32_t, std::int32_t>, EdgeSplitInfo> splitEdges{};

    for ( const std::size_t fi : selected )
    {
        const Model3doFace& f = mesh.faces[fi];
        const std::size_t m = f.vertices.size();
        for ( std::size_t c = 0; c < m; ++c )
        {
            const std::int32_t u = f.vertices[c];
            const std::int32_t v = f.vertices[(c + 1u) % m];
            const std::int32_t lo = std::min(u, v);
            const std::int32_t hi = std::max(u, v);
            const double dLo = signedDist[static_cast<std::size_t>(lo)];
            const double dHi = signedDist[static_cast<std::size_t>(hi)];
            if ( (dLo < -kCutEps && dHi > kCutEps) || (dLo > kCutEps && dHi < -kCutEps) )
            {
                const auto key = std::make_pair(lo, hi);
                if ( !splitEdges.contains(key) )
                {
                    const double t = std::clamp(dLo / (dLo - dHi), 0.0, 1.0);
                    const Model3doVertex& vLo = mesh.vertices[static_cast<std::size_t>(lo)];
                    const Model3doVertex& vHi = mesh.vertices[static_cast<std::size_t>(hi)];
                    Model3doVertex mid{};
                    mid.x = vLo.x + (vHi.x - vLo.x) * t;
                    mid.y = vLo.y + (vHi.y - vLo.y) * t;
                    mid.z = vLo.z + (vHi.z - vLo.z) * t;
                    mid.color = {
                        static_cast<float>(vLo.color.r + (vHi.color.r - vLo.color.r) * t),
                        static_cast<float>(vLo.color.g + (vHi.color.g - vLo.color.g) * t),
                        static_cast<float>(vLo.color.b + (vHi.color.b - vLo.color.b) * t),
                        static_cast<float>(vLo.color.a + (vHi.color.a - vLo.color.a) * t),
                    };
                    mesh.vertices.push_back(mid);
                    signedDist.push_back(0.0);
                    splitEdges.emplace(key, EdgeSplitInfo{ static_cast<std::int32_t>(mesh.vertices.size() - 1u), t });
                }
            }
        }
    }

    if ( splitEdges.empty() )
    {
        out.error = "Cleave plane does not split any selected 3DO face.";
        return out;
    }

    const auto interpTvOnEdge = [&](const std::int32_t u,
                                    const std::int32_t v,
                                    const std::int32_t tvU,
                                    const std::int32_t tvV,
                                    const EdgeSplitInfo& sp) -> std::int32_t
    {
        const double t = (u < v) ? sp.tFromLoToHi : (1.0 - sp.tFromLoToHi);
        const auto& a = mesh.texVertices[static_cast<std::size_t>(tvU)];
        const auto& b = mesh.texVertices[static_cast<std::size_t>(tvV)];
        const float iu = static_cast<float>(static_cast<double>(a.u) + (static_cast<double>(b.u) - a.u) * t);
        const float iv = static_cast<float>(static_cast<double>(a.v) + (static_cast<double>(b.v) - a.v) * t);
        return addOrReuseTexVertex(mesh, iu, iv);
    };

    std::vector<Model3doFace> rebuiltFaces{};
    rebuiltFaces.reserve(mesh.faces.size() + selected.size());
    std::size_t splitFaceCount = 0;

    for ( std::size_t fi = 0; fi < mesh.faces.size(); ++fi )
    {
        const Model3doFace& orig = mesh.faces[fi];
        const std::size_t m = orig.vertices.size();

        // First insert any shared split vertices along edges of `orig` (selected OR unselected neighbor -> ZERO CRACKS!)
        std::vector<std::int32_t> augVerts{};
        std::vector<std::int32_t> augTvs{};
        augVerts.reserve(m + 2u);
        augTvs.reserve(m + 2u);
        for ( std::size_t c = 0; c < m; ++c )
        {
            const std::int32_t u = orig.vertices[c];
            const std::int32_t v = orig.vertices[(c + 1u) % m];
            const std::int32_t tvU = (c < orig.texVertices.size()) ? orig.texVertices[c] : 0;
            const std::int32_t tvV = ((c + 1u) % m < orig.texVertices.size()) ? orig.texVertices[(c + 1u) % m] : 0;
            augVerts.push_back(u);
            augTvs.push_back(tvU);

            const auto it = splitEdges.find(std::minmax(u, v));
            if ( it != splitEdges.end() )
            {
                augVerts.push_back(it->second.sharedVertex);
                augTvs.push_back(interpTvOnEdge(u, v, tvU, tvV, it->second));
            }
        }

        if ( !selected.contains(fi) )
        {
            Model3doFace updated = orig;
            updated.vertices = std::move(augVerts);
            updated.texVertices = std::move(augTvs);
            rebuiltFaces.push_back(std::move(updated));
            continue;
        }

        // Check if `augVerts` actually has vertices strictly on both sides of the plane
        bool hasPos = false;
        bool hasNeg = false;
        for ( const std::int32_t vi : augVerts )
        {
            const double d = signedDist[static_cast<std::size_t>(vi)];
            if ( d > kCutEps ) hasPos = true;
            if ( d < -kCutEps ) hasNeg = true;
        }
        if ( !(hasPos && hasNeg) )
        {
            Model3doFace updated = orig;
            updated.vertices = std::move(augVerts);
            updated.texVertices = std::move(augTvs);
            rebuiltFaces.push_back(std::move(updated));
            continue;
        }

        Model3doFace posFace = orig;
        posFace.vertices.clear();
        posFace.texVertices.clear();
        Model3doFace negFace = orig;
        negFace.vertices.clear();
        negFace.texVertices.clear();

        for ( std::size_t c = 0; c < augVerts.size(); ++c )
        {
            const std::int32_t vi = augVerts[c];
            const std::int32_t tvi = augTvs[c];
            const double d = signedDist[static_cast<std::size_t>(vi)];
            if ( d >= -kCutEps )
            {
                posFace.vertices.push_back(vi);
                posFace.texVertices.push_back(tvi);
            }
            if ( d <= kCutEps )
            {
                negFace.vertices.push_back(vi);
                negFace.texVertices.push_back(tvi);
            }
        }

        out.affectedFaces.push_back(static_cast<std::int32_t>(rebuiltFaces.size()));
        rebuiltFaces.push_back(std::move(posFace));
        out.affectedFaces.push_back(static_cast<std::int32_t>(rebuiltFaces.size()));
        rebuiltFaces.push_back(std::move(negFace));
        ++splitFaceCount;
    }

    if ( splitFaceCount == 0u )
    {
        out.error = "No selected 3DO faces were split by the plane.";
        return out;
    }

    mesh.faces = std::move(rebuiltFaces);
    if ( !compactAndRefreshMesh(mesh, &out.error) )
    {
        return out;
    }
    refreshModelRadius(candidate);

    out.facesAfter = mesh.faces.size();
    out.verticesAdded = (mesh.vertices.size() >= vertsBefore) ? (mesh.vertices.size() - vertsBefore) : 0u;
    model = std::move(candidate);
    out.ok = true;
    return out;
}

ModelBuilderOpResult extrudeModel3doFaces(
    Model3do& model,
    const std::int32_t meshIndex,
    const std::span<const std::int32_t> faceIndices,
    const double distance,
    const double inset)
{
    ModelBuilderOpResult out{};
    if ( meshIndex < 0 || static_cast<std::size_t>(meshIndex) >= model.meshes.size()
        || faceIndices.empty()
        || !std::isfinite(distance) || std::abs(distance) <= 1e-6
        || !std::isfinite(inset) || inset < 0.0 || inset >= 0.95 )
    {
        out.error = "Invalid meshIndex, empty face selection, zero extrude distance, or invalid inset.";
        return out;
    }

    Model3do candidate = model;
    Model3doMesh& mesh = candidate.meshes[static_cast<std::size_t>(meshIndex)];
    out.facesBefore = mesh.faces.size();
    const std::size_t vertsBefore = mesh.vertices.size();

    std::set<std::size_t> selected{};
    for ( const std::int32_t fi : faceIndices )
    {
        if ( fi < 0 || static_cast<std::size_t>(fi) >= mesh.faces.size() )
        {
            out.error = "Extrude faceIndices contains out-of-range face index.";
            return out;
        }
        selected.insert(static_cast<std::size_t>(fi));
    }

    // Compute area-weighted outward extrusion direction of selected faces
    TVector accumNormal{};
    std::set<std::int32_t> selectedVertSet{};
    std::set<std::pair<std::int32_t, std::int32_t>> selectedHalfEdges{};
    for ( const std::size_t fi : selected )
    {
        const Model3doFace& f = mesh.faces[fi];
        accumNormal = accumNormal + computeFaceNewell(mesh, f.vertices);
        for ( std::size_t c = 0; c < f.vertices.size(); ++c )
        {
            const std::int32_t u = f.vertices[c];
            const std::int32_t v = f.vertices[(c + 1u) % f.vertices.size()];
            selectedVertSet.insert(u);
            selectedHalfEdges.insert({ u, v });
        }
    }
    if ( accumNormal.Normalize() <= 1e-9 )
    {
        out.error = "Selected faces have zero net normal for extrusion.";
        return out;
    }

    TVector regionCenter{};
    for ( const std::int32_t vi : selectedVertSet )
    {
        regionCenter = regionCenter + posOf(mesh.vertices[static_cast<std::size_t>(vi)]);
    }
    regionCenter = regionCenter * (1.0 / static_cast<double>(selectedVertSet.size()));

    // Allocate extruded cap vertex for each vertex in selectedVertSet
    std::map<std::int32_t, std::int32_t> capVertMap{};
    for ( const std::int32_t vi : selectedVertSet )
    {
        const Model3doVertex& src = mesh.vertices[static_cast<std::size_t>(vi)];
        const TVector basePos = posOf(src);
        const TVector insetPos = basePos + (regionCenter - basePos) * inset;
        const TVector extPos = insetPos + accumNormal * distance;
        Model3doVertex extV = src;
        extV.x = extPos.x;
        extV.y = extPos.y;
        extV.z = extPos.z;
        mesh.vertices.push_back(extV);
        capVertMap[vi] = static_cast<std::int32_t>(mesh.vertices.size() - 1u);
    }

    // Collect boundary half-edges `(u -> v)` whose reverse `(v -> u)` is NOT in `selectedHalfEdges`
    struct BoundaryEdge
    {
        std::int32_t u{};
        std::int32_t v{};
        Model3doFace donor{};
    };
    std::vector<BoundaryEdge> boundaryEdges{};
    for ( const std::size_t fi : selected )
    {
        const Model3doFace& f = mesh.faces[fi];
        for ( std::size_t c = 0; c < f.vertices.size(); ++c )
        {
            const std::int32_t u = f.vertices[c];
            const std::int32_t v = f.vertices[(c + 1u) % f.vertices.size()];
            if ( !selectedHalfEdges.contains({ v, u }) )
            {
                boundaryEdges.push_back({ u, v, f });
            }
        }
    }

    // Move selected faces onto `capVertMap`
    for ( const std::size_t fi : selected )
    {
        Model3doFace& f = mesh.faces[fi];
        for ( std::int32_t& vi : f.vertices )
        {
            vi = capVertMap[vi];
        }
        assignPlanarFaceUvs(mesh, f);
        out.affectedFaces.push_back(static_cast<std::int32_t>(fi));
    }

    // Append outward-wound side wall quads `(u, v, cap[v], cap[u])` along boundary loop
    // Note: when `distance < 0` (inward extrusion), `(u, v, cap[v], cap[u])` naturally points inward into the recess!
    for ( const BoundaryEdge& be : boundaryEdges )
    {
        Model3doFace side = be.donor;
        side.vertices = { be.u, be.v, capVertMap[be.v], capVertMap[be.u] };
        assignPlanarFaceUvs(mesh, side);
        out.affectedFaces.push_back(static_cast<std::int32_t>(mesh.faces.size()));
        mesh.faces.push_back(std::move(side));
    }

    if ( !compactAndRefreshMesh(mesh, &out.error) )
    {
        return out;
    }
    refreshModelRadius(candidate);

    out.facesAfter = mesh.faces.size();
    out.verticesAdded = (mesh.vertices.size() >= vertsBefore) ? (mesh.vertices.size() - vertsBefore) : 0u;
    model = std::move(candidate);
    out.ok = true;
    return out;
}

ModelBuilderOpResult dissolveModel3doEdgeOrVertex(
    Model3do& model,
    const std::int32_t meshIndex,
    const ModelDissolveTarget& target)
{
    ModelBuilderOpResult out{};
    if ( meshIndex < 0 || static_cast<std::size_t>(meshIndex) >= model.meshes.size()
        || target.firstVertex < 0 )
    {
        out.error = "Invalid meshIndex or dissolve vertex index.";
        return out;
    }

    Model3do candidate = model;
    Model3doMesh& mesh = candidate.meshes[static_cast<std::size_t>(meshIndex)];
    out.facesBefore = mesh.faces.size();

    if ( static_cast<std::size_t>(target.firstVertex) >= mesh.vertices.size()
        || (target.secondVertex >= 0 && static_cast<std::size_t>(target.secondVertex) >= mesh.vertices.size())
        || target.firstVertex == target.secondVertex )
    {
        out.error = "Dissolve target vertex index is out of range or identical.";
        return out;
    }

    if ( target.secondVertex >= 0 )
    {
        // EDGE DISSOLVE: merge the two faces sharing undirected edge `{u, v}`
        const std::int32_t u = target.firstVertex;
        const std::int32_t v = target.secondVertex;

        std::optional<std::pair<std::size_t, std::size_t>> f1Hit{};
        std::optional<std::pair<std::size_t, std::size_t>> f2Hit{};
        for ( std::size_t fi = 0; fi < mesh.faces.size(); ++fi )
        {
            const Model3doFace& f = mesh.faces[fi];
            const std::size_t m = f.vertices.size();
            for ( std::size_t c = 0; c < m; ++c )
            {
                const std::int32_t a = f.vertices[c];
                const std::int32_t b = f.vertices[(c + 1u) % m];
                if ( a == u && b == v && !f1Hit.has_value() )
                {
                    f1Hit = { fi, c };
                }
                else if ( a == v && b == u && !f2Hit.has_value() )
                {
                    f2Hit = { fi, c };
                }
            }
        }

        if ( !f1Hit.has_value() || !f2Hit.has_value() || f1Hit->first == f2Hit->first )
        {
            out.error = "Target edge is not shared by two opposite-wound faces.";
            return out;
        }

        const std::size_t f1Idx = f1Hit->first;
        const std::size_t e1 = f1Hit->second;
        const std::size_t f2Idx = f2Hit->first;
        const std::size_t e2 = f2Hit->second;
        const Model3doFace& f1 = mesh.faces[f1Idx];
        const Model3doFace& f2 = mesh.faces[f2Idx];

        // Splice loops: walk f1 from (e1 + 1) -> e1 (excluding edge u->v, starting at v and ending at u),
        // wait: f1[e1] = u, f1[e1+1] = v; f2[e2] = v, f2[e2+1] = u.
        // Merged boundary: f1[(e1+1) .. e1] combined with f2[(e2+2) .. e2-1]!
        std::vector<std::int32_t> mergedVerts{};
        const std::size_t m1 = f1.vertices.size();
        const std::size_t m2 = f2.vertices.size();
        for ( std::size_t step = 1u; step < m1; ++step )
        {
            mergedVerts.push_back(f1.vertices[(e1 + step) % m1]); // starts at v, ends before u
        }
        for ( std::size_t step = 1u; step < m2; ++step )
        {
            mergedVerts.push_back(f2.vertices[(e2 + step) % m2]); // starts at u, ends before v
        }

        if ( !faceIsPlanarAndConvex3do(mesh, mergedVerts, target.planarityTolerance) )
        {
            out.error = "Dissolving edge violates strict planarity, convexity, or <=24-corner guard.";
            return out;
        }

        Model3doFace merged = f1;
        merged.vertices = std::move(mergedVerts);
        assignPlanarFaceUvs(mesh, merged);

        const std::size_t keepIdx = std::min(f1Idx, f2Idx);
        const std::size_t dropIdx = std::max(f1Idx, f2Idx);
        mesh.faces[keepIdx] = std::move(merged);
        mesh.faces.erase(mesh.faces.begin() + static_cast<std::ptrdiff_t>(dropIdx));

        // Clean up u and/or v if dissolving the interior cleave edge left them as redundant collinear edge splits!
        (void)tryStripCollinearVertexEverywhere(mesh, u, target.collinearTolerance);
        (void)tryStripCollinearVertexEverywhere(mesh, v, target.collinearTolerance);
        out.affectedFaces.push_back(static_cast<std::int32_t>(keepIdx));
    }
    else
    {
        // VERTEX DISSOLVE: either strip a collinear edge vertex, or dissolve an interior coplanar fan vertex!
        const std::int32_t v = target.firstVertex;
        if ( !tryStripCollinearVertexEverywhere(mesh, v, target.collinearTolerance) )
        {
            // Try coplanar interior fan dissolve around `v`
            std::vector<std::size_t> fanFaces{};
            for ( std::size_t fi = 0; fi < mesh.faces.size(); ++fi )
            {
                const auto& fv = mesh.faces[fi].vertices;
                if ( std::find(fv.begin(), fv.end(), v) != fv.end() )
                {
                    fanFaces.push_back(fi);
                }
            }
            if ( fanFaces.size() < 3u )
            {
                out.error = "Target vertex is neither collinear on its edges nor an interior >=3-face fan.";
                return out;
            }

            // Collect directed outer boundary half-edges of the fan (excluding spokes touching `v`)
            std::map<std::int32_t, std::int32_t> nextOuter{};
            for ( const std::size_t fi : fanFaces )
            {
                const auto& fv = mesh.faces[fi].vertices;
                const std::size_t m = fv.size();
                for ( std::size_t c = 0; c < m; ++c )
                {
                    const std::int32_t a = fv[c];
                    const std::int32_t b = fv[(c + 1u) % m];
                    if ( a == v || b == v ) continue;
                    if ( nextOuter.contains(a) )
                    {
                        out.error = "Fan around vertex does not form a simple manifold boundary loop.";
                        return out;
                    }
                    nextOuter[a] = b;
                }
            }
            if ( nextOuter.size() < 3u || nextOuter.size() > kModel3doMaxFaceVertices )
            {
                out.error = "Dissolved fan boundary violates [3, 24] corner guard.";
                return out;
            }

            std::vector<std::int32_t> ring{};
            std::int32_t cur = nextOuter.begin()->first;
            while ( ring.size() < nextOuter.size() )
            {
                ring.push_back(cur);
                const auto it = nextOuter.find(cur);
                if ( it == nextOuter.end() )
                {
                    out.error = "Fan outer ring is open (boundary vertex cannot fan-dissolve).";
                    return out;
                }
                cur = it->second;
            }
            if ( cur != ring.front() || !faceIsPlanarAndConvex3do(mesh, ring, target.planarityTolerance) )
            {
                out.error = "Dissolving fan vertex violates planarity, convexity, or <=24-corner guard.";
                return out;
            }

            Model3doFace merged = mesh.faces[fanFaces.front()];
            merged.vertices = std::move(ring);
            assignPlanarFaceUvs(mesh, merged);

            mesh.faces[fanFaces.front()] = std::move(merged);
            for ( auto it = fanFaces.rbegin(); it + 1 != fanFaces.rend(); ++it )
            {
                mesh.faces.erase(mesh.faces.begin() + static_cast<std::ptrdiff_t>(*it));
            }
            out.affectedFaces.push_back(static_cast<std::int32_t>(fanFaces.front()));
        }
    }

    if ( !compactAndRefreshMesh(mesh, &out.error) )
    {
        return out;
    }
    refreshModelRadius(candidate);

    out.facesAfter = mesh.faces.size();
    model = std::move(candidate);
    out.ok = true;
    return out;
}

ModelBuilderOpResult mirrorModel3doMeshes(
    Model3do& model,
    const MirrorAxis3do axis,
    const std::span<const std::int32_t> meshIndices)
{
    ModelBuilderOpResult out{};
    if ( model.meshes.empty() )
    {
        out.error = "Model has no meshes to mirror.";
        return out;
    }

    Model3do candidate = model;
    std::vector<std::size_t> targets{};
    if ( meshIndices.empty() )
    {
        for ( std::size_t i = 0; i < candidate.meshes.size(); ++i ) targets.push_back(i);
    }
    else
    {
        std::set<std::size_t> seen{};
        for ( const std::int32_t mi : meshIndices )
        {
            if ( mi < 0 || static_cast<std::size_t>(mi) >= candidate.meshes.size() )
            {
                out.error = "meshIndices contains out-of-range mesh index.";
                return out;
            }
            if ( seen.insert(static_cast<std::size_t>(mi)).second )
            {
                targets.push_back(static_cast<std::size_t>(mi));
            }
        }
    }

    // Compute combined AABB center across targeted meshes
    double minCoord = std::numeric_limits<double>::infinity();
    double maxCoord = -std::numeric_limits<double>::infinity();
    const auto getComp = [axis](const Model3doVertex& v) -> double
    {
        return (axis == MirrorAxis3do::X) ? v.x : ((axis == MirrorAxis3do::Y) ? v.y : v.z);
    };
    const auto setComp = [axis](Model3doVertex& v, const double val)
    {
        if ( axis == MirrorAxis3do::X ) v.x = val;
        else if ( axis == MirrorAxis3do::Y ) v.y = val;
        else v.z = val;
    };

    for ( const std::size_t mi : targets )
    {
        for ( const Model3doVertex& v : candidate.meshes[mi].vertices )
        {
            const double c = getComp(v);
            minCoord = std::min(minCoord, c);
            maxCoord = std::max(maxCoord, c);
        }
    }
    if ( !std::isfinite(minCoord) || !std::isfinite(maxCoord) )
    {
        out.error = "Selected meshes contain no valid vertices.";
        return out;
    }
    const double mirrorCenter = 0.5 * (minCoord + maxCoord);

    for ( const std::size_t mi : targets )
    {
        Model3doMesh& mesh = candidate.meshes[mi];
        out.facesBefore += mesh.faces.size();

        for ( Model3doVertex& v : mesh.vertices )
        {
            setComp(v, 2.0 * mirrorCenter - getComp(v));
        }

        // Reverse polygon winding (and aligned texVertices) on EVERY face so Newell normals stay strictly outward!
        for ( std::size_t fi = 0; fi < mesh.faces.size(); ++fi )
        {
            Model3doFace& f = mesh.faces[fi];
            std::reverse(f.vertices.begin(), f.vertices.end());
            if ( f.texVertices.size() == f.vertices.size() )
            {
                std::reverse(f.texVertices.begin(), f.texVertices.end());
            }
            out.affectedFaces.push_back(static_cast<std::int32_t>(fi));
        }

        if ( !compactAndRefreshMesh(mesh, &out.error) )
        {
            return out;
        }
        out.facesAfter += mesh.faces.size();
    }

    refreshModelRadius(candidate);
    model = std::move(candidate);
    out.ok = true;
    return out;
}

} // namespace sed::assets
