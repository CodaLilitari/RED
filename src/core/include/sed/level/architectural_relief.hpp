#pragma once

#include "sed/assets/3do.hpp"
#include "sed/level.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace sed::level
{

struct ReliefPortalSpec
{
    /** Opening span along the wall tangent (centered at 0 along bay width [-halfWidth, +halfWidth]). */
    double y0{ -0.25 };
    double y1{ 0.25 };
    double height{ 0.72 };
    bool jambLeft{ true };
    bool jambRight{ true };
    std::string litMaterial{ "lc_light.mat" };
};

struct ReliefArchSpec
{
    double halfWidth{ 0.47 };
    double bandWidth{ 0.08 };
    double springHeight{ 0.78 };
    double chamfer{ 0.20 };
    double depth{ 0.045 };
    double centerY{ 0.0 };
    bool includeField{ true };
    bool includeImposts{ true };
    bool includeKeystone{ true };
};

struct ReliefPanelSpec
{
    double y0{ -0.20 };
    double y1{ 0.20 };
    double z0{ 0.25 };
    double z1{ 0.95 };
    double bandWidth{ 0.05 };
    double depth{ 0.03 };
    bool includeGrille{ false };
    std::string grilleMaterial{ "lc_grille.mat" };
    bool grilleFullbright{ false };
};

struct ArchitecturalReliefOptions
{
    std::int32_t sector{ -1 };
    /** Target wall surface index in `sector` (sets bay frame automatically). */
    std::int32_t surface{ -1 };
    /** Bay mitre angle in degrees for polygonal halls (0 for rectangular rooms; 11.25 for 16-gon bays). */
    double mitreAngleDeg{ 0.0 };
    std::string stoneMaterial{ "dflt.mat" };
    std::string darkMaterial{};
    std::string fieldMaterial{};
    std::string trimMaterial{};
    double texelsPerUnit{ 128.0 };
    double lightGain{ 1.0 };
    bool pilasters{ true };
    bool pilasterLeft{ true };
    bool pilasterRight{ true };
    bool plinth{ true };
    bool cornice{ true };
    std::optional<ReliefArchSpec> arch{};
    std::optional<ReliefPortalSpec> portal{};
    std::vector<ReliefPanelSpec> panels{};
    std::string namePrefix{ "red_relief" };
    bool placeThing{ true };
};

struct ArchitecturalReliefResult
{
    bool ok{ false };
    std::int32_t sector{ -1 };
    TVector origin{};
    std::string modelName{};
    std::string templateName{};
    std::int32_t thingIndex{ -1 };
    assets::Model3do model{};
    std::string model3doText{};
    std::size_t faces{};
    std::size_t meshes{};
    double radius{};
    std::string error{};
};

/**
 * Generates Lumen Stage AA parametric architectural masonry relief (mitred bay
 * corner pilasters with base/corbel/abacus, plinth course, 2-step cornice,
 * chamfered blind arches with imposts & keystones, doorway surrounds with lit
 * transoms & hoods, and framed panels/grilles) as a static LEVELGEO 3DO Thing
 * with zero extra sectors.
 */
[[nodiscard]] ArchitecturalReliefResult levelBuildArchitecturalRelief(
    Level& level,
    const ArchitecturalReliefOptions& options);

struct CarveWallFixtureOptions
{
    std::int32_t sector{ -1 };
    /** Target wall surface index in `sector` (supports axis-aligned AND angled walls). */
    std::int32_t surface{ -1 };
    /** Fixture width along the wall's horizontal tangent axis. */
    double width{ 0.25 };
    /** Fixture height along Z. */
    double height{ 0.25 };
    /** Horizontal offset from wall center along the wall tangent (default 0 = centered). */
    double offsetAlong{ 0.0 };
    /** Optional vertical center Z in world coordinates (defaults to wall midpoint Z). */
    std::optional<double> centerZ{};
    std::optional<std::int32_t> materialIndex{};
    std::optional<std::array<double, 2>> uvSize{};
    std::optional<std::int32_t> lightMode{};
    std::optional<ColorF> fixtureExtraLight{};
    /** Optional tight mono point light placed slightly inside the room off the carved fixture. */
    bool addPointLight{ false };
    double lightOffsetFromWall{ 0.06 };
    double lightIntensity{ 0.45 };
    double lightRange{ 0.22 };
    ColorF lightColor{ ColorWhite };
};

struct CarveWallFixtureResult
{
    bool ok{ false };
    std::int32_t sector{ -1 };
    std::vector<std::int32_t> fixtureSurfaces{};
    std::vector<std::int32_t> surroundingSurfaces{};
    std::size_t cuts{};
    std::size_t maxNeighborCorners{};
    std::int32_t addedLightIndex{ -1 };
    std::string error{};
};

/**
 * Horizontal-first safe wall fixture carving: cleaves horizontal band planes
 * (`zMax`, `zMin`) BEFORE vertical cuts so floor/ceiling polygons never gain
 * vertices (preventing >24-corner sector rejection), preserves neighbor UV plane
 * continuity and `extraLight`, applies fixture material/UV/lightMode, and
 * optionally places a tight mono point light.
 */
[[nodiscard]] CarveWallFixtureResult levelCarveWallFixture(
    Level& level,
    const CarveWallFixtureOptions& options);

} // namespace sed::level
