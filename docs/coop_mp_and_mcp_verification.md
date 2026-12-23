# Online SP Co-op Audit, 32-Player MP Flow, and OpenJKDF2 MCP 1.3.0 Verification

RED provides three portable, read-only audits/planners in `sed_core` (exposed through `red-agent`, `red-mcp`,
`tools/engine-capture/openjkdf2_mcp_bridge.py`, and **Tools > Engine Capture…**), plus one safe opt-in patch operation
(`repairCoopReadiness`) for preparing Jedi Knight and Mysteries of the Sith levels for **OpenJKDF2-MotS-Fixes** Online
SP Co-op, **JKWeb** 32-player lobbies, and automated OpenJKDF2 MCP 1.3.0 visual verification.

All checks are deterministic, Qt-free in `src/core`, and static/structural unless paired with an actual engine run via
the OpenJKDF2 MCP bridge. Static audits never certify live gameplay acceptance on their own.

## 1. Engine-Exact Online SP Co-op Audit (`coop-audit` / `sed_coop_audit`)

`auditCoopReadiness` (`src/core/include/sed/level/coop_audit.hpp`) reproduces the exact rules from OpenJKDF2-MotS-Fixes
`src/Gameplay/jkCoop.c` and `src/World/sithThing.c`:

- **Episode & `"JKCP"` Thing-Flag Sync Hygiene**:
  - Verifies `episode.jk` declares `TYPE 1` (`JK_EPISODE_SINGLEPLAYER`), which is required for a campaign to appear in
    the OpenJKDF2 Co-op Host UI.
  - Audits static Thing `thingflags` (`TF_NOEASY = 0x1000`, `TF_NOMEDIUM = 0x2000`, `TF_NOHARD = 0x4000`,
    `TF_NOMULTI = 0x8000`, `TF_DISABLED = 0x80000`), flagging Things filtered on all three difficulties, difficulty-gated
    starts/quest pickups/bosses that rely on pre-load `"JKCP"` difficulty sync, and `SITH_TF_DISABLED` dev starts.
- **`sithThing_AddSharedStarts` 32-Player Ring Simulation**:
  - Selects Start 0 as the first non-`SITH_TF_DISABLED` `walkplayer`, tracks relocated disabled/dev starts, and
    simulates slots `1..31` on the exact three-ring (`0.14u`, `0.26u`, `0.38u`) 8-heading grid inside Start 0's sector.
  - Reports collapsed slots and flags `< 0.30u` walkable ledge/wall clearance around Start 0 (`coopLowLedgeClearance`).
- **`jkCoop_FindSafeRespawnSpot` Geometry Probes**:
  - Evaluates every active player start, `SITH_AF_BOSS` (`0x200`) arena anchor, quest pickup (`bins 43..56`), door
    threshold, and elevator frame landing using the exact **8-point `0.22u` ring** (`(±0.22, 0)`, `(0, ±0.22)`,
    `(±0.16, ±0.16)`), horizontal wall/door ray sweep, actor occupancy check, non-`SITH_SECTOR_FALLDEATH` (`0x40`) check,
    and **`0.20u` downward floor ray** (skipped when the candidate sector carries `SECF_Underwater = 0x2`).
- **Auto-Checkpoints, Boss HP Scaling & MotS Weapon-Bin Collision**:
  - Computes exact co-op scaled HP tables for 2, 4, 8, and 16 players (`+50%` per extra player for `SITH_AF_BOSS`, `+20%`
    per extra player for normal hostiles).
  - Scans quest pickups (`bins 43..56`) and COG writes (`SetGoalFlags`, `SetInv`, `ChangeInv`, `SetInvAvailable`) to
    goal bins `100..149` (`GOAL_COMPLETE = 0x2`), **explicitly flagging MotS weapon-bin collisions in `120..140`**
    (`SITHBIN_MOTS_NONE..SITHBIN_MOTS_CARBO_GUN`), which `jkCoop_IsSharedQuestBin` excludes from co-op goal sync in MotS.
- **Co-op Stranding Softlocks & Friendly-Kill Penalties**:
  - Detects one-way door COGs with a single trigger/switch binding, elevators with fewer than two call-switch triggers,
    deep non-underwater lethal pits (`fallDamage >= 100` via Sith fall-speed physics) missing `SITH_SECTOR_FALLDEATH`
    (`0x40`), and friendly/neutral actors (`alignment > 0` or `SITH_AF_NOTARGET = 0x100000`) placed in combat proximity
    to hostile actors (`-1` co-op scoreboard kill penalty).

### Opt-in Safe Auto-Repair (`repairCoopReadiness`)

Available as a reviewed patch operation in `red-agent plan` / `apply` and `red-mcp` `sed_plan` / `sed_apply`:

```json
{
  "schemaVersion": 1,
  "operations": [
    {
      "op": "repairCoopReadiness",
      "tagLethalPits": true,
      "widenStart0Clearance": true,
      "minWalkableLedgeClearance": 0.30,
      "lethalFallDamageThreshold": 100.0
    }
  ]
}
```

- Tags verified non-underwater lethal deep pits that lack a walk-out exit with `SITH_SECTOR_FALLDEATH (0x40)`.
- Nudges a cramped Start 0 (`< 0.30u` wall/ledge clearance) strictly inside its existing sector to the interior point
  that maximizes walkable clearance and 8-point safe-respawn ring coverage. Never crosses portals and is idempotent.

## 2. JKWeb 32-Player MP Flow & Spawn-Kill LOS Matrix (`mp-flow-audit` / `sed_mp_flow_audit`)

`auditMpFlow` (`src/core/include/sed/level/mp_flow_audit.hpp`) audits multiplayer arenas for 16–32 player JKWeb and
OpenJKDF2 lobbies:

- **Distinct `walkplayer` Starts & Separation**: warns when fewer than 8 distinct active starts exist (ring clustering
  under `sithThing_AddSharedStarts` in 16–32p lobbies) or when pairwise separation falls below `minSpawnSeparation`
  (default `0.50u`).
- **Exact N×N Spawn-to-Spawn Raycast LOS Matrix**: traces symmetric portal-traversing 3D rays between spawn eye heights
  (`z + 0.157`), respecting opaque adjoin walls, and lists direct spawn-kill sightlines ordered by shortest distance.
- **Portal-Hop Connectivity Matrix**: computes N×N shortest passable portal-hop counts (`SAF_Move` without
  `SAF_NoPlayerMove`), connected components, isolated spawns (`mpIsolatedSpawn`), and dead-end spawn sectors.
- **Pickup Reachability, Spatial Parity & CTF Symmetry**: classifies weapon, health, shield, ammo, and powerup pickups,
  flags unreachable items (`mpUnreachablePickup`) and spatial disparity across spawns (`mpPickupParityImbalance`), and
  computes Red/Blue flag route hop and distance symmetry when CTF team flags/starts are present (`mpCtfRouteAsymmetry`).
- **Episode `HOST_TYPES` & `misc/cogstrings.uni`**: verifies `episode.jk TYPE` matches JKWeb `HOST_TYPES` (`2|4|8` for
  JKDF2; `2|4|8|0x10` for MotS) and checks that level-name entries exist in `misc/cogstrings.uni`.

## 3. OpenJKDF2 MCP 1.3.0 Verification Plans & Stdio Bridge

`buildOpenJkdf2VerifyPlan` (`src/core/include/sed/level/openjkdf2_verify.hpp`) and `openjkdf2-verify-plan`
(`sed_openjkdf2_verify_plan`) generate deterministic verification manifests directly from a RED level:

- Auto-selects 1..16 camera shots in priority order: active `walkplayer` spawns, caller-supplied `SavedViewpoint`s,
  heaviest `renderBudget` viewpoints, and largest lit chambers — emitting both structured shot JSON and exact
  `sed-engine-capture-v1` text manifests.
- Builds paired `--gfx-preset` plans across `classic`, `modern`, `ultra`, and `pathtrace`, carrying optional staged
  `episodeFiles`, `startupDir`, `fogJsonPath`, and `jkgmDir` paths alongside `capture_view`, `render_probe`, and
  `network_graphics_run` flags.
- Includes a portable C++ receipt grader (`parseCaptureSidecarJson`, `parseRenderProbeJkgmUploads`,
  `gradeOpenJkdf2VerifyReceipt`) verifying non-black `meanLuma8`, `allBlack`, 64-hex SHA-256 integrity,
  `RENDERPROBE_JKGM_UPLOAD` counts, and paired preset comparisons.

### Live Python Stdio Bridge (`tools/engine-capture/openjkdf2_mcp_bridge.py`)

`openjkdf2_mcp_bridge.py` is a stdlib-only Python 3.11+ JSON-RPC 2.0 stdio client that runs a RED verification plan
against OpenJKDF2's `tools/openjkdf2-mcp/server.py`:

```sh
red-agent openjkdf2-verify-plan level.sed plan-request.json > verify-plan.json
python3 -B tools/engine-capture/openjkdf2_mcp_bridge.py verify-plan.json \
  --server /path/to/openjkdf2-mcp/server.py \
  --binary /path/to/openjkdf2 \
  --jk-root /path/to/jk \
  --output-dir /tmp/red-verify-out \
  --receipt /tmp/red-verify-receipt.json
```

The bridge calls `engine_doctor`, `capture_view`, optional `render_probe`, and optional `network_graphics_run` across
every requested preset (passing `gfx_preset` directly when supported by the MCP server's tool schema, or setting
`OPENJKDF2_GFX_PRESET` per preset session), computes exact Rec.709 `meanLuma8`, `allBlack`, and PNG SHA-256 digests,
and writes a `red-openjkdf2-verify-receipt-v1` JSON receipt.

### Editor Entry Point (**Tools > Engine Capture…**)

The **Engine Capture** dialog exposes a **Graphics preset (`--gfx-preset`)** selector (`classic`, `modern`, `ultra`,
`pathtrace`) and **Export MCP 1.3.0 shot pack…** to export a create-only OpenJKDF2 MCP verification plan JSON directly
from the dialog's camera pose and staged inputs without altering the legacy `invoke_engine_capture.py` request contract.
