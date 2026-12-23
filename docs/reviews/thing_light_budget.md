# Thing light places review

## Scope and behavior

`sed_core` gains a count of the places that a level's Things ask for in the renderer's per-frame list of 32 lights.
The `thingLights` collection of `query`, and so of `sed_query`, publishes it. The
[contract](../thing_light_budget.md) defines the rules, the request and the report.

The query reads one level and writes nothing. It adds no command and no MCP tool, and changes no existing query,
file format or editor behavior.

It was written because OpenJKDF2-MotS-Fixes and JKWeb raised the limits a level designer used to meet first, the
visible sectors and the Things, and left this one where it was. RED already answers what a frame draws. It had no
answer to which lamps a frame lights.

## Parts

| File | Part |
|---|---|
| `src/core/include/sed/level/thing_light_budget.hpp` | The limit, a light source, one frame's list, the audit over viewpoints |
| `src/core/src/level/thing_light_budget.cpp` | Template parameters in the engine's order, the walk of a frame, the audit |
| `tools/sed-agent/agent_thing_lights.cpp` | Request limits and the JSON report |
| `src/core/tests/level/thing_light_budget_tests.cpp` | The rules, on levels built in the test |
| `tools/sed-agent/tests/thing_lights_tests.cpp` | The query: report, paging, viewpoints, refusals |

## Decisions

- **It is a query collection, not a command.** It takes the viewpoints of `renderBudget` and answers the next
  question about the same frames. A collection also leaves the command and tool counts alone.
- **A file of its own.** The frame walk is `traceRenderFrame` as it stands. Nothing in `render_budget.cpp` or in the
  render budget query changes, so the two can be reviewed and merged apart. The price is a second copy of the
  viewpoint parsing in the agent, which should become one function when both have settled.
- **Template parameters are replayed in order.** `light` turns the emit flag on and `thingflags` replaces all
  flags, so the last one written decides. Looking up each parameter's final value, as the existing Thing helpers do,
  gives the wrong answer for `light=0.3 thingflags=0x400`.
- **Counting goes on past 32.** The engine stops at 32. The count continues in the same order so that a report can
  say how many places were asked for and name the Things left out.
- **The walk into sectors out of view keeps its own list of open sectors** in place of the engine's calls to
  itself, like the frame walk since the long corridor fix.
- **Unresolved templates are reported, not guessed.** A level's templates may be based on ones in the game's static
  world. The core function takes a template collection for them; the query does not load one yet.
- **`reserve` is 8.** It is a round number for two sabers, a few shots and an explosion. It is a setting because the
  right number depends on the game being built.

## Evidence

The rules were read from the engine source and are pinned in the header:
[the walk in view](https://github.com/CodaLilitari/OpenJKDF2-MotS-Fixes/blob/6bf09821405ba0f30299050fa941e84c86d78669/src/Engine/sithRender.c#L2208-L2265),
[the walk out of view](https://github.com/CodaLilitari/OpenJKDF2-MotS-Fixes/blob/6bf09821405ba0f30299050fa941e84c86d78669/src/Engine/sithRender.c#L4020-L4136),
[`light` and `thingflags`](https://github.com/CodaLilitari/OpenJKDF2-MotS-Fixes/blob/6bf09821405ba0f30299050fa941e84c86d78669/src/World/sithThing.c#L2076-L2100),
[the order of a sector's Things](https://github.com/CodaLilitari/OpenJKDF2-MotS-Fixes/blob/6bf09821405ba0f30299050fa941e84c86d78669/src/World/sithThing.c#L842-L847),
[the order of a sector's adjoins](https://github.com/CodaLilitari/OpenJKDF2-MotS-Fixes/blob/6bf09821405ba0f30299050fa941e84c86d78669/src/World/sithWorld.c#L329-L346)
and [the modern renderer's lights](https://github.com/CodaLilitari/OpenJKDF2-MotS-Fixes/blob/6bf09821405ba0f30299050fa941e84c86d78669/src/Engine/sithRender.c#L1738-L1773).
JKWeb at `5e3aa80` has the same limit and the same two walks. Unlike the level fog reader, this code could not be
compiled apart from the engine and run beside RED's, so the agreement rests on reading.

Rules were then broken on purpose, one at a time:

| Layer | Rules broken | Noticed by a test |
|---|---|---|
| `thing_light_budget.cpp` and its header | 37 | 36 |
| The query | 14 | 14 |

The one that goes unnoticed loosens the distance test at the entry of a sector out of view. The engine tests the
distance a second time before it takes that sector's lights, and so does this code, so the result cannot change.
The first pass, of 36 and 14, noticed 32 and 13. The misses showed missing tests, which were added: actor
parameters written before the type, a row with more than eight Things left out, and the row a page starts at.

| Gate | Evidence |
|---|---|
| Linux GCC 13.3, C++23, Release, Qt disabled | Complete build passed |
| Complete configured CTest, no exclusions | 239/239 passed |
| New core source and test under the project's `-Wall -Wextra -Werror` list | No warning |
| CLI↔MCP parity test | `sed_query` gives the bytes of `query` for the collection |
| The query on the repository's level fixtures | Runs; those levels hold no Thing lights |

## Remaining risk and manual checks

- **Nothing was measured in a game.** The check to make is a room with 33 lamps in view: one of them should light
  nothing, and turning the camera should change which. It needs the game's own resources.
- The MSVC and Qt builds run in the repository's Windows CI only, not on the development machine.
- JK.EXE and JKM.EXE were not read. The numbers are OpenJKDF2's reconstruction, as for the render budget.
- The order within a sector holds at level start. A Thing that changes sector moves to the front of its new
  sector's list, so a level with many moving lights is only approximated.
- Things flagged out of a difficulty or out of multiplayer are counted with the others.
- The query has no way yet to name the game's template file for parents the level leaves out.
- There is no editor command. [Gap register](../gap_register.md) D-20 tracks it.
