# Change Log

## Unreleased

## 0.12.0

- **Bake a room with blinking lamps.** The ray bake now accepts opaque animated MATs with 2 to 16 cels and one
  texture per cel in order. Each cel contributes an equal share of linear light. The original MAT still animates.
  Use a scripted light for a changing pool of light. Color keys, alpha channels and incomplete animations still
  produce a diagnostic. [Ray lighting](docs/lighting.md)
- **Keep colored light after baking.** A floor or cap used to turn an extended-RGB Jedi Knight bake gray. RED now
  adds the floor and applies the cap to each color channel and preserves the separate mono value. Standard Jedi
  Knight levels keep their single light value.

- **See large textures at the size the game shows.** OpenJKDF2, OpenJedaii and JKWeb repeat a MAT after 256 texture
  units, so a 512 × 512 MAT is half as wide and tall there as in the original game. The viewport, Game Preview, UV
  editor, model pictures and Model Studio now show that size. For a level made for the original game, enable **View >
  Render Mode > Large Textures as in the Original Game**. DroidWorks and Infernal Machine projects look as before. UVs
  and exported levels do not change; the `.glb` scene export looks like the view.
  [Large textures](docs/user_guide.md#textures-over-256-pixels)
- **See DroidWorks as in OpenJedaii's enhanced mode.** OpenJedaii draws the missions in software by default and with
  OpenGL in its enhanced mode, where a MAT repeats after 256 units. **View > Render Mode > DroidWorks in OpenJedaii's
  Enhanced Mode** shows that size, and `droidWorksEnhanced` does so in `snapshot`, `overview` and `export-level-glb`.
  Both are off at first. Snapshot and overview receipts now list MATs over 256 pixels for DroidWorks too.
  [Original and enhanced graphics](docs/droidworks.md#original-and-enhanced-graphics)
- **Take snapshots at an engine's size.** `snapshot`, `overview` and `export-level-glb` accept `engineProfile`, such as
  `openjedaii`. Snapshot and overview receipts list the MATs over 256 pixels. Requests without it keep their results.
  The sky check accepts `256` **Pixels/Rev** for a wider horizon in OpenJedaii and JKWeb.
- **Bake over large textures correctly.** The lightmap and decal bakes read a base MAT over 256 pixels at the size
  OpenJKDF2 shows, and in normalized levels a larger result no longer repeats across its surface.

- **Edit missions through the CLI and MCP.** Start a [DroidWorks](docs/droidworks.md) or
  [Infernal Machine](docs/indy.md) room, add or join rooms, fit textures, edit vertex light
  and reposition existing Things. RED preserves imported world indices when appending rooms
  and checks for script references that could silently acquire a target.
- **Choose what happens to visibility.** For an Indy layout change use **Omit Indy PVS** for one
  export or review `removeIndyPvs` in a patch. Unrelated edits retain visibility. NDY sector
  labels now use the separators expected by Urgon, including in compact output.
- **Select OpenJedaii** in the engine profiles or use `openjedaii` in commands. Saved
  settings and the machine-readable engine identifier remain compatible.

- **Keep DroidWorks gravity on export.** RED preserves the mission's 34-row notice and writes a
  full block for new rooms. A short block could make the game reader skip the start of the header.
  Infernal Machine projects also keep empty lights and layers sections across repeated saves
  and document recovery.

- **Preserve Infernal Machine maps during editing.** [NDY projects](docs/indy.md) keep the original
  resource tables, visibility block and unchanged geometry records through native Save and export.
  RED also discovers `JONES3D.GOB` and loose assets beside the `ndy` folder.

- **Keep the project type in Prism.** Review copies from the picker and Model Studio identify the
  game even when an identical MAT could work in several engines.

- **Review DroidWorks parts with their masks.** The Material Picker recognizes mission and part
  folders and can send the selected pair, paint rows and scene palette to [Prism](docs/prism.md).
  Indy font atlases keep their internal spaces. Opening game archives preserves implicit DroidWorks
  script arguments and the level's preload choices.

- **Reopen and export DroidWorks missions.** Direct JKL edits and native RED working copies keep the
  original resource tables, MAT scales, sound preloads, unused templates and unchanged geometry records.
  See [the editing guide](docs/droidworks.md) for a checked first edit and compatibility limits.

- **Check COGs for all four games.** The editor, CLI and MCP now use the measured Infernal Machine and
  DroidWorks verbs and message IDs. [The compiler reference](docs/cog_compiler.md) explains the shared
  parser, Indy table sizes and separate JK/MotS simulation.

- **Review MATs in Coda Prism.** The Material Picker and Model Studio UV inspector can save the selected
  material and its available colormap in a new GOB and optionally open the copy in a user-selected
  [Prism studio](docs/prism.md). The source files and edited level stay unchanged.
- **Find Prism from an agent.** CLI help, schema discovery, MCP and the level and model skills now recommend
  the optional [material kit and skill](docs/prism.md#for-agents) for cel, mip, palette and JKGM work.

- **139 patch operations, 143 `red-agent` CLI commands and 141 `red-mcp` tools.**
- **Thing light places.** The renderer keeps the lights of Things in a list of 32 a frame, and a lamp that comes
  after the 32nd lights nothing. OpenJedaii and JKWeb raised the sector and Thing limits and kept this
  one, so a large room full of lamps meets it first. The new `thingLights` collection of `query` (`sed_query`)
  counts the places a level's Things ask for from each viewpoint, in the engine's order, and names the Things a
  frame leaves without light. [Thing light places](docs/thing_light_budget.md)
- **Level fog for the MotS-Fixes engine.** `fog-profile` (`sed_fog_profile`) writes a level's `misc\fog.json` for the
  distance fog of OpenJedaii: haze, water and height zones, and other fog for sectors or a whole layer. It
  refuses what that engine would clamp, drop or read differently. `fog-check` (`sed_fog_check`) reads an existing file
  by the engine's rules and says what a level gets: the file ignored for one comma, a field skipped for its capitals,
  a sector key dropped, fog that jumps at a doorway. No editor menu yet. [Level fog](docs/level_fog.md)
- **Unified target engine profiles, `STD3D_MAX_TEXTURES = 4096` profiler & 2D heatmap, and JKWeb/JKZone bundler.**
  - Added authoritative engine profile contracts for `retail-jk`, `retail-mots`, `openjkdf2-mots-fixes`, and `jkweb`
    wired into `craft-audit`, `audit-runtime-headroom`, `renderBudget`, `sky-panorama-op`, `package-plan` / `package-apply`,
    and **Tools > Archive and Package Authoring** while keeping retail defaults backward-compatible.
  - Added `engine-budget-audit` (`sed_engine_budget_audit`) to profile exact resident GPU texture cache slots
    (`sum(min(4, mipCount) * celCount)` vs `4,096`), `>256px` multi-mip hazards, WebGL2 `2×` 16-bit→`GL_RGBA8` VRAM &
    double-buffered SHA-256 WASM RAM estimates, worst-case `8,192`-tri flush splits & unique-MAT drawcalls, and
    deterministic top-down 2D diagnostic heatmap PNG export.
  - Added `jkweb-bundle` (`sed_jkweb_bundle`) for episode `.gob`/`.goo` and `-path` mod pack validation/bundling (all 10
    reserved retail episode names, `<= 31`-char basenames, `HOST_TYPES`, `misc/cogstrings.uni`, `MOD_RESOURCE_DIRS`,
    excluded extensions, `MAX_PATH=127`/`MAX_DEPTH=8`/`MAX_MOD_FILES=50,000`, `1 GiB`/`2 GiB` caps, target-aware
    `misc/fog.json` and `jkgm/` bundling/stripping, `1 MiB` deflate P2P transfer estimates, and SHA-256 fingerprints)
    alongside writable/mergeable `models.dat` and 3-field `sabers.dat`.
    [Target engine profiles and JKWeb/JKZone bundling](docs/target_engine_profiles.md)
- **Online SP Co-op audit, 32-player MP flow audit, and OpenJKDF2 MCP 1.3.0 verification bridge.**
  - `coop-audit` (`sed_coop_audit`) audits JK/MotS levels against OpenJedaii `jkCoop` contracts
    (`episode.jk TYPE 1`, `NOEASY/NOMED/NOHARD` Thing-flag hygiene, `sithThing_AddSharedStarts` 32-player ring,
    `jkCoop_FindSafeRespawnSpot` 8-point `0.22u` ring + `0.20u` downward floor ray, `SITH_AF_BOSS` `+50%` HP tables,
    quest bins `43..56`, goal bins `100..149` with MotS `120..140` weapon-bin collision detection, one-way door/lift/pit
    stranding softlocks, and `-1` friendly-kill hazards), paired with opt-in safe patch op `repairCoopReadiness`.
  - `mp-flow-audit` (`sed_mp_flow_audit`) audits 16–32 player JKWeb MP maps for distinct `walkplayer` clustering,
    exact N×N spawn-to-spawn raycast LOS sightlines, portal-hop connectivity, pickup reachability/spatial parity,
    CTF route symmetry, and `episode.jk HOST_TYPES` + `misc/cogstrings.uni`.
  - `openjkdf2-verify-plan` (`sed_openjkdf2_verify_plan`), `tools/engine-capture/openjkdf2_mcp_bridge.py`, and
    **Tools > Engine Capture…** (`--gfx-preset` selector + **Export MCP 1.3.0 shot pack…**) emit deterministic
    `sed-engine-capture-v1` manifests and paired `classic`/`modern`/`ultra`/`pathtrace` verification plans and grade
    `.ppm.json` / `meanLuma8` / `allBlack` / `RENDERPROBE_JKGM_UPLOAD` / SHA-256 receipts.
    [Co-op, MP flow, and OpenJKDF2 MCP verification](docs/coop_mp_and_mcp_verification.md)
- **JKDF2 extended RGB / `ARCHLIGHTING` pipeline & per-surface ray-traced lightmap-to-MAT baking (`LIGHT-03`).**
  - Completed end-to-end `Level::extendedRgbLightingForJk` support across `arch_lighting`, `arch_authoring`,
    `arch_lighting_clipboard`, `lighting`, `jkl` (4-channel `mono R G B` rows, `ARCHLIGHTING` export/load, and
    lossless `# SED_JK_EXTENDED_RGB 1` re-import preserving `ProjectType::JKDF2`), `sed`, `ray_lighting`,
    `software_snapshot`, `render_lighting_utils`, and `mots_arch_lighting_dialog`.
  - Added optional `cast3doDirectShadows` to ray-traced lighting (`bakeLighting` with `transport: "ray"`) so placed
    static `0x8` 3DO meshes cast crisp direct shadows onto world geometry, and added multi-bounce ray-GI `ARCHLIGHTING`
    baking via `arch-bake` (`sed_arch_bake`, profile `ray-gi-v1`).
  - Added `bake-lightmap-mat` (`sed_bake_lightmap_mat`) to bake per-texel direct lights (with 3DO blocker shadows),
    sky visibility, emissive radiance, and diffuse GI multiplied by base MAT albedo into content-addressed 16-bit
    `RGB565` `.mat` textures (enforcing 1 stored mip and `[0..256]` UV domain for `>256px` MATs, reporting
    `STD3D_MAX_TEXTURES = 4096` slot deltas, emitting optional RGBA8 PNG sidecars, and supporting lossless `--restore`
    via `sbak`).
    [Lightmap-to-MAT baking](docs/lightmap_mat_baking.md)
- **Modern Graphics authoring (`fog-author`, `jkgm-pbr`, ARGB1555 & high-res MATs).**
  - Per-level depth fog (`misc/fog.json`): `fog-author` (`sed_fog_author`) makes a level's first fog from one of five
    presets, with `skyMaterials` from its sky surfaces and `underwater` fields for its underwater sectors, and answers
    what fog one camera state gets. `snapshot` (`sed_snapshot`) draws a file's fog into its picture with `fogJson`.
    Both read the file the way `fog-check` does. The 3D view of the editor does not draw this fog yet.
  - JKGM PBR sidecar pipeline (`jkgm/materials/<pack>/metadata.json`): `jkgm-pbr` (`sed_jkgm_pbr`) validates metadata
    and OpenGL `+Y` tangent-space normal maps, computes exact `jkgm.cpp` `replaces_signatures` MD5 digests for 8-bit and
    16-bit MATs, audits levels against `std3D_sceneInferPbrDefaults` misleading names, Vulkan Phase 3
    `VK_RT_ATLAS_MAX_TILES = 1024`, sky-sun gating, and `16` RT shadow / `64` GL light caps, and scaffolds 8-bit MAT+CMP
    textures into PBR PNG packs with row-0 fullbright emissive extraction and HDR `emissive_factor`.
  - 16-bit ARGB1555 cutout & high-res (`512²–2048²`) MAT authoring: `mat-create` (`sed_mat_create`),
    `buildArgb1555Mat`, and **Tools > Material Authoring** now write palette-free 1-bit cutout ARGB1555 MATs (with
    alpha-weighted mips, `alphaThreshold`, and `guardEdges`) and support up to `2048×2048` textures while defaulting
    `>256` px MATs to 1 stored mip with a `std3D_GetValidDimension` 256-unit UV domain advisory.
    [Modern Graphics authoring](docs/modern_graphics_authoring.md)
- **Player view audit.** `player-view-audit` (`sed_player_view_audit`) checks a Jedi Knight or MotS level from the places
  a player can reach. It finds models they can see through or get inside, walls that do not stop them, pickups that
  share a spot and stored model light that is lost with distance. For MotS it also lists the Things that the original
  game lights differently. No editor menu yet.
  [Player view audit](docs/player_view_audit.md)
- **Outdoor windows.** Many small rooms can look into one large outdoor room through windows that share one far face,
  as viaducts, street circuits and canyon roads need. `addOutdoorSector` makes the room and `openOutdoorWindows` opens
  the windows. RED used to refuse to save such levels ("surface has multiple adjoins"). It now keeps the arrangement
  through saving, cutting, merging, extruding, moving and deleting, lights it in every baker, and checks it. JK and MotS
  only. [Outdoor windows](docs/agent_workflow.md#outdoor-windows) ·
  [How the engine treats them](docs/knowledge/levels/outdoor_windows.md)
- **Roads.** `buildRoad` turns a list of places into a road of convex rooms along a smooth line: box, canyon, arch or tube,
  banked bends, curbs, textures that run on without a break, windows onto an outdoor room, and closed loops without a
  seam. It opens into existing rooms and reports headings for gates and signs. [Roads](docs/agent_workflow.md#roads)
- **Race scripts.** The `swoop-race` set in the COG template library adds laps, split times, a starting grid, boost
  plates, results and a sprint course to any road, for one player or several. It works with the library's swoops as they
  are. `swoopAssistant` and `raceAssistant` place and wire the scripts, and `buildRoad` sets down bikes, gates and lamps by
  their distance along the road. [Swoops and races](docs/agent_workflow.md#swoops-and-races) ·
  [COG templates](docs/cog_templates.md)
- **Can this level be raced?** `ride-audit` (`sed_ride_audit`) checks a level against the rules of RED's swoop scripts:
  openings that the swoop takes for walls, faces that let players fall out of the level, unmarked ground, player starts
  and parked bikes. Given a lap, it also rides it and reports ledges, low ceilings, narrow places, gaps and missing
  ways. [Ride check](docs/agent_workflow.md#check-whether-a-level-can-be-ridden) ·
  [Building a track](docs/knowledge/levels/swoop_tracks.md)
- **Fix: saved levels keep their animations, sprites and sound classes.** Saving a finished JKL without the game's
  archives at hand dropped every listed animation and most sprites, models and sound classes, because only puppets, sound
  classes and scripts name them. Those rows and their slots now stay unless a complete scan shows that nothing uses them.
  A sprite or animation that does not exist is no longer listed, because the game refuses a level that lists one; a
  warning names it. [Resource lists](docs/agent_workflow.md#resource-aware-export-preservation)
- **Fix: swoops for players who have died once.** In multiplayer, a joiner who had been killed could not mount a swoop
  again for the rest of the match, and a host who had been killed stood upright in his on everybody else's screen. The
  scripts asked for the health of the other players, which the game leaves at 0 after a first death. Nine of the
  Demolition arena hazards, the boost gates among them, ignored such players for the same reason. All of them judge
  other players by their flags now. Delete the old scripts and copy the sets again to get them into a project.
  [Is another player alive?](docs/cog_templates.md#is-another-player-alive)
- **Fix: messages between scripts in the COG runtime.** They arrive with sender type 9 and the source, as in the game.
  Scripts that check the sender, such as RED's swoops, used to turn them away there.
- **Fix: building RED on a Mac.** The MotS lighting code read numbers with a function that Apple's C++ library does not
  have yet, so RED 0.11.0 did not compile there. It uses RED's own reader now.
- **Fix: the render budget on long rows of rooms.** The `renderBudget` query followed each portal with a call of its
  own, so a view through a long corridor ran out of stack and stopped `red-agent` without a report. In a Linux build
  that happened past 200 rooms on a 1 MiB stack, the default size on Windows, and past 1,600 on Linux's own 8 MiB. The
  chain of rooms is kept in a list now, and a 20,000-room view is counted on either.

## 0.11.0

[Download RED 0.11.0 for Windows x64 and Linux x86_64](https://github.com/CodaLilitari/RED/releases/tag/v0.11.0).

- **132 patch operations, 130 `red-agent` CLI commands and 128 `red-mcp` tools.**
- **MotS to Jedi Knight lighting.** `mots-jk-light` (`sed_mots_jk_light`) reduces a MotS world's four-channel surface
  light to one Jedi Knight scalar per corner (`mono`, `luma` or `peak`) and keeps every other byte.
  `model-arch-bake` (`sed_model_arch_bake`) stores a placed Thing's ARCHLIGHTING record as its model's scalar vertex
  light, admitting only records the engines would apply. Both plan first and publish create-only against the reviewed
  hash, from the CLI or MCP. The standalone `red-mcp` build now compiles the MotS lighting commands it serves.
  [MotS to Jedi Knight lighting](docs/mots_jk_lighting.md)
- **Tinted 16-bit promotion.** `mat-convert-16bit` (`sed_mat_convert_16bit`) accepts an optional `tint` `[r, g, b]` that
  multiplies every palette colour before RGB565/ARGB1555 packing, so coloured MotS light can be stored in a texture
  for Jedi Knight, and reports `fullbrightTexelShare` so lamps and panels that glow from the colormap can stay
  indexed. [Promoting an indexed MAT](docs/material_authoring.md#promoting-an-indexed-mat-to-16-bit-with-an-optional-tint)
- **Fix: colour key on promotion.** An indexed MAT is keyed only by its texture's own flag, as in the engine. Shipped
  MotS MATs with a stale nonzero alpha width in their colour-format header were promoted to ARGB1555 with index 0
  transparent, opening holes the game does not draw; they now stay opaque RGB565.

## 0.10.0

[Download RED 0.10.0 for Windows x64 and Linux x86_64](https://github.com/CodaLilitari/RED/releases/tag/v0.10.0).

- **132 patch operations, 128 `red-agent` CLI commands and 126 `red-mcp` tools (`100%` CLI↔MCP parity).** Every
  standalone authoring, asset, lighting, hygiene and inspection command in `red-agent` (including `mots-bake-delta`,
  `item-placement-check`, `projectile-audit`, `cog-templates` and `cog-template-write`) now has a matching named MCP
  tool (`sed_*`), alongside corresponding Qt6 `View`, `Edit`, and `Map` menu actions.
  [Agent parity](docs/agent_parity.md) · [Agent workflow](docs/agent_workflow.md)
- **Lumen Stage AA architectural toolkit, world-space 3DO raytraced AO and Anti-1997 Craft Critic.**
  - `buildArchitecturalRelief` adds zero-extra-sector parametric masonry relief (mitred bay corner pilasters with
    base/corbel/abacus, plinth course, 2-step cornice, chamfered blind arches with imposts/keystones, and doorway
    surrounds with lit transoms and hoods), paired with horizontal-first `carveWallFixture` (cleaving horizontal bands
    before vertical cuts to avoid `>24`-corner walls while preserving neighbour UVs and `extraLight`) and `mirrorFloor`.
  - `export-sectors-model` (`sed_export_sectors_model`) exports sectors to `.3do` or `.obj` directly from portable
    `sed_core`, and `model-clip-sectors` (`sed_model_clip_sectors`) clips world-space 3DOs cleanly along sector boundary
    planes, auto-splits meshes within `<= 500v / <= 700uv / <= 500f`, optionally sorts walkable `normal.z > 0.8` top
    faces first for `collide=3`, syncs template `size`/`movesize >= model.radius`, and places per-sector Things.
  - `model-lighting-apply` (`sed_model_lighting_apply`) adds world-space BVH raytraced hemisphere vertex AO, scene light
    and sky/wall bounce baked relative to each owning sector's ambient so 3DO piers, arches and railings carry contact
    shadows in retail JK/MotS. `NativeModelDocument` (`model-native-plan`/`apply`) also accepts and preserves equal-RGB
    2.1 RGBA vertex rows emitted by Blender-Sith.
  - `craft-audit` (`sed_craft_audit`) scores 23 quantitative lighting, texture, topology, verticality and multiplayer
    pacing checks against empirical Massassi and Lumen Cistern thresholds, and `snapshot` accepts non-destructive
    `uvDiagnostic: "asymmetric-f"` (128×128 asymmetric `F` + texel graduation overlay).
    [Lumen-grade workflow](docs/lumen_grade_workflow.md)
- **Core and lighting fixes from production runs.** The GOB archive reader now honours the header's actual directory
  offset instead of assuming the entry count starts at byte 12; `buildFlowingWater` reports exact
  `waterSurfacesConfigured` counts and computes per-sector tangent flow vectors along curved channels; `relightSurfaces`
  and `relightLayers` reuse the saved `lastLightingBake` profile (or accept explicit bake overrides) instead of resetting
  to defaults; `mat-batch-cmp --method requantize` separates lit and fullbright CMP entries via the colormap light table
  so lit texels never land on glowing fullbright indices; and `buildRamp` warns when a walkable slope exceeds
  `rise/run > 0.72` (`normal.z <= 0.81`, before retail sliding at `0.75`).
- **Goblin 1.0 & Holocron `0.2.1-dev179` retail guards, grid/UV alignment, light-loss cuts and inspection.**
  - Retail limit validation and repair: `computeModel3doVertexReach` and `repairModel3doBoundingRadius` check and expand
    3DO header `RADIUS` against articulated hierarchy vertex reach; `levelValidateSurfaceRetailLimits` and
    `levelSplitOversizedFaces` (`split-oversized-faces` / `sed_split_oversized_faces`) split `>24`-vertex faces along
    balanced convex diagonals, flag/repair opaque-drawn adjoins (`geo=4` without `FF_Transluent`) and static runtime
    scrolling flags (`0x800`/`0x8000`), and tolerate `0.0002` JKU collinear T-junctions on portals.
  - Contextual 3D grid frames (`View → Grid`: along selected wall, on surface plane, along edge/vertex pair, at
    selection origin, reset to world), edge-pinned 1:1 3D slope and pipe UV alignment (`uv-align-edge` /
    `sed_uv_align_edge`, `Edit → Align UVs to Bottom Edge` / `Selected Edge`), vertex-splitting `Unadjoin` with
    pre-adjoin wall memory restore, atomic convex `carve-polygon` (`sed_carve_polygon`), and 3D half-space
    `hollow-block` (`sed_hollow_block`).
  - Adaptive Gouraud light-loss subdivision and `FULLYLIT` surface area-bounce (`light-loss-cuts` /
    `sed_light_loss_cuts`, `Map → Adaptive Lighting-Loss Cuts`), toggleable 3D X-ray **COG Wiring Links** (`View → Show
    COG Wiring Links`, `cog-wiring-graph` / `sed_cog_wiring_graph`), root-to-leaf **Template Provenance**
    (`template-provenance` / `sed_template_provenance`), indexed MAT CMP mismatch detection and lossless all-cel/all-mip
    16-bit `RGB565`/`ARGB1555` promotion (`mat-convert-16bit` / `sed_mat_convert_16bit`), and China-ink 2D floorplan /
    16-bit heightmap PNG export (`export-floorplan` / `sed_export_floorplan`).
- **GeoSith standalone geometry, water, material-baking, gameplay and `.redpreset` workflows.**
  - 3D Bishop-frame `spline-corridor` (`sed_spline_corridor`: open/closed convex sector tubes, bent sector chains and
    sector-clipped 3DO walkstructs), dihedral edge chamfer and flush-aware tapered portal collar `bevel` (`sed_bevel`),
    enclosed 3D prism `cleave-beam` (`sed_cleave_beam`), non-snagging smooth-ramp and spiral `cut-sector-stairs`
    (`sed_cut_sector_stairs`), and flood-solved hydrostatic/sloped spillway `water-fill` (`sed_water_fill`, `<= 1`
    cleave per sector, 3-band wade footsteps and `SectorThrust` current COG).
  - 3-LOD 3DO primitives and crack-free cleave/extrude/dissolve/mirror (`model-topology-op` / `sed_model_topology_op`),
    coplanar convex `simplify-wall-patches` (`sed_simplify_wall_patches`), `0.1..16x` deep resource-family Thing scaling
    (`thing-resize` / `sed_thing_resize` across template, 3DO, PUP/KEY, SND/WAV, AI and projectiles), zero-z-fighting
    RGB565 surface decal/brush stamps (`surface-stamp-decal` / `sed_surface_stamp_decal`) and barycentric K-layer
    terrain splat atlases (`terrain-bake-atlas` / `sed_terrain_bake_atlas`).
  - Six `CogRuntime`-verified gameplay assistants (`destructible-wall` with deterministic 2D Voronoi shatter chunks,
    `slash-grate`, `conveyor`, `wind-tunnel`, `hazard-sector`, and `teleporter`) plus SHA-256-verified `.redpreset`
    wall-mounted assemblies (`preset-capture` / `preset-mount`, `sed_preset_capture` / `sed_preset_mount`).
- **Community, legacy plug-in & AI-log workflows.**
  - `surface-shell-op` (`sed_surface_shell_op`: `inset-plane`, `extrude-to-point`, `build-shell`, and `revolve-profile`
    lathes), multi-hop BFS `uv-stitch-chain` (`sed_uv_stitch_chain`), congruent N-gon `uv-transfer-congruent`
    (`sed_uv_transfer_congruent`), `ForceRemap` 3DO UV projection (`model-uv-project` / `sed_model_uv_project`),
    seeded Poisson-disk `scatter-things`, quadrant-safe `thing-align-surface` (`Move2SC`/`Move2SF`/`Rotate2SF`),
    linear/grid/radial `array-sectors` (`sed_array_sectors`), and `parity-sector-op` (`add-cone`, `add-sphere`,
    Quickhull `sector-from-points`, `dissolve-vertex`, `delete-surface-merge`).
  - SAH/k-means static 3DO Thing batch merging with schema-typed COG slot remapping (`merge-static-things` /
    `sed_merge_static_things`), retail `640`-Thing active/spawner headroom auditing (`audit-runtime-headroom` /
    `sed_audit_runtime_headroom`), MotS `4N` dynamic RGB storage prep (`prepare-dynamic-rgb`) and symbol-budget-chunked
    multi-state crossfade lighting COGs (`compile-lighting-states`), `mission-script-assistant` (`goals-uni`,
    `actor-patrol`, `timeline-cutscene`), and `retail-portal-hygiene` (`EWOK` Use reach, COG label-shadow/pulse lints,
    zero-ambient lift, hidden portal MAT purge, sky flags).
  - Articulated 3DO `.key` joint-seam auditing/plugging, stance floor reanchoring and `>64`-HNode companion splitting
    (`model-articulation-op` / `sed_model_articulation_op`), `0x200`/`0x400` sky validation and `256x256` panorama
    resampling (`sky-panorama-op` / `sed_sky_panorama_op`), `sithAI` sight, ballistic jump-arc, Snell/TIR water rays and
    `LEVELGEO` blocker extraction (`gameplay-sight-jump` / `sed_gameplay_sight_jump`), Sith `.par` particle clouds and
    Doppler/`SECF_Underwater` spatial audio (`par-audio-op` / `sed_par_audio_op`), compaction-immune structural level
    diffs (`level-structural-diff` / `sed_level_structural_diff`), and binary glTF 2.0 (`.glb`) Y-up level scene export
    with deduplicated PNGs, `COLOR_0` lighting, 3DO hierarchies and overview cameras (`export-level-glb` /
    `sed_export_level_glb`).

- `remapAxis {sectors, knots, axis?, keepTextureScale?}` makes built rooms taller, shorter or longer: every corner
  moves along an axis through a rising piecewise-linear map, portals and baked light ride along, and stretched walls
  keep their texture scale with one continuous pattern between knots. Lumen Cistern's hall went from 0.8 storeys to
  1.6 this way. [Agent workflow](docs/agent_workflow.md#lessons-from-lumen-cistern)
- A baked `snapshot` lights a model by its room's ambient plus the light stored at the model's vertices, as the
  engine does. It used the ambient alone, so models in dim rooms looked darker than they are in the game.
- The workflow notes that a ramp steeper than a rise over run of 0.75 lets a standing player slide.
- `compileCsgBrushes`: an additive brush that overlaps an earlier one now keeps only the part outside it, and the two
  rooms meet at a portal. Overlapping additive brushes used to leave two rooms occupying the same space with no
  portal between them, and `validate` passed the result.
- `model-lint --parsec` no longer reports vertices that share a place and differ in light or normal. A 3DO stores
  both per vertex, so every hard edge is drawn that way; ordinary models drew dozens to hundreds of
  `microDistanceVertices` warnings. Pairs that are near but apart keep that code, and a vertex stored twice with the
  same light and normal is the new `duplicateVertices`.
- `scatterThings` measures `wallClearance` to the edge of the whole floor a face belongs to. It measured to the picked
  face's own edges, so on a floor cut into several faces every seam counted as a wall and almost every point was
  refused. Clearance is also measured at the floor, not at `heightOffset` above it.
- A `.sed` project that holds `lcog`, `lmet` or `wmet` metadata stays editable. Every patch after the first one that
  wrote such a section was refused with `nativeWorkspaceEditUnsupported`, so a linked prefab registered in one patch
  could not be placed in the next.
- A JKL cannot store spotlights, lighting adjustments, emissive overrides, selection sets, linked prefabs, logical
  COG bindings or editor flags. A `plan`, `apply` or `convert` whose output is a JKL now lists what it leaves out in
  `projectMetadataDropped`; these operations used to report success on a JKL and the metadata was silently gone.
- The `lights` query shows a spotlight's `direction`, `innerConeDeg` and `outerConeDeg`.
- The dialogue cutscene script (`cutscene-dialogue-script`, **Generate Dialogue Cutscene Script**) honours its
  request: `speed`, `hold` and `once` are written into the script, the view holds for `hold` after the camera
  arrives as the plain cutscene does, and a cue marked `skippable: false` holds through a skip. A skip now cancels the
  script's timers; `KillTimerEx` does not cancel a plain `SetTimer`, so a leftover one could step the cues of the
  next play.
- `mat-batch-cmp` works: every request was refused, because the reader of an input entry rejected the entry's own
  `output` field. It now moves a texture by index table by default: each palette index goes to one index, lit texels
  stay on lit entries and fullbright texels on fullbright ones, index 0 stays the transparent texel of a colour-keyed
  MAT, and the file keeps its own mips. `"method":"requantize"` is the earlier rebuild from colour, with `dither`.
- `mat-fullbright <colormap.cmp> <material.mat> [...]` (`sed_mat_fullbright`) lists which 8-bit textures draw palette
  entries the colormap shows at full brightness, and how many texels of each: the texels that glow in a dark room in
  the software renderer. 78 CLI commands and 71 MCP tools.
  [Agent workflow](docs/agent_workflow.md#palette-work-fullbright-entries-and-moving-textures-between-colormaps)
- `addPrism {center, radius | wallDistance, height, sides, rotationDegrees?}` builds an upright room on a regular
  polygon of 3 to 24 sides: octagons, hexagons, round towers. `wallDistance` gives the clear radius.
- `stitchConnected {reference, surfaces, allowPartial?}` carries one face's texture mapping outward over every listed
  face along shared edges, round corners and across rooms: the editor's Stitch UV Across Connected Selection in one
  operation. 130 patch operations. [Agent workflow](docs/agent_workflow.md#round-rooms-and-texture-runs)
- `validate` warns `player-start-unlit` when a player start stands in a room whose ambient plus extra light is under
  0.1: the engine lights a player and the weapon in hand by the room's ambient light, not by the walls' baked light.
- `query {"collection":"fallDamage","heights":[...]}` says what a drop costs in this level: the first drop that costs
  health, the drop that kills, and each height asked, by the engine's landing rule and free-fall step with the
  level's gravity and the player template's `airdrag` and `health`.
  [Agent workflow](docs/agent_workflow.md#lessons-from-lumen-cistern)
- The workflow documents what each community operation and command takes and does, and where its data is kept.
  [Agent workflow](docs/agent_workflow.md#using-the-community-operations)
- `convert --strip-do-not-export` strips. It reported `strippedDoNotExport` and wrote every guide Thing and room
  into the JKL all the same; it now leaves them out and reports `strippedThings` and `strippedSectors`.
- `play-from-here` moves a player start whose template is the level's own (`type=player`) and no longer adds a
  second start beside it.
- **Full GUI / CLI (`red-agent`) / MCP (`red-mcp`) 1:1 parity.** Added 22 new schema-validated patch operations (128
  total with `remapAxis`), 10 new standalone CLI subcommands (77 total), 11 new named MCP tools (70 total), 6 read-only `query`
  collections (`adjoinHops`, `selectionSets`, `linkedPrefabs`, `logicalCogBindings`, `emissiveOverrides`,
  `lightingAdjustments`), `convert --strip-do-not-export`, `cog-check` retail source hazard reporting, `validate`
  `cog-difficulty-recycling`/`jk-extended-rgb-non-retail` warnings, and matching GUI menu actions for linked prefabs,
  CSG/convex-mesh sectors, optimized/tiled terrain, logical COG lowering, 3DO Parsec/dissolve/hierarchy transplant, MAT
  recipes, and dialogue cutscenes.
- **Split-safe logical COG bindings, retail COG lowering, and COG-aware Shadow Cuts.** Surfaces and sectors can carry
  stable `logicalId` tags persisted in the optional `.sed` `lcog` section and propagated across cleaves, Shadow Cuts,
  and CSG splits. `lowerLogicalCogBindings` compiles fan-out bindings (shared `linkid`, consecutive native symbol-table
  indexing, and internal split-portal transition guards) or router proxies and verifies every emitted script with
  `compileCog`. Shadow Cuts adds `skipCogBoundSurfaces` and `preserveLogicalCogBindings`, exposed in both the GUI
  dialog and `red-agent` `shadowCuts`, and the viewport adds a persistent **Show All COG-Linked Geometry** overlay and
  **Script-Only Pick Mode**.
- **Non-destructive lighting layers, partial relight, emissive overrides, and directional spotlights.** Optional `.sed`
  `lmet` metadata persists per-corner lighting adjustments (additive deltas or exact overrides that survive rebakes
  without double-applying), per-material emissive overrides (to suppress false FULLYLIT emitters or force emission),
  directional spotlight cones (`spotDirection`, `spotInnerConeDeg`, `spotOuterConeDeg`), and opt-in OpenJKDF2 extended
  RGB lighting for JKDF2 projects. Added per-selection surface relight and layer-scoped relight.
- **Linked prefabs, CSG/convex-mesh sectors, workspace selection sets, guides, and adjoin-hop isolation.** Optional
  `.sed` `wmet` metadata persists linked prefab definitions/instances (propagate master edits while retaining instance
  transforms and material overrides, or detach), named overlapping selection sets, and per-entity editor flags
  (`EF_Pinned`, `EF_Ghost`, `EF_DoNotExport` with opt-in JKL export stripping). Added ordered Add/Subtract CSG box
  compilation, convex 3DO mesh-to-sector conversion, and **Isolate Within N Adjoin Hops…**.
- **Terrain optimization, per-sector 3DO terrain tiles, flowing water, and geometry/scatter accelerators.** Added
  coplanar-merged heightmap terrain (`levelBuildOptimizedHeightmapTerrain`), seamless per-sector 3DO terrain tiles with
  radial sculpt strokes, flowing-water channel generation with retail-valid `SectorThrust`/`SlideWall` and floodgate
  COGs, 3-vertex plane sector cleaving, directional/slanted tapered extrusion, persistent angled construction grids
  across camera views, and a deterministic seeded Thing scatter brush.
- **3DO Parsec linter, retail COG lints, COG IDE verb completion/hover, checker parity, MAT recipes, and 3DO topology.**
  Added deep 3DO static linting (`auditModel3doParsec` and `red-agent model-lint --parsec`), difficulty-aware COG
  Thing slot-recycling and raw-byte/fallthrough COG hazard lints, GUI Consistency Checker rules for MP MAT headroom,
  COG difficulty recycling, Thing 3DO overhang, and non-retail JK RGB lighting, retail COG verb completion and
  Datamaster hover signatures in the COG editor, reversible `.redmat.json` MAT recipes with batch CMP conversion, and
  native 3DO coplanar triangle dissolve and hierarchy transplant.
- **Quad multi-viewport layout, GOB browser with inline WAV playback, template inheritance tree, Play From Camera Here,
  dialogue cutscenes, Holocron interop, runtime COG trace import, and level health metrics.** Added 4-pane
  Perspective/Top/Front/Side viewport rendering, mounted GOB browsing with inline WAV playback, template inheritance
  tree inspection, non-destructive **Play From Camera Here** (`Ctrl+G`), skip-safe dialogue cutscene COG generation,
  `HOLOCRON_LIGHTS`/`HOLOCRON_AMBIENT`/`HOLOCRON_COGS` JKL round-trip, bounded runtime `cogtrace`/`cogstatus` import
  into COG Trace Review, and read-only structural level health metrics (GUI and `red-agent level-metrics`).
- Compare the same view against retail or opt-in [JKWeb frame budgets](docs/agent_design.md#checking-a-jkweb-target).
  The audit reports whole-map Thing slots and adjoin entries separately from visible sectors and translucent portals.
- Convert Quake III and Quake Live model scenes, preserve brush-triggered jump pads and teleports, and
  [bake colored source lightmaps into paired JK and MotS episodes](docs/quake_lightmap_workflow.md).
- [Compare native captures](docs/visual_capture_comparison.md) from a matched camera and see where light changed.
  The [transparency example](docs/transparency_review.md) exercises a shaft crossing opaque detail in motion.
- [Check walkway clearance](docs/walkway_clearance.md) for a selected floor, player radius and destinations,
  with an overlay to guide the in-game playtest.
- JO/JA model-scene recipes can set `lightmapRefinement` to
  [split triangles where the lightmap varies](docs/jo_ja_import.md#splitting-triangles-where-the-lightmap-varies),
  so a floor whose corners sit on dark luxels keeps its bright interior. Shared edges stay conforming.

## 0.9.0

[Download RED 0.9.0 for Windows x64, Linux x86_64 and Apple silicon](https://github.com/CodaLilitari/RED/releases/tag/v0.9.0).

- **COG keyboard focus.** Undo and Reload follow the document that owns keyboard focus when tabbing through a
  docked script editor. Desktop tests now wait for a floating COG window to become available for keyboard input
  and exercise a returned resource dock's grip and toolbar after Qt finishes the drag.
- **Mac menus and floating tools.** COG flag pickers open beside their control. Shortcut menus use the visible
  actions to determine their width. The Mac ZIP keeps the editor data and engine-capture scripts inside the signed bundle.
- **Review saved changes.** Open **Tools → Compare Saved Level Snapshots…** to compare three native projects
  or inspect a recorded agent receipt. The editor and agent use the same comparison, including JK sound preloads.
- **Inspect models and render budgets.** The `thingModelSector` query locates the drawn vertex farthest outside a
  static model's assigned room. Camera sweeps respect the work limit inside a viewpoint and report the heading
  with the most translucent faces. Paired 8-bit/16-bit map checks validate the stored mip chains used by each cel.

- **Templates are kept when no dependency scan runs.** A patch exported without patch-root `resourceArchives` (or
  with `resolveExportDependencies: false`) used to drop every template nothing placed, including the weapon bolts,
  explosions and splashes a level's scripts create during play: Lily's texture pass on Lumen Cistern kept 54 of
  its 140. Such an export now keeps every authored template. `dropUnplacedTemplates: true` asks for the old filter,
  and `exportBuffers.droppedTemplates` still names what it drops. A scanned export is filtered by the scan as
  before. [Agent workflow](docs/agent_workflow.md#resource-aware-export-preservation)
- `model-native-plan` and `model-native-apply` take `renameMaterial {material, name}`: a new MAT name for one
  entry of a model's material table, with every other byte kept. `model-native-inspect` lists the table with
  `{"collection":"materials"}` and the faces naming each entry. Both read the model with the ordinary 3DO reader,
  so they also take 2.1 models with RGBA vertex light, as RED's own writer and the Blender Sith add-on write them;
  UV and transform edits still need the scalar form. Lumen's bridge and platform models are of that kind, and were
  rebound twice by editing bytes outside RED. [Native model authoring](docs/native_model_authoring.md#rename-a-material)
- `mat-create` with `format: "rgb565"` counts the neutral greys RGB565 rounding stores with a cast (`tintedGreys`,
  with an example: grey 87 becomes (90, 85, 90)) and takes `neutralGreys: true` to store each grey as the nearest
  value that decodes neutral. Default requests keep their bytes. [Material authoring](docs/material_authoring.md)
- `mergeSurfaces` reports `propertiesDropped`: for each merged face, the extra light, material, flags or render
  modes that a piece had and the merged face no longer has. The survivor's properties win, and Lumen lost a wall's
  extra light without a word when a former doorway was the survivor.
- Surface rows in `query` report the face's `extraLight` (the scalar a JK level stores) and `extraLightRgb`.
- The agent workflow gains the lessons from building Lumen Cistern: models cut per room, room ambient after a
  bake, stepped spaces as stacked rooms, openings in floors, portal rings, snapping before joining, palette-exact
  remaps and render budgets from standing points. [Agent workflow](docs/agent_workflow.md#lessons-from-lumen-cistern)
- A 360-degree `buildSweptCorridor` ring that starts at a negative angle now closes exactly: the last wedge's
  closing wall lands on the first wedge's corners bit for bit. Before, they missed by about 2e-15; adjoining the
  two worked, but a later `cleaveSector` of either wedge was refused. The refusal now names its reason
  (`nonPlanarResultSurface` and the rest) instead of only a number, with a hint for that case.
- Package planning warns with `MultiplayerStartsInSinglePlayerEpisode` when a level with more than one `walkplayer`
  start is packaged as episode type 1. Jedi Knight lists such an episode under single player only, so a deathmatch
  level packaged that way cannot be hosted; multiplayer needs `episodeType` 2. [Package authoring](docs/package_authoring.md)
- RED reports a MAT that stores more mip levels than the retail game can hold. The engine keeps four per texture
  and writes the rest past its texture record; a nine-level MAT from a Blender export drew for several builds of
  a level and then crashed JK's hardware renderer whenever its model came into view. `mat-inspect` gives the count and a notice, `model-lint` fails the MAT
  with `retailMipLimit`, `archive-create` warns, and `validate` lists it in `assetNotices`.
  [Retail texture mip limit](docs/agent_design.md#retail-texture-mip-limit)
- The paired-episode verifier checks the four-level retail limit for every stored texture in both editions
  and compares the mip count and dimensions of each animation cel, including cels that share a texture.
- `tools/model-fitting/glb2jk.py` keeps four mip levels in the MAT it exports. The Blender add-on writes every
  level down to one texel, which is what made those MATs.
- **Correction:** a model's total face count is not the retail limit 0.7.0 said it was. The 1,199-face model that
  crashed JK's 16-bit renderer had a nine-level MAT; with four levels it draws in both renderers, in three meshes
  and in four. `overRetailTestedSize` and `ModelOverRetailTestedSize` now mark models over 1,199 faces in all, the
  largest tried, instead of 512, and `retailTestedFaces` reports 1,199. The per-mesh loader limits are unchanged.
  [Model import](docs/model_import.md)
- `buildRamp` builds a climb as one room with a sloped floor. A flight of steps is a room per step, which the
  retail renderer's 128 rooms a frame cannot afford on a long open flight.
  [Agent workflow](docs/agent_workflow.md)
- The `renderBudget` query finds frames the retail game cannot draw. JK and MotS list at most 128 sectors and 32
  translucent portal faces a frame and leave the rest black; OpenJKDF2 has no such limit, so the fault only shows
  in the retail game. The query walks frames as the renderer does, from the middle of every sector or from given
  viewpoints, and reports the heaviest. [Retail render budget](docs/agent_design.md#retail-render-budget)
- `snapCorners` moves the corners of new rooms onto the corners of the rooms beside them. A room built from a
  formula next to one an older file rounded missed its corners by a few billionths and could not be adjoined;
  the `adjoinSurfaces` refusal now gives the size of such a near miss and names the operation.
  [Agent workflow](docs/agent_workflow.md)
- `setExtraBuffers` sets a level's spare export capacity from a patch, as **Level Settings > Extra Buffers** does.
  A multiplayer level can now clear the material-headroom warning without the editor.
  [Agent workflow](docs/agent_workflow.md)
- Plan and apply receipts name the document templates a patch omits (`exportBuffers.droppedTemplates`), and say
  when that happened because no dependency scan ran.
- A level with COG capacity but no placed COGs no longer reports its dependency scan as incomplete.
- Fixes from Red's review of the 20–22 November work:
  - Opening a JK or MotS level is never stricter than the game about SOUNDS. The capacity is read like `atoi()`,
    a table the preload model can't represent opens with a warning, and a row with a carriage return can be saved.
    [Sound preloads](docs/jkl_sound_preloads.md)
  - The ray bake leaves stock healthpacks, batteries, keys and pushable crates out of its blockers instead of
    refusing the level. [Lighting](docs/lighting.md)
  - Model Studio refuses position edits the game would read as infinity or zero.
  - The MCP server answers `nativePathUnavailable` instead of stopping when a tool can't use a Unicode workspace.
  - Level commands open non-UTF-8 filenames on Linux and other POSIX systems.
  - `cog-links` audits levels that use RED's large vehicle and creature templates.
  - Packages include custom particle files and their materials, and the Thing overrides of every row the game places.
  - Selected-receiver refinement can reach real floors; the guide states the cost and the corner limit.
  - Archive triage and release comparison admit the GOBs RED's reader loads.
- Lighting-only agent patches preserve unplaced authored templates, their order and referenced resources in JKL/NDY output.
- `campaign-check` and `sed_campaign_check` compare branch exit guarantees with the next sequence's
  entry requirements and track changes to declared source files against a previous receipt.
  [Campaign state contracts](docs/campaign_contracts.md)
- Dependency inspection and packaging follow resources set directly on placed JK/MotS Things. A shared sound
  class and its WAVs are packaged once, even if several instances use it and the JKL omits the resource table entry.
- `progressionRoutes` checks a saved level for goal paths, return paths and pre-goal softlocks under
  explicit key, switch and gate rules. Each witness records the route's held abilities and exact portal faces.
  [Progression audit](docs/progression_audit.md)

- Inspect a folder of legacy JK/MotS GOBs and GOOs with the read-only
  [archive triage helper](tools/engine-capture/README.md#legacy-archive-triage). Each report binds the archive
  and JKL bytes to SHA-256 and reports strict validation and ordered-mount dependency findings. The native
  archive reader now follows the version 20 directory offset for archives with a trailing directory.

- Gameplay recipes can check sector, height and other native observations across a timed interval.
  The receipt records the sampling gaps, distinguishes an observed violation from incomplete evidence,
  and binds the result to the request, engine, recipe and selected package.
  [Gameplay interval checks](tools/engine-capture/README.md#check-a-gameplay-interval)

- Check named counts of Things, sectors, lights and surfaces against a saved JSON file with `map-requirements`
  and MCP `sed_map_requirements`. Each completed report includes the observed count and pass/fail result for every
  requirement. [Saved count requirements](docs/workbench.md#saved-count-requirements)

- Item placement checks compare visible pickup vertices against raw native face-collider support,
  so a support model's visual hierarchy offset does not move the reported floor.
- Preserve authored JKDF2/MotS sound preload rows, order, duplicate actions, and marker spelling through JKL import,
  native Save/Open, checkpoint recovery, saved Undo/Redo, and compact export. Dependency/package discovery reads
  native sound argument syntax, and new inferred sounds append after the retained list. Populated zero-capacity lists require
  explicit activation before they can satisfy inferred dependencies. [Sound preloads](docs/jkl_sound_preloads.md)

- JO/JA model-scene recipes can select exact `nonCollidingShaders` for visible, non-colliding Things while keeping
  neighboring structure solid. The reviewed selection is bound to the generator output before authored reimport
  overrides; empty and omitted lists preserve previous recipe hashes. [Conversion guide](docs/jo_ja_import.md)
- Strict raw-JKL validation checks present TEMPLATES, MODELS and THINGS capacities before compatibility import,
  including continued rows, sparse Thing slots and ambiguous framing. [Validation](docs/headless_validation.md)
- `model-collision-compare` and `sed_model_collision_compare` compare first-geoset oriented face/normal records,
  duplicate counts and physical order without editing the models. The [conversion reliability guide](docs/conversion_reliability.md)
  records the Academy/Helm lighting, material, collision and native qualification lessons.

- RED's repository is part of SED's fork network on GitHub. Published downloads are available from
  [RED releases](https://github.com/CodaLilitari/RED/releases); releases before 0.8.2, earlier branches and pull
  requests are kept in [RED-archive](https://github.com/CodaLilitari/RED-archive).
- Review JK/MotS Thing placements by difficulty and mode through CLI/MCP `thingCensus` queries. Grouped
  counts identify the sector, layer, template and type. An optional player-count comparison reports confirmed
  multiplayer starts and unresolved candidates. [Authored Thing census](docs/agent_design.md#jkmots-authored-thing-census)
- Inspect and edit native classic 3DO assets through `model-native-inspect`, `model-native-plan` and
  `model-native-apply`, with matching MCP tools. Paged inspection exposes every LOD and source mesh. UV edits and
  whole-mesh positive uniform scale/translation preserve unrelated source bytes, normals, hierarchy and authored
  radii. Apply binds both the reviewed request and resulting asset hashes before creating a new variant.
  [Native authoring](docs/native_model_authoring.md)
- Refine selected Gouraud world faces through CLI/MCP so a moving saber light can reach interior vertices on a
  floor or wall. The plan reports added surfaces and the largest resulting receiver span before publication.
  [Runtime light receivers](docs/runtime_light_receivers.md)
- Overhead overviews accept a world-space `cutHeight` for interior floor plans. The returned snapshot request replays the same section.

- Inspect structural sector routes through CLI/MCP, simulate paired portal closures and identify lost sectors,
  alternate face-by-face routes and individual connections that cut off a target.
  [Portal route query](docs/agent_workflow.md#compare-portal-routes)
- Select the opt-in indexed JK world snapshot profile through CLI/MCP. It samples original MAT indices through
  sector CMP light tables and records the applied profile and resource identities. Default RGB previews remain
  available; unsupported indexed modes refuse before PNG publication. [Indexed snapshots](docs/lighting.md#jk-indexed-world-snapshots)
- Inspect a JO/JA source surface's lightmap through CLI or MCP. Separate witnesses show interior detail lost
  through corner interpolation and color lost through scalar lighting.
  [Lightmap inspection](docs/jo_ja_import.md#inspecting-first-lightmap-fidelity)
- JO/JA model-scene imports for Jedi Knight can retain source player-clip brushes. Choose standable hulls
  or mark individual brush IDs as movement barriers that let ordinary projectiles through. Explicit JO/JA
  multiplayer profiles select each standable hull's stock footstep from its walkable brush sides and report
  the area covered by each cue on mixed hulls.
  [Conversion guide](docs/jo_ja_import.md)
- Material Authoring and `mat-create` can write keyed indexed cutouts. Authors can preserve transparent
  borders on individual edges through the mip chain. [Material authoring](docs/material_authoring.md)
- Compare indexed and hardware episode editions before multiplayer testing. The
  [paired-archive check](tools/engine-capture/README.md#paired-retail-texture-editions) reports gameplay
  differences and counts the free material slots in each level.
- Target collision inspection uses raw native geoset-zero faces under the placed Thing's pose,
  preserving invisible and orphan collision meshes independently of visual hierarchy transforms.
  The section overlay requires an explicit native-coordinate receipt. [Collision inspection](docs/jo_ja_import.md#inspecting-source-and-target-collision)

- JO/JA imports accept `meshOptimization`, in the import dialog and in agent and MCP requests. `"strict"` welds
  near-duplicate vertices and merges coplanar faces only where light and texture coordinates stay linear across the
  merged face, so a pixel's light moves by at most one 8-bit step. `"loose"` allows slight changes for more merges,
  then removes corners on straight edges wherever no face of any generated model keeps them, so no T-junction
  appears. For `ffa_bespin`, strict cut the model scene from 70,095 to 26,321 vertices and from 23,365 to 16,988
  faces; loose reached 13,336 faces and 20,463 drawn triangles. Off, the default, reproduces existing recipes.
  [Mesh optimization](docs/jo_ja_import.md#mesh-optimization)
- `validate` warns with `multiplayer-material-headroom` when a JK or MotS level with two or more player starts
  declares fewer than 32 spare world-material slots. Sith Council's host exited when a second player joined with
  none spare. [Validation](docs/agent_workflow.md)
- The [JK/MotS knowledge library](docs/knowledge/README.md) carries the COG Workshop and Model Workshop references
  and the Sith Council frame-rate lessons.
- The ray bake treats models drawn in the ordinary Thing pass with IGNOREGOURAUDDISTANCE as static architecture,
  so a JO/JA import blocks the same rays whichever pass draws its buildings. A template that moves on a path but
  has no frames counts as static, so JO/JA imports no longer refuse the ray bake. [Lighting](docs/lighting.md)
- Multiplayer movement checks report `endpointAgreement` and `routeAgreement`. A remote route that wandered and
  returned to the same end used to pass; now every observed position must lie on the other observer's route, and
  sparse observations are `unverified`. Paired route-performance runs must follow the same path, not only share
  their endpoints. [Engine capture](tools/engine-capture/README.md)

## 0.8.2

[Download the RED 0.8.2 Linux x86_64 and Windows x64 previews](https://github.com/CodaLilitari/RED/releases/tag/v0.8.2)

- Open **Tools > Project Cockpit** to review the target, level list, ordered resource mounts and
  shadowed resources. Preview and package a multi-level campaign using its portable project profile.
- F8 gameplay and campaign operations journal their generated files. Reopening a project can recover
  an interrupted operation. RED preserves independently edited files and reports the affected path.
- Scripted surface merges carry typed COG references through the edit. The agent reports the
  particular script and symbol when a proposed split leaves the target ambiguous. Native sector
  identities follow topology changes and Undo/Redo.
- Test a named scenario from the open editor and return to the same document and Undo history.
  The receipt records the export, package, resource and result identities. Native compact JKL exports now
  include custom palettes when packaging.
- Find an actor's model, animation, script, material and sound dependencies in Project Cockpit. Inspect
  all model LODs and review supplied files and stock requirements before inserting the family.
- Save the accepted ray-lighting recipe with the workspace, inspect its contributions and detect stale
  inputs. Regenerate or remove owned Shadow Cuts while protecting manual work.
- Review the baseline, authored and regenerated versions of JO/JA episode members. The reimport lists
  specific conflicts before it writes output.
- Use the JED / NJED workspace, command search, selection sets and numerical repeat. Preview adjoin
  repairs before applying them.
- Compare recorded engine frame times on stationary and ordinary walking routes. The report shows
  repeated measurements for each geometry and engine configuration, and flags mismatched routes.
  [Measured two-room example](tools/engine-capture/examples/route-profile/observed-two-room.md)
- Compare simulated COG events with recorded OpenJKDF2 door and lift events. Play or scrub a KEY
  on a model, jump to markers and compare two LODs at the same frame.
  [Door and lift trace](tests/fixtures/behavior-workbench/stock-door-lift.json) ·
  [KEY playback guide](docs/model_hierarchy.md#play-a-key-on-the-current-hierarchy)
- Check multiplayer events on both endpoints. Two OpenJKDF2 clients on private loopback recorded
  late join, movement and weapon contact from each player, pickups, lift motion and guest respawn.
  [Two-client scenario](tools/engine-capture/examples/peer-profile/README.md)
- Compare invisible Raven clip brushes with native sector boundaries, model collision and player
  and projectile clearance. OpenJKDF2 confirmed grate contact after reimport and optimization,
  and ordinary travel through a narrow door and up and down stairs.
  [Wind Gallery](tools/engine-capture/fixtures/wind-gallery/README.md) ·
  [Clearance stair](tools/engine-capture/fixtures/clearance-stair/README.md)
- Review which geosets or source sections a hierarchy export would lose before writing a 3DO.
  The original Relay Sentry fixture checks models and KEY timing across RED and Blender-Sith,
  with OpenJKDF2 observations of LOD selection and joint motion.
  [Cross-reader fixture](tests/fixtures/relay-sentry/README.md)

## 0.8.1

- **Tools > Review Agent Edit…** previews one proposed surface material change in the open native
  workspace. Acceptance records one Undo step. RED checks the reviewed document, drafts and material
  again before applying the change and remembers the result when the same proposal is submitted again.

## 0.8.0

- Parameter dialogs reserve enough title-bar space using the current display and style. Archive mounting
  now preserves the existing resource configuration if a filesystem identity check runs out of memory.
- Gameplay assistants verify generated and supplied project scripts before committing level references. Conflicting
  files and failed publication refuse the edit. Undo preserves scripts that were edited separately.
- Source profiles for Jedi Outcast and Jedi Academy multiplayer use their respective footstep rules. Existing import
  recipes retain their previous conversion when the profile is omitted.
- 3DO dependency scanning and packaging now resolve compact indexed material rows such as `0:wall.mat`.
- Shadow Cuts reports geometry refusals separately from the engine corner limit. Windows ray baking prepares its
  compute context on the GUI thread before transferring it to a worker. The macOS backend uses CPU ray transport.

- **Agent skills:** The level, COG and model skills include Red’s retail authoring and playtest guidance.
- **JO/JA hybrid geometry:** Lilitari added an optional native-sector conversion to the shared GUI, CLI and MCP
  importer. It chooses bounded source-derived partitions with a crossing-cost heuristic, closes apertures against
  verified static opaque brush sections, promotes suitable walls and floors, and preserves remaining detail as
  indexed convex model faces. Native shells, reciprocal portals, source coverage, target precision and loader budgets
  are checked before output; unrepresentable native artwork stays in models when that placement can be certified.
  The existing model-scene recipe remains the default. Masked MATs, complete gameplay migration and retail frame-rate
  qualification remain outside this mode's current contract. See [hybrid geometry](docs/jo_ja_geometry_design.md).
- **JO/JA patch precision:** Non-power-of-two subdivision counts now evaluate the same authored patch control net
  without creating phantom edge strips on mathematically collapsed rows. Default four-step tessellation keeps its
  existing output. Tests retain genuinely narrow patches and verify interpolated UVs and light.
- **Ray-traced world lighting:** The Light bake strip's **Ray bake…** command gathers sky and material emission
  over each corner's visible hemisphere, with up to four diffuse bounces. It uses an optional OpenGL compute
  intersector and a portable CPU reference, also available to agents through `bakeLighting` with `transport: "ray"`.
  Opaque static architecture can block the gathered light. The manual operation preserves sector ambient and
  model lighting, validates resource revisions, supports cancellation and publishes one undo step. The existing
  compatibility bake remains the default. See [the lighting guide](docs/lighting.md#manual-ray-traced-world-lighting)
  for supported materials, limits and the difference between world corners and model lighting.

- **Full-map static snapshots:** Lilivane fixed a preview limit that prevented RED from rendering
  the complete Bespin conversions for Jedi Knight and Mysteries of the Sith. Indexed archive previews
  now accept up to 512 distinct model and sprite references without relaxing memory or raster limits.

- **JO/JA scene import:** **Tools > Import JO/JA Map…**, CLI `jo-ja-inspect` / `jo-ja-plan` / `jo-ja-apply` and three
  matching MCP tools share a bounded Raven RBSP v1 importer. It tessellates world patches, preserves source UVs,
  samples first-style lightmap luminance, creates loader-sized 3DO chunks, assigns available stock footstep categories,
  and packages a new JK GOB or MotS GOO with a report and source entity text. Materials require explicit mappings or
  opted-in checkers; additive effects can be explicitly skipped. MotS architecture receives ARCH lighting records.
  Prepare writes nothing; create rechecks captured inputs and refuses existing outputs. Brush collision, moving
  submodels, shader effects, source sounds and gameplay remain authoring work. Source-audio import explicitly refuses
  until playback mapping exists. See [JO/JA scene import](docs/jo_ja_import.md).
- **Shadow-cut review fixes:** Size-limited cuts now require finite surface reach and visibility through openings;
  rejected cuts leave COG surface references unchanged. Removal preserves authored UV and lighting seams, and the
  editor clears or remaps face selection after renumbering. The dialog reports traversal truncation. Removal is
  structural merging, not a recorded inverse: it can also merge compatible authored splits and leave perimeter corners.
  Undo remains the exact restoration of the previous edit state.

- **Shadow cuts (E-16):** JK stores light at a surface's corners and blends it across the face, so a shadow edge can
  only fall where there are corners. **Edit > Sector > Shadow Cuts** and the agent's `shadowCuts` add them before the
  bake, in two modes: along the planes where each light's view through the openings ends (as CleaveLight and Lighter
  did in JED), or by splitting every surface a light reaches until no edge is longer than a limit. Blocks Light
  openings stop the light and No Block lights cast none. The cuts are estimated and run on a copy, refused past a
  budget, and are one undo step; **Remove Shadow Cuts** and `removeShadowCuts` merge them back for a recut. Openings
  are never cut, and a cut that would give a surface more than the engine's 24 corners is undone (the first agent
  test found a wall at 32). In a doorway test the bake then lights the new corner where the light's edge meets the
  floor. Shadows cast by models, and a painted density field, are still to come (100 operations).

- **Saving no longer moves corners:** JKL files kept every world vertex to eight decimals, so a corner a cut had
  computed moved slightly on save. A later cut through that corner then missed it by a hair and was refused as a
  zero-length edge, which made Lumen's multi-patch builds fragile. A corner that eight decimals hold is still written
  as JED writes it; a coordinate beyond the serializer's calculation-noise tolerance is written with the shortest
  spelling that reads back to the same value, in fixed notation. Values within that tolerance can still normalize to
  eight decimals; this is not a bit-exact guarantee for every double.

## 0.7.0

- **Sector thrust clipboard:** The IJIM sector Properties panel now reports **Copied** only after RED verifies the vector on the system clipboard. A failed copy shows an error instead.

- **SOTE sets in the COG template library:** four sets from the Shadows of the Empire port by Coda, Lily, Andrei
  and Red: a space fighter (`sg30_flight`, `sfp_view`, `sfi_state`, `sg30_missile`, `sf_weapon`), a space gunner
  (`sg_flight`, `sg_missile`), a jetpack (`jp_item`, `jp_level`, `jp_pickup`, `jp_body`) and enemy classes
  (`sote_atst`, `sote_troop`, `sote_wampa`, `sote_droid`, `om_ig88`). All 16 compile for JK with no errors or
  warnings. A set without template rows now lists the templates its scripts name, in its notes and in
  `cog-templates` (`namedTemplates`). The Hoth snowspeeder is left out: its mission and wingman COGs need 622 and 570
  label slots, past JK's 512.
- **COG template library and the Pursuit assistant:** `data/cog_templates` ships Lily's original vehicle and enemy
  controllers. Two sets come from her Star Wars Demolition port: the vehicle controllers (snowspeeder, speeders,
  walkers) and the arena hazards. The rest come from the KnightCop kit, with their 26 template rows: the player swoop (`swp_fleet`, `swp_ride`,
  `swp_aux`, `swp_ram`), enemy swoop pursuit (`kcswoop`), the bowcaster Tusken on a Kell (`kc_bow`, `kckbody`) and
  the rideable Kell (`kc_mount`, `kc_geom`). No models, animations or sounds; each set lists the files the user
  supplies. Tools > COG Templates and agent `cog-templates`/`cog-template-write` copy a set into a project without
  overwriting anything. Thing > Assistants > Pursuit (enemy AI) and agent `pursuitAssistant` place an enemy's
  controller: its route markers in order, an optional wake sector, wake distance, speed, ram damage, fire interval
  and the rider's survival chance (98 operations, 53 commands). All nine scripts compile for JK with no errors or
  warnings; `swp_aux` uses 506 of JK's 512 label slots. See `docs/cog_templates.md`.
- **3DO hierarchy and KEY authoring:** **Tools > 3DO Hierarchy…** opens a 3DO, shows its node tree, and renames,
  reparents, moves, adds and removes nodes, saving a new 3DO with the geometry unchanged. It refuses cycles, a moved
  or removed root, unknown parents and meshes, and unusable names. It starts a KEY from a model (a rest-pose track per
  node) and checks a KEY against its model: missing or doubled joints, renamed parts, entries past the end, too few
  joints and stale deltas. It saves a copy with the deltas recomputed: change per frame to the next entry
  (Blender-Sith's rule), angles the short way round, and a last entry that holds at the end or loops back. That
  matches all 5,417 segments of 60 stock Kyle KEYs. Agent `model-hierarchy`, `model-hierarchy-edit`,
  `key-from-model` (51 commands), `computeDeltas` in `key-plan`/`key-apply`, `modelIssues` in `key-inspect`; MCP
  `sed_model_hierarchy`, `sed_model_hierarchy_edit`, `sed_key_from_model` (49 tools). See
  `docs/model_hierarchy.md`.
- **Gameplay assistants:** **Thing > Assistants** builds doors, elevators, switches, objectives and cutscenes from
  the selection in one undo step: path frames for the moving Things and one placed COG. Doors (`00_door.cog`), lifts
  (`00_elev_switch.cog`) and locked doors with switches (`00_doorswitch.cog`) use the stock scripts; objectives
  (`red_goals.cog`: reach, use or kill goals, an optional exit) and cutscenes (`red_cutscene.cog`: the view follows
  a camera Thing's frames) use scripts RED writes into the project. **Try it** runs the result in the COG runtime
  and checks it: the door opens and closes, the lift comes back, the switch unlocks the door, every goal completes
  before the exit ends the level, the view returns to the player. The assistants refuse targets they can't use and
  warn about door sectors that hold other Things. Agent operations `doorAssistant`, `elevatorAssistant`,
  `switchAssistant`, `objectivesAssistant` and `cutsceneAssistant` (97 operations), commands `assistant-check` and
  `assistant-script` (48 commands), MCP `sed_assistant_check` and `sed_assistant_script` (46 tools). The COG runtime
  now simulates the camera and actor flags. See `docs/gameplay_assistants.md`.
- **COG runtime:** RED runs compiled COG scripts on a simulated clock against a stand-in world (`CogRuntime`; agent
  `cog-run`, MCP `sed_cog_run`). The virtual machine keeps the retail engine's quirks: a 64-value stack, arithmetic
  that always gives a flex, `!=` on ints, an empty stack that reads -1, four levels of `call`, handlers found by
  message id, and messages that run during a sleep. Things move along their path frames at the speed a script asks
  and send `arrived`; scripts sleep, set timers and pulses, wait for things to stop and message each other. Over a
  hundred common verbs are simulated, and the rest are logged and return 0. A request takes an optional hash-bound
  level, scripts with a placed COG's values or explicit bindings, and timed activate, enter, cross, damage and message
  events; the result is a timed log and the things, surfaces and sectors that changed. The stock two-piece door runs as
  in the game. See `docs/cog_runtime.md`.
- **COG compiler:** RED compiles COG scripts the way retail JK 1.01 and MotS load them (`compileCog`; agent
  `cog-compile`, MCP `sed_cog_compile`, and the app's COG check dialog). It reads the header like the engine's config
  reader, parses with the retail grammar, and emits the engine's opcodes. It says whether the game loads the script,
  giving the line the engine's console would print for a syntax error. It also reports what the game accepts
  silently: unknown verbs and messages, verb argument counts (from signatures generated from OpenJKDF2's verb code),
  verbs that return nothing used as values, missing labels, assignments that overwrite global verbs, and exhausted
  symbol, link, handler and label tables. In both retail games `ModifyColorEffect` runs `FreeColorEffect`. All 543
  stock JK scripts load, and 784 of 790 stock MotS scripts; the six that don't are really broken. See
  `docs/cog_compiler.md`.
- **Bake Options:** **Options…** on the Light bake strip opens a dialog for the bake profile settings that until now
  lived only in `red.ini`: fully lit material emission (intensity, range), one diffuse bounce, uniform sky light
  (intensity, range, color), and Light Baker's angle shading and water absorption. It reads and writes the same
  `[lighting]` keys the bake reads, with **Restore Defaults**; the next bake uses them. Both bake paths now read
  these settings through the same function as the dialog.
- **Stair measurements:** the agent workflow guide records which stair treads and risers retail JK's player climbed
  (0.10–0.12 JKU treads did; 0.06 JKU treads stalled), as a starting point for the optional `maxStepRise` advisory.
- **Not planned:** Pascal SED's plug-in developer mode and Template Creator are dropped from the README's list of
  things not built yet, since nobody is known to have used them.
- **Models larger than retail JK has been seen to draw are flagged:** `model-import` reports `overRetailTestedSize`
  (with `retailTestedFaces`, 512), and the app's import report adds a warning, when a model has more than 512 faces
  in all. Package planning warns with `ModelOverRetailTestedSize`; the package is still built. In retail JK 1.01 a
  1,199-face model split into meshes that each fit crashed the 16-bit renderer every time, while a 479-face single
  mesh drew in both; the stock models have at most 392 faces. `model-import`'s default split keeps each mesh within
  the loader's limits but cannot make a large model safe.
- **Documentation:** the README is rewritten for level makers: what RED does, what's new, download and first run on
  each platform, the games, known limits in one place, and a condensed comparison with upstream SED. The level
  designer guide now calls the editor RED, documents the Sun, Sun anchor and Multiply light flags and the bake options
  that live only in `red.ini`, and the capability matrix, gap register and plug-in notes record the Light Baker work,
  agent JED output, the snapshot's model and baked-light drawing, the package model checks and RED-built levels run
  in retail.
- **`tools/model-fitting`:** scripts that take a generated model (Tripo GLB, FBX or OBJ) to a JK 3DO and MAT through
  Blender and the Blender Sith add-on: a meshopt decoder for Tripo's compressed GLBs, reduction (collapse, or Wren's
  unsubdivide and planar dissolve for quads), flat-face triangulation, supersampled baking onto fresh UVs, fully lit
  glow faces, UV sheets for a painter, and a mesh merger for testing a model as one mesh. With Wren's per-mesh budget and lessons (Wren, AI collaborator, via Grok
  Bot; MIT).
- **Agent parity, second batch:** `flipSurfaces`, `mirrorSectors`, `mirrorThings`, `mirrorLights`, `rotateThings`,
  `rotateLights`, `duplicateSector`, `fitAndAdjoin`, `stitchSurfaces`, `mergeSurfaces`, `mergeSectors`,
  `subdivideSurfaces`, `insetSurface`, `planarizeSurfaces` and `repairSurfaces` (92 operations) give the agent the app's
  Transform commands and the remaining Surface and Sector commands over the same core functions. A rotated or mirrored
  Thing takes the one sector it lands strictly inside, or is refused. Operations that renumber faces or rooms are
  refused once COGs are placed, as the cleaves are. `docs/agent_parity.md` is updated.
- **Packages refuse models Jedi Knight cannot load:** `package-plan`, `package-apply` and the app's packaging read
  every 3DO they include and report `ModelOverEngineLimits` (an error) for each mesh over the engine loader's limits:
  512 vertices, 768 texture vertices, 512 faces, 24 corners on a face. JK refuses such a model whole, so its Thing
  draws nothing; found when Lumen's 1,199-face pump never appeared in retail. Core `model3doEngineLimitIssues`; the
  importer's limit constants now come from the same place.
- **Fully lit model faces in snapshots:** a 3DO face in light mode 0 (fully lit), such as a lamp's lens, now draws at
  full brightness in `snapshot`, as in the engine, instead of taking its sector's ambient light.
- **Light Baker conventions in the bake:** RED's bake follows some of LadyEebs' JED Light Baker, so a level lit for her
  plug-in bakes much the same in RED; everything is baked into corner light, so levels stay retail compatible. A light
  flagged `0x02` is a sun: the direction from the anchor (`0x08`, or the origin) to the light points at it, and it
  reaches a corner only when a ray walked through the adjoins leaves through a sky surface, at `intensity x cos`, fading
  through a ceiling sky near the horizon. A light flagged `0x20` multiplies the light within its range by its color,
  fading to no change at the range (in MotS `0x20` stays Affect Arch Things). Two opt-in options: `angleShading`
  (N·L for point lights and emissives) and `waterAbsorption` (light that crosses underwater sectors takes on their
  tint; a body of water absorbs `pow(tint, min(depth, 1 m))` however many sectors it spans). The agent's `bakeLighting`
  takes both and reports `angleShading`, `waterAbsorption`, `sunLights` and `multiplyLights`; the app reads them from
  `lighting/angle_shading` and `lighting/water_absorption`, and its light Flags editor offers Sun, Sun anchor and
  Multiply. Core `LightingBakeOptions`, `LF_Sun`, `LF_SunAnchor`, `LF_Multiply`. Separately, fixes for four bugs found
  while reading her baker (refraction that never changed a ray's path, water absorption that counted the air and
  repeated per sector, N·L applied twice with physical falloff, and multiply lights going black at their edge) are
  prepared as pull requests for her repository.
- **Agent parity, first batch:** `deleteThings`, `deleteLights`, `deleteCogs`, `setSectorProperties` (extra light,
  tint, sound), `setSurfaceProperties` (extra light, UV scale), `unadjoinSurfaces`, `makeUnderwater`,
  `placeSectorLights` and `removeRedundantVertices` (77 operations) give the agent those app commands over the same
  core functions; each reports in `editReports`. `docs/agent_parity.md` inventories every app command against the agent
  and lists the gaps still open.
- **The agent writes JED, and opens ASC and LEV:** `convert` and `new` write `.jed` (JK and MotS), and `plan`/`apply`
  take `outputFormat: "jed"` to write an edited level as JED; without it a JED input still plans JKL. Each JED is
  read back first and refused (`jedRoundTripLoss`) if the project, sectors, faces, corners, Things, their templates,
  lights or COGs change. What JED cannot hold (level templates, Thing instance names) is listed in `jedLosses` and is
  written only against the reviewed output hash (`jedLossUnacknowledged` otherwise). `inspect`, `plan` and `convert`
  open `.asc` and `.lev` as the app's Open does. The JED writer now names each Thing's template, not its instance name:
  a JKL Thing whose name differed from its template came back from JED with a template that does not exist (the app's
  JED save had the same fault). The MCP `sed_convert` description lists the new formats.
- **Mirror floors:** `mirrorFloor {sector, surface, reflectivity?, openingMaterialIndex?, allowOverlap?}` (68
  operations) is a reflection retail Jedi Knight can draw. The room is copied upside down under the named floor face
  and the floor becomes a translucent portal into the copy that still holds the player up (visible, no movement,
  floor and collision flags), so the renderer's fixed translucent blend shows the room reflected in the floor. The
  copy reflects every vertex, reverses each face's corners and keeps their texture coordinates, which mirrors the
  textures; it is appended as the last sector, so no sector or surface number moves. Its doorways become walls, each
  textured as the continuation of a wall in its plane where the room has one. A copy that would overlap another room
  is refused unless `allowOverlap` is true (nothing can enter it). `bakeLighting` treats each mirror floor as solid
  for the bake (both faces get the editor's block-light bit, then their flags are restored, so the level never
  carries it) and then copies the room's light into the reflection at `mirrorReflectivity` (default 0.5); its
  summary reports `mirrorFloors`. Mirrors are found by geometry, so a room edited after its mirror was built needs
  the mirror rebuilt. Core `levelAddMirrorFloor`, `levelFindMirrorFloors`, `levelRefreshMirrorFloors`. Walked in
  OpenJKDF2 on a copy of Moonwell Relay.
- **Translucent faces in snapshots:** the software snapshot draws translucent world faces (face flag 0x2) after
  everything opaque, farthest first, blended over what lies behind them at the engine's 90/255, testing depth without
  writing it. A mirror floor, a window or a water surface now shows what it covers instead of being drawn solid.
- **Painted lamp glows:** `mat-create` takes `paint {glows, fills, wrap}`: soft additive glows (strength*(1-d^2)^2,
  screen blend) and solid lens fills painted into every cel before the MAT is built, wrapping across tile edges. One
  request made as RGB565 and as dithered indexed8 gives a 16-bit MAT and its 8-bit twin. Core `paintGlows`.
- **Lamp cuts:** `carveSurfaceRect {sector, axis, at, min, max, materialIndex?, uvSize?, lightMode?}` (67 operations)
  cuts a rectangle out of the free faces on an axis-aligned plane of a room and gives the pieces a material, a texel
  fit stretched across the rectangle (keeping each face's handedness) and a light mode, so a fixture or lens can be
  fully lit. Height cuts go first so the cuts across add no corners to the floor or ceiling; built after a mirror-floor
  test made a 36-corner floor the engine refused. Faces are found again by geometry after every cut.
- **Level master colormaps:** `red-agent cmp-master-create` (MCP `sed_cmp_master_create`, 42 tools) builds a master
  colormap with new colours in the per-level palette slots 192-254, as the stock level masters do, so 8-bit textures in
  colours dflt.cmp lacks (teal, violet) stop dithering into noise. Slots a protected MAT draws are passed over and
  reported; colours can be fullbright (8-bit lamps). Light and transparency entries for the new colours follow the
  rules measured on dflt.cmp (luminance-weighted nearest colour: 98.7% of its light tables reproduced exactly);
  every other byte is the master's. Core `makeMasterCmp`, `nearestCmpColor`, `matPaletteIndices`.
- **Player starts left out of static Thing previews:** with `"thingMode": "static"`, snapshots and overviews now omit
  Things whose effective type is `player` (reported as `omitted-player-start`), because the game never draws a start
  from the player's view: a capture from the start position looked out through Kyle's head. `"playerStarts": "draw"`
  shows them. Found comparing Moonwell captures with the engine.
- **Stale collide boxes no longer hide portals:** a cut room kept the collide box of the room it came from, and the
  JKL writer kept an authored box over the computed one. The engine treats a Thing inside a sector's collide box as
  inside that sector without testing its faces, so in the written level a player could not cross the new portal: the
  game held them in the old sector and undid the move. The writer now keeps an authored box only while all its
  corners are inside the sector and otherwise writes the computed one. Found walking a carved copy of Moonwell Relay
  in OpenJKDF2.
- **Tinted colormaps carry a transparency table:** `cmp-create` now copies the master's transparency table (flags 1)
  when the master has one. The stock tinted maps have none, and a translucent face in a tinted sector (water in a
  coloured cistern) would leave the 8-bit renderer without a table to blend through; the table blends palette
  entries, and the palette is the master's, so the master's table is the right one.
- **Surface corner limit:** `validate` reports `surface-corner-limit`, an error, for a JK, MotS or Droidworks surface
  with more than 24 corners. The engine refuses such a face, and with it the whole level, but RED called the level
  valid. Cleaving hands the cut points to neighbouring faces, so a busy wall can pass the limit without a
  25-sided face ever being drawn.
- **Delete rooms from the agent:** `deleteSectors {sectors, materialIndex?}` removes rooms so a volume can be carved
  by cleaving and deleting (a bridge across a void, a pillar), with the faces that were portals into them sealed as
  textured, colliding walls in the given material. Refused while a Thing stands in a named room or once COGs are
  placed.
- **Geometry operations on a level RED wrote:** after a cut across a slanted edge, the level as written could not be
  cut again or gain a room anywhere: the corner the cut put on the edge was rounded to the file's precision, and the
  agent's room check, stricter than the editor's, refused it as no longer convex. Rooms read from a file are now
  admitted with the allowance the editor's geometry tools give their inputs; new rooms stay strict. Found while
  tessellating a copy of Moonwell Relay for baked lighting.
- **Tinted colormaps:** `red-agent cmp-create` (MCP `sed_cmp_create`) makes a tinted CMP from the level's master
  and an RGB tint, the way the stock red maps are made: the 8-bit renderer takes the colour from its light tables
  and the hardware renderer from its header tint. Give it to a sector with `registerColormap` and
  `setSectorColormap` to colour a room without engine changes.
- **Baked-light snapshots:** `snapshot` and `overview` accept `"lighting": "baked"`, which shades each corner by its
  stored light as the game combines it (sector and face extra light, light mode 0 fully lit) and multiplies a
  sector on a non-master colormap by that colormap's header tint, read from the resource archives and reported in
  `colormapTints`. A bake, emissive faces and tinted colormaps can be judged from a RED image before the game is
  started. The image approximates the 16-bit hardware renderer, not the 8-bit light tables. The default stays
  sector ambient.
- **Stair rise advisory:** straight and switchback agent recipes accept an optional caller-selected maximum riser.
  Plan/apply reports warn without clamping geometry, prescribing a universal threshold or claiming gameplay safety.
- CLI/MCP snapshots and overviews accept optional `thingMode: "static"` for bounded LOD0/rest-pose 3DO and
  classic cel0 SPR previews with shared depth, source provenance and explicit omission diagnostics. The default
  world-only profile remains unchanged; no runtime animation, lighting or gameplay parity is implied.

- **MAT request discovery:** `schema mat-create` exposes the indexed8/RGB565 request contract, shared with the MCP
  tool catalog, while retaining existing conversion, captured-file and create-only publication behavior.
- **Model and archive request discovery:** `schema model-import` and `schema archive-create` expose those request
  contracts, shared with the MCP `sed_model_import` and `sed_archive_create` tool catalog. A contract test runs
  each fixture through both the schema and the command, so they cannot drift apart on request shape.
- **Conform Sealed Seams in the editor:** **Map > Conform Sealed Seams** closes the sealed-seam T-junctions validation
  reports, as one undoable edit, with the core pass behind the agent's `conformSeams`. Exact corners go in without a
  question; angled-edge corners are offered first; competing corners are never inserted, and the first seam left is
  selected.
- **Loose resources on case-sensitive file systems:** a loose file now resolves whatever the case of its folders
  and name, as archive entries already did. On Linux a resource folder copied from Windows, or one whose spelling
  differs from the level's (`MISC/CogStrings.uni` for `misc/cogstrings.uni`), used to read as missing, so the editor
  fell back to an archive copy or showed nothing, and Save JKL & Test staged resources the game already had.
- **Snapshot and overview request discovery:** `schema snapshot` and `schema overview` expose the two image
  request contracts, shared with the MCP `sed_snapshot` and `sed_overview` tool catalog and held to the commands
  by the same contract test.
- **Overview image limit (behaviour change):** an overview with `output` rendered any positive size, so one request
  could ask for tens of gigabytes of image and depth buffer. A rendered overview now takes snapshot's upper limits
  (2048 pixels per side, 2,097,152 pixels) and refuses more as a usage error. Framing without `output` is unchanged.
- **Wall UV projection (behaviour change):** `batchUvProject` and the Workbench's Batch UV projection ran V up the
  wall for the +X, -X, +Y and -Y directions, so every projected wall texture was drawn upside down in the game.
  They now run V down the wall and keep U x V on the direction. Floors and ceilings (+Z, -Z) are unchanged. A
  build script that compensated for the old result needs that compensation removed. Projecting toward a wall
  (against its inward normal) shows the texture as its image is stored; projecting along the inward normal shows
  the mirror image, which is the handedness new faces and the retail levels' walls have.
- **Connect:** the `connectSurfaces` patch operation is the editor's Connect for the agent. Two overlapping walls
  are cut along each other's outline and their shared area becomes the portal, so a doorway through an `addBox`
  frame is one operation per side instead of four cleaves and an adjoin. The receipt names the portal faces.
- **Seam conforming:** the `conformSeams` patch operation resolves the sealed-seam T-junctions `validate` reports
  by inserting each neighbour's corner on the edge that lacks it. It splits and renumbers nothing, so it works on
  levels with placed COGs, and it refuses the whole operation rather than leave a partial edit. The receipt
  reports every insertion. See [conforming sealed seams](docs/headless_validation.md#conforming-sealed-seams).

- **Model lighting:** inspect and bake ordinary 3DO vertex lighting through the portable core, CLI, and MCP. New
  asset variants retain all LODs and every non-light source byte. Recipes support scalar/RGB profiles, point and
  directional lights, optional bounded opaque self-occlusion, reviewed output hashes, and create-only publication.
- **Import shading:** OBJ/GLB import preserves authored normals and hard edges by default, with explicit geometric
  recalculation and normal-split diagnostics. Inverse-transpose GLB normals retain valid directions at extreme scales.
- **MCP reliability:** path checks resolve existing symlink targets; journals reject unsafe paths and damaged history.
  Checked journal I/O prevents execution when the initial record fails and discloses a command that ran when its final
  journal record cannot be saved.
- **Linux verification:** CI includes the Qt-free core and agent suite. Its synthetic capture-runner tests need no
  Xvfb; the Linux Qt test gate and real Linux engine captures still use a private Xvfb display.

Model baking is a headless asset-authoring workflow. GUI wiring, texture-aware/world occlusion, animated relighting,
and retail-game acceptance remain separate work; see [model lighting](docs/model_lighting.md).

## 0.6.0 (source milestone; no tagged release)

This version brings the preservation and automation review together with Red's Windows clipboard repair,
launch-to-test workflows, and focused viewport and packaging corrections.

### Highlights

- **Reliable Copy:** entity and architectural-lighting copies verify their private clipboard payloads before
  reporting success. Windows publication services delayed-render requests during bounded retries, and detected
  competing clipboard changes stop the retry instead of replacing the newer entry.
- **Game testing:** separate retail and OpenJKDF2 launch profiles for JKDF2 and MotS preserve the editable project
  path. OpenJKDF2-compatible direct-map startup and retail episode-menu startup are distinct workflows.
- **Preservation:** native project copy/no-op operations retain opaque optional state; unsupported edits refuse
  instead of silently discarding it. KEY editing retains engine fields, sparse identities and fractional timing.
- **Agent authoring:** connected room building, Thing/light operations, bounded detailed queries, stricter JSON and
  numeric validation, immutable resource snapshots, atomic new-file publication and raster depth/bounds fixes.
- **Editor regressions:** grouped resource-tab icons, decimal-format isolation, clipboard routing, selection history
  and architectural wireframe coverage have focused tests.
- **Packaging:** complete Qt notice lists travel through generated settings files, avoiding the Windows shell's
  command-length limit. Native build-tool tests cover long lists and literal path characters.
- **Linux and macOS previews:** a Release builds workflow packages the editor, `red-agent` and `red-mcp` for
  Linux x86_64 and macOS arm64. Floating-point text parsing goes through `sed::text::fromChars`, which falls back to
  a locale-independent parser where Apple's libc++ lacks the standard overloads. Vertex-color rows that overflow
  a float are reported unavailable on every platform, not only under MSVC.

### Verification boundary

The release record distinguishes automated source checks, native editor tests, isolated package startup and actual-game
acceptance. A launch plan or successful process start does not establish playable geometry, COG execution or complete
retail/OpenJKDF2 feature parity. See the [capability matrix](docs/capability_matrix.md) and
[gap register](docs/gap_register.md) for remaining compatibility work.

## 0.5.0

Version 0.5.0 converts all 45 known legacy JED/SED plug-in families (E-01..E-19) to working native RED
equivalents selectable in the editor and the headless agent, each with core implementation, tests, and
capability-matrix receipts. Design-gated items are recorded in the gap register instead of guessed.

### Highlights

- **Light Baker (E-17):** fullbright surfaces emit light, with bounce and sky-emission profiles in the
  editor (QSettings-backed) and agent `bakeLighting`.
- **Recipes and builders (E-02..E-07, E-09, E-10, E-14):** masked surface recipes, stairs/switchback/
  spiral/dome/swept-corridor builders, sector arrays, heightmap terrain with 3DO model output, prefabs,
  thing paths, underwater and breakable-glass compounds.
- **Workbench (E-01, E-08):** level statistics, planar/cylindrical/spherical batch UV projection in the
  Workbench dialog and agent `batchUv*` operations.
- **Assets and scripts (E-11, E-12, E-13, E-18):** agent `cog-check` lexical COG preflight against the
  measured JK/MotS verb registries, KEY timeline editing plus `key-inspect` (with KEY↔3DO node
  cross-checks), DXF export/inspection and the scoped DXF-to-sector compiler, and the `mat-inspect` /
  `mat-export-png` MAT bridge.
- **CI:** GitHub Actions now runs the core gate and the full Qt build on every push.

### Verification boundary

The core/agent MSVC Release gate passes 102/102 CTest entries and the full Qt Release build is green,
including `sed_app_main_window_tests --legacy-tools`. Runtime/game acceptance remains unverified: the
local OpenJKDF2 fork's capture path completes no frame (see gap register F-09), and E-16 (shadow model)
and E-19 (typed extension API) await owner design decisions. See the
[capability matrix](docs/capability_matrix.md) and [gap register](docs/gap_register.md).

## 0.4.1

Version 0.4.1 restores legacy-editor workflows and plug-in compatibility, adds native editing recipes, and fixes
transaction, identity, and input-validation defects found during the follow-up review.

### Highlights

- **Restored Pascal SED commands:** Paste in Place, Revert to Saved, Make a Backup Copy, automatic `.bak` creation,
  Duplicate Entities, Planarize, Calculate Angle, grid-relative transforms, surface-flag repair, component rebuilding,
  Delete Saved Shape, Make Door, camera helpers, and keyboard Nudge.
- **JED plug-ins:** the Plugins menu hosts legacy `IJED`/`IJEDLevel` DLLs, including an out-of-process bridge for
  32-bit plug-ins and crash isolation. The bridge does not provide a sandbox or Pascal SED `ISED` compatibility.
- **Native editing recipes:** Remove Redundant Vertices, Place Sector Lights, Build Stairs, Fit and Adjoin,
  Make Underwater, and Make Breakable Glass provide native alternatives to legacy plug-ins.
- **Game Preview:** adjustable texture brightness is available without changing the level or Editor view.
- **Review fixes:** Planarize and recipe validation preserve level state on refused inputs; orphaned 3DO meshes no
  longer leak into hierarchy-expanded loads; MotS ARCH previews resolve sparse source identities; shared Thing-frame
  operations are available through reviewed agent and MCP workflows.

### Verification boundary

The configured core-only MSVC Release build and all 88 configured CTest entries passed after the final review fixes.
The complete Qt Release gate, package-specific checks, native visual acceptance, and actual-game acceptance remain
separate requirements. See the [capability matrix](docs/capability_matrix.md) and [gap register](docs/gap_register.md)
for the current evidence and open limitations.

## 0.4.0

Version 0.4.0 is a ground-up C++ rebuild of SED using Qt and OpenGL. It carries forward the Sith/JED level-design
model in a modern editor, with geometry authoring, resource tools, project recovery, and a redesigned viewport workflow.

### Highlights

- **Native projects and engine export:** **Save** and **Save As** create the editable `.sed` project, which retains the
  level and supported editing-session state. **Export** and **Export As** write game formats separately: `.jkl` for
  JKDF2/MotS and `.ndy` for IJIM. Optional legacy `.jed` export remains available for JKDF2/MotS. See the
  [save and export guide](docs/user_guide.md#15-save-save-as-and-engine-export).
- **One editing viewport:** Editor mode brings level authoring into a WYSIWYG 3D view, with selectable edit modes,
  multi-selection, configurable camera and input controls, transformed grids, and project-aware snapping. Game Preview
  provides a separate read-only rendering and inspection view.
- **Geometry and UV authoring:** Rebuilt sector and surface editing with staged Multi-cut, editable rectangle, N-Gon,
  arch, and star shapes, plus Join, Merge, and surface extrusion workflows. The docked UV editor adds multi-island
  transforms, Smart UV tools, alignment, stitching, packing, and snapping. Accepted edits preserve history and reject
  invalid previews without partially changing the level.
- **Lighting:** Author baked lights and recalculate their affected regions asynchronously. Inspect frame-local Thing
  lights and headlights, IJIM Sector point lights, and MotS Arch model-vertex lighting in the viewport.
- **Scripts and resources:** The COG Script Editor adds multi-file editing, diagnostics, completion, formatting,
  outlines, and resource helpers. Separate SPR, SND, and UNI editors provide project-aware controls and previews, with
  docked or detached files, local history, and Save All. Template editing and resource discovery are also rebuilt.
- **Session saving and recovery:** Native projects retain workspace and selection, open COG and resource-editor drafts,
  pending Multi-cut work, and optional Level Undo/Redo history. Autosave history, live crash-recovery checkpoints, and
  parity-assisted repair can recover some damaged files. Repair has bounded limits and is not a backup.
- **Reliability and performance:** File and resource readers validate input sizes, structure, and numeric values.
  JKL/NDY imports reject malformed records before a level is published. JKL/NDY exports stage and atomically replace complete
  output. Geometry previews validate before commit, accepted edits remain undoable, and rejected previews leave the
  level unchanged. Asynchronous lighting and asset preparation, targeted viewport updates, and bounded rendering and
  resource caches reduce repeated work.

### Known limitations

- The Pascal DLL plugin system has no source-compatible C++ API, Plugins menu, or Plugin Developer Mode. See the
  [verified Pascal compatibility gaps](docs/porting_guide.md#verified-live-pascal-gaps).
- Game Preview renders and inspects a level. It does not run an executable gameplay simulation. The shaded viewport
  also does not reproduce MotS special shading for 3DO hierarchy nodes marked `0x2`.
- Clipboard workflows have no **Paste in Place** or Insert-style duplication of the selected Sector/Thing/light set.
  Standalone Surface, Edge, and Vertex copy/paste is also unavailable. Copy/paste for Sectors, Things, and baked lights
  is supported.
- JED remains available for import and migration, but `.jed` export is limited to JKDF2/MotS. IJIM exports NDY
  instead. LEV and ASC can be imported, but have no export paths. General 3DO hierarchy authoring, GOB/GOO project
  creation, and launching the game from SED are also unavailable.
- Native recovery repairs only corruption within its checked limits and cannot replace independent backups. SED has no
  **Revert to Saved** or **Make a Backup Copy** command and does not create an automatic `.bak` before overwriting a
  level. Explicit UV pivot choices and unaccepted Template Editor modal drafts are not restored. See the
  [editor-state inventory](docs/editor_state.md).

## Version 0.3
- Fixed the flag editor to allow simultaneous selection of water and lava surface flags, enabling the creation of 'cold water' surface types.
- Changed keyboard shortcut for View-To-Grid command in the Map Editor [PR #36](https://github.com/smlu/SED/pull/36) 
- Updated keyboard key commands in 3D Preview [PR #36](https://github.com/smlu/SED/pull/36) 
- Fixed calculating intensity from RGBA color
- Fixed assigning blue channel in ``SurfaceSetVertexLight` JED plugin API function
- Updated C/C++ SED plugin SDK
- Fixed plugins code
- Added missing definition for `TCOMWFRenderer.DrawThing`
- Changed `TSedPluginLoad` calling convention to `cdecl`
- Changed default data structure alignment to 8 bytes (quad word)
- Fixed calculating intensity from RGBA color
- Added plugin developer mode
- Unify procedure for showing options dialog  
  This resolves issues where not all parts of editor were refreshed after new changes were made to the editor settings.

- Map Editor:
  * Fixed DPI scaling
    This fix also resolves map movement with keys when zoomed in

- 3D Preview:
  * Fixed rendering MOTS level without UV clamping
  * Added option to render in solid geometry mode

- Flags Editor:
  * Removed Clamp X/Y flags for JKDF2 & MOTS projects

## Version 0.2.0
- Fixed division by zero in `FindUVScales` function.
- Fixed calculating yaw & roll angles in `TMatrix43.ExtractPYR` function.
- Fixed scaling color component when recoding MAT texture pixel to destination format.  
  This fixes the issue with the color component being scaled to 0xFF when recoding from 16-bit to 24-bit or 32-bit format and vice versa.  
  In essence, it affects the texture color, especially the alpha channel where solid textures with alpha channel were not fully opaque due to now fixed scaling issue.
- Replaced unit `GLunit` with `dglOpenGL` to support OpenGL up to version 4.6.
- Removed obsolete and unused code & units.

- Map Editor
  * Deprecated software renderer in favor of OpenGL renderer.
  * Renamed renderer units

- 3D Preview:
  * Implemented horizon sky rendering in 3D preview (OpenGL only) [PR #35](https://github.com/smlu/SED/pull/35)
  * Added selection no-clip option to 3D preview settings. [PR #28](https://github.com/smlu/SED/pull/28)
  * Fixed acquisition/release of OpenGL context in `TOGLPRenderer` class.  
  * Fixed thing/surface selection in 3D preview when OpenGL is used.
  * Fixed 'Snap Grid to Item' and 'Cleave by Grid' hotkeys [PR #31](https://github.com/smlu/SED/pull/31)
  * Fixed ceiling sky depth to fall behind the level geometry and thing objects.
  * Deprecated DirectX GAPI: The DirectX Graphics API is being deprecated in favor of OpenGL.  
    The DirectX GAPI will be removed in the next major release.
  * Fixed incorrect sort range when flushing cached polygon
  * Fixed transparency rendering issues by improving distance calculation for sorting transparent polygons.  
    Now using full 3D world space distance from vertex to camera position instead of comparing vertices forward (y-axis) values,  
    which ensures correct rendering of overlapping transparent objects, especially in OpenGL.
  * Fixed rendering of translucent polygons in OpenGL by enabling alpha testing.
  * Updated OpenGL preview renderer to use curCamera FOV.
  * Refactored OpenGL renderer to replace all immediate‑mode (glBegin/glEnd) draws with batched dynamic VBO/IBO updates and single glDrawElements.
  * Renamed renderer units


## Version 0.1.0
- Added support for game Indiana Jones and the Infernal Machine (IJIM)
- Ported to latest Delphi version (unicode support)
- Added indication in window title bar when level is changed (asterisk char '*' is added at the end of filepath)
- Added option to import 3DO as sector to current project
- Added support for 24/32 bit MATs
- Added support to rotate texture UVs of multiple selected surfaces
- Added command to stitch & copy surface properties (Ctrl + stitch key(s))
- Added warning messages when trying to build sector/surface and selected surfaces/edges/vertices doesn't belong to sector
- Added new struct TColorF which represents normalized RGBA color
- Added TVector, TVector2 and TMatrix classes which implements vector and matrix arithmetics
- Added live update of Item editor when item is changed in map editor / 3D preview
- Added templates merge from level on level load
- Added multi-selection count
- Added paste in place command (Ctrl+Shift+V) which pastes from clipboard objects at their copied (original) position
- Editor configuration is now stored in sed.ini and not in windows register
- Changed default behavior to require confirmation before reverting to the saved state. Removed shortcut Ctrl + R
- Fixed adjoin surface properties when undoing sector changes
- Fixed saving surface info for adjoin surface when undoing sector cleaving.
  Due to call to DeleteSector in the undo stack the adjoin parameters were reset to solid surface.
- Fixed adjoin cleaving to leave adjoin surface properties unchanged (e.g.: not resting faceflags/surfflags to 0, not setting geomode to 0 etc..)
- Fixed bug when pasting from clipboard a non-thing data as thing which resulted in locking system clipboard
- Fixed crash in extra mode when no extra object is available
- Fixed layering thing when snapping to surface (bring thing to surface)
- Fixed surface material undo after stitching surface
- Fixed saving the correct sector to undo history before adjoin is changed in `RemoveSurfRefs`
- Fixed rotating multiple objects over pivot
- Fixed sector geo undo when sector is first changed then deleted in the same undo frame.
  This fixes undoing sector join.
- Fixed surface adjoin parameters when pasting sector from clipboard
- Fixed sector(s), light(s) and thing(s) position offset when pasting from clipboard
- Fixed left and right rotating of texture UVs
- Fixed selecting new item on visible layer after current item is deleted.
- Fixed to not highlight last deleted item
- Fixed various out of bounds reads
- Fixed merged surface(s) max vertices
- Fixed calculating surface normals
- Fixed sector values change undo on texture UV scale
- Fixed update on state change (game object, sector, surface etc..)
- Fixed progress dialog to not show up when app is not active
- Fixed resetting auto-save timer
- Fixed returning success when cleaving sector succeeds
- Fixed emitting sector changed notification when adjoining surfaces (MakeAdjoinSCUP)
- Fixed thing undo when adding new thing onto current surface
- Increased undo steps to 1024
- Optimized texture straightening algorithm to perpendicular align texture UVs
- Object editing is immediately updated in the map editor / 3D preview
- Refactored code to use RGBA colors internally
- Removed Direct3DRM
- Removed requirement for game CD (JKDF2 & MOTS)
- Updated UI and enabled per monitor DPI awareness
- Updated SPrintf to allow 0 left padding in the format (max len 9). e.g. "%1.2f" will format 0.25326 as 0.25.

- 3D Preview:
  * Added support for mouse navigation
  * Added Thing rotation via Ctrl + mouse wheel
  * Added Thing translation via Shift + W/A/S/D
  * Added command to move camera to item position (F5)
  * Added command to move Thing to camera position
  * Added command to bring Thing to surface (B)
  * Added commands extrude (Shift + X) and extrude & expand (Ctrl + X)
  * Added command merge (M)
  * Added command join (J)
  * Added command to clear multi-selection (Backspace)
  * Added command to select camera sector (Alt + S)
  * Added thing baked light rendering when light radius <= 0.01 (IJIM)
  * Added fog rendering (IJIM)
  * Added option to highlight selection and optionally surfaces with special properties (solid floors, cog linked surfaces etc...)
  * Fixed showing/hiding sectors and objects visible/hidden layer
  * Fixed selection of rotated model
  * Fixed model selection when clicking on its polygon face with the double-sided face flag set.
  * Implemented loop play of sector sound while camera is in sector
  * Implemented original triangulation algorithm
  * Implemented original rendering of sector tint color (JKDF2 & MOTS)
  * Implemented original vertex color blending (missing dynamic lights)
  * Render texture UV clamping (IJIM)
  * Render ceiling sky
  * Render 3DO model at highest level of detail (LOD 0)

- Consistency Checker:
  * Highlight warning & error entries
  * Added texture geomode check for solid surface
  * Added floor collision flag check
  * Added check for track surface (IJIM)
  * Added adjoin check for visible flag to be set when surface geomode is set to not drawn or translucent faceflag is set
  * Added total issues counter
  * Fixed current selected item when check is refreshed

- Item Editor:
  * Save undo when pasting frame to item
  * Save frame undo on change
  * Live update when current item changes in map editor/3d preview
  * Fixed selecting corresponding linked COG symbol in Placed COG editor
  * Sector:
    - Added fields:
      + ambient light
      + avg. light intensity (IJIM)
      + avg. light position (IJIM)
      + avg. light falloff (IJIM)
      + thrust (IJIM)
  * Surface:
    - Select the mirror adjoin surface when double-clicking the adjoin field
    - Fixed saving sector geometry undo on UV scale change or flip faceflags set/clear
  * Vertex:
    - Added vertex coords copy/past button
  * Thing:
    - Added color pick option for `light` & `lightintensity` param (IJIM)
    - Added sector selection on double click sector field
  * Light:
    - Added button for setting light to sector point light to selected sector(s) (IJIM)

- Flags Editor:
  * Sector:
    - Auto set/clear surface flags 0x80 - aetherium and 0x20000 - water for all sector surfaces when sector flags 0x2 - underwater and 0x100 - aetherium is set/cleared.
  * Surface:
    - Added IJIM surface flags and rename existing JKDF2 flags
    - Auto set collision surface flag when floor surface flag is set, and unset floor surfflag when collision flag is unset.
  * Thing:
    - Added IJIM thingflags and rename existing JKDF flags

- Map Editor
  * Added experimental perspective camera projection to map editor (shortcut: Num 5)
  * Added undo step when calculating lighting
  * Added support for mouse navigation & zooming
  * Added support for mouse wheel to PYR rotate selected Thing object(s)
  * Added thing & frame selection by mesh wireframe
  * Cleave sector(s) from any angle without needing to align with grid
  * Fixed calculating lighting on currently selected sector/surface/edge/vertex
  * Fixed cleaving in normal mode when view is parallel to the grid
  * Fixed scaling texture when in map editor
  * Fixed snap to vertex
  * Implemented snap to XY axis (Alt) and snap to grid (Ctrl) cleaving mode
  * [OpenGL] Implemented wireframe culling
  * [OpenGL] Changed wireframe rendering to use line loop instead of triangles
  * Prevent cleaving level geometry on invisible layer.
  * Removed command to calculate lighting for sectors on non-visible layers.
    Now light data can be calculated only on sectors that are on visible layer.
  * Render dashed object(s) on hidden layer
  * Set OpenGL as default wireframe API

- Placed COG editor
  * Fixed item selection on list refresh
  * Fixed updating COG form when selected item is assigned

- Options Window:
  * Added option to store lights data and layer info in JKL/NDY file
  * Added option to change cleave line color (default green)
  * Added color selection options for 3D preview window and cleave line
  * Added options to set display size of vertex
  * Added options to invert wireframe polygon cull coloring
  * Added option to set max vertex snap distance
  * Added option to lock map zoom in/out
  * Added option to enable/disable playing of sector sound in 3D Preview
  * Added new window resolutions for 3D Preview

- Recovery menu:
  * Added command: 'Fix solid surface(s)' which auto sets collision and floor surface flags to all selected surface(s)/sector(s)
  * Added command: 'Fix passable adjoin(s)' which sets not drawn geo mode (0) to all selected surface adjoin(s) that  can be passed through.

- Tool Window:
  * Added surface(s) rotation
  * Added surface(s) scale
