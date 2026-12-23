# Thing light places

A Thing with a `light` in its template lights the walls around it: a lamp, a glowing crystal, a console. The JK and
MotS renderer keeps those lights in a list of 32 for each frame. A light that comes after the 32nd is not in the
frame at all. The lamp is drawn, and the wall beside it stays dark.

OpenJKDF2-MotS-Fixes and JKWeb draw 1,024 sectors a frame where the retail games drew 128, and hold fifty times
the Things. The list of lights is still 32 in both, and the fork's modern renderer takes its point lights from the
same list. A large open room with many lamps therefore reaches this limit before any other. It shows as lamps that
stop lighting their surroundings when the player turns, and which ones depends on where the player looks.

The `thingLights` query counts the places the Things of a level ask for, from the viewpoints of the
[render budget](agent_design.md#checking-a-jkweb-target) query.

```text
red-agent query level.jkl lights.json
```

```json
{ "collection": "thingLights" }
```

It reads the level and changes nothing. `sed_query` takes the same request. It never runs the game, so
`runtimeVerified` is always `false`.

## Which Things count

The engine reads a template's parameters from left to right over those of the template it is based on, and a placed
Thing's own parameters after its template's. The query follows the same order.

- `light=0.4` sets the intensity and turns on the Thing flag `0x1`. A `light` of 0 turns the flag on and asks for no
  place. A negative `light` is ignored.
- `thingflags=` replaces every flag. Written after `light` without bit `0x1`, it turns the light off again.
- An actor or player with type flag `0x4` and a `lightintensity` above 0 has a headlight, which takes a place of its
  own. `typeflags` and `lightintensity` only count when they come after `type=actor` or `type=player`.
- Disabled (`0x80000`) and destroyed (`0x2`) Things give no light.
- An invisible Thing (`0x10`) is passed over while its sector is in view. From a sector out of view it counts.
- Things the editor does not export, and Things in no sector, are left out.

A template based on one that the level does not hold cannot be followed. Such Things are counted in
`sources.unresolvedTemplates` and named in `sources.unresolvedThings`, and their light is not guessed.

## How the engine fills the list

1. It lists the sectors of the frame, the camera's first, then through each portal in view. The lights of a sector
   are taken when the sector is listed. That is the order of the render budget's `listSectors`: a portal's whole
   view is finished before the next portal of the same room is begun.
2. Within a sector the Thing placed last comes first.
3. Then it goes through the visible adjoins of every listed sector into sectors that are **not** in view, and on
   through theirs while the way stays under 2 JKU. Their lights are taken too. The way is measured with the
   distances a JKL states for its adjoins: from the middle of a sector to the adjoin's plane, to two decimals.
4. At 32 it stops.

So the lights left out are the last the engine comes to. They are not the farthest or the dimmest. A lamp next to
the player can be left out because a portal earlier in the room's surface list leads to a hall full of lamps.

## The report

| Field | Meaning |
|---|---|
| `slots` | 32. |
| `sources` | `things` that give light and the `places` they ask for together, `headlights` among them, Things `passedOverInView`, and the Things whose templates could not be followed. |
| `viewpoints`, `frames`, `complete` | What was checked. `complete` is `false` when the work limit ended the check early. |
| `maxWanted` | The most places any frame asks for. |
| `overLimit` | Viewpoints with a frame that asks for more than 32. |
| `tight` | Viewpoints within 32 that leave fewer than `reserve` places free. |
| `items` | One row for each viewpoint, the one that asks for most first. |

A row gives the viewpoint's `sector` and `position`, the heading (`yawDegrees`, `pitchDegrees`) of its frame with
the most lights, the `visibleSectors` of that frame, the places `wanted`, how many of them are asked for
`fromSectorsOutOfView`, and the places left `free`. `unlitCount` is the number of Things that get no place in that
frame, and `unlitThings` names the first eight in the engine's order with their template and sector.

`reserve` is 8 unless the request sets it, from 0 to 32. It stands for what a level does not hold: every lit saber
takes a place, and so do shots, explosions and lights a COG turns on. In multiplayer they add up quickly.

The viewpoints are the ones of `renderBudget`: the middle of every sector, or the sectors named in `sectors`, or
`viewpoints` with a `position` and optionally a `sector`, `yawDegrees` and `pitchDegrees`. `yawSteps`,
`pitchDegrees` and `fieldOfViewDegrees` mean the same as there. Rows are paged with `offset` and `limit`.

The default view is the retail games': 90 degrees across. OpenJKDF2-MotS-Fixes and JKWeb read their field of view
setting as the height of the picture unless the player changes that, so their picture is 106.3 degrees across on a
4:3 screen and 121.3 on 16:9. Pass that as `fieldOfViewDegrees` for what such a player sees. A wider picture lists
more sectors, and other lamps can be the ones left out.

## Reading a result

- **Over 32 is a visible fault.** Move lamps apart, bake the light into the level with a static light instead, or
  close the view with a door or a bend. Giving a lamp a higher index does not help for long: the order changes with
  the view.
- **A static light costs nothing here.** Lights in the level's light list are baked into the vertices. Only Things
  take places.
- **Placed Things only.** The count is of the level as it starts. Things that a COG creates, enables or lights are
  not in it, and a Thing that moves into another sector goes to the front of that sector's list.
- **All difficulties at once.** Things flagged out of a difficulty or out of multiplayer are counted with the rest,
  so the number is an upper bound for any one game.
- **The sector limit comes first.** A frame over the visible sector limit of its engine is already broken, and its
  light count means little. Check `renderBudget` first.
- **Distances are computed, not read back.** For a level made elsewhere the adjoin distances are worked out the way
  RED writes them, which may differ in the second decimal from the file.
- **Read from source, then run.** The rules follow `sithRender.c` and `sithThing.c` of
  [OpenJKDF2-MotS-Fixes](https://github.com/CodaLilitari/OpenJKDF2-MotS-Fixes/blob/6bf09821405ba0f30299050fa941e84c86d78669/src/Engine/sithRender.c#L4020-L4136)
  and of JKWeb. Both are built on OpenJKDF2's reconstruction of JK.EXE. Rooms of 33 lamps were then run in
  OpenJKDF2-MotS-Fixes, and the lamps that stayed dark were the ones the query names. The
  [review](reviews/thing_light_budget.md) says which rules that run could show and which it could not.
