# Phase 3 - bomb-site AI

Master spec section 4, third phase of Stage 1.

## What was wrong

The finding in the spec is real: the carrier walked to site A and nothing else.

- `bot.goToObjective(m_bombSites.siteA)` was the carrier's whole plan, on every
  round, whatever the other site looked like.
- The plant check was `length(carrierFeet - siteA) < 2.2 m`, so even a bot that
  somehow reached B could not plant there.
- Every other attacker cleared its objective and stood at spawn.
- Defenders had no site to hold: they patrolled until the bomb was planted.
- A carrier with a target in view abandoned the site and took up a firing
  position, so a defended site was never taken at all.

## What changed

- New `Game/BombPlan`: `SiteReport` (path distance, living attackers near,
  enemies last seen near, whether the site was seen being held), `scoreSite`,
  `planBombSite` and `shouldSwitchBombSite`. Pure logic, no rendering, tested on
  its own.
- The plan is scored from what the attacking side actually knows: path length
  through the navigation mesh, attackers already near a site, and enemies whose
  last known position is near it. A defender nobody has seen does not count.
- Re-scored every three seconds while the bomb is not planted. The carrier only
  turns for the other site when it scores clearly better, so it does not walk
  back and forth for the rest of the round.
- The carrier goes to the planned site, the rest of the attacking side goes with
  it, and the plant is measured against the site it was walking to.
- Defenders split across both sites and hold the one the attackers are pushing
  two to one.
- `Bot::setObjectiveIsUrgent`: a carrier walking to a site, an attacker going to
  a dropped bomb and a defender going to a planted one keep moving with a target
  in view, and still shoot on the way. That is what makes a defended site
  takeable and a planted bomb answered.
- `--screenshot-screen bombsite` captures the moment the bomb goes down, so the
  frame carries the plant banner and the log line above it names the site and
  both scores.

## Verification

- `sf_tests`: 1925 checks, 0 failures (was 1913). New: nearer site wins; friends
  already there are worth a detour; a site known to be held loses even when it is
  much closer; one enemy known is worse than none but better than three; a
  hair-better site does not pull the carrier across but a clearly better one
  does, and once there it stays; walked distance follows the path.
- New `--bomb-site-check`, four scenarios through the real simulation:
  - carrier walks to site A and plants 0.44 m from it, 26.5 s;
  - carrier walks to site B and plants 0.55 m from it, 29.1 s;
  - defenders answer a plant at the far site: one reached the bomb in 5.5 s;
  - told that A is being held, the plan chooses B on its own (A 0.20, B 0.53).
  failures=0.
- `--bomb-flow`, `--combat-check`, `--duel-check`, `--grenade-flow`,
  `--pickup-flow`: failures=0.
- `--simulate-match 200`: two rounds played out, no collision penetration.

## Not done in this phase

- The plan uses what the attacking side has seen. It does not predict where
  defenders are likely to be, and it does not use smoke or flashes to open a
  site.
- Defenders rotate by a fixed two-to-one split, not by their own read of where
  the attackers are.
- A site switch costs the carrier the walk back; the plan does not weigh that
  cost beyond the switch margin.
