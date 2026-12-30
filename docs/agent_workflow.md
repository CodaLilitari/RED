# RED agent workflow

`red-agent` and `red-mcp` share the Qt/C++ editor's level model and core operations. They are distinct implementations from the older .NET SED-MotS agent. Use the executable's current `schema` response, this workflow, and focused format documentation together. An operation listed in another editor's schema is not automatically available here.

## Discovery and execution

Working on MATs, colormaps or JKGM packs? We recommend [Coda Prism](https://github.com/CodaLilitari/Coda-Prism/releases/latest)
and its bundled `sith-prism` skill. See [material review for agents](prism.md#for-agents) for a CLI example and
MCP setup. RED can work independently.

Run `red-agent schema` to obtain the compatible command/operation inventory, request-size limits, exit codes and
snapshot scope. The shared registry supplies 139 patch operations and 143 CLI commands. Focused discovery requires no
level file:

```text
red-agent schema commands
red-agent schema patch
red-agent schema fitSurfaceTexture
red-agent schema repairCoopReadiness
red-agent schema dependencies
red-agent schema cog-links
red-agent schema map-requirements
red-agent schema player-view-audit
red-agent schema ride-audit
red-agent schema fog-profile
red-agent schema fog-check
red-agent schema engine-budget-audit
red-agent schema jkweb-bundle
red-agent schema coop-audit
red-agent schema mp-flow-audit
red-agent schema openjkdf2-verify-plan
red-agent schema package-plan
red-agent schema package-apply
red-agent schema mat-create
red-agent schema model-import
red-agent schema model-native
red-agent schema model-native-inspect
red-agent schema jo-ja-plan
red-agent schema archive-create
red-agent schema snapshot
red-agent schema overview
red-agent schema fog-author
red-agent schema jkgm-pbr
```

Each focused response is a standalone Draft 2020-12 JSON Schema. `commands` validates a command name and includes
exact positional usage and descriptions in `x-commands`; it does not claim a body schema for every CLI command.
`patch` describes the request envelope and all operation alternatives, while an exact operation name returns that
operation's required fields, nested objects, alternatives and bounds. `dependencies` returns the shared dependency
request schema, also exposed as `dependencyRequestSchema` in the no-topic inventory. `package-plan` and
`package-apply` return the same package request schema, including the legacy aliases, optional fields and effective
option defaults. `mat-create` describes indexed8/RGB565/ARGB1555 requests (up to `2048×2048` with `std3D_GetValidDimension` 1-mip
advisory), captured files and format-conditional fields; `fog-author` and `jkgm-pbr` describe OpenJKDF2 Modern Graphics
per-level `misc/fog.json` and JKGM PBR sidecar requests; see [material authoring](material_authoring.md#agent-and-mcp-requests),
[Modern Graphics authoring](modern_graphics_authoring.md), and
[package request discovery](package_authoring.md#cli-and-mcp-request-discovery). `model-import` describes the
OBJ/GLB request (captured source, material mappings with exactly one of `size` or `matFile`, placement and normal
options, defaults), and `archive-create` the ordered captured entries and the entry-name rule; see
[model import](model_import.md#agent-and-mcp-requests). `snapshot` and `overview` describe the two image requests:
the size limits, the projection and its one lens value, the explicit camera, `thingMode`, the archive list and
every default; see [visual and runtime acceptance](#visual-and-runtime-acceptance). Runtime checks still decide
geometry validity, resource compatibility, source identity and cross-field arithmetic; follow the returned
`x-runtimeConstraints`.
Unknown topics and extra topic arguments are usage errors. No-topic inventory behavior remains compatible, including
existing domain schemas such as `modelLightingRequestSchema`.

Run `red-agent help` for the principal command argument order. The CLI currently has no `--version` contract; record
the executable SHA-256 and source revision with a durable run. Invoke it with an argument array, capture stdout and
stderr, check the exit code, then parse its JSON stdout. Send UTF-8 request JSON on stdin using `-`, or use an explicit
request file.

Level `inspect`, `new`, `query`, `select`, `validate`, `map-requirements`, `plan` and `apply` accept Unicode input, request and
output filenames on Windows. Their MCP routes (including path-based `sed_discover` and `sed_diagnose` for
validation) resolve top-level UTF-8 paths against the workspace and permitted read-only roots. An apply receipt
names the newly created file. The output hash can be checked by reopening that filename. Replaying a completed
operation returns its recorded receipt, including for writes performed by an older build.
For `sed_new`, supply a game alias in `kind` (`jk`, `jkdf2`, `mots`, `ijim`, `indy` or `droidworks`) or a JSON object in
`request`. A supplied nonempty game alias takes precedence. Direct CLI `new` also accepts a JSON request
filename or `-` for stdin.

Exit codes are 0 success, 2 invalid request/usage, 3 input failure, 4 stale input/conflict, and 5 refusal. A structured
`code` / `errorCode` refines some failures. These meanings differ from the .NET agent's codes. Existing optional hashes
and permissive legacy fields remain compatible; new operation families can reject unknown fields. Use the schema for
the actual operation instead of assuming one universal unknown-field policy.

Requests are limited to 1 MiB while reading and source files to 128 MiB. Captured archives share a 512 MiB byte budget and 100,000-entry budget across one command; index admission occurs before the core parser allocates its entry table. Materializing COG/package archive sets additionally limits aggregate entry payloads to 512 MiB, including overlapping payload ranges. Lighting snapshots share 256 MiB and 4,096 resource lookups across all bakes in a command, including missing lookups. These are agent admission limits, not new format limits on the general core archive API. JSON rejects duplicate object fields, malformed numbers and unescaped control characters; Unicode escape pairs decode as UTF-8 scalars. Invalid integer selectors, flags and overflowing float values refuse before narrowing.

Keep generated levels, build trees, render output and request/result receipts outside source checkouts. Building does not install a new release over an existing distribution.

## Import a Jedi Outcast or Jedi Academy scene

Run `red-agent jo-ja-inspect scene.bsp` on a compiled Raven RBSP v1 map to get its raw
`sourceSha256`, the shader names and surface flags used by world model 0, the source entity classes,
patch count, brushes and submodels. Put the reported hash in an import request. The example opts into
checker materials for missing shader mappings.

For a surface whose lighting changed, `jo-ja-inspect scene.bsp --lightmap 12` measures interior atlas detail and
corner color loss. [Lightmap inspection and MCP arguments](jo_ja_import.md#inspecting-first-lightmap-fidelity)

```json
{
  "schemaVersion": 1,
  "source": { "path": "scene.bsp", "sha256": "<64 hex digits from inspect>" },
  "target": "jk",
  "levelName": "joja_scene",
  "allowPlaceholders": true,
  "patchSubdivisions": 4,
  "audioPolicy": "stock-equivalents",
  "sourceProfile": "jo-mp"
}
```

```text
red-agent jo-ja-plan import.json
red-agent jo-ja-apply import.json scene.gob <outputSha256> <manifestSha256>
```

The plan returns the model and material inventories, collision and lighting limitations, full import report and
both review hashes. Apply recalculates the package, recaptures all source files before publication and writes a
new archive. Use `target: "mots"` and a `.goo` destination for Mysteries of the Sith. The equivalent MCP
tools are `sed_jo_ja_inspect`, `sed_jo_ja_plan` and `sed_jo_ja_apply`. Plan and apply take a nested `request`;
apply also takes `output`, `expectedOutputSha256`, `expectedManifestSha256` and an optional journal `operationId`.

For mapped artwork, pass `materials` entries with an exact `shader` name, a target MAT basename in `name`,
and `source: {path, sha256}`. Indexed materials also need `palette: {path, sha256}`. RGB565 support depends on
the target renderer. To omit a known surface effect, such as an additive flare, list its exact world shader name in
`skipShaders`. A shader may be either skipped or mapped. `red-agent schema jo-ja-plan` lists limits and defaults.

For reviewed decorative geometry in a colliding model scene, use exact source names in `nonCollidingShaders`.
Selected geometry stays visible in separate non-colliding Things; structural chunks retain their collision and
contact-sound flags. Review the [selection rules and generated-archive provenance](jo_ja_import.md#decorative-faces-and-solid-supports)
before using this option. The [conversion reliability guide](conversion_reliability.md) covers the accompanying
lighting, materials, gameplay, raw-table and native movement checks.

The default `geometryMode: "model-scene"` puts static 3DOs inside a single bounding sector. Set
`geometryMode: "hybrid-sectors"` for native rooms, portals and sector-owned model detail. For a large source,
try `trianglesPerModel: 400` and `maxTriangles: 200000`. The original field name `trianglesPerModel` sets
the face limit for each model. Hybrid keeps convex clipped polygons, so a quad counts as one face. It admits up to 479 faces per model and
250,000 source triangles. `maxSectors` defaults to 64 (1–96) and `maxFragments` to 500,000 (1–1,000,000).
Inspect `sectors`, `portalPairs`, `nativeFaces`, `residualFaces`, `residualTriangles` (triangle equivalents), model sector IDs and the area coverage
figures before applying. Keep camera positions and source detail settings fixed when benchmarking the two modes.

Add `"meshOptimization": "strict"` to weld near-duplicate vertices and merge coplanar faces only where light and
texture coordinates stay linear, so the result draws within one 8-bit light step of the original with far fewer
vertices and faces. `"loose"` allows 4/255 of light and half a texel for more merges, and removes corners on straight
edges wherever no face of any generated model keeps them; `"off"` (the default) keeps existing recipes. The plan
reports `optimizedVertices`, `optimizedFaces` and `worstNormalTurnDegrees`, and loose adds `straightCornersRemoved`
and `fanTriangles`. The import dialog offers the same three levels. See
[Mesh optimization](jo_ja_import.md#mesh-optimization).

Add `"lightmapRefinement": {"tolerance": 0.05}` to a model-scene recipe to split triangles whose first-lightmap
interior differs from their corner light by more than the tolerance. `minimumEdge` (default 16 source units) stops
the splitting. The plan reports the triangle counts and the largest error before and after. See
[Splitting triangles where the lightmap varies](jo_ja_import.md#splitting-triangles-where-the-lightmap-varies). See the [playable conversion checks](jo_ja_import.md#qualifying-a-playable-conversion) for exact mixed-edition joins, controlled movement/shot fixtures and synthetic COG tests.

Moving models, triggers, brush physics, shader scripts, ambient audio and mission logic require further authoring.
Native solid sector boundaries collide. `renderMeshCollision: true` also makes residual rendered model detail
collidable. The default audio policy assigns available stock
hard, metal and earth footstep classes. Review grass, water and other sources without a matching model cue.
Source wave import is unavailable and requesting `source-import` returns `joJaSourceAudioUnavailable`.
Archive readback validates the generated resources. `runtimeVerified` remains false until separate game testing.

## Inspect, plan, apply, reopen

1. Inspect the exact input with `inspect` and `statistics`. Query bounded geometry, Thing, light, template, COG or ARCH pages and use `select` for spatial targets. Accept a spatial selection only when `match` is `unique`; preserve the returned revision and target.
2. Prepare a patch with `schemaVersion: 1`, the returned `inputSha256` and `sourceRevision`, and an `operations` array. Obtain the exact field contract from `schema patch` or `schema <operation>`; the generic inventory is not a promise to accept arbitrary legacy fields.
3. Run `plan <input> <patch.json|->`. Review both `semanticPreview` views and their completeness fields, then keep the returned `outputSha256` with the request. Planning performs no output publication.
4. Run `apply <input> <patch.json|-> <new-output> <outputSha256>`. A new output must use the intended file format; use `convert` for a reviewed format change. If input, resources or operations change, plan again.
5. Reopen the actual output with `inspect`, query the edited fields, and run `validate`. After geometry changes, obtain fresh spatial selections. Check both ends of every adjoin and the intended room path.

The CLI's legacy optional-hash fields remain accepted for compatibility; workflows should supply the hashes and reviewed output argument. Supplying no hash does not establish that a previous plan was approved or remains current.

`semanticPreview.authored` shows net changes to the isolated patch candidate. `semanticPreview.persisted` shows changes
present after reloading the exact proposed file, including writer rounding and normalization. Both compare against the
same captured input and repeat the exact source/output hashes. Their paths address storage positions in each snapshot;
an array index is not a stable entity identity across topology changes. `comparisonComplete: false` means the scan
stopped, `totalChanges` is null and observed changes are only a lower bound. `detailsComplete: false` can also mean a
complete scan with shortened rows or omitted string values. Read `reasons` and the declared exclusions before treating
a result as unchanged. [Semantic change previews](agent_design.md#review-semantic-changes) describes the limits and
typed values. This receipt is available for generic plan/apply and MCP `sed_plan`/`sed_apply`; specialized command
receipts keep their existing contracts. Replayed MCP operations return the original recorded receipt, including old
receipts created before previews existed.

Detailed `query` pages include source hashes, `total`, `offset` and `nextOffset`; follow `nextOffset` until null while
binding each request to the same revision. `sectors`, `templates`, `cogs`, `architecture`, `architecturalVertices` and
`thingContainment` expose stored records or explicitly qualified analysis. For example:

```json
{"collection":"sectors","offset":0,"limit":20}
```

```json
{"collection":"cogs","search":"door","offset":0,"limit":20}
```

These are separate bodies for `red-agent query next.sed <request.json|->`. See
[detailed readback](agent_design.md#read-back-the-edited-records) for every collection, required ARCH selectors, page
budgets and null/unknown semantics. A default page holds 50 records and a requested page is capped at 200. Reduce the
page size or use a more focused collection after `queryDetailsTooLarge`; do not read a refused page as an empty
collection. Template rows contain
declarations, COG rows remain unverified until resource-aware `bindings`, and ARCH sample rows remain unverified until
resource-aware `arch-validate`. Point containment is separate from collision-volume clearance and gameplay.

To check whether a placed JK or MotS model reaches outside the room that draws it, use
`red-agent query level.jkl request.json` or MCP `sed_query`. Give the saved Thing index and the model's
ordered resource archives (highest priority first), using each archive's actual SHA-256.

```json
{"collection":"thingModelSector","thing":3,"resourceArchives":[{"path":"episode.gob","sha256":"<archive SHA-256>"}]}
```

`extendsOutside` gives the farthest drawn vertex beyond a wall, its world coordinates, the owning sector's
surface index and the perpendicular distance in JK units. Use it to inspect a column that vanishes from the
room above or a wall intentionally spanning an adjoin. A LEVELGEO placement is identified in the result.
`contained` covers the drawn faces of geoset zero in the saved hierarchy bind pose and Thing orientation.
Wall contact within 0.00001 JK units counts as contained. A missing model, unresolved inheritance, an open
or nonconvex sector, and a model without drawn faces each have a separate outcome. Framed paths, physics
and puppet animation return `dynamic`. This read-only check measures the saved placement. Camera visibility,
higher-detail-distance geosets, script-driven changes, collision shapes and future door travel require other evidence.

For repeated count checks, run `red-agent map-requirements <level> <checks.json|->` or `sed_map_requirements`
with `path` and `request`. A completed report returns all named expectations and actual counts, including mismatches.
Require exit 0 and `passed: true` for an automation gate. See [saved count requirements](workbench.md#saved-count-requirements)
for a file example, exact predicates and work limits.

For JK/MotS placement review, pass `{"collection":"thingCensus","intendedPlayers":4}` to `query` or as the
`request` of MCP `sed_query`. Read the Easy/Medium/Hard totals in each mode, then follow the grouped sector,
layer, template and type rows to locate the difference. The four-player comparison distinguishes confirmed starts
from unresolved candidates. Review item templates to interpret the pickup counts. [Census fields, bounds and
source semantics](agent_design.md#jkmots-authored-thing-census)

Before a JK or MotS level goes to the retail game, pass `{"collection":"renderBudget"}` to `query` or MCP
`sed_query`. The retail renderer lists at most 128 sectors a frame and silently leaves the rest black, and
OpenJKDF2 does not have that limit, so a level can look right there and be broken in the game. The report gives
the heaviest frame found from the middle of every sector, and how many viewpoints go over. Require
`overSectorLimit: 0`, `overAlphaLimit: 0` and `complete: true`.
[Frame walk, fields and what to do about an overrun](agent_design.md#retail-render-budget)

### Compare a proposed sector merge

For a web-targeted comparison, add `--runtime-profile jkweb` to the same CLI query, or set
`"runtimeProfile":"jkweb"` in its JSON body. The default is retail. The [JKWeb budget guide](agent_design.md#checking-a-jkweb-target)
distinguishes whole-map Thing/adjoin storage from the renderer's per-view limits.

To review a proposed sector merge, run a `renderBudget` query with the two sector indices and the
camera positions and headings a player uses. The query rehearses the editor's merge on a copy.

```json
{"collection":"renderBudget","proposedMerge":[0,1],"viewpoints":[
  {"position":[0.5,0.5,0.5],"yawDegrees":0},
  {"position":[2.5,2.5,0.5],"yawDegrees":180}]}
```

Each route station reports portal crossings (including revisits), portal tests, distinct visible sectors
and translucent faces, before and after. `worstViewpoint` indexes the station with the largest increase in
crossings, or the smallest reduction if all improve. `worstPortalTestViewpoint` uses portal tests instead.
On a four-pillar hallway, merging two sectors reduced total adjoin pairs from 24 to 23.
One unchanged camera still needed four portal tests where it previously needed three.
The query protects water boundaries and COG-linked adjoins and follows the agent's existing placed-COG
merge restriction. Use matched target-engine [route timing](../tools/engine-capture/README.md) for FPS or frame-time claims.

### Compare portal routes

To ask what a closed connection would isolate, save this request as `route.json` and run
`red-agent query level.sed route.json`. MCP accepts the same request under `sed_query` with the level's workspace
`path`. Sector and surface addresses are zero-based positions in this saved revision.

```json
{"collection":"portalRoutes","startSector":0,"targetSector":4,"excludePortals":[{"sector":1,"surface":3}]}
```

`baseline.targetPath` and `after.targetPath` give shortest sector-hop routes before and after closing both faces
of the specified connection. `lostSectors` lists the sectors the closure cuts off from the start. If a route
survives, `targetProbes.alternative` can show a different way through, and `targetProbes.unavoidable` identifies
individual pairs whose additional closure cuts off the target. Check `targetProbes.complete` before treating this
list as exhaustive.

The default `movementBit` policy follows a face whose authored adjoin mask includes `0x2`. Choose `"policy":"paired"`
to trace all reciprocal references regardless of flags. Both policies describe level structure. Use the Consistency
Checker for coincident portal geometry and a game test for player clearance, jumps, locks and scripted traversal.
[Report fields and budgets](agent_design.md#portal-route-report)

For key and switch questions, use the [progression audit](progression_audit.md).
Declare the actor's abilities, what each sector grants, and what each gate requires.
The query can show how one choice reaches the goal while another reaches a state from which that goal is unreachable.

Agent output uses exclusive sibling staging, complete write/flush/close, then an OS create-only publication. A competing destination is preserved. On POSIX, filesystems without the required hard-link operation fail closed. This is separate from GUI/core asset saves whose explicit contract replaces an existing file.

The command retains a read set for files captured through its bounded input path. After staging and before publication it verifies those files again; changed or unavailable sources cause a conflict and leave no output. Archive consumers parse the admitted byte snapshot rather than reopening a mutable archive for each entry. Lighting bakes separately retain bounded MAT/CMP lookup results, including missing results, and recheck loose-file bytes and winner identity before publication. Captured archive files remain in the source read set. These checks are a pre-publication consistency guard, not a filesystem lock or a claim of full template/resource closure for every importer.

## Audit all placed COG links

Run `red-agent cog-links <level.jkl|level.ndy> <request.json|->` or call `sed_cog_links` with
`{path, request}`. Obtain the level digest from `inspect` and archive digests from `archive`.
For [Indy](indy.md#audit-placed-scripts), use a text NDY identified as Infernal Machine
(`VERSION 2` or `3`) and the mission's own script archive. Convert a binary CND before inspection.
[Compare with OpenJedaii](indy.md#compare-a-trigger-with-the-running-game) using `cog_links`
for the game's opening table and `cog_index` for handler delivery on one instance.
JKL and NDY section headers are case-insensitive. Bind the digest of the file exactly as saved, including
header capitalization. Level, request and archive paths support UTF-8. This example uses
placeholders for the 64-digit SHA-256 values.

A JKL needs a parsed level `VERSION` of 1, 2 or 3, or a level-specific `GEORESOURCE`,
`SECTORS`, `COGS`, `TEMPLATES` or `THINGS` section. A shared `HEADER` section or a section
name inside a comment cannot identify a level. RED rejects 3DO models and KEY animations renamed
to `.jkl`. This format check does not establish structural completeness or playability.
Version and page fields must be exact integers in the request's decimal representation.
Integral spellings such as `1.0` and `10e-1` are accepted; fractions that round to binary integers
are refused before MCP request staging.

```json
{
  "schemaVersion": 1,
  "inputSha256": "<level SHA-256>",
  "resourceArchives": [
    {"path": "project.gob", "sha256": "<project archive SHA-256>"},
    {"path": "stock.gob", "sha256": "<stock archive SHA-256>"}
  ],
  "offset": 0,
  "limit": 128
}
```

The graph uses RED's decoded placed COGs and initial positional values. Instance rows identify the
zero-based placed COG and archive indices, member lookup name, and SHA-256 of the script bytes
returned by archive lookup. The ordered list of one to sixteen hash-bound GOB/GOO archives uses
the same selection rules as `bindings`.
Within the first matching archive, `cog/<name>` wins over an exact path, then a unique basename.
Ambiguity at the winning tier leaves the instance unresolved. The receipt includes the ordered archive
hashes and `bindingResourceRevision`. Use the same inputs and advance to `nextOffset` to page through
the records. Limits of 1–256 records (default 128) affect detail only. All counts cover the whole scan.
A completed audit returns exit 0 even when it finds invalid bindings. Inspect `invalidReferences`,
`uncheckedReferences` and `typedInstances` alongside the per-instance statuses.

Each instance row precedes its message declarations, then its authored reference parameters in
declaration order. A complete schema with exactly the placed value count yields bindings to things,
sectors, surfaces and other placed COGs. A resolved surface gives its sector and face within that
sector. A binding’s `index` points from the owning COG to its initial target. For a resolved thing,
surface or sector, `eventLinkCandidate` means the target could send an event back to the COG under
the declared link ID and mask. A COG-to-COG parameter records a reference even if no message is sent.
Each instance counts its known incoming and outgoing placed COG references across all pages, including
repeated parameters. Zero counts leave runtime message reachability open.

For an instance with diagnostics, `schemaIssue` gives the first diagnostic's `code`, its one-based
`line` in the script (null for a file-wide finding) and `total` diagnostics for this script.
Use `bindings` or `sed_bindings` with the same `inputSha256`, `resourceArchives`, the instance's
zero-based `cog` index and its `scriptSha256` as `expectedScriptSha256` to see the full list.
Each diagnostic has a `code`, `line` and `message`. Resolve the cause before editing by symbol.

A null value (including a retained negative sentinel), an invalid index, an unverified static/unplaced
COG and unknown surface identity have separate statuses. Invalid means the value fails the saved
binding check. Its editing history is unknown. Non-ASCII bytes in record text use the reversible
`ascii-byte-escape-v1` convention. Raw parameter previews retain up to 128 bytes and flag truncation.

`typedInstances` counts placements with a known layout and an exact argument count.
`positionalOnlyInstances` counts the [read-only Indy subset](indy.md#read-an-indy-placement-by-position)
on every page. These instances have `status: "typed"`, `positionalOnly: true` and a `schemaIssue`.
Use the pair (`cog`, `parameter`) as the binding key. A name can repeat. In `bindings` the same
slot has `parameterIndex` and a one-based `line`. The response keeps `scriptStatus: "incomplete"`,
`schemaComplete: false` and `parameterCountMatches: true`. Require a complete schema and an exact
count for named edits. The simulator omits bindings from these read-only layouts.

Missing, ambiguous and unrecognized scripts and count mismatches contribute no binding edges.
A complete script header can still
declare messages for a mismatched placement. Message declarations do not establish a compiled handler
or invocation. Timers, engine events, code-level sends, dynamic references, class/static COGs and
multiplayer delivery remain unverified. Use `cog-compile` to examine code or `cog-run` for a specified
simulation scenario.

A scan exceeding its work limits returns exit 5, `cogLinksLimit`. Bounds are 4096 placed instances,
100000 symbols/values (per instance, the larger count), 255 bytes per inspected name, and 4000000
archive rows summed across distinct case-insensitive script lookups. A source admits up to 256 KiB,
4096 lines and the dependency inspector’s 16 MiB conservative schema-expansion charge; a script beyond
those limits is reported with status `parserLimit` and left unchecked while the rest of the level is
audited. Distinct lookups share the [32 MiB schema budget](headless_validation.md#placed-cog-scripts).
After the first `symbols` block, the estimate charges ordinary code once per line. Normal agent source
and archive capture limits also apply. The command reads the supplied files without publishing an output.

## MCP tools, paths and recovery

`red-mcp` serves newline-delimited JSON-RPC on stdio. Start it with `--workspace <dir>` and any explicitly permitted
read-only `--resource-root <dir>` values. An embedded request is passed through the agent’s bounded request reader
in memory, leaving process stdin available for subsequent protocol messages. Its `tools/list` catalog describes the available routes and request schemas.

| Domain | MCP tools |
| --- | --- |
| Discovery and document summary | `sed_discover`, `sed_schema`, `sed_inspect`, `sed_statistics` |
| Readback and diagnostics | `sed_query`, `sed_select`, `sed_diagnose`, `sed_workbench_query`, `sed_map_requirements`, `sed_arch_validate`, `sed_campaign_check` |
| Level publication | `sed_plan`, `sed_apply`, `sed_new`, `sed_convert` |
| JO/JA import and collision inspection | `sed_jo_ja_inspect`, `sed_jo_ja_plan`, `sed_jo_ja_apply` |
| Archives and packages | `sed_archive`, `sed_archive_create`, `sed_dependencies`, `sed_package_plan`, `sed_package_apply`, `sed_jkweb_bundle` |
| Budget profiling | `sed_engine_budget_audit` |
| Observation | `sed_snapshot`, `sed_overview` |
| COGs | `sed_cog_links`, `sed_bindings`, `sed_cog_check`, `sed_cog_compile`, `sed_cog_run`, `sed_assistant_check`, `sed_assistant_script` |
| Prefab and DXF | `sed_prefab_capture`, `sed_export_dxf`, `sed_dxf_inspect`, `sed_dxf_import` |
| Materials and colormaps | `sed_mat_inspect`, `sed_mat_export_png`, `sed_mat_create`, `sed_cmp_create`, `sed_cmp_master_create`, `sed_bake_lightmap_mat` |
| Lighting and ARCH | `sed_arch_validate`, `sed_arch_bake`, `sed_mots_bake_delta`, `sed_mots_jk_light`, `sed_model_arch_bake`, `sed_light_loss_cuts`, `sed_prepare_dynamic_rgb`, `sed_compile_lighting_states` |
| Models | `sed_model_import`, `sed_terrain_3do`, `sed_model_hierarchy`, `sed_model_hierarchy_edit`, `sed_model_lighting_inspect`, `sed_model_lighting_plan`, `sed_model_lighting_apply` |
| Native 3DO editing and collision comparison | `sed_model_native_inspect`, `sed_model_native_plan`, `sed_model_native_apply`, `sed_model_collision_compare` |
| Animation | `sed_key_inspect`, `sed_key_from_model`, `sed_key_plan`, `sed_key_apply` |
| Launch planning, native inspection and recovery | `sed_launch_plan`, `sed_native_inspect`, `sed_outcome` |

`sed_discover {}` and `sed_schema {}` return the inventory. A `topic` of `commands`, `patch`, `dependencies`, `cog-links`, `campaign-check`, `map-requirements`,
`package-plan`, `package-apply`, `mat-create`, `cmp-create`, `model-import`, `model-native`, `model-native-inspect`, `archive-create`, `snapshot`, `overview`, or an
exact operation returns focused discovery. The compatible
`sed_discover {"path":"level.sed"}` form still inspects a document;
`sed_inspect` is the explicit inspection route. A discovery call cannot combine `path` and `topic`, and `sed_schema`
does not accept a document path. For example:

```json
{"jsonrpc":"2.0","id":1,"method":"tools/call","params":{"name":"sed_schema","arguments":{"topic":"patch"}}}
```

`sed_plan` and `sed_apply` embed the typed patch schema in their tool input schemas; `sed_dependencies` embeds the
same closed request schema returned by `schema dependencies`. `sed_package_plan` and `sed_package_apply` embed the
same shared package request schema returned by either package topic. `sed_mat_create` embeds the same request
schema returned by `schema mat-create`, including the legacy default indexed8 and explicit RGB565 alternatives;
`sed_cmp_create` embeds the one returned by `schema cmp-create`.
`sed_model_import` and `sed_archive_create` embed the request schemas returned by `schema model-import` and
`schema archive-create`, and `sed_snapshot` and `sed_overview` those returned by `schema snapshot` and
`schema overview`.
Package requests retain their permissive legacy
extension fields and do not acquire the dependency inspector's stricter request shape. Other domains retain their own command contracts;
the existence of a generic `request` object in a tool catalog does not type every nested
field. `addCog` and `rebindCogReference` are available as patch operations through plan/apply rather than additional
standalone MCP aliases. `sed_archive` combines archive listing and exact-entry extraction.

Relative document, resource and output paths resolve against the configured workspace, independently of the process
working directory. Read paths must stay in the workspace or a declared resource root; writes must stay in the
workspace. MCP resolves existing path components before checking membership, including symlink targets. The same
policy covers documented nested paths: captured archives/templates, prefab inputs, baking resource roots/GOBs, model
validation inputs, package/dependency archives, MAT cels/palette, model source/MAT files and optional base-color output,
and `overview`'s `request.output`. Resource-directory admission checks the root and each resource actually read; unused
descendants are not recursively scanned. Repeated root declarations therefore do not trigger repeated whole-tree walks.
Ordinary level parameter strings are not rewritten
merely because their name resembles a path.

Resource-aware `sed_diagnose` checks its captured archive paths as well. During a lighting bake, policy also applies
to the actual resolved loose MAT/CMP files named by the document, before their bytes are read. Publication rechecks
the capture's policy and winning resource identity; changed or disallowed resolution conflicts or refuses. Direct CLI
invocations retain their existing filesystem access. These checks are application-level admission, not an
OS sandbox or protection against every filesystem race.

For `sed_launch_plan`, relative `gameDirectory` and `projectDirectory` use the workspace. A relative `executable`
uses the resolved game directory, matching the CLI launch planner, and the resulting path still passes read policy.
This tool prepares a launch plan without starting the game. `sed_native_inspect` requires a supported Windows host,
an explicit worker configuration, and its verified adjacent `sed-cpp-bridge.exe`; it is not a live GUI editing bridge.

Optional `operationId` journaling requires ordinary journal paths and intact JSONL history. A journal failure before
the domain command runs returns `journalUnavailable` and `commandExecuted: false`. A failure to record completion
after it ran returns `journalOutcomeUncertain`, `commandExecuted: true`, and the actual `commandResult`; inspect that
result and output before recovery. Use `sed_outcome` after an interrupted request. This protocol does not add an OS
sandbox, interprocess locking, or power-loss durability.

File-producing routes use the same optional journal, including asset import/export, prefab capture, snapshot PNGs,
and an overview with `request.output`. A camera-only overview remains read-only. Repeating a completed operation ID
with the same tool arguments returns its recorded result without executing the write again; different arguments
conflict. A started or failed record is not silently retried. Retain the original arguments and inspect the outcome
before choosing a new operation ID.

## Dependency inspection

For campaign handoffs use `campaign-check <request.json|->`, or `sed_campaign_check` with
a single `request` object. Declare the episode file, the inputs used by each sequence and its
entry and branch-exit state. Compare the resulting receipt to a hash-bound baseline to identify
affected sequences after a shared script or level export changes. See [campaign state contracts](campaign_contracts.md).

`red-agent dependencies <level.jkl> <request.json|->` and MCP `sed_dependencies` inspect captured raw JKL and an
explicitly ordered set of hash-bound GOB/GOO archives. The request requires `schemaVersion: 1`, `inputSha256` and
`archives`; each archive requires `path` and `sha256`, with optional `stock` (default false). An empty archive array is
valid. Optional `extraResources` adds `{name, folder}` logical roots, and `limits` selects operational bounds.
Unknown fields and non-JKL inputs are usage errors. The command does not load native workspaces, discover loose
files, assemble a package or publish output. MCP accepts only `path` and `request`, rejecting `output` and
`operationId`; its normal workspace/resource-root and symlink rules cover the level and every archive.

For example, run this POSIX-shell command from a directory containing `mission.jkl`, `project.gob` and `stock.gob`.
It computes their raw SHA-256 values and passes the request on stdin; change the ordered archive list to match the
intended sources:

```sh
python3 - <<'PY' | red-agent dependencies mission.jkl -
import hashlib
import json
from pathlib import Path

def sha256(path):
    digest = hashlib.sha256()
    with Path(path).open("rb") as source:
        for chunk in iter(lambda: source.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()

print(json.dumps({
    "schemaVersion": 1,
    "inputSha256": sha256("mission.jkl"),
    "archives": [
        {"path": "project.gob", "sha256": sha256("project.gob")},
        {"path": "stock.gob", "sha256": sha256("stock.gob"), "stock": True}
    ],
    "limits": {"maxDetailRecords": 128}
}))
PY
```

For MCP, use `{"path":"mission.jkl","request":...}` with the same request object. Read failures return exit 3;
source/archive hash mismatches return exit 4. A valid diagnostic report returns exit 0 and `ok: true` even when
references are missing or a limit stops the scan. Check these independent receipt fields:

| Field | Meaning |
| --- | --- |
| `scanComplete` | The supported traversal finished within its admitted work. A budget stop makes it false; read `scanReasons`. |
| `detailsComplete` | All graph/issue rows fit the detail allowance. A complete traversal can still return shortened detail; read `detailReasons`. |
| `allReferencesResolved` | False after an examined missing/ambiguous reference; null if scanning stopped before a clean conclusion; otherwise true. Unsupported dependency readers remain separate scopes. |
| `runtimeClosureVerified` | Always false. Resolution and lexical coverage do not prove runtime closure or game acceptance. |
| `nodesObserved` / `nodesTotal` | Observed counts are lower bounds and totals are null when `scanComplete` is false. The same pairing applies to `edges`, `issues`, `missing`, `ambiguous` and `unsupported`; detail truncation alone preserves exact totals. |

Node zero is the level, with no generated episode node. Every admitted occurrence records an edge with `parent`,
`target`, `relation`, `authoredName`, `folder` and `reused`; resolved resources are traversed once in breadth-first
order. Stock resources still have their dependencies inspected. A node's `sha256` and `provenance` identify the exact
winning payload: `archiveOrdinal`, `entryOrdinal`, `entryName`, `offset`, `bytes` and `lookupTier` (`folderExact`,
`authoredExact` or `basename`). `sourceArchives` separately records each archive's ordinal, label, raw-file hash,
byte length, physical entry count and stock flag. Exact lookup across the ordered archives precedes basename fallback.
The inspector reads the selected physical row; the legacy package adapter still materializes by name, so leading-slash
aliases can yield different payloads. Archive raw-file hashes also differ in meaning from the package manifest's
normalized-entry archive digests. These receipts identify captured bytes, without an atomic multi-file snapshot or an end-of-read guarantee
that the current paths still contain those bytes.

Supported roots are JKL resource tables/materials, template resource parameters, placed COG scripts, colormaps,
sector ambient sounds and explicit extras. Transitive readers follow 3DO material tokens, PUP keyframes, SND sounds,
SPR materials and resource defaults from complete COG schemas, including local symbols. KEY/CMP/MAT/WAV are leaves; AI and unknown families
are unsupported. Empty SPR and incomplete COG schemas produce coverage issues. Every COG discloses
`cog-literal-references`, because resource names used only in code are not scanned. Inspect `issues` and
`unverifiedScopes` even when both completeness flags and `allReferencesResolved` are true. This lexical scan does not
validate complete asset grammars or replace the JKL export-capacity scan.

The receipt echoes effective `limits` and `usage`. All twelve limits are operational, with defaults and maxima in
the [dependency inspection contract](dependency_inspection_design.md#completeness-and-accounting):

| Limit | Charged work or retained state |
| --- | --- |
| `maxNodes` | Level plus distinct resource targets, admitted before lookup. |
| `maxEdges` | Reference occurrences, including reused targets. |
| `maxDepth` | Newly discovered target depth; existing targets can still receive edges. |
| `maxWorkUnits` | Physical index rows, visited text lines/tokens, reference attempts and archive/tier lookup attempts. |
| `maxIndexEntries` | Physical archive rows admitted to lookup indexes. |
| `maxPending` | Queued, unvisited resolved text nodes; known leaves and unsupported families are classified immediately. |
| `maxScanBytes` | Complete JKL and traversed dependency text, admitted before scanning. |
| `maxResourceBytes` | Newly selected payload bytes, admitted before hashing. |
| `maxStringBytes` | Retained string copies and transient lookup keys, admitted before copying. |
| `maxDetailRecords` | Returned node, edge and issue rows under one allowance. |
| `maxDetailBytes` | Conservative returned-row byte accounting. |
| `maxIssues` | Stored issue rows; observed issue counts continue after storage fills. |

The first traversal admission failure stops scanning globally. Issue/detail limits can truncate output without
stopping traversal; zero detail limits do not suppress traversal. Detail is a prefix in node, edge, issue order; omitted rows do not imply an empty graph. COG parsing additionally pre-admits at most 256 KiB and 4096
lines, plus a 16 MiB conservative evidence-expansion estimate for declaration diagnostics. Raw capture/hashing and
the fixed COG cap-admission pass are outside the shared-reader work counter; these limits do not bound total process
memory or elapsed time. Identifier strings use the receipt's reversible `textEncoding: "ascii-byte-escape-v1"`, defined in the
[full graph contract](dependency_inspection_design.md#graph-and-identity).

## Geometry and ordinary authoring

`new <output.jkl|output.ndy|output.sed> [mots|jk|ijim|droidworks]` creates a closed room.
The `.ndy` suffix selects Indy when kind is omitted. Use `ijim` or `indy` explicitly with `.sed`.
For JK, MotS and DroidWorks engine text use `.jkl`. Supply the actual assets, templates and scripts
before packaging. `convert` keeps the project's game identity.

The [mission operations](agent_design.md#geometry-material-uv-and-vertex-light) include room
construction, normalized NDY UVs, vertex light, Thing placement and visibility handling.

For Indy, [review a gravity edit](indy.md#review-with-an-agent) from a converted NDY or a
native working copy. Check `comparisonComplete` before treating a preview as exhaustive.

For DroidWorks, [review a gravity edit](droidworks.md#review-with-an-agent) directly or through
a native working copy. Imported resource prefixes, scale pairs and sound rows survive a fresh export.
Start from the original JKL if an older build already dropped this data.

For a **geometry-only MotS draft from JK**, plan a patch containing only
`{"op":"makeMotsGeometryCopy"}`, then apply its reviewed output hash to a new file.
Use a JK `.jkl`, `.jed`, `.ned` or `.sed` source. Plan and apply recheck the serialized MotS output and refuse
if the export template source adds static templates. The copy expands each JK monochrome corner into equal
W/R/G/B, retains authored level geometry/UVs and leaves ARCH empty, using the
[World Between Worlds transformation contract](https://gitlab.com/codalilitari/World-Between-Worlds/-/blob/codex/massassi-top50/RECIPES.md#transformation-contract).
The report flags the output as not runtime certified. Verify target materials, colormaps and sounds
before using or packaging it. The operation refuses Things, templates, placed COGs and unknown records:
weapon/ammo and Force pickup conversion needs a separate, verified target resource mapping.
Use `red-agent inspect <jk-level> --mots-pickups` to audit existing placements without
writing a level. It accepts the same authored JK source formats as the geometry copy.
Both require an identifiable level when reading JKL. A supported header version
or a level-specific section supplies that identity. A resource list alone cannot.
It resolves placed item type and COG through the document's templates
and reports candidate MotS targets for WBW's Boost and both Surge signatures. It lists
unmapped items and counts Things whose type could not be resolved from the document.
The first 1,000 items have placement details. Counts cover every Thing.
`templateEdgesExamined` counts parent-to-child field propagation checks, at most two per
linked template. Shared chains are resolved once. A cycle without a field declaration or a
missing parent leaves that field unresolved.
The known target world hash is provenance, not proof that those resources are installed;
COG names are only hints and can be overridden by custom scripts. It does not claim
weapon or ammo equivalence, MP pickup or respawn behavior, or complete dependency closure.

See [design operations](agent_design.md) for box creation, shared-core extrusion/adjoins, material/colormap registration,
surface render modes, texel UVs and independent white/RGB corner lighting. Touching geometry is not automatically
connected. Basic topology operations deliberately refuse unsupported or ambiguous imported state and geometry they
cannot safely classify.

`setVertexPosition` restores checked absolute vertex edits with exact reciprocal portal welding. `fitSurfaceTexture`
fits a face to explicit integer texel dimensions in pixel space. `alignSurfaceTexture` continues a representable
affine reference mapping across one exact shared edge while preserving independent light channels. All three validate
simple planar convex faces and publish only after their complete candidate passes. Their coordinate, geometry and UV
space limits are documented under [vertex and texture editing](agent_design.md#absolute-vertices-and-fittedaligned-textures).

Numeric vertex Position controls in the Properties panel use the same portable checked operation as
`setVertexPosition`. They move all exact reciprocal portal counterparts together, preserve independent coincident
geometry, and refuse invalid geometry or hidden/locked counterpart sectors without creating history. Refusal restores
the displayed value and reports the reason in the status bar. The GUI admits general finite model coordinates and
face sizes under an eight-million-unit work budget, including its layer scan and portal correspondence checks;
the agent additionally retains its explicit 64-corner and +/-1000000 coordinate policies. Neither route bypasses
geometry or work admission for an unchanged position. Successful GUI changes use one ordinary undo/redo transaction.

MotS `bindThingArchitecture`, `rebindThingArchitecture` with explicit `policy: "reset"`, and
`bakeThingArchitecture` use patch-root hash-bound archives and the selected Thing's effective model. They create
private samples, validate all-LOD addressing, and clear only that owner's retained automatic-bake baseline on success.
The explicit point-source and world-occluded profiles have bounded work and do not claim retail-baker equivalence.
The existing v1 bake-input digest excludes world blocker geometry, so preserve the plan/apply source hashes and
rebake after relevant world changes. See [MotS architectural lighting](agent_design.md#mots-architectural-lighting)
for exact profiles, all-LOD constraints and readback.

Other exposed families include batch UV projection/transforms, placement arrays, typed COG creation/rebinding, Thing frames, world lighting bake, prefab/DXF operations, and selected legacy geometry recipes. Use current discovery and their core contracts.

`bakeLighting` also follows some of LadyEebs' JED Light Baker (see [Light Baker conventions](lighting.md#light-baker-conventions)). A light whose `flags` include `0x02` is a sun: the direction from the anchor (`0x08`, or the origin) to its position points at it, and it reaches a corner only through sky surfaces. `0x20` makes a multiply light, which scales the light within its range by its color, fading to no change at the range (in MotS `0x20` stays Affect Arch Things). Set them with `addLight` or `setLight`. `angleShading: true` scales point lights and emissives by N·L, and `waterAbsorption: true` dims light that crosses underwater sectors by their tint, settling at the tint after 1 m of water however many sectors the water spans. Both are off by default, which keeps JED's results. The bake summary reports `angleShading`, `waterAbsorption`, `sunLights` and `multiplyLights`. KEY timeline operations edit standalone animation files; they do not edit Thing mover frames. See [KEY format](formats/key_format.md).

`addThing` creates a fresh instance with the exact requested name. Both it and `placeThingArray` consume optional patch-root `resourceArchives` for the placed-COG append guard; a COG-bearing document without complete source-bound schemas refuses. Appending records also requires a positive next entity ID greater than every existing entity ID. Invalid or reused allocation state remains inspectable for repair, but cannot silently create duplicate identities. No automatic renumbering occurs.

For an opt-in JK Force Throw crate candidate, add `"propIntent":"jkForceThrow"` to the
single `addThing` operation. Choose the exact template, unique name, sector and XYZ point.
The narrow review set is `throwcrate1` / `crttoss1.3do` and `throwcrate2` / `crttoss2.3do` from
[`data/master.tpl`](../data/master.tpl); import the selected template chain in the plan first
if it is not in the document. Both profiles follow the selected template to a root, up to 1,000
rows. Missing parents, cycles and case-equivalent duplicate declarations in that chain refuse
placement. The check requires the resolved small physics-debris template
profile on JK. For MotS use `"propIntent":"motsSetDressing"` with the same crate name/model pair,
but with a static decor template (`type=cog move=path`, no script, frames, timer or spawn).
The catalog's physics variants are not admitted in this mode; define a level-local static
variant using the same model if your target needs it. This is not the MotS Saber Throw power.
The plan does not enable powers, add scripts, copy resources, snap the prop to the floor or
certify runtime behavior. Inspect its radius/clearance in the editor and verify target asset
availability and JK Force Throw in-game before shipping.

## File and resource preservation

RED `.sed` is a binary native workspace. The older .NET editor also accepted historical text `.sed`; suffix equality does not make those grammars interchangeable. See [native SED policy](sed_format.md) before transforming a workspace. A no-op or native copy retains complete optional sections; an edited workspace with opaque history/buffers refuses until those dependencies can be updated safely. Known RGB/ARCH-only documents remain editable through their supported paths.

JKL/NDY export and legacy JED/NED import have format-specific preservation limits. The agent writes JED as well as reading it, for JK and MotS levels: `convert` to a `.jed` path, `new` with a `.jed` output, and `plan`/`apply` with the patch field `outputFormat: "jed"` (apply then writes a `.jed` path; without the field a JED input still plans JKL, as before, and a native `.sed` stays native). Every JED is read back before it is reported: a reload that changes the project or loses sectors, faces, corners, Things, their templates, lights or COGs is refused (`jedRoundTripLoss`). What the format itself cannot hold is listed in `jedLosses` (each `{what, count, examples}`): `levelTemplates` (JED keeps no templates; stock ones come back from the master template file, custom ones must live in the project's template file), `thingNames` (a JED Thing row names its template, so an instance name that differs from it is lost) and `jklSoundPreloadRows` (JED discards each authored sound action and its allocation contribution, including repeated names and preload markers). A lossy JED is written only against the reviewed hash: `convert` refuses with `jedLossUnacknowledged` and the would-be `outputSha256` until it is passed as the expected hash, and `apply` needs the planned `outputSha256`. The agent also opens the two formats RED imports: `.asc` (the legacy ASCII tri-mesh) and `.lev` (a Dark Forces level as JK geometry, with RED's default import options; the objects of a same-name `.O` file are not read, because only the `.LEV` bytes are bound by the input hash). Keep the source, companion templates and resource provenance. Successful parsing alone does not establish preservation of every historical dialect or unknown record. Follow `convert`'s actual RED signature rather than the .NET resource-request signature.

Resource registration creates a table entry, not the resource itself. Typed COG requests require the exact script/archive evidence expected by that command. Keep archive order, exact entry names and hashes. A package or launch plan does not execute the game.

Engine-facing package and `archive-create` output uses lowercase ASCII physical GOB/GOO entry names with
backslashes; package receipt paths use forward slashes. Original authored resource names still select their
resource winners, and logical references, episode map spelling and payload bytes are preserved. For example,
the authored `cogStrings.uni` extra resource in `misc` is emitted as `misc\cogstrings.uni`. The engine lowercases
GOB lookups but indexes physical names verbatim, so RED's case-insensitive archive readback alone cannot prove
that the game can open a mixed-case physical row. The raw archive reader and serializer retain original row
spelling for inspection and preservation; canonicalization applies at runtime authoring boundaries.

Runtime entry paths must be relative printable ASCII without spaces, drive letters, wildcards, empty components
or `.`/`..` components, and must fit 127 bytes plus the engine terminator. Invalid package destinations report
`InvalidPackageEntryName` or `PackageEntryNameTooLong` and emit no archive. `archive-create` reports
`invalidArchiveEntryName`; case-colliding names still refuse with `duplicateArchiveEntry`. Package aliases with
different selected bytes still refuse with `PackagePathCollision`. These checks concern emitted physical paths,
not validation of UNI keys or proof of runtime resource closure. The engine behavior is pinned in
[stdGob.c](https://gitlab.com/codalilitari/OpenJedaii/-/blob/6be121d4238e43b8254e8b1a167b7503e132920e/src/Win95/stdGob.c)
and [stdHashtbl.c](https://gitlab.com/codalilitari/OpenJedaii/-/blob/6be121d4238e43b8254e8b1a167b7503e132920e/src/General/stdHashtbl.c).

A package plan's `unverifiedScopes` names every dependency family the planner did not inspect; `runtimeClosureVerified` stays false and `canBuild` only means the explicitly resolved entries can be copied. One permanent scope is `cog-literal-references`: symbol defaults of a completely parsed COG schema are followed, but resources named only as literal call arguments in the code section are not scanned, so a plan containing any COG discloses that scope. Treat a buildable plan as an inventory under those stated limits, not as runtime dependency closure.

Package `options.maxNodes` counts the generated episode, source level and distinct resources, including stock
omissions. A limit below two or a new resource beyond the remaining capacity returns `PackageBudgetExceeded` and
no package bytes. Repeated references share a node; callback aliases still have to prove matching content at the
exact limit. See the [node-budget contract](package_node_budget_design.md).
Admission precedes lookup, so even a missing reference at full capacity refuses; `allowUnverifiedReferences`
does not waive the node limit.

`validate` also runs an exact, read-only fan-degeneracy inspection over every surface fan. Its receipt carries `fanDegeneracyStatus` and the effective `fanDegeneracyLimits` (`maxFanTriangles` default 4000000, `maxIssues` default 100000; a request may lower or raise them within the documented bounds 64000000/1000000, and unknown fields are usage errors). A fan triangle whose stored corners are coincident or exactly collinear is reported with code `fan-degeneracy`, its sector/surface/fan index, kind, and `repairAuthorized:false`. Coincident corners (`kind: "coincident-corners"`) are an error and make `valid` false. Exactly collinear corners (`kind: "collinear-corners"`) are a warning and leave `valid` unchanged: an edge vertex beside the fan origin always produces one, the shipped JK multiplayer levels carry between 117 and 1,145 each, and a cleaved doorway adds them to the neighbouring faces by design. A surface whose every fan triangle is degenerate has no area and no plane at all; it is reported once more as `zero-area-surface`, an error that makes `valid` false. A scan that cannot finish reports `fan-degeneracy-scan-incomplete` instead of a silent clean result and makes `valid` false. Near-zero area is not judged: a completed scan with no fan findings certifies only the absence of exactly degenerate fan triangles, not fan quality, convexity, or engine safety, and no repair is offered or implied.

For JK, MotS and Droidworks levels `validate` also reports `surface-corner-limit`, an error that makes `valid` false, for every surface with more than 24 corners, with its sector, surface, `corners` and `limit` (24). The engine's surface loader refuses such a face and, with it, the whole level. Cleaving a room hands each cut point to the neighbouring faces that share the cut edge, so a wall beside many cuts can pass the limit without a 25-sided face ever being drawn; split that wall, or cut fewer rooms beside it.

For JK and MotS levels with two or more player starts, `validate` warns with `multiplayer-material-headroom` when the level declares fewer than 32 spare world-material slots. The row gives `playerStarts`, `spareMaterials`, `recommended` (32) and an `evidence` link, and leaves `valid` unchanged. The game refuses a new material once the declared table is full, and a joining player's model and saber add materials at runtime: Sith Council declared exactly its 519 listed materials, played alone, and made the host exit when a second player joined. LucasArts' six FFA maps each keep 32 spare. Raise Materials in **Level Settings > Extra Buffers**, then test a real second-player join, as in [qualifying a playable conversion](jo_ja_import.md#qualifying-a-playable-conversion).

The JKL writer keeps a sector's authored collide box only while all eight of its corners are inside the sector, and otherwise writes the box it computes. The engine treats a Thing inside a sector's collide box as inside that sector without testing its faces, so a box left over from before a cut or a vertex move would hide the sector's portals and hold a player in the old room.

The `new` request accepts optional starter-room geometry: `origin` ([x, y, z], finite) and `size` ([x, y, z], finite, each component in (0, 100000]). The room spans exactly origin..origin+size and is composed from checked core operations (unit cube, one checked scale per axis, checked translation), so a refused transform publishes nothing. Omitting both fields builds the default room (origin [-1, -1, -1], size [2, 2, 2]) with the editor's new-project header and spare export capacity; the receipt always echoes the effective `origin` and `size`. Either way every face gets the new-face texture mapping that `addBox`, the geometry recipes and extruded side walls use: 320 texels per JKU on the face's own plane, anchored at the world origin, so the scaffold no longer stretches one texture tile across each face. Only the room box is configurable: materials, ambient and other scaffold defaults are unchanged, and a configured DroidWorks scaffold places its walkplayer at the room center.

The basic patch operations `translateSectors` (`sectors`, `delta`), `scaleSectors` (`sectors`, `pivot`, exactly one of uniform `factor` or per-axis `factors`, optional `scaleTextures` default true) and `rotateSectors` (`sectors`, `pivot`, `axis`, `angleDegrees`) transform existing geometry through the checked core transforms. They move the named sectors plus the adjoined mate faces that connect them to neighbours (duplicates move once): portal coincidence is preserved and neighbour geometry incident to those corners shears along, while everything else — including coincident corners that are not adjoined — stays, so moving connected rooms rigidly still means listing every sector that must travel. Things, Lights and frames keep their positions. Scale factors must be positive (mirroring is refused, it is not a scale), rotation follows the core angle convention (+90 degrees about +Z maps +X towards −Y), and like their sibling geometry operations all three refuse documents with unmodeled retained JKL state and publish nothing on refusal. The entity counterparts `translateThings` (`things`, `delta`, optional `moveFrames` default true) and `translateLights` (`lights`, `delta`) move contents the same way, so a room and everything in it can relocate in one atomic patch (sector op first, then the entity ops). Thing translation refuses ARCH-bound Things and any landing position that is not strictly inside the Thing's uniquely classifiable sector — the same bar as `setThingPosition` — and duplicate indices move once. The patch operation `makeDoor` (`thing`, optional `height`) is the headless counterpart of the GUI's Make Door: it binds the fixed stock script `00_door.cog` from the patch `resourceArchives` (symbols loaded with defaults, script hash checkable like `addCog`) and converts the Thing into a two-frame sliding door; it refuses without the script, without a resolvable height (explicit `height` or a template bounding box), for ARCH-bound Things, or when the Thing already declares `numframes`. No script is authored or modified — elevator and switch mechanisms remain compositions of frames and bound COGs (`setThingFrames`, `addCog`), with no dedicated builder operation.

### Building a level from nothing

These operations and commands came out of building a complete level (rooms, doors, stairs, a switch-operated exit, an end trigger, custom textures and a custom prop) with the agent alone, and replace the steps that previously needed the editor or hand-edited files:

- Geometry: `addBox` also takes exact corners `{min, max}`, so a room can share a wall plane with an existing one without rounding. `cleaveSurface {sector, surface, normal, point}` splits one free face and `cleaveSector {sector, normal, point}` splits a room; with them a doorway is cut to an exact rectangle and joined with `adjoinSurfaces` (both refuse once the level has placed COGs, so build geometry first). `connectSurfaces {sector, surface, otherSector, otherSurface}` is the editor's Connect and makes that doorway in one operation: two unadjoined, opposite, coplanar faces of different rooms are cut along each other's outline and the area they share is adjoined, so a door frame built with `addBox` between two rooms needs one `connectSurfaces` per side and no cleaves. Where the two faces already match it writes the same level as `adjoinSurfaces`. The cut gives the neighbouring floor, ceiling and wall faces the new corners, and every room it changes must remain a closed convex room. Its receipt entry is `connectSurfacesReports`, one per operation, with `operation`, `sector`, `otherSector`, `addedSurfaces`, `otherAddedSurfaces` and `portals` (each new adjoined pair as `sector`/`surface`/`otherSector`/`otherSurface` with its `corners`); read the portal's surface index from it, because a cut face keeps its index for only one of its pieces. Refusals are `basicConnectNoOverlap` (the faces are not opposite, coplanar and overlapping in an area), `basicGeometryUnsupported` (a face is already adjoined, both are in one sector, or a room would stop being closed and convex) and, like the cleaves, `basicCleaveCogBindings` once COGs are placed. `conformSeams {maxInsertions?, allowApproximate?, allowRemaining?, seamLimits?}` resolves the sealed-seam T-junctions that rooms of different sizes leave where they meet: one operation inserts every admitted corner on the edge that lacks it, without splitting or renumbering a surface, so it replaces a validate-and-cleave loop and is still admitted after COGs are placed. Its receipt entry is `seamConformReports`; see [conforming sealed seams](headless_validation.md#conforming-sealed-seams). `deleteSectors {sectors, materialIndex?}` removes rooms, the carving half of cleave-and-delete: cut a slab out of a large volume with `cleaveSector` and delete it to leave a bridge, a pillar or a beam. Every face of a remaining room that was a portal into a deleted one becomes a wall: it takes `materialIndex` (required when there is such a face), is drawn textured, collides, and gets RED's new-face mapping. The receipt entry `deleteSectorsReports` lists the deleted sectors and the sealed faces by their new indices. It is refused with `basicDeleteOccupied` while a Thing stands in a named room, with `basicDeleteNeedsMaterial` when a face needs a material and none is given, and, like the cleaves, with `basicCleaveCogBindings` once COGs are placed. `carveSurfaceRect {sector, axis, at, min, max, materialIndex?, uvSize?, lightMode?}` cuts a rectangle out of the free faces of a room that lie on the axis-aligned plane `axis = at`; `min` and `max` are the rectangle's corners in the plane's other two axes (for `x`: y then z; for `y`: x then z; for `z`: x then y). It is the lamp cut: a fixture, a lens or a panel gets its own `materialIndex`, a `uvSize` (texels) that stretches the material across exactly the rectangle while keeping each face's own handedness, and a `lightMode` (0 for fully lit). It cuts along the plane's second axis first, the height on a wall, so the cuts across stay inside the band and add no corners to the floor or ceiling edge (the engine refuses a face of more than 24 corners), and it finds the faces again by geometry after every cut, so the rectangle may straddle several faces. The receipt entry `carveSurfaceRectReports` gives `sector`, `surfaces` (the pieces that make up the rectangle) and `cuts`. Refusals are `basicCarveEmpty` (no free face on that plane overlaps the rectangle), `basicCleaveNoSplit`, `basicCarveTooManyCuts` (over 512) and, like the cleaves, `basicCleaveCogBindings` once COGs are placed. `mirrorFloor {sector, surface, reflectivity?, openingMaterialIndex?, allowOverlap?}` gives a room a reflective floor the retail engine can draw: the room is copied upside down under the named floor face, and the floor becomes a translucent portal into the copy that still holds the player up (visible, no movement, floor and collision flags), so the renderer's fixed translucent blend (about 35% floor, 65% reflection) shows the room in the floor. The face must be flat and horizontal, looking up into its room. The copy reflects every vertex, reverses each face's corners and keeps their texture coordinates, which is what mirrors the textures, and takes the room's light at `reflectivity` (0..1, default 0.5). It is appended as the last sector, so no sector or surface number moves. The copy has nothing beyond its doorways, so they become walls: each takes the material and the mapping of a wall in its plane, continued across it, or the room's most used wall material, or `openingMaterialIndex` when given. The renderer draws a room once per frame, clipped by the last portal it came through, so each mirror floor face gets its own copy; to make several floor faces reflect, mirror each. Things are not reflected. A copy that would overlap another room is refused with `mirrorFloorOverlap` unless `allowOverlap` is true (nothing can enter the copy, so the game tolerates it). `bakeLighting` keeps the reflection lit like the room: for the bake each mirror floor stands solid (both faces get the editor's block-light bit, then their flags are restored, so the level never carries it), and afterwards the room's light is copied into the reflection at `mirrorReflectivity` (default 0.5); the bake summary counts the mirrors in `mirrorFloors`. Mirrors are found by geometry, so run `conformSeams` and finish cutting the room before mirroring it; a room edited afterwards no longer matches its mirror and is skipped until the mirror is rebuilt. The receipt entry `mirrorFloorReports` gives `sector`, `surface`, `mirrorSector`, `mirrorSurface`, `reflectivity`, `sealedOpenings` (the copy's faces that were doorways), `openingsContinued` and `overlapsSectors`. Other refusals are `mirrorFloorNotFloor`, `mirrorFloorAdjoined` (the face is already a portal) and `mirrorFloorOpeningMaterial` (a doorway and no textured wall to copy). The app's remaining Edit, Sector and Surface commands are patch operations too (the inventory and the gaps still open are in [agent parity](agent_parity.md)); each reports in `editReports` with its `op` and `operation` index. `deleteThings {things}`, `deleteLights {lights}` and `deleteCogs {cogs}` delete by index; a COG value that pointed at a deleted Thing or COG is cleared to -1 and counted in `cogReferencesCleared`, and a Thing with MotS architectural lighting is refused (`parityThingHasArchitecture`; clear it first). `setSectorProperties {sectors, extraLight?, tint?, sound?, soundVolume?}` sets the sector fields the JKL carries (a light is one number or `[r, g, b]` within 0..1; `sound` is a plain file name, empty to clear). JK and MotS sectors have no stored thrust; a COG sets it at run time. `setSurfaceProperties {surfaces, extraLight?, uvScale?}` sets a face's extra light and texture scale. `unadjoinSurfaces {surfaces, materialIndex?}` turns portals back into walls; a side that was undrawn or had no material takes `materialIndex` (refused with `parityUnadjoinNeedsMaterial` without it, `parityNotAdjoined` for a face that is not a portal). `makeUnderwater {sectors, tint?, sound?, soundVolume?, waterSurfaces?, waterMaterialIndex?}` floods rooms and, unless `waterSurfaces` is false, makes each portal into a dry room a translucent water surface. `placeSectorLights {sectors, intensity}` puts one light at each room's centre reaching its farthest corner, and `removeRedundantVertices {sectors}` merges duplicate, unused and collinear corners without renumbering faces (its plan reports the counts without writing). A second batch covers the Transform and remaining Surface commands. `flipSurfaces {surfaces}` reverses faces' winding. `mirrorSectors`, `mirrorThings` and `mirrorLights {…, normal, point}` reflect over a plane. `rotateThings {things, pivot, angleDegrees, axis?, orientation?}` and `rotateLights {lights, pivot, angleDegrees, axis?}` rotate about a pivot, in the core's convention shared with `rotateSectors` (+90 degrees about +Z turns +X towards -Y); a moved Thing takes the one sector it lands strictly inside (`parityThingOutsideLevel` otherwise), and a Thing with an ARCH binding or path frames is refused (`parityThingHasArchitecture`, `parityThingHasFrames`). `duplicateSector {sector, offset}` appends a moved copy of a room without adjoins. `fitAndAdjoin` and `stitchSurfaces {sector, surface, otherSector, otherSurface}` fit a face onto another and adjoin them, or carry a face's texture mapping onto its neighbour (`parityFitRefused`, `parityStitchRefused`). `mergeSurfaces {surfaces}` uses the document's typed COG bindings and returns an operation-specific reference map. An unresolved binding identifies its script and argument in `parityOpaqueSurfaceReference`. `mergeSectors {sector, otherSector}` and `subdivideSurfaces {surfaces}` continue to require a level without placed COGs (`parityCogBindings`). A selection without a mergeable pair returns `parityMergeRefused`. `insetSurface {sector, surface, factor, adjoinPair?}` shrinks a face toward its centre (a portal only with `adjoinPair`, both sides together; `parityInsetRefused`). `planarizeSurfaces {surfaces}` flattens faces and reports `stillNonPlanar`, and `repairSurfaces {surfaces, solid?, passable?}` applies the editor's Fix Solid Surfaces and Fix Passable Adjoins. `buildStairs` and `buildSwitchbackStairs` expose the editor's straight and landing flights (the first step is at floor level; the flight's near face is a full wall to join to the room below). `buildRamp {origin, direction, width, run, rise, headroom}` builds the same climb as one room: the floor rises by `rise` over `run` under a parallel ceiling, and both ends are vertical rectangles that join a level room (`rise` may be negative, and no larger than the run; refused with `invalidRampParameters`). A ramp players are to stand on needs a rise over run under 0.75: the engine holds a standing player only on a floor whose normal has z above 0.8, and on a steeper one the player slides. Prefer it for a long flight in a level for the retail game: a flight is a room for every step, a frame that looks along it lists them all, and the retail renderer keeps 128 rooms a frame (see the [render budget](agent_design.md#retail-render-budget)). A cut that crosses a slanted edge puts a corner on it. Levels written before 0.7.0 rounded that corner to eight decimals, so it was no longer exactly on the edge; RED now writes such a corner with the shortest spelling that reads back exactly, so a save no longer moves it (corners eight decimals hold, or that differ only by arithmetic roundoff, keep JED's spelling). The geometry operations still admit a room read back from an older file with the allowance the editor's geometry tools give their inputs, so it can be cut again and gain rooms beside it; a room an operation builds is held to the strict bar unless its input needed the allowance. A room built from a formula beside such a room (a second `buildSweptCorridor` ring under one an older RED saved, a box against a retail wall) lands a few billionths from the corners the file rounded, and a portal needs coincident boundaries: `adjoinSurfaces` refuses the pair, and its message gives the size of the miss when it is small. `snapCorners {sectors, tolerance?, toSectors?}` closes it: each corner of the named rooms takes the position of the one corner of another room within `tolerance` (default 0.000001, at most 0.01), so the new rooms sit exactly on the old ones and adjoin. A move applies to the coordinate value: when one corner's x goes from a to b, every corner of the named rooms whose x is exactly a goes with it (likewise y and z), so a vertical wall or a level floor stays exactly flat, as it would had a file rounded the whole room, and rooms named together keep meeting each other. Name every new room that shares corners in one operation. The other rooms never move; `toSectors` limits which of them a corner may snap to. Its entry in `editReports` gives `moved`, `followed` (no corner in reach, but a coordinate shared with a corner that moved), `coincident` (already exactly on a corner), `untouched`, `maxDistance`, `tolerance` and `movedSectors`. It is refused with `paritySnapAmbiguous` when a corner has two different corners in reach or one coordinate value would go to two places (lower the tolerance or name `toSectors`), `paritySnapGeometry` when a face would stop being a simple planar convex polygon or its room convex, and `paritySnapAdjoin` when a portal would leave a room that stays (snap both rooms in one operation). Snap new rooms before adjoining them. No index, UV or light value changes, so it is admitted after COGs are placed. `remapAxis {sectors, knots, axis?, keepTextureScale?}` makes built rooms taller, shorter or longer without rebuilding them: every corner of the named rooms moves along `axis` (default straight up) from its place t to f(t), a rising piecewise-linear map through `knots`, a list of `[from, to]` pairs (2 to 64, both columns strictly rising). With the axis up, put a knot at each floor and soffit: `[[0.7,0.7],[1.3,2.1],[1.5,2.3]]` leaves a deck at 0.7, makes the storey above it 1.4 tall instead of 0.6 and carries the 0.2 slab over it up whole. Corners before the first knot and past the last shift by that knot's move, a corner on a knot lands exactly on its target, and corners at one height move alike, so floors stay level and walls vertical. A coordinate axis moves that coordinate alone; any other axis is normalized, and along a level axis the operation lengthens a corridor or a ramp. With `keepTextureScale` (the default) a stretched face keeps its texels per unit, so a taller wall shows more courses of the same blocks; the knot at or before a face's first corner along the axis carries its texture, so faces that continued one another between two knots still do and the pattern steps only at a knot where the stretch changes. A face that only shifts keeps its coordinates exactly; `keepTextureScale: false` leaves every coordinate alone and the texture stretches. Rooms not named never move: free a room that must keep its shape with `unadjoinSurfaces`, stretch, and join it again (a ramp tower beside a hall takes its own single stretch, so its ramps stay straight). Its entry in `editReports` gives `movedCorners`, `unchangedCorners`, `retexturedFaces`, `maxForward`, `maxBackward`, `keepTextureScale` and `movedSectors`. It is refused with `parityRemapGeometry` when a face would stop being a simple planar convex polygon or its room convex (a leaning face bends when a knot with a different stretch on each side passes through it) and `parityRemapAdjoin` when a portal would leave a room that stays; nothing changes on a refusal. Things, lights and stored vertex light are not moved: move Things with `setThingPosition` or `translateThings` and lights with `setLight` afterwards, and stretch models that span a storey to match. Vertex light rides with its corner, so the baked look is kept. No index or adjoin changes, so it is admitted after COGs are placed. The two light-guided `shadowCuts` modes add corners before `bakeLighting`: `shadowEdges` (the default) follows each light through the openings and cuts the surfaces it partly reaches along the edges of its view, and `sizeLimit` splits every surface a light reaches until no edge is longer than `maxEdge` (default 0.5). `lights` picks lights (default every light). Openings are never cut, and a cut that would give a surface more than 24 corners is undone. Its entry in `editReports` gives `plannedCuts`, `surfacesCut`, `newSurfaces`, `refusedCuts`, `cornerLimitSkips`, `lightsOutside`, `walkTruncated` and `pieces`; over `maxNewSurfaces` (default 2000) it is refused with `shadowCutsOverBudget` and nothing changes. `removeShadowCuts {sectors?}` merges coplanar neighbouring solid faces with the same material, flags, modes and texture scale back together (`merges`, `sectorsChanged`). Like the other cuts, both are refused once COGs are placed. See [shadow cuts](lighting.md#shadow-cuts).

- For runtime light, `shadowCuts` also accepts `mode: "selectedReceivers"` with 1–256 unique `[sector,surface]`
  pairs in `surfaces`. Select nonportal, nonsky, textured Gouraud faces without explicit translucency. Only
  `maxEdge` (maximum vertex-to-vertex span in JKU) and `maxNewSurfaces` apply. Omit `lights`, `minPiece` and
  `maxDepth`. All Shadow Cuts modes retain the placed-COG guard. Review `receiverSurfaces` and `maxReceiverSpan`
  in `editReports`. The span covers every selected descendant in the reopened output. A separate cumulative
  geometry-work limit applies across receiver operations in the patch. Compare saber-off and saber-on views in
  the intended engine.
  [Receiver planning, limits and runtime comparison](runtime_light_receivers.md)
- Texturing: new faces from `addBox`, the recipes and extrusion are mapped upright at 320 texels per JKU, as the left-right mirror image of the stored texture. That is the handedness the retail levels' walls have (3,831 of 3,958 textured walls in five retail multiplayer levels), and it only shows on a texture with lettering, digits or an arrow. To remap existing faces, `batchUvProject {surfaces, direction, origin, texelsPerUnit}` projects along one world axis with U x V equal to the direction, and the direction is the way the projector looks. The game shows the image as stored where U x V points away from the viewer, so for a wall whose texture must read as drawn, give the axis opposite its inward normal (a wall facing into the room along `+y` is projected with `-y`). The axis along the inward normal gives the mirror image, matching new faces. The horizontal directions run V down the wall, which is how the game draws a texture's rows, so both are upright. (Before this change they ran V up the wall and every projected wall texture was drawn upside down.) `snapshot` draws textures with the same handedness as the game, so a mirrored texture shows there first. `batchUvCylindrical` runs V along `axisDirection`; point the axis down, `[0, 0, -1]`, for an upright texture around a vertical cylinder. `batchUvSpherical` already runs V away from the pole.
- Header: `setLevelHeader` sets gravity, sky, horizon, mipmap, LOD, perspective and Gouraud distances; `new` now writes the editor's defaults for these and its spare export capacity.
- Extra Buffers: `setExtraBuffers` sets the spare capacity the exported level declares for sounds, materials, AI classes, models, sprites, keyframes, puppets, sound classes, COG scripts, COG instances, templates and Things, as **Level Settings > Extra Buffers** does. Each value is 0–1,000,000, and omitted buffers keep their values. A multiplayer level needs spare materials for joining players' models: `{"op":"setExtraBuffers","materials":32}` clears the `multiplayer-material-headroom` warning.
- Resources: `renameMaterial {materialIndex, name}` and `renameColormap {colormapIndex, name}` replace the scaffold's placeholder names everywhere they are bound. `importTemplates {templates, templateSource}` copies templates (and everything they inherit or name) from a hash-bound `.tpl`; `defineTemplate {name, parent, values}` adds a level template, parsed by the same reader, for a prop whose model lives in a custom archive. The JKL writer keeps the templates that Things, placed COGs (template-typed values) and other saved templates name, plus the static templates the level defines; with a patch-root `templateSource` it also writes the remaining static templates and the templates that only scripts name. It drops templates nothing references, so define or import a template in the same patch as the `addThing` or `addCog` that names it. `defineTemplate` refuses names and values the game would split differently: commas, a leading `;`, backslashes and unbalanced parentheses.
- COGs: `addCog` bindings take `{symbol, kind, targetIndex}` for thing/sector/surface/cog symbols (`-1` for none), `{symbol, kind, sector, surface}` for a surface without counting surface numbers, and `{symbol, kind, value}` or `{symbol, kind, default: true}` for every other kind (flex, float, int, vector, sound, material, model, template, keyframe, ai). `defaults: true` on the operation gives every unbound non-reference symbol its declared default; references are never filled in, and a symbol with no declared default is refused. Values are stored the way the engine reads them back: an int is a decimal 32-bit number (a `0x` value is converted to decimal; a fraction or trailing text is refused, and a JSON number is written exactly), a flex or float is a finite decimal number within float range, a vector is `(x/y/z)`, and a resource name has at most 31 printable characters and no spaces, commas, `=`, `#`, quotes or backslashes. The binding's `kind` must match the declaration (flex and float are interchangeable). A vector's default is `(0/0/0)` because the engine ignores a vector initializer, and an int default written in hex is refused because the engine reads it as 0. `setCogValue {cog, symbol, value | default: true}` changes one typed value of a placed COG under the same rules (references go through `rebindCogReference`). `rebindCogReference` takes `sector`/`surface` the same way as `addCog`.
- Export capacity: whenever a patch supplies patch-root `resourceArchives` and writes a JKL or NDY level (from JKL, NDY, JED or NED input), the JKL writer reads what models, puppets, sound classes and scripts load and declares the SOUNDS, MATERIALS, KEYFRAMES and COG capacities the level needs. The receipt's `exportBuffers.dependencyScan` is `complete`, or `incomplete` with `warnings` naming what could not be read. The scan reads only those hash-bound archives, shared with the rest of the patch and admitted against the same expansion limits as COG resolution; a resource name in the level never opens a file on disk and reads as missing instead. Archives given on a single operation serve that operation and do not enable the scan. A patch-root `templateSource` (the master template file) also lets the writer emit the static templates and resolve templates that only scripts name; with the stock archives a scan is complete only with it. Without the scan a headless level can declare too little room and the game crashes while loading the player's own weapons; `resolveExportDependencies: false` keeps the document-only counts. The standalone `addCog` and `rebindCogReference` commands run the same scan and report the same receipt.
- Use `cog-check <file.cog> <jk|mots|ijim|droidworks> [--strict]` to check a game's measured verb and message
  names. An availability failure with `--strict` keeps the report and returns `cogPreflightFindings`.
  `cog-compile <file.cog> <jk|mots|ijim|droidworks> [--strict] [--listing]` adds parser diagnostics.
  `analysisProfile` identifies the scope. For Indy and DroidWorks, `shared-grammar` means `loads` describes RED's
  parser with game-specific message numbers and the limits in [the compiler reference](cog_compiler.md). Native behavior and argument counts are unverified.
  For JK and MotS the classic loader model checks
  syntax errors with the engine's own line count, unknown verbs and messages, wrong argument counts, missing labels and
  exhausted engine tables. `handlers` gives each message's code address, and `limits` gives symbols, links, handlers
  and label slots against the engine's limits. `--listing` adds the compiled code, and `--strict` exits 5
  (`cogCompileErrors`) when the script won't load or has errors. The refusal retains the complete report.
  Supply `resourceArchives` to `validate` or `sed_diagnose` to check the level's placed scripts together.
  See [the COG compiler](cog_compiler.md) and [placed COG validation](headless_validation.md#placed-cog-scripts).
- Running COGs: `cog-run <request.json|->` compiles scripts and runs them on a simulated clock against a stand-in
  world built from an optional hash-bound level. Scripts take a placed COG's values (`placedCog`) or explicit
  `bindings`; timed events activate, enter, cross or damage objects, or send a message to one script. The result is
  a timed log of handlers, verbs, prints, arrivals and unsimulated verbs, then the things, surfaces and sectors that
  changed. Nothing is written. See [the COG runtime](cog_runtime.md).
- Gameplay assistants: the patch operations `doorAssistant{pieces,openOffset,opposingLeaves?,speed?,wait?,light?}`,
  `elevatorAssistant{elevator,travel,button?,callAdjoins?,speed?,wait?,startWait?}`,
  `switchAssistant{pieces,openOffset,switches,speed?,wait?,light?}`,
  `objectivesAssistant{goals[{trigger,target}],goalBase?,exit?,endWhenDone?}` and
  `cutsceneAssistant{camera,trigger?,speed?,hold?,once?}` write path frames and one placed COG, or refuse with an
  `assistant…` code and change nothing. Surfaces are `[sector, surface]`; goal triggers are `reach` (a sector),
  `use` or `kill` (a Thing). Door, elevator and switch read their stock script from the patch's `resourceArchives`.
  `assistant-check <request.json|->` runs the placed COG's scenario and returns expectations, a timeline,
  handler-entry `breakpoints` with symbol watches and pending timers, and executed `unsimulated` calls.
  With `strict: true`, a failed expectation or unsimulated call exits 5 with `assistantCheckFailed`.
  `assistant-script <red_goals.cog|red_cutscene.cog> <new.cog>` writes RED's two scripts. `pursuitAssistant{enemy, route?,
  wakeSector?, wakeDistance?, moveSpeed?, ramDamage?, fireInterval?, survivalChance?}` places Lily's `kcswoop.cog`
  enemy controller from the COG template library. See [the gameplay assistants](gameplay_assistants.md).
- COG template library: `cog-templates [set]` lists the vehicle, enemy and item sets, or one set's scripts, roles,
  placed-COG values in order, template rows (or `namedTemplates`, the templates its scripts name, when the library
  has no rows for it) and the files the user supplies; `cog-template-write <set>
  <project>` copies a set into a project (`cog/`, `templates/<set>.tpl`, `templates/<set>.md`) and refuses with
  `cogTemplateConflict`, writing nothing, when a different file is in the way. The library is found beside
  red-agent (`data/cog_templates`), in `RED_DATA_DIR`, or at a folder given as the last argument. See [the COG
  template library](cog_templates.md).
- Batch model audit: `red-agent model-lint [--check-materials] <model.3do> [...] [material.mat ...]`
  checks selected loose files without changing them. It reuses RED's hierarchy and retail mesh-limit checks
  and reports face/corner addresses using zero-based geoset, source mesh, face and corner ordinals; material
  diagnostics use the zero-based model material slot. MAT names compare case-insensitively. Supplying any MAT
  (or `--check-materials`) enables strict membership in the selected MAT set: stock resources or archives are
  not searched. The audit checks every declared solid color record or texture selector and every declared mip
  of each physical texture. Multiple cels may select the same texture. Supported layouts are solid indexed colors,
  indexed 8-bit textures and 16/32-bit RGB(A) textures. Packed RGB332 textures and mixed solid/texture records
  exceed this profile. A MAT that stores more than four mip levels fails with `retailMipLimit`: the retail engine
  keeps four and writes the rest past its texture record ([retail texture mip limit](agent_design.md#retail-texture-mip-limit)).
  A model's `invalidMaterial` means the selected MAT failed audit admission. Read that MAT's
  own issue for the reason, including unsupported encoding or malformed data. Use `key-inspect <key> <model>` for explicit animation/model pairings.
  A completed audit exits 0; check `passed` for error findings and `truncated` for the bounded issue list.
  Short declared face or hierarchy rows stop that model audit. Face and hierarchy node IDs must match their row ordinals.
  Hierarchy transforms, links, face indices, material slots and mode fields require numeric tokens.
  Position and texture-vertex tables must contain every declared slot exactly once. Rows may be reordered.
  XYZ coordinates must be finite and UV coordinates must also fit the reader's float range.
  A face with textured geometry mode requires valid UV rows even when its mesh declares an empty UV table.
  Input hashes identify the bytes audited. Parser failures without a structured address are reported against
  the asset. This report does not prove in-game behavior.
- 3DO hierarchy and KEY authoring: `model-hierarchy <model.3do>` lists the node tree and its issues;
  `model-hierarchy-edit <model.3do> <request.json|-> <new.3do>` applies `rename`, `reparent`, `setTransform`,
  `addNode` and `removeNode` operations (`{inputSha256, operations}`) to a fresh 3DO or refuses; `key-from-model
  <model.3do> <new.key> [frames] [fps]` starts a KEY with a rest-pose track per node; `key-plan`/`key-apply` take
  `{"op":"computeDeltas"}`; `key-inspect <key> <model>` adds `modelIssues`. MCP: `sed_model_hierarchy`,
  `sed_model_hierarchy_edit`, `sed_key_from_model`. See [3DO hierarchy and KEY authoring](model_hierarchy.md).
- Assets: `mat-create <request> <new.mat>` maps 1–16 PNG (any PNG colour type, non-interlaced) or baseline/extended-sequential JPEG cels to an opaque MAT. Default `format: "indexed8"` uses a captured CMP palette and optional Floyd-Steinberg dithering; explicit `format: "rgb565"` writes palette-free 16-bit pixels and refuses palette-only options. Both support 1–4 mipmaps, the most the retail engine holds; `mat-inspect` reports `storedMipLevels` and a `notices` entry for a MAT from another tool that stores more ([retail texture mip limit](agent_design.md#retail-texture-mip-limit)). The receipt reports colours used and the mean colour error. RGB565 receipts identify the format/bpp, and target-engine compatibility remains a separate qualification. Invalid cel counts refuse before image or palette reads. [Material Authoring](material_authoring.md) provides ordinary GUI controls for the same core conversion. `archive-create <request> <new.gob>` packs loose files (`{name, path, sha256}`) into a GOB, refusing duplicate or escaping names and reading MAT, 3DO, COG and template entries back by type. A MAT entry with more than four mip levels is packed with a warning. Mount the result as a `resourceArchives` entry while building and list it in the package request's `archives` so its files are copied into the level GOB.
- Native 3DO editing: inspect paged source meshes, positions and UVs, then plan a batch of existing UV edits or positive uniform mesh transforms. Apply checks the reviewed request and output hashes and publishes a fresh asset. See [native model authoring](native_model_authoring.md) for requests, receipts and journal behavior.
- Models: `model-import <request> <new.3do>` imports Wavefront OBJ or binary glTF 2.0 (GLB) into 3DO 2.1, with a hash-bound `source {path, sha256}` and explicit MAT mappings in `materials`. Each mapping supplies `{name, mat, size: [width, height]}` or `{name, mat, matFile: {path, sha256}}`. OBJ UVs become texels `u*width`, `(1-v)*height`; GLB uses `u*width`, `v*height`. The default y-up conversion is `(x, -z, y)`; `upAxis: "z"`, positive `scale`, `origin` (`base`, `center`, `none`), and `meshName` configure placement. Authored normals and hard edges are preserved by default; `normalPolicy: "recalculate"` explicitly derives smooth geometric normals. The receipt reports `normalPolicy` and `normalSplitVertices`; see [model lighting and import normals](model_lighting.md#import-normals). Meshes split to JK limits by default (512 faces, 512 vertices and 768 texture vertices per mesh; 64 meshes per model); `split: false` requests refusal instead. Every emitted mesh has an identity hierarchy node under one root. Materials, UVs, supported primitive types, finite coordinates and total limits are checked before create-only publication, and the output is read back through the core 3DO reader. Unsupported constructs refuse instead of being guessed. Pack the model as `3do\<name>.3do` and its MATs under `mat\` and `3do\mat\`.
- Model shading: `model-lighting-inspect`, `model-lighting-plan`, and `model-lighting-apply` inspect and bake ordinary 3DO assets using the portable core. They preserve all LODs and every non-light byte, require source and planned-output hashes, and publish a new model variant. Profiles are classic `jk`/`mots` for 2.1 scalar light and `ijim` for 2.3 RGB. See [model lighting](model_lighting.md) for complete requests, MCP tools, limits, and the distinction from per-Thing ARCHLIGHTING and runtime lighting.

### Reviewing a level revision

- For a visual A/B, keep the same engine, camera, field of view and viewport. Compare the full frames before
  looking at details. [Visual capture comparison](visual_capture_comparison.md) checks the camera values reported by the engine and compares the images.
- When a translucent effect crosses architecture, inspect the silhouette from the fixed camera, then strafe past
  it using each target renderer. Try the [editable transparency example](transparency_review.md).
- After moving decoration into a route, measure access from the intended start to the named pickups at player
  radius. Use the [walkway overlay](walkway_clearance.md) to choose a narrow spot to walk in the game.

### Lessons from Lumen Cistern

Lumen Cistern, a 32-player deathmatch level built with the agent alone, went through stepped galleries, a column
of models that rises through four rooms, and two palette passes. These are what that build learned, checked in the
retail game unless a line says otherwise.

- **A Thing is drawn in its own room.** The engine draws a Thing with the room its origin is in, clipped as that
  room is seen. A model that rises through a floor opening into another room is cut off there when seen from the
  other room. Cut such a model at the room boundaries, one model per room, and place each with a Thing whose origin
  is inside that room. Use the `thingModelSector` query to locate a model corner that crosses a room boundary.
- **A Thing's light is its room's ambient.** The engine lights a model by its room's `ambient` plus the model's own
  stored vertex light, and `bakeLighting` sets each room's ambient from that room's faces. A tall space cut into
  stacked rooms gets a different ambient per room, so one model brightens and darkens at each cut. After the bake,
  give the stacked rooms one value with `setSectorAmbient`.
- **A stepped space is stacked rooms.** A room must be convex, so terraces stepping outward can't be one room. Stack
  one prism per terrace, each wider than the one below, joined by one large opening in the floor. Cutting the old
  room (`cleaveSector`) and scaling the upper pieces out in plan (`scaleSectors`) keeps every wall's materials.
- **An opening in a floor.** `insetSurface` only shrinks a face. To cut a polygonal opening, cut the floor along
  lines through the opening's own corners, cut each slice along its chord, then `mergeSurfaces` the inner pieces
  into the one face to adjoin.
- **Cut a portal ring free.** Cutting faces that are still portals left slivers about 1e-9 wide, refused later with
  "A sealed face has no usable texture plane". `unadjoinSurfaces` the ring first, cut, then join it again.
- **Snap before joining.** New pieces that land a billionth from existing corners give near-duplicate corners, and
  `batchUvProject` then refuses with "collapses". `snapCorners` the new rooms onto the old ones (`toSectors`, a
  tolerance like 1e-8) before `connectSurfaces`.
- **Extrude to just short of a wall.** `extrudeSurface` refuses an extrusion that would touch another room. Extrude
  by the measured gap less 1e-11, then close the gap with `translateSectors` before joining.
- **Merging keeps one face's properties.** `mergeSurfaces` keeps the survivor's material, light and flags. Lumen lost
  a wall's extra light that way when it merged the wall with a former doorway. Read the receipt's
  `propertiesDropped` and set what you meant to keep afterwards.
- **Look at surface light when you check it.** Surface rows report `extraLight`. Lumen's build read it from rows
  that once lacked the field and took every face's light as zero.
- **Palette-exact remaps keep both renderers alike.** A texture drawn only in palette entries, remapped entry for
  entry (rank for rank down one ramp, or to an explicit table), gives an 8-bit MAT identical to its 16-bit twin, with
  no islands or dither. Write the 16-bit twin with `neutralGreys` when it has large grey areas (see
  [material authoring](material_authoring.md)).
- **Translucent water is dim.** A translucent water surface shows the pool floor through it, so a brighter water
  texture brightens it only partly. In 8-bit the palette's few turquoise entries limit it further.
- **Count rooms where players stand.** Retail JK draws 128 rooms a frame and 32 translucent faces; whatever lies past
  that stays black. Sweep `renderBudget` from the places players stand (each terrace, each gallery, the walks), not
  only from room centres.
- **Storeys too close together are a stretch, not a rebuild.** Lumen's galleries were 0.6 tall under 0.2 slabs where
  the concept art has storeys about twice that. `remapAxis` with a knot at every deck and soffit raised the built
  hall, its portals, its baked light and its texture scale in one operation. The ramp towers were freed first
  (`unadjoinSurfaces`), each given one stretch of its own so its ramps stayed straight, and their doors cut and joined
  again. Everything else follows by hand: Things, lights, and every model that spans a storey.
- **A ramp steeper than 0.75 is a slide.** The engine holds a standing player on a floor only while the floor's
  normal has z above 0.8, a rise over run under 0.75; on a steeper floor the player slides down it. Stretching a
  tower's height steepens its ramps, so lengthen the tower too (`remapAxis` along the ramp's run) and keep rise over
  run at about 0.6 or less. `buildRamp` accepts a rise as large as the run, which is past that limit.
- **A model stretched with its room keeps its masonry.** A pier 0.6 tall stretched to 1.4 has a base and a capital
  2.3 times too tall. Stretch a model through knots as well: bases, capitals, brackets and light panels between
  knots that only shift, the shaft between knots that stretch, the same texture rule as the walls.
- **Relief on a wall is a model per bay.** A ring of sixteen bays is sixteen rooms, and a Thing is drawn with its
  own room, so stonework on a gallery's back wall is one model per kind of bay, placed in every bay that takes it
  and mitred on the planes between the rooms. Store its light by the way a face looks (fronts mid, reveals darker,
  tops lighter, undersides darkest): the engine's light on a model is flat, and relief reads only by its shading.
- **A baked snapshot shows a model's stored light.** `snapshot` with baked lighting lights a model face as the
  engine does, by its room's ambient plus the light stored at the model's vertices. It used to take the ambient
  alone, so a model in a dim room looked far darker in a snapshot than in the game.
- **A player is lit by the room too.** The same rule lights a player and the weapon in the player's hand. Lumen's
  bakes left the service loop at ambient 0.0 and the rooms at the water's edge, where eight starts stood, under 0.11:
  a player spawned there as a black figure holding a black weapon. `validate` now warns `player-start-unlit` when a
  start stands in a room whose ambient plus extra light is under 0.1, with the rooms and their values. Raising a
  room's ambient (`setSectorAmbient`) changes how Things in it are lit and leaves the walls' baked light alone.
- **Taller storeys make drops cost health.** The engine hurts a landing faster than 2.5 units a second by
  (speed - 2.5)^2 * 45, and the stock player's air drag of 0.5 slows a fall enough to matter. Ask the level:
  `query {"collection":"fallDamage","heights":[1.6,3.2]}` returns the first drop that costs anything (`firstDamage`,
  a little over 1.15 at stock gravity), the drop that kills (`lethal`, a little over 3.0 for 100 health) and a row
  for each height asked, from the level's gravity and its player template's `airdrag` and `health`. The retail game
  measured in Lumen Cistern took 17 health for a 1.6 drop where the model says 14, and killed at 3.2 as the model
  says; allow a few points either way. At the old 0.8 storeys a one-storey drop was free.

### Optional stair rise warning

For `buildStairs` or `buildSwitchbackStairs`, add `"walkability":{"maxStepRise":0.03125}` when that value is a
limit you deliberately selected from your target-game testing. It is not a built-in safe player threshold.
`plan` and `apply` then return `stairWalkabilityReports`; an exceeded limit produces a warning without refusing or
changing otherwise valid geometry. No option means no new report field. A report never marks gameplay verified.

This compares requested internal risers at recipe creation only. It does not check external room joins, later edits,
width, headroom, player collision settings or actual movement. The first straight step is at the origin floor, so a
one-step flight has zero internal transitions; a switchback with one step per flight still has two landing transitions.
Keep the request with its receipt: changing only the advisory does not change the level-byte output hash.
See the [exact advisory contract](agent_design.md#optional-stair-rise-advisory), then test physical traversal.

What retail JK climbed, as a starting point for your own limit: in JK 1.01's 16-bit renderer, with the stock player,
holding forward only, straight stairs with 0.10 JKU treads climbed at 0.025 and 0.031 JKU risers, and 0.12 JKU treads
climbed at 0.04. Treads of 0.06 JKU stopped the player on the first steps even at a 0.0308 riser. A shallow tread is
the bigger risk: keep treads deeper than the player's collision radius (0.065 JKU). Switchbacks with 0.10 JKU treads
and 0.029–0.031 JKU risers, joined to galleries with `connectSurfaces`, climbed end to end in both the 16-bit and
8-bit renderers. These are one level's measurements, not a guarantee for other player templates, jumping, crouching
or strafing.

### Resource-aware export preservation

The material capacity receipt distinguishes dependency collection from retained wire rows. Its `materials.collected`
counts required material names, while `materials.total` includes the imported material slots that the writer retains,
plus the authored spare capacity. The total can therefore exceed `collected + additional`. The portable capacity
inspector and the writer derive this total from the same material table, including duplicate retained slots; the
agent's `exportBuffers` receipt reports that same capacity.

The resource lists of an imported level survive an export that could not read everything. AICLASS, MODELS, SPRITES,
KEYFRAMES, ANIMCLASS, SOUNDCLASS and COGSCRIPTS are rebuilt from what the level uses, but many of their rows are named
only inside a puppet, a sound class or a script. **Without the dependency scan, or when the scan misses a resource, the
writer keeps every row of the file the level came from**, with its declared slots. A complete scan still drops the rows
nothing uses.

SPRITES and KEYFRAMES list only names that are known to exist, because the game loads every listed one at once and
refuses the level when one fails. A name the resources do not have stays out of the list. Without resources, so does a
name that the imported file asks for and does not list itself. Each keeps a free slot, so that the game can still load
it on demand, and a scan names it in `warnings`. The `total` of these two lists can therefore exceed `collected +
additional`.

When every patch operation edits lights or stored lighting, JKL/NDY plan and apply preserve all authored
template rows, including unplaced templates. Their names, parents, values and existing dependency-valid order
survive the bake. These rows also contribute resource requirements and retain the level's declared spare slots.
This covers baking, adding, setting, deleting, transforming or placing lights, setting vertex light and setting
sector ambient. The same rule covers `setSectorProperties` edits to `extraLight` or `tint` (or both) and
`setSurfaceProperties` edits to `extraLight`. Including `sound`, `soundVolume` or `uvScale` makes the patch
mixed, even when the supplied value equals the current one.

Any other patch is filtered by the dependency scan when one runs: templates nothing places and no scanned script,
model or parent reaches are left out, and `exportBuffers.droppedTemplates` names them. **Without the scan (no
patch-root `resourceArchives`, or `resolveExportDependencies: false`) every authored template is kept**, because
nothing can then tell which unplaced templates the level's scripts create during play. Lily's texture pass on Lumen
Cistern, exported without the scan under the old rule, kept 54 of the level's 140 templates and lost its weapon
bolts, explosions and splashes. `dropUnplacedTemplates: true` asks for the old filter anyway: the unscanned export
then omits every template nothing places, and `droppedTemplates` names them.

When the engine-format dependency scan has a resource locator, export hydrates imported COG arguments and omitted
defaults from the captured scripts before collecting dependencies. A public COG argument naming a template therefore
keeps that template in the exported dependency set. This COG-only step preserves geometry, texture coordinates and
their coordinate-space tag; it does not normalize pixel UVs through available MATs. Valid numeric arguments may acquire
their canonical typed spelling, which remains visible in the persisted semantic preview. An unavailable or malformed
script leaves its raw arguments pending, and the scan reports incomplete rather than claiming those arguments were
resolved. Native workspace saves and `resolveExportDependencies: false` retain their existing paths without this
export hydration.

The export step also compares the actual script payload selected by the export locator with every script payload
already checked by a COG mutation or append guard in the same command. Conflicting bare/prefixed aliases or conflicting
operation-local and patch-root sources refuse with `exportCogResourceAmbiguous` before output publication. Aliases
with identical bytes remain valid. This check preserves the existing archive lookup policies rather than silently
changing the source selected by a guard or exporter.

Strict COG-only hydration refuses with `exportCogReferenceUnresolved` when it would need to repair an imported
reference or default, including an invalid surface target or a negative pointer value other than the null sentinel
`-1`. It publishes no staged COG changes when a later value fails. Repair the reference explicitly and plan again;
the export is not a reference-recovery command. This preservation check does not certify reference validity: for
example, an out-of-range positive Thing, sector or COG index can remain unchanged because the ordinary parser does not
repair it. Use resource-aware reference validation separately. Ordinary resource-backed GUI import retains its
established recovery behavior. Successful hydration and capacity calculation remain separate from full resource
closure and runtime acceptance.

The GUI's **File > Save JKL & Test** stages the current document through the normal export boundary without changing its editable project path, dirty state, undo history or ordinary export destination. Save modified COG/resource-editor drafts first. Follow [game testing](game_testing.md) for the selectable Retail/OpenJKDF2 profiles, isolated stage, resource closure and cancellation rules. The agent's `launch-plan` shares the portable planner but does not export or start a process. OpenJKDF2 direct-map startup and retail's **New Game > RED Test** selection are different acceptance paths; retain observations for each game and engine requested.

## Visual and runtime acceptance

For an interior plan of a roofed or multi-story level, give `overview` (MCP `sed_overview`) a world-space
section height, for example `{"view":"overhead","width":800,"height":600,"cutHeight":1.5}`. The result
keeps geometry at or below that Z coordinate and clips crossing polygons. Choose a height between the
floor and roof of the story you want to inspect. The value must be within the drawn world geometry's
Z bounds. Add `output` to write the PNG, or give the returned `snapshotRequest` to `snapshot`.
The receipt records `cutHeight` and the replay camera's `nearPlane`. An ordinary overhead overview
includes visible roofs, and three-quarter framing accepts no cut height.

`snapshot` and `overview` default to the built-in `software-v1` world-surface renderer. Omitting
`thingMode`, or setting it to `"none"`, retains the existing image and receipt contract. Opt in to
`"thingMode": "static"` for real placed 3DO geometry and supported SPR cards in the same depth buffer:

```json
{
  "width": 640,
  "height": 360,
  "thingMode": "static",
  "fullbright": true,
  "camera": { "position": [0, -2, 1], "target": [0, 0, 1] },
  "resourceArchives": [{ "path": "assets.gob", "sha256": "<captured SHA-256>" }]
}
```

Pass this request to `red-agent snapshot <level> <request.json> <new.png>`, or as `request` to
`sed_snapshot`. `overview`/`sed_overview` accepts the same option; its emitted `snapshotRequest` retains
static mode and resource bindings for exact replay. Automatic framing still uses world surfaces, not Thing bounds.
Supply an explicit camera when the desired objects lie outside that framing. Unsupported mode values or types are
usage errors. Existing output files remain protected.

Player starts (Things whose effective type is `player`) are left out by default: a start is a spawn point, the game
never draws one in front of the player's eyes, and a capture taken from a start would otherwise look out through the
model's head. Each is reported in `thingPreview.diagnostics` as `omitted-player-start`, and `thingPreview.playerStarts`
says `omit`. Pass `"playerStarts": "draw"` to see where spawns are. `playerStarts` without `"thingMode": "static"`, or
with another value, is a usage error; an overview's `snapshotRequest` carries it for replay.

`engineProfile` sets the size of MATs over 256 pixels. `openjedaii`, `openjkdf2` and `jkweb` cover a side with at most
256 texture units and then repeat the picture; `retail` counts one unit per pixel. Omit it to keep the original
game's size and earlier images. `largeMaterials` in the receipt lists the MATs over 256 pixels that were loaded, in
view or not, with `width`, `height` and `units`. Without a profile, `largeMaterialsNote` says how to choose one. The
field changes no budget, light or limit. DroidWorks levels accept it and keep one unit per pixel, because OpenJedaii
draws them in software by default. Infernal Machine levels store whole pictures, refuse it and get no `largeMaterials`.
`indexed8bit` is the original renderer and accepts retail profiles only.
[Why the sizes differ](algorithms.md#size-of-mats-over-256-pixels)

`"droidWorksEnhanced": true` shows a DroidWorks level at the sizes of OpenJedaii's
[enhanced mode](droidworks.md#original-and-enhanced-graphics), which draws the missions with OpenGL and covers a side of
a MAT with at most 256 units. The receipt repeats the field. Without it, `largeMaterialsNote` points to it when the
level uses a larger MAT. It is refused for other games and beside an engine other than OpenJedaii.

An overview's `snapshotRequest` carries both fields for replay. `export-level-glb` takes them for the texture
coordinates in its scene.

`red-agent schema snapshot` and `red-agent schema overview` return the two request contracts. A snapshot is 64 to
2048 pixels on each side and at most 2,097,152 pixels. An overview that only frames accepts any positive size; with
`output` it renders, so it takes the same upper limits (2048 per side, 2,097,152 pixels) and refuses a larger image
as a usage error before allocating it.

The opt-in renderer identifies itself as `software-v1-static-things`, with scope
`world-surfaces-and-static-things`. Its deliberately bounded profile is:

- Actual 3DO 2.1/2.3 LOD0 geometry in static hierarchy/rest pose, including pivots and shared-mesh instances,
  followed by the authored Thing position and pitch/yaw/roll. The retained model insertion offset is not applied
  again. 2.1 texture-pixel UVs and 2.3 normalized UVs are independent of the world's UV convention.
- Effective local/embedded-template `model3d` (or `model3do`) and `sprite` references. A nonempty model reference
  takes precedence; an unavailable model is reported, not replaced with a guessed sprite or icon. No external
  template database is discovered. An explicit `model3d=none` can leave a sprite eligible.
- JKDF2/MotS SPR resources with exactly one eleven-token noncomment record, positive finite dimensions and
  stored type 0, 1 or 2. These use the classic camera-facing frame, including authored offset and roll.
  IJIM projects, fourteen-token IJIM records and other sprite profiles are explicitly unsupported/invalid.
- Cel0, mip0, nearest texture sampling, alpha cutout and shared world/object depth. Double-sided model faces
  and sprite cards remain visible with back-face culling enabled. Hidden mesh/face geometry writes no depth.
  Other nonzero geometry modes retain the software renderer's filled approximation.

The additive `thingPreview` receipt reports `modelsPrepared`, `spritesPrepared`, submitted polygons/triangles,
per-Thing `diagnostics`, missing/malformed `materialIssues`, and the archive index, entry and SHA-256 of selected
resource payloads. `prepared` means geometry was assembled, **not that any pixel was visible**. Missing/invalid
assets, invalid placement sectors and unsupported sprites are diagnosed and skipped without marker substitutes;
unavailable MATs retain the existing flat fallback and are reported. Resource selection deliberately retains the
legacy first archive/entry basename match, with the master CMP taken from the last match. This is an explicit
preview lookup policy, not a claim of engine alias precedence. Only supplied hash-bound archives are read; model
or material names never open arbitrary files.

Static preparation admits at most 4,096 Things, 64,000,000 conservative template-lookup work units across the actual
inheritance chains, and 512 distinct primary model/sprite lookups (including misses) when using the
indexed archives supplied to the snapshot. The generic core resolver retains its 128-reference default.
Repeated instances of a model use one lookup but count separately toward geometry budgets. Both profiles retain
16 MiB per primary resource and 64 MiB total primary bytes, 128 MiB estimated retained decoded asset cache,
250,000 transformed vertices, 1,000,000 face corners and 65,536 meshes across all instances. Names are capped at
255 bytes before instance expansion. The underlying model parser retains its independent decode/transform limits;
cache admission occurs after that bounded parse and does not include transient parser peak or allocator overhead.
Static rendering additionally admits 512 distinct texture lookups, 16 MiB per texture source, 64 MiB total texture
source bytes, 64 MiB decoded texture cache and 256,000,000 candidate raster samples across both world and Things.
Budget exhaustion refuses the whole image before publication. These are preview admission limits, not game-format
limits or adjustable engine settings.

World surfaces shade by sector ambient light unless the request asks for `"lighting": "baked"` (or for
`fullbright`; the two are refused together). Baked lighting reads each corner's stored light and combines it the way
the game does: `max(sector extra light, min(1, corner light + face extra light))`, interpolated across the face, with
light mode 0 (fully lit) drawn at full light. JK reads one value per corner (the one a bake writes); MotS and IJIM read
RGB. A sector on a colormap other than the master one is multiplied by that colormap's header tint, as the hardware
renderer does; each tint is read from the first matching CMP in `resourceArchives` and reported in the receipt's
`colormapTints` (`resolved`, `missing` and drawn untinted, or `invalid`). Use it to judge a bake, emissive faces and
tinted colormaps before starting the game:

```json
{ "width": 640, "height": 360, "lighting": "baked",
  "camera": { "position": [0, -2, 0.3], "target": [0, 1, 0.2] },
  "resourceArchives": [{ "path": "assets.gob", "sha256": "<captured SHA-256>" }] }
```

To preview JK indexed world surfaces, add `"renderProfile": "indexed8bit"` to either request and mount
the GOB files containing the original MATs and complete CMPs. Check discovery for the `renderProfile` field before
sending the request. Older binaries can ignore unknown fields. Verify `appliedProfile == "indexed8bit"` and
`renderer == "software-indexed8bit-v1"` on the successful PNG receipt. `indexedResources` lists each selected
archive index, entry name, SHA-256 and CMP slot where applicable. Archive and entry order break basename ties.
Slot zero supplies the master palette. Without a table the level's master CMP (or `dflt.cmp`) supplies it.
Name-only sector bindings resolve against these slots and may add a named CMP. The agent requires all declared slots.
The PNG remains RGBA for ordinary image viewers.

The indexed default is baked scalar lighting. Omit lighting when requesting fullbright to display source
indices through the master palette. Its snapshot receipt reports `fullbright: true` and `lightingSource: "fullbright"`
and omits `lighting`. A baked indexed snapshot includes `lighting: "baked"`. Explicit ambient is refused for this profile. Both framing-only and rendered
indexed overviews require 64 to 2048 pixels per side and at most 2,097,152 pixels so their emitted request replays. Static Things, translucent faces, sky projections, RGB MATs and unsupported modes cause a refusal before
publication. The profile admits 256 CMP slots and 512 unique MAT names, 16 MiB per resource, 64 MiB combined
selected source bytes and 64 MiB for retained texel planes, and 256 million raster samples. An overview without
`output` returns the replayable request; only a rendered output has an applied profile. [Modes and shading](lighting.md#jk-indexed-world-snapshots)

The default renderer's baked image approximates the 16-bit hardware renderer. The 8-bit renderer looks colours up in the colormap's
64 light tables instead, so banding and tinted dark tones can differ; compare in the game for that. Things keep
sector ambient light. MotS ARCHLIGHTING, runtime lights, the camera-distance Gouraud switch, translucency blending,
KEY/puppet animation, runtime LOD/cel changes, active-Thing filtering and COG-driven state are not reproduced. Static mode includes authored placements, including spawn/player
models that may not all exist simultaneously at runtime. `gameplayVerified` and `engineRenderingParity` remain false.
Keep camera, resource hashes and render profile fixed for comparisons; inspect the image rather than treating PNG
creation as visual approval. Use the editor or declared runtime for excluded content. The
[Engine Capture dialog](game_testing.md#reproducible-engine-capture) can test a declared GOB/GOO directly and run
bounded ordinary-control recipes with a compatible Linux agent engine; those retain their own evidence limits.

Geometry mode zero is hidden even when an adjoin retains a material. Translucent faces (face flag `0x2`) are drawn after everything opaque, farthest first, blended over what lies behind them at the engine's 90/255, testing depth without writing it, so a mirror floor shows its reflection and a window or water surface what it covers. Other nonzero modes use filled rasterization; dedicated point/wireframe presentation and exact engine Solid/Textured shading are outside this preview's scope. Orthographic depth uses view-space distance, so nearer surfaces remain in front independently of input order.

Keep structural validation, editor rendering, game loading and player interaction as separate evidence. A three-room portal test does not certify retail loading; a script event does not prove player Use reach. See [capability matrix](capability_matrix.md) and [gap register](gap_register.md) for the remaining product and platform gates. Current-source tests and independent source reviews do not replace native macOS/Linux execution or Windows UI qualification.

### Ray transport for a lighting bake

Set `transport` to `"ray"` on a `bakeLighting` operation in a plan or apply request. The agent and its MCP adapter use the portable CPU intersector. A request can set `raySamples` (1–128, default 32), `rayBounces` (0–4, default 2), `rayReflectivity` (0–1, default 0.65), `skyColor` (RGB, each 0–1), and `skyIntensity` (0–1000, default 1). Zero bounces still samples sky and FULLYLIT radiance. The report includes the backend, actual ray queries, limits, blocker triangles and dependency count. Point-light shading, water absorption and stored-corner floor/cap controls remain available.

```json
{"operations":[{"op":"bakeLighting","transport":"ray","resourceRoots":["episode"],"raySamples":32,"rayBounces":2,"rayReflectivity":0.65,"skyColor":[0.65,0.8,1],"skyIntensity":0.8}]}
```

Only explicitly sky-flagged, non-adjoined surfaces sample the sky. Their resolved diffuse color tints the selected sky radiance. Opaque MATs supply mip-zero average linear RGB after sRGB decoding of each texel, with the sector or master CMP required for indexed colors. Animated textures must have 2–16 complete opaque cels with one texture per cel in order. Each cel has equal weight in the static average. COG playback timing has no effect on this value. FULLYLIT world surfaces emit their resolved material color once. Visible, enabled static architecture contributes opaque absorbing blockers from its authored placement, hierarchy bind pose and geoset zero: models with LEVELGEO (Thing flag 0x8), and models drawn in the ordinary Thing pass with IGNOREGOURAUDDISTANCE (0x04000000), as a JO/JA import with `worldModelRenderPass: "ordinaryThing"` writes them. A template with `move=path` and no frames is static. A model that moves under physics, such as a stock healthpack, battery, key or pushable crate, and a moving ordinary-pass model are left out of the blockers. Ray transport writes sector corner samples only. A missing required MAT, CMP or 3DO, a LEVELGEO model that moves along framed paths or is puppet-animated (a door, lift or fan), a MAT with an unsupported animation layout, color key in any cel or alpha channel, a translucent face, or an unsupported model polygon refuses the operation before publication. The patch root accepts the usual hash-bound `templateSource` for placements whose inheritance uses project templates. A missing template refuses the ray bake before assuming a Thing is dynamic. Actors and other models without LEVELGEO or IGNOREGOURAUDDISTANCE are outside this static-lighting pass. Model blockers affect sky and indirect rays. The existing direct-light calculation retains its sector-geometry occlusion rules.

Use the default `legacy` transport for mirror-floor levels and the legacy emitter `intensity`, `range`, `skyRange`, `bounceStrength`, `bounceRange` or `mirrorReflectivity` settings. Ray transport rejects these options. Both transports use the existing resource-root/archive lookup and publication checks.

### Check projectile templates in an authored level

Run `red-agent projectile-audit <level.jkl> <jk|mots>` on the final serialized
JKL (extract it from a GOB/GOO first if necessary). The audit requires a supported
level version or a level-specific section and reports the SHA-256 of those exact
JKL bytes as `inputSha256`. The command does not modify
the level or require stock archives. It reports known ordinary stock firing
templates for placed weapons and the assumed stock starting Bryar and fists.
Case-equivalent duplicate root or dependency declarations give an `unverified` finding.
A missing row in the captured JKL is not proof that the template is absent
from an external static world. A bound row is not proof of successful firing,
asset resolution, or the behavior of custom inventory and COG overrides.

### Palette work: fullbright entries and moving textures between colormaps

For a visual check, use [Prism](prism.md#for-agents) with the same MAT and scene CMP at light rows 0 and 63.
Check the original and edited indices before accepting a remap.

A colormap's light tables map some palette entries to themselves at every light level. The stock masters keep
entries 1 to 31 that way: lamps, screens, blaster bolts. A texel on such an entry is drawn at full brightness in the
software renderer whatever the room's light. A texture built from an image lands on them by accident whenever the
palette has the same colour twice, once lit and once fullbright, and the fullbright copy has the lower index: stock
white is entry 16 (fullbright) and entry 255 (lit). The wall then has white specks that glow in the dark.

- **`red-agent mat-fullbright <colormap.cmp> <material.mat> [...]` (`sed_mat_fullbright`)** is read-only. It lists the
  colormap's fullbright entries (`colormapFullbrightIndices`; black entries are left out, black cannot glow) and, for
  each MAT, `texels`, `fullbrightTexels`, `fullbrightShare` and one row per fullbright entry it draws with the entry's
  colour and texel count. Texels are counted in the full-size image of every cel, not in the mips. Give it the
  level's master colormap: a sector's tinted colormap has different tables. A 16-bit MAT reports `palettized: false`.
- **`red-agent mat-batch-cmp <request.json|->` (`sed_mat_batch_cmp`)** moves 8-bit MATs from `sourcePalette` to
  `targetPalette` (both `{path, sha256}`), one `inputs` entry `{path, sha256, output}` per MAT. The default
  `"method":"indexTable"` replaces each palette index by one index, the same in every cel and mip. An index keeps its
  place when the target has the same colour and the same kind of entry there; otherwise it takes the nearest colour
  among entries of its own kind, so lit texels stay lit and fullbright texels stay fullbright; index 0 stays 0 in a
  colour-keyed MAT. The file keeps its own mips and layout. Each result reports `texels`, `changedTexels`,
  `fullbrightTexelsBefore`, `fullbrightTexelsAfter` and `meanError` (mean per-channel difference, 0 to 255).
  `"method":"requantize"` decodes to colour and builds the MAT again against the target palette, which can `dither`
  and rebuilds the mips; it does not know lit from fullbright, so run `mat-fullbright` on its output.

### Extended model linting, COG-aware Shadow Cuts, level health metrics, and full GUI/CLI/MCP parity

- **`red-agent model-lint --parsec <model.3do> [...]` (`sed_model_lint`):** Runs RED's deep static 3DO audit (`auditModel3doParsec`) in
  addition to standard loader/hierarchy checks, reporting non-planar faces, zero-area polygons, vertices that are near
  but not on one another (`microDistanceVertices`), a vertex stored twice with the same light and normal
  (`duplicateVertices`), `dflt.mat` leaks, unused vertices/TVs/materials, extreme UV skew, sharp shared edges, and node
  cycles. Vertices that share a place and differ in light or normal are how a 3DO draws a hard edge and are not reported.
- **`shadowCuts` COG-protection flags:** The `shadowCuts` operation accepts optional booleans `skipCogBoundSurfaces`
  (skip splitting COG-bound surfaces while counting `cogProtectedSkips`) and `allowCogBindings` (permit splitting
  COG-bound surfaces while preserving logical IDs).
- **`red-agent level-metrics <level>` (`sed_level_metrics`):** Computes read-only structural level health metrics (sector graph loop count,
  dead-end count, distinct floor elevations, lighting contrast `p90 - p10`, shadow surface share, material diversity,
  ambient sound coverage, and multiplayer spawn/weapon spacing).
- **Full CLI/MCP patch operation parity (`plan`/`apply` & `sed_plan`/`sed_apply`):** Added `ensureLogicalCogBindings`,
  `setCogSplitPolicy`, `setSpotlight`, `setLightingAdjustment`, `clearLightingAdjustments`, `relightSurfaces`,
  `relightLayers`, `setEmissiveOverride`, `setExtendedRgbLightingForJk`, `registerLinkedPrefab`, `placeLinkedPrefab`,
  `detachLinkedPrefab`, `compileCsgBrushes`, `importConvexMeshSector`, `upsertSelectionSet`, `removeSelectionSet`,
  `setEditorFlags`, `buildOptimizedTerrain`, `buildFlowingWater`, `cleaveSectorByThreeVertices`,
  `extrudeSurfaceDirectional`, and `scatterThings`.
- **Standalone CLI subcommands & 1:1 MCP tools:** Added `lower-split-cogs` (`sed_lower_split_cogs`), `play-from-here`
  (`sed_play_from_here`), `cog-trace-parse` (`sed_cog_trace_parse`), `model-dissolve` (`sed_model_dissolve`),
  `model-transplant-hierarchy` (`sed_model_transplant_hierarchy`), `mat-recipe-compile` (`sed_mat_recipe_compile`),
  `mat-batch-cmp` (`sed_mat_batch_cmp`), `terrain-3do-tiles` (`sed_terrain_3do_tiles`), and `cutscene-dialogue-script`
  (`sed_cutscene_dialogue_script`), plus `convert --strip-do-not-export` (`sed_convert` `stripDoNotExport`), `query`
  collections (`adjoinHops`, `selectionSets`, `linkedPrefabs`, `logicalCogBindings`, `emissiveOverrides`,
  `lightingAdjustments`), `cog-check` retail source `hazards`, and `validate` (`sed_diagnose`) `cog-difficulty-recycling`
  and `jk-extended-rgb-non-retail` warnings.

### Using the community operations

What the operations and commands of the section above take and do, written down after running them; lowering
logical COG bindings (`lower-split-cogs`) is described from its source and tests, not from a run. The schema
(`red-agent schema <operation>`) has the exact types and limits.

**Where they keep their data.** Spotlights, lighting adjustments, emissive overrides, the extended-RGB switch,
selection sets, linked prefabs, logical COG bindings and editor flags are stored in a `.sed` project (its `lmet`,
`wmet` and `lcog` sections) and nowhere in a JKL. On a JKL these operations run, a bake later in the same patch does
use them, and the output does not hold them: the receipt of `plan`, `apply` and `convert` lists what was left out in
`projectMetadataDropped`. To keep them, `convert` the level to a `.sed`, patch that, and `convert` to JKL to export.

**Geometry**

- `compileCsgBrushes {brushes, autoAdjoin?}`: each brush is `{op: "add" | "subtract", min, max, material?,
  logicalSectorId?, logicalFaceId?}`, a box by its corners. Order matters. The first additive brush is a whole room;
  a later additive brush keeps only what lies outside the earlier ones; a subtractive brush is cut out of every room
  made so far. Every piece is convex and, with `autoAdjoin`, joined to its neighbours. A brush pushed a little way
  into a room therefore makes a doorway. The report lists `createdSectors` and `adjoinsCreated`.
- `importConvexMeshSector {modelFile, meshIndex?, material?, autoAdjoin?}`: one mesh of a 3DO becomes a room. The
  mesh must be closed and convex; faces that point outward, as a model's do, are turned inward. `modelFile` is a
  path read at `plan` and again at `apply`; the output hash catches a file that changed in between.
- `cleaveSectorByThreeVertices {sector, a, b, c}`: `a`, `b` and `c` are `[sector, vertex]` pairs naming three
  corners; the room is cut by the plane through them. Refused when they lie on one line or the plane misses the room.
- `extrudeSurfaceDirectional {sector, surface, offset, capScale?}`: a new room from a free face, pushed along the
  vector `offset` and not only along the face's normal; `capScale` below 1 narrows the far end.
- `buildOptimizedTerrain {origin, cellSize, headroom, columns, rows, heights, heightTolerance?}`: `heights` has one
  value per cell, `columns * rows` of them, row by row (`row * columns + column`). Neighbouring cells of one height
  (within `heightTolerance`) are merged into one rectangular room, so a 6 by 6 grid of two flat halves is two rooms.
- `scatterThings {surfaces, templates, count, seed, minSpacing?, wallClearance?, maxSlopeDegrees?, heightOffset?,
  randomYaw?, layer?}`: places `count` Things on the listed faces, the same places for the same `seed`.
  `wallClearance` is measured to the edge of the whole floor a face is part of, so seams in a cut-up floor do not
  count as walls. The report gives `attempts` and how many points each rule refused; fewer Things than asked means
  the faces are full at that spacing.
- `buildFlowingWater {sectors, thrustSpeed?, surfaceScrollSpeed?, tint?, waterMaterial?, floodgateDoorThing?}`:
  marks the rooms as water, assigns per-sector tangent flow vectors along the ordered sector chain, reports exact
  `waterSurfacesConfigured` counts, and writes a COG for it (`generatedScriptText` in the report).

**Light (kept in a `.sed`)**

- `setSpotlight {light, direction?, innerConeDeg?, outerConeDeg?, clear?}`: narrows a light to a cone for the bake.
  Full strength inside the inner cone, none outside the outer. The `lights` query shows it as `spotlight`.
- `setLightingAdjustment {sector, surface, corner, rgb, override?}`: a correction to one corner's baked light that
  outlives bakes: added to what the bake computes, or with `override` put in its place. It is applied at the next
  `bakeLighting`, `relightSurfaces` or `relightLayers`, not when it is set, and it is applied once however many
  times the level is baked. On a JK level, which stores one light value per corner, the value is the mean of `rgb`.
  `clearLightingAdjustments {sectors?}` removes the records; the corners keep their light until the next bake.
- `relightSurfaces {surfaces, angleShading?, waterAbsorption?, ...}` and `relightLayers {layers, ...}` bake only those
  faces, reusing the last `bakeLighting` profile stored in `lastLightingBake` on `.sed` projects (or explicit bake
  overrides when supplied).
- `setEmissiveOverride {material, enabled?, rgb?, intensity?, range?, remove?}`: makes the bake treat a material as
  a light source, or stops it treating one as such. `query emissiveOverrides` lists them.
- `setExtendedRgbLightingForJk {enabled}`: stores coloured light in a JK level for OpenJKDF2. Retail JK ignores it,
  and `validate` says so with `jk-extended-rgb-non-retail`.

**Project bookkeeping (kept in a `.sed`)**

- `registerLinkedPrefab {name, sectors, primarySector?}` reports a `definitionId`; `placeLinkedPrefab {definitionId,
  origin, rotation?, materialOverrides?}` builds a copy and reports its `instanceId` and rooms; `detachLinkedPrefab
  {instanceId}` keeps the rooms and drops the link. `query linkedPrefabs` lists definitions with their instances.
- `upsertSelectionSet {name, sectors?, surfaces?, things?, lights?}` and `removeSelectionSet {name}`; `query
  selectionSets`. `query {"collection":"adjoinHops","seedSectors":[...],"maxHops":n}` lists the rooms within `n`
  portals of the seeds.
- `setEditorFlags {sectors?, things?, pinned?, ghost?, doNotExport?}`: `doNotExport` marks guide Things and rooms.
  `convert --strip-do-not-export` and `play-from-here` leave them out of the JKL they write.
- `ensureLogicalCogBindings {}` and `setCogSplitPolicy {cog, parameter, policy}` (`auto`, `protect`, `fanOut`,
  `routerProxy`, `primaryOnly`) prepare COG bindings that survive a face being split; `lower-split-cogs <level>
  <request> [output.jkl]` turns them into placed COGs the retail game can run.

**Commands**

- `play-from-here <level> <x> <y> <z> <yawDeg> <new-output.jkl>`: a copy with the player start moved there.
- `model-transplant-hierarchy <target.3do> <donor.3do> <request> <new-output.3do>`: the request is `{mappings:
  [{donorNodeName, targetMeshIndex, pivotOffset?}]}`. A target mesh no mapping names is shown by no node afterwards,
  and `model-lint` reports it as `unusedMesh`: map every mesh you want drawn.
- `model-dissolve <input.3do> <new-output.3do>`: joins pairs of coplanar triangles into quads where material, flags,
  light and texture mapping agree; `pairsDissolved` may be 0.
- `mat-recipe-compile <request> <new-output.mat>`: `{recipe, cels, palette?}`. `recipe` is the `.redmat.json` text or
  a bound file `{path, sha256}`; `cels` are bound PNG or JPEG files; `palette` is a bound CMP and is required for an
  `indexed8` recipe.
- `terrain-3do-tiles <request> <output-dir>`: `{origin, cellSize, headroom, columns, rows, heights, tileCells?,
  material?, sculptStrokes?}` writes one 3DO per tile of `tileCells` cells; a stroke is `{op: "raise" | "lower" |
  "smooth" | "flatten", centerX, centerY, radius, strength, flattenHeight?}`.
- `cutscene-dialogue-script <request> <new-output.cog>`: `{speed?, hold?, once?, dialogueCues: [{uniStringKey,
  duration?, skippable?}]}`. The script shows each cue for its `duration`, holds the view for `hold` after the camera
  arrives, and returns it when both are done. Sending the COG `user0` skips, unless the cue on screen has
  `skippable: false`. `speed`, `hold` and `once` are the script's defaults; a placed COG can still set them.
- `cog-trace-parse <trace.txt>` reads lines of the form `cogtrace t=<sec> cog=<n> msg=<name> sender=<type>:<ref>
  source=<type>:<ref>` and `cogstatus cog=<n> script=<name> state=<state> pulse=<sec>`; other lines are counted in
  `skippedLines`.

### Round rooms and texture runs

Two things level editors have asked for since the first editors: a room that is not a box, and a texture that runs
unbroken over many faces.

- **`addPrism {center, radius | wallDistance, height, sides, rotationDegrees?}`** builds an upright room on a regular
  polygon of 3 to 24 sides, the most corners the engine takes on one face. `center` is the middle of the floor.
  `radius` reaches the corners; `wallDistance` reaches the middle of each wall, which is the room's clear radius; give
  one. The first corner points along +X until `rotationDegrees` turns the room about its vertical axis: an octagon
  with flat walls facing the axes is `sides: 8, rotationDegrees: 22.5`. Like `addBox` it registers no material and
  refuses to overlap a sector. Join it to its neighbours with `connectSurfaces`: a wall of the prism and a face of the
  room beside it are cut along each other's outline.
- **`stitchConnected {reference, surfaces, allowPartial?}`** is the editor's Stitch UV Across Connected Selection.
  `reference` is one `[sector, surface]` whose mapping is right; `surfaces` lists the faces to bring into line with
  it. Each face that shares a whole edge with a face already done takes the mapping from it, nearest to the reference
  first, so the pattern runs unbroken along every chain of shared edges, round corners and from one room into the
  next. It reports `stitched`, the `order`, and the faces `unreached` or `refused`. A listed face that no chain of
  listed faces joins to the reference refuses the whole operation with `stitchConnectedUnreached`, because a face left
  as it was looks like a success; `allowPartial: true` stitches what connects and reports the rest. A stitch carries
  the reference's direction and its stored texture scale. Around a closed ring the last seam cannot match unless the
  ring's length is a whole number of texture repeats: start the reference opposite the place where a seam shows least.

### Thing light places

The `thingLights` collection of `query` (`sed_query`) counts the places a level's light-giving Things ask for in the
renderer's list of 32 lights a frame, from the viewpoints of `renderBudget`. That list is the same size in the
retail games, OpenJedaii and JKWeb. Run it on a level with many lamps in view, after `renderBudget`. It
adds no command or tool. See [Thing light places](thing_light_budget.md).

### Level fog

`fog-profile` (`sed_fog_profile`) plans and then publishes the `misc\fog.json` that gives a JK or MotS level distance
fog in the OpenJedaii engine, from a level's own fog and other fog for water, heights, sectors or a layer.
`fog-check` (`sed_fog_check`) reads an existing file by that engine's rules and reports what the
level gets, with the fog over distance at any place asked about. Both read the level and never run the game. See
[Level fog](level_fog.md).

### Target engine profiles, budget profiling, and JKWeb/JKZone bundling

Two commands, and one option for several others:

- `engine-budget-audit` (`sed_engine_budget_audit`) audits `retail-jk`, `retail-mots`, `openjkdf2-mots-fixes`, and
  `jkweb` budgets: exact `STD3D_MAX_TEXTURES = 4096` resident MAT mip slots (`sum(min(4, mipCount) * celCount)` across
  world, 3DO, and sprite MATs), `>256px` multi-mip hazards, WebGL2 2× 16-bit→`GL_RGBA8` VRAM & double-buffered SHA-256
  WASM RAM estimates, worst-case `8,192`-tri GL flush splits & unique-MAT drawcalls, and an optional deterministic
  top-down 2D diagnostic heatmap PNG.
- `jkweb-bundle` (`sed_jkweb_bundle`) validates and packages JKWeb/JKZone or OpenJedaii episode archives
  (`.gob`/`.goo`) and `-path` mod packs against `maps.js`/`mods.js`/`library.js` rules (rejecting all 10 reserved retail
  episode names, enforcing `<= 31`-char basenames, `HOST_TYPES`, `misc/cogstrings.uni`, `MOD_RESOURCE_DIRS`, excluded
  extensions, `MAX_PATH = 127`, `MAX_DEPTH = 8`, `MAX_MOD_FILES = 50,000`, `1 GiB`/`2 GiB` caps, target-aware
  `misc/fog.json` and `jkgm/` bundling/stripping, deterministic multi-mod `models.dat`/`sabers.dat` merge, and `1 MiB`
  deflate P2P transfer estimates).
- Optional `engineProfile` is also accepted by `craft-audit`, `audit-runtime-headroom`, `package-plan` / `package-apply`,
  `sky-panorama-op` (`op: "validate"`), and `query renderBudget` (`runtimeProfile: "openjkdf2-mots-fixes"`). See
  [Target engine profiles and JKWeb/JKZone bundling](target_engine_profiles.md).

### Online SP Co-op audit, 32-player MP flow and OpenJKDF2 MCP 1.3.0 verification

Three commands and one patch operation:

- `coop-audit` (`sed_coop_audit`) checks JK/MotS levels against OpenJedaii Online SP Co-op contracts
  (`episode.jk TYPE 1`, `NOEASY/NOMED/NOHARD` sync hygiene, `sithThing_AddSharedStarts` 32p ring,
  `jkCoop_FindSafeRespawnSpot` 8-point `0.22u` ring + `0.20u` floor ray, `SITH_AF_BOSS` `+50%` HP tables, quest/goal
  bins with MotS `120..140` weapon-bin collision checks, one-way door/elevator/pit stranding, and `-1` friendly-kill
  hazards). The opt-in `repairCoopReadiness` patch operation tags verified lethal deep pits with
  `SITH_SECTOR_FALLDEATH (0x40)` and widens cramped Start 0 clearance strictly within its sector.
- `mp-flow-audit` (`sed_mp_flow_audit`) checks 16–32 player JKWeb MP arenas for distinct `walkplayer` clustering,
  exact N×N spawn-to-spawn raycast LOS sightlines, portal-hop connectivity, pickup reachability/spatial parity,
  CTF route symmetry, and `episode.jk HOST_TYPES` + `misc/cogstrings.uni`.
- `openjkdf2-verify-plan` (`sed_openjkdf2_verify_plan`) emits deterministic `sed-engine-capture-v1` shot manifests,
  paired `--gfx-preset classic|modern|ultra|pathtrace` OpenJKDF2 MCP 1.3.0 verification plans, and C++ receipt grading
  compatible with `tools/engine-capture/openjkdf2_mcp_bridge.py`. See
  [Online SP Co-op, MP flow, and OpenJKDF2 MCP verification](coop_mp_and_mcp_verification.md).

### JKDF2 extended RGB / ARCHLIGHTING & per-surface lightmap-to-MAT baking (`LIGHT-03`)

Two commands, and one option of `bakeLighting`:

- `bake-lightmap-mat` (`sed_bake_lightmap_mat`) plans, applies, or losslessly restores (`--restore` via `sbak`)
  per-surface ray-traced irradiance (direct lights with 3DO blocker shadows, sky, emissive, diffuse GI) multiplied by
  base MAT albedo into content-addressed 16-bit `RGB565` MATs, enforcing 1 stored mip and `[0..256]` UVs on `>256px`
  MATs, reporting `STD3D_MAX_TEXTURES = 4096` slot delta, and optionally emitting RGBA8 PNG sidecars.
- `arch-bake` (`sed_arch_bake`) bakes per-vertex RGB `ARCHLIGHTING` onto `0x8` `LEVELGEO` 3DO Things in MotS or JKDF2
  extended-RGB levels (`ray-gi-v1`, `source-points-world-occluded-v1`, or `source-points-v1`).
- `bakeLighting` (`transport: "ray"`) accepts optional `cast3doDirectShadows: true` to cast crisp direct shadows from
  placed static 3DO meshes onto world geometry, and honors `extendedRgbLightingForJk` for JKDF2 RGB output.
  With this option enabled, `lightFloor` and `lightCap` limit each color channel and preserve the separate mono value.
  See [Lightmap-to-MAT baking](lightmap_mat_baking.md).

### Modern Graphics authoring (`fog-author`, `jkgm-pbr`, ARGB1555 & high-res MATs)

`fog-author` (`sed_fog_author`) validates, scaffolds, and evaluates OpenJedaii `misc/fog.json` (`schemaVersion: 1`) profiles and `snapshot` (`sed_snapshot`) previews them via `fogJson`.
`jkgm-pbr` (`sed_jkgm_pbr`) validates `jkgm/materials/<pack>/metadata.json` and OpenGL `+Y` normal maps, computes
exact `jkgm.cpp` `replaces_signatures` MD5s, audits levels against `std3D_sceneInferPbrDefaults` and Vulkan/GL caps,
and scaffolds 8-bit MAT+CMP pairs into PBR PNG packs with row-0 fullbright emissive extraction. `mat-create`
(`sed_mat_create`) adds `format: "argb1555"` 1-bit cutouts and `8..2048` px support with `std3D_GetValidDimension`
1-mip UV domain advisories. See [Modern Graphics authoring](modern_graphics_authoring.md).

### Player view audit

`player-view-audit` (`sed_player_view_audit`) walks a JK or MotS level from its player starts and
reports what a player meets there: models they can see through or get inside, walls that do not stop them, pickups on
one spot and stored light that is lost with distance. Run it after `validate` and before packaging, with the level's
archives in `gobs`. See [Player view audit](player_view_audit.md).

### Outdoor windows

Two operations build the usual outdoor arrangement: small rooms where players move, inside one large room that holds
the sky, the ground and the scenery. [Many windows onto one outdoor room](knowledge/levels/outdoor_windows.md) explains
why the windows share one far face and what the engine needs.

- `addOutdoorSector {min + max | margin, sectors?, sideMaterial?, topMaterial?, groundMaterial?, sky?, ambient?}` adds
  the large room after every existing one. Give its corners, or a `margin` (one number, or one per axis) around
  `sectors`. Without `sectors` the margin is measured from every room except earlier outdoor ones. `sky` (on by default)
  draws the sides as horizon sky and the top as ceiling sky. The report's `inside` and `crossing` list the rooms that
  lie wholly within it and those that cross its boundary. A refusal has the code `outdoorSectorRefused`.
- `openOutdoorWindows {outdoorSector, surfaces | sectors, sides?, top?, glassMaterial?, passShots?, backSurface?}` turns
  solid faces inside that room into windows onto it. Name the faces, or give `sectors` and open all their faces that look
  sideways (`sides`, on by default) or down from the ceiling (`top`). Floors are never opened. `glassMaterial` puts a
  translucent pane into each window. Players never pass a window; shots do unless `passShots` is `false`. The windows
  share the outdoor room's ground unless `backSurface` names another face. A refusal has the code
  `outdoorWindowsRefused` and names the face.

```json
{
  "schemaVersion": 1,
  "inputSha256": "<level hash>",
  "operations": [
    { "op": "addOutdoorSector", "margin": [60, 60, 20], "sideMaterial": "sky.mat", "topMaterial": "sky.mat",
      "groundMaterial": "sand.mat", "ambient": 0.6 },
    { "op": "openOutdoorWindows", "outdoorSector": 24, "sectors": [0, 1, 2, 3], "top": true }
  ]
}
```

The new room's number is the number of rooms before the operation. `unadjoinSurfaces` closes a window again and restores
the wall's look. JK and MotS only. Levels built this way run in OpenJKDF2 and in Jedi Knight 1.01; Mysteries of the Sith's
original executable was not tried ([its limits](knowledge/levels/outdoor_windows.md#limits-in-the-original-game)).

As soon as a window looks into the outdoor room, a place on the road belongs to the road's room although the outdoor room
holds it as well. `addThing`, `setThingPosition` and `select` take the small room there, and the outdoor room beside and
above it. Open the windows before you place anything.

### Roads

`buildRoad` turns a list of places into a finished road: one convex room after another along a smooth line, joined end to
end, textured without breaks, with walls, a roof, curbs and windows as asked. It suits race tracks, tunnels, canyons,
bridges and streets. [Building a track that swoops can ride](knowledge/levels/swoop_tracks.md) puts it to use.

A knot is the middle of the road surface: `[x, y, z]`, or `{at, width?, height?, bankDegrees?, style?, straight?}`.
The road bends evenly from knot to knot. With `straight` it runs straight to the next one, so mark the straights and put a
knot or two into every corner: two straights cannot meet at an angle in one knot.

| Field | Meaning |
|---|---|
| `knots` | 2–1024 places the road passes, in order. `closed` joins the last to the first and needs three |
| `width`, `height` | Of the road, unless a knot has its own. Default 2.4 and 2.0. Between knots they change smoothly, like the bank and the height above the ground, and never overshoot |
| `styles` | How the road looks. A knot's `style` holds until another knot names one |
| `outdoorSector` | The room that `open` sides look into. It must hold the whole road |
| `startAt`, `endAt` | A solid upright face `[sector, surface]` of an existing room that the road opens into. The first or last knot lies in the middle of its lower edge |
| `maxTurnDegrees`, `maxSlopeChange`, `minLength`, `maxLength` | How finely the road is cut into rooms: 7.5 degrees of turn, 0.10 of slope, 0.55 to 4 units |
| `things` | Things along the road, see below |
| `listStations` | Adds every room's place, heading, size, bank and slope to the report |

| Field of a style | Meaning |
|---|---|
| `profile` | `box` (upright walls), `canyon` (walls lean outward), `arch` (walls under a vault) or `tube` (walls bulge out beside the road). `flare` (1–4) says how much wider canyon and tube are than the road |
| `floor`, `walls`, `ceiling`, `curb` | A texture name, or `{material, pixelsPerUnit?, size?}`. `size` is the texture's own size in pixels. `fitFloor` and closed roads need it |
| `fitFloor` | Lays the floor texture once from edge to edge, however wide the road is. The top of the picture points along the road |
| `curbHeight` | A solid strip along both edges. Windows begin above it |
| `open`, `glass` | Any of `left`, `right` and `top`: windows onto the outdoor room instead of walls. `glass` puts a translucent pane into them |

Lamps, gates, signs, parked bikes and markers are placed by where they stand along the road:
`{template, name?, distance?, knot?, side?, above?, turn?, count?, every?}`. `distance` counts from the beginning of the road
or from `knot`, and may be negative there. `side` is to the right of the middle, `above` is above the surface of the road,
banked or not. A Thing looks along the road unless `turn` says otherwise. `count` and `every` make a row. Each stands in the
room that holds it: beside, above and under the road that is the outdoor room, with a pier at `"above": -3`, say. The
template must be defined in the level.

The report lists the new `sectors` in order, `length`, `tightestRadius`, the number of `windows`, the `startFace` and
`endFace` that close an open road, `overlaps` (rooms that share space although they do not follow each other, as where a
road crosses itself without a bridge), for every knot its `sector`, `distance` and `heading`, and the numbers of the
`things` that each entry placed. A heading is the yaw of a Thing that looks along the road.

```json
{
  "schemaVersion": 1,
  "inputSha256": "<level hash>",
  "operations": [
    { "op": "addOutdoorSector", "min": [-60, -60, -10], "max": [60, 60, 40], "sideMaterial": "sky.mat",
      "topMaterial": "sky.mat", "groundMaterial": "sand.mat", "ambient": 0.6 },
    { "op": "buildRoad", "closed": true, "width": 2.6, "outdoorSector": 1,
      "knots": [[20, 0, 0], [16, 14, 1], { "at": [0, 20, 2], "bankDegrees": 8 }, [-18, 12, 1],
        { "at": [-20, -6, 0], "style": 1 }, { "at": [0, -14, 0], "style": 0 }],
      "styles": [
        { "floor": { "material": "road.mat", "size": [128, 128] }, "fitFloor": true, "curb": "curb.mat",
          "curbHeight": 0.12, "open": ["left", "right", "top"] },
        { "profile": "arch", "floor": "road.mat", "walls": "rock.mat", "ceiling": "rock.mat" }] }
  ]
}
```

A request with a wrong field or type is refused as `roadInvalid`, a road that cannot be built as `roadRefused` with the
reason and the place, such as a bend that is tighter than half the road's width. New rooms have no lights. Light and bake
them like any others.

### Swoops and races

Two operations place RED's own swoop and race scripts and wire them to the Things and to one another.

- `swoopAssistant {bikes}` makes parked bikes rideable. `bikes` are Things of the template `swp_classic`. Each gets its
  controller and two helpers with trigger numbers of its own, and the level gets the one `swp_fleet.cog` that all share.
- `raceAssistant {line, gates?, sprintGates?, plates?, grid?, waters?, waterSize?, goPost?, coursePost?, barriers?, laps?,
  sprintLaps?, reach?, names?, lights?}` adds the race. `line`, `gates`, `sprintGates`, `plates`, `grid` and `waters` are
  `+swrmark` markers, in lap order, each looking the way it is passed. The posts are any Things a player can use. A barrier is
  `{thing, standsOn}`: a Thing with two path frames that stands at the first on the courses named (`main`, `sprint`, `free`) and
  is out of the way at the second on the others. `schema raceAssistant` lists the limits and defaults, and
  [the template library](cog_templates.md) says what each place does.

Both report the new `cogs` and `warnings`, such as a race without gates. A malformed request is refused as `raceInvalid`.
The scripts and the templates come from the library: `cog-template-write swoop-player <project>` and
`cog-template-write swoop-race <project>` copy them, and `importTemplates` brings their rows into the level.

A track with two bikes, a grid, three gates, a boost plate and a starting post. The Things are numbered in the order of the
list, here from 0:

```json
{
  "schemaVersion": 1,
  "inputSha256": "<level hash>",
  "operations": [
    { "op": "buildRoad", "closed": true, "width": 2.6, "knots": [[-12, -8, 0], [12, -8, 0], [12, 8, 0], [-12, 8, 0]],
      "things": [
        { "template": "swp_classic", "name": "bike", "distance": 2, "side": -0.6, "above": 0.1 },
        { "template": "swp_classic", "name": "bike", "distance": 2, "side": 0.6, "above": 0.1 },
        { "template": "+swrmark", "name": "line", "distance": 8, "above": 0.1 },
        { "template": "+swrmark", "name": "gate", "distance": 24, "above": 0.1, "count": 3, "every": 16 },
        { "template": "+swrmark", "name": "place", "distance": 7, "side": -0.6, "above": 0.15 },
        { "template": "+swrmark", "name": "place", "distance": 7, "side": 0.6, "above": 0.15 },
        { "template": "+swrmark", "name": "plate", "distance": 40, "above": 0.05 },
        { "template": "console", "name": "go", "distance": 0, "side": -1, "above": 0.2, "turn": 180 }] },
    { "op": "swoopAssistant", "bikes": [0, 1] },
    { "op": "raceAssistant", "line": 2, "gates": [3, 4, 5], "grid": [6, 7], "plates": [8], "goPost": 9 }
  ]
}
```

### Check whether a level can be ridden

`ride-audit <level> [request.json|-]` (`sed_ride_audit`) checks a JK or MotS level against the rules of RED's swoop
scripts and reports what would stop a rider. It changes nothing.
[Building a track that swoops can ride](knowledge/levels/swoop_tracks.md) explains the rules.

Without a request it checks the level as a whole: openings that the swoop takes for walls, faces that let players fall
out, ground without its flags, windows without a way back, player starts and parked bikes. With a `route` it also rides
the lap in steps of 0.2 at riding height. `schema ride-audit` gives the exact request.

| Field | Meaning |
|---|---|
| `route` | Exactly one of `points` (`[x, y, z]` a little above the road), `things` (such as checkpoints) or `sectors`, in lap order, 1–4096 of them. `closed` (default `true`) returns to the first. Between far-apart places the ride takes the shortest way through openings |
| `vehicles` | Thing numbers of the parked bikes. Without it they are read from placed `swp_ride.cog` scripts |
| `vehicle` | Other sizes: `halfWidth`, `nose`, `tail`, `headroom`, `stepUp`, and `mountTolerance`, how much higher or lower than its rider a parked bike may be |
| `resourceRoots`, `gobs`, `templateSource` | Where the game's own Thing templates come from. `templateSource` is a path or `{path, sha256}`. Without them, riders and templates that the level itself does not describe are listed as unchecked |
| `maxExamples` | Places listed for each finding, 1–64, default 5 |

The result has `route.rideable`, `length`, `minWidth` and `minHeadroom`, and `findings`. Each finding carries a `code`, a
`severity`, a `count`, a `message` and `examples` with sector, surface or Thing numbers and a position. The count is of
different faces, Things or rooms, not of steps. `notChecked` says in plain words what the check left out.

| Severity | Codes |
|---|---|
| `error`: riding fails, or the game can crash | `startOutside`, `riderCannotMount`, `vehicleMissing`, `vehicleOutside`, `faceWithoutCollision`, `windowLetsPlayersOut`, `routePointOutside`, `noWay`, `noGround`, `openingClosed`, `openingUnderwater`, `ledge`, `wallInTheWay`, `groundTooSteep`, `lowCeiling`, `tooNarrow`; on the route also `openingMarkedSolid`, and `floorNotMarked` uphill |
| `warning`: probably not meant | `openingMarkedSolid`, `floorNotMarked`, `bigDrop`, `jump`, `thingInTheWay`, `vehicleOffGround`, `vehicleNotLevel`, `vehicleInWall`, `vehicleOutOfReach`, `templateMissing` |
| `advisory`: worth a look | `oneWayOpening`, `tooManyRooms` |

A rideable route is not a finished race. Lap scripts, speeds, jumps, other riders and the collision faces of models on
the road still need a test in the game.

### MotS to Jedi Knight lighting and tinted promotion (`0.11.0`)

Version 0.11.0 has **132 patch operations, 130 CLI commands, and 128 named MCP tools** (`100%` CLI↔MCP parity):

- `mots-jk-light` (`sed_mots_jk_light`) and `model-arch-bake` (`sed_model_arch_bake`) reduce MotS four-channel surface
  light and ARCHLIGHTING records to Jedi Knight scalars. Each plans without an output and publishes create-only with
  the planned hash. See [MotS to Jedi Knight lighting](mots_jk_lighting.md).
- `mat-convert-16bit` (`sed_mat_convert_16bit`) takes an optional `tint` `[r, g, b]` in `[0, 1]` and reports
  `fullbrightTexelShare`; the colour key follows the texture's own flag. See
  [Promoting an indexed MAT](material_authoring.md#promoting-an-indexed-mat-to-16-bit-with-an-optional-tint).

### Lumen, Goblin/Holocron, GeoSith, and community CLI/MCP packs (`0.10.0`)

`red-agent` and `red-mcp` now expose **132 patch operations, 128 CLI commands, and 126 named MCP tools** (`100%`
CLI↔MCP parity; run `red-agent schema commands` or `red-agent schema <op>` for exact parameters):

- **Lumen Stage AA & Craft Critic:** `buildArchitecturalRelief`, `carveWallFixture`, `mirrorFloor`,
  `export-sectors-model` (`sed_export_sectors_model`), `model-clip-sectors` (`sed_model_clip_sectors`), world-space BVH
  3DO vertex AO/bounce in `model-lighting-apply` (`sed_model_lighting_apply`), `snapshot` `uvDiagnostic: "asymmetric-f"`,
  and the 23-metric `craft-audit` (`sed_craft_audit`). See [Lumen-grade workflow](lumen_grade_workflow.md).
- **Goblin 1.0 & Holocron `0.2.1-dev179`:** `split-oversized-faces` (`sed_split_oversized_faces`), `carve-polygon`
  (`sed_carve_polygon`), `hollow-block` (`sed_hollow_block`), `uv-align-edge` (`sed_uv_align_edge`), `light-loss-cuts`
  (`sed_light_loss_cuts`), `cog-wiring-graph` (`sed_cog_wiring_graph`), `template-provenance`
  (`sed_template_provenance`), `mat-convert-16bit` (`sed_mat_convert_16bit`), and `export-floorplan`
  (`sed_export_floorplan`).
- **GeoSith standalone workflows:** `spline-corridor` (`sed_spline_corridor`), `bevel` (`sed_bevel`), `cleave-beam`
  (`sed_cleave_beam`), `cut-sector-stairs` (`sed_cut_sector_stairs`), `water-fill` (`sed_water_fill`),
  `model-topology-op` (`sed_model_topology_op`), `simplify-wall-patches` (`sed_simplify_wall_patches`), `thing-resize`
  (`sed_thing_resize`), `surface-stamp-decal` (`sed_surface_stamp_decal`), `terrain-bake-atlas`
  (`sed_terrain_bake_atlas`), `destructible-wall` / `slash-grate` / `conveyor` / `wind-tunnel` / `hazard-sector` /
  `teleporter`, and `preset-capture` / `preset-mount` (`sed_preset_capture` / `sed_preset_mount`).
- **Community & AI-log workflows:** `surface-shell-op` (`sed_surface_shell_op`), `uv-stitch-chain`
  (`sed_uv_stitch_chain`), `uv-transfer-congruent` (`sed_uv_transfer_congruent`), `model-uv-project`
  (`sed_model_uv_project`), `scatter-things` (`sed_scatter_things`), `thing-align-surface` (`sed_thing_align_surface`),
  `array-sectors` (`sed_array_sectors`), `parity-sector-op` (`sed_parity_sector_op`), `merge-static-things`
  (`sed_merge_static_things`), `audit-runtime-headroom` (`sed_audit_runtime_headroom`), `prepare-dynamic-rgb`
  (`sed_prepare_dynamic_rgb`), `compile-lighting-states` (`sed_compile_lighting_states`), `mission-script-assistant`
  (`sed_mission_script_assistant`), `retail-portal-hygiene` (`sed_retail_portal_hygiene`), `model-articulation-op`
  (`sed_model_articulation_op`), `sky-panorama-op` (`sed_sky_panorama_op`), `gameplay-sight-jump`
  (`sed_gameplay_sight_jump`), `par-audio-op` (`sed_par_audio_op`), `level-structural-diff`
  (`sed_level_structural_diff`), and `export-level-glb` (`sed_export_level_glb`). Full command-by-command mapping is
  listed in [Agent parity](agent_parity.md).
