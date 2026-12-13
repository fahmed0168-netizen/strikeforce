# STRIKEFORCE v2.12.0 - Phase 13, first-person reload animations

## What changed

The reload was one number: a sine dip that lowered the weapon and brought it
back. It is now a pose timeline read from the arsenal's own reload progress, so
the animation is the reload: it cannot start early, finish late or drift from the
ammo state, because there is no second clock to drift with.

Five styles, chosen per weapon:

* **Magazine** (pistol, SMG, machine gun, procedural rifle): the weapon rolls and
  lifts, the support hand leaves the fore-end, grips the magazine, pulls it out
  and carries it away, brings a fresh one up and seats it with a short snap, then
  returns to the fore-end.
* **Bolt** (sniper): the magazine change, then the support hand works the bolt.
* **Lever** (the imported rifle): the model is a lever-action rifle with no
  detachable magazine, so the hand travels back to the lever under the receiver,
  throws it down and forward and returns. Nothing leaves the weapon, because on
  that model nothing should.
* **Shell** (shotgun): the gun rolls so the loading port faces the camera and the
  hand feeds three shells one at a time.
* **None** (knife).

Every channel is built from eased windows that are zero at progress 0 and 1, so
the pose is exactly the idle pose at both ends. The frame captured at the end of
a reload is byte-identical to the frame captured after it, which is the proof.

## How it is built

`WeaponModels` gained the pieces the animation needs: the body without its
magazine, the magazine as its own mesh in the same coordinates, and the hands
split by side, for both the procedural weapons and the imported rifle. The
combined meshes are still what gets drawn when no reload is running, so the idle
view-model costs the same two draws as before; a reload adds two or three draws
for its duration only.

The magazine well, support hand and muzzle positions are measured, not guessed:
`SF_VIEWMODEL_MARKERS=1` draws a marker at each in the view-model's own space and
logs their view-space coordinates. That is how the magazine pull was placed - the
well sits 591 px down a 720 px frame, so a magazine pulled straight down left the
screen until the weapon was lifted 5.5 cm for the reload.

## Verification

* `--screenshot-screen reload` captures seven stages of a real reload, with
  `SF_RELOAD_WEAPON=<id>` to pick the weapon.
* `sf_tests` 2114 checks, 0 failures (2071 before): both ends of every style equal
  the idle pose; sampled 200 times per reload no channel pops (the magazine swap
  is the one allowed cut); the weapon stays inside a 9 cm box around its held
  position; the style mapping is right, including the imported lever rifle; the
  magazine leaves and returns while the hand works; the shotgun keeps its
  magazine still; and the timing test checks progress against the weapon's own
  reload time, that the trigger is dead during a reload, and that a weapon switch
  cancels it.
* Frame numbers unchanged: cpu_submit p50 11.899 ms, draws 19, triangles 85,023.
