STRIKEFORCE v2.0.0

ONE COMBAT SYSTEM, AND A BUILD THAT CAN NAME ITSELF

Two things in this build. The first is a correctness fix you cannot see
directly but will feel: your weapon now behaves the same way whatever it hits.
The second is the version number, which every build until now got wrong.

COMBAT IS ONE SYSTEM NOW

Before this, practice targets and bots were hit by two different pieces of
code. A target took pellet spread, damage falloff and a headshot multiplier. A
bot took one ray straight down the middle and one flat number, once per trigger
pull. So the same shotgun could hit a target eight times and a bot once, and a
headshot on a bot did nothing extra.

Now there is one resolver. Every body in the world - target, bot, you - goes
through the same raycast, the same spread, the same falloff, the same head
zone, the same wall blocking and the same friendly-fire rule. Whichever body is
nearest along the pellet takes it.

Consequences worth knowing:

- Bots now take pellet spread and damage falloff like everything else, so a
  shotgun at close range hurts a bot the way it should, and a long shot at
  range hurts less.
- Bots have a head now. Hitting it does the weapon's headshot damage.
- Your teammates block your bullets and take no damage from them. Friendly
  fire is off, but a teammate standing in your line will stop the shot.
- Bot shots at you and at each other go through the same resolver, so nothing
  in the game has a private hit test any more.

VERSION

The window title said v1.4.0, the debug overlay said v1.6.0, the help line said
v0.3 and the startup log said 0.1.0-milestone1, in a release called v1.9.0. That
is why it was impossible to tell which build was on screen.

There is now one version, written once in CMakeLists.txt, generated into a
header, and read by the window title, the debug overlay (F4), the --help
header, the console banner, the startup log and the package filename. A unit
test reads the version back out of CMakeLists.txt, so the project version and
the version the build reports cannot drift apart again.

ALSO

- The debug HUD hint block was printing over your wallet and health in the
  bottom-left corner. Moved clear.
- `--screenshot-screen hud` captures the playing screen with the debug HUD on,
  so any screenshot carries the build's version.

WHAT IS IN THIS BUILD

Everything from v1.9.0, plus the shared combat system and the version fix.

WHAT IS NOT IN IT YET

Bots still fire one fixed damage number from a fixed weapon rather than their
own weapon's damage, fire rate, magazine and reload, and the weapon a dead bot
drops is not necessarily the weapon it was using. That is the next piece of
work.

TESTED

- 1854 unit checks, 0 failures.
- Combat check through the real trigger path: body 25 damage, head 100 (x4),
  shotgun 8 pellets 48 damage, teammate blocked with 0 damage.
- Duel table unchanged from v1.9.0 at all four levels, so bot-to-player
  behaviour is preserved, not just changed:

  RECRUIT  47 shots   7 hits   15%   49 damage
  REGULAR  64 shots  11 hits   17%   99 damage
  VETERAN  81 shots  28 hits   35%  308 damage
  ELITE    90 shots  56 hits   62%  728 damage

- A 120 second simulated match: nine bots, bomb planted and detonated, no
  collision penetration.

REQUIREMENTS

Windows 10 or newer, x64, OpenGL 3.3. Built and tested on a GT 210 class
target: LOW at 1280x720 is the setting to start with.
