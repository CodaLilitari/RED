# Player view audit review

## Scope and behavior

`auditPlayerView()` in `sed_core` checks a Jedi Knight or MotS level from the places a player can reach.
`player-view-audit` and `sed_player_view_audit` publish its report. The [contract](../player_view_audit.md) defines
every list, setting and limit. The command reads one level and the named resources. It writes nothing, and it changes
no existing command, file format or editor behavior.

It was written because a level passed validation while it held a wall that players walked through, pickups on one spot
and models with open backs. Each of those faults lies between rooms, models and the player, so a check of single
records cannot see it.

## Parts

| File | Part |
|---|---|
| `src/core/include/sed/level/player_view_audit.hpp` | Settings and report |
| `src/core/src/level/player_view_scene.cpp` | Rooms and placed models as triangles, and the lines drawn through them |
| `src/core/src/level/player_view_audit.cpp` | Where the player gets to, and each finding |
| `tools/sed-agent/agent_player_view.cpp` | Request limits and the JSON report |
| `src/core/tests/level/player_view_audit_tests.cpp` | Findings on levels built in the test |
| `tools/sed-agent/tests/player_view_audit_tests.cpp` | The command: report, limits, refusals, archives |

## Decisions

- **The search body is thinner than the player** (radius 0.045 instead of 0.065), so that it can follow a grid line
  through every doorway the player fits through. Points of view need room for the real body. A walk-through finding in
  a very narrow gap can therefore name a place the player does not fit into.
- **Moving Things never block.** A door that opens only for a key would otherwise hide half the level.
- **One line is not a gap.** Two views have to pass, because a single line can slip between faces that nearly meet.
- **A face in a closed shell is skipped.** Its front always hides its back from outside.
- **Collision follows the game:** one-sided faces, only within the Thing's `size`, using the first geoset as stored.
- **Pickups 0.05 apart are left alone.** The original maps place them that close.

## Regression evidence

The tests were written against an empty stub first and failed for the expected reasons. Then 35 rules in the code were
broken on purpose, one at a time. A test notices 32 of them. The other three only change speed, or leave out a single
stray line, and never change a finding in the tests.

Two faults turned up on the way and have tests of their own. The search stopped in rooms less than 0.10 JKU deep,
because the middle of the body is then already in the room above. A level that names a texture by a full path could
have had that file opened; only the file name counts now, looked up in the resources of the request.

| Gate | Evidence |
|---|---|
| Linux GCC 13.3, C++23, Release, Qt disabled | Complete build passed |
| Complete configured CTest, no exclusions | 229/229 passed |
| Clang 18, C++20 and C++23, `-Wall -Wextra -Wshadow` | New files compile without a warning of their own |
| Gap findings against OpenJKDF2 captures of a multiplayer level at two stages | 40 of 40 sampled gaps show through |
| A walk-through finding driven by hand in OpenJKDF2 | The player passes through the reported wall |
| Control: original JK and MotS multiplayer maps | 22 levels, no more than 13 gaps in one level and four walk-through surfaces in all |
| Time for one level on one slow core | 1 to 10 seconds; about 25 for a large converted level |

## Remaining risk and manual checks

- The MSVC and Qt builds have not been run with this change.
- There is no editor command yet. [Gap register](../gap_register.md) D-18 tracks it.
- `flatLit` and `motsLight` follow the engine sources. They have not been compared with captures level by level.
