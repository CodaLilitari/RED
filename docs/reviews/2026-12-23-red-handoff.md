# RED handoff: twelve pull requests joined into `red/main`

For whoever continues RED next. This note records how the work of one round went in, what was tested and what is
open. The living documents describe the features themselves.

## What went in

| Pull requests | Adds | Read |
| --- | --- | --- |
| #62, #70 | Many small rooms that look into one large outdoor room, roads from a list of places, and a check whether a track can be ridden | [Outdoor windows](../agent_workflow.md#outdoor-windows), [Roads](../agent_workflow.md#roads), [Ride check](../agent_workflow.md#check-whether-a-level-can-be-ridden) |
| #71, #73 | Swoops, races and arena hazards that keep working for a player who has died once | [Swoops and races](../agent_workflow.md#swoops-and-races) |
| #72 | Saved levels keep their animations, sprites and sound classes | [Changelog](../../CHANGELOG.md) |
| #63 | The render budget walks long rows of rooms without running out of stack | [Changelog](../../CHANGELOG.md) |
| #66 | Level fog, written and checked by the engine's rules | [Level fog](../level_fog.md) |
| #68 | A count of the Thing lights a frame keeps | [Thing light places](../thing_light_budget.md) |
| #64 | Checks for online co-op and up to 32 players, and capture plans | [Co-op, multiplayer and capture plans](../coop_mp_and_mcp_verification.md) |
| #65 | The limits of each target engine, and bundles for JKWeb | [Target engine profiles](../target_engine_profiles.md) |
| #69 | Colored light for Jedi Knight levels, and light baked into textures | [Light in textures](../lightmap_mat_baking.md) |
| #67 | PBR packs, cutout and large MATs, fog presets and a fog preview | [Modern Graphics authoring](../modern_graphics_authoring.md) |

They went in as #62, #70, #71, #72, #73, #63, #66, #68, #64, #65, #69 and #67. The open branches were joined with the
new main as it grew, and after every merge the files of `red/main` were compared with a state that had been tested.

## What was tested

- The last state, which holds all of the above, on Linux with software OpenGL: core, CLI and MCP tests 266 of 266,
  complete editor suite 432 of 432.
- GitHub built every pull request on Windows and Linux. For a pull request, the Windows build of the editor runs two
  editor tests, `sed_app_document_recovery` and `sed_app_ray_lighting_dialog`. **The complete Windows gate runs only
  for branches named `release/...` and for version tags. It has not run on this state.**
- What was run in a game stands in each feature's document and in the [gap register](../gap_register.md), D-19 to
  D-26.

## What to know before the next change

- **Two things changed while joining.** A level with four light channels, but without `ARCHLIGHTING` and without RED's
  marker, is a MotS level, because MotS levels without Arch lighting look like that. And `fog.json` has one reader,
  `src/core/src/level/level_fog.cpp`. New fog features belong on top of it.
- **Every new command touches the same lists:** the command registry, schemas, MCP inventory, parity tests, build
  lists and documents. Two branches that each add one meet in about ten files. The totals of the registry now stand
  once each in the README, the changelog, the agent workflow and the agent design. Keep it at that: they used to be
  repeated in every section, and each repetition was one more conflict. A test checks the last two documents.
- **The long window test needs the machine to itself.** `sed_app_main_window_tests` takes 10 to 15 minutes on Linux
  with software OpenGL and is stopped after 15. Three of its checks failed while a compiler ran on the same two-core
  machine, and passed without it.
- **Failed once, passed alone:** `sed_app_resource_workspace_regression`, `sed_app_template_collision_preview` and
  `sed_app_resource_authoring_lifecycle`.

## Next, in this order

1. Run the complete Windows gate before the next release. Pushing this state to a `release/...` branch starts it and
   publishes nothing. The Windows job of the release workflow, which can be started by hand, is no replacement: it runs
   the package and agent tests and four editor tests.
2. Most of this round is CLI and MCP only. The editor still needs commands for outdoor windows and roads, races and the
   ride check, level fog, Thing lights, the co-op and budget checks, JKWeb bundles, texture bakes and PBR packs.
3. Play what only static checks cover so far: online co-op, races with more than two players, and a bundle in JKWeb.
4. [OpenJKDF2-MotS-Fixes #27](https://github.com/CodaLilitari/OpenJKDF2-MotS-Fixes/pull/27) is open. It keeps that
   engine from crashing when a script asks for the opening behind a solid wall.
