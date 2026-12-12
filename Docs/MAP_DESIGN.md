# Yard

An original compact map, first tested at 3v3 and now playable at 5v5. North is negative Z. The attackers start in the south and can split between A Short, B Long, and the Mid Doors. The defenders start in the north. Their east exit splits toward Site A or back west through Returns to Site B.

![Yard layout with routes](map-yard.png)

## Routes

| Route | Player walk | Bot to site |
| --- | ---: | ---: |
| Attack to A via A Short | 6.82 s | 7.97 s |
| Attack to A via Mid and A Connector | 13.68 s | |
| Attack to B via B Long | 12.36 s | 11.05 s |
| Attack to B via Mid and B Tunnel | 16.62 s | |
| Defend to A | 9.07 s | 9.27 s |
| Defend to B via Returns | 10.67 s | 9.43 s |

Player walks use the real collision and movement controller without sprinting or jumping. Bot runs use the baked navigation grid and normal movement in isolation, stopping within 1.5 m of the site center. Their chosen route need not match the player route exactly. Both bot starts also reach the 2.4 m catwalk: 8.62 s from the attacker spawn and 9.86 s from the defender spawn. The player climbs the catwalk stairs from the attacker spawn in 12.37 s.

The catwalk overlooks Mid Crossing and is open on the sides. A Short has staggered crates. B Long has low cover and a pillar, while B Tunnel trades time for a covered approach. Site B's return corridor keeps the defenders from arriving more than six seconds before the attackers; the measured bot gap is now 1.62 s.
