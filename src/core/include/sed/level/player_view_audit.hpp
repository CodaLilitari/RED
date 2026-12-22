#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "sed/assets/resource_locator.hpp"
#include "sed/assets/tpl.hpp"
#include "sed/level.hpp"

namespace sed::level
{

/**
 * Settings for auditPlayerView(). Lengths are Jedi Knight units (JKU).
 *
 * The defaults describe the stock walkplayer: ky.3do stands 0.120 above the
 * floor, eyeoffset adds 0.037, and jumpspeed 1.5 rises 0.28 under gravity 4.
 */
struct PlayerViewOptions
{
    const assets::Templates* templates{ nullptr };
    /** 3DO models and MAT textures. Without them only the rooms are checked. */
    const assets::ResourceLocator* resources{ nullptr };
    /** Distance between the places tried, from 0.02 to 1; 0 picks the finest that fits `maxPlaces`. */
    double step{ 0.0 };
    std::size_t maxPlaces{ 500'000 };
    /** Highest ledge the player gets onto, up to 8. Raise it to allow for Force Jump. */
    double climb{ 0.30 };
    double eyeHeight{ 0.157 };
    double jumpRise{ 0.28 };
    /** Things to start from besides player starts, such as a teleporter's exit. */
    std::vector<std::int32_t> alsoFrom{};
    /** A gap counts when the game draws nothing for this far behind it. */
    double gapDepth{ 0.12 };
    /** Gaps that look narrower than this from everywhere are left out. */
    double gapDegrees{ 1.0 };
    /** Pickups closer together than this lie on the same spot. The original maps keep 0.05. */
    double pickupSpacing{ 0.04 };
};

/** Where the check got to. It says nothing about rooms it did not reach. */
struct PlayerViewReach
{
    double step{};
    std::size_t places{};
    std::size_t eyes{};
    /** Rooms with a floor to stand on, and how many of them a player gets to. */
    std::size_t roomsWithFloor{};
    std::size_t roomsReached{};
    std::vector<std::int32_t> startsWithoutFloor{};
    std::vector<std::int32_t> liftsRidden{};
    std::vector<std::int32_t> pickupsNotReached{};
    /** `maxPlaces` ran out, so more of the level can be reached. */
    bool stoppedEarly{ false };
};

/**
 * One model face a player can see from behind. The game does not draw a
 * one-sided face from there, so the player looks through the model.
 */
struct PlayerViewGap
{
    std::int32_t thing{ -1 };
    std::string model{};
    /** Mesh and face ordinals in the 3DO's nearest geoset. */
    std::int32_t mesh{ -1 };
    std::int32_t face{ -1 };
    std::string material{};
    /** Width of the face as an angle at `eye`, the best view found. */
    double degrees{};
    double distance{};
    TVector eye{};
    TVector target{};
    std::size_t views{};
    std::size_t viewsTried{};
};

struct PlayerViewGapModel
{
    std::string model{};
    std::vector<std::int32_t> things{};
    /** Distinct mesh/face pairs, however many Things repeat them. */
    std::size_t faces{};
    double degrees{};
};

/**
 * A hollow model a player can get inside, for example by diving under its
 * edge. From there they look out through most of its sides, so its faces are
 * counted here and not one by one as gaps.
 */
struct PlayerViewInside
{
    std::int32_t thing{ -1 };
    std::string model{};
    /** Points of view inside it, out of `PlayerViewReach::eyes` and these. */
    std::size_t eyes{};
    TVector eye{};
};

/**
 * Something that looks solid and is not: an opaque model that covers a walking
 * player from waist to eye and lets them through to the far side, or an
 * opaque texture on an opening between rooms.
 */
struct PlayerViewWalkThrough
{
    std::int32_t thing{ -1 };
    std::string model{};
    std::int32_t mesh{ -1 };
    std::int32_t face{ -1 };
    /** Set for a room surface; `thing` is then -1. */
    std::optional<SurfaceRef> surface{};
    std::string material{};
    std::size_t crossings{};
    TVector from{};
    TVector to{};
};

struct PlayerViewPickupPair
{
    std::int32_t first{ -1 };
    std::int32_t second{ -1 };
    double distance{};
};

/**
 * A model whose stored vertex light is dropped at a distance a player sees it
 * from. Beyond the header's Gouraud distance the game lights a Thing flat
 * from its room unless `thingflags` holds 0x4000000 or 0x8.
 */
struct PlayerViewFlatLight
{
    std::int32_t thing{ -1 };
    std::string model{};
    double distance{};
    TVector eye{};
};

/** MotS only: Things whose light looks different in the original game. */
struct PlayerViewMotsLight
{
    /** Hold an ARCHLIGHTING record. The original game never shows it. */
    std::vector<std::int32_t> archRecords{};
    /** Flag 0x8 with stored model light, which 3D acceleration adds twice. */
    std::vector<std::int32_t> doubleLit{};
    /** Flag 0x8. Without 3D acceleration they have no depth test, so rooms drawn later can cover them. */
    std::vector<std::int32_t> noDepthTest{};
};

struct PlayerViewSkipped
{
    std::int32_t thing{ -1 };
    /** "templateMissing", "typeMissing", "modelMissing", "modelUnreadable", "roomInvalid" or "tooLarge". */
    std::string reason{};
    std::string name{};
};

struct PlayerViewReport
{
    PlayerViewReach reach{};
    /** Widest first. */
    std::vector<PlayerViewGap> gaps{};
    std::vector<PlayerViewGapModel> gapModels{};
    std::vector<PlayerViewInside> inside{};
    std::vector<PlayerViewWalkThrough> walkThrough{};
    std::vector<PlayerViewPickupPair> overlappingPickups{};
    std::vector<PlayerViewFlatLight> flatLit{};
    double gouraudDistance{};
    PlayerViewMotsLight motsLight{};
    std::vector<PlayerViewSkipped> skipped{};
};

/**
 * Checks a JK or MotS level from the places a player can stand.
 *
 * Validation reads rooms and models one at a time. This check first works out
 * where a player gets to from the starts by walking, jumping, falling,
 * swimming and riding lifts, then looks and walks from there. It reads the
 * stored level: COG scripts, moving Things in motion, Force powers and lower
 * model detail levels are outside it. Read-only and deterministic.
 */
[[nodiscard]] PlayerViewReport auditPlayerView(const Level& level, const PlayerViewOptions& options = {});

} // namespace sed::level
