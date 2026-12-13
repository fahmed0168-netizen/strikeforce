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

## Static world batching

Every static prop that shares a material is merged into one mesh at map build
time: 102 props become 8 meshes, and the world half of the frame goes from 50
draws to 14. The collision world is untouched - this changes only what the
renderer sees. Skinned entities are skipped, which is what the joint-palette test
is for.

| | draws | world | characters | view | triangles | cpu_submit p50 |
| --- | --- | --- | --- | --- | --- | --- |
| before | 100 | 50 | 50 | 2 | 84,171 | 8.19 ms |
| after | 64 | 14 | 50 | 2 | 85,023 | 8.37 ms |

Two honest notes. First, submission did **not** drop on this machine even though
the draws fell by a third, so the per-draw model that fits his two data points
does not hold on a software rasteriser: what is left costs about what was there
before. His frame may still improve, since the model that predicts his numbers is
0.27 ms a draw, but I have not measured that and will not claim it. Second,
triangles rose slightly: a merged batch has one bounding sphere, so props that
used to be culled out of view are now always drawn. That is the cost of batching
and it needs watching when the character half is done.

The character half is the other 50 draws: nine bots, each drawn as five or six
submeshes of the imported soldier with different materials (meshes 78, 79, 80 in
the log). Cutting that needs one merged mesh per bot with an atlas, or a per-bot
merged mesh carrying its material as a vertex attribute - not a batching pass.

## Culling against batching, measured

A merged batch has one bounding sphere, so props that used to be culled one by
one are drawn whenever any of their group is on screen: triangles went 84,171 to
85,023 when the world was merged. Batching inside a spatial cell restores that
granularity. SF_BATCH_CELL sets the cell size in metres; 0 is the default and
means one batch per material.

| cell | world draws | frame draws | triangles | cpu_submit p50 |
| --- | --- | --- | --- | --- |
| none | 14 | 19 | 85,023 | 7.92 - 8.04 ms |
| 12 m | 32 | 37 | 84,243 | 7.90 - 7.95 ms |
| 8 m | 36 | 41 | 84,195 | 7.87 - 7.91 ms |

Twelve metre cells buy back 780 triangles, 0.9% of the frame, and cost eighteen
extra draw calls. On the hardware this phase is for, a draw call is the expensive
unit and 780 triangles is nothing, so the default stays one batch per material and
the knob exists only so the trade can be re-measured on a real GPU.

## One draw per bot: a texture array, not an atlas

Nine bots cost fifty draws because the imported soldier arrives as nine
primitives with nine maps - skin, hair, leather, sole, strap, camo, olive,
helmet, face - and each primitive was its own draw. Merging them needs one
texture for the whole mesh, and a baked atlas cannot do it: the model's UVs tile,
running from -4.7 to +4.6, so a tile holds each map once and clamping the UVs
into it smears every part into its texture's edge colour. That was tried, the
uniform turned blue-grey, and it was reverted.

What works is a GL_TEXTURE_2D_ARRAY: a layer per part, the part's tint baked in
when the layer is uploaded, and a per-vertex layer index (attribute 5) so the
shader samples `texture(u_albedoArray, vec3(uv, layer))`. Tiling and filtering
behave exactly as before, at full resolution. A bot is now one draw and one joint
palette upload instead of nine of each.

| | frame draws | world | characters | view | cpu_submit p50 |
| --- | --- | --- | --- | --- | --- |
| nine parts per bot | 64 | 14 | 50 | 2 | 7.92 - 8.04 ms |
| one merged mesh | 19 | 14 | 5 | 2 | 8.02 - 8.26 ms |

Submission on this machine does not move, which is expected: what a software
rasteriser charges for a draw is not what a Core 2 Duo charges for one. The
justification is the work removed - 45 draw calls and 8 of 9 palette uploads per
bot - not the timer.

Two things learned the hard way, both worth keeping:

The array has to live on a texture unit of its own. Unit 3 was already the shadow
map, and a sampler2DArray bound where the shader's sampler2D expected a 2D
texture makes the driver drop the draw: the whole world rendered as bare sky and
the frame cost 2.4 ms instead of 41 ms. The array now sits on unit 4.

The soldier's untextured parts used to be drawn with `textures::emissive(4, white)`
as their "white" map. That texture is a radial falloff blob, not a flat white: its
corners are black, and those parts have no UVs, so they sampled the corner. Bare
skin, the boot soles and the webbing have been rendering almost black since the
model went in. With a solid tint layer they now show their intended colour, which
is why the hands read as skin in the line-up frame. That is a fix, but it is also
a visible change to the character, so it is called out rather than buried.

## Shadow-pass culling, and why it saves nothing yet

The shadow pass now rejects a caster against the sun's frustum before drawing it, one
sphere test each. Measured at MEDIUM: 27 shadow draws, 0 culled. That is not a bug in the
test: `updateLightMatrices` builds the light projection from the whole scene's bounds, with
a radius of at least 40 m, so the sun's box already contains the entire map and every caster
is inside it. The test costs a sphere per caster and saves nothing until the light projection
is tightened to a box around the player, which would also sharpen shadows at MEDIUM and HIGH
- a change to what shadows look like, so a decision rather than a fix. At LOW there is no
shadow pass at all, so on the target hardware this saves nothing either way. The culling is
in because the spec asks for it and because it is the correct thing for the pass to do the
day the light box gets tightened.

## Distance LOD: skipped, with the accounting

Where the 85,023 triangles in a 5v5 frame actually go:

| source | triangles | share |
| --- | --- | --- |
| five visible bots, one merged mesh each | 79,420 | 93.4% |
| the held weapon | 3,046 | 3.6% |
| the eight static batches | 1,548 | 1.8% |
| everything else: bomb, small props, misc | 1,009 | 1.2% |

The characters are the only place a LOD could bite, and there a second decimated mesh per
side buys vertex work that is not the bottleneck. The frame is CPU-bound in submission, a bot
is now one draw, and 15,884 triangles for a soldier is already lean for a 2010 GPU. An LOD
would cost another mesh and another texture array per side, a distance test per bot, and a
visible pop where it switches. Skipped.

## Instancing: skipped

Instancing exists to fold repeated draws of one mesh into one. After static batching the
world is eight batches, and a bot is one draw, so there is nothing repeated left to fold.
Skipped, and recorded here so it is not re-opened as an obvious win.

## Where the phase ends up

| | v2.5.1 | v2.6.0 |
| --- | --- | --- |
| frame draws, 5v5 | 100 | 19 |
| world | 50 | 14 |
| characters | 50 | 5 |
| view model | 2 | 2 |
| triangles | 84,171 | 85,023 |
| static batches | 102 separate props | 8 meshes |

The triangle count is up 852 because a batch cannot be culled prop by prop, and that trade was
measured: spatial cells buy the 852 back and cost 18 to 22 draw calls, which is the wrong way
round on hardware where a draw call is the expensive unit.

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
