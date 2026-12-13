# DEVELOPMENT_STATUS

What is actually in the build, what is only tested headless, and what is still
missing. A stage is only "done" when the feature plays in the real match loop and
its tests pass.

The version below is generated from CMakeLists.txt and printed by the executable in
its window title, debug overlay, startup log and `--help`. If the two ever disagree,
the build is not the one this file describes.

Version: 2.10.0

## Stage status

| # | Stage | State | Evidence |
| --- | --- | --- | --- |
| 1 | Bomb pickup/drop and halftime side switch | done | `--bomb-flow` check: 16/16 checks, `Tests/test_engine.cpp` round tests |
| 2 | Smoke and flash effects, bots that react | done | smoke blocks bot sight; bots smoke to cover a pull-back and never onto the site; bots flash a known-but-unseen enemy only when the burst catches more of the enemy than their own side (`--tactics-check`) |
| 3 | Positional audio for footsteps, gunfire, reloads | not started | audio is mono, distance-attenuated only |
| 4 | Ground weapon pickup and drop | not started | - |
| 5 | Selectable bot difficulty | done | four levels in settings, `--duel-check` table per level |
| 6 | Full first-person reload animations | partial | the view model dips and returns; there is no hand or magazine animation |
| 7 | More original maps to Yard's standard | not started | one match map (`buildBombMap`) |
| 8 | Separate Deathmatch mode | not started | bomb defusal only |
| 9 | Online multiplayer | partial | server-owned state, snapshots, client-side prediction and reconciliation (`--net-predict`: 0.35 m replay error, 0 snaps), two-process check; no lobby, password or NAT traversal |

## Engine and combat, in the build

| Area | State | Evidence |
| --- | --- | --- |
| CMake project, Debug/Release, strict warnings | done | `Scripts/build_windows.sh`, `Scripts/build_linux.sh` |
| Window creation and OpenGL 3.3 core context | done | GLFW backend, MSAA requested with a non-MSAA retry |
| Logging to console, file and in-game console | done | `strikeforce-log.txt`, `Engine/Core/Log.cpp` |
| Input (keyboard, mouse, scroll, text) | done | `Engine/Platform/Input.cpp` |
| Camera with configurable FOV, sensitivity, smoothing | done | `Engine/Graphics/Camera.cpp` |
| Shader loading with embedded fallback | done | `Assets/Shaders`, `Engine/Graphics/BuiltinShaders.h` |
| Forward renderer with sun shadow map and PCF | done | `Engine/Renderer/Renderer.cpp` |
| Frustum culling, quality presets LOW/MEDIUM/HIGH | done | `F1`-`F3`, culled counter in the HUD |
| Fixed 120 Hz simulation with interpolated rendering | done | `Engine/Core/Time.cpp`, frame-rate tests |
| Capsule collision, move-and-slide, no tunnelling | done | `Engine/Physics/Collision.cpp`, 20 s wall-driving test |
| Gravity, jumping, crouch head-room, step-up | done | unit tested, capture run penetration 0.00000 m |
| Data driven weapon table, 7 weapons | done | `Assets/Data/weapons.wpn`, `Game/Weapons.cpp` |
| Firing modes, magazines, reloads, recoil, spread | done | `Arsenal`, unit tested |
| Hitscan against level, targets and bots | done | `CombatSystem::resolveShot`, shared capsule test both ways |
| Bots: navmesh, A*, perception, engage/search/reload | done | `Game/Bot.cpp`, `Engine/AI/NavMesh.cpp` |
| Bots: tactical AI (Phase 5) | done | callouts (`Game/SquadIntel`), retreat below 30% health, repositioning when shot at, cover use, grenade judgement, defenders holding the approach, rotations from their own contacts, post-plant hold ring, two-bearing entry; all measured on twelve seeds x 900 s, `--tactics-check` |
| Round loop: buy, live, end, next round, match end | done | `Game/Round.cpp`, tested for every ending |
| Plant, 40 s fuse, defuse, detonation, dropped bomb | done | unit tested and checked in the live loop |
| Halftime: side switch, spawns, carrier, score, wallet | done | unit tested and checked in the live loop |
| Round economy: loss chain, plant bonus, wallet clamps | done | `Game/Economy.cpp`, buy menu spends it |
| Buy menu | done | `B` in the buy phase |
| Character models, view models, effects | done | 11 part rigs, seven textured held weapons |
| Audio | effects only | 21 synthesised WAVs, mono with distance falloff |
| Main menu, settings, controls, pause, match over | done | screenshot mode plus the key checklist |
| Packaging | done | zip with assets, no runtime DLLs |

## How this was checked

* `build/sf_tests`: 1,781 unit checks, 0 failures.
* `STRIKEFORCE --bomb-flow`: 16 checks over the real simulation loop, 0 failures.
  Covers the player carrying, `G` dropping, `E` picking up, planting, the
  detonation win, the halftime switch with the score and wallet, and the player
  defusing as a defender.
* `STRIKEFORCE --simulate-match 1500`: a full match with the real bot AI, no
  drawing. Rounds end by defuse, elimination, detonation and the clock; halftime
  happens at three-all; the match stops at seven.
* Scripted capture run at 1280x720: screenshots of the dropped bomb, the plant in
  progress and the planted bomb, plus the older tour.

## Known limitations in this build

* Windows runtime is still untested. Every number here comes from a Linux build in
  software rendering; the target machine (GT 210, Core 2 Duo E8400) has not run it.
* Sloped surfaces are handled by the collision response but the map has no ramp, so
  slope handling is only unit-tested.
* Rotated boxes are collided as their enclosing axis aligned box.
* MSAA is chosen at startup (`--msaa`); changing it needs a restart.
* Multiplayer has no client-side prediction and does not yet synchronise the bomb
  carrier, only the round and bomb state bytes.
* Bots do not deliberately hold angles, use utility, or vary their difficulty.
* There is one match map. Grenades, smoke and flash are stage 2 and are not in.

## Phase 11 - embedded asset system

The baked assets are one resource pack: a contiguous byte array with an index of
name, offset, size and fingerprint, generated by `Scripts/gen_builtin_assets.py`.
It replaces 36 escaped string literals, 23 of which were over the 65,536
character length the C++ standard guarantees. `--asset-check` proves the pack
against the generator's fingerprints and against loose `Assets/` files when they
are present; `sf_tests` covers the pack, the index and the payload headers.
