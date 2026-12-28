# Editing an Infernal Machine level

A retail `.cnd` is a binary container. RED edits the `.ndy` text representation and can keep
a native `.sed` working project. A filename change cannot convert one to the other. Keep your
original CND, its game archives and a copy of each export separate.

## Prepare a project

1. Point the **Indiana Jones and the Infernal Machine** resource settings at your installation
   or its `Resource` folder. RED can find `JONES3D.GOB`, `CD1.GOB` and `CD2.GOB`. A subset
   is enough for some jobs. Select the appropriate disc or loose override for your mission.
2. If you start with binary data, convert your own level with a compatible tool such as
   [Urgon cndtool](https://github.com/smlu/Urgon/blob/35b98178787c33957886d701f31e3a86ee0a8fd3/docs/cndtool.md).
   Use the corresponding COG sources and keep a fresh project folder. Retain the extracted
   keys, sounds and materials for editing. Some assets live inside a CND. [Prism](prism.md)
   can inspect those original material slots and edit a separate archive copy.
3. Open the NDY. For a converted project with `ndy/` and `mat/` side by side, RED checks
   sibling resource folders below the configured overrides. Check the game profile and
   the actual source of each material. NDY uses normalized UV coordinates.
4. Make a small change, save a native project, then **Export As…** to a new NDY.
   Reopen the new file. Review the COG bindings, geometry and export buffers. For materials,
   the additional capacity must be 0 or 64. Prefer a project copy when testing older builds.

## Review with an agent

Here is a PowerShell example for a fresh directory containing `mission.ndy`. Run the first
block with `red-agent` on PATH. Check the plan before applying it. Inspect the full comparison
when available. A null `totalChanges` means that comparison stopped at a budget. The displayed
list can be incomplete.

~~~powershell
red-agent inspect mission.ndy
red-agent convert mission.ndy working.sed
'{"schemaVersion":1,"operations":[{"op":"setGravity","value":5.25}]}' | Set-Content -Encoding ascii gravity.json
$plan = red-agent plan working.sed gravity.json | ConvertFrom-Json
$plan.semanticPreview.persisted | ConvertTo-Json -Depth 6
~~~

After review, use the exact proposed output hash and fresh filenames.

~~~powershell
red-agent apply working.sed gravity.json edited.sed $plan.outputSha256
red-agent convert edited.sed edited.ndy
red-agent inspect edited.ndy
~~~

The final inspection should show game kind `2` and gravity `5.25`. An agent can also edit
the NDY directly with `plan` and `apply`. Keep the corresponding `.ndy` suffix on that output.

## Audit placed scripts

Check that `red-agent schema cog-links` lists NDY support. The following example uses PowerShell 7
and an exported `mission.ndy`. Set the archive path to the GOB containing the mission's scripts.
For a modified script, list its archive first. Keep the total within the 512 MiB capture limit.

~~~powershell
$level = (Resolve-Path -LiteralPath ./mission.ndy).Path
$archive = (Resolve-Path -LiteralPath ./CD1.GOB).Path
$request = @{
    schemaVersion = 1
    inputSha256 = (Get-FileHash -LiteralPath $level -Algorithm SHA256).Hash.ToLowerInvariant()
    resourceArchives = @(@{
        path = $archive
        sha256 = (Get-FileHash -LiteralPath $archive -Algorithm SHA256).Hash.ToLowerInvariant()
    })
} | ConvertTo-Json -Depth 5 -Compress
$audit = $request | red-agent cog-links $level - | ConvertFrom-Json
if ($LASTEXITCODE -ne 0 -or !$audit.ok) { throw $audit.error }
$audit | Select-Object placedCogs, typedInstances, positionalOnlyInstances, resolvedReferences, invalidReferences, candidateEventLinks
$report = $request | red-agent validate $level - | ConvertFrom-Json
if ($LASTEXITCODE -ne 0 -or !$report.ok) { throw $report.error }
$report | Select-Object valid, cogReferenceStatus, cogCompileStatus, cogCompileSummary
$report.issues | Where-Object { $_.code -in 'indyPositionalOnly', 'incompleteCogSchema', 'parameterCountMismatch', 'cogSchemaBudgetExceeded' }
~~~

The MCP equivalents are [`sed_cog_links`](agent_workflow.md#audit-all-placed-cog-links) and
[`sed_diagnose`](headless_validation.md#placed-cog-scripts). Pass the level as `path` and the
object above as `request`. Each graph page reports counts for the whole level. Use `nextOffset`
for more rows. Compare `typedInstances` with `placedCogs` even when `invalidReferences` is zero.
An instance's `schemaIssue` identifies the first declaration problem and its line, when known.
Use `bindings` with the zero-based `cog` index and the same archives for every diagnostic.
Check the [compiler listing](cog_compiler.md#indy-vectors-in-code) when a color or direction
looks wrong.

### Read an Indy placement by position

Some scripts declare the same name twice. The loader allocates a separate slot for each
[reference declaration](https://github.com/seelenkuchen/Jones3DEX/blob/989d5546cf05f5151c3e00855424035fc039ca18/Libs/sith/Cog/sithCogParse.c#L781-L852).
Skip locals and messages, then count all public parameters from zero, including sounds and
numbers. A repeated name can identify two different targets. For example, a Thing index of
`0` is a real target even if another parameter with the same name is `-1` (unbound).

RED labels these slots by number in **Tools > COG Bindings (selected COG)**, **Wiring**
and **Show bindings on map**. The inspector keeps rebinding disabled. In agent results,
`positionalOnlyInstances` is a subset of `typedInstances`. A graph instance with
`positionalOnly: true` has a checked layout and retains its `schemaIssue`. Use the
`cog` and `parameter` indices to identify a binding across pages. The detailed `bindings`
response keeps `schemaComplete: false`, lists each slot's `parameterIndex` and script
`line`, and returns all diagnostics. Validation reports `indyPositionalOnly` and still
checks bounds.

The read-only path requires a matching script, a framed header (`symbols`, `end`, `code`)
and the exact number of arguments. It recognizes duplicate declarations, a separate
numeric initializer such as `int count = 1`, plain continuations of `desc=`, a bare
`mask` on a map reference, and an empty sound initializer. The separated number supplies
no default. Unsupported layouts and short calls stay untyped. Resolve the diagnostics
before editing by name or passing bindings to a name-based simulation.

A candidate event link needs a resolved Thing, sector or surface, a nonnegative link ID and a nonzero
mask. The shared `eventLinkSemantics` label describes RED's OpenJKDF2 rules. The Indy module
[reads these modifiers](https://github.com/seelenkuchen/Jones3DEX/blob/989d5546cf05f5151c3e00855424035fc039ca18/Libs/sith/Cog/sithCogParse.c#L806-L843)
and [links nonlocal parameters](https://github.com/seelenkuchen/Jones3DEX/blob/989d5546cf05f5151c3e00855424035fc039ca18/Libs/sith/Cog/sithCog.c#L179-L218)
when opening a world. Additional object scripts can appear at runtime. Test actual messages, sender
masks and cutscenes [in the game](#playtest-a-rebuilt-cnd).

### Read a sealed seam report

Use the `$report` from [Audit placed scripts](#audit-placed-scripts). Check
completion and keep the source hash with the face addresses. For example,
to list the pairs with no suggested insertion, run this in PowerShell.

```powershell
if (!$report.ok -or $report.seamStatus -ne 'complete') { throw 'Incomplete seam inspection' }
$seams = @($report.issues | Where-Object { $_.code -eq 'sealed-seam' })
$seams | Where-Object { @($_.insertionCandidates).Count -eq 0 } |
    Select-Object sector, surface, otherSector, otherSurface, edgeContacts
```

On the 17 tested missions RED found **453 surface pairs** with 634 edge
contacts. Multiple faces can use the same edges. Grouping the two segments
by their endpoint coordinates within each mission gives **237 distinct
segment pairs**, ignoring direction and side order. Scanning the CND
geometry in memory and the converted NDYs gave the same face and edge
addresses and candidate classifications. All
772,336 directed room edges had a reverse, and all 25,691 portal pairs had
matching outlines. A report can therefore point to a T-junction between two
closed rooms. It does not establish that the player can fall through a wall.

| Observations on a pair | Pairs | First check |
| --- | ---: | --- |
| Exact only | 246 | Look for an existing corner partway along an axis-aligned edge. |
| Approximate only | 165 | Check the distance between the proposed corner and the actual edge. |
| Both kinds | 6 | Inspect each target edge separately. |
| No insertion | 36 | Each short edge shared an endpoint and was shorter than 0.002 units. |

For example, in `05_lag`, sector 12 face 2 edge 1 meets sector 16 face 4
edge 2. The donor is about 0.000455 units off the latter edge. Reversing
the sector list **in memory** across the set produced 462 pairs, with 380
in common. All 246 exact-only pairs were present both ways. The
[legacy test](headless_validation.md#bounded-sealed-seam-diagnostics)
takes its plane and line from the first side, so renumbering rooms can
change which near matches it reports.

A narrow face can fit inside the 0.002-unit tolerance even when it turns
a sharp corner. For example, in `02_riv`, sector 1027 face 9 and sector
1029 face 5 meet at almost 90 degrees. Every point of the second face
lies within 0.001312 units of the first plane. Reversing the test puts
the farthest point about 0.726 units from the new reference plane.
Of the stock reports, 26 pairs had an acute angle above 11 degrees
between their polygon area vectors, ignoring winding. All 26 dropped
out in reverse order.

For the 73 stock-only pairs, reversing the test left seven without a
usable reference plane. Another 22 failed the plane distance test, 30
had no long enough reference edge among the contacts, and 14 failed
the line distance test. Check both faces before acting on an approximate
candidate. The validator does not apply a separate angle cutoff.

On disposable copies the editor's core pass with **Exact Corners Only**
made 101 insertions and left 207 pairs. **Include Approximate Corners**
from the same originals made 206 insertions and left 46 pairs. It cleared
410 original pairs and exposed three more. The 46 reports describe 51
contacts on 25 distinct segment pairs. At these contacts, 144 of the 204
endpoint projections landed on or beyond a segment end. Five more missed
the line tolerance. The remaining 55 were within 0.002 units of an existing
endpoint. Repeating the operation cannot add a corner in these cases.

Neither trial broke a portal outline, moved an original
vertex or changed existing UVs, light colors or placed COG arguments.
These were in-memory checks. Keep the original and review visibility
before [exporting a change](#visibility-and-layout). The agent's
`conformSeams` patch is limited to JK and MotS.

## Retained data

- Sound preloads, ordered resources, unused templates and spare capacity survive an unrelated
  edit. Mounted inventory scripts keep their global defaults. Short COG calls continue to
  inherit omitted trailing arguments. Newly supplied dependencies can add rows.
- A level with explicit empty Lights or Layers sections keeps them on repeated exports with
  those sections enabled. This keeps the saved project and its recovery copy consistent.
- The [native import section](formats/sed_binary_format.md#ijny) keeps the original NDY text,
  including comments, up to 32 MiB. Keep the project private if that text contains private
  information. Older editors may discard this extension on save.
- RED checks the world slots and geometry before reusing original portal distances, surface
  normals, bounds, collision boxes, centers, radii and sector vertex order. A matching
  high-intensity surface light survives an unrelated edit. New values still use the chosen
  export limits.
- Material and UV edits retain the precomputed visibility (PVS) block. Editing a shared UV
  creates a new slot for that corner. An untouched face can still use the original value.

## Visibility and layout

An imported PVS table describes a particular layout. RED blocks a geometry export that would
silently reuse the wrong table. Keep an original copy. Choose one of these paths when testing
an intentional layout change.

- In the editor, use **Export As…** and check **Omit Indy PVS**. It applies to that export
  only. The project still holds the original visibility data.
- In a CLI or MCP patch, put `{"op":"removeIndyPvs"}` before the geometry operations.
  Review `editReports` for the byte count. This removes the section from the resulting copy,
  including a new native working project. Leave it out if the source has no PVS.

[Jones3D EX](https://github.com/seelenkuchen/Jones3DEX/blob/989d5546cf05f5151c3e00855424035fc039ca18/src/Libs/sith/Engine/sithRender.c#L479)
has a traversal path for a world without PVS. RED has no visibility compiler. Check rendering,
frame time and the target engine before distribution.

Use `red-agent new room.ndy ijim` to start a test room without a visibility table. To fit a
texture over one face, send `{"op":"fitSurfaceTexture","sector":0,"surface":0,"uvCoordinateSpace":"normalized"}`.
For a mission, inspect the existing sectors and material slots first. Check the
[room and lighting operations](agent_design.md#geometry-material-uv-and-vertex-light) for supported edits.

Some maps have COG parameters that could refer to a newly appended sector or surface. Supply the
matching script archive under `resourceArchives` with its SHA-256. Validate that the parameters
are safe before adding rooms. Set `resolveExportDependencies` to `false` when you want a direct
export to use the same document-only capacities as a conversion through a native project. This
keeps the script check active. Review dependency changes independently before packaging.

## Playtest a rebuilt CND

After exporting the NDY, compile a **new** CND with Urgon. Keep the file
outside the game installation. A texture-only edit can also come from a
[Prism patch](prism.md#playtest-an-indy-material). Use your own licensed
game data and a trusted edit.

The [OpenJedaii desktop player](https://github.com/CodaLilitari/OpenJedaii/blob/main/docs/INDY.md)
can inspect the file directly. To play it, install the optional Indy game module
beside the player. This is an external test, separate from RED's JKL test action.

For a Canyonlands example, set `$player` to the absolute path of the Windows
`openjkdf2-64.exe` or Linux `openjkdf2` executable. Set `$game` to the folder
with all three GOBs and `$edit` to the new CND. Use a clean working directory.

~~~powershell
$stock = & $player -indy --data $game --inspect --level 00_cyn.cnd --surface 626 --route 72 70 | Out-String | ConvertFrom-Json
$trial = & $player -indy --data $game --inspect --file $edit --surface 626 --route 72 70 | Out-String | ConvertFrom-Json
$stock, $trial | Format-Table level, source, sectors, surfaces
$stock.material, $trial.material | Format-Table slot, name, format, width, height
$trial.route.sectors -join ' -> '
~~~

The compiled world numbers surfaces globally. In the original Canyonlands,
sector 72's local surface 1 is world surface 626. Its material slot is 58.
The directed route from 72 to 70 passes through 71. A portal path alone
cannot tell you whether a script or collision will allow movement. After
topology edits, recheck indices before comparing the two worlds.

To play the copy, run `& $player -indy --data $game --file $edit`. The
mission comes from the CND header. The filename on disk can be different.
The player reads the selected CND in place and uses a separate test profile.
For a stock comparison, replace `--file $edit` with `--level 00_cyn.cnd`.
Use a new writable `--user-dir` for each run when comparing startup behavior.

For [agent tests](https://github.com/CodaLilitari/OpenJedaii/blob/main/docs/OPENJKDF2_MCP.md#test-a-rebuilt-canyonlands-level),
set the operator's `indy_test_level` to the saved file and check the whole-file
SHA-256 in `engine_doctor`. Use the same `level` in `indy_inspect` and `indy_run`.
Omit `level_sha256` for stock. For the edit, include that digest and check
`testLevel.readObserved` and `testLevel.gameRead` in the integrated run.
Compare `world.surface` to the inspected slot and check the actual camera
capture before drawing conclusions about a texture or a UV change.

### Compare a trigger with the running game

[OpenJedaii MCP 1.10](https://github.com/CodaLilitari/OpenJedaii/blob/main/docs/OPENJKDF2_MCP.md#compare-a-whole-level-with-red)
can observe every mission COG at world open. In `indy_run`, request `cog_links: true` for the
table and `cog_index` for an optional handler trace. Keep the private session's `cog-links.json`
and `cogLinks.sha256`. For a native test, the Windows and Linux player script below produces
the same format without an MCP server.

Use the [audit request](#audit-placed-scripts) for the **exact NDY that was compiled**, and the
`$player`, `$game` and `$edit` paths above. Set `$tools` to OpenJedaii's `tools/openjkdf2-mcp`
directory. The example uses PowerShell 7, Python 3.11 or later, and a new working directory.
Keep the pages together even when a page contains no bindings.

~~~powershell
$query = $request | ConvertFrom-Json -AsHashtable
$query.limit = 256
$query.offset = 0
$pages = [System.Collections.Generic.List[object]]::new()
do {
    $json = $query | ConvertTo-Json -Depth 5 -Compress
    $page = $json | red-agent cog-links $level - | ConvertFrom-Json
    if ($LASTEXITCODE -ne 0 -or !$page.ok) { throw $page.error }
    $pages.Add($page)
    $query.offset = $page.nextOffset
} while ($null -ne $query.offset)
ConvertTo-Json -InputObject $pages -Depth 14 -Compress |
    Out-File -LiteralPath ./red-pages.json -NoClobber -Encoding utf8NoBOM
$runner = Join-Path $tools 'tests/live_indy_player.py'
$compare = Join-Path $tools 'compare_indy_links.py'
$run = python -B $runner --player $player --data $game --gameplay --test-file $edit --cog-index 15 --cog-links ./game-links.json |
    Out-String | ConvertFrom-Json
if ($LASTEXITCODE -ne 0 -or !$run.ok) { throw $run.error }
python -B $compare --game ./game-links.json --sha256 $run.cogLinks.sha256 --red ./red-pages.json
~~~

The comparison checks the game report digest, RED page order and revision, placed slots,
script names and typed indexed parameters. Exit 0 means the fields matched, 1 reports
differences, 2 rejects the input, and 3 means some instances could not be typed. Inspect
`positionalOnly` for compared read-only instances and `untyped` for skipped ones. Each list
shows up to 32 placements, the reference count and the first declaration issue when available.
Keep the source and export digests with the reports. A match leaves source provenance and
permission to edit by name as separate checks.

To check **delivery**, compare `$run.edited.openingCog.messages` (idle) with
`$run.forward.openingCog.messages` (Up). Confirm the sender, source, link ID and message.
A truncated trace cannot prove that an event was absent. For the tested Canyonlands edit,
`rebindCogReference` changed slot 15, `CYN_sparkles.cog`, parameter 1 (`trigger2`) from
-1 to world surface 668. With this particular edit, add `--expect-entered 668` to the
player test. The game must enter that handler once after moving and never at rest.

### Reload a save after an edit

Keep a copy of the CND with the save. For a new experiment, choose a separate
writable `$profile` for each export. In the first run, let the opening finish
and press F5. Close the player, set `$save` to the absolute path of that
trusted save, then run the second command.

~~~powershell
& $player -indy --data $game --user-dir $profile --file $edit
& $player -indy --data $game --user-dir $profile --file $edit --load $save
~~~

New OpenJedaii saves record whether the world came from the game archives
or a particular CND. Changing a single texture can change the CND's SHA-256
even when the mission, surface and slot still match. If the player refuses
a pairing, use the original CND or start the new edit separately. Older saves
can lack this check.

With [OpenJedaii MCP 1.9](https://github.com/CodaLilitari/OpenJedaii/blob/main/docs/OPENJKDF2_MCP.md#continue-an-indy-run),
keep the first session and the same `indy_test_level`, `level`, `level_sha256`
and `step_ms`. Supply `quickSave.resume` as `resume` to a fresh `indy_run`.
Check `loadedSave.readObserved` and `loadedSave.restored`. Compare the CND
hash with `loadedSave.levelSource.sha256` and the save's hash with
`loadedSave.sha256`. The [Prism comparison](https://github.com/CodaLilitari/Coda-Prism/blob/main/docs/runtime.md#matching-an-edited-save)
shows how to repeat the camera movement after the load.

## Evidence and limits

A local check used [Urgon 0.11.0](https://github.com/smlu/Urgon/releases/tag/v0.11.0) to
convert 21 CND entries from two game discs. The 18 distinct sources comprised 17 maps and
one static bank. All 18 passed a gravity change, export and fresh import. Direct edits and
edits through native projects produced identical NDY bytes for every source. A second pass
mounted all three GOBs and reopened the exports with the same resources.

An independent comparison ignored comments, case and whitespace and compared numeric values
at single precision. Only gravity changed in the modeled records. Six larger files exceeded
the built-in preview budget, so this check also covered records beyond the preview. This
exercise covers those NDY files.

Two further comparisons covered all 17 maps. One changed a material, UVs and vertex light. The
other added, translated and textured a box, with explicit PVS removal on the 16 maps that had
one. Four needed the matching game archive to resolve COG argument types. With matching export
settings, each direct edit and native round trip produced identical NDY bytes. The second test
also compared 1,502,554 original data rows after normalization, excluding discarded visibility.

For the script audit, each of the 17 NDYs used its own disc archive. The compiler checked 795
distinct script names counted per map (727 different source digests), with 52 warnings and
zero compiler errors. No script exceeded the inspection budget. All 1,710 placements were
readable. Of these, 65 placements in 13 missions used read-only inspection across 45 scripts.
Their first diagnostics were `duplicateSymbol` (32), `unknownModifier` (31) and
`unsupportedDeclaration` (2). Ten placements repeated a public name. We kept each of the
18 repeated pairs distinct. Every second occurrence resolved to index zero and registered.
Geometry findings remain independent of the script audit.

We compared RED with the [OpenJedaii module](https://github.com/CodaLilitari/OpenJedaii/blob/6da2066221f956f471001adf36f4a80f51ae376f/docs/INDY.md#implementation-and-evidence)
at world opening on Linux and Windows. Script names, public parameter counts and all
13,905 indexed references agreed by mission, placement and parameter. The comparison checked
target kind and index, link ID, mask, registration and event candidacy.

| Placement layout | Placements | Indexed references | Nulls | Registered | Event candidates |
| --- | ---: | ---: | ---: | ---: | ---: |
| Complete schema | 1,645 | 12,810 | 629 | 9,222 | 9,221 |
| Read-only by position | 65 | 1,095 | 8 | 889 | 889 |
| Total | 1,710 | 13,905 | 637 | 10,111 | 10,110 |

One Thing registered with an explicit zero mask. It could never pass the
[mask test](https://github.com/seelenkuchen/Jones3DEX/blob/989d5546cf05f5151c3e00855424035fc039ca18/Libs/sith/Cog/sithCog.c#L1565).
The game added 547 slots beyond the placements in the NDYs. The table covers opening
bindings only.

In a separate [handler check](https://github.com/CodaLilitari/OpenJedaii/blob/cb070e8a4468e2e99948997edc850a8f6436862d/docs/INDY.md#placed-cogs-at-world-opening),
56 of the 65 read-only placements ran a handler in the first three frames. In Solomon's
Mines, slot 110 received two `boarded` messages. The sender indices matched parameters
1 and 0, in that order. The other nine placements listen only for `touched` and
`damaged`. In [gameplay tests](https://github.com/CodaLilitari/OpenJedaii/blob/bf05dde422f1158481ae2447a7ca9479b03ee749/docs/INDY.md#cut-the-nine-vine-and-web-barriers)
on Windows and Linux, all nine barriers responded to contact, opened after a
machete swing and stayed closed in matched runs without a swing. Both sides
retained the expected material cel on reload. These tests used OpenJedaii.
Behavior in the original retail executable remains unverified.

In the Canyonlands test, switching `trigger2` to surface 668 changed just one of the
317 indexed references.
Player thing 0 triggered `entered` at 30,907 game milliseconds on both walks. Leaving the
parameter at -1 produced no link. Linking it to 626 registered the surface, but the same
walk produced no entry there.

For Canyonlands, Urgon rebuilt the material edit in strict mode. Reading the CND back gave the
same visibility data. The headless [Jones3D EX build](https://github.com/seelenkuchen/Jones3DEX/commit/989d5546cf05f5151c3e00855424035fc039ca18)
loaded the edited CND and ended a 935-frame input test in sector 70 with the same state hash
as the original. Both logged opening script warnings.

With the [OpenJedaii game module](https://github.com/CodaLilitari/OpenJedaii/tree/e707f8d9bfac6299cd8147f930e89af0b7493c1b),
the opening returned to the player camera without those script warnings.
The resource probe confirmed the change from slot 58 to 111. A subsequent
[Prism replacement](https://github.com/CodaLilitari/Coda-Prism/blob/main/docs/runtime.md#canyonlands-materials)
changed the size of that material from 256 × 256 to 128 × 128. Matching camera
frames showed the new texture on the walls. The engine still reported unknown
hashes for the two CD archives.

A separate rebuild with no PVS and a new room also loaded. Moving the player into a disconnected
room left cutscene mode active when the stock opening tried to reach the player. For a movement
check only, a private loose script kept the original parameter declarations and returned immediately
from the opening. The player moved 0.248 units inside sector 321 with input and stayed still in
the control run. This isolates movement in the new room. The stock opening still needs its route.

Review `missionPlacement` when a patch moves a Thing between sectors. A `missionNoPortalRoute`
warning means the exported layout has no structural path from the old sector to the new one.
Check cutscenes, trigger positions and AI paths before moving a start.

These checks cover file conversion, selected simulations and a matching camera view.
Campaign completion and the original Windows executable remain unverified. No game assets or conversion programs are
distributed here.
