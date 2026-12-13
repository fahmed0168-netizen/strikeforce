# STRIKEFORCE

An original tactical first-person shooter with a custom OpenGL 3.3 engine.
The version is 2.11.0. One version string is generated from `CMakeLists.txt` into
`Core/Version.h`, and the window title, the debug overlay (F4), the startup log and
`--version` all print it, so a build can always name itself.

Yard is a 5v5 defusal map: you and four allies against five defenders. No Counter-Strike
assets, maps, sounds, models or code are used. See [asset credits](CREDITS.md) for the CC0
textures, recorded sounds and imported rifle model.

## Requirements

* Windows 10 or newer, x64.
* A graphics driver that supports OpenGL 3.3 core. The compatibility target is an
  NVIDIA GeForce 210 class card on a Core 2 Duo E8400 with 8 GB of RAM, and the default
  LOW preset is tuned for it: 1280x720, no MSAA, no shadow pass at all, no anisotropy, two
  point lights, particles and effects off.
* No runtime DLLs are needed: the C++ runtime, the windowing library and every other
  dependency are linked statically into `STRIKEFORCE.exe`.

The LOW preset is the one that has been measured on this project's software renderer.
MEDIUM and HIGH are implemented and selectable, but they have not been run on real
GT 210 hardware.

## Running

Unzip anywhere and run `STRIKEFORCE.exe`. The build writes `strikeforce-log.txt` next to
the executable; if anything fails at startup, that file says what. The game needs nothing
outside the folder it ships in: the map, weapons, sounds and textures are inside the
executable, and the `Assets` folder in the package is the loose copy the game prefers
when it is present.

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
| `E` | Pick up the bomb, plant it on a site, defuse it (hold), or pick up a dropped weapon |
| `G` | Drop the bomb you are carrying |
| `B` | Buy menu, during the buy phase |
| `F1` `F2` `F3` | Quality preset LOW / MEDIUM / HIGH |
| `F4` | Toggle the debug HUD |
| `F11` | Fullscreen |
| `F12` | Screenshot (PNG next to the executable) |
| `Esc` | Pause menu, or release the mouse |
| `` ` `` | Developer console (`help` lists the commands) |

### Match

Two bomb sites, five attackers against five defenders, six rounds before the sides switch
and first to seven wins. Each round starts with a fifteen second buy phase, then 1:55 to
plant. The sites are the marked plates in the two rooms at the north end of the map.

You start on the attacking side carrying the bomb. Press `G` to drop it and `E` to pick
it back up, then hold `E` on a site to plant; once the bomb is down a 40 second fuse runs
and the round clock stops mattering. Rounds end by wiping a team, by detonation, by
defuse, or by the clock running out with no bomb down. A dropped bomb keeps the round
clock running, so losing it is a real cost.

After six rounds the sides switch: you defend, an enemy carries the bomb, and both squads
keep the score they earned. Halftime resets the wallet and the loadout.

Money is awarded per round: 3250 for a win by elimination and 3500 for a win by
detonation or defuse, a loss bonus that climbs 1400, 1900, 2400, 2900 to a cap of 3400 for
each round lost in a row, and the attacking team keeps 800 for planting even if the round
is lost. Kills pay 300. Spend it in the buy phase with `B`.

### Bots

Nine bots fill a default 5v5: four on your side and five against you. They patrol, hunt by
sight and by the sound of gunfire, take cover, hold angles off the bomb sites, rotate when
their own contacts tell them to, retreat below 30% health, call contacts to each other, and
after a plant they hold a ring around the bomb instead of standing on it. Their utility use
is judged by where a flash or a smoke would land, and they keep smoke off the site they are
attacking.

Four difficulty levels ship: RECRUIT, REGULAR, VETERAN and ELITE, set in the menu or with
`--difficulty`. Accuracy, reaction time, teamwork (callout range) and how much they spend
all move with the level. REGULAR is the default.

The console command `bots <0-9>` changes how many are in the level; `--bots N` does the
same on the command line.

### Audio

Sound is positional: every sound is attenuated by distance from the listener with a fade
to silence at its limit, and panned by the angle between the listener's facing and the
source, so a bot firing behind you is quieter and off-centre compared with one in front.

### Weapons

Weapons are data driven: `Assets/Data/weapons.wpn` holds one block per weapon (damage,
headshot multiplier, fire mode, fire interval, price, magazine, reserve, reload time,
spread, movement spread, recoil, pellet count, range and damage falloff). Edit that file to
rebalance; the game reads it at startup and logs how many weapons it loaded, and falls back
to the copy baked into the executable if the file is missing. Firing is hitscan against the
level, the bots and any dropped weapon on the ground, with distance falloff, headshot
multipliers, recoil and a kill feed. Bots buy their own weapons from the same database and
drop them where they fall; walk over one and press `E` to take it.

### Multiplayer

```
STRIKEFORCE.exe --server 27015            # host
STRIKEFORCE.exe --connect 192.168.1.20    # join
```

The server runs the match and the client sends its input. The client predicts its own body
and replays it against each snapshot, and `--net-check` measures that replay error rather
than assuming it is small. What is not there yet: other players' bodies are interpolated
from snapshots with no lag compensation, so a high-latency client sees them late; there is
no matchmaking, no server browser and no chat; and the connection is unencrypted UDP meant
for a LAN.

## Building

### Windows (cross compiled from Linux)

The build uses llvm-mingw and CMake:

```bash
export SF_LLVM_MINGW_BIN=/path/to/llvm-mingw/bin
./Scripts/build_windows.sh
./Scripts/package_windows.sh
```

The executable and its `Assets` folder end up in `build/windows/`; the package script writes
`STRIKEFORCE-v<version>-win64.zip`.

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

### Checks

`sf_tests` is the headless suite: 2061 checks over the maths helpers, the fixed-step clock,
the scene table, the camera and frustum, the quality presets, capsule collision against the
brush world (including the collision broadphase counts), the player controller, weapon data
loading and falloff, hitscan against bodies and walls, the economy and buy menu, the round
and bomb state machine, the bomb plan, squad intel, bot loadouts, the navmesh, the net
protocol, the glTF importer, the JSON parser, the generated version and the embedded asset
pack. Run it after every change.

The game itself also has headless flows that drive the real simulation, each exiting
non-zero on failure: `--combat-check`, `--bomb-flow`, `--bomb-site-check`, `--tactics-check`,
`--duel-check`, `--pickup-flow`, `--grenade-flow`, `--net-check`, `--net-predict`,
`--asset-check`, `--walk-route bot-check`, and `--benchmark-5v5` for the frame numbers.
`--asset-check` compares every asset baked into the executable with the loose file of the
same name when one exists, and proves the embedded copy on its own when none does.

## Layout

```
Engine/Core         logging, time, fixed-step clock, file system helpers, maths, version
Engine/Physics      axis aligned brush world, capsule move-and-slide, collision broadphase
Engine/Platform     window and input (GLFW on Windows, EGL offscreen for verification)
Engine/Graphics     shaders, meshes, textures, camera, frustum
Engine/Renderer     forward renderer with sun shadow map, procedural sky, debug overlay
Engine/Audio        miniaudio mixer, positional playback, procedural fallbacks
Engine/Resources    the generated asset pack and the GPU mesh/texture ownership
Engine/Scene        entity table with transform and mesh renderer components
Engine/Debug        frame statistics and the developer console
Game                game loop split into systems: player, bots, rounds, network, settings
UI                  menu, HUD and overlay drawing
Client              entry point and command line
Assets              the loose copy of the data the executable also carries baked in
Tests               headless unit tests
Scripts             build, package and the generated-resource generators
```

## Third party code

See `LICENSES/THIRD_PARTY.md`. GLFW, GLM, stb, GLAD, miniaudio and the DejaVu font are used
under their respective permissive licences.
