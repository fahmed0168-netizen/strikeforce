# Phase 10 - code architecture refactor

## Rules for this phase

A move and a behaviour change never share a commit, and after every extraction the frame
numbers from the phase before have to hold. A refactor that costs draws or milliseconds is a
regression in a phase that should have none.

## Extraction 4: the player system, settings, the frame and the input

`Game/PlayerSystem.cpp`: buying, grenades, weapon drop and pickup, the ground-weapon highlight
and the held weapon models. `Game/Settings.cpp`: the graphics controls and strikeforce.cfg.
`UI/Frame.cpp`: the camera the player sees through, the smoke pass and the order everything is
drawn in. `Game/Input.cpp`: keys and mouse into menus, the console, movement and weapon handling,
plus the scripted walk.

`Game/GameApp.cpp` went from 1801 to 1387 lines.

| | before | after |
| --- | --- | --- |
| cpu_submit p50 | 11.94 - 12.02 ms | 11.88 - 11.98 ms |
| frame p50 | 255 - 256 ms | 256 - 257 ms |
| draws | 19 | 19 |
| triangles | 85,023 | 85,023 |

## Extraction 3: bots, the round and the network session

`Game/BotSystem.cpp` holds bot spawning, the per-step update, bot weapons, their shot resolution,
player damage and the link from bot state to the entity that draws it. `Game/RoundSystem.cpp`
holds the bomb's journey, the shared attack plan, spawns and the round clock.
`Game/NetworkSession.cpp` holds snapshots, remote bodies, prediction and reconciliation.

`Game/GameApp.cpp` went from 3900 to 2243 lines.

| | before | after |
| --- | --- | --- |
| cpu_submit p50 | 11.88 - 11.95 ms | 11.84 - 11.86 ms |
| frame p50 | 255 - 257 ms | 257 ms |
| draws | 19 | 19 |
| triangles | 85,023 | 85,023 |

## Extraction 2: menus and the HUD

`UI/Menu.cpp` holds the menu state and its drawing (item count, labels, values, the graphics
controls, item activation, menu input, the menu and the bindings screen). `UI/Hud.cpp` holds the
buy menu and the heads-up text builder. `Game/GameApp.cpp` went from 5106 to 3900 lines.

| | before | after |
| --- | --- | --- |
| cpu_submit p50 | 11.80 - 11.93 ms | 11.88 - 11.95 ms |
| frame p50 | 256 - 257 ms | 255 - 257 ms |
| draws | 19 | 19 |
| triangles | 85,023 | 85,023 |

The menu and settings screens render identically after the move.

## Extraction 1: the verification passes

`Game/Verification.cpp` now holds everything a build uses to prove itself rather than to play:
the key checks, the bomb, combat, bomb-site, duel, pickup and grenade flows, the tactics and
net checks, the scripted capture input, the console command handler and the screenshot writer.

`Game/GameApp.cpp` went from 7476 to 5106 lines. The shared constants and the two small helpers
that both files use (the view direction and the float formatter) moved to
`Game/GameConstants.h`, so there is still one definition of each rather than a copy in each
file.

Proof that nothing changed:

| | before | after |
| --- | --- | --- |
| cpu_submit p50 | 11.93 - 12.19 ms | 11.80 - 11.93 ms |
| frame p50 | 254 - 257 ms | 256 - 257 ms |
| draws | 19 | 19 |
| triangles | 85,023 | 85,023 |

2038 engine checks and the key, bomb, combat, bomb-site, duel, pickup, grenade, tactics and net
flows all pass.

## Where it ends up

| file | lines | responsibility |
| --- | --- | --- |
| Game/GameApp.cpp | 1387 | startup, screens, the fixed-step loop, the session it owns |
| Game/Verification.cpp | 2356 | every check a build runs to prove itself |
| Game/BotSystem.cpp | 587 | bots: spawn, update, weapons, shots |
| Game/RoundSystem.cpp | 571 | the round, the bomb, the plan, spawns |
| Game/NetworkSession.cpp | 598 | snapshots, remote bodies, prediction, reconciliation |
| Game/PlayerSystem.cpp | 370 | buying, grenades, weapon handling |
| Game/Input.cpp | 245 | keys and mouse, the scripted walk |
| Game/Settings.cpp | 139 | strikeforce.cfg |
| UI/Menu.cpp | 717 | menu state and drawing |
| UI/Hud.cpp | 556 | buy menu and the HUD text |
| UI/Frame.cpp | 238 | camera, smoke and draw order |
| Game/GameConstants.h | 60 | the constants and two helpers the rest share |

GameApp.cpp went from 7476 lines to 1387, and every extraction was its own commit with the frame
numbers measured before and after. The engine's own structure - rendering, animation, physics,
collision, audio, resources - was already split and was left alone, because the spec asks not to
duplicate systems that already exist.
