## Menus rebuilt

Every screen is now one system: main menu, pause, settings, controls and the buy menu share the same panels, type and accent. Mouse and keyboard both work on every row, and every row shows its state instead of hiding it.

- **Buy menu.** Cards show slot number, weapon name, price and state on the same row: `IN HAND` in green for the weapon you carry, `WORN` for kevlar you already have, `NEED $450` in red when the wallet is short. The wallet sits alone at the top right, and the footer names the highlighted item. Anything you already own reads `ALREADY EQUIPPED`, and buying kevlar twice no longer takes the money.
- **Settings.** Tabs for MOUSE, AUDIO, VIDEO and GAME with a visible selected tab. Each row explains itself, and a CURRENT block lists every value at once.
- **Controls.** One key per row, including F1 through F12, so no chip hides several keys behind one label.
- **Match over.** Shows the real result: final score, outcome and rounds played.

## Also in this build

- The HUD font atlas is regenerated with padded cells. The stray specks that used to show after QUIT and under the S in the title are gone, and the same atlas feeds the HUD and the kill feed.
- Key chips size themselves from the font's real ink, so descenders no longer fall through the chip border.

## What is in it from before

Bomb pickup, drop, plant and defuse, halftime side switch, first to 7 rounds, seven weapons with recoil, spread, distance damage and headshots, bots that patrol, react to sight and noise, fight and reload, and the Yard map.

## Known caveats

- This build has not been run on Windows or on a GT 210 yet. It is built for that machine (OpenGL 3.3, no AVX) and the LOW preset, but the frame rate on your hardware is still unmeasured. Press F1 to see it and tell me the number.
- Online play is not in this build. It is the last item on the list.
