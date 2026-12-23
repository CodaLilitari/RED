# COG template library

RED ships reusable controller scripts for vehicles, enemies and items in `data/cog_templates`, with the template
rows the KnightCop sets need. They are original work:

- the swoop, Kell and enemy scripts Lily (Lilitari) wrote for Andrei and KnightCop's level in November 2026, on top
  of the accepted swoop work of Lily, Coda and Andrei (the player swoop's boost mod is Red's);
- the vehicle and hazard scripts of Lily's Star Wars Demolition port (October 2026), which re-create Demolition's
  vehicles and arena hazards in original COG;
- the race scripts Red wrote for Andrei's Swoop! SE tracks (December 2026), after Vespera's race script and the podium of
  Swoop! 1.0;
- space flight, the jetpack and enemy classes from the Shadows of the Empire port (SOTE DR1 R2, November 2026), by
  Coda, Lily, Andrei and Red.

All 45 scripts compile for JK with no errors or warnings. A set's notes give each placed script's values in order,
from hand-written notes or straight from its symbols. The Demolition and SOTE sets have no template rows: their
notes list the templates the scripts name, and the original levels' JKLs show complete templates and bindings.

RED ships no models, animations or sounds. Each set lists the files its templates and scripts name, so you know what
to supply: stock files come from the game, and the rest from the original kit or your own work.

| Set | Scripts | For |
|---|---|---|
| `swoop-player`: a swoop the player mounts and drives | `swp_fleet` (one per level), and per bike `swp_ride`, `swp_aux`, `swp_ram` | single player and multiplayer |
| `swoop-race`: laps, split times, a starting grid, boost plates, results, a sprint course and barriers for the player swoops | `swr_lap`, `swr_race` (one each per level) | single player and multiplayer |
| `swoop-enemy-pursuit`: a mounted Tusken that wakes, follows an exit route and chases | `kcswoop` (one per bike) | single player |
| `kell-bowcaster-enemy`: a Grave Tusken riding a Kell | `kc_bow`, `kckbody` (template class COGs) | single player |
| `kell-rideable`: a Kell the player rides | `swp_fleet` (shared with the swoops), and per Kell `kc_geom`, `kc_mount` | single player |
| `demolition-vehicle`: the snowspeeder, speeders and walkers of the Demolition arenas | `dm_fleet` (one per level), and per vehicle `dm_ride`, `dm_move`, `dm_aux`, with `dm_anim` for gaits | single player and multiplayer |
| `demolition-arena-hazards`: ion cannon, AT-AT gun, wind fans, boost gates, bat hive, swamp creature, sarlacc, gun towers, junk engines, Atlas statues, Sith crushers | one script per hazard | single player and multiplayer |
| `sote-space-fighter`: free flight in space, with a cockpit view, instruments, twin lasers and homing missiles | `sg30_flight`, `sfp_view`, `sfi_state`, `sg30_missile`, and `sf_weapon` as the primary weapon's COG | single player |
| `sote-space-gunner`: the gunner's seat while a route flies the ship | `sg_flight`, `sg_missile`, `sfp_view`, and `sf_weapon` | single player |
| `sote-jetpack`: an inventory jetpack with fuel | `jp_item` (from items.dat), and per level `jp_level`, `jp_pickup`, `jp_body` | single player |
| `sote-enemies`: AT-ST, troopers, wampa, probe droid or turret, IG-88 | `sote_atst`, `sote_troop`, `sote_wampa`, `sote_droid`, `om_ig88` (template class COGs) | single player |

- **From the agent:** `red-agent cog-templates` lists the sets. `red-agent cog-templates <set>` gives the scripts,
  their roles, the placed-COG values in order, the template rows and the files to supply.
  `red-agent cog-template-write <set> <project>` copies a set into a project. `swoopAssistant` and `raceAssistant`
  place and wire the scripts of the swoop and race sets ([Swoops and races](agent_workflow.md#swoops-and-races)),
  `pursuitAssistant` those of an enemy swoop. Bind the others with `addCog`.
- **In the editor:** **Tools > COG Templates…** shows each set and copies it into the level's project.
  **Thing > Assistants > Pursuit (enemy AI)…** places an enemy swoop's controller from the selection (see below).

A copy writes the scripts into the project's `cog/` folder, and the set's rows and notes into
`templates/<set>.tpl` and `templates/<set>.md`. Merge the rows into the project's `master.tpl`, parents before
children. A copy never overwrites a different file: if one is in the way, nothing is written.

## Using the sets

- **Player swoop.** Place `swp_classic`. Add one `swp_fleet.cog` for the level, then for each bike a `swp_ride.cog`
  (bike, fleet, its aux, protocol base 62000 then +100 per bike, keys and sounds), a `swp_aux.cog` (its ride, the
  bike, the geometry values, `swpovcl.3do`, its ram) and a `swp_ram.cog` (its aux). The aux and ram name each other.
- **Swoop race.** Build the player swoops first. Then place `+swrmark` markers a little above the road, each looking along
  it: one for the line, one per gate, boost plate and box on the grid. Add one `swr_lap.cog` and one `swr_race.cog`, and give
  them the markers in lap order. The two posts that riders use, for the start and for the course,
  are ordinary Things. The agent's `swoopAssistant` and `raceAssistant` fill in all the values.
  - **Gates** are upright planes through their markers, `reach` wide to each side (1.5 unless you change it) and passed in
    the direction the marker looks. Where two parts of a road run side by side, keep `reach` below their distance.
  - **Boost plates** act within 0.62 along the road and 0.38 across it. The texture or model on the road is yours.
  - **Wrecks.** A rider who wrecks comes back to the last place he rode over, and a free swoop is set down for him there.
  - **Water.** Put a `water` marker where that place would be deep water, with `watersize` as its radius.
  - **Names.** With `names` at 100, `COG_00100` in `cogStrings.uni` is the first gate's name, `COG_00101` the second's, and
    the sprint's gates follow the main course's.
- **Enemy swoop pursuit.** Place `kcswoop`, and `+kcsway` markers on walkable ground along its way out. Each bike
  gets its own `kcswoop.cog`, with these values:
  - **Waking:** `wakeDistance`, and an optional `wakeSector`.
  - **Chase:** speed, ram damage and fire interval.
  - **Route:** `exit0`–`exit3` name the markers in order.
  - **Rider:** `survivalChance`.

  The rider's template uses `kcs_tusk.cog`, a modified retail script that comes with the original kit, not RED.
- **Bowcaster Tusken on a Kell.** Place `kc_kbow`. Its templates bind both class COGs; there is nothing to place.
- **Rideable Kell.** Place `+kc_kell`. Add `kc_geom.cog`, and `kc_mount.cog` (the Kell, the shared fleet COG, its
  geometry COG). Keep one `swp_fleet.cog` even without a swoop.

- **SOTE space fighter.** Place the visual ship and a camera Thing. Add `sg30_flight.cog` (ship, camera, -1, 0,
  the view COG, the missile COG), `sfp_view.cog` (the flight COG, camera, ship, 1, the instruments COG) and,
  optionally, `sfi_state.cog` and `sg30_missile.cog`. Make `sf_weapon.cog` the primary weapon's COG in items.dat,
  or give your weapon COG the same protocol: while the master COG answers `user7(player)` with 1, send it
  `user0(player)` to fire, `user4` on release and `user1` for a missile. The missiles lock on only to Things your
  encounter or objective COG captures, with the templates their symbols name.
- **SOTE space gunner.** As the fighter, with `sg_flight.cog` and `sg_missile.cog`, and `sfp_view.cog` with kind 0.
  Write your own route COG: it moves the pilot and the ship, then sends the flight COG
  `user3(pilot, signature, route COG, mission)`, and the flight COG moves the view to match.
- **SOTE jetpack.** Add the two items.dat rows from the set's notes, one `jp_level.cog` per level, a `jp_pickup.cog`
  per pickup, and `jp_body.cog` if the player's model should show the pack (its flight bodies are local symbols).
- **SOTE enemies.** Put each script in its template's `cog=` field. The AT-ST ignores Force powers and creates
  `+soteatst_exp` when it dies; troopers drop `+dstrifle`.

Raise **World cogs** for every placed COG and every template `cog=` field, and start a fresh game after changing
templates or bindings.

## Is another player alive?

In multiplayer, ask only the local player for his health. **Everybody else's health reads 0 on your machine from their
first death to the end of the match**, even while they run around:

- Every machine sets Thing flag `0x100` on the other players' Things.
- A respawn clears the death flag `0x200` on every machine, but it does not restore the health of a Thing that has
  `0x100`.
- Nothing sends the health again during play. Only a player who joins later gets the right value, with the full state
  of the level.

The original JK 1.01 does this in the respawn function at `0x4C90B0`, and OpenJKDF2 in `sithPlayer_NewPlayer`. The
original MotS was not checked. A script that asks for the health anyway refuses such a player for the rest of the match.

The flags are right on every machine, so ask for both:

```cog
# alive
if (((player != GetLocalPlayerThing()) || (GetThingHealth(player) > 0)) && ((GetThingFlags(player) & 0x80202) == 0))

# dead
if (((player == GetLocalPlayerThing()) && (GetThingHealth(player) <= 0)) || ((GetThingFlags(player) & 0x80202) != 0))
```

`0x80202` stands for dead (`0x200`), about to be removed (`0x2`) and switched off (`0x80000`), as the players of empty
places are. This is how Lily's Demolition vehicles do it. The library's multiplayer scripts follow the rule, and
`sed_cog_template_multiplayer_tests` checks it.

A copy never overwrites a different file. To get a corrected script into a project that already has the old one, delete
the old one first and copy the set again.

## The Pursuit assistant

**Thing > Assistants > Pursuit (enemy AI)…**, or the agent's `pursuitAssistant{enemy, route?, wakeSector?, …}`,
places `kcswoop.cog` for one enemy. Select the enemy (a `kcswoop` Thing), its route markers (taken in number
order, up to four) and, optionally, a wake sector. The editor copies the `swoop-enemy-pursuit` set into the project
the first time.

The assistant refuses:

- a second controller for the same enemy;
- a marker listed twice, or the enemy as its own marker;
- settings out of range.

It warns when the enemy or a marker isn't the expected template. The COG runtime doesn't simulate AI, so **Try it**
only checks that the controller starts parked and runs without errors. The wake, route and chase need a test in the
game.

## What isn't in the library

- **SOTE's Hoth snowspeeder.** Its mission COG `cr_bh_mission.cog` needs 622 label slots and its wingman COG
  `crh_wing.cog` 570, more than JK 1.01's 512, so they overrun the engine's label table on retail JK. They wait for a
  split. The Demolition set has a snowspeeder that fits.
- **Mission scripts.** SOTE's route tables, encounters, radio and Info state machines carry the original game's
  mission data and only make sense in those levels.
- **Retail-derived scripts** (LucasArts' copyright header) stay out of RED, wherever they were found.
