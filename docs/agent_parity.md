# Agent parity with the RED app

The goal is full feature parity: anything a level designer can do from RED's menus, panels and dialogs, `red-agent`
and `red-mcp` can do too. They do it as reviewed, transactional patches: `plan` writes nothing, `apply` publishes a new
file.

This page is the inventory of the app's commands against the agent. It's kept current as gaps close. Each row is one of
three things:

- **covered:** a patch operation or command does the job.
- **partial:** something covers part of the job; the row says which part is missing.
- **gap:** nothing covers it yet.

Commands that only make sense with a window (undo, tabs, camera, view toggles) are listed at the end as not applicable,
with the agent's equivalent where there is one.

## Files

| App | Agent | Status |
|---|---|---|
| Open (.sed, .jkl, .ndy, .jed, .asc, .lev) | every command opens all six; `.ned` too | covered |
| Save / Save As (.sed, .jkl, .ndy, .jed) | `apply` (format kept, or `outputFormat: "jed"`), `convert`, `new` | covered |
| Export Level as DXF / Import DXF | `export-dxf`, `dxf-inspect`, `dxf-import` | covered |
| Export Sectors as 3DO / OBJ | `export-sectors-model` (`.3do` and `.obj`, Qt-free in `sed_core`) | covered |
| Export Clean Floorplan / 16-bit Heightmap PNG | `export-floorplan` (`sed_export_floorplan`: China-ink floorplan + 16-bit heightmap PNG) | covered |
| Deep Thing Resize Family (`thing_resize_variant`) | `thing-resize` (`sed_thing_resize`: template + 3DO + PUP/KEY + SND/WAV + AI + projectile/explosion scale) | covered |
| Zero-Z-Fight Surface Decal & Brush Bake | `surface-stamp-decal` (`sed_surface_stamp_decal`: RGB565 MAT composite + UV backup) | covered |
| Multi-Layer Terrain Splat Atlas Bake | `terrain-bake-atlas` (`sed_terrain_bake_atlas`: barycentric K-layer RGB565 MAT bake) | covered |
| GeoSith Gameplay Assistants (Destructible Wall, Slash Grate, Conveyor, Wind, Hazard, Teleporter) | `destructible-wall` / `slash-grate` / `conveyor` / `wind-tunnel` / `hazard-sector` / `teleporter` (`sed_destructible_wall` .. `sed_teleporter`) | covered |
| Wall-Mounted `.redpreset` Assemblies | `preset-capture`, `preset-mount` (`sed_preset_capture`, `sed_preset_mount`: SHA-256 verified capture & wall-aligned portal mount) | covered |
| 3D Bishop-Frame Spline Corridors, Prefab Bend & Walkstruct Tubes | `spline-corridor` (`sed_spline_corridor`: open/closed convex sectors, bent chains, clipped 3DO tubes) | covered |
| Sector Edge Chamfer & Tapered Portal Collar Bevel | `bevel` (`sed_bevel`: symmetric dihedral edge chamfer + flush-aware tapered frustum portal collars) | covered |
| Enclosed 3D Beam/Pillar/Duct Cleave | `cleave-beam` (`sed_cleave_beam`: Oriented Bounding Prism lateral shielding + convex hull beam cleave) | covered |
| Smooth Ramp Sector Stairs & Enclosed Spiral Stairs | `cut-sector-stairs` (`sed_cut_sector_stairs`: non-snagging invisible ramp stairs + riser-gap spiral stairs) | covered |
| Hydrostatic & Sloped Spillway Water Fill Solver | `water-fill` (`sed_water_fill`: flood-solved pools/spillways, <=1 cleave/sector, 3-band wade footsteps, SectorThrust COG) | covered |
| Native 3DO Modeling Ops (Primitives, Cleave, Extrude, Dissolve, Mirror) | `model-topology-op` (`sed_model_topology_op`: Box/Cylinder/Sphere/Pyramid LODs, crack-free cleave, extrude, dissolve, mirror) | covered |
| Coplanar Wall Patch Simplification | `simplify-wall-patches` (`sed_simplify_wall_patches`: minimal convex wall polygons preserving portals, UVs, and PlacedCog bindings) | covered |
| Surface Inset, Point Extrude, Transsectoral Shell & Profile Lathe | `surface-shell-op` (`sed_surface_shell_op`: `inset-plane`, `extrude-to-point`, `build-shell`, `revolve-profile`) | covered |
| Multi-Hop BFS UV Chain Stitching | `uv-stitch-chain` (`sed_uv_stitch_chain`: rigid edge-hinge unfolding preserving corner lights + closed-loop seam delta) | covered |
| Congruent N-gon UV Transfer (`Copy_SF`) | `uv-transfer-congruent` (`sed_uv_transfer_congruent`: cyclic-shift + reflection matching preserving lights) | covered |
| 3DO UV Projection (`ForceRemap`) | `model-uv-project` (`sed_model_uv_project`: 6-way ortho, BoxAuto, Cylindrical, Spherical within <=768 TVs/mesh) | covered |
| Deterministic Surface Scatter Brush | `scatter-things` (`sed_scatter_things`: SplitMix64 + Poisson spacing, slope/margin guards, normal alignment) | covered |
| Thing Surface / Sector Alignment (`Move2SC`/`Move2SF`/`Rotate2SF`) | `thing-align-surface` (`sed_thing_align_surface`: quadrant-safe Sith PYR normal alignment + support clearance) | covered |
| Multi-Sector Pattern Arrays & Oriented Radial Thing Arrays | `array-sectors` (`sed_array_sectors`: linear/grid/radial sector cloning + portal auto-adjoining, radial Thing arrays) | covered |
| Parity Sector Builders & Dissolve (`addCone`/`addSphere`/Quickhull/Dissolve) | `parity-sector-op` (`sed_parity_sector_op`: `add-cone`, `add-sphere`, `sector-from-points`, `dissolve-vertex`, `delete-surface-merge`) | covered |
| Static 3DO Thing Merge & Schema-Typed COG Renumbering | `merge-static-things` (`sed_merge_static_things`: SAH/k-means cluster merge + COG Thing slot remapping) | covered |
| Retail World-Things Slot & Dynamic Headroom Audit | `audit-runtime-headroom` (`sed_audit_runtime_headroom`: 640-slot ceiling, E/M/H/MP active counts, spawner audit, buffer clamp) | covered |
| MotS `4N` Dynamic RGB Storage Prep (`LIGHT-04`) | `prepare-dynamic-rgb` (`sed_prepare_dynamic_rgb`: reversible corner-0 `LightingAdjustmentEntry`) | covered |
| Finite Multi-State Crossfade Lighting Compiler | `compile-lighting-states` (`sed_compile_lighting_states`: symbol-budget-chunked master + worker COGs) | covered |
| Mission Script Assistants (`Goal!` / `PathFinder` / `CutMaster2`) | `mission-script-assistant` (`sed_mission_script_assistant`: `goals-uni`, `actor-patrol`, `timeline-cutscene`) | covered |
| Retail & Portal Hygiene (`EWOK` / `Sky Flagger` / COG Perf Lints) | `retail-portal-hygiene` (`sed_retail_portal_hygiene`: Use reach, COG label-shadow/pulse lints, zero-ambient lift, hidden portal MAT purge, sky flags) | covered |
| Articulated 3DO Rigging & >64-HNode Companion Split | `model-articulation-op` (`sed_model_articulation_op`: `audit-seams`, `insert-plug`, `stance-reanchor`, `companion-split`) | covered |
| Sky Projection, Validation & `256x256` Panorama Resampler | `sky-panorama-op` (`sed_sky_panorama_op`: `validate`, `preview`, `resample`) | covered |
| AI Sight, Ballistic Jump Arc, Snell/TIR Water Rays & `LEVELGEO` Blockers | `gameplay-sight-jump` (`sed_gameplay_sight_jump`: `ai-sight`, `jump-arc`, `water-optical-ray`, `static-levelgeo-blockers`) | covered |
| Sith `.par` Particle Clouds & Doppler/Underwater Spatial Audio | `par-audio-op` (`sed_par_audio_op`: `par-build`, `audit-sound-reach`, `spatial-sound-emitter`) | covered |
| Compaction-Immune Structural Level Diff | `level-structural-diff` (`sed_level_structural_diff`: persistent ID + 3D AABB/vertex IoU >= 0.85 matcher) | covered |
| Binary glTF 2.0 (`.glb`) Level Scene Export | `export-level-glb` (`sed_export_level_glb`: Y-up, deduplicated PNGs, `COLOR_0` lighting, 3DO hierarchies, cameras) | covered |
| Export Heightmap Terrain Model (3DO) | `terrain-3do`, `terrain-3do-tiles` | covered |
| Mount Archive / Add Resource Root | per request: `resourceArchives`, `resourceRoots`, `gobs` | covered |
| Level Statistics / Health / Craft Critic | `statistics`, `level-metrics`, `craft-audit` (`sed_craft_audit`, optional `engineProfile`) | covered (agent has full Anti-1997 Craft Critic; see `docs/lumen_grade_workflow.md`) |
| Target Engine Budget Profiler & 2D Heatmap (`STD3D_MAX_TEXTURES = 4096`, VRAM/WASM RAM, 8,192-tri flushes) | `engine-budget-audit` (`sed_engine_budget_audit`) | covered (agent/MCP; see [target_engine_profiles.md](target_engine_profiles.md)) |
| JKWeb/JKZone & MotS-Fixes Episode / `-path` Mod Bundler + `models.dat`/`sabers.dat` Merge | `jkweb-bundle` (`sed_jkweb_bundle`), Target Engine Profile selector in Archive & Package Authoring | covered (see [target_engine_profiles.md](target_engine_profiles.md)) |
| Player View Audit (see-through models, walls that do not stop the player, pickups on one spot) | `player-view-audit` (`sed_player_view_audit`) | agent only; no editor menu yet ([contract](player_view_audit.md)) |
| Outdoor Room & Shared Windows | `addOutdoorSector`, `openOutdoorWindows`; `unadjoinSurfaces` closes a window | covered (agent and MCP only; the editor keeps and checks windows but has no command to open them) |
| Road Builder (smooth line, banked bends, box, canyon, arch or tube, curbs, windows, loops) | `buildRoad` | covered (agent and MCP only; no editor dialog) |
| Swoop Ride Check | `ride-audit` (`sed_ride_audit`) | covered (agent and MCP only; no editor dialog) |
| Thing Light Places (the renderer's 32 lights a frame) | `query` collection `thingLights` (`sed_query`) | agent only; no editor menu yet ([contract](thing_light_budget.md)) |
| Level Fog for OpenJedaii (write and check `misc\fog.json`) | `fog-profile` (`sed_fog_profile`), `fog-check` (`sed_fog_check`) | agent only; no editor menu or fog preview yet ([contract](level_fog.md)) |
| Online SP Co-op Readiness Audit & Safe Auto-Repair (`jkCoop`) | `coop-audit` (`sed_coop_audit`), patch op `repairCoopReadiness` | agent & MCP ([contract](coop_mp_and_mcp_verification.md)) |
| JKWeb 32-Player MP Flow & Spawn-Kill LOS Matrix | `mp-flow-audit` (`sed_mp_flow_audit`) | agent & MCP ([contract](coop_mp_and_mcp_verification.md)) |
| OpenJKDF2 MCP 1.3.0 Shot-Pack Verification Plan & Receipt Grader | `openjkdf2-verify-plan` (`sed_openjkdf2_verify_plan`), `openjkdf2_mcp_bridge.py` + **Tools > Engine Capture…** shot-pack export & `--gfx-preset` selector | covered ([contract](coop_mp_and_mcp_verification.md)) |
| Adaptive Lighting-Loss Cuts & `FULLYLIT` Bounce | `light-loss-cuts` (`sed_light_loss_cuts`) | covered |
| Spatial COG Wiring Overlay / Reverse Lookup | `cog-wiring-graph` (`sed_cog_wiring_graph`) | covered |
| Template Provenance & Inheritance Inspector | `template-provenance` (`sed_template_provenance`) | covered |
| Indexed MAT Palette Check & 16-bit RGB565 Promotion (optional tint, fullbright share) | `mat-convert-16bit` (`sed_mat_convert_16bit`) | covered |
| Modern Graphics Per-Level Depth Fog (`misc/fog.json`) & Snapshot Fog Preview | `fog-author` (`sed_fog_author`), `snapshot` `fogJson` (`sed_snapshot`) | covered (CLI/MCP + software preview); the 3D view of the editor does not draw this fog yet |
| Modern Graphics JKGM PBR Sidecar Pipeline (`metadata.json`, MD5 signatures, level audit, MAT+CMP scaffold) | `jkgm-pbr` (`sed_jkgm_pbr`) | covered (agent and MCP; [Modern Graphics authoring](modern_graphics_authoring.md)) |
| Tools > Material Authoring (8-bit indexed, 16-bit RGB565, 16-bit ARGB1555 cutout, up to `2048×2048` with 1-mip UV advisory) | `mat-create` (`sed_mat_create`) | covered |
| MotS to Jedi Knight Lighting Reduction & ARCH Model Bake | `mots-jk-light` (`sed_mots_jk_light`), `model-arch-bake` (`sed_model_arch_bake`) | covered (agent and MCP only; no editor dialog) |
| Save JKL Test / Game Preview | `launch-plan` plans the launch; `snapshot`/`overview` preview the level | partial: the agent does not start the game |
| Episode / Campaign Editor | Standalone `package-plan` / `package-apply` build a one-level episode GOB | partial agent campaign-authoring coverage; GUI Project Cockpit separately packages multi-level portable projects |

## Edit

| App | Agent | Status |
|---|---|---|
| Find / Find Next / Find Previous | `query`, `select`, `workbench-query` | covered |
| Delete sectors | `deleteSectors` | covered |
| Delete Things / lights / COGs | `deleteThings`, `deleteLights`, `deleteCogs` | covered |
| Delete surface / vertex, Force Delete Vertex | `parity-sector-op` (`sed_parity_sector_op`: `dissolve-vertex`, `delete-surface-merge`) | covered |
| Copy / Paste Entities, Paste in Place | `prefab-capture` + `insertPrefab` (sectors); `addThing`/`addLight` | partial: no Thing/light clipboard with relative placement |
| Duplicate Entities | `duplicateSector` (sectors); `addThing`/`addLight` | partial: one sector per operation; no Thing/light duplicate |

## Sectors and surfaces

| App | Agent | Status |
|---|---|---|
| Add Sector (cube) | `addBox` | covered |
| Add Sector (cone, cylinder, sphere) | `addPrism` (3..24-sided upright rooms), `parity-sector-op` (`add-cone`, `add-sphere`, Quickhull `sector-from-points`) | covered |
| Extrude / Build Surface or Sector | `extrudeSurface` | partial: building a surface or sector from picked vertices is a gap |
| Cleave / Carve / Hollow / Split >24-Corner Faces | `cleaveSurface`, `cleaveSector`, `cleaveSectorByThreeVertices`, `carveSurfaceRect`, `carveWallFixture`, `carve-polygon` (`sed_carve_polygon`), `hollow-block` (`sed_hollow_block`), `split-oversized-faces` (`sed_split_oversized_faces`) | covered |
| Edge-Pinned Slope & Pipe UV Alignment | `uv-align-edge` (`sed_uv_align_edge`: `mode=bottom` or `mode=edge`) | covered |
| Adjoin / Connect Surfaces | `adjoinSurfaces`, `connectSurfaces` | covered |
| Unadjoin | `unadjoinSurfaces` | covered |
| Fit and Adjoin | `fitAndAdjoin` | covered |
| Snap corners onto neighbouring rooms | `snapCorners` (agent first) | covered |
| Stretch rooms between chosen heights or places | `remapAxis` (agent first) | covered |
| Join / Merge sectors | `mergeSectors` | covered (refused once COGs are placed) |
| Merge surfaces | `mergeSurfaces` | covered for supported typed COG surface references; unresolved or ambiguous references refuse |
| Planarize, Subdivide Surfaces, Inset Surface | `planarizeSurfaces`, `subdivideSurfaces`, `insetSurface` (`adjoinPair` for a portal) | covered (subdivision remains refused once COGs are placed) |
| Flip Surface Winding | `flipSurfaces` | covered |
| Conform Sealed Seams | `conformSeams` | covered |
| Remove / Report Redundant Vertices | `removeRedundantVertices` (`plan` reports without writing) | covered |
| Fix Passable Adjoins / Fix Solid Surfaces | `repairSurfaces {solid?, passable?}` | covered |
| Sector properties (flags, ambient, colormap) | `setSectorFlags`, `setSectorAmbient`, `setSectorColormap` | covered |
| Sector properties (extra light, tint, sound) | `setSectorProperties` | covered |
| Surface material, render modes, UVs, vertex light | `setSurfaceMaterial`, `setSurfaceRenderModes`, `setSurfaceUv`, `setVertexLight` | covered |
| Indy and DroidWorks rooms, UVs, light and existing Thing poses | [Mission patch support](agent_design.md#geometry-material-uv-and-vertex-light) | scoped to listed operations |
| Omit Indy PVS in Export As | `removeIndyPvs` before a geometry patch | explicit on the output copy |
| Surface extra light, UV scale | `setSurfaceProperties` | covered |
| Surface, face and adjoin flags (Masked Recipe) | `applyMaskedSurfaceRecipe` | covered |
| Vertex position | `setVertexPosition` | covered |
| Save Selected Sector as Shape, saved shapes | `prefab-capture` / `insertPrefab` | partial: the app's shape library is not shared |
| Mirror floor | `mirrorFloor` (agent first) | covered |

## Transform

| App | Agent | Status |
|---|---|---|
| Translate | `translateSectors`, `translateThings`, `translateLights` | covered |
| Rotate / Scale | `rotateSectors`, `scaleSectors`, `rotateThings`, `rotateLights` | partial: scaling Things and lights; a Thing with path frames is moved with `translateThings` only |
| Mirror, Scale Along | `mirrorSectors`, `mirrorThings`, `mirrorLights` | partial: Scale Along |

## Texture mapping

| App | Agent | Status |
|---|---|---|
| UV Editor, Move / Rotate / Scale Surface UV | `setSurfaceUv`, `batchUvTransform` | covered |
| Auto Align, Copy Texture UV From Reference, Stitch From Reference | `alignSurfaceTexture`, `fitSurfaceTexture`, `batchUvProject`/`Cylindrical`/`Spherical` | covered |
| Stitch UV Across Connected Selection | `stitchConnected` | covered |

## Building and recipes

| App | Agent | Status |
|---|---|---|
| Build Stairs / Switchback / Spiral, Dome, Swept Corridor, Sector Array, Heightmap Terrain, Thing Path | the matching `build*` operations (with walkability/slide-slope guards) + `buildArchitecturalRelief` (Lumen parametric masonry relief with zero extra sectors) | covered |
| Insert Prefab / Save Sectors as Prefab, Import / Export Sectors | `insertPrefab`, `prefab-capture`, `export-sectors-model`, `model-clip-sectors` (sector-plane 3DO clipping + auto-split + walkable face sorting) | covered |
| Make Door | `makeDoor` | covered |
| Make Underwater / Flowing Water | `makeUnderwater`, `buildFlowingWater` (per-sector tangent flow vectors) | covered |
| Place Sector Lights | `placeSectorLights` | covered |
| Make Breakable Glass / Grate | `slash-grate` (`sed_slash_grate`), `destructible-wall` (`sed_destructible_wall`) | covered |

## Lighting

| App | Agent | Status |
|---|---|---|
| Recalculate Lighting | `bakeLighting` (with emissive, sky, bounce, limits, mirror floors, `angleShading`, `waterAbsorption`, and ray `cast3doDirectShadows`; suns and multiply lights by their flags) + `relightSurfaces` / `relightLayers` (reusing saved bake profile or explicit overrides) | covered |
| Add / edit light, MotS RGB, light flags (sun, sun anchor, multiply) | `addLight`, `setLight` (`flags`), `setLightRgb`, `placeLightArray` | covered |
| MotS & JKDF2 Extended-RGB Architectural Lighting (`ARCHLIGHTING`) | `bindThingArchitecture`, `rebindThingArchitecture`, `bakeThingArchitecture`, `arch-validate`, `arch-bake` (`sed_arch_bake`: `ray-gi-v1`, `source-points-world-occluded-v1`, `source-points-v1`) | covered |
| Per-Surface Ray-Traced Lightmap-to-MAT Bake (`LIGHT-03`) | `bake-lightmap-mat` (`sed_bake_lightmap_mat`: 16-bit RGB565 MAT + 3DO blocker shadows + >256px 1-mip/256-UV guard + `STD3D_MAX_TEXTURES` budget + PNG sidecar + lossless `sbak` `--restore`) | covered (agent and MCP; [lightmap baking](lightmap_mat_baking.md)) |
| Model lighting | `model-lighting-inspect` / `-plan` / `-apply` (bind-pose AND world-space raytraced BVH vertex-AO, sky/wall bounce & sector-ambient-relative baking) | covered |

## Things, templates and COGs

| App | Agent | Status |
|---|---|---|
| Add Thing, Thing properties, frames | `addThing`, `setThing*`, `setThingFrames`, `placeThingArray` | covered |
| Template Editor | `defineTemplate`, `importTemplates` | partial: rename and delete |
| Add COG, bindings | `addCog`, `rebindCogReference`, `setCogValue`, `bindings`, `cog-check`, `cog-compile` | covered |
| Delete COG | `deleteCogs` | covered |
| Duplicate COG, Edit COG flags | none | gap |
| New COG Script | none: scripts are written as files, checked with `cog-compile` and tried with `cog-run` | partial |
| Tools > 3DO Hierarchy (edit nodes, new KEY, check KEY) | `model-hierarchy`, `model-hierarchy-edit`, `key-from-model`, `key-plan`/`key-apply` `computeDeltas`, `key-inspect <key> <model>` | covered |
| Tools > Model Studio (native 3DO UV rows and positive uniform whole-mesh scale/translation) | `model-native-inspect`, `model-native-plan`, `model-native-apply`; MCP `sed_model_native_inspect`, `sed_model_native_plan`, `sed_model_native_apply` | covered for these edit families; CLI/MCP plans one family per request, GUI can publish cumulative edits |
| Model Studio UV inspection and unsaved KEY playback | Native inspect pages give source addresses, UVs and referencing-corner counts; `mat-inspect`/`mat-export-png` inspect a material; `key-inspect` checks bindings | partial: the material-backed corner canvas and interactive pose playback are GUI views |
| Thing > Assistants (door, elevator, switch, objectives, cutscene) | `doorAssistant`, `elevatorAssistant`, `switchAssistant`, `objectivesAssistant`, `cutsceneAssistant`, `assistant-check`, `assistant-script` | covered |
| KEY Timeline | `key-inspect`, `key-plan`, `key-apply` | covered |

## Layers, assets and plug-ins

| App | Agent | Status |
|---|---|---|
| Manage Layers | none | gap |
| MAT / CMP tools | `mat-inspect`, `mat-export-png`, `mat-create` (with `paint`), `mat-recipe-compile`, `mat-batch-cmp` (fullbright-isolated requantization), `mat-fullbright`, `cmp-create`, `cmp-master-create` | covered (the agent has more) |
| Model import & UV diagnostics | `model-import`, `snapshot` (`uvDiagnostic`: `true`/`"ruler"` or `"asymmetric-f"` non-destructive 128×128 overlay) | covered |
| Native IJED-compatible plug-ins | none | GUI native host; no headless agent route; ISED-only plug-ins are unsupported |

## Not applicable

Undo and Redo, Autosave History, Make a Backup Copy, Revert, Reload, tabs, Preferences, view modes and overlays, and the
camera commands (Insert Thing at Camera, Move Things to Camera, Copy Camera as Frame) need a window. The agent's
equivalents:

- **Undo:** transactional patches. A plan is reviewed by its hash, and nothing is ever overwritten.
- **Camera:** the `snapshot` camera.
