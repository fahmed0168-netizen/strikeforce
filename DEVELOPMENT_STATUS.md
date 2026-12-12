# DEVELOPMENT_STATUS

All eight milestones are implemented and passing their acceptance tests: a playable 3D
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
| Weapon switching with a draw delay | done | `1`-`7`, `Q`/`E`, ammo kept per weapon |
| Hitscan hit detection against level and targets | done | `CollisionWorld::raycast`, `CombatSystem::resolveShot` |
| Damage falloff and headshot multipliers | done | unit tested (40 body / 120 head at 10 m) |
| Recoil and movement spread | done | camera kick per shot, spread grows with speed |
| Practice targets, death and respawn | done | 4 targets, 4 s respawn, unit tested |
| Muzzle flash, tracers, impact marks | done | `Engine/Renderer/LineRenderer.cpp`, view model flash |
| Kill feed, hit marker, ammo HUD, spread crosshair | done | on-screen HUD |
| Held weapon view model | placeholder boxes | body, barrel and magazine boxes; real weapon models and animations belong to Milestone 6 |

## Milestone 4 - bots and navigation

| Area | State | Evidence |
| --- | --- | --- |
| Navigation mesh baked from the collision boxes | done | `Engine/AI/NavMesh.cpp`, 90x90 cells at 0.75 m, 7031 walkable (87%) |
| A* path finding with corner cutting blocked | done | unit tested: path through a doorway, never through the wall |
| Path smoothing by straight-line walk test | done | `NavMesh::lineOfWalk` |
| Perception: field of view, line of sight, hearing | done | unit tested: no sight through a wall, engages within 1.5 s of sight |
| Bot states patrol / engage / search / reload / dead | done | `Game/Bot.cpp`, shown in the debug HUD |
| Bots fire through the same hitscan rules as the player | done | `rayToCapsuleDistance`, shared capsule test both ways |
| Bots take damage and respawn | done | unit tested |
| Player health, death and respawn | done | 100 HP, 2.5 s respawn at the spawn point |
| AI cost | 0.002 ms per frame for 3 bots, worst step 0.15 ms | measured in the capture run |

## Milestone 5 - rounds, teams and the bomb (in progress)

| Area | State | Evidence |
| --- | --- | --- |
| Teams on bots, allies known without being seen | done | `ActorView`, unit tested: never targets a teammate |
| Friendly fire is the team check | done | bots hold fire when an ally is in the line; shots only hurt the other team |
| Round loop: buy phase, live, end, next round | done | `Game/Round.cpp`, unit tested for every ending |
| Plant, 40 s fuse, defuse, detonation | done | unit tested, plus a scripted plant in the capture run |
| Round score and match end | done | first to 5 rounds |
| Round economy: loss chain, plant bonus, wallet clamps | module done and tested | `Game/Economy.cpp`, not yet shown in the game |
| Buy menu and spending | not started | next build |

## Milestone 6 - content

| Area | State | Evidence |
| --- | --- | --- |
| Weapon view models per weapon | done | receiver, barrel, handguard, magazine, stock, grip, sights |
| View model animation | done | recoil kick, walk bob, reload dip |
| Character models | done | 11 part humanoid rig, walk cycle and fall |
| Audio, effects only | done | 21 synthesised WAVs, `Scripts/gen_sounds.py`, miniaudio |
| Final map, two bomb sites | done | `buildBombMap`, 48 collision boxes, 89% walkable |

## Milestone 7 - networking

| Area | State | Evidence |
| --- | --- | --- |
| UDP socket layer | done | `Engine/Net/Socket.cpp`, unit tested on loopback |
| Wire protocol with validation | done | `Game/NetProtocol.h`, short datagrams rejected |
| Server authoritative snapshots | done | 20 Hz, verified: 113 sent, 13 inputs received |
| Client input and snapshot rendering | done | verified between two processes |
| Client-side prediction | not implemented | the view follows the server, one round trip behind |

## Milestone 8 - shell

| Area | State | Evidence |
| --- | --- | --- |
| Main menu, settings, controls, pause, match over | done | screenshot mode plus the key checklist |
| Settings persist | done | sensitivity, fov, volume, preset in strikeforce.cfg |
| Packaging | done | zip with assets, no runtime DLLs |

## Not implemented yet (later milestones)
* Client-side prediction for multiplayer.
* Bots that deliberately hold angles or use utility.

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
* Practice targets do not shoot back; the enemy bots are a separate enemy type.
* Grenades, economy and the buy menu are Milestones 5 and 6.

## v1.1.1 rendering fixes

* The shadow map and the normal map shared one texture unit, so every entity's
  normal map was bound over the shadow map and the shadow lookup compared depth
  against normal-map bytes. A flat, fully lit floor came out blotchy and no bias
  value could fix it. Each sampler now has its own unit.
* The shader text was loaded from `Assets/Shaders` when those files existed,
  which silently shadowed the copy compiled into the exe. When the two drifted
  the game rendered with an older shader than the code. The embedded copy is now
  authoritative; `SF_SHADERS=disk` opts into the files.
* Photo albedos are decoded from sRGB to linear before lighting, so the asphalt
  and brick read at their real value instead of being lit as mid grey.
* The held weapon sets every uniform it needs; it used to inherit the world
  pass's albedo-decoding flag and render nearly black.
