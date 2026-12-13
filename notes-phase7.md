# Phase 7 — rendering pipeline optimization

Status: **in progress**. Baseline recorded; draw-source breakdown in.

## The baseline to beat

`--benchmark-5v5`, nine bots, 60 sampled frames, 1280x720, preset LOW, software
rasteriser on this machine:

| measure | value |
| --- | --- |
| draws (max in a frame) | 100 |
| shadow draws | 0 (LOW has no shadow pass) |
| triangles | 84,171 |
| CPU submission p50 / p95 | 8.6 ms / 11.3 ms |
| frame p50 / p95 | 179.4 ms / 227.9 ms |

On the target machine (GT 210, Core 2 Duo E8400) the equivalent frame measured
40.43 ms of CPU against 40.21 ms of frame at LOW, so the frame there is CPU-bound
and the submission number is the one that matters for it.

## Where the 100 draws come from

`--benchmark-5v5`, LOW, measured after adding a per-source split to the frame stats
(`draws_world`, `draws_chars`, `draws_view`, `draws_smoke` on the benchmark line and
in the debug overlay):

| source | draws |
| --- | --- |
| static world | 50 |
| characters (nine bots: body, weapon, hands) | 50 |
| view model (weapon body, hands, muzzle flash) | 2 |
| smoke | 0 in this frame; every puff of a cloud is one batched draw |

So the frame is two equal halves: static geometry, and nine characters at about
five draws each. Characters are the half a batching pass cannot help - each body is
skinned and posed separately - so the cheap wins are in the world half, and the
character half needs fewer parts per bot rather than fewer draws per mesh. Smoke is
already batched, so particle quality changes fill and vertices, not draw calls.

## First pass: material grouping and redundant state

Visible opaque entities are now sorted by material then mesh before they are
drawn, so everything that depends only on the material is set once per group
instead of once per entity, and a texture already on its unit is not bound again.
Opaque geometry is order independent, so the sort costs nothing visually.

Three benchmark runs each way, same build apart from this change:

| | cpu_submit p50 | cpu_submit p95 | frame p50 |
| --- | --- | --- | --- |
| before | 9.10 / 8.68 / 8.77 ms | 11.0 / 9.6 / 9.7 ms | 188.8 / 176.1 / 179.1 ms |
| after | 8.34 / 8.43 / 8.35 ms | 10.2 / 9.2 / 9.5 ms | 175.8 / 174.5 / 174.1 ms |

About half a millisecond of CPU submission, roughly five percent. Real, and
small: the draws themselves are what cost, and this change removes none of them.
The frame-time column moves in the right direction, but this box is rasterisation
bound, so it is not evidence of anything on its own.

## Where the frame's CPU time goes

`--benchmark-5v5`, LOW, medians over 60 frames, two simulation ticks per frame:

| part of the frame | ms |
| --- | --- |
| render submission (draws, view model, smoke, HUD) | 7.83 |
| character pose and skinning | 0.29 |
| AI and combat | 0.05 |
| simulation tick (everything else in the tick) | 0.01 |
| everything else in the frame | 0.003 |

Total 8.19 ms, which is the cpu_submit_p50 the benchmark already reported. The
frame's CPU time is draw submission almost entirely: 95.6 percent of it, at 100
draws. Character pose and skinning is three tenths of a millisecond and AI is a
twentieth, so the work that matters in this phase is removing draws, and the
character work is about draw count rather than animation cost.

## What the phase asks for

Static geometry batching, OpenGL 3.3-compatible instanced rendering, material-based
draw grouping, fewer redundant uniform updates, shadow-pass frustum culling,
distance LOD, efficient character rendering, fewer texture binds, better
visibility checks, and efficient handling of nine bots - without batching objects
that need different materials or render states. Plus a debug statistics overlay:
draw calls, triangles, visible and culled entities, shadow draw calls, CPU
submission time, frame time, FPS.

The overlay already shows draws, triangles, culled, shadow draws, frame time, CPU
time and FPS (the frames in notes-phase6.md show all of them), so that item is
mostly a matter of confirming each field is real and adding a visible-entity count.

## Order of work

1. Split the 100 draws by source (static world, characters, view model, smoke) so
   the work goes where the draws are.
2. Static geometry batching by material for the world.
3. Character rendering: nine bots is the stated target.
4. Instancing where the material and state allow it, and not where they do not.
5. Uniform-update reduction in the lit path.
6. Shadow-pass frustum culling (matters for MEDIUM and HIGH, not LOW).
7. Visibility: distance culling and LOD.
8. Re-measure against the table above and record the before/after honestly.
