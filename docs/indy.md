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
