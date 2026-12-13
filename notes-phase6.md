# Phase 6 — graphics settings and low-end GPU support

Status: **in progress**. Target: GeForce GT 210 / GT218 on OpenGL 3.3.

## What is in

**LOW is the default, and the build says so**

- The application asked for HIGH and 4x MSAA while `--help` claimed MEDIUM, the
  renderer's own fallback was MEDIUM, and an unknown preset name fell back to
  MEDIUM. All three are LOW now, `AppOptions` defaults are LOW and MSAA 0, and the
  command-line help matches.
- The startup log reports the preset, the MSAA count and whether they came from
  `strikeforce.cfg` or the built-in defaults.
- MSAA and the preset are read before the window and the renderer are created, so a
  persisted graphics choice applies at launch rather than on a later frame. MSAA is
  written to the settings file.
- A settings file written before 2.4.0 has no `msaa` line and carries HIGH, which
  was that build's own default rather than anybody's choice. It is migrated to LOW
  once, with a log line.
- Seven unit checks pin it: `AppOptions` is LOW / 0x, and LOW is no shadows, a 512
  shadow map, at most 2 point lights, no anisotropy.

**Render-resolution scaling**

- The renderer can render the scene into an offscreen target at 50%, 75% or 100% of
  the window and blit it up. The HUD, menus and console are drawn after the blit,
  straight to the window, so they stay at full resolution at any scale: the frame
  taken at 50% has a soft scene and crisp text, which is the point.
- The target is rebuilt when the window or the scale changes, and a target that
  fails to build falls back to 100% with a warning rather than rendering nothing.
- Honest about what it buys: it will not move his current frame. His 40.43 ms is
  CPU-bound at LOW, and render scale only shortens the GPU side. It is there for a
  fill-rate-bound card, for MEDIUM and HIGH, and for anyone on a bigger window.

**Particle and effects quality**

- Particle quality sets how many puffs a smoke cloud is built from (14 / 40 / 64)
  and how many billows sit over its top (4 / 10 / 16). The puff count is the whole
  cost of a cloud, so this is the knob that matters on a card with no fill rate.
- Effects quality LOW drops the full-screen flash wash and the muzzle-flash view
  model flash. A blind still works at LOW - it blinds the bots through their own
  sight and it still bangs - but the most expensive thing the HUD does per frame is
  skipped.
- Both are settings rows, persisted in strikeforce.cfg and applied at launch. The
  settings list is now eighteen rows and still fits a 720p window: row height and
  gap are computed from the window height, which was needed again when these two
  went in (the frame showed the last row sitting on the hint line before that).

**Preset contents and the OpenGL 3.3 audit**

Presets now set every control, not just the shadow map, so choosing one is a
complete configuration:

| preset | shadows | shadow map | lights | aniso | render scale | particles | effects |
| --- | --- | --- | --- | --- | --- | --- | --- |
| LOW | off | - | 2 | off | 100% | LOW | LOW |
| MEDIUM | on | 1024 | 4 | on | 100% | MEDIUM | MEDIUM |
| HIGH | on | 2048 | 8 | on | 100% | HIGH | HIGH |

Verified by running each from a settings file: "Quality preset: HIGH (shadows on,
fog on, point lights 8)", "MEDIUM (... 4)", "LOW (... 2)". LOW is a genuinely
smaller configuration than before this phase: fewer smoke puffs and no full-screen
flash wash, which is what "reduced particle quality, disabled or reduced expensive
effects" asks for.

OpenGL 3.3 audit: the context is requested as 3.3 core (with a plain 3.3 retry if
MSAA is refused), every shader is #version 330 core, and the only post-3.0 entry
points used are glBindVertexArray, glGenerateMipmap and glBlitFramebuffer - all
3.0. Anisotropic filtering goes through the EXT tokens behind a capability query,
not a 4.x sampler object. Nothing added this phase needs 4.x: the render-scale
target is a plain FBO with a colour texture and a 24-bit depth renderbuffer.

## Measured on this machine

`--benchmark-5v5` (nine bots, 60 sampled frames, 1280x720, software rasteriser):

| preset | CPU submit p50 | frame p50 | draws | triangles | shadow draws |
| --- | --- | --- | --- | --- | --- |
| LOW | 8.6 ms | 177.3 ms | 100 | 84,171 | 0 |
| MEDIUM | 21.3 ms | 189.5 ms | 100 | 84,171 | 156 |
| HIGH | 23.6 ms | 193.6 ms | 100 | 84,171 | 156 |

The frame time on this box is rasterisation, not submission, so it says little
about his machine directly. What transfers is the CPU side: turning shadows on adds
156 draw calls and about 13 ms of CPU submission per frame, against his 40.43 ms
CPU frame. That explains why MEDIUM and HIGH would be worse for him, and it is why
LOW is the right default.

It is **not** where his 40 ms is going. His measured frame was LOW: 100 draws,
84,171 triangles, `shadow_draws_max=0`, no shadow pass at all, AI at 0.13 ms, and
40.43 ms of CPU against a 40.21 ms frame. The shadow cost is not in it. By
elimination the cost sits in the simulation step and in character animation, which
is what Phases 7 and 8 have to attack - not in batching shadow draws he never
casts. Phase 7's baseline to hold itself against is 100 draws and 84,171 triangles
at LOW with nine bots, and the 40.43 ms CPU frame.

## Still to do in this phase

- Package and publish 2.5.0 with the settings screen and menu frames attached.
