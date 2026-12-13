# Phase 13 - first-person reload animations

## Where this stands

The animation system is in and tested; the framing of the pose is not accepted
yet. Nothing here is published: the latest release is still v2.11.0.

## What exists

`Game/Viewmodel.cpp` turns the arsenal's own reload progress into a pose: weapon
offset and rotation, support-hand offset and rotation, and the magazine's offset
and visibility. Reading the arsenal's progress rather than keeping a timer is
what makes the animation impossible to desynchronise from the ammo state, and it
means the animation is exactly as long as the weapon's own reload time with no
second clock to tune.

Five styles, chosen per weapon:

| style | weapons | motion |
| --- | --- | --- |
| Magazine | pistol, SMG, machine gun, procedural rifle | roll, support hand to the well, magazine out and away, fresh one up and seated, hand back |
| Bolt | sniper | the magazine change, then the support hand works the bolt |
| Lever | the imported rifle | small tip, hand back to the lever under the receiver, lever thrown, hand back to the fore-end |
| Shell | shotgun | rolled over, three shells fed one at a time, nothing leaves the weapon |
| None | knife | nothing |

Every channel is built from eased windows that are zero at progress 0 and 1, so
the pose is exactly the idle pose at both ends. The proof is in the capture:
the frame taken at the end of the reload is byte-identical to the frame taken
after it.

`WeaponModels` gained the pieces a reload needs: the body without its magazine,
the magazine as its own mesh in the same coordinates, and the hands split by
side. The combined meshes are still what is drawn when no reload is running, so
the idle view-model costs the same two draws as before; a reload adds two or
three draws for its duration.

`--screenshot-screen reload` captures seven stages of a real reload, and
`SF_RELOAD_WEAPON=<id>` picks the weapon, so the magazine path can be looked at
on a pistol and the lever path on the rifle.

## What is still wrong

The framing. The weapon sits low in the frame in this engine, and the support
hand's rest position is already near the bottom edge, so a hand that travels
down leaves the screen and a weapon moved toward the camera makes the gloves
huge and pushes the gun out of frame. Several passes of blind tuning did not fix
it. The next pass should measure rather than guess: project the weapon's muzzle,
the magazine well and the support-hand anchor through the same matrices the
frame uses and print their screen positions at each capture stage, then place
the pose from those numbers. A small diagnostic in the reload capture is enough.

## Tests

2114 checks, 0 failures (2071 before): both ends of every style equal the idle
pose, no channel pops when sampled 200 times per reload (the magazine swap is
the one allowed cut), the weapon stays inside a 9 cm box around its held
position, the style mapping is right including the imported lever rifle, the
magazine leaves and returns while the hand works, the shotgun keeps its magazine
still, and the timing test checks progress against the weapon's own reload time,
that the trigger is dead during a reload, and that a weapon switch cancels it.
