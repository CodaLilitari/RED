#include "sed/assets/model_uv_projection.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <set>
#include <utility>

#include "sed/assets/model_hierarchy.hpp"

namespace sed::assets
{

namespace
{

std::vector<TMatrix43> computeMeshToModelMatrices(const Model3do& model)
{
    std::vector<TMatrix43> meshMats(model.meshes.size(), TMatrix43::identity());
    if (model.hierarchyTransformsApplied || model.nodes.empty())
    {
        return meshMats;
    }

    const std::vector<HierarchyRow> order = modelHierarchyRows(model);
    std::vector<TMatrix43> nodeMats(model.nodes.size(), TMatrix43::identity());
    std::vector<bool> meshAssigned(model.meshes.size(), false);

    for (const HierarchyRow& row : order)
    {
        if (row.node < 0 || static_cast<std::size_t>(row.node) >= model.nodes.size())
        {
            continue;
        }
        const auto idx = static_cast<std::size_t>(row.node);
        const Model3doNode& node = model.nodes[idx];
        TMatrix43 mat = TMatrix43::Create(node.position, node.rotation);
        if (node.parent >= 0 && static_cast<std::size_t>(node.parent) < nodeMats.size())
        {
            const TMatrix43& parent = nodeMats[static_cast<std::size_t>(node.parent)];
            mat.rvec = parent.TransformVector(mat.rvec);
            mat.lvec = parent.TransformVector(mat.lvec);
            mat.uvec = parent.TransformVector(mat.uvec);
            mat.dvec = parent.TransformPoint(mat.dvec);
        }
        nodeMats[idx] = mat;

        if (node.mesh >= 0 && static_cast<std::size_t>(node.mesh) < model.meshes.size()
            && !meshAssigned[static_cast<std::size_t>(node.mesh)])
        {
            TMatrix43 meshMat = mat;
            meshMat.dvec = mat.TransformPoint(node.pivot);
            meshMats[static_cast<std::size_t>(node.mesh)] = meshMat;
            meshAssigned[static_cast<std::size_t>(node.mesh)] = true;
        }
    }
    return meshMats;
}

void orthoAxesForMode(const ModelUvProjectionMode mode, TVector& outU, TVector& outV) noexcept
{
    // Chosen so outU x outV aligns with the projector look direction (upright texture orientation).
    switch (mode)
    {
    case ModelUvProjectionMode::PlusX:
        outU = { 0.0, 1.0, 0.0 };
        outV = { 0.0, 0.0, -1.0 };
        break;
    case ModelUvProjectionMode::MinusX:
        outU = { 0.0, -1.0, 0.0 };
        outV = { 0.0, 0.0, -1.0 };
        break;
    case ModelUvProjectionMode::PlusY:
        outU = { -1.0, 0.0, 0.0 };
        outV = { 0.0, 0.0, -1.0 };
        break;
    case ModelUvProjectionMode::MinusY:
        outU = { 1.0, 0.0, 0.0 };
        outV = { 0.0, 0.0, -1.0 };
        break;
    case ModelUvProjectionMode::PlusZ:
        outU = { 1.0, 0.0, 0.0 };
        outV = { 0.0, 1.0, 0.0 };
        break;
    case ModelUvProjectionMode::MinusZ:
    default:
        outU = { 1.0, 0.0, 0.0 };
        outV = { 0.0, -1.0, 0.0 };
        break;
    }
}

ModelUvProjectionMode pickDominantOrthoMode(const std::vector<TVector>& facePts) noexcept
{
    TVector n{};
    for (std::size_t i = 0; i < facePts.size(); ++i)
    {
        const TVector& a = facePts[i];
        const TVector& b = facePts[(i + 1) % facePts.size()];
        n.x += (a.y - b.y) * (a.z + b.z);
        n.y += (a.z - b.z) * (a.x + b.x);
        n.z += (a.x - b.x) * (a.y + b.y);
    }
    const double ax = std::abs(n.x);
    const double ay = std::abs(n.y);
    const double az = std::abs(n.z);
    if (ax >= ay && ax >= az)
    {
        return n.x >= 0.0 ? ModelUvProjectionMode::PlusX : ModelUvProjectionMode::MinusX;
    }
    if (ay >= ax && ay >= az)
    {
        return n.y >= 0.0 ? ModelUvProjectionMode::PlusY : ModelUvProjectionMode::MinusY;
    }
    return n.z >= 0.0 ? ModelUvProjectionMode::PlusZ : ModelUvProjectionMode::MinusZ;
}

} // namespace

ModelUvProjectionResult projectModel3doFacesUv(
    Model3do& model,
    const std::span<const ModelFaceRef> faces,
    const ModelUvProjectionOptions& options,
    const MaterialDimensionsResolver& resolveDimensions)
{
    ModelUvProjectionResult result{};
    if (!std::isfinite(options.texelsPerUnit) || options.texelsPerUnit <= 0.0
        || !std::isfinite(options.scaleU) || !std::isfinite(options.scaleV)
        || std::abs(options.scaleU) <= 1e-9 || std::abs(options.scaleV) <= 1e-9
        || !std::isfinite(options.rotationDegrees)
        || !std::isfinite(options.pivotU) || !std::isfinite(options.pivotV)
        || !std::isfinite(options.offsetU) || !std::isfinite(options.offsetV)
        || !std::isfinite(options.origin.x) || !std::isfinite(options.origin.y) || !std::isfinite(options.origin.z))
    {
        result.error = "invalid or non-finite UV projection parameters";
        return result;
    }

    TVector axisZ = options.axis;
    const double axisLen = axisZ.Length();
    if ((options.mode == ModelUvProjectionMode::Cylindrical || options.mode == ModelUvProjectionMode::Spherical)
        && (!std::isfinite(axisLen) || axisLen <= 1e-8))
    {
        result.error = "cylindrical/spherical projection requires a non-zero axis";
        return result;
    }
    if (axisLen > 1e-8)
    {
        axisZ = axisZ.Scaled(1.0 / axisLen);
    }
    else
    {
        axisZ = { 0.0, 0.0, 1.0 };
    }

    const TVector refUp = (std::abs(axisZ.z) < 0.85)
        ? TVector{ 0.0, 0.0, 1.0 }
        : TVector{ 1.0, 0.0, 0.0 };
    const TVector axisX = refUp.Cross(axisZ).Normalized();
    const TVector axisY = axisZ.Cross(axisX).Normalized();

    // Collect target faces per mesh.
    std::vector<std::set<std::size_t>> meshTargetFaces(model.meshes.size());
    if (faces.empty())
    {
        for (std::size_t m = 0; m < model.meshes.size(); ++m)
        {
            for (std::size_t f = 0; f < model.meshes[m].faces.size(); ++f)
            {
                meshTargetFaces[m].insert(f);
            }
        }
    }
    else
    {
        for (const ModelFaceRef ref : faces)
        {
            if (ref.meshIndex < 0 || static_cast<std::size_t>(ref.meshIndex) >= model.meshes.size())
            {
                result.error = "ModelFaceRef meshIndex out of range";
                return result;
            }
            const auto m = static_cast<std::size_t>(ref.meshIndex);
            if (ref.faceIndex < 0 || static_cast<std::size_t>(ref.faceIndex) >= model.meshes[m].faces.size())
            {
                result.error = "ModelFaceRef faceIndex out of range";
                return result;
            }
            meshTargetFaces[m].insert(static_cast<std::size_t>(ref.faceIndex));
        }
    }

    const std::vector<TMatrix43> meshToModel =
        (options.space == ModelUvSpace::HierarchyModelSpace)
            ? computeMeshToModelMatrices(model)
            : std::vector<TMatrix43>(model.meshes.size(), TMatrix43::identity());

    const bool pixelWireSpace = (model.version > 0.0 && model.version < 2.25);
    const double rotRad = DegToRad(options.rotationDegrees);
    const double cosR = std::cos(rotRad);
    const double sinR = std::sin(rotRad);

    // Stage updated mesh texVertices and face texVertex index lists so the whole operation is failure-atomic!
    struct StagedMeshUpdate
    {
        bool touched{ false };
        std::vector<Model3doTexVertex> texVertices{};
        std::vector<std::vector<std::int32_t>> faceTvIndices{};
    };
    std::vector<StagedMeshUpdate> staged(model.meshes.size());

    const auto findOrInsertTv = [](std::vector<Model3doTexVertex>& pool, const float u, const float v) -> std::int32_t
    {
        for (std::size_t i = 0; i < pool.size(); ++i)
        {
            if (std::abs(pool[i].u - u) <= 1e-6f && std::abs(pool[i].v - v) <= 1e-6f)
            {
                return static_cast<std::int32_t>(i);
            }
        }
        pool.push_back(Model3doTexVertex{ u, v });
        return static_cast<std::int32_t>(pool.size() - 1);
    };

    for (std::size_t m = 0; m < model.meshes.size(); ++m)
    {
        if (meshTargetFaces[m].empty())
        {
            result.maxMeshTexVertices = std::max(result.maxMeshTexVertices, model.meshes[m].texVertices.size());
            continue;
        }

        const Model3doMesh& mesh = model.meshes[m];
        StagedMeshUpdate& upd = staged[m];
        upd.touched = true;
        upd.faceTvIndices.resize(mesh.faces.size());

        // First retain compacted texVertices used by UNTOUCHED faces of this mesh!
        for (std::size_t f = 0; f < mesh.faces.size(); ++f)
        {
            if (meshTargetFaces[m].contains(f))
            {
                continue;
            }
            const Model3doFace& face = mesh.faces[f];
            upd.faceTvIndices[f].reserve(face.texVertices.size());
            for (const std::int32_t oldTvIdx : face.texVertices)
            {
                if (oldTvIdx < 0 || static_cast<std::size_t>(oldTvIdx) >= mesh.texVertices.size())
                {
                    upd.faceTvIndices[f].push_back(findOrInsertTv(upd.texVertices, 0.0f, 0.0f));
                }
                else
                {
                    const Model3doTexVertex& tv = mesh.texVertices[static_cast<std::size_t>(oldTvIdx)];
                    upd.faceTvIndices[f].push_back(findOrInsertTv(upd.texVertices, tv.u, tv.v));
                }
            }
        }

        // Now project each requested face on mesh `m`!
        for (const std::size_t f : meshTargetFaces[m])
        {
            const Model3doFace& face = mesh.faces[f];
            const std::size_t n = face.vertices.size();
            if (n < 3)
            {
                continue;
            }

            std::vector<TVector> pts(n);
            for (std::size_t i = 0; i < n; ++i)
            {
                const std::int32_t vi = face.vertices[i];
                if (vi < 0 || static_cast<std::size_t>(vi) >= mesh.vertices.size())
                {
                    result.error = "face vertex index out of range";
                    return result;
                }
                const Model3doVertex& mv = mesh.vertices[static_cast<std::size_t>(vi)];
                const TVector localPt{ mv.x, mv.y, mv.z };
                pts[i] = (options.space == ModelUvSpace::HierarchyModelSpace)
                    ? meshToModel[m].TransformPoint(localPt)
                    : localPt;
            }

            double matW = 64.0;
            double matH = 64.0;
            if (resolveDimensions && face.material >= 0
                && static_cast<std::size_t>(face.material) < model.materials.size())
            {
                if (const auto dims = resolveDimensions(model.materials[static_cast<std::size_t>(face.material)]))
                {
                    if (dims->width > 0.0 && dims->height > 0.0)
                    {
                        matW = dims->width;
                        matH = dims->height;
                    }
                }
            }

            ModelUvProjectionMode activeMode = options.mode;
            if (activeMode == ModelUvProjectionMode::BoxAuto)
            {
                activeMode = pickDominantOrthoMode(pts);
            }

            std::vector<std::pair<double, double>> normUvs(n);
            if (activeMode == ModelUvProjectionMode::Cylindrical || activeMode == ModelUvProjectionMode::Spherical)
            {
                double anchorPhi = 0.0;
                bool hasAnchorPhi = false;
                for (std::size_t i = 0; i < n; ++i)
                {
                    const TVector rel = pts[i].Sub(options.origin);
                    const double rx = rel.Dot(axisX);
                    const double ry = rel.Dot(axisY);
                    const double rz = rel.Dot(axisZ);
                    const double radial = std::hypot(rx, ry);

                    double phi = (radial > 1e-9) ? std::atan2(ry, rx) : anchorPhi;
                    if (!hasAnchorPhi && radial > 1e-9)
                    {
                        anchorPhi = phi;
                        hasAnchorPhi = true;
                    }
                    else if (hasAnchorPhi)
                    {
                        // Unwrap seam per-face so faces crossing +/-pi never tear across the whole map!
                        while (phi - anchorPhi > std::numbers::pi_v<double>)
                        {
                            phi -= 2.0 * std::numbers::pi_v<double>;
                        }
                        while (phi - anchorPhi < -std::numbers::pi_v<double>)
                        {
                            phi += 2.0 * std::numbers::pi_v<double>;
                        }
                    }

                    const double uNorm = (phi / (2.0 * std::numbers::pi_v<double>)) + 0.5;
                    double vNorm = 0.0;
                    if (activeMode == ModelUvProjectionMode::Cylindrical)
                    {
                        vNorm = -rz * (options.texelsPerUnit / matH);
                    }
                    else
                    {
                        const double r3 = std::hypot(radial, rz);
                        const double lat = (r3 > 1e-9)
                            ? std::asin(std::clamp(rz / r3, -1.0, 1.0))
                            : 0.0;
                        vNorm = 0.5 - (lat / std::numbers::pi_v<double>);
                    }
                    normUvs[i] = { uNorm, vNorm };
                }
            }
            else
            {
                TVector uDir{}, vDir{};
                orthoAxesForMode(activeMode, uDir, vDir);
                for (std::size_t i = 0; i < n; ++i)
                {
                    const TVector rel = pts[i].Sub(options.origin);
                    const double uNorm = rel.Dot(uDir) * (options.texelsPerUnit / matW);
                    const double vNorm = rel.Dot(vDir) * (options.texelsPerUnit / matH);
                    normUvs[i] = { uNorm, vNorm };
                }
            }

            upd.faceTvIndices[f].resize(n);
            for (std::size_t i = 0; i < n; ++i)
            {
                // Apply scale, 2D rotation around (pivotU, pivotV), and translation in normalized tile units.
                const double du = (normUvs[i].first - options.pivotU) * options.scaleU;
                const double dv = (normUvs[i].second - options.pivotV) * options.scaleV;
                const double ru = options.pivotU + (du * cosR - dv * sinR) + options.offsetU;
                const double rv = options.pivotV + (du * sinR + dv * cosR) + options.offsetV;

                const float finalU = static_cast<float>(pixelWireSpace ? (ru * matW) : ru);
                const float finalV = static_cast<float>(pixelWireSpace ? (rv * matH) : rv);
                if (!std::isfinite(finalU) || !std::isfinite(finalV))
                {
                    result.error = "projected UV exceeded float range";
                    return result;
                }
                upd.faceTvIndices[f][i] = findOrInsertTv(upd.texVertices, finalU, finalV);
            }
            ++result.facesProjected;
        }

        if (upd.texVertices.size() > kModel3doMaxMeshTextureVertices)
        {
            result.error = "projected mesh '" + mesh.name + "' exceeds retail 768 texture-vertex limit ("
                + std::to_string(upd.texVertices.size()) + " > 768)";
            return result;
        }
        result.maxMeshTexVertices = std::max(result.maxMeshTexVertices, upd.texVertices.size());
        ++result.meshesUpdated;
    }

    // Publish atomically: nodes, pivots, insertOffset, materials, vertex colors, and normals remain untouched!
    for (std::size_t m = 0; m < model.meshes.size(); ++m)
    {
        if (!staged[m].touched)
        {
            continue;
        }
        Model3doMesh& mesh = model.meshes[m];
        mesh.texVertices = std::move(staged[m].texVertices);
        for (std::size_t f = 0; f < mesh.faces.size(); ++f)
        {
            mesh.faces[f].texVertices = std::move(staged[m].faceTvIndices[f]);
        }
    }

    result.ok = true;
    return result;
}

} // namespace sed::assets
