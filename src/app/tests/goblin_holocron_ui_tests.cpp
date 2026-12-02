#include "sed/editor/document.hpp"
#include "render/grid/viewport_grid_utils.hpp"
#include "sed/assets/resource_locator.hpp"
#include "sed/assets/tpl.hpp"
#include "sed/level/build.hpp"
#include "sed/level/geometry.hpp"
#include "sed/level/grid_alignment.hpp"
#include "sed/level/sector_carve_tools.hpp"
#include "sed/level/surface_validation.hpp"
#include "sed/level/uv_edge_align.hpp"
#include "ui/checks/level_check_utils.hpp"

#include <QApplication>
#include <QTemporaryDir>
#include <QVector3D>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iostream>
#include <numbers>
#include <string>
#include <vector>

namespace
{

int gFailures = 0;

void check(const bool cond, const char* label)
{
    if ( !cond )
    {
        std::cerr << "FAIL: " << label << "\n";
        ++gFailures;
    }
}

bool near(const double a, const double b, const double eps = 1e-3) noexcept
{
    return std::abs(a - b) <= eps;
}

void testAppConsistencyAndResourceChecks()
{
    using namespace sed;
    using namespace sed::level;
    using namespace sed::ui::checks;

    // 1. Clean starter cube produces ZERO issues under default rules.
    Level cleanLvl{};
    cleanLvl.kind = ProjectType::JKDF2;
    cleanLvl.materials = { "dflt.mat" };
    (void)levelCreateSectorPrimitiveBox(cleanLvl, SectorPrimitive::Cube, { 0, 0, 0 }, { 4, 4, 4 });
    cleanLvl.sectors[0].colormap = "dflt.cmp";
    const auto cleanIssues = collectConsistencyCheckIssues(cleanLvl, defaultCheckRuleSelection(ProjectType::JKDF2));
    check(cleanIssues.empty(), "ui-checks: clean starter cube produces zero consistency issues");

    // 2. Opaque adjoin wall, runtime-only flags, and >24 vertices-per-face all caught!
    Level badLvl{};
    badLvl.kind = ProjectType::JKDF2;
    badLvl.materials = { "wall.mat" };
    (void)levelCreateSectorPrimitiveBox(badLvl, SectorPrimitive::Cube, { 0, 0, 0 }, { 4, 4, 4 });
    (void)levelCreateSectorPrimitiveBox(badLvl, SectorPrimitive::Cube, { 4, 0, 0 }, { 8, 4, 4 });
    badLvl.sectors[0].colormap = "dflt.cmp";
    badLvl.sectors[1].colormap = "dflt.cmp";
    check(levelAdjoinSectors(badLvl, 0, 1, true), "ui-checks: adjoined pair created");

    for ( Surface& sf : badLvl.sectors[0].surfaces )
    {
        if ( sf.adjoin.has_value() )
        {
            sf.geo = 4; // Opaque adjoin wall!
            break;
        }
    }
    badLvl.sectors[0].surfaces[0].surfaceFlags |= kSurfaceRuntimeScrollingFlag;

    // Add a 26-corner face on a 3rd sector.
    Sector polySec{};
    polySec.colormap = "dflt.cmp";
    constexpr int kSides = 26;
    for ( int i = 0; i < kSides; ++i )
    {
        const double ang = (2.0 * std::numbers::pi * static_cast<double>(i)) / static_cast<double>(kSides);
        polySec.vertices.push_back(Vertex{ 20.0 + 2.0 * std::cos(ang), 2.0 * std::sin(ang), 0.0, 0 });
    }
    for ( int i = 0; i < kSides; ++i )
    {
        const double ang = (2.0 * std::numbers::pi * static_cast<double>(i)) / static_cast<double>(kSides);
        polySec.vertices.push_back(Vertex{ 20.0 + 2.0 * std::cos(ang), 2.0 * std::sin(ang), 4.0, 0 });
    }
    Surface bottom{};
    bottom.geo = 4;
    bottom.surfaceFlags = SF_Collision;
    bottom.material = "wall.mat";
    for ( int i = 0; i < kSides; ++i ) bottom.vertices.push_back(i);
    bottom.normal = surfaceCalcNormalNewell(polySec, bottom);
    if ( bottom.normal.z < 0.0 )
    {
        std::reverse(bottom.vertices.begin(), bottom.vertices.end());
        bottom.normal = surfaceCalcNormalNewell(polySec, bottom);
    }
    (void)bottom.normal.normalize();
    bottom.texVertices.resize(bottom.vertices.size());
    polySec.surfaces.push_back(bottom);
    // Add minimal dummy faces so sectorMinimumSurfaces doesn't skip surface checks.
    Surface top = bottom;
    for ( int i = 0; i < kSides; ++i ) top.vertices[static_cast<std::size_t>(i)] = kSides + i;
    std::reverse(top.vertices.begin(), top.vertices.end());
    top.normal = -bottom.normal;
    polySec.surfaces.push_back(top);
    for ( int i = 0; i < 2; ++i )
    {
        Surface side{};
        side.geo = 4;
        side.surfaceFlags = SF_Collision;
        side.material = "wall.mat";
        side.vertices = { i, (i + 1) % kSides, kSides + (i + 1) % kSides, kSides + i };
        side.normal = surfaceCalcNormalNewell(polySec, side);
        (void)side.normal.normalize();
        side.texVertices.resize(4);
        polySec.surfaces.push_back(side);
    }
    badLvl.sectors.push_back(polySec);

    const auto issues = collectConsistencyCheckIssues(badLvl, defaultCheckRuleSelection(ProjectType::JKDF2));
    auto hasSubstr = [&](const char* needle, const CheckSeverity sev) -> bool
    {
        return std::any_of(issues.begin(), issues.end(), [&](const CheckIssue& iss)
        {
            return iss.severity == sev && iss.message.contains(QString::fromUtf8(needle));
        });
    };
    check(hasSubstr("surface_exceeds_max_vertices", CheckSeverity::error),
        "ui-checks: consistency checker reports surface_exceeds_max_vertices as error");
    check(hasSubstr("adjoin_drawn_as_opaque_wall", CheckSeverity::warning),
        "ui-checks: consistency checker reports adjoin_drawn_as_opaque_wall warning");
    check(hasSubstr("surface_runtime_only_flags", CheckSeverity::warning),
        "ui-checks: consistency checker reports surface_runtime_only_flags warning");

    // 3. Thing 3DO header RADIUS < actual hierarchy vertex reach detected in resource checker!
    QTemporaryDir tempDir{};
    check(tempDir.isValid(), "ui-checks: temporary resource directory created");
    const std::string modelPath = (tempDir.path() + "/tiny_radius.3do").toStdString();
    {
        std::ofstream out(modelPath, std::ios::binary);
        out << "SECTION: HEADER\n"
            << "3DO 2.1\n"
            << "SECTION: MODELRESOURCE\n"
            << "MATERIALS 1\n"
            << "0: wall.mat\n"
            << "SECTION: GEOMETRYDEF\n"
            << "RADIUS 0.500000\n"
            << "INSERT OFFSET 0.0 0.0 0.0\n"
            << "GEOSETS 1\n"
            << "GEOSET 0\n"
            << "MESHES 1\n"
            << "MESH 0\n"
            << "NAME hull\n"
            << "RADIUS 0.500000\n"
            << "GEOMETRYMODE 4\n"
            << "LIGHTINGMODE 3\n"
            << "TEXTUREMODE 1\n"
            << "VERTICES 3\n"
            << "0: 0.0 0.0 0.0 1.0\n"
            << "1: 1.5 0.0 0.0 1.0\n"
            << "2: 0.0 1.0 0.0 1.0\n"
            << "TEXTURE VERTICES 3\n"
            << "0: 0.0 0.0\n"
            << "1: 1.0 0.0\n"
            << "2: 0.0 1.0\n"
            << "VERTEX NORMALS\n"
            << "0: 0.0 0.0 1.0\n"
            << "1: 0.0 0.0 1.0\n"
            << "2: 0.0 0.0 1.0\n"
            << "FACES 1\n"
            << "0: 0 0x0 4 3 1 0.0 3 0, 0 1, 1 2, 2\n"
            << "FACE NORMALS\n"
            << "0: 0.0 0.0 1.0\n"
            << "SECTION: HIERARCHYDEF\n"
            << "HIERARCHY NODES 1\n"
            << "0: 0x0 0x1 0 -1 -1 -1 0 0.0 0.0 2.0 0.0 0.0 0.0 0.0 0.0 0.0 hull\n";
    }

    Level resLvl{};
    resLvl.kind = ProjectType::JKDF2;
    (void)levelCreateSectorPrimitiveBox(resLvl, SectorPrimitive::Cube, { 0, 0, 0 }, { 4, 4, 4 });
    ThingTemplate tpl{};
    tpl.name = "undersized_prop";
    TplValue mv{};
    mv.name = "model3d";
    mv.type = ValueType::str;
    mv.stringValue = "tiny_radius.3do";
    tpl.values.push_back(mv);
    resLvl.templates.push_back(tpl);

    Thing& th = resLvl.newThing();
    th.name = "undersized_prop";
    th.templateName = "undersized_prop";
    th.x = 2.0;
    th.y = 2.0;
    th.z = 2.0;
    th.sector = 0;

    assets::ResourceLocator locator{};
    locator.addRoot(tempDir.path().toStdString());
    assets::Templates templates{};
    CheckRuleSelection resSel{};
    resSel.enabled.fill(false);
    resSel.setEnabled(CheckRule::thingModelRadiusReach, true);

    const auto resIssues = collectResourceCheckIssues(resLvl, locator, templates, resSel);
    const bool foundRadiusWarn = std::any_of(resIssues.begin(), resIssues.end(), [](const CheckIssue& iss)
    {
        return iss.severity == CheckSeverity::warning
            && iss.message.contains("radius_smaller_than_vertex_reach");
    });
    check(foundRadiusWarn, "ui-checks: resource checker flags Thing 3DO radius_smaller_than_vertex_reach");
}

void testGridAndUndoRoundTrips()
{
    using namespace sed;
    using namespace sed::level;

    // 1. Core grid alignment Euler angles match Qt6 viewport_grid_utils convention to < 1e-4 deg!
    const GridFrameResult coreEdge = computeGridFrameFromVertexPair({ 0.0, 0.0, 0.0 }, { 3.0, 2.0, 1.5 });
    check(coreEdge.valid, "ui-grid: core vertex-pair grid frame valid");
    const render::GridTransformAngles qtAngles = render::gridEulerAnglesFromAxes(
        QVector3D(static_cast<float>(coreEdge.axisA.x), static_cast<float>(coreEdge.axisA.y), static_cast<float>(coreEdge.axisA.z)),
        QVector3D(static_cast<float>(coreEdge.axisB.x), static_cast<float>(coreEdge.axisB.y), static_cast<float>(coreEdge.axisB.z)));
    check(near(coreEdge.yawDeg, qtAngles.yawDeg, 1e-3)
            && near(coreEdge.pitchDeg, qtAngles.pitchDeg, 1e-3)
            && near(coreEdge.rollDeg, qtAngles.rollDeg, 1e-3),
        "ui-grid: sed_core grid Euler angles match Qt6 viewport_grid_utils");

    // 2. Document::applyUndoable + undo + redo round-trip for UV edge align & Unadjoin memory restore!
    Level lvl{};
    lvl.kind = ProjectType::JKDF2;
    lvl.uvCoordinateSpace = UvCoordinateSpace::TexturePixels;
    lvl.materials = { "dflt.mat", "custom_brick.mat" };
    (void)levelCreateSectorPrimitiveBox(lvl, SectorPrimitive::Cube, { 0, 0, 0 }, { 4, 4, 4 });
    (void)levelCreateSectorPrimitiveBox(lvl, SectorPrimitive::Cube, { 4, 0, 0 }, { 8, 4, 4 });

    std::int32_t wallIdx = -1;
    for ( std::size_t i = 0; i < lvl.sectors[0].surfaces.size(); ++i )
    {
        if ( lvl.sectors[0].surfaces[i].normal.x < -0.9 )
        {
            wallIdx = static_cast<std::int32_t>(i);
            break;
        }
    }
    check(wallIdx >= 0, "ui-undo: found shared wall");
    lvl.sectors[0].surfaces[static_cast<std::size_t>(wallIdx)].material = "custom_brick.mat";
    lvl.sectors[0].surfaces[static_cast<std::size_t>(wallIdx)].nMat = 1;
    lvl.sectors[0].surfaces[static_cast<std::size_t>(wallIdx)].extraLight = { 0.4f, 0.4f, 0.4f, 1.0f };
    check(levelMakeAdjoin(lvl, SurfaceRef{ 0, wallIdx }, true), "ui-undo: adjoined shared wall");

    // Tilt floor slightly to create a non-trivial UV delta when aligning to bottom edge.
    lvl.sectors[0].surfaces[0].texVertices[0].u = 123.0f;
    lvl.sectors[0].surfaces[0].texVertices[0].v = 456.0f;

    editor::DocumentState initState{};
    initState.level = std::move(lvl);
    editor::Document doc(std::move(initState));

    // Undoable UV bottom-edge align.
    const bool uvApplied = doc.applyUndoable(
        "Surface: UVs aligned to bottom edge",
        editor::DocumentDirty::LevelGeometry,
        [](editor::DocumentState& state) -> bool
        {
            const std::vector<SurfaceRef> refs = { SurfaceRef{ 0, 0 } };
            return levelAlignUvToBottomEdge(state.level, refs, 64.0).valid;
        });
    check(uvApplied, "ui-undo: UV align applied");
    check(near(doc.level().sectors[0].surfaces[0].texVertices[0].u, 0.0, 1e-3),
        "ui-undo: UV aligned to bottom edge");
    check(doc.undo(), "ui-undo: undo restores previous UV");
    check(near(doc.level().sectors[0].surfaces[0].texVertices[0].u, 123.0, 1e-3),
        "ui-undo: previous UV exact after undo");
    check(doc.redo(), "ui-undo: redo reapplies bottom-edge UV");
    check(near(doc.level().sectors[0].surfaces[0].texVertices[0].u, 0.0, 1e-3),
        "ui-undo: bottom-edge UV exact after redo");

    // Undoable Unadjoin restoring wall memory.
    const bool unApplied = doc.applyUndoable(
        "Surface: Unadjoined",
        editor::DocumentDirty::LevelGeometry,
        [wallIdx](editor::DocumentState& state) -> bool
        {
            return levelUnadjoinSurfaceRestoringMemory(state.level, SurfaceRef{ 0, wallIdx }, true);
        });
    check(unApplied, "ui-undo: Unadjoin applied");
    check(!doc.level().sectors[0].surfaces[static_cast<std::size_t>(wallIdx)].adjoin.has_value()
            && doc.level().sectors[0].surfaces[static_cast<std::size_t>(wallIdx)].material == "custom_brick.mat"
            && near(doc.level().sectors[0].surfaces[static_cast<std::size_t>(wallIdx)].extraLight.r, 0.4, 1e-4),
        "ui-undo: Unadjoin restored pre-adjoin wall memory");
    check(doc.undo(), "ui-undo: undo re-establishes adjoined portal");
    check(doc.level().sectors[0].surfaces[static_cast<std::size_t>(wallIdx)].adjoin.has_value()
            && doc.level().sectors[0].surfaces[static_cast<std::size_t>(wallIdx)].geo == 0,
        "ui-undo: adjoin intact after undo");
    check(doc.redo(), "ui-undo: redo restores wall memory again");
    check(!doc.level().sectors[0].surfaces[static_cast<std::size_t>(wallIdx)].adjoin.has_value()
            && doc.level().sectors[0].surfaces[static_cast<std::size_t>(wallIdx)].material == "custom_brick.mat",
        "ui-undo: wall memory exact after redo");
}

} // namespace

int main(int argc, char** argv)
{
    QApplication app(argc, argv);

    testAppConsistencyAndResourceChecks();
    testGridAndUndoRoundTrips();

    if ( gFailures != 0 )
    {
        std::cerr << gFailures << " Goblin/Holocron UI test assertion(s) failed.\n";
        return 1;
    }
    std::cout << "All Goblin/Holocron Pack 1 & Pack 2 Qt6 UI/document tests passed.\n";
    return 0;
}
