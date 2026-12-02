#include "sed/level/gameplay_sight_and_water_rays.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <numbers>
#include <optional>
#include <sstream>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "sed/assets/3do.hpp"
#include "sed/level/fall_damage.hpp"
#include "sed/level/geometry.hpp"
#include "sed/level/thing.hpp"
#include "sed/text.hpp"

namespace sed::level
{
namespace
{

[[nodiscard]] bool isFiniteVec(const TVector& v) noexcept
{
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

[[nodiscard]] TVector sectorVertexVec(const Sector& sector, const std::int32_t vIdx) noexcept
{
    if (vIdx < 0 || static_cast<std::size_t>(vIdx) >= sector.vertices.size())
    {
        return TVector::zero;
    }
    const Vertex& v = sector.vertices[static_cast<std::size_t>(vIdx)];
    return TVector{ v.x, v.y, v.z };
}

[[nodiscard]] TVector effectiveInwardNormal(const Sector& sector, const Surface& surf) noexcept
{
    if (surf.normal.LengthSqr() > 1e-12 && isFiniteVec(surf.normal))
    {
        return surf.normal.Normalized();
    }
    if (surf.vertices.size() < 3)
    {
        return TVector::zero;
    }
    TVector n = surfaceCalcNormalNewell(sector, surf);
    if (n.LengthSqr() <= 1e-12)
    {
        return TVector::zero;
    }
    n = n.Normalized();
    const TVector v0 = sectorVertexVec(sector, surf.vertices[0]);
    const TVector center = sectorCalcCenter(sector);
    if (n.Dot(center - v0) < 0.0)
    {
        n = -n;
    }
    return n;
}

[[nodiscard]] bool pointInTriangle3D(
    const TVector& p,
    const TVector& a,
    const TVector& b,
    const TVector& c,
    const double tol = 1e-4) noexcept
{
    const TVector v0 = c - a;
    const TVector v1 = b - a;
    const TVector v2 = p - a;
    const double dot00 = v0.Dot(v0);
    const double dot01 = v0.Dot(v1);
    const double dot02 = v0.Dot(v2);
    const double dot11 = v1.Dot(v1);
    const double dot12 = v1.Dot(v2);
    const double denom = dot00 * dot11 - dot01 * dot01;
    if (std::abs(denom) <= 1e-14)
    {
        return false;
    }
    const double invDenom = 1.0 / denom;
    const double u = (dot11 * dot02 - dot01 * dot12) * invDenom;
    const double v = (dot00 * dot12 - dot01 * dot02) * invDenom;
    return (u >= -tol) && (v >= -tol) && (u + v <= 1.0 + 2.0 * tol);
}

[[nodiscard]] bool pointInSurfacePolygon3D(
    const Sector& sector,
    const Surface& surf,
    const TVector& p,
    const double tol = 2e-4) noexcept
{
    if (surf.vertices.size() < 3)
    {
        return false;
    }
    const TVector a = sectorVertexVec(sector, surf.vertices[0]);
    for (std::size_t i = 1; i + 1 < surf.vertices.size(); ++i)
    {
        const TVector b = sectorVertexVec(sector, surf.vertices[i]);
        const TVector c = sectorVertexVec(sector, surf.vertices[i + 1]);
        if (pointInTriangle3D(p, a, b, c, tol))
        {
            return true;
        }
    }
    return false;
}

[[nodiscard]] TVector closestPointOnSegment(const TVector& p, const TVector& a, const TVector& b) noexcept
{
    const TVector ab = b - a;
    const double len2 = ab.LengthSqr();
    if (len2 <= 1e-16)
    {
        return a;
    }
    const double t = std::clamp((p - a).Dot(ab) / len2, 0.0, 1.0);
    return a + ab * t;
}

[[nodiscard]] TVector closestPointOnSurfacePolygon3D(
    const Sector& sector,
    const Surface& surf,
    const TVector& nInward,
    const TVector& p) noexcept
{
    if (surf.vertices.empty())
    {
        return p;
    }
    const TVector v0 = sectorVertexVec(sector, surf.vertices[0]);
    const double signedDist = nInward.Dot(p - v0);
    const TVector proj = p - nInward * signedDist;
    if (pointInSurfacePolygon3D(sector, surf, proj, 1e-4))
    {
        return proj;
    }
    TVector best = v0;
    double bestDist2 = std::numeric_limits<double>::infinity();
    for (std::size_t i = 0; i < surf.vertices.size(); ++i)
    {
        const TVector a = sectorVertexVec(sector, surf.vertices[i]);
        const TVector b = sectorVertexVec(sector, surf.vertices[(i + 1) % surf.vertices.size()]);
        const TVector cand = closestPointOnSegment(p, a, b);
        const double d2 = p.DistanceSqr(cand);
        if (d2 < bestDist2)
        {
            bestDist2 = d2;
            best = cand;
        }
    }
    return best;
}

[[nodiscard]] bool sectorContainsPointRobust(const Sector& sector, const TVector& p) noexcept
{
    if (sector.surfaces.empty())
    {
        return false;
    }
    for (const Surface& surf : sector.surfaces)
    {
        if (surf.vertices.size() < 3)
        {
            continue;
        }
        const TVector n = effectiveInwardNormal(sector, surf);
        if (n.LengthSqr() <= 1e-12)
        {
            continue;
        }
        const TVector v0 = sectorVertexVec(sector, surf.vertices[0]);
        if (n.Dot(p - v0) < -1e-4)
        {
            return false;
        }
    }
    return true;
}

[[nodiscard]] std::int32_t findContainingSector(
    const Level& level,
    const TVector& pos,
    const std::int32_t preferredSector = -1) noexcept
{
    if (preferredSector >= 0 && static_cast<std::size_t>(preferredSector) < level.sectors.size())
    {
        if (sectorContainsPointRobust(level.sectors[static_cast<std::size_t>(preferredSector)], pos))
        {
            return preferredSector;
        }
    }
    for (std::size_t i = 0; i < level.sectors.size(); ++i)
    {
        if (sectorContainsPointRobust(level.sectors[i], pos))
        {
            return static_cast<std::int32_t>(i);
        }
    }
    return preferredSector;
}

[[nodiscard]] bool isPortalLosTransparent(const Surface& surf) noexcept
{
    if (!surf.adjoin.has_value() || surf.adjoin->sector < 0)
    {
        return false;
    }
    // Opaque textured adjoin wall without translucency blocks sightlines.
    if (surf.geo >= 3 && (surf.faceFlags & FF_Transluent) == 0u && !surf.material.empty())
    {
        return false;
    }
    return true;
}

[[nodiscard]] bool isPortalPlayerPassable(const Surface& surf) noexcept
{
    if (!surf.adjoin.has_value() || surf.adjoin->sector < 0)
    {
        return false;
    }
    if ((surf.adjoinFlags & SAF_Move) == 0)
    {
        return false;
    }
    if ((surf.adjoinFlags & SAF_NoPlayerMove) != 0)
    {
        return false;
    }
    return true;
}

struct PortalLosResult
{
    bool clear{ false };
    std::optional<SurfaceRef> blocker{};
};

[[nodiscard]] PortalLosResult tracePortalLosSegment(
    const Level& level,
    const std::int32_t startSector,
    const TVector& from,
    const TVector& to) noexcept
{
    if (startSector < 0 || static_cast<std::size_t>(startSector) >= level.sectors.size())
    {
        return PortalLosResult{ false, std::nullopt };
    }
    const TVector delta = to - from;
    const double totalLen = delta.Length();
    if (totalLen <= 1e-7)
    {
        return PortalLosResult{ true, std::nullopt };
    }

    std::int32_t curSector = startSector;
    double tCur = 0.0;

    for (int hop = 0; hop < 256 && tCur < 1.0 - 1e-6; ++hop)
    {
        const Sector& sector = level.sectors[static_cast<std::size_t>(curSector)];
        double bestT = std::numeric_limits<double>::infinity();
        std::int32_t hitSurfIdx = -1;
        bool foundExit = false;

        for (std::size_t s = 0; s < sector.surfaces.size(); ++s)
        {
            const Surface& surf = sector.surfaces[s];
            if (surf.vertices.size() < 3)
            {
                continue;
            }
            const TVector nIn = effectiveInwardNormal(sector, surf);
            const double denom = nIn.Dot(delta); // negative when exiting sector!
            if (denom >= -1e-10)
            {
                continue;
            }
            const TVector v0 = sectorVertexVec(sector, surf.vertices[0]);
            const double numer = nIn.Dot(v0 - from);
            const double tHit = numer / denom;
            if (tHit < tCur - 1e-6)
            {
                continue;
            }
            const TVector hitPt = from + delta * std::clamp(tHit, 0.0, 1.0);
            if (!pointInSurfacePolygon3D(sector, surf, hitPt, 5e-4))
            {
                continue;
            }
            if (tHit < bestT - 1e-7
                || (std::abs(tHit - bestT) <= 1e-7 && hitSurfIdx >= 0 && !isPortalLosTransparent(surf)))
            {
                bestT = tHit;
                hitSurfIdx = static_cast<std::int32_t>(s);
                foundExit = true;
            }
        }

        if (!foundExit)
        {
            return PortalLosResult{ sectorContainsPointRobust(sector, to), std::nullopt };
        }
        if (bestT >= 1.0 - 1e-5)
        {
            return PortalLosResult{ true, std::nullopt };
        }

        const Surface& exitSurf = sector.surfaces[static_cast<std::size_t>(hitSurfIdx)];
        if (!isPortalLosTransparent(exitSurf))
        {
            return PortalLosResult{
                false,
                SurfaceRef{ curSector, hitSurfIdx },
            };
        }

        const std::int32_t nextSector = exitSurf.adjoin->sector;
        if (nextSector < 0 || static_cast<std::size_t>(nextSector) >= level.sectors.size())
        {
            return PortalLosResult{
                false,
                SurfaceRef{ curSector, hitSurfIdx },
            };
        }
        curSector = nextSector;
        tCur = std::max(tCur + 1e-6, bestT + 1e-6);
    }

    return PortalLosResult{ tCur >= 1.0 - 1e-4, std::nullopt };
}

void parseAiClassOverrides(
    const Level& level,
    const assets::Templates* templates,
    const assets::ResourceLocator* resources,
    const Thing& aiThing,
    double& sightDistInOut,
    double& fovCosInOut)
{
    if (resources == nullptr)
    {
        return;
    }
    const TplValue* aiVal = thingFindValue(level, templates, aiThing, "ai");
    if (aiVal == nullptr)
    {
        return;
    }
    std::string aiName = aiVal->stringValue.empty() ? aiVal->asString() : aiVal->stringValue;
    aiName = std::string(sed::text::trimView(aiName));
    if (aiName.empty() || sed::text::iequalsAscii(aiName, "none"))
    {
        return;
    }
    std::optional<std::string> text = resources->tryReadText(aiName);
    if (!text.has_value())
    {
        text = resources->tryReadTextWithExt(aiName, ".ai");
    }
    if (!text.has_value())
    {
        text = resources->tryReadText("misc/ai/" + aiName);
    }
    if (!text.has_value())
    {
        return;
    }

    std::istringstream iss(*text);
    std::string token;
    while (iss >> token)
    {
        if (token.front() == '#')
        {
            std::string dummy;
            std::getline(iss, dummy);
            continue;
        }
        const std::size_t eq = token.find('=');
        if (eq == std::string::npos)
        {
            continue;
        }
        const std::string_view key(token.data(), eq);
        const std::string valStr = token.substr(eq + 1);
        char* endPtr = nullptr;
        const double val = std::strtod(valStr.c_str(), &endPtr);
        if (endPtr == valStr.c_str() || !std::isfinite(val))
        {
            continue;
        }
        if (sed::text::iequalsAscii(key, "sightdist") && val > 0.0)
        {
            sightDistInOut = val;
        }
        else if (sed::text::iequalsAscii(key, "fov"))
        {
            fovCosInOut = (std::abs(val) <= 1.0) ? val : std::cos(DegToRad(val * 0.5));
        }
    }
}

[[nodiscard]] std::pair<double, double> jumpPresetSpeeds(
    const JumpPreset preset,
    const double customXY,
    const double customZ) noexcept
{
    switch (preset)
    {
    case JumpPreset::WalkJump:
        return { 1.2, 1.5 };
    case JumpPreset::RunJump:
        return { 2.0, 1.5 };
    case JumpPreset::ForceJump1:
        return { 2.2, 2.4 };
    case JumpPreset::ForceJump2:
        return { 2.4, 3.1 };
    case JumpPreset::ForceJump3:
        return { 2.6, 3.8 };
    case JumpPreset::ForceJump4:
        return { 2.8, 4.5 };
    case JumpPreset::KellLeap:
        return { 3.2, 2.2 };
    case JumpPreset::Custom:
        return { customXY, customZ };
    }
    return { customXY, customZ };
}

[[nodiscard]] std::string normalizedResourceName(const TplValue* value, const std::string_view ext)
{
    if (value == nullptr)
    {
        return {};
    }
    std::string raw = value->stringValue.empty() ? value->asString() : value->stringValue;
    std::string name(sed::text::trimView(raw));
    std::transform(name.begin(), name.end(), name.begin(), [](const unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
    });
    if (name.empty() || name == "none")
    {
        return {};
    }
    if (!name.ends_with(ext))
    {
        name += ext;
    }
    return name;
}

} // namespace

AiSightReport evaluateAiSightAlongSamples(
    const Level& level,
    const assets::Templates* templates,
    const assets::ResourceLocator* resources,
    const std::int32_t aiThingIndex,
    const std::span<const TVector> targetPath,
    const AiSightOptions& options)
{
    AiSightReport report{};
    report.aiThingIndex = aiThingIndex;
    if (aiThingIndex < 0 || static_cast<std::size_t>(aiThingIndex) >= level.things.size())
    {
        return report;
    }

    const Thing& ai = level.things[static_cast<std::size_t>(aiThingIndex)];
    const TVector aiPos{ ai.x, ai.y, ai.z };
    const TVector aiPyr{ ai.pch, ai.yaw, ai.rol };
    if (!isFiniteVec(aiPos) || !isFiniteVec(aiPyr))
    {
        return report;
    }

    const std::int32_t aiSector = findContainingSector(level, aiPos, ai.sector);
    if (aiSector < 0 || static_cast<std::size_t>(aiSector) >= level.sectors.size())
    {
        return report;
    }

    double sightDist = options.defaultSightDist;
    double fovCos = options.defaultFovCos;
    parseAiClassOverrides(level, templates, resources, ai, sightDist, fovCos);
    if (options.overrideSightDist.has_value())
    {
        sightDist = *options.overrideSightDist;
    }
    if (options.overrideFovDegrees.has_value())
    {
        fovCos = std::cos(DegToRad(*options.overrideFovDegrees * 0.5));
    }
    else if (options.overrideFovCos.has_value())
    {
        fovCos = *options.overrideFovCos;
    }

    const TMatrix43 aiRot = TMatrix43::CreateRotate(aiPyr);
    const TVector aiFwd = aiRot.lvec.Normalized();
    const TVector aiEyePos = aiPos + aiRot.TransformVector(options.aiEyeOffset);
    const std::int32_t aiEyeSector = findContainingSector(level, aiEyePos, aiSector);

    report.validAiThing = true;
    report.aiSector = aiSector;
    report.aiOrigin = aiPos;
    report.aiForward = aiFwd;
    report.effectiveSightDist = sightDist;
    report.effectiveFovCos = fovCos;
    report.samples.reserve(targetPath.size());

    for (const TVector& target : targetPath)
    {
        AiSightSample sample{};
        sample.targetPos = target;
        if (!isFiniteVec(target))
        {
            report.samples.push_back(sample);
            continue;
        }
        sample.targetSector = findContainingSector(level, target, -1);
        const TVector toTarget = target - aiPos;
        sample.distance = toTarget.Length();
        const TVector uDir = (sample.distance > 1e-9) ? (toTarget * (1.0 / sample.distance)) : aiFwd;
        sample.forwardDot = aiFwd.Dot(uDir);
        sample.inRange = (sample.distance <= sightDist);
        sample.inFov = (sample.forwardDot >= fovCos - 1e-9);

        // Retail sithAI_CanDetectSightThing casts LOS from AI Thing ORIGIN (not eyeoffset!).
        const PortalLosResult originLos = tracePortalLosSegment(level, aiSector, aiPos, target);
        sample.originLosClear = originLos.clear;
        sample.blockingSurface = originLos.blocker;

        // Auxiliary eye-to-eye diagnostic check.
        const TVector targetEye = target + TVector{ 0.0, 0.0, options.targetEyeHeight };
        if (aiEyeSector >= 0 && static_cast<std::size_t>(aiEyeSector) < level.sectors.size())
        {
            sample.eyeToEyeClear = tracePortalLosSegment(level, aiEyeSector, aiEyePos, targetEye).clear;
        }
        sample.occludedByFloorLip = (!sample.originLosClear && sample.eyeToEyeClear);
        if (sample.occludedByFloorLip)
        {
            ++report.floorLipOccludedCount;
        }

        if (sample.inRange && sample.inFov && sample.originLosClear)
        {
            double score = 1.0;
            if (sample.distance > 2.0)
            {
                const double denom = std::max(sightDist - 2.0, 1e-6);
                score = std::clamp(1.0 - (sample.distance - 2.0) / denom, 0.0, 1.0);
            }

            if (sample.targetSector >= 0
                && static_cast<std::size_t>(sample.targetSector) < level.sectors.size())
            {
                const ColorF& ambColor = level.sectors[static_cast<std::size_t>(sample.targetSector)].ambient;
                const double amb = std::clamp(static_cast<double>(ambColor.intensity()), 0.0, 1.0);
                if (amb < 0.5)
                {
                    score *= (amb + 0.2);
                }
            }
            if (options.targetStationary)
            {
                score *= 0.5;
            }
            if (options.aiInactive)
            {
                score *= 0.5;
            }

            sample.detectionScore = score;
            sample.visible = (score > 0.0);
            if (sample.visible)
            {
                ++report.visibleSampleCount;
            }
        }

        report.samples.push_back(sample);
    }

    return report;
}

JumpArcResult traceBallisticJumpArc(const Level& level, const JumpArcRequest& request)
{
    JumpArcResult result{};
    if (!isFiniteVec(request.startPos) || !isFiniteVec(request.horizontalDir) || level.sectors.empty())
    {
        return result;
    }

    std::int32_t curSector = findContainingSector(level, request.startPos, request.startSector);
    if (curSector < 0 || static_cast<std::size_t>(curSector) >= level.sectors.size())
    {
        return result;
    }

    TVector horiz{ request.horizontalDir.x, request.horizontalDir.y, 0.0 };
    if (horiz.LengthSqr() <= 1e-12)
    {
        horiz = TVector{ 0.0, 1.0, 0.0 };
    }
    horiz = horiz.Normalized();

    const auto [speedXY, velZ] = jumpPresetSpeeds(request.preset, request.customSpeedXY, request.customVelZ);
    TVector vel = horiz * speedXY + TVector{ 0.0, 0.0, velZ };
    const double gravity = request.gravityOverride.value_or(
        (std::isfinite(level.header.gravity) && level.header.gravity > 0.0) ? level.header.gravity : 4.0);
    const double radius = std::max(0.0, request.actorRadius);
    const double dt = std::clamp(request.timeStep, 1e-4, 0.05);
    const double maxT = std::clamp(request.maxDuration, dt, 30.0);

    result.launchVelocity = vel;
    result.apexPos = request.startPos;
    result.apexTime = 0.0;
    result.trajectory.push_back(request.startPos);

    TVector pos = request.startPos;
    double elapsed = 0.0;

    while (elapsed < maxT)
    {
        const double stepDt = std::min(dt, maxT - elapsed);
        if (request.airDrag > 0.0)
        {
            const double damp = std::max(0.0, 1.0 - request.airDrag * stepDt);
            vel = vel * damp;
        }
        const TVector nextVel = vel - TVector{ 0.0, 0.0, gravity * stepDt };
        TVector nextPos = pos + (vel + nextVel) * (0.5 * stepDt);
        elapsed += stepDt;

        // Allow multiple portal transitions within one substep if needed.
        for (int portalGuard = 0; portalGuard < 8; ++portalGuard)
        {
            bool crossedPortal = false;
            const Sector& sector = level.sectors[static_cast<std::size_t>(curSector)];
            for (std::size_t s = 0; s < sector.surfaces.size(); ++s)
            {
                const Surface& surf = sector.surfaces[s];
                if (!isPortalPlayerPassable(surf) || surf.vertices.size() < 3)
                {
                    continue;
                }
                const TVector nIn = effectiveInwardNormal(sector, surf);
                const TVector v0 = sectorVertexVec(sector, surf.vertices[0]);
                const double d0 = nIn.Dot(pos - v0);
                const double d1 = nIn.Dot(nextPos - v0);
                if (d0 >= -1e-5 && d1 < 0.0 && (d0 - d1) > 1e-12)
                {
                    const double frac = std::clamp(d0 / (d0 - d1), 0.0, 1.0);
                    const TVector crossPt = pos + (nextPos - pos) * frac;
                    if (!pointInSurfacePolygon3D(sector, surf, crossPt, 1e-3))
                    {
                        continue;
                    }
                    // Check portal top headroom against sphere radius (lintel clip!).
                    double portalMaxZ = -std::numeric_limits<double>::infinity();
                    for (const std::int32_t vi : surf.vertices)
                    {
                        portalMaxZ = std::max(portalMaxZ, sectorVertexVec(sector, vi).z);
                    }
                    if (crossPt.z + radius > portalMaxZ + 1e-4)
                    {
                        if (!result.clippedCeiling)
                        {
                            result.clippedCeiling = true;
                            result.ceilingClipSurface = SurfaceRef{ curSector, static_cast<std::int32_t>(s) };
                            result.ceilingClipPos = crossPt;
                        }
                        // Block passage through low doorway lintel!
                        const TVector pushOut = nIn;
                        nextPos = crossPt + pushOut * std::max(1e-4, radius);
                        const double vn = nextVel.Dot(pushOut);
                        vel = nextVel - pushOut * std::min(0.0, vn);
                        vel.z = std::min(0.0, vel.z);
                        break;
                    }

                    curSector = surf.adjoin->sector;
                    crossedPortal = true;
                    break;
                }
            }
            if (!crossedPortal)
            {
                break;
            }
        }

        // Test solid surfaces in current sector for ceiling/lintel clips and floor landing!
        const Sector& sector = level.sectors[static_cast<std::size_t>(curSector)];
        vel = nextVel;

        for (std::size_t s = 0; s < sector.surfaces.size(); ++s)
        {
            const Surface& surf = sector.surfaces[s];
            if (isPortalPlayerPassable(surf) || surf.vertices.size() < 3)
            {
                continue;
            }
            const TVector nIn = effectiveInwardNormal(sector, surf);
            if (nIn.LengthSqr() <= 1e-12)
            {
                continue;
            }
            const TVector v0 = sectorVertexVec(sector, surf.vertices[0]);
            const double planeDist = nIn.Dot(nextPos - v0);
            if (planeDist > radius + 1e-5)
            {
                continue;
            }
            const TVector closest = closestPointOnSurfacePolygon3D(sector, surf, nIn, nextPos);
            const double sphereDist = nextPos.Distance(closest);
            if (sphereDist > radius + 1e-5 && planeDist >= 0.0)
            {
                continue;
            }
            if (!pointInSurfacePolygon3D(sector, surf, nextPos - nIn * planeDist, radius + 1e-3))
            {
                continue;
            }

            // Upward-facing surface while descending (and past launch t > dt*1.5) => LANDING!
            if (nIn.z > 0.25 && vel.z <= 0.0 && elapsed > dt * 1.5)
            {
                const TVector contactPos = closest + nIn * radius;
                if (contactPos.z > result.apexPos.z)
                {
                    result.apexPos = contactPos;
                    result.apexTime = elapsed;
                }
                result.trajectory.push_back(contactPos);
                result.landed = true;
                result.landingSector = curSector;
                result.landingSurface = SurfaceRef{ curSector, static_cast<std::int32_t>(s) };
                result.landingPos = contactPos;
                result.landingNormal = nIn;
                result.walkableLanding = (nIn.z > 0.80);
                result.slideOffHazard = !result.walkableLanding;
                result.flightTime = elapsed;
                result.impactSpeed = std::max(0.0, -vel.z);
                result.landingFallDamage = fallDamageAtSpeed(result.impactSpeed);
                return result;
            }

            // Ceiling or overhead/vertical lintel obstruction!
            if (nIn.z < -0.2 || (std::abs(nIn.z) <= 0.25 && vel.Dot(nIn) < 0.0))
            {
                if (nIn.z < -0.2 && !result.clippedCeiling)
                {
                    result.clippedCeiling = true;
                    result.ceilingClipSurface = SurfaceRef{ curSector, static_cast<std::int32_t>(s) };
                    result.ceilingClipPos = closest;
                }
                // Push sphere back inside sector and remove inward-opposing velocity component.
                if (planeDist < radius)
                {
                    nextPos = nextPos + nIn * (radius - planeDist + 1e-5);
                }
                const double intoWall = vel.Dot(nIn);
                if (intoWall < 0.0)
                {
                    vel = vel - nIn * intoWall;
                }
            }
        }

        pos = nextPos;
        if (pos.z > result.apexPos.z)
        {
            result.apexPos = pos;
            result.apexTime = elapsed;
        }
        result.trajectory.push_back(pos);
    }

    result.flightTime = elapsed;
    result.landingSector = curSector;
    result.landingPos = pos;
    return result;
}

TVector refractOrReflectWaterPortalRay(
    const TVector incidentDir,
    const TVector interfaceNormal,
    const double eta,
    bool& totalInternalReflection) noexcept
{
    totalInternalReflection = false;
    if (!isFiniteVec(incidentDir) || !isFiniteVec(interfaceNormal) || !std::isfinite(eta) || eta <= 0.0)
    {
        return incidentDir;
    }
    const double dLen = incidentDir.Length();
    const double nLen = interfaceNormal.Length();
    if (dLen <= 1e-12 || nLen <= 1e-12)
    {
        return incidentDir;
    }

    const TVector d = incidentDir * (1.0 / dLen);
    TVector n = interfaceNormal * (1.0 / nLen);
    // Orient n into the incident medium so d . n <= 0 and c1 = -d . n = cos(theta_1) >= 0.
    if (d.Dot(n) > 0.0)
    {
        n = -n;
    }
    const double c1 = std::clamp(-d.Dot(n), 0.0, 1.0);
    const double k = 1.0 - eta * eta * (1.0 - c1 * c1);
    if (k < 0.0)
    {
        totalInternalReflection = true;
        return (d + n * (2.0 * c1)).Normalized();
    }
    return (d * eta + n * (eta * c1 - std::sqrt(k))).Normalized();
}

ColorF computePerBodyWaterAttenuation(
    const std::span<const WaterSegmentSpan> segments,
    const double absorptionUnitDepth) noexcept
{
    const double unitDepth = (std::isfinite(absorptionUnitDepth) && absorptionUnitDepth > 1e-6)
        ? absorptionUnitDepth
        : 1.0;

    double r = 1.0;
    double g = 1.0;
    double b = 1.0;
    double bodyDepth = 0.0;

    for (const WaterSegmentSpan& seg : segments)
    {
        if (!std::isfinite(seg.length) || seg.length <= 0.0)
        {
            if (!seg.underwater)
            {
                bodyDepth = 0.0;
            }
            continue;
        }
        if (!seg.underwater)
        {
            bodyDepth = 0.0;
            continue;
        }

        const double prevClamped = std::clamp(bodyDepth / unitDepth, 0.0, 1.0);
        bodyDepth += seg.length;
        const double nextClamped = std::clamp(bodyDepth / unitDepth, 0.0, 1.0);
        const double deltaExp = nextClamped - prevClamped;
        if (deltaExp > 0.0)
        {
            const double tr = std::clamp(static_cast<double>(seg.tint.r), 1e-6, 1.0);
            const double tg = std::clamp(static_cast<double>(seg.tint.g), 1e-6, 1.0);
            const double tb = std::clamp(static_cast<double>(seg.tint.b), 1e-6, 1.0);
            r *= std::pow(tr, deltaExp);
            g *= std::pow(tg, deltaExp);
            b *= std::pow(tb, deltaExp);
        }
    }

    return ColorF{
        static_cast<float>(std::clamp(r, 0.0, 1.0)),
        static_cast<float>(std::clamp(g, 0.0, 1.0)),
        static_cast<float>(std::clamp(b, 0.0, 1.0)),
        1.0f,
    };
}

WaterRayTraceResult traceWaterOpticalRay(
    const Level& level,
    const std::int32_t startSector,
    const TVector origin,
    const TVector direction,
    const double maxDistance,
    const bool refractWater) noexcept
{
    WaterRayTraceResult out{};
    out.finalSector = startSector;
    out.hitPos = origin;
    if (startSector < 0 || static_cast<std::size_t>(startSector) >= level.sectors.size()
        || !isFiniteVec(origin) || !isFiniteVec(direction) || direction.LengthSqr() <= 1e-12
        || !std::isfinite(maxDistance) || maxDistance <= 0.0)
    {
        return out;
    }

    constexpr double kAirIndex = 1.0;
    constexpr double kWaterIndex = 1.333;

    std::int32_t curSector = startSector;
    TVector curPos = origin;
    TVector curDir = direction.Normalized();
    out.finalDirection = curDir;
    double remaining = maxDistance;
    std::vector<WaterSegmentSpan> spans;

    for (int hop = 0; hop < 128 && remaining > 1e-6; ++hop)
    {
        const Sector& sector = level.sectors[static_cast<std::size_t>(curSector)];
        const bool curUnderwater = (sector.flags & SECF_Underwater) != 0;

        double bestDist = std::numeric_limits<double>::infinity();
        std::int32_t hitSurfIdx = -1;

        for (std::size_t s = 0; s < sector.surfaces.size(); ++s)
        {
            const Surface& surf = sector.surfaces[s];
            if (surf.vertices.size() < 3)
            {
                continue;
            }
            const TVector nIn = effectiveInwardNormal(sector, surf);
            const double denom = nIn.Dot(curDir);
            if (denom >= -1e-10)
            {
                continue;
            }
            const TVector v0 = sectorVertexVec(sector, surf.vertices[0]);
            const double dist = nIn.Dot(v0 - curPos) / denom;
            if (dist < -1e-5 || dist > remaining + 1e-5)
            {
                continue;
            }
            const TVector hitPt = curPos + curDir * std::max(0.0, dist);
            if (!pointInSurfacePolygon3D(sector, surf, hitPt, 5e-4))
            {
                continue;
            }
            if (dist < bestDist)
            {
                bestDist = std::max(0.0, dist);
                hitSurfIdx = static_cast<std::int32_t>(s);
            }
        }

        if (hitSurfIdx < 0)
        {
            spans.push_back(WaterSegmentSpan{ curUnderwater, remaining, sector.tint });
            if (curUnderwater)
            {
                out.underwaterDistance += remaining;
            }
            curPos = curPos + curDir * remaining;
            out.totalDistance += remaining;
            remaining = 0.0;
            break;
        }

        spans.push_back(WaterSegmentSpan{ curUnderwater, bestDist, sector.tint });
        if (curUnderwater)
        {
            out.underwaterDistance += bestDist;
        }
        curPos = curPos + curDir * bestDist;
        out.totalDistance += bestDist;
        remaining -= bestDist;

        const Surface& surf = sector.surfaces[static_cast<std::size_t>(hitSurfIdx)];
        if (!surf.adjoin.has_value() || surf.adjoin->sector < 0
            || static_cast<std::size_t>(surf.adjoin->sector) >= level.sectors.size())
        {
            out.hitSolid = true;
            out.finalSector = curSector;
            out.hitSurface = SurfaceRef{ curSector, hitSurfIdx };
            out.hitPos = curPos;
            out.finalDirection = curDir;
            out.attenuation = computePerBodyWaterAttenuation(spans);
            return out;
        }

        const std::int32_t nextSectorIdx = surf.adjoin->sector;
        const Sector& nextSector = level.sectors[static_cast<std::size_t>(nextSectorIdx)];
        const bool nextUnderwater = (nextSector.flags & SECF_Underwater) != 0;

        const TVector nIn = effectiveInwardNormal(sector, surf);
        if (refractWater && curUnderwater != nextUnderwater)
        {
            const double eta = curUnderwater ? (kWaterIndex / kAirIndex) : (kAirIndex / kWaterIndex);
            bool tir = false;
            curDir = refractOrReflectWaterPortalRay(curDir, nIn, eta, tir);
            out.finalDirection = curDir;
            if (tir)
            {
                // Total Internal Reflection: reflect back into the SAME underwater sector!
                out.totalInternalReflection = true;
                curPos = curPos + nIn * 1e-5;
                continue;
            }
            out.refracted = true;
        }

        curSector = nextSectorIdx;
        curPos = curPos + curDir * 1e-5;
    }

    out.finalSector = curSector;
    out.hitPos = curPos;
    out.finalDirection = curDir;
    out.attenuation = computePerBodyWaterAttenuation(spans);
    return out;
}

std::vector<RayLightingBlocker> collectStaticLevelGeoBlockers(
    const Level& level,
    const assets::Templates& templates,
    const assets::ResourceLocator& resources)
{
    std::vector<RayLightingBlocker> blockers;
    if (level.sectors.empty() || level.things.empty())
    {
        return blockers;
    }

    std::vector<TBox> sectorBoxes(level.sectors.size());
    for (std::size_t s = 0; s < level.sectors.size(); ++s)
    {
        sectorBoxes[s] = sectorCalcBBox(level.sectors[s]);
    }

    std::unordered_map<std::string, std::optional<assets::Model3do>> modelCache;
    auto loadModel = [&](const std::string& name) -> const assets::Model3do* {
        if (const auto it = modelCache.find(name); it != modelCache.end())
        {
            return it->second.has_value() ? &(*it->second) : nullptr;
        }
        auto bytes = resources.tryReadBinary(name, 16u * 1024u * 1024u);
        if (!bytes.has_value())
        {
            bytes = resources.tryReadBinary("3do/" + name, 16u * 1024u * 1024u);
        }
        std::optional<assets::Model3do> parsed;
        if (bytes.has_value())
        {
            try
            {
                assets::Model3doLoadOptions loadOpts{};
                loadOpts.lod = 0;
                loadOpts.applyHierarchyTransforms = true;
                parsed = assets::loadFrom3DO(*bytes, loadOpts);
            }
            catch (const std::exception&)
            {
                parsed.reset();
            }
        }
        const auto [insertedIt, _] = modelCache.emplace(name, std::move(parsed));
        return insertedIt->second.has_value() ? &(*insertedIt->second) : nullptr;
    };

    for (const Thing& thing : level.things)
    {
        if ((thing.editorFlags & EF_DoNotExport) != 0u)
        {
            continue;
        }
        const TVector pos{ thing.x, thing.y, thing.z };
        const TVector pyr{ thing.pch, thing.yaw, thing.rol };
        if (!isFiniteVec(pos) || !isFiniteVec(pyr))
        {
            continue;
        }

        const auto flags = static_cast<std::uint32_t>(thingFlags(level, &templates, thing));
        // Skip disabled or invisible Things; require static LEVELGEO / ARCH flag (0x48: 0x40 | 0x08).
        if ((flags & static_cast<std::uint32_t>(TF_DISABLED | TF_INVISIBLE)) != 0u)
        {
            continue;
        }
        if ((flags & 0x48u) == 0u)
        {
            continue;
        }

        // Exclude actors, players, pickups/items, weapons, explosions, particles, ghosts, and path movers.
        if (thingCountFrames(thing) > 0)
        {
            continue;
        }
        if (const TplValue* moveVal = thingFindValue(level, &templates, thing, "move"))
        {
            const std::string moveStr(sed::text::trimView(
                moveVal->stringValue.empty() ? moveVal->asString() : moveVal->stringValue));
            if (!moveStr.empty() && !sed::text::iequalsAscii(moveStr, "none"))
            {
                continue;
            }
        }
        if (const TplValue* typeVal = thingFindValue(level, &templates, thing, "type"))
        {
            const std::string typeStr(sed::text::trimView(
                typeVal->stringValue.empty() ? typeVal->asString() : typeVal->stringValue));
            for (const std::string_view excluded :
                 { "actor", "player", "item", "powerup", "weapon", "explosion", "particle", "ghost", "corpse" })
            {
                if (sed::text::iequalsAscii(typeStr, excluded))
                {
                    typeVal = nullptr;
                    break;
                }
            }
            if (typeVal == nullptr)
            {
                continue;
            }
        }

        const TplValue* modelVal = thingFindValue(level, &templates, thing, "model3d");
        if (modelVal == nullptr)
        {
            modelVal = thingFindValue(level, &templates, thing, "model3do");
        }
        const std::string modelName = normalizedResourceName(modelVal, ".3do");
        if (modelName.empty())
        {
            continue;
        }

        const assets::Model3do* model = loadModel(modelName);
        if (model == nullptr)
        {
            continue;
        }

        const TMatrix43 worldTransform = TMatrix43::Create(pos, pyr);

        for (const assets::Model3doMesh& mesh : model->meshes)
        {
            if (mesh.geo == 0 || mesh.vertices.empty())
            {
                continue;
            }
            std::vector<TVector> worldVerts(mesh.vertices.size());
            for (std::size_t v = 0; v < mesh.vertices.size(); ++v)
            {
                worldVerts[v] = worldTransform.TransformPoint(
                    TVector{ mesh.vertices[v].x, mesh.vertices[v].y, mesh.vertices[v].z });
            }

            for (const assets::Model3doFace& face : mesh.faces)
            {
                if (face.geo == 0 || (face.faceFlags & FF_Transluent) != 0u || face.vertices.size() < 3)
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
                    const TVector& va = worldVerts[static_cast<std::size_t>(i0)];
                    const TVector& vb = worldVerts[static_cast<std::size_t>(i1)];
                    const TVector& vc = worldVerts[static_cast<std::size_t>(i2)];
                    if (!isFiniteVec(va) || !isFiniteVec(vb) || !isFiniteVec(vc))
                    {
                        continue;
                    }

                    TBox triBox{};
                    setBox(
                        triBox,
                        std::min({ va.x, vb.x, vc.x }),
                        std::max({ va.x, vb.x, vc.x }),
                        std::min({ va.y, vb.y, vc.y }),
                        std::max({ va.y, vb.y, vc.y }),
                        std::min({ va.z, vb.z, vc.z }),
                        std::max({ va.z, vb.z, vc.z }));

                    const RayLightTriangle rayTri{
                        .a = { static_cast<float>(va.x), static_cast<float>(va.y), static_cast<float>(va.z) },
                        .b = { static_cast<float>(vb.x), static_cast<float>(vb.y), static_cast<float>(vb.z) },
                        .c = { static_cast<float>(vc.x), static_cast<float>(vc.y), static_cast<float>(vc.z) },
                    };
                    const TVector centroid = (va + vb + vc) * (1.0 / 3.0);

                    for (std::size_t secIdx = 0; secIdx < level.sectors.size(); ++secIdx)
                    {
                        if (!doBoxesIntersect(triBox, sectorBoxes[secIdx]))
                        {
                            continue;
                        }
                        const Sector& sec = level.sectors[secIdx];
                        if (static_cast<std::int32_t>(secIdx) == thing.sector
                            || sectorContainsPointRobust(sec, va)
                            || sectorContainsPointRobust(sec, vb)
                            || sectorContainsPointRobust(sec, vc)
                            || sectorContainsPointRobust(sec, centroid))
                        {
                            blockers.push_back(RayLightingBlocker{
                                .sector = static_cast<std::int32_t>(secIdx),
                                .triangle = rayTri,
                            });
                        }
                    }
                }
            }
        }
    }

    return blockers;
}

} // namespace sed::level
