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

## Resource lookup

RED searches the usual project folders, then also recognizes the game's `mission` and `parts`
trees. Material lookup includes `mission/mat`, `mission/3do/mat` and `parts/mat`. The catalog
also covers mission scripts, AI, sprites, puppets, sound classes, sounds, voice and keyframes,
plus part sounds and the model and animation folders for both libraries. The game's CMPs live
in `misc`. Check the source in the [picker](prism.md#droidworks-parts-and-indy-fonts) before
reviewing a part with a name shared by another resource.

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

This check covers those inputs and operations. It does not establish that arbitrary topology,
resource or script changes play correctly. Check reference targets after structural changes.
The [acceptance matrix](capability_matrix.md) tracks editor and actual-game checks separately.
No game files are distributed here.
