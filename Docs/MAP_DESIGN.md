# STRIKEFORCE map: Yard

A compact three against three defuse map. Two bomb sites that play differently,
one middle area that shortens the rotation between them, two elevations, and a
fast and a slow route to each site. Everything here is original: the layout was
drawn for this game, not traced from any existing map.

Units are metres. North is -Z, the attackers spawn in the south (+Z).

## Shape

```
        x -32                    x 0                     x +32
 z -30  +-------------------------+-------------------------+
        |        B SITE           |        CT SPAWN         |
 z -20  |   (-18, -14)            |      (0, -26)           |
        |                         +-----------+             |
 z -12  |      B Tunnel           |  CATWALK  |  A Ramp     |
        |                         |  (y 2.4)  |             |
 z  -6  +----+                    +-----+-----+             |
        |    |        MID CROSS        |        A Connector  |
 z   0  | B  |          (0, -2)        |                     |
        | Long                   A Site (17, 6)             |
 z   6  |    +----+                  +----------------------+
        |    |    |   MID           |
 z  12  |    | Mid Doors (0, 10)     |
        +----+----+-----+-----------+----------------------+
 z  20  |   T WEST     |   T MID   |      T EAST           |
 z  26  |               T SPAWN (0, 26)
        +-------------------------+-------------------------+
```

## Areas

| Area | Where | Why it exists |
| --- | --- | --- |
| T Spawn | (0, 26) | Attackers start. Three exits, none of them visible from mid. |
| T West | (-14, 22) | Way to B Long. Long sightline down B Long from the site. |
| T East | (14, 22) | Way to A Short. Fast, narrow, contested within four seconds. |
| Mid Doors | (0, 10) | Chokepoint into mid. Cover on the near side, open on the far side. |
| Mid | x -5..5, z -8..10 | The rotation. Holding it turns a 20 m A-to-B rotation into 12 m. |
| Mid Cross | (0, -2) | The crossing itself. Exposed to the catwalk above and both connectors. |
| Catwalk | x -6..6, z -12..-4, height 2.4 | Overlooks Mid Cross and both connectors. Reached by a ramp; open on three sides. |
| A Short | (12, 14) to (16, 8) | Fast route to A. One door, cover on the approach, no cover inside. |
| A Site | (17, 6) | The early site. Small, close, contested while the B push is still walking. |
| A Connector | (10, 0) | Ties A to mid. The reason holding mid pressures A. |
| B Long | (-20, 18) to (-18, 8) | Slow route to B. Wide, two pillars, watched from the catwalk. |
| B Tunnel | (-12, -4) to (-16, -10) | Slow route from mid to B. Tight, one corner, no sightline in. |
| B Site | (-18, -14) | The late site. Bigger, more cover, better for a retake. |
| CT Spawn | (0, -26) | Defenders start equidistant from both sites. |

## Routes and timings

Walking speed is 4.4 m/s, so a metre is about 0.23 s.

| Route | Length | Time | Character |
| --- | --- | --- | --- |
| T Spawn to A site, A Short | 24 m | 5.5 s | Fast, one chokepoint, arrives before defenders are set |
| T Spawn to B site, B Long | 44 m | 10.0 s | Slow, wide, watched from the catwalk |
| T Spawn to mid | 16 m | 3.6 s | Contested first |
| Mid to A site | 18 m | 4.1 s | Through A Connector |
| Mid to B site | 22 m | 5.0 s | Through B Tunnel |
| CT Spawn to A site | 26 m | 5.9 s | Equidistant |
| CT Spawn to B site | 26 m | 5.9 s | Equidistant |
| CT Spawn to mid | 18 m | 4.1 s | Defenders reach mid first, which is why mid is worth taking |

Neither team is closer to a site than the other, and no spawn looks into the
middle of the map: both spawn exits face walls, not open ground.

## Chokepoints

Each has cover on the approach, so the defender holding it has an advantage
without having an unbeatable one.

| Chokepoint | Width | Cover on approach | How it is broken |
| --- | --- | --- | --- |
| A Short door | 2.2 m | Two crates, 1.1 m, 6 m out | Smoke, or mid into A Connector |
| B Long doors | 2.4 m | Sandbags, 0.9 m, both sides | Grenade over the sandbags, or B Tunnel |
| Mid Doors | 2.6 m | Barrier, 1.4 m, 3 m out | Catwalk ramp, or both site routes at once |
| B Tunnel exit | 2.2 m | None inside, one corner | Flashed from mid, or pushed with two |

## Cover

Cover is placed by what it protects, not for decoration:

- 0.9 m sandbags: crouching is safe, standing is exposed.
- 1.1 m crates: crouching is safe, standing shows head and shoulders.
- 1.4 m barriers: crouching is safe, standing is exposed from the chest up.
- Full height pillars and walls: block sight entirely, and give a corner to hold.

## Elevation

The catwalk is the only high ground. It is 2.4 m up, reached by a ramp from mid,
and it overlooks Mid Cross and both connectors. It is exposed to A Site, B Site
and the mid floor at once, so holding it costs a player their whole attention:
high ground that cannot be punished is a mistake, so this one can be punished
from three directions.

## What the bots must be able to do

The navmesh is rebuilt from this geometry every time the map loads. The checks
that have to pass before this map ships:

- T Spawn to A site, by A Short.
- T Spawn to A site, by mid and A Connector.
- T Spawn to B site, by B Long.
- T Spawn to B site, by mid and B Tunnel.
- CT Spawn to A site and to B site.
- CT Spawn to mid, and up the ramp onto the catwalk.
- No spawn inside geometry, no route requiring a jump, no corner a bot can enter
  and not leave.
