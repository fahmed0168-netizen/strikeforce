# Phase 5 — advanced tactical bot AI

Status: **in progress**. Four parts committed; the phase is not finished and no
release is cut from it.

His document asks for combat intelligence (detection, reaction, natural aiming,
repositioning, retreating, cover), team coordination (coordinated groups, shared
enemy information, site rotations, defensive positioning, communication, teammate
awareness, group movement), tactical behaviour (holding angles, watching routes,
protecting sites, supporting teammates, responding to activity, repositioning
after engagements, cover) and grenade intelligence, with difficulty expressed as
judgement rather than impossible aim.

## What is there now

**Shared enemy information (`Game/SquadIntel.h/.cpp`)**

- A small, time-limited table of callouts per team. A bot that sees an enemy
  reports the position; a teammate with no line of sight of its own asks for the
  freshest callout in earshot and turns to hold that angle.
- Callouts expire after 3 s, a reporter's own sighting replaces its earlier one, a
  full table drops the oldest, and a bot never treats its own report as news.
- `Bot::noteTeammateContact` moves the eyes only. It is applied after movement, so
  a bot walking somewhere does not throw the angle away; the feet are still the
  bot's own decision.

**Teamwork as a difficulty lever**

- Callout range comes from the difficulty row: RECRUIT 0 m (fights alone, acts only
  on what it can see), REGULAR 16 m, VETERAN 26 m, ELITE 36 m.
- It is deliberately kept out of the accuracy numbers. A unit test pins REGULAR's
  aim spread at 4.2 degrees so this cannot quietly turn into an accuracy change.

**Breaking contact**

- New RETREAT state: below 30% health with an enemy seen or just seen, a bot gives
  ground away from that enemy for 2.5 s and then re-engages, once per 6 s cooldown
  so it does not spend the round running.
- Retreating had to be added to the movement gate as well, or the state would have
  been a label with no legs.

## Measured

| check | result |
| --- | --- |
| `sf_tests` | 2001 checks, 0 failures (7 new: callout ageing, freshness, earshot, overflow, a bot turning to a callout it cannot see, the difficulty ladder, breaking contact) |
| `--tactics-check` (new) | 5 checks, 0 failures |
| `--duel-check` | unchanged: RECRUIT 122/9/7.4%, REGULAR 102/16/15.7%, VETERAN 108/30/27.8%, ELITE 148/80/54.1% |
| `--bomb-site-check` | 0 failures, unchanged |
| `--simulate-match 60` | round ends on a defuse, 140 bot shots, 122 damage to the player |
| `--net-check` | 36 checks, 0 failures |
| `Scripts/net_two_process_check.sh` | 13 checks, 0 failures |
| `--combat-check`, `--pickup-flow`, `--bomb-flow`, `--grenade-flow` | 0 failures each |

`--tactics-check` in detail, through the real match loop on the real map:

- a Veteran bot hurt to 20 health broke contact, gave 6.8 m of ground (9.8 m →
  16.6 m from its enemy) while still firing, then re-engaged
- a third teammate that could not see the enemy had its yaw turned 197 degrees by
  the callout while its own eyes reported nothing

**Grenade intelligence (smoke only)**

- `Bot::wantsSmoke` is true only when there is something worth covering: a sighted
  enemy at 6-30 m while the bot is breaking contact or reloading. Any other time a
  grenade is one thrown for the sake of throwing one.
- The throw comes from that bot's own eye along its own line, one smoke per bot per
  round. Flash grenades for bots are not done.

**Balance note.** Bots smoking when they are losing a trade is new behaviour in a
match. In the 60 s REGULAR match: bot shots 140 -> 184, damage to the player 122 ->
133, bot accuracy 3.6% -> 2.2%, and the round now ends by elimination instead of a
defuse. The duel table is unchanged. This is the first Phase 5 change that moves how
a match plays and it is the user's to accept.

## Still to do in this phase

- Coordinated attacking groups: attackers currently follow the carrier to the plan's
  site, which is grouping of a sort, but there is no entry timing or split.
- Defensive angle holding: defenders walk to the site rather than to a hold point
  that covers its approaches.
- Site rotations in response to enemy activity, rather than the fixed 2:1 split.
- Repositioning after an engagement, and cover use beyond backing off to preferred
  range.
- Flash grenades for bots: only smoke is wired.
- The frames looked at, the phase report, version 2.4.0, Windows build, package and
  publish.

Do not call this phase done until those are in and measured.
