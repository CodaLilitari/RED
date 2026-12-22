# Player view audit

Validation reads rooms and models one at a time. A level can pass it and still let a player look into a hollow
pillar, walk through a wall or pick up two items on one spot. `player-view-audit` (`sed_player_view_audit`) checks a
Jedi Knight or Mysteries of the Sith level from the places a player can reach. It works out where they get to from the
player starts, then looks and walks from there.

It is read-only and gives the same answer every time. It never runs the game, so `gameplayVerified` is always `false`.

```text
red-agent player-view-audit level.jkl request.json
red-agent schema player-view-audit
```

```json
{
  "schemaVersion": 1,
  "gobs": ["resource/Res2.gob", "level.gob"],
  "climb": 0.72,
  "limit": 40
}
```

Name every archive or folder that holds the level's 3DO models and MAT textures. The last archive wins, so name the
level's own after the stock ones. Without them only rooms and pickups are checked, and each Thing whose model is
missing is listed under `skipped`.

## What it reports

| List | Meaning | Usual repair |
|---|---|---|
| `walkThrough` | Something looks solid and does not stop the player. Either a model covers them from waist to eye and lets them at least 0.2 JKU beyond it, or an opaque texture covers an opening between rooms. Secret passages are listed too. | Set the template's `collide` to 3 and its `size` to at least the model's radius, or take the texture off the opening. |
| `inside` | A hollow model the player gets inside, for example by diving under its edge. | Close the model, or keep the player out. |
| `gapModels`, `gaps` | A model face seen from behind. The game does not draw a one-sided face from there, so the player looks through the model. `gapModels` has a row per model and `gaps` a row per face. | Close the model, draw the face from both sides, or cover the place it is seen from. |
| `overlappingPickups` | Two pickups on one spot. Pairs that never share a difficulty are left out. | Move one of them. |
| `flatLit` | A model whose stored light is lost at a distance a player sees it from. Beyond the header's Gouraud distance the game lights a Thing evenly from its room. | Set `thingflags` bit `0x4000000`, which keeps the stored light at any distance. |
| `motsLight` | MotS only: Things that look different in the original game. See [which engines show ARCH light](lighting.md#which-engines-show-arch-light). | Compare the level in the original game. |
| `pickupsNotReached` | Pickups the search did not get to. | See [Reading a result](#reading-a-result). |
| `startsWithoutFloor` | Player starts with no floor below them, or no room to stand. | Move the start. |

`counts` always gives the full numbers. A list longer than `limit` is cut and named in `truncated`.

To look at a gap, give its `camera` to a `snapshot` request as it is, with `"thingMode": "static"` and the level's
archives. Take the picture twice, with and without `"cullBackFaces": true`. What disappears is what the game does not
draw.

## How the player moves

The search uses the size and strength of the stock player: a body of radius 0.065 with eyes 0.157 above the floor,
0.28 higher at the top of a jump. The player

- walks, falls any distance and jumps onto ledges up to `climb` (0.30) high
- clears gaps up to 1 JKU wide with a running jump
- swims, and climbs out of the water
- rides Things that move along a path, stop by stop, unless a wall is in the way
- goes through every other moving Thing, so doors never keep the search out

Raise `climb` for Force Jump: levels 1 to 4 rise 0.72, 1.2, 1.8 and 2.5. `alsoFrom` adds Things to start from, such as
the exits of a teleporter.

The places tried lie on a grid. Its `step` is the finest of 0.075, 0.11, 0.16, 0.24 and 0.48 that needs fewer than
`maxPlaces` places. Set it by hand for a closer look at a large level, and check `stoppedEarly`.

## Reading a result

- **Look at `reach` first.** The check says nothing about rooms it did not reach. If `roomsReached` is well below
  `roomsWithFloor`, a script probably takes the player there: name its exit in `alsoFrom`.
- **An empty list is not proof.** Each face is tried with 96 lines of sight. A gap that only shows from a few spots can
  be missed, and one that never looks wider than `gapDegrees` is left out.
- **Only the stored level is read.** COG scripts, moving Things on their way, lower levels of detail, sprites and
  characters are outside the check. So are walls that a script removes and openings that it closes.
- **The number of starts decides the mode.** With more than one, Things flagged out of multiplayer are left out. With
  one, Things flagged out of single player are.
- **False floors are not walls.** A texture over an opening in a floor or on water is left out of `walkThrough`.
- **Look at each finding before changing the level.** A gap can be there on purpose, and so can a wall that hides a
  secret.
