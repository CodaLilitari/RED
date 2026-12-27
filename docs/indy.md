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
- An opaque PVS block travels with the project. RED does not regenerate visibility for a
  changed topology. Rebuild or verify the visibility data before making a game package.

## Evidence and limits

A local check used [Urgon 0.11.0](https://github.com/smlu/Urgon/releases/tag/v0.11.0) to
convert 21 CND entries from two game discs. The 18 distinct sources comprised 17 maps and
one static bank. All 18 passed a gravity change, export and fresh import. Direct edits and
edits through native projects produced identical NDY bytes for every source. A second pass
mounted all three GOBs and reopened the exports with the same resources.

An independent comparison ignored comments, case and whitespace and compared numeric values
at single precision. Only gravity changed in the modeled records. Six larger files exceeded
the built-in preview budget, so this check also covered records beyond the preview. This
exercise covers those NDY files. It does not verify CND reconstruction, changed topology,
script execution or gameplay. No game assets or conversion programs are distributed here.
