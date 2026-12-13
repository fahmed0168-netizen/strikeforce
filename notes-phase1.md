# Phase 1 - combat system refactor

Master spec section 2, first phase of Stage 1 (critical correctness).

## What was wrong

The finding in the spec is real, and worse than it reads.

- Practice targets were resolved by `CombatSystem::resolveShot`: pellets, spread,
  falloff, head multiplier, wall blocking, nearest target.
- Bots were resolved by a block inside `GameApp::update` that fired one ray along
  the base forward direction and applied `shot.damage` once per trigger pull.

So the same shotgun hit a practice target up to eight times and a bot once. Bots
had no spread, no falloff, no head hitbox, and the head multiplier never applied.
Bot-to-player and bot-to-bot shots were a third copy of the hit test in
`resolveBotShots`, and the duel table had a fourth copy inside `runDuelCheck`.

## What changed

- `Engine/Physics/Collision`: `rayToCapsuleDistance` moved here from a local
  function in `GameApp.cpp`, and `rayBox` / `raySphere` joined it, so the geometry
  primitives live in one place. The capsule ray now reports where the ray
  *enters* the body rather than where it comes closest to the axis, which is what
  distance falloff has to be measured against.
- `Game/CombatSystem`: new `HitTarget` (handle, team, alive, feet, body capsule,
  head zone) and `TargetHit`. `resolveShot` takes a list of `HitTarget` plus the
  shooter's team, and returns one `TargetHit` per pellet for every external body
  it struck. Damage is computed once, in `pelletDamage`, for every body type.
- A body on the shooter's team blocks the pellet and takes no damage
  (`ShotOutcome::friendlyBlocked`).
- The head zone is the top of the same capsule, decided by the height the bullet
  entered at. A shorter body capsule plus a head sphere leaves a seam at the
  shoulders that shots pass through.
- `GameApp::firePlayerShot` is now the only player trigger path; `--combat-check`
  uses it too. `resolveBotShots` and `runDuelCheck` both call `resolveShot`.
- `BotShot` carries `shooter`, so a shot cannot land on the body it left: the
  muzzle sits inside the shooter's own capsule.

## Verification

- `sf_tests`: 1849 checks, 0 failures (was 1825). New: shared rules for a target
  and a bot at the same range, falloff reaching a bot, head multiplier on a bot,
  friendly fire blocked, nearest body across both lists, wall blocking a bot,
  shotgun pellets reaching a bot.
- `--combat-check` (new, headless, through `firePlayerShot`):
  body hits=1 damage=25.0 healthDrop=25.0; head hits=1 headshot=1 damage=100.0
  (25 x 4); shotgun pellets=8 damage=48.0; friendly hits=0 healthDrop=0.0
  blocked=1; failures=0.
- `--duel-check` unchanged from v1.9.0 through the shared resolver:
  RECRUIT 47/7/14.9%/49, REGULAR 64/11/17.2%/99, VETERAN 81/28/34.6%/308,
  ELITE 90/56/62.2%/728, failures=0.
- `--simulate-match 120`: MATCH_CHECK_OK, bot fire 683 shots, 12 on the player,
  108 damage, max penetration 0.00000.
- `--pickup-flow`, `--bomb-flow`, `--grenade-flow`: failures=0.
- Buy menu re-rendered at 1280x720 to confirm the renderer and menus still draw.

## Not done in this phase

- Bots still use one flat damage number per shot from `BotConfig`; their weapon
  ids, magazine, reload and sound do not match their dropped weapon. That is
  Phase 2.
- Bot headshots use a multiplier of 1.0. Their aim error stands in for spread
  today; Phase 2 attaches the real weapon definition, which carries the real
  multiplier.
- Friendly fire is off: a teammate blocks the bullet and takes nothing. Nothing
  in the spec asks for friendly damage on, and turning it on changes the game.
