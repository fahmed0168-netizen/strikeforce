STRIKEFORCE v2.1.0

BOTS CARRY REAL WEAPONS NOW - AND THAT CHANGES THE DIFFICULTY

Read the balance section before you play. It is the biggest change in this
build and it is not a small one.

WHAT A BOT CARRIES

Until now a bot fired one fixed damage number at one fixed rate, no matter what
weapon the game said it had. Its weapon id was picked so the drop would be worth
walking over for, and the gun it fired and the gun it left behind were
unrelated. Every bot shot sounded like a rifle and every bot carried the rifle
model.

Now a bot owns a weapon from the same table you buy from:

- Damage, rate of fire, magazine, reserve, reload time, range, damage falloff,
  pellet count, spread and headshot multiplier all come from that weapon.
- It reloads for its weapon's reload time and takes a full magazine out of its
  reserve.
- It holds fire when you are beyond its weapon's range.
- It buys with its own money. Every bot has a wallet that starts where yours
  does, earns the same round money your team earns, and is spent in the buy
  phase. A bot that saves up brings a better gun.
- The weapon in its hands is the weapon it bought, and the sound you hear is
  that weapon.
- When it dies it drops that weapon, with the rounds it had left, whether you
  or one of its own side killed it.

BALANCE: THIS IS A REAL CHANGE

The old numbers hid weak weapons behind weak bots: a REGULAR bot did 9 damage a
shot at a slow rate. Now that it fires a real rifle, the same bot is a real
threat. Measured against a player standing still in the open at 20 metres:

  RECRUIT   smg          216 damage in 20 s   kills you in about 9 s
  REGULAR   rifle        528 damage in 20 s   kills you in about 4 s
  VETERAN   rifle        990 damage in 20 s   kills you in about 2 s
  ELITE     machine gun 2480 damage in 20 s   kills you in under 1 s

Difficulty now rests entirely on one thing: how wide a bot's aim wanders. There
are no other difficulty numbers left, because the weapons are real. That column
is in Game/Difficulty.cpp, the accuracyDegrees field, four numbers, one per
level. Raise one to make that level miss more, lower it to make it deadlier. If
REGULAR feels too passive or ELITE too sharp, that is the only line that needs
to change, and it is the only thing I would touch.

TESTED

- 1913 unit checks, 0 failures.
- A shotgun-armed bot fires shotgun numbers, empties its magazine, reloads for
  the weapon's reload time and takes exactly one magazine from reserve.
- A killed bot leaves the weapon it was carrying, checked headlessly.
- A 200 second simulated match: bots buy pistols in round one and rifles and
  smgs as their wallets grow, and drops match what they were holding.
- Pickup, bomb and grenade checks: no failures.

ALSO IN THIS BUILD

- --version prints the build's version, and the Windows build and package
  scripts refuse to produce anything from an executable that does not carry the
  version the project declares. The v2.0.0 build proved the version is now
  generated in one place; this proves a build cannot ship lying about it.

NOT IN THIS BUILD YET

- A bot buys a fresh weapon every round instead of keeping one it survived with,
  so its wallet drains faster than yours would.
- Weapon choice follows the level and the wallet, not the map or the situation
  in front of it.
- Bots do not buy armour.
