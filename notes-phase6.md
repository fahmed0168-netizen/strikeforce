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

- Per-control settings: render-resolution scaling, MSAA 0x/2x/4x in the menu,
  shadow quality, texture filtering, particle quality, effects quality, lighting
  quality, render distance, all persisted.
- MEDIUM and HIGH preset contents filled out to what the document asks for.
- Correct default configuration reporting inside the settings screen itself.
- OpenGL 3.3 compatibility audit: nothing in the new settings may pull a 4.x
  requirement in.
