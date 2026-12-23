# Many windows onto one outdoor room

An outdoor track, a street or a viaduct needs a wide view and small rooms at the same time. The engines cull by room,
so one big room holds the sky, the ground and the scenery, and the place where players move is a chain of small rooms
inside the same space. This page explains how those small rooms look out, why they share one way back, and what goes
wrong otherwise. The statements about the engine were read in the OpenJKDF2 source, which is reconstructed from the
original game. What was tried in the original game itself, the page says.

## The arrangement

- The **outdoor room** is one large convex room with sky on its sides and top. Scenery models, distant ground and
  buildings stand in it. No player ever enters it.
- The **road rooms** are ordinary convex rooms joined end to end. They lie inside the outdoor room and overlap it.
  That is harmless, because the engine tracks which room a player is in and never looks a position up on its own.
- A **window** is a road room's face that is adjoined to the outdoor room. Any side or top that should be open gets
  one.
- The **shared back** is a single face of the outdoor room, usually its ground. Every window names it as its other
  side. It is adjoined to one of the windows and closed: neither visible nor passable.

## Why one back for all of them

When a level loads, the engine turns an adjoin into two facts: the room beyond and the distance. The room beyond is the
room that owns the mirror face. The outlines of the two faces are never compared, so any face of the right room will do.

To decide what is visible, the engine walks from the camera's room through every visible adjoin that faces the camera
and clips the view to it. The walk only remembers the rooms on its current path. It may enter a room again on another
path, so its cost grows with the number of paths rather than the number of rooms. Suppose each of a road's 200 open
sides had its own way back. From any window the walk would enter the outdoor room, return through every window that
faces the camera, and go out again from each of those. With one closed back the outdoor room is a dead end: the walk
enters it, draws it and stops.

The same trick saves adjoins and faces. The outdoor room keeps the few faces of its own box however many windows look
into it, and it stays convex.

## What the flags have to be

| Face | Surface flags | Adjoin flags | Effect |
|---|---|---|---|
| Window | Collision (`0x4`) | Visible, Allow sound; for shots also Move and No player move (`0x10`) | Everyone sees through it, shots fly out, players bounce off |
| Shared back | Collision (`0x4`) | none | Drawn and solid like any wall; the walk never leaves through it |

- The engine lets things pass an adjoined face that has Move, whatever its collision flag says. `0x10` stops players
  only. An adjoin without Move is solid.
- A face without an adjoin and without `0x4` is skipped by collision: whoever touches it leaves the level.
- A window that lets players through is a trap, since there is no way back. RED's checker and `ride-audit` report it.
- A window must lie inside the outdoor room. Outside, the camera sees that room's walls from the wrong side.
- The far face's texture is drawn normally. A back does not turn into a hole.

## Light

- The outdoor room's ambient lights the models that stand in it, but not its world faces.
- Light passes a window into and out of the outdoor room, in both directions. The shared back is a wall to light: a
  lamp under the ground does not shine up through it.
- RED's bakers follow this rule for sun, lamps, indirect light and ARCH model light.

## Order of the scenery

The engine draws the Things of a room one after another, and starts with the last one in the level's list. A model with
see-through faces writes depth like any other. A Thing that is drawn after it and stands behind it is therefore left
out, and the bare room shows through the glass or the beam of light.

List see-through models before the solid ones that can stand behind them, so that they are drawn last. Where several of
them overlap, put the ones nearest to the player's path first. A Thing that enters the room during the game is drawn
before all that were there at the start, so players and vehicles stay visible through them.

## Limits in the original game

The arrangement works in the original Jedi Knight 1.01. Eight race tracks with one shared back each load there, look
right and can be ridden, in the software renderer. Its 3D-accelerated renderer and the original Mysteries of the Sith
were not tried.

- It draws at most 128 rooms and 32 see-through faces in one view, and holds about 640 Things. OpenJKDF2 raises all
  three. Windows without glass do not count as see-through faces.
- The software renderer draws glass as a screen of dots that hides much of what lies behind it. Leave the panes out for
  this game: open windows look better and do not use up the 32.
- It sees 64 units far, half as far as OpenJKDF2. Horizon and hills beyond that never show. A model used as a sky dome
  has to stay within that distance of the camera, which hangs behind the player in the outside view. A radius of 58 did;
  62 left a hole in the sky straight ahead.
- The software renderer does not sort scenery that has Thing flag `0x8` against other Things. Such a model can cover a
  player who stands in front of it.

## Doing it in RED

`addOutdoorSector` makes the big room around chosen rooms, and `openOutdoorWindows` turns their solid sides or tops into
windows. See [Outdoor windows and roads](../../agent_workflow.md#outdoor-windows). RED then keeps the arrangement
intact while you edit:

- Cutting, merging, extruding and deleting road rooms leaves the outdoor room alone. When the window that the back is
  adjoined to disappears, the next one takes its place.
- **Unadjoin** on a window gives the wall its old look back. On the shared back it closes every window at once.
- Moving, turning or scaling a road room does not drag the outdoor ground along.
- The JKL writer gives each window an adjoin record of its own that names the back's record. Reading the file again
  yields the same arrangement.
- A window that names the very face behind it, while that face belongs to another opening, is not a window but a
  damaged doorway. Edits, bakers and the checker go on refusing it.

RED writes this arrangement for JK and MotS. It refuses it for Infernal Machine and DroidWorks levels. Merging two
window faces into one is refused as well; merge the rooms' walls before opening them.
