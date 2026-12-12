## Positional audio

Sound now has a place in the world, so you can hear where things are happening.

- **Distance.** A sound gets quieter the further away it is and fades out completely at 45 m. A rifle fired across the yard is a distant crack, not a bang in your ear.
- **Direction.** A shot on your left arrives in your left ear, and a shot on your right in your right. Straight ahead sits in the middle. The panning is shaped rather than linear, so a bot firing almost at your face stays in front of you instead of sounding like it is beside you.
- **Behind you.** A bot walking behind you is quieter than the same bot in front at the same distance, because your ears are on the front of your head.
- **Footsteps.** Bot footsteps and reloads are placed where the bot is standing, and the steps come faster when it is moving faster. You can hear someone coming, and which side they are on.
- **In a firefight.** The mixer runs 24 voices at once. When they are all busy, the quietest one is replaced rather than the new sound being dropped, so a fight keeps the sounds near you and lets the far ones go. Measured on this build: 24 voices over a 512-frame buffer costs 0.079 ms of mixer work, 0.7% of the time that buffer has.

## Also in this build

- The volume setting now really reaches the mix: at 0.8 the peak is 0.8832, at 0.2 it is 0.2208, a ratio of exactly four.
- Placed in the world: bot rifle shots, bot footsteps, bot reloads, the bomb's beeps, the flash burst and the smoke canister. Your own weapon stays centred, because it is in your hands.

## What is in it from before

Bomb pickup, drop, plant and defuse, halftime side switch, first to 7 rounds, seven weapons with recoil, spread, distance damage and headshots, bots that patrol, react to sight and noise, fight and reload, smoke and flash with bots that react to both, the rebuilt menus, and the Yard map.

## Known caveats

- This build has not been run on Windows or on a GT 210. It is built for that machine (OpenGL 3.3, no AVX) and the LOW preset, but the frame rate on your hardware is still unmeasured. Press F1 to see it and tell me the number.
- Bots throw no grenades of their own yet. They react to yours.
- Online play is not in this build. It is the last item on the list.
