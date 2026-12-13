Phase 6 - graphics settings and low-end GPU support, for the GeForce GT 210 target.

Defaults:
- LOW is the application default, MSAA is off by default, and both the renderer's
  fallback and the command-line help now say so. A settings file written by an
  older build (which carried HIGH because HIGH was that build's own default) is
  migrated to LOW once.
- The startup log states the preset, the MSAA count and whether they came from the
  settings file or the built-in defaults.

Presets, each a complete configuration:
  LOW     no shadow pass, 2 point lights, no anisotropy, particles LOW, effects LOW
  MEDIUM  1024 shadow map, 4 lights, anisotropy, particles and effects MEDIUM
  HIGH    2048 shadow map, 8 lights, anisotropy, particles and effects HIGH

Controls, all persisted in strikeforce.cfg and applied at launch:
- shadow quality OFF / 512 / 1024 / 2048
- texture filtering BILINEAR / ANISO
- lighting quality 2 / 4 / 8 point lights
- fog on or off
- render distance 200 / 400 / 600 m
- render scale 50 / 75 / 100 percent, rendered offscreen and blitted up, with the
  HUD and menus kept at full resolution
- particle quality, which sets the puffs a smoke cloud is built from
- effects quality, which at LOW drops the full-screen flash wash and the
  muzzle-flash view-model flash
- MSAA 0x / 2x / 4x, applied at restart

Measured on this machine, nine bots, 60 frames, 1280x720: LOW is 8.6 ms of CPU
submission and 177 ms of frame with no shadow pass; MEDIUM 21.3 ms and 189 ms;
HIGH 23.6 ms and 194 ms, both adding 156 shadow draw calls.

Honest statement of what this phase does and does not do: his measured frame was
LOW at 40.43 ms of CPU against a 40.21 ms frame, with no shadow pass, 100 draws
and 84,171 triangles. That frame is CPU-bound. Presets, MSAA, shadow resolution
and render scale move the GPU side, so they cannot move his number. The work that
will move it is Phases 7 and 8.

Checks: sf_tests 2008 checks, 0 failures; --tactics-check, --duel-check,
--bomb-site-check, --combat-check, --pickup-flow, --bomb-flow, --grenade-flow,
--net-check all pass.

Windows x64, statically linked runtime, shaders compiled in, OpenGL 3.3.
