# Level fog review

## Scope and behavior

`sed_core` gains a reader, a checker and a writer for the `fog.json` of the OpenJKDF2-MotS-Fixes engine.
`fog-profile` and `fog-check`, with `sed_fog_profile` and `sed_fog_check`, publish them. The
[contract](../level_fog.md) defines the request, the report and every finding.

The commands read a level and never change it. `fog-profile` writes one new JSON file, only with the hash of a plan
that was read first. No existing command, file format or editor behavior changes. The standalone source list of
`tools/sed-mcp` also gains two files that earlier features left out of it.

It was written because the engine takes fog from a hand-written file and is silent about everything in that file it
cannot use. The rules it reads by are short, but none of them is visible from outside: capitals in field names, the
order of sector keys as text, a fog that stays off because the level's own mode is off.

## Parts

| File | Part |
|---|---|
| `src/core/include/sed/level/level_fog.hpp` | The entry the engine keeps, the fog it gives a camera, findings, requests |
| `src/core/src/level/level_fog.cpp` | JSON as the engine's library reads it, the engine's rules, the audit against a level, the builder and the writer |
| `tools/sed-agent/agent_level_fog.cpp` | Request limits and the JSON reports of both commands |
| `tools/sed-agent/agent_workspace.cpp` | The two commands: hashes, plan and publish |
| `src/core/tests/level/level_fog_tests.cpp` | The rules, on texts and on levels built in the test |
| `tools/sed-agent/tests/level_fog_tests.cpp` | The commands: plan, publish, merge, check, refusals |

## Decisions

- **RED reads the file with its own JSON reader, not a library.** What matters is not whether a text is JSON but
  whether the engine's library, nlohmann/json 3.10.5, accepts it, and what it does with a member written twice. The
  reader keeps repeats and positions so that findings can name a line.
- **The reader has no nesting limit,** because the engine's library has none. Below 32 levels a value is checked
  without being held. No fog field is deeper than six, and a rewritten file carries such a value as it was written.
- **The writer refuses what the checker would only warn about.** A request has one right spelling for everything, so
  a value the engine would clamp or a sector in two groups is a mistake there. A file from elsewhere may be meant.
- **Sector groups become disjoint keys.** The engine applies overlapping runs in the order of their keys as text.
  A file in which every sector is under one key cannot depend on that order.
- **Merging rewrites the layout and nothing else.** Other levels and unknown members keep their order, and numbers
  keep their digits. A file the engine would ignore is refused instead of repaired, because the repair would turn on
  fog that never showed before.
- **Every written file is read back** by the reader before it is returned, and must give the entry that was built.
- **Portals are split by whether the player crosses them.** The engine fogs the whole picture by the camera's sector.
  A fog change at a doorway is a blend or a jump. At a window it is a room drawn with the wrong fog.
- **Sectors are judged at the height of their middle.** A height zone's bound inside a sector is counted, not
  resolved into two fogs.
- **The modern renderer's fixed values and unread material lists are a note, not an error.** They are those of one
  revision of an engine in development.
- **No editor command yet.** [Gap register](../gap_register.md) D-19 tracks it.

## Regression evidence

The core tests were written against the rules as read from the engine's source. Then the engine's own
`src/General/sithFog.cpp` at revision `6bf09821405ba0f30299050fa941e84c86d78669` was compiled on the development
machine with stubs for its platform calls, the way its own host test does, and both readers were run over the same
files. For each file the comparison covers whether it loads, the fog for 22 sector numbers with and without water at
12 camera heights, and the class of 15 material names.

| Files | Number | Read by the engine | Result |
|---|---|---|---|
| Written by a generator: careful and careless entries, odd numbers, sector keys and level names | 40,000 | 32,824 | identical |
| Those files with one to five places damaged: brackets, quotes, escapes, bytes that are not UTF-8 | 60,000 | 9,264 | identical |
| Chosen cases: NUL characters in names, repeated members, escaped names, numbers at the edge of a float and of a double, nesting to two million levels | 39 | 24 | identical |

That is 52.8 million camera states and 1.5 million material lookups without a difference. The first runs were not
identical. They found three faults, which have tests of their own now:

- A number just above the largest float, such as `3.4028235e38`, still rounds to it and is clamped to the top of its
  range. RED had treated it as too large, which the engine turns into the bottom of the range.
- The reader refused JSON nested deeper than 256 levels. The engine reads it.
- The engine takes names as C strings, so a NUL character in a level's or a material's name ends the name.

The comparison stops at the values the engine hands its renderer. The blend over distance follows the shader source
`default_f.glsl` and the depth values of `rdCache.c` by reading. [A run in the game](#in-the-game) then measured it.

Then rules were broken on purpose, one at a time:

| Layer | Rules broken | Noticed by a test |
|---|---|---|
| `level_fog.cpp` | 69 | 68 |
| Commands | 16 | 16 |

The one that goes unnoticed removes a guard that cannot matter, because no sector key names a negative sector. The
first pass noticed 56 of 63 and 14 of 16. One of the misses was a broken rule that read past the end of a list, and
was replaced by two that do not. The others showed missing tests, which were added: a wrong closing bracket deep in a
member, a lone low surrogate, a colour with a string in it, the engine's default end of 24, an end the engine moves
past its start, the severity of a run that overshoots, a colour with a zero on the 0 to 255 scale, and another
level's faults in a merge plan. Five of the 69 break the material lists of the modern renderer's note, which the run
in the game added.

| Gate | Evidence |
|---|---|
| Linux GCC 13.3, C++23, Release, Qt disabled | Complete build passed |
| Complete configured CTest, no exclusions | 237/237 passed |
| New core source and test under the project's `-Wall -Wextra -Werror` list | No warning |
| Schema, command inventory and CLI↔MCP parity tests | Passed with 133 CLI commands and 131 MCP tools |
| A written file packed with `archive-create` and carried through `package-plan` and `package-apply` | The built GOB holds `misc\fog.json` with the planned hash |
| Standalone MCP source list | With the list as it was, the objects fail to link for want of the player view and Thing model queries. With the three added files they link, and the server lists its tools. A separate configure with `SED_BUILD_AGENT=OFF` was not run. |

### In the game

A level was built for the purpose: ten booths in a row, alike but for the fog of their sector, each with a window on
a white wall 8 JKU away in a sector of its own. `fog-profile` wrote the fog file from one request and
`package-apply` packed it with the level. The engine was the Linux build of OpenJKDF2-MotS-Fixes at tag
`mots-fixes-2026.12.20.2`, whose fog and render sources are those of the revision above, with Jedi Knight 1.01 data.
It drew a picture of 1024 by 768 through Mesa's software OpenGL (llvmpipe). With level fog switched on it logged
`sithFog: loaded 1 level profile(s)` and drew fog.

The amount of fog on the far wall was read back from the colour of every pixel of the window and compared with the
`probes` of `fog-check` for the booth's sector. One step of the picture's 8-bit colour is about 0.005 of fog.

| Fog of the booth's sector | `fog-check`, mean | Drawn, mean | Largest difference at one pixel |
|---|---|---|---|
| Linear to 14.75 | 0.523 | 0.528 | 0.005 |
| Linear to 28.25 | 0.262 | 0.260 | 0.004 |
| Exp2, density 0.1 | 0.393 | 0.389 | 0.005 |
| `maxOpacity` 0.6 | 0.600 | 0.604 | 0.002 |
| `radial` false, linear to 14.75 | 0.500 | 0.505 | 0.003 |
| Far wall of a material in `skyMaterials`, `skyFogFactor` 0.2 | 0.200 | 0.198 | 0.001 |
| `enabled` false | 0 | 0 | 0 |
| Far wall of a material in `excludeMaterials` | 0 | 0 | 0 |

The two booths without fog gave the picture of a run with level fog off, byte for byte. Complete fog was drawn as
201, 81, 41 for a colour of 200, 80, 40 in the file, and as 41, 81, 201 in the booth with a colour of its own. With
`radial` true the fog grew toward the corners of the window as the probes say: 0.503 in the middle and 0.579 in a
corner, for 0.500 and 0.574. With `radial` false it was even. The far wall is in a sector with the level's own fog
and was drawn with the booth's, as [Fog belongs to the camera](../level_fog.md#fog-belongs-to-the-camera) says.

The modern world pass was then switched on in the same run with `r_gpuLighting 1`, and drew what its source says:

- The booths with `maxOpacity` 0.6, with the excluded wall and with the wall listed as sky all gave the picture of the
  first booth, whose wall is in complete fog.
- The booth with `radial` false drew fog that grows toward the corners.
- Half fog of 200, 80, 40 on the white wall was drawn as 227, 189, 184. Classic drew 226, 166, 146. The first is the
  blend in linear light to within a step, in the middle of the window and in a corner.

The run found one fault. The note `fogModernRendererDiffers` named four fields and not the material lists, and the
contract said the modern shader reads the lists. Both are corrected, and the note has tests for the lists.

## Remaining risk and manual checks

- **The game was run with software OpenGL only,** on Jedi Knight data, for the fields in the table above. Height
  zones, underwater fog, the blend over `transitionSec`, `emissiveAttenuation`, a surface the level itself flags as
  sky, Mysteries of the Sith and a graphics card's driver were not run. How a fog looks, and whether the blend at a
  doorway is pleasant, is to be judged in the game with level fog on and with it off.
- The MSVC and Qt builds run in the repository's Windows CI only, not on the development machine.
- The rules are those of one engine revision. A new field, a second schema version or a change to the modern
  renderer needs the comparison again. Its harness is described in the pull request that added this review.
- What the engine's Vulkan renderers do with the file was not traced.
- Sector keys are numbers. After sectors are deleted or split, a file written earlier fogs other rooms, and nothing
  in the file shows it. `fog-check` only notices keys past the last sector.
- There is no editor command and no fog in the 3D preview.
