#include "sed/assets/model_topology_tools.hpp"

#include "sed/text.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <numbers>
#include <set>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace sed::assets
{
namespace
{

TVector faceNewellUnit(const Model3doMesh& mesh, const std::vector<std::int32_t>& verts) noexcept
{
    TVector n{};
    for ( std::size_t i = 0; i < verts.size(); ++i )
    {
        const auto& a = mesh.vertices[static_cast<std::size_t>(verts[i])];
        const auto& b = mesh.vertices[static_cast<std::size_t>(verts[(i + 1) % verts.size()])];
        n.x += (a.y - b.y) * (a.z + b.z);
        n.y += (a.z - b.z) * (a.x + b.x);
        n.z += (a.x - b.x) * (a.y + b.y);
    }
    const double len = n.Length();
    if ( len > 1e-12 )
    {
        n.x /= len;
        n.y /= len;
        n.z /= len;
    }
    return n;
}

bool quadIsStrictlyConvex(
    const Model3doMesh& mesh, const std::vector<std::int32_t>& q, const TVector& normal) noexcept
{
    if ( q.size() != 4 )
    {
        return false;
    }
    for ( std::size_t i = 0; i < 4; ++i )
    {
        const auto& a = mesh.vertices[static_cast<std::size_t>(q[i])];
        const auto& b = mesh.vertices[static_cast<std::size_t>(q[(i + 1) % 4])];
        const auto& c = mesh.vertices[static_cast<std::size_t>(q[(i + 2) % 4])];
        const TVector e1{ b.x - a.x, b.y - a.y, b.z - a.z };
        const TVector e2{ c.x - b.x, c.y - b.y, c.z - b.z };
        if ( e1.Cross(e2).Dot(normal) <= 1e-8 )
        {
            return false;
        }
    }
    return true;
}

bool uvClose(const Model3doMesh& mesh, const std::int32_t t0, const std::int32_t t1, const double tol) noexcept
{
    if ( t0 == t1 )
    {
        return true;
    }
    if ( t0 < 0 || t1 < 0
        || static_cast<std::size_t>(t0) >= mesh.texVertices.size()
        || static_cast<std::size_t>(t1) >= mesh.texVertices.size() )
    {
        return false;
    }
    const auto& a = mesh.texVertices[static_cast<std::size_t>(t0)];
    const auto& b = mesh.texVertices[static_cast<std::size_t>(t1)];
    return std::abs(static_cast<double>(a.u - b.u)) <= tol
        && std::abs(static_cast<double>(a.v - b.v)) <= tol;
}

bool colorsClose(const ColorF& a, const ColorF& b, const double tol) noexcept
{
    return std::abs(static_cast<double>(a.r - b.r)) <= tol
        && std::abs(static_cast<double>(a.g - b.g)) <= tol
        && std::abs(static_cast<double>(a.b - b.b)) <= tol
        && std::abs(static_cast<double>(a.a - b.a)) <= tol;
}

} // namespace

CoplanarDissolveResult dissolveCoplanarTriangles3do(
    Model3do& model,
    const CoplanarDissolveOptions& options)
{
    CoplanarDissolveResult out{};
    if ( !std::isfinite(options.maxNormalAngleDeg) || options.maxNormalAngleDeg < 0.0
        || options.maxNormalAngleDeg >= 90.0
        || !std::isfinite(options.planeTolerance) || options.planeTolerance < 0.0 )
    {
        out.error = "Invalid coplanar dissolve options.";
        return out;
    }

    const double cosMin = std::cos(options.maxNormalAngleDeg * std::numbers::pi / 180.0);
    Model3do candidate = model;

    for ( Model3doMesh& mesh : candidate.meshes )
    {
        out.facesBefore += mesh.faces.size();
        const std::size_t nFaces = mesh.faces.size();
        std::vector<TVector> normals(nFaces);
        for ( std::size_t i = 0; i < nFaces; ++i )
        {
            if ( mesh.faces[i].vertices.size() >= 3 )
            {
                normals[i] = faceNewellUnit(mesh, mesh.faces[i].vertices);
            }
        }

        // Map directed edge (u -> v) to triangle face index
        std::map<std::pair<std::int32_t, std::int32_t>, std::vector<std::size_t>> directedEdges{};
        for ( std::size_t f = 0; f < nFaces; ++f )
        {
            const Model3doFace& face = mesh.faces[f];
            if ( face.vertices.size() != 3 )
            {
                continue;
            }
            for ( std::size_t c = 0; c < 3; ++c )
            {
                directedEdges[{ face.vertices[c], face.vertices[(c + 1) % 3] }].push_back(f);
            }
        }

        std::vector<bool> consumed(nFaces, false);
        std::vector<Model3doFace> rebuilt{};
        rebuilt.reserve(nFaces);

        for ( std::size_t fA = 0; fA < nFaces; ++fA )
        {
            if ( consumed[fA] )
            {
                continue;
            }
            const Model3doFace& a = mesh.faces[fA];
            if ( a.vertices.size() != 3 || normals[fA].Length() < 0.5 )
            {
                rebuilt.push_back(a);
                consumed[fA] = true;
                continue;
            }

            bool merged = false;
            for ( std::size_t e = 0; e < 3 && !merged; ++e )
            {
                const std::int32_t u = a.vertices[e];
                const std::int32_t v = a.vertices[(e + 1) % 3];
                const std::int32_t wA = a.vertices[(e + 2) % 3];
                const auto oppIt = directedEdges.find({ v, u });
                if ( oppIt == directedEdges.end() )
                {
                    continue;
                }
                for ( const std::size_t fB : oppIt->second )
                {
                    if ( fB <= fA || consumed[fB] )
                    {
                        continue;
                    }
                    const Model3doFace& b = mesh.faces[fB];
                    if ( b.vertices.size() != 3 )
                    {
                        continue;
                    }
                    // Attributes must match
                    if ( a.material != b.material || a.faceFlags != b.faceFlags
                        || a.geo != b.geo || a.light != b.light || a.tex != b.tex
                        || !colorsClose(a.extraLight, b.extraLight, options.lightTolerance) )
                    {
                        continue;
                    }
                    // Coplanarity check
                    if ( normals[fA].Dot(normals[fB]) < cosMin )
                    {
                        continue;
                    }
                    // Find opposite vertex wB in triangle B where directed edge is (v -> u)
                    std::size_t bEdge = 3;
                    for ( std::size_t k = 0; k < 3; ++k )
                    {
                        if ( b.vertices[k] == v && b.vertices[(k + 1) % 3] == u )
                        {
                            bEdge = k;
                            break;
                        }
                    }
                    if ( bEdge == 3 )
                    {
                        continue;
                    }
                    const std::int32_t wB = b.vertices[(bEdge + 2) % 3];
                    if ( wB == wA )
                    {
                        continue;
                    }

                    // Plane distance check for wB against triangle A's plane
                    const auto& pU = mesh.vertices[static_cast<std::size_t>(u)];
                    const auto& pWB = mesh.vertices[static_cast<std::size_t>(wB)];
                    const double planeDist = std::abs(
                        (pWB.x - pU.x) * normals[fA].x
                        + (pWB.y - pU.y) * normals[fA].y
                        + (pWB.z - pU.z) * normals[fA].z);
                    if ( planeDist > options.planeTolerance )
                    {
                        continue;
                    }

                    // Shared edge UV seam check
                    const bool hasUvs = (a.texVertices.size() == 3 && b.texVertices.size() == 3);
                    if ( a.texVertices.size() != b.texVertices.size() )
                    {
                        continue;
                    }
                    if ( hasUvs )
                    {
                        const std::int32_t aTvU = a.texVertices[e];
                        const std::int32_t aTvV = a.texVertices[(e + 1) % 3];
                        const std::int32_t bTvV = b.texVertices[bEdge];
                        const std::int32_t bTvU = b.texVertices[(bEdge + 1) % 3];
                        if ( !uvClose(mesh, aTvU, bTvU, options.uvTolerance)
                            || !uvClose(mesh, aTvV, bTvV, options.uvTolerance) )
                        {
                            continue;
                        }
                    }

                    // Candidate quad winding: u -> wB -> v -> wA
                    const std::vector<std::int32_t> quadVerts{ u, wB, v, wA };
                    if ( !quadIsStrictlyConvex(mesh, quadVerts, normals[fA]) )
                    {
                        continue;
                    }

                    Model3doFace quad = a;
                    quad.vertices = quadVerts;
                    if ( hasUvs )
                    {
                        quad.texVertices = {
                            a.texVertices[e],
                            b.texVertices[(bEdge + 2) % 3],
                            a.texVertices[(e + 1) % 3],
                            a.texVertices[(e + 2) % 3],
                        };
                    }
                    rebuilt.push_back(std::move(quad));
                    consumed[fA] = true;
                    consumed[fB] = true;
                    ++out.pairsDissolved;
                    merged = true;
                    break;
                }
            }
            if ( !merged )
            {
                rebuilt.push_back(a);
                consumed[fA] = true;
            }
        }

        mesh.faces = std::move(rebuilt);
        mesh.faceNormals.resize(mesh.faces.size());
        for ( std::size_t i = 0; i < mesh.faces.size(); ++i )
        {
            mesh.faceNormals[i] = faceNewellUnit(mesh, mesh.faces[i].vertices);
        }
        out.facesAfter += mesh.faces.size();
    }

    model = std::move(candidate);
    out.ok = true;
    return out;
}

HierarchyTransplantResult transplantModelHierarchy(
    Model3do& target,
    const Model3do& donor,
    const std::span<const HierarchyNodeMapping> mappings)
{
    HierarchyTransplantResult out{};
    if ( donor.nodes.empty() )
    {
        out.error = "Donor model has no hierarchy nodes.";
        return out;
    }

    // Validate donor hierarchy has no invalid parent links or cycles
    for ( std::size_t i = 0; i < donor.nodes.size(); ++i )
    {
        std::int32_t cur = donor.nodes[i].parent;
        std::size_t hops = 0;
        while ( cur >= 0 )
        {
            if ( static_cast<std::size_t>(cur) >= donor.nodes.size() || cur == static_cast<std::int32_t>(i)
                || ++hops > donor.nodes.size() )
            {
                out.error = "Donor hierarchy contains an invalid parent index or cycle.";
                return out;
            }
            cur = donor.nodes[static_cast<std::size_t>(cur)].parent;
        }
    }

    // Build case-insensitive lookup of donor node names
    std::unordered_map<std::string, std::size_t> donorByName{};
    for ( std::size_t i = 0; i < donor.nodes.size(); ++i )
    {
        donorByName.emplace(sed::text::lowerAscii(donor.nodes[i].name), i);
    }

    std::unordered_map<std::size_t, const HierarchyNodeMapping*> mapByDonorIdx{};
    for ( const HierarchyNodeMapping& m : mappings )
    {
        if ( m.donorNodeName.empty() )
        {
            out.error = "Hierarchy mapping contains an empty donor node name.";
            return out;
        }
        const auto it = donorByName.find(sed::text::lowerAscii(m.donorNodeName));
        if ( it == donorByName.end() )
        {
            out.error = "Mapping references unknown donor node '" + m.donorNodeName + "'.";
            return out;
        }
        if ( !mapByDonorIdx.emplace(it->second, &m).second )
        {
            out.error = "Duplicate hierarchy mapping for donor node '" + m.donorNodeName + "'.";
            return out;
        }
        if ( m.targetMeshIndex >= 0 && static_cast<std::size_t>(m.targetMeshIndex) >= target.meshes.size() )
        {
            out.error = "Mapping for '" + m.donorNodeName + "' references out-of-range target mesh index.";
            return out;
        }
        if ( !std::isfinite(m.pivotOffset.x) || !std::isfinite(m.pivotOffset.y) || !std::isfinite(m.pivotOffset.z) )
        {
            out.error = "Mapping for '" + m.donorNodeName + "' has non-finite pivot offset.";
            return out;
        }
    }

    std::vector<Model3doNode> transplanted = donor.nodes;
    for ( std::size_t i = 0; i < transplanted.size(); ++i )
    {
        const auto it = mapByDonorIdx.find(i);
        if ( it != mapByDonorIdx.end() )
        {
            transplanted[i].mesh = it->second->targetMeshIndex;
            transplanted[i].pivot.x += it->second->pivotOffset.x;
            transplanted[i].pivot.y += it->second->pivotOffset.y;
            transplanted[i].pivot.z += it->second->pivotOffset.z;
        }
        else
        {
            // Unmapped donor nodes become empty pivot joints (never stale donor mesh indices)
            transplanted[i].mesh = -1;
        }
    }

    out.nodesTransplanted = transplanted.size();
    target.nodes = std::move(transplanted);
    target.hierarchyTransformsApplied = false;
    out.ok = true;
    return out;
}

} // namespace sed::assets
