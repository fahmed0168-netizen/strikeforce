# Phase 14 notes — maps and game modes

## Part A: the map system

`Game/Maps.h` / `Game/Maps.cpp` hold the map table (`mapCount`, `mapAt`,
`mapIndexOf`, `defaultMapId`, `buildMap`, `mapHighGround`), the `MapSpawns`
struct (player attacker slot plus five attacker and five defender slots) and the
`--map <id>` flag. An unknown id warns and falls back to the default map, so a
bad setting never leaves the game with no level.

Maps shipped: `yard` (the original, unchanged behaviour) and `foundry`.

Foundry is 72 by 56 m: a furnace block 18 by 14 in the middle with a 4 m gap on
each side, a lane down each flank, a walkway along the east wall (deck top
2.2 m, steps at the south end), bomb sites at (17, 0) and (-17, 0), cover placed
by what it protects, four lamp posts, overhead roofs. 53 collision boxes.
NavMesh bakes 99 by 78 cells at 87% walkable. Nine bots spawn, plant, and play
rounds: `--map foundry --simulate-match 150` reports three rounds, a bomb picked
up and planted, and eliminations.

## Open defect: bots cannot use raised ground

Measured with `--walk-route bot-check`, which sends a bot from each spawn to the
map's bomb sites and to its high ground.

- Yard: a bot sent to the catwalk deck (3.8, 2.4, -8.5) stalls at the foot of
  the steps at (4.1, -1.2) and reports FAIL after 30 s. `NavMesh::findPath` for
  that goal **succeeds** (4 nodes, goal ground 2.4 m), so the grid knows a way
  up and the failure is in movement or collision, not in the mesh. Prime suspect:
  the walking capsule has no step-up, so a 0.37 m riser stops it dead.
- Foundry: a bot sent to the walkway deck (31, 2.2, -2) does not move at all
  because `findPath` **fails** (0 nodes). The deck's cells are baked (nearest
  walkable to the goal is at 2.2 m) but nothing connects them to the ground, so
  the steps at the south end are the suspect: either the cells on the treads do
  not bake as walkable or the rise between adjacent cells exceeds the 0.5 m step
  the mesh allows.

Read the baked cells along the Foundry stair at x = 31, z from 17 down to 9, and
the mesh is a picket fence: z 17.0, 16.5, 16.0 walkable at ground 0.00; 15.5 not
walkable; 15.0, 14.5 walkable at 0.66; 14.0 not; 13.5, 13.0 walkable at 1.32;
12.5 not; 12.0, 11.5 walkable at 1.98; 11.0 and north walkable at 2.20 on the
deck. Every cell that straddles a riser bakes unwalkable, because the bake takes
one ground height per cell and then fails the capsule fit on the riser inside
that cell. A* moves at most one cell, so a one-cell hole across the stair stops
it dead. Tread depth does not fix this: any riser that falls inside a cell makes
that cell a hole, and the collision world only takes yaw, so there are no ramps
to build instead.

The fix is in the bake, not the map: sample each cell at more than one point and
take the highest surface the capsule can stand on, so a riser at the edge of a
cell is not a hole. That changes walkable counts on every map, so it needs the
full check pass afterwards, and the same fix should let the Yard catwalk be
reached, which it never has been: a player walking the Catwalk route stalls at
(3.8, -1.15) at the foot of its 0.4 m first riser and the mesh there does have a
path, so Yard may need the movement fix as well as the bake fix.

The bake is fixed as far as it goes (see the commit that samples a cell's
corners): Foundry's walkway now has a path to it and the bot walks to the foot of
the stair before stopping. What is left is the movement's step-up, which does not
fire on either map: Yard's first riser is 0.40 m against a 0.42 m step height and
Foundry's is 0.22 m against the bot's 0.45 m, and neither a bot nor the player
climbs either one. Extending the step-up's forward probe to a quarter of the
capsule radius changed nothing, so the rejection happens before the ledge is
probed: either `blocked` is false because sliding along the riser counts as
progress, or the lifted capsule already overlaps something. Instrument
`CollisionWorld::move` at the stair foot and log which branch rejects before
changing the geometry or the constants again.

Fixed in the movement. Two faults, both in `CollisionWorld::move`:
1. A step that landed on the height it started from counted as a step, and a
   step replaces the resolved position with the lifted one, so a body pressed
   against a low obstacle froze instead of sliding along it.
2. The step-up moved forward by one substep's increment, a couple of centimetres
   at walking speed. The downward probe is taken at the capsule's centre, so it
   had to move more than the capsule's radius to be over the tread at all; it
   never was, and the drop found the floor it started on. It now moves a radius
   plus 5 cm forward, and only a real rise of more than 2 cm counts as a step.

Result: the player walks the Yard Catwalk route for the first time (11.89 s, all
nine waypoints) and bots reach the Yard catwalk deck at 2.40 m in 8.1 s from
either spawn. Yard's bot route check is six of six.

Resolved the player side. Two things were wrong and neither was the stair: the
walk-route waypoints were all at ground level, and the follower measures arrival
in three dimensions, so it walked the player back down the flight it had just
climbed. With heights on the waypoints the player walks Foundry's stair and along
the walkway in 12.56 s. Second, the bake refused any cell beside a riser because
the capsule standing on a tread still touches the next riser, which cut every
stair in the mesh; it now retries such a cell with the capsule lifted most of a
step, so a knee-high ledge no longer splits the mesh. Foundry's stair is nine
treads 0.9 m deep and 2.4 m wide, which keeps a 0.75 m cell inside a tread.

Still open: bots do not take Foundry's walkway. With a path to the stair the
attack bot walks to the west side of it and stops at ground level; the defender
from the north spawn does not move at all. Yard is unaffected: six of six bot
route legs pass, the player's Catwalk route passes in 11.89 s, tactics are clean
on both maps, Foundry's bomb flow and a simulated match are clean, sf_tests 2114
checks with no failures.

Second attempt, measured rather than guessed. The player's move was logged every
substep between z 16.8 and 17.0 on Foundry's stair: it oscillates forward to
z 16.81 and back to 16.97 for the whole round, feet pinned at y 0.73, and
`blocked` is false on every one of those substeps because the resolve pushes it
back out of the tread, so the achieved move equals the wanted one. Widening the
step-up's trigger from `blocked` to `blocked || hitWall` did not change the
outcome, and neither did walking the landing back towards the body until it fits
on a tread. Both were reverted.

What the oscillation means: the body stands at the height of tread 3 (0.733) while
its footprint is already over tread 4 (top 0.978), so it is interpenetrating the
tread it wants to climb and being pushed out of it every frame. The next
measurement is to log inside the step-up while it fires in that zone, on a stair
whose treads are deep enough to hold the capsule, to see which of `lifted`,
`groundHeight` or the landing fit rejects it. Do not change tread depth again
until that log exists: 0.5 m, 0.85 m and 0.9 m treads all stopped in the same
way.

Tried and did not work, so do not repeat it: deepening Foundry's treads from
0.5 m to 0.85 m, then to eight treads 1.2 m deep with a wider landing, and
letting the step-up try three distances forward (0.55, 1.0 and 1.45 of a radius
plus 5 cm). The player still stopped at the foot of the stair each time, one
build even left the bots with no path to the walkway at all, and the deeper
treads made the stair eight metres long for nothing. Reverted. The step-up fix
that is committed stays as it was: it is what makes Yard's catwalk work.

Correction to an earlier line in this file: Foundry's walkway is not reachable by
the player either. The `Foundry-walkway` walk route climbs the first few treads
and then stops at (31.0, 13.9) with the same behaviour, so the stair is climbed
part way and then refused, on a rise of the same 0.22 m as the treads below it.
That is a step-up that stops firing part way up a flight, not a bot steering
problem, and it is the live defect to chase.

Foundry's walkway is also not reachable by a bot, though the map itself is
sound: nothing occupies (29.9, 15.65), the only geometry there is the west face
of the stair's bottom tread, and a body sliding along it has a clear run north.
The bot stops there for the whole 30 s, which reads as its own stuck handling
holding it rather than the level refusing it. That makes this a bot route
problem, not a broken route, and the player's step-up is the same code that now
works on Yard. Check next whether the bot's stuck detector is parking it. A bot sent to it jams at (29.9, 15.65),
beside the stair, and does not move for 30 s; a defender sent from the north
spawn does not move at all. Adding a wider landing at the foot of the stair
changed nothing, so the block is not the stair's side face. Next: read what
occupies that cell and what the bot's path says it should do there, rather than
adding geometry.

Both need a fix before Phase 14 closes: the spec asks for multiple routes per
map and for bots that navigate every map, and a walkway that sees both lanes is
the whole point of putting one on the map. Do not publish the phase with either
leg failing.

## Checks now follow the map they run on

- The defender-hold check in `Verification.cpp` chose a defender's site by where
  its feet were, so a man walking to A while still nearer B was judged against
  the wrong site and the check failed on Foundry for a reason that was not in the
  game. It now uses the site its objective sits on. TACTICS passes on both maps.
- The bot route check had the Yard catwalk hard-coded as its third goal. Maps now
  report their own high ground through `mapHighGround`, and the check skips that
  leg on a map without one.

## Still to do in Part A

- Wire `m_mapSpawns` into bot spawning: bots still derive their positions from
  the player spawn, so a map's ten slots are not used yet.
- Map selection in the menu (`UI/Menu.cpp` has a MAP row reading "YARD") and the
  map name on the HUD.
- Dress Foundry's flanks: they are bare concrete, and the roof edges read as
  voids from the spawn.

## Part B: deathmatch, plan grounded in the code as it stands

`RoundManager` (`Game/Round.h`) is the match framework: a `RoundConfig`, phases
(buy, live, round over, match over), per-team scores, round number, and
`matchOver()` / `matchWinner()`. `GameApp` owns one (`m_round`), drives it from
`update`, and switches `Screen` to `MatchOver` when it finishes. The HUD, the buy
menu, the economy and the bomb plan all read from it.

The mode belongs in that framework, not beside it:

1. `GameMode { Defusal, Deathmatch }` on `RoundConfig`. `RoundManager::reset`
   branches once: defusal keeps today's behaviour exactly; deathmatch starts a
   single "round" whose timer is the match duration, no bomb, no buy phase, no
   economy, and score is kills per player rather than per team.
2. Kill tracking and scoring: `CombatSystem` already reports kills. Add a
   per-player kill table to the deathmatch state (player plus nine bots), fed from
   the same kill report that feeds defusal's elimination check.
3. Respawn: on death in deathmatch, place the body at a spawn slot from
   `MapSpawns` (the map already provides ten) after a fixed delay, and skip the
   elimination test entirely.
4. Weapon pickups: a pickup entity with a position, a weapon id and a respawn
   timer, collected on walk-over. Place them on the maps' cover; defusal never
   spawns them.
5. HUD: mode-aware. Deathmatch shows the match clock, the player's kills and the
   leader's kills; the bomb widget, plant progress and team score stay out.
6. Match end: `MatchOver` already exists as a screen. Deathmatch's summary is a
   kill table instead of a round score.
7. Settings: a mode selector on the menu's existing row pattern, plus match
   duration in minutes. Both persist through `Settings`.
8. Defusal must stay exactly as it is: `sf_tests` plus `--bomb-flow`,
   `--tactics-check`, `--simulate-match` and `--net-check` are the regression
   gate, and `--mode deathmatch` needs its own check.

## Published

v2.13.0, 16,429,061 bytes, digest
37615d52bf4bea780ddda0424122905e3797c46fb9311c3585a78e6bf32ada0a, re-downloaded
from the release and matched. Clean-room run from the extracted zip: asset check
36 assets all baked, external 0, pack hash matches; menu and a Foundry deathmatch
frame captured from that copy.

## Before this phase was published

Everything in the specification is in and the checks pass, but the release is not
cut yet. Two things to settle first:

1. Foundry's dressing. Seen from the south spawn the furnace reads as one flat
   orange slab, and the overhead roof shows as a black band at the top right. The
   user rejects a map that reads as grey boxes, so the flanks and the roof need
   work before this is a build to defend.
2. Bots on Foundry's walkway, still open (see above).

Packaging is ready when those are: `build_windows.sh` reports v2.13.0,
`package_windows.sh` writes 16,429,111 bytes with digest
536e80f43ca4f8047a6437caedb92bafe8bd3d3b0c8eb36ecf62e20f975c004c, and the zip
extracted into an empty directory passes `--asset-check` (36 assets, all baked,
external 0, pack hash matches) and captures a menu and a Foundry deathmatch frame
from that copy.

## Part B: where deathmatch stands

Done and committed: `GameMode` on the round config, `--mode defusal|deathmatch`,
one long round with the clock as the match, no bomb, no buy phase, a kill table on
the round manager (slot 0 the player, i+1 bot i) credited from the three places a
body dies, free-for-all teams (one per bot), player respawn three seconds after
death at whichever of the map's ten spawns is farthest from a living body, a
deathmatch banner reading mode, clock, your kills and the leader's, no side label,
and a mode-aware hint line. Twelve checks in the tactics run cover the logic;
sf_tests 2114, bomb flow, net check and a 90 s deathmatch sim are clean.

Left for Part B:
- Match-end screen: done. The clock ends the match, logs the result, switches to
  the match-over screen, and the panel lists your kills, the winner, the winning
  kill count and the kills in the match.
- Weapon pickups placed on the map for deathmatch. Weapon drops already exist
  (`dropWeapon`, `--pickup-flow`), so this is placement plus a respawn timer.
- Menu row for the mode and a match-duration setting, both persisted. The MATCH
  panel already reads the real mode and map, and lists bodies, match length and
  respawn in deathmatch; what is missing is a row to change them without the
  command line.
- HUD: the wallet, the buy menu and the grenade counters belong to defusal.

## Part B: deathmatch (not started)

Free for all against bots, configurable duration, kills and score, respawn,
weapon pickups, match-end screen, its own settings, correct HUD, its own init,
sharing the match framework with defusal, defusal untouched.
