Phase 9 - collision.

Rotated geometry now collides as itself. The world stores every solid as an oriented box, and
the sphere, capsule and ray tests all run in the box's own frame, so a prop turned on an angle
blocks only the floor it stands on. Before this, a prop turned 45 degrees blocked almost twice
its own area, because its collider was the enclosing axis-aligned box. You can now walk up to
the corner of a turned prop instead of stopping a stride short of it.

The axis-aligned path is kept exact, deliberately. Every piece of level geometry is
axis-aligned, so that is the path the game actually runs, and keeping it identical is what
stopped the oriented-box work from changing how the map plays. The general path is used only by
rotated boxes.

A uniform grid over XZ is the broadphase. Boxes are bucketed into four metre cells when the
list changes, and a query gathers only the cells it touches, so the narrowphase runs on two or
three boxes instead of all of them. Measured on a 677-box map, 2000 capsule-plus-floor query
pairs:

  flat list   1,354,000 box tests   (677 a query)
  grid            5,150 box tests   (2.6 a query)

That is the number that matters on a Core 2 Duo: adding geometry to a map costs the grid build
once and almost nothing per frame.

Floor detection now casts a ray straight down and requires an upward face normal, so a tilted
top is honestly not walkable instead of pretending to be floor.

Four defects were found by the tests during the work, each of which would have shown up in play
as a player stuck or climbing nothing: the ground probe measured its gap from the bottom of the
capsule instead of the feet, so nothing was ever grounded; a capsule resting on a floor or
touching a wall sits exactly on a floating-point equality, which made the step-up read a wall it
was touching as clear; and the step-up now does its clearance checks with a capsule a centimetre
fatter and probes its landing a centimetre above the surface.

Tests: 2038 checks, 0 failures, including rotated walls, corners, narrow passages, floor
detection, high-speed movement and the broadphase comparison. The tactics, combat, bomb-flow and
net checks pass, so movement and the bots are unchanged.
