# Modern Graphics Authoring (Per-Level Fog, JKGM PBR Sidecars, ARGB1555 & High-Res MATs)

RED provides end-to-end authoring, validation, auditing, and preview for the OpenJKDF2-MotS-Fixes Modern Graphics
stack while keeping retail JKDF2/MotS compatibility explicit and separate.

Core logic lives in Qt-free `sed_core` (`level_fog.{hpp,cpp}`, `jkgm_pbr.{hpp,cpp}`, `mat_write.{hpp,cpp}`,
`software_snapshot.{hpp,cpp}`) and is exposed identically through `red-agent` CLI, `red-mcp` stdio tools, and
**Tools > Material Authoring**.

## 1. Per-Level Depth Fog (`misc/fog.json`, `schemaVersion: 1`)

OpenJKDF2-MotS-Fixes loads per-level atmospheric depth fog from `misc/fog.json` (maximum size `4 MiB`,
`sithFog.cpp`). RED parses, validates, evaluates, scaffolds, and previews the exact engine contract via
`red-agent fog-author` and MCP `sed_fog_author` (schema topic `fog-author`).

### Engine Profile & Override Precedence

Each entry under `levels["<map>.jkl"]` (matched case-insensitively by JKL basename) carries:

- `enabled` (`bool`), `mode` (`"linear"`, `"exp2"`, or `"off"`), `radial` (`bool`)
- `color`: `[r, g, b]` in `[0, 1]` or `[0, 255]` (if any channel exceeds `1.0`, all three divide by `255.0`)
- `start` (`[-10000, 10000]` JKU), `end` (`[0.001, 10000]` JKU), `density` (`[0, 10]`)
- `maxOpacity` (`[0, 1]`), `skyFogFactor` (`[0, 1]`), `emissiveAttenuation` (`[0, 1]`), `transitionSec` (`[0, 10]`)
- `skyMaterials`: material basenames weighted by `skyFogFactor` (in addition to `CEILING_SKY` / `HORIZON_SKY` flags)
- `excludeMaterials`: material basenames completely exempt from depth fog (`fogFactor = 0`)

Per-camera overrides merge strictly in engine order (`sithFog.cpp`):

1. Level `base` profile
2. Matching `heightZones[]` (`minZ <= cameraZ <= maxZ`, applied in array order)
3. Matching `sectors{"4-9": {...}, "12": {...}}` (single sector ID or inclusive `lo-hi` range)
4. `underwater{...}` when the camera sector carries `SECF_Underwater`

### Level-Aware Scaffolding, Validation & Preview

- **`scaffold`**: Inspects a `.jkl`/`.sed`/`.jed` level, auto-detects `skyMaterials` from `CEILING_SKY` and
  `HORIZON_SKY` surfaces, auto-populates an `underwater` override when any sector has `SECF_Underwater`, and applies
  one of five named presets (`mist`, `canyon`, `underwater`, `horror`, `clear`) plus optional `base` field overrides.
- **`validate`**: Verifies JSON structure, `schemaVersion: 1`, `<= 4 MiB` byte cap, field bounds, sector IDs/ranges
  against `level.sectors.size()`, and `heightZones` Z ranges against level sector bounds.
- **`evaluate`**: Resolves the effective `FogProfile` and exact `fogFactor` for a given `{sector, underwater, cameraZ, distance, surfaceClass}` tuple.
- **`snapshot` depth-fog preview**: Pass `"fogJson"` (either a path to `misc/fog.json` or an inline JSON object),
  plus optional `fogLevelKey`, `fogSector`, and `fogUnderwater`, to `red-agent snapshot` / `sed_snapshot`. A
  post-raster depth-fog composite pass shades normal, sky, and excluded pixels identically to `sithFog.cpp`.

```json
{
  "schemaVersion": 1,
  "action": "scaffold",
  "levelPath": "jkl/my_map.jkl",
  "preset": "canyon"
}
```

```text
red-agent fog-author fog-scaffold.json misc/fog.json
red-agent fog-author fog-validate.json
```

Output publication is create-only and refuses existing files (exit `5`) or configurations with validation errors.

## 2. Modern Graphics JKGM PBR Sidecars (`jkgm/materials/<pack>/metadata.json`)

OpenJKDF2 Modern Graphics replaces stock MATs with PNG PBR textures declared in
`jkgm/materials/<pack>/metadata.json` (root array key **`"materials"`** — note that `"replace"` is rejected by
`jkgm.cpp` and flagged by RED). `red-agent jkgm-pbr` and MCP `sed_jkgm_pbr` (schema topic `jkgm-pbr`) cover four
actions:

### Actions

1. **`signature`**: Computes the exact `jkgm_get_tex_hash` MD5 (`jkgm.cpp`) for every cel (or a chosen `cel`) of a
   16-bit or 8-bit indexed MAT:
   - Hashes little-endian `uint32 width`, `uint32 height`, and tightly-packed mip-0 `uint16` pixel words.
   - For 16-bit MATs (`is16bit != 0`), hashes raw 16-bit pixel bytes directly.
   - For 8-bit indexed MATs (`is16bit == 0`), converts through the provided CMP palette using `jkgm.cpp`'s exact
     channel packing (`RGB565` when `alpha_en & 1` is set; `ARGB1555` with index `0` transparent otherwise).
2. **`scaffold`**: Converts an 8-bit indexed (or 16-bit) MAT + CMP into a ready-to-load JKGM PBR pack:
   - Decodes the albedo PNG (`<subdir>/<stem>_albedo.png`).
   - Detects CMP row-0 fullbright palette entries (`cmpFullbrightIndices`) and extracts only glowing texels into an
     `emissive_map` PNG paired with unclamped HDR `emissive_factor` (default `[2.0, 2.0, 2.0]`, configurable).
   - Optionally synthesizes a Sobel tangent-space **OpenGL `+Y`** `normal_map` PNG (`generateNormal`, `normalStrength`)
     and luminance-derived `roughness_map` PNG (`generateRoughness`).
   - Emits canonical `metadata.json` populated with both `replaces` virtual path and exact `replaces_signatures` MD5.
   - Writing to an output directory is create-only across every planned file (refuses exit `5` if any target exists).
3. **`validate`**: Validates `metadata.json` fields (`albedo_map`, `emissive_map`, `normal_map`, `roughness_map`,
   `metallic_map`, `displacement_map`, `albedo_factor[4]`, unclamped HDR `emissive_factor[3]`, `roughness_factor`
   in `[0.04, 1.0]`, `metallic_factor` in `[0, 1]`, `displacement_factor`, `constant_albedo`, `replaces`,
   `replaces_signatures`), rejects path traversal (`..` / absolute paths), verifies referenced PNG files decode cleanly,
   and audits tangent-space `normal_map` PNGs for unit length, `+Z` hemisphere dominance, and **OpenGL `+Y` vs
   DirectX `-Y`** green-channel convention against the paired albedo gradient.
4. **`audit-level`**: Audits every unique level surface material and lighting budget against the Modern Graphics
   renderer contracts:
   - Runs `std3D_sceneInferPbrDefaults` heuristics (`std3D_scene.c`) and flags misleading MAT names (e.g. a stone or
     brick wall whose filename triggers metallic/emissive/water tokens, or a sky MAT that lacks sky flags) unless
     overridden by an explicit JKGM sidecar.
   - Checks unique level material count against the Vulkan Phase 3 RT texture atlas ceiling (`VK_RT_ATLAS_MAX_TILES = 1024`).
   - Reports outdoor sky-sun gating (`CEILING_SKY` / `HORIZON_SKY` sectors and indoor sectors adjoined to sky).
   - Reports level light counts against the `16` RT shadow-casting light and `64` GL point-light caps.

```json
{
  "schemaVersion": 1,
  "action": "scaffold",
  "matPath": "mat/panel_lamp.mat",
  "cmpPath": "misc/cmp/dflt.cmp",
  "matName": "mat/panel_lamp.mat",
  "emissiveFactor": [2.5, 2.0, 1.5]
}
```

```text
red-agent jkgm-pbr scaffold-req.json jkgm/materials/my_pack
red-agent jkgm-pbr validate-req.json
red-agent jkgm-pbr audit-req.json
```

## 3. 16-bit ARGB1555 Cutout & High-Res (`512²–2048²`) MATs

`mat-create` (`sed_mat_create`), `sed::assets::buildArgb1555Mat`, and **Tools > Material Authoring** now support:

- **`format: "argb1555"`**: Palette-free 16-bit MAT (`ColorMode::RGBA`, 5-5-5-1 bit layout, `alpha_en = 1`) with
  configurable `alphaThreshold` (default `128`, range `1..255`), alpha-weighted resize and mipbox downsampling so
  transparent texel RGB never bleeds into cutout silhouettes, and optional `guardEdges` (`left`/`right`/`top`/`bottom`)
  to clear outer wrap seams on every stored mip.
- **High-resolution MAT ceiling up to `2048 × 2048`**: Power-of-two sides from `8` through `2048` are supported across
  `indexed8`, `rgb565`, and `argb1555`.
- **`std3D_GetValidDimension` 1-mip & 256-unit UV domain rule**: In OpenJKDF2 (`std3D.c`), world UVs normalize against
  a `256`-unit ceiling (`std3D_GetValidDimension`). When `max(width, height) > 256`, RED defaults oversized MATs to
  **1 stored mipmap** and reports `oversizedDimension: true`, `uvDomain: [256, 256]`, and an explicit
  `uvDomainAdvisory` so authors scale UVs against the 256-unit domain rather than raw pixel width. Set
  `"allowOversizedMipChain": true` to opt into keeping multi-mip chains on oversized MATs while preserving the advisory.

## Evidence Scope

Structural core tests (`sed_level_fog_scaffold`, `sed_jkgm_pbr`, `sed_mat_argb1555_hires`), CLI/MCP parity tests
(`sed_agent_modern_gfx_command`, `sed_agent_mcp_parity`, `sed_agent_schema_contract`), and Qt GUI tests
(`sed_app_material_authoring`, `sed_app_tests`) verify JSON parsing, exact `jkgm.cpp` MD5 parity, normal-map polarity
detection, ARGB1555 binary layout, high-res mip clamping, and depth-fog snapshot compositing. Target-engine appearance
still requires verifying packaged assets in the intended OpenJKDF2-MotS-Fixes build.
