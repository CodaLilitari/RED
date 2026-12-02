#include "sed/assets/model_articulation_tools.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <iomanip>
#include <limits>
#include <numbers>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "sed/assets/cog_compiler.hpp"
#include "sed/assets/model_hierarchy.hpp"
#include "sed/assets/tpl.hpp"
#include "sed/text.hpp"

namespace sed::assets
{
namespace
{

[[nodiscard]] bool isFiniteVec(const TVector& v) noexcept
{
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

[[nodiscard]] TMatrix43 combineSithMatrices(const TMatrix43& parent, const TMatrix43& local) noexcept
{
    TMatrix43 out{};
    out.rvec = parent.TransformVector(local.rvec);
    out.lvec = parent.TransformVector(local.lvec);
    out.uvec = parent.TransformVector(local.uvec);
    out.dvec = parent.TransformPoint(local.dvec);
    return out;
}

[[nodiscard]] std::int32_t resolveKeyTrackJoint(
    const Model3do& model,
    const KeyNode& track,
    const std::size_t trackOrdinal) noexcept
{
    const auto nodeCount = static_cast<std::int32_t>(model.nodes.size());
    if (track.nodeIndex >= 0 && track.nodeIndex < nodeCount)
    {
        return track.nodeIndex;
    }
    if (!track.meshName.empty())
    {
        for (std::int32_t i = 0; i < nodeCount; ++i)
        {
            if (sed::text::iequalsAscii(model.nodes[static_cast<std::size_t>(i)].name, track.meshName))
            {
                return i;
            }
        }
    }
    if (trackOrdinal < model.nodes.size())
    {
        return static_cast<std::int32_t>(trackOrdinal);
    }
    return -1;
}

struct PosedNodeState
{
    std::vector<TMatrix43> nodeMatrices{};
    std::vector<TMatrix43> meshMatrices{};
};

[[nodiscard]] PosedNodeState evaluatePosedState(
    const Model3do& model,
    const KeyFile* key,
    double frame,
    const bool loopWrap)
{
    PosedNodeState state{};
    const std::size_t n = model.nodes.size();
    state.nodeMatrices.assign(n, TMatrix43::identity());
    state.meshMatrices.assign(n, TMatrix43::identity());
    if (n == 0)
    {
        return state;
    }

    std::vector<TVector> positions(n);
    std::vector<TVector> rotations(n);
    for (std::size_t i = 0; i < n; ++i)
    {
        positions[i] = model.nodes[i].position;
        rotations[i] = model.nodes[i].rotation;
    }

    if (key != nullptr && key->frames > 0 && std::isfinite(frame))
    {
        const auto length = static_cast<double>(key->frames);
        if (loopWrap)
        {
            frame = std::fmod(frame, length);
            if (frame < 0.0)
            {
                frame += length;
            }
        }
        else
        {
            frame = std::clamp(frame, 0.0, length);
        }

        for (std::size_t t = 0; t < key->nodes.size(); ++t)
        {
            const KeyNode& track = key->nodes[t];
            const std::int32_t joint = resolveKeyTrackJoint(model, track, t);
            if (joint < 0 || static_cast<std::size_t>(joint) >= n || track.entries.empty())
            {
                continue;
            }

            std::vector<const KeyEntry*> sorted;
            sorted.reserve(track.entries.size());
            for (const KeyEntry& e : track.entries)
            {
                sorted.push_back(&e);
            }
            std::stable_sort(sorted.begin(), sorted.end(), [](const KeyEntry* a, const KeyEntry* b) {
                return a->frame < b->frame;
            });

            auto after = std::upper_bound(sorted.begin(), sorted.end(), frame, [](const double f, const KeyEntry* e) {
                return f < e->frame;
            });
            if (after == sorted.begin())
            {
                continue;
            }
            const KeyEntry& active = **std::prev(after);
            const double dt = frame - active.frame;
            const auto j = static_cast<std::size_t>(joint);
            positions[j] = active.position + ((active.flags & 1u) != 0u ? active.dPosition * dt : TVector{});
            rotations[j] = active.rotation + ((active.flags & 2u) != 0u ? active.dRotation * dt : TVector{});
        }
    }

    const std::vector<HierarchyRow> order = modelHierarchyRows(model);
    std::vector<bool> computed(n, false);
    for (const HierarchyRow& row : order)
    {
        if (row.node < 0 || static_cast<std::size_t>(row.node) >= n)
        {
            continue;
        }
        const auto idx = static_cast<std::size_t>(row.node);
        const Model3doNode& node = model.nodes[idx];
        TMatrix43 m = TMatrix43::Create(positions[idx], rotations[idx]);
        if (node.parent >= 0 && static_cast<std::size_t>(node.parent) < n
            && computed[static_cast<std::size_t>(node.parent)])
        {
            m = combineSithMatrices(state.nodeMatrices[static_cast<std::size_t>(node.parent)], m);
        }
        state.nodeMatrices[idx] = m;
        TMatrix43 meshM = m;
        meshM.dvec = m.TransformPoint(node.pivot);
        state.meshMatrices[idx] = meshM;
        computed[idx] = true;
    }

    return state;
}

struct Tri3
{
    TVector a{};
    TVector b{};
    TVector c{};
};

[[nodiscard]] std::vector<Tri3> extractPosedMeshTriangles(
    const Model3doMesh& mesh,
    const TMatrix43& meshToModel,
    TVector& centroidOut)
{
    std::vector<Tri3> tris;
    if (mesh.geo == 0 || mesh.vertices.empty())
    {
        centroidOut = meshToModel.dvec;
        return tris;
    }

    std::vector<TVector> worldVerts(mesh.vertices.size());
    TVector sum{};
    for (std::size_t i = 0; i < mesh.vertices.size(); ++i)
    {
        const Model3doVertex& v = mesh.vertices[i];
        worldVerts[i] = meshToModel.TransformPoint(TVector{ v.x, v.y, v.z });
        sum = sum + worldVerts[i];
    }
    centroidOut = sum * (1.0 / static_cast<double>(worldVerts.size()));

    for (const Model3doFace& face : mesh.faces)
    {
        if (face.geo == 0 || face.vertices.size() < 3)
        {
            continue;
        }
        const std::int32_t i0 = face.vertices[0];
        if (i0 < 0 || static_cast<std::size_t>(i0) >= worldVerts.size())
        {
            continue;
        }
        for (std::size_t k = 1; k + 1 < face.vertices.size(); ++k)
        {
            const std::int32_t i1 = face.vertices[k];
            const std::int32_t i2 = face.vertices[k + 1];
            if (i1 < 0 || static_cast<std::size_t>(i1) >= worldVerts.size()
                || i2 < 0 || static_cast<std::size_t>(i2) >= worldVerts.size())
            {
                continue;
            }
            tris.push_back(Tri3{
                worldVerts[static_cast<std::size_t>(i0)],
                worldVerts[static_cast<std::size_t>(i1)],
                worldVerts[static_cast<std::size_t>(i2)],
            });
        }
    }
    return tris;
}

/** Intersects a 2D triangle {(s0,h0),(s1,h1),(s2,h2)} with horizontal line y = hQuery. */
[[nodiscard]] std::optional<std::pair<double, double>> intersectProjectedTriAtH(
    const std::array<double, 3>& s,
    const std::array<double, 3>& h,
    const double hQuery) noexcept
{
    constexpr double kEps = 1e-9;
    double lo = std::numeric_limits<double>::infinity();
    double hi = -std::numeric_limits<double>::infinity();
    bool any = false;

    for (std::size_t i = 0; i < 3; ++i)
    {
        if (std::abs(h[i] - hQuery) <= kEps)
        {
            lo = std::min(lo, s[i]);
            hi = std::max(hi, s[i]);
            any = true;
        }
        const std::size_t j = (i + 1) % 3;
        const double dh0 = h[i] - hQuery;
        const double dh1 = h[j] - hQuery;
        if ((dh0 < -kEps && dh1 > kEps) || (dh0 > kEps && dh1 < -kEps))
        {
            const double t = (hQuery - h[i]) / (h[j] - h[i]);
            const double sCross = s[i] + t * (s[j] - s[i]);
            lo = std::min(lo, sCross);
            hi = std::max(hi, sCross);
            any = true;
        }
    }
    if (!any || lo > hi)
    {
        return std::nullopt;
    }
    return std::pair<double, double>{ lo, hi };
}

[[nodiscard]] std::vector<std::pair<double, double>> mergeIntervals(
    std::vector<std::pair<double, double>> intervals)
{
    if (intervals.empty())
    {
        return intervals;
    }
    std::sort(intervals.begin(), intervals.end(), [](const auto& a, const auto& b) {
        return a.first < b.first || (a.first == b.first && a.second < b.second);
    });
    std::vector<std::pair<double, double>> merged;
    merged.reserve(intervals.size());
    merged.push_back(intervals.front());
    for (std::size_t i = 1; i < intervals.size(); ++i)
    {
        if (intervals[i].first <= merged.back().second + 1e-7)
        {
            merged.back().second = std::max(merged.back().second, intervals[i].second);
        }
        else
        {
            merged.push_back(intervals[i]);
        }
    }
    return merged;
}

void buildOrthonormalFrame(const TVector& axisUnit, TVector& uOut, TVector& vOut) noexcept
{
    const TVector ref = (std::abs(axisUnit.z) < 0.9) ? TVector{ 0.0, 0.0, 1.0 } : TVector{ 1.0, 0.0, 0.0 };
    uOut = axisUnit.Cross(ref).Normalized();
    vOut = axisUnit.Cross(uOut).Normalized();
}

void recomputeMeshNormalsAndRadius(Model3doMesh& mesh)
{
    mesh.faceNormals.assign(mesh.faces.size(), TVector::zero);
    mesh.vertexNormals.assign(mesh.vertices.size(), TVector::zero);

    for (std::size_t f = 0; f < mesh.faces.size(); ++f)
    {
        const Model3doFace& face = mesh.faces[f];
        if (face.vertices.size() < 3)
        {
            continue;
        }
        TVector newell{};
        for (std::size_t k = 0; k < face.vertices.size(); ++k)
        {
            const std::int32_t ia = face.vertices[k];
            const std::int32_t ib = face.vertices[(k + 1) % face.vertices.size()];
            if (ia < 0 || static_cast<std::size_t>(ia) >= mesh.vertices.size()
                || ib < 0 || static_cast<std::size_t>(ib) >= mesh.vertices.size())
            {
                continue;
            }
            const Model3doVertex& va = mesh.vertices[static_cast<std::size_t>(ia)];
            const Model3doVertex& vb = mesh.vertices[static_cast<std::size_t>(ib)];
            newell.x += (va.y - vb.y) * (va.z + vb.z);
            newell.y += (va.z - vb.z) * (va.x + vb.x);
            newell.z += (va.x - vb.x) * (va.y + vb.y);
        }
        for (const std::int32_t idx : face.vertices)
        {
            if (idx >= 0 && static_cast<std::size_t>(idx) < mesh.vertexNormals.size())
            {
                mesh.vertexNormals[static_cast<std::size_t>(idx)] =
                    mesh.vertexNormals[static_cast<std::size_t>(idx)] + newell;
            }
        }
        mesh.faceNormals[f] = newell.Normalized();
    }

    double maxR2 = mesh.radius * mesh.radius;
    for (std::size_t v = 0; v < mesh.vertices.size(); ++v)
    {
        mesh.vertexNormals[v] = mesh.vertexNormals[v].Normalized();
        const Model3doVertex& p = mesh.vertices[v];
        maxR2 = std::max(maxR2, p.x * p.x + p.y * p.y + p.z * p.z);
    }
    mesh.radius = std::sqrt(std::max(0.0, maxR2));
    mesh.authoredRadius = std::max(mesh.authoredRadius, mesh.radius);
}

[[nodiscard]] double normalizedPitchDistanceFromGimbalDeg(const double pitchDeg) noexcept
{
    double wrapped = std::fmod(pitchDeg, 360.0);
    if (wrapped > 180.0)
    {
        wrapped -= 360.0;
    }
    if (wrapped < -180.0)
    {
        wrapped += 360.0;
    }
    return std::min(std::abs(90.0 - wrapped), std::abs(-90.0 - wrapped));
}

[[nodiscard]] std::array<TMatrix43, 24> makeProperCubeRotations() noexcept
{
    std::array<TMatrix43, 24> out{};
    std::size_t count = 0;
    constexpr std::array<TVector, 6> axes{ {
        { 1.0, 0.0, 0.0 },
        { -1.0, 0.0, 0.0 },
        { 0.0, 1.0, 0.0 },
        { 0.0, -1.0, 0.0 },
        { 0.0, 0.0, 1.0 },
        { 0.0, 0.0, -1.0 },
    } };
    // Ensure index 0 is identity.
    out[count++] = TMatrix43::identity();
    for (const TVector& r : axes)
    {
        for (const TVector& l : axes)
        {
            if (std::abs(r.Dot(l)) > 1e-6)
            {
                continue;
            }
            const TVector u = r.Cross(l);
            if (r.x == 1.0 && l.y == 1.0 && u.z == 1.0)
            {
                continue;
            }
            TMatrix43 m{};
            m.rvec = r;
            m.lvec = l;
            m.uvec = u;
            m.dvec = TVector::zero;
            if (count < out.size())
            {
                out[count++] = m;
            }
        }
    }
    return out;
}

[[nodiscard]] double extractSithPitchDeg(const TMatrix43& m) noexcept
{
    return RadToDeg(std::asin(std::clamp(m.lvec.z, -1.0, 1.0)));
}

[[nodiscard]] TVector extractExactSithPyrDeg(const TMatrix43& m) noexcept
{
    const double sinP = std::clamp(m.lvec.z, -1.0, 1.0);
    const double pitch = RadToDeg(std::asin(sinP));
    const double cosP = std::sqrt(std::max(0.0, 1.0 - sinP * sinP));
    double yaw = 0.0;
    double roll = 0.0;
    if (cosP > 1e-6)
    {
        yaw = RadToDeg(std::atan2(-m.lvec.x, m.lvec.y));
        roll = RadToDeg(std::atan2(-m.rvec.z, m.uvec.z));
    }
    else
    {
        yaw = RadToDeg(std::atan2(m.rvec.y, m.rvec.x));
        roll = 0.0;
    }
    return TVector{ pitch, yaw, roll };
}

[[nodiscard]] std::string sanitizeIdentifier(std::string_view raw, const std::string_view fallback)
{
    std::string out;
    out.reserve(raw.size());
    for (const unsigned char ch : raw)
    {
        if ((ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '_')
        {
            out.push_back(static_cast<char>(ch));
        }
        else if (ch >= 'A' && ch <= 'Z')
        {
            out.push_back(static_cast<char>(ch - 'A' + 'a'));
        }
        else if (ch == '-')
        {
            out.push_back('_');
        }
    }
    if (out.empty())
    {
        out = std::string(fallback);
    }
    if (out.size() > 18)
    {
        out.resize(18);
    }
    return out;
}

[[nodiscard]] std::string stripExtension(std::string_view filename)
{
    const std::size_t slash = filename.find_last_of("/\\");
    if (slash != std::string_view::npos)
    {
        filename.remove_prefix(slash + 1);
    }
    const std::size_t dot = filename.find_last_of('.');
    if (dot != std::string_view::npos)
    {
        filename = filename.substr(0, dot);
    }
    return std::string(filename);
}

[[nodiscard]] std::string serializePupText(const PupFile& pup)
{
    std::ostringstream out;
    out << "Mode=0\n";
    for (const PupBinding& b : pup.bindings)
    {
        out << b.action << "\t" << b.key << "\n";
    }
    return out.str();
}

[[nodiscard]] TplValue makeStringTplValue(std::string name, std::string val, const AdjType adj = AdjType::unk)
{
    TplValue v{};
    v.name = std::move(name);
    v.type = ValueType::str;
    v.adjType = adj;
    v.stringValue = std::move(val);
    return v;
}

[[nodiscard]] TplValue makeFloatTplValue(std::string name, const double val)
{
    TplValue v{};
    v.name = std::move(name);
    v.type = ValueType::floating;
    v.floatValue = val;
    std::ostringstream oss;
    oss << std::setprecision(8) << val;
    v.stringValue = oss.str();
    return v;
}

[[nodiscard]] TplValue makeIntTplValue(std::string name, const std::int32_t val)
{
    TplValue v{};
    v.name = std::move(name);
    v.type = ValueType::integer;
    v.intValue = val;
    v.stringValue = std::to_string(val);
    return v;
}

[[nodiscard]] CompanionModelPart buildSubModelPart(
    const Model3do& source,
    const std::vector<bool>& includeNode,
    const std::vector<bool>& ownMeshNode,
    const std::string& modelName,
    const std::string& pupName,
    const std::string& templateName,
    const PupFile* sourcePup,
    std::span<const NamedKeyFile> sourceKeys,
    const std::string& keySuffix,
    const bool keepKeyMarkers)
{
    CompanionModelPart part{};
    part.modelName = modelName;
    part.pupName = pupName;
    part.templateName = templateName;
    part.originalToPartNode.assign(source.nodes.size(), -1);

    Model3do sub{};
    sub.version = (std::abs(source.version - 2.3) <= 1e-6) ? 2.3 : 2.1;
    sub.geosetCount = 1;
    sub.insertOffset = source.insertOffset;
    sub.hierarchyTransformsApplied = false;

    std::unordered_map<std::string, std::int32_t> materialMap;
    auto mapMaterial = [&](const std::int32_t origMat) -> std::int32_t {
        if (origMat < 0 || static_cast<std::size_t>(origMat) >= source.materials.size())
        {
            return -1;
        }
        const std::string& matName = source.materials[static_cast<std::size_t>(origMat)];
        const auto [it, inserted] =
            materialMap.try_emplace(matName, static_cast<std::int32_t>(sub.materials.size()));
        if (inserted)
        {
            sub.materials.push_back(matName);
        }
        return it->second;
    };

    for (std::size_t origIdx = 0; origIdx < source.nodes.size(); ++origIdx)
    {
        if (!includeNode[origIdx])
        {
            continue;
        }
        const auto newNodeIdx = static_cast<std::int32_t>(sub.nodes.size());
        part.originalToPartNode[origIdx] = newNodeIdx;

        Model3doNode node = source.nodes[origIdx];
        node.id = newNodeIdx;
        if (node.type > 1u)
        {
            node.type = 1u;
        }
        if (ownMeshNode[origIdx] && node.mesh >= 0
            && static_cast<std::size_t>(node.mesh) < source.meshes.size())
        {
            Model3doMesh meshCopy = source.meshes[static_cast<std::size_t>(node.mesh)];
            for (Model3doFace& face : meshCopy.faces)
            {
                face.material = mapMaterial(face.material);
            }
            recomputeMeshNormalsAndRadius(meshCopy);
            node.mesh = static_cast<std::int32_t>(sub.meshes.size());
            sub.meshes.push_back(std::move(meshCopy));
            part.ownedOriginalNodes.push_back(static_cast<std::int32_t>(origIdx));
        }
        else
        {
            node.mesh = -1;
        }
        sub.nodes.push_back(std::move(node));
    }

    // Remap parent links now that all included nodes are indexed.
    for (std::size_t origIdx = 0; origIdx < source.nodes.size(); ++origIdx)
    {
        const std::int32_t dstIdx = part.originalToPartNode[origIdx];
        if (dstIdx < 0)
        {
            continue;
        }
        const std::int32_t origParent = source.nodes[origIdx].parent;
        sub.nodes[static_cast<std::size_t>(dstIdx)].parent =
            (origParent >= 0 && static_cast<std::size_t>(origParent) < part.originalToPartNode.size())
            ? part.originalToPartNode[static_cast<std::size_t>(origParent)]
            : -1;
    }

    if (sub.materials.empty())
    {
        sub.materials.push_back(source.materials.empty() ? "dflt.mat" : source.materials.front());
    }

    sub.radius = computeModel3doVertexReach(sub, 0);
    if (sub.radius <= 0.0)
    {
        sub.radius = std::max(0.05, source.radius);
    }
    sub.authoredModelRadius = sub.radius;
    (void)repairModel3doBoundingRadius(sub);

    part.model3doText = saveTo3DO(sub);
    part.model = std::move(sub);

    // Emit remapped KEYs.
    std::unordered_map<std::string, std::string> origKeyToPartKey;
    for (const NamedKeyFile& nk : sourceKeys)
    {
        KeyFile subKey{};
        subKey.flags = nk.key.flags;
        subKey.frames = std::max<std::int32_t>(1, nk.key.frames);
        subKey.fps = (std::isfinite(nk.key.fps) && nk.key.fps > 0.0) ? nk.key.fps : 20.0;
        subKey.type = nk.key.type == 0u ? 0xffffu : nk.key.type;
        subKey.joints = static_cast<std::int32_t>(part.model.nodes.size());
        subKey.serializationSafe = true;
        if (keepKeyMarkers)
        {
            subKey.markers = nk.key.markers;
        }

        // Map original joint -> track in nk.key.
        std::vector<const KeyNode*> origTracks(source.nodes.size(), nullptr);
        for (std::size_t t = 0; t < nk.key.nodes.size(); ++t)
        {
            const std::int32_t origJoint = resolveKeyTrackJoint(source, nk.key.nodes[t], t);
            if (origJoint >= 0 && static_cast<std::size_t>(origJoint) < origTracks.size()
                && origTracks[static_cast<std::size_t>(origJoint)] == nullptr)
            {
                origTracks[static_cast<std::size_t>(origJoint)] = &nk.key.nodes[t];
            }
        }

        for (std::size_t origIdx = 0; origIdx < source.nodes.size(); ++origIdx)
        {
            const std::int32_t dstNode = part.originalToPartNode[origIdx];
            if (dstNode < 0 || origTracks[origIdx] == nullptr)
            {
                continue;
            }
            KeyNode copied = *origTracks[origIdx];
            copied.nodeIndex = dstNode;
            copied.meshName = part.model.nodes[static_cast<std::size_t>(dstNode)].name;
            subKey.nodes.push_back(std::move(copied));
        }

        const std::string stem = stripExtension(nk.name.empty() ? "anim.key" : nk.name);
        const std::string outKeyName = stem + keySuffix + ".key";
        origKeyToPartKey[nk.name] = outKeyName;
        SerializedKeyAsset asset{};
        asset.name = outKeyName;
        asset.keyText = saveToKEYText(subKey);
        asset.key = std::move(subKey);
        part.keys.push_back(std::move(asset));
    }

    // Build synchronized PupFile.
    if (sourcePup != nullptr && !sourcePup->bindings.empty())
    {
        for (const PupBinding& b : sourcePup->bindings)
        {
            std::string mappedKey = b.key;
            if (const auto it = origKeyToPartKey.find(b.key); it != origKeyToPartKey.end())
            {
                mappedKey = it->second;
            }
            else
            {
                mappedKey = stripExtension(b.key) + keySuffix + ".key";
            }
            part.pup.keys.push_back(mappedKey);
            part.pup.bindings.push_back(PupBinding{ b.action, mappedKey });
        }
    }
    else if (!part.keys.empty())
    {
        part.pup.keys.push_back(part.keys.front().name);
        part.pup.bindings.push_back(PupBinding{ "stand", part.keys.front().name });
        if (part.keys.size() > 1)
        {
            part.pup.keys.push_back(part.keys[1].name);
            part.pup.bindings.push_back(PupBinding{ "walk", part.keys[1].name });
        }
    }
    part.pupText = serializePupText(part.pup);

    return part;
}

} // namespace

std::vector<TMatrix43> evaluatePosedModelMeshMatrices(
    const Model3do& model,
    const KeyFile* key,
    const double frame,
    const bool loopWrap)
{
    return evaluatePosedState(model, key, frame, loopWrap).meshMatrices;
}

JointSeamAuditReport auditModelJointSeams(
    const Model3do& model,
    const std::span<const NamedKeyFile> keys,
    const JointSeamAuditOptions& options)
{
    JointSeamAuditReport report{};
    if (model.hierarchyTransformsApplied || model.nodes.empty())
    {
        return report;
    }

    struct JointPair
    {
        std::int32_t parent{ -1 };
        std::int32_t child{ -1 };
    };
    std::vector<JointPair> joints;
    for (std::size_t c = 0; c < model.nodes.size(); ++c)
    {
        const std::int32_t p = model.nodes[c].parent;
        if (p < 0 || static_cast<std::size_t>(p) >= model.nodes.size()
            || p == static_cast<std::int32_t>(c))
        {
            continue;
        }
        const std::int32_t pm = model.nodes[static_cast<std::size_t>(p)].mesh;
        const std::int32_t cm = model.nodes[c].mesh;
        if (pm < 0 || static_cast<std::size_t>(pm) >= model.meshes.size()
            || cm < 0 || static_cast<std::size_t>(cm) >= model.meshes.size())
        {
            continue;
        }
        if (model.meshes[static_cast<std::size_t>(pm)].faces.empty()
            || model.meshes[static_cast<std::size_t>(cm)].faces.empty())
        {
            continue;
        }
        joints.push_back(JointPair{ p, static_cast<std::int32_t>(c) });
    }
    report.jointsInspected = joints.size();
    if (joints.empty())
    {
        return report;
    }

    const std::int32_t azimuthCount = std::clamp(options.azimuthalRayCount, 4, 128);
    const std::int32_t lateralCount = std::max(1, options.lateralColumnCount | 1); // ensure odd so h=0 is sampled
    const double minGap = std::max(1e-6, options.minGapWidth);

    struct PoseSample
    {
        std::string keyName{};
        const KeyFile* key{};
        double frame{};
    };
    std::vector<PoseSample> poses;
    if (options.includeBindPose || keys.empty())
    {
        poses.push_back(PoseSample{ "<bind>", nullptr, 0.0 });
    }
    const double step = (std::isfinite(options.frameStep) && options.frameStep > 1e-3) ? options.frameStep : 1.0;
    for (const NamedKeyFile& nk : keys)
    {
        if (nk.key.frames <= 0)
        {
            continue;
        }
        const double maxFrame = options.toEnd
            ? static_cast<double>(nk.key.frames)
            : std::max(0.0, static_cast<double>(nk.key.frames - 1));
        const std::string label = nk.name.empty() ? "<unnamed.key>" : nk.name;
        for (double f = 0.0; f < maxFrame - 1e-9; f += step)
        {
            poses.push_back(PoseSample{ label, &nk.key, f });
        }
        poses.push_back(PoseSample{ label, &nk.key, maxFrame });
    }
    report.posesEvaluated = poses.size();

    std::vector<std::optional<JointSeamFinding>> worstPerJoint(joints.size());

    for (const PoseSample& pose : poses)
    {
        const PosedNodeState state = evaluatePosedState(model, pose.key, pose.frame, false);
        for (std::size_t jIdx = 0; jIdx < joints.size(); ++jIdx)
        {
            const JointPair jp = joints[jIdx];
            const auto pNode = static_cast<std::size_t>(jp.parent);
            const auto cNode = static_cast<std::size_t>(jp.child);
            const Model3doMesh& pMesh =
                model.meshes[static_cast<std::size_t>(model.nodes[pNode].mesh)];
            const Model3doMesh& cMesh =
                model.meshes[static_cast<std::size_t>(model.nodes[cNode].mesh)];

            TVector cParent{};
            TVector cChild{};
            const std::vector<Tri3> trisP = extractPosedMeshTriangles(pMesh, state.meshMatrices[pNode], cParent);
            const std::vector<Tri3> trisC = extractPosedMeshTriangles(cMesh, state.meshMatrices[cNode], cChild);
            if (trisP.empty() || trisC.empty())
            {
                continue;
            }

            const TVector jointOrigin = state.nodeMatrices[cNode].dvec;
            TVector axis = cChild - cParent;
            if (axis.LengthSqr() < 1e-12)
            {
                axis = jointOrigin - cParent;
            }
            if (axis.LengthSqr() < 1e-12)
            {
                axis = TVector{ 0.0, 0.0, -1.0 };
            }
            axis = axis.Normalized();

            TVector basisU{};
            TVector basisV{};
            buildOrthonormalFrame(axis, basisU, basisV);

            double maxPerpP = 0.0;
            for (const Tri3& t : trisP)
            {
                for (const TVector& pt : { t.a, t.b, t.c })
                {
                    const TVector rel = pt - jointOrigin;
                    const TVector perp = rel - axis * rel.Dot(axis);
                    maxPerpP = std::max(maxPerpP, perp.Length());
                }
            }
            double maxPerpC = 0.0;
            for (const Tri3& t : trisC)
            {
                for (const TVector& pt : { t.a, t.b, t.c })
                {
                    const TVector rel = pt - jointOrigin;
                    const TVector perp = rel - axis * rel.Dot(axis);
                    maxPerpC = std::max(maxPerpC, perp.Length());
                }
            }
            const double crossRadius = 0.65 * std::min(maxPerpP, maxPerpC);

            double poseMaxGap = 0.0;
            std::int32_t openAzimuths = 0;
            TVector poseGapPos = jointOrigin;

            for (std::int32_t m = 0; m < azimuthCount; ++m)
            {
                const double theta =
                    (2.0 * std::numbers::pi * static_cast<double>(m)) / static_cast<double>(azimuthCount);
                const TVector rayDir = basisU * std::cos(theta) + basisV * std::sin(theta);
                const TVector latAxis = axis.Cross(rayDir).Normalized();

                bool azimuthOpen = false;
                for (std::int32_t col = 0; col < lateralCount; ++col)
                {
                    const double frac = (lateralCount == 1)
                        ? 0.0
                        : (2.0 * static_cast<double>(col) / static_cast<double>(lateralCount - 1) - 1.0);
                    const double h = frac * crossRadius;

                    std::vector<std::pair<double, double>> pSpans;
                    for (const Tri3& tri : trisP)
                    {
                        const TVector r0 = tri.a - jointOrigin;
                        const TVector r1 = tri.b - jointOrigin;
                        const TVector r2 = tri.c - jointOrigin;
                        if (auto iv = intersectProjectedTriAtH(
                                { r0.Dot(axis), r1.Dot(axis), r2.Dot(axis) },
                                { r0.Dot(latAxis), r1.Dot(latAxis), r2.Dot(latAxis) },
                                h))
                        {
                            pSpans.push_back(*iv);
                        }
                    }
                    if (pSpans.empty())
                    {
                        continue;
                    }

                    std::vector<std::pair<double, double>> cSpans;
                    for (const Tri3& tri : trisC)
                    {
                        const TVector r0 = tri.a - jointOrigin;
                        const TVector r1 = tri.b - jointOrigin;
                        const TVector r2 = tri.c - jointOrigin;
                        if (auto iv = intersectProjectedTriAtH(
                                { r0.Dot(axis), r1.Dot(axis), r2.Dot(axis) },
                                { r0.Dot(latAxis), r1.Dot(latAxis), r2.Dot(latAxis) },
                                h))
                        {
                            cSpans.push_back(*iv);
                        }
                    }
                    if (cSpans.empty())
                    {
                        continue;
                    }

                    pSpans = mergeIntervals(std::move(pSpans));
                    cSpans = mergeIntervals(std::move(cSpans));

                    // Parent precedes child along `axis`: check uncovered gap between parent end and child start.
                    const double pMin = pSpans.front().first;
                    const double cMax = cSpans.back().second;
                    if (pMin >= cMax)
                    {
                        continue;
                    }

                    std::vector<std::pair<double, double>> combined = pSpans;
                    combined.insert(combined.end(), cSpans.begin(), cSpans.end());
                    combined = mergeIntervals(std::move(combined));

                    for (std::size_t k = 0; k + 1 < combined.size(); ++k)
                    {
                        const double gapStart = combined[k].second;
                        const double gapEnd = combined[k + 1].first;
                        const double width = gapEnd - gapStart;
                        if (width < minGap)
                        {
                            continue;
                        }
                        // Require parent coverage at or before gapStart and child coverage at or after gapEnd.
                        const bool hasParentBefore = (pSpans.front().first <= gapStart + 1e-7);
                        const bool hasChildAfter = (cSpans.back().second >= gapEnd - 1e-7);
                        if (hasParentBefore && hasChildAfter)
                        {
                            azimuthOpen = true;
                            if (width > poseMaxGap)
                            {
                                poseMaxGap = width;
                                const double midS = 0.5 * (gapStart + gapEnd);
                                poseGapPos = jointOrigin + axis * midS + latAxis * h;
                            }
                        }
                    }
                }
                if (azimuthOpen)
                {
                    ++openAzimuths;
                }
            }

            if (poseMaxGap >= minGap && openAzimuths > 0)
            {
                if (!worstPerJoint[jIdx].has_value() || poseMaxGap > worstPerJoint[jIdx]->maxGapWidth)
                {
                    worstPerJoint[jIdx] = JointSeamFinding{
                        .parentNode = jp.parent,
                        .childNode = jp.child,
                        .parentNodeName = model.nodes[pNode].name,
                        .childNodeName = model.nodes[cNode].name,
                        .keyName = pose.keyName,
                        .worstFrame = pose.frame,
                        .maxGapWidth = poseMaxGap,
                        .openAzimuthCount = openAzimuths,
                        .worstGapWorldPos = poseGapPos,
                    };
                }
            }
        }
    }

    for (auto& maybeFinding : worstPerJoint)
    {
        if (maybeFinding.has_value())
        {
            report.findings.push_back(std::move(*maybeFinding));
        }
    }
    return report;
}

Result<JointPlugReceipt> insertJointSeatFillerPlug(
    Model3do& model,
    const std::int32_t parentNode,
    const std::int32_t childNode,
    const JointPlugOptions& options)
{
    if (model.hierarchyTransformsApplied)
    {
        return Result<JointPlugReceipt>::failure(
            "insertJointSeatFillerPlug requires a raw 3DO loaded with applyHierarchyTransforms = false.");
    }
    if (parentNode < 0 || static_cast<std::size_t>(parentNode) >= model.nodes.size()
        || childNode < 0 || static_cast<std::size_t>(childNode) >= model.nodes.size())
    {
        return Result<JointPlugReceipt>::failure("Parent or child HNode index is out of range.");
    }
    const Model3doNode& pNode = model.nodes[static_cast<std::size_t>(parentNode)];
    const Model3doNode& cNode = model.nodes[static_cast<std::size_t>(childNode)];
    if (cNode.parent != parentNode)
    {
        return Result<JointPlugReceipt>::failure("Specified childNode is not a direct child of parentNode.");
    }
    if (pNode.mesh < 0 || static_cast<std::size_t>(pNode.mesh) >= model.meshes.size())
    {
        return Result<JointPlugReceipt>::failure("Parent HNode has no mesh to host the joint socket plug.");
    }

    Model3doMesh& parentMesh = model.meshes[static_cast<std::size_t>(pNode.mesh)];
    const std::int32_t sides = std::clamp(options.sides, 4, 16);
    const auto addedVertices = static_cast<std::size_t>(2 * sides);
    const auto addedFaces = static_cast<std::size_t>(sides + 2);
    const std::size_t addedTexVerts = parentMesh.texVertices.empty() ? 4u : 0u;

    if (parentMesh.vertices.size() + addedVertices > kModel3doMaxMeshVertices)
    {
        return Result<JointPlugReceipt>::failure(
            "Cannot insert joint filler plug: parent mesh would exceed retail 512-vertex limit ("
            + std::to_string(parentMesh.vertices.size() + addedVertices) + " > 512).");
    }
    if (parentMesh.faces.size() + addedFaces > kModel3doMaxMeshFaces)
    {
        return Result<JointPlugReceipt>::failure(
            "Cannot insert joint filler plug: parent mesh would exceed retail 512-face limit ("
            + std::to_string(parentMesh.faces.size() + addedFaces) + " > 512).");
    }
    if (parentMesh.texVertices.size() + addedTexVerts > kModel3doMaxMeshTextureVertices)
    {
        return Result<JointPlugReceipt>::failure(
            "Cannot insert joint filler plug: parent mesh would exceed retail 768-texture-vertex limit.");
    }

    // Center of child joint pivot expressed in parentMesh local coordinates:
    // M_mesh_parent(v) = M_node_parent(v + pNode.pivot) == M_node_parent(cNode.position)
    const TVector localCenter = cNode.position - pNode.pivot;

    // Estimate limb axis and radius if not explicitly supplied.
    TVector parentCentroid{};
    if (!parentMesh.vertices.empty())
    {
        for (const Model3doVertex& v : parentMesh.vertices)
        {
            parentCentroid = parentCentroid + TVector{ v.x, v.y, v.z };
        }
        parentCentroid = parentCentroid * (1.0 / static_cast<double>(parentMesh.vertices.size()));
    }
    TVector axis = localCenter - parentCentroid;
    if (axis.LengthSqr() < 1e-10)
    {
        axis = TVector{ 0.0, 0.0, -1.0 };
    }
    axis = axis.Normalized();

    double autoRadius = 0.04;
    if (cNode.mesh >= 0 && static_cast<std::size_t>(cNode.mesh) < model.meshes.size())
    {
        const Model3doMesh& cMesh = model.meshes[static_cast<std::size_t>(cNode.mesh)];
        double maxR = 0.0;
        for (const Model3doVertex& v : cMesh.vertices)
        {
            const TVector rel{ v.x + cNode.pivot.x, v.y + cNode.pivot.y, v.z + cNode.pivot.z };
            const double xy = std::sqrt(rel.x * rel.x + rel.y * rel.y);
            maxR = std::max(maxR, xy);
        }
        if (maxR > 1e-4)
        {
            autoRadius = 1.05 * maxR;
        }
    }
    const double plugRadius = (std::isfinite(options.radius) && options.radius > 1e-5) ? options.radius : autoRadius;
    const double plugHalfDepth =
        (std::isfinite(options.halfDepth) && options.halfDepth > 1e-5) ? options.halfDepth : std::max(0.03, plugRadius);

    std::int32_t matIdx = options.materialIndex;
    if (matIdx < 0 || static_cast<std::size_t>(matIdx) >= model.materials.size())
    {
        matIdx = (!parentMesh.faces.empty() && parentMesh.faces.front().material >= 0)
            ? parentMesh.faces.front().material
            : (model.materials.empty() ? -1 : 0);
    }

    if (parentMesh.texVertices.empty())
    {
        parentMesh.texVertices.push_back(Model3doTexVertex{ 0.0f, 0.0f });
        parentMesh.texVertices.push_back(Model3doTexVertex{ 1.0f, 0.0f });
        parentMesh.texVertices.push_back(Model3doTexVertex{ 1.0f, 1.0f });
        parentMesh.texVertices.push_back(Model3doTexVertex{ 0.0f, 1.0f });
    }

    TVector uAxis{};
    TVector vAxis{};
    buildOrthonormalFrame(axis, uAxis, vAxis);

    const auto baseVert = static_cast<std::int32_t>(parentMesh.vertices.size());
    // Ring 0 (inside parent socket: -plugHalfDepth) and Ring 1 (bridging into child cap: +plugHalfDepth).
    for (int ring = 0; ring < 2; ++ring)
    {
        const double s = (ring == 0) ? -plugHalfDepth : plugHalfDepth;
        for (std::int32_t i = 0; i < sides; ++i)
        {
            const double ang = (2.0 * std::numbers::pi * static_cast<double>(i)) / static_cast<double>(sides);
            const TVector pt =
                localCenter + axis * s + (uAxis * std::cos(ang) + vAxis * std::sin(ang)) * plugRadius;
            parentMesh.vertices.push_back(Model3doVertex{ pt.x, pt.y, pt.z, ColorWhite });
        }
    }

    const std::int32_t faceGeo = parentMesh.geo != 0 ? parentMesh.geo : 4;
    const std::int32_t faceLight = parentMesh.light != 0 ? parentMesh.light : 3;
    const std::int32_t faceTex = parentMesh.tex;

    auto makeFace = [&](std::vector<std::int32_t> verts) {
        Model3doFace f{};
        f.material = matIdx;
        f.geo = faceGeo;
        f.light = faceLight;
        f.tex = faceTex;
        f.vertices = std::move(verts);
        f.texVertices.resize(f.vertices.size(), 0);
        for (std::size_t k = 0; k < f.texVertices.size(); ++k)
        {
            f.texVertices[k] = static_cast<std::int32_t>(k % parentMesh.texVertices.size());
        }
        parentMesh.faces.push_back(std::move(f));
    };

    // Side quads around drum.
    for (std::int32_t i = 0; i < sides; ++i)
    {
        const std::int32_t next = (i + 1) % sides;
        makeFace({ baseVert + i, baseVert + next, baseVert + sides + next, baseVert + sides + i });
    }
    // Bottom cap (facing -axis) and top cap (facing +axis).
    std::vector<std::int32_t> bottomCap(static_cast<std::size_t>(sides));
    std::vector<std::int32_t> topCap(static_cast<std::size_t>(sides));
    for (std::int32_t i = 0; i < sides; ++i)
    {
        bottomCap[static_cast<std::size_t>(i)] = baseVert + (sides - 1 - i);
        topCap[static_cast<std::size_t>(i)] = baseVert + sides + i;
    }
    makeFace(std::move(bottomCap));
    makeFace(std::move(topCap));

    if (parentMesh.geo == 0)
    {
        parentMesh.geo = 4;
    }
    recomputeMeshNormalsAndRadius(parentMesh);
    (void)repairModel3doBoundingRadius(model);

    return Result<JointPlugReceipt>::success(JointPlugReceipt{
        .parentNode = parentNode,
        .childNode = childNode,
        .meshIndex = pNode.mesh,
        .addedVertices = addedVertices,
        .addedFaces = addedFaces,
        .localCenter = localCenter,
        .radius = plugRadius,
        .halfDepth = plugHalfDepth,
    });
}

Result<ActorStanceReceipt> reanchorActorOriginToFloor(
    Model3do& model,
    const std::span<KeyFile> keys,
    const double standHeight)
{
    if (model.hierarchyTransformsApplied)
    {
        return Result<ActorStanceReceipt>::failure(
            "reanchorActorOriginToFloor requires a raw 3DO loaded with applyHierarchyTransforms = false.");
    }
    if (model.nodes.empty())
    {
        return Result<ActorStanceReceipt>::failure("Model has no hierarchy nodes to re-anchor.");
    }
    if (!std::isfinite(standHeight))
    {
        return Result<ActorStanceReceipt>::failure("standHeight must be finite.");
    }

    const double oldZ = model.insertOffset.z;
    const double deltaZ = standHeight - oldZ;
    const double rootShiftZ = -deltaZ;

    model.insertOffset.z = standHeight;

    std::size_t shiftedRoots = 0;
    for (Model3doNode& node : model.nodes)
    {
        if (node.parent == -1)
        {
            node.position.z += rootShiftZ;
            ++shiftedRoots;
        }
    }

    std::size_t shiftedEntries = 0;
    for (KeyFile& key : keys)
    {
        for (std::size_t t = 0; t < key.nodes.size(); ++t)
        {
            KeyNode& track = key.nodes[t];
            const std::int32_t joint = resolveKeyTrackJoint(model, track, t);
            if (joint >= 0 && static_cast<std::size_t>(joint) < model.nodes.size()
                && model.nodes[static_cast<std::size_t>(joint)].parent == -1)
            {
                for (KeyEntry& entry : track.entries)
                {
                    entry.position.z += rootShiftZ;
                    ++shiftedEntries;
                }
            }
        }
    }

    model.radius = computeModel3doVertexReach(model, 0);
    if (model.authoredModelRadius.has_value())
    {
        model.authoredModelRadius = std::max(*model.authoredModelRadius, model.radius);
    }
    (void)repairModel3doBoundingRadius(model);

    return Result<ActorStanceReceipt>::success(ActorStanceReceipt{
        .previousInsertOffsetZ = oldZ,
        .newInsertOffsetZ = standHeight,
        .rootShiftZ = rootShiftZ,
        .shiftedRootNodes = shiftedRoots,
        .shiftedKeyEntries = shiftedEntries,
    });
}

std::vector<ModelParsecIssue> auditModel3doHierarchyLinks(const Model3do& model)
{
    std::vector<ModelParsecIssue> issues;
    if (model.nodes.empty())
    {
        issues.push_back(ModelParsecIssue{
            .severity = ModelLintSeverity::Error,
            .code = "no_hierarchy_nodes",
            .message = "3DO HIERARCHYDEF contains zero nodes; retail JK requires at least root node 0.",
            .node = -1,
        });
        return issues;
    }

    if (model.nodes.size() > kRetailPuppetMaxHierarchyNodes)
    {
        issues.push_back(ModelParsecIssue{
            .severity = ModelLintSeverity::Warning,
            .code = "exceeds_retail_puppet_64_nodes",
            .message = "Model has " + std::to_string(model.nodes.size())
                + " hierarchy nodes, exceeding retail sithPuppet's 64-HNode limit; split into companion 3DOs.",
            .node = -1,
        });
    }

    const auto nodeCount = static_cast<std::int32_t>(model.nodes.size());
    std::vector<std::int32_t> firstChild(model.nodes.size(), -1);
    std::vector<std::int32_t> nextSibling(model.nodes.size(), -1);
    std::vector<std::int32_t> numChildren(model.nodes.size(), 0);

    for (std::int32_t i = 0; i < nodeCount; ++i)
    {
        const auto idx = static_cast<std::size_t>(i);
        const Model3doNode& node = model.nodes[idx];

        if (node.id != i)
        {
            issues.push_back(ModelParsecIssue{
                .severity = ModelLintSeverity::Warning,
                .code = "node_id_ordinal_mismatch",
                .message = "Node at ordinal " + std::to_string(i) + " stores mismatched id " + std::to_string(node.id) + ".",
                .node = i,
            });
        }

        if (i == 0 && node.parent != -1)
        {
            issues.push_back(ModelParsecIssue{
                .severity = ModelLintSeverity::Error,
                .code = "root_has_parent",
                .message = "Root node 0 must have parent -1, found " + std::to_string(node.parent) + ".",
                .node = 0,
            });
        }
        else if (i > 0 && node.parent == -1)
        {
            issues.push_back(ModelParsecIssue{
                .severity = ModelLintSeverity::Error,
                .code = "multiple_root_nodes",
                .message = "Non-zero node " + std::to_string(i) + " has parent -1; only node 0 may be root.",
                .node = i,
            });
        }
        else if (node.parent != -1 && (node.parent < 0 || node.parent >= nodeCount || node.parent == i))
        {
            issues.push_back(ModelParsecIssue{
                .severity = ModelLintSeverity::Error,
                .code = "invalid_parent_index",
                .message = "Node " + std::to_string(i) + " references invalid parent " + std::to_string(node.parent) + ".",
                .node = i,
            });
        }

        // Cycle walk.
        std::int32_t walk = node.parent;
        for (std::int32_t steps = 0; walk >= 0 && walk < nodeCount && steps <= nodeCount; ++steps)
        {
            if (walk == i)
            {
                issues.push_back(ModelParsecIssue{
                    .severity = ModelLintSeverity::Error,
                    .code = "hierarchy_parent_cycle",
                    .message = "Node " + std::to_string(i) + " participates in a parent cycle.",
                    .node = i,
                });
                break;
            }
            walk = model.nodes[static_cast<std::size_t>(walk)].parent;
        }

        if (node.mesh < -1 || node.mesh >= static_cast<std::int32_t>(model.meshes.size()))
        {
            issues.push_back(ModelParsecIssue{
                .severity = ModelLintSeverity::Error,
                .code = "invalid_node_mesh_index",
                .message = "Node " + std::to_string(i) + " references out-of-range mesh " + std::to_string(node.mesh) + ".",
                .node = i,
            });
        }

        if (!isFiniteVec(node.position) || !isFiniteVec(node.rotation) || !isFiniteVec(node.pivot))
        {
            issues.push_back(ModelParsecIssue{
                .severity = ModelLintSeverity::Error,
                .code = "non_finite_node_transform",
                .message = "Node " + std::to_string(i) + " contains non-finite position, rotation, or pivot.",
                .node = i,
            });
        }
        else if (normalizedPitchDistanceFromGimbalDeg(node.rotation.x) < 5.0)
        {
            issues.push_back(ModelParsecIssue{
                .severity = ModelLintSeverity::Note,
                .code = "rest_pitch_near_gimbal_lock",
                .message = "Node " + std::to_string(i) + " rest pitch lies within 5 degrees of +/-90-deg gimbal lock.",
                .node = i,
            });
        }

        if (node.parent >= 0 && node.parent < nodeCount && node.parent != i)
        {
            const auto pIdx = static_cast<std::size_t>(node.parent);
            ++numChildren[pIdx];
            if (firstChild[pIdx] == -1)
            {
                firstChild[pIdx] = i;
            }
            else
            {
                std::int32_t sib = firstChild[pIdx];
                std::int32_t guard = 0;
                while (nextSibling[static_cast<std::size_t>(sib)] != -1 && guard <= nodeCount)
                {
                    sib = nextSibling[static_cast<std::size_t>(sib)];
                    ++guard;
                }
                nextSibling[static_cast<std::size_t>(sib)] = i;
            }
        }
    }

    // Verify reconstructed firstChild/nextSibling chain visits exactly numChildren[p] children.
    for (std::int32_t p = 0; p < nodeCount; ++p)
    {
        const auto pIdx = static_cast<std::size_t>(p);
        std::int32_t walked = 0;
        for (std::int32_t c = firstChild[pIdx]; c != -1 && walked <= nodeCount;
             c = nextSibling[static_cast<std::size_t>(c)])
        {
            ++walked;
        }
        if (walked != numChildren[pIdx])
        {
            issues.push_back(ModelParsecIssue{
                .severity = ModelLintSeverity::Error,
                .code = "corrupt_sibling_chain",
                .message = "Node " + std::to_string(p) + " child/sibling chain count disagrees with numChildren.",
                .node = p,
            });
        }
    }

    return issues;
}

Result<CompanionModelBundle> splitCompanionModel3do(
    const Model3do& inputModel,
    const PupFile* pup,
    const std::span<const NamedKeyFile> inputKeys,
    const CompanionSplitOptions& options)
{
    if (inputModel.hierarchyTransformsApplied)
    {
        return Result<CompanionModelBundle>::failure(
            "splitCompanionModel3do requires a raw 3DO loaded with applyHierarchyTransforms = false.");
    }
    if (inputModel.nodes.empty())
    {
        return Result<CompanionModelBundle>::failure("Cannot split a 3DO without hierarchy nodes.");
    }
    if (options.maxNodesPerPart < 2)
    {
        return Result<CompanionModelBundle>::failure("maxNodesPerPart must be at least 2.");
    }
    for (const ModelParsecIssue& issue : auditModel3doHierarchyLinks(inputModel))
    {
        if (issue.severity == ModelLintSeverity::Error)
        {
            return Result<CompanionModelBundle>::failure("Invalid 3DO hierarchy: " + issue.message);
        }
    }

    Model3do workingModel = inputModel;
    std::vector<NamedKeyFile> workingKeys(inputKeys.begin(), inputKeys.end());

    // Optional 24-cube-turn Euler rest-frame search for leaf joints approaching +/-90 deg pitch.
    std::size_t stabilizedCount = 0;
    double worstClearanceDeg = 90.0;
    const auto cubeTurns = makeProperCubeRotations();

    for (std::size_t nodeIdx = 0; nodeIdx < workingModel.nodes.size(); ++nodeIdx)
    {
        double nodeMinClearance = normalizedPitchDistanceFromGimbalDeg(workingModel.nodes[nodeIdx].rotation.x);
        for (const NamedKeyFile& nk : workingKeys)
        {
            for (std::size_t t = 0; t < nk.key.nodes.size(); ++t)
            {
                if (resolveKeyTrackJoint(workingModel, nk.key.nodes[t], t) == static_cast<std::int32_t>(nodeIdx))
                {
                    for (const KeyEntry& e : nk.key.nodes[t].entries)
                    {
                        nodeMinClearance =
                            std::min(nodeMinClearance, normalizedPitchDistanceFromGimbalDeg(e.rotation.x));
                    }
                }
            }
        }

        const bool hasChildren = std::any_of(
            workingModel.nodes.begin(),
            workingModel.nodes.end(),
            [&](const Model3doNode& other) { return other.parent == static_cast<std::int32_t>(nodeIdx); });

        // Leaf mesh nodes whose mesh isn't shared can safely rotate local vertices by Q^-1 and R(f) by R(f)*Q.
        const std::int32_t meshIdx = workingModel.nodes[nodeIdx].mesh;
        const bool uniqueMesh = meshIdx >= 0
            && std::count_if(
                   workingModel.nodes.begin(),
                   workingModel.nodes.end(),
                   [&](const Model3doNode& other) { return other.mesh == meshIdx; })
                == 1;

        if (options.stabilizeGimbalLock && nodeMinClearance < options.minGimbalClearanceDeg
            && !hasChildren && uniqueMesh)
        {
            std::size_t bestTurn = 0;
            double bestClearance = nodeMinClearance;
            for (std::size_t c = 1; c < cubeTurns.size(); ++c)
            {
                const TMatrix43& q = cubeTurns[c];
                double candMin = normalizedPitchDistanceFromGimbalDeg(
                    extractSithPitchDeg(combineSithMatrices(TMatrix43::CreateRotate(workingModel.nodes[nodeIdx].rotation), q)));
                for (const NamedKeyFile& nk : workingKeys)
                {
                    for (std::size_t t = 0; t < nk.key.nodes.size(); ++t)
                    {
                        if (resolveKeyTrackJoint(workingModel, nk.key.nodes[t], t)
                            == static_cast<std::int32_t>(nodeIdx))
                        {
                            for (const KeyEntry& e : nk.key.nodes[t].entries)
                            {
                                const TMatrix43 rq = combineSithMatrices(TMatrix43::CreateRotate(e.rotation), q);
                                candMin = std::min(candMin, normalizedPitchDistanceFromGimbalDeg(extractSithPitchDeg(rq)));
                            }
                        }
                    }
                }
                if (candMin > bestClearance + 1e-3)
                {
                    bestClearance = candMin;
                    bestTurn = c;
                }
            }

            if (bestTurn != 0)
            {
                const TMatrix43& q = cubeTurns[bestTurn];
                const TMatrix43 qInv = q.InvertOrtho();
                Model3doNode& node = workingModel.nodes[nodeIdx];
                Model3doMesh& mesh = workingModel.meshes[static_cast<std::size_t>(meshIdx)];
                for (Model3doVertex& v : mesh.vertices)
                {
                    const TVector rel{ v.x + node.pivot.x, v.y + node.pivot.y, v.z + node.pivot.z };
                    const TVector rotRel = qInv.TransformVector(rel);
                    v.x = rotRel.x - node.pivot.x;
                    v.y = rotRel.y - node.pivot.y;
                    v.z = rotRel.z - node.pivot.z;
                }
                recomputeMeshNormalsAndRadius(mesh);
                node.rotation = extractExactSithPyrDeg(
                    combineSithMatrices(TMatrix43::CreateRotate(node.rotation), q));
                for (NamedKeyFile& nk : workingKeys)
                {
                    for (std::size_t t = 0; t < nk.key.nodes.size(); ++t)
                    {
                        if (resolveKeyTrackJoint(workingModel, nk.key.nodes[t], t)
                            == static_cast<std::int32_t>(nodeIdx))
                        {
                            for (KeyEntry& e : nk.key.nodes[t].entries)
                            {
                                e.rotation = extractExactSithPyrDeg(
                                    combineSithMatrices(TMatrix43::CreateRotate(e.rotation), q));
                            }
                            (void)keyComputeDeltas(nk.key);
                        }
                    }
                }
                nodeMinClearance = bestClearance;
                ++stabilizedCount;
            }
        }
        worstClearanceDeg = std::min(worstClearanceDeg, nodeMinClearance);
    }

    const std::size_t totalNodes = workingModel.nodes.size();
    const std::size_t cap = options.maxNodesPerPart;

    // Precompute ancestor chain from root (0) to each node, and check depth <= cap.
    std::vector<std::vector<std::size_t>> ancestors(totalNodes);
    for (std::size_t i = 0; i < totalNodes; ++i)
    {
        std::vector<std::size_t> chain;
        for (std::int32_t cur = static_cast<std::int32_t>(i); cur >= 0;
             cur = workingModel.nodes[static_cast<std::size_t>(cur)].parent)
        {
            chain.push_back(static_cast<std::size_t>(cur));
        }
        std::reverse(chain.begin(), chain.end());
        if (chain.size() > cap)
        {
            return Result<CompanionModelBundle>::failure(
                "Node " + std::to_string(i) + " has hierarchy depth " + std::to_string(chain.size())
                + ", exceeding maxNodesPerPart (" + std::to_string(cap) + ").");
        }
        ancestors[i] = std::move(chain);
    }

    // Order nodes in BFS/topological order so connected body subtrees stay together.
    const std::vector<HierarchyRow> dfsRows = modelHierarchyRows(workingModel);
    std::vector<std::size_t> orderedNodes;
    orderedNodes.reserve(totalNodes);
    for (const HierarchyRow& r : dfsRows)
    {
        orderedNodes.push_back(static_cast<std::size_t>(r.node));
    }

    struct PartAssignment
    {
        std::vector<bool> include;
        std::vector<bool> ownMesh;
        std::size_t includedCount{};
    };

    std::vector<PartAssignment> parts;
    std::vector<bool> assigned(totalNodes, false);

    while (std::any_of(assigned.begin(), assigned.end(), [](const bool b) { return !b; }))
    {
        PartAssignment part{
            std::vector<bool>(totalNodes, false),
            std::vector<bool>(totalNodes, false),
            0u,
        };

        bool progress = false;
        for (const std::size_t candidate : orderedNodes)
        {
            if (assigned[candidate])
            {
                continue;
            }
            std::size_t needed = 0;
            for (const std::size_t anc : ancestors[candidate])
            {
                if (!part.include[anc])
                {
                    ++needed;
                }
            }
            if (part.includedCount + needed <= cap)
            {
                for (const std::size_t anc : ancestors[candidate])
                {
                    if (!part.include[anc])
                    {
                        part.include[anc] = true;
                        ++part.includedCount;
                    }
                }
                part.ownMesh[candidate] = true;
                assigned[candidate] = true;
                progress = true;
            }
        }
        if (!progress)
        {
            return Result<CompanionModelBundle>::failure(
                "Unable to pack remaining hierarchy nodes within maxNodesPerPart.");
        }
        parts.push_back(std::move(part));
    }

    const std::string base = sanitizeIdentifier(options.baseName, "actor");
    CompanionModelBundle bundle{};
    bundle.minPitchClearanceFromGimbalDeg = worstClearanceDeg;
    bundle.stabilizedNodes = stabilizedCount;

    bundle.primary = buildSubModelPart(
        workingModel,
        parts[0].include,
        parts[0].ownMesh,
        base + ".3do",
        base + ".pup",
        base,
        pup,
        workingKeys,
        "_p0",
        true);

    for (std::size_t k = 1; k < parts.size(); ++k)
    {
        const std::string tag = "_c" + std::to_string(k);
        bundle.companions.push_back(buildSubModelPart(
            workingModel,
            parts[k].include,
            parts[k].ownMesh,
            base + tag + ".3do",
            base + tag + ".pup",
            "+" + base + tag,
            pup,
            workingKeys,
            tag,
            false));
    }

    // Build primary + companion ThingTemplates and serialize .tpl.
    Templates tplCatalog;
    {
        ThingTemplate primaryTpl{};
        primaryTpl.name = bundle.primary.templateName;
        primaryTpl.parent = options.primaryTemplateParent.empty() ? "_actor" : options.primaryTemplateParent;
        primaryTpl.values.push_back(makeStringTplValue("model3d", bundle.primary.modelName, AdjType::model3do));
        primaryTpl.values.push_back(makeStringTplValue("pup", bundle.primary.pupName, AdjType::pup));
        primaryTpl.values.push_back(makeFloatTplValue("size", std::max(0.05, bundle.primary.model.radius)));
        primaryTpl.values.push_back(makeFloatTplValue("movesize", std::max(0.05, bundle.primary.model.radius)));
        bundle.templates.push_back(primaryTpl);
        tplCatalog.addOrUpdate(std::move(primaryTpl));
    }
    for (const CompanionModelPart& comp : bundle.companions)
    {
        ThingTemplate compTpl{};
        compTpl.name = comp.templateName;
        compTpl.parent = options.companionTemplateParent.empty() ? "_decor" : options.companionTemplateParent;
        compTpl.values.push_back(makeStringTplValue("model3d", comp.modelName, AdjType::model3do));
        compTpl.values.push_back(makeStringTplValue("pup", comp.pupName, AdjType::pup));
        compTpl.values.push_back(makeStringTplValue("move", "physics"));
        compTpl.values.push_back(makeIntTplValue("collide", 0));
        compTpl.values.push_back(makeFloatTplValue("size", std::max(0.05, comp.model.radius)));
        compTpl.values.push_back(makeFloatTplValue("movesize", std::max(0.05, comp.model.radius)));
        bundle.templates.push_back(compTpl);
        tplCatalog.addOrUpdate(std::move(compTpl));
    }
    {
        std::ostringstream tplOut;
        saveTemplates(tplOut, tplCatalog);
        bundle.templatesText = tplOut.str();
    }

    // Emit composite AttachThingToThingEx sync .cog and verify via compileCog!
    bundle.syncCogName = base + "_companion.cog";
    {
        std::ostringstream cog;
        cog << "# Composite >64-HNode companion sync script\n";
        cog << "symbols\n";
        cog << "thing       primary                             desc=primary_actor\n";
        for (std::size_t k = 0; k < bundle.companions.size(); ++k)
        {
            cog << "template    comp_tpl" << k << "=" << bundle.companions[k].templateName
                << "            desc=companion_template_" << k << "\n";
            cog << "thing       comp" << k << "=-1                            local\n";
        }
        cog << "int         attach_flags=" << options.attachFlags << "                    local\n";
        cog << "flex        sync_rate=0.05                      local\n";
        cog << "message     startup\n";
        cog << "message     pulse\n";
        cog << "message     killed\n";
        cog << "message     removed\n";
        cog << "end\n\n";
        cog << "code\n";
        cog << "startup:\n";
        cog << "    if (primary == -1) return;\n";
        for (std::size_t k = 0; k < bundle.companions.size(); ++k)
        {
            cog << "    comp" << k << " = CreateThing(comp_tpl" << k << ", primary);\n";
            cog << "    if (comp" << k << " != -1)\n";
            cog << "    {\n";
            cog << "        AttachThingToThingEx(comp" << k << ", primary, attach_flags);\n";
            cog << "        SetThingLook(comp" << k << ", GetThingLVec(primary));\n";
            cog << "    }\n";
        }
        if (!bundle.companions.empty())
        {
            cog << "    SetPulse(sync_rate);\n";
        }
        cog << "    return;\n\n";

        cog << "pulse:\n";
        cog << "    if (primary == -1)\n";
        cog << "    {\n";
        cog << "        SetPulse(0.0);\n";
        cog << "        return;\n";
        cog << "    }\n";
        for (std::size_t k = 0; k < bundle.companions.size(); ++k)
        {
            cog << "    if (comp" << k << " != -1)\n";
            cog << "    {\n";
            cog << "        SetThingLook(comp" << k << ", GetThingLVec(primary));\n";
            cog << "    }\n";
        }
        cog << "    return;\n\n";

        for (const char* handler : { "killed", "removed" })
        {
            cog << handler << ":\n";
            cog << "    if (GetSenderRef() != primary) return;\n";
            cog << "    SetPulse(0.0);\n";
            for (std::size_t k = 0; k < bundle.companions.size(); ++k)
            {
                cog << "    if (comp" << k << " != -1)\n";
                cog << "    {\n";
                cog << "        DetachThing(comp" << k << ");\n";
                cog << "        DestroyThing(comp" << k << ");\n";
                cog << "        comp" << k << " = -1;\n";
                cog << "    }\n";
            }
            cog << "    return;\n\n";
        }
        cog << "end\n";
        bundle.syncCogText = cog.str();
    }

    const CogCompileResult compiled =
        compileCog(bundle.syncCogName, bundle.syncCogText, CogPreflightTarget::jk);
    if (!compiled.loads || compiled.count(CogDiagnosticSeverity::error) > 0
        || compiled.count(CogDiagnosticSeverity::warning) > 0)
    {
        std::string diagMsg = "Generated companion sync COG failed verification";
        if (!compiled.diagnostics.empty())
        {
            diagMsg += ": " + compiled.diagnostics.front().message;
        }
        return Result<CompanionModelBundle>::failure(std::move(diagMsg));
    }

    return Result<CompanionModelBundle>::success(std::move(bundle));
}

} // namespace sed::assets
