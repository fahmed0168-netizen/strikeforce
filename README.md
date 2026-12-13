# STRIKEFORCE

An original tactical first-person shooter with a custom OpenGL 3.3 engine.
The version is 2.10.0; the executable prints it in its window title, in the debug
overlay (F4) and at startup, so a build can always name itself.
Yard defaults to 5v5: you and four allies against five defenders. No Counter-Strike assets, maps, sounds, models or
code are used. See [asset credits](CREDITS.md) for the CC0 textures, recorded
sounds and imported rifle model.

## Requirements

* Windows 10 or newer, x64.
* A graphics driver that supports OpenGL 3.3 core (NVIDIA GeForce 210 / GT 218 class
  hardware is the compatibility target).
* No runtime DLLs are needed: the C++ runtime, the windowing library and every other
  dependency are linked statically into `STRIKEFORCE.exe`.

## Running

Unzip anywhere and run `STRIKEFORCE.exe`. The build writes `strikeforce-log.txt` next to
the executable; if anything fails at startup, that file says what.

### Controls

| Input | Action |
| --- | --- |
| `W` `A` `S` `D` | Move |
| Mouse | Look |
| `Shift` | Sprint |
| `Space` | Jump |
| `Ctrl` or `C` | Crouch |
| Left mouse | Fire |
| `R` | Reload |
| `1`-`7` | Pistol, rifle, SMG, shotgun, sniper, machine gun, knife |
| `Q` / `E` | Cycle weapons (E only when the bomb is not in reach) |
| `F1` `F2` `F3` | Quality preset LOW / MEDIUM / HIGH |
| `F4` | Toggle the debug HUD |
| `F11` | Fullscreen |
| `F12` | Screenshot (PNG next to the executable) |
| `E` | Pick up the dropped bomb, plant it on a site, or defuse it (hold) |
| `G` | Drop the bomb you are carrying |
| `B` | Buy menu, during the buy phase |
| `Esc` | Pause menu |
| `` ` `` | Developer console (`help` lists the commands) |

### Match

Two bomb sites, five attackers against five defenders, six rounds before the sides
switch and first to seven wins. Each round starts with a fifteen second buy phase,
then 1:55 to plant. The bomb sites are the marked plates in the two rooms at the
north end of the map.

You start on the attacking side carrying the bomb. Press `G` to drop it and `E` to
pick it back up, then hold `E` on a site to plant it; once the bomb is down a 40
second fuse runs and the round clock stops mattering. Rounds end by wiping a team,
by detonation, by defuse, or by the clock running out with no bomb down. A dropped
bomb keeps the round clock running, so losing it is a real cost.

After six rounds the sides switch: you defend, an enemy carries the bomb, and both
squads keep the score they earned. Halftime resets the wallet and the loadout.

Money is awarded per round: a win pays 3250 to 3500 depending on how it was won, a
loss pays a bonus that climbs 1400, 1900, 2400, 2900 to a cap of 3400 for each round
lost in a row, and the attacking team keeps 800 for planting even if the round is
lost. Kills pay 300. Spend it in the buy phase with `B`.

### Multiplayer

```
STRIKEFORCE.exe --server 27015            # host
STRIKEFORCE.exe --connect 192.168.1.20    # join
```

The server runs the match; the client sends its input and renders the snapshots it
receives. There is no client-side prediction, so on a LAN the view follows your own
movement with one round trip of delay.

Three enemy bots patrol the level, hunt by sight and by the sound of your gun, take
cover behind the level geometry and shoot back. The console command `bots <0-9>`
changes how many are in the level; `--bots N` does the same on the command line.
`--bots 9` starts with four allies and five defenders for a 5v5 including the player.
| `Esc` | Release the mouse, or quit when the mouse is already released |

Weapons are data driven: `Assets/Data/weapons.wpn` holds one block per weapon (damage,
fire mode, fire interval, magazine, reserve, reload time, spread, movement spread,
recoil, pellet count, range, damage falloff, cost). Edit that file to rebalance; the
game reads it at startup and logs how many weapons it loaded. Firing is hitscan against
the level and the practice targets, with distance falloff, headshot multipliers, recoil
and a kill feed.

The player is a capsule that collides with the level: gravity, jumping, crouching with
head-room checks, step-up onto low ledges and sliding along walls. The spawn faces the
movement test course: three steps up to a raised deck with a solid back wall, and a low
tunnel to the right that only fits a crouched player.

## Building

### Windows (cross compiled from Linux)

The build uses llvm-mingw and CMake:

```bash
export SF_LLVM_MINGW_BIN=/path/to/llvm-mingw/bin
./Scripts/build_windows.sh
```

The executable and its `Assets` folder end up in `build/windows/`.

### Native toolchain

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
```

On Windows use MinGW-w64 or MSVC with CMake 3.16 or newer. The engine also builds a
windowless verification binary on Linux (EGL surfaceless context) used by the automated
render checks:

```bash
./Scripts/build_linux.sh
./build/linux/sf_tests
LIBGL_ALWAYS_SOFTWARE=1 ./build/linux/STRIKEFORCE --capture-frames 420 --capture-dir /tmp/shots
```

### Tests

`sf_tests` covers the maths helpers, the fixed-step clock, the scene/entity table, the
camera, frustum culling, the quality preset table, capsule collision (push-out, no
tunnelling at 60 m/s, ground detection, step-up, wall blocking), the player controller
(gravity, jumping, landing, crouch head-room, movement states), frame-rate independence
and a twenty second run that drives the player into every wall and asserts the capsule
never ends a step inside geometry. Combat coverage: weapon data loading, damage falloff,
headshot multipliers, fire-rate limits, reload accounting, weapon switching, hitscan
hits on body and head, walls blocking shots, dead targets respawning and spread growing
with movement speed. Run it after every change.

## Layout

```
Engine/Core         logging, time, fixed-step clock, file system helpers, maths
Engine/Physics      axis aligned brush world and capsule move-and-slide
Engine/Platform     window and input (GLFW on Windows, EGL offscreen for verification)
Engine/Graphics     shaders, meshes, textures, camera, frustum
Engine/Renderer     forward renderer with sun shadow map, procedural sky, debug overlay
Engine/Resources    GPU mesh and texture ownership
Engine/Scene        entity table with transform and mesh renderer components
Engine/Debug        frame statistics and the developer console
Game                game loop, player controller, the test arena and movement course
Client              entry point
Assets/Shaders      GLSL 330 shaders (identical copies are embedded in the executable)
Assets/Textures     HUD font atlas
Tests               headless unit tests
Scripts             build scripts and the generated-resource generators
```

## Third party code

See `LICENSES/THIRD_PARTY.md`. GLFW, GLM, stb, GLAD and the DejaVu font are used under
their respective permissive licences.
