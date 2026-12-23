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
  through every doorway the player fits through. Points of view need room for the real body. A finding beyond a very
  narrow gap can therefore name a place the player does not fit into. Leaving out every place without room for the real
  body, even moved a little aside, changed one of about 2,500 gaps on 24 levels.
- **Moving Things never block.** A door that opens only for a key would otherwise hide half the level.
- **One line is not a gap.** Two views have to pass, because a single line can slip between faces that nearly meet.
- **Every face gets 96 lines,** also when only a few places can see it. Those are the gaps a person overlooks.
- **A face in a closed shell is skipped.** Its front always hides its back from outside.
- **What the game draws comes first.** A model's back counts only where no wall and no other model is drawn before it or
  on the same spot. A crate that fills an alcove is open at its free side alone.
- **Trim is not a hollow model.** A head that dips into a model without collision is left out. A solid model counts
  however narrow it is, because a player should not get into it at all.
- **Collision follows the game:** one-sided faces, only within the Thing's `size`, using the first geoset as stored.
- **Pickups 0.05 apart are left alone.** The original maps place them that close.

## Regression evidence

The tests were written against an empty stub first and failed for the expected reasons. Then 43 rules in the code were
broken on purpose, one at a time. A test notices 40 of them. The other three only change speed, or leave out a single
stray line, and never change a finding in the tests.

These faults turned up on the way and have tests of their own:

- The search stopped in rooms less than 0.10 JKU deep, because the middle of the body is then already in the room above.
- A level that names a texture by a full path could have had that file opened. Only the file name counts now, looked up
  in the resources of the request.
- Backs that a wall or another model covers counted as open.
- A large face counted as small from beside its end, because the distance to its middle decided.

The first Windows build found one more. Standard libraries leave equal items, and both halves of a partial sort, in an
order of their own, and some results depended on that order. It is fixed now. The tests also pass in 200 runs with the
order shuffled.

| Gate | Evidence |
|---|---|
| Linux GCC 13.3, C++23, Release, Qt disabled | Complete build passed |
| Complete configured CTest, no exclusions | 229/229 passed |
| Clang 18, C++20 and C++23, `-Wall -Wextra -Wshadow` | New files compile without a warning of their own |
| Clang 18 with LLVM's standard library | Core tests of the check pass; its reports on 24 levels are identical to GCC's |
| Gap findings against OpenJKDF2 captures of two multiplayer levels, one of them at two stages | 60 of 60 sampled gaps show through |
| A walk-through finding driven by hand in OpenJKDF2 | The player passes through the reported wall |
| A hollow-model finding driven by hand in OpenJKDF2, at two stages | A swimmer's view comes up inside the model, and the player leaves through its side |
| Control: original JK and MotS multiplayer maps | 22 levels, no more than 13 gaps in one level and four walk-through surfaces in all |
| Time for one level on one slow core | 1 to 10 seconds; about 35 for a large converted level |

## Remaining risk and manual checks

- The MSVC and Qt builds run in the repository's Windows CI only, not on the development machine.
- There is no editor command yet. [Gap register](../gap_register.md) D-18 tracks it.
- `flatLit` and `motsLight` follow the engine sources. They have not been compared with captures level by level.
