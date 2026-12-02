#include "sed/level/scatter_and_arrays.hpp"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <limits>
#include <map>
#include <numbers>
#include <set>
#include <sstream>
#include <utility>

#include "sed/level/cog_logical_bindings.hpp"
#include "sed/level/geometry.hpp"
#include "sed/level/transform.hpp"
#include "sed/text.hpp"
#include "sed/values.hpp"

namespace sed::level
{

namespace
{

class SplitMix64
{
public:
    explicit constexpr SplitMix64(const std::uint64_t seed) noexcept
        : state_(seed)
    {
    }

    constexpr std::uint64_t nextU64() noexcept
    {
        std::uint64_t z = (state_ += 0x9E3779B97F4A7C15ULL);
        z = (z ^ (z >> 30U)) * 0xBF58476D1CE4E5B9ULL;
        z = (z ^ (z >> 27U)) * 0x94D049BB133111EBULL;
        return z ^ (z >> 31U);
    }

    /** Uniform double in `[0, 1)` bit-identical across all IEEE-754 platforms/STLs. */
    double nextUnit() noexcept
    {
        return static_cast<double>(nextU64() >> 11U) * 0x1.0p-53;
    }

    double nextRange(const double lo, const double hi) noexcept
    {
        return lo + (hi - lo) * nextUnit();
    }

private:
    std::uint64_t state_{};
};

double wrapDegrees360(double deg) noexcept
{
    if (!std::isfinite(deg))
    {
        return 0.0;
    }
    deg = std::fmod(deg, 360.0);
    if (deg < 0.0)
    {
        deg += 360.0;
    }
    if (std::abs(deg - 360.0) < 1e-12)
    {
        deg = 0.0;
    }
    return deg;
}

std::optional<double> tryLookupTemplateDouble(
    const Level& level,
    const assets::Templates* catalog,
    const std::string_view tplName,
    const std::string_view fieldName) noexcept
{
    // Check level-local templates first (walking parent links up to 16 hops), then catalog.
    std::string_view cur = text::trimView(tplName);
    for (int hop = 0; hop < 16 && !cur.empty() && !text::iequalsAscii(cur, "none"); ++hop)
    {
        const ThingTemplate* localFound = nullptr;
        for (auto it = level.templates.rbegin(); it != level.templates.rend(); ++it)
        {
            if (text::iequalsAscii(text::trimView(it->name), cur))
            {
                localFound = &(*it);
                break;
            }
        }
        if (localFound != nullptr)
        {
            for (auto vit = localFound->values.rbegin(); vit != localFound->values.rend(); ++vit)
            {
                if (text::iequalsAscii(vit->name, fieldName))
                {
                    if (vit->type == ValueType::floating || vit->type == ValueType::integer)
                    {
                        return vit->type == ValueType::floating
                            ? vit->floatValue
                            : static_cast<double>(vit->intValue);
                    }
                    if (const auto parsed = text::parseDouble(vit->asString()))
                    {
                        return *parsed;
                    }
                }
            }
            cur = text::trimView(localFound->parent);
            continue;
        }
        break;
    }

    if (catalog != nullptr)
    {
        if (const TplValue* v = catalog->findField(tplName, fieldName))
        {
            if (v->type == ValueType::floating || v->type == ValueType::integer)
            {
                return v->type == ValueType::floating
                    ? v->floatValue
                    : static_cast<double>(v->intValue);
            }
            if (const auto parsed = text::parseDouble(v->asString()))
            {
                return *parsed;
            }
        }
    }
    return std::nullopt;
}

double resolveTemplateMoveRadius(
    const Level& level,
    const assets::Templates* catalog,
    const std::string_view tplName,
    const double fallbackRadius)
{
    if (const auto ms = tryLookupTemplateDouble(level, catalog, tplName, "movesize"))
    {
        if (std::isfinite(*ms) && *ms > 0.0)
        {
            return *ms;
        }
    }
    if (const auto sz = tryLookupTemplateDouble(level, catalog, tplName, "size"))
    {
        if (std::isfinite(*sz) && *sz > 0.0)
        {
            return *sz;
        }
    }
    return std::max(0.0, fallbackRadius);
}

double resolveThingMoveRadius(
    const Level& level,
    const assets::Templates* catalog,
    const Thing& thing,
    const double fallbackRadius)
{
    for (auto it = thing.values.rbegin(); it != thing.values.rend(); ++it)
    {
        if (text::iequalsAscii(it->name, "movesize") || text::iequalsAscii(it->name, "size"))
        {
            if (it->type == ValueType::floating && it->floatValue > 0.0)
            {
                return it->floatValue;
            }
            if (const auto parsed = text::parseDouble(it->asString()))
            {
                if (*parsed > 0.0)
                {
                    return *parsed;
                }
            }
        }
    }
    const std::string_view tpl = !thing.templateName.empty() ? thing.templateName : thing.name;
    return resolveTemplateMoveRadius(level, catalog, tpl, fallbackRadius);
}

TVector buildSurfaceAlignedPyr(const TVector& unitInwardNormal, const double localYawDegrees) noexcept
{
    // Base tangent frame on the surface plane with uvec = unitInwardNormal.
    const TVector refForward = (std::abs(unitInwardNormal.y) < 0.9)
        ? TVector{ 0.0, 1.0, 0.0 }
        : TVector{ 1.0, 0.0, 0.0 };
    TVector baseForward = refForward.Sub(unitInwardNormal.Scaled(refForward.Dot(unitInwardNormal))).Normalized();
    if (baseForward.LengthSqr() < 0.5)
    {
        baseForward = TVector{ 0.0, 0.0, 1.0 }
            .Sub(unitInwardNormal.Scaled(unitInwardNormal.z)).Normalized();
    }
    const TVector baseRight = baseForward.Cross(unitInwardNormal).Normalized();

    const double yawRad = DegToRad(localYawDegrees);
    const double cy = std::cos(yawRad);
    const double sy = std::sin(yawRad);
    // Positive Sith yaw rotates forward (+Y) toward -X (left-handed/CCW around +Z: lvec = -sinY * r0 + cosY * f0).
    const TVector lvec = baseForward.Scaled(cy).Sub(baseRight.Scaled(sy)).Normalized();
    const TVector rvec = lvec.Cross(unitInwardNormal).Normalized();
    return extractQuadrantSafeSithPyr(rvec, lvec, unitInwardNormal);
}

double pointToSegmentDistance3D(const TVector& p, const TVector& a, const TVector& b) noexcept
{
    const TVector ab = b.Sub(a);
    const double len2 = ab.LengthSqr();
    if (len2 <= 1e-16)
    {
        return p.Distance(a);
    }
    const double t = std::clamp(p.Sub(a).Dot(ab) / len2, 0.0, 1.0);
    return p.Distance(a.Add(ab.Scaled(t)));
}

std::string formatIndexedName(const std::string_view prefix, const std::size_t index)
{
    std::ostringstream oss;
    oss << (prefix.empty() ? "item" : prefix) << '_'
        << std::setw(3) << std::setfill('0') << index;
    return oss.str();
}

} // namespace

TVector extractQuadrantSafeSithPyr(
    const TVector& rvec,
    const TVector& lvec,
    const TVector& uvec) noexcept
{
    const double cosX = std::hypot(lvec.x, lvec.y);
    double pch = 0.0;
    double yaw = 0.0;
    double rol = 0.0;
    if (cosX > 1e-8)
    {
        pch = RadToDeg(std::atan2(lvec.z, cosX));
        yaw = RadToDeg(std::atan2(-lvec.x, lvec.y));
        rol = RadToDeg(std::atan2(-rvec.z, uvec.z));
    }
    else
    {
        rol = 0.0;
        pch = (lvec.z >= 0.0) ? 90.0 : -90.0;
        yaw = RadToDeg(std::atan2(rvec.y, rvec.x));
    }
    return { wrapDegrees360(pch), wrapDegrees360(yaw), wrapDegrees360(rol) };
}

SurfaceScatterPlan planSurfaceScatterBrush(
    const Level& level,
    const assets::Templates* const templates,
    const SurfaceScatterOptions& options)
{
    SurfaceScatterPlan plan{};
    plan.expectedInitialThingCount = level.things.size();
    plan.layer = options.layer;
    plan.schemaResolver = options.schemaResolver;

    if (options.surfaces.empty())
    {
        plan.failure = WorkbenchFailure{ "emptySurfaces", "Scatter brush requires at least one target surface." };
        return plan;
    }
    if (options.templateNames.empty())
    {
        plan.failure = WorkbenchFailure{ "emptyTemplates", "Scatter brush requires at least one template name." };
        return plan;
    }
    for (const std::string& tpl : options.templateNames)
    {
        if (text::trimView(tpl).empty())
        {
            plan.failure = WorkbenchFailure{ "badTemplate", "Template names must not be empty." };
            return plan;
        }
    }
    if (options.targetCount == 0 || options.targetCount > kMaxPlacementPatchOutputs)
    {
        plan.failure = WorkbenchFailure{ "badCount", "Scatter targetCount must be in 1..1024." };
        return plan;
    }
    if (!std::isfinite(options.maxSlopeDegrees) || options.maxSlopeDegrees < 0.0 || options.maxSlopeDegrees > 180.0
        || !std::isfinite(options.wallMargin) || options.wallMargin < 0.0
        || !std::isfinite(options.minSpacing) || options.minSpacing < 0.0
        || !std::isfinite(options.defaultMoveRadius) || options.defaultMoveRadius < 0.0
        || !std::isfinite(options.supportOffset))
    {
        plan.failure = WorkbenchFailure{ "badOptions", "Scatter numeric parameters must be finite and non-negative." };
        return plan;
    }

    if (!level.cogs.empty())
    {
        if (!options.schemaResolver.has_value())
        {
            plan.failure = WorkbenchFailure{
                "missingCogSchemaResolver",
                "Level contains placed COGs; supply schemaResolver to validate Thing appends."
            };
            return plan;
        }
        if (const auto cogErr = validateThingAppend(level, *options.schemaResolver))
        {
            plan.failure = WorkbenchFailure{ cogErr->code, cogErr->message };
            return plan;
        }
    }

    const double minNormalZ = std::cos(DegToRad(options.maxSlopeDegrees));

    struct ScatterTriangle
    {
        SurfaceRef surfRef{};
        TVector a{}, b{}, c{};
        TVector inwardNormal{};
        double cumulativeArea{};
        std::size_t polyIndex{};
    };
    struct HostPolygon
    {
        SurfaceRef ref{};
        std::vector<TVector> verts{};
        TVector inwardNormal{};
        std::vector<std::pair<TVector, TVector>> portalEdges{};
    };

    std::vector<HostPolygon> hostPolys;
    std::vector<ScatterTriangle> triangles;
    double totalArea = 0.0;
    std::set<std::pair<std::int32_t, std::int32_t>> seenSurfs;

    for (const SurfaceRef ref : options.surfaces)
    {
        if (!seenSurfs.emplace(ref.sector, ref.surface).second)
        {
            continue;
        }
        if (ref.sector < 0 || static_cast<std::size_t>(ref.sector) >= level.sectors.size())
        {
            continue;
        }
        const Sector& sec = level.sectors[static_cast<std::size_t>(ref.sector)];
        if (ref.surface < 0 || static_cast<std::size_t>(ref.surface) >= sec.surfaces.size())
        {
            continue;
        }
        const Surface& surf = sec.surfaces[static_cast<std::size_t>(ref.surface)];
        if (surf.adjoin.has_value() || surf.vertices.size() < 3)
        {
            continue;
        }

        TVector n = surf.normal;
        double nLen = n.Length();
        if (!std::isfinite(nLen) || nLen < 1e-6)
        {
            n = surfaceCalcNormalNewell(sec, surf);
            nLen = n.Length();
        }
        if (!std::isfinite(nLen) || nLen < 1e-6)
        {
            continue;
        }
        const TVector unitN = n.Scaled(1.0 / nLen);
        if (unitN.z < minNormalZ - 1e-9)
        {
            ++plan.rejectedSlope;
            continue;
        }

        HostPolygon hp{};
        hp.ref = ref;
        hp.inwardNormal = unitN;
        bool validVerts = true;
        for (const std::int32_t vi : surf.vertices)
        {
            if (vi < 0 || static_cast<std::size_t>(vi) >= sec.vertices.size())
            {
                validVerts = false;
                break;
            }
            const Vertex& v = sec.vertices[static_cast<std::size_t>(vi)];
            hp.verts.push_back({ v.x, v.y, v.z });
        }
        if (!validVerts || hp.verts.size() < 3)
        {
            continue;
        }

        // Also gather portal edges in the same sector so portal clearance is honored!
        for (const Surface& other : sec.surfaces)
        {
            if (!other.adjoin.has_value() || other.vertices.size() < 2)
            {
                continue;
            }
            for (std::size_t k = 0; k < other.vertices.size(); ++k)
            {
                const std::int32_t ia = other.vertices[k];
                const std::int32_t ib = other.vertices[(k + 1) % other.vertices.size()];
                if (ia >= 0 && ib >= 0
                    && static_cast<std::size_t>(ia) < sec.vertices.size()
                    && static_cast<std::size_t>(ib) < sec.vertices.size())
                {
                    const Vertex& va = sec.vertices[static_cast<std::size_t>(ia)];
                    const Vertex& vb = sec.vertices[static_cast<std::size_t>(ib)];
                    hp.portalEdges.push_back({ { va.x, va.y, va.z }, { vb.x, vb.y, vb.z } });
                }
            }
        }

        const std::size_t polyIdx = hostPolys.size();
        for (std::size_t k = 1; k + 1 < hp.verts.size(); ++k)
        {
            const TVector e1 = hp.verts[k].Sub(hp.verts[0]);
            const TVector e2 = hp.verts[k + 1].Sub(hp.verts[0]);
            const double triArea = 0.5 * e1.Cross(e2).Length();
            if (triArea <= 1e-10)
            {
                continue;
            }
            totalArea += triArea;
            triangles.push_back(ScatterTriangle{
                ref, hp.verts[0], hp.verts[k], hp.verts[k + 1], unitN, totalArea, polyIdx
            });
        }
        hostPolys.push_back(std::move(hp));
    }

    if (triangles.empty() || totalArea <= 1e-10)
    {
        // Zero eligible sloped surfaces is a valid 0-placement plan (not a hard error).
        return plan;
    }

    // Precompute existing Thing collision spheres.
    struct SphereObstacle
    {
        TVector pos{};
        double radius{};
    };
    std::vector<SphereObstacle> obstacles;
    obstacles.reserve(level.things.size() + options.targetCount);
    for (const Thing& existing : level.things)
    {
        obstacles.push_back({
            { existing.x, existing.y, existing.z },
            resolveThingMoveRadius(level, templates, existing, options.defaultMoveRadius)
        });
    }

    std::vector<double> tplRadii(options.templateNames.size());
    for (std::size_t i = 0; i < options.templateNames.size(); ++i)
    {
        tplRadii[i] = resolveTemplateMoveRadius(
            level, templates, options.templateNames[i], options.defaultMoveRadius);
    }

    SplitMix64 rng(options.seed);
    const std::size_t maxTrials =
        std::max<std::size_t>(options.targetCount, options.targetCount * std::max<std::size_t>(1, options.maxAttemptsPerSample));

    const bool useBrushSphere = (std::isfinite(options.brushRadius) && options.brushRadius > 0.0);
    const double brushR2 = useBrushSphere ? (options.brushRadius * options.brushRadius) : 0.0;

    for (std::size_t trial = 0; trial < maxTrials && plan.placements.size() < options.targetCount; ++trial)
    {
        // 1. Area-weighted triangle pick
        const double areaPick = rng.nextUnit() * totalArea;
        const auto triIt = std::lower_bound(
            triangles.begin(),
            triangles.end(),
            areaPick,
            [](const ScatterTriangle& t, const double v) noexcept { return t.cumulativeArea < v; });
        const ScatterTriangle& tri = (triIt != triangles.end()) ? *triIt : triangles.back();

        // 2. Uniform point inside triangle via sqrt(r1)
        const double r1 = std::sqrt(rng.nextUnit());
        const double r2 = rng.nextUnit();
        const double wA = 1.0 - r1;
        const double wB = r1 * (1.0 - r2);
        const double wC = r1 * r2;
        const TVector surfPt{
            tri.a.x * wA + tri.b.x * wB + tri.c.x * wC,
            tri.a.y * wA + tri.b.y * wB + tri.c.y * wC,
            tri.a.z * wA + tri.b.z * wB + tri.c.z * wC
        };

        if (useBrushSphere && surfPt.DistanceSqr(options.brushCenter) > brushR2)
        {
            continue;
        }

        // 3. Pick template & random yaw deterministically
        const std::size_t tplIdx =
            static_cast<std::size_t>(rng.nextU64() % static_cast<std::uint64_t>(options.templateNames.size()));
        const double moveRadius = tplRadii[tplIdx];
        const double localYaw = rng.nextRange(options.minYawDegrees, options.maxYawDegrees);

        // 4. Polygon boundary & portal setback check: d_edge >= moveRadius + wallMargin
        const HostPolygon& hp = hostPolys[tri.polyIndex];
        const double requiredEdgeDist = moveRadius + options.wallMargin;
        bool tooCloseToEdge = false;
        for (std::size_t e = 0; e < hp.verts.size(); ++e)
        {
            const TVector& ea = hp.verts[e];
            const TVector& eb = hp.verts[(e + 1) % hp.verts.size()];
            if (pointToSegmentDistance3D(surfPt, ea, eb) < requiredEdgeDist)
            {
                tooCloseToEdge = true;
                break;
            }
        }
        if (!tooCloseToEdge)
        {
            for (const auto& [pa, pb] : hp.portalEdges)
            {
                if (pointToSegmentDistance3D(surfPt, pa, pb) < requiredEdgeDist)
                {
                    tooCloseToEdge = true;
                    break;
                }
            }
        }
        if (tooCloseToEdge)
        {
            ++plan.rejectedEdgeMargin;
            continue;
        }

        // 5. Compute supported 3D Thing origin & verify sectorContainsPoint!
        const double supportHeight = std::max(1e-3, moveRadius + options.supportOffset);
        const TVector thingPos = surfPt.Add(hp.inwardNormal.Scaled(supportHeight));
        const Sector& hostSec = level.sectors[static_cast<std::size_t>(hp.ref.sector)];
        if (!sectorContainsPoint(hostSec, thingPos.x, thingPos.y, thingPos.z))
        {
            ++plan.rejectedContainment;
            continue;
        }

        // 6. Bridson / Poisson-disk 3D sphere non-overlap check against existing + accepted Things!
        bool overlaps = false;
        for (const SphereObstacle& obs : obstacles)
        {
            const double minAllowed = moveRadius + obs.radius + options.minSpacing;
            if (thingPos.DistanceSqr(obs.pos) < minAllowed * minAllowed)
            {
                overlaps = true;
                break;
            }
        }
        if (overlaps)
        {
            ++plan.rejectedOverlap;
            continue;
        }

        const TVector pyr = options.alignToSurfaceNormal
            ? buildSurfaceAlignedPyr(hp.inwardNormal, localYaw)
            : TVector{ 0.0, wrapDegrees360(localYaw), 0.0 };

        const std::size_t seqNum = level.things.size() + plan.placements.size();
        ScatteredThingPlacement item{};
        item.hostSurface = hp.ref;
        item.sectorIndex = hp.ref.sector;
        item.templateName = options.templateNames[tplIdx];
        item.instanceName = formatIndexedName(options.namePrefix, seqNum);
        item.position = thingPos;
        item.pyr = pyr;
        item.moveRadius = moveRadius;

        obstacles.push_back({ thingPos, moveRadius });
        plan.placements.push_back(std::move(item));
    }

    if (!level.canAllocateIds(plan.placements.size()))
    {
        plan.placements.clear();
        plan.failure = WorkbenchFailure{ "idExhaustion", "Level cannot allocate IDs for scattered Things." };
    }
    return plan;
}

bool applySurfaceScatterBrush(Level& level, const SurfaceScatterPlan& plan)
{
    if (!plan.ok() || level.things.size() != plan.expectedInitialThingCount)
    {
        return false;
    }
    if (plan.placements.empty())
    {
        return true;
    }
    if (!level.canAllocateIds(plan.placements.size()))
    {
        return false;
    }
    if (!level.cogs.empty())
    {
        if (!plan.schemaResolver.has_value())
        {
            return false;
        }
        if (validateThingAppend(level, *plan.schemaResolver).has_value())
        {
            return false;
        }
    }
    for (const ScatteredThingPlacement& p : plan.placements)
    {
        if (p.sectorIndex < 0 || static_cast<std::size_t>(p.sectorIndex) >= level.sectors.size()
            || !sectorContainsPoint(
                level.sectors[static_cast<std::size_t>(p.sectorIndex)],
                p.position.x, p.position.y, p.position.z))
        {
            return false;
        }
    }

    for (const ScatteredThingPlacement& p : plan.placements)
    {
        Thing& th = level.newThing();
        th.num = static_cast<std::int32_t>(level.things.size() - 1);
        th.sector = p.sectorIndex;
        th.templateName = p.templateName;
        th.name = p.instanceName;
        th.x = p.position.x;
        th.y = p.position.y;
        th.z = p.position.z;
        th.pch = p.pyr.pitch;
        th.yaw = p.pyr.yaw;
        th.rol = p.pyr.roll;
        th.layer = plan.layer;
    }
    return true;
}

ThingAlignResult levelAlignThingsToSurfaceOrSector(
    Level& level,
    const assets::Templates* const templates,
    const std::span<const std::int32_t> things,
    const ThingSurfaceAlignTarget& target)
{
    ThingAlignResult result{};
    if (things.empty())
    {
        result.ok = true;
        return result;
    }

    for (const std::int32_t ti : things)
    {
        if (ti < 0 || static_cast<std::size_t>(ti) >= level.things.size())
        {
            result.error = "thing index out of range";
            return result;
        }
    }

    if (target.mode == ThingAlignMode::MoveToSectorCenter)
    {
        if (target.sectorIndex < 0 || static_cast<std::size_t>(target.sectorIndex) >= level.sectors.size())
        {
            result.error = "target sectorIndex out of range";
            return result;
        }
        const Sector& sec = level.sectors[static_cast<std::size_t>(target.sectorIndex)];
        if (sec.vertices.empty())
        {
            result.error = "target sector has no vertices";
            return result;
        }
        const TVector center = sectorCalcCenter(sec);
        for (const std::int32_t ti : things)
        {
            Thing& th = level.things[static_cast<std::size_t>(ti)];
            th.x = center.x;
            th.y = center.y;
            th.z = center.z;
            th.sector = target.sectorIndex;
            ++result.alignedCount;
            result.alignedThings.push_back(ti);
        }
        result.ok = true;
        return result;
    }

    // Surface alignment modes (Move2SF, Rotate2SF, RotateOnlyToSurface)
    if (target.surface.sector < 0 || static_cast<std::size_t>(target.surface.sector) >= level.sectors.size())
    {
        result.error = "target surface sector out of range";
        return result;
    }
    const Sector& sec = level.sectors[static_cast<std::size_t>(target.surface.sector)];
    if (target.surface.surface < 0 || static_cast<std::size_t>(target.surface.surface) >= sec.surfaces.size())
    {
        result.error = "target surface index out of range";
        return result;
    }
    const Surface& surf = sec.surfaces[static_cast<std::size_t>(target.surface.surface)];
    if (surf.vertices.size() < 3)
    {
        result.error = "target surface has fewer than 3 vertices";
        return result;
    }

    TVector n = surf.normal;
    double nLen = n.Length();
    if (!std::isfinite(nLen) || nLen < 1e-6)
    {
        n = surfaceCalcNormalNewell(sec, surf);
        nLen = n.Length();
    }
    if (!std::isfinite(nLen) || nLen < 1e-6)
    {
        result.error = "target surface has degenerate normal";
        return result;
    }
    const TVector unitInwardN = n.Scaled(1.0 / nLen);

    TVector surfCenter{};
    if (!surfaceCalcCenter(sec, surf, surfCenter))
    {
        for (const std::int32_t vi : surf.vertices)
        {
            const Vertex& v = sec.vertices[static_cast<std::size_t>(vi)];
            surfCenter.x += v.x;
            surfCenter.y += v.y;
            surfCenter.z += v.z;
        }
        surfCenter = surfCenter.Scaled(1.0 / static_cast<double>(surf.vertices.size()));
    }
    const double planeD = unitInwardN.Dot(surfCenter);

    for (const std::int32_t ti : things)
    {
        Thing& th = level.things[static_cast<std::size_t>(ti)];

        if (target.mode == ThingAlignMode::RotateAndMoveToSurface
            || target.mode == ThingAlignMode::RotateOnlyToSurface)
        {
            // Project the Thing's current forward lvec onto the surface plane for stable heading preservation;
            // fall back to a deterministic tangent axis when current lvec is parallel to unitInwardN!
            const TMatrix43 curRot = TMatrix43::CreateRotate({ th.pch, th.yaw, th.rol });
            TVector projForward = curRot.lvec.Sub(unitInwardN.Scaled(curRot.lvec.Dot(unitInwardN)));
            if (projForward.LengthSqr() <= 1e-8)
            {
                projForward = curRot.uvec.Sub(unitInwardN.Scaled(curRot.uvec.Dot(unitInwardN)));
            }
            if (projForward.LengthSqr() <= 1e-8)
            {
                const TVector fallback = (std::abs(unitInwardN.y) < 0.9)
                    ? TVector{ 0.0, 1.0, 0.0 }
                    : TVector{ 1.0, 0.0, 0.0 };
                projForward = fallback.Sub(unitInwardN.Scaled(fallback.Dot(unitInwardN)));
            }
            const TVector lvec = projForward.Normalized();
            const TVector rvec = lvec.Cross(unitInwardN).Normalized();
            const TVector newPyr = extractQuadrantSafeSithPyr(rvec, lvec, unitInwardN);
            th.pch = newPyr.pitch;
            th.yaw = newPyr.yaw;
            th.rol = newPyr.roll;
        }

        if (target.mode == ThingAlignMode::MoveToSurface
            || target.mode == ThingAlignMode::RotateAndMoveToSurface)
        {
            double clearance = target.supportClearance;
            if (clearance < 0.0)
            {
                if (std::isfinite(th.bbox.z1) && th.bbox.z1 < -1e-6)
                {
                    clearance = -th.bbox.z1;
                }
                else
                {
                    clearance = resolveThingMoveRadius(level, templates, th, 0.02);
                }
            }

            TVector foot = surfCenter;
            if (!target.snapToSurfaceCentroid)
            {
                const TVector curPos{ th.x, th.y, th.z };
                const double signedH = curPos.Dot(unitInwardN) - planeD;
                const TVector proj = curPos.Sub(unitInwardN.Scaled(signedH));
                if (surfaceIsPointOn(sec, surf, proj.x, proj.y, proj.z))
                {
                    foot = proj;
                }
            }
            const TVector nextPos = foot.Add(unitInwardN.Scaled(clearance));
            th.x = nextPos.x;
            th.y = nextPos.y;
            th.z = nextPos.z;
            th.sector = target.surface.sector;
        }

        ++result.alignedCount;
        result.alignedThings.push_back(ti);
    }

    result.ok = true;
    return result;
}

bool OrientedPreparedThingArray::apply(Level& level) const
{
    if (!ok()
        || positions.size() != orientations.size()
        || positions.size() != names.size()
        || positions.size() != sectorIndices.size()
        || level.things.size() != expectedInitialThingCount)
    {
        return false;
    }
    if (positions.empty())
    {
        return true;
    }
    if (!level.canAllocateIds(positions.size()))
    {
        return false;
    }
    if (!level.cogs.empty())
    {
        if (!schemaResolver.has_value() || validateThingAppend(level, *schemaResolver).has_value())
        {
            return false;
        }
    }
    for (std::size_t i = 0; i < positions.size(); ++i)
    {
        const std::int32_t sIdx = sectorIndices[i];
        if (sIdx < 0 || static_cast<std::size_t>(sIdx) >= level.sectors.size()
            || !sectorContainsPoint(
                level.sectors[static_cast<std::size_t>(sIdx)],
                positions[i].x, positions[i].y, positions[i].z))
        {
            return false;
        }
    }

    firstCreatedIndex = level.things.size();
    for (std::size_t i = 0; i < positions.size(); ++i)
    {
        Thing& th = level.newThing();
        th.num = static_cast<std::int32_t>(level.things.size() - 1);
        th.sector = sectorIndices[i];
        th.templateName = templateName;
        th.name = names[i];
        th.x = positions[i].x;
        th.y = positions[i].y;
        th.z = positions[i].z;
        th.pch = orientations[i].pitch;
        th.yaw = orientations[i].yaw;
        th.rol = orientations[i].roll;
        th.layer = layer;
    }
    return true;
}

OrientedPreparedThingArray prepareOrientedRadialThingArray(
    const Level& level,
    const OrientedRadialArrayOptions& options)
{
    OrientedPreparedThingArray out{};
    out.templateName = std::string(text::trimView(options.templateName));
    out.layer = options.layer;
    out.expectedInitialThingCount = level.things.size();
    out.schemaResolver = options.schemaResolver;

    if (out.templateName.empty())
    {
        out.failure = WorkbenchFailure{ "badTemplate", "templateName must not be empty." };
        return out;
    }
    if (options.count < 1 || static_cast<std::size_t>(options.count) > kMaxPlacementArrayOutputs)
    {
        out.failure = WorkbenchFailure{ "badCount", "Radial array count must be in 1..256." };
        return out;
    }
    if (!std::isfinite(options.radius) || options.radius <= 1e-4
        || !std::isfinite(options.startDegrees) || !std::isfinite(options.sweepDegrees)
        || (options.count > 1 && std::abs(options.sweepDegrees) <= 1e-4))
    {
        out.failure = WorkbenchFailure{ "badRadialGeometry", "Radial array requires positive radius and sweep." };
        return out;
    }

    TVector axisZ = options.axis;
    const double axisLen = axisZ.Length();
    if (!std::isfinite(axisLen) || axisLen <= 1e-8)
    {
        out.failure = WorkbenchFailure{ "badAxis", "Radial array axis must be finite and non-zero." };
        return out;
    }
    axisZ = axisZ.Scaled(1.0 / axisLen);

    if (!level.cogs.empty())
    {
        if (!options.schemaResolver.has_value())
        {
            out.failure = WorkbenchFailure{
                "missingCogSchemaResolver",
                "Level has placed COGs; supply schemaResolver to validate radial Thing appends."
            };
            return out;
        }
        if (const auto cogErr = validateThingAppend(level, *options.schemaResolver))
        {
            out.failure = WorkbenchFailure{ cogErr->code, cogErr->message };
            return out;
        }
    }

    // Choose radial zero direction: +Y when axis is vertical +Z (so 0 deg starts at North +Y, matching JK yaw 0),
    // otherwise perpendicular to axisZ.
    const TVector refDir = (std::abs(axisZ.y) < 0.85)
        ? TVector{ 0.0, 1.0, 0.0 }
        : TVector{ 1.0, 0.0, 0.0 };
    const TVector rad0 = refDir.Sub(axisZ.Scaled(refDir.Dot(axisZ))).Normalized();
    const TVector rad90 = axisZ.Cross(rad0).Normalized();

    SectorContainmentIndex containment;
    containment.rebuild(level);
    const TMatrix43 localOffsetRot = TMatrix43::CreateRotate(options.localPyrOffset);

    const auto count = static_cast<std::size_t>(options.count);
    out.positions.reserve(count);
    out.orientations.reserve(count);
    out.names.reserve(count);
    out.sectorIndices.reserve(count);

    for (std::size_t i = 0; i < count; ++i)
    {
        const double deg = options.startDegrees
            + options.sweepDegrees * (static_cast<double>(i) / static_cast<double>(count));
        const double rad = DegToRad(deg);
        const TVector rOutward = rad0.Scaled(std::cos(rad)).Add(rad90.Scaled(std::sin(rad))).Normalized();
        const TVector rTangent = axisZ.Cross(rOutward).Normalized();
        const TVector pos = options.center.Add(rOutward.Scaled(options.radius));

        std::int32_t secIdx = -1;
        if (options.explicitSector.has_value())
        {
            secIdx = *options.explicitSector;
            if (secIdx < 0 || static_cast<std::size_t>(secIdx) >= level.sectors.size()
                || !sectorContainsPoint(level.sectors[static_cast<std::size_t>(secIdx)], pos.x, pos.y, pos.z))
            {
                out.failure = WorkbenchFailure{ "outsideExplicitSector", "Radial point falls outside explicitSector." };
                return out;
            }
        }
        else
        {
            secIdx = containment.findContainingSector(level, pos.x, pos.y, pos.z);
            if (secIdx < 0)
            {
                out.failure = WorkbenchFailure{ "outsideSectors", "Radial point falls outside all level sectors." };
                return out;
            }
        }

        TVector forward{};
        switch (options.orientationMode)
        {
        case RadialOrientationMode::FaceCenter:
            forward = rOutward.Scaled(-1.0);
            break;
        case RadialOrientationMode::FaceOutward:
            forward = rOutward;
            break;
        case RadialOrientationMode::Tangent:
            forward = rTangent;
            break;
        }
        const TVector right = forward.Cross(axisZ).Normalized();
        TMatrix43 baseFrame{};
        baseFrame.rvec = right;
        baseFrame.lvec = forward;
        baseFrame.uvec = axisZ;
        const TMatrix43 finalFrame = baseFrame * localOffsetRot;
        const TVector pyr = extractQuadrantSafeSithPyr(finalFrame.rvec, finalFrame.lvec, finalFrame.uvec);

        out.positions.push_back(pos);
        out.orientations.push_back(pyr);
        out.names.push_back(formatIndexedName(options.namePrefix, level.things.size() + i));
        out.sectorIndices.push_back(secIdx);
    }

    if (!level.canAllocateIds(count))
    {
        out.failure = WorkbenchFailure{ "idExhaustion", "Level cannot allocate IDs for radial Thing array." };
    }
    return out;
}

SectorArrayResult levelBuildSectorPatternArray(
    Level& level,
    const std::span<const std::int32_t> sectors,
    const SectorArrayOptions& options)
{
    SectorArrayResult result{};

    std::vector<std::int32_t> sourceGroup;
    std::set<std::int32_t> sourceSet;
    for (const std::int32_t s : sectors)
    {
        if (s < 0 || static_cast<std::size_t>(s) >= level.sectors.size())
        {
            result.error = "source sector index out of range";
            return result;
        }
        if (sourceSet.insert(s).second)
        {
            sourceGroup.push_back(s);
        }
    }
    if (sourceGroup.empty())
    {
        result.error = "sectors list must not be empty";
        return result;
    }

    if (options.refuseIfCogBound && !level.cogs.empty())
    {
        const auto boundSecs = levelCollectCogBoundSectors(level);
        for (const std::int32_t bs : boundSecs)
        {
            if (sourceSet.contains(bs))
            {
                result.error = "source sector is bound to a placed COG; refused to dangle COG references";
                return result;
            }
        }
        const auto boundSurfs = levelCollectCogBoundSurfaces(level);
        for (const SurfaceRef br : boundSurfs)
        {
            if (sourceSet.contains(br.sector))
            {
                result.error = "source surface is bound to a placed COG; refused to dangle COG references";
                return result;
            }
        }
    }

    struct InstanceTransform
    {
        bool isRadial{ false };
        TVector translation{};
        TVector rotOrigin{};
        TVector rotAxis{ 0.0, 0.0, 1.0 };
        double angleDeg{};
    };
    std::vector<InstanceTransform> copies;

    if (options.kind == SectorArrayKind::Linear)
    {
        if (options.count < 2 || options.count > 128 || options.step.LengthSqr() <= 1e-10)
        {
            result.error = "Linear sector array requires count in 2..128 and non-zero step";
            return result;
        }
        for (std::int32_t i = 1; i < options.count; ++i)
        {
            InstanceTransform tf{};
            tf.translation = options.step.Scaled(static_cast<double>(i));
            copies.push_back(tf);
        }
    }
    else if (options.kind == SectorArrayKind::Grid)
    {
        if (options.countU < 1 || options.countV < 1
            || options.countU * options.countV < 2 || options.countU * options.countV > 128
            || (options.countU > 1 && options.stepU.LengthSqr() <= 1e-10)
            || (options.countV > 1 && options.stepV.LengthSqr() <= 1e-10))
        {
            result.error = "Grid sector array requires 2..128 cells and non-zero steps";
            return result;
        }
        for (std::int32_t v = 0; v < options.countV; ++v)
        {
            for (std::int32_t u = 0; u < options.countU; ++u)
            {
                if (u == 0 && v == 0)
                {
                    continue;
                }
                InstanceTransform tf{};
                tf.translation = options.stepU.Scaled(static_cast<double>(u))
                    .Add(options.stepV.Scaled(static_cast<double>(v)));
                copies.push_back(tf);
            }
        }
    }
    else // Radial
    {
        if (options.count < 2 || options.count > 128
            || !std::isfinite(options.sweepDegrees) || std::abs(options.sweepDegrees) <= 1e-3
            || options.radialAxis.LengthSqr() <= 1e-10)
        {
            result.error = "Radial sector array requires count in 2..128, non-zero sweepDegrees, and non-zero radialAxis";
            return result;
        }
        const TVector unitAxis = options.radialAxis.Normalized();
        for (std::int32_t i = 1; i < options.count; ++i)
        {
            InstanceTransform tf{};
            tf.isRadial = true;
            tf.rotOrigin = options.radialOrigin;
            tf.rotAxis = unitAxis;
            tf.angleDeg = options.sweepDegrees * (static_cast<double>(i) / static_cast<double>(options.count));
            copies.push_back(tf);
        }
    }

    // Collect interior Things and Lights belonging to `sourceGroup`.
    std::vector<std::size_t> sourceThingIndices;
    if (options.cloneInteriorThings)
    {
        for (std::size_t ti = 0; ti < level.things.size(); ++ti)
        {
            if (sourceSet.contains(level.things[ti].sector))
            {
                sourceThingIndices.push_back(ti);
            }
        }
    }

    struct SourceLightItem
    {
        std::size_t lightIndex{};
    };
    std::vector<SourceLightItem> sourceLights;
    if (options.cloneInteriorLights)
    {
        for (std::size_t li = 0; li < level.lights.size(); ++li)
        {
            const SedLight& lt = level.lights[li];
            for (const std::int32_t sIdx : sourceGroup)
            {
                if (sectorContainsPoint(
                        level.sectors[static_cast<std::size_t>(sIdx)],
                        lt.position.x, lt.position.y, lt.position.z))
                {
                    sourceLights.push_back({ li });
                    break;
                }
            }
        }
    }

    Level candidate = level;
    std::vector<std::vector<std::int32_t>> allGroups;
    allGroups.push_back(sourceGroup);

    for (std::size_t copyIdx = 0; copyIdx < copies.size(); ++copyIdx)
    {
        const InstanceTransform& tf = copies[copyIdx];
        RotateData rd{};
        if (tf.isRadial)
        {
            // `prepareRotateData(..., angle)` rotates by `-angle` around `+axis`, so negate `tf.angleDeg`
            // for right-handed counter-clockwise rotation matching `rotatePYR(..., +tf.angleDeg)` and `levelRevolveProfile`.
            prepareRotateData(rd, tf.rotAxis, tf.rotOrigin.x, tf.rotOrigin.y, tf.rotOrigin.z, -tf.angleDeg);
        }

        const auto transformPoint = [&](double& x, double& y, double& z) noexcept
        {
            if (tf.isRadial)
            {
                rotateXYZ(x, y, z, rd);
            }
            else
            {
                x += tf.translation.x;
                y += tf.translation.y;
                z += tf.translation.z;
            }
        };

        std::map<std::int32_t, std::int32_t> srcToClonedSec;
        std::vector<std::int32_t> clonedGroup;
        clonedGroup.reserve(sourceGroup.size());

        // 1. Clone sectors & transform vertices
        for (const std::int32_t srcSecIdx : sourceGroup)
        {
            const Sector srcCopy = level.sectors[static_cast<std::size_t>(srcSecIdx)];
            Sector& dstSec = candidate.newSector();
            const std::int32_t newId = dstSec.id;
            const auto dstSecIdx = static_cast<std::int32_t>(candidate.sectors.size() - 1);
            dstSec = srcCopy;
            dstSec.id = newId;
            dstSec.num = dstSecIdx;
            if (dstSec.logicalId != 0)
            {
                dstSec.logicalId = candidate.allocateLogicalId();
            }
            for (Vertex& v : dstSec.vertices)
            {
                transformPoint(v.x, v.y, v.z);
            }
            if (tf.isRadial && !dstSec.thrust.IsZero())
            {
                dstSec.thrust = rd.m.TransformVector(dstSec.thrust);
            }
            srcToClonedSec[srcSecIdx] = dstSecIdx;
            clonedGroup.push_back(dstSecIdx);
            result.createdSectors.push_back(dstSecIdx);
        }

        // 2. Remap intra-group adjoins; clear external adjoins so inter-copy portals can bind cleanly!
        for (const std::int32_t dstSecIdx : clonedGroup)
        {
            Sector& dstSec = candidate.sectors[static_cast<std::size_t>(dstSecIdx)];
            for (Surface& surf : dstSec.surfaces)
            {
                if (surf.logicalId != 0)
                {
                    surf.logicalId = candidate.allocateLogicalId();
                }
                if (!surf.adjoin.has_value())
                {
                    continue;
                }
                const auto mappedIt = srcToClonedSec.find(surf.adjoin->sector);
                if (mappedIt != srcToClonedSec.end())
                {
                    surf.adjoin = SurfaceRef{ mappedIt->second, surf.adjoin->surface };
                }
                else
                {
                    surf.adjoin.reset();
                    surf.nAdj = -1;
                    surf.adjoinFlags = 0;
                    surfaceClearAdjoinParams(surf);
                }
            }
            levelRecalcSector(candidate, dstSecIdx);
        }

        // 3. Clone interior Things
        for (const std::size_t srcTi : sourceThingIndices)
        {
            const Thing srcTh = level.things[srcTi];
            Thing& dstTh = candidate.newThing();
            const std::int32_t newId = dstTh.id;
            const auto dstTi = static_cast<std::int32_t>(candidate.things.size() - 1);
            dstTh = srcTh;
            dstTh.id = newId;
            dstTh.num = dstTi;
            dstTh.archLightingIndex = -1;
            dstTh.sector = srcToClonedSec[srcTh.sector];
            transformPoint(dstTh.x, dstTh.y, dstTh.z);
            if (tf.isRadial)
            {
                rotatePYR(dstTh.pch, dstTh.yaw, dstTh.rol, tf.rotAxis, tf.angleDeg);
            }
            result.createdThings.push_back(dstTi);
        }

        // 4. Clone interior Lights
        for (const SourceLightItem& sli : sourceLights)
        {
            const SedLight srcLt = level.lights[sli.lightIndex];
            SedLight& dstLt = candidate.newLight();
            const std::int32_t newId = dstLt.id;
            const auto dstLi = static_cast<std::int32_t>(candidate.lights.size() - 1);
            dstLt = srcLt;
            dstLt.id = newId;
            transformPoint(dstLt.position.x, dstLt.position.y, dstLt.position.z);
            if (tf.isRadial && dstLt.spotDirection.has_value())
            {
                dstLt.spotDirection = rd.m.TransformVector(*dstLt.spotDirection);
            }
            result.createdLights.push_back(dstLi);
        }

        allGroups.push_back(std::move(clonedGroup));
    }

    // 5. Auto-adjoin coincident opposite-facing portals between distinct copies (including 360-deg ring wrap)!
    if (options.autoAdjoinCoincidentPortals && allGroups.size() >= 2)
    {
        for (std::size_t gA = 0; gA < allGroups.size(); ++gA)
        {
            for (std::size_t gB = gA + 1; gB < allGroups.size(); ++gB)
            {
                for (const std::int32_t secAIdx : allGroups[gA])
                {
                    for (const std::int32_t secBIdx : allGroups[gB])
                    {
                        Sector& secA = candidate.sectors[static_cast<std::size_t>(secAIdx)];
                        Sector& secB = candidate.sectors[static_cast<std::size_t>(secBIdx)];
                        for (std::size_t fA = 0; fA < secA.surfaces.size(); ++fA)
                        {
                            if (secA.surfaces[fA].adjoin.has_value())
                            {
                                continue;
                            }
                            for (std::size_t fB = 0; fB < secB.surfaces.size(); ++fB)
                            {
                                if (secB.surfaces[fB].adjoin.has_value())
                                {
                                    continue;
                                }
                                const Surface& surfA = secA.surfaces[fA];
                                const Surface& surfB = secB.surfaces[fB];
                                bool matchedReversed = surfaceBoundariesMatchForDiagnostics(
                                    secA, surfA, secB, surfB);
                                std::optional<std::size_t> revStart{};
                                if (!matchedReversed
                                    && surfA.vertices.size() >= 3
                                    && surfA.vertices.size() == surfB.vertices.size()
                                    && surfA.normal.Dot(surfB.normal) < -0.999)
                                {
                                    const std::size_t m = surfA.vertices.size();
                                    constexpr double kPortalMatchEpsSqr = 1e-8; // 1e-4 JKU
                                    for (std::size_t start = 0; start < m; ++start)
                                    {
                                        bool okLoop = true;
                                        for (std::size_t k = 0; k < m; ++k)
                                        {
                                            const Vertex& va = secA.vertices[static_cast<std::size_t>(surfA.vertices[k])];
                                            const Vertex& vb = secB.vertices[static_cast<std::size_t>(surfB.vertices[(start + m - k) % m])];
                                            const double dx = va.x - vb.x;
                                            const double dy = va.y - vb.y;
                                            const double dz = va.z - vb.z;
                                            if (dx * dx + dy * dy + dz * dz > kPortalMatchEpsSqr)
                                            {
                                                okLoop = false;
                                                break;
                                            }
                                        }
                                        if (okLoop)
                                        {
                                            matchedReversed = true;
                                            revStart = start;
                                            break;
                                        }
                                    }
                                }
                                if (matchedReversed)
                                {
                                    if (revStart.has_value())
                                    {
                                        Sector snappedB = secB;
                                        const std::size_t m = surfA.vertices.size();
                                        for (std::size_t k = 0; k < m; ++k)
                                        {
                                            const Vertex& va = secA.vertices[static_cast<std::size_t>(surfA.vertices[k])];
                                            Vertex& vb = snappedB.vertices[static_cast<std::size_t>(surfB.vertices[(*revStart + m - k) % m])];
                                            vb.x = va.x;
                                            vb.y = va.y;
                                            vb.z = va.z;
                                        }
                                        if (sectorIsConvexAsStored(snappedB))
                                        {
                                            secB = std::move(snappedB);
                                            levelRecalcSector(candidate, secBIdx);
                                        }
                                    }
                                    if (levelSysAdjoinSurfaces(
                                            candidate,
                                            { secAIdx, static_cast<std::int32_t>(fA) },
                                            { secBIdx, static_cast<std::int32_t>(fB) },
                                            true))
                                    {
                                        ++result.interCopyAdjoinsCreated;
                                        break;
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    level = std::move(candidate);
    result.ok = true;
    return result;
}

} // namespace sed::level
