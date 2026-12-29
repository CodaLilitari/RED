# Editing a DroidWorks mission

Use the DroidWorks project type for a new room or open a copy of a mission from `dwCD.gob`.
Keep the original GOB and the extracted JKL. A mission, its shared `static.jkl` resource bank,
and a RED project serve different purposes.

## First edit

1. Point the DroidWorks resource settings at your own game files. Check the mission palette
   and models before relying on a textured preview.
2. Open a mission JKL. In Level Settings check **DroidWorks**, VERSION 1 and the existing
   material and sound allowances. The suffix alone cannot distinguish a JK map.
3. Change a single field such as gravity. Save a native `.sed` project under a new name.
4. Close it and open that project. Export a separate `.jkl` and open the result afresh.
   Keep the native project for later edits. Exporting a level does not update the game archive.

The native project contains a copy of the imported JKL, including comments. Treat it as private
if the source is private. Older builds can drop that copy when resaving. A project saved without it
cannot recover original ordering from names alone. Start again from the original JKL in that case.

## Review with an agent

These commands use an extracted mission and new destination paths. For an already populated
GUI project with workspace or undo state, edit in RED. A changed headless transaction refuses
to drop a workspace or carry stale undo history forward.

```powershell
red-agent inspect mission.jkl
red-agent convert mission.jkl working.sed
'{"schemaVersion":1,"operations":[{"op":"setGravity","value":5.25}]}' | Set-Content -Encoding ascii gravity.json
$plan = red-agent plan working.sed gravity.json | ConvertFrom-Json
$plan.semanticPreview.persisted
```

Confirm that the only intended change is `/header/gravity`, then use the hash from that plan.

```powershell
red-agent apply working.sed gravity.json edited.sed $plan.outputSha256
red-agent convert edited.sed edited.jkl
red-agent inspect edited.jkl
```

The same operations are available through RED's [MCP interface](agent_workflow.md). For individual
MATs, CMPs and part paint, use [Coda Prism](prism.md#for-agents). A material review copy carries
no mission edits.

## Rooms and player starts

Use `red-agent new room.jkl droidworks` for a standalone room. It starts with a walkplayer in
slot 0. Inspect Thing indices before editing an existing mission. A new room needs floor and wall
materials, lighting and a route into the mission. Use
[the geometry and material operations](agent_design.md#geometry-material-uv-and-vertex-light)
to build it. DroidWorks uses texel coordinates and mono vertex light. For example,
`{"op":"fitSurfaceTexture","sector":0,"surface":0,"width":64,"height":128}` fits a 64 by 128
texture to a face. Use the dimensions of the actual MAT.

To move an existing start, supply its Thing index, destination sector and a position strictly
inside that sector with `setThingPosition`. Check collisions, the spawn height, scripted paths and
the direction of view. Watch for `missionNoPortalRoute` in `missionPlacement` if the new room
has no route from the original position.

If the editor cannot determine whether adding a room would give a script parameter a new target,
attach the corresponding GOB as a hash-checked `resourceArchives` entry. For Deployment this lets
RED read the declaration of the floor reference in `dx_deployment.cog`. A real reference that
would acquire a new target still blocks the edit.

## Resource lookup

RED searches the usual project folders, then also recognizes the game's `mission` and `parts`
trees. Material lookup includes `mission/mat`, `mission/3do/mat` and `parts/mat`. The catalog
also covers mission scripts, AI, sprites, puppets, sound classes, sounds, voice and keyframes,
plus part sounds and the model and animation folders for both libraries. The game's CMPs live
in `misc`. Check the source in the [picker](prism.md#droidworks-parts-and-indy-fonts) before
reviewing a part with a name shared by another resource.

## Original and enhanced graphics

The original game draws its missions in software. OpenJedaii does the same by default, and RED's views, snapshots and
scene exports show the picture sizes of that renderer.

OpenJedaii also has an enhanced mode that draws the missions with OpenGL and can add filtering, anti-aliasing and image
effects. The original game has nothing like it, so check a mission in software too. In OpenJedaii tick **OpenGL
graphics** in the game's setup screen, or start one run with `--gfx-preset=modern`. The droid workshop always draws in
software. OpenJedaii's [DroidWorks graphics](https://github.com/CodaLilitari/OpenJedaii/blob/main/docs/MODERN_GRAPHICS.md#droidworks)
lists what the mode covers.

One thing differs for a mission author. In the enhanced mode a MAT covers at most 256 texture units along each side and
then repeats. None of the game's own MATs is larger. Keep yours at 256 pixels or less, and a wall shows the same picture
in both modes. For a larger MAT:

- **In the editor** enable **View > Render Mode > DroidWorks in OpenJedaii's Enhanced Mode** to see the enhanced size.
  The `.glb` scene export follows the view. The level does not change.
- **In `snapshot`, `overview` and `export-level-glb`** set `"droidWorksEnhanced": true`. The receipts of the first two
  list MATs over 256 pixels in either mode.

Both texture bakes write for the original size. Give them at most 256 pixels per side for a mission that should look
right in both modes.

## What survives

- The game reader expects 34 rows of 32 bytes before the header. RED keeps a complete imported
  notice, including embedded `#` characters. New rooms and older short exports get a full text
  block. Re-export older levels before playing them. A reader that consumes part of the header
  can start a mission with zero gravity.
- Authored sound rows retain their order and repetitions. The MAT prefix keeps its indices and
  per-slot scale pair, including non-unit scales. AI classes, models, sprites, keyframes, puppets,
  sound classes and scripts retain unreferenced entries. New dependencies follow the original rows.
  The writer includes the retained rows in its capacity report. Mounting the game keeps omitted
  trailing COG arguments implicit. A sound already named by a script argument can be absent from
  the preload table. RED preserves that choice. New script sounds and newly added classes still
  contribute dependencies. Changing a dependency inside an already listed file requires reviewing
  its preloads separately.
- Unplaced templates remain available. A static resource bank with no world remains a bank.
- When world slots and geometry still agree, the writer keeps the original sector vertex lists,
  including unused entries, centers, radii, bounds, explicit collision boxes, face normals and
  portal distances. A changed box gets a containment check. Moving geometry invalidates derived
  records. An untextured portal can keep its `-1` UV indices.
- Native Save and headless conversion keep the checked [import baseline](formats/sed_binary_format.md#dwjk)
  separate from current edits. The original source is limited to 8 MiB for this extension.
  A malformed list, duplicate resource section or inconsistent retained material prefix can block
  export. Resolve the reported section on a copy before trying again.

## Evidence and limits

The structural check covered all 15 mission files and the shared bank from one retail data disc.
It compared an unedited export, a direct gravity edit, and the same edit through a native project.
The two edit paths produced identical JKL bytes for every input. The independent comparison ignored
comments, normalized spelling and whitespace and compared numeric fields at single precision.
A separate comparison checked every byte of the 34 notice rows after both edit paths. Repeating
the level comparison with the three game GOBs mounted also preserved the sound lists and COG
argument counts. Only the requested gravity field changed in level data.

Separate tests changed a material, texel coordinates and light in each mission, then exercised
room construction in a second copy. Adding, translating and texturing a box preserved 391,254
original data rows across the 15 maps. Each pair of direct and native exports matched byte for
byte with the same dependency settings. Deployment used the matching disc archive to check COG
arguments, with `resolveExportDependencies` set to `false` for document-only export counts.

In a private [OpenJedaii](https://github.com/CodaLilitari/OpenJedaii) test of Incline, the
native export loaded with the requested gravity of 5.25. A second copy moved the player to a
new room. It started in sector 137 and moved 0.95 world units there on input. In a separate
[Prism material check](prism.md#review-the-result), replacing one indexed texture changed
216,399 pixels in a 640 by 480 view. Restoring the file reproduced the initial image hash.

The two graphics modes were compared in a private copy of the training mission whose floor got a
512 by 512 MAT with four plain quarters. With the camera fitted to the game's, RED's default snapshot
showed the same quarter as the software renderer on all 20,784 pixels where the modes differ. With
`droidWorksEnhanced` it matched the OpenGL renderer on 96.5 percent of them.

Check reference targets and mission objectives after structural changes. These observations cover
the OpenJedaii test engine. Full playthroughs and the original executable remain unverified.
The [acceptance matrix](capability_matrix.md) tracks editor and game checks separately.
No game files are distributed here.
