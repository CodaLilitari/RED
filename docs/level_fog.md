# Level fog

The OpenJKDF2-MotS-Fixes engine can draw distance fog in a Jedi Knight or Mysteries of the Sith level: haze in a
canyon, murk under water, a clear room inside a misty cave system. The fog is not in the level. It is in a JSON file
beside it, `misc\fog.json`, that names the level by its JKL file name.

The engine says nothing about what it cannot use. A field spelt in the wrong capitals is skipped. A sector key it
cannot read is dropped with its fog. One comma too many and the whole file is ignored, and the level plays clear.
RED has three commands for this file:

- `fog-profile` (`sed_fog_profile`) writes a level's fog from a request and refuses what the engine would clamp, drop
  or read differently.
- `fog-check` (`sed_fog_check`) reads an existing file by the engine's rules and reports what the game will do with
  it for one level.
- `fog-author` (`sed_fog_author`) makes a first version from one of five presets and answers what fog one place
  gets. `snapshot` draws a file's fog into its picture. Both are described with the
  [Modern Graphics tools](modern_graphics_authoring.md#1-per-level-depth-fog-miscfogjson-schemaversion-1).

```text
red-agent fog-profile level.jkl request.json
red-agent fog-profile level.jkl request.json <expected-output-sha256> fog.json
red-agent fog-check level.jkl fog.json [request.json]
red-agent schema fog-profile
red-agent schema fog-check
```

`fog-profile` and `fog-check` read the level and change nothing in it. Neither runs the game, so `runtimeVerified` is
always `false`.

## Which games show it

Only [OpenJKDF2-MotS-Fixes](https://github.com/CodaLilitari/OpenJKDF2-MotS-Fixes/blob/6bf09821405ba0f30299050fa941e84c86d78669/docs/level-fog.md),
in its accelerated renderers, and only for a player who has turned on **Enable Level Fog** in the engine's display
setup. The option is off by default and a level cannot turn it on. Retail Jedi Knight, retail Mysteries of the Sith
and JKWeb do not open the file, so the level must also look right without fog. Fog changes no level, savegame or
network data.

The commands accept Jedi Knight and MotS levels. The file is looked up by the level's file name in lower case with
its `.jkl` extension, so `Canyon.sed` and `jkl\CANYON.JKL` are both `canyon.jkl`. Pass `levelName` when the level
will ship under another name.

## Write a level's fog

```json
{
  "schemaVersion": 1,
  "fog": { "color": [176, 190, 214], "start": -1.5, "end": 40, "radial": false, "skyFogFactor": 0.35 },
  "underwater": { "color": [10, 60, 70], "start": -0.5, "end": 3 },
  "heightZones": [ { "maxZ": -4, "end": 12 } ],
  "sectorGroups": [
    { "layer": "caves", "end": 9 },
    { "sectors": [17, 18], "enabled": false }
  ],
  "skyMaterials": ["canyonsky.mat"],
  "excludeMaterials": ["hud_glass.mat"]
}
```

| Field | Meaning |
|---|---|
| `fog` | The level's own fog. Required; `{}` gives the engine's defaults. |
| `underwater` | Fields that replace the others while the camera is in a sector with the underwater flag. |
| `heightZones` | Fields that apply while the camera's Z is from `minZ` to `maxZ`, both included. One bound is enough. Zones apply in their order. |
| `sectorGroups` | Fields for some sectors, named by `sectors` (indices) or by `layer` (every sector on that editor layer). A sector may be in one group only. |
| `skyMaterials` | MAT file names that are drawn as sky: they take `skyFogFactor` instead of fog by distance. Sky surfaces of the level already do. Only the Classic [renderer](#renderers) reads the list. |
| `excludeMaterials` | MAT file names that fog never touches, such as a cockpit frame. Only the Classic renderer reads the list. |
| `mergeFrom`, `mergeFromSha256` | An existing `fog.json` to add this level to, and optionally the hash it must have. See [One file for an episode](#one-file-for-an-episode). |
| `levelName` | The JKL file name to write the fog under, when it is not the level file's own name. |
| `limit` | Rows in each list of the report, 1 to 1000. The default is 20. |

Each group of fields may hold:

| Field | Default | Range | Meaning |
|---|---|---|---|
| `enabled` | `true` | | `false` turns fog off here. |
| `mode` | `"linear"` | `"linear"`, `"exp2"`, `"off"` | Linear fog grows evenly from `start` to `end`. Exp2 fog thickens with `density` and has no `end`. |
| `color` | black | three numbers 0 to 255, or three from 0 to 1 | See the note below. |
| `start` | 2 | -10000 to 10000 | Distance in JKU where fog begins. Below zero there is already fog at the eye. |
| `end` | 24 | 0.001 to 10000 | Distance where linear fog is complete. Must be past `start`. |
| `density` | 0.05 | 0 to 10 | Exp2 only. |
| `maxOpacity` | 1 | 0 to 1 | The most of a surface's colour that fog replaces. |
| `skyFogFactor` | 0 | 0 to 1 | How much of the sky is replaced by the fog colour. The sky has no distance. |
| `emissiveAttenuation` | 0.75 | 0 to 1 | How much of a glowing surface's light full fog takes away. |
| `radial` | `true` | | `true` measures distance from the eye. `false` measures depth along the view: fog is then thinner toward the edges of the screen and shifts as the player turns. |
| `transitionSec` | 0.4 | 0 to 10 | Time to blend most of the way to this fog when the camera comes into it. 0 jumps. |

A colour with any number above 1 is read as 0 to 255. Otherwise it is read as 0 to 1. `[1, 1, 1]` is therefore
white, and `[1, 1, 2]` is almost black.

Without a hash and an output, `fog-profile` plans. The plan holds the file's `text`, its `outputSha256`, and the same
report that `fog-check` gives for it. Read it, then publish by repeating the request with that hash and a new `.json`
path. An existing file is never replaced, and a changed level or request gives another hash and publishes nothing.

A number outside its range, a field the command does not know and a value of the wrong type are usage errors
(`levelFogInvalidRequest`). A request is refused, with nothing written, when the engine would not show what it says:

| Code | Refused |
|---|---|
| `fogEndNotAfterStart` | Linear fog whose `end` is not past its `start`: a wall of fog. |
| `fogDensityZero` | Exp2 fog with a `density` of 0, which draws nothing. |
| `fogOverrideStaysOff` | Fields for a place in a level whose own fog is off, without `"enabled": true` and a mode to turn it on there. |
| `fogOverrideEmpty`, `fogSectorGroupEmpty` | A group, zone or `underwater` that changes nothing or names no sector. |
| `fogHeightZoneDropped`, `fogHeightZoneEmpty` | A height zone without a bound, or with `minZ` above `maxZ`. |
| `fogSectorMissing`, `fogSectorGroupsOverlap` | A sector the level does not have, or one in two groups. |
| `levelFogLayerMissing`, `levelFogLayerEmpty` | A layer the level does not have, or one without sectors. |
| `fogMaterialNotAFile`, `fogMaterialInBothLists` | A material that is not a MAT file name without a folder, or one in both lists. |
| `fogMergeSourceIgnored`, `fogLevelKeyRepeated`, `levelFogMergeSourceChanged` | See below. |

Sector groups are written as the fewest keys that cover them, such as `"3-4"` and `"9"`, with every sector under one
key. The order of keys therefore never matters in a file RED wrote.

### One file for an episode

The engine reads one `misc\fog.json` for every level. To add a level to a file that already has others, name that
file in `mergeFrom`. The level's entry is replaced where it stood or added after the last. The other levels and any
member RED does not know keep their order and their values as written, numbers included. Only the layout is redone.
The result is a new file. `mergeFromSha256` makes the request fail with `levelFogMergeSourceChanged` when the file
has changed since it was read.

A file the engine would ignore is not built on (`fogMergeSourceIgnored`), and neither is one that names this level
twice (`fogLevelKeyRepeated`). Run `fog-check` on it for the reason.

A merge plan reports on its own level. What is wrong with another level's fog shows when `fog-check` is run for
that level.

### Getting it into the game

Pack the file with the level as `misc\fog.json`. With `archive-create`, add the entry
`{"name": "misc/fog.json", "path": "fog.json", "sha256": "..."}`. A [package plan](package_authoring.md) carries it
from that archive when the request has `"extraResources": [{"name": "fog.json", "folder": "misc"}]`.

To try a file without packing it, put it in the game folder as `jkgm/fog.json`. The engine reads `misc\fog.json`
first, then every `jkgm/materials/<pack>/fog.json` in the order of the pack names, then `jkgm/fog.json`. A later file
replaces a level's whole entry and leaves the other levels alone. Restart the level to load a changed file.

## Check a file

```text
red-agent fog-check canyon.jkl fog.json check.json
```

```json
{
  "probes": [ { "sector": 12 }, { "position": [4.0, -2.5, 0.3] }, { "sector": 3, "z": -6, "underwater": true } ],
  "distances": [1, 4, 16, 64]
}
```

The request is optional. Without one, the file is checked for the level named after the level file.

| Part of the report | Meaning |
|---|---|
| `engine` | `readsTheFile` says whether the engine takes anything from the file at all. `levels` lists the levels it finds fog for, and `hasFogForThisLevel` says whether this one is among them. |
| `summary` | Counts of findings, of sectors that get fog, of different fogs, and of portals with different fog on their two sides. |
| `diagnostics` | The findings, errors first. `about` is `file` for what is wrong in the JSON and `level` for what does not fit this level. `path` and `line` say where. |
| `levelFog` | The level's own fog, before any sector, height or water changes it. |
| `fogs` | Each different fog with the sectors that get it, the commonest first. A sector is judged at the height of its middle. `sectorsWhereItChangesWithHeight` counts sectors that a height zone's bound runs through. |
| `portalSteps` | Portals with different fog on their two sides. See [Fog belongs to the camera](#fog-belongs-to-the-camera). |
| `probes` | For each place asked about: its sector, the fog there, and how much fog lies on a surface at each of `distances` (0 is none, 1 is all). `halfFogDistance` and `fullFogDistance` are the nearest distances at which fog reaches half and its full strength, or `null` when it never does. |

A probe names a `sector`, with `z` for a height other than its middle, or a `position` that is looked up in the
level. `underwater` asks for the fog with or without the water, whatever the sector's flag says. At most 64 probes
and 32 distances are answered.

When the file has no fog for the level, the report says so with `fogNoEntryForLevel`, and a request with probes is
refused with `levelFogNoEntry`.

### What the engine does with a file

These are the rules the check applies. They were taken from the engine's source and then compared with it by running
both over the same files. A level with a file from `fog-profile` was then run in the game. See the
[review](reviews/level_fog.md).

- **The file.** At most 4 MiB of strict JSON: no comments, no trailing commas, no single quotes. A byte order mark is
  accepted. Of a member written twice, the last counts. A number too large for a double refuses the whole file. The
  root must be an object. `schemaVersion` may be left out, but when it is there it must be the whole number 1: `1.0`
  and `"1"` are refused. `levels` must be an object with at least one usable entry.
- **Level names.** A name is put in lower case and loses its folder. It needs the `.jkl` extension to match. When two
  names are the same level, the one that comes later as text is kept.
- **Fields.** Names are exact, capitals included: `maxopacity` is not read. A field of the wrong type is skipped and
  its default or inherited value stays. A number outside its range is clamped. `mode` is `"linear"`, `"exp2"` or
  `"off"` in any capitals, also `"exp"`, `"none"`, or a whole number 0 to 2.
- **A level's own entry** has fog on unless it says `"enabled": false` or `"mode": "off"`. After that, fields for a
  sector, height or water only turn fog on with `"enabled": true`, and with a mode when the level's own mode is off.
- **Order.** The level's own fields, then height zones in their order, then sector runs such as `"4-9"`, then the one
  sector such as `"6"`, then `underwater`. Each step replaces only the fields it names.
- **Sector keys** are `"6"` or `"4-9"`: whole numbers from 0, the first not above the second. `"9-4"`, `"4-"`,
  `"4 - 9"` and `"four"` are dropped. Overlapping runs apply in the order of the keys as text, where `"10-20"` comes
  before `"4-9"`.
- **Height zones** need `minZ` or `maxZ`. One without either is dropped.
- **Materials** are compared by file name in lower case without a folder. The name needs its `.mat`. A material in
  both lists is left out of the fog.
- **Linear fog** is `(distance - start) / (end - start)`, held between 0 and `maxOpacity`. An `end` that is not past
  `start` is moved to just past it, which makes a wall.
- **Exp2 fog** is `1 - exp(-((distance - start) * density)^2)` beyond `start`, held under `maxOpacity`.
- **Sky** surfaces and sky materials get `skyFogFactor` whatever their distance and whatever `maxOpacity` says.
  Excluded materials get none.

### Renderers

Those rules are the engine's Classic OpenGL renderer, its default. Its modern world shader, which the Modern and
Ultra presets draw the world with, is given less
([source](https://github.com/CodaLilitari/OpenJKDF2-MotS-Fixes/blob/6bf09821405ba0f30299050fa941e84c86d78669/src/Platform/GL/gl_modern_pbr.c#L809-L820)).
It takes the mode, the colour, `start`, `end` and `density`. Whatever the file says, it fogs up to a `maxOpacity` of
1, measures distance from the eye, and fades glow fully.

It does not ask the two material lists either
([source](https://github.com/CodaLilitari/OpenJKDF2-MotS-Fixes/blob/6bf09821405ba0f30299050fa941e84c86d78669/src/Platform/GL/gl_modern_pbr.c#L1037)).
Its sky is what the level itself flags as sky, and takes a `skyFogFactor` of 0.35. A surface whose material is in
`skyMaterials` or `excludeMaterials` is fogged by its distance like any other.

It also blends in linear light
([source](https://github.com/CodaLilitari/OpenJKDF2-MotS-Fixes/blob/6bf09821405ba0f30299050fa941e84c86d78669/resource/shaders/modern_world_f.glsl#L563-L587)),
where the brighter of two colours counts for more. Under the same half fog, a white wall stays paler than in Classic.
The amounts in `probes` are the engine's blend factor, which is the share of the fog colour in the Classic picture
only.

The check adds the note `fogModernRendererDiffers` when a file sets `maxOpacity`, `skyFogFactor`, `radial` or
`emissiveAttenuation` to something else, or lists a material. How the Vulkan renderers use the file was not traced.

### Findings

Errors are things the engine drops or that leave the fog different from what is written. Warnings are applied, and
probably not as meant.

| Code | Severity | Meaning |
|---|---|---|
| `fogJsonInvalid`, `fogFileIgnored` | error | The engine ignores the whole file. |
| `fogNoEntryForLevel` | error | The file has no fog for this level. |
| `fogFieldMisspelled` | error | A field name the engine does not read, with the name it does. |
| `fogFieldMisplaced` | error | `underwater`, `heightZones`, `sectors` or a material list anywhere but on the level's own entry. |
| `fogFieldIgnored` | error | A value of the wrong type, or an entry that is not an object. |
| `fogSectorKeyDropped` | error | A sector key the engine cannot read. |
| `fogSectorRepeated`, `fogLevelKeyRepeated` | error | Two keys for one sector or one level. One of them is lost. |
| `fogSectorMissing` | error, warning | A key for sectors the level does not have. A run that only overshoots is a warning. |
| `fogHeightZoneDropped`, `fogHeightZoneEmpty` | error | A height zone that never applies. |
| `fogEndNotAfterStart`, `fogDensityZero` | error | A wall of fog, or none. |
| `fogOverrideStaysOff` | error | Fields that cannot turn fog on in a level whose own fog is off. |
| `fogMaterialNotAFile` | error | A material name that never matches. |
| `fogValueClamped`, `fogColorScale`, `fogColorExtra` | warning | A number or colour the engine reads differently. |
| `fogSectorKeySpelling`, `fogLevelKeyFolder`, `fogLevelKeyNotJkl`, `fogMaterialFolder`, `fogNameCutAtNul` | warning | A name the engine reads differently from how it is written. |
| `fogDuplicateKey`, `fogUnknownField`, `fogSchemaVersionMissing` | warning | A member written twice, one the engine does not read, or a file without its version. |
| `fogSectorRangesOverlap` | warning, note | Runs that share sectors. A warning when they set one field differently. |
| `fogMaterialInBothLists`, `fogOverrideEmpty`, `fogInvisible` | warning | Fog or fields that do nothing. |
| `fogHeightZoneOutsideLevel`, `fogUnderwaterUnused`, `fogSkyFactorUnused`, `fogNeverOn` | warning | Fields that never apply in this level. |
| `fogStepSnaps` | warning | Portals a player crosses into fog with a `transitionSec` of 0. |
| `fogUnderwaterUnset`, `fogSkyUnfogged`, `fogMaterialNotOnWorld`, `fogFieldUnusedByMode`, `fogModernRendererDiffers` | note | Worth a look. |

Members named `comment`, `comments`, `note`, `notes`, `description`, `name`, `title` or `author`, and members that
begin with `_`, `$`, `#` or `//`, are taken as remarks and not reported.

## Fog belongs to the camera

The engine has one fog for the whole picture: that of the sector the camera is in. It does not fog a room by the
room's own entry.

- A misty cave seen from a clear room is drawn clear. It turns misty when the camera enters it.
- A clear room seen from the mist is drawn in mist.

`portalSteps` therefore has two kinds of row. With `"playerCrosses": true` the fog changes as the player walks
through, over the `transitionSec` of the fog they walk into. `summary.portalsWhereFogChanges` counts these. With
`false` the portal is a window that is seen through and never passed, and the room beyond it is drawn with the wrong
fog for as long as it is in view. `summary.windowsBetweenDifferentFogs` counts those.

Each row gives the fog on both sides, `switchesFog` when one side has none, and how far the fog at 8 JKU
(`fogChange`) and the colour (`colorChange`) differ. Rows the player crosses come first. Among them, and among the
windows, portals where fog switches on or off come before the others, and then the largest change.

## Reading a result

- **No error is not a picture.** The check reads the file as the engine does. It does not render. A `snapshot` with
  `fogJson` gives a first impression. Look at the level in the engine with fog on and with fog off.
- **Sky.** Sky surfaces and `skyMaterials` take `skyFogFactor` and no fog by distance. With a factor of 0, far walls
  fade to the fog colour and stand out against a clear sky (`fogSkyUnfogged`).
- **A sector is judged at the height of its middle** and a portal at the height of its own. A height zone can still
  change the fog inside a tall room.
- **Only the stored level is read.** A camera that a COG moves, and sectors whose underwater flag a COG changes,
  are outside the check.
- **Sector numbers move.** Deleting or splitting a sector renumbers the ones after it, and the file's keys still
  mean the old numbers. Run `fog-profile` again after such an edit. A `layer` in the request follows the sectors.
- **The first-person weapon and menus are never fogged.**
