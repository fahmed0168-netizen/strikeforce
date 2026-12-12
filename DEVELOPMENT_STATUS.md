# DEVELOPMENT_STATUS

Milestones 1, 2 and 3 are implemented and passing their acceptance tests: a playable 3D
environment with first-person camera control (M1), and a player who moves around a test
environment without passing through geometry (M2), in a Windows x64 build.

## Done and verified

| Area | State | Evidence |
| --- | --- | --- |
| CMake project, Debug/Release, strict warnings | done | `Scripts/build_windows.sh`, `Scripts/build_linux.sh` |
| Window creation and OpenGL 3.3 core context | done | GLFW backend, MSAA requested with a non-MSAA retry |
| Logging to console, file and in-game console | done | `strikeforce-log.txt`, `Engine/Core/Log.cpp` |
| Input (keyboard, mouse, scroll, text) | done | `Engine/Platform/Input.cpp` |
| Camera with configurable FOV, sensitivity, smoothing | done | `Engine/Graphics/Camera.cpp` |
| Shader loading with embedded fallback | done | `Assets/Shaders`, `Engine/Graphics/BuiltinShaders.h` |
| Basic 3D scene: 48 entities, 4 point lights, sun, fog, sky | done | test arena `Game/MapBuilder.cpp` |
| Forward renderer with sun shadow map and PCF | done | `Engine/Renderer/Renderer.cpp` |
| Frustum culling | done | `Engine/Graphics/Frustum.cpp`, culled counter in the HUD |
| Quality presets LOW/MEDIUM/HIGH | done | `F1`-`F3`, `preset` console command |
| HUD, debug overlay, developer console, screenshot key | done | `Engine/Renderer/DebugOverlay.cpp`, `Engine/Debug/Console.cpp` |
| Fixed 120 Hz simulation with interpolated rendering | done | `Engine/Core/Time.cpp`, `Game/GameApp.cpp` |
| Unit tests | done | `Tests/test_engine.cpp`, 83 checks |

## Milestone 2 - player and physics

| Area | State | Evidence |
| --- | --- | --- |
| Capsule collision against the level brushes | done | `Engine/Physics/Collision.cpp` |
| Move-and-slide with substepping (no tunnelling) | done | test: 60 m/s into a 0.2 m wall stays in front of it |
| Gravity, jumping, landing snap | done | test: jump leaves the ground, lands at y=0 |
| Crouch with head-room check | done | test: cannot stand up under a 1.30 m ceiling |
| Step-up over low ledges and stairs | done | test: climbs a 0.30 m step; capture: climbs the 3 step course |
| Slope limit via contact normal | done | `walkableNormalY` in `PlayerConfig` |
| Player states stand/walk/run/crouch/jump/fall | done | `PlayerState`, HUD and tests |
| Fixed 120 Hz simulation, interpolated rendering | done | frame-rate independence tests |
| Never enters geometry | done | 20 s wall-driving test, worst penetration < 1 mm; capture run 0.00000 m |

## Milestone 3 - combat

| Area | State | Evidence |
| --- | --- | --- |
| Data driven weapon table (7 weapons, all categories) | done | `Assets/Data/weapons.wpn`, parsed by `Game/Weapons.cpp` |
| Firing modes single / auto / burst | done | `Arsenal::updateTrigger`, unit tested |
| Fire interval, magazine, reserve, reload accounting | done | unit tested |
| Weapon switching with a draw delay | done | `1`-`5`, `Q`/`E`, ammo kept per weapon |
| Hitscan hit detection against level and targets | done | `CollisionWorld::raycast`, `CombatSystem::resolveShot` |
| Damage falloff and headshot multipliers | done | unit tested (40 body / 120 head at 10 m) |
| Recoil and movement spread | done | camera kick per shot, spread grows with speed |
| Practice targets, death and respawn | done | 4 targets, 4 s respawn, unit tested |
| Muzzle flash, tracers, impact marks | done | `Engine/Renderer/LineRenderer.cpp`, view model flash |
| Kill feed, hit marker, ammo HUD, spread crosshair | done | on-screen HUD |
| Held weapon view model | placeholder boxes | body, barrel and magazine boxes; real weapon models and animations belong to Milestone 6 |

## Not implemented yet (later milestones)
* Bots and navigation - Milestone 4.
* Teams, rounds, bomb mode, economy, buy menu - Milestone 5.
* Final maps, audio, animation - Milestone 6.
* Networking - Milestone 7.
* Menus, settings screen, packaging polish - Milestone 8.

## Known limitations in this build

* Sloped surfaces are supported by the collision response but the test level has no
  ramp yet, so slope handling is only unit-tested through the contact normal limit.
* Rotated boxes are collided as their enclosing axis aligned box. The movement course
  uses unrotated boxes so this does not affect it.
* MSAA is chosen at startup (`--msaa`); changing it needs a restart. Shadows, fog,
  point-light budget and anisotropic filtering change live with the presets.
* The quality preset does not change render resolution yet; on very slow cards use a
  smaller window (`--width 800 --height 600`).
* Audio and networking are not started, so there is nothing to hear and nothing to
  connect to.
* The held weapon is three boxes, not a modelled weapon. Shooting animation, weapon
  models and third person animation are Milestone 6.
* Practice targets do not shoot back; enemy bots are Milestone 4.
* Grenades, economy and the buy menu are Milestones 5 and 6.
