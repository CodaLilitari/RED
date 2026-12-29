# Per-Surface Ray-Traced Lightmap-to-MAT Baking (`LIGHT-03`) and JKDF2 Extended RGB / ARCHLIGHTING

This document describes two coupled lighting pipelines in `sed_core`, `red-agent`, and `red-mcp`:

1. **JKDF2 Extended RGB & `ARCHLIGHTING` Pipeline** — full authoring, ray-GI baking, software preview, `.sed`
   persistence, and `VERSION 1` JKL round-trip for JKDF2 levels with `Level::extendedRgbLightingForJk = true`
   (targeting OpenJKDF2 / OpenJedaii, where `sithSurface.c`, `sithRender.c`, and `sithArchLighting.c`
   consume 4-channel `mono R G B` rows and `Section: ARCHLIGHTING` on `0x8` `LEVELGEO` 3DO Things even in JKDF2
   mode).
2. **Per-Surface Ray-Traced Lightmap-to-MAT Baking (`LIGHT-03`)** — baking per-texel direct illumination (including
   3DO static-mesh blocker shadows), sky visibility, emissive surface radiance, and multi-bounce diffuse GI multiplied
   by tiled base MAT albedo into deduplicated 16-bit `RGB565` `.mat` textures (and optional RGBA8 PNG sidecars for
   JKGM), with exact non-destructive restoration via the `.sed` `sbak` section.

---

## 1. JKDF2 Extended RGB & `ARCHLIGHTING`

### Eligibility gate (`supportsArchLighting`)

`sed::level::supportsArchLighting(const sed::Level& level)` returns `true` when:

- `level.kind == ProjectType::MOTS`, **or**
- `level.kind == ProjectType::JKDF2 && level.extendedRgbLightingForJk`.

Plain retail JKDF2 levels (`extendedRgbLightingForJk == false`) remain strictly guarded: ARCH authoring, `arch-bake`,
and 4-channel RGB JKL export continue to refuse or downgrade to scalar mono as required by retail `JK.EXE`. The
Consistency Checker still emits `jk-extended-rgb-non-retail` whenever `extendedRgbLightingForJk` is enabled on a JKDF2
project so non-retail targeting is always explicit.

### JKL export & lossless import

When `level.kind == ProjectType::JKDF2 && level.extendedRgbLightingForJk`:

- `GEORESOURCE` surface rows emit MotS-style 4-channel `mono R G B` corner lighting so OpenJKDF2 sets
  `SITH_SURFACE_1000000` and enables `sithRender_WorldDrawsStoredRGB()`.
- `THINGS` rows emit positional `archlightIdx` (`aArgs[10]`) when `ARCHLIGHTING` records are present, and
  `Section: ARCHLIGHTING` is emitted at the end of the file.
- Exported JKLs carry a `# SED_JK_EXTENDED_RGB 1` comment marker in `HEADER` so reloading the JKL restores
  `ProjectType::JKDF2` with `extendedRgbLightingForJk = true` without breaking MotS auto-detection on genuine MotS
  JKLs. Callers reading hand-edited JKLs without the marker can also pass `JklLoadOptions::preserveJkExtendedRgb = true`.
- Without the marker and that option, 4-channel rows are read as a MotS level: a MotS level without `ARCHLIGHTING`
  looks the same. To open a colored Jedi Knight level from another tool, add the marker line to its `HEADER` first.

### 3DO static-mesh direct shadows (`cast3doDirectShadows`)

Both `bakeLighting` (`transport: "ray"`) and `bakeSurfaceLightmapsToMat` accept `cast3doDirectShadows: true`:

- Static `0x8` (`SITH_TF_LEVELGEO`) / `0x04000000` 3DO meshes resolved from `resourceRoots` / `gobs` are compiled into
  a triangle BVH (`RayLightingBlocker` list).
- Direct light shadow rays test BOTH world solid/light-blocking surfaces AND the 3DO blocker BVH, allowing 3DO
  columns, piers, arches, and beams to cast crisp direct shadows onto world surfaces and other `0x8` architecture.

### Multi-bounce ray-GI `ARCHLIGHTING` (`arch-bake` / `sed_arch_bake`)

`sed::level::bakeRayArchLighting(...)` traces multi-bounce world diffuse GI, direct lights (with world + 3DO blocker
occlusion), sky visibility, and `FULLYLIT` emissive radiance onto every vertex of target `0x8` 3DO Things and writes
the resulting per-vertex RGB into `Level::motsArchLighting` (`MotsArchSampleOrigin::BakedRayGiV1`).

```text
red-agent arch-bake <level.sed|level.jkl> <request.json|-> [new-output.sed|new-output.jkl]
```

Supported profiles:

- `"ray-gi-v1"` (default): multi-bounce diffuse GI + direct lights + 3DO blockers + sky + emissive.
- `"source-points-world-occluded-v1"`: direct lights occluded by opaque world faces.
- `"source-points-v1"`: direct lights without world occlusion.

Without `[new-output]`, `arch-bake` plans and reports per-Thing mean RGB and ray counts without writing.

---

## 2. Per-Surface Lightmap-to-MAT Baking (`LIGHT-03`)

### Why lightmap-to-MAT works on low-poly geometry

Sith world lighting is per-corner Gouraud: a large 4-vertex floor under a 3DO column or dramatic window cannot hold an
interior shadow without subdividing geometry (risking the 24-vertex-per-surface limit and adjoin fragmentation).
`bake-lightmap-mat` (`sed_bake_lightmap_mat`) bakes high-resolution ray-traced lighting directly into a dedicated
16-bit `RGB565` `.mat` per target surface (deduplicated by content SHA-256), while keeping the floor at 4 vertices.

### Algorithm

For each selected solid non-sky surface:

1. **Pre-bake UV/MAT backup (`sbak`)**: captures the original tiled material name, `texVertices` (UVs and stored
   Gouraud colors), and `lightMode` via `surface_texture_bake` (`SedSurfaceBakeSectionType = "sbak"`). Re-baking an
   already-baked `.sed` automatically preserves its original `priorBackups` entry so `--restore` always recovers the
   true pre-bake state. For `.jkl` workflows, `backupPath` writes a create-only external `.sbak` file (refusing to
   overwrite any existing file), and chained `.jkl` re-bakes pass the previous backup via read-only `priorBackupPath`
   alongside a fresh `backupPath`.
2. **Tangent-space planar chart & resolution**: projects the surface polygon into an orthonormal tangent frame with
   power-of-two dimensions (`16..2048`) derived from `texelsPerJku` or explicit `overrideWidth`/`overrideHeight`.
3. **Per-texel ray-traced irradiance**:
   - Samples the tiled base MAT albedo using the surface's original affine UV mapping. In JK and MotS levels a base MAT
     over 256 pixels repeats after 256 units, as in the game.
   - Evaluates direct point/spot/sun lights with world + optional 3DO blocker shadow rays (`cast3doDirectShadows`),
     hemisphere sky visibility, `FULLYLIT` emissive surface radiance, and multi-bounce diffuse GI (reusing the world
     ray-lighting BVH and converged radiosity field), with configurable `1×1`..`4×4` stratified supersampling.
   - Applies optional `exposure`, `ambientFloor`, and tone-mapping (`"clamp"` matching `rdCache.c:739–760`, or
     `"reinhard"` `c / (1 + c)`).
   - Multiplies base albedo × irradiance per texel.
   - Dilates boundary texels across exterior polygon margins (`edgeDilationPixels`, default `2`) to prevent bilinear
     seam bleeding.
4. **Engine UV-domain & mipmap contract (`std3D_GetValidDimension`)**:
   - OpenJKDF2, OpenJedaii and JKWeb clamp texture UV denominators to `min(dim, 256) << mipmap_level`
     (`std3D.c:4126`, `rdCache.c:683–695`). The original software renderer counts every pixel.
   - Whenever `width > 256` or `height > 256`, the baker **automatically enforces `1` stored mip level**
     (`oversizedSingleMipEnforced: true`) and maps the surface to `[0..min(width, 256)] × [0..min(height, 256)]` texture
     units, so the game shows the result once without cropping or mip-level drift. A normalized Level stores the same
     mapping divided by the full width and height. DroidWorks and Infernal Machine levels count every pixel instead, so
     the result covers `[0..width] × [0..height]`. In OpenJedaii's
     [enhanced DroidWorks mode](droidworks.md#original-and-enhanced-graphics) a result over 256 pixels repeats. Use
     `overrideWidth` and `overrideHeight` of at most 256 if the mission should look right there too.
   - Surfaces `<= 256×256` keep up to `kRetailMatMipLevels` (`4`) mips (capped at `8×8` minimum mip).
5. **Texture-slot headroom accounting (`STD3D_MAX_TEXTURES = 4096`)**:
   - Every stored mip level consumes one slot in the engine's `4096`-slot 3D texture table.
   - Reports `slotBudget` (`existingTextureSlots`, `addedTextureSlots`, `projectedTotalTextureSlots`,
     `exceedsStd3dMaxTextures`) and emits a warning when the projected total exceeds `4096`.
6. **Content-addressed output & surface update**:
   - Emits deduplicated 16-bit `RGB565` `.mat` files named `<prefix><sha256_prefix>.mat` (16-char 8.3/Sith-safe) and
     optional RGBA8 `.png` sidecars (`emitPngSidecar: true`) for JKGM / high-res review.
   - Updates the surface's material and UVs, setting corner colors to unit white `(1, 1, 1, 1)` (or `lightMode = 0`
     `FULLYLIT` when `setFullyLit: true`).

### CLI and MCP usage

```text
# 1. Dry-run plan (writes nothing; inspects shadow fraction and STD3D slot delta)
red-agent bake-lightmap-mat level.sed plan.json

# 2. Apply (writes baked MATs, optional PNG sidecars, and fresh .sed/.jkl with sbak backup)
red-agent bake-lightmap-mat level.sed apply.json level_baked.sed

# 3. Lossless restore to original tiled MAT, UVs, and Gouraud lighting
red-agent bake-lightmap-mat level_baked.sed restore.json level_restored.sed --restore
```

MCP equivalents (`sed_bake_lightmap_mat` and `sed_arch_bake`) expose identical domain logic with workspace/resource-root
path admission and optional `operationId` journaling. Run `red-agent schema bake-lightmap-mat` or
`red-agent schema arch-bake` for the exact Draft 2020-12 request schemas.
