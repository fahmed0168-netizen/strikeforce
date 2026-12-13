# STRIKEFORCE v2.12.1 - pistol and SMG reload hands

v2.12.0 shipped a pistol reload that does not survive being looked at: the pistol
floated above three olive slabs that read as boxes rather than as hands. This
release fixes that and nothing else.

## What was wrong

The hands drawn while a reload runs were built by the box-based hands builder
(tapered boxes), which was shaped around the rifle's receiver and fore-end. A
pistol has neither: its body is 15 cm long with a 6 cm handguard, so the support
hand's anchor landed below and behind the frame instead of on it, and box
geometry at glove size read as three loose slabs under a floating gun. The 5.5 cm
lift added in v2.12.0 was not the cause - the weapon and the hands share one
transform, so they move together - it only made the separation easier to see.

The imported rifle never had the problem because it already used the rounded
gloved-sleeve geometry.

## What changed

The hands for every procedural weapon are now built from the same rounded gloved
sleeves as the imported rifle: forearm, cuff, palm, four knuckle pads and a
thumb, one mesh per hand. The support hand's anchor is computed from the weapon's
own shape: on the fore-end for a rifle-class weapon, and cupping the grip hand
for a pistol-class one, which has no fore-end to hold. The reload pose moves the
support hand from that point, so the hand starts on the weapon and returns to it.

## Verification

* Pistol and SMG captured at the start, middle and end of a reload from the
  packaged build: the hand is on the grip in all three and the magazine is
  visibly out and back in at the middle.
* `sf_tests` 2114 checks, 0 failures.
* Frame numbers unchanged: draws 19, triangles 85,023.
