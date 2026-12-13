# STRIKEFORCE development status

Version: 2.12.0

One version string is generated from `CMakeLists.txt` into `Core/Version.h`. The window
title, the debug overlay, the startup log, `--version` and `sf_tests` all read it, so the
build cannot report two different versions.

## What works

Everything below is implemented and covered by `sf_tests` (2061 checks, 0 failures) or by
one of the headless flow checks listed at the end.

* **Engine**: GLFW window, OpenGL 3.3 core renderer, sun shadow map at MEDIUM and HIGH,
  procedural sky, fog, forward lit geometry, debug overlay, developer console, fixed-step
  simulation, PNG screenshots, frame statistics.
* **Movement**: capsule collision against an axis aligned brush world with a uniform grid
  broadphase, gravity, jump, crouch with head-room checks, step-up, wall sliding.
* **Combat**: data driven weapons, hitscan against bodies and level geometry, distance
  falloff, headshot multipliers, recoil, spread that grows with movement, magazine and
  reserve accounting, reload, weapon switching, dropped weapons that can be picked up.
* **Bots**: nine bots fill a 5v5 (four allies, five opponents). Detection by sight and by
  gunfire, the accuracy ladder, callouts with callout range as the teamwork lever, angle
  holding off the sites, rotations driven by their own contacts, cover, retreat below 30%
  health, repositioning after being shot at, utility judged by landing point, and a
  post-plant hold ring instead of standing on the bomb. Four difficulty levels: RECRUIT,
  REGULAR, VETERAN, ELITE.
* **Rounds**: buy phase, plant, defuse, detonation, elimination and time expiry; halftime
  side switch; pistol round economy with win rewards, a climbing loss bonus and a plant
  bonus; the buy menu with affordability rules.
* **Audio**: miniaudio device, positional playback with distance attenuation and direction
  panning, procedural fallbacks when a sound file is missing.
* **Assets**: every sound, texture and the weapon table are baked into the executable as a
  single resource pack with an index and fingerprints, so the game runs with no data files
  beside it. A loose `Assets` folder is preferred when present.
* **Multiplayer**: server-authoritative netcode over UDP with snapshots, client-side
  prediction of the local body and a measured replay error.

## What is not there yet

* **The Windows build has never been run on Windows hardware.** Every number in this
  project comes from a Linux build in software rendering on a desktop CPU. The GT 210 /
  Core 2 Duo target has not executed it, so performance on the target is unmeasured.
* **Multiplayer limitations**: other players' bodies are interpolated from snapshots with
  no lag compensation, so a high-latency client sees them late. No matchmaking, no server
  browser, no chat, no encryption. LAN only in practice.
* **Collision**: rotated boxes are collided as their enclosing axis aligned box, and the
  map has no ramp, so slope handling is unit-tested but unused in play.
* **MSAA** is chosen at startup with `--msaa`; changing it needs a restart.
* **One map.** Yard is the only level. There is no deathmatch mode.
* **Graphics presets**: LOW is the measured configuration. MEDIUM and HIGH are implemented
  and selectable but have not been run on the target card.

## Checks

`sf_tests` runs headless: 2061 checks over maths, the clock, the scene table, the camera
and frustum, the quality presets, capsule collision and the broadphase counts, the player
controller, weapon data and combat rules, the economy and buy menu, the round and bomb
state machine, the bomb plan, squad intel, bot loadouts, the navmesh, the net protocol,
the glTF importer, the JSON parser, the generated version string and the embedded asset
pack.

Headless flows, each exiting non-zero on failure: `--combat-check`, `--bomb-flow`,
`--bomb-site-check`, `--tactics-check`, `--duel-check`, `--pickup-flow`, `--grenade-flow`,
`--net-check`, `--net-predict`, `--asset-check`, `--walk-route bot-check`.
`--benchmark-5v5` reports the frame numbers, and `--asset-check` proves both the baked
assets and the loose files they replace.

## Phase 13 - first-person reload animations

The reload is a pose timeline read from the arsenal's own reload progress, not a
dip-and-return scalar and not a timer of its own, so the hands and the magazine
cannot drift from the ammo state. Five styles: magazine change for the pistol,
SMG, machine gun and procedural rifle; magazine then bolt for the sniper; lever
throw for the imported lever-action rifle; shell by shell for the shotgun;
nothing for the knife. The weapon, the magazine and the support hand are drawn
as separate pieces while a reload runs and the combined meshes are drawn the
rest of the time, so the idle view-model still costs two draws.
