# Phase 9 - collision

## What the spec asks for

Rotated collision boxes are approximated with enclosing axis-aligned bounds today, so a rotated
object blocks more space than it occupies. The phase wants oriented-box collision, capsule
against oriented box, accurate walls, move and slide, floor detection, raycasts, no tunnelling
at speed, cheap calculations, and tests for all of it, without breaking movement.

## Oriented boxes, with the axis-aligned path kept exact

The world now stores every solid as an `Obb` (centre, half extents, three axes). `addBox` takes
the axis-aligned case and builds one with the identity basis, so the map, the tests and the
navmesh need no changes beyond reading `bounds()`.

Sphere, capsule and ray tests all run in the box's own frame: three dot products to get in, the
box is then axis aligned and centred on the origin, and the result comes back out. A rotated
box needs no special case anywhere.

The capsule keeps its tuned axis-aligned path - one sphere at the box's own height, clamped
into the capsule's segment - and only a rotated box uses the general closest-point solve. Every
piece of level geometry is axis-aligned, so this is the path the game actually runs, and keeping
it exact is what stopped the oriented-box work from changing how the map plays.

## Two traps, both found by the tests

A capsule resting exactly on a floor registers as *touching* it, and a capsule touching a wall
registers as touching it too. Both comparisons sit on a floating-point equality, so the
step-up in `move` read a wall it was touching as clear, climbed nothing, and never reported
`hitWall`. The step-up now does its clearance checks with a capsule one centimetre fatter and
probes the landing a centimetre above the surface.

`groundHeight` measures its gap from the feet, not from the bottom of the capsule: a capsule
resting on a surface has its lowest sphere centre one radius above it, and measuring from there
reported no ground at all. It also now casts a ray straight down and requires an upward face
normal, which is what makes a tilted top honestly unwalkable instead of pretending to be floor.

## Broadphase: a uniform grid over XZ

Boxes are bucketed into four metre cells when the list changes, and every query gathers only
the cells it touches: the capsule's footprint for movement and floor probes, and the ray's
footprint for hitscan and line of sight. Cells are deduplicated with a stamp array, so the
gather allocates nothing.

Measured by the test suite on a synthetic map of 677 boxes, 2000 capsule-plus-floor query
pairs:

| | total time | box tests |
| --- | --- | --- |
| flat list | 25.45 ms | 1,354,000 (677 a query) |
| grid | 0.20 ms | 5,150 (2.6 a query) |

That is the number that matters for the target machine: the narrowphase now runs on two or
three boxes per query instead of all of them, so adding geometry to a map costs the grid
build once and almost nothing per frame. `setBroadphaseEnabled(false)` keeps the flat path so
the comparison stays repeatable.

## State

Tests 2008 checks 0 failures, and the tactics, combat, bomb-flow and net checks pass, so
movement is unchanged. Frame cost is unchanged: cpu_submit p50 7.98 ms against 7.98 - 8.05
before. The bots' own update rose from 0.047 to 0.074 ms because every box query now pays the
frame transform; the broadphase next is what repays that.

## The map's rotated props now collide as themselves

`addCollider` used to turn every prop's yaw into the enclosing axis-aligned box, which for a
prop turned 45 degrees blocks almost twice the floor area it occupies. It now builds the prop's
own box, rotated with it. That is a change the player can feel: you can walk up to the corner
of a turned prop instead of stopping a stride short of it. It is what the spec asks for, and it
is called out here rather than buried.

## Tests

- a wall rotated 45 degrees: solid on its face, clear inside its enclosing box, a ray hits it
  and misses past its end, and a move stops on the face rather than on the enclosing box
- a thin wall and 40 m of movement in a single frame: no tunnelling, and no teleporting to the
  far side
- an inside corner: both walls push, the capsule ends clear of both
- a 1.1 m corridor with a 0.7 m capsule: walks straight through; a 0.4 m doorway: stops in front
  of it with no penetration
- floor detection: a platform, the floor, no ground off the edge of the map, a wall top that is
  ground and a tilted top that is not
- the broadphase comparison above

## Timing, and a false alarm

The benchmark read cpu_submit p50 12.0 ms against 8.0 ms before this phase, which looked like a
4 ms regression. It was not: the previous commit's build, measured on the same machine minutes
later, reads 11.96 ms with the same prof_render of 11.9 ms. The software rasteriser's cost moves
with what else the host is doing, so the honest statement is that the two builds measure the
same and the absolute number is not comparable across hours. Candidate counts are the stable
evidence: 677 a query flat, 2.6 with the grid.
