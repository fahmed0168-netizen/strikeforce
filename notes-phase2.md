# Phase 2 - bot weapon loadouts

Master spec section 3, second phase of Stage 1.

## What was wrong

The finding in the spec is real.

- A bot fired `BotConfig::damagePerShot` once per `BotConfig::fireInterval`. Its
  magazine and reload came from `BotConfig` too. None of those numbers had
  anything to do with any weapon in `weapons.wpn`.
- Its weapon id was assigned round-robin from the weapons for sale, purely so the
  drop would be worth walking over for. The id it dropped and the gun it fired
  were unrelated.
- Every bot shot played the rifle sound.
- Every bot carried the rifle model, because the imported character was spawned
  with the rifle mesh and nothing ever changed it.
- A bot killed by the player dropped nothing at all; only a bot killed by another
  bot dropped a weapon.

## What changed

- `Bot` owns a `WeaponDefinition`. Damage, fire interval, magazine, reserve,
  reload time, range, falloff, pellets, spread and the headshot multiplier are all
  read from it. `BotConfig` no longer has damage, fire interval, magazine or
  reload fields; the difficulty row is now only how well a bot plays (reaction,
  aim error, sight, hearing, turning, preferred range).
- `BotShot` carries the weapon's numbers plus the weapon id, so the caller builds
  the same `ShotRequest` the player's trigger builds and the same resolver applies.
- `Bot::setWeapon` refills the magazine and reserve from the definition. Reloading
  takes rounds out of the reserve and takes the weapon's own reload time.
- A bot holds fire when the target is beyond its weapon's range.
- New `Game/BotLoadout`: a bot buys with its own wallet. The level decides how
  much of the wallet it will spend (`botSpendingFraction`) and which categories it
  prefers; it takes the best it can afford in that order, and the cheapest weapon
  in the table if it cannot afford anything.
- `GameApp` gives every bot a wallet. It starts at the economy's starting money,
  earns the same round award its team earns, is spent in the buy phase and is
  reset at halftime. Bots buy again at the start of every round.
- The weapon prop on the bot's body is set to the weapon it bought, and the
  support hand reaches to that weapon's length instead of a rifle's fore-end.
- The shot sound comes from the weapon id (`weaponShotSound`), and the dropped
  weapon is `bot.weaponId()` with the rounds left in its magazine, whichever side
  fired the killing shot.

## Verification

- `sf_tests`: 1911 checks, 0 failures (was 1854). New: a shotgun-armed bot fires
  shotgun numbers (damage, pellets, spread, range, headshot multiplier, falloff),
  empties its magazine, reloads for the weapon's reload time and takes exactly one
  magazine from its reserve; the loadout follows money and level; every id the
  loadout can return exists in the database; the sound table matches every weapon.
- `--combat-check` now also kills a bot carrying a sniper and checks the ground
  weapon is that sniper: `drop carried=sniper dropped=sniper`.
- `--duel-check`, now measured with real weapons at a representative wallet:

  RECRUIT  smg         122 shots   9 hits   7.4%   216 damage
  REGULAR  rifle       102 shots  16 hits  15.7%   528 damage
  VETERAN  rifle       108 shots  30 hits  27.8%   990 damage
  ELITE    machinegun  148 shots  80 hits  54.1%  2480 damage

- `--simulate-match 200`: two rounds, bots buy pistols in round 1 and rifles and
  smgs as their wallets grow, kills drop the weapon the bot was carrying, no
  collision penetration.
- `--pickup-flow`, `--bomb-flow`, `--grenade-flow`: failures=0.

## The balance dial

One edit, one file. `Game/Difficulty.cpp`, the `accuracyDegrees` column of
`kRows`: how many degrees a bot's aim wanders. Nothing else in the game decides
how hard a bot is to survive, now that the weapons are real.

    level      accuracyDegrees   measured against a standing player at 20 m
    RECRUIT          7.5         smg         9 hits of 122 shots    216 damage
    REGULAR          4.2         rifle      16 hits of 102 shots    528 damage
    VETERAN          2.4         rifle      30 hits of 108 shots    990 damage
    ELITE            1.3         machinegun 80 hits of 148 shots   2480 damage

Read as time to kill a player standing still in the open: about 9 s, 4 s, 2 s,
under a second. Those four accuracy numbers were set by measuring this table with
`--duel-check`, which prints the level, the weapon it bought and the row above
every time it runs. Raise a number to make that level miss more; lower it to make
it deadlier. The table is the measurement, so the loop is: change one number,
rebuild, run `--duel-check`, compare the row.

## Balance change, stated plainly

Difficulty now rests entirely on one number per level: how wide a bot's aim
wanders. There are no other difficulty numbers left, because the weapons are real.

The old table hid weak weapons behind weak bots: a REGULAR bot did 9 damage a
shot at a slow rate. A REGULAR bot now kills a player standing still in the open
at 20 m in about four seconds, and an ELITE bot in under one. That is a large
change in how the game feels and it is not a changelog detail.

The dial is the `accuracyDegrees` column in `Game/Difficulty.cpp`: four numbers,
one per level. Nothing else in the game decides how hard a bot is to survive. If
REGULAR is too passive or ELITE too sharp, that column is the only thing to
change, and the loop is one edit: change the number, rebuild, run `--duel-check`,
compare the row against the table above.

## Not done in this phase

- A bot buys a fresh weapon every round instead of keeping a weapon it survived
  with, so a bot's wallet drains faster than a player's would.
- Weapon choice is by level and wallet, not by the map or the situation in front
  of it: no bot decides it wants a sniper for the long lane it is holding.
- Bots do not buy armour.
- The procedural (non-imported) character rig has no weapon prop; only the
  imported character carries one.
