# Target Engine Profiles, Budget Profiling, and JKWeb/JKZone Bundling

RED checks JK and MotS levels against four engine profiles. Retail limits are the default.
Choose [OpenJedaii](https://github.com/CodaLilitari/OpenJedaii) for the desktop fork or
JKWeb / JKZone for the browser. The new OpenJedaii name also covers work on other games.
The profile below describes its JK and MotS budgets only. It does not set limits for
DroidWorks missions or the separate Indy runtime.

## Authoritative Engine Profile Table

The profile IDs in the table are stable. Use `openjedaii`, `openjkdf2` or `mots-fixes` for the
desktop profile. Existing JSON consumers still receive `openjkdf2-mots-fixes`. Retail selectors
include `retail`, `jk`, `jkdf2` and `mots`.

| Limit / Capability | `retail-jk` | `retail-mots` | `openjkdf2-mots-fixes` | `jkweb` |
| --- | ---: | ---: | ---: | ---: |
| **Vertices / surface (HARD CAP)** | 24 | 24 | **24** | **24** |
| **3DO verts / UVs / faces / geosets per mesh (HARD CAP)** | 512 / 768 / 512 / 4 | 512 / 768 / 512 / 4 | **512 / 768 / 512 / 4** | **512 / 768 / 512 / 4** |
| **MAT cels / resident mips (HARD CAP)** | 16 / 4 | 16 / 4 | **16 / 4** | **16 / 4** |
| **KEY markers / puppet nodes (HARD CAP)** | 8 / 64 | 8 / 64 | **8 / 64** | **8 / 64** |
| World Things (`SITH_MAX_THINGS`) | 641 (639 header slots) | 641 (639 header slots) | **32,000** | **32,000** |
| Visible sectors / pass-2 / alpha faces | 128 / 160 / 32 | 128 / 160 / 32 | **1,024 / 1,280 / 1,024** | **1,024 / 1,280 / 1,024** |
| Batch tris / flush (`RDCACHE_MAX_TRIS`) | 1,024 | 1,024 | **8,192** | **8,192** |
| GPU texture cache slots (`STD3D_MAX_TEXTURES`) | 512 | 512 | **4,096** | **4,096** |
| Per-world resource IDs | 2,048 | 2,048 | **32,767** | **32,767** |
| COG symbols / links | 512 / 512 | 1,024 / 512 | **2,048 / 2,048** | **2,048 / 2,048** |
| Camera ZFar | 64.0 | 64.0 | **128.0** | **128.0** |
| Texture units per side of a MAT over 256 px | one per pixel (software renderer) | one per pixel (software renderer) | **at most 256** (one per pixel in software) | **at most 256** |
| Active playing sounds | 32 | 32 | **256** | **256** (WebAudio; no music) |
| JKDF2 4-channel RGB + `ARCHLIGHTING` | No | MotS native | **Yes** | **Yes** |
| `misc/fog.json` Level Fog & `jkgm/` PBR | No | No | **Yes** | **No** |
| Online SP Co-op (`jkCoop`) | No | No | **Yes** | **No** |
| WASM RAM / P2P / IndexedDB caps | No | No | No | **Yes** (1 GiB map/mod, 2 GiB IDB, 50k files) |

Retail defaults remain unchanged whenever `engineProfile` is omitted across `craft-audit`, `audit-runtime-headroom`,
`package-plan` / `package-apply`, `sky-panorama-op`, `query renderBudget`, `snapshot`, `overview`, `export-level-glb`,
and **Tools > Archive and Package Authoring**. In `snapshot`, `overview` and `export-level-glb` the profile only sets
the size of MATs over 256 pixels in JK and MotS levels. DroidWorks levels accept it there and keep one unit per pixel,
because OpenJedaii draws them in software by default. Its enhanced mode for DroidWorks is not a profile of its own. Set
`droidWorksEnhanced` to see it, as in [Original and enhanced graphics](droidworks.md#original-and-enhanced-graphics).

## Engine Budget Profiler & 2D Heatmap (`engine-budget-audit` / `sed_engine_budget_audit`)

```text
red-agent engine-budget-audit level.jkl budget.json [heatmap.png]
```

What it measures:

1. **Exact `STD3D_MAX_TEXTURES = 4096` Texture Slot Accounting**: Scans every MAT referenced by world surfaces, level
   material tables, placed/template 3DO models, sprites, and typed COGs. Each texture MAT consumes
   `sum_over_cels(min(4, mipCount))` resident GPU texture cache slots (color MATs consume `0`). Exceeding `4,096`
   (or `512` on retail) emits an error (`gpu_texture_slots_exceed_cap`) because overflow silently drops GL texture
   uploads.
2. **Oversized MAT Mip Guard (`>256px`)**: Flags any texture MAT larger than `256px` storing `>1` mip level
   (`oversized_mat_extra_mips`) so authors keep oversized MATs at `1` mip with a `256`-unit UV domain
   (`std3D_GetValidDimension`).
3. **WebGL2 / WASM VRAM & RAM Estimation**: On `jkweb`, models the `2×` CPU expansion of 16-bit RGB565/ARGB1555 MATs
   to `GL_RGBA8` (`std3D_TexImage16bppAsRGBA8`), MRT SSAO/bloom framebuffers, `200 MiB` WASM initial memory, MEMFS
   resident assets, and `2×` JS double-buffered SHA-256 verification memory against the 32-bit tab ceiling.
4. **Worst-Case Frame Pressure & 2D Heatmap PNG**: Traces portal visibility across sector viewpoints to measure
   visible sectors, alpha faces, world triangles (`8,192`-tri flush splits), and unique MAT switches, and optionally
   renders a deterministic top-down thermal heatmap PNG (teal → emerald → amber → orange → crimson, with magenta
   over-limit borders and a crosshair on the hottest viewpoint).

## JKWeb/JKZone Episode & `-path` Mod Bundler (`jkweb-bundle` / `sed_jkweb_bundle`)

```text
red-agent jkweb-bundle level.jkl bundle.json [new-episode.gob]
red-agent jkweb-bundle mod-bundle.json [new-mod.gob]
```

Enforces every `maps.js`, `mods.js`, and `library.js` constraint:

- **Reserved Retail Episode Names**: Rejects all 10 retail basenames never transferred over `JKMT`:
  `jk1`, `jk1ctf`, `jk1mp`, `jk1demo`, `jk1mpdem`, `jk1mpdemo`, `jkm`, `jkm_kfy`, `jkm_mp`, `jkm_saber`.
- **Episode Basename Rules**: Enforces `1..31` ASCII filename characters, no leading `.`, no `..`, and no Windows-illegal
  or control characters.
- **`episode.jk TYPE` & `misc/cogstrings.uni`**: Validates `TYPE` against `HOST_TYPES` (`2|4|8` for JK1, `2|4|8|16` for
  MotS; `TYPE 1` warns about JKWeb's Experimental Co-op toggle unless `requireHostableMultiplayer` is set, and is cleanly
  accepted for `openjkdf2-mots-fixes` Online Co-op). Verifies level display names in `misc/cogstrings.uni` and can
  auto-generate a minimal table when `autoGenerateCogStrings: true`.
- **`-path` Mod Pack Admission**: Enforces `MOD_RESOURCE_DIRS` (`3do`, `mat`, `cog`, `misc`, `sound`, `ui`, `jkl`,
  `ai`, `voice`, `cmp`, `key`, `snd`, `pup`; plus `jkgm` on `openjkdf2-mots-fixes`), rejects all excluded extensions
  (`.exe`, `.dll`, `.ico`, `.ini`, `.txt`, `.url`, `.pdf`, `.htm`, `.html`, `.zip`, `.rar`, `.7z`, `.bak`, `.tmp`),
  `thumbs.db`, `desktop.ini`, `__macosx`, and dotfiles, checks `MAX_PATH = 127`, `MAX_DEPTH = 8`, `MAX_MOD_FILES = 50,000`,
  file-vs-directory prefix collisions, `1 GiB` map/mod limits, and the `2 GiB` IndexedDB cap.
- **Target-Aware `misc/fog.json` & `jkgm/` Handling**: Includes `misc/fog.json` and `jkgm/` cleanly for
  `openjkdf2-mots-fixes`; on `jkweb` (and retail), either warns (`UnsupportedAssetForTargetProfile`) or strips them into
  `strippedEntries` when `stripUnsupported: true`.
- **Writable `models.dat` / `sabers.dat` & Multi-Mod Merge**: `sed::assets::saveToModelsDatText`,
  `sed::assets::SabersDatFile` (3-field `BM`, `sideMat`, `tipMat` matching `jkGUIBuildMulti.c`), and
  `mergeModelsDatFiles` / `mergeSabersDatFiles` deterministically deduplicate across mod layers while keeping optional
  local graphics packs (`jke.gob`, `jkr.gob`, `jk hd models.gob`) outside the mod fingerprint.
- **Wire Transfer & Spectator Fingerprint**: Estimates `1 MiB` deflate block wire size, direct P2P WebRTC (`~2 MB/s`) and
  relay transfer times, and deterministic SHA-256 fingerprints for spectator/lobby lookup.

## Scope & Evidence Boundaries

Profile checks, budget estimates, heatmaps, and bundle receipts are deterministic static checks over captured files.
`runtimeClosureVerified` always remains `false`; target-game playtesting and engine capture remain separate acceptance
gates.
