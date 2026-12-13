Phase 5 - advanced tactical bot AI.

What is in the build:

- Shared enemy information: a per-team callout table. A bot that sees an enemy
  reports it, a teammate with no line of sight turns to hold that angle, callouts
  expire after 3 s. Callout range is the difficulty's teamwork lever (RECRUIT 0 m,
  REGULAR 16, VETERAN 26, ELITE 36) and is kept out of the accuracy numbers.
- Breaking contact: below 30% health a bot gives ground away from the enemy it has
  seen for 2.5 s, then re-engages, once per 6 s.
- Repositioning: a bot that has been shot at and lost its target steps 2.5 m off
  the line it was seen on, for 1.2 s, on a 20 s cooldown.
- Cover: a bot under fire or below 60% health moves to the nearest spot where its
  head can see the enemy and its body cannot be seen from it, and fights from there.
- Grenades: smoke covers a pull-back and never lands within 12 m of the site being
  fought over. A flash is thrown only at an enemy the bot knows of but cannot see,
  judged by where the burst will actually land, and only when that burst catches an
  enemy and no teammate. RECRUIT has no grenade judgement at all.
- Defenders hold the approach to their site 9 m off it, split two and one, and the
  hot site comes from their own contacts rather than from the attackers' plan.
- After the plant, attackers hold a ring of points 6-13 m around the bomb with a
  line of sight to it, instead of standing on it.
- Entry: half the attacking side swings wide of the direct line and rejoins at the
  site, so the second contact comes from a bearing the defenders are not holding.

Measured on twelve seeds x 900 s simulated matches, each change against a
like-for-like baseline. Attacker wins went from 22 of 59 rounds at the start of the
phase to 83 of 131 (63%); plant rate 85% to 89%; the post-plant hold ring alone took
defuses from 36 to 29 and attacker wins from 21 to 26.

Checks: sf_tests 2001 checks, --tactics-check 13, --duel-check, --bomb-site-check,
--combat-check, --pickup-flow, --bomb-flow, --grenade-flow, --net-check all pass.

Windows x64, statically linked runtime, shaders compiled in, no external files
beyond Assets. OpenGL 3.3.
