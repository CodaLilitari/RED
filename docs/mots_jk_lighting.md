# MotS to Jedi Knight lighting

## Scope

A Mysteries of the Sith world stores light in two places that Jedi Knight cannot read as authored:

- Each `World surfaces` corner carries four interleaved values, white then red, green and blue (`W R G B`).
  Jedi Knight stores one scalar per corner.
- Placed level-geometry Things can address an `ARCHLIGHTING` record: per-mesh, per-vertex `W R G B` light meant to
  replace the model's own vertex light. The original MotS never shows it, though engines such as the
  OpenJKDF2-MotS-Fixes fork do; see [Which engines show ARCH light](lighting.md#which-engines-show-arch-light).
  Retail Jedi Knight has no ARCHLIGHTING.

These tools reduce both to Jedi Knight's single scalar. They are conversion aids: they keep every byte they do not
own, and they do not relight anything. Compiled levels carry no editor light sources, so a true rebake is not
possible; this reduction is what remains.

The reverse-bridge recipes in World Between Worlds use the same reduction and are cross-checked against these
commands. Neither tool establishes runtime acceptance.

## Choosing a scalar

| Profile | Value | What it reproduces |
|---|---|---|
| `mono` | The `W` sample, unchanged and unclamped | MotS's own white channel: the unaccelerated MotS renderer, and the JK-mode engines when they load MotS rows |
| `luma` | `0.299 R + 0.587 G + 0.114 B` after clamping each to `[0,1]` | The brightness of the accelerated MotS look, without its colour |
| `peak` | `max(R, G, B)` after clamping | The brightest channel of the accelerated look |

MotS authored `W` and `RGB` independently, so they can disagree by a wide margin. Matched in-engine
captures of converted MotS multiplayer worlds against the original accelerated MotS view show the trade-off:

- `luma` reproduces the original's luminance almost exactly, but a room lit by saturated light (deep blue, say)
  becomes nearly black once the colour is removed, because the eye reads saturated colour as brighter than its
  luminance.
- `peak` follows how bright the coloured light looks, so saturated rooms stay readable; it is slightly brighter than
  `luma` where the light is close to neutral.
- `mono` is what MotS's software renderer, and the JK-mode engines loading MotS rows, show. It can be much brighter or
  much darker than the accelerated look.

There is no command default; choose explicitly. The World Between Worlds reverse-bridge recipes use `peak`.
Compare a profile in the target engine before using it for a whole episode.

`mono` keeps the original token text. `luma` and `peak` write the shortest decimal that round-trips the float.

## World surfaces: `mots-jk-light`

```sh
red-agent mots-jk-light world.jkl mono
red-agent mots-jk-light world.jkl mono OUTPUT_SHA256_FROM_PLAN world_jk.jkl
```

The first form plans and writes nothing. The second publishes a new file only if its bytes have the planned hash.
An existing output is never replaced.

Only the declared `World surfaces` rows change. In each row the prefix (index through the last vertex/UV pair), the
whitespace before each corner's white sample, any trailing comment and the line ending are retained; the red, green
and blue samples and their separators are removed. Surface normals, Things, templates, the `ARCHLIGHTING` section
and every other byte are unchanged. Removing or keeping those is the caller's decision.

The command refuses scalar rows (a JK world, or one already reduced), malformed or nonsequential rows, malformed
vertex/UV pairs, non-numeric samples, a missing or duplicated surface table, and a truncated one. Input is limited
to 64 MiB.

The report includes `surfaces`, `corners` and `cornersDifferingFromMono`, which counts corners whose chosen value is
not the white sample. It is always zero for `mono`.

## ARCH records into a model: `model-arch-bake`

```sh
red-agent model-arch-bake world.jkl 42 door.3do mono
red-agent model-arch-bake world.jkl 42 door.3do mono OUTPUT_SHA256_FROM_PLAN door_lit.3do
```

`42` is the zero-based row of the world's `World things` table. The level is read with RED's JKL loader, which
binds the Thing's positional ARCH index and the parsed records independently of any converter. The input model's
file name must be the Thing's effective `model3d`; other placements have their own records, so the new model belongs
to this placement alone.

Admission is the engines' own rule for applying a record:

- the model is classic 3DO 2.1 with one to four LODs;
- mesh `j` of every LOD reads record mesh `j`, so no LOD may have more meshes than the record;
- a record mesh may hold more vertices than the model mesh (a lower LOD uses a vertex prefix), never fewer.

The chosen scalar is written to every vertex of every LOD, unclamped, through the same strict scanner as
[model lighting](model_lighting.md#preservation): only lighting tokens change, and comments, unknown sections,
hierarchy and geometry keep their bytes. A record the engines would not apply is refused rather than adapted.

Classic scalar vertex intensity is additive base light in Jedi Knight. The OpenJKDF2 JK-mode path for a
level-geometry Thing substitutes the record's white channel for the model's vertex light, so a `mono` bake stores the
same values. Sector ambient, extra light, dynamic light and face light modes still apply at runtime.

| Exit | Meaning |
|---|---|
| 0 | Plan, or new-file publication |
| 2 | Invalid profile, row, hash, path extension or argument count (`motsJkInvalidRequest`) |
| 3 | The level cannot be read (`motsJkLevelUnreadable`) |
| 4 | Output differs from the planned hash (`motsJkPlanMismatch`) |
| 5 | Refusal: not MotS, no such Thing, no record, model mismatch, inadmissible record or rows, occupied output |

Refusal codes are `motsJkLightRefused`, `motsArchNotMots`, `motsArchThingMissing`, `motsArchRecordMissing`,
`motsArchModelMismatch` and `motsArchBakeRefused`.

## Colour

A scalar keeps how bright a coloured room is, not its colour. Where a surface's corners share one light colour, a
16-bit copy of its texture multiplied by that light's chroma (colour divided by its brightest channel) and lit by
`peak` draws what accelerated MotS drew. `mat-convert-16bit` makes such a copy with its `tint` request, and reports
the texture's fullbright share; see [promoting an indexed MAT](material_authoring.md#promoting-an-indexed-mat-to-16-bit-with-an-optional-tint).

The chroma has to include the light the renderer adds to a corner. World Between Worlds' MotS to Jedi Knight recipes
compute it from each corner's red, green and blue plus the surface's and its sector's extra light, clamped, average it
over the surface, and keep a texture indexed when a 16-bit copy would change how it looks: lamps and panels whose
texels are mostly fullbright colormap entries, grey-lit surfaces, sky, and light modes that do not read corner light.
Every tinted copy those recipes write equals `mat-convert-16bit` with the same tint, byte for byte (841 copies across
the sixteen retail MotS multiplayer maps). Baked models keep their materials: in captures of the original worlds
(OpenJKDF2's MotS mode, accelerated colour) a catwalk under a blue ARCH record shows grey, and tinting it moved the
conversion away from the original.

## Core API

[`mots_jk_lighting.hpp`](../src/core/include/sed/level/mots_jk_lighting.hpp) exposes `motsJkScalar`,
`reduceMotsSurfaceLightingForJk` and `bakeMotsArchRecordIntoModel`. The model bake calls
`sed::assets::bakeModelArchLight` in [`model_lighting.hpp`](../src/core/include/sed/assets/model_lighting.hpp), which
writes caller-supplied per-slot scalars. All operate on immutable bytes without Qt or filesystem access and throw on
refusal without a partial result.

## Verification boundary

`sed_mots_jk_lighting_tests` covers the profiles, text preservation with LF and CRLF, refusal of scalar, truncated
and malformed rows, every-LOD and vertex-prefix admission, and the refusals for short records, five LODs, 3DO 2.3 and
non-finite samples. `sed_agent_mots_jk_light` covers plan, stale-hash, publication, rerun and model-mismatch refusals on
a synthetic level derived from RED's own MotS export vector. All fixtures are synthetic.

Both commands have MCP tools: `sed_mots_jk_light` and `sed_model_arch_bake` take the same arguments, plan without an
`output`, and publish create-only with `output` and the planned `expectedOutputSha256`. `sed_agent_mcp_parity` checks
that the MCP plans equal the CLI plans. There is no editor dialog yet. Engine screenshots, multiplayer behaviour and
retail `JK.EXE` acceptance of converted worlds are separate checks and are not implied by these tests.
