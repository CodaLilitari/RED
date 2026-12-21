# Gameplay assistants

RED has six assistants for the scripted parts of a level: doors, elevators, switches, objectives, cutscenes, and
enemy pursuit.
Each one takes its targets from the selection, writes the path frames and one placed COG in a single undo step, and
can be tried in the [COG runtime](cog_runtime.md) before anything changes.

When you accept an assistant in the editor, RED verifies that the project resolves its COG to the same bytes
used by the dialog. For Objectives, Cutscene and Pursuit, RED stages missing project files before publishing
them and reads back their contents. It reuses identical files and refuses conflicts, a failed write, or a
higher-priority copy that would change the script. A refusal preserves the level, selection and Undo/Redo
history. Before publishing a generated file set, RED records its exact contents in the user's recovery directory.
Reopening a level in this project or using an assistant again completes an interrupted set. Recovery reuses matching
files and stops if a file has different contents. Preserve the designer's version separately and resolve that difference
before retrying. Existing document Save and recovery restore the level, including its selection and history.
Completing the file set alone does not add a placement to a previously saved level.
Undo removes the level edit and keeps project files, including any later edits to a generated script.
Redo restores the level placement and uses the current project files. It does not recreate or replace scripts.

**Episode / Campaign Editor (F8)** uses the same recovery record for its reviewed startup COG, `misc/cogstrings.uni`,
`episode.jk`, and migration of old strings tables. RED reuses an identical startup script and refuses a differing one.
It stages all outputs before the first public file change. A normal reopen finishes outstanding files whose current
contents match either their original or approved revision. An edited legacy table prevents its removal.
The optional current-level startup placement is one document Undo step. Campaign metadata and scripts stay on disk
across Undo and Redo.

- In the editor: **Thing > Assistants**. Select the targets first; the dialog lists what it took from the selection.
  **Try it** runs the result on a copy of the level and shows each check and the timeline.
- From the agent: the patch operations `doorAssistant`, `elevatorAssistant`, `switchAssistant`,
  `objectivesAssistant` and `cutsceneAssistant` (through `plan` and `apply`), then `assistant-check` to run the
  placed COG in the runtime. MCP: `sed_plan`/`sed_apply` and `sed_assistant_check`.

Doors, elevators and switches use stock scripts every JK install has, so nothing is added to the level's GOB. The
editor reads them from the project resources (add the game's `Res2.gob`), and the agent from the patch's
`resourceArchives`. Objectives and cutscenes have no generic stock script, so RED writes its own:
`red_goals.cog` and `red_cutscene.cog`. The editor saves them in the project's `cog` folder. From the agent,
`assistant-script <name> <new.cog>` (MCP `sed_assistant_script`) writes them. Both compile cleanly for JK and MotS.

## Destructible walls and flowing water

Save the level before using these tools. In a standard episode, put the level in `jkl/`. RED searches its
parent project folder after configured roots and the level directory, so it can find sibling `3do/` and `cog/`
folders after reopening. For a custom layout, include the episode folder in the project's resource roots.

- **Map > GeoSith Gameplay Assistants > Make Destructible Wall** turns the selected wall sectors into a
  breakable Thing. Choose 8–64 shards. RED writes the intact model and every shard to `3do/` and the damage
  script to `cog/`. The script spawns up to 24 shards. Existing names in the level are preserved. RED adds
  numbered suffixes when another wall or an existing reference uses a template, model or script name.
- **Sector > Build Flowing Water Channel** follows the adjoins between selected sectors. Choose the upstream
  end in the direction dialog. The lower-numbered endpoint comes first by default. Select one continuous
  path of up to 64 sectors, excluding side branches. Break loops into open paths and repair broken adjoins
  before trying again. A single sector uses the positive X direction. RED writes the flow script to `cog/`.

Both actions use the same project file recovery and Undo behavior described above. If a different project
file or mounted asset has a generated name, RED stops before placing anything. Check the conflicting name
and resource search order. Undo keeps generated files on disk. Running the tool again can reuse identical
files. Save the edited level to keep the placement.

## The five assistants

To mount an independent button directly against a collision face on an architectural 3DO, use
[3DO Panel Switch](panel_switch.md) with a placed activation handler.

| Assistant | Select | Script | What it builds |
|---|---|---|---|
| Door | one to four Things | `00_door.cog` | Each piece gets a closed frame at its original pose and an open frame. Pieces share the opening offset by default. A pair can open in opposite directions. Using either leaf opens the pair. |
| Elevator | the lift (a Thing), and its button (a surface) or up to three adjoins | `00_elev_switch.cog` | The lift rises by the travel offset when its button is pressed or a call adjoin is crossed, waits at the top, and comes down. |
| Switch | the door's pieces, and one or two switch surfaces | `00_doorswitch.cog` | A locked door: using it plays the lock sound. A switch opens it, and shows cel 1 until it closes. |
| Objectives | sectors to reach and Things to use or kill (up to eight goals), and an adjoin as the exit | `red_goals.cog` | All goals are shown at startup. Each completes when its sector is entered, or its Thing is used or killed. Crossing the exit ends the level once every goal is done; without an exit, the last goal ends it. |
| Pursuit (enemy AI) | the enemy (a `kcswoop` Thing), up to four route markers, and optionally a wake sector | `kcswoop.cog`, from the [COG template library](cog_templates.md) | The enemy wakes on sight, on the player entering the wake sector, or on damage; plays its startup; follows the markers in order with the game's AI; then chases the player. |
| Cutscene | the camera (a Thing with path frames) and, optionally, a sector | `red_cutscene.cog` | Entering the sector (or startup, without one) holds the player and moves the view along the camera's frames. After the hold, control returns. It plays once unless told otherwise. |

The settings are speed (JKU per second), how long a door stays open or a lift waits, the light in a door's sector,
the goal text base, and the camera's speed and hold.

Things that move must use a template with `move=path` and have no frames yet. An assistant gives them
`thingflags` 0x408 (part of the world, COG-linked) if their template doesn't already, as stock doors have.

### Opposing double doors

Place both leaves in their closed positions and select them. Open **Thing > Assistants > Door** and check
**Open two leaves in opposite directions**. The first listed Thing (the lower index in the editor) travels by
the XYZ offset in world coordinates. The second travels by the same distance in the opposite direction.
RED suggests the displacement from the second leaf's origin to the first. Coincident origins or a separation
outside the permitted travel range use a one-JKU opening along negative X for the first leaf. Adjust the
offset to fit the recesses. Each leaf keeps its own pitch, yaw and roll.

Review the two open poses below the offset, then choose **Try it** to test activation from each leaf on a
copy of the level. **OK** writes both frame pairs and one stock COG in a single Undo step. Switching back
to shared motion restores the offset previously entered for that mode.

CLI and MCP patches use the order in `pieces`. For example, this operation moves Thing 12 left by half
a JKU and Thing 15 right by half a JKU. Supply the usual stock script archive in `resourceArchives`.

```json
{"op":"doorAssistant","pieces":[12,15],"openOffset":[-0.5,0,0],"opposingLeaves":true}
```

With `opposingLeaves: true`, supply exactly two distinct path movers. Omit the field or use `false` for the
ordinary shared opening offset. The saved JKL uses standard path frames and the same stock script.

## What the assistants refuse, and what they warn about

Refusals leave the level unchanged:

- a target that doesn't exist, or one listed twice;
- a Thing that doesn't move on a path, or already has frames;
- a call adjoin or exit that isn't an adjoin;
- a camera with fewer than two frames;
- a second objectives COG in the level;
- a script without the symbols the assistant fills;
- settings out of range.

Warnings are written to the log:

- `00_door.cog` and `00_doorswitch.cog` hide the door sector's adjoins while the door is shut. The door sector is
  the first piece's sector, so it should be a small sector that holds only the door. The assistant warns when it
  holds other Things, or when a piece is in another sector.
- Buttons and switches change cel, so their materials need two cels.
- Objective text goes in `cogstrings.uni` as `GOAL_<base>` onward. Edit it in **Episode > Goals**. Retail uses
  1000 for level 1, 2000 for level 2, and so on.
- Objectives are single-player.

## What Try it checks

| Assistant | Scenario |
|---|---|
| Door | The door's sector hides its adjoins at startup. Using the first piece opens every piece and shows the adjoins. The door closes by itself and hides the adjoins again. For a pair, the check then activates the second leaf and verifies another complete open/close cycle. |
| Elevator | The button, then the call adjoin, each send the lift up. The button shows cel 1 while the lift is away. The lift comes back down, and the button returns to cel 0. |
| Switch | Using the door does nothing. The switch opens every piece and shows cel 1. The door closes by itself. |
| Objectives | The goal text base is set. Every goal is shown. The exit does nothing until the goals are done. Each goal completes from its trigger. Then the exit, or the last goal, ends the level. |
| Cutscene | The trigger sends the camera to its last frame. The view follows the camera and the player is held. The view returns to the player, who can move again. Entering a second time doesn't play it again. |

The stock `00_door.cog`, `00_elev_switch.cog` and `00_doorswitch.cog` pass these checks in the runtime on a test
level. The repository's tests use stand-ins with the same symbols, since the stock scripts are LucasArts'.

The runtime is a stand-in for the game (see [the COG runtime](cog_runtime.md)): it has no collision, so a door
that a player blocks, or a lift that carries one, still needs a test in the game, in both renderers.

**Inspect message trace…** replays the simulator at handler entry. Step to the next delivered message or choose a message and continue to its next occurrence. The source pane selects the handler. Filter the symbol list, inspect pending timer deadlines, or highlight a referenced Thing, sector or surface in the editor. The assistant records up to 256 entries, 64 symbol watches and 32 scheduled events per entry. An executed unsimulated verb leaves the behavior check incomplete even when the checks on simulated world state pass. The agent's `assistant-check` JSON exposes these entries under `breakpoints` and the unsupported calls under `unsimulated`.

For an independently observed target trace, run [the dispatch comparison](../tools/engine-capture/compare_cog_trace.py) with the assistant-check JSON, the engine's dispatch log and the stock script filename. One row per accepted handler uses tab-separated `RED_R11_MESSAGE, script path, message number, sender type, sender index`. The comparison checks the complete ordered sequence for the selected script and its concrete senders. The observer must record after the engine resolves the handler and before it calls `sithCogExec_ExecuteMessage`. A log of attempted sends cannot establish delivery.

In the JK stock-door/lift qualification room, the door handled **startup, activate, arrived, timer, arrived** with Thing 0 as the activation and arrival sender. The elevator handled **activate, arrived, timer, arrived** with surface 10 as the activation sender and Thing 1 as the arrival sender. Both sequences matched the simulator. Ordinary controls in OpenJKDF2 crossed the opened door and carried the player in sector 1 from height 0.03961 to 0.57999 and back to 0.03999. The accepted-handler observer added logging to those two dispatch call sites in a separate engine executable. The original engine also completed the opening, crossing and upward ride.
