#include "sed/level/geosith_gameplay_assistants.hpp"

#include "sed/assets/cog_schema.hpp"
#include "sed/assets/cog_script.hpp"
#include "sed/level/edit.hpp"
#include "sed/level/geometry.hpp"
#include "sed/text.hpp"
#include "sed/update/updater.hpp"
#include "sed/values.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <iomanip>
#include <limits>
#include <map>
#include <numeric>
#include <set>
#include <sstream>
#include <unordered_map>
#include <unordered_set>

namespace sed::level
{
namespace
{

std::string flexLit(const double v)
{
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(4) << v;
    return oss.str();
}

std::string vecLit(const TVector& v)
{
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(4) << "'" << v.x << " " << v.y << " " << v.z << "'";
    return oss.str();
}

std::int32_t ensureLevelMaterial(Level& level, const std::string& matName)
{
    for ( std::size_t i = 0; i < level.materials.size(); ++i )
    {
        if ( sed::text::iequalsAscii(level.materials[i], matName) )
        {
            return static_cast<std::int32_t>(i);
        }
    }
    level.materials.push_back(matName);
    return static_cast<std::int32_t>(level.materials.size() - 1u);
}

// Avoid taking over unresolved references as well as existing definitions. JKL
// parameters can still be untyped, and a resource path also resolves by basename.
class DestructibleWallNames
{
public:
    explicit DestructibleWallNames(const Level& level)
    {
        const auto remember = [&](std::string_view name)
        {
            name = text::trimView(name);
            const auto separator = name.find_last_of("/\\");
            if ( separator != std::string_view::npos )
            {
                name.remove_prefix(separator + 1u);
            }
            if ( !name.empty() )
            {
                used_.insert(text::lowerAscii(name.substr(0, kMaxNameLength)));
            }
        };
        const auto rememberValues = [&](const auto& owner)
        {
            remember(owner.name);
            for ( const auto& value : owner.values )
            {
                remember(value.stringValue);
            }
        };
        for ( const auto& tpl : level.templates )
        {
            remember(tpl.parent);
            rememberValues(tpl);
        }
        for ( const auto& thing : level.things )
        {
            remember(thing.templateName);
            rememberValues(thing);
        }
        for ( const auto& cog : level.cogs )
        {
            rememberValues(cog);
        }
    }

    std::string reserve(const std::string_view preferred)
    {
        const auto dot = preferred.rfind('.');
        const auto stem = preferred.substr(0, dot);
        const auto extension = preferred.substr(stem.size());
        for ( std::size_t ordinal = 1; ; ++ordinal )
        {
            const std::string suffix = ordinal == 1 ? "" : "_" + std::to_string(ordinal);
            std::string name(stem.substr(0, kMaxNameLength - extension.size() - suffix.size()));
            name += suffix;
            // Resource lookups can also supply the extension for a bare name.
            if ( !extension.empty() && used_.contains(name) )
            {
                continue;
            }
            name += extension;
            if ( used_.insert(name).second )
            {
                return name;
            }
        }
    }

private:
    static constexpr std::size_t kMaxNameLength = 31; // Retail 32-byte name slots include the terminator.
    std::unordered_set<std::string> used_{};
};

CogValue makeCogPtrVal(std::string name, const CogType cogType, const std::int32_t index)
{
    CogValue v{};
    v.name = std::move(name);
    v.cogType = cogType;
    v.type = ValueType::ptr;
    v.intValue = index;
    return v;
}

CogValue makeCogIntVal(std::string name, const std::int32_t val)
{
    CogValue v{};
    v.name = std::move(name);
    v.cogType = CogType::int_;
    v.type = ValueType::integer;
    v.intValue = val;
    return v;
}

CogValue makeCogFloatVal(std::string name, const double val)
{
    CogValue v{};
    v.name = std::move(name);
    v.cogType = CogType::float_;
    v.type = ValueType::floating;
    v.floatValue = val;
    return v;
}

bool validateGeneratedCogZeroWarnings(
    const Level& level,
    const std::string_view scriptName,
    const std::string_view scriptText,
    std::string& errorOut)
{
    if ( level.kind != ProjectType::JKDF2 && level.kind != ProjectType::MOTS )
    {
        return true;
    }
    const assets::CogPreflightTarget target =
        level.kind == ProjectType::MOTS ? assets::CogPreflightTarget::mots : assets::CogPreflightTarget::jk;
    const assets::CogCompileResult compiled = assets::compileCog(scriptName, scriptText, target);
    if ( !compiled.loads
        || compiled.count(assets::CogDiagnosticSeverity::error) > 0
        || compiled.count(assets::CogDiagnosticSeverity::warning) > 0 )
    {
        std::ostringstream oss;
        oss << "Generated COG '" << scriptName << "' failed clean compilation";
        if ( !compiled.diagnostics.empty() )
        {
            oss << ": " << compiled.diagnostics.front().code << " - " << compiled.diagnostics.front().message;
        }
        errorOut = oss.str();
        return false;
    }
    return true;
}

// --- 3D Convex Polyhedron & Voronoi Half-Space Clipper ---

struct PolyCorner
{
    TVector pos{};
    float u{};
    float v{};
};

struct PolyFace
{
    std::vector<PolyCorner> corners{};
    std::int32_t materialSlot{ 0 };
};

struct ConvexPolyhedron
{
    std::vector<PolyFace> faces{};
};

TVector calcFaceNewell(const std::span<const PolyCorner> corners) noexcept
{
    TVector n{};
    const std::size_t count = corners.size();
    for ( std::size_t i = 0; i < count; ++i )
    {
        const TVector& cur = corners[i].pos;
        const TVector& nxt = corners[(i + 1u) % count].pos;
        n.x += (cur.y - nxt.y) * (cur.z + nxt.z);
        n.y += (cur.z - nxt.z) * (cur.x + nxt.x);
        n.z += (cur.x - nxt.x) * (cur.y + nxt.y);
    }
    return n;
}

TVector calcFaceCentroid(const std::span<const PolyCorner> corners) noexcept
{
    TVector c{};
    if ( corners.empty() )
    {
        return c;
    }
    for ( const auto& p : corners )
    {
        c = c + p.pos;
    }
    return c.Scaled(1.0 / static_cast<double>(corners.size()));
}

TVector calcPolyhedronCentroid(const ConvexPolyhedron& poly) noexcept
{
    TVector sum{};
    std::size_t count = 0;
    for ( const auto& f : poly.faces )
    {
        for ( const auto& c : f.corners )
        {
            sum = sum + c.pos;
            ++count;
        }
    }
    return count > 0 ? sum.Scaled(1.0 / static_cast<double>(count)) : TVector{};
}

void buildPlaneBasis(const TVector& unitNormal, TVector& tU, TVector& tV) noexcept
{
    if ( std::abs(unitNormal.z) > 0.70710678 )
    {
        tU = TVector{ 1.0, 0.0, 0.0 } - unitNormal.Scaled(unitNormal.x);
    }
    else
    {
        tU = TVector{ -unitNormal.y, unitNormal.x, 0.0 };
    }
    if ( tU.Normalize() <= 1e-12 )
    {
        tU = TVector{ 0.0, 1.0, 0.0 } - unitNormal.Scaled(unitNormal.y);
        (void)tU.Normalize();
    }
    tV = unitNormal.Cross(tU);
    (void)tV.Normalize();
}

ConvexPolyhedron clipPolyhedronByHalfSpace(
    const ConvexPolyhedron& poly,
    const TVector& unitNormal,
    const double planeD,
    const std::int32_t capMaterialSlot)
{
    constexpr double kEps = 1e-6;
    ConvexPolyhedron out{};
    std::vector<TVector> cutPoints{};

    auto addUniqueCutPoint = [&](const TVector& pt)
    {
        for ( const TVector& existing : cutPoints )
        {
            if ( existing.DistanceSqr(pt) <= 1e-10 )
            {
                return;
            }
        }
        cutPoints.push_back(pt);
    };

    for ( const PolyFace& face : poly.faces )
    {
        if ( face.corners.size() < 3 )
        {
            continue;
        }
        std::vector<PolyCorner> clipped{};
        const std::size_t n = face.corners.size();
        for ( std::size_t i = 0; i < n; ++i )
        {
            const PolyCorner& a = face.corners[i];
            const PolyCorner& b = face.corners[(i + 1u) % n];
            const double da = unitNormal.Dot(a.pos) - planeD;
            const double db = unitNormal.Dot(b.pos) - planeD;
            const bool aIn = da <= kEps;

            if ( aIn )
            {
                clipped.push_back(a);
                if ( std::abs(da) <= kEps * 4.0 )
                {
                    addUniqueCutPoint(a.pos);
                }
            }
            if ( (da < -kEps && db > kEps) || (da > kEps && db < -kEps) )
            {
                const double t = da / (da - db);
                PolyCorner inter{};
                inter.pos = a.pos + (b.pos - a.pos).Scaled(t);
                inter.u = static_cast<float>(static_cast<double>(a.u) + (static_cast<double>(b.u) - static_cast<double>(a.u)) * t);
                inter.v = static_cast<float>(static_cast<double>(a.v) + (static_cast<double>(b.v) - static_cast<double>(a.v)) * t);
                clipped.push_back(inter);
                addUniqueCutPoint(inter.pos);
            }
        }

        // Remove near-duplicate consecutive corners on clipped face
        std::vector<PolyCorner> clean{};
        for ( const auto& c : clipped )
        {
            if ( clean.empty() || clean.back().pos.DistanceSqr(c.pos) > 1e-12 )
            {
                clean.push_back(c);
            }
        }
        if ( clean.size() >= 2 && clean.front().pos.DistanceSqr(clean.back().pos) <= 1e-12 )
        {
            clean.pop_back();
        }
        if ( clean.size() >= 3 && calcFaceNewell(clean).LengthSqr() > 1e-16 )
        {
            out.faces.push_back(PolyFace{ std::move(clean), face.materialSlot });
        }
    }

    // Close the clipped polyhedron along the bisector plane when >= 3 cut vertices exist.
    if ( cutPoints.size() >= 3 )
    {
        TVector capCenter{};
        for ( const TVector& p : cutPoints )
        {
            capCenter = capCenter + p;
        }
        capCenter = capCenter.Scaled(1.0 / static_cast<double>(cutPoints.size()));

        TVector tU{}, tV{};
        buildPlaneBasis(unitNormal, tU, tV);

        std::sort(cutPoints.begin(), cutPoints.end(), [&](const TVector& a, const TVector& b)
        {
            const TVector da = a - capCenter;
            const TVector db = b - capCenter;
            return std::atan2(da.Dot(tV), da.Dot(tU)) < std::atan2(db.Dot(tV), db.Dot(tU));
        });

        PolyFace cap{};
        cap.materialSlot = capMaterialSlot;
        for ( const TVector& p : cutPoints )
        {
            if ( !cap.corners.empty() && cap.corners.back().pos.DistanceSqr(p) <= 1e-10 )
            {
                continue;
            }
            PolyCorner c{};
            c.pos = p;
            c.u = static_cast<float>(p.Dot(tU) * 64.0);
            c.v = static_cast<float>(p.Dot(tV) * 64.0);
            cap.corners.push_back(c);
        }
        if ( cap.corners.size() >= 2 && cap.corners.front().pos.DistanceSqr(cap.corners.back().pos) <= 1e-10 )
        {
            cap.corners.pop_back();
        }
        if ( cap.corners.size() >= 3 )
        {
            const TVector n = calcFaceNewell(cap.corners);
            if ( n.LengthSqr() > 1e-16 )
            {
                if ( n.Dot(unitNormal) < 0.0 )
                {
                    std::reverse(cap.corners.begin(), cap.corners.end());
                }
                out.faces.push_back(std::move(cap));
            }
        }
    }

    if ( out.faces.size() < 4 )
    {
        out.faces.clear();
    }
    return out;
}

assets::Model3do buildModel3doFromPolyhedra(
    const std::span<const ConvexPolyhedron> parts,
    const std::vector<std::string>& materials,
    const TVector& origin,
    const std::string& meshBaseName)
{
    assets::Model3do model{};
    model.version = 2.1;
    model.geosetCount = 1;
    model.hierarchyTransformsApplied = false;
    model.materials = materials.empty() ? std::vector<std::string>{ "dflt.mat" } : materials;

    double modelRadius = 0.0;

    assets::Model3doMesh currentMesh{};
    std::int32_t meshOrdinal = 0;
    auto startNewMesh = [&]()
    {
        currentMesh = assets::Model3doMesh{};
        currentMesh.name = meshBaseName + (meshOrdinal == 0 ? "" : ("_" + std::to_string(meshOrdinal)));
        currentMesh.geo = 4;
        currentMesh.light = 3;
        currentMesh.tex = 1;
        ++meshOrdinal;
    };
    auto flushMesh = [&]()
    {
        if ( currentMesh.faces.empty() )
        {
            return;
        }
        double r = 0.0;
        for ( const auto& v : currentMesh.vertices )
        {
            r = std::max(r, std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z));
        }
        currentMesh.authoredRadius = r;
        currentMesh.radius = r;
        modelRadius = std::max(modelRadius, r);
        model.meshes.push_back(std::move(currentMesh));
    };

    startNewMesh();

    auto appendPolygonToMesh = [&](const std::span<const PolyCorner> corners, const std::int32_t matSlot)
    {
        if ( corners.size() < 3 )
        {
            return;
        }
        if ( currentMesh.vertices.size() + corners.size() > 480u
            || currentMesh.texVertices.size() + corners.size() > 700u
            || currentMesh.faces.size() + 1u > 480u )
        {
            flushMesh();
            startNewMesh();
        }

        assets::Model3doFace f{};
        f.material = std::clamp(matSlot, 0, static_cast<std::int32_t>(model.materials.size()) - 1);
        f.faceFlags = 0;
        f.geo = 4;
        f.light = 3;
        f.tex = 1;
        f.extraLight = ColorWhite;

        for ( const PolyCorner& c : corners )
        {
            const TVector local = c.pos - origin;
            std::int32_t vIdx = -1;
            for ( std::size_t k = 0; k < currentMesh.vertices.size(); ++k )
            {
                const auto& existing = currentMesh.vertices[k];
                const double dx = existing.x - local.x;
                const double dy = existing.y - local.y;
                const double dz = existing.z - local.z;
                if ( dx * dx + dy * dy + dz * dz <= 1e-12 )
                {
                    vIdx = static_cast<std::int32_t>(k);
                    break;
                }
            }
            if ( vIdx < 0 )
            {
                assets::Model3doVertex mv{};
                mv.x = local.x;
                mv.y = local.y;
                mv.z = local.z;
                mv.color = ColorWhite;
                vIdx = static_cast<std::int32_t>(currentMesh.vertices.size());
                currentMesh.vertices.push_back(mv);
            }
            const auto uvIdx = static_cast<std::int32_t>(currentMesh.texVertices.size());
            currentMesh.texVertices.push_back({ c.u, c.v });
            f.vertices.push_back(vIdx);
            f.texVertices.push_back(uvIdx);
        }

        TVector fn = calcFaceNewell(corners);
        if ( fn.Normalize() <= 1e-12 )
        {
            fn = { 0.0, 0.0, 1.0 };
        }
        currentMesh.faces.push_back(std::move(f));
        currentMesh.faceNormals.push_back(fn);
    };

    for ( const ConvexPolyhedron& poly : parts )
    {
        const TVector polyCenter = calcPolyhedronCentroid(poly);
        for ( PolyFace face : poly.faces )
        {
            if ( face.corners.size() < 3 )
            {
                continue;
            }
            // Guarantee strictly outward face winding relative to convex polyhedron center.
            const TVector faceCenter = calcFaceCentroid(face.corners);
            const TVector n = calcFaceNewell(face.corners);
            if ( (faceCenter - polyCenter).Dot(n) < 0.0 )
            {
                std::reverse(face.corners.begin(), face.corners.end());
            }

            // Split >24-corner faces cleanly via convex fan chunks of <= 24 corners.
            if ( face.corners.size() <= assets::kModel3doMaxFaceVertices )
            {
                appendPolygonToMesh(face.corners, face.materialSlot);
            }
            else
            {
                std::size_t start = 1;
                while ( start + 1 < face.corners.size() )
                {
                    const std::size_t end = std::min(face.corners.size(), start + 22u);
                    std::vector<PolyCorner> sub{};
                    sub.push_back(face.corners[0]);
                    for ( std::size_t k = start; k < end; ++k )
                    {
                        sub.push_back(face.corners[k]);
                    }
                    appendPolygonToMesh(sub, face.materialSlot);
                    start = end - 1u;
                }
            }
        }
    }

    flushMesh();

    model.radius = modelRadius;
    model.authoredModelRadius = modelRadius;

    if ( model.meshes.size() == 1 )
    {
        assets::Model3doNode root{};
        root.id = 0;
        root.type = 1;
        root.mesh = 0;
        root.parent = -1;
        root.name = model.meshes[0].name;
        model.nodes.push_back(std::move(root));
    }
    else
    {
        assets::Model3doNode root{};
        root.id = 0;
        root.type = 0;
        root.mesh = -1;
        root.parent = -1;
        root.name = "root";
        model.nodes.push_back(std::move(root));
        for ( std::size_t m = 0; m < model.meshes.size(); ++m )
        {
            assets::Model3doNode child{};
            child.id = static_cast<std::int32_t>(m + 1u);
            child.type = 1;
            child.mesh = static_cast<std::int32_t>(m);
            child.parent = 0;
            child.name = model.meshes[m].name;
            model.nodes.push_back(std::move(child));
        }
    }
    return model;
}

ConvexPolyhedron sectorToConvexPolyhedron(
    const Level& level,
    const Sector& sector,
    std::vector<std::string>& materialTable)
{
    ConvexPolyhedron poly{};
    const TVector secCenter = sectorCalcCenter(sector);
    const bool isPixelSpace = level.uvCoordinateSpace == UvCoordinateSpace::TexturePixels;

    for ( const Surface& surf : sector.surfaces )
    {
        if ( surf.vertices.size() < 3 )
        {
            continue;
        }
        std::string matName = surf.material;
        if ( matName.empty() && surf.nMat >= 0 && static_cast<std::size_t>(surf.nMat) < level.materials.size() )
        {
            matName = level.materials[static_cast<std::size_t>(surf.nMat)];
        }
        if ( matName.empty() )
        {
            matName = "dflt.mat";
        }
        std::int32_t matSlot = -1;
        for ( std::size_t i = 0; i < materialTable.size(); ++i )
        {
            if ( sed::text::iequalsAscii(materialTable[i], matName) )
            {
                matSlot = static_cast<std::int32_t>(i);
                break;
            }
        }
        if ( matSlot < 0 )
        {
            matSlot = static_cast<std::int32_t>(materialTable.size());
            materialTable.push_back(matName);
        }

        PolyFace f{};
        f.materialSlot = matSlot;
        for ( std::size_t k = 0; k < surf.vertices.size(); ++k )
        {
            const std::int32_t vIdx = surf.vertices[k];
            if ( vIdx < 0 || static_cast<std::size_t>(vIdx) >= sector.vertices.size() )
            {
                continue;
            }
            const Vertex& v = sector.vertices[static_cast<std::size_t>(vIdx)];
            PolyCorner c{};
            c.pos = { v.x, v.y, v.z };
            if ( k < surf.texVertices.size() )
            {
                c.u = isPixelSpace ? surf.texVertices[k].u : surf.texVertices[k].u * 64.0f;
                c.v = isPixelSpace ? surf.texVertices[k].v : surf.texVertices[k].v * 64.0f;
            }
            f.corners.push_back(c);
        }
        if ( f.corners.size() < 3 )
        {
            continue;
        }
        // Flip inward negative-space sector face to outward positive-space polyhedron face.
        const TVector fc = calcFaceCentroid(f.corners);
        const TVector fn = calcFaceNewell(f.corners);
        if ( (fc - secCenter).Dot(fn) < 0.0 )
        {
            std::reverse(f.corners.begin(), f.corners.end());
        }
        poly.faces.push_back(std::move(f));
    }
    return poly;
}

std::uint32_t nextXorShift(std::uint32_t& state) noexcept
{
    if ( state == 0u )
    {
        state = 0x9E3779B9u;
    }
    state ^= state << 13u;
    state ^= state >> 17u;
    state ^= state << 5u;
    return state;
}

double randUnit01(std::uint32_t& state) noexcept
{
    return static_cast<double>(nextXorShift(state) & 0x00FFFFFFu) / static_cast<double>(0x01000000u);
}

} // namespace

DestructibleWallResult levelMakeDestructibleWall(
    Level& level,
    const std::span<const std::int32_t> sectors,
    const DestructibleWallOptions& options)
{
    DestructibleWallResult res{};
    if ( sectors.empty() )
    {
        res.error = "Select at least one sector to make a destructible wall.";
        return res;
    }
    if ( options.shardCount < 8 || options.shardCount > 64 )
    {
        res.error = "shardCount must be in [8, 64].";
        return res;
    }
    if ( !std::isfinite(options.hitPoints) || !(options.hitPoints > 0.0)
        || !std::isfinite(options.shardLifetimeSec) || !(options.shardLifetimeSec > 0.0)
        || !std::isfinite(options.shardOutwardSpeed) || options.shardOutwardSpeed < 0.0
        || options.damageClassMask == 0 )
    {
        res.error = "Invalid hitPoints, shardLifetimeSec, shardOutwardSpeed, or damageClassMask.";
        return res;
    }

    std::vector<std::int32_t> uniqueSectors{};
    std::unordered_set<std::int32_t> seen{};
    for ( const std::int32_t s : sectors )
    {
        if ( s < 0 || static_cast<std::size_t>(s) >= level.sectors.size() )
        {
            res.error = "Destructible wall sector index is out of range.";
            return res;
        }
        if ( seen.insert(s).second )
        {
            uniqueSectors.push_back(s);
        }
    }

    std::vector<std::string> materialTable{};
    const std::string shardMat = options.interiorShardMaterial.empty() ? "dflt.mat" : options.interiorShardMaterial;
    materialTable.push_back(shardMat);
    const std::int32_t capMaterialSlot = 0;

    std::vector<ConvexPolyhedron> sectorPolys{};
    sectorPolys.reserve(uniqueSectors.size());
    TVector wallCenterSum{};
    for ( const std::int32_t s : uniqueSectors )
    {
        const Sector& sec = level.sectors[static_cast<std::size_t>(s)];
        if ( sec.vertices.size() < 4 || sec.surfaces.size() < 4 )
        {
            res.error = "Selected sector does not form a closed 3D polyhedron.";
            return res;
        }
        ConvexPolyhedron poly = sectorToConvexPolyhedron(level, sec, materialTable);
        if ( poly.faces.size() < 4 )
        {
            res.error = "Failed to extract convex polyhedron from selected sector.";
            return res;
        }
        wallCenterSum = wallCenterSum + sectorCalcCenter(sec);
        sectorPolys.push_back(std::move(poly));
    }
    const TVector wallCenter = wallCenterSum.Scaled(1.0 / static_cast<double>(uniqueSectors.size()));

    std::string prefix = options.namePrefix.empty() ? "dwall" : sed::text::lowerAscii(options.namePrefix.substr(0, 14));
    for ( char& ch : prefix )
    {
        if ( !((ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '_') )
        {
            ch = '_';
        }
    }
    DestructibleWallNames names(level);

    // Build intact _walkstruct 3DO from the selected sector polyhedra.
    assets::Model3do intactModel = buildModel3doFromPolyhedra(sectorPolys, materialTable, wallCenter, prefix);
    std::string intact3doText;
    try
    {
        intact3doText = assets::saveTo3DO(intactModel);
    }
    catch ( const std::exception& ex )
    {
        res.error = std::string("Failed to serialize intact destructible wall 3DO: ") + ex.what();
        return res;
    }

    // Seed K >= 8 strictly interior Voronoi sites via positive Dirichlet/convex combinations of sector vertices.
    std::uint32_t rng = options.randomSeed != 0u ? options.randomSeed : 0x5EED1234u;
    std::vector<TVector> sites{};
    sites.reserve(static_cast<std::size_t>(options.shardCount));
    for ( std::int32_t k = 0; k < options.shardCount; ++k )
    {
        const Sector& hostSec = level.sectors[static_cast<std::size_t>(uniqueSectors[static_cast<std::size_t>(k) % uniqueSectors.size()])];
        const TVector secCenter = sectorCalcCenter(hostSec);
        for ( int attempt = 0; attempt < 64; ++attempt )
        {
            TVector accum = secCenter.Scaled(0.35);
            double wSum = 0.35;
            for ( const Vertex& v : hostSec.vertices )
            {
                const double w = 0.05 + randUnit01(rng);
                accum = accum + TVector{ v.x, v.y, v.z }.Scaled(w);
                wSum += w;
            }
            const TVector candidate = accum.Scaled(1.0 / wSum);
            bool distinct = true;
            for ( const TVector& prev : sites )
            {
                if ( prev.DistanceSqr(candidate) < 1e-8 )
                {
                    distinct = false;
                    break;
                }
            }
            if ( distinct )
            {
                sites.push_back(candidate);
                break;
            }
        }
    }
    if ( static_cast<std::int32_t>(sites.size()) < 8 )
    {
        res.error = "Could not sample enough distinct interior Voronoi sites in wall sectors.";
        return res;
    }

    // Clip every sector polyhedron against the 3D Voronoi bisectors around each site.
    std::vector<GeneratedDebrisShard> shards{};
    for ( std::size_t i = 0; i < sites.size(); ++i )
    {
        for ( std::size_t m = 0; m < sectorPolys.size(); ++m )
        {
            ConvexPolyhedron cell = sectorPolys[m];
            for ( std::size_t j = 0; j < sites.size() && !cell.faces.empty(); ++j )
            {
                if ( i == j )
                {
                    continue;
                }
                TVector dir = sites[j] - sites[i];
                if ( dir.Normalize() <= 1e-9 )
                {
                    continue;
                }
                const TVector mid = (sites[i] + sites[j]).Scaled(0.5);
                const double planeD = dir.Dot(mid);
                cell = clipPolyhedronByHalfSpace(cell, dir, planeD, capMaterialSlot);
            }
            if ( cell.faces.size() < 4 )
            {
                continue;
            }

            const std::int32_t shardIdx = static_cast<std::int32_t>(shards.size());
            const TVector shardCenter = calcPolyhedronCentroid(cell);
            const std::string shardBase = prefix + "_sh" + std::to_string(shardIdx);
            assets::Model3do shardModel = buildModel3doFromPolyhedra(
                std::span<const ConvexPolyhedron>(&cell, 1u),
                materialTable,
                shardCenter,
                shardBase);
            if ( shardModel.meshes.empty() || shardModel.radius <= 1e-6 )
            {
                continue;
            }

            std::string shard3doText;
            try
            {
                shard3doText = assets::saveTo3DO(shardModel);
            }
            catch ( const std::exception& )
            {
                continue;
            }

            TVector outDir = shardCenter - wallCenter;
            if ( outDir.Normalize() <= 1e-6 )
            {
                outDir = { 0.0, 0.0, 1.0 };
            }
            outDir.z = std::max(outDir.z + 0.25, 0.1);
            (void)outDir.Normalize();

            GeneratedDebrisShard sh{};
            sh.shardIndex = shardIdx;
            sh.modelFileName = names.reserve(shardBase + ".3do");
            sh.templateName = names.reserve("+" + shardBase);
            sh.localOffset = shardCenter - wallCenter;
            sh.impulseVelocity = outDir.Scaled(options.shardOutwardSpeed);
            sh.radius = shardModel.radius;
            sh.model = std::move(shardModel);
            sh.model3doText = std::move(shard3doText);
            shards.push_back(std::move(sh));
        }
    }

    if ( shards.size() < 8u )
    {
        res.error = "3D Voronoi clipping produced fewer than 8 valid convex debris shards.";
        return res;
    }

    Level candidate = level;

    // Collect boundary adjoins on the selected wall sectors: start blocked (no SAF_Move) and open in COG on shatter,
    // while setting wall sector exterior adjoins visible so the intact _walkstruct 3DO is visible and blocks passage!
    std::vector<SurfaceRef> boundaryPortals{};
    std::vector<std::int32_t> boundaryGlobalSurfs{};
    for ( const std::int32_t s : uniqueSectors )
    {
        Sector& sec = candidate.sectors[static_cast<std::size_t>(s)];
        for ( std::size_t f = 0; f < sec.surfaces.size(); ++f )
        {
            Surface& surf = sec.surfaces[f];
            if ( surf.adjoin.has_value() && !seen.contains(surf.adjoin->sector) )
            {
                surf.geo = 0;
                surf.adjoinFlags = SAF_Visible | SAF_AllowSoundPass; // Impassable until shattered!
                boundaryPortals.push_back({ s, static_cast<std::int32_t>(f) });
                const std::int32_t g = candidate.getGlobalSurfaceNumber(s, static_cast<std::int32_t>(f));
                if ( g >= 0 && boundaryGlobalSurfs.size() < 16u )
                {
                    boundaryGlobalSurfs.push_back(g);
                }

                // Mirror portal on neighbor side
                const SurfaceRef mirrorRef = *surf.adjoin;
                if ( mirrorRef.sector >= 0 && static_cast<std::size_t>(mirrorRef.sector) < candidate.sectors.size() )
                {
                    auto& mSurfs = candidate.sectors[static_cast<std::size_t>(mirrorRef.sector)].surfaces;
                    if ( mirrorRef.surface >= 0 && static_cast<std::size_t>(mirrorRef.surface) < mSurfs.size() )
                    {
                        Surface& mirror = mSurfs[static_cast<std::size_t>(mirrorRef.surface)];
                        mirror.geo = 0;
                        mirror.adjoinFlags = SAF_Visible | SAF_AllowSoundPass;
                        boundaryPortals.push_back(mirrorRef);
                        const std::int32_t mg = candidate.getGlobalSurfaceNumber(mirrorRef.sector, mirrorRef.surface);
                        if ( mg >= 0 && boundaryGlobalSurfs.size() < 16u )
                        {
                            boundaryGlobalSurfs.push_back(mg);
                        }
                    }
                }
            }
        }
    }

    // Register intact _walkstruct template & throwable shard templates.
    const std::string intactModelFile = names.reserve(prefix + "_intact.3do");
    const std::string intactTplName = names.reserve(prefix + "_wall");
    std::vector<ThingTemplate> regTpls{};

    {
        ThingTemplate wallTpl{};
        wallTpl.name = intactTplName;
        wallTpl.parent = "_walkstruct";
        const std::string radStr = flexLit(std::max(0.05, intactModel.radius));
        wallTpl.values = {
            deserializeTplValue("model3d", intactModelFile),
            deserializeTplValue("size", radStr),
            deserializeTplValue("movesize", radStr),
            deserializeTplValue("collide", "3"),
            deserializeTplValue("thingflags", "0x400448"),
        };
        candidate.templates.push_back(wallTpl);
        regTpls.push_back(std::move(wallTpl));
    }

    for ( const auto& sh : shards )
    {
        ThingTemplate shTpl{};
        shTpl.name = sh.templateName;
        shTpl.parent = "none";
        const std::string radStr = flexLit(std::max(0.01, sh.radius));
        shTpl.values = {
            deserializeTplValue("type", "debris"),
            deserializeTplValue("move", "physics"),
            deserializeTplValue("collide", "1"),
            deserializeTplValue("physflags", "0x42"),
            deserializeTplValue("mass", "15.0"),
            deserializeTplValue("timer", flexLit(options.shardLifetimeSec)),
            deserializeTplValue("model3d", sh.modelFileName),
            deserializeTplValue("size", radStr),
            deserializeTplValue("movesize", radStr),
        };
        candidate.templates.push_back(shTpl);
        regTpls.push_back(std::move(shTpl));
    }

    // Place intact wall Thing in containing/first wall sector.
    std::int32_t hostSector = uniqueSectors.front();
    for ( const std::int32_t s : uniqueSectors )
    {
        if ( sectorContainsPoint(candidate.sectors[static_cast<std::size_t>(s)], wallCenter.x, wallCenter.y, wallCenter.z) )
        {
            hostSector = s;
            break;
        }
    }
    Thing& wallThing = candidate.newThing();
    wallThing.templateName = intactTplName;
    wallThing.name = intactTplName;
    wallThing.sector = hostSector;
    wallThing.x = wallCenter.x;
    wallThing.y = wallCenter.y;
    wallThing.z = wallCenter.z;
    const auto wallThingIdx = static_cast<std::int32_t>(candidate.things.size() - 1u);

    // Limit COG spawned shards to <= 24 so symbol table stays compact & well within retail JK limits.
    const std::size_t cogShardCount = std::min<std::size_t>(shards.size(), 24u);
    const std::string breakSnd = options.breakSound.empty() ? "exp_rock.wav" : options.breakSound;

    const std::string scriptName = names.reserve(kDestructibleAssistantScript);
    std::ostringstream cog;
    cog << "# " << scriptName << '\n';
    cog << "symbols\n";
    cog << "message damaged\n";
    cog << "thing wall_obj linkid=1 mask=0xfff\n";
    for ( std::size_t p = 0; p < boundaryGlobalSurfs.size(); ++p )
    {
        cog << "surface portal_" << p << " nolink\n";
    }
    cog << "flex max_hp=" << flexLit(options.hitPoints) << "\n";
    cog << "int dmg_mask=" << options.damageClassMask << "\n";
    for ( std::size_t i = 0; i < cogShardCount; ++i )
    {
        cog << "template sh_tpl_" << i << "=" << shards[i].templateName << " local\n";
    }
    cog << "sound break_snd=" << breakSnd << " local\n";
    cog << "flex cur_hp=-1.0 local\n";
    cog << "flex dmg_amt=0.0 local\n";
    cog << "int dmg_type=0 local\n";
    cog << "int broken=0 local\n";
    cog << "int wall_sec=-1 local\n";
    cog << "int sh_ref=-1 local\n";
    cog << "int snd_ch=-1 local\n";
    cog << "vector base_pos local\n";
    cog << "vector sh_pos local\n";
    cog << "vector sh_vel local\n";
    cog << "end\n";
    cog << "code\n";
    cog << "damaged:\n";
    cog << "   if (broken != 0) return;\n";
    cog << "   if (GetSenderId() != 1) return;\n";
    cog << "   dmg_amt = GetParam(0);\n";
    cog << "   dmg_type = GetParam(1);\n";
    cog << "   if (BitTest(dmg_type, dmg_mask) == 0) return;\n";
    cog << "   if (cur_hp < 0.0) cur_hp = max_hp;\n";
    cog << "   cur_hp = cur_hp - dmg_amt;\n";
    cog << "   if (cur_hp > 0.0) return;\n";
    cog << "   broken = 1;\n";
    cog << "   base_pos = GetThingPos(wall_obj);\n";
    cog << "   wall_sec = GetThingSector(wall_obj);\n";
    cog << "   snd_ch = PlaySoundPos(break_snd, base_pos, 1.0, -1.0, -1.0, 0);\n";
    for ( std::size_t p = 0; p < boundaryGlobalSurfs.size(); ++p )
    {
        cog << "   SetAdjoinFlags(portal_" << p << ", 2);\n";
    }
    for ( std::size_t i = 0; i < cogShardCount; ++i )
    {
        cog << "   sh_pos = VectorAdd(base_pos, " << vecLit(shards[i].localOffset) << ");\n";
        cog << "   sh_ref = CreateThingAtPos(sh_tpl_" << i << ", wall_sec, sh_pos, '0.0 0.0 0.0');\n";
        cog << "   if (sh_ref >= 0) {\n";
        cog << "      sh_vel = " << vecLit(shards[i].impulseVelocity) << ";\n";
        cog << "      SetThingVel(sh_ref, sh_vel);\n";
        cog << "   }\n";
    }
    cog << "   DestroyThing(wall_obj);\n";
    cog << "   return;\n";
    cog << "end\n";

    const std::string scriptText = cog.str();
    if ( !validateGeneratedCogZeroWarnings(candidate, scriptName, scriptText, res.error) )
    {
        return res;
    }

    Cog& placedCog = candidate.newCog();
    placedCog.name = scriptName;
    placedCog.values.push_back(makeCogPtrVal("wall_obj", CogType::thing, wallThingIdx));
    for ( std::size_t p = 0; p < boundaryGlobalSurfs.size(); ++p )
    {
        placedCog.values.push_back(makeCogPtrVal("portal_" + std::to_string(p), CogType::surface, boundaryGlobalSurfs[p]));
    }
    placedCog.values.push_back(makeCogFloatVal("max_hp", options.hitPoints));
    placedCog.values.push_back(makeCogIntVal("dmg_mask", options.damageClassMask));

    res.wallThingIndex = wallThingIdx;
    res.placedCogIndex = static_cast<std::int32_t>(candidate.cogs.size() - 1u);
    res.intactModelFileName = intactModelFile;
    res.intactTemplateName = intactTplName;
    res.intactModel = std::move(intactModel);
    res.intactModel3doText = std::move(intact3doText);
    res.shards = std::move(shards);
    res.registeredTemplates = std::move(regTpls);
    res.openedPortals = std::move(boundaryPortals);
    res.generatedScriptName = scriptName;
    res.generatedScriptText = scriptText;
    res.ok = true;
    level = std::move(candidate);
    return res;
}

GeosithAssistantResult levelSlashGrateAssistant(
    Level& level,
    const SurfaceRef targetAdjoin,
    const SlashGrateOptions& options)
{
    GeosithAssistantResult res{};
    if ( targetAdjoin.sector < 0 || static_cast<std::size_t>(targetAdjoin.sector) >= level.sectors.size() )
    {
        res.error = "Target grate sector index is out of range.";
        return res;
    }
    const Sector& secA = level.sectors[static_cast<std::size_t>(targetAdjoin.sector)];
    if ( targetAdjoin.surface < 0 || static_cast<std::size_t>(targetAdjoin.surface) >= secA.surfaces.size() )
    {
        res.error = "Target grate surface index is out of range.";
        return res;
    }
    const Surface& surfA = secA.surfaces[static_cast<std::size_t>(targetAdjoin.surface)];
    if ( !surfA.adjoin.has_value() )
    {
        res.error = "Slash grate requires an adjoined portal surface.";
        return res;
    }
    const SurfaceRef mirrorRef = *surfA.adjoin;
    if ( mirrorRef.sector < 0 || static_cast<std::size_t>(mirrorRef.sector) >= level.sectors.size()
        || mirrorRef.surface < 0
        || static_cast<std::size_t>(mirrorRef.surface) >= level.sectors[static_cast<std::size_t>(mirrorRef.sector)].surfaces.size() )
    {
        res.error = "Mirror adjoin surface for slash grate is out of range.";
        return res;
    }

    Level candidate = level;
    const std::string matName = options.grateMaterial.empty() ? "08tgrate.mat" : options.grateMaterial;
    const std::int32_t matSlot = ensureLevelMaterial(candidate, matName);

    auto configureSide = [&](const SurfaceRef ref)
    {
        Surface& s = candidate.sectors[static_cast<std::size_t>(ref.sector)].surfaces[static_cast<std::size_t>(ref.surface)];
        s.material = matName;
        s.nMat = matSlot;
        s.geo = 4; // Drawn translucent grate
        s.faceFlags |= FF_DoubleSided | FF_Transluent;
        s.surfaceFlags |= SF_Collision | SF_CogLinked;
        // Impassable until slashed (SAF_Visible | SAF_AllowSoundPass, SAF_Move cleared!).
        s.adjoinFlags = (s.adjoinFlags | SAF_Visible | SAF_AllowSoundPass) & ~SAF_Move;
    };
    configureSide(targetAdjoin);
    configureSide(mirrorRef);

    const std::int32_t globalFront = candidate.getGlobalSurfaceNumber(targetAdjoin.sector, targetAdjoin.surface);
    const std::int32_t globalBack = candidate.getGlobalSurfaceNumber(mirrorRef.sector, mirrorRef.surface);
    const std::int32_t dmgMask = options.allowExplosion ? (0x8 | 0x4) : 0x8;
    const std::string slashSnd = options.slashSound.empty() ? "saberslash1.wav" : options.slashSound;

    std::ostringstream cog;
    cog << "# 00_slashgrate.cog\n";
    cog << "symbols\n";
    cog << "message damaged\n";
    cog << "surface grate linkid=1 mask=0x448\n";
    cog << "surface grateback linkid=1 mask=0x448\n";
    cog << "sound sound_slash=" << slashSnd << " local\n";
    cog << "int cut_mask=" << dmgMask << " local\n";
    cog << "int slashed=0 local\n";
    cog << "int dtype=0 local\n";
    cog << "int dummy=0 local\n";
    cog << "end\n";
    cog << "code\n";
    cog << "damaged:\n";
    cog << "   if (slashed != 0) return;\n";
    cog << "   if ((GetSenderRef() != grate) && (GetSenderRef() != grateback)) return;\n";
    cog << "   dtype = GetParam(1);\n";
    cog << "   if (BitTest(dtype, cut_mask) == 0) return;\n";
    cog << "   slashed = 1;\n";
    cog << "   dummy = SetWallCel(grate, 1);\n";
    cog << "   dummy = SetWallCel(grateback, 1);\n";
    cog << "   ClearSurfaceFlags(grate, 4);\n";
    cog << "   ClearSurfaceFlags(grateback, 4);\n";
    cog << "   SetAdjoinFlags(grate, 2);\n";
    cog << "   SetAdjoinFlags(grateback, 2);\n";
    cog << "   dummy = PlaySoundPos(sound_slash, GetSurfaceCenter(grate), 1.0, -1.0, -1.0, 0);\n";
    cog << "   return;\n";
    cog << "end\n";

    const std::string scriptName(kSlashGrateStockScript);
    const std::string scriptText = cog.str();
    if ( !validateGeneratedCogZeroWarnings(candidate, scriptName, scriptText, res.error) )
    {
        return res;
    }

    Cog& placed = candidate.newCog();
    placed.name = scriptName;
    placed.values = {
        makeCogPtrVal("grate", CogType::surface, globalFront),
        makeCogPtrVal("grateback", CogType::surface, globalBack),
    };

    res.placedCogIndex = static_cast<std::int32_t>(candidate.cogs.size() - 1u);
    res.generatedScriptName = scriptName;
    res.generatedScriptText = scriptText;
    res.ok = true;
    level = std::move(candidate);
    return res;
}

GeosithAssistantResult levelConveyorAssistant(
    Level& level,
    const std::span<const SurfaceRef> surfaces,
    const ConveyorAssistantOptions& options)
{
    GeosithAssistantResult res{};
    if ( surfaces.empty() || surfaces.size() > 32u )
    {
        res.error = "Select 1 to 32 surfaces for conveyor belt setup.";
        return res;
    }
    if ( !std::isfinite(options.worldDirection.x)
        || !std::isfinite(options.worldDirection.y)
        || !std::isfinite(options.worldDirection.z)
        || options.worldDirection.LengthSqr() <= 1e-12
        || !std::isfinite(options.speed) || !(options.speed > 0.0) )
    {
        res.error = "Conveyor requires a non-zero finite worldDirection and positive speed.";
        return res;
    }

    std::vector<SurfaceRef> uniqueRefs{};
    std::vector<std::int32_t> globalSurfs{};
    std::vector<TVector> projected{};
    std::set<std::pair<std::int32_t, std::int32_t>> seen{};

    for ( const SurfaceRef ref : surfaces )
    {
        if ( ref.sector < 0 || static_cast<std::size_t>(ref.sector) >= level.sectors.size() )
        {
            res.error = "Conveyor surface sector index is out of range.";
            return res;
        }
        const Sector& sec = level.sectors[static_cast<std::size_t>(ref.sector)];
        if ( ref.surface < 0 || static_cast<std::size_t>(ref.surface) >= sec.surfaces.size() )
        {
            res.error = "Conveyor surface index is out of range.";
            return res;
        }
        if ( !seen.insert({ ref.sector, ref.surface }).second )
        {
            continue;
        }
        const Surface& surf = sec.surfaces[static_cast<std::size_t>(ref.surface)];
        TVector n = surfaceCalcNormalNewell(sec, surf);
        if ( n.Normalize() <= 1e-9 )
        {
            res.error = "Conveyor surface has degenerate normal.";
            return res;
        }

        // Exact tangent plane projection: normalize(d - (d . n) * n)
        TVector tangent = options.worldDirection - n.Scaled(options.worldDirection.Dot(n));
        if ( tangent.Normalize() <= 1e-6 )
        {
            res.error = "World belt direction is perpendicular to a selected conveyor surface.";
            return res;
        }

        const std::int32_t g = level.getGlobalSurfaceNumber(ref.sector, ref.surface);
        if ( g < 0 )
        {
            res.error = "Could not resolve global surface index for conveyor surface.";
            return res;
        }
        uniqueRefs.push_back(ref);
        globalSurfs.push_back(g);
        projected.push_back(tangent);
    }

    Level candidate = level;
    for ( const SurfaceRef ref : uniqueRefs )
    {
        candidate.sectors[static_cast<std::size_t>(ref.sector)]
            .surfaces[static_cast<std::size_t>(ref.surface)]
            .surfaceFlags |= SF_Floor | SF_CogLinked;
    }

    // Idempotent replacement: remove/unbind any prior conveyor COG targeting the exact same surfaces!
    const std::unordered_set<std::int32_t> targetSet(globalSurfs.begin(), globalSurfs.end());
    std::vector<std::int32_t> removedCogs{};
    for ( std::int32_t cIdx = static_cast<std::int32_t>(candidate.cogs.size()) - 1; cIdx >= 0; --cIdx )
    {
        Cog& existing = candidate.cogs[static_cast<std::size_t>(cIdx)];
        const std::string lowName = sed::text::lowerAscii(existing.name);
        if ( lowName != "00_conveyor.cog" && !lowName.starts_with("red_conv_") )
        {
            continue;
        }
        bool overlaps = false;
        bool allCovered = true;
        bool hasAnySurface = false;
        for ( auto& val : existing.values )
        {
            if ( val.cogType == CogType::surface && val.intValue >= 0 )
            {
                hasAnySurface = true;
                if ( targetSet.contains(val.intValue) )
                {
                    overlaps = true;
                    val.intValue = -1;
                }
                else
                {
                    allCovered = false;
                }
            }
        }
        if ( overlaps && hasAnySurface && allCovered )
        {
            if ( levelDeleteCog(candidate, cIdx) )
            {
                removedCogs.push_back(cIdx);
            }
        }
    }
    std::reverse(removedCogs.begin(), removedCogs.end());

    // Build retail-valid conveyor script calling SlideWall for each projected tangent vector.
    std::ostringstream cog;
    cog << "# 00_conveyor.cog\n";
    cog << "symbols\n";
    cog << "message startup\n";
    for ( std::size_t i = 0; i < globalSurfs.size(); ++i )
    {
        cog << "surface convey" << i << " nolink\n";
    }
    cog << "flex speed=" << flexLit(options.speed) << "\n";
    cog << "vector belt_dir local\n";
    cog << "int belt_ch=0 local\n";
    cog << "end\n";
    cog << "code\n";
    cog << "startup:\n";
    for ( std::size_t i = 0; i < globalSurfs.size(); ++i )
    {
        cog << "   if (convey" << i << " >= 0) {\n";
        cog << "      belt_dir = " << vecLit(projected[i]) << ";\n";
        cog << "      belt_ch = SlideWall(convey" << i << ", belt_dir, speed);\n";
        cog << "   }\n";
    }
    cog << "   return;\n";
    cog << "end\n";

    const std::string scriptText = cog.str();
    const std::string scriptName(kConveyorStockScript);
    if ( !validateGeneratedCogZeroWarnings(candidate, scriptName, scriptText, res.error) )
    {
        return res;
    }

    Cog& placed = candidate.newCog();
    placed.name = scriptName;
    for ( std::size_t i = 0; i < globalSurfs.size(); ++i )
    {
        placed.values.push_back(makeCogPtrVal("convey" + std::to_string(i), CogType::surface, globalSurfs[i]));
    }
    placed.values.push_back(makeCogFloatVal("speed", options.speed));

    res.placedCogIndex = static_cast<std::int32_t>(candidate.cogs.size() - 1u);
    res.replacedCogIndices = std::move(removedCogs);
    res.generatedScriptName = scriptName;
    res.generatedScriptText = scriptText;
    res.projectedDirections = std::move(projected);
    res.ok = true;
    level = std::move(candidate);
    return res;
}

GeosithAssistantResult levelWindTunnelAssistant(
    Level& level,
    const std::span<const std::int32_t> sectors,
    const WindTunnelOptions& options)
{
    GeosithAssistantResult res{};
    if ( sectors.empty() || sectors.size() > 64u )
    {
        res.error = "Select 1 to 64 sectors for wind tunnel setup.";
        return res;
    }
    if ( !std::isfinite(options.speed) || options.speed < 0.25 || options.speed > 100.0 )
    {
        res.error = "Wind tunnel speed must be finite and within [0.25, 100.0].";
        return res;
    }
    if ( !std::isfinite(options.direction.x)
        || !std::isfinite(options.direction.y)
        || !std::isfinite(options.direction.z) )
    {
        res.error = "Wind tunnel direction must be finite.";
        return res;
    }
    TVector unitDir = options.direction;
    if ( unitDir.Normalize() <= 1e-9 )
    {
        res.error = "Wind tunnel direction must be non-zero.";
        return res;
    }

    std::vector<std::int32_t> uniqueSectors{};
    std::unordered_set<std::int32_t> seen{};
    for ( const std::int32_t s : sectors )
    {
        if ( s < 0 || static_cast<std::size_t>(s) >= level.sectors.size() )
        {
            res.error = "Wind tunnel sector index is out of range.";
            return res;
        }
        if ( seen.insert(s).second )
        {
            uniqueSectors.push_back(s);
        }
    }

    Level candidate = level;
    for ( const std::int32_t s : uniqueSectors )
    {
        Sector& sec = candidate.sectors[static_cast<std::size_t>(s)];
        sec.thrust = unitDir.Scaled(options.speed);
        if ( candidate.kind == ProjectType::IJIM )
        {
            sec.flags |= SECF_IJIM_UseThrust;
        }
        if ( !options.ambientSound.empty() )
        {
            sec.sound = options.ambientSound;
            sec.soundVolume = 0.8;
        }
    }

    std::ostringstream cog;
    cog << "# red_wind.cog\n";
    cog << "symbols\n";
    cog << "message startup\n";
    for ( std::size_t i = 0; i < uniqueSectors.size(); ++i )
    {
        cog << "sector wind_sec_" << i << " nolink\n";
    }
    cog << "flex wind_speed=" << flexLit(options.speed) << "\n";
    cog << "vector wind_dir local\n";
    cog << "end\n";
    cog << "code\n";
    cog << "startup:\n";
    cog << "   wind_dir = " << vecLit(unitDir) << ";\n";
    for ( std::size_t i = 0; i < uniqueSectors.size(); ++i )
    {
        cog << "   if (wind_sec_" << i << " >= 0) SectorThrust(wind_sec_" << i << ", wind_dir, wind_speed);\n";
    }
    cog << "   return;\n";
    cog << "end\n";

    const std::string scriptName(kWindTunnelAssistantScript);
    const std::string scriptText = cog.str();
    if ( !validateGeneratedCogZeroWarnings(candidate, scriptName, scriptText, res.error) )
    {
        return res;
    }

    Cog& placed = candidate.newCog();
    placed.name = scriptName;
    for ( std::size_t i = 0; i < uniqueSectors.size(); ++i )
    {
        placed.values.push_back(makeCogPtrVal("wind_sec_" + std::to_string(i), CogType::sec, uniqueSectors[i]));
    }
    placed.values.push_back(makeCogFloatVal("wind_speed", options.speed));

    res.placedCogIndex = static_cast<std::int32_t>(candidate.cogs.size() - 1u);
    res.generatedScriptName = scriptName;
    res.generatedScriptText = scriptText;
    res.projectedDirections.push_back(unitDir);
    res.ok = true;
    level = std::move(candidate);
    return res;
}

GeosithAssistantResult levelHazardSectorAssistant(
    Level& level,
    const std::span<const std::int32_t> sectors,
    const HazardSectorOptions& options)
{
    GeosithAssistantResult res{};
    if ( sectors.empty() || sectors.size() > 64u )
    {
        res.error = "Select 1 to 64 sectors for hazard setup.";
        return res;
    }
    if ( !std::isfinite(options.damagePerTick) || !(options.damagePerTick > 0.0)
        || !std::isfinite(options.tickIntervalSec) || options.tickIntervalSec < 0.05 || options.tickIntervalSec > 60.0 )
    {
        res.error = "Hazard requires positive damagePerTick and tickIntervalSec in [0.05, 60.0].";
        return res;
    }

    std::vector<std::int32_t> uniqueSectors{};
    std::unordered_set<std::int32_t> seen{};
    for ( const std::int32_t s : sectors )
    {
        if ( s < 0 || static_cast<std::size_t>(s) >= level.sectors.size() )
        {
            res.error = "Hazard sector index is out of range.";
            return res;
        }
        if ( seen.insert(s).second )
        {
            uniqueSectors.push_back(s);
        }
    }

    Level candidate = level;

    std::string defaultMat{};
    std::int32_t dmgClass = 1;
    switch ( options.kind )
    {
        case HazardKind::Lava:
            defaultMat = "00fyfl01.mat";
            dmgClass = 2; // Energy / heat
            break;
        case HazardKind::Acid:
            defaultMat = "00tfuel.mat";
            dmgClass = 1; // Impact / chemical
            break;
        case HazardKind::Electricity:
            defaultMat = "";
            dmgClass = 2; // Electrical / energy
            break;
    }

    const std::string chosenMat = !options.overrideFloorMaterial.empty()
        ? options.overrideFloorMaterial
        : defaultMat;
    const std::int32_t matSlot = chosenMat.empty() ? -1 : ensureLevelMaterial(candidate, chosenMat);

    for ( const std::int32_t s : uniqueSectors )
    {
        Sector& sec = candidate.sectors[static_cast<std::size_t>(s)];
        if ( options.kind == HazardKind::Lava )
        {
            sec.flags &= ~SECF_Underwater; // Dry!
            sec.tint = { 0.85f, 0.15f, 0.05f, 1.0f };
        }
        else if ( options.kind == HazardKind::Acid )
        {
            sec.flags |= SECF_Underwater;
            sec.tint = { 0.55f, 0.75f, 0.10f, 1.0f };
            if ( sec.sound.empty() )
            {
                sec.sound = "00underwater.wav";
                sec.soundVolume = 0.7;
            }
        }
        else
        {
            sec.flags &= ~SECF_Underwater;
        }

        if ( matSlot >= 0 )
        {
            for ( Surface& surf : sec.surfaces )
            {
                if ( surf.adjoin.has_value() )
                {
                    // On Acid underwater boundary adjoins, draw translucent fuel surface
                    if ( options.kind == HazardKind::Acid )
                    {
                        const TVector n = surfaceCalcNormalNewell(sec, surf).Normalized();
                        if ( std::abs(n.z) > 0.7 )
                        {
                            surf.material = chosenMat;
                            surf.nMat = matSlot;
                            surf.geo = 4;
                            surf.faceFlags |= FF_DoubleSided | FF_Transluent;
                        }
                    }
                    continue;
                }
                const TVector n = surfaceCalcNormalNewell(sec, surf).Normalized();
                if ( n.z > 0.7 ) // Walkable floor
                {
                    surf.material = chosenMat;
                    surf.nMat = matSlot;
                }
            }
        }
    }

    const bool isElectric = options.kind == HazardKind::Electricity;
    const std::string sparkTpl = options.sparkTemplate.empty() ? "+sparks" : options.sparkTemplate;
    const std::string zapSnd = options.zapSound.empty() ? "forcefieldhit01.wav" : options.zapSound;

    std::ostringstream cog;
    cog << "# red_hazard.cog\n";
    cog << "symbols\n";
    cog << "message startup\n";
    cog << "message pulse\n";
    for ( std::size_t i = 0; i < uniqueSectors.size(); ++i )
    {
        cog << "sector haz_sec_" << i << " nolink\n";
    }
    cog << "flex dmg_tick=" << flexLit(options.damagePerTick) << "\n";
    cog << "flex interval=" << flexLit(options.tickIntervalSec) << "\n";
    cog << "int dmg_type=" << dmgClass << "\n";
    if ( isElectric )
    {
        cog << "template spark_tpl=" << sparkTpl << " local\n";
        cog << "sound zap_snd=" << zapSnd << " local\n";
    }
    cog << "int cur_sec=-1 local\n";
    cog << "int victim=-1 local\n";
    cog << "int next_v=-1 local\n";
    cog << "flex dealt=0.0 local\n";
    cog << "int fx_id=-1 local\n";
    cog << "end\n";
    cog << "code\n";
    cog << "startup:\n";
    cog << "   SetPulse(interval);\n";
    cog << "   return;\n";
    cog << "pulse:\n";
    for ( std::size_t i = 0; i < uniqueSectors.size(); ++i )
    {
        cog << "   cur_sec = haz_sec_" << i << ";\n";
        cog << "   call damage_sector;\n";
    }
    cog << "   return;\n";
    cog << "damage_sector:\n";
    cog << "   if (cur_sec < 0) return;\n";
    cog << "   victim = FirstThingInSector(cur_sec);\n";
    cog << "   while (victim >= 0) {\n";
    cog << "      next_v = NextThingInSector(victim);\n";
    cog << "      if (GetThingHealth(victim) > 0.0) {\n";
    cog << "         dealt = DamageThing(victim, dmg_tick, dmg_type, victim);\n";
    if ( isElectric )
    {
        cog << "         fx_id = CreateThing(spark_tpl, victim);\n";
        cog << "         fx_id = PlaySoundThing(zap_snd, victim, 1.0, -1.0, -1.0, 0);\n";
    }
    cog << "      }\n";
    cog << "      victim = next_v;\n";
    cog << "   }\n";
    cog << "   return;\n";
    cog << "end\n";

    const std::string scriptName(kHazardSectorAssistantScript);
    const std::string scriptText = cog.str();
    if ( !validateGeneratedCogZeroWarnings(candidate, scriptName, scriptText, res.error) )
    {
        return res;
    }

    Cog& placed = candidate.newCog();
    placed.name = scriptName;
    for ( std::size_t i = 0; i < uniqueSectors.size(); ++i )
    {
        placed.values.push_back(makeCogPtrVal("haz_sec_" + std::to_string(i), CogType::sec, uniqueSectors[i]));
    }
    placed.values.push_back(makeCogFloatVal("dmg_tick", options.damagePerTick));
    placed.values.push_back(makeCogFloatVal("interval", options.tickIntervalSec));
    placed.values.push_back(makeCogIntVal("dmg_type", dmgClass));

    res.placedCogIndex = static_cast<std::int32_t>(candidate.cogs.size() - 1u);
    res.generatedScriptName = scriptName;
    res.generatedScriptText = scriptText;
    res.ok = true;
    level = std::move(candidate);
    return res;
}

GeosithAssistantResult levelTeleporterAssistant(
    Level& level,
    const TeleporterAssistantOptions& options)
{
    GeosithAssistantResult res{};
    if ( !std::isfinite(options.triggerRadius) || options.triggerRadius <= 0.02 || options.triggerRadius > 5.0 )
    {
        res.error = "Teleporter triggerRadius must be in (0.02, 5.0] JKU.";
        return res;
    }

    Level candidate = level;
    std::int32_t padA = options.padAThing;
    std::int32_t padB = options.padBThing;

    if ( padA >= 0 )
    {
        if ( static_cast<std::size_t>(padA) >= candidate.things.size() )
        {
            res.error = "padAThing index is out of range.";
            return res;
        }
    }
    else
    {
        if ( options.sectorA < 0 || static_cast<std::size_t>(options.sectorA) >= candidate.sectors.size() )
        {
            res.error = "Teleporter sectorA is out of range.";
            return res;
        }
        Thing& a = candidate.newThing();
        a.templateName = "ghost";
        a.name = "ghost";
        a.sector = options.sectorA;
        a.x = options.positionA.x;
        a.y = options.positionA.y;
        a.z = options.positionA.z;
        a.yaw = options.yawA;
        padA = static_cast<std::int32_t>(candidate.things.size() - 1u);
    }

    if ( padB >= 0 )
    {
        if ( static_cast<std::size_t>(padB) >= candidate.things.size() )
        {
            res.error = "padBThing index is out of range.";
            return res;
        }
    }
    else
    {
        if ( options.sectorB < 0 || static_cast<std::size_t>(options.sectorB) >= candidate.sectors.size() )
        {
            res.error = "Teleporter sectorB is out of range.";
            return res;
        }
        Thing& b = candidate.newThing();
        b.templateName = "ghost";
        b.name = "ghost";
        b.sector = options.sectorB;
        b.x = options.positionB.x;
        b.y = options.positionB.y;
        b.z = options.positionB.z;
        b.yaw = options.yawB;
        padB = static_cast<std::int32_t>(candidate.things.size() - 1u);
    }

    if ( padA == padB )
    {
        res.error = "Teleporter padA and padB must be two distinct Things.";
        return res;
    }

    const Thing& thA = candidate.things[static_cast<std::size_t>(padA)];
    const Thing& thB = candidate.things[static_cast<std::size_t>(padB)];
    const TVector pA{ thA.x, thA.y, thA.z };
    const TVector pB{ thB.x, thB.y, thB.z };
    const double padDist = pA.Distance(pB);
    if ( !std::isfinite(padDist) || padDist < 0.5 - 1e-6 )
    {
        res.error = "Teleporter pads must be at least 0.5 JKU apart.";
        return res;
    }

    double exitRadius = options.exitHysteresisRadius;
    if ( exitRadius <= 0.0 )
    {
        exitRadius = std::min(padDist - 0.05, std::max(options.triggerRadius + 0.08, options.triggerRadius * 1.5));
    }
    if ( !(exitRadius > options.triggerRadius) || exitRadius >= padDist )
    {
        res.error = "exitHysteresisRadius must be strictly between triggerRadius and the inter-pad distance.";
        return res;
    }

    const std::string sparkTpl = options.sparkTemplate.empty() ? "+telesparks" : options.sparkTemplate;
    const std::string tpSnd = options.teleportSound.empty() ? "ForceThrow01.wav" : options.teleportSound;

    std::ostringstream cog;
    cog << "# red_teleport.cog\n";
    cog << "symbols\n";
    cog << "message startup\n";
    cog << "message pulse\n";
    cog << "thing pad_a nolink\n";
    cog << "thing pad_b nolink\n";
    cog << "int two_way=" << (options.twoWay ? 1 : 0) << "\n";
    cog << "flex trig_rad=" << flexLit(options.triggerRadius) << "\n";
    cog << "flex exit_rad=" << flexLit(exitRadius) << "\n";
    cog << "template fx_tpl=" << sparkTpl << " local\n";
    cog << "sound tp_snd=" << tpSnd << " local\n";
    cog << "int player=-1 local\n";
    cog << "int lock_a=0 local\n";
    cog << "int lock_b=0 local\n";
    cog << "flex dist_a=0.0 local\n";
    cog << "flex dist_b=0.0 local\n";
    cog << "int dummy=0 local\n";
    cog << "end\n";
    cog << "code\n";
    cog << "startup:\n";
    cog << "   player = GetLocalPlayerThing();\n";
    cog << "   SetPulse(0.05);\n";
    cog << "   return;\n";
    cog << "pulse:\n";
    cog << "   if (player < 0) player = GetLocalPlayerThing();\n";
    cog << "   if (player < 0) return;\n";
    cog << "   if ((pad_a < 0) || (pad_b < 0)) return;\n";
    cog << "   dist_a = VectorDist(GetThingPos(player), GetThingPos(pad_a));\n";
    cog << "   dist_b = VectorDist(GetThingPos(player), GetThingPos(pad_b));\n";
    cog << "   if (dist_a > exit_rad) lock_a = 0;\n";
    cog << "   if (dist_b > exit_rad) lock_b = 0;\n";
    cog << "   if ((dist_a <= trig_rad) && (lock_a == 0)) {\n";
    cog << "      lock_a = 1;\n";
    cog << "      if (two_way != 0) lock_b = 1;\n";
    cog << "      TeleportThing(player, pad_b);\n";
    cog << "      dummy = SetThingPos(player, GetThingPos(pad_b));\n";
    cog << "      dummy = CreateThing(fx_tpl, pad_b);\n";
    cog << "      dummy = PlaySoundThing(tp_snd, pad_b, 1.0, -1.0, -1.0, 0);\n";
    cog << "      return;\n";
    cog << "   }\n";
    cog << "   if ((two_way != 0) && (dist_b <= trig_rad) && (lock_b == 0)) {\n";
    cog << "      lock_b = 1;\n";
    cog << "      lock_a = 1;\n";
    cog << "      TeleportThing(player, pad_a);\n";
    cog << "      dummy = SetThingPos(player, GetThingPos(pad_a));\n";
    cog << "      dummy = CreateThing(fx_tpl, pad_a);\n";
    cog << "      dummy = PlaySoundThing(tp_snd, pad_a, 1.0, -1.0, -1.0, 0);\n";
    cog << "      return;\n";
    cog << "   }\n";
    cog << "   return;\n";
    cog << "end\n";

    const std::string scriptName(kTeleporterAssistantScript);
    const std::string scriptText = cog.str();
    if ( !validateGeneratedCogZeroWarnings(candidate, scriptName, scriptText, res.error) )
    {
        return res;
    }

    Cog& placed = candidate.newCog();
    placed.name = scriptName;
    placed.values = {
        makeCogPtrVal("pad_a", CogType::thing, padA),
        makeCogPtrVal("pad_b", CogType::thing, padB),
        makeCogIntVal("two_way", options.twoWay ? 1 : 0),
        makeCogFloatVal("trig_rad", options.triggerRadius),
        makeCogFloatVal("exit_rad", exitRadius),
    };

    res.placedCogIndex = static_cast<std::int32_t>(candidate.cogs.size() - 1u);
    res.padAThing = padA;
    res.padBThing = padB;
    res.generatedScriptName = scriptName;
    res.generatedScriptText = scriptText;
    res.ok = true;
    level = std::move(candidate);
    return res;
}

AssistantCheck verifyGeosithAssistantCog(
    const Level& level,
    const GeosithAssistantKind kind,
    const std::int32_t cogIndex,
    const std::string_view scriptText,
    const assets::CogPreflightTarget target)
{
    AssistantCheck check{};
    if ( cogIndex < 0 || static_cast<std::size_t>(cogIndex) >= level.cogs.size() )
    {
        check.expectations.push_back("failed: placed COG index out of range");
        return check;
    }

    const Cog& placed = level.cogs[static_cast<std::size_t>(cogIndex)];
    const assets::CogCompileResult compiled = assets::compileCog(placed.name, scriptText, target);
    const bool zeroDiag = compiled.loads
        && compiled.count(assets::CogDiagnosticSeverity::error) == 0
        && compiled.count(assets::CogDiagnosticSeverity::warning) == 0;
    check.expectations.push_back(zeroDiag
        ? "ok: compileCog passed with 0 errors and 0 warnings"
        : "failed: compileCog emitted diagnostics");
    if ( !zeroDiag )
    {
        return check;
    }

    const assets::CogSchema schema = assets::parseCogSchema(placed.name, scriptText);
    const std::vector<assets::CogRuntimeBinding> bindings = placedCogRuntimeBindings(level, cogIndex, schema);

    assets::CogWorld world = assets::cogWorldFromLevel(level);
    // Ensure a valid local player exists in the simulated world.
    if ( world.player < 0 )
    {
        assets::CogWorldThing player{};
        player.name = "walkplayer";
        player.templateName = "walkplayer";
        player.sector = 0;
        player.health = 100.0;
        world.things.push_back(player);
        world.player = static_cast<std::int32_t>(world.things.size() - 1u);
    }

    // For hazard tests, place the player inside the first hazard sector before starting runtime.
    if ( kind == GeosithAssistantKind::HazardSector )
    {
        for ( const auto& b : bindings )
        {
            if ( b.symbol == "haz_sec_0" )
            {
                const std::int32_t secIdx = b.value.type == assets::CogRuntimeValue::Type::String
                    ? static_cast<std::int32_t>(std::strtol(b.value.text.c_str(), nullptr, 10))
                    : b.value.i;
                world.things[static_cast<std::size_t>(world.player)].sector = secIdx;
                break;
            }
        }
    }
    else if ( kind == GeosithAssistantKind::Teleporter )
    {
        for ( const auto& b : bindings )
        {
            if ( b.symbol == "pad_a" )
            {
                const std::int32_t padIdx = b.value.type == assets::CogRuntimeValue::Type::String
                    ? static_cast<std::int32_t>(std::strtol(b.value.text.c_str(), nullptr, 10))
                    : b.value.i;
                if ( padIdx >= 0 && static_cast<std::size_t>(padIdx) < world.things.size() )
                {
                    world.things[static_cast<std::size_t>(world.player)].position =
                        world.things[static_cast<std::size_t>(padIdx)].position;
                    world.things[static_cast<std::size_t>(world.player)].sector =
                        world.things[static_cast<std::size_t>(padIdx)].sector;
                }
                break;
            }
        }
    }

    assets::CogRuntime runtime(std::move(world), target);
    std::string addErr{};
    const std::int32_t rtCog = runtime.addCog(compiled, placed.name, bindings, addErr);
    if ( rtCog < 0 )
    {
        check.expectations.push_back("failed: CogRuntime::addCog refused script: " + addErr);
        return check;
    }

    bool behaviorOk = false;
    switch ( kind )
    {
        case GeosithAssistantKind::DestructibleWall:
        {
            const auto wallSym = runtime.symbolValue(rtCog, "wall_obj");
            const std::int32_t wallIdx = wallSym ? wallSym->i : -1;
            const std::size_t thingsBefore = runtime.world().things.size();
            // 1. Blaster bolt (DamageClass 0x2) must be ignored!
            runtime.damageThing(wallIdx, 50.0f, 0x2, runtime.world().player);
            const bool survivedBlaster = wallIdx >= 0
                && !runtime.world().things[static_cast<std::size_t>(wallIdx)].destroyed
                && runtime.world().things.size() == thingsBefore;
            check.expectations.push_back(survivedBlaster
                ? "ok: blaster bolt (0x2) ignored by destructible wall"
                : "failed: blaster bolt broke destructible wall");

            // 2. Lightsaber slash (DamageClass 0x8) shatters wall and spawns debris shards!
            runtime.damageThing(wallIdx, 50.0f, 0x8, runtime.world().player);
            const bool shatteredBySaber = wallIdx >= 0
                && runtime.world().things[static_cast<std::size_t>(wallIdx)].destroyed
                && runtime.world().things.size() > thingsBefore;
            check.expectations.push_back(shatteredBySaber
                ? "ok: lightsaber (0x8) shattered wall and spawned debris shards"
                : "failed: lightsaber did not shatter wall");
            behaviorOk = survivedBlaster && shatteredBySaber;
            break;
        }
        case GeosithAssistantKind::SlashGrate:
        {
            const auto grateSym = runtime.symbolValue(rtCog, "grate");
            const auto backSym = runtime.symbolValue(rtCog, "grateback");
            const std::int32_t gFront = grateSym ? grateSym->i : -1;
            const std::int32_t gBack = backSym ? backSym->i : -1;

            // 1. Blaster bolt (0x2) on grate surface is ignored
            (void)runtime.sendMessage(rtCog, "damaged", 6, gFront, 3, runtime.world().player, { 30.0f, 2.0f, 0.0f, 0.0f });
            const bool blockedAfterBlaster = gFront >= 0 && gBack >= 0
                && runtime.world().surfaces[static_cast<std::size_t>(gFront)].cel == 0
                && (runtime.world().surfaces[static_cast<std::size_t>(gFront)].adjoinFlags & 2u) == 0u;
            check.expectations.push_back(blockedAfterBlaster
                ? "ok: blaster bolt (0x2) ignored by slash grate"
                : "failed: blaster bolt cut slash grate");

            // 2. Lightsaber slash (0x8) opens both sides of grate adjoin and sets cel 1
            (void)runtime.sendMessage(rtCog, "damaged", 6, gFront, 3, runtime.world().player, { 30.0f, 8.0f, 0.0f, 0.0f });
            const bool openedAfterSaber = gFront >= 0 && gBack >= 0
                && runtime.world().surfaces[static_cast<std::size_t>(gFront)].cel == 1
                && runtime.world().surfaces[static_cast<std::size_t>(gBack)].cel == 1
                && (runtime.world().surfaces[static_cast<std::size_t>(gFront)].adjoinFlags & 2u) != 0u
                && (runtime.world().surfaces[static_cast<std::size_t>(gBack)].adjoinFlags & 2u) != 0u
                && (runtime.world().surfaces[static_cast<std::size_t>(gFront)].flags & 4u) == 0u;
            check.expectations.push_back(openedAfterSaber
                ? "ok: lightsaber (0x8) cut grate, set cel 1, and enabled SAF_Move on both sides"
                : "failed: lightsaber did not open slash grate");
            behaviorOk = blockedAfterBlaster && openedAfterSaber;
            break;
        }
        case GeosithAssistantKind::Conveyor:
        {
            runtime.startup();
            bool sawSlideWall = false;
            for ( const auto& ev : runtime.events() )
            {
                if ( ev.text.find("slidewall") != std::string::npos || ev.text.find("SlideWall") != std::string::npos )
                {
                    sawSlideWall = true;
                    break;
                }
            }
            check.expectations.push_back(sawSlideWall
                ? "ok: startup executed SlideWall for conveyor surfaces"
                : "failed: SlideWall was not called on startup");
            behaviorOk = sawSlideWall;
            break;
        }
        case GeosithAssistantKind::WindTunnel:
        {
            runtime.startup();
            bool sawThrust = false;
            for ( const auto& ev : runtime.events() )
            {
                if ( ev.text.find("sectorthrust") != std::string::npos || ev.text.find("SectorThrust") != std::string::npos )
                {
                    sawThrust = true;
                    break;
                }
            }
            check.expectations.push_back(sawThrust
                ? "ok: startup executed SectorThrust for wind tunnel sectors"
                : "failed: SectorThrust was not called on startup");
            behaviorOk = sawThrust;
            break;
        }
        case GeosithAssistantKind::HazardSector:
        {
            const double startHealth = runtime.world().things[static_cast<std::size_t>(runtime.world().player)].health;
            runtime.startup();
            runtime.advance(1.2, 0.05);
            const double endHealth = runtime.world().things[static_cast<std::size_t>(runtime.world().player)].health;
            behaviorOk = endHealth < startHealth;
            check.expectations.push_back(behaviorOk
                ? "ok: periodic pulse damaged occupant in hazard sector"
                : "failed: hazard pulse did not damage occupant");
            break;
        }
        case GeosithAssistantKind::Teleporter:
        {
            runtime.startup();
            const auto padASym = runtime.symbolValue(rtCog, "pad_a");
            const auto padBSym = runtime.symbolValue(rtCog, "pad_b");
            const std::int32_t padA = padASym ? padASym->i : -1;
            const std::int32_t padB = padBSym ? padBSym->i : -1;
            if ( padA >= 0 && padB >= 0 )
            {
                const auto posB = runtime.world().things[static_cast<std::size_t>(padB)].position;
                // Advance 0.5s while player starts at padA (or move player onto padA via world setup):
                runtime.advance(0.6, 0.05);
                const auto afterPos = runtime.world().things[static_cast<std::size_t>(runtime.world().player)].position;
                const double distToB = std::sqrt(
                    (afterPos[0] - posB[0]) * (afterPos[0] - posB[0]) +
                    (afterPos[1] - posB[1]) * (afterPos[1] - posB[1]) +
                    (afterPos[2] - posB[2]) * (afterPos[2] - posB[2]));
                std::size_t teleportCount = 0;
                for ( const auto& ev : runtime.events() )
                {
                    if ( ev.text.find("SetThingPos") != std::string::npos )
                    {
                        ++teleportCount;
                    }
                }
                behaviorOk = (distToB < 1e-3 && teleportCount == 1u);
                check.expectations.push_back(behaviorOk
                    ? "ok: teleporter moved player once to pad_b and held hysteresis lock without ping-pong"
                    : "failed: teleporter did not transport cleanly once");
            }
            break;
        }
    }

    for ( const auto& ev : runtime.events() )
    {
        if ( ev.kind == "unsimulated" )
        {
            check.unsimulated.push_back(ev.text);
        }
        check.timeline.push_back(ev.kind + ": " + ev.text);
    }
    check.passed = zeroDiag && behaviorOk;
    return check;
}

} // namespace sed::level
