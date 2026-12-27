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

The GOB stores the full captured MAT under `mat/` or `3do/mat/`. An available indexed colormap goes to `misc/cmp/preview.cmp`. Check the status if external index colors are unavailable. Packed swatches need no palette. Folder names in this review package describe an editing context. Check the original in-game path before building a replacement pack.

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

Save a **new** MAT in Prism. In Model Studio choose that file as **Loose MAT**, point **Loose CMP** at the desired original or edited colormap and choose **Load material**. Check the UV outlines against the changed dimensions. The picker, loaded level, model slots and editor history stay unchanged. For a level, review the result with the usual [material tools](material_authoring.md) and add the approved file to the project explicitly.

A review uses the [UV inspection limits](native_model_uv_inspection.md) of 16 MiB per MAT, 1 MiB per CMP and 4,194,304 preview pixels. If RED cannot parse an unusual or damaged MAT, open the original archive in Prism and use its inspection and repair commands. The review dialog never installs, updates or downloads an executable. Closing it before saving leaves no package. A launch failure leaves an already saved copy available for manual opening.
