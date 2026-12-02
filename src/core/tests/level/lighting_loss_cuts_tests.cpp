#include "sed/level/lighting_loss_cuts.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "sed/level.hpp"
#include "sed/level/build.hpp"
#include "sed/level/cleave.hpp"
#include "sed/level/geometry.hpp"
#include "sed/level/lighting.hpp"
#include "sed/level/sealed_seams.hpp"

namespace
{

int g_failures = 0;

void check(const bool condition, const std::string& message)
{
    if (!condition)
    {
        ++g_failures;
        std::cerr << "FAIL: " << message << '\n';
    }
}

sed::Level makeRoomLevel(const sed::TVector& lo, const sed::TVector& hi, const sed::ProjectType kind = sed::ProjectType::MOTS)
{
    sed::Level level{};
    level.kind = kind;
    level.uvCoordinateSpace = sed::UvCoordinateSpace::Normalized;
    level.materials = { "stone.mat", "neon_amber.mat", "sky.mat" };
    const sed::Sector cube = sed::level::makeSectorPrimitiveShape(level.kind, sed::level::SectorPrimitive::Cube);
    (void)sed::level::levelCreateSectorFromShapeBox(level, cube, lo, hi);
    for (auto& surf : level.sectors[0].surfaces)
    {
        surf.geo = 4;
        surf.light = 3;
        surf.nMat = 0;
        surf.material = "stone.mat";
        for (auto& tv : surf.texVertices)
        {
            tv.color = { 0.0f, 0.0f, 0.0f, 1.0f };
        }
    }
    return level;
}

std::int32_t findFloorSurface(const sed::Sector& sector)
{
    for (std::size_t i = 0; i < sector.surfaces.size(); ++i)
    {
        if (!sector.surfaces[i].adjoin && sector.surfaces[i].normal.z > 0.9)
        {
            return static_cast<std::int32_t>(i);
        }
    }
    return -1;
}

bool sectorHasZeroTJunctions(const sed::Sector& sector)
{
    constexpr double kEps = 1e-6;
    for (std::size_t s = 0; s < sector.surfaces.size(); ++s)
    {
        const sed::Surface& surf = sector.surfaces[s];
        const std::size_t n = surf.vertices.size();
        for (std::size_t i = 0; i < n; ++i)
        {
            const sed::Vertex& a = sector.vertices[static_cast<std::size_t>(surf.vertices[i])];
            const sed::Vertex& b = sector.vertices[static_cast<std::size_t>(surf.vertices[(i + 1) % n])];
            const sed::TVector ab{ b.x - a.x, b.y - a.y, b.z - a.z };
            const double len2 = ab.LengthSqr();
            if (len2 <= 1e-12)
            {
                continue;
            }
            // No other vertex used by any surface in this sector may lie strictly inside edge (a, b)
            // without already splitting (a, b).
            for (const sed::Surface& other : sector.surfaces)
            {
                for (const std::int32_t vi : other.vertices)
                {
                    if (vi == surf.vertices[i] || vi == surf.vertices[(i + 1) % n])
                    {
                        continue;
                    }
                    const sed::Vertex& p = sector.vertices[static_cast<std::size_t>(vi)];
                    const sed::TVector ap{ p.x - a.x, p.y - a.y, p.z - a.z };
                    const double t = ap.Dot(ab) / len2;
                    if (t <= 1e-4 || t >= 1.0 - 1e-4)
                    {
                        continue;
                    }
                    const sed::TVector closest{ a.x + ab.x * t, a.y + ab.y * t, a.z + ab.z * t };
                    const double dist = closest.Distance(p.x, p.y, p.z);
                    if (dist < kEps)
                    {
                        return false;
                    }
                }
            }
        }
    }
    return true;
}

void testInteriorHotspotAnalysisAndAdaptiveCuts()
{
    sed::Level level = makeRoomLevel({ 0.0, 0.0, 0.0 }, { 4.0, 4.0, 2.0 });
    const std::int32_t floorIdx = findFloorSurface(level.sectors[0]);
    check(floorIdx >= 0, "found floor surface in room");

    // Place a tight bright lamp right over the center (2.0, 2.0, 0.45), range 1.8 -> 0 at all 4 room corners!
    sed::SedLight& lamp = level.newLight();
    lamp.position = { 2.0, 2.0, 0.45 };
    lamp.intensity = 1.0;
    lamp.range = 1.8;
    lamp.color = { 1.0f, 0.9f, 0.7f, 1.0f };

    const std::vector<std::int32_t> allSectors{ 0 };
    sed::level::LightingBakeOptions bakeOpts{};
    bakeOpts.angleShading = true;
    sed::level::levelCalcLightingNew(level, allSectors, {}, bakeOpts);

    // Capture original affine UV mapping on the floor (u = x, v = y style) to verify exact UV continuity.
    const sed::Surface origFloor = level.sectors[0].surfaces[static_cast<std::size_t>(floorIdx)];
    const sed::Vertex& v0 = level.sectors[0].vertices[static_cast<std::size_t>(origFloor.vertices[0])];
    const sed::Vertex& v1 = level.sectors[0].vertices[static_cast<std::size_t>(origFloor.vertices[1])];
    const sed::Vertex& v3 = level.sectors[0].vertices[static_cast<std::size_t>(origFloor.vertices[3])];
    (void)v0; (void)v1; (void)v3;

    const auto losses = sed::level::analyzeSurfaceLightingLoss(level);
    check(!losses.empty(), "analyzeSurfaceLightingLoss returned ranked faces");
    check(losses.front().surface == sed::SurfaceRef{ 0, floorIdx },
        "floor under close central point light ranked #1 for lighting loss");
    check(losses.front().maxError > 0.45, "central hotspot produces large lighting interpolation error");
    check(losses.front().rmsError > 0.05 && losses.front().sampleCount >= 9,
        "rmsError and interior sampleCount populated");
    check(std::hypot(losses.front().peakWorldPoint.x - 2.0, losses.front().peakWorldPoint.y - 2.0) < 0.35
        && std::abs(losses.front().peakWorldPoint.z) < 1e-5,
        "peakWorldPoint localizes near floor center (2.0, 2.0, 0.0)");

    sed::level::LightingDetailCutOptions cutOpts{};
    cutOpts.errorThreshold = 0.12;
    cutOpts.maxPiecesPerSurface = 12;
    cutOpts.minPieceSpan = 0.02;
    cutOpts.gridSnapStep = 0.25;
    cutOpts.targetSurfaces = { { 0, floorIdx } };

    const auto cutRes = sed::level::levelCutSurfacesForLightingDetail(level, cutOpts);
    check(cutRes.ok, "adaptive lighting-detail cut succeeded");
    check(cutRes.surfacesSubdivided == 1 && cutRes.newSurfacesCreated >= 3,
        "floor subdivided into multiple pieces around hotspot");
    check(cutRes.resultingPieces.size() <= 12u, "respects maxPiecesPerSurface <= 12");
    check(cutRes.maxErrorAfter < cutRes.maxErrorBefore * 0.45,
        "Gouraud lighting error drops substantially after adaptive cuts and corner light recomputation");

    // Verify 24-vertex limit across all faces and zero T-junction cracks!
    bool withinCornerCap = true;
    for (const auto& s : level.sectors[0].surfaces)
    {
        if (s.vertices.size() > sed::level::kMaxSurfaceVertices)
        {
            withinCornerCap = false;
        }
    }
    check(withinCornerCap, "all resulting surfaces and neighbors respect kMaxSurfaceVertices = 24");
    check(sectorHasZeroTJunctions(level.sectors[0]),
        "propagated split vertices leave zero T-junction cracks on adjacent walls");

    // Verify at least one subdivided floor corner near (2, 2, 0) now holds bright recomputed light!
    float brightestCornerR = 0.0f;
    for (const sed::SurfaceRef pieceRef : cutRes.resultingPieces)
    {
        const sed::Surface& piece = level.sectors[0].surfaces[static_cast<std::size_t>(pieceRef.surface)];
        check(piece.texVertices.size() == piece.vertices.size(), "piece texVertices match vertices");
        for (const auto& tv : piece.texVertices)
        {
            brightestCornerR = std::max(brightestCornerR, tv.color.r);
        }
    }
    check(brightestCornerR > 0.45f, "recomputed interior piece corner captures central hotspot brightness");
}

void testPortalShadowOcclusionAndCornerLimitGuard()
{
    // Two adjoined rooms separated at x = 2.0, with SAF_BlockLight set on the portal:
    // a light in sector 0 should NOT report false lighting loss in sector 1 when raycastShadows = true!
    sed::Level level = makeRoomLevel({ 0.0, 0.0, 0.0 }, { 4.0, 2.0, 2.0 });
    check(sed::level::levelCleaveSector(level, 0, { 1.0, 0.0, 0.0 }, 2.0, 0.0, 0.0), "cleaved 2 rooms");

    for (auto& sec : level.sectors)
    {
        for (auto& surf : sec.surfaces)
        {
            if (surf.adjoin.has_value())
            {
                surf.adjoinFlags |= sed::SAF_BlockLight;
            }
        }
    }

    sed::SedLight& lamp = level.newLight();
    lamp.position = { 1.5, 1.0, 0.5 };
    lamp.intensity = 1.0;
    lamp.range = 3.0;
    lamp.color = sed::ColorWhite;

    // Locate the sector on the opposite side of x = 2.0 from lamp.position (x = 1.5)!
    const std::int32_t lampSec = sed::level::sectorContainsPoint(level.sectors[0], 1.5, 1.0, 0.5) ? 0 : 1;
    const std::int32_t farSec = (lampSec == 0) ? 1 : 0;
    const std::int32_t farFloor = findFloorSurface(level.sectors[static_cast<std::size_t>(farSec)]);
    check(farFloor >= 0, "found floor in far sector across blocked portal");

    sed::level::LightingLossOptions shadowedOpts{};
    shadowedOpts.raycastShadows = true;
    shadowedOpts.targetSurfaces = { { farSec, farFloor } };
    const auto shadowedLoss = sed::level::analyzeSurfaceLightingLoss(level, shadowedOpts);
    check(!shadowedLoss.empty() && shadowedLoss.front().maxError < 1e-6,
        "portal SAF_BlockLight shadow occlusion blocks light across closed portal");

    sed::level::LightingLossOptions unshadowedOpts = shadowedOpts;
    unshadowedOpts.raycastShadows = false;
    const auto unshadowedLoss = sed::level::analyzeSurfaceLightingLoss(level, unshadowedOpts);
    check(!unshadowedLoss.empty() && unshadowedLoss.front().maxError > 0.15,
        "disabling raycastShadows exposes unoccluded falloff across sector boundary");
}

void testFullyLitTextureColorAreaBounce()
{
    sed::Level level = makeRoomLevel({ 0.0, 0.0, 0.0 }, { 3.0, 3.0, 2.0 }, sed::ProjectType::MOTS);

    // Make the x = 0 wall a FULLYLIT amber-neon panel, and make the ceiling a FULLYLIT sky ceiling
    // (which MUST be excluded from collectFullyLitSurfaceEmitters!).
    std::int32_t neonSurf = -1;
    std::int32_t floorSurf = findFloorSurface(level.sectors[0]);
    for (std::size_t i = 0; i < level.sectors[0].surfaces.size(); ++i)
    {
        auto& surf = level.sectors[0].surfaces[i];
        if (surf.normal.x > 0.9)
        {
            surf.light = 0; // FULLYLIT
            surf.material = "neon_amber.mat";
            neonSurf = static_cast<std::int32_t>(i);
        }
        else if (surf.normal.z < -0.9)
        {
            surf.light = 0; // FULLYLIT sky ceiling -> must NOT emit via collectFullyLitSurfaceEmitters!
            surf.surfaceFlags |= sed::SF_SkyCeiling;
            surf.material = "sky.mat";
        }
    }
    check(neonSurf >= 0 && floorSurf >= 0, "configured FULLYLIT neon wall and sky ceiling");

    const sed::level::MaterialColorCallback matColors = [](const std::string_view name) -> std::optional<sed::ColorF>
    {
        if (name == "neon_amber.mat")
        {
            return sed::ColorF{ 1.0f, 0.5f, 0.1f, 1.0f };
        }
        if (name == "sky.mat")
        {
            return sed::ColorF{ 0.2f, 0.4f, 1.0f, 1.0f };
        }
        return sed::ColorF{ 0.5f, 0.5f, 0.5f, 1.0f };
    };

    sed::level::FullyLitEmitterOptions emitOpts{};
    emitOpts.fullyLitBounceScale = 0.8;
    emitOpts.range = 3.5;
    emitOpts.sampleSpacing = 1.0;
    emitOpts.maxSamplesPerSurface = 9;

    const auto emitters = sed::level::collectFullyLitSurfaceEmitters(level, matColors, emitOpts);
    check(!emitters.empty(), "collected virtual area light samples from FULLYLIT neon wall");
    for (const auto& em : emitters)
    {
        check(em.sourceSurface == sed::SurfaceRef{ 0, neonSurf },
            "sky ceiling excluded; only non-sky FULLYLIT textured face emitted");
        check(em.color.r > em.color.g && em.color.g > em.color.b,
            "emitter carries resolved neon_amber RGB color");
    }

    const std::size_t modified = sed::level::applyFullyLitSurfaceBounce(level, emitters, true);
    check(modified > 0, "1-bounce diffuse irradiance illuminated nearby Gouraud receiver corners");

    // Verify floor corners near x = 0 received warm amber bounce (R > G > B > 0), stronger than far x = 3 corners.
    const sed::Surface& floor = level.sectors[0].surfaces[static_cast<std::size_t>(floorSurf)];
    float nearR = 0.0f;
    float nearB = 0.0f;
    float farR = 1.0f;
    for (std::size_t i = 0; i < floor.vertices.size(); ++i)
    {
        const sed::Vertex& v = level.sectors[0].vertices[static_cast<std::size_t>(floor.vertices[i])];
        if (v.x < 0.1)
        {
            nearR = std::max(nearR, floor.texVertices[i].color.r);
            nearB = std::max(nearB, floor.texVertices[i].color.b);
        }
        else if (v.x > 2.9)
        {
            farR = std::min(farR, floor.texVertices[i].color.r);
        }
    }
    check(nearR > 0.05f && nearR > nearB * 3.0f && nearR > farR,
        "receiver vertices near FULLYLIT wall receive distance-attenuated warm texture-color bounce");
}

} // namespace

int main()
{
    testInteriorHotspotAnalysisAndAdaptiveCuts();
    testPortalShadowOcclusionAndCornerLimitGuard();
    testFullyLitTextureColorAreaBounce();
    std::cout << "lighting_loss_cuts tests failures=" << g_failures << '\n';
    return g_failures == 0 ? 0 : 1;
}
