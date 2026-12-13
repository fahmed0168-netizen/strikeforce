# STRIKEFORCE 2.13.1 — maps and game modes

Fixes on 2.13.0, both found in the deathmatch frame:

- The debug overlay labelled any target that was not the player "sees ally". A bot
  only ever targets a body on a different team, so the label was wrong in every
  mode; it reads "sees enemy" now.
- Free for all lined every bot up on the attacking side's spawn slots 1.4 m
  apart, so a match opened with three bots inside a metre of each other. Bots now
  take all ten of the map's slots in deathmatch, and every spawn is snapped to
  walkable ground, which also fixes the 5v5 benchmark refusing to run when a
  derived spawn landed inside cover.


Phase 14 of the master specification.

## Maps

Two match maps, chosen by a map table that the command line, the menu and the
checks all read:

- **Yard** — the original, unchanged.
- **Foundry** — 72 by 56 m. A furnace block 18 by 14 in the middle with a 4 m gap
  on each side, a lane down each flank, a walkway along the east wall reached by a
  stair, bomb sites at either end of the furnace, cover placed by what it
  protects, four lamps and overhead roofs. 53 collision boxes, navmesh 87%
  walkable, nine bots plant and win rounds on it.

Each map carries its own collision geometry, navmesh bake, ten spawn slots, two
bomb sites, lighting, textures, cover and routes. Bots spawn from the map's slots,
so a map places its own ten bodies.

Map selection: the settings page has a **Map (restart)** row, and `--map <id>`
takes the same id on the command line.

## Deathmatch

A second game mode on the same match framework, not a second copy of the game:

- Free for all: every bot is its own team, so every other body is an enemy.
- Match length of 5, 10 or 15 minutes, set on the settings page.
- Kills tracked per body, with the leader shown on the HUD and the result on the
  match-over screen.
- Respawn three seconds after death, at whichever of the map's ten spawns is
  farthest from a living body.
- Four weapons placed on the map for pickup at the start, on top of what bodies
  drop when they die.
- Its own HUD: mode, clock, your kills, the leader's kills, and no bomb, no side
  label, no buy phase, no economy.
- Defusal is untouched and still plays exactly as it did.

Mode selection: the settings page has a **Game mode** row, and `--mode
defusal|deathmatch` does the same from the command line.

## Checks

`sf_tests` 2114 checks, no failures. Tactics clean on both maps, including twelve
new deathmatch checks. Bomb flow, net check, pickup flow, grenade flow and both
bot route checks pass on Yard. A 90 s simulated match plays two rounds on each
map, and a 300 s deathmatch ends on the clock with the winner's kill count.

## Known gap

Bots do not take Foundry's walkway. A bot sent to it walks to the foot of the
stair and stops; the player can walk up it and along the deck. Every other route
on the map, both bomb sites and both lanes, works for bots. Foundry's bot route
check reports four of six legs for that reason.
