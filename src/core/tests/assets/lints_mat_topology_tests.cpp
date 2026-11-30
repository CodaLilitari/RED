#include "test_common.hpp"

#include <set>

#include "sed/assets/cmp.hpp"
#include "sed/assets/mat.hpp"
#include "sed/assets/mat_recipe.hpp"
#include "sed/assets/model_parsec_lint.hpp"
#include "sed/assets/model_topology_tools.hpp"
#include "sed/level/build.hpp"
#include "sed/level/cog_retail_lints.hpp"

#include <cmath>
#include <cstddef>
#include <string>
#include <vector>

namespace sed::tests
{
namespace
{

assets::CmpPalette makeGradientPalette(const std::uint8_t rBias, const std::uint8_t bBias)
{
    assets::CmpPalette pal{};
    for ( std::size_t i = 0; i < 256; ++i )
    {
        const std::uint8_t v = static_cast<std::uint8_t>(i);
        pal[i] = assets::CmpColor{
            static_cast<std::uint8_t>(std::min<int>(255, v + rBias)),
            v,
            static_cast<std::uint8_t>(std::min<int>(255, v + bBias)),
        };
    }
    return pal;
}

assets::RgbaImage makeSolidImage(const std::int32_t w, const std::int32_t h,
    const std::uint8_t r, const std::uint8_t g, const std::uint8_t b, const std::uint8_t a = 255)
{
    assets::RgbaImage img{};
    img.width = w;
    img.height = h;
    img.rgba.resize(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4u);
    for ( std::size_t i = 0; i < img.rgba.size(); i += 4 )
    {
        img.rgba[i + 0] = r;
        img.rgba[i + 1] = g;
        img.rgba[i + 2] = b;
        img.rgba[i + 3] = a;
    }
    return img;
}

} // namespace

void runLintsMatTopologyTests()
{
    // 1. Parsec 3DO linter catches defaultMaterialLeak, missingMaterial, nonPlanarFace, microDistanceVertices, unusedMaterial, and nodeHierarchyCycle
    {
        assets::Model3do model{};
        model.version = 2.3;
        model.materials = { "dflt.mat", "missing_tex.mat", "unused.mat" };

        assets::Model3doMesh mesh{};
        mesh.name = "test_mesh";
        mesh.vertices = {
            { 0.0, 0.0, 0.0 },
            { 1.0, 0.0, 0.0 },
            { 1.0, 1.0, 0.0 },
            { 0.0, 1.0, 0.15 }, // non-planar 4th corner!
            { 0.0, 0.0, 1e-6 }, // micro-distance unmerged duplicate of vertex 0!
            { 5.0, 5.0, 5.0 },  // unused vertex!
        };
        assets::Model3doFace nonPlanar{};
        nonPlanar.material = 0;
        nonPlanar.vertices = { 0, 1, 2, 3 };
        mesh.faces.push_back(nonPlanar);
        model.meshes.push_back(mesh);

        // Two-node parent cycle
        assets::Model3doNode n0{};
        n0.name = "a";
        n0.mesh = 0;
        n0.parent = 1;
        assets::Model3doNode n1{};
        n1.name = "b";
        n1.mesh = -1;
        n1.parent = 0;
        model.nodes = { n0, n1 };

        assets::ModelParsecOptions opts{};
        opts.materialExists = [](const std::string_view m) { return m != "missing_tex.mat"; };
        const assets::ModelParsecReport rep = assets::auditModel3doParsec(model, opts);

        auto hasCode = [&](const std::string_view code) -> bool
        {
            for ( const auto& i : rep.issues )
            {
                if ( i.code == code ) return true;
            }
            return false;
        };
        check(!rep.passed && rep.errorCount >= 2, "lints-mat-topo: parsec flagged blocking errors");
        check(hasCode("defaultMaterialLeak"), "lints-mat-topo: parsec flagged dflt.mat leak");
        check(hasCode("missingMaterial"), "lints-mat-topo: parsec flagged missing material");
        check(hasCode("nonPlanarFace"), "lints-mat-topo: parsec flagged non-planar quad");
        check(hasCode("microDistanceVertices"), "lints-mat-topo: parsec flagged micro-distance vertex pair");
        check(hasCode("unusedVertices"), "lints-mat-topo: parsec flagged unused vertex");
        check(hasCode("unusedMaterial"), "lints-mat-topo: parsec flagged unused material");
        check(hasCode("nodeHierarchyCycle"), "lints-mat-topo: parsec flagged hierarchy parent cycle");
        check(!hasCode("duplicateVertices"), "lints-mat-topo: a near miss is not reported as a stored duplicate");
    }

    // 1b. Vertices that share a place: split for shading is deliberate, stored twice is waste
    {
        assets::Model3do model{};
        model.version = 2.1;
        model.materials = { "stone.mat" };
        assets::Model3doMesh mesh{};
        mesh.name = "corner";
        // Two faces meet along an edge. Each has its own copy of the edge's two vertices so that
        // it can carry its own light: a lit front and a darker reveal.
        mesh.vertices = {
            { 0.0, 0.0, 0.0 }, { 1.0, 0.0, 0.0 }, { 1.0, 0.0, 1.0 }, { 0.0, 0.0, 1.0 },
            { 1.0, 0.0, 0.0 }, { 1.0, 1.0, 0.0 }, { 1.0, 1.0, 1.0 }, { 1.0, 0.0, 1.0 },
        };
        for ( std::size_t i = 0; i < 4; ++i ) mesh.vertices[i].color = ColorF{ 0.5f, 0.5f, 0.5f, 1.0f };
        for ( std::size_t i = 4; i < 8; ++i ) mesh.vertices[i].color = ColorF{ 0.3f, 0.3f, 0.3f, 1.0f };
        assets::Model3doFace front{};
        front.material = 0;
        front.vertices = { 0, 1, 2, 3 };
        assets::Model3doFace reveal{};
        reveal.material = 0;
        reveal.vertices = { 4, 5, 6, 7 };
        mesh.faces = { front, reveal };
        model.meshes.push_back(mesh);
        assets::Model3doNode node{};
        node.name = "corner";
        node.mesh = 0;
        node.parent = -1;
        model.nodes = { node };

        const auto codes = [](const assets::ModelParsecReport& rep)
        {
            std::set<std::string> out{};
            for ( const auto& i : rep.issues ) out.insert(i.code);
            return out;
        };
        const auto split = codes(assets::auditModel3doParsec(model, {}));
        check(!split.contains("microDistanceVertices") && !split.contains("duplicateVertices"),
            "lints-mat-topo: vertices split to carry different light are not reported");
        for ( std::size_t i = 4; i < 8; ++i ) model.meshes[0].vertices[i].color = ColorF{ 0.5f, 0.5f, 0.5f, 1.0f };
        const auto twice = codes(assets::auditModel3doParsec(model, {}));
        check(twice.contains("duplicateVertices") && !twice.contains("microDistanceVertices"),
            "lints-mat-topo: vertices stored twice with the same light are reported as duplicates");
    }

    // 2. Difficulty-aware COG Thing slot-recycling lint + raw byte/fallthrough COG hazards
    {
        Level level{};
        level.kind = ProjectType::JKDF2;
        (void)level::levelCreateSectorPrimitiveBox(level, level::SectorPrimitive::Cube, { 0, 0, 0 }, { 4, 4, 4 });
        Thing& hardOnly = level.newThing();
        hardOnly.name = "hard_guard";
        hardOnly.sector = 0;
        TplValue tf{};
        tf.name = "thingflags";
        tf.type = ValueType::flag;
        tf.intValue = 0x3000;
        tf.stringValue = "0x3000";
        hardOnly.values.push_back(std::move(tf)); // TF_NOEASY | TF_NOMEDIUM

        Cog& cog = level.newCog();
        cog.name = "guard_watch.cog";
        CogValue cv{};
        cv.name = "guard0";
        cv.cogType = CogType::thing;
        cv.type = ValueType::ptr;
        cv.intValue = 0;
        cog.values.push_back(cv);

        const auto recycleIssues = level::lintCogDifficultySlotRecycling(level);
        check(recycleIssues.size() == 1 && recycleIssues[0].thingIndex == 0
                && recycleIssues[0].omittedDifficultyFlags == 0x3000u,
            "lints-mat-topo: flagged COG binding to difficulty-omitted Thing (0x3000)");

        // Embedded NUL + non-ASCII + undeclared implicit + message handler fallthrough
        std::string badCog =
            "symbols\n"
            "message startup\n"
            "message activated\n"
            "end\n"
            "code\n"
            "startup:\n"
            "   undeclared_var = 1;\n"
            "activated:\n"
            "   return;\n"
            "end\n";
        badCog.push_back('\0');
        badCog.push_back(static_cast<char>(0xC3));
        const auto hazards = level::lintCogSourceHazards("hazard.cog", badCog, assets::CogPreflightTarget::jk);
        auto hasHazard = [&](const std::string_view code) -> bool
        {
            for ( const auto& d : hazards )
            {
                if ( d.code == code ) return true;
            }
            return false;
        };
        check(hasHazard("embeddedNulByte"), "lints-mat-topo: detected embedded NUL byte in COG");
        check(hasHazard("nonAsciiSourceBytes"), "lints-mat-topo: detected non-ASCII byte in COG");
        check(hasHazard("undeclaredImplicitSymbol"), "lints-mat-topo: detected undeclared implicit symbol");
        check(hasHazard("messageHandlerFallthrough"), "lints-mat-topo: detected message handler fallthrough");
    }

    // 3. Reversible MAT recipe (.redmat.json) round-trip + deterministic compile + batch CMP remap
    {
        assets::MatMaterialRecipe recipe{};
        recipe.name = "metal_panel.mat";
        recipe.sourceImages = { "metal_0.png", "metal_1.png" };
        recipe.format = assets::MatRecipeFormat::Indexed8;
        recipe.colormap = "dflt.cmp";
        recipe.mipmaps = 2;
        recipe.dither = true;
        recipe.colorKey = true;
        recipe.resizeWidth = 16;
        recipe.resizeHeight = 16;
        recipe.guardEdges = assets::MatGuardEdges{ true, false, true, false };

        const std::string json = assets::serializeMatRecipeJson(recipe);
        const auto parsed = assets::parseMatRecipeJson(json);
        check(parsed.has_value() && *parsed == recipe,
            "lints-mat-topo: .redmat.json recipe serialized and parsed losslessly");

        const assets::CmpPalette palSrc = makeGradientPalette(0, 0);
        const assets::CmpPalette palDst = makeGradientPalette(12, 0);
        const std::vector<assets::RgbaImage> cels{
            makeSolidImage(32, 32, 128, 128, 128, 255),
            makeSolidImage(32, 32, 64, 64, 64, 255),
        };
        const assets::MatRecipeCompileResult comp1 = assets::compileMatRecipe(*parsed, cels, &palSrc);
        const assets::MatRecipeCompileResult comp2 = assets::compileMatRecipe(*parsed, cels, &palSrc);
        check(comp1.ok && comp2.ok && comp1.outputSha256Hex == comp2.outputSha256Hex,
            "lints-mat-topo: MAT recipe compilation is deterministic and resizes 32->16");
        check(comp1.mat.report.width == 16 && comp1.mat.report.cels == 2,
            "lints-mat-topo: compiled MAT matches resized dimensions and cel count");

        // Batch CMP remap from palSrc -> palDst
        std::vector<std::byte> rawBytes(comp1.mat.bytes.size());
        for ( std::size_t i = 0; i < comp1.mat.bytes.size(); ++i )
        {
            rawBytes[i] = static_cast<std::byte>(comp1.mat.bytes[i]);
        }
        const std::vector<std::pair<std::string, std::vector<std::byte>>> batchInput{
            { "metal_panel.mat", rawBytes },
        };
        const auto converted = assets::batchConvertMatsToColormap(batchInput, palSrc, palDst);
        check(converted.size() == 1 && converted[0].ok && !converted[0].matBytes.empty(),
            "lints-mat-topo: batch CMP colormap conversion succeeded");
        std::vector<std::byte> convertedBytes(converted[0].matBytes.size());
        for ( std::size_t i = 0; i < converted[0].matBytes.size(); ++i )
        {
            convertedBytes[i] = static_cast<std::byte>(converted[0].matBytes[i]);
        }
        const assets::MatFile reloaded = assets::MatFile::parse(convertedBytes, &palDst);
        check(reloaded.celCount() == 2 && reloaded.hasColorKey(),
            "lints-mat-topo: batch-converted MAT preserved cel count and color-key flag");
    }

    // 4. Native 3DO coplanar triangle dissolve + hierarchy transplant with pivot mapping
    {
        assets::Model3do model{};
        model.version = 2.3;
        model.materials = { "hull.mat" };
        assets::Model3doMesh mesh{};
        mesh.name = "panel";
        mesh.vertices = {
            { 0, 0, 0 },
            { 2, 0, 0 },
            { 2, 2, 0 },
            { 0, 2, 0 },
        };
        mesh.texVertices = { { 0, 0 }, { 1, 0 }, { 1, 1 }, { 0, 1 } };
        assets::Model3doFace t0{};
        t0.material = 0;
        t0.vertices = { 0, 1, 2 };
        t0.texVertices = { 0, 1, 2 };
        assets::Model3doFace t1{};
        t1.material = 0;
        t1.vertices = { 0, 2, 3 };
        t1.texVertices = { 0, 2, 3 };
        mesh.faces = { t0, t1 };
        model.meshes.push_back(mesh);

        const assets::CoplanarDissolveResult dis = assets::dissolveCoplanarTriangles3do(model);
        check(dis.ok && dis.pairsDissolved == 1 && dis.facesBefore == 2 && dis.facesAfter == 1
                && model.meshes[0].faces[0].vertices.size() == 4,
            "lints-mat-topo: dissolved coplanar triangle pair into single convex quad");

        // Hierarchy transplant from donor skeleton onto target
        assets::Model3do donor{};
        assets::Model3doNode root{};
        root.name = "k_torso";
        root.parent = -1;
        root.pivot = { 0.0, 0.0, 1.0 };
        assets::Model3doNode child{};
        child.name = "k_head";
        child.parent = 0;
        child.pivot = { 0.0, 0.0, 0.5 };
        donor.nodes = { root, child };

        // Bad mapping must fail atomically without modifying target.nodes
        const std::vector<assets::HierarchyNodeMapping> badMap{ { "no_such_node", 0, {} } };
        const auto badRes = assets::transplantModelHierarchy(model, donor, badMap);
        check(!badRes.ok && model.nodes.empty(),
            "lints-mat-topo: invalid hierarchy transplant refused atomically");

        const std::vector<assets::HierarchyNodeMapping> goodMap{
            { "k_torso", 0, TVector{ 0.0, 0.0, 0.25 } },
        };
        const auto okRes = assets::transplantModelHierarchy(model, donor, goodMap);
        check(okRes.ok && okRes.nodesTransplanted == 2 && model.nodes.size() == 2
                && model.nodes[0].mesh == 0 && model.nodes[1].mesh == -1
                && std::abs(model.nodes[0].pivot.z - 1.25) < 1e-9,
            "lints-mat-topo: transplanted hierarchy preserved parents, mesh mapping, and pivot offset");
    }
}

} // namespace sed::tests
