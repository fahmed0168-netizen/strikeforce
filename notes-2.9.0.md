Phase 10 - code architecture refactor.

Game/GameApp.cpp was 7,476 lines and held the game loop, the player, combat, the bots, the bomb,
networking, the menus, screenshots and every automated check. It is now 1,387 lines and holds
only the app: startup, screens, the fixed-step loop and the session it owns.

Where the rest went, each its own file with one responsibility:

  Game/Verification.cpp   the checks a build runs to prove itself: key checks, bomb, combat,
                          bomb-site, duel, pickup and grenade flows, tactics and net checks,
                          the scripted capture, the console and the screenshot writer
  Game/BotSystem.cpp      bot spawning, the per-step update, their weapons and shots
  Game/RoundSystem.cpp    the round, the bomb, the shared attack plan, the spawns
  Game/NetworkSession.cpp snapshots, remote bodies, prediction and reconciliation
  Game/PlayerSystem.cpp   buying, grenades, weapon drop and pickup, held weapon models
  Game/Input.cpp          keys and mouse into menus, the console, movement, the scripted walk
  Game/Settings.cpp       strikeforce.cfg and the graphics controls
  UI/Menu.cpp             menu state and drawing
  UI/Hud.cpp              buy menu and the HUD text
  UI/Frame.cpp            camera, smoke and draw order
  Game/GameConstants.h    the constants and two helpers the rest share

How it was done: a move and a behaviour change never shared a commit, and after every extraction
the frame numbers were measured again. They hold throughout:

  cpu_submit p50   11.93 - 12.19 ms at the start    11.88 - 11.98 ms at the end
  frame p50        254 - 257 ms                     256 - 257 ms
  draws            19                               19
  triangles        85,023                           85,023

The engine's own split - rendering, animation, physics, collision, audio, resources - was
already there and was left alone, because the spec asks not to duplicate systems that exist.

Tests: 2038 checks, 0 failures, and the key, bomb, combat, bomb-site, duel, pickup, grenade,
tactics and net flows all pass.
