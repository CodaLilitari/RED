# Lumen-Grade Agent Level Authoring Standard (7-Gate Workflow)

This playbook encodes the quantitative lessons from Red's 3,680-level Massassi
design study and the 30+ retail traps uncovered while building **Lumen Cistern**
(Stages A through AA). Every gate is backed directly by deterministic `red-agent`
CLI commands and `red-mcp` tools so an agent can build, inspect, critique, and
package retail-safe Jedi Knight / Mysteries of the Sith levels that look and
play far beyond 1997 box-room defaults.

---

## Gate 0 — Scaffold, Budget & MP Headroom

- Start from an explicit container (`red-agent new <level.sed|.jkl> jk|mots`) or
  an audited base document.
- Reserve **at least 32 spare material slots** (`setExtraBuffers {materials: 48}`)
  on multiplayer maps so runtime player skins, sabers, and projectiles never
  exhaust the retail material pool.
- For multiplayer episodes, ensure `episode.jk` carries **`TYPE 2`** (`craft-audit`
  verifies this automatically when `episode.jk` or a GOB is supplied).

## Gate 1 — Volumetric Blockout, Verticality & Traversal Physics

- Build multi-storey layouts with **at least 8–12 distinct floor heights** and
  **>= 45–66 loops per 100 sectors** (avoid dead-end corridors).
- For multiplayer arenas, aim for the Massassi admired spacing of **~12–25 JKU²
  per player start** (`~17 JKU²/start` median) and **<= 5–7 weapons per 100 JKU²**
  across 5–6 distinct weapon classes.
- **Walkability invariants** (enforced by `buildStairs`, `buildSwitchbackStairs`,
  `buildRamp`, and `craft-audit`):
  - Walkable ramp grade **`rise/run <= 0.72`** (`normal.z > 0.82`; retail JK
    slides uncontrollably at `rise/run >= 0.75` / `normal.z <= 0.80`).
  - Stair tread depth **`>= 0.09` JKU** and riser **`<= 0.08` JKU**.
- Use **`remapAxis`** when rescaling storey elevations across connected rooms
  so texture scale stays continuous without hand-editing hundreds of vertices.

## Gate 2 — Architectural Articulation Without Sector Explosion

- Avoid creating dozens of brittle micro-sectors for trim, moldings, and bay
  stonework. Instead:
  - Use **`buildArchitecturalRelief`** to generate mitred bay pilasters (base,
    shaft, corbel, abacus), plinth courses, two-step cornices, chamfered blind
    arches with imposts and keystones, doorway surrounds with fullbright lit
    transoms & hoods, and framed panels/grilles as static `LEVELGEO` 3DO Things
    with **zero extra sectors**.
  - Export rooms for external hero sculpting in `blender-sith` with
    **`export-sectors-model`** (`.obj` or `.3do`, Qt-free).
  - Bring multi-sector hero 3DOs back into JK cleanly with
    **`model-clip-sectors`** (`sed_model_clip_sectors`): clips geometry strictly
    against convex sector boundary planes (interpolating UVs, normals, and vertex
    light), auto-splits every mesh within **`<= 500v / <= 700uv / <= 500f`**,
    optionally sorts walkable `normal.z > 0.8` faces first for retail `collide=3`,
    syncs template `size`/`movesize >= model.radius`, and places per-sector Things.
- When cutting wall lamps, vents, or recessed panels directly into sector walls,
  use **`carveWallFixture`**: cleaves horizontal bands **before** vertical cuts
  on both axis-aligned and angled polygonal walls so adjacent floors/ceilings
  never gain extra vertices (`<= 24` corners), while preserving neighbor UV
  planes and `extraLight`.

## Gate 3 — Seam Closure & Geometry Safety

- Run **`conformSeams`** to eliminate pinhole T-junctions before final texturing
  and lighting.
- Keep every surface strictly **`<= 24` corners** (warn at `>= 18` corners) and
  verify `validate --strict` reports zero structural errors.

## Gate 4 — Material Hierarchy, Mip Hygiene & Non-Destructive UV Audit

- Eliminate **every** visible `dflt.mat` surface (`visibleDefaultMatSurfaces == 0`).
- Keep dominant material share **`<= 40%`** (`topMaterialShare <= 0.40`) using
  distinct plinth, wall field, cornice/trim, floor, and accent materials.
- **Mipmap safety**:
  - Regular MATs: **`<= 4` mip levels** (`JK.EXE 1.01` heap-corrupts on `>= 5` mips).
  - Sky MATs (`SF_SkyHorizon` / `SF_SkyCeiling`): **exactly `1` mip level** (`mips == 1`).
- **Avoid double-tinting**: never apply a heavily chromatic sector/CMP tint on top
  of already-saturated MATs (keep base MATs neutral/low-saturation under tinted
  CMPs, and use `mat-batch-cmp --method requantize` to remap 8-bit MATs while
  isolating lit vs fullbright CMP indices).
- Inspect texel density and UV handedness non-destructively using **`snapshot`**
  with **`"uvDiagnostic": "asymmetric-f"`** (Cogking's 128×128 asymmetric "F" +
  16/32/64/128-texel graduation + `+U`/`+V` arrow overlay; never mutates material
  bindings and works on both textured and greybox levels). Keep texel density
  consistent within `+/-25%` of the level median (`tpu`).

## Gate 5 — Contrast-Driven World & Raytraced 3DO Lighting

- Never ship flat-bright (`medianCornerLight >= 0.85`) rooms. Target the Massassi
  admired lighting envelope:
  - **Median corner light**: `0.30–0.70` (admired median `~0.50`)
  - **Shadow surface share (`< 0.35`)**: `>= 15%` (admired `29–37%`)
  - **Dynamic contrast (`p90 - p10`)**: `>= 0.35` (admired `~0.61`)
  - **Within-surface falloff gradient**: `>= 0.08` (admired `~0.13`)
- Keep playable dry sector ambient **`>= 0.25–0.30`** so players and 3DOs never
  collapse into unreadable black silhouettes, and keep adjacent portals near 3DOs
  within **`|ambientA - ambientB| <= 0.05`** (or clip 3DOs per sector).
- Inspect `craft-audit`'s **`lightSubdivisionTargets`** (ranked interior-vs-corner
  Gouraud interpolation loss) to cleave or run `shadowCuts` specifically where
  large faces sit beneath close point lights.
- Use **`bakeLighting`** for full-level passes; subsequent **`relightSurfaces`**
  and **`relightLayers`** patches automatically reuse the saved `.sed` bake
  profile (or accept explicit overrides) so local touch-ups never silently reset
  bounce/sky/angle-shading settings.
- Bake realistic contact shadows, direct shadowed scene lights, and sky/wall
  bounce directly onto static architectural 3DOs with **`model-lighting-plan`** /
  **`model-lighting-apply`** using **`worldBake`** (`relativeToSectorAmbient: true`),
  so retail JK's additive `sectorAmbient + v_intensity` integrates 3DO piers,
  arches, and balustrades seamlessly into the lit room.

## Gate 6 — Quantitative Craft Gate & Packaging

- Run **`red-agent craft-audit <level> [request.json|-]`** (or MCP
  **`sed_craft_audit`**) with the level's GOB/resource roots mounted:
  - Require **`errorCount == 0`** (`0` visible `dflt.mat`, `0` surfaces `> 24`
    corners, `0` sky MATs with `> 1` mip, `0` MATs with `> 4` mips, `TYPE 2` on MP).
  - Aim for **`grade == "lumen"`** (`craftScore >= 80`).
- Run **`red-agent player-view-audit <level> request.json`** (or MCP **`sed_player_view_audit`**) with the same
  archives, and look at every row of `walkThrough`, `inside`, `gapModels` and `overlappingPickups`. `craft-audit`
  measures the rooms; this checks what a player sees and touches in them. See
  [Player view audit](player_view_audit.md).
- Verify COG compilation (`cog-compile --strict`) and archive packaging
  (`package-plan` -> `package-apply`), then inspect baked software and indexed
  8-bit snapshots (`snapshot` with `lighting: "baked"` and `renderProfile: "indexed8bit"`).
