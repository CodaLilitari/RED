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

## Review the result

Save a **new** MAT in Prism. In Model Studio choose that file as **Loose MAT**, point **Loose CMP** at the desired original or edited colormap and choose **Load material**. Check the UV outlines against the changed dimensions. The picker, loaded level, model slots and editor history stay unchanged. For a level, review the result with the usual [material tools](material_authoring.md) and add the approved file to the project explicitly.

A review uses the [UV inspection limits](native_model_uv_inspection.md) of 16 MiB per MAT, 1 MiB per CMP and 4,194,304 preview pixels. If RED cannot parse an unusual or damaged MAT, open the original archive in Prism and use its inspection and repair commands. The review dialog never installs, updates or downloads an executable. Closing it before saving leaves no package. A launch failure leaves an already saved copy available for manual opening.
