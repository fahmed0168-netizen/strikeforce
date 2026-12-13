# Phase 5 — advanced tactical bot AI

Status: **done**. Released as v2.4.0. Every behaviour the phase asks for is in
and measured; the entry shape took four attempts and the last one is the keeper.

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

**Grenade intelligence (flashes)**

- `Bot::wantsFlash` is a judgement, not a timer: an enemy the bot knows about but
  cannot see (its own eyes in the last 2.5 s, or a teammate's callout), 5-18 m
  away, standing within 60 degrees of where the bot is going, while the bot is
  pushing rather than giving ground and above 35% health. A visible enemy is a
  target, not a reason to throw. RECRUIT has no grenade judgement at all, which
  is what "basic decisions" has to mean.
- The throw is judged where the grenade will pop, not where the enemy stands: a
  flat lob lands about 60% of the way to its aim. A burst needs an enemy inside
  its 16 m sphere and no teammate inside it, or it is a flash thrown at its own
  side.
- A bot turns its eyes away from its own burst for the fuse, so it is not the one
  the flash takes.

**Grenade intelligence (smoke only, unchanged)**

- `Bot::wantsSmoke` is true only when there is something worth covering: a sighted
  enemy at 6-30 m while the bot is breaking contact or reloading. Any other time a
  grenade is one thrown for the sake of throwing one.
- The throw comes from that bot's own eye along its own line, one smoke per bot per
  round. Flash grenades for bots are not done.

**Grenade intelligence measured.** Six seeds x 900 s, before and after:

| version | bot flashes | own-side blinds | enemy-side blinds | rounds | planted | attacker wins | defused | elim |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| no bot flashes (baseline) | 0 | - | - | 59 | 50 (85%) | 22 | 31 | 26 |
| judge by the target, no avert | 288 | not counted | not counted | 58 | 46 (79%) | 24 | 28 | 29 |
| judge by the target, ally clearance at 6 m, avert | 88 | 25 | 12 | 63 | 51 (81%) | 22 | 31 | 29 |
| judge by the burst point, 16 m sphere, avert | 15 | 15 | 24 | 57 | 50 (88%) | 24 | 28 | 27 |

The middle two rows are the finding: a bot that judges a flash by the enemy's
position blinds its own side more than the enemy's, because the grenade lands
short of what it was thrown at. Judging by the landing point and requiring the
sphere to hold an enemy and no teammate is what makes it a grenade rather than a
grenade-shaped random event. Per match across the six seeds on the final build: 22 throws in total, spread as
0, 2, 3, 4, 5 and 8 throws across the six matches. Five of the six matches had bot
flashes and four had several; one had none. The gate is not too strict to be a
feature, so no condition was loosened.

Round split as each change landed, six seeds x 900 s:

| build | rounds | planted | attacker wins | defused | elim |
| --- | --- | --- | --- | --- | --- |
| flashes judged by landing point, smoke once per match | 57 | 50 (88%) | 24 | 28 | 27 |
| + smoke and flash counters per round | 55 | 43 (78%) | 16 | 29 | 24 |
| + defenders hold the approach | 59 | 53 (90%) | 20 | 33 | 23 |
| + smoke kept 12 m off the site | 62 | 56 (90%) | 22 | 35 | 25 |
| + rotations from contact, not the plan | 62 | 56 (90%) | 21 | 36 | 24 |

Two things those last rows settle. The smoke rule cuts throws from 190 to 113 in six
matches and costs the split nothing, so it stays; there was no twelve points to win
back, because the defenders holding the approach had already recovered them. And
swapping the fixed 2:1 rotation for one driven by what the defenders actually see
moved the split by one round, which answers the open question about the rotation: it
is not where the defenders' edge comes from.

More smoke costs the attack four points of plant rate and eight attacker wins,
because attackers smoke their own entry as well as their retreat. Holding the
approach gives the attack its plant rate back and the defenders their defuses.

**Defensive angle holding**

- Defenders no longer stand on the plant spot: the two men on a site take hold
  points 9 m off it on the side the attackers come from, offset 3 m sideways so
  they do not stand in each other's line, snapped to the nav mesh and abandoned
  for the site if the snap lands more than 16 m away. A defender on the site is
  behind the fight by the time anyone arrives.

**Smoke and flash counters**

- Both reset on spawn, so each bot has one of each per round. A bot that spent its
  smoke in round one used to be unarmed for the rest of the match.

**Smoke does not land on the site**

- A bot's smoke is judged on where the cloud will sit, not where it was aimed: no
  smoke within 12 m of the site the round is being fought over. A cloud on the site
  fogs the side's own entry as much as the enemy's.

**Rotations by contact, not by the plan**

- The two defenders on the hot site were picked from the bomb plan, which meant the
  defending side knew where the attackers were going. They are now picked from the
  defending team's own contact table: the site an attacker was most recently seen or
  reported near gets two of every three, and with no contact at all the side splits
  evenly instead of guessing.

**Holding the bomb after the plant**

- Attackers used to walk to the bomb once it was down, which put one of them
  standing on it on average and left almost nobody able to see it. They now take
  hold points on a ring around the bomb: walkable, 6-13 m off it, with a line of
  sight to it, ordered so that points with something between them and the
  defenders' approach come first, and spread at least 4 m apart.
- New `POSTPLANT` line logs, at the moment the first defender reaches the bomb,
  how many attackers are alive, how many are standing on the bomb, how many are
  within 20 m with a line to it, the nearest and mean distance, and how long the
  first defender took to get there.

| build | rounds | planted | wins | defused | elim | on bomb | covering | nearest | mean |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| attackers walk to the bomb | 62 | 56 (90%) | 21 | 36 | 24 | 1.00 | 0.42 | 3.85 m | 7.41 m |
| attackers hold the ring | 58 | 54 (93%) | 26 | 29 | 27 | 0.19 | 0.95 | 5.25 m | 9.87 m |

That is the post-plant problem in numbers: 56 plants and 35 of them defused, with
one attacker standing on the bomb and fewer than one able to see it. Taking the
ring costs seven defuses and returns five attacker wins.

**Repositioning after an engagement**

- A bot that has traded shots and then loses its target (`firedTimer` within 1.5 s,
  no sight for under 0.5 s, above 40% health, not retreating) steps about 5 m
  sideways off the line it was seen on, walking for 2 s, on an 8 s cooldown. A hurt
  bot does not do it, because breaking contact matters more and the reposition
  would have skipped it.
- Tuning history, same six seeds x 900 s each:

| version | repositions | step | rounds | planted | wins | defused | elim |
| --- | --- | --- | --- | --- | --- | --- | --- |
| none | 0 | - | 58 | 54 (93%) | 26 | 29 | 27 |
| 5 m for 2 s, gated on having traded shots | 244 (4.3/round) | 5.0 m | 57 | 49 (86%) | 25 | 26 | 26 |
| 2.5 m for 1.2 s, gated on being shot at or a callout | 800 (12.7/round) | 2.6 m | 63 | 55 (87%) | 25 | 31 | 27 |
| 2.5 m for 1.2 s, gated on being shot at, 20 s cooldown | 328 (4.9/round) | 2.6 m | 67 | 64 (96%) | 32 | 32 | 31 |

- The first version cost seven points of plant rate and it was not the walking, it
  was the trigger: "having traded shots" fires when a bot has simply lost sight,
  which is most fights. Gating it on being shot at is the honest signal that
  something knows where the bot is, and with a 20 s cooldown it fires about five
  times a round instead of thirteen. That version gives the plant rate back and
  more, and one empty round out of 67 says it is a real move and not a tic.

**Cover use while fighting**

- A bot that can see an enemy and is standing in the open moves to the nearest
  spot where its head can see that enemy and its body cannot be seen from it, then
  fights from there. Two raycasts per candidate: eye to the enemy's eye must be
  clear, chest to the enemy's eye must not be. Sixteen directions at 2.5 m and
  5 m, nearest wins, 1.6 s of walking, 6 s cooldown.
- It only fires when something is actually shooting at the bot, or when it is below
  60% health. Doing it whenever an enemy is visible cost nine points of plant rate
  in the first batch, because a bot walking to cover is a bot not pushing. Same
  lesson as the repositioning trigger.
- Twelve seeds x 900 s, like for like: without it 134 rounds, 124 planted (93%), 65
  attacker wins, 63 defused, 59 elim; with it 122 rounds, 116 (95%), 65 wins, 52
  defused, 64 elim. Plant rate up two points, attacker wins level in absolute terms
  and 53% of rounds against 48.5%, defuses down eleven. It fires about once a round
  (142 times in 122 rounds) and 42 of 122 rounds had none.

**Entry shape: three attempts, the third wins**

Half the attacking side swings 11 m wide of the direct line at the halfway mark
and rejoins at the site, so the second contact comes from a bearing the defenders
are not holding while the first one is still alive. Nothing waits: a parked
element is pressure the site does not feel, which is what the two held-element
attempts below showed.

Twelve seeds x 900 s, each against the same baseline:

| version | rounds | planted | wins | defused | elim |
| --- | --- | --- | --- | --- | --- |
| no split (baseline) | 122 | 116 (95%) | 65 (53%) | 52 | 64 |
| two bearings, both moving | 131 | 117 (89%) | 83 (63%) | 45 | 82 |

Ten more attacker wins and seven fewer defuses, at the cost of six points of plant
rate: the split push trades bodies more often (eliminations 64 to 82) and wins the
site fight more often. Kept.

**Sequential entry: built, measured twice, reverted**

Half the side went at the site directly and the other half staged 14 m wide and
6 m back, pushing once a direct attacker was within 15 m of the site. The carrier
always went direct, because the bomb is the reason the side walks.

| version | rounds | planted | wins | defused | elim |
| --- | --- | --- | --- | --- | --- |
| no split (baseline) | 122 | 116 (95%) | 65 | 52 | 64 |
| pair direct, pair staged wide, push at 15 m | 124 | 118 (95%) | 60 | 62 | 54 |
| same, staged 12 m wide 3 m back, push at 22 m | 117 | 113 (97%) | 52 | 62 | 47 |

Both are worse than no split at all: five fewer attacker wins in the first and
thirteen fewer in the second, with defuses up by ten. Holding an element back
takes half the pressure off the site for as long as it waits, and the defenders
were already winning the site fight. The next thing to try is not a held element
but two elements moving at once on different bearings, timed a few seconds apart,
so the second threat arrives while the first is still alive. Not built.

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
