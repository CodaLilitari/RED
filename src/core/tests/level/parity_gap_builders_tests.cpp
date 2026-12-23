#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

#include "sed/level/build.hpp"
#include "sed/level/cleave.hpp"
#include "sed/level/edit.hpp"
#include "sed/level/geometry.hpp"
#include "sed/level/parity_gap_builders.hpp"
#include "sed/level/surface_validation.hpp"

namespace
{

int gFailures = 0;

void check(const bool cond, const char* expr, const int line, const std::string& msg = {})
{
    if (!cond)
    {
        std::cerr << "[FAIL] parity_gap_builders_tests.cpp:" << line << ": " << expr;
        if (!msg.empty())
        {
            std::cerr << " (" << msg << ")";
        }
        std::cerr << "\n";
        ++gFailures;
    }
}

#define CHECK(cond) check((cond), #cond, __LINE__)
#define CHECK_MSG(cond, msg) check((cond), #cond, __LINE__, (msg))

void testConeAndSphereSectors()
{
    using namespace sed;
    using namespace sed::level;

    Level level{};
    level.masterCMP = "dflt.cmp";

    // 1. Sharp apex cone (12 sides -> 13 vertices, 13 faces: 1 base 12-gon + 12 side triangles).
    const auto apexCone = levelBuildConeSector(level, ConeSectorOptions{
        .baseCenter = { 1.0, -2.0, 0.0 },
        .axisDir = { 0.0, 0.0, 1.0 },
        .baseRadius = 2.0,
        .topRadius = 0.0,
        .height = 4.0,
        .sides = 12,
        .material = "rock.mat",
    });
    CHECK_MSG(apexCone.ok(), apexCone.ok() ? "" : apexCone.error());
    if (apexCone.ok())
    {
        const Sector& sec = level.sectors[static_cast<std::size_t>(*apexCone)];
        CHECK(sec.vertices.size() == 13u);
        CHECK(sec.surfaces.size() == 13u);
        CHECK(sectorIsConvex(sec));
        CHECK(sectorContainsPoint(sec, 1.0, -2.0, 1.0));
        CHECK(!sectorContainsPoint(sec, 1.0, -2.0, 4.5));
    }

    // 2. Tilted frustum (16 sides -> 32 vertices, 18 planar faces: 2 caps + 16 trapezoids).
    const auto frustum = levelBuildConeSector(level, ConeSectorOptions{
        .baseCenter = { 10.0, 0.0, 0.0 },
        .axisDir = { 0.25, -0.15, 1.0 },
        .baseRadius = 2.5,
        .topRadius = 1.1,
        .height = 3.2,
        .sides = 16,
        .material = "trim.mat",
    });
    CHECK_MSG(frustum.ok(), frustum.ok() ? "" : frustum.error());
    if (frustum.ok())
    {
        const Sector& sec = level.sectors[static_cast<std::size_t>(*frustum)];
        CHECK(sec.vertices.size() == 32u);
        CHECK(sec.surfaces.size() >= 18u);
        CHECK(sectorIsConvex(sec));
        for (const Surface& s : sec.surfaces)
        {
            CHECK(surfaceIsPlanar(sec, s));
            CHECK(surfaceIsConvex(sec, s));
            CHECK(s.vertices.size() <= kMaxRetailSurfaceVertices);
        }
    }

    // 3. Refuse out-of-bounds sides (> 24 or < 3).
    CHECK(!levelBuildConeSector(level, ConeSectorOptions{ .sides = 25 }).ok());
    CHECK(!levelBuildConeSector(level, ConeSectorOptions{ .sides = 2 }).ok());

    // 4. UV-sphere with planar trapezoid mid-latitude quads and polar triangle fans.
    const auto sphere = levelBuildSphereSector(level, SphereSectorOptions{
        .center = { -8.0, 4.0, 2.0 },
        .axisDir = { 0.0, 0.0, 1.0 },
        .radius = 2.5,
        .slices = 16,
        .stacks = 8,
        .material = "dome.mat",
    });
    CHECK_MSG(sphere.ok(), sphere.ok() ? "" : sphere.error());
    if (sphere.ok())
    {
        const Sector& sec = level.sectors[static_cast<std::size_t>(*sphere)];
        // 2 poles + 7 rings * 16 slices = 114 vertices; 2*16 polar tris + 6*16 mid quads = 128 faces.
        CHECK(sec.vertices.size() == 114u);
        CHECK(sec.surfaces.size() == 128u);
        CHECK(sectorIsConvex(sec));
        CHECK(sectorContainsPoint(sec, -8.0, 4.0, 2.0));
        for (const Surface& s : sec.surfaces)
        {
            CHECK(s.vertices.size() == 3u || s.vertices.size() == 4u);
            CHECK(surfaceIsPlanar(sec, s));
            CHECK(surfaceIsConvex(sec, s));
        }
    }

    CHECK(!levelBuildSphereSector(level, SphereSectorOptions{ .slices = 25, .stacks = 6 }).ok());
    CHECK(levelValidateSurfaceRetailLimits(level).empty());
}

void testQuickhullSectorFromPointCloud()
{
    using namespace sed;
    using namespace sed::level;

    Level level{};
    level.masterCMP = "dflt.cmp";

    // 8 cube corners + 2 strictly interior points + 1 face-interior point + 1 duplicate corner (12 points total).
    const std::vector<TVector> cloud{
        { -1.5, -2.0, -0.5 },
        {  1.5, -2.0, -0.5 },
        {  1.5,  2.0, -0.5 },
        { -1.5,  2.0, -0.5 },
        { -1.5, -2.0,  2.5 },
        {  1.5, -2.0,  2.5 },
        {  1.5,  2.0,  2.5 },
        { -1.5,  2.0,  2.5 },
        {  0.0,  0.0,  1.0 }, // interior
        { -0.4,  0.7,  0.3 }, // interior
        {  1.5,  0.2,  1.1 }, // on +X face interior
        {  1.5,  2.0,  2.5 }, // duplicate corner
    };

    const auto hullIdx = levelBuildSectorFromPointCloud(level, cloud, 1e-4);
    CHECK_MSG(hullIdx.ok(), hullIdx.ok() ? "" : hullIdx.error());
    if (hullIdx.ok())
    {
        const Sector& sec = level.sectors[static_cast<std::size_t>(*hullIdx)];
        // Interior & face-interior points are ignored; 12 triangles merge into 6 exact quads on 8 corners!
        CHECK(sec.vertices.size() == 8u);
        CHECK(sec.surfaces.size() == 6u);
        CHECK(sectorIsConvex(sec));
        CHECK(sectorContainsPoint(sec, 0.0, 0.0, 1.0));

        const TVector center{ 0.0, 0.0, 1.0 };
        for (const Surface& surf : sec.surfaces)
        {
            CHECK(surf.vertices.size() == 4u);
            const Vertex& v0 = sec.vertices[static_cast<std::size_t>(surf.vertices[0])];
            const double inwardDot = surf.normal.Dot(center - TVector{ v0.x, v0.y, v0.z });
            CHECK(inwardDot > 0.4);
        }
    }

    // Refuse coplanar & < 4 point clouds.
    const std::vector<TVector> coplanar{
        { 0.0, 0.0, 0.0 },
        { 2.0, 0.0, 0.0 },
        { 2.0, 2.0, 0.0 },
        { 0.0, 2.0, 0.0 },
        { 1.0, 1.0, 0.0 },
    };
    CHECK(!levelBuildSectorFromPointCloud(level, coplanar).ok());

    const std::vector<TVector> tooFew{
        { 0.0, 0.0, 0.0 },
        { 1.0, 0.0, 0.0 },
        { 0.0, 1.0, 0.0 },
    };
    CHECK(!levelBuildSectorFromPointCloud(level, tooFew).ok());
    CHECK(levelValidateSurfaceRetailLimits(level).empty());
}

/**
 * A corner that lies a hair above or below the plane of its neighbours is a real corner. The hull has to
 * fold that side outward, whichever diagonal it began with.
 */
void testPointCloudWithAlmostFlatSides()
{
    using namespace sed;
    using namespace sed::level;

    constexpr std::size_t kCorners = 8;
    for (const double lift : { 1e-13, 1e-12, 1e-11, 1e-10, 1e-9, 1e-8, 1e-7, 1e-6, 1e-5, 1e-4 })
    {
        int refused = 0;
        std::string reason{};
        for (std::size_t moved = 0; moved < kCorners * 6u; ++moved)
        {
            // A box that leans and stands off the axes, so that no coordinate is exact.
            std::vector<TVector> cloud{};
            for (std::size_t corner = 0; corner < kCorners; ++corner)
            {
                TVector local{ corner % 2u ? 1.3 : -1.3, corner / 2u % 2u ? 0.9 : -0.9, corner / 4u ? 1.8 : 0.0 };
                if (corner == moved % kCorners)
                {
                    const std::size_t direction = moved / kCorners;
                    const double step = direction % 2u ? lift : -lift;
                    local.x += direction / 2u == 0u ? step : 0.0;
                    local.y += direction / 2u == 1u ? step : 0.0;
                    local.z += direction / 2u == 2u ? step : 0.0;
                }
                cloud.push_back({
                    12.7 + 0.8 * local.x - 0.6 * local.y + 0.1 * local.z,
                    45.6 + 0.6 * local.x + 0.8 * local.y - 0.2 * local.z,
                    5.9 + 0.05 * local.x + local.z,
                });
            }
            Level level{};
            level.masterCMP = "dflt.cmp";
            const auto built = levelBuildSectorFromPointCloud(level, cloud, 1e-5);
            if (!built.ok())
            {
                ++refused;
                reason = built.error();
                continue;
            }
            const Sector& sec = level.sectors[static_cast<std::size_t>(*built)];
            CHECK(sec.vertices.size() == kCorners);
            CHECK(sectorIsConvex(sec));
        }
        CHECK_MSG(refused == 0, std::to_string(refused) + " of " + std::to_string(kCorners * 6u) + " boxes with a corner "
            + std::to_string(lift * 1e6) + "e-6 out of place were refused: " + reason);
    }
}

void testDeleteVertexAndDissolveSurface()
{
    using namespace sed;
    using namespace sed::level;

    // 1. Refuse deleting any vertex of a 4-vertex tetrahedron (< 4 vertices would remain).
    {
        Level tetLevel{};
        const std::vector<TVector> tetPts{
            { 0.0, 0.0, 0.0 },
            { 2.0, 0.0, 0.0 },
            { 0.0, 2.0, 0.0 },
            { 0.0, 0.0, 2.0 },
        };
        const auto tetIdx = levelBuildSectorFromPointCloud(tetLevel, tetPts);
        CHECK(tetIdx.ok());
        const auto delRes = levelDeleteSectorVertex(tetLevel, VertexRef{ *tetIdx, 0 });
        CHECK(!delRes.ok());
        CHECK(tetLevel.sectors[static_cast<std::size_t>(*tetIdx)].vertices.size() == 4u);
    }

    // 2. Refuse deleting the apex of a 5-vertex square pyramid (remaining 4 base vertices are coplanar!).
    {
        Level pyrLevel{};
        const std::vector<TVector> pyrPts{
            { -1.0, -1.0, 0.0 },
            {  1.0, -1.0, 0.0 },
            {  1.0,  1.0, 0.0 },
            { -1.0,  1.0, 0.0 },
            {  0.0,  0.0, 2.0 },
        };
        const auto pyrIdx = levelBuildSectorFromPointCloud(pyrLevel, pyrPts);
        CHECK(pyrIdx.ok());
        const Sector& sec = pyrLevel.sectors[static_cast<std::size_t>(*pyrIdx)];
        std::int32_t apexVi = -1;
        for (std::size_t i = 0; i < sec.vertices.size(); ++i)
        {
            if (sec.vertices[i].z > 1.5)
            {
                apexVi = static_cast<std::int32_t>(i);
                break;
            }
        }
        CHECK(apexVi >= 0);
        const auto delApex = levelDissolveSectorVertex(pyrLevel, *pyrIdx, apexVi);
        CHECK(!delApex.ok());
        CHECK(pyrLevel.sectors[static_cast<std::size_t>(*pyrIdx)].vertices.size() == 5u);
    }

    // 3. Truncate one corner of an 8-vertex cube -> 7-vertex, 7-face convex polyhedron,
    //    then dissolve the chamfer triangle back into the 6-face closed cube!
    {
        Level cubeLevel{};
        cubeLevel.masterCMP = "dflt.cmp";
        const std::optional<std::int32_t> cubeSec = levelCreateSectorPrimitiveBox(
            cubeLevel, SectorPrimitive::Cube, { -1.0, -1.0, -1.0 }, { 1.0, 1.0, 1.0 });
        CHECK(cubeSec.has_value());
        CHECK(cubeLevel.sectors[0].vertices.size() == 8u);
        CHECK(cubeLevel.sectors[0].surfaces.size() == 6u);

        // Refuse dissolving a primary face of an unchamfered 6-face cube without `force`.
        CHECK(!levelDeleteSurfaceAndMerge(cubeLevel, SurfaceRef{ 0, 0 }, false).ok());

        const auto truncRes = levelDeleteSectorVertex(cubeLevel, VertexRef{ 0, 0 }, false);
        CHECK_MSG(truncRes.ok(), truncRes.ok() ? "" : truncRes.error());
        if (truncRes.ok())
        {
            CHECK(truncRes->verticesRemaining == 7u);
            CHECK(truncRes->surfacesRemaining == 7u);
            CHECK(truncRes->rebuiltCapSurfaces == 1u);
            CHECK(sectorIsConvex(cubeLevel.sectors[0]));

            // Find the chamfer triangle whose normal is diagonal (~(±1,±1,±1)/sqrt(3)) and dissolve it!
            std::int32_t chamferSurf = -1;
            for (std::size_t si = 0; si < cubeLevel.sectors[0].surfaces.size(); ++si)
            {
                const TVector n = cubeLevel.sectors[0].surfaces[si].normal;
                if (std::abs(n.x) > 0.4 && std::abs(n.y) > 0.4 && std::abs(n.z) > 0.4)
                {
                    chamferSurf = static_cast<std::int32_t>(si);
                    break;
                }
            }
            CHECK(chamferSurf >= 0);
            const auto unchamfer = levelDeleteSurfaceAndMerge(
                cubeLevel, SurfaceRef{ 0, chamferSurf }, false);
            CHECK_MSG(unchamfer.ok(), unchamfer.ok() ? "" : unchamfer.error());
            if (unchamfer.ok())
            {
                CHECK(unchamfer->dissolvedBoundingPlane);
                CHECK(unchamfer->surfacesRemaining == 6u);
                CHECK(cubeLevel.sectors[0].vertices.size() == 8u);
                CHECK(sectorIsConvex(cubeLevel.sectors[0]));
            }
        }
    }

    // 4. Dissolve an adjoined portal between two rooms via `levelDeleteSurfaceAndMerge`.
    {
        Level twoRoomLevel{};
        twoRoomLevel.masterCMP = "dflt.cmp";
        (void)levelCreateSectorPrimitiveBox(
            twoRoomLevel, SectorPrimitive::Cube, { -2.0, -1.0, 0.0 }, { 2.0, 1.0, 2.0 });
        CHECK(levelCleaveSector(twoRoomLevel, 0, TVector{ 1.0, 0.0, 0.0 }, 0.0, 0.0, 0.0));
        CHECK(twoRoomLevel.sectors.size() == 2u);

        SurfaceRef portal{ -1, -1 };
        for (std::size_t si = 0; si < twoRoomLevel.sectors[0].surfaces.size(); ++si)
        {
            if (twoRoomLevel.sectors[0].surfaces[si].adjoin.has_value())
            {
                portal = SurfaceRef{ 0, static_cast<std::int32_t>(si) };
                break;
            }
        }
        CHECK(portal.surface >= 0);

        const auto mergeRes = levelDeleteSurfaceAndMerge(twoRoomLevel, portal, false);
        CHECK_MSG(mergeRes.ok(), mergeRes.ok() ? "" : mergeRes.error());
        if (mergeRes.ok())
        {
            CHECK(mergeRes->mergedAdjoinedSector);
            CHECK(twoRoomLevel.sectors.size() == 1u);
            CHECK(sectorIsConvex(twoRoomLevel.sectors[0]));
        }
    }
}

} // namespace

int main()
{
    testConeAndSphereSectors();
    testQuickhullSectorFromPointCloud();
    testPointCloudWithAlmostFlatSides();
    testDeleteVertexAndDissolveSurface();

    if (gFailures != 0)
    {
        std::cerr << gFailures << " parity_gap_builders test assertion(s) failed.\n";
        return 1;
    }
    std::cout << "All parity_gap_builders tests passed.\n";
    return 0;
}
