# Building a track that swoops can ride

RED's swoop (`swp_ride`, `swp_aux`, `swp_ram`) is a COG that carries a player. The player's own body never touches the
road the way a walking player does: the scripts look at the level's faces themselves, find the ground and the walls,
and set the rider's speed. A level that is fine on foot can therefore be impossible to ride. `red-agent ride-audit`
checks everything on this page that can be read from a level file.

The rules come from the scripts in RED's [COG template library](../../cog_templates.md) and from the OpenJKDF2 source.
The sizes in the text are those of RED's bikes. Eight existing tracks were checked with these rules, and most of the
faults named here turned up in at least one of them.

## The rider

- The scripts accept a rider whose template has gravity, surface thrust and ground hugging (`physflags` with `0x43`)
  and who neither flies nor swims (without `0x2080`). JK's own `walkplayer` qualifies. Some multiplayer templates from
  other levels lack `0x40`. On such a level nobody can get on a bike, and nothing says why.
- A bike must stand inside the room its Thing record names. A bike outside its room cannot be used.
- Leave 0.49 free in front of a parked bike and 0.13 on each side. The nose is long.
- Bike and rider must be level: the scripts take a rider only when his middle is no more than 0.04 above or below the
  bike's. A standing player's middle is 0.12 above the ground, so park a bike 0.08 to 0.16 above it. Again nothing says
  why when it does not work. On ground steeper than about 1 in 12 a bike can only be mounted from the side.

## The ground

- The scripts take a face for ground when its normal's Z is above 0.25, which is a slope of about 75 degrees.
  Anything steeper is a wall.
- They find ground by the collision flag (`0x4`), not by the floor flag. A face that has collision but lacks the
  floor flag (`0x1`) carries the bike on the level and downhill, and stops it uphill. A walking player finds no footing.
  Give road faces both flags.
- The bike follows steps of up to 0.20. A higher ledge stops it like a wall.
- Water counts as ground. The bike hovers over it and does not go in. The sea bed needs collision all the same: a
  rider who gets off can swim, and leaves the level through a face without it.
- The bike looks at the room it is in and at no more than fifteen others within reach of its nose. If a road is cut
  into very short rooms, the list fills up before it reaches the wall ahead. Rooms of half a unit and longer keep it
  short.

## Openings

- The collision flag decides here too. The engine lets a player walk through any adjoin with the Move flag. The swoop
  takes every face with `0x4` for solid, adjoined or not. Clear `0x4` on both sides of every opening on the track.
- A face with neither an adjoin nor `0x4` is worse than an open edge. A player who touches it leaves the level. The
  scripts also ask the engine for the far side of such a face, and there is none, which can crash the game.
- Sides that should look open but not let anyone out are [outdoor windows](outdoor_windows.md).

## Gaps and jumps

RED's library swoop holds a height above the ground instead of falling freely. Over a gap it sinks quickly, so it only
crosses short gaps with a lower far side. Modified scripts with a free-flight state jump much further. `ride-audit`
reports a gap as `jump`, with its length and the height of the landing, and leaves the verdict to a test in the game.

## Templates

OpenJKDF2 leaves out a Thing whose template it does not know. The original game does not check. A checkpoint made
with the template `ghost` therefore exists only on levels that define `ghost`, because the game's own static templates
do not include it. Define a marker template in the level.

## A road that rides well

- **Keep the cross-sections upright.** If the walls stay vertical through a climb, each wall is one flat face. Tilted
  sections twist every face, and each twisted face becomes two triangles.
- **Bank by shearing.** Raise one edge of the floor and lower the other, and leave the walls vertical.
- **Cut by bend, not by length.** A new room every 7 or 8 degrees of turn looks smooth. On a straight, rooms can be
  four units long.
- **Leave width.** The bike is 0.26 wide. Two riders side by side at speed need about 1.5, and tight bends more.
- **Keep the lane straight in the texture.** Measure texture coordinates across the road from its centre line, not
  along the inner edge, or lane markings drift in bends.
- **Give 0.35 of height as a minimum** and more than one unit where the road crests, so that nobody's view is cut off.

## Building it in RED

1. **Outdoors.** `addOutdoorSector` makes the room with the sky, unless the track is all indoors. A level from
   `red-agent new` names a placeholder texture and colormap. `renameMaterial` and `renameColormap` put real ones there. The
   game does not load a level whose colormap is missing.
2. **Road.** `buildRoad` makes the rooms ([all fields](../../agent_workflow.md#roads)). It follows the advice above by
   itself, and its `things` set down lamps, gates, bikes and markers by their distance along the road.
3. **Look.** Scenery stands in the outdoor room, signs and lamps in the road's own rooms. A model with Thing flag `0x8` is
   drawn only while its own room is in view, so nothing that belongs to a tunnel may stand in the outdoor room around it.
4. **Bikes and race.** `swoopAssistant` and `raceAssistant` place the scripts and wire them
   ([an example](../../agent_workflow.md#swoops-and-races)). Gates, plates and boxes on the grid are markers with a place and
   a heading. The [COG template library](../../cog_templates.md) has the scripts and templates.
5. **Check.** `ride-audit` with the road's `sectors` as its route, then `validate`, then a lap in the game.

## What a level file cannot tell

Lap counting, speeds, the width riders really need at speed, collisions with the faces of models on the road, and other
riders all need a test in the game.
