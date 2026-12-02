#include "sed/level/finite_lighting_states.hpp"

#include "sed/assets/cog_runtime.hpp"
#include "sed/level.hpp"
#include "sed/level/build.hpp"
#include "sed/level/dynamic_vertex_colors.hpp"

#include <cmath>
#include <iostream>
#include <string>
#include <vector>

namespace
{

int g_failures = 0;

void check(const bool condition, const std::string& message)
{
    if ( !condition )
    {
        ++g_failures;
        std::cerr << "FAIL: " << message << '\n';
    }
}

sed::Level makeMotsMultiRoomLevel(const int roomCount)
{
    sed::Level level{};
    level.kind = sed::ProjectType::MOTS;
    level.header.version = 1;
    level.uvCoordinateSpace = sed::UvCoordinateSpace::TexturePixels;
    level.materials = { "dflt.mat", "wall.mat", "lamp.mat" };
    const sed::Sector cube = sed::level::makeSectorPrimitiveShape(level.kind, sed::level::SectorPrimitive::Cube);

    for ( int r = 0; r < roomCount; ++r )
    {
        const double x0 = static_cast<double>(r) * 5.0;
        (void)sed::level::levelCreateSectorFromShapeBox(
            level,
            cube,
            sed::TVector{ x0, -2.0, 0.0 },
            sed::TVector{ x0 + 4.0, 2.0, 3.0 });
        auto& sec = level.sectors.back();
        sec.ambient = { 0.5f, 0.5f, 0.5f, 0.5f };
        sec.extraLight = { 0.0f, 0.0f, 0.0f, 0.0f };
        for ( auto& surf : sec.surfaces )
        {
            surf.geo = 4;
            surf.light = 3;
            surf.nMat = 1;
            surf.material = "wall.mat";
            surf.extraLight = { 0.0f, 0.0f, 0.0f, 0.0f };
            for ( auto& tv : surf.texVertices )
            {
                // W == R == G == 0.5, with B == 0.8 (the classic retail blue-only compaction trap!)
                tv.color = { 0.5f, 0.5f, 0.8f, 0.5f };
            }
        }
    }
    return level;
}

void testPrepareSurfacesForDynamicRgb()
{
    sed::Level level = makeMotsMultiRoomLevel(1);

    const auto before = sed::level::evaluateDynamicVertexColors(level);
    check(before.status == "assessed" && before.surfaces.size() == 6u,
        "rgb-prep: initial MotS room assessed with 6 surfaces");
    for ( const auto& row : before.surfaces )
    {
        check(row.readiness == sed::level::VertexColorReadiness::NotReady,
            "rgb-prep: W=R=G=0.5 with B=0.8 starts NotReady in retail");
    }

    // Snapshot unselected surfaces 2..5 to verify zero collateral mutation
    std::vector<std::vector<sed::ColorF>> unselectedBefore{};
    for ( std::size_t f = 2u; f < 6u; ++f )
    {
        std::vector<sed::ColorF> cols{};
        for ( const auto& tv : level.sectors[0].surfaces[f].texVertices )
        {
            cols.push_back(tv.color);
        }
        unselectedBefore.push_back(std::move(cols));
    }

    const std::vector<sed::SurfaceRef> selected{ { 0, 0 }, { 0, 1 } };
    const auto prep = sed::level::levelPrepareSurfacesForDynamicRgb(level, selected);
    check(prep.ok, "rgb-prep: levelPrepareSurfacesForDynamicRgb succeeds");
    check(prep.selectedCount == 2u && prep.preparedCount == 2u && prep.alreadyReadyCount == 0u,
        "rgb-prep: prepares exactly the 2 selected NotReady surfaces");
    check(level.lightingAdjustments.size() == 2u,
        "rgb-prep: records 2 non-destructive LightingAdjustmentEntry records");

    // Verify sub-LSB visual delta (< 1/255) on corner 0 green and Ready status on serialized output
    const float g0 = level.sectors[0].surfaces[0].texVertices[0].color.g;
    check(std::abs(g0 - 0.5f) > 0.0f && std::abs(g0 - 0.5f) < (1.0f / 255.0f),
        "rgb-prep: corner-0 green delta is non-zero and strictly < 1/255");

    const auto after = sed::level::evaluateDynamicVertexColors(level);
    check(after.status == "assessed" && after.surfaces.size() == 6u, "rgb-prep: post-prep serialization assessed");
    if ( after.surfaces.size() == 6u )
    {
        check(after.surfaces[0].readiness == sed::level::VertexColorReadiness::Ready
            && after.surfaces[1].readiness == sed::level::VertexColorReadiness::Ready,
            "rgb-prep: selected surfaces 0 and 1 are Ready (Retained in retail & OpenMotS)");
        for ( std::size_t f = 2u; f < 6u; ++f )
        {
            check(after.surfaces[f].readiness == sed::level::VertexColorReadiness::NotReady,
                "rgb-prep: unselected surface remains NotReady");
            for ( std::size_t c = 0; c < level.sectors[0].surfaces[f].texVertices.size(); ++c )
            {
                const sed::ColorF& cur = level.sectors[0].surfaces[f].texVertices[c].color;
                const sed::ColorF& orig = unselectedBefore[f - 2u][c];
                check(cur.r == orig.r && cur.g == orig.g && cur.b == orig.b && cur.a == orig.a,
                    "rgb-prep: unselected surface corner colors stay bit-identical");
            }
        }
    }

    // Idempotence check: calling again reports alreadyReadyCount == 2, preparedCount == 0
    const auto second = sed::level::levelPrepareSurfacesForDynamicRgb(level, selected);
    check(second.ok && second.alreadyReadyCount == 2u && second.preparedCount == 0u,
        "rgb-prep: idempotent on already-Ready surfaces");
}

void testCompileFiniteLightingStatesChunkedCrossfade()
{
    // 40 rooms * 6 faces = 240 surfaces (> 200 symbol budget!) across 3 states: Day, Dusk, Night
    sed::Level day = makeMotsMultiRoomLevel(40);
    std::vector<sed::SurfaceRef> allFaces{};
    for ( int r = 0; r < 40; ++r )
    {
        for ( int f = 0; f < 6; ++f )
        {
            allFaces.push_back({ r, f });
        }
    }
    const auto prep = sed::level::levelPrepareSurfacesForDynamicRgb(day, allFaces);
    check(prep.ok && prep.preparedCount == 240u, "lstate: prepared all 240 MotS faces");

    sed::Level dusk = day;
    sed::Level night = day;

    for ( std::size_t r = 0; r < 40u; ++r )
    {
        day.sectors[r].extraLight = { 0.8f, 0.8f, 0.8f, 0.8f };
        dusk.sectors[r].extraLight = { 0.4f, 0.4f, 0.4f, 0.4f };
        night.sectors[r].extraLight = { 0.1f, 0.1f, 0.1f, 0.1f };

        for ( std::size_t f = 0; f < 6u; ++f )
        {
            day.sectors[r].surfaces[f].extraLight = { 0.6f, 0.6f, 0.6f, 0.6f };
            dusk.sectors[r].surfaces[f].extraLight = { 0.3f, 0.3f, 0.3f, 0.3f };
            night.sectors[r].surfaces[f].extraLight = { 0.0f, 0.0f, 0.0f, 0.0f };

            // Vary corner 0 dynamic RGB across Day / Dusk / Night
            day.sectors[r].surfaces[f].texVertices[0].color = { 1.0f, 0.95f, 0.85f, 0.9f };
            dusk.sectors[r].surfaces[f].texVertices[0].color = { 0.9f, 0.45f, 0.20f, 0.5f };
            night.sectors[r].surfaces[f].texVertices[0].color = { 0.1f, 0.20f, 0.55f, 0.2f };
        }
    }

    // Topology mismatch guard check
    {
        sed::Level warped = night;
        warped.sectors[5].vertices[0].x += 0.25;
        const std::vector<sed::level::NamedLightingState> badStates{
            { "Day", &day, {} },
            { "Warped", &warped, {} },
        };
        const auto badRes = sed::level::compileFiniteLightingStates(badStates);
        check(!badRes.ok && badRes.errorCode == "topologyMismatch",
            "lstate: refuses lighting state with mismatched geometry");
    }

    const std::vector<sed::level::NamedLightingState> states{
        { "Day", &day, { { { 0, 2 }, 0 }, { { 39, 2 }, 0 } } },
        { "Dusk", &dusk, { { { 0, 2 }, 1 }, { { 39, 2 }, 1 } } },
        { "Night", &night, { { { 0, 2 }, 2 }, { { 39, 2 }, 2 } } },
    };

    sed::level::FiniteLightingCompileOptions opts{};
    opts.maxSymbolsPerCog = 200u;
    opts.defaultTransitionSeconds = 1.0;
    opts.pulseIntervalSeconds = 0.1;
    opts.triggerSwitchSurface = sed::SurfaceRef{ 0, 0 };

    const auto compiled = sed::level::compileFiniteLightingStates(states, opts);
    check(compiled.ok, "lstate: compileFiniteLightingStates succeeds across 3 states and >200 targets");
    check(compiled.warnings.empty(), "lstate: zero NotReady warnings on prepared MotS surfaces");
    check(compiled.cogs.size() >= 3u && compiled.cogs[0].isMaster,
        "lstate: auto-chunks >200 targets into 1 master COG + multiple worker COGs");
    for ( const auto& cg : compiled.cogs )
    {
        check(cg.compileResult.loads && cg.compileResult.diagnostics.empty(),
            "lstate: generated COG '" + cg.fileName + "' compiles with 0 errors and 0 warnings");
        check(cg.symbolCount <= opts.maxSymbolsPerCog,
            "lstate: generated COG '" + cg.fileName + "' obeys <= 200 symbol ceiling");
    }

    // Execute master + all workers inside CogRuntime!
    sed::assets::CogRuntime runtime(
        sed::assets::cogWorldFromLevel(day),
        sed::assets::CogPreflightTarget::mots);

    for ( std::size_t i = 0; i < compiled.cogs.size(); ++i )
    {
        std::string err{};
        const auto idx = runtime.addCog(
            compiled.cogs[i].compileResult,
            compiled.cogs[i].fileName,
            compiled.cogs[i].runtimeBindings,
            err);
        check(idx == static_cast<std::int32_t>(i) && err.empty(),
            "lstate-runtime: registered '" + compiled.cogs[i].fileName + "' cleanly");
    }

    runtime.startup();
    // Verify Day initial state across first sector (worker 0) and last sector/surface (worker K-1)!
    check(std::abs(runtime.world().sectors[0].light - 0.8) < 1e-4
        && std::abs(runtime.world().sectors[39].light - 0.8) < 1e-4,
        "lstate-runtime: startup initializes Day SectorLight across all worker chunks");
    check(std::abs(runtime.world().surfaces[0].light - 0.6) < 1e-4
        && std::abs(runtime.world().surfaces[239].light - 0.6) < 1e-4,
        "lstate-runtime: startup initializes Day SetSurfaceLight across all worker chunks");
    check(runtime.world().surfaces[2].cel == 0 && runtime.world().surfaces[39 * 6 + 2].cel == 0,
        "lstate-runtime: startup sets wall cel 0 across worker chunks");

    // Activate switch surface 0 -> crossfade from Day (0) to Dusk (1) over 1.0s!
    runtime.sendLinked("activated", 6, 0, 3, 0);
    runtime.advance(0.5, 0.05);
    // Mid-crossfade (t = 0.5): sector light ~ 0.6 (midpoint of 0.8 and 0.4), surface light ~ 0.45 (midpoint of 0.6 and 0.3)
    check(runtime.world().sectors[0].light < 0.75 && runtime.world().sectors[0].light > 0.45
        && runtime.world().sectors[39].light < 0.75 && runtime.world().sectors[39].light > 0.45,
        "lstate-runtime: mid-fade pulse interpolates SectorLight across all workers");

    runtime.advance(0.6, 0.05);
    check(std::abs(runtime.world().sectors[0].light - 0.4) < 1e-4
        && std::abs(runtime.world().sectors[39].light - 0.4) < 1e-4,
        "lstate-runtime: completes Dusk SectorLight transition across all workers");
    check(std::abs(runtime.world().surfaces[0].light - 0.3) < 1e-4
        && std::abs(runtime.world().surfaces[239].light - 0.3) < 1e-4,
        "lstate-runtime: completes Dusk SetSurfaceLight transition across all workers");
    check(runtime.world().surfaces[2].cel == 1 && runtime.world().surfaces[39 * 6 + 2].cel == 1,
        "lstate-runtime: updates SetWallCel to 1 in Dusk");

    // Direct user0 message to master -> jump/fade to State 2 (Night) in 0.2s
    (void)runtime.sendMessage(0, "user0", 0, -1, 0, -1, { 2.0f, 0.2f, 0.0f, 0.0f });
    runtime.advance(0.3, 0.05);
    check(std::abs(runtime.world().sectors[0].light - 0.1) < 1e-4
        && std::abs(runtime.world().sectors[39].light - 0.1) < 1e-4
        && std::abs(runtime.world().surfaces[239].light - 0.0) < 1e-4
        && runtime.world().surfaces[2].cel == 2
        && runtime.world().surfaces[39 * 6 + 2].cel == 2,
        "lstate-runtime: reaches Night state (SectorLight=0.1, SurfaceLight=0.0, WallCel=2) across all workers");
}

} // namespace

int main()
{
    testPrepareSurfacesForDynamicRgb();
    testCompileFiniteLightingStatesChunkedCrossfade();
    if ( g_failures == 0 )
    {
        std::cout << "All finite_lighting_states tests passed.\n";
        return 0;
    }
    return 1;
}
