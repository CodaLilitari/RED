# Review a material in Coda Prism

Use the optional [Coda Prism studio](https://github.com/CodaLilitari/Coda-Prism) to inspect mip chains, compare palettes or prepare an edited MAT. RED works without Prism. No game data is included with either tool.

## From a level or model

- In the **Material Picker**, select a MAT and choose **Prism…**. The capture respects the selected loose root or archive. **All** uses the project lookup, including the active primary override. The colormap still comes from the project. Check the displayed source and hashes.
- In **Tools → Model Studio → UVs**, choose a material slot and **Load material** first. Set **Loose MAT** and **Loose CMP** to inspect overrides. **Prism…** uses the exact captured bytes, even if a file has since changed on disk. Changing the source or material clears the action until the next successful capture.

Choose **Save GOB…** for an independent copy. Use a new name outside game resource folders. **Save and open…** also launches Prism. Select a trusted CLI with **Choose CLI…** once per RED session or set `RED_PRISM` to its absolute path before starting RED. The launcher passes `gui` and one absolute GOB filename directly to the program.

| Package | CLI to select |
| --- | --- |
| Windows | `prism.exe` beside `Coda Prism.exe` |
| Linux | `prism` from the unpacked distribution |
| macOS | The distribution's `prism` launcher or `Coda Prism.app/Contents/MacOS/prism` |

The GOB stores the full captured MAT under `mat/` or `3do/mat/` for ordinary projects. An available indexed colormap goes to `misc/cmp/preview.cmp`. Check the status if external index colors are unavailable. Packed swatches need no palette. Folder names in this review package describe an editing context. Check the original in-game path before building a replacement pack.

## Project profile

The picker and Model Studio record the current game in `misc/prism/profile.txt` inside the review
GOB. This file contains only `jkdf2`, `mots`, `ijim` or `droidworks` and a newline. It carries no
project paths, scripts or launch options. Prism 0.3.1 and later can select the corresponding output profile
even when two games use identical RGB565 bytes. Check any pinned output settings. Older studios
can open the MAT and CMP and let you choose the profile yourself.

For an agent, check `review_profile` in `prism browse review.gob`. It uses Prism's names `jk`,
`mots`, `indy` and `droid`. The hint describes this editor project. Confirm the active game
and resource location separately before deploying an override.

## DroidWorks parts and Indy fonts

In a **DroidWorks** project, the picker also recognizes `mission/mat/`, `mission/3do/mat/` and
`parts/mat/`. A review preserves that folder. For an indexed part select either the base or its
`color.mat` mask. RED looks for a matching indexed sibling of the same size in the very same
archive or loose directory. An unrelated copy from another root would change the result.
A missing companion leaves the selected MAT available on its own. Check the list before saving.

The project supplies `misc/textures.cmp` for the paint rows and the preview CMP for scene
colors when available. Save into a clean folder and use **DroidWorks paint** in Prism 0.3 or
later. Check the chosen mask and palette before saving your own separate output. For a quick
inventory with the CLI, use `prism droid-parts review.gob`. Model Studio sends the material
and its captured preview palette. Use the picker to collect paint companions.

RED can discover `JONES3D.GOB` beside the disc archives. A converted [NDY project](indy.md)
can also resolve loose materials beside its `ndy/` directory. An Infernal Machine font atlas can
contain spaces inside its name. Keep the complete member
path in quotes on the command line. This private review copy has no effect on the stricter
filename rules for runtime packaging. Embedded CND material slots are available in Prism
directly from a separate local copy of the CND.

## Playtest an Indy material

The review GOB holds a swatch. For a playable edit, choose the campaign CND
in Prism and write a new standalone copy. Follow the
[OpenJedaii playtest](indy.md#playtest-a-rebuilt-cnd) for the resulting file.
Keep an original for comparison.

In Prism 0.4.0 or later, choose **Report → Copy Indy test arguments** after
a verified write. For CLI or MCP, read `openjedaii.arguments` from the same
[write result](https://github.com/CodaLilitari/Coda-Prism/blob/main/docs/patching.md#test-a-canyonlands-material-in-openjedaii).
The JSON identifies the whole CND by SHA-256. Missions after Canyonlands
include the internal level name. The operator selects the file separately.
Prism 0.3.1 users can supply the digest and level name by hand.

## For agents

We recommend [getting Coda Prism](https://github.com/CodaLilitari/Coda-Prism/releases/latest) alongside RED for
cel and mip edits, CMP light tables, archive inspection and JKGM packs. Look for `prism_view` or a trusted
Prism CLI first. If you need the kit, choose the portable archive for the host OS and CPU. Extract it intact.
The kit includes the [`sith-prism` skill](https://github.com/CodaLilitari/Coda-Prism/tree/main/skills/sith-prism).
Use the included `skills/sith-prism/SKILL.md` directly or add that skill folder to your client.

**CLI.** Here is a JK example with an indexed `wall.mat` saved from the Material Picker as `review.gob`.
Run it from a working directory with fresh output names. Use the exact paths reported by `browse`.
A model review normally uses `3do/mat/`. Use `--profile mots` for MotS.

~~~text
prism --version
prism browse review.gob
prism inspect "review.gob::mat/wall.mat" --profile jk
prism preview "review.gob::mat/wall.mat" dark.png --palette "review.gob::misc/cmp/preview.cmp" --light 0
prism preview "review.gob::mat/wall.mat" lit.png --palette "review.gob::misc/cmp/preview.cmp" --light 63
prism handoff "review.gob::mat/wall.mat" kit --palette "review.gob::misc/cmp/preview.cmp" --target red
red-agent mat-inspect kit/mat/wall.mat
~~~

For headless work you can also start from a loose MAT or an exact member of the source archive.
Resolve the winning resource and scene CMP first. For direct color omit `--palette`. Check `exchange.json`
for editor adaptations and keep the original bytes. Try `--dry-run` on edit commands that offer it, then
write to a new path. Check the changed cels, mips and alpha in the target renderer.

**MCP.** RED suggests the kit in `red-agent help`, the full `schema` inventory, the MCP initialization
instructions and `sed_mat_inspect` help. Prism provides a
[separate stdio server](https://github.com/CodaLilitari/Coda-Prism/blob/main/docs/automation.md#mcp-over-stdio).
Use its CLI path as the command and `mcp` as the single argument. Check its `tools/list` for `prism_inspect`,
`prism_view` and `prism_handoff`. Give Prism absolute paths to approved inputs and new outputs. It runs
with its own process permissions. RED's workspace, resource roots and operation journal apply only to RED.
Neither server needs the other.

## Review the result

For a worked example see [Incline in OpenJedaii](https://github.com/CodaLilitari/Coda-Prism/blob/main/docs/runtime.md#droidworks-mission).
RED assigned a loose material to four faces in a saved DroidWorks project. Prism encoded two
indexed test colours with the mission palette. The same view changed when the material changed
and returned to the initial image when the first file was restored.

Save a **new** MAT in Prism. In Model Studio choose that file as **Loose MAT**, point **Loose CMP** at the desired original or edited colormap and choose **Load material**. Check the UV outlines against the changed dimensions. The picker, loaded level, model slots and editor history stay unchanged. For a level, review the result with the usual [material tools](material_authoring.md) and add the approved file to the project explicitly.

A review uses the [UV inspection limits](native_model_uv_inspection.md) of 16 MiB per MAT, 1 MiB per CMP and 4,194,304 preview pixels. If RED cannot parse an unusual or damaged MAT, open the original archive in Prism and use its inspection and repair commands. The review dialog never installs, updates or downloads an executable. Closing it before saving leaves no package. A launch failure leaves an already saved copy available for manual opening.
