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
about his machine directly. What does transfer is the CPU side: turning shadows on
adds 156 draw calls and about 13 ms of CPU submission per frame, on a machine where
his whole frame budget is 40.43 ms of CPU against a 40.21 ms frame. That is a third
of his CPU budget for a shadow pass, which is why LOW (no shadows) is the right
default for the target and why the phase must not claim a frame-rate win from
presets: his frame is CPU-bound, and the work that will move it is Phases 7 and 8.

## Still to do in this phase

- Per-control settings: render-resolution scaling, MSAA 0x/2x/4x in the menu,
  shadow quality, texture filtering, particle quality, effects quality, lighting
  quality, render distance, all persisted.
- MEDIUM and HIGH preset contents filled out to what the document asks for.
- Correct default configuration reporting inside the settings screen itself.
- OpenGL 3.3 compatibility audit: nothing in the new settings may pull a 4.x
  requirement in.
