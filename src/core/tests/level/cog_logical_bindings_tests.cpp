#include "test_common.hpp"

#include "sed/assets/cog_compiler.hpp"
#include "sed/assets/cog_runtime.hpp"
#include "sed/assets/sed.hpp"
#include "sed/assets/sed_extensions.hpp"
#include "sed/level/build.hpp"
#include "sed/level/cleave.hpp"
#include "sed/level/cog_logical_bindings.hpp"
#include "sed/level/cog_lowering.hpp"
#include "sed/level/shadow_cuts.hpp"

#include <algorithm>
#include <string>
#include <unordered_map>
#include <vector>

namespace sed::tests
{
namespace
{

using namespace sed::level;

constexpr std::string_view kSwitchWallCog = R"COG(# test_switch.cog
symbols
message activated
surface wall linkid=1
int toggled=0 local
end
code
activated:
   if (GetSenderId() != 1) return;
   toggled = 1 - toggled;
   SetWallCel(wall, toggled);
   return;
end
)COG";

constexpr std::string_view kWaterZoneCog = R"COG(# test_zone.cog
symbols
message entered
message exited
sector zone linkid=2
int enters=0 local
int exits=0 local
end
code
entered:
   if (GetSenderId() != 2) return;
   enters = enters + 1;
   SetSectorFlags(zone, 0x2);
   return;
exited:
   if (GetSenderId() != 2) return;
   exits = exits + 1;
   ClearSectorFlags(zone, 0x2);
   return;
end
)COG";

constexpr std::string_view kUnsafeCenterCog = R"COG(# test_unsafe.cog
symbols
message activated
surface panel linkid=1
vector c local
end
code
activated:
   c = GetSurfaceCenter(panel);
   return;
end
)COG";

constexpr std::string_view kEventOnlyCog = R"COG(# test_event_only.cog
symbols
message activated
surface trigger linkid=3
int count=0 local
end
code
activated:
   count = count + 1;
   return;
end
)COG";

Level makeRoomWithCogSurface(const std::string& scriptName, SurfaceRef& floorRef, std::int32_t& cogIndex)
{
    Level level{};
    level.kind = ProjectType::JKDF2;
    const std::int32_t s = levelCreateSectorPrimitiveBox(level, SectorPrimitive::Cube, { 0, 0, 0 }, { 4, 4, 2 });
    check(s == 0, "cog-logical: starter room created");

    // Locate floor (z == 0)
    floorRef = { 0, -1 };
    for ( std::size_t f = 0; f < level.sectors[0].surfaces.size(); ++f )
    {
        const Surface& face = level.sectors[0].surfaces[f];
        bool allZero = !face.vertices.empty();
        for ( const std::int32_t vi : face.vertices )
        {
            allZero = allZero && std::abs(level.sectors[0].vertices[static_cast<std::size_t>(vi)].z) < 1e-6;
        }
        if ( allZero )
        {
            floorRef = { 0, static_cast<std::int32_t>(f) };
            break;
        }
    }
    check(floorRef.surface >= 0, "cog-logical: floor located");
    level.sectors[0].surfaces[static_cast<std::size_t>(floorRef.surface)].material = "floor.mat";
    level.sectors[0].surfaces[static_cast<std::size_t>(floorRef.surface)].light = 3;

    Cog& cog = level.newCog();
    cog.name = scriptName;
    CogValue v{};
    v.name = "wall";
    v.cogType = CogType::surface;
    v.type = ValueType::ptr;
    v.intValue = level.getGlobalSurfaceNumber(floorRef.sector, floorRef.surface);
    cog.values.push_back(std::move(v));
    cogIndex = static_cast<std::int32_t>(level.cogs.size() - 1);

    SedLight light{};
    light.position = { 2.0, 2.0, 1.0 };
    light.range = 10.0;
    light.intensity = 1.0;
    level.lights.push_back(light);
    return level;
}

} // namespace

void runCogLogicalBindingsTests()
{
    // 1. Shadow Cuts with skipCogBoundSurfaces skips COG-bound floor while cutting other faces
    {
        SurfaceRef floorRef{};
        std::int32_t cogIdx = -1;
        Level level = makeRoomWithCogSurface("test_switch.cog", floorRef, cogIdx);
        ShadowCutOptions opts{};
        opts.mode = ShadowCutMode::sizeLimit;
        opts.maxEdge = 2.0;
        opts.skipCogBoundSurfaces = true;
        const ShadowCutResult res = levelShadowCuts(level, opts);
        check(res.ok, "cog-logical: skipCogBoundSurfaces shadow cuts succeeded");
        check(res.cogProtectedSkips == 1, "cog-logical: exactly one COG-bound surface skipped");
        check(res.splitCogSurfaces.empty(), "cog-logical: no COG-bound surface was split when skipped");
        check(res.newSurfaces > 0, "cog-logical: non-COG walls/ceiling were still cut");
    }

    // 2. Shadow Cuts with logical provenance splits floor into 4+ pieces, round-trips through .sed,
    //    lowers to a retail-valid fan-out COG, AND executes cleanly inside CogRuntime!
    {
        SurfaceRef floorRef{};
        std::int32_t cogIdx = -1;
        Level level = makeRoomWithCogSurface("test_switch.cog", floorRef, cogIdx);
        ShadowCutOptions opts{};
        opts.mode = ShadowCutMode::sizeLimit;
        opts.maxEdge = 2.0;
        opts.skipCogBoundSurfaces = false;
        opts.preserveLogicalCogBindings = true;
        const ShadowCutResult res = levelShadowCuts(level, opts);
        check(res.ok && res.splitCogSurfaces.size() == 1,
            "cog-logical: shadow cuts tracked split COG surface");

        const std::uint64_t floorLogicalId =
            level.sectors[0].surfaces[static_cast<std::size_t>(floorRef.surface)].logicalId;
        check(floorLogicalId != 0u, "cog-logical: split surface owns non-zero logicalId");
        const std::vector<SurfaceRef> fragments = levelSurfacesForLogicalId(level, floorLogicalId);
        check(fragments.size() >= 4, "cog-logical: floor split into 4+ fragments sharing logicalId");

        // Round-trip through binary .sed using optional `lcog` section
        std::vector<assets::SedOptionalSection> sections{};
        assets::appendSedExtendedSections(level, sections);
        check(!sections.empty(), "cog-logical: lcog optional section emitted when logical IDs exist");
        const std::vector<std::byte> bytes = assets::saveToSedBytes(level, sections);
        assets::SedFile loaded = assets::loadSedFileBytes(bytes);
        assets::applySedExtendedSections(loaded.level, loaded.optionalSections);
        check(levelSurfacesForLogicalId(loaded.level, floorLogicalId) == fragments,
            "cog-logical: logical fragment membership survived .sed Save/Open");

        // Lower split COG bindings and verify generated script in retail compiler + CogRuntime VM
        const CogLoweringResult lowered = lowerSplitCogBindings(
            loaded.level,
            [](const std::string_view) -> std::optional<std::string>
            {
                return std::string(kSwitchWallCog);
            });
        check(lowered.ok && lowered.bindingsExpanded == 1 && lowered.generatedScripts.size() == 1,
            "cog-logical: fan-out lowering succeeded for split switch surface");
        if ( !lowered.ok || lowered.generatedScripts.empty() )
        {
            for ( const auto& d : lowered.diagnostics )
            {
                std::cerr << "  diag: [" << d.code << "] " << d.symbolName << " L" << d.line << ": " << d.message << "\n";
            }
            return;
        }

        const GeneratedCogScript& gen = lowered.generatedScripts.front();
        const assets::CogCompileResult compiled =
            assets::compileCog(gen.fileName, gen.sourceText, assets::CogPreflightTarget::jk);
        check(compiled.loads && compiled.count(assets::CogDiagnosticSeverity::error) == 0,
            "cog-logical: generated fan-out switch script compiles cleanly for retail JK");

        // Execute in CogRuntime: activate the LAST fragment and verify ALL fragments toggle cel to 1!
        assets::CogWorld world = assets::cogWorldFromLevel(lowered.loweredLevel);
        assets::CogRuntime vm(std::move(world), assets::CogPreflightTarget::jk);
        std::vector<assets::CogRuntimeBinding> runtimeBindings{};
        for ( const CogValue& cv : lowered.loweredLevel.cogs[0].values )
        {
            runtimeBindings.push_back(assets::CogRuntimeBinding{
                cv.name,
                assets::CogRuntimeValue::ofInt(cv.intValue),
            });
        }
        std::string err{};
        const std::int32_t rtCog = vm.addCog(compiled, gen.fileName, runtimeBindings, err);
        check(rtCog == 0 && err.empty(), "cog-logical: lowered switch script loaded into CogRuntime");
        const std::int32_t lastFragmentGlobal = lowered.loweredLevel.cogs[0].values.back().intValue;
        vm.sendLinked("activated", 6, lastFragmentGlobal);
        for ( const CogValue& cv : lowered.loweredLevel.cogs[0].values )
        {
            const std::size_t idx = static_cast<std::size_t>(cv.intValue);
            check(vm.world().surfaces[idx].cel == 1,
                "cog-logical: activating last split fragment toggled cel on every fragment");
        }
    }

    // 3. Sector cleave propagates logicalId across convex split + internal entered/exited transition guard!
    {
        Level level{};
        level.kind = ProjectType::JKDF2;
        const std::int32_t zone = levelCreateSectorPrimitiveBox(level, SectorPrimitive::Cube, { 0, 0, 0 }, { 4, 2, 2 });
        const std::int32_t outside = levelCreateSectorPrimitiveBox(level, SectorPrimitive::Cube, { 4, 0, 0 }, { 6, 2, 2 });
        check(zone == 0 && outside == 1, "cog-logical: zone + outside rooms created");

        Thing& player = level.newThing();
        player.name = "walkplayer";
        player.templateName = "walkplayer";
        player.sector = 0;
        player.x = 1.0;
        player.y = 1.0;
        player.z = 1.0;

        Cog& cog = level.newCog();
        cog.name = "test_zone.cog";
        CogValue v{};
        v.name = "zone";
        v.cogType = CogType::sec;
        v.type = ValueType::ptr;
        v.intValue = 0;
        cog.values.push_back(std::move(v));

        check(levelEnsureCogLogicalBindings(level) == 1, "cog-logical: sector logical binding assigned");
        const std::uint64_t zoneLid = level.sectors[0].logicalId;
        check(levelCleaveSector(level, 0, { 1, 0, 0 }, 2.0, 0.0, 0.0),
            "cog-logical: cleaved COG-bound sector in half");

        const std::vector<std::int32_t> splitSectors = levelSectorsForLogicalId(level, zoneLid);
        check(splitSectors.size() == 2, "cog-logical: both cleaved sector halves inherited logicalId");

        const CogLoweringResult lowered = lowerSplitCogBindings(
            level,
            [](const std::string_view) -> std::optional<std::string>
            {
                return std::string(kWaterZoneCog);
            });
        check(lowered.ok && lowered.bindingsExpanded == 1,
            "cog-logical: split sector COG lowered cleanly with internal transition guard");

        const GeneratedCogScript& gen = lowered.generatedScripts.front();
        const assets::CogCompileResult compiled =
            assets::compileCog(gen.fileName, gen.sourceText, assets::CogPreflightTarget::jk);
        check(compiled.loads && compiled.count(assets::CogDiagnosticSeverity::error) == 0,
            "cog-logical: generated sector guard script compiles cleanly");

        assets::CogWorld world = assets::cogWorldFromLevel(lowered.loweredLevel);
        world.things[0].sector = splitSectors[0];
        assets::CogRuntime vm(std::move(world), assets::CogPreflightTarget::jk);
        std::vector<assets::CogRuntimeBinding> runtimeBindings{};
        for ( const CogValue& cv : lowered.loweredLevel.cogs[0].values )
        {
            runtimeBindings.push_back(assets::CogRuntimeBinding{
                cv.name,
                assets::CogRuntimeValue::ofInt(cv.intValue),
            });
        }
        std::string err{};
        check(vm.addCog(compiled, gen.fileName, runtimeBindings, err) == 0,
            "cog-logical: lowered sector script loaded into CogRuntime");

        const auto numValue = [&](const std::string& symName) -> double
        {
            const auto val = vm.symbolValue(0, symName);
            if ( !val ) return -999.0;
            return val->type == assets::CogRuntimeValue::Type::Flex
                ? static_cast<double>(val->f)
                : static_cast<double>(val->i);
        };

        // Enter fragment 0 -> enters becomes 1 and BOTH split sectors get flag 0x2
        vm.sendLinked("entered", 5, splitSectors[0], 3, 0);
        check(std::abs(numValue("enters") - 1.0) < 1e-4, "cog-logical: initial enter increments once");
        check((vm.world().sectors[static_cast<std::size_t>(splitSectors[0])].flags & 0x2u) != 0u
                && (vm.world().sectors[static_cast<std::size_t>(splitSectors[1])].flags & 0x2u) != 0u,
            "cog-logical: SetSectorFlags applied to every split sector fragment");

        // Cross internal portal from fragment 0 into fragment 1 -> must NOT double-trigger!
        vm.sendLinked("entered", 5, splitSectors[1], 3, 0);
        check(std::abs(numValue("enters") - 1.0) < 1e-4,
            "cog-logical: internal split-portal crossing did not double-fire entered");
    }

    // 4. RouterProxy policy leaves stock COG on fragment 0 and generates proxy for remaining fragments
    {
        SurfaceRef floorRef{};
        std::int32_t cogIdx = -1;
        Level level = makeRoomWithCogSurface("test_event_only.cog", floorRef, cogIdx);
        check(levelSetCogSplitPolicy(level, cogIdx, 0, CogSplitPolicy::RouterProxy),
            "cog-logical: RouterProxy policy assigned");
        check(levelCleaveSurface(level, floorRef, { 1, 0, 0 }, 2.0, 0.0, 0.0),
            "cog-logical: floor cleaved for router proxy test");

        const CogLoweringResult lowered = lowerSplitCogBindings(
            level,
            [](const std::string_view) -> std::optional<std::string>
            {
                return std::string(kEventOnlyCog);
            });
        check(lowered.ok && lowered.bindingsRouted == 1 && lowered.loweredLevel.cogs.size() == 2,
            "cog-logical: RouterProxy kept stock COG and appended proxy COG");
        check(lowered.loweredLevel.cogs[0].name == "test_event_only.cog",
            "cog-logical: RouterProxy preserved original script on primary COG");
    }

    // 5. Unsafe script (GetSurfaceCenter) refuses loudly with exact diagnostic
    {
        SurfaceRef floorRef{};
        std::int32_t cogIdx = -1;
        Level level = makeRoomWithCogSurface("test_unsafe.cog", floorRef, cogIdx);
        check(levelEnsureCogLogicalBindings(level) == 1, "cog-logical: binding ensured for unsafe test");
        check(levelCleaveSurface(level, floorRef, { 1, 0, 0 }, 2.0, 0.0, 0.0),
            "cog-logical: floor cleaved for unsafe refusal test");

        const CogLoweringResult lowered = lowerSplitCogBindings(
            level,
            [](const std::string_view) -> std::optional<std::string>
            {
                return std::string(kUnsafeCenterCog);
            });
        check(!lowered.ok && !lowered.diagnostics.empty()
                && lowered.diagnostics.front().code == "unsafeVerbForSplit",
            "cog-logical: GetSurfaceCenter on split surface refused with unsafeVerbForSplit");
    }

    // 6. Plain level without logical IDs produces NO optional sections (byte-exact compatibility)
    {
        Level plain{};
        (void)levelCreateSectorPrimitiveBox(plain, SectorPrimitive::Cube, { 0, 0, 0 }, { 2, 2, 2 });
        std::vector<assets::SedOptionalSection> sections{};
        assets::appendSedExtendedSections(plain, sections);
        check(sections.empty(), "cog-logical: plain level emits zero extended .sed sections");
    }
}

} // namespace sed::tests
