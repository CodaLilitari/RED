#include "sed/level/player_view_audit.hpp"

#include "sed/assets/3do.hpp"
#include "sed/assets/mat_write.hpp"
#include "sed/assets/resource_locator.hpp"
#include "sed/assets/tpl.hpp"
#include "sed/level.hpp"
#include "sed/level/build.hpp"
#include "sed/level/geometry.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <utility>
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

using Fields = std::vector<std::pair<std::string, std::string>>;

/** The six sides of a test box, in face order. */
enum Side : std::uint32_t
{
    kTop = 1u << 0u,
    kBottom = 1u << 1u,
    kSouth = 1u << 2u,
    kEast = 1u << 3u,
    kNorth = 1u << 4u,
    kWest = 1u << 5u,
};

struct BoxShape
{
    sed::TVector lo{};
    sed::TVector hi{};
    std::uint32_t without{};
    std::uint32_t faceFlags{};
    float light{};
};

sed::assets::Model3do boxModel(const BoxShape& shape)
{
    sed::assets::Model3doMesh mesh{};
    mesh.name = "box";
    mesh.geo = 4;
    mesh.light = 3;
    mesh.tex = 1;
    const auto& a = shape.lo;
    const auto& b = shape.hi;
    const sed::ColorF light{ shape.light, shape.light, shape.light, 1.0f };
    mesh.vertices = {
        { a.x, a.y, a.z, light }, { b.x, a.y, a.z, light }, { b.x, b.y, a.z, light }, { a.x, b.y, a.z, light },
        { a.x, a.y, b.z, light }, { b.x, a.y, b.z, light }, { b.x, b.y, b.z, light }, { a.x, b.y, b.z, light },
    };
    mesh.texVertices = { { 0.0f, 0.0f }, { 1.0f, 0.0f }, { 1.0f, 1.0f }, { 0.0f, 1.0f } };
    constexpr std::array<std::array<std::int32_t, 4>, 6> corners{ {
        { 4, 5, 6, 7 }, { 0, 3, 2, 1 }, { 0, 1, 5, 4 }, { 1, 2, 6, 5 }, { 2, 3, 7, 6 }, { 3, 0, 4, 7 },
    } };
    for ( std::size_t side = 0; side < corners.size(); ++side )
    {
        if ( (shape.without >> side & 1u) != 0u )
        {
            continue;
        }
        sed::assets::Model3doFace face{};
        face.faceFlags = shape.faceFlags;
        face.geo = 4;
        face.light = 3;
        face.tex = 1;
        face.vertices.assign(corners[side].begin(), corners[side].end());
        face.texVertices = { 0, 1, 2, 3 };
        mesh.faces.push_back(std::move(face));
    }
    for ( const auto& vertex : mesh.vertices )
    {
        mesh.radius = std::max(mesh.radius, std::hypot(vertex.x, vertex.y, vertex.z));
    }
    mesh.authoredRadius = mesh.radius;

    sed::assets::Model3do model{};
    model.version = 2.1;
    model.geosetCount = 1;
    model.hierarchyTransformsApplied = false;
    model.materials = { "wall.mat" };
    model.radius = mesh.radius;
    model.authoredModelRadius = mesh.radius;
    model.meshes.push_back(std::move(mesh));
    sed::assets::Model3doNode root{};
    root.type = 1;
    root.mesh = 0;
    root.name = "box";
    model.nodes.push_back(std::move(root));
    return model;
}

/** A small level with its models written to a scratch folder. */
class Stage
{
public:
    explicit Stage(const std::string& name, const sed::ProjectType kind = sed::ProjectType::JKDF2)
        : folder_(std::filesystem::temp_directory_path() / ("red_player_view_" + name))
    {
        std::error_code ignored;
        std::filesystem::remove_all(folder_, ignored);
        std::filesystem::create_directories(folder_ / "3do");
        resources_.addRoot(folder_);
        level.kind = kind;
        level.header.gravity = 4.0;
        level.header.gouraudDistance = 50.0;
        addTemplate("walkplayer", { { "type", "player" }, { "collide", "1" }, { "move", "physics" },
            { "size", "0.065" }, { "movesize", "0.065" } });
        addTemplate("shield", { { "type", "item" }, { "collide", "1" }, { "move", "physics" } });
    }

    ~Stage()
    {
        std::error_code ignored;
        std::filesystem::remove_all(folder_, ignored);
    }

    Stage(const Stage&) = delete;
    Stage& operator=(const Stage&) = delete;

    std::int32_t addRoom(const sed::TVector& lo, const sed::TVector& hi)
    {
        const auto cube = sed::level::makeSectorPrimitiveShape(level.kind, sed::level::SectorPrimitive::Cube);
        const auto room = sed::level::levelCreateSectorFromShapeBox(level, cube, lo, hi);
        for ( auto& surface : level.sectors.back().surfaces )
        {
            surface.material = "wall.mat";
            surface.geo = 4;
            surface.surfaceFlags = sed::SF_Collision | (surface.normal.z > 0.9 ? sed::SF_Floor : 0);
        }
        level.sectors.back().ambient = { 0.2f, 0.2f, 0.2f, 1.0f };
        return room;
    }

    /** Opens the wall two rooms share. */
    void join(const std::int32_t a, const std::int32_t b)
    {
        check(sed::level::levelAdjoinSectors(level, a, b), "stage: the two rooms share a wall");
    }

    /** The opening from one room into another. */
    sed::Surface& opening(const std::int32_t room, const std::int32_t into)
    {
        for ( auto& surface : level.sectors[static_cast<std::size_t>(room)].surfaces )
        {
            if ( surface.adjoin && surface.adjoin->sector == into )
            {
                return surface;
            }
        }
        check(false, "stage: the rooms are joined");
        return level.sectors[static_cast<std::size_t>(room)].surfaces.front();
    }

    void addTemplate(const std::string& name, const Fields& fields)
    {
        sed::ThingTemplate added{};
        added.name = name;
        added.parent = "none";
        for ( const auto& [field, value] : fields )
        {
            added.values.push_back(sed::deserializeTplValue(field, value));
        }
        level.templates.push_back(std::move(added));
    }

    /** Writes a box model and adds a scenery template that uses it. */
    void addBox(const std::string& name, const BoxShape& shape, const Fields& changes = {})
    {
        sed::assets::saveTo3DO(boxModel(shape), folder_ / "3do" / (name + ".3do"));
        Fields fields{ { "type", "cog" }, { "move", "none" }, { "collide", "3" }, { "thingflags", "0x40" },
            { "model3d", name + ".3do" } };
        fields.insert(fields.end(), changes.begin(), changes.end());
        addTemplate(name, fields);
    }

    /** Writes a texture with holes in it, and returns where. */
    std::filesystem::path addGrille(const std::string& name)
    {
        sed::assets::RgbaImage image{ 8, 8, {} };
        for ( int texel = 0; texel < 64; ++texel )
        {
            image.rgba.insert(image.rgba.end(), { 200, 200, 200, static_cast<std::uint8_t>(texel % 2 == 0 ? 255 : 0) });
        }
        sed::assets::CmpPalette palette{};
        palette[1] = { 200, 200, 200 };
        sed::assets::IndexedMatOptions options{};
        options.colorKey = true;
        const auto built = sed::assets::buildIndexedMat({ image }, palette, options);
        const auto path = folder_ / "mat" / name;
        std::filesystem::create_directories(path.parent_path());
        std::ofstream(path, std::ios::binary) << built.bytes;
        return path;
    }

    std::int32_t place(const std::string& name, const std::int32_t room, const sed::TVector& at,
        const Fields& fields = {})
    {
        auto& thing = level.newThing();
        thing.templateName = name;
        thing.name = name;
        thing.sector = room;
        thing.x = at.x;
        thing.y = at.y;
        thing.z = at.z;
        for ( const auto& [field, value] : fields )
        {
            thing.values.push_back(sed::deserializeTplValue(field, value));
        }
        return static_cast<std::int32_t>(level.things.size()) - 1;
    }

    [[nodiscard]] sed::level::PlayerViewReport audit(sed::level::PlayerViewOptions options = {}) const
    {
        options.resources = &resources_;
        return sed::level::auditPlayerView(level, options);
    }

    sed::Level level{};

private:
    std::filesystem::path folder_{};
    sed::assets::ResourceLocator resources_{};
};

/** Gives an opening an opaque texture. */
void paint(sed::Surface& opening)
{
    opening.geo = 4;
    opening.material = "wall.mat";
    opening.faceFlags = 0u;
}

bool contains(const std::vector<std::int32_t>& list, const std::int32_t value)
{
    return std::find(list.begin(), list.end(), value) != list.end();
}

bool noFindings(const sed::level::PlayerViewReport& report)
{
    return report.gaps.empty() && report.gapModels.empty() && report.inside.empty() && report.walkThrough.empty()
        && report.overlappingPickups.empty() && report.flatLit.empty() && report.skipped.empty();
}

void testPlainRoomIsClean()
{
    Stage stage("plain");
    const auto room = stage.addRoom({ -1.0, -1.0, 0.0 }, { 1.0, 1.0, 1.0 });
    stage.place("walkplayer", room, { 0.0, 0.0, 0.12 });
    const auto item = stage.place("shield", room, { 0.5, 0.5, 0.1 });
    const auto report = stage.audit();
    check(noFindings(report), "plain room: nothing to report");
    check(report.reach.places > 300u, "plain room: the player walks over the whole floor");
    check(report.reach.roomsWithFloor == 1u && report.reach.roomsReached == 1u, "plain room: one room, reached");
    check(report.reach.startsWithoutFloor.empty(), "plain room: the start stands on its floor");
    check(!contains(report.reach.pickupsNotReached, item), "plain room: the pickup is within reach");
    check(!report.reach.stoppedEarly && report.reach.eyes > 0u && report.reach.step > 0.0,
        "plain room: the whole room was looked at");

    const auto again = stage.audit();
    check(again.reach.places == report.reach.places && again.reach.eyes == report.reach.eyes,
        "plain room: a second run gives the same result");
}

void testOpenModelIsSeenThrough()
{
    const BoxShape closed{ { -0.3, -0.3, 0.0 }, { 0.3, 0.3, 0.5 } };
    BoxShape open = closed;
    open.without = kNorth;

    Stage stage("open");
    const auto room = stage.addRoom({ -2.0, -2.0, 0.0 }, { 2.0, 2.0, 1.0 });
    stage.addBox("crate", open);
    stage.place("walkplayer", room, { -1.5, -1.5, 0.12 });
    const auto crate = stage.place("crate", room, { 0.0, 0.0, 0.0 });
    const auto report = stage.audit();
    // Without its north side, faces are top 0, bottom 1, south 2, east 3 and west 4.
    const auto south = std::find_if(report.gaps.begin(), report.gaps.end(),
        [](const auto& gap) { return gap.mesh == 0 && gap.face == 2; });
    check(south != report.gaps.end(), "open crate: the inside of its south side is seen from the north");
    if ( south != report.gaps.end() )
    {
        check(south->thing == crate && south->model == "crate.3do" && south->material == "wall.mat",
            "open crate: the gap names the Thing, model and material");
        check(south->eye.y > 0.3 && south->views >= 2u && south->views <= south->viewsTried && south->degrees > 1.0
                && south->distance > 0.0,
            "open crate: the gap says where to stand to see it");
    }
    check(report.gapModels.size() == 1u && report.gapModels.front().model == "crate.3do"
            && report.gapModels.front().things == std::vector<std::int32_t>{ crate }
            && report.gapModels.front().faces >= 3u,
        "open crate: one model with several faces seen from behind");
    check(std::is_sorted(report.gaps.begin(), report.gaps.end(),
              [](const auto& left, const auto& right) { return left.degrees > right.degrees; }),
        "open crate: the widest gap comes first");

    Stage shut("shut");
    shut.addRoom({ -2.0, -2.0, 0.0 }, { 2.0, 2.0, 1.0 });
    shut.addBox("crate", closed);
    shut.place("walkplayer", 0, { -1.5, -1.5, 0.12 });
    shut.place("crate", 0, { 0.0, 0.0, 0.0 });
    check(noFindings(shut.audit()), "closed crate: nothing to report");

    Stage both("both");
    both.addRoom({ -2.0, -2.0, 0.0 }, { 2.0, 2.0, 1.0 });
    open.faceFlags = sed::FF_DoubleSided;
    both.addBox("crate", open);
    both.place("walkplayer", 0, { -1.5, -1.5, 0.12 });
    both.place("crate", 0, { 0.0, 0.0, 0.0 });
    check(both.audit().gaps.empty(), "two-sided open crate: every side is drawn from behind");

    Stage wall("wall");
    wall.addRoom({ -2.0, -2.0, 0.0 }, { 2.0, 2.0, 1.0 });
    open.faceFlags = 0u;
    wall.addBox("crate", open);
    wall.place("walkplayer", 0, { -1.5, -1.5, 0.12 });
    wall.place("crate", 0, { 0.0, 1.7, 0.0 });
    check(wall.audit().gaps.empty(), "open side against a wall: nobody can look in");
}

void testGapSeenFromAJump()
{
    // An open box too high to look into while standing, and to climb into with this setting.
    Stage stage("box");
    const auto room = stage.addRoom({ -2.0, -2.0, 0.0 }, { 2.0, 2.0, 1.0 });
    stage.addBox("box", { { -0.4, -0.4, 0.0 }, { 0.4, 0.4, 0.25 }, kTop });
    stage.place("walkplayer", room, { -1.5, -1.5, 0.12 });
    stage.place("box", room, { 0.0, 0.0, 0.0 });
    sed::level::PlayerViewOptions options{};
    options.climb = 0.10;
    const auto report = stage.audit(options);
    check(!report.gaps.empty() && report.gaps.front().eye.z > 0.25 && report.inside.empty(),
        "open box: a jump shows its inside");
    options.jumpRise = 0.0;
    check(stage.audit(options).gaps.empty(), "open box: standing players see its outside only");
}

void testViewNeedsRoomForThePlayer()
{
    // Part of a passage's south wall is a panel that is only drawn from the far side.
    const auto seen = [](const std::string& name, const double north, const double south, const char* collide)
    {
        Stage stage(name);
        const auto room = stage.addRoom({ -2.0, -2.0, 0.0 }, { 2.0, 2.0, 1.0 });
        stage.addBox("north", { { -0.5, north, 0.0 }, { 0.5, north + 0.2, 1.0 } });
        stage.addBox("west", { { -0.5, south - 0.2, 0.0 }, { -0.1, south, 1.0 } });
        stage.addBox("east", { { 0.1, south - 0.2, 0.0 }, { 0.5, south, 1.0 } });
        stage.addBox(
            "panel", { { -0.1, south, 0.0 }, { 0.1, south + 0.01, 1.0 }, ~kSouth }, { { "collide", collide } });
        stage.place("walkplayer", room, { -1.5, -1.5, 0.12 });
        for ( const char* part : { "north", "west", "east", "panel" } )
        {
            stage.place(part, room, { 0.0, 0.0, 0.0 });
        }
        // From the passage's ends the panel is a sliver, and from beside it most of the view.
        sed::level::PlayerViewOptions options{};
        options.gapDegrees = 50.0;
        return !stage.audit(options).gaps.empty();
    };
    check(seen("passage", 0.10, -0.10, "3"), "passage: the player looks out through the panel");
    check(!seen("slot", 0.055, -0.055, "3"), "slot: too narrow for the player to look from");
    check(seen("panel", 0.09, -0.05, "3"), "solid panel at the player's shoulder: they look out through it");
    check(!seen("curtain", 0.09, -0.05, "0"), "curtain at the player's shoulder: their head is through it already");
}

void testLongFaceSeenFromItsEnd()
{
    // A low wall shows its undrawn side beside its west end only. Its middle is far off from there.
    Stage stage("wall");
    const auto room = stage.addRoom({ -2.0, -2.0, 0.0 }, { 4.4, 2.0, 1.0 });
    stage.addBox("wall", { { -0.8, 0.0, 0.0 }, { 4.2, 0.01, 0.3 }, ~kSouth });
    stage.addBox("cover", { { -0.1, 0.02, 0.0 }, { 4.4, 2.0, 1.0 } });
    stage.place("walkplayer", room, { -1.5, 1.5, 0.12 });
    stage.place("wall", room, { 0.0, 0.0, 0.0 });
    stage.place("cover", room, { 0.0, 0.0, 0.0 });
    sed::level::PlayerViewOptions options{};
    options.gapDegrees = 50.0;
    const auto gaps = stage.audit(options).gaps;
    check(gaps.size() == 1u && gaps.front().eye.x < 0.0 && gaps.front().degrees > 90.0,
        "long wall: from beside its end it fills the view");
}

void testInsideAHollowModel()
{
    // A tent without a floor or a north side: the player walks in and looks out through its walls.
    Stage stage("tent");
    const auto room = stage.addRoom({ -2.0, -2.0, 0.0 }, { 2.0, 2.0, 1.0 });
    stage.addBox("tent", { { -0.5, -0.5, 0.0 }, { 0.5, 0.5, 0.6 }, kBottom | kNorth });
    stage.place("walkplayer", room, { -1.5, -1.5, 0.12 });
    const auto tent = stage.place("tent", room, { 0.0, 0.0, 0.0 });
    const auto report = stage.audit();
    check(report.inside.size() == 1u, "tent: the player gets inside it");
    if ( !report.inside.empty() )
    {
        const auto& row = report.inside.front();
        check(row.thing == tent && row.model == "tent.3do" && row.eyes > 0u && std::abs(row.eye.x) < 0.5
                && std::abs(row.eye.y) < 0.5,
            "tent: names the Thing and a point of view inside it");
    }
    check(!report.gaps.empty() && report.gaps.front().eye.y > 0.0, "tent: it is still seen through from outside");
}

void testInsideANarrowModel()
{
    // Every side is within a hand's width, as in a hollow pier with an open back.
    const auto inside = [](const std::string& name, const char* collide)
    {
        Stage stage(name);
        const auto room = stage.addRoom({ -2.0, -2.0, 0.0 }, { 2.0, 2.0, 1.0 });
        stage.addBox("pier", { { -0.07, -0.1, 0.0 }, { 0.07, 0.1, 1.0 }, kNorth }, { { "collide", collide } });
        stage.place("walkplayer", room, { -1.5, 1.5, 0.12 });
        stage.place("pier", room, { 0.0, 0.0, 0.0 });
        return stage.audit().inside.size();
    };
    check(inside("pier", "3") == 1u, "hollow pier: the player gets inside it");
    check(inside("pipe", "0") == 0u, "pipe the player walks through: nobody is inside it");
}

void testCoveredBacksAreNotInside()
{
    // A crate without a north side fills an alcove, so all the player sees through from
    // inside it is its south side. Its other sides lie on walls that the game draws.
    const auto run = [](const std::string& name, const bool blocks)
    {
        Stage stage(name);
        const auto room = stage.addRoom({ -2.0, -2.0, 0.0 }, { 2.0, 2.0, 1.0 });
        stage.addBox("crate", { { -0.1, -0.2, 0.0 }, { 0.1, 0.0, 1.0 }, kNorth });
        stage.addBox("west", { { -0.5, -0.2, 0.0 }, { -0.1, 0.0, 1.0 } });
        stage.addBox("east", { { 0.1, -0.2, 0.0 }, { 0.5, 0.0, 1.0 } });
        stage.place("walkplayer", room, { -1.5, 1.5, 0.12 });
        stage.place("crate", room, { 0.0, 0.0, 0.0 });
        if ( blocks )
        {
            stage.place("west", room, { 0.0, 0.0, 0.0 });
            stage.place("east", room, { 0.0, 0.0, 0.0 });
        }
        return stage.audit();
    };
    check(run("booth", false).inside.size() == 1u, "crate in the open: the player is inside it");
    const auto alcove = run("alcove", true);
    check(alcove.inside.empty(), "crate in an alcove: the blocks beside it cover its sides");
    check(alcove.gaps.size() == 1u && alcove.gaps.front().face == 2, "crate in an alcove: only its south side is open");
}

void testInsideAMovingModel()
{
    // The search walks through doors and lifts, so it also stands where they are.
    const auto run = [](const std::string& name, const std::uint32_t without, const double y)
    {
        Stage stage(name);
        const auto room = stage.addRoom({ -2.0, -2.0, 0.0 }, { 2.0, 2.0, 1.0 });
        stage.addBox("door", { { -0.5, -0.5, 0.0 }, { 0.5, 0.5, 0.6 }, without }, { { "move", "path" } });
        stage.place("walkplayer", room, { -1.5, -1.5, 0.12 });
        stage.place("door", room, { 0.0, y, 0.0 },
            { { "numframes", "2" }, { "frame", "(0/" + std::to_string(y) + "/0:0/0/0)" },
                { "frame", "(0/" + std::to_string(y) + "/-1:0/0/0)" } });
        return stage.audit();
    };
    check(noFindings(run("door", kBottom, 0.0)), "hollow door: no claim to be inside it");
    // Its open side is against the wall, so its insides only show from within.
    check(noFindings(run("shutter", kBottom | kTop | kNorth, 1.5)), "open door: no view from within it");
}

void testThinTrim()
{
    // The body clips into a panel on the wall until the wall itself stops it.
    Stage stage("trim");
    const auto room = stage.addRoom({ -1.0, -1.0, 0.0 }, { 1.0, 1.0, 1.0 });
    stage.addBox("trim", { { -0.12, -1.0, 0.0 }, { 0.0, 1.0, 1.0 }, kEast }, { { "collide", "0" } });
    stage.place("walkplayer", room, { 0.0, 0.0, 0.12 });
    stage.place("trim", room, { 1.0, 0.0, 0.0 });
    check(noFindings(stage.audit()), "thin trim: neither a hollow model nor a wall to walk through");
}

void testGapSeenThroughAWindow()
{
    const auto run = [](const std::string& name, const std::int32_t adjoinFlags)
    {
        Stage stage(name);
        const auto here = stage.addRoom({ -2.0, -1.0, 0.0 }, { 0.0, 1.0, 1.0 });
        const auto there = stage.addRoom({ 0.0, -1.0, 0.0 }, { 2.0, 1.0, 1.0 });
        stage.join(here, there);
        stage.opening(here, there).adjoinFlags = adjoinFlags;
        stage.opening(there, here).adjoinFlags = adjoinFlags;
        stage.addBox("crate", { { -0.2, -0.2, 0.0 }, { 0.2, 0.2, 0.4 }, kWest });
        stage.place("walkplayer", here, { -1.0, 0.0, 0.12 });
        stage.place("crate", there, { 1.0, 0.0, 0.0 });
        return stage.audit();
    };
    const auto window = run("window", sed::SAF_Visible);
    check(window.reach.roomsReached == 1u, "window: the player cannot pass");
    check(!window.gaps.empty() && window.gaps.front().eye.x < 0.0, "window: the open crate is seen from this side");
    check(run("barrier", sed::SAF_Visible | sed::SAF_Move | sed::SAF_NoPlayerMove).reach.roomsReached == 1u,
        "opening closed to players: they stay on this side");
    const auto shut = run("shutter", 0);
    check(shut.gaps.empty(), "opening without the visible flag: the room behind it is never drawn");
}

void testHiddenDoorwayPanel()
{
    const BoxShape panel{ { -0.01, -1.0, 0.0 }, { 0.01, 1.0, 1.0 } };
    struct Result
    {
        sed::level::PlayerViewReport report{};
        std::int32_t panel{};
        std::int32_t item{};
    };
    const auto run = [](const std::string& name, const BoxShape& shape, const Fields& changes)
    {
        Stage stage(name);
        const auto here = stage.addRoom({ -2.0, -1.0, 0.0 }, { 0.0, 1.0, 1.0 });
        const auto there = stage.addRoom({ 0.0, -1.0, 0.0 }, { 2.0, 1.0, 1.0 });
        stage.join(here, there);
        stage.addBox("panel", shape, changes);
        stage.place("walkplayer", here, { -1.0, 0.0, 0.12 });
        Result result{};
        result.panel = stage.place("panel", here, { 0.0, 0.0, 0.0 });
        result.item = stage.place("shield", there, { 1.0, 0.0, 0.1 });
        result.report = stage.audit();
        return result;
    };

    const auto ghost = run("ghostpanel", panel, { { "collide", "0" } });
    check(ghost.report.reach.roomsReached == 2u && ghost.report.reach.pickupsNotReached.empty(),
        "panel without collision: the player walks into the next room");
    check(ghost.report.walkThrough.size() == 1u, "panel without collision: reported once");
    if ( !ghost.report.walkThrough.empty() )
    {
        const auto& row = ghost.report.walkThrough.front();
        check(row.thing == ghost.panel && row.model == "panel.3do" && !row.surface && row.crossings > 0u,
            "panel without collision: names the Thing");
        check(row.from.x * row.to.x <= 0.0, "panel without collision: says where the player goes through");
    }

    const auto solid = run("solidpanel", panel, {});
    check(solid.report.walkThrough.empty() && solid.report.reach.roomsReached == 1u,
        "solid panel: stops the player");
    check(solid.report.reach.pickupsNotReached == std::vector<std::int32_t>{ solid.item },
        "solid panel: the pickup behind it is out of reach");

    const auto unseen = run("unseenpanel", panel, { { "thingflags", "0x50" } });
    check(unseen.report.walkThrough.empty() && unseen.report.reach.roomsReached == 1u,
        "invisible panel: stops the player all the same");

    BoxShape raised = panel;
    raised.lo.z = 0.085;
    check(run("raisedpanel", raised, { { "collide", "0" } }).report.walkThrough.size() == 1u,
        "panel a little above the floor: still looks like a wall");

    BoxShape glass = panel;
    glass.faceFlags = sed::FF_Transluent;
    check(run("glasspanel", glass, { { "collide", "0" } }).report.walkThrough.empty(),
        "translucent panel: does not look solid");

    // Face collision only works inside the Thing's size.
    check(run("smallpanel", panel, { { "size", "0.2" } }).report.walkThrough.size() == 1u,
        "size smaller than the panel: the player walks through its outer part");
}

void testPaintedOpening()
{
    const auto run = [](const std::string& name, const std::uint32_t faceFlags)
    {
        Stage stage(name);
        const auto here = stage.addRoom({ -2.0, -1.0, 0.0 }, { 0.0, 1.0, 1.0 });
        const auto there = stage.addRoom({ 0.0, -1.0, 0.0 }, { 2.0, 1.0, 1.0 });
        stage.join(here, there);
        auto& opening = stage.opening(here, there);
        opening.geo = 4;
        opening.material = "wall.mat";
        opening.faceFlags = faceFlags;
        stage.place("walkplayer", here, { -1.0, 0.0, 0.12 });
        return stage.audit();
    };
    const auto painted = run("painted", 0u);
    check(painted.walkThrough.size() == 1u, "opaque texture on an opening: looks like a wall, is not one");
    if ( !painted.walkThrough.empty() )
    {
        const auto& row = painted.walkThrough.front();
        check(row.thing == -1 && row.surface && row.surface->sector == 0 && row.material == "wall.mat",
            "opaque texture on an opening: names the surface");
    }
    check(run("water", sed::FF_Transluent).walkThrough.empty(), "translucent opening: does not look solid");
}

void testWaterIsNoWall()
{
    Stage shore("shore");
    const auto dry = shore.addRoom({ -2.0, -1.0, 0.0 }, { 0.0, 1.0, 1.0 });
    const auto wet = shore.addRoom({ 0.0, -1.0, 0.0 }, { 2.0, 1.0, 1.0 });
    shore.join(dry, wet);
    shore.level.sectors[static_cast<std::size_t>(wet)].flags |= sed::SECF_Underwater;
    paint(shore.opening(dry, wet));
    paint(shore.opening(wet, dry));
    shore.place("walkplayer", dry, { -1.0, 0.0, 0.12 });
    const auto edge = shore.audit();
    check(edge.reach.roomsReached == 2u && edge.walkThrough.empty(), "water's edge: opaque water is not a wall");

    // Walking up the step takes the body's middle through the painted sheet.
    Stage sheet("sheet");
    const auto above = sheet.addRoom({ -1.0, -1.0, 0.0 }, { 1.0, 1.0, 1.0 });
    const auto below = sheet.addRoom({ -1.0, -1.0, -0.11 }, { 1.0, 1.0, 0.0 });
    sheet.join(above, below);
    paint(sheet.opening(above, below));
    paint(sheet.opening(below, above));
    sheet.addBox("step", { { -0.3, -1.0, -0.11 }, { 0.3, 1.0, -0.08 } });
    sheet.place("walkplayer", above, { 0.7, 0.0, 0.12 });
    sheet.place("step", below, { 0.0, 0.0, 0.0 });
    const auto flat = sheet.audit();
    check(flat.reach.places > 300u && flat.walkThrough.empty(), "flat sheet: a painted floor is not a wall");
}

void testGrille()
{
    const auto run = [](const std::string& name, const bool grille)
    {
        Stage stage(name);
        const auto here = stage.addRoom({ -2.0, -1.0, 0.0 }, { 0.0, 1.0, 1.0 });
        const auto there = stage.addRoom({ 0.0, -1.0, 0.0 }, { 2.0, 1.0, 1.0 });
        stage.join(here, there);
        paint(stage.opening(here, there));
        paint(stage.opening(there, here));
        if ( grille )
        {
            stage.addGrille("wall.mat");
        }
        stage.addBox("panel", { { -0.01, -1.0, 0.0 }, { 0.01, 1.0, 1.0 } }, { { "collide", "0" } });
        stage.place("walkplayer", here, { -1.0, 0.0, 0.12 });
        stage.place("panel", here, { -1.0, 0.0, 0.0 });
        return stage.audit().walkThrough.size();
    };
    check(run("board", false) == 3u, "opaque texture: the panel and both sides of the opening look solid");
    check(run("grille", true) == 0u, "texture with holes: none of them do");
}

void testFileNamesStayInsideTheResources()
{
    // A damaged level names files outside the folders it was given. They must not be opened.
    Stage outside("outside");
    const auto grille = outside.addGrille("secret.mat");
    outside.addBox("secret", { { -0.3, -0.3, 0.0 }, { 0.3, 0.3, 0.5 }, kNorth });
    const auto model = grille.parent_path().parent_path() / "3do" / "secret.3do";
    check(std::filesystem::exists(model), "outside: the model is there to be found");

    Stage stage("inside");
    const auto here = stage.addRoom({ -2.0, -1.0, 0.0 }, { 0.0, 1.0, 1.0 });
    const auto there = stage.addRoom({ 0.0, -1.0, 0.0 }, { 2.0, 1.0, 1.0 });
    stage.join(here, there);
    paint(stage.opening(here, there));
    stage.opening(here, there).material = grille.string();
    stage.addTemplate("secret", { { "type", "cog" }, { "collide", "3" }, { "model3d", model.string() } });
    stage.place("walkplayer", here, { -1.5, 0.0, 0.12 });
    const auto thing = stage.place("secret", here, { -0.8, 0.0, 0.0 });
    const auto report = stage.audit();
    check(report.walkThrough.size() == 1u, "outside: a texture named by its full path is not read");
    check(report.skipped.size() == 1u && report.skipped.front().thing == thing
            && report.skipped.front().reason == "modelMissing" && report.gaps.empty(),
        "outside: neither is a model");
}

void testOverlappingPickups()
{
    Stage stage("pickups");
    const auto room = stage.addRoom({ -2.0, -2.0, 0.0 }, { 2.0, 2.0, 1.0 });
    stage.place("walkplayer", room, { -1.5, -1.5, 0.12 });
    const auto first = stage.place("shield", room, { 0.0, 0.0, 0.10 });
    const auto second = stage.place("shield", room, { 0.0, 0.0, 0.13 });
    // The original maps keep neighbours this close.
    stage.place("shield", room, { 0.6, 0.0, 0.10 });
    stage.place("shield", room, { 0.65, 0.0, 0.10 });
    // One is only in the hard game and the other only outside it.
    stage.place("shield", room, { -0.6, 0.0, 0.10 }, { { "thingflags", "0x3000" } });
    stage.place("shield", room, { -0.6, 0.0, 0.10 }, { { "thingflags", "0x4000" } });
    const auto report = stage.audit();
    check(report.overlappingPickups.size() == 1u, "pickups: only the pair that shares a spot is reported");
    if ( !report.overlappingPickups.empty() )
    {
        const auto& pair = report.overlappingPickups.front();
        check(pair.first == first && pair.second == second && std::abs(pair.distance - 0.03) < 1.0e-9,
            "pickups: names both and their distance");
    }
}

void testLedges()
{
    const auto reached = [](const std::string& name, const double height, const double climb, const double shift = 0.0)
    {
        Stage stage(name);
        const auto room = stage.addRoom({ -2.0, -1.0, 0.0 }, { 2.0, 1.0, 2.0 });
        stage.addBox("ledge", { { -0.5 + shift, -1.0, 0.0 }, { 0.5, 1.0, height } });
        stage.place("walkplayer", room, { -1.5, 0.0, 0.12 });
        stage.place("ledge", room, { 1.0, 0.0, 0.0 });
        stage.place("shield", room, { 1.0, 0.0, height + 0.1 });
        sed::level::PlayerViewOptions options{};
        options.climb = climb;
        return stage.audit(options).reach.pickupsNotReached.empty();
    };
    check(reached("lowledge", 0.2, 0.30), "ledge: a jump reaches 0.2");
    check(!reached("highledge", 0.6, 0.30), "ledge: a jump does not reach 0.6");
    check(reached("forceledge", 0.6, 0.70), "ledge: a higher climb setting does");
    // The places tried lie on a grid, and few ledges line up with it.
    for ( const double shift : { 0.02, 0.04, 0.06 } )
    {
        check(reached("shiftedledge", 0.25, 0.30, shift), "ledge: its edge may lie anywhere");
    }
}

void testCollision()
{
    // Faces stop a player from the front only.
    const auto passes = [](const std::string& name, const double start)
    {
        Stage stage(name);
        const auto room = stage.addRoom({ -1.0, -2.0, 0.0 }, { 1.0, 2.0, 1.0 });
        stage.addBox("sheet", { { -1.0, -0.01, 0.0 }, { 1.0, 0.01, 1.0 }, kTop | kBottom | kEast | kNorth | kWest });
        stage.place("walkplayer", room, { 0.0, start, 0.12 });
        stage.place("sheet", room, { 0.0, 0.0, 0.0 });
        stage.place("shield", room, { 0.0, -start, 0.1 });
        return stage.audit().reach.pickupsNotReached.empty();
    };
    check(!passes("front", -1.0), "one-sided sheet: stops the player from its front");
    check(passes("back", 1.0), "one-sided sheet: lets them through from behind");

    const auto roundPost = [](const std::string& name, const std::string& collide)
    {
        Stage stage(name);
        const auto room = stage.addRoom({ -2.0, -0.45, 0.0 }, { 2.0, 0.45, 1.0 });
        stage.addBox("post", { { -0.05, -0.05, 0.0 }, { 0.05, 0.05, 0.8 } },
            { { "collide", collide }, { "size", "0.5" } });
        stage.place("walkplayer", room, { -1.5, 0.0, 0.12 });
        stage.place("post", room, { 0.0, 0.0, 0.3 });
        stage.place("shield", room, { 1.5, 0.0, 0.1 });
        return stage.audit().reach.pickupsNotReached.empty();
    };
    check(!roundPost("ball", "1"), "round collision: as wide as the Thing's size");
    check(roundPost("air", "0"), "no collision: the player walks past");
}

void testSteepFace()
{
    // Halfway over a gap too wide to jump leans a slab. Nobody can rest on a face this steep.
    const auto crossed = [](const std::string& name, const double lean)
    {
        Stage stage(name);
        const auto room = stage.addRoom({ -2.0, -1.0, 0.0 }, { 3.6, 1.0, 3.0 });
        stage.addBox("block", { { -1.0, -1.0, 0.0 }, { 1.0, 1.0, 1.0 } });
        stage.addBox("slab", { { -0.2, -1.0, -0.4 }, { 0.2, 1.0, 0.4 }, kTop });
        stage.place("walkplayer", room, { -1.0, 0.0, 1.12 });
        stage.place("block", room, { -1.0, 0.0, 0.0 });
        stage.place("block", room, { 2.6, 0.0, 0.0 });
        const auto slab = stage.place("slab", room, { 0.8, 0.0, 0.55 });
        stage.level.things[static_cast<std::size_t>(slab)].rol = lean;
        stage.place("shield", room, { 2.6, 0.0, 1.1 });
        return stage.audit().reach.pickupsNotReached.empty();
    };
    check(!crossed("steep", 8.0) && !crossed("steepother", -8.0), "steep face: no place to rest");
    check(crossed("gentle", 60.0) || crossed("gentleother", -60.0), "gentle face: a stepping stone");
}

void testJumpAcrossAGap()
{
    const auto crossed = [](const std::string& name, const double width)
    {
        // Two blocks over a floor too there down to climb back from.
        Stage stage(name);
        const auto room = stage.addRoom({ -2.0, -1.0, 0.0 }, { 2.0 + width, 1.0, 3.0 });
        stage.addBox("block", { { -1.0, -1.0, 0.0 }, { 1.0, 1.0, 1.0 } });
        stage.place("walkplayer", room, { -1.0, 0.0, 1.12 });
        stage.place("block", room, { -1.0, 0.0, 0.0 });
        stage.place("block", room, { 1.0 + width, 0.0, 0.0 });
        stage.place("shield", room, { 1.0 + width, 0.0, 1.1 });
        return stage.audit().reach.pickupsNotReached.empty();
    };
    check(crossed("gap", 0.6), "gap: a running jump clears 0.6");
    check(!crossed("chasm", 1.6), "gap: 1.6 is too wide");
}

void testLift()
{
    const auto run = [](const std::string& name, const Fields& frames)
    {
        Stage stage(name);
        const auto room = stage.addRoom({ -2.0, -1.0, 0.0 }, { 2.0, 1.0, 2.0 });
        stage.addBox("ledge", { { -0.5, -1.0, 0.0 }, { 0.5, 1.0, 1.0 } });
        stage.addBox("lift", { { -0.2, -0.2, -0.05 }, { 0.2, 0.2, 0.0 } }, { { "move", "path" } });
        stage.place("walkplayer", room, { -1.5, 0.0, 0.12 });
        stage.place("ledge", room, { 1.0, 0.0, 0.0 });
        stage.place("lift", room, { 0.25, 0.0, 0.05 }, frames);
        stage.place("shield", room, { 1.0, 0.0, 1.1 });
        return stage.audit();
    };
    const auto moving = run("lift",
        { { "numframes", "2" }, { "frame", "(0.25/0/0.05:0/0/0)" }, { "frame", "(0.25/0/1:0/0/0)" } });
    check(moving.reach.pickupsNotReached.empty() && moving.reach.liftsRidden == std::vector<std::int32_t>{ 2 },
        "lift: carries the player to the high ledge");
    check(moving.walkThrough.empty(), "lift: a moving platform is not a wall to walk through");
    const auto still = run("platform", {});
    check(still.reach.pickupsNotReached.size() == 1u && still.reach.liftsRidden.empty(),
        "platform without frames: stays where it is");
}

void testLiftsAndWalls()
{
    // The platform slides on into the next room. The wall between keeps its rider here.
    Stage drawer("drawer");
    const auto room = drawer.addRoom({ -2.0, -1.0, 0.0 }, { 2.0, 1.0, 1.0 });
    const auto vault = drawer.addRoom({ 2.5, -1.0, 0.0 }, { 4.5, 1.0, 1.0 });
    drawer.addBox("plate", { { -0.5, -0.5, -0.05 }, { 0.5, 0.5, 0.0 } }, { { "move", "path" } });
    drawer.place("walkplayer", room, { -1.5, 0.0, 0.12 });
    drawer.place("plate", room, { 1.0, 0.0, 0.05 },
        { { "numframes", "2" }, { "frame", "(1/0/0.05:0/0/0)" }, { "frame", "(3.5/0/0.05:0/0/0)" } });
    const auto locked = drawer.place("shield", vault, { 3.5, 0.0, 0.1 });
    const auto report = drawer.audit();
    check(report.reach.roomsReached == 1u
            && report.reach.pickupsNotReached == std::vector<std::int32_t>{ locked },
        "sliding platform: does not carry the player through a wall");

    // A wall stands across the platform, so only one half of it is ridden.
    const auto rode = [](const std::string& name, const bool divided, const double step)
    {
        Stage stage(name);
        const auto hall = stage.addRoom({ -2.0, -1.0, 0.0 }, { 2.0, 1.0, 2.0 });
        stage.addBox("plate", { { -1.0, -0.5, -0.05 }, { 1.0, 0.5, 0.0 } }, { { "move", "path" } });
        stage.addBox("ledge", { { -0.5, -1.0, 0.0 }, { 0.5, 1.0, 1.0 } });
        stage.addBox("wall", { { -0.05, -1.0, 0.0 }, { 0.05, 1.0, 2.0 } });
        stage.place("walkplayer", hall, { -1.5, 0.0, 0.12 });
        stage.place("plate", hall, { 0.0, 0.0, 0.05 },
            { { "numframes", "2" }, { "frame", "(0/0/0.05:0/0/0)" }, { "frame", "(0/0/1:0/0/0)" } });
        stage.place("ledge", hall, { 1.5, 0.0, 0.0 });
        stage.place("shield", hall, { 1.5, 0.0, 1.1 });
        if ( divided )
        {
            stage.place("wall", hall, { 0.0, 0.0, 0.0 });
        }
        sed::level::PlayerViewOptions options{};
        options.step = step;
        return stage.audit(options).reach.pickupsNotReached.empty();
    };
    for ( const double step : { 0.075, 0.24 } )
    {
        check(rode("wholeplate", false, step), "wide platform: the player walks across it to the ledge");
        check(!rode("dividedplate", true, step), "divided platform: the far half is out of reach");
    }
}

void testShallowRoom()
{
    // The floor lies so close under the opening that the body's middle stays above it.
    Stage stage("shallow");
    const auto air = stage.addRoom({ -1.0, -1.0, 0.0 }, { 1.0, 1.0, 1.0 });
    const auto film = stage.addRoom({ -1.0, -1.0, -0.05 }, { 1.0, 1.0, 0.0 });
    stage.join(air, film);
    stage.place("walkplayer", air, { 0.5, 0.0, 0.12 });
    const auto report = stage.audit();
    check(report.reach.places > 300u && report.reach.roomsWithFloor == 1u && report.reach.roomsReached == 1u,
        "shallow room: the player walks all over its floor");
}

void testSwimming()
{
    const auto reached = [](const std::string& name, const std::int32_t poolFlags)
    {
        Stage stage(name);
        const auto air = stage.addRoom({ -1.0, -1.0, 0.0 }, { 1.0, 1.0, 1.5 });
        const auto pool = stage.addRoom({ -1.0, -1.0, -1.0 }, { 1.0, 1.0, 0.0 });
        stage.join(air, pool);
        stage.level.sectors[static_cast<std::size_t>(pool)].flags |= poolFlags;
        stage.addBox("quay", { { -0.3, -1.0, -0.2 }, { 0.3, 1.0, 0.15 } });
        stage.place("walkplayer", air, { -0.5, 0.0, 0.3 });
        stage.place("quay", air, { 0.7, 0.0, 0.0 });
        stage.place("shield", air, { 0.7, 0.0, 0.25 });
        return stage.audit().reach.pickupsNotReached.empty();
    };
    check(reached("pool", sed::SECF_Underwater), "pool: the player swims up and climbs out");
    check(!reached("pit", 0), "dry pit: the player cannot get out");
}

void testStoredLightLostWithDistance()
{
    const auto run = [](const std::string& name, const float light, const Fields& changes, const double distance)
    {
        Stage stage(name);
        const auto room = stage.addRoom({ -3.0, -1.0, 0.0 }, { 3.0, 1.0, 1.0 });
        stage.level.header.gouraudDistance = distance;
        stage.addBox("pier", { { -0.1, -0.1, 0.0 }, { 0.1, 0.1, 0.8 }, 0u, 0u, light }, changes);
        stage.place("walkplayer", room, { -2.5, 0.0, 0.12 });
        stage.place("pier", room, { 2.5, 0.0, 0.0 });
        return stage.audit();
    };
    const auto lost = run("flat", 0.8f, {}, 2.0);
    check(lost.gouraudDistance == 2.0 && lost.flatLit.size() == 1u, "stored light: lost beyond 2 JKU");
    if ( !lost.flatLit.empty() )
    {
        const auto& row = lost.flatLit.front();
        check(row.thing == 1 && row.model == "pier.3do" && row.distance >= 2.0 && row.eye.x < 1.0,
            "stored light: says where it is seen from");
    }
    check(run("keep", 0.8f, { { "thingflags", "0x4000040" } }, 2.0).flatLit.empty(),
        "stored light: flag 0x4000000 keeps it");
    check(run("levelgeo", 0.8f, { { "thingflags", "0x48" } }, 2.0).flatLit.empty(),
        "stored light: level geometry keeps it");
    check(run("near", 0.8f, {}, 10.0).flatLit.empty(), "stored light: nobody gets that far away");
    check(run("dark", 0.0f, {}, 2.0).flatLit.empty(), "stored light: a model without any has none to lose");
}

void testOriginalMotsLight()
{
    const auto run = [](const std::string& name, const sed::ProjectType kind)
    {
        Stage stage(name, kind);
        const auto room = stage.addRoom({ -2.0, -2.0, 0.0 }, { 2.0, 2.0, 1.0 });
        const BoxShape box{ { -0.2, -0.2, 0.0 }, { 0.2, 0.2, 0.5 }, 0u, 0u, 0.5f };
        stage.addBox("arch", box, { { "thingflags", "0x48" } });
        stage.addBox("plain", box, { { "thingflags", "0x4000040" } });
        stage.place("walkplayer", room, { -1.5, -1.5, 0.12 });
        stage.place("arch", room, { 1.0, 0.0, 0.0 });
        stage.place("plain", room, { -1.0, 0.0, 0.0 });
        stage.level.things[1].archLightingIndex = 0;
        return stage.audit().motsLight;
    };
    const std::vector<std::int32_t> arch{ 1 };
    const auto mots = run("motslight", sed::ProjectType::MOTS);
    check(mots.archRecords == arch, "original MotS: never shows the ARCH record");
    check(mots.doubleLit == arch, "original MotS: adds the stored light twice");
    check(mots.noDepthTest == arch, "original MotS: draws it without a depth test in software");
    const auto jk = run("jklight", sed::ProjectType::JKDF2);
    check(jk.archRecords.empty() && jk.doubleLit.empty() && jk.noDepthTest.empty(),
        "Jedi Knight level: no notes about the original MotS");
}

void testUnrelatedRoomInTheSameSpace()
{
    Stage stage("overlap");
    const auto room = stage.addRoom({ -2.0, -2.0, 0.0 }, { 2.0, 2.0, 1.0 });
    const auto other = stage.addRoom({ 0.5, -2.0, 0.0 }, { 1.5, 2.0, 1.0 });
    stage.addBox("crate", { { -0.3, -0.3, 0.0 }, { 0.3, 0.3, 0.5 }, kNorth });
    stage.place("walkplayer", room, { -1.5, -1.5, 0.12 });
    stage.place("crate", other, { 1.0, 0.0, 0.0 });
    const auto here = stage.place("shield", room, { 1.8, 0.0, 0.1 });
    const auto there = stage.place("shield", other, { 1.0, 1.5, 0.1 });
    const auto report = stage.audit();
    check(report.gaps.empty(), "unrelated room: its models are not seen from here");
    check(!contains(report.reach.pickupsNotReached, here), "unrelated room: its walls do not stop the player");
    check(contains(report.reach.pickupsNotReached, there), "unrelated room: its own pickup is out of reach");
    check(report.reach.roomsWithFloor == 2u && report.reach.roomsReached == 1u,
        "unrelated room: counted as not reached");
}

void testStartsAndSkippedThings()
{
    Stage stage("starts");
    const auto room = stage.addRoom({ -1.0, -1.0, 0.0 }, { 1.0, 1.0, 1.0 });
    const auto island = stage.addRoom({ 5.0, -1.0, 0.0 }, { 7.0, 1.0, 1.0 });
    stage.addTemplate("exit", { { "type", "ghost" } });
    stage.addTemplate("lost", { { "type", "cog" }, { "model3d", "gone.3do" } });
    stage.addTemplate("vague", { { "model3d", "gone.3do" } });
    stage.place("walkplayer", room, { 0.0, 0.0, 0.12 });
    const auto stray = stage.place("walkplayer", room, { 40.0, 0.0, 0.12 });
    const auto exit = stage.place("exit", island, { 6.0, 0.0, 0.12 });
    const auto item = stage.place("shield", island, { 6.5, 0.0, 0.1 });
    const auto lost = stage.place("lost", room, { 0.5, 0.0, 0.0 });
    const auto unknown = stage.place("nosuch", room, { -0.5, 0.0, 0.0 });
    const auto vague = stage.place("vague", room, { -0.5, 0.5, 0.0 });

    const auto report = stage.audit();
    check(report.reach.startsWithoutFloor == std::vector<std::int32_t>{ stray }, "starts: the stray start is named");
    check(contains(report.reach.pickupsNotReached, item), "teleporter: its far side is not reached by walking");
    const auto skipped = [&](const std::int32_t thing, const std::string& reason, const std::string& name)
    {
        return std::any_of(report.skipped.begin(), report.skipped.end(), [&](const auto& row)
            { return row.thing == thing && row.reason == reason && row.name == name; });
    };
    check(skipped(lost, "modelMissing", "gone.3do"), "skipped: a missing model is named");
    check(skipped(unknown, "templateMissing", "nosuch"), "skipped: a missing template is named");
    check(skipped(vague, "typeMissing", "vague"), "skipped: a template without a type is named");
    check(report.skipped.size() == 3u, "skipped: nothing else is");

    sed::level::PlayerViewOptions options{};
    options.alsoFrom = { exit };
    check(!contains(stage.audit(options).reach.pickupsNotReached, item), "teleporter: starting from its exit helps");

    Stage empty("empty");
    empty.addRoom({ -1.0, -1.0, 0.0 }, { 1.0, 1.0, 1.0 });
    check(empty.audit().reach.places == 0u, "no start: nothing is claimed to be reached");
}

void testThingsLeftOutOfTheGame()
{
    const auto run = [](const std::string& name, const int starts, const std::string& flags)
    {
        Stage stage(name);
        const auto room = stage.addRoom({ -2.0, -2.0, 0.0 }, { 2.0, 2.0, 1.0 });
        stage.addBox("crate", { { -0.3, -0.3, 0.0 }, { 0.3, 0.3, 0.5 }, kNorth }, { { "thingflags", flags } });
        for ( int start = 0; start < starts; ++start )
        {
            stage.place("walkplayer", room, { -1.5 + start, -1.5, 0.12 });
        }
        stage.place("crate", room, { 0.0, 0.0, 0.0 });
        return !stage.audit().gaps.empty();
    };
    check(run("multiplayer", 2, "0x10040") && !run("nomulti", 2, "0x8040"),
        "several starts: a multiplayer level leaves out flag 0x8000");
    check(run("singleplayer", 1, "0x8040") && !run("nosingle", 1, "0x10040"),
        "one start: a single-player level leaves out flag 0x10000");
    check(!run("disabled", 1, "0x80040"), "flag 0x80000: the crate is switched off");
    check(!run("invisible", 1, "0x50"), "flag 0x10: an invisible crate has nothing to see through");

    Stage draft("draft");
    const auto room = draft.addRoom({ -2.0, -2.0, 0.0 }, { 2.0, 2.0, 1.0 });
    draft.addBox("crate", { { -0.3, -0.3, 0.0 }, { 0.3, 0.3, 0.5 }, kNorth });
    draft.place("walkplayer", room, { -1.5, -1.5, 0.12 });
    const auto crate = draft.place("crate", room, { 0.0, 0.0, 0.0 });
    draft.level.things[static_cast<std::size_t>(crate)].editorFlags |= sed::EF_DoNotExport;
    check(noFindings(draft.audit()), "Do Not Export: the crate never gets into the game");
}

void testBudgetAndDamagedInput()
{
    Stage stage("budget");
    const auto room = stage.addRoom({ -2.0, -2.0, 0.0 }, { 2.0, 2.0, 1.0 });
    stage.place("walkplayer", room, { 0.0, 0.0, 0.12 });
    sed::level::PlayerViewOptions options{};
    options.maxPlaces = 400;
    options.step = 0.1;
    const auto cut = stage.audit(options);
    check(cut.reach.stoppedEarly && cut.reach.step == 0.1 && cut.reach.places < 420u,
        "budget: a search that is too fine for it says so");
    options.step = 0.0;
    const auto automatic = stage.audit(options);
    check(!automatic.reach.stoppedEarly && automatic.reach.step > 0.1 && automatic.reach.places > 200u,
        "budget: the automatic step is as fine as it allows");

    // Nothing here may crash or claim to have been reached.
    Stage damaged("damaged");
    const auto fine = damaged.addRoom({ -1.0, -1.0, 0.0 }, { 1.0, 1.0, 1.0 });
    const auto broken = damaged.addRoom({ 5.0, -1.0, 0.0 }, { 7.0, 1.0, 1.0 });
    damaged.level.sectors[static_cast<std::size_t>(broken)].vertices.front().x = 1.0e30;
    damaged.level.sectors[static_cast<std::size_t>(broken)].surfaces.back().vertices.front() = 999;
    damaged.addBox("crate", { { -0.2, -0.2, 0.0 }, { 0.2, 0.2, 0.4 } });
    damaged.addBox("lift", { { -0.2, -0.2, -0.05 }, { 0.2, 0.2, 0.0 } }, { { "move", "path" } });
    damaged.place("walkplayer", fine, { -0.5, -0.5, 0.12 });
    damaged.place("walkplayer", 77, { 1.0e30, 0.0, 0.0 });
    damaged.place("crate", 77, { 0.0, 0.0, 0.0 });
    damaged.place("crate", fine, { 1.0e30, -1.0e30, 0.0 });
    damaged.place("lift", fine, { 0.0, 0.0, 0.05 },
        { { "numframes", "2" }, { "frame", "(0/0/0.05:0/0/0)" }, { "frame", "(1e30/0/-1e30:0/0/0)" } });
    damaged.place("shield", fine, { -1.0e30, 1.0e30, 0.1 });
    options = {};
    options.step = 1.0e-9;
    options.climb = 1.0e9;
    options.alsoFrom = { -1, 999 };
    const auto survived = damaged.audit(options);
    check(survived.reach.startsWithoutFloor == std::vector<std::int32_t>{ 1 } && survived.reach.step >= 0.02
            && survived.reach.liftsRidden.empty(),
        "damaged input: what makes no sense is left out");
}

void testTemplateLibrary()
{
    Stage stage("library");
    const auto room = stage.addRoom({ -2.0, -2.0, 0.0 }, { 2.0, 2.0, 1.0 });
    stage.addBox("crate", { { -0.3, -0.3, 0.0 }, { 0.3, 0.3, 0.5 }, kNorth });
    stage.place("walkplayer", room, { -1.5, -1.5, 0.12 });
    const auto crate = stage.place("crate", room, { 0.0, 0.0, 0.0 });

    // The crate's template leaves the level for the project's library, as a child of another one.
    sed::assets::Templates library;
    auto base = stage.level.templates.back();
    stage.level.templates.pop_back();
    base.name = "_scenery";
    library.addOrUpdate(base);
    sed::ThingTemplate child{};
    child.name = "Crate";
    child.parent = "_Scenery";
    library.addOrUpdate(child);
    sed::level::PlayerViewOptions options{};
    options.templates = &library;
    check(!stage.audit(options).gaps.empty(), "library: a level without templates of its own uses the project's");
    const auto without = stage.audit();
    check(without.skipped.size() == 1u && without.skipped.front().thing == crate,
        "library: without it the Thing is skipped");

    // A template in the level wins over the library's, value by value.
    stage.addTemplate("crate", { { "thingflags", "0x80040" } });
    check(stage.audit(options).gaps.empty(), "library: the level's own flags hide the crate");
}

} // namespace

int main()
{
    testPlainRoomIsClean();
    testOpenModelIsSeenThrough();
    testGapSeenFromAJump();
    testViewNeedsRoomForThePlayer();
    testLongFaceSeenFromItsEnd();
    testInsideAHollowModel();
    testInsideANarrowModel();
    testCoveredBacksAreNotInside();
    testInsideAMovingModel();
    testThinTrim();
    testGapSeenThroughAWindow();
    testHiddenDoorwayPanel();
    testPaintedOpening();
    testWaterIsNoWall();
    testGrille();
    testFileNamesStayInsideTheResources();
    testOverlappingPickups();
    testLedges();
    testCollision();
    testSteepFace();
    testJumpAcrossAGap();
    testLift();
    testLiftsAndWalls();
    testShallowRoom();
    testSwimming();
    testStoredLightLostWithDistance();
    testOriginalMotsLight();
    testUnrelatedRoomInTheSameSpace();
    testStartsAndSkippedThings();
    testThingsLeftOutOfTheGame();
    testBudgetAndDamagedInput();
    testTemplateLibrary();
    if ( g_failures != 0 )
    {
        std::cerr << g_failures << " player view audit check(s) failed\n";
        return 1;
    }
    std::cout << "player view audit tests passed\n";
    return 0;
}
